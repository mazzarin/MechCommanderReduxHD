#include "stdafx.h"
#include "GuiTree.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "MCMenusPictures.h"
#include "MCTestGuest.h"
#include "TestGame.h"
#include "ai/MCTacticalOrder.h"
#include "camera/MCMainWindow.h"
#include "engine/MCByteFlag.h"
#include "gui/MCGuiChatWindow.h"
#include "logistics/MCClassicTokens.h"
#include "gui/MCGuiEvent.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCBattleDeck.h"
#include "iface/MCBattleModel.h"
#include "iface/MCClassicWords.h"
#include "iface/MCCommandParser.h"
#include "iface/MCMechBar.h"
#include "iface/MCOrderSink.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFirstUse.h"
#include "lib/MCFitIniFile.h"
#include "main/MCGameStrings.h"
#include "logistics/MCSettingsModel.h"
#include "main/MCGamePaths.h"
#include "main/MCHdSettings.h"
#include "mission/MCMission.h"
#include "object/MCBattleMech.h"
#include "object/MCMoverParts.h"
#include "object/MCCommander.h"
#include "object/MCForces.h"
#include "object/MCGroundVehicle.h"
#include "object/MCGroundVehicleGameSystem.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "platform/MCInput.h"
#include "platform/MCSmacker.h"
#include "terrain/MCMinimap.h"
#include "terrain/MCTacticalMap.h"
#include "ui/MCRmlArt.h"
#include "terrain/MCTerrain.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlRecorder.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/ElementDocument.h>

// The HUD tour: 1998's battle interface (the tactical interface, the mech bar and its cards, the tactical map and its
// pages, palette and supports) driven through its states on mission 1, and what it leaves recorded as constants. It is
// the yardstick of the battle model's refactor (the HUD walk's step 1): each commit that moves the interface's state or
// orders into the model must give the same constants.

using namespace MCScreenInput;

namespace
{
    /// <summary>A frame's length: the original's 15 a second.</summary>
    constexpr float FrameSeconds = 1.0f / 15.0f;
    /// <summary>The frames a step of the tour runs for its picture to settle.</summary>
    constexpr int32_t SettleFrames = 10;
    /// <summary>The frames a support strike gets to land.</summary>
    constexpr int32_t StrikeFrames = 45;
    /// <summary>Frames for an ejection to play out (the pilot out, the mech disabled) before its salvage shows.</summary>
    constexpr int32_t EjectFrames = 60;
    /// <summary>The most frames the objectives' reveal or the mech bar's dance may take.</summary>
    constexpr int32_t MostWaitFrames = 300;
    /// <summary>FNV-1a's start and prime, as the screen hash folds.</summary>
    constexpr uint32_t FnvOffset = 0x811c9dc5u;
    constexpr uint32_t FnvPrime = 0x01000193u;
    /// <summary>A key binding's key code (the bits above are its modifiers).</summary>
    constexpr uint32_t KeyCodeBits = 0xffffu;

    /// <summary>Mission 1's units the tour uses: the player's three mechs, the clan's Uller and one of its vehicles.</summary>
    constexpr int32_t FirstMech = 0x200;
    constexpr int32_t SecondMech = 0x201;
    constexpr int32_t ThirdMech = 0x202;
    constexpr int32_t Uller = 896;
    constexpr int32_t ClanVehicle = 908;

    /// <summary>Where the tab strip's tabs are, down from its top (TabStripEvent's bands), and its top that hides the map.</summary>
    constexpr int32_t MapTab = 0x30;
    constexpr int32_t InfoTab = 0x60;
    constexpr int32_t MissionTab = 0x90;
    constexpr int32_t SalvageTab = 0xc0;
    constexpr int32_t StripTop = 0x10;
    /// <summary>The info page's data buttons: armor front, rear, payload.</summary>
    constexpr size_t ArmorFrontButton = 0;
    constexpr size_t RearButton = 1;
    constexpr size_t PayloadButton = 2;
    /// <summary>
    /// The support buttons the tour arms, the small strike's (key 1) and the sensor strike's, and the large strike's
    /// (their keys' order, MCBattleModel::SupportCommands).
    /// </summary>
    constexpr size_t SmallStrikeButton = 0;
    constexpr size_t LargeStrikeButton = 1;
    constexpr size_t SensorStrikeButton = 2;
    /// <summary>The strikes of each kind the tour gives the player.</summary>
    constexpr int32_t StrikesGiven = 2;
    /// <summary>The refit points the tour gives the clan's vehicle, made a refit vehicle.</summary>
    constexpr float RefitPointsGiven = 100.0f;
    /// <summary>The margin the box select keeps from the view's edges and the interface's windows.</summary>
    constexpr int32_t BoxMargin = 8;
    /// <summary>What the mission saves in windows.fit (MCMission::SaveWindowStatus), as bits.</summary>
    constexpr uint32_t SavedMainZoomed = 1;
    constexpr uint32_t SavedTacHidden = 2;
    constexpr uint32_t SavedShowPalette = 4;

    uint32_t Fold(uint32_t hash, uint32_t value)
    {
        return (hash ^ value) * FnvPrime;
    }

    /// <summary>FNV-1a of <paramref name="lines"/>' bytes, each ended by a line feed.</summary>
    uint32_t TextHash(std::span<const std::string> lines)
    {
        uint32_t hash = FnvOffset;

        for (const std::string& line : lines)
        {
            for (const char letter : line + '\n')
            {
                hash = Fold(hash, static_cast<uint8_t>(letter));
            }
        }

        return hash;
    }

    /// <summary>FNV-1a of the home team's visible bits (the fog of war the tactical map shows and play reads).</summary>
    uint32_t FogHash()
    {
        uint32_t hash = FnvOffset;

        for (const uint8_t bits : Terrain()->HomeVisibleBits().Data())
        {
            hash = Fold(hash, bits);
        }

        return hash;
    }

    /// <summary>
    /// The bits set in the home side's fog bytes: at the tour's start, the objectives' reveal (its 0x14 bytes, which
    /// count as no sight); nothing in the tour's legs marks more.
    /// </summary>
    size_t FogBitsSet()
    {
        size_t set = 0;

        for (const uint8_t bits : Terrain()->HomeVisibleBits().Data())
        {
            set += static_cast<size_t>(std::popcount(bits));
        }

        return set;
    }

    /// <summary>Runs <paramref name="frames"/> frames.</summary>
    void Frames(int32_t frames)
    {
        for (int32_t frame = 0; frame < frames; frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }
    }

    /// <summary>Sends the interface the key <paramref name="command"/> is bound to, going down or coming up.</summary>
    void SendCommandKey(MCKeyCommand command, bool down)
    {
        const uint32_t key = TacticalInterface()->Key(command);
        MCGuiEvent event;
        event.Clear();
        event.Type = down ? MCGuiEventType::KeyDown : MCGuiEventType::KeyUp;
        event.ScanCode = static_cast<int16_t>(key & KeyCodeBits);
        event.ShiftKey = (key & KeyShift) != 0 ? 1 : 0;
        event.CtrlKey = (key & KeyCtrl) != 0 ? 1 : 0;
        event.AltKey = (key & KeyAlt) != 0 ? 1 : 0;
        TacticalInterface()->HandleEvent(event);
    }

    /// <summary>Presses and lets go of the key <paramref name="command"/> is bound to.</summary>
    void PressCommandKey(MCKeyCommand command)
    {
        SendCommandKey(command, true);
        SendCommandKey(command, false);
    }

    /// <summary>The middle of <paramref name="object"/> on the screen.</summary>
    std::pair<int32_t, int32_t> Middle(MCGuiObject& object)
    {
        return {object.GlobalX() + object.Width() / 2, object.GlobalY() + object.Height() / 2};
    }

    /// <summary>Clicks the middle of <paramref name="object"/>, shift held with <paramref name="shift"/>.</summary>
    void ClickMiddle(MCGuiObject& object, bool shift = false)
    {
        const auto [x, y] = Middle(object);
        Click(x, y, shift);
    }

    /// <summary>The mech bar's card of mover <paramref name="partId"/>.</summary>
    MCFriendlyMechIcon& Card(int32_t partId)
    {
        const std::shared_ptr<MCFriendlyMechIcon> card = TacticalInterface()->MechBar->GetButtonFromID(partId);
        REQUIRE(card != nullptr);
        return *card;
    }

    /// <summary>Where <paramref name="position"/> shows on the tactical map's page, on the screen.</summary>
    std::pair<int32_t, int32_t> OnTacticalMap(MCVector3D position)
    {
        const std::shared_ptr<MCTacticalMap> map = TacticalMap();
        map->WorldToTacMap(position, true);
        return {map->GlobalX() + static_cast<int32_t>(position.X), map->GlobalY() + static_cast<int32_t>(position.Y)};
    }

    /// <summary>Runs frames until the mech bar's cards have danced into place.</summary>
    void FinishDance()
    {
        for (int32_t frame = 0; frame < MostWaitFrames && TacticalInterface()->MechBar->Dancing; frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        REQUIRE(!TacticalInterface()->MechBar->Dancing);
    }

    /// <summary>
    /// The window states the mission saves (MCMission::SaveWindowStatus), read back from the windows.fit it wrote, as
    /// <see cref="SavedMainZoomed"/>, <see cref="SavedTacHidden"/> and <see cref="SavedShowPalette"/>.
    /// </summary>
    uint32_t SavedWindowStatus()
    {
        MCMission::SaveWindowStatus();
        MCFitIniFile file;
        REQUIRE_EQ(file.Open("windows.fit"), 0);
        REQUIRE_EQ(file.SeekBlock("Info"), 0);
        constexpr auto values = std::to_array<std::pair<std::string_view, uint32_t>>(
            {{"MainZoomed", SavedMainZoomed}, {"TacHidden", SavedTacHidden}, {"ShowPalette", SavedShowPalette}});
        uint32_t saved = 0;

        for (const auto& [name, bit] : values)
        {
            const MCFitResult<bool> value = file.Read<bool>(name);
            REQUIRE(value.has_value());
            saved |= *value ? bit : 0;
        }

        file.Close();
        return saved;
    }

    /// <summary>The interface's orders, recorded in turn instead of given: how each came, its subject, its parameters.</summary>
    class MCTourOrderSink final : public MCOrderSink
    {
    public:
        void Give(MCMover& mover, MCTacticalOrder& order) override { Record("give", mover.PartId, order); }

        void Give(MCMoverGroup& group, MCTacticalOrder& order, std::span<const MCVector3D> destinations) override
        {
            Record(std::format("lance, {} destinations,", destinations.size()), group.GetId(), order);
        }

        void Queue(MCMover& mover, MCTacticalOrder& order) override { Record("queue", mover.PartId, order); }

        void SendToServer(MCTacticalOrder& order, bool queued, std::span<int32_t> moverParts,
                          std::span<const std::weak_ptr<MCMoverGroup>> groups, bool fromGroup) override
        {
            Record(std::format("server, queued {}, {} lances, from a lance {},", queued, groups.size(), fromGroup),
                   static_cast<int32_t>(moverParts.size()), order);
        }

        /// <summary>A line per order: how it came, the subject's part id (a lance's id), the time's bits, the parameters.</summary>
        std::vector<std::string> Lines;

    private:
        void Record(std::string_view how, int32_t subject, const MCTacticalOrder& order)
        {
            float time = 0.0f;
            std::array<int32_t, MCTacticalOrder::NumParams> params{};
            order.GetParamData(time, params);
            std::string line = std::format("{} {} at {:#x}:", how, subject, std::bit_cast<uint32_t>(time));

            for (const int32_t param : params)
            {
                line += std::format(" {}", param);
            }

            Lines.push_back(std::move(line));
        }
    };

    /// <summary>The presents' screen hashes, folded leg by leg and over the whole tour.</summary>
    class MCTourPresents
    {
    public:
        void Present(uint32_t screen)
        {
            _Leg = Fold(_Leg, screen);
            Tour = Fold(Tour, screen);
            Count++;
        }

        /// <summary>Ends leg <paramref name="name"/>: its fold is kept, and the next leg folds from the start.</summary>
        void EndLeg(std::string_view name)
        {
            Legs.emplace_back(name, _Leg);
            std::cout << std::format("  leg \"{}\": {:#010x}\n", name, _Leg);
            _Leg = FnvOffset;
        }

        uint32_t Tour = FnvOffset;
        int32_t Count = 0;
        std::vector<std::pair<std::string, uint32_t>> Legs;

    private:
        uint32_t _Leg = FnvOffset;
    };

    /// <summary>
    /// The selection as the movers took it: each selected mover's part id and the index its select event (0x1c) gave it
    /// (the order it was picked in), or its order's rank once the parser sent it one.
    /// </summary>
    std::string SelectionLine(std::string_view step)
    {
        std::string line(step);
        line += ':';

        for (const int32_t partId : TacticalInterface()->SelectedMovers)
        {
            const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
            line += std::format(" {}={}", partId, mover != nullptr ? mover->SelectionIndex : 0);
        }

        return line;
    }

    /// <summary>The mech bar as it stands: its cards in order (place, lance, point, in play), then its lance icons.</summary>
    std::string BarLine(std::string_view step)
    {
        const std::shared_ptr<MCMechBar> bar = TacticalInterface()->MechBar.Lock();
        std::string line(step);
        line += ':';

        for (const std::shared_ptr<MCFriendlyMechIcon>& card : bar->Buttons())
        {
            line += std::format(" {}@{} lance {}{}{};", card->PartId, card->X(), card->Unit->Lance,
                                card->Unit->IsPoint ? " point" : "", card->Unit->Active ? "" : " out");
        }

        for (const std::shared_ptr<MCLanceIcon>& lance : bar->LanceIcons())
        {
            line += std::format(" lance {} {}{};", lance->LanceId, lance->NumActiveMovers,
                                TacticalInterface()->Battle().IsLinked(lance->LanceId) ? " linked" : "");
        }

        return line;
    }

    /// <summary>A leg of the tour and its presents' fold, as recorded.</summary>
    struct MCRecordedLeg
    {
        std::string_view Name;
        uint32_t Presents = 0;
    };

    // Recorded on personal cacbd876 (mission 1, the tests' 640x480 window, the software renderer).
    constexpr auto RecordedLegs = std::to_array<MCRecordedLeg>({
        {"the objectives revealed", 0xad988461},
        {"pages by key", 0x93555e77},
        {"pages by tab", 0x16b08a32},
        {"palette and map hidden", 0xc6f27e4d},
        {"palette and map back", 0x59dbe019},
        {"cards pick", 0x4925915f},
        {"box select", 0x5a6997ca},
        {"card orders", 0x92f1d66a},
        {"data views", 0x37277630},
        {"lance linked", 0x4be8cdfb},
        {"point killed", 0x924eb04d},
        {"refit hover", 0xdadbda9b},
        {"support by key", 0x48e51a65},
        {"support by click", 0x5ed74d1c},
        {"salvage", 0xe6898dfc},
        {"map zoom and click", 0x75436670},
    });
    constexpr uint32_t RecordedTour = 0x45b7c8e2;
    constexpr int32_t RecordedPresents = 477;
    constexpr uint32_t RecordedOrders = 0xdf6ae875;
    constexpr size_t RecordedOrderCount = 3;
    constexpr uint32_t RecordedSelections = 0xd8047b9f;
    constexpr uint32_t RecordedBar = 0x85dddabf;
    constexpr uint32_t RecordedFogRevealed = 0x59536eff;
    constexpr uint32_t RecordedFogAtEnd = 0x59536eff;
    constexpr size_t RecordedFogRevealedBits = 560;
    constexpr auto RecordedSalvage = std::to_array<int32_t>({896});
    constexpr uint32_t RecordedSavedHidden = 2;
    constexpr uint32_t RecordedSavedShown = 4;
}

/// <summary>
/// The HUD tour: on mission 1, every tactical map page by its key and its tab; the palette and the map hidden and back
/// (windows.fit saved each way); cards clicked to pick, shift-clicked to add and take out; the lance key and SELECT
/// VISIBLE; a box select; card clicks in the eject, guard and info modes, through a recording order sink; the info
/// page's data views; a lance linked to a point, and the point killed; a card hovered with one refit vehicle picked; a
/// support armed by its key and one by its button, each aimed; the salvage page with the clan's Uller left as salvage;
/// the map's zoom keys and a click on the map. Recorded: each leg's fold of the presents' screen hashes and the
/// tour's; the orders in turn; the selection's indices at each pick; the mech bar's cards and lances; the fog of war
/// once the objectives were revealed and at the end; the salvage list's part ids; windows.fit's values.
/// </summary>
TEST_CASE_ISOLATED("game: the HUD tour drives 1998's battle interface through its states and leaves what it recorded")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // 1998's bitmap letters: what the tour records is the 8-bit screen with its words.
    MCClassicWords::SetBitmapLetters(true);
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    const std::shared_ptr<MCTacticalMap> map = TacticalMap();
    REQUIRE(iface != nullptr);
    REQUIRE(map != nullptr);
    REQUIRE(MCInput::Display() != nullptr);
    const std::shared_ptr<MCGuiObject> strip = map->TabStrip.Lock();
    const std::shared_ptr<MCGuiObject> pane = MainHolder()->GetActivePane();
    REQUIRE(strip != nullptr);
    REQUIRE(pane != nullptr);
    const auto [viewX, viewY] = Middle(*pane);
    std::cout << std::format("  objectives revealed as the tour starts: {}\n",
                             TacticalInterface()->Battle().ObjectivesRevealed);

    // The palette as a mission shows it at first (windows.fit's ShowPalette, which a test before may have saved off).
    if (!TacticalInterface()->Battle().PaletteShown)
    {
        map->TogglePalette();
    }

    const auto sink = std::make_shared<MCTourOrderSink>();
    iface->SetOrderSink(sink);
    MCTourPresents presents;
    MCTestGame::OnPresent = [&presents] { presents.Present(ScreenHash()); };

    // The tour's hooks taken out however it ends.
    struct MCTourEnd
    {
        ~MCTourEnd()
        {
            MCTestGame::OnPresent = nullptr;

            if (TacticalInterface() != nullptr)
            {
                TacticalInterface()->SetOrderSink(nullptr);
            }
        }
    } const tourEnd;

    std::vector<std::string> selections;
    std::vector<std::string> bar;
    const auto noteSelection = [&selections](std::string_view step)
    {
        selections.push_back(SelectionLine(step));
        std::cout << "  selection " << selections.back() << '\n';
    };

    const auto noteBar = [&bar](std::string_view step)
    {
        bar.push_back(BarLine(step));
        std::cout << "  bar " << bar.back() << '\n';
    };

    // The objectives' areas revealed in the fog of war (the map page's update does it once, at the mission's start).
    for (int32_t frame = 0; frame < MostWaitFrames && !TacticalInterface()->Battle().ObjectivesRevealed; frame++)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    REQUIRE(TacticalInterface()->Battle().ObjectivesRevealed);
    const uint32_t fogRevealed = FogHash();
    const size_t fogRevealedBits = FogBitsSet();
    CHECK(fogRevealedBits > 0);
    Frames(SettleFrames);
    noteBar("start");
    presents.EndLeg("the objectives revealed");

    // Every page by its key, then by its tab.
    struct MCPageStep
    {
        MCKeyCommand Key = MCKeyCommand::Unused;
        int32_t Tab = 0;
        MCTacmapPage Page = MCTacmapPage::Map;
    };

    constexpr auto pages = std::to_array<MCPageStep>({
        {MCKeyCommand::InfoPage, InfoTab, MCTacmapPage::Info},
        {MCKeyCommand::MissionPage, MissionTab, MCTacmapPage::Mission},
        {MCKeyCommand::SalvagePage, SalvageTab, MCTacmapPage::Salvage},
        {MCKeyCommand::MapPage, MapTab, MCTacmapPage::Map},
    });

    for (const MCPageStep& page : pages)
    {
        PressCommandKey(page.Key);
        CHECK(TacticalInterface()->Battle().Page == page.Page);
        Frames(SettleFrames);
    }

    presents.EndLeg("pages by key");

    for (const MCPageStep& page : pages)
    {
        Click(strip->GlobalX() + strip->Width() / 2, strip->GlobalY() + page.Tab);
        CHECK(TacticalInterface()->Battle().Page == page.Page);
        Frames(SettleFrames);
    }

    presents.EndLeg("pages by tab");

    // The palette hidden by its key and the map by SHOW MAP (HOLD) let go, then both back by their buttons.
    PressCommandKey(MCKeyCommand::TogglePalette);
    CHECK(!TacticalInterface()->Battle().PaletteShown);
    PressCommandKey(MCKeyCommand::HoldTacticalMap);
    CHECK(map->IsHidden());
    Frames(SettleFrames);
    const uint32_t savedHidden = SavedWindowStatus();
    presents.EndLeg("palette and map hidden");

    Click(strip->GlobalX() + strip->Width() / 2, strip->GlobalY() + StripTop);
    CHECK(!map->IsHidden());
    Frames(SettleFrames);
    ClickMiddle(*map->PaletteButton);
    CHECK(TacticalInterface()->Battle().PaletteShown);
    Frames(SettleFrames);
    presents.EndLeg("palette and map back");

    // Cards clicked: one picked, another added with shift, the first taken out with shift, a third picked alone; the
    // first lance's key; SELECT VISIBLE.
    iface->ClearMechSelection();
    ClickMiddle(Card(FirstMech));
    noteSelection("first card");
    ClickMiddle(Card(SecondMech), true);
    noteSelection("second card added");
    ClickMiddle(Card(FirstMech), true);
    noteSelection("first card taken out");
    ClickMiddle(Card(ThirdMech));
    noteSelection("third card");
    PressCommandKey(MCKeyCommand::SelectLance1);
    noteSelection("first lance");
    PressCommandKey(MCKeyCommand::SelectVisible);
    noteSelection("select visible");
    Frames(SettleFrames);
    presents.EndLeg("cards pick");

    // A box dragged over the view, right of the tactical map and above the mech bar.
    iface->ClearMechSelection();
    const int32_t boxLeft = std::max(pane->GlobalX(), strip->GlobalX() + strip->Width()) + BoxMargin;
    const int32_t boxBottom = std::min(pane->GlobalY() + pane->Height(), iface->MechBar->GlobalY()) - BoxMargin;
    Drag(boxLeft, pane->GlobalY() + BoxMargin, pane->GlobalX() + pane->Width() - BoxMargin, boxBottom);
    noteSelection("box");
    CHECK(!iface->SelectedMovers.empty());
    Frames(SettleFrames);
    presents.EndLeg("box select");

    // Cards clicked in a mode, its key held: the third mech ordered to eject, the first to guard the second; the third's
    // data shown.
    iface->ClearMechSelection();
    ClickMiddle(Card(FirstMech));
    noteSelection("first card again");
    SendCommandKey(MCKeyCommand::Eject, true);
    ClickMiddle(Card(ThirdMech));
    SendCommandKey(MCKeyCommand::Eject, false);
    SendCommandKey(MCKeyCommand::Guard, true);
    ClickMiddle(Card(SecondMech));
    SendCommandKey(MCKeyCommand::Guard, false);
    SendCommandKey(MCKeyCommand::Info, true);
    ClickMiddle(Card(ThirdMech));
    SendCommandKey(MCKeyCommand::Info, false);
    CHECK(TacticalInterface()->Battle().Page == MCTacmapPage::Info);
    Frames(SettleFrames);
    presents.EndLeg("card orders");

    for (const size_t view : {PayloadButton, RearButton, ArmorFrontButton})
    {
        ClickMiddle(*map->DataButtons[view]);
        Frames(SettleFrames);
    }

    PressCommandKey(MCKeyCommand::MapPage);
    Frames(SettleFrames);
    presents.EndLeg("data views");

    // The first two mechs linked as the first lance, the second its point (ctrl+F1, then a click on its card); the
    // lance picked whole by its key.
    iface->ClearMechSelection();
    ClickMiddle(Card(FirstMech));
    ClickMiddle(Card(SecondMech), true);
    PressCommandKey(MCKeyCommand::LinkLance1);
    CHECK(iface->CurrentMode() == MCInterfaceMode::LinkLance1);
    ClickMiddle(Card(SecondMech));
    FinishDance();
    CHECK(Card(SecondMech).Unit->IsPoint);
    PressCommandKey(MCKeyCommand::SelectLance1);
    noteSelection("linked lance");
    noteBar("linked");
    Frames(SettleFrames);
    presents.EndLeg("lance linked");

    // The point killed: its pilot ejects, which takes the mech out of play and off the interface (RemoveMech).
    const auto point = std::dynamic_pointer_cast<MCBattleMech>(GetMoverFromPartId(SecondMech));
    REQUIRE(point != nullptr);
    point->HandleEjection();
    CHECK(point->IsDisabled() != 0);
    Frames(SettleFrames);
    FinishDance();
    noteSelection("point killed");
    noteBar("point killed");
    presents.EndLeg("point killed");

    // A card hovered with one refit vehicle picked (the clan's vehicle made one) over a damaged mech: the refit mode;
    // the click then.
    const auto vehicle = std::dynamic_pointer_cast<MCGroundVehicle>(GetMoverFromPartId(ClanVehicle));
    const std::shared_ptr<MCMover> damaged = GetMoverFromPartId(FirstMech);
    REQUIRE(vehicle != nullptr);
    REQUIRE(damaged != nullptr);
    vehicle->Refitter = true;
    vehicle->Armor[GroundVehicleTurret].CurArmor = RefitPointsGiven;
    damaged->Armor.front().CurArmor = std::floor(damaged->Armor.front().MaxArmor / 2.0f);
    REQUIRE(damaged->NeedsRefit(0) != 0);
    iface->ClearMechSelection();
    iface->SelectedMovers.assign({ClanVehicle});
    iface->CommandParser->AddSubject(ClanVehicle);
    iface->SetMode(MCInterfaceMode::None);
    SendMouse(MCGuiEventType::MouseMove, viewX, viewY, false);
    const auto [hoverX, hoverY] = Middle(Card(FirstMech));
    SendMouse(MCGuiEventType::MouseMove, hoverX, hoverY, false);
    std::cout << std::format("  mode over the damaged mech's card: {}\n", std::to_underlying(iface->CurrentMode()));
    CHECK(iface->CurrentMode() == MCInterfaceMode::Refit);
    ClickMiddle(Card(FirstMech));
    iface->ClearMechSelection();
    Frames(SettleFrames);
    presents.EndLeg("refit hover");

    // The small strike armed by its key held and aimed in the view's middle, where the player's mechs see (an
    // artillery strike at a point the team can't see is refused); the sensor strike armed by its button and aimed on the
    // map at the Uller, out of sight, lifting the fog there.
    HomeCommander()->SetNumSmallStrikes(StrikesGiven);
    HomeCommander()->SetNumSensorStrikes(StrikesGiven);
    // A frame for the support buttons to take their new counts (an empty one ignores its key).
    Frames(1);
    const std::shared_ptr<MCMover> uller = GetMoverFromPartId(Uller);
    REQUIRE(uller != nullptr);
    SendCommandKey(MCKeyCommand::Artillery1, true);
    CHECK(TacticalInterface()->Battle().IsArmed(map->ArtilleryButtons[SmallStrikeButton]->CommandId));
    Click(viewX, viewY);
    SendCommandKey(MCKeyCommand::Artillery1, false);
    CHECK(!TacticalInterface()->Battle().IsArmed(map->ArtilleryButtons[SmallStrikeButton]->CommandId));
    Frames(StrikeFrames);
    CHECK_EQ(HomeCommander()->NumSmallStrikes, StrikesGiven - 1);
    presents.EndLeg("support by key");

    ClickMiddle(*map->ArtilleryButtons[SensorStrikeButton]);
    CHECK(TacticalInterface()->Battle().IsArmed(map->ArtilleryButtons[SensorStrikeButton]->CommandId));
    const auto [ullerX, ullerY] = OnTacticalMap(uller->GetPosition());
    Click(ullerX, ullerY);
    CHECK(!TacticalInterface()->Battle().IsArmed(map->ArtilleryButtons[SensorStrikeButton]->CommandId));
    Frames(StrikeFrames);
    CHECK_EQ(HomeCommander()->NumSensorStrikes, StrikesGiven - 1);
    std::cout << std::format("  strikes left: small {}, sensor {}\n", HomeCommander()->NumSmallStrikes,
                             HomeCommander()->NumSensorStrikes);
    presents.EndLeg("support by click");

    // The Uller's pilot ejects, leaving it as salvage, and the salvage page shows it (its list updated twice a second).
    // Its salvage roll pinned: a roll of 0 blows an ejected mech apart instead.
    uller->SalvageRoll = 1;

    if (const auto ullerMech = std::dynamic_pointer_cast<MCBattleMech>(uller); ullerMech != nullptr)
    {
        ullerMech->HandleEjection();
    }

    Frames(EjectFrames);

    PressCommandKey(MCKeyCommand::SalvagePage);
    Frames(SettleFrames);
    std::vector<int32_t> salvage;
    std::string salvageLine;

    for (const std::shared_ptr<MCGameObject>& salvaged : TacticalInterface()->Battle().Salvage.Pins())
    {
        salvage.push_back(salvaged != nullptr ? salvaged->PartId : 0);
        salvageLine += std::format(" {}", salvage.back());
    }

    PressCommandKey(MCKeyCommand::MapPage);
    Frames(SettleFrames);
    presents.EndLeg("salvage");

    // The map zoomed in and out by its keys, then a click on the map at the first mech.
    PressCommandKey(MCKeyCommand::TacticalMapZoomIn);
    Frames(SettleFrames);
    std::cout << std::format("  the map's zoom in: {}\n", map->Minimap().Zoom);
    PressCommandKey(MCKeyCommand::TacticalMapZoomOut);
    Frames(SettleFrames);
    std::cout << std::format("  the map's zoom out: {}\n", map->Minimap().Zoom);
    const auto [mechX, mechY] = OnTacticalMap(damaged->GetPosition());
    Click(mechX, mechY);
    SendMouse(MCGuiEventType::MouseMove, viewX, viewY, false);
    Frames(SettleFrames);
    const uint32_t savedShown = SavedWindowStatus();
    const uint32_t fogAtEnd = FogHash();
    presents.EndLeg("map zoom and click");
    MCTestGame::OnPresent = nullptr;

    // What the tour leaves, printed to record again.
    for (const std::string& line : sink->Lines)
    {
        std::cout << "  order " << line << '\n';
    }

    std::cout << std::format("  presents {}: {:#010x}\n", presents.Count, presents.Tour);
    std::cout << std::format("  orders {}: {:#010x}\n", sink->Lines.size(), TextHash(sink->Lines));
    std::cout << std::format("  selections {:#010x}, bar {:#010x}\n", TextHash(selections), TextHash(bar));
    std::cout << std::format("  fog revealed {:#010x} ({} bits), at the end {:#010x}\n", fogRevealed, fogRevealedBits,
                             fogAtEnd);
    std::cout << std::format("  salvage:{}\n", salvageLine);
    std::cout << std::format("  windows.fit hidden {}, shown {}\n", savedHidden, savedShown);

    REQUIRE_EQ(presents.Legs.size(), RecordedLegs.size());

    for (size_t leg = 0; leg < RecordedLegs.size(); leg++)
    {
        MCTest::Scope scope(RecordedLegs[leg].Name);
        CHECK_EQ(presents.Legs[leg].first, std::string(RecordedLegs[leg].Name));
        CHECK_EQ(presents.Legs[leg].second, RecordedLegs[leg].Presents);
    }

    CHECK_EQ(presents.Tour, RecordedTour);
    CHECK_EQ(presents.Count, RecordedPresents);
    CHECK_EQ(TextHash(sink->Lines), RecordedOrders);
    CHECK_EQ(sink->Lines.size(), RecordedOrderCount);
    CHECK_EQ(TextHash(selections), RecordedSelections);
    CHECK_EQ(TextHash(bar), RecordedBar);
    CHECK_EQ(fogRevealed, RecordedFogRevealed);
    CHECK_EQ(fogAtEnd, RecordedFogAtEnd);
    CHECK_EQ(fogRevealedBits, RecordedFogRevealedBits);
    CHECK((salvage == std::vector<int32_t>(RecordedSalvage.begin(), RecordedSalvage.end())));
    CHECK_EQ(savedHidden, RecordedSavedHidden);
    CHECK_EQ(savedShown, RecordedSavedShown);
}

/// <summary>
/// Port-only (Redux HD): the objectives' areas are the side's sight, so they are marked whatever the deck shows
/// (SPEC-menus.md, "The same play in both styles"): marked again on mission 1 with the map zoomed in and the deck put
/// away, then out on the DATA page, they cover the same fog as at the mission's start, as big as the map's first zoom
/// draws them.
/// </summary>
TEST_CASE_ISOLATED(
    "game: the objectives' areas are marked in the fog whatever the deck shows, as big as its first zoom")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalMap> map = TacticalMap();
    REQUIRE(map != nullptr);
    MCBattleModel& battle = TacticalInterface()->Battle();

    for (int32_t frame = 0; frame < MostWaitFrames && !battle.ObjectivesRevealed; frame++)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    REQUIRE(battle.ObjectivesRevealed);
    const uint32_t atStart = FogHash();
    const size_t bitsAtStart = FogBitsSet();
    PressCommandKey(MCKeyCommand::TacticalMapZoomIn);
    Frames(SettleFrames);
    REQUIRE(map->Minimap().Zoom > 1);

    // Each way the map page doesn't draw: the marks made again come from the controller, the same as at the start.
    const auto markAgain = [&](std::string_view how)
    {
        MCTest::Scope scope{std::string(how)};
        REQUIRE(!battle.ShowsMapPage());
        battle.ObjectivesRevealed = false;
        Frames(1);
        CHECK(battle.ObjectivesRevealed);
        CHECK_EQ(FogHash(), atStart);
        CHECK_EQ(FogBitsSet(), bitsAtStart);
    };

    map->HideMe(true);
    Frames(SettleFrames);
    markAgain("the deck put away");
    map->HideMe(false);
    map->SetDisplayType(MCTacmapPage::Info);
    Frames(SettleFrames);
    markAgain("the deck on its DATA page");
    std::cout << std::format("  fog {:#010x} ({} bits), marked again the same at zoom {}\n", atStart, bitsAtStart,
                             map->Minimap().Zoom);
}

/// <summary>
/// Port-only (Redux HD): PREFS "InterfaceStyle" is CLASSIC in every build while MODERN is rethought: no row sets it (on
/// DISPLAY or the pause's), and a PREFS MODERN reads as CLASSIC.
/// </summary>
TEST_CASE("interface style: CLASSIC in every build, no row sets it, a PREFS MODERN read as CLASSIC")
{
    const MCHdSettings::MCSetting& setting = MCHdSettings::Find("InterfaceStyle");
    CHECK(&setting.Value.get() == &GInterfaceStyle);
    CHECK_EQ(setting.Original, std::to_underlying(MCInterfaceStyle::Classic));
    CHECK_EQ(setting.Personal, std::to_underlying(MCInterfaceStyle::Classic));
    CHECK_EQ(setting.Most, std::to_underlying(MCInterfaceStyle::Classic));
    CHECK(!setting.Boolean);
    CHECK(!setting.Gameplay);
    CHECK(!setting.Player);
    CHECK_EQ(MCHdSettings::Default(setting), std::to_underlying(MCInterfaceStyle::Classic));
    CHECK(!MCSettingsModel::Find("interface-style").has_value());
}

/// <summary>
/// Port-only (Redux HD): the battle takes the INTERFACE STYLE set: MODERN set before, mission 1 loads with none of
/// 1998's interface; CLASSIC set mid-battle, the map and the mech bar are there by the next frame, and MODERN again drops
/// them.
/// </summary>
TEST_CASE_ISOLATED("game: the battle takes the INTERFACE STYLE set, as a mission loads and at once mid-battle")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.Started = [] { GInterfaceStyle = std::to_underlying(MCInterfaceStyle::Modern); };
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    CHECK(iface->Style() == MCInterfaceStyle::Modern);
    CHECK(TacticalMap() == nullptr);
    CHECK(iface->MechBar == nullptr);

    GInterfaceStyle = std::to_underlying(MCInterfaceStyle::Classic);
    Frames(1);
    CHECK(iface->Style() == MCInterfaceStyle::Classic);
    CHECK(TacticalMap() != nullptr);
    CHECK(iface->MechBar != nullptr);

    GInterfaceStyle = std::to_underlying(MCInterfaceStyle::Modern);
    Frames(1);
    CHECK(iface->Style() == MCInterfaceStyle::Modern);
    CHECK(TacticalMap() == nullptr);
    CHECK(iface->MechBar == nullptr);
}

namespace
{
    /// <summary>
    /// Port-only (Redux HD): mission 1's supports in <paramref name="style"/>, the controller's whichever style shows
    /// them (SPEC-menus.md, "The same play in both styles"): the small strike armed by its key held and called by a
    /// click in the view's middle, where the player's mechs see; the large strike, none left, armed by nothing; the
    /// sensor strike armed by its key and let go unused as the key comes up, the mouse the battle's again.
    /// </summary>
    void SupportsIn(MCInterfaceStyle style)
    {
        MCTestGame::BootOptions.Started = [style] { TacticalInterface()->SetStyle(style); };
        REQUIRE(MCTestGame::StartMission(1));
        const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
        CHECK_EQ(TacticalMap() != nullptr, style == MCInterfaceStyle::Classic);
        const std::shared_ptr<MCGuiObject> pane = MainHolder()->GetActivePane();
        REQUIRE(pane != nullptr);
        const auto [viewX, viewY] = Middle(*pane);
        const MCBattleModel& battle = iface->Battle();
        constexpr int32_t small = MCBattleModel::SupportCommands[SmallStrikeButton];
        constexpr int32_t large = MCBattleModel::SupportCommands[LargeStrikeButton];
        constexpr int32_t sensor = MCBattleModel::SupportCommands[SensorStrikeButton];
        HomeCommander()->SetNumSmallStrikes(StrikesGiven);
        HomeCommander()->SetNumLargeStrikes(0);
        HomeCommander()->SetNumSensorStrikes(StrikesGiven);
        Frames(1);

        SendCommandKey(MCKeyCommand::Artillery1, true);
        CHECK(battle.IsArmed(small));
        CHECK(iface->HoldsSupport(small));
        Click(viewX, viewY);
        CHECK(!battle.IsArmed(small));
        CHECK(!iface->HoldsSupport(small));
        SendCommandKey(MCKeyCommand::Artillery1, false);
        Frames(StrikeFrames);
        CHECK_EQ(HomeCommander()->NumSmallStrikes, StrikesGiven - 1);

        SendCommandKey(MCKeyCommand::Artillery2, true);
        CHECK(!battle.IsArmed(large));
        CHECK(!iface->HoldsSupport(large));
        SendCommandKey(MCKeyCommand::Artillery2, false);

        SendCommandKey(MCKeyCommand::Artillery3, true);
        CHECK(battle.IsArmed(sensor));
        CHECK(iface->HoldsSupport(sensor));
        SendCommandKey(MCKeyCommand::Artillery3, false);
        CHECK(!battle.IsArmed(sensor));
        CHECK(GuiSystem().GrabbedObject() == nullptr);
        Frames(StrikeFrames);
        CHECK_EQ(HomeCommander()->NumSensorStrikes, StrikesGiven);
        std::cout << std::format("  strikes left: small {}, large {}, sensor {}\n", HomeCommander()->NumSmallStrikes,
                                 HomeCommander()->NumLargeStrikes, HomeCommander()->NumSensorStrikes);
    }
}

TEST_CASE_ISOLATED(
    "game: a support is armed by its key and called by a click on the battlefield with 1998's interface (CLASSIC)")
{
    if (MCTestGame::Available())
    {
        SupportsIn(MCInterfaceStyle::Classic);
    }
}

/// <summary>Port-only (Redux HD): the same with none of 1998's interface made (MODERN).</summary>
TEST_CASE_ISOLATED("game: a support is armed by its key and called by a click on the battlefield with none of 1998's "
                   "interface made (MODERN)")
{
    if (MCTestGame::Available())
    {
        SupportsIn(MCInterfaceStyle::Modern);
    }
}

/// <summary>
/// Port-only (Redux HD): a support armed in one style is called in the other, the controller holding its aim through
/// INTERFACE STYLE's switch: the small strike armed by its key in CLASSIC is called by a click once MODERN shows, then
/// the same from MODERN to CLASSIC.
/// </summary>
TEST_CASE_ISOLATED("game: a support armed in one style is called by a click in the other, switched mid-battle")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    constexpr int32_t small = MCBattleModel::SupportCommands[SmallStrikeButton];
    HomeCommander()->SetNumSmallStrikes(StrikesGiven);

    const auto armedThenSwitched = [&](std::string_view how, MCInterfaceStyle from, MCInterfaceStyle to, int32_t left)
    {
        MCTest::Scope scope{std::string(how)};
        GInterfaceStyle = std::to_underlying(from);
        Frames(1);
        REQUIRE(iface->Style() == from);
        SendCommandKey(MCKeyCommand::Artillery1, true);
        CHECK(iface->Battle().IsArmed(small));
        GInterfaceStyle = std::to_underlying(to);
        Frames(1);
        REQUIRE(iface->Style() == to);
        CHECK(iface->HoldsSupport(small));
        const std::shared_ptr<MCGuiObject> pane = MainHolder()->GetActivePane();
        REQUIRE(pane != nullptr);
        const auto [x, y] = Middle(*pane);
        Click(x, y);
        CHECK(!iface->Battle().IsArmed(small));
        SendCommandKey(MCKeyCommand::Artillery1, false);
        Frames(StrikeFrames);
        CHECK_EQ(HomeCommander()->NumSmallStrikes, left);
    };

    armedThenSwitched("CLASSIC to MODERN", MCInterfaceStyle::Classic, MCInterfaceStyle::Modern, StrikesGiven - 1);
    armedThenSwitched("MODERN to CLASSIC", MCInterfaceStyle::Modern, MCInterfaceStyle::Classic, StrikesGiven - 2);
}

namespace
{
    /// <summary>A frame's length for the deck's clicks (the remade screens' tests').</summary>
    constexpr float DeckFrame = 1.0f / 60.0f;

    /// <summary>MODERN's deck as the deck's layer shows it; none when none shows.</summary>
    std::shared_ptr<MCBattleDeck> ShownDeck()
    {
        const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
        const MCOptionalRef<MCRmlScreen> top = menus.has_value() ? menus->get().Deck().Top() : std::nullopt;
        return top.has_value() ? std::dynamic_pointer_cast<MCBattleDeck>(top->get().shared_from_this()) : nullptr;
    }

    /// <summary>The deck's elements of class <paramref name="name"/>, in the document's order.</summary>
    std::vector<Rml::Element*> DeckElements(const MCBattleDeck& deck, const std::string& name)
    {
        Rml::ElementList found;
        deck.Document()->get().GetElementsByClassName(found, name);
        return found;
    }

    Rml::Vector2f PixelMiddle(Rml::Element& element)
    {
        return element.GetAbsoluteOffset(Rml::BoxArea::Border) + element.GetBox().GetSize(Rml::BoxArea::Border) / 2.0f;
    }

    /// <summary>A left click in the middle of the deck's <paramref name="element"/>, as the player's mouse sends it.</summary>
    void ClickDeck(Rml::Element& element)
    {
        const Rml::Vector2f at = PixelMiddle(element);
        MCScreenInput::PixelMove(at.x, at.y, DeckFrame);
        MCScreenInput::PixelButton(SDL_BUTTON_LEFT, true, at.x, at.y, DeckFrame);
        MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, at.x, at.y, DeckFrame);
    }
}

/// <summary>
/// Port-only (Redux HD; SPEC-menus.md, MODERN): mission 1 in MODERN shows the deck, bound to the battle model: a card for
/// each unit in play, a click on one picks its unit, a card counting as its unit, the small strike armed from the bar
/// and called by a click on the deck's map, the map's edges' arrows while zoomed, DATA's tab opening its page and
/// closing it again; over the deck the battle is over nothing; CLASSIC
/// drops the deck and its map, MODERN makes them again.
/// </summary>
TEST_CASE_ISOLATED(
    "game: MODERN's deck shows the battle's force, picks, calls a support on its map and opens its pages")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Modern); };
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface->Style() == MCInterfaceStyle::Modern);
    Frames(2);
    std::shared_ptr<MCBattleDeck> deck = ShownDeck();
    REQUIRE(deck != nullptr);

    // A card for each unit in play.
    const auto inPlay = std::ranges::count_if(iface->Battle().Force, [](const auto& unit) { return unit->Active; });
    std::vector<Rml::Element*> cards = DeckElements(*deck, "unit");
    CHECK_EQ(static_cast<std::ptrdiff_t>(cards.size()), inPlay);
    REQUIRE(!cards.empty());

    // A card's click picks its unit alone.
    iface->ClearMechSelection();
    ClickDeck(*cards.front());
    Frames(1);
    CHECK_EQ(iface->SelectedMovers.size(), 1u);
    CHECK(MCRmlMenus::Running()->get().Deck().MouseOver());
    CHECK(iface->DeckHasMouse());

    // A card counts as its unit: in short range's attack, the mouse coming onto a card shows its cursor, as over the
    // unit (over the deck's other surfaces, the cursor is left as it is).
    const Rml::Vector2f onTab = PixelMiddle(*DeckElements(*deck, "tab").front());
    MCScreenInput::PixelMove(onTab.x, onTab.y, DeckFrame);
    Frames(1);
    iface->SetMode(MCInterfaceMode::AttackShortRange);
    GuiSystem().SetCurrentCursor(static_cast<MCCursorType>(MCInterfaceCursor::Normal));
    cards = DeckElements(*deck, "unit");
    const Rml::Vector2f onCard = PixelMiddle(*cards.front());
    MCScreenInput::PixelMove(onCard.x, onCard.y, DeckFrame);
    Frames(1);
    CHECK(GuiSystem().CurrentCursor == static_cast<MCCursorType>(MCInterfaceCursor::ShortRange));
    iface->SetMode(MCInterfaceMode::None);

    // The small strike armed from the bar, then called by a click on the deck's map.
    constexpr int32_t small = MCBattleModel::SupportCommands[SmallStrikeButton];
    HomeCommander()->SetNumSmallStrikes(StrikesGiven);
    Frames(1);
    std::vector<Rml::Element*> supports = DeckElements(*deck, "support");
    REQUIRE(supports.size() == MCBattleModel::SupportCommands.size());
    ClickDeck(*supports[SmallStrikeButton]);
    CHECK(iface->Battle().IsArmed(small));
    CHECK(iface->HoldsSupport(small));
    Frames(1);
    // Aimed at a unit's own spot on the deck's map: artillery needs a point the team sees (1998's rule).
    const auto seen = std::ranges::find_if(iface->Battle().Force,
                                           [](const auto& unit) { return unit->Active && !unit->Mover.expired(); });
    REQUIRE(seen != iface->Battle().Force.end());
    const std::shared_ptr<MCMover> seenMover = std::dynamic_pointer_cast<MCMover>((*seen)->Mover.lock());
    REQUIRE(seenMover != nullptr);
    MCVector3D spot = seenMover->GetPosition();
    MCMinimap& minimap = iface->Battle().Minimap();
    minimap.WorldToTacMap(spot, true);
    const MCOptionalRef<Rml::Element> well = deck->ElementById("mapwell");
    REQUIRE(well.has_value());
    const Rml::Vector2f wellAt = well->get().GetAbsoluteOffset(Rml::BoxArea::Content);
    const Rml::Vector2f wellSize = well->get().GetBox().GetSize(Rml::BoxArea::Content);
    const auto side = static_cast<float>(minimap.Square.Side);
    const Rml::Vector2f onMap =
        wellAt + Rml::Vector2f(wellSize.x * (spot.X + 0.5f) / side, wellSize.y * (spot.Y + 0.5f) / side);
    MCScreenInput::PixelMove(onMap.x, onMap.y, DeckFrame);
    CHECK(!MCRmlMenus::Running()->get().Deck().MouseOver());
    const MCPoint cursor = MCInput::GetCursorPos();
    CHECK(iface->MapTarget(cursor.x, cursor.y).has_value());
    MCScreenInput::PixelButton(SDL_BUTTON_LEFT, true, onMap.x, onMap.y, DeckFrame);
    MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, onMap.x, onMap.y, DeckFrame);
    Frames(StrikeFrames);
    CHECK(!iface->Battle().IsArmed(small));
    CHECK_EQ(HomeCommander()->NumSmallStrikes, StrikesGiven - 1);

    // The map zoomed in: 1998's arrows on its edges where there is more map that way; one pressed moves the map.
    while (minimap.ZoomOut())
    {
    }

    Frames(1);
    CHECK(DeckElements(*deck, "edge").empty());
    REQUIRE(minimap.ZoomIn());
    Frames(1);
    const std::vector<Rml::Element*> edges = DeckElements(*deck, "edge");
    REQUIRE(!edges.empty());
    const std::array<int32_t, 2> scrolled = {minimap.ScrollX, minimap.ScrollY};
    const Rml::Vector2f onEdge = PixelMiddle(*edges.front());
    MCScreenInput::PixelMove(onEdge.x, onEdge.y, DeckFrame);
    MCScreenInput::PixelButton(SDL_BUTTON_LEFT, true, onEdge.x, onEdge.y, DeckFrame);
    MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, onEdge.x, onEdge.y, DeckFrame);
    Frames(1);
    CHECK(scrolled != (std::array<int32_t, 2>{minimap.ScrollX, minimap.ScrollY}));

    while (minimap.ZoomOut())
    {
    }

    Frames(1);
    CHECK(DeckElements(*deck, "edge").empty());

    // DATA's tab opens its page; again, closes it.
    std::vector<Rml::Element*> tabs = DeckElements(*deck, "tab");
    REQUIRE(tabs.size() == 3u);
    ClickDeck(*tabs.front());
    Frames(1);
    CHECK(iface->Battle().Page == MCTacmapPage::Info);
    CHECK(deck->ElementById("page").has_value());
    tabs = DeckElements(*deck, "tab");
    ClickDeck(*tabs.front());
    Frames(1);
    CHECK(iface->Battle().Page == MCTacmapPage::Map);

    // CLASSIC drops the deck; MODERN makes it again.
    iface->SetStyle(MCInterfaceStyle::Classic);
    Frames(1);
    CHECK(ShownDeck() == nullptr);
    CHECK(!iface->DeckHasMouse());
    iface->SetStyle(MCInterfaceStyle::Modern);
    Frames(2);
    deck = ShownDeck();
    REQUIRE(deck != nullptr);
    CHECK_EQ(static_cast<std::ptrdiff_t>(DeckElements(*deck, "unit").size()), inPlay);
    std::cout << std::format("  deck: {} cards, strikes left {}\n", inPlay, HomeCommander()->NumSmallStrikes);
}

/// <summary>
/// Port-only (Redux HD; SPEC-menus.md, MODERN's DATA): DATA shows 1998's schematic at three quarters of its size, its
/// picture made in the load: FRONT the silhouette, the front armor and the internal structure, each part tinted its
/// colour, a hit changing a part's colour alone; REAR the rear outline and armor; PAYLOAD 1998's list under its ranges.
/// Nothing is made again as the page shows, switches views or a part is hit.
/// </summary>
TEST_CASE_ISOLATED("game: MODERN's DATA shows 1998's schematic made in the load, tinted for damage, and PAYLOAD")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Modern); };
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    Frames(2);
    const std::shared_ptr<MCBattleDeck> deck = ShownDeck();
    REQUIRE(deck != nullptr);

    // The schematics made in the load, one for each part diagram on the map.
    const size_t made = MCRmlArt::DiagramsMade();
    CHECK(made > 0);

    // DATA on a mech of the force.
    const auto mech = std::ranges::find_if(iface->Battle().Force,
                                           [](const auto& unit)
                                           {
                                               const std::shared_ptr<MCBaseObject> mover = unit->Mover.lock();
                                               return unit->Active && mover != nullptr &&
                                                      mover->ObjectClass == MCObjectClass::BattleMech;
                                           });
    REQUIRE(mech != iface->Battle().Force.end());
    const std::shared_ptr<MCMover> mover = std::dynamic_pointer_cast<MCMover>((*mech)->Mover.lock());
    REQUIRE(mover != nullptr);
    iface->SetDataUnit((*mech)->PartId);
    iface->ShowPage(MCTacmapPage::Info);
    Frames(2);
    // The elements shown (a list's template, which RmlUi keeps hidden, left out).
    const auto shown = [&deck](const std::string& selector)
    {
        Rml::ElementList found;
        deck->Document()->get().QuerySelectorAll(found, selector);
        std::erase_if(found, [](Rml::Element* element) { return !element->IsVisible(); });
        return found;
    };

    const auto parts = [&shown] { return shown(".plan img.drawn"); };
    const auto views = [&shown] { return shown(".views > div"); };

    const int32_t armor = mover->NumArmorLocations();
    const int32_t body = mover->NumBodyLocations();

    // FRONT: the silhouette, the front armor, the internal structure, each a part of the schematic's picture.
    Rml::ElementList front = parts();
    CHECK_EQ(static_cast<int32_t>(front.size()), 1 + MCTacticalMap::MechFrontArmor + body);
    REQUIRE(front.size() > 1);
    CHECK(std::ranges::all_of(
        front, [](Rml::Element* part)
        { return part->GetAttribute<Rml::String>("src", "").starts_with(MCRmlArt::DiagramScheme); }));
    REQUIRE(views().size() == 3u);

    // A hit: the part's colour alone changes, to a destroyed location's.
    const auto colourOf = [](Rml::Element& part)
    {
        const Rml::Property* const colour = part.GetProperty(Rml::PropertyId::ImageColor);
        return colour != nullptr ? colour->ToString() : std::string();
    };

    const std::string whole = colourOf(*front[1]);
    mover->Armor[0].CurArmor = 0.0f;
    Frames(1);
    front = parts();
    REQUIRE(front.size() > 1);
    CHECK(colourOf(*front[1]) != whole);
    // The window as it shows (saved by --shots).
    std::cout << std::format("  {}\n", MCMenusPictures::WindowNow(*MCInput::Display(), "data-front"));

    // REAR: the rear outline over the silhouette, the rear armor.
    ClickDeck(*views()[1]);
    Frames(1);
    CHECK_EQ(static_cast<int32_t>(parts().size()), 2 + armor - MCTacticalMap::MechFrontArmor);
    std::cout << std::format("  {}\n", MCMenusPictures::WindowNow(*MCInput::Display(), "data-rear"));

    // PAYLOAD: 1998's list under its ranges, no schematic.
    ClickDeck(*views()[2]);
    Frames(1);
    CHECK(parts().empty());
    const Rml::ElementList lines = shown(".payload > div");
    REQUIRE(!lines.empty());
    CHECK(lines.front()->IsClassSet("range"));
    std::cout << std::format("  {}\n", MCMenusPictures::WindowNow(*MCInput::Display(), "data-payload"));

    // FRONT again; nothing made since the load.
    ClickDeck(*views()[0]);
    Frames(2);
    CHECK_EQ(static_cast<int32_t>(parts().size()), 1 + MCTacticalMap::MechFrontArmor + body);
    CHECK_EQ(MCRmlArt::DiagramsMade(), made);
    std::cout << std::format("  schematic: {} pictures made in the load, {} parts on FRONT, {} payload lines\n", made,
                             front.size(), lines.size());
}

/// <summary>
/// Port-only (Redux HD; SPEC-menus.md, MODERN): in a match MODERN's deck has CHAT for SALVAGE. The CHAT key (Enter)
/// opens it with its line taking the keys; a line typed and sent with Enter goes to all as the player's own, the keys
/// back with the battle; the game's own sentence typed is still the player's line; TEAM sends the next to the team;
/// Escape leaves the line, the battle seeing neither its press nor its release (no LEAVE MATCH asked).
/// </summary>
TEST_CASE_ISOLATED("game: MODERN's deck's CHAT page says a line typed in a match, to all or to the team")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28999";
    constexpr int32_t Places = 2;
    constexpr int32_t TypeFrames = 3;
    // 1998's colours of a line to all and to the team (MCGuiChatWindow::PlayerLine's).
    constexpr std::string_view ToAll = "%fc6";
    constexpr std::string_view ToTeam = "%fc4";

    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Modern); };
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch(Port, "ANN", "DECKCHAT", Places);
    REQUIRE(game != nullptr);
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    Frames(2);
    std::shared_ptr<MCBattleDeck> deck = ShownDeck();
    REQUIRE(deck != nullptr);
    MCRmlLayer& layer = MCRmlMenus::Running()->get().Deck();
    const std::vector<Rml::Element*> tabs = DeckElements(*deck, "tab");
    REQUIRE(tabs.size() == 3u);
    CHECK(tabs.back()->GetInnerRML().contains("Chat"));

    // The CHAT key: the page, its line taking the keys.
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(TypeFrames);
    CHECK(iface->Battle().Page == MCTacmapPage::Salvage);
    CHECK(layer.Typing());

    // Typed and sent: to all, the player's own line; the keys the battle's again.
    MCTestGuest::RealType("Moving up");
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(1);
    REQUIRE(!iface->Battle().Chat.empty());
    CHECK(iface->Battle().Chat.back().Text.contains("ANN"));
    CHECK(iface->Battle().Chat.back().Text.contains(std::format("{}Moving up", ToAll)));
    CHECK(!layer.Typing());

    // The game's own sentence typed: still the player's line, their name on it (its sayer and kind kept with it, never
    // read from its text).
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(TypeFrames);
    REQUIRE(layer.Typing());
    MCTestGuest::RealType("Cal has left the game.");
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(2);
    // The last line shown (RmlUi's data-for keeps its template, hidden, after the lines it made).
    const std::vector<Rml::Element*> shown = DeckElements(*deck, "line");
    const auto said =
        std::ranges::find_if(shown.rbegin(), shown.rend(), [](const Rml::Element* line) { return line->IsVisible(); });
    REQUIRE(said != shown.rend());
    REQUIRE((*said)->GetNumChildren() > 0);
    CHECK_EQ((*said)->GetChild(0)->GetInnerRML(), "ANN");
    CHECK((*said)->GetInnerRML().contains("Cal has left the game."));

    // TEAM on: the next line to the team.
    const std::vector<Rml::Element*> team = DeckElements(*deck, "team");
    REQUIRE(team.size() == 1u);
    ClickDeck(*team.front());
    Frames(1);
    CHECK(team.front()->IsClassSet("on"));
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(TypeFrames);
    REQUIRE(layer.Typing());
    MCTestGuest::RealType("Flank left");
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(1);
    CHECK(iface->Battle().Chat.back().Text.contains(std::format("{}Flank left", ToTeam)));

    // Escape leaves the line unsent, the battle still in play (its press and release the deck's).
    const size_t lines = iface->Battle().Chat.size();
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(TypeFrames);
    REQUIRE(layer.Typing());
    MCTestGuest::RealType("Never sent");
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Frames(1);
    CHECK(!layer.Typing());
    CHECK_EQ(iface->Battle().Chat.size(), lines);
    CHECK(MCTestGuest::DialogText().empty());
}

/// <summary>
/// Port-only (Redux HD; SPEC-menus.md, MODERN): a pilot on the radio in MODERN: their video plays in the deck's top
/// right corner with their callsign under it, its frames the deck's live picture, gone as the message ends; a switch to
/// CLASSIC mid-message ends it there (the pilot's voice goes on).
/// </summary>
TEST_CASE_ISOLATED("game: MODERN's deck plays a pilot's radio video in its corner while they speak")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // A pilot's movie as the radio opens it (MCRadio::PlayMessage), 1998's first pilot's first.
    constexpr std::string_view PilotMovie = "PILOT00A";
    constexpr uint32_t RadioMovieFlags = 0xfe000;
    constexpr int32_t RadioMovieBuffers = -1;
    constexpr int32_t VideoFrames = 30;
    const auto openMovie = [&]
    { return SmackOpen(GamePath(MoviePath, PilotMovie, ".smk"), RadioMovieFlags, RadioMovieBuffers); };

    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Modern); };
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    Frames(2);
    std::shared_ptr<MCBattleDeck> deck = ShownDeck();
    REQUIRE(deck != nullptr);
    const auto video = [&]() -> Rml::Element&
    {
        const MCOptionalRef<Rml::Element> element = deck->ElementById("video");
        REQUIRE(element.has_value());
        return element->get();
    };

    CHECK(!video().IsVisible());

    const std::shared_ptr<MCMover> mover = GetMoverFromPartId(FirstMech);
    REQUIRE(mover != nullptr);
    const std::shared_ptr<MCMechWarrior> pilot = mover->GetPilot();
    REQUIRE(pilot != nullptr);
    std::unique_ptr<MCSmackTag> movie = openMovie();
    REQUIRE(movie != nullptr);
    iface->PlayRadio(pilot, std::move(movie), nullptr);
    Frames(VideoFrames);
    CHECK(iface->Battle().Speaker.lock() == pilot);
    CHECK(deck->RadioShown());
    CHECK(video().IsVisible());
    CHECK(video().GetInnerRML().contains(pilot->Callsign));

    // The message over: the corner empty.
    iface->EndRadio();
    Frames(1);
    CHECK(iface->Battle().Speaker.expired());
    CHECK(!deck->RadioShown());
    CHECK(!video().IsVisible());

    // CLASSIC taken mid-message: the deck and its video gone, no one left speaking; MODERN again shows none.
    movie = openMovie();
    REQUIRE(movie != nullptr);
    iface->PlayRadio(pilot, std::move(movie), nullptr);
    Frames(1);
    CHECK(iface->Battle().Speaker.lock() == pilot);
    iface->SetStyle(MCInterfaceStyle::Classic);
    Frames(1);
    CHECK(iface->Battle().Speaker.expired());
    CHECK(ShownDeck() == nullptr);
    iface->SetStyle(MCInterfaceStyle::Modern);
    Frames(2);
    deck = ShownDeck();
    REQUIRE(deck != nullptr);
    CHECK(!deck->RadioShown());
    CHECK(!video().IsVisible());
}

namespace
{
    /// <summary>CLASSIC's words as the deck's layer shows them; none when none shows.</summary>
    std::shared_ptr<MCClassicWords> ShownWords()
    {
        const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
        const MCOptionalRef<MCRmlScreen> top = menus.has_value() ? menus->get().Deck().Top() : std::nullopt;
        return top.has_value() ? std::dynamic_pointer_cast<MCClassicWords>(top->get().shared_from_this()) : nullptr;
    }

    /// <summary>The words the screen sets now, as shown.</summary>
    std::vector<Rml::Element*> ShownWordElements(const MCClassicWords& words)
    {
        Rml::ElementList found;
        words.Document()->get().GetElementsByClassName(found, "word");
        // Those past the words now are hidden with their clips, kept for later.
        std::erase_if(found, [](Rml::Element* word)
                      { return word->GetParentNode()->GetComputedValues().display() == Rml::Style::Display::None; });
        return found;
    }

    /// <summary>The shown word whose text is <paramref name="text"/>; none without one.</summary>
    Rml::Element* WordElement(const MCClassicWords& words, const std::string& text)
    {
        for (Rml::Element* word : ShownWordElements(words))
        {
            if (word->GetInnerRML() == text)
            {
                return word;
            }
        }

        return nullptr;
    }

    /// <summary>The shown word whose letters hold <paramref name="text"/>; none without one.</summary>
    Rml::Element* WordHolding(const MCClassicWords& words, const std::string& text)
    {
        for (Rml::Element* word : ShownWordElements(words))
        {
            if (word->GetInnerRML().contains(text))
            {
                return word;
            }
        }

        return nullptr;
    }

    /// <summary>A match's chat box on the map (MCTacticalMap's): its top left and size.</summary>
    constexpr int32_t ChatLeft = 6;
    constexpr int32_t ChatTop = 0x22;
    constexpr int32_t ChatWidth = 0x82;
    constexpr int32_t ChatHeight = 0x99;
    /// <summary>The tests' window, and a larger one the battle's words are shown larger in.</summary>
    constexpr MCMenusPictures::MCWindowSize TestWindow{.Width = 640, .Height = 480};
    constexpr MCMenusPictures::MCWindowSize LargeChatWindow{.Width = 1280, .Height = 960};
    /// <summary>INTERFACE SIZE in it (percent): the battle drawn twice as large.</summary>
    constexpr int32_t LargeChatInterfaceSize = 200;
    /// <summary>Where the typed line's letters start and its first line's top (MCGuiChatInput's; CLASSIC's top).</summary>
    constexpr int32_t TypedLeft = 0x14;
    constexpr int32_t TypedTop = MCClassicTokens::ChatBox::TextTop;
    /// <summary>The chat's lines in the test: to all, a player's, the one typed (none in another word).</summary>
    const std::string ToAll = "YANKEE TWO";
    const std::string Said = "XRAY FOUR";
    const std::string Typed = "ZULU NINE";
    /// <summary>Saira's box from 1998's letters' top left at the floor: a pixel left, two up (the Data look).</summary>
    constexpr int32_t DataLeft = -1;
    constexpr int32_t DataUp = -2;
}

namespace
{
    /// <summary>
    /// Mission 1 played in <paramref name="style"/>, each page shown (MODERN's DATA in its three views): the menus'
    /// letters made in play from its first frame on (MCRmlRecorder's LettersUse), each listed.
    /// </summary>
    std::vector<MCFirstUse> LettersMadeInPlay(MCInterfaceStyle style)
    {
        MCTestGame::BootOptions.Started = [style] { TacticalInterface()->SetStyle(style); };
        REQUIRE(MCTestGame::StartMission(1));
        const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
        Frames(2);
        const std::shared_ptr<MCBattleDeck> deck = ShownDeck();
        REQUIRE((deck != nullptr) == (style == MCInterfaceStyle::Modern));
        REQUIRE((ShownWords() != nullptr) == (style == MCInterfaceStyle::Classic));
        std::vector<MCFirstUse> letters;
        const auto take = [&letters]
        {
            for (MCFirstUse& use : MCFirstUses::Take())
            {
                if (use.Kind == MCFirstUseKind::Build && use.What.starts_with(MCRmlRecorder::LettersUse))
                {
                    letters.push_back(std::move(use));
                }
            }
        };

        take();

        for (const MCTacmapPage page : {MCTacmapPage::Info, MCTacmapPage::Mission, MCTacmapPage::Salvage})
        {
            iface->ShowPage(page);
            Frames(2);

            if (page == MCTacmapPage::Info && deck != nullptr)
            {
                Rml::ElementList views;
                deck->Document()->get().QuerySelectorAll(views, ".views > div");
                std::erase_if(views, [](Rml::Element* element) { return !element->IsVisible(); });
                REQUIRE(!views.empty());

                for (Rml::Element* view : views)
                {
                    ClickDeck(*view);
                    Frames(2);
                }
            }

            take();
        }

        for (const MCFirstUse& use : letters)
        {
            std::cout << std::format("  frame {}: {} ({:.2f} ms)\n", use.Frame, use.What, use.Ms);
        }

        return letters;
    }
}

/// <summary>
/// Port-only (SPEC-first-use.md): MODERN's deck makes none of the menus' letters in play, from its first frame on, as
/// each page and DATA's views first show: a font's letters at each size its pages use are made in the load.
/// </summary>
TEST_CASE_ISOLATED("game: MODERN's deck makes none of its letters in play as its pages first show")
{
    if (MCTestGame::Available())
    {
        CHECK(LettersMadeInPlay(MCInterfaceStyle::Modern).empty());
    }
}

/// <summary>
/// Port-only (SPEC-first-use.md): CLASSIC's words make none of the menus' letters in play, from its first frame on, as
/// each page first shows: each look's letters (a callsign's, an objective's number's) are made in the load.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's words make none of their letters in play as its pages first show")
{
    if (MCTestGame::Available())
    {
        CHECK(LettersMadeInPlay(MCInterfaceStyle::Classic).empty());
    }
}

/// <summary>
/// Port-only (Redux HD; SPEC-menus.md, CLASSIC's first step): mission 1 in CLASSIC sets 1998's words in the menus'
/// letters, on the deck's layer at the mission's unit: each card in play's callsign; the status line, at 1998's place;
/// none taking the mouse, a move over a word the battle's; a match's chat box, its lines and its typed line with the
/// caret. MODERN drops them and fits its layer, CLASSIC makes them again; with 1998's bitmap letters (tests only) none
/// are made.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC sets 1998's battle words in the menus' letters at their places, taking no clicks")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Classic); };
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface->Style() == MCInterfaceStyle::Classic);
    Frames(2);
    std::shared_ptr<MCClassicWords> words = ShownWords();
    REQUIRE(words != nullptr);
    CHECK(MCClassicWords::Catching());
    const MCRmlMenus& menus = MCRmlMenus::Running()->get();
    CHECK_EQ(menus.Deck().Unit(), menus.Mission().Unit());

    // Each card in play's callsign.
    int callsigns = 0;

    for (const std::shared_ptr<MCForceUnit>& unit : iface->Battle().Force)
    {
        const std::shared_ptr<MCBaseObject> object = unit->Mover.lock();
        const auto mover = std::dynamic_pointer_cast<MCMover>(object);
        const std::shared_ptr<MCMechWarrior> pilot = mover != nullptr ? mover->GetPilot() : nullptr;

        if (unit->Active && mover != nullptr && mover->ObjectClass == MCObjectClass::BattleMech && pilot != nullptr &&
            !pilot->Callsign.empty())
        {
            if (WordElement(*words, pilot->Callsign) == nullptr)
            {
                std::cout << std::format("  no word for the callsign {}\n", pilot->Callsign);
            }

            CHECK(WordElement(*words, pilot->Callsign) != nullptr);
            callsigns++;
        }
    }

    CHECK(callsigns > 0);

    // The status line, at 1998's place: its letters' top left (21, 226) on the map, Saira's box a pixel left, two up.
    const std::shared_ptr<MCTacticalMap> map = TacticalMap();
    REQUIRE(map != nullptr);
    const std::string status = map->StatusText.value_or(LoadGameString(0x97, 0xfe));
    Rml::Element* const line = WordElement(*words, status);
    std::cout << std::format("  the status line: {}\n", status);
    REQUIRE(line != nullptr);
    const float unit = menus.Deck().Unit();
    const Rml::Vector2f at = line->GetAbsoluteOffset(Rml::BoxArea::Border) / unit;
    CHECK_EQ(static_cast<int>(std::lround(at.x)), map->GlobalX() + 0x15 + DataLeft);
    CHECK_EQ(static_cast<int>(std::lround(at.y)), map->GlobalY() + 0xe2 + DataUp);

    // No word takes the mouse: over one, the battle is over what lies there.
    const Rml::Vector2f middle = PixelMiddle(*line);
    MCScreenInput::PixelMove(middle.x, middle.y, DeckFrame);
    Frames(1);
    CHECK(!menus.Deck().MouseOver());

    // A match's chat box, in 1998's letters (the briefing chat's): a line to all; a player's, the sender's name in their
    // colour and the text running on from it in another; the typed line at 1998's place, its caret after its last
    // letter.
    const MCGuiHandle<MCGuiChatWindow> chat =
        MCGuiTree::MakeChild<MCGuiChatWindow>(*ScreenWindow(), ChatLeft, ChatTop, ChatWidth, ChatHeight);
    REQUIRE(MCGuiTree::Alive(chat));
    chat->ShowGuiWindow(true);
    chat->AddLine(MCGuiChatWindow::NoticeLine(ToAll));
    chat->AddLine(MCGuiChatWindow::PlayerLine(0, Said, -1));
    MCGuiChatInput& input = *chat->ChatInput;
    input.Text = Typed;
    input.SetCursorPos(static_cast<int32_t>(input.Text.size()));
    input.CursorVisible = false;
    Frames(1);
    CHECK(WordElement(*words, ToAll) != nullptr);
    Rml::Element* const said = WordHolding(*words, Said);
    REQUIRE(said != nullptr);
    std::cout << std::format("  a player's line: {}\n", said->GetInnerRML());
    REQUIRE_EQ(said->GetNumChildren(), 2);
    CHECK(said->GetChild(1)->GetAbsoluteLeft() > said->GetAbsoluteLeft());
    CHECK(said->GetProperty<Rml::String>("font-family") != said->GetChild(1)->GetProperty<Rml::String>("font-family"));
    Rml::Element* const typed = WordHolding(*words, Typed);
    REQUIRE(typed != nullptr);
    const Rml::Vector2f typedAt = typed->GetAbsoluteOffset(Rml::BoxArea::Border) / unit;
    CHECK_EQ(static_cast<int>(std::lround(typedAt.x)), input.GlobalX() + TypedLeft);
    CHECK_EQ(static_cast<int>(std::lround(typedAt.y)), input.GlobalY() + TypedTop);
    const auto shownCarets = [&words]
    {
        Rml::ElementList found;
        words->Document()->get().GetElementsByClassName(found, "caret");
        std::erase_if(found, [](Rml::Element* caret) { return !caret->IsVisible(); });
        return found;
    };

    REQUIRE_EQ(shownCarets().size(), size_t{1});
    const Rml::Vector2f caretAt = shownCarets().front()->GetAbsoluteOffset(Rml::BoxArea::Border) / unit;
    CHECK_EQ(static_cast<int>(std::lround(caretAt.x)), input.GlobalX() + input.CursorX);
    // The caret blinks: none in the phase 1998 drew it in the ground's colour.
    input.CursorVisible = true;
    Frames(1);
    CHECK(shownCarets().empty());
    input.CursorVisible = false;
    Frames(1);

    // The window as it shows (saved by --shots).
    std::cout << std::format("  {}\n", MCMenusPictures::WindowNow(*MCInput::Display(), "classic-words"));
    MCGuiTree::Close(*chat);

    // MODERN drops them and fits its layer; CLASSIC makes them again.
    iface->SetStyle(MCInterfaceStyle::Modern);
    Frames(1);
    CHECK(!MCClassicWords::Catching());
    CHECK(ShownWords() == nullptr);
    iface->SetStyle(MCInterfaceStyle::Classic);
    Frames(2);
    words = ShownWords();
    REQUIRE(words != nullptr);
    CHECK(!ShownWordElements(*words).empty());
    CHECK_EQ(menus.Deck().Unit(), menus.Mission().Unit());

    // With 1998's bitmap letters, none.
    iface->SetStyle(MCInterfaceStyle::Modern);
    MCClassicWords::SetBitmapLetters(true);
    iface->SetStyle(MCInterfaceStyle::Classic);
    Frames(1);
    CHECK(!MCClassicWords::Catching());
    CHECK(ShownWords() == nullptr);
    Frames(1);
    std::cout << std::format("  {}\n", MCMenusPictures::WindowNow(*MCInput::Display(), "classic-bitmap"));
    MCClassicWords::SetBitmapLetters(false);
}

/// <summary>
/// Port-only (Redux HD; CLASSIC's words): DATA's PAYLOAD list in CLASSIC as 1998 wrote it (you, 9 Dec, a LAN match:
/// "the data payload for a mech has issues"): each weapon's range icon its shape in its range's colour, no "{" letter;
/// its name in the blue font's colour (0xe3), where 1998's letters stood; the lines past the list's box cut off, not
/// over the FRONT and REAR buttons. A match's chat line, clicked, shows its caret at once ("slow to show the cursor").
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's PAYLOAD list draws 1998's range icons and colours, cut at its box; a chat line's "
                   "caret shows at once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Classic); };
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    Frames(2);
    const auto mech = std::ranges::find_if(iface->Battle().Force,
                                           [](const auto& unit)
                                           {
                                               const std::shared_ptr<MCBaseObject> mover = unit->Mover.lock();
                                               return unit->Active && mover != nullptr &&
                                                      mover->ObjectClass == MCObjectClass::BattleMech;
                                           });
    REQUIRE(mech != iface->Battle().Force.end());
    const auto mover = std::dynamic_pointer_cast<MCMover>((*mech)->Mover.lock());
    REQUIRE(mover != nullptr);
    iface->SetDataUnit((*mech)->PartId);
    iface->ShowPage(MCTacmapPage::Info);
    Frames(1);
    const std::shared_ptr<MCTacticalMap> map = TacticalMap();
    REQUIRE(map != nullptr);
    map->SetDataDisplayMode(2, 0);
    Frames(2);
    const std::shared_ptr<MCClassicWords> words = ShownWords();
    REQUIRE(words != nullptr);
    std::cout << std::format("  {}\n", MCMenusPictures::WindowNow(*MCInput::Display(), "classic-payload"));

    // The weapons: an icon each, its name beside it in 1998's blue, no brace.
    int weapons = 0;
    std::string firstWeapon;

    for (const MCTacticalMap::MCPayloadLine& line : MCTacticalMap::PayloadOf(*mover))
    {
        if (line.Kind == MCTacticalMap::MCPayloadLine::MCKind::Weapon)
        {
            firstWeapon = weapons == 0 ? line.Name : firstWeapon;
            weapons++;
        }
    }

    REQUIRE(weapons > 0);
    Rml::ElementList icons;
    words->Document()->get().GetElementsByClassName(icons, "icon");
    std::erase_if(icons, [](Rml::Element* icon) { return !icon->IsVisible(); });
    CHECK_EQ(static_cast<int>(icons.size()), weapons);
    const std::vector<Rml::Element*> shown = ShownWordElements(*words);
    CHECK(std::ranges::none_of(shown, [](Rml::Element* word) { return word->GetInnerRML().contains('{'); }));
    Rml::Element* const name = WordElement(*words, firstWeapon);
    REQUIRE(name != nullptr);
    CHECK(name->IsClassSet("palette"));
    // The blue font's letters are the palette's 0xe3.
    const Rml::Colourb blue = name->GetComputedValues().color();
    CHECK_EQ(std::format("#{:02x}{:02x}{:02x}", blue.red, blue.green, blue.blue), MCClassicWords::PaletteColour(0xe3));

    // Every word cut at its clip, the list's box (RmlUi cuts overflow only where it counts some).
    for (Rml::Element* word : shown)
    {
        CHECK(word->GetParentNode()->GetComputedValues().clip() == Rml::Style::Clip::Type::Always);
    }

    // A match's chat line given the keys: its caret at once, not half a second on.
    const MCGuiHandle<MCGuiChatWindow> chat =
        MCGuiTree::MakeChild<MCGuiChatWindow>(*ScreenWindow(), ChatLeft, ChatTop, ChatWidth, ChatHeight);
    REQUIRE(MCGuiTree::Alive(chat));
    chat->ShowGuiWindow(true);
    MCGuiChatInput& input = *chat->ChatInput;
    GuiSystem().SetText(std::weak_ptr<MCGuiObject>(chat->ChatInput.Lock()));
    CHECK(!input.CursorVisible);
    Frames(1);
    Rml::ElementList carets;
    words->Document()->get().GetElementsByClassName(carets, "caret");
    std::erase_if(carets, [](Rml::Element* caret) { return !caret->IsVisible(); });
    REQUIRE(!carets.empty());

    // The chat in 1998's letters (the briefing's, the user's, 9 Dec): the caret where 1998 drew it, as low empty as with
    // a letter typed; the typed line the briefing box's 3 pixels under its top; the history in from the box's left.
    const auto topOf = [](Rml::Element& word) { return word.GetProperty<float>("top"); };
    const auto leftOf = [](Rml::Element& word) { return word.GetProperty<float>("left"); };
    const float emptyCaretTop = topOf(*carets.front()->GetParentNode());
    CHECK_EQ(emptyCaretTop, static_cast<float>(MCClassicTokens::ChatBox::CaretTop));
    input.Text = "a";
    input.SetCursorPos(1);
    Frames(1);
    Rml::Element* const typed = WordElement(*words, "a");
    REQUIRE(typed != nullptr);
    CHECK(typed->GetProperty<Rml::String>("font-family").starts_with("mc-"));
    CHECK_EQ(topOf(*typed), static_cast<float>(MCClassicTokens::ChatBox::TextTop));
    carets.clear();
    words->Document()->get().GetElementsByClassName(carets, "caret");
    std::erase_if(carets, [](Rml::Element* caret) { return !caret->IsVisible(); });
    REQUIRE(!carets.empty());
    CHECK_EQ(topOf(*carets.front()->GetParentNode()), emptyCaretTop);
    chat->AddLine(MCGuiChatWindow::NoticeLine("Over here"));
    Frames(1);
    Rml::Element* const line = WordHolding(*words, "Over here");
    REQUIRE(line != nullptr);
    CHECK(line->GetProperty<Rml::String>("font-family").starts_with("mc-"));
    CHECK_EQ(leftOf(*line), static_cast<float>(MCClassicTokens::Campaign::ChatInset));

    // In a larger window, 1998's letters as large as the 1998 picture under them (the user's, 10 Dec: "the font is way
    // too small"): each word scaled by the layer's unit from its top left, the window's other words not.
    const int32_t interfaceSize = std::exchange(GInterfaceSize, LargeChatInterfaceSize);
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), LargeChatWindow.Width, LargeChatWindow.Height));
    Frames(MCMenusPictures::MenusSettleFrames);
    const float unit = words->Document()->get().GetContext()->GetDensityIndependentPixelRatio();
    CHECK(unit > 1.0f);
    Rml::Element* const scaled = WordHolding(*words, "Over here");
    REQUIRE(scaled != nullptr);
    const Rml::Property* const transform = scaled->GetLocalProperty(Rml::PropertyId::Transform);
    REQUIRE(transform != nullptr);
    CHECK_EQ(transform->ToString(), std::format("scale({}, {})", unit, unit));
    CHECK_EQ(scaled->GetProperty<float>("transform-origin-x"), 0.0f);
    std::cout << std::format("  {}\n", MCMenusPictures::WindowNow(*MCInput::Display(), "classic-chat"));
    GInterfaceSize = interfaceSize;
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), TestWindow.Width, TestWindow.Height));
    Frames(MCMenusPictures::MenusSettleFrames);
    GuiSystem().ReleaseText();
    MCGuiTree::Close(*chat);
}
