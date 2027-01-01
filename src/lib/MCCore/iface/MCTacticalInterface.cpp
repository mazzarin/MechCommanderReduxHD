#include "stdafx.h"
#include "ai/MCScenarioMap.h"
#include "gui/MCGuiChatWindow.h"
#include "iface/MCTacticalInterface.h"
#include "iface/MCBattleDeck.h"
#include "iface/MCBattleModel.h"
#include "iface/MCBattleNotice.h"
#include "iface/MCTouchpadNotice.h"
#include "camera/MCCamera.h"
#include "camera/MCViewWindow.h"
#include "gui/MCGuiInput.h"
#include "camera/MCMainWindow.h"
#include "gui/MCFloatHelp.h"
#include "iface/MCCommandParser.h"
#include "iface/MCKeyBindings.h"
#include "iface/MCRangeRings.h"
#include "iface/MCMechBar.h"
#include "iface/MCOrderSink.h"
#include "lib/MCFatal.h"
#include "lib/MCFitIniFile.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "main/MCGamePaths.h"
#include "mission/MCCoopIds.h"
#include "mission/MCNightLights.h"
#include "mission/MCScenario.h"
#include "main/MCGameContext.h"
#include "main/MCMissionGlobals.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayer.h"
#include "object/MCArtillery.h"
#include "object/MCBattleMech.h"
#include "object/MCForces.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectEvent.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "platform/MCFrameLog.h"
#include "platform/MCSmacker.h"
#include "platform/MCWindows1252.h"
#include "sound/MCRadioMessage.h"
#include "sound/MCSoundSystem.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"

namespace
{
    /// <summary>
    /// The port's value for the original's <c>GetSystemMetrics(SM_CXDRAG)</c>, the drag distance used when
    /// <c>iface.fit</c> has none: Windows' default.
    /// </summary>
    constexpr int16_t SystemDragWidth = 4;

    /// <summary>Port-only (Redux HD): starts 1998's card <paramref name="icon"/> for <paramref name="unit"/>.</summary>
    void StartCard(MCFriendlyMechIcon& icon, const std::shared_ptr<MCForceUnit>& unit)
    {
        icon.Unit = unit;
        icon.Init(0, 0, 0x34, 0x2e, {});
        icon.SetID(unit->PartId);
    }

    /// <summary>The depth of the tactical map over the battlefield's windows (a scenario's start sets it).</summary>
    constexpr int32_t TacticalMapDepth = 0x50;
    /// <summary>The interface samples of a zoom in and a zoom out (the view's, and the minimap's).</summary>
    constexpr int32_t ZoomInSample = 0x44;
    constexpr int32_t ZoomOutSample = 0x45;

    /// <summary>
    /// The strike types <see cref="MCTacticalInterface::CallStrike"/> takes (artillery object type numbers), each with
    /// the <c>CallArtillery</c> strike type for team 0 and team 1.
    /// </summary>
    struct MCStrikeTypeEntry
    {
        int32_t ObjectType = 0;
        std::array<int32_t, 2> StrikeType{};
    };

    constexpr auto StrikeTypes = std::to_array<MCStrikeTypeEntry>({
        {0xf9, {0, 4}},
        {0xf8, {1, 5}},
        {0xfa, {2, 6}},
        {0x1fc, {0, 4}},
        {0x1fb, {1, 5}},
        {0x1fd, {2, 6}},
        {0x204, {3, 7}},
    });

    /// <summary>Each live unit of the force, in its order (the bar's).</summary>
    template <typename Visit> void ForEachLiveBarMover(const MCBattleModel& battle, Visit visit)
    {
        for (const std::shared_ptr<MCForceUnit>& unit : battle.Force)
        {
            const auto mover = std::static_pointer_cast<MCMover>(LockObject(unit->Mover));

            if (mover != nullptr && mover->IsDisabled() == 0)
            {
                visit(*mover);
            }
        }
    }
}

auto TacticalInterface() -> std::shared_ptr<MCTacticalInterface>
{
    return MCGameContext::Current().TacticalInterface();
}

int GInterfaceStyle = std::to_underlying(MCInterfaceStyle::Classic);

auto InterfaceStyle() -> MCInterfaceStyle
{
    return GInterfaceStyle == std::to_underlying(MCInterfaceStyle::Modern) ? MCInterfaceStyle::Modern
                                                                           : MCInterfaceStyle::Classic;
}

auto BattleOpen() -> bool
{
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    return iface != nullptr && iface->Battle().IsOpen();
}

auto UpdateMouseStateCallback() -> void
{
    TacticalInterface()->FollowStyleSetting();
    TacticalInterface()->RevealObjectivesOffMap();

    if (Turn > 1)
    {
        MCFrameLog::Scope part("logic.mouseState");
        TacticalInterface()->UpdateMouseState(std::nullopt);
    }

    // Port-only (Redux HD): a click the touchpad dropped with a key held, said once (iface/MCTouchpadNotice.h).
    MCTouchpadNotice::Tend();
}

MCTacticalInterface::MCTacticalInterface() : _Battle(std::make_unique<MCBattleModel>())
{
}

MCTacticalInterface::~MCTacticalInterface()
{
    // As the original's destroy: the bar, the parser, then the tags.
    CloseGuiObject(MechBar);
    CommandParser.reset();

    for (const MCGuiHandle<MCFloatHelp>& tag : FloatingTags)
    {
        CloseGuiObject(tag);
    }

    CloseGuiObject(_SupportAim);

    if (_ScrollCallback != nullptr && HasGuiSystem())
    {
        GuiSystem().RemoveCallback(*_ScrollCallback);
    }
}

auto MCTacticalInterface::MakeMechBar() -> void
{
    MechBar = ScreenWindow()->CreateChild<MCMechBar>(
        [this](MCMechBar& bar)
        {
            MechBar = bar.WeakAs<MCMechBar>();
            bar.Init(0, 0, 1, 1, {});
            bar.Resize(0x280, 0x3d);
            bar.ShowGuiWindow(false);
        });
    MechBar->MoveTo(0, GuiSystem().Height() - MechBar->Height() - 1, false);
    MechBar->SetDepth(0x4b);
}

auto MCTacticalInterface::SetStyle(MCInterfaceStyle style) -> void
{
    if (style == _Style)
    {
        return;
    }

    _Style = style;

    if (style == MCInterfaceStyle::Classic)
    {
        DropModern();
        MakeClassic();
    }
    else
    {
        DropClassic();
        MakeModern();
    }
}

auto MCTacticalInterface::RemakeStyle() -> void
{
    if (_Style == MCInterfaceStyle::Classic)
    {
        DropClassic();
        MakeClassic();
    }
}

auto MCTacticalInterface::MakeModern() -> void
{
    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();

    if (_Style != MCInterfaceStyle::Modern || !BattleOpen() || !menus.has_value() || _Deck != nullptr)
    {
        return;
    }

    menus->get().SetDeckFits(true);
    _Deck = menus->get().Deck().CreateChild<MCBattleDeck>([](MCBattleDeck&) {});

    if (const std::expected<void, std::string> opened = _Deck->Open(); !opened.has_value())
    {
        Assert(false, 0, std::format("the battle's deck could not be made: {}", opened.error()).c_str());
    }

    // Its letters, before its first frame: in the load, play's first frames and its pages' first shows draw in them.
    _Deck->MakeLetters();
    MakeDeckPictures();
}

auto MCTacticalInterface::MakeDeckPictures() const -> void
{
    // Port-only (SPEC-first-use.md): the deck's pictures, those its model puts in too (the bar's glyphs, the force's
    // faces), read and made now, in the load or the switch to MODERN, not in a frame of play.
    if (const std::shared_ptr<MCBattleDeck> deck = _Deck.Lock(); deck != nullptr)
    {
        deck->ReadLaterPictures();
        deck->FinishPictures();
    }
}

auto MCTacticalInterface::DropModern() -> void
{
    // A pilot's video plays in MODERN's deck: it ends with it (the pilot's voice goes on).
    if (const std::shared_ptr<MCBattleDeck> deck = _Deck.Lock(); deck != nullptr)
    {
        deck->Close();
        _Battle->Speaker.reset();
    }

    _Deck = {};

    // The layer at the mission's unit again: in CLASSIC it holds only what co-op shows over the battle.
    if (const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running(); menus.has_value())
    {
        menus->get().SetDeckFits(false);
    }
}

auto MCTacticalInterface::DeckPlaysRadio() const -> bool
{
    return _Deck != nullptr;
}

auto MCTacticalInterface::PlayRadio(const std::shared_ptr<MCMechWarrior>& pilot, std::unique_ptr<MCSmackTag> movie,
                                    std::shared_ptr<const MCHdMovieHold> held) -> void
{
    const std::shared_ptr<MCBattleDeck> deck = _Deck.Lock();

    if (deck == nullptr || pilot == nullptr)
    {
        return;
    }

    _Battle->Speaker = pilot;
    deck->PlayRadio(std::move(movie), std::move(held));
}

auto MCTacticalInterface::EndRadio() -> void
{
    if (const std::shared_ptr<MCBattleDeck> deck = _Deck.Lock(); deck != nullptr)
    {
        deck->EndRadio();
        _Battle->Speaker.reset();
    }
}

auto MCTacticalInterface::DeckHasMouse() const -> bool
{
    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
    return _Deck != nullptr && menus.has_value() && menus->get().Deck().MouseOver();
}

auto MCTacticalInterface::ZoomMinimap(bool in) const -> void
{
    MCMinimap& minimap = _Battle->Minimap();

    if (in ? minimap.ZoomIn() : minimap.ZoomOut())
    {
        SoundSystem()->PlayInterfaceSample(in ? ZoomInSample : ZoomOutSample);
    }
}

auto MCTacticalInterface::ToggleLights() const -> void
{
    if (CommandParser != nullptr)
    {
        MCNightLights::Toggle(CommandParser->SubjectMovers());
    }
}

auto MCTacticalInterface::FollowStyleSetting() -> void
{
    if (const MCInterfaceStyle picked = InterfaceStyle(); picked != _StylePicked)
    {
        _StylePicked = picked;
        SetStyle(picked);
    }
}

auto MCTacticalInterface::MakeClassic() -> void
{
    MakeMechBar();

    if (!BattleOpen())
    {
        return;
    }

    // The cards in the force's order, then the reserve's, as the scenario's start made them, then the lance icons.
    const std::shared_ptr<MCMechBar> bar = MechBar.Lock();

    for (const std::shared_ptr<MCForceUnit>& unit : _Battle->Force)
    {
        if (const MCGuiHandle<MCFriendlyMechIcon> button = bar->AddButton(
                [&unit](MCFriendlyMechIcon& icon)
                {
                    StartCard(icon, unit);
                    icon.ShowGuiWindow(unit->Active);
                });
            button != nullptr)
        {
            button->SetEventRoutine(MechIconHandleEvent);
        }
    }

    for (const std::shared_ptr<MCForceUnit>& unit : _Battle->Reserve)
    {
        bar->AddReserveIcon(
            [&unit](MCFriendlyMechIcon& icon)
            {
                StartCard(icon, unit);
                icon.ShowGuiWindow(unit->Active);
            });
    }

    bar->ShowGuiWindow(true);
    bar->InitLances();

    // The map, then what it shows from the model: the salvage, the DATA unit (its chat window reads the chat itself).
    const std::expected<void, std::string> made = Terrain()->MakeTacticalMap();
    Assert(made.has_value(), 0, "the interface style's switch could not make the tactical map");
    const std::shared_ptr<MCTacticalMap> map = ::TacticalMap();
    map->SetDepth(TacticalMapDepth);
    map->ShowGuiWindow(true);
    // The map's own making let go of them.
    MakeOwnPartDiagrams();

    if (_Battle->ChatUnread)
    {
        map->BlinkChatTab();
    }

    map->RefreshSalvageList();

    if (const std::shared_ptr<MCGameObject> data = _Battle->DataObject.lock(); data != nullptr)
    {
        map->SetID(data->PartId);
    }

    map->RefreshPage();
}

auto MCTacticalInterface::DropClassic() -> void
{
    // A pilot's movie plays in CLASSIC's map: it ends with it (the pilot's voice goes on).
    if (const std::shared_ptr<MCSoundSystem> sound = SoundSystem();
        sound != nullptr && sound->CurrentMessage != nullptr && !_Battle->Speaker.expired())
    {
        sound->CurrentMessage->CloseMovie();
    }

    _Battle->Speaker.reset();
    CloseGuiObject(MechBar);

    if (const std::shared_ptr<MCTerrain> terrain = Terrain(); terrain != nullptr)
    {
        terrain->DropTacticalMap();
    }
}

auto MCTacticalInterface::Init() -> int32_t
{
    ReleaseHeldKeys();

    // Port-only (Redux HD): the player's style, PREFS being read by now.
    _Style = InterfaceStyle();
    _StylePicked = _Style;

    // The mech bar, along the bottom of the screen: 1998's, CLASSIC's only.
    if (_Style == MCInterfaceStyle::Classic)
    {
        MakeMechBar();
    }

    // iface.fit's parameters.
    MCFitIniFile ifaceFile;

    if (const int32_t result = ifaceFile.Open(GamePath(InterfacePath, "iface", ".fit")); result != 0)
    {
        return result;
    }

    if (const int32_t result = ifaceFile.SeekBlock("Parameters"); result != 0)
    {
        return result;
    }

    DragDistance = ifaceFile.Read<int16_t>("Drag Distance").value_or(SystemDragWidth);
    ScrollSpeed = ifaceFile.Read<int16_t>("Scroll Speed").value_or(ScrollSpeed);
    TacScrollSpeed = ifaceFile.Read<int16_t>("Tac Scroll Speed").value_or(TacScrollSpeed);
    ScrollStart = ifaceFile.Read<int16_t>("Scroll Start").value_or(ScrollStart);
    ShuffleFrames = ifaceFile.Read<int16_t>("Shuffle Frames").value_or(0xf);
    ifaceFile.Close();

    // The floating tags.
    for (MCGuiHandle<MCFloatHelp>& tag : FloatingTags)
    {
        tag = ScreenWindow()->CreateChild<MCFloatHelp>(
            [&tag](MCFloatHelp& made)
            {
                tag = made.WeakAs<MCFloatHelp>();
                Assert(made.Init(0, 0, 10, 10, {}) == 0, 0, "Error initializing floating tags");
                made.SetBackColor(0xf4);
            });
        tag->SetDepth(0x28);
        tag->ShowGuiWindow(false);
    }

    MakeSupportAim();

    // The default key bindings. Port: the player's (MCKeyBindings), which are the defaults unless the CONTROLS screen
    // changed them.
    Keys = MCKeyBindings::Player();

    RotateKey = 0x38;
    SelectedEnemy.reset();
    CursorOffset = 0;
    ForcingOrder = false;
    ForcedOrder = MCForcedOrder::None;
    return 0;
}

auto MCTacticalInterface::HandleEvent(MCGuiEvent& event) -> void
{
    // Mission messages and keys.
    switch (event.Type)
    {
        case 0x1404:
        {
            if (Scenario() != nullptr)
            {
                Scenario()->CreatePartObject(event.Data);
            }

            return;
        }
        case 0x1403:
        {
            if (Scenario() != nullptr)
            {
                Scenario()->DestroyPartObject(event.Data);
            }

            return;
        }
        case 0x1402:
        {
            RemoveMech(event.Data);
            return;
        }
        case 9:
        {
            HandleKeyDown(event);
            return;
        }
        case 8:
        {
            HandleKeyUp(event);
            return;
        }
        default:
        {
            if (event.Type > 8)
            {
                return;
            }

            HandleMouse(event);
            return;
        }
    }
}

auto MCTacticalInterface::ZoomIn(float factor, bool sound) -> void
{
    // Port: the view shows fewer lines of the world (the original switched the camera to scale 100); the tactical
    // map's zoom button follows.
    if (Eye() == nullptr || Eye()->View() == nullptr || !MCViewZooms())
    {
        return;
    }

    if (Eye()->View()->ZoomBy(1.0f / factor))
    {
        if (sound)
        {
            SoundSystem()->PlayInterfaceSample(ZoomInSample);
        }

        Eye()->ForceUpdate = true;
        MCTerrain::ForceRedraw = true;
    }
}

auto MCTacticalInterface::ZoomOut(float factor, bool sound) -> void
{
    // Port: the view shows more lines of the world (the original switched the camera to scale 1); the tactical map's
    // zoom button follows.
    if (Eye() == nullptr || Eye()->View() == nullptr || !MCViewZooms())
    {
        return;
    }

    if (Eye()->View()->ZoomBy(factor))
    {
        if (sound)
        {
            SoundSystem()->PlayInterfaceSample(ZoomOutSample);
        }

        Eye()->ForceUpdate = true;
        MCTerrain::ForceRedraw = true;
    }
}

auto MCTacticalInterface::SetMode(MCInterfaceMode mode) -> void
{
    _Battle->Mode = mode;
    _Battle->OneShot = false;
}

auto MCTacticalInterface::SetOneShotMode(MCInterfaceMode mode) -> void
{
    _Battle->Mode = mode;
    _Battle->OneShot = true;
}

auto MCTacticalInterface::CurrentMode() const -> MCInterfaceMode
{
    return _Battle->Mode;
}

auto MCTacticalInterface::StartScenario() -> void
{
    CommandParser = std::make_unique<MCCommandParser>(*this);
    MouseTarget = MCMouseTarget::NotYetUpdated;
    MouseObject.reset();
    SetMode(MCInterfaceMode::None);
    UpdateInterface();

    if (MainHolder() != nullptr)
    {
        MainHolder()->ShowGuiWindow(true);
    }

    if (_ScrollCallback == nullptr)
    {
        _ScrollCallback = std::make_shared<MCGuiCallback>();
        _ScrollCallback->SetExec(ScrollScreen);
        GuiSystem().AddCallback(_ScrollCallback);
    }

    SelectedEnemy.reset();

    if (const std::shared_ptr<MCTacticalMap> map = ::TacticalMap(); map != nullptr)
    {
        map->SetDepth(TacticalMapDepth);
    }

    // DATA on the force's first unit (the bar's first card).
    if (!_Battle->Force.empty())
    {
        SetDataUnit(_Battle->Force.front()->PartId);
    }

    if (const std::shared_ptr<MCMechBar> bar = MechBar.Lock(); bar != nullptr)
    {
        bar->ShowGuiWindow(true);
        bar->InitLances();
    }

    // The new lance icons start unlinked, whatever the mission file's groups (the battle model keeps their links).
    _Battle->UnlinkLances();

    // CLASSIC's DATA page's diagrams (MODERN's schematic is MakeDeckPictures'; a switch to CLASSIC makes them then).
    if (_Style == MCInterfaceStyle::Classic)
    {
        MakeOwnPartDiagrams();
    }

    MakeDeckPictures();

    // The battle's screens' letters again at the unit play starts at: MODERN's deck is made with the map, before the
    // load's last change of it.
    if (const std::shared_ptr<MCBattleDeck> deck = _Deck.Lock(); deck != nullptr)
    {
        deck->MakeLetters();
    }

    DragTarget.reset();
    ForcingOrder = false;
    RangeRingsHeld = false;
    RangeRingsOn = false;
    TakePlayerKeys();
}

auto MCTacticalInterface::MakeOwnPartDiagrams() const -> void
{
    // Port-only: the player's units' part diagrams made ahead as line art, for the DATA page.
    std::vector<int32_t> ownUnits;

    for (const std::shared_ptr<MCForceUnit>& unit : _Battle->Force)
    {
        ownUnits.push_back(unit->PartId);
    }

    MCTacticalMap::MakePartDiagramsAhead(ownUnits);
}

auto MCTacticalInterface::TakePlayerKeys() -> void
{
    // Port: the player's key bindings as they are now (the CONTROLS screen may have changed them since Init).
    Keys = MCKeyBindings::Player();

    // The salvage page's key (alt+S by default) becomes alt+C, the chat page, in a match. Port: unless the player gave
    // it another key; a co-op mission has both pages, alt+C still opening CHAT (HandleKeyDown's CoopChatPageKey).
    uint32_t& salvageKey = Keys[static_cast<size_t>(MCKeyCommand::SalvagePage)];

    if (salvageKey == MCKeyBindings::Defaults()[static_cast<size_t>(MCKeyCommand::SalvagePage)])
    {
        MCKeyBindings::BindKey(salvageKey, MCBattleModel::HasSalvagePage() ? 0x1f : 0x2e, 0);
    }

    // Port-only (Redux HD): range rings toggled on that no press can hide now, another setting accepted or their key
    // cleared: off, and off when TOGGLE is accepted again. (Preferences shows a setting as it's tried; CANCEL leaves them.)
    if (GRangeRings != RangeRingsToggle || Key(MCKeyCommand::RangeRings) == MCKeyBindings::NoKey)
    {
        RangeRingsOn = false;
    }
}

auto MCTacticalInterface::EndScenario() -> void
{
    ClearMechSelection();
    _HighlightedObject.reset();
    CommandParser.reset();

    if (const std::shared_ptr<MCMechBar> bar = MechBar.Lock(); bar != nullptr)
    {
        bar->CleanUp();
        bar->ShowGuiWindow(false);
    }

    HideTags();

    // Port-only (Redux HD): a support holding the mouse lets it go with the battle (1998's button did as it went).
    if (HoldsSupport(_AimedSupport))
    {
        GuiSystem().Release();
    }

    if (MainHolder() != nullptr)
    {
        MainHolder()->ShowGuiWindow(false);
    }

    GuiSystem().RemoveCallback(*_ScrollCallback);
    _ScrollCallback.reset();
    _Battle->Clear();
}

auto MCTacticalInterface::AddMech(int32_t partId, int32_t lance, bool active, bool onBar) -> void
{
    // Port-only (Redux HD): the card's unit, the battle model's, set as the card's own fields were.
    const std::shared_ptr<MCForceUnit> unit = MCBattleModel::MakeUnit(partId);
    const auto setUp = [&](MCFriendlyMechIcon& icon)
    {
        StartCard(icon, unit);
        unit->Active = active;
        icon.ShowGuiWindow(active);
        unit->Lance = onBar ? lance : NoLance;
    };

    const std::shared_ptr<MCMechBar> bar = MechBar.Lock();

    // With no mech bar (a style with no cards of 1998's), the unit as its card would have set it.
    const auto noCard = [&]
    {
        MCBattleModel::FindMover(*unit);
        unit->Active = active;
        unit->Lance = onBar ? lance : NoLance;
    };

    if (!onBar)
    {
        if (bar != nullptr)
        {
            bar->AddReserveIcon(setUp);
        }
        else
        {
            noCard();
        }

        _Battle->Reserve.push_back(unit);
        return;
    }

    // Port: a full force takes no unit (the original's bar made an icon and deleted it).
    static_assert(MCBattleModel::MaxForce == MCMechBar::MaxButtons);

    if (bar == nullptr)
    {
        if (_Battle->Force.size() < MCBattleModel::MaxForce)
        {
            noCard();
            _Battle->Force.push_back(unit);
        }

        return;
    }

    if (const MCGuiHandle<MCFriendlyMechIcon> button = bar->AddButton(setUp); button != nullptr)
    {
        _Battle->Force.push_back(unit);
        bar->Draw();
        button->SetEventRoutine(MechIconHandleEvent);
    }
}

auto MCTacticalInterface::ActivateMech(int32_t partId) -> void
{
    const std::shared_ptr<MCForceUnit> unit = _Battle->FindUnit(partId);

    if (unit == nullptr)
    {
        return;
    }

    unit->Active = true;

    if (unit->Lance >= 0 && unit->Lance < static_cast<int32_t>(MCBattleModel::NumLances) &&
        IsSelected(*HomeCommander()->GetGroup(unit->Lance)) && !IsSelected(partId))
    {
        SelectMech(partId);
    }

    const std::shared_ptr<MCMechBar> bar = MechBar.Lock();
    const std::shared_ptr<MCFriendlyMechIcon> icon = bar != nullptr ? bar->GetButtonFromID(partId) : nullptr;

    if (icon == nullptr)
    {
        MCBattleModel::FindMover(*unit);
        return;
    }

    icon->ShowGuiWindow(true);
    icon->SetID(icon->PartId);
    bar->PlaceButtons(true);
}

auto MCTacticalInterface::ShowScriptLine(std::string_view text) -> void
{
    // The chat is a match's.
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr)
    {
        MCBattleNotice::Tell(MCWindows1252::Utf8Of(text));
        return;
    }

    game->Chat.AddLine(MCGuiChatWindow::NoticeLine(text), MCChatKind::Notice);
    NoteChatLine();
}

auto MCTacticalInterface::ShowPage(MCTacmapPage page) const -> void
{
    if (const std::shared_ptr<MCTacticalMap> map = TacticalMap(); map != nullptr)
    {
        map->HideMe(false);
        map->SetDisplayType(page);
        return;
    }

    _Battle->DeckHidden = false;
    _Battle->Page = page;
}

auto MCTacticalInterface::RevealObjectivesOffMap() const -> void
{
    if (const std::shared_ptr<MCTacticalMap> map = TacticalMap();
        map != nullptr && map->IsShowing() != 0 && _Battle->ShowsMapPage())
    {
        return;
    }

    _Battle->RevealObjectives();
}

auto MCTacticalInterface::NoteChatLine() -> void
{
    if (_Battle->DeckHidden || _Battle->Page != MCTacmapPage::Chat)
    {
        _Battle->ChatUnread = true;

        if (const std::shared_ptr<MCTacticalMap> map = TacticalMap(); map != nullptr)
        {
            map->BlinkChatTab();
        }
    }

    if (SoundSystem() != nullptr)
    {
        SoundSystem()->PlayInterfaceSample(0x11);
    }
}

auto MCTacticalInterface::AddSalvage(std::shared_ptr<MCGameObject> obj) -> int
{
    if (obj->ObjectClass != MCObjectClass::BattleMech && obj->ObjectClass != MCObjectClass::GroundVehicle &&
        obj->IsBuilding() == 0)
    {
        return 0;
    }

    // A mech whose status byte is 2 isn't salvage.
    if (static_cast<uint8_t>(obj->Status) == 2 && obj->ObjectClass == MCObjectClass::BattleMech)
    {
        return 0;
    }

    if (_Battle->Salvage.Contains(*obj))
    {
        return -1;
    }

    if (MultiPlayer() == nullptr && obj->IsBuilding() != 0)
    {
        SoundSystem()->PlayBettySample(2);
    }

    _Battle->Salvage.Add(obj);

    if (const std::shared_ptr<MCTacticalMap> map = TacticalMap(); map != nullptr)
    {
        map->AddSalvageString(*obj);
    }

    return -1;
}

auto MCTacticalInterface::RemoveSalvage(const MCGameObject& obj, int refresh) -> int
{
    if (!_Battle->Salvage.Remove(obj))
    {
        return 0;
    }

    if (const std::shared_ptr<MCTacticalMap> map = TacticalMap(); refresh != 0 && map != nullptr)
    {
        map->RefreshSalvageList();
    }

    return -1;
}

auto MCTacticalInterface::RemoveMech(int32_t partId) -> void
{
    // The original narrowed the part id to 16 bits for this check.
    if (IsOurs(static_cast<int16_t>(partId)))
    {
        const std::shared_ptr<MCForceUnit> unit = _Battle->FindUnit(partId);

        if (unit != nullptr)
        {
            // Port fix (Redux HD): a unit in no lance leads none. One handed over by a player who left (MCMechHandover)
            // is still the point of that player's lance, and its new player's game looked for a lance past the four.
            if (!unit->IsPoint || unit->Lance == NoLance)
            {
                // Drop it from the selection (OB-156 fixed) and tell the mover.
                std::erase(SelectedMovers, partId);

                if (ObjectList() != nullptr)
                {
                    if (std::shared_ptr<MCBaseObject> object = ObjectList()->FindObjectFromPart(partId);
                        object != nullptr)
                    {
                        MCObjectEvent deselect;
                        deselect.Init(0x1d);
                        object->HandleEvent(deselect);
                    }
                }
            }
            else
            {
                // The lance's point died: once no member is left standing, the lance goes from the selection.
                Assert(unit->Lance >= 0 && unit->Lance < static_cast<int32_t>(MCBattleModel::NumLances), partId,
                       " InterfaceObject.RemoveMech: NULL lanceIcon ");
                _Battle->SetLinked(unit->Lance, false);
                const std::shared_ptr<MCMoverGroup> group = HomeCommander()->GetGroup(unit->Lance);
                const bool anyStanding =
                    std::ranges::any_of(group->GetMovers(), [](const std::shared_ptr<MCMover>& member)
                                        { return member->IsDisabled() == 0; });

                if (!anyStanding)
                {
                    DeselectLance(group);
                    CommandParser->RemoveSubject(*group);
                }
            }
        }

        if (CommandParser != nullptr)
        {
            CommandParser->RemoveSubject(partId);
        }
    }

    if (const std::shared_ptr<MCGameObject> enemy = LockObject(SelectedEnemy);
        enemy != nullptr && enemy->PartId == partId)
    {
        SelectedEnemy.reset();
    }
}

auto MCTacticalInterface::PlaceCards() const -> void
{
    if (const std::shared_ptr<MCMechBar> bar = MechBar.Lock(); bar != nullptr)
    {
        bar->PlaceButtons(true);
    }
}

auto MCTacticalInterface::UpdateInterface() const -> void
{
    if (const std::shared_ptr<MCMechBar> bar = MechBar.Lock(); bar != nullptr)
    {
        bar->Draw();
    }
}

auto MCTacticalInterface::CallStrike(int32_t strikeType, std::optional<MCVector3D> position,
                                     std::shared_ptr<MCGameObject> target, bool forCommander, bool forClans,
                                     float delay) -> void
{
    const auto entry = std::ranges::find(StrikeTypes, strikeType, &MCStrikeTypeEntry::ObjectType);

    if (entry == StrikeTypes.end())
    {
        return;
    }

    MCVector3D location;

    if (position.has_value())
    {
        location = *position;
    }
    else
    {
        if (target == nullptr)
        {
            return;
        }

        location = target->GetPosition();
    }

    // Port-only (Redux HD): in co-op the script's own strike is the host's commander's, not always 0.
    int32_t commanderId = MCCoopIds::CommanderFromScript(0);
    std::shared_ptr<MCTeam> team = InnerSphereTeam();

    if (forCommander)
    {
        commanderId = HomeCommander()->GetId();
        team = HomeCommander()->GetTeam();
    }
    else if (forClans)
    {
        // Port-only (Redux HD; the workspace's SPEC-coop.md): a co-op mission's script's strike for its enemy is the
        // mission's commander 1's, the Clans' computer commander in the game (MCCoopIds).
        if (MultiPlayer() != nullptr && !MCCoopIds::InForce())
        {
            Fatal(0, " Iface.CallStrike: Need more info than clanStrike in MultiPlayer() ");
        }

        team = ClanTeam();
        commanderId = MCCoopIds::CommanderFromScript(1);
    }

    // Artillery and sensor strikes must be aimed at a point the team can see; the others can go anywhere.
    const int32_t artilleryType = entry->StrikeType[team->Id];
    const bool needsSight = artilleryType == 0 || artilleryType == 1 || artilleryType == 4 || artilleryType == 5;

    if (needsSight && team->LineOfSight(location) == 0)
    {
        SoundSystem()->PlayInterfaceSample(0x33);
        return;
    }

    const auto seconds = static_cast<int32_t>(delay);

    if (MultiPlayer() != nullptr && MultiPlayer()->IsServer == 0)
    {
        MultiPlayer()->SendPlayerArtillery(artilleryType, location, seconds);
        return;
    }

    CallArtillery(commanderId, artilleryType, location, seconds, 0);
}

auto MCTacticalInterface::CallUnitStrike(MCOptionalRef<MCGameObject> caller, int32_t strikeType,
                                         const MCVector3D& location, float delay) -> void
{
    const auto entry = std::ranges::find(StrikeTypes, strikeType, &MCStrikeTypeEntry::ObjectType);

    if (entry == StrikeTypes.end() || MultiPlayer()->IsServer == 0)
    {
        return;
    }

    constexpr int32_t SensorStrike = 2;
    const int32_t kind = entry->StrikeType[0];
    const std::shared_ptr<MCTeam> team = caller.has_value() ? caller->get().GetTeam() : nullptr;
    const int32_t commanderId = caller.has_value() ? caller->get().GetCommanderId() : -1;
    const auto seconds = static_cast<int32_t>(delay);

    // What no message carries to the other games is left undone on every game.
    if (team == nullptr || !GameMap().OnMap(location, 0) || !MCWorldStateChunk::CarriesStrikeSeconds(seconds))
    {
        SDL_Log("CallUnitStrike: strike %d with no side, off the map or at no delay it can have left undone",
                strikeType);
        return;
    }

    if (!MultiPlayer()->PlayersLacking(MCMatchFeature::UnitStrikes).empty())
    {
        SDL_Log("CallUnitStrike: strike %d left undone: a player's game is an earlier one", strikeType);
        return;
    }

    if (MCMatchPlays(kind < SensorStrike ? MCMatchRule::NoArtillery : MCMatchRule::NoProbes) ||
        (kind < SensorStrike && team->LineOfSight(location) == 0))
    {
        return;
    }

    MCVector3D ground = location;
    ground.Z = MCTerrain::GetTerrainElevation(ground);
    ::CallUnitStrike(commanderId, kind, ground, seconds);
}

auto MCTacticalInterface::HideTags() -> void
{
    for (const MCGuiHandle<MCFloatHelp>& tag : FloatingTags)
    {
        tag->ShowGuiWindow(false);
    }
}

auto MCTacticalInterface::SetUnit(int32_t groupId, std::span<const std::shared_ptr<MCMover>> movers,
                                  int32_t pointIndex) const -> void
{
    HomeCommander()->SetGroup(groupId, movers, pointIndex);

    if (MultiPlayer() != nullptr)
    {
        MultiPlayer()->SendPlayerMoverGroup(groupId, movers, pointIndex);
    }

    // Relink every icon to its lance and mark the points.
    for (const std::shared_ptr<MCForceUnit>& unit : _Battle->Force)
    {
        unit->Lance = NoLance;
    }

    for (int32_t lance = 0; lance < static_cast<int32_t>(MCMechBar::NumLances); lance++)
    {
        std::shared_ptr<MCMoverGroup> group = HomeCommander()->GetGroup(lance);

        for (const std::shared_ptr<MCMover>& member : group->GetMovers())
        {
            if (member != nullptr)
            {
                _Battle->FindUnit(member->PartId)->Lance = lance;
            }
        }

        if (std::shared_ptr<MCMover> point = group->GetPoint(); point != nullptr)
        {
            _Battle->FindUnit(point->PartId)->IsPoint = true;
        }

        // Original behaviour: marks lance groupId each time, not the lance just relinked.
        _Battle->SetLinked(groupId, true);
    }
}

auto MCTacticalInterface::SetPoint(int32_t partId, bool isPoint) const -> void
{
    if (const std::shared_ptr<MCForceUnit> unit = _Battle->FindUnit(partId); unit != nullptr)
    {
        unit->IsPoint = isPoint;
    }
}

auto MCTacticalInterface::GetMechIconFromID(int32_t partId) const -> std::shared_ptr<MCFriendlyMechIcon>
{
    const std::shared_ptr<MCMechBar> bar = MechBar.Lock();

    if (bar == nullptr)
    {
        return nullptr;
    }

    if (std::shared_ptr<MCFriendlyMechIcon> icon = bar->GetButtonFromID(partId); icon != nullptr)
    {
        return icon;
    }

    return bar->GetReserveIcon(partId);
}

auto MCTacticalInterface::Orders() const -> MCOrderSink&
{
    return _OrderSink != nullptr ? *_OrderSink : GameOrderSink();
}

auto MCTacticalInterface::TagMover(MCFloatHelp& tag, MCGameObject& mover) -> void
{
    std::string text =
        std::format("{}\n{}", mover.GetPilot()->Callsign, MCPrintfText(static_cast<MCMover&>(mover).GetIfaceName()));
    tag.HelpObject = mover.WeakAs<MCGameObject>();
    tag.SetBackColor(0);
    tag.TextColor = 0xb;
    tag.SetHelpText(text.data());
}

auto MCTacticalInterface::CheatHealAll() const -> void
{
    ForEachLiveBarMover(*_Battle,
                        [](MCMover& mover)
                        {
                            for (int32_t j = 0; j < mover.NumArmorLocations(); j++)
                            {
                                mover.Armor[j].CurArmor = static_cast<float>(mover.Armor[j].MaxArmor);
                            }

                            for (int32_t j = 0; j < mover.NumBodyLocations(); j++)
                            {
                                mover.BodyAt(j).CurInternalStructure =
                                    static_cast<float>(mover.BodyAt(j).MaxInternalStructure);
                            }

                            if (mover.ObjectClass == MCObjectClass::BattleMech)
                            {
                                static_cast<MCBattleMech&>(mover).CalcLegStatus();
                                static_cast<MCBattleMech&>(mover).CalcTorsoStatus();
                            }

                            const uint32_t firstWeapon = mover.NumOther;

                            for (uint32_t j = firstWeapon; j < firstWeapon + mover.NumWeapons; j++)
                            {
                                mover.Inventory[j].Disabled = 0;
                            }

                            for (int32_t j = 0; j < mover.NumAmmoTypes(); j++)
                            {
                                if (mover.AmmoTypeTotal[j].CurAmount != 9999)
                                {
                                    mover.AmmoTypeTotal[j].CurAmount = mover.AmmoTypeTotal[j].StartAmount;
                                }
                            }
                        });
}

auto MCTacticalInterface::CheatDeadEye() const -> void
{
    ForEachLiveBarMover(*_Battle,
                        [](MCMover& mover)
                        {
                            if (mover.GetPilot() != nullptr)
                            {
                                mover.GetPilot()->Skills[SkillGunnery] = 120;
                            }
                        });
}
