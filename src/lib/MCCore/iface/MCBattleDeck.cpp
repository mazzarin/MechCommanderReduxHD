#include "stdafx.h"
#include "iface/MCBattleDeck.h"
#include "camera/MCCamera.h"
#include "camera/MCMainWindow.h"
#include "camera/MCViewWindow.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCBattleModel.h"
#include "iface/MCMechIcon.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFatal.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCChatView.h"
#include "logistics/MCOperationVideo.h"
#include "mission/MCMission.h"
#include "mission/MCMissionResults.h"
#include "mission/MCNightLights.h"
#include "mission/MCResultsMenu.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "object/MCBattleMech.h"
#include "object/MCCommander.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCMoverParts.h"
#include "object/MCObjectList.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "platform/MCDisplay.h"
#include "platform/MCFrameLog.h"
#include "platform/MCInput.h"
#include "platform/MCSmacker.h"
#include "sound/MCSoundSystem.h"
#include "terrain/MCMinimap.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTacticalMapLayout.h"
#include "terrain/MCTerrain.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlModel.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <set>

namespace
{
    /// <summary>
    /// The palette's colour <paramref name="color"/> as the display shows it now (its brightness's steps in), as
    /// <c>#rrggbb</c>.
    /// </summary>
    std::string PaletteColour(uint8_t color)
    {
        std::array<MCVfxRgb, 1> entry{};

        if (const std::shared_ptr<MCDisplay> display = MCInput::Display(); display != nullptr)
        {
            display->GetPalette(color, entry);
        }

        return std::format("#{:02x}{:02x}{:02x}", entry[0].R, entry[0].G, entry[0].B);
    }

    /// <summary>The deck's document.</summary>
    constexpr const char* DeckDocument = "battle_deck.rml";
    /// <summary>The map's well's element, whose box the minimap fills.</summary>
    constexpr const char* MapWellId = "mapwell";

    /// <summary>The supports' glyphs, in MCBattleModel::SupportCommands' order.</summary>
    constexpr std::array<std::string_view, 4> SupportGlyphs = {"art/hud/hud_strike.png", "art/hud/hud_strike_big.png",
                                                               "art/hud/hud_probe.png", "art/hud/hud_drone.png"};
    /// <summary>The orders the bar sets, 1998's palette's order: the four ranges, guard, jump jets and full speed.</summary>
    constexpr std::array<MCInterfaceMode, 7> OrderModes = {MCInterfaceMode::AttackFromPosition,
                                                           MCInterfaceMode::AttackShortRange,
                                                           MCInterfaceMode::AttackMediumRange,
                                                           MCInterfaceMode::AttackLongRange,
                                                           MCInterfaceMode::Guard,
                                                           MCInterfaceMode::Jump,
                                                           MCInterfaceMode::Run};
    /// <summary>The ranges' letters and classes (C S M L), the first four orders'.</summary>
    constexpr std::array<std::string_view, 4> RangeLetters = {"C", "S", "M", "L"};
    constexpr std::array<std::string_view, 4> RangeClasses = {"c", "s", "m", "l"};
    /// <summary>The moves' glyphs (guard, jump jets, full speed), the orders after the ranges.</summary>
    constexpr std::array<std::string_view, 3> MoveGlyphs = {"art/hud/hud_guard.png", "art/hud/hud_jump.png",
                                                            "art/hud/hud_run.png"};
    /// <summary>The bar's buttons after the orders: the main view's zoom, then at night the lights.</summary>
    constexpr std::string_view ZoomGlyph = "art/hud/hud_zoom.png";
    constexpr std::string_view LightsGlyph = "art/hud/hud_lights.png";
    /// <summary>The marks battle_deck.rml draws in the model's rows: a range's reticle, the speaking pilot's radio.</summary>
    constexpr std::array<std::string_view, 3> RowMarks = {"art/hud/hud_range_reticle.png", "art/hud/hud_radio.png",
                                                          "art/hud/hud_map_arrow.png"};
    /// <summary>
    /// 1998's marks on a card out of the fight (the results' own drawings of them): the cross over a 'Mech destroyed or
    /// disabled (battle_deck.rcss); for the pilot's portrait, the parachute once they eject and the skull once they are
    /// killed (1998's card: art.pak's packets 4 and 3, MCFriendlyMechIcon).
    /// </summary>
    constexpr std::string_view LostMark = "art/lost.png";
    constexpr std::string_view EjectedMark = "art/ejected.png";
    constexpr std::string_view KilledMark = "art/killed.png";
    /// <summary>An ejected or killed pilot's portrait: the mark, whole, at the portrait's foot.</summary>
    constexpr std::string_view EjectedFace = "image(art/ejected.png contain center bottom)";
    constexpr std::string_view KilledFace = "image(art/killed.png contain center bottom)";
    /// <summary>A pilot's status once ejected and once killed (MCMechWarrior::Status).</summary>
    constexpr int32_t PilotEjected = 3;
    constexpr int32_t PilotDead = 4;

    /// <summary>
    /// The map's edges' arrows (1998's scroll buttons, mfdmb*00-03): each one's class (battle_deck.rcss's) and its step,
    /// in the scroll speed's steps, the way it points.
    /// </summary>
    struct MCEdgeStep
    {
        std::string_view Cls;
        int32_t Dx = 0;
        int32_t Dy = 0;
    };

    constexpr std::array<MCEdgeStep, 4> EdgeSteps = {{{.Cls = "edge up", .Dx = 0, .Dy = -1},
                                                      {.Cls = "edge right", .Dx = 1, .Dy = 0},
                                                      {.Cls = "edge down", .Dx = 0, .Dy = 1},
                                                      {.Cls = "edge left", .Dx = -1, .Dy = 0}}};
    /// <summary>An arrow held steps the map again after the scroll's start delay, then five times as often (1998's).</summary>
    constexpr int32_t EdgeRepeatDivisor = 5;
    constexpr int ZoomButton = static_cast<int>(OrderModes.size());
    constexpr int LightsButton = ZoomButton + 1;

    /// <summary>A page with a tab: its word, and battle_deck.rml's name for it.</summary>
    struct MCDeckPage
    {
        MCTacmapPage Page;
        std::string_view Word;
        std::string_view Name;
    };

    /// <summary>
    /// The pages with tabs, this battle having the last two or not (MCBattleModel's HasSalvagePage and HasChatPage).
    /// </summary>
    constexpr std::array<MCDeckPage, 4> DeckPages = {
        {{.Page = MCTacmapPage::Info, .Word = "Data", .Name = "data"},
         {.Page = MCTacmapPage::Mission, .Word = "Briefing", .Name = "briefing"},
         {.Page = MCTacmapPage::Salvage, .Word = "Salvage", .Name = "salvage"},
         {.Page = MCTacmapPage::Chat, .Word = "Chat", .Name = "chat"}}};

    bool HasPage(MCTacmapPage page)
    {
        return page == MCTacmapPage::Salvage ? MCBattleModel::HasSalvagePage()
               : page == MCTacmapPage::Chat  ? MCBattleModel::HasChatPage()
                                             : true;
    }

    /// <summary>1998's palette's sounds: a mode picked, a mode let go, the zoom toggled.</summary>
    constexpr int32_t ModePickedSample = 0x35;
    constexpr int32_t ModeDroppedSample = 0x34;
    constexpr int32_t ZoomSample = 0x2f;

    /// <summary>DATA's views, 1998's order (its DataDisplayMode's): their words, and battle_deck.rml's names.</summary>
    constexpr std::array<std::string_view, 3> ViewWords = {"Front", "Rear", "Payload"};
    constexpr std::array<std::string_view, 3> ViewNames = {"front", "rear", "payload"};
    constexpr int FrontView = 0;
    constexpr int RearView = 1;
    constexpr int PayloadView = 2;
    /// <summary>1998's DATA views' buttons' sound.</summary>
    constexpr int32_t ViewSample = 0x47;
    /// <summary>The schematic's grounds under its parts: the player's side's, another's (1998's).</summary>
    constexpr std::string_view OwnGround = "art:mfddwn01";
    constexpr std::string_view OtherGround = "art:mfddwn03";
    /// <summary>The schematic at three quarters of 1998's size, its scale in hundredths (MCRmlArt::DiagramSource's).</summary>
    constexpr float SchematicShare = 0.75f;
    constexpr float Hundredths = 100.0f;
    /// <summary>The effectiveness bar's ground (1998's black).</summary>
    constexpr uint8_t BarGround = 0x10;
    /// <summary>PAYLOAD's lines' colours as 1998 draws them: damaged or out, without ammo or under half.</summary>
    constexpr uint8_t PayloadLost = 0xef;
    constexpr uint8_t PayloadWorn = 0xf2;

    /// <summary>A PAYLOAD line's class (battle_deck.rcss's): a header's kind, else its state by 1998's colour.</summary>
    std::string PayloadClass(const MCTacticalMap::MCPayloadLine& line)
    {
        using MCKind = MCTacticalMap::MCPayloadLine::MCKind;

        if (line.Kind == MCKind::Range || line.Kind == MCKind::Equipment)
        {
            return line.Kind == MCKind::Range ? "range" : "equipment";
        }

        return line.Color == PayloadLost ? "bad" : line.Color == PayloadWorn ? "worn" : "ok";
    }

    /// <summary>The screen pixels <paramref name="mfd"/> MFD pixels take at <paramref name="scale"/> pixels an MFD pixel.</summary>
    int Pixels(float mfd, float scale)
    {
        return static_cast<int>(std::lround(mfd * scale));
    }

    /// <summary>RmlUi's right mouse button.</summary>
    constexpr int RightButton = 1;

    constexpr float WholePercent = 100.0f;
    /// <summary>A pilot's health as pips: six, one off for each wound.</summary>
    constexpr float HealthPips = 6.0f;
    constexpr int SecondsAMinute = 60;

    /// <summary>The model's value <paramref name="now"/> kept in <paramref name="kept"/>, the model told when it changed.</summary>
    /// <summary>A card's attribute naming its unit's part id (battle_deck.rml).</summary>
    constexpr const char* CardUnitAttribute = "unit";
    /// <summary>The CHAT page's line (battle_deck.rml).</summary>
    constexpr std::string_view ChatLineId = "chat-say";
    /// <summary>
    /// CHAT's lines, and the most of the match's talk they show, its last: the page is laid out whole for each.
    /// </summary>
    constexpr std::string_view ChatLinesId = "chat-lines";
    constexpr size_t MostChatLines = 50;
    /// <summary>The live picture the speaking pilot's video draws (MCRmlRecorder::LiveScheme; battle_deck.rcss's #video).</summary>
    constexpr std::string_view RadioSource = "live:radio";

    /// <summary>The radio's video picture from now on (none: nothing).</summary>
    void ShowRadioPicture(std::shared_ptr<const MCUiTexture> picture)
    {
        if (const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running(); menus.has_value())
        {
            menus->get().ShowLive(std::string(RadioSource), std::move(picture));
        }
    }

    template <typename T> void Keep(MCRmlModel& model, const char* name, T& kept, T now)
    {
        if (kept != now)
        {
            kept = std::move(now);
            model.Changed(name);
        }
    }

    float ConditionOf(MCMover& mover)
    {
        const float condition =
            mover.IsDisabled() != 0 || mover.GetPilot() == nullptr ? 0.0f : mover.GetTotalEffectiveness();
        return std::clamp(condition, 0.0f, 1.0f);
    }

    int HealthOf(const MCMechWarrior& warrior)
    {
        return static_cast<int>(std::clamp(std::round(HealthPips - warrior.Wounds), 0.0f, HealthPips));
    }

    /// <summary>
    /// A unit's outline coloured for its damage, as its card shows it (a vehicle shows none, nor any unit while the
    /// logistics' art isn't kept).
    /// </summary>
    std::string OutlineOf(MCMover& mover)
    {
        if (mover.ObjectClass != MCObjectClass::BattleMech || !MCRmlArt::DrawsUnits())
        {
            return std::string(MCCampaignScreen::NoPicture);
        }

        std::array<std::optional<int32_t>, MCMechIcon::MaxParts> states;

        for (size_t location = 0; location < states.size(); ++location)
        {
            states[location] = MCMechIcon::LocationState(mover, static_cast<int32_t>(location));
        }

        const auto& mech = static_cast<const MCBattleMech&>(mover);
        return MCCampaignMenu::Pictured(MCRmlArt::UnitSource(true, mech.NameIndex, states));
    }

    /// <summary>A unit as the whole drawing salvage shows (a vehicle shows none, nor any unit without the logistics' art).</summary>
    std::string WholeOf(MCMover& mover)
    {
        if (mover.ObjectClass != MCObjectClass::BattleMech || !MCRmlArt::DrawsUnits())
        {
            return std::string(MCCampaignScreen::NoPicture);
        }

        const auto& mech = static_cast<const MCBattleMech&>(mover);
        return MCCampaignMenu::Pictured(MCRmlArt::WholeUnitSource(true, mech.NameIndex));
    }

    /// <summary>
    /// A pilot's portrait as a decorator: 1998's parachute once they eject, its skull once they are killed, none without a
    /// pilot.
    /// </summary>
    std::string FaceOf(const std::shared_ptr<MCMechWarrior>& pilot)
    {
        if (pilot == nullptr)
        {
            return std::string(MCCampaignScreen::NoPicture);
        }

        switch (pilot->Status)
        {
            case PilotEjected:
                return std::string(EjectedFace);
            case PilotDead:
                return std::string(KilledFace);
            default:
                return MCCampaignMenu::Pictured(MCCampaignMenu::PilotSource(pilot->Picture));
        }
    }

    std::shared_ptr<MCMover> MoverOf(const MCForceUnit& unit)
    {
        const std::shared_ptr<MCBaseObject> object = unit.Mover.lock();
        return object != nullptr && IsMoverClass(object->ObjectClass) ? std::static_pointer_cast<MCMover>(object)
                                                                      : nullptr;
    }
}

auto MCDeckMinimap::Draw() -> void
{
    if (IsShowing() == 0 || !TacticalInterface()->Battle().HasMinimap())
    {
        return;
    }

    MCMinimap& minimap = TacticalInterface()->Battle().Minimap();
    minimap.SetSquare(Square());
    minimap.Draw(DisplayPort->Frame());
}

auto MCDeckMinimap::HandleEvent(MCGuiEvent& event) -> void
{
    if (event.Type == MCGuiEventType::LeftButtonDown)
    {
        _Dragging = true;
        GuiSystem().Grab(weak_from_this());
        return;
    }

    if (event.Type != MCGuiEventType::LeftButtonUp)
    {
        return;
    }

    GuiSystem().Release();

    if (!std::exchange(_Dragging, false))
    {
        return;
    }

    // A click on the map moves the active view there.
    if (const std::optional<MCVector3D> target = Target(event.X, event.Y); target.has_value())
    {
        const std::shared_ptr<MCCamera> camera = MainHolder()->GetActivePane()->GetCamera();
        camera->ChangeTarget(nullptr, false);
        camera->SetPosition(*target);
    }
}

auto MCDeckMinimap::Place(int32_t x, int32_t y, int32_t side) -> void
{
    if (X() != x || Y() != y)
    {
        MoveTo(x, y, false);
    }

    if (Width() != side || Height() != side)
    {
        Resize(side, side);
    }

    if (TacticalInterface()->Battle().HasMinimap())
    {
        TacticalInterface()->Battle().Minimap().SetSquare(Square());
    }
}

auto MCDeckMinimap::Square() -> MCMinimapSquare
{
    return MCMinimapSquare{.Left = 0, .Top = 0, .Side = Width()};
}

auto MCDeckMinimap::Target(int32_t x, int32_t y) -> std::optional<MCVector3D>
{
    if (IsShowing() == 0 || !PointInside(x, y) || !TacticalInterface()->Battle().HasMinimap())
    {
        return std::nullopt;
    }

    MCMinimap& minimap = TacticalInterface()->Battle().Minimap();
    minimap.SetSquare(Square());
    MCVector3D target(static_cast<float>(x - GlobalX()), static_cast<float>(y - GlobalY()), 0.0f);
    minimap.TacMapToWorld(target, true);
    return target;
}

MCBattleDeck::MCBattleDeck()
{
    SetDocument(DeckDocument);
}

MCBattleDeck::~MCBattleDeck() = default;

auto MCBattleDeck::MakeModels(Rml::Context& context) -> void
{
    _Model = std::make_unique<MCRmlModel>(context, "deck");
    MCRmlModel& model = *_Model;
    model.Declare<MCCard>(std::pair{"id", &MCCard::PartId}, std::pair{"cls", &MCCard::Cls},
                          std::pair{"name", &MCCard::Name}, std::pair{"outline", &MCCard::Outline},
                          std::pair{"face", &MCCard::Face}, std::pair{"shade", &MCCard::Shade},
                          std::pair{"condition", &MCCard::Condition}, std::pair{"health", &MCCard::Health},
                          std::pair{"radio", &MCCard::Radio});
    model.List("groups", _Groups, std::pair{"name", &MCGroup::Name}, std::pair{"picked", &MCGroup::Picked},
               std::pair{"units", &MCGroup::Units});
    model.List("supports", _Supports, std::pair{"index", &MCButton::Index}, std::pair{"cls", &MCButton::Cls},
               std::pair{"glyph", &MCButton::Glyph}, std::pair{"count", &MCButton::Count},
               std::pair{"letter", &MCButton::Letter});
    model.List("orders", _Orders, std::pair{"index", &MCButton::Index}, std::pair{"cls", &MCButton::Cls},
               std::pair{"glyph", &MCButton::Glyph}, std::pair{"count", &MCButton::Count},
               std::pair{"letter", &MCButton::Letter});
    model.List("tabs", _Tabs, std::pair{"index", &MCTab::Index}, std::pair{"cls", &MCTab::Cls},
               std::pair{"word", &MCTab::Word});
    model.List("edges", _Edges, std::pair{"index", &MCButton::Index}, std::pair{"cls", &MCButton::Cls});
    model.List("skills", _Skills, std::pair{"name", &MCSkill::Name}, std::pair{"fill", &MCSkill::Fill});
    model.List("objectives", _Objectives, std::pair{"cls", &MCObjective::Cls}, std::pair{"num", &MCObjective::Num},
               std::pair{"text", &MCObjective::Text}, std::pair{"state", &MCObjective::State});
    model.List("salvage", _Salvage, std::pair{"picture", &MCSalvageRow::Picture},
               std::pair{"name", &MCSalvageRow::Name}, std::pair{"note", &MCSalvageRow::Note});
    model.List("chat", _Chat, std::pair{"name", &MCChatLine::Name}, std::pair{"colour", &MCChatLine::Colour},
               std::pair{"text", &MCChatLine::Text}, std::pair{"team", &MCChatLine::Team});
    model.List("views", _Views, std::pair{"index", &MCTab::Index}, std::pair{"cls", &MCTab::Cls},
               std::pair{"word", &MCTab::Word});
    model.List("parts", _Parts, std::pair{"source", &MCDrawn::Source}, std::pair{"rect", &MCDrawn::Rect},
               std::pair{"x", &MCDrawn::X}, std::pair{"y", &MCDrawn::Y}, std::pair{"w", &MCDrawn::W},
               std::pair{"h", &MCDrawn::H}, std::pair{"colour", &MCDrawn::Colour});
    model.List("bars", _Bars, std::pair{"source", &MCDrawn::Source}, std::pair{"rect", &MCDrawn::Rect},
               std::pair{"x", &MCDrawn::X}, std::pair{"y", &MCDrawn::Y}, std::pair{"w", &MCDrawn::W},
               std::pair{"h", &MCDrawn::H}, std::pair{"colour", &MCDrawn::Colour});
    model.List("payload", _Payload, std::pair{"cls", &MCPayloadRow::Cls}, std::pair{"name", &MCPayloadRow::Name},
               std::pair{"amount", &MCPayloadRow::Amount});
    // The pictures' decorators start as none: an empty one is a syntax error to RmlUi.
    _DataFace = MCCampaignScreen::NoPicture;
    model.Value("clock", _Clock);
    model.Value("speaker", _Speaker);
    _ChatTeam = MultiPlayer() != nullptr && MultiPlayer()->Chat.ToTeam;
    model.Value("chatTeam", _ChatTeam);
    model.Value("page", _Page);
    model.Value("dataName", _DataName);
    model.Value("dataFace", _DataFace);
    model.Value("dataMech", _DataMech);
    model.Value("dataKind", _DataKind);
    model.Value("dataShade", _DataShade);
    model.Value("dataView", _DataView);
    model.Value("dataGround", _DataGround);
    model.Value("planWidth", _PlanWidth);
    model.Value("planHeight", _PlanHeight);
    model.Value("dataHealth", _DataHealth);
    _Pips.Bind(model);
    model.Value("dataFire", _DataFire);

    // A card: a click picks its unit (or gives it the order the mode holds), the right button puts the view on it.
    model.Event("card",
                [](const Rml::VariantList& arguments)
                {
                    if (arguments.size() < 2)
                    {
                        return;
                    }

                    MCTacticalInterface& iface = *TacticalInterface();
                    const int partId = arguments[0].Get<int>();
                    const std::shared_ptr<MCForceUnit> unit = iface.Battle().FindUnit(partId);
                    const std::shared_ptr<MCMover> mover = unit != nullptr ? MoverOf(*unit) : nullptr;

                    if (mover != nullptr)
                    {
                        iface.ClickUnit(partId, mover, arguments[1].Get<int>() != 0, [] {});
                    }
                });
    model.Event("cardPress",
                [](const Rml::VariantList& arguments)
                {
                    if (arguments.size() < 2 || arguments[1].Get<int>() != RightButton)
                    {
                        return;
                    }

                    MCTacticalInterface& iface = *TacticalInterface();

                    if (const std::shared_ptr<MCForceUnit> unit = iface.Battle().FindUnit(arguments[0].Get<int>());
                        unit != nullptr)
                    {
                        iface.FocusUnit(unit->Mover.lock());
                    }
                });
    // A support armed, or let go when it is.
    model.Event("support",
                [](const Rml::VariantList& arguments)
                {
                    if (!arguments.empty())
                    {
                        TacticalInterface()->ClickSupport(static_cast<size_t>(arguments[0].Get<int>()));
                    }
                });
    // An order: picked for the next order, let go when it is; the zoom toggled; the lights.
    model.Event("order",
                [](const Rml::VariantList& arguments)
                {
                    if (arguments.empty())
                    {
                        return;
                    }

                    MCTacticalInterface& iface = *TacticalInterface();
                    const int index = arguments[0].Get<int>();

                    if (index == ZoomButton)
                    {
                        SoundSystem()->PlayInterfaceSample(ZoomSample);
                        ::ToggleZoom();
                        return;
                    }

                    if (index == LightsButton)
                    {
                        iface.ToggleLights();
                        return;
                    }

                    if (index < 0 || std::cmp_greater_equal(index, OrderModes.size()))
                    {
                        return;
                    }

                    const MCInterfaceMode mode = OrderModes[static_cast<size_t>(index)];

                    if (iface.CurrentMode() == mode)
                    {
                        SoundSystem()->PlayInterfaceSample(ModeDroppedSample);
                        iface.SetMode(MCInterfaceMode::None);
                        return;
                    }

                    SoundSystem()->PlayInterfaceSample(ModePickedSample);
                    iface.SetOneShotMode(mode);
                });
    // A tab: its page opened, or closed when it is open.
    // The chat line's TEAM: to the team, or to all.
    model.Event("chatTeam",
                [this](const Rml::VariantList& /*args*/)
                {
                    _ChatTeam = !_ChatTeam;
                    _Model->Changed("chatTeam");

                    if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr)
                    {
                        game->Chat.ToTeam = _ChatTeam;
                    }
                });

    // A DATA view's button: FRONT, REAR or PAYLOAD shown, with 1998's click.
    model.Event("view",
                [this](const Rml::VariantList& arguments)
                {
                    const int view = arguments.empty() ? -1 : arguments[0].Get<int>();

                    if (view < 0 || std::cmp_greater_equal(view, ViewWords.size()) || view == _View)
                    {
                        return;
                    }

                    _View = view;
                    SoundSystem()->PlayInterfaceSample(ViewSample);
                });

    model.Event("tab",
                [](const Rml::VariantList& arguments)
                {
                    if (arguments.empty())
                    {
                        return;
                    }

                    const int index = arguments[0].Get<int>();

                    if (index < 0 || std::cmp_greater_equal(index, DeckPages.size()))
                    {
                        return;
                    }

                    MCTacticalInterface& iface = *TacticalInterface();
                    const MCTacmapPage page = DeckPages[static_cast<size_t>(index)].Page;
                    iface.ShowPage(iface.Battle().Page == page ? MCTacmapPage::Map : page);
                });
    // The map's zoom.
    // An edge's arrow pressed: the map steps that way at once, again while it's held; let go or left, it stops.
    model.Event("edge",
                [this](const Rml::VariantList& arguments)
                {
                    if (arguments.empty() || arguments[0].Get<int>() < 0 ||
                        std::cmp_greater_equal(arguments[0].Get<int>(), EdgeSteps.size()))
                    {
                        return;
                    }

                    const auto edge = static_cast<size_t>(arguments[0].Get<int>());
                    StepEdge(edge);
                    _HeldEdge = edge;
                    _NextEdgeStep =
                        std::chrono::steady_clock::now() + std::chrono::milliseconds(TacticalInterface()->ScrollStart);
                });
    model.Event("edgeUp", [this](const Rml::VariantList&) { _HeldEdge.reset(); });
    model.Event("zoom",
                [](const Rml::VariantList& arguments)
                {
                    if (arguments.empty() || !TacticalInterface()->Battle().HasMinimap())
                    {
                        return;
                    }

                    TacticalInterface()->ZoomMinimap(arguments[0].Get<int>() > 0);
                });
}

auto MCBattleDeck::OnFrame() -> void
{
    if (_Model == nullptr || TacticalInterface() == nullptr || !TacticalInterface()->Battle().IsOpen())
    {
        return;
    }

    MCFrameLog::Scope part("logic.deck");
    MCMinimap::StepBlink();
    Fill();
    PlaceMinimap();
    _Pips.Take(*_Model, Layer().Unit());

    // A card counts as its unit: the mouse coming onto one sets the cursor as over the unit (SPEC-menus.md, "The order
    // mode"), as 1998's cards do.
    if (_HeldEdge.has_value() && std::chrono::steady_clock::now() >= _NextEdgeStep)
    {
        StepEdge(*_HeldEdge);
        _NextEdgeStep = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(TacticalInterface()->ScrollStart / EdgeRepeatDivisor);
    }

    if (const int over = CardUnderMouse(); over != _OverCard)
    {
        _OverCard = over;
        const std::shared_ptr<MCForceUnit> unit = over != 0 ? TacticalInterface()->Battle().FindUnit(over) : nullptr;

        if (unit != nullptr)
        {
            TacticalInterface()->EnterCard(MoverOf(*unit));
        }
    }

    if (_Radio != nullptr && _Radio->Step())
    {
        ShowRadioPicture(_Radio->Picture());
    }

    // The chat line focused once its page shows (the page's data-if laid out since the CHAT key).
    if (const MCOptionalRef<Rml::Element> box = ElementById(std::string(ChatLineId));
        _FocusChat && box.has_value() && box->get().IsVisible(true))
    {
        box->get().Focus();
        _FocusChat = false;
    }
}

auto MCBattleDeck::CardUnderMouse() const -> int
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();

    if (!TacticalInterface()->DeckHasMouse() || !document.has_value() || document->get().GetContext() == nullptr)
    {
        return 0;
    }

    // The card is the element under the mouse or the one holding it that names its unit (battle_deck.rml's unit).
    for (Rml::Element* at = document->get().GetContext()->GetHoverElement(); at != nullptr; at = at->GetParentNode())
    {
        if (at->HasAttribute(CardUnitAttribute))
        {
            return at->GetAttribute<int>(CardUnitAttribute, 0);
        }
    }

    return 0;
}

auto MCBattleDeck::PlayRadio(std::unique_ptr<MCSmackTag> movie, std::shared_ptr<const MCHdMovieHold> held) -> void
{
    _Radio = MCOperationVideo::Over(std::move(movie), std::move(held));
    ShowRadioPicture(nullptr);
}

auto MCBattleDeck::EndRadio() -> void
{
    _Radio.reset();
    ShowRadioPicture(nullptr);
}

auto MCBattleDeck::RadioShown() const -> bool
{
    return _Radio != nullptr && _Radio->Picture() != nullptr;
}

auto MCBattleDeck::FocusChat() -> void
{
    _FocusChat = true;
}

auto MCBattleDeck::OnLoaded(Rml::ElementDocument& /*document*/) -> void
{
    // ENTER says the line (to the team with TEAM on), as 1998's box did, and gives the keys back to the battle.
    OnChatLine(std::string(ChatLineId),
               [this](const std::string& line)
               {
                   MCChatView::Say(line, _ChatTeam);

                   if (const MCOptionalRef<Rml::Element> box = ElementById(std::string(ChatLineId)); box.has_value())
                   {
                       box->get().Blur();
                   }

                   return true;
               });
}

auto MCBattleDeck::LaterPictures() const -> std::vector<std::string>
{
    std::vector<std::string> sources;
    const auto add = [&sources](std::span<const std::string_view> some)
    { std::ranges::transform(some, std::back_inserter(sources), [](std::string_view s) { return std::string(s); }); };
    add(SupportGlyphs);
    add(MoveGlyphs);
    add(std::array{ZoomGlyph, LightsGlyph});
    add(RowMarks);
    add(std::array{LostMark, EjectedMark, KilledMark});
    add(std::array{OwnGround, OtherGround});

    // Port-only (SPEC-first-use.md): DATA's schematics, every unit's on the map, made in the load or the switch to
    // MODERN (one picture a part diagram file), not as a unit is shown.
    std::set<std::string> diagrams;
    const std::shared_ptr<MCObjectQueue> objects = ObjectList();
    const std::vector<std::shared_ptr<MCObjectList>> lists =
        objects != nullptr ? objects->Lists() : std::vector<std::shared_ptr<MCObjectList>>{};

    for (const std::shared_ptr<MCObjectList>& list : lists)
    {
        if (list == nullptr || list->IsTerrainList())
        {
            continue;
        }

        for (const std::shared_ptr<MCBaseObject>& object : *list)
        {
            if (object != nullptr && IsMoverClass(object->ObjectClass))
            {
                if (std::string diagram = DiagramOf(static_cast<MCMover&>(*object)); !diagram.empty())
                {
                    diagrams.insert(std::move(diagram));
                }
            }
        }
    }

    sources.insert(sources.end(), diagrams.begin(), diagrams.end());

    for (const std::shared_ptr<MCForceUnit>& unit : TacticalInterface()->Battle().Force)
    {
        const std::shared_ptr<MCMover> mover = MoverOf(*unit);

        const std::shared_ptr<MCMechWarrior> pilot = mover != nullptr ? mover->GetPilot() : nullptr;

        if (std::string face = pilot != nullptr ? MCCampaignMenu::PilotSource(pilot->Picture) : std::string();
            !face.empty())
        {
            sources.push_back(std::move(face));
        }
    }

    return sources;
}

auto MCBattleDeck::MapTarget(int32_t x, int32_t y) const -> std::optional<MCVector3D>
{
    const std::shared_ptr<MCDeckMinimap> minimap = _Minimap.Lock();
    return minimap != nullptr ? minimap->Target(x, y) : std::nullopt;
}

auto MCBattleDeck::OnDestroy() -> void
{
    EndRadio();
    CloseGuiObject(_Minimap);
    _Model.reset();
    MCRmlScreen::OnDestroy();
}

auto MCBattleDeck::Fill() -> void
{
    // The pilot on the radio, named under their video while it plays.
    const std::shared_ptr<MCMechWarrior> speaker = TacticalInterface()->Battle().Speaker.lock();
    Keep(*_Model, "speaker", _Speaker, speaker != nullptr && _Radio != nullptr ? speaker->Callsign : std::string());
    FillCards();
    FillBar();
    FillPages();
    FillEdges();
}

auto MCBattleDeck::FillEdges() -> void
{
    MCTacticalInterface& iface = *TacticalInterface();
    std::vector<MCButton> edges;

    if (iface.Battle().HasMinimap())
    {
        const MCMinimap& minimap = iface.Battle().Minimap();
        const int32_t speed = iface.TacScrollSpeed;

        for (size_t e = 0; e < EdgeSteps.size(); ++e)
        {
            if (minimap.CanScroll(EdgeSteps[e].Dx * speed, EdgeSteps[e].Dy * speed))
            {
                edges.push_back(MCButton{.Index = static_cast<int>(e), .Cls = std::string(EdgeSteps[e].Cls)});
            }
        }
    }

    // An arrow gone (the map's end reached) is let go.
    if (_HeldEdge.has_value() &&
        std::ranges::none_of(edges, [this](const MCButton& edge) { return std::cmp_equal(edge.Index, *_HeldEdge); }))
    {
        _HeldEdge.reset();
    }

    Keep(*_Model, "edges", _Edges, std::move(edges));
}

auto MCBattleDeck::StepEdge(size_t edge) -> void
{
    MCTacticalInterface& iface = *TacticalInterface();

    if (iface.Battle().HasMinimap() && edge < EdgeSteps.size())
    {
        const int32_t speed = iface.TacScrollSpeed;
        iface.Battle().Minimap().ScrollMap(EdgeSteps[edge].Dx * speed, EdgeSteps[edge].Dy * speed);
    }
}

auto MCBattleDeck::FillCards() -> void
{
    MCTacticalInterface& iface = *TacticalInterface();
    const std::vector<int32_t>& picked = iface.SelectedMovers;
    const std::shared_ptr<MCMechWarrior> speaker = iface.Battle().Speaker.lock();
    std::vector<MCGroup> groups;

    // By lance, each lance's units in the force's order; a unit in no lance after them.
    for (int32_t lance = 0; lance <= static_cast<int32_t>(MCBattleModel::NumLances); ++lance)
    {
        const bool inNone = lance == static_cast<int32_t>(MCBattleModel::NumLances);
        MCGroup group{.Name = inNone ? std::string() : std::format("F{}", lance + 1)};

        for (const std::shared_ptr<MCForceUnit>& unit : iface.Battle().Force)
        {
            const std::shared_ptr<MCMover> mover = MoverOf(*unit);

            if (!unit->Active || mover == nullptr || (inNone ? unit->Lance != NoLance : unit->Lance != lance))
            {
                continue;
            }

            const std::shared_ptr<MCMechWarrior> pilot = mover->GetPilot();
            const bool isPicked = std::ranges::contains(picked, unit->PartId);
            const float condition = ConditionOf(*mover);
            const bool off = mover->IsDisabled() != 0;
            group.Picked = group.Picked || isPicked;
            group.Units.push_back(
                MCCard{.PartId = unit->PartId,
                       .Cls = std::string("unit") + (isPicked ? " picked" : "") + (off ? " off" : ""),
                       .Name = pilot != nullptr ? pilot->Callsign : std::string(mover->GetIfaceName()),
                       .Outline = OutlineOf(*mover),
                       .Face = FaceOf(pilot),
                       .Shade = MCCampaignMenu::ConditionShade(condition),
                       .Condition = static_cast<int>(std::lround(condition * WholePercent)),
                       .Health = pilot != nullptr ? HealthOf(*pilot) : 0,
                       .Radio = pilot != nullptr && pilot == speaker});
        }

        if (!group.Units.empty())
        {
            groups.push_back(std::move(group));
        }
    }

    Keep(*_Model, "groups", _Groups, std::move(groups));
}

auto MCBattleDeck::FillBar() -> void
{
    MCTacticalInterface& iface = *TacticalInterface();
    std::vector<MCButton> supports;

    for (size_t s = 0; s < MCBattleModel::SupportCommands.size(); ++s)
    {
        const int32_t commandId = MCBattleModel::SupportCommands[s];
        const int32_t left = MCBattleModel::StrikesLeft(commandId).value_or(0);
        supports.push_back(MCButton{.Index = static_cast<int>(s),
                                    .Cls = std::string("support") + (iface.Battle().IsArmed(commandId) ? " on" : "") +
                                           (left <= 0 ? " off" : ""),
                                    .Glyph = std::string(SupportGlyphs[s]),
                                    .Count = std::to_string(std::max(left, 0))});
    }

    Keep(*_Model, "supports", _Supports, std::move(supports));

    // The orders dim while no unit is picked; jump jets while the picked can't jump.
    const bool anyPicked = !iface.SelectedMovers.empty();
    const MCInterfaceMode mode = iface.CurrentMode();
    std::vector<MCButton> orders;

    for (size_t o = 0; o < OrderModes.size(); ++o)
    {
        const bool usable = anyPicked && (OrderModes[o] != MCInterfaceMode::Jump || iface.CanSelectionJump());
        const bool range = o < RangeLetters.size();
        std::string cls = range ? std::format("order {}", RangeClasses[o]) : std::string("order");
        cls += o == 0 || o == RangeLetters.size() ? " gap" : "";
        cls += mode == OrderModes[o] ? " on" : "";
        cls += usable ? "" : " off";
        orders.push_back(MCButton{.Index = static_cast<int>(o),
                                  .Cls = std::move(cls),
                                  .Glyph = range ? std::string() : std::string(MoveGlyphs[o - RangeLetters.size()]),
                                  .Letter = range ? std::string(RangeLetters[o]) : std::string()});
    }

    const std::shared_ptr<MCViewWindow> view = MCMainView();
    orders.push_back(MCButton{.Index = ZoomButton,
                              .Cls = std::string("order") + (view != nullptr && view->ZoomedOut() ? " on" : ""),
                              .Glyph = std::string(ZoomGlyph)});

    // At night, the picked units' headlights: lit while one shines.
    if (MCNightLights::InForce())
    {
        bool lit = false;

        for (const int32_t partId : iface.SelectedMovers)
        {
            const std::shared_ptr<MCForceUnit> unit = iface.Battle().FindUnit(partId);
            const std::shared_ptr<MCMover> mover = unit != nullptr ? MoverOf(*unit) : nullptr;
            lit = lit || (mover != nullptr && MCNightLights::Shines(*mover));
        }

        orders.push_back(MCButton{.Index = LightsButton,
                                  .Cls = std::string("order gap") + (lit ? " on" : "") + (anyPicked ? "" : " off"),
                                  .Glyph = std::string(LightsGlyph)});
    }

    Keep(*_Model, "orders", _Orders, std::move(orders));
}

auto MCBattleDeck::DiagramScale() const -> int
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();
    Rml::Context* const context = document.has_value() ? document->get().GetContext() : nullptr;
    return context != nullptr
               ? static_cast<int>(std::lround(SchematicShare * context->GetDensityIndependentPixelRatio() * Hundredths))
               : 0;
}

auto MCBattleDeck::DiagramOf(MCMover& mover) const -> std::string
{
    const int scale = DiagramScale();
    const std::optional<std::string> file = MCTacticalMap::PartDiagramFile(mover);
    return scale > 0 && file.has_value() ? MCRmlArt::DiagramSource(*file, MCTacticalMap::PartSilhouette(mover), scale)
                                         : std::string();
}

auto MCBattleDeck::FillSchematic(const std::shared_ptr<MCMover>& mover) -> void
{
    using namespace MCTacmapLayout;

    // The views the unit has: a mech's FRONT REAR PAYLOAD, another's FRONT PAYLOAD (1998 hides REAR).
    const bool mech = mover != nullptr && mover->ObjectClass == MCObjectClass::BattleMech;

    if (!mech && _View == RearView)
    {
        _View = FrontView;
    }

    std::vector<MCTab> views;

    for (size_t view = 0; view < ViewWords.size(); ++view)
    {
        if (std::cmp_not_equal(view, RearView) || mech)
        {
            views.push_back(MCTab{.Index = static_cast<int>(view),
                                  .Cls = std::cmp_equal(view, _View) ? "now" : "",
                                  .Word = std::string(ViewWords[view])});
        }
    }

    Keep(*_Model, "views", _Views, std::move(views));
    Keep(*_Model, "dataView", _DataView, std::string(ViewNames[static_cast<size_t>(_View)]));

    // The well three quarters of 1998's diagram, in the screen's pixels its parts are made for.
    const float scale = static_cast<float>(DiagramScale()) / Hundredths;
    Keep(*_Model, "planWidth", _PlanWidth, Pixels(DiagramWidth, scale));
    Keep(*_Model, "planHeight", _PlanHeight, Pixels(DiagramHeight, scale));
    std::string ground;
    std::vector<MCDrawn> bars;
    std::vector<MCDrawn> parts;
    std::vector<MCPayloadRow> payload;

    if (mover != nullptr && _View == PayloadView)
    {
        // PAYLOAD: 1998's list, an ammo's rounds on its line.
        for (const MCTacticalMap::MCPayloadLine& line : MCTacticalMap::PayloadOf(*mover))
        {
            payload.push_back(MCPayloadRow{.Cls = PayloadClass(line),
                                           .Name = line.Name,
                                           .Amount = line.Kind == MCTacticalMap::MCPayloadLine::MCKind::Ammo
                                                         ? std::to_string(line.Amount)
                                                         : std::string()});
        }
    }
    else if (mover != nullptr)
    {
        ground = std::string(mover->GetTeam() == HomeTeam() ? OwnGround : OtherGround);

        // The effectiveness bar over it, as 1998's: its black ground, its colour as long as the unit is effective.
        const float effectiveness = mover->GetTotalEffectiveness();
        const int length = MCTacticalMap::BarLength(effectiveness);
        const MCDrawn bar{.X = Pixels(DiagramBarLeft - DiagramLeft, scale),
                          .Y = Pixels(DiagramBarTop - DiagramTop, scale),
                          .W = Pixels(DiagramBarRight - DiagramBarLeft + 1, scale),
                          .H = Pixels(DiagramBarBottom - DiagramBarTop + 1, scale),
                          .Colour = PaletteColour(BarGround)};
        bars.push_back(bar);

        if (length != 0)
        {
            MCDrawn fill = bar;
            fill.W = Pixels(static_cast<float>(length + 1), scale);
            fill.Colour = PaletteColour(MCTacticalMap::BarColor(effectiveness));
            bars.push_back(std::move(fill));
        }

        // The parts' places once their picture is made (asked for once if it isn't: a unit come since the load).
        const std::string source = DiagramOf(*mover);

        if (_PlacesOf != source)
        {
            std::optional<std::vector<MCRmlArt::MCDiagramPart>> places = MCRmlArt::DiagramParts(source);
            _Places = places.value_or(std::vector<MCRmlArt::MCDiagramPart>{});
            _PlacesOf = places.has_value() ? source : std::string();

            if (!places.has_value() && _DiagramAsked != source)
            {
                _DiagramAsked = source;
                ReadLaterPictures();
            }
        }

        // 1998's order: the silhouette, a rear view's outline, then each location's part in its colour (its armor; a
        // mech's front its internal structure too).
        const auto add = [&](int32_t frame, std::optional<uint8_t> color)
        {
            const auto found =
                std::ranges::find_if(_Places, [frame](const MCRmlArt::MCDiagramPart& p) { return p.Frame == frame; });

            if (found != _Places.end())
            {
                const uint8_t ink = color.has_value() ? MCTacticalMap::PartInk(*color, found->Ink) : found->Ink;
                parts.push_back(
                    MCDrawn{.Source = source,
                            .Rect = std::format("{} {} {} {}", found->X, found->Y, found->Width, found->Height),
                            .X = found->Left,
                            .Y = found->Top,
                            .W = found->Width,
                            .H = found->Height,
                            .Colour = PaletteColour(ink)});
            }
        };

        const int32_t armor = mover->NumArmorLocations();
        const int32_t body = mover->NumBodyLocations();
        add(MCTacticalMap::PartSilhouette(*mover), std::nullopt);

        if (mech && _View == RearView)
        {
            add(armor + body, std::nullopt);
        }

        const int32_t frontArmor = std::min<int32_t>(armor, MCTacticalMap::MechFrontArmor);
        const int32_t firstArmor = mech && _View == RearView ? frontArmor : 0;
        const int32_t endArmor = mech && _View == FrontView ? frontArmor : armor;

        for (int32_t location = firstArmor; location < endArmor; ++location)
        {
            add(location, MCTacticalMap::ArmorColor(mover->Armor[location]));
        }

        if (mech && _View == FrontView)
        {
            for (int32_t location = 0; location < body; ++location)
            {
                add(armor + location, MCTacticalMap::BodyColor(mover->BodyAt(location)));
            }
        }
    }

    Keep(*_Model, "dataGround", _DataGround, std::move(ground));
    Keep(*_Model, "bars", _Bars, std::move(bars));
    Keep(*_Model, "parts", _Parts, std::move(parts));
    Keep(*_Model, "payload", _Payload, std::move(payload));
}

auto MCBattleDeck::FillPages() -> void
{
    MCTacticalInterface& iface = *TacticalInterface();
    MCBattleModel& battle = iface.Battle();
    std::vector<MCTab> tabs;
    std::string page;

    for (size_t t = 0; t < DeckPages.size(); ++t)
    {
        if (!HasPage(DeckPages[t].Page))
        {
            continue;
        }

        const bool now = battle.Page == DeckPages[t].Page;
        const bool news = DeckPages[t].Page == MCTacmapPage::Chat && battle.ChatUnread;
        tabs.push_back(MCTab{.Index = static_cast<int>(t),
                             .Cls = std::string("tab") + (now ? " now" : "") + (news ? " news" : ""),
                             .Word = std::string(DeckPages[t].Word)});

        if (now)
        {
            page = DeckPages[t].Name;
        }
    }

    Keep(*_Model, "tabs", _Tabs, std::move(tabs));
    Keep(*_Model, "page", _Page, std::move(page));

    if (battle.Page != MCTacmapPage::Chat)
    {
        _ChatEnd.reset();
    }

    // Only the open page's rows are made: RmlUi lays a document out whole for any word changed in it, a hidden page's
    // too (a timed objective's time left, each second, laid the whole deck out again).
    switch (battle.Page)
    {
        case MCTacmapPage::Info:
            FillData(battle);
            break;
        case MCTacmapPage::Mission:
            FillObjectives();
            break;
        case MCTacmapPage::Salvage:
            FillSalvage(battle);
            break;
        case MCTacmapPage::Chat:
            FillChat(battle);
            break;
        default:
            break;
    }
}

auto MCBattleDeck::FillData(MCBattleModel& battle) -> void
{
    const std::shared_ptr<MCGameObject> data = battle.DataObject.lock();
    const std::shared_ptr<MCMover> mover =
        data != nullptr && IsMoverClass(data->ObjectClass) ? std::static_pointer_cast<MCMover>(data) : nullptr;
    const std::shared_ptr<MCMechWarrior> pilot = mover != nullptr ? mover->GetPilot() : nullptr;
    const float condition = mover != nullptr ? ConditionOf(*mover) : 0.0f;
    std::vector<MCSkill> skills;

    if (pilot != nullptr)
    {
        for (size_t at = 0; at < ResultsSkillOrder.size(); ++at)
        {
            const float skill = pilot->SkillRank[ResultsSkillOrder[at]];
            const float range = MaxPilotSkill - MinPilotSkill;
            skills.push_back(MCSkill{.Name = std::string(MCResultsMenu::SkillNames[at]),
                                     .Fill = static_cast<int>(std::clamp((skill - MinPilotSkill) / range * WholePercent,
                                                                         0.0f, WholePercent))});
        }
    }

    Keep(*_Model, "skills", _Skills, std::move(skills));
    Keep(*_Model, "dataName", _DataName, pilot != nullptr ? pilot->Callsign : std::string());
    Keep(*_Model, "dataFace", _DataFace, FaceOf(pilot));
    Keep(*_Model, "dataHealth", _DataHealth, pilot != nullptr ? HealthOf(*pilot) : 0);
    Keep(*_Model, "dataMech", _DataMech, mover != nullptr ? std::string(mover->GetIfaceName()) : std::string());
    Keep(*_Model, "dataKind", _DataKind,
         mover != nullptr ? std::format("{} t", std::lround(mover->TonnageClass)) : std::string());
    Keep(*_Model, "dataFire", _DataFire, static_cast<int>(std::lround(condition * WholePercent)));
    Keep(*_Model, "dataShade", _DataShade, MCCampaignMenu::ConditionShade(condition));

    FillSchematic(mover);
}

auto MCBattleDeck::FillObjectives() -> void
{
    std::vector<MCObjective> objectives;
    const int32_t numObjectives =
        HomeTeam() != nullptr && Scenario() != nullptr ? static_cast<int32_t>(HomeTeam()->NumObjectives) : 0;

    for (int32_t i = 0; i < numObjectives; ++i)
    {
        const int32_t number = HomeTeam()->FirstObjective + i;
        const MCScenarioObjective& objective = Scenario()->Objectives[number];
        const bool done = objective.Status == MCScenarioObjective::Succeeded;
        const bool failed = objective.Status == MCScenarioObjective::Failed;
        const float timeLeft = Scenario()->CheckObjectiveTimer(number);
        const auto seconds = static_cast<int>(timeLeft);
        const std::string status =
            timeLeft > 0.0f ? std::format("{:02}:{:02} left", seconds / SecondsAMinute, seconds % SecondsAMinute)
            : done          ? "success"
            : failed        ? "failed"
                            : "incomplete";
        objectives.push_back(MCObjective{
            .Cls = std::string("objective") + (done ? " done" : ""),
            .Num = std::to_string(i + 1),
            .Text = objective.Name,
            .State = std::format("{}, {}", objective.Type == MCScenarioObjective::Primary ? "Primary" : "Secondary",
                                 status)});
    }

    Keep(*_Model, "objectives", _Objectives, std::move(objectives));
}

auto MCBattleDeck::FillSalvage(MCBattleModel& battle) -> void
{
    std::vector<MCSalvageRow> salvage;
    battle.DropWreckedSalvage();

    for (const std::shared_ptr<MCGameObject>& object : battle.Salvage.Pins())
    {
        if (object != nullptr && IsMoverClass(object->ObjectClass))
        {
            auto& salvaged = static_cast<MCMover&>(*object);
            salvage.push_back(MCSalvageRow{.Picture = WholeOf(salvaged),
                                           .Name = std::string(salvaged.GetIfaceName()),
                                           .Note = std::format("{} t", std::lround(salvaged.TonnageClass))});
        }
    }

    Keep(*_Model, "salvage", _Salvage, std::move(salvage));
}

auto MCBattleDeck::FillChat(MCBattleModel& battle) -> void
{
    battle.ChatUnread = false;

    // On the newest line as the page opens and as lines come (laid out since the last frame).
    if (const MCOptionalRef<Rml::Element> lines = ElementById(std::string(ChatLinesId)); lines.has_value())
    {
        const float end = lines->get().GetScrollHeight() - lines->get().GetClientHeight();

        if (std::exchange(_ChatEnd, end) != end)
        {
            lines->get().SetScrollTop(end);
        }
    }

    const MCLogChat& said = MultiPlayer()->Chat;

    if (std::exchange(_ChatSeen, said.Version) == said.Version)
    {
        return;
    }

    std::vector<MCChatLine> chat;

    for (const MCLogChat::HistoryLine& line :
         said.Lines | std::views::drop(said.Lines.size() - std::min(said.Lines.size(), MostChatLines)))
    {
        const MCChatView::MCLine read = MCChatView::ReadLine(line);
        chat.push_back(MCChatLine{.Name = read.Name, .Colour = read.Colour, .Text = read.Text, .Team = read.Team});
    }

    Keep(*_Model, "chat", _Chat, std::move(chat));
}

auto MCBattleDeck::PlaceMinimap() -> void
{
    const MCOptionalRef<Rml::Element> well = ElementById(MapWellId);
    const std::shared_ptr<MCDisplay> display = MCInput::Display();

    if (!well.has_value() || display == nullptr || ScreenWindow() == nullptr)
    {
        return;
    }

    if (_Minimap == nullptr)
    {
        _Minimap = ScreenWindow()->CreateChild<MCDeckMinimap>(
            [](MCDeckMinimap& made)
            {
                made.SetDrawsLive();
                Assert(made.Init(0, 0, 1, 1, {}) == 0, 0, "Error initializing the deck's minimap");
            });
    }

    // The well's box in the window's pixels, as the screen's points: its corners mapped through the view.
    const Rml::Vector2f at = well->get().GetAbsoluteOffset(Rml::BoxArea::Content);
    const Rml::Vector2f size = well->get().GetBox().GetSize(Rml::BoxArea::Content);
    const float density = std::max(SDL_GetWindowPixelDensity(&display->Window()), 1.0f);
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    display->WindowToLogical(at.x / density, at.y / density, left, top);
    display->WindowToLogical((at.x + size.x) / density, (at.y + size.y) / density, right, bottom);
    const auto x = static_cast<int32_t>(std::lround(left));
    const auto y = static_cast<int32_t>(std::lround(top));
    const auto side = static_cast<int32_t>(std::lround(std::min(right - left, bottom - top)));
    _Minimap->Place(x, y, std::max(side, 1));
}
