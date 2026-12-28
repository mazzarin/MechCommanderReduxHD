#include "stdafx.h"
#include "GuiTree.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "MCMenusPictures.h"
#include "MCTestGuest.h"
#include "RemadeScreens.h"
#include "TestGame.h"
#include "ai/MCTacticalOrder.h"
#include "camera/MCCamera.h"
#include "camera/MCMainWindow.h"
#include "camera/MCViewWindow.h"
#include "engine/MCByteFlag.h"
#include "gui/MCGuiChatWindow.h"
#include "gui/MCUpdateDisplay.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCLogChat.h"
#include "network/MCMultiPlayer.h"
#include "gui/MCFloatHelp.h"
#include "gui/MCGuiEvent.h"
#include "gui/MCGuiScrollTextObject.h"
#include "gui/MCGuiFont.h"
#include "gui/MCUpdateDisplay.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCHardwareCursor.h"
#include "iface/MCBattleDeck.h"
#include "iface/MCBattleModel.h"
#include "iface/MCBattleNotice.h"
#include "iface/MCCommandParser.h"
#include "iface/MCFriendlyMechIcon.h"
#include "iface/MCMechBar.h"
#include "iface/MCOrderSink.h"
#include "iface/MCRangeRings.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFirstUse.h"
#include "lib/MCFitIniFile.h"
#include "main/MCGameStrings.h"
#include "logistics/MCSettingsModel.h"
#include "main/MCGamePaths.h"
#include "main/MCHdSettings.h"
#include "mission/MCMission.h"
#include "mission/MCSalvageLines.h"
#include "mission/MCScenario.h"
#include "network/MCMatchFeatures.h"
#include "object/MCBattleMech.h"
#include "object/MCMoverParts.h"
#include "object/MCCommander.h"
#include "object/MCForces.h"
#include "object/MCGroundVehicle.h"
#include "object/MCGroundVehicleGameSystem.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "platform/MCPresenter.h"
#include "platform/MCSmacker.h"
#include "sprite/MCHdArt.h"
#include "terrain/MCMinimap.h"
#include "terrain/MCTacticalMap.h"
#include "ui/MCRmlArt.h"
#include "terrain/MCTerrain.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlRecorder.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/ElementDocument.h>

#include <charconv>
#include <fstream>
#include <map>
#include <typeinfo>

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

    /// <summary>Sends the interface <paramref name="key"/>, a scan code with its modifiers, down or up.</summary>
    void SendBoundKey(uint32_t key, bool down)
    {
        MCGuiEvent event;
        event.Clear();
        event.Type = down ? MCGuiEventType::KeyDown : MCGuiEventType::KeyUp;
        event.ScanCode = static_cast<int16_t>(key & KeyCodeBits);
        event.ShiftKey = (key & KeyShift) != 0 ? 1 : 0;
        event.CtrlKey = (key & KeyCtrl) != 0 ? 1 : 0;
        event.AltKey = (key & KeyAlt) != 0 ? 1 : 0;
        TacticalInterface()->HandleEvent(event);
    }

    /// <summary>Sends the interface the key <paramref name="command"/> is bound to, going down or coming up.</summary>
    void SendCommandKey(MCKeyCommand command, bool down)
    {
        SendBoundKey(TacticalInterface()->Key(command), down);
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
    // From the salvage on again on 15 Dec, the knocked-out Uller's smoke rolling dice of its own (MCShowDice). Its first
    // three again for OB-310, the palette's arrow pushed over the open palette until the tour closes it. The four with the
    // DATA page again for OB-322, the rank further from the callsign.
    constexpr auto RecordedLegs = std::to_array<MCRecordedLeg>({
        {"the objectives revealed", 0xcf698941},
        {"pages by key", 0x20991eef},
        {"pages by tab", 0xd734047e},
        {"palette and map hidden", 0xc6f27e4d},
        {"palette and map back", 0x99169d99},
        {"cards pick", 0x79cf495f},
        {"box select", 0x846cd68a},
        {"card orders", 0xc6f944fa},
        {"data views", 0x9be7610c},
        {"lance linked", 0x27b3693b},
        {"point killed", 0xa3254ecd},
        {"refit hover", 0x3c746a1b},
        {"support by key", 0xddf9013f},
        {"support by click", 0x40fdb3fa},
        {"salvage", 0x1ca53c66},
        {"map zoom and click", 0xf0307e88},
    });
    constexpr uint32_t RecordedTour = 0x3be49004;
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

namespace
{
    /// <summary>A visible piece of the interface: where it is on the screen, in the screen's pixels.</summary>
    struct MCShownPiece
    {
        int32_t X = 0;
        int32_t Y = 0;
        int32_t Width = 0;
        int32_t Height = 0;
        /// <summary>Whether none of its children show (a window's own box may pass the screen's edge).</summary>
        bool Leaf = true;
        /// <summary>Whether it follows a unit on the battlefield instead of keeping to the screen (a hover tag).</summary>
        bool OnTheField = false;
    };

    /// <summary>
    /// Adds <paramref name="object"/>'s visible children, and theirs, to <paramref name="pieces"/>, each by its class and
    /// its place among its parent's children under <paramref name="path"/>; whether there were any.
    /// </summary>
    bool AddShownPieces(MCGuiObject& object, const std::string& path, std::map<std::string, MCShownPiece>& pieces)
    {
        size_t place = 0;
        bool any = false;

        for (const std::shared_ptr<MCGuiObject>& child : object.Children())
        {
            const size_t at = place++;

            if (child == nullptr || child->IsHidden())
            {
                continue;
            }

            any = true;
            MCGuiObject& piece = *child;
            const std::string name = std::format("{}/{}#{}", path, typeid(piece).name(), at);
            const bool leaf = !AddShownPieces(piece, name, pieces);
            pieces[name] = {.X = piece.GlobalX(),
                            .Y = piece.GlobalY(),
                            .Width = piece.Width(),
                            .Height = piece.Height(),
                            .Leaf = leaf,
                            .OnTheField = dynamic_cast<MCFloatHelp*>(&piece) != nullptr};
        }

        return any;
    }

    /// <summary>The interface's visible pieces (<see cref="AddShownPieces"/>).</summary>
    std::map<std::string, MCShownPiece> ShownPieces()
    {
        std::map<std::string, MCShownPiece> pieces;
        AddShownPieces(*ScreenWindow(), "", pieces);
        return pieces;
    }

    /// <summary>
    /// The window's pixels, from corner to corner, moved over as play does: how many sampled ones put the game's cursor
    /// on another screen pixel than the one shown there (MCPresentViewport's place for the screen, each way on its own).
    /// Over the map the picture is moved by up to half a window's pixel to its drawn grid (pixels.hlsli's WindowPixel), the
    /// mouse with it: either side of that is the pixel shown.
    /// </summary>
    int32_t MovesOffTheirPixel(const MCMenusPictures::MCWindowSize& window)
    {
        constexpr int32_t Samples = 41;
        constexpr int32_t RowStep = 7;
        const int32_t columns = ScreenWindow()->Width();
        const int32_t rows = ScreenWindow()->Height();
        // The window as it is: an odd size on a screen of two pixels a point is a pixel more.
        int width = window.Width;
        int height = window.Height;
        CHECK(SDL_GetWindowSizeInPixels(&MCInput::Display()->Window(), &width, &height));
        const MCViewport shown = MCPresentViewport(width, height, columns, rows, {});
        const double halfAcross = 0.5 * columns / shown.W;
        const double halfDown = 0.5 * rows / shown.H;
        const auto holds = [](int32_t cursor, double at, double half)
        { return cursor >= static_cast<int32_t>(at - half) && cursor <= static_cast<int32_t>(at + half); };
        int32_t off = 0;

        for (int32_t i = 0; i < Samples; i++)
        {
            const int32_t x = (window.Width - 1) * i / (Samples - 1);
            const int32_t y = (window.Height - 1) * ((i * RowStep) % Samples) / (Samples - 1);
            const double across = (x + 0.5 - shown.X) * columns / shown.W;
            const double down = (y + 0.5 - shown.Y) * rows / shown.H;

            // The bars beside a screen the window can't hold whole take the mouse to its edge, which edge scrolling reads.
            if (across < 0.0 || down < 0.0 || across >= columns || down >= rows)
            {
                continue;
            }

            PixelMove(static_cast<float>(x), static_cast<float>(y), FrameSeconds);
            MCTestGame::RunFrame(FrameSeconds);

            if (!holds(MouseScreenX, across, halfAcross) || !holds(MouseScreenY, down, halfDown))
            {
                std::cout << std::format("  window {},{}: cursor {},{}, shown {:.2f},{:.2f}\n", x, y, MouseScreenX,
                                         MouseScreenY, across, down);
                off++;
            }
        }

        return off;
    }
}

/// <summary>
/// A tool: --battle-shots &lt;folder&gt; saves CLASSIC's battle interface, mission 1's pages, cards, support counts and
/// salvage in turn, in a --window of WxH pixels (1920x1080 without), with --hd-pack's HD art (none without), at
/// --interface-size's percent (AUTO without); --campaign-pick &lt;id&gt; plays the first mission of the game folder's fan
/// campaign &lt;id&gt; instead (no salvage). --every-state adds the views, supports, radio, chat, pause and the rest, and
/// checks the mouse over the window. Beside each picture, a .txt of the visible pieces' places.
/// </summary>
TEST_CASE_ISOLATED("tool: --battle-shots shoots CLASSIC's battle interface, page by page")
{
    const std::optional<std::string_view> folder = MCTest::Option("battle-shots");

    if (!folder.has_value() || !MCTestGame::Available())
    {
        return;
    }

    const std::filesystem::path shots = std::filesystem::absolute(std::filesystem::path(*folder));
    std::filesystem::create_directories(shots);
    const std::optional<std::string_view> pack = MCTest::Option("hd-pack");
    const std::filesystem::path packFolder =
        pack.has_value() ? std::filesystem::absolute(std::filesystem::path(*pack)) : std::filesystem::path();
    MCMenusPictures::MCWindowSize window{1920, 1080};

    if (const std::optional<std::string_view> asked = MCTest::Option("window"); asked.has_value())
    {
        const size_t x = asked->find('x');
        REQUIRE(x != std::string_view::npos);
        std::from_chars(asked->data(), asked->data() + x, window.Width);
        std::from_chars(asked->data() + x + 1, asked->data() + asked->size(), window.Height);
    }

    MCRenderer::RequestGpuDrawing(MCGpuDrawing::On);
    MCTestGame::BootOptions.Started = [&]
    {
        GInterfaceSize = AutoInterfaceSize;

        if (const std::optional<std::string_view> size = MCTest::Option("interface-size"); size.has_value())
        {
            std::from_chars(size->data(), size->data() + size->size(), GInterfaceSize);
        }

        GHdArt = pack.has_value() ? 1 : 0;
        MCMenusPictures::SetSmoothFontFromOption();
        MCHdArt::SetPackFolder(packFolder);
    };

    if (const std::optional<std::string_view> campaign = MCTest::Option("campaign-pick"); campaign.has_value())
    {
        REQUIRE(MCTestGame::StartLogistics());
        MCTestGuest::NewFromCampaigns(*campaign, MCSaves::MCCampaign::Original);
        REQUIRE(MCRemadeTest::CrewAndDeploy("the fan campaign's first mission") > 0);
        REQUIRE(MCRemadeTest::Press(MCRemadeTest::CampaignScreen(MCCampaignScreen::MCTab::Briefing), "begin"));
        REQUIRE(MCTestGame::CampaignScenarioStarts());
    }
    else
    {
        REQUIRE(MCTestGame::StartMission(1));
    }

    TacticalInterface()->SetStyle(MCInterfaceStyle::Classic);
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), window.Width, window.Height));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    MCTestGame::ParkCursor();
    HomeCommander()->SetNumSmallStrikes(StrikesGiven);
    HomeCommander()->SetNumSensorStrikes(StrikesGiven);
    Frames(SettleFrames);
    std::cout << std::format("  {}x{}: {} lines\n", window.Width, window.Height, ScreenWindow()->Height());
    const auto shoot = [&](std::string_view name)
    {
        Frames(SettleFrames);
        CHECK(MCTestGame::SaveWholeWindow(shots / std::format("{}.png", name)));
        std::ofstream pieces(shots / std::format("{}.txt", name));
        pieces << std::format("screen 0 0 {} {}\n", ScreenWindow()->Width(), ScreenWindow()->Height());

        for (const auto& [piece, at] : ShownPieces())
        {
            pieces << std::format("{} {} {} {} {}\n", piece, at.X, at.Y, at.Width, at.Height);
        }
    };

    shoot("1 map");

    const std::shared_ptr<MCFriendlyMechIcon> firstCard = iface->MechBar->GetButton(0);
    REQUIRE(firstCard != nullptr);
    ClickMiddle(*firstCard);
    PressCommandKey(MCKeyCommand::InfoPage);
    shoot("2 data");
    PressCommandKey(MCKeyCommand::MissionPage);
    shoot("3 mission");

    if (MCTest::Option("campaign-pick").has_value())
    {
        return;
    }

    if (MCTest::Option("every-state").has_value())
    {
        const std::shared_ptr<MCTacticalMap> map = TacticalMap();
        const std::shared_ptr<MCGuiObject> strip = map->TabStrip.Lock();
        const auto [viewX, viewY] = Middle(*MainHolder()->GetActivePane());
        PressCommandKey(MCKeyCommand::InfoPage);
        ClickMiddle(*map->DataButtons[PayloadButton]);
        shoot("5 payload");
        ClickMiddle(*map->DataButtons[RearButton]);
        shoot("6 rear");
        PressCommandKey(MCKeyCommand::MapPage);
        PressCommandKey(MCKeyCommand::TacticalMapZoomIn);
        shoot("7 map zoomed");
        PressCommandKey(MCKeyCommand::TacticalMapZoomOut);
        PressCommandKey(MCKeyCommand::SelectVisible);
        shoot("8 all picked");

        // The clock of a mission with a time limit, and a support called, its timer on the battlefield.
        constexpr int32_t ClockSeconds = 600;
        const int32_t limit = Scenario()->TimeLimit;
        Scenario()->TimeLimit = ClockSeconds;
        ClickMiddle(*map->ArtilleryButtons[SmallStrikeButton]);
        SendMouse(MCGuiEventType::MouseMove, viewX, viewY, false);
        shoot("9 support armed, clock");
        Click(viewX, viewY);
        Frames(SettleFrames);
        shoot("10 support called");
        Frames(StrikeFrames);
        Scenario()->TimeLimit = limit;

        // A lance linked, its plate on the bar.
        iface->ClearMechSelection();
        ClickMiddle(Card(FirstMech));
        ClickMiddle(Card(SecondMech), true);
        PressCommandKey(MCKeyCommand::LinkLance1);
        ClickMiddle(Card(SecondMech));
        FinishDance();
        shoot("11 lance");

        // A pilot on the radio.
        const std::shared_ptr<MCMechWarrior> pilot = GetMoverFromPartId(FirstMech)->GetPilot();
        Frames(EjectFrames);
        map->VideoWindow->SetStar(pilot);
        shoot("12 radio");
        map->VideoWindow->SetStar(nullptr);
        GRangeRings = 1;
        SendCommandKey(MCKeyCommand::RangeRings, true);
        shoot("18 range rings");
        SendCommandKey(MCKeyCommand::RangeRings, false);

        // A match's chat, made where the map makes it (MCTacticalMap::Init).
        PressCommandKey(MCKeyCommand::SalvagePage);
        const MCGuiHandle<MCGuiChatWindow> chat = MCGuiTree::MakeChild<MCGuiChatWindow>(*map, 6, 0x22, 0x82, 0x99);
        MCLogChat lines;
        lines.AddLine(MCGuiChatWindow::NoticeLine("Ann has joined the game."));
        lines.AddLine(MCGuiChatWindow::NoticeLine("Hold the ridge, I am moving up on the left."));
        chat->Read(lines);
        shoot("19 chat");
        MCGuiTree::Close(*chat);
        PressCommandKey(MCKeyCommand::MapPage);

        PressCommandKey(MCKeyCommand::TogglePalette);
        shoot("13 palette shut");
        PressCommandKey(MCKeyCommand::TogglePalette);
        PressCommandKey(MCKeyCommand::HoldTacticalMap);
        shoot("14 deck away");
        Click(strip->GlobalX() + strip->Width() / 2, strip->GlobalY() + StripTop);

        // The deck dragged by its top as far down and right as it goes, and back.
        Frames(SettleFrames);
        const int32_t gripX = map->GlobalX() + map->Width() / 2;
        const int32_t gripY = map->GlobalY() + 2;
        Drag(gripX, gripY, ScreenWindow()->Width() - 2, ScreenWindow()->Height() - 2);
        shoot("15 deck dragged");
        Drag(map->GlobalX() + map->Width() / 2, map->GlobalY() + 2, gripX, gripY);

        MCBattleNotice::Say("Saved.");
        Frames(1);
        CHECK(MCTestGame::SaveWholeWindow(shots / "16 notice.png"));
        CHECK_EQ(MovesOffTheirPixel(window), 0);
        MCTestGame::ParkCursor();
        RealKey(SDL_SCANCODE_ESCAPE);
        shoot("17 pause");
        RealKey(SDL_SCANCODE_ESCAPE);
        Frames(SettleFrames);
    }

    const std::shared_ptr<MCMover> uller = GetMoverFromPartId(Uller);
    REQUIRE(uller != nullptr);
    // A roll of 0 blows an ejected 'Mech apart instead of leaving it as salvage.
    uller->SalvageRoll = 1;

    if (const auto mech = std::dynamic_pointer_cast<MCBattleMech>(uller); mech != nullptr)
    {
        mech->HandleEjection();
    }

    Frames(EjectFrames);
    PressCommandKey(MCKeyCommand::SalvagePage);
    shoot("4 salvage");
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
/// Port fix (Redux HD): CLASSIC's battle chat has its TEAM as the planning left it, and while someone else is on the team
/// alone: as BOB, the last of them, leaves, half a line typed for him goes with him, never to SALLY, the enemy; TEAM pressed
/// in after comes out as it's drawn, a line typed for all still for all. Red before: his line stayed in the box to be said
/// to a team of one, TEAM in.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's battle chat has TEAM only with someone else on the team, whose half line goes with "
                   "them")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28744";
    constexpr int32_t Places = 3;
    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Modern); };
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch(Port, "ANN", "BATTLETEAM", Places);
    MCSessionManager& manager = *game->SessionManager;
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    MCTestGuest::Guest sally("SALLY", MCMatchRule::Supported);

    for (MCTestGuest::Guest& guest : {std::ref(bob), std::ref(sally)})
    {
        guest.Watch(MCMPMessageType::Chat);
        REQUIRE(guest.Join(*manager.DirectPlay, std::format("127.0.0.1:{}", Port)));
        REQUIRE(MCTestGuest::SettleUntil([&] { return manager.GetPlayer(guest.Id()) != nullptr; }));
    }

    game->Match.Team1Players = {manager.MyPlayerID, bob.Id(), MPMatchState::NoPlayer};
    game->Match.Team2Players = {sally.Id(), MPMatchState::NoPlayer, MPMatchState::NoPlayer};
    // TEAM chosen in the planning; CLASSIC's map made in the match, which gives it its chat.
    game->Chat.ToTeam = true;
    TacticalInterface()->SetStyle(MCInterfaceStyle::Classic);
    Frames(2);
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(2);
    const MCGuiHandle<MCGuiChatInput> input = TacticalMap()->ChatWindow->ChatInput;
    REQUIRE(GuiSystem().HasText(*input));
    CHECK(input->TeamButton->Pushed);
    CHECK(input->Text.empty());
    MCTestGuest::RealType("Ambush at");
    Frames(2);
    REQUIRE_EQ(input->Text, std::string("Ambush at"));

    const uint32_t bobId = bob.Id();
    bob.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&] { return manager.GetPlayer(bobId) == nullptr; }));
    // Entered in the frame he's gone in, before the box is drawn.
    const size_t lines = game->Chat.Lines.size();
    CHECK(game->SayInChat("Ambush at the gate", true) == MCMultiPlayer::MCSent::Nobody);
    CHECK_EQ(game->Chat.Lines.size(), lines);
    Frames(1);
    CHECK(input->Text.empty());
    CHECK(!input->TeamButton->Pushed);
    CHECK(!game->Chat.ToTeam);

    MCTestGuest::RealType("Good luck");
    input->TeamButton->Pushed = true;
    Frames(1);
    CHECK(!input->TeamButton->Pushed);
    CHECK_EQ(input->Text, std::string("Good luck"));
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    CHECK(MCTestGuest::SettleUntil([&] { return std::ranges::contains(sally.ChatHeard(), "Good luck"); }));
    CHECK(std::ranges::none_of(sally.ChatHeard(), [](const std::string& line) { return line.contains("Ambush"); }));
}

/// <summary>
/// Port-only (Redux HD): CLASSIC's chat box in a battle takes what every other chat box does, and says it as they do: an
/// accent as itself, no '%' (the chat formatter's code), an emoji as its words, which Backspace takes back whole. Red
/// before: an emoji typed there was lost, and the room's box said it.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's battle chat says an accent, a '%' and an emoji as the room's does")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29506";
    constexpr int32_t Places = 2;
    // A thumbs up with a skin tone, one emoji of two code points.
    constexpr std::string_view ThumbsUp = "\xf0\x9f\x91\x8d\xf0\x9f\x8f\xbd";
    constexpr std::string_view Before = "Ol\xc3\xa9, 50% ready";

    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Modern); };
    REQUIRE(MCTestGame::StartMission(1));
    REQUIRE(MCTestGuest::HostMatch(Port, "ANN", "BATTLECHAT", Places) != nullptr);
    // CLASSIC's map made in the match, which gives it its chat.
    TacticalInterface()->SetStyle(MCInterfaceStyle::Classic);
    Frames(2);
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(2);
    const MCGuiHandle<MCGuiChatInput> input = TacticalMap()->ChatWindow->ChatInput;
    REQUIRE(GuiSystem().HasText(*input));

    MCTestGuest::RealType(Before);
    CHECK_EQ(input->Text, std::string("Ol\xe9, 50 ready"));
    MCTestGuest::RealType(ThumbsUp);
    CHECK_EQ(input->Text, std::string("Ol\xe9, 50 ready (thumbs up)"));
    MCScreenInput::RealKey(SDL_SCANCODE_BACKSPACE);
    CHECK_EQ(input->Text, std::string("Ol\xe9, 50 ready"));
    MCTestGuest::RealType(ThumbsUp);
    MCTestGuest::RealType("go");
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(2);
    CHECK(input->Text.empty());
    REQUIRE(!MultiPlayer()->Chat.Lines.empty());
    const std::string said = MultiPlayer()->Chat.Lines.back().Text;
    CHECK(said.ends_with("Ol\xe9, 50 ready (thumbs up) go"));

    // The same typed in the room's box, which says it so (MCRoomScreen::Say).
    MCChatView::Say(std::string(Before) + std::string(ThumbsUp) + "go", false);
    CHECK_EQ(MultiPlayer()->Chat.Lines.back().Text, said);

    // Two emoji joined into one, each part by itself, as Windows sends them: one emoji still. Red before: two.
    constexpr auto Family = std::to_array<std::string_view>({
        "\xf0\x9f\x91\xa8",
        "\xe2\x80\x8d",
        "\xf0\x9f\x91\xa9",
    });
    std::string whole;
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(2);
    REQUIRE(GuiSystem().HasText(*input));

    for (const std::string_view part : Family)
    {
        MCTestGuest::RealType(part);
        whole += part;
    }

    CHECK_EQ(input->Text, MCChatView::AsChatBytes(whole));
    // Backspace after a '%', which the line never shows, takes the letter before it.
    MCScreenInput::RealKey(SDL_SCANCODE_BACKSPACE);
    MCTestGuest::RealType("50%");
    const std::string shown = input->Text;
    MCScreenInput::RealKey(SDL_SCANCODE_BACKSPACE);
    CHECK_EQ(input->Text, shown.substr(0, shown.size() - 1));
}

/// <summary>
/// Port-only (Redux HD; a player's report, 23 Dec): CLASSIC's CHAT in a match scrolls through the match's lines by the
/// wheel, a finger, the wheel pressed and, while a line is typed, Page Up and Page Down, the map's zoom left alone; a new
/// line leaves the reader where they are; saying one, scrolling to the end and opening the page show the newest. The
/// pointer over it is the arrow. Red before: the wheel over it did nothing, and only the last lines were ever shown.
/// </summary>
TEST_CASE_ISOLATED(
    "game: CLASSIC's battle chat scrolls back through the match's lines, and stays there as new ones come")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29507";
    constexpr int32_t Places = 2;
    constexpr int32_t Said = 60;
    constexpr int32_t Settle = 2;

    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Modern); };
    // The zoom as in play, not fixed.
    MCTestGame::BootOptions.FixedZoomHeight = 0.0f;
    REQUIRE(MCTestGame::StartMission(1));
    REQUIRE(MCTestGuest::HostMatch(Port, "ANN", "CHATSCROLL", Places) != nullptr);
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    iface->SetStyle(MCInterfaceStyle::Classic);
    Frames(Settle);

    const auto name = [](int32_t line) { return std::format("Line {}.", line); };
    const auto say = [&name](int32_t line) { MultiPlayer()->Chat.AddLine(MCGuiChatWindow::NoticeLine(name(line))); };

    for (int32_t line = 1; line <= Said; line++)
    {
        say(line);
    }

    iface->ShowPage(MCTacmapPage::Chat);
    Frames(Settle);
    const std::shared_ptr<MCGuiChatWindow> chat = TacticalMap()->ChatWindow.Lock();
    REQUIRE(chat != nullptr);
    const auto top = [&chat] { return chat->ShownLines().front().Text; };
    const auto bottom = [&chat] { return chat->ShownLines().back().Text; };
    const std::string newest = bottom();
    CHECK(newest.ends_with(name(Said)));

    // Off the battlefield, onto the chat: the arrow.
    const int32_t x = chat->GlobalX() + chat->Width() / 2;
    const int32_t y = chat->GlobalY() + chat->Height() / 2;
    MCScreenInput::RealMove(x, y);
    CHECK_EQ(MCCursorShapeShown(), std::to_underlying(MCInterfaceCursor::Normal));

    // The palette's orders follow a selection the keys make while it's there.
    const MCToolPalButton& order = *TacticalMap()->ToolButtons[0];
    iface->ClearMechSelection();
    Frames(Settle);
    CHECK(order.Disabled != 0);
    iface->SelectMech(MCMover::FirstPartId);
    Frames(Settle);
    CHECK(order.Disabled == 0);

    // The wheel: back a little and forward again, the view's zoom as it was.
    const float zoom = MCMainView()->ZoomTarget;
    MCScreenInput::RealWheel(3);
    CHECK(bottom() != newest);
    MCScreenInput::RealWheel(-3);
    CHECK_EQ(bottom(), newest);
    CHECK_EQ(MCMainView()->ZoomTarget, zoom);

    // Read back, new lines come below and what's read stays.
    MCScreenInput::RealWheel(10);
    const std::string reading = top();
    const std::string readingLast = bottom();
    say(Said + 1);
    say(Said + 2);
    Frames(Settle);
    CHECK_EQ(top(), reading);
    CHECK_EQ(bottom(), readingLast);

    // More lines than the chat keeps: the oldest go, and what's read still stays.
    MCScreenInput::RealWheel(-6);
    const std::string kept = top();
    int32_t line = Said + 2;

    while (std::cmp_less(MultiPlayer()->Chat.Lines.size(), MCLogChat::MostLines))
    {
        say(++line);
    }

    Frames(Settle);
    CHECK_EQ(top(), kept);
    say(++line);
    say(++line);
    Frames(Settle);
    CHECK_EQ(top(), kept);

    // As far back as it goes, and to the end, which follows the newest again.
    const auto turnFar = [](int32_t way)
    {
        for (int32_t turn = 0; turn < 2; turn++)
        {
            MCScreenInput::RealWheel(way * static_cast<int32_t>(MCLogChat::MostLines));
        }
    };

    turnFar(1);
    CHECK_EQ(top(), MultiPlayer()->Chat.Lines.front().Text);
    turnFar(-1);
    CHECK(bottom().ends_with(name(line)));
    say(++line);
    Frames(Settle);
    CHECK(bottom().ends_with(name(line)));

    // A line the game takes back goes from it too, the one said after it left, and the next one comes.
    const uint64_t takenBack = MultiPlayer()->Chat.Lines.back().Id;
    say(++line);
    Frames(Settle);
    MultiPlayer()->Chat.TakeBack(takenBack);
    say(++line);
    Frames(Settle);
    const std::vector<std::string> left{name(line - 3), name(line - 1), name(line)};
    REQUIRE(chat->ShownLines().size() >= left.size());
    CHECK(std::ranges::equal(
        chat->ShownLines() | std::views::drop(chat->ShownLines().size() - left.size()), left,
        [](const std::string& shown, const std::string& said) { return shown.ends_with(said); },
        &MCGuiChatWindow::ChatLine::Text));

    // While a line is typed: Page Up and Page Down. Said, it's followed.
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(GuiSystem().HasText(*chat->ChatInput));
    MCScreenInput::RealKey(SDL_SCANCODE_PAGEUP);
    CHECK(!bottom().ends_with(name(line)));
    MCScreenInput::RealKey(SDL_SCANCODE_PAGEDOWN);
    CHECK(bottom().ends_with(name(line)));
    MCScreenInput::RealKey(SDL_SCANCODE_PAGEUP);
    MCTestGuest::RealType("On my way");
    CHECK(!bottom().ends_with(name(line)));
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(Settle);
    CHECK(bottom().ends_with("On my way"));

    // A finger (the battle's mouse) drags the lines down with it, and up again.
    constexpr int32_t Pulled = 40;
    MCScreenInput::RealMove(x, y);
    MCScreenInput::RealButton(true);
    MCScreenInput::RealMove(x, y + Pulled);
    CHECK(!bottom().ends_with("On my way"));
    MCScreenInput::RealMove(x, y - Pulled);
    MCScreenInput::RealButton(false);
    CHECK(bottom().ends_with("On my way"));

    // The wheel pressed and the mouse moved up scrolls on up, until it's let go (in the window's pixels).
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    MCInput::Display()->PixelScale(scaleX, scaleY);
    const float px = static_cast<float>(x) * scaleX;
    const float py = static_cast<float>(y) * scaleY;
    const float pulledTo = static_cast<float>(y - Pulled) * scaleY;
    MCScreenInput::PixelMove(px, py, FrameSeconds);
    MCScreenInput::PixelButton(SDL_BUTTON_MIDDLE, true, px, py, FrameSeconds);
    MCScreenInput::PixelMove(px, pulledTo, FrameSeconds);
    Frames(Settle);
    const std::string first = top();
    Frames(Said);
    CHECK(top() != first);
    MCScreenInput::PixelButton(SDL_BUTTON_MIDDLE, false, px, pulledTo, FrameSeconds);
    const std::string letGo = top();
    Frames(Said);
    CHECK_EQ(top(), letGo);
    CHECK(!bottom().ends_with("On my way"));

    // The mouse is CHAT's while a finger drags its lines or the wheel is held down on them, wherever it goes: the wheel
    // turned scrolls on and zooms nothing, a click orders no one, and the view stays at the window's edge.
    const std::shared_ptr<MCGuiObject> pane = MainHolder()->GetActivePane();
    // Open ground, off the deck and the unit in the view's middle.
    MCPoint ground;

    for (const int32_t quarters : {1, 3, 5, 7})
    {
        ground = {pane->GlobalX() + (quarters % 4) * pane->Width() / 4,
                  pane->GlobalY() + (quarters < 4 ? 1 : 3) * pane->Height() / 4};

        if (ScreenWindow()->FindObject(ground.x, ground.y) == pane)
        {
            break;
        }
    }

    REQUIRE(ScreenWindow()->FindObject(ground.x, ground.y) == pane);
    const auto battleX = static_cast<float>(ground.x) * scaleX;
    const auto battleY = static_cast<float>(ground.y) * scaleY;

    for (const uint8_t held : {SDL_BUTTON_LEFT, SDL_BUTTON_MIDDLE})
    {
        MCTest::Scope scope(held == SDL_BUTTON_LEFT ? "a finger" : "the wheel held");
        MCScreenInput::PixelMove(px, py, FrameSeconds);
        Frames(Settle);
        MCScreenInput::PixelButton(held, true, px, py, FrameSeconds);
        MCScreenInput::PixelMove(battleX, battleY, FrameSeconds);
        Frames(Settle);
        CHECK(GuiSystem().GrabbedObject() == chat);
        MCScreenInput::RealWheel(1);
        CHECK_EQ(MCMainView()->ZoomTarget, zoom);

        if (held == SDL_BUTTON_MIDDLE)
        {
            MCScreenInput::PixelButton(SDL_BUTTON_LEFT, true, battleX, battleY, FrameSeconds);
            CHECK(!iface->MouseDown);
            MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, battleX, battleY, FrameSeconds);
            CHECK(GuiSystem().GrabbedObject() == chat);
        }

        const MCVector3D eye = Eye()->Position;
        MCScreenInput::PixelMove(0.0f, battleY, FrameSeconds);
        Frames(Said / 2);
        CHECK_EQ(Eye()->Position.X, eye.X);
        CHECK_EQ(Eye()->Position.Y, eye.Y);
        MCScreenInput::PixelMove(battleX, battleY, FrameSeconds);
        MCScreenInput::PixelButton(held, false, battleX, battleY, FrameSeconds);
        Frames(Settle);
        CHECK(GuiSystem().GrabbedObject() == nullptr);
    }

    // Let go, the same turn and the same click are the battle's.
    MCScreenInput::RealWheel(1);
    CHECK(MCMainView()->ZoomTarget != zoom);
    MCScreenInput::PixelButton(SDL_BUTTON_LEFT, true, battleX, battleY, FrameSeconds);
    CHECK(iface->MouseDown);
    MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, battleX, battleY, FrameSeconds);

    // The wheel let go and pressed again on the lines in one slow frame has them still.
    MCScreenInput::PixelMove(px, py, FrameSeconds);
    MCScreenInput::PixelButton(SDL_BUTTON_MIDDLE, true, px, py, FrameSeconds);
    MCScreenInput::SendButton(false, SDL_BUTTON_MIDDLE);
    MCScreenInput::SendButton(true, SDL_BUTTON_MIDDLE);
    Frames(1);
    CHECK(GuiSystem().GrabbedObject() == chat);

    // One slow frame sees it let go over the battle, then a click begun there and the wheel turned: the battle's.
    MCScreenInput::PixelMove(battleX, battleY, FrameSeconds);
    Frames(Settle);
    REQUIRE(GuiSystem().GrabbedObject() == chat);
    const float before = MCMainView()->ZoomTarget;
    MCScreenInput::SendButton(false, SDL_BUTTON_MIDDLE);
    MCScreenInput::SendButton(true);
    MCScreenInput::RealWheel(-1);
    CHECK(MCMainView()->ZoomTarget != before);
    CHECK(iface->MouseDown);
    MCScreenInput::RealButton(false);
    CHECK(GuiSystem().GrabbedObject() == nullptr);

    // Put away with the wheel held (a key), it has the mouse no more.
    MCScreenInput::PixelMove(px, py, FrameSeconds);
    MCScreenInput::PixelButton(SDL_BUTTON_MIDDLE, true, px, py, FrameSeconds);
    iface->ShowPage(MCTacmapPage::Map);
    Frames(Settle);
    CHECK(GuiSystem().GrabbedObject() == nullptr);
    MCScreenInput::PixelButton(SDL_BUTTON_MIDDLE, false, px, py, FrameSeconds);

    // Opened again, it shows the newest.
    Frames(Settle);
    iface->ShowPage(MCTacmapPage::Chat);
    Frames(Settle);
    CHECK(bottom().ends_with("On my way"));
}

/// <summary>
/// Port-only (Redux HD; SPEC-menus.md, MODERN): in a match MODERN's deck has CHAT for SALVAGE. The CHAT key (Enter)
/// opens it with its line taking the keys; a line typed and sent with Enter goes to all as the player's own, the keys
/// back with the battle; the game's own sentence typed is still the player's line; TEAM sends the next to the team, who
/// alone get it, and it reads as the team's;
/// Escape leaves the line, the battle seeing neither its press nor its release (no LEAVE MATCH asked).
/// </summary>
TEST_CASE_ISOLATED("game: MODERN's deck's CHAT page says a line typed in a match, to all or to the team")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28999";
    constexpr int32_t Places = 3;
    constexpr int32_t TypeFrames = 3;
    // 1998's colours of a line to all and to the team (MCLogChat::PlayerLine's).
    constexpr std::string_view ToAll = "%fc6";
    constexpr std::string_view ToTeam = "%fc4";

    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Modern); };
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch(Port, "ANN", "DECKCHAT", Places);
    REQUIRE(game != nullptr);
    // The player's team, as a match's start makes it: BOB on it, CAT on the other.
    MCSessionManager& manager = *game->SessionManager;
    manager.CreateGroup(game->HomeTeamGroupID, "InnerSphereGroup", {}, 0);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    MCTestGuest::Guest cat("CAT", MCMatchRule::Supported);

    for (MCTestGuest::Guest& guest : std::array{std::ref(bob), std::ref(cat)})
    {
        guest.Watch(MCMPMessageType::Chat);
        REQUIRE(guest.Join(*manager.DirectPlay, std::format("127.0.0.1:{}", Port), false));
        REQUIRE(MCTestGuest::SettleUntil([&] { return manager.GetPlayer(guest.Id()) != nullptr; }));
    }

    REQUIRE(manager.AddPlayerToGroup(game->HomeTeamGroupID, 0));
    REQUIRE(manager.AddPlayerToGroup(game->HomeTeamGroupID, bob.Id()));
    game->Match.Team1Players = {manager.MyPlayerID, bob.Id(), MPMatchState::NoPlayer};
    game->Match.Team2Players = {cat.Id(), MPMatchState::NoPlayer, MPMatchState::NoPlayer};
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
    CHECK(iface->Battle().Page == MCTacmapPage::Chat);
    CHECK(layer.Typing());

    // Typed and sent: to all, the player's own line; the keys the battle's again.
    MCTestGuest::RealType("Moving up");
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(1);
    REQUIRE(!MultiPlayer()->Chat.Lines.empty());
    CHECK(MultiPlayer()->Chat.Lines.back().Text.contains("ANN"));
    CHECK(MultiPlayer()->Chat.Lines.back().Text.contains(std::format("{}Moving up", ToAll)));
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

    // Port-only (Redux HD): the page on its newest line, however much was said before it, in the room too. Red before: it
    // stood at the first, the newest past its foot.
    constexpr int32_t EarlierLines = 60;

    for (int32_t line = 1; line <= EarlierLines; line++)
    {
        MultiPlayer()->Chat.AddLine(std::format("%fc1BOB: {}Line {}.", ToAll, line));
    }

    Frames(3);
    const std::vector<Rml::Element*> many = DeckElements(*deck, "line");
    const auto newest =
        std::ranges::find_if(many.rbegin(), many.rend(), [](const Rml::Element* line) { return line->IsVisible(); });
    REQUIRE(newest != many.rend());
    CHECK((*newest)->GetInnerRML().contains(std::format("Line {}.", EarlierLines)));
    Rml::Element& page = *(*newest)->GetParentNode();
    CHECK((*newest)->GetAbsoluteTop() + (*newest)->GetBox().GetSize(Rml::BoxArea::Border).y <=
          page.GetAbsoluteTop() + page.GetClientHeight() + 1.0f);
    CHECK((*newest)->GetAbsoluteTop() >= page.GetAbsoluteTop());

    // A line said in MechCommander Online's room before the battle: its sayer's here too, as the room shows it. Red before:
    // the whole line the game's, in grey.
    MultiPlayer()->Chat.AddMcoLine("Clanner: Room for one more?");
    Frames(2);
    const std::vector<Rml::Element*> withMco = DeckElements(*deck, "line");
    const auto clanner = std::ranges::find_if(withMco.rbegin(), withMco.rend(),
                                              [](const Rml::Element* line) { return line->IsVisible(); });
    REQUIRE(clanner != withMco.rend());
    REQUIRE((*clanner)->GetNumChildren() > 0);
    CHECK_EQ((*clanner)->GetChild(0)->GetInnerRML(), "Clanner");
    CHECK((*clanner)->GetChild(0)->IsClassSet("white"));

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
    CHECK(MultiPlayer()->Chat.Lines.back().Text.contains(std::format("{}Flank left", ToTeam)));

    // It reads as the team's here, as in the room (the look's cyan), and a line to all doesn't. Red before: the two alike.
    const auto lastLine = [&deck]
    {
        const std::vector<Rml::Element*> all = DeckElements(*deck, "line");
        const auto last =
            std::ranges::find_if(all.rbegin(), all.rend(), [](const Rml::Element* line) { return line->IsVisible(); });
        REQUIRE(last != all.rend());
        return *last;
    };

    const auto ink = [](const Rml::Element& line)
    {
        const Rml::Element* said = line.GetChild(line.GetNumChildren() - 1);
        REQUIRE(said != nullptr);
        return said->GetComputedValues().color();
    };

    Frames(1);
    REQUIRE(lastLine()->GetInnerRML().contains("Flank left"));
    CHECK(lastLine()->IsClassSet("team"));
    const Rml::Colourb teamInk = ink(*lastLine());
    // BOB, on the team, was sent it once; CAT, on the other, only what was said to all.
    const std::vector<std::string> toAll = {"Moving up", "Cal has left the game."};
    REQUIRE(MCTestGuest::SettleUntil([&] { return bob.ChatHeard().size() > toAll.size(); }));
    Frames(TypeFrames);
    CHECK_EQ(bob.ChatHeard(), (std::vector<std::string>{toAll[0], toAll[1], "Flank left"}));
    CHECK_EQ(cat.ChatHeard(), toAll);
    MCChatView::Say("Good luck", false);
    Frames(2);
    REQUIRE(lastLine()->GetInnerRML().contains("Good luck"));
    CHECK(!lastLine()->IsClassSet("team"));
    CHECK(ink(*lastLine()) != teamInk);

    // Escape leaves the line unsent, the battle still in play (its press and release the deck's).
    const size_t lines = MultiPlayer()->Chat.Lines.size();
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Frames(TypeFrames);
    REQUIRE(layer.Typing());
    MCTestGuest::RealType("Never sent");
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Frames(1);
    CHECK(!layer.Typing());
    CHECK_EQ(MultiPlayer()->Chat.Lines.size(), lines);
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

namespace
{
    /// <summary>
    /// The first column and row of <paramref name="object"/>'s box on the screen shown in <paramref name="color"/>, from
    /// its column <paramref name="left"/>; none.
    /// </summary>
    std::optional<std::pair<int32_t, int32_t>> FirstDrawn(MCGuiObject& object, int32_t left, uint8_t color)
    {
        const std::vector<uint8_t> screen = MCScreenInput::ShownScreen();
        const int32_t across = ScreenWindow()->Width();
        std::optional<std::pair<int32_t, int32_t>> first;

        for (int32_t y = 0; y < object.Height(); y++)
        {
            for (int32_t x = left; x < object.Width(); x++)
            {
                const int32_t at = (object.GlobalY() + y) * across + object.GlobalX() + x;

                if (screen.at(static_cast<size_t>(at)) == color)
                {
                    first = first.has_value() ? std::pair(std::min(first->first, x), first->second) : std::pair(x, y);
                }
            }
        }

        return first;
    }
}

/// <summary>
/// Port-only (Redux HD; the user's, 11 Dec: CLASSIC's battle in 1998's letters): the game writes its own words, so the
/// tour's recording above is what CLASSIC shows. Here what it doesn't reach: the longest callsign, FIRESTORM, fits its
/// card; a match's chat box: the history at the box's left edge, as 1998's and 0.7.3's (the briefing's inset, 9 Dec,
/// left a gap before each name); the typed line 3 pixels under its top as the briefing's (the user's, 9 Dec), its caret
/// there at once when the line is given the keys, and gone in its blink's other phase.
/// </summary>
TEST_CASE_ISOLATED(
    "game: CLASSIC's battle fits the longest callsign on its card, and places its chat's history and line")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Classic); };
    REQUIRE(MCTestGame::StartMission(1));
    Frames(2);

    // 1998's card: its name from column 5 of a ground that ends at 0x31.
    constexpr int32_t NameLeft = 5;
    constexpr int32_t GroundRight = 0x31;
    constexpr std::string_view LongestCallsign = "FIRESTORM";
    CHECK(NameLeft + WhiteFont->Width(LongestCallsign) <= GroundRight + 1);

    // OB-322 (fixed): DATA writes the rank clear of it. 1998's stood over its last letter.
    constexpr int32_t CallsignLeft = 10;
    constexpr int32_t CallsignTop = 0x23;
    constexpr uint8_t Ranks = 4;
    const std::shared_ptr<MCMechWarrior> pilot = GetMoverFromPartId(FirstMech)->GetPilot();
    pilot->Callsign = LongestCallsign;
    SendCommandKey(MCKeyCommand::Info, true);
    ClickMiddle(Card(FirstMech));
    SendCommandKey(MCKeyCommand::Info, false);
    REQUIRE(TacticalInterface()->Battle().Page == MCTacmapPage::Info);
    const uint8_t rank = pilot->Rank;
    // The callsign's pixels as the page shows them beside a rank; past the last there is none to write.
    const auto callsignBeside = [&](uint8_t shown) -> std::vector<uint8_t>
    {
        pilot->Rank = shown;
        Frames(SettleFrames);
        const std::vector<uint8_t> screen = MCScreenInput::ShownScreen();
        std::vector<uint8_t> callsign;

        for (int32_t y = CallsignTop; y < CallsignTop + WhiteFont->Height(); y++)
        {
            const int32_t row = (TacticalMap()->GlobalY() + y) * ScreenWindow()->Width() + TacticalMap()->GlobalX();
            const auto from = screen.begin() + row + CallsignLeft;
            callsign.insert(callsign.end(), from, from + WhiteFont->Width(LongestCallsign));
        }

        return callsign;
    };

    const std::vector<uint8_t> alone = callsignBeside(Ranks);
    CHECK(std::ranges::count(alone, alone.front()) < std::ssize(alone));

    for (uint8_t shown = 0; shown < Ranks; shown++)
    {
        const MCTest::Scope scope(std::format("rank {}", shown));
        CHECK(callsignBeside(shown) == alone);
    }

    pilot->Rank = rank;
    PressCommandKey(MCKeyCommand::MapPage);
    Frames(SettleFrames);

    // The chat's box on the map (MCTacticalMap's), the typed line's letters past its team button, white its caret.
    constexpr int32_t ChatLeft = 6;
    constexpr int32_t ChatTop = 0x22;
    constexpr int32_t ChatWidth = 0x82;
    constexpr int32_t ChatHeight = 0x99;
    constexpr int32_t TypedLeft = 0x14;
    constexpr uint8_t White = 0x1f;
    const MCGuiHandle<MCGuiChatWindow> chat =
        MCGuiTree::MakeChild<MCGuiChatWindow>(*TacticalMap(), ChatLeft, ChatTop, ChatWidth, ChatHeight);
    REQUIRE(MCGuiTree::Alive(chat));
    chat->ShowGuiWindow(true);
    MCLogChat lines;
    lines.AddLine(MCGuiChatWindow::NoticeLine("HHH"));
    chat->Read(lines);
    MCGuiChatInput& input = *chat->ChatInput;
    GuiSystem().SetText(std::weak_ptr<MCGuiObject>(chat->ChatInput.Lock()));
    CHECK(!input.CursorVisible);
    Frames(1);

    const auto history = FirstDrawn(*chat, 0, White);
    REQUIRE(history.has_value());
    // At the window's left edge, as 1998's and 0.7.3's: 1998's glyphs leave their first column blank.
    CHECK_EQ(history->first, 1);

    // Port fix (Redux HD): a sayer the room hasn't numbered yet: their name grey, as MODERN shows it. Red before: in the
    // letters of no player's colour, black on the box's black.
    constexpr uint8_t Grey = 0x15;
    MCLogChat unnumbered;
    unnumbered.AddLine("%fc0HHH: %fc6HHH");
    chat->Read(unnumbered);
    Frames(1);
    const auto sayer = FirstDrawn(*chat, 0, Grey);
    REQUIRE(sayer.has_value());
    CHECK_EQ(sayer->first, 1);

    // The caret of an empty line, then the line's letters a pixel under it.
    const auto caret = FirstDrawn(input, TypedLeft, White);
    REQUIRE(caret.has_value());
    CHECK_EQ(caret->first, input.CursorX);
    CHECK_EQ(caret->second, MCClassicTokens::ChatBox::CaretTop);
    input.CursorVisible = true;
    Frames(1);
    CHECK(!FirstDrawn(input, TypedLeft, White).has_value());
    input.Text = "HHH";
    Frames(1);
    const auto typed = FirstDrawn(input, TypedLeft, White);
    REQUIRE(typed.has_value());
    CHECK_EQ(typed->first, TypedLeft + 1);
    CHECK(typed->second >= MCClassicTokens::ChatBox::TextTop);
    GuiSystem().ReleaseText();
    MCGuiTree::Close(*chat);
}

/// <summary>
/// Port-only (Redux HD; the user's, 13 Dec: "might as well fix the data page"): MODERN's DATA shows its MechWarrior's six
/// health pips under the portrait, inside its width and centred under it within a pixel, six alike in whole pixels,
/// evenly stepped, at every frame window and 1920x1080.
/// </summary>
TEST_CASE_ISOLATED("game: MODERN's DATA centres its six health pips under the portrait, alike")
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
    const auto mech = std::ranges::find_if(iface->Battle().Force,
                                           [](const auto& unit)
                                           {
                                               const std::shared_ptr<MCBaseObject> mover = unit->Mover.lock();
                                               return unit->Active && mover != nullptr &&
                                                      mover->ObjectClass == MCObjectClass::BattleMech;
                                           });
    REQUIRE(mech != iface->Battle().Force.end());
    iface->SetDataUnit((*mech)->PartId);
    iface->ShowPage(MCTacmapPage::Info);
    Frames(2);
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    std::vector<MCMenusPictures::MCWindowSize> windows(MCMenusPictures::FrameWindows.begin(),
                                                       MCMenusPictures::FrameWindows.end());
    windows.push_back({1920, 1080});
    constexpr float Pixel = 1.0f;
    constexpr size_t Pips = 6;
    const auto left = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).x; };
    const auto width = [](Rml::Element& element) { return element.GetBox().GetSize(Rml::BoxArea::Border).x; };

    for (const MCMenusPictures::MCWindowSize& window : windows)
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, window.Width, window.Height));
        Frames(2);
        const std::string where = std::format("{}x{}", window.Width, window.Height);
        Rml::ElementList pips;
        deck->Document()->get().QuerySelectorAll(pips, ".data .side .pip");
        Rml::Element* face = deck->Document()->get().QuerySelector(".data .face");
        REQUIRE(face != nullptr);
        REQUIRE_EQ(pips.size(), Pips);
        const float first = left(*pips.front());
        const float side = width(*pips.front());
        const float last = left(*pips.back()) + side;
        const float step = left(*pips[1]) - first;
        CHECK_EQ(where + std::format(" side whole {}", side == std::round(side)), where + " side whole true");

        for (size_t i = 1; i < pips.size(); ++i)
        {
            CHECK_EQ(where + std::format(" {} side {}", i, width(*pips[i])),
                     where + std::format(" {} side {}", i, side));
            CHECK_EQ(where + std::format(" {} step {}", i, left(*pips[i]) - left(*pips[i - 1])),
                     where + std::format(" {} step {}", i, step));
        }

        CHECK_EQ(where + std::format(" inside {}", first >= left(*face) && last <= left(*face) + width(*face)),
                 where + " inside true");
        CHECK_EQ(where + std::format(" centred {}",
                                     std::abs((first + last) / 2.0f - (left(*face) + width(*face) / 2.0f)) <= Pixel),
                 where + " centred true");
    }

    MCScreenInput::SaveWindowShot("modern_data_pips");
}

/// <summary>
/// OB-308 (fixed): every vehicle's name (the game strings a vehicle's DescIndex + 700 reads) fits the plate on its
/// CLASSIC card, as the card writes it; 14 of them overran it, as the original wrote them.
/// </summary>
TEST_CASE_ISOLATED("game: a vehicle card's name fits its lance's plate, the 14 too long for it shortened")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    constexpr uint32_t FirstVehicleName = 1200;
    constexpr uint32_t LastVehicleName = 1255;
    constexpr int NameBuffer = 0xfe;
    constexpr int32_t Overrunning = 14;
    int32_t overran = 0;

    for (uint32_t id = FirstVehicleName; id <= LastVehicleName; id++)
    {
        const std::string name = LoadGameString(id, NameBuffer);
        overran += WhiteFont->Width(name) > MCFriendlyMechIcon::NameRoom ? 1 : 0;

        if (WhiteFont->Width(MCFriendlyMechIcon::CardName(name)) > MCFriendlyMechIcon::NameRoom)
        {
            FAIL_CHECK(std::format("{} overruns its plate", MCFriendlyMechIcon::CardName(name)));
        }
    }

    CHECK_EQ(overran, Overrunning);
}

/// <summary>
/// Port fix: CLASSIC's battle at AUTO's interface size in a 1440-line window, its screen shown in its own pixels (the
/// software renderer, or HD art off), takes 480 lines, three of the window's each, so every pixel of a battle card (its
/// health pips, its letters) shows as the same three by three; at AUTO's 540 lines, 2.67 each, they took 2 or 3. In a
/// 1200-line one, 600 lines, two by two (2.22 each before).
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's battle cards at AUTO in a 1440-line window show each pixel three by three")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.Started = []
    {
        GInterfaceSize = AutoInterfaceSize;
        TacticalInterface()->SetStyle(MCInterfaceStyle::Classic);
    };

    REQUIRE(MCTestGame::StartMission(1));
    Frames(2);
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);

    /// <summary>A window, the screen's lines it gets, and the window pixels each screen pixel takes across and down.</summary>
    struct MCWholeWindow
    {
        int32_t Width = 0;
        int32_t Height = 0;
        int32_t Lines = 0;
        int32_t Each = 0;
    };

    constexpr MCWholeWindow Windows[] = {{2560, 1440, 480, 3}, {1920, 1200, 600, 2}};

    for (const MCWholeWindow& window : Windows)
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, window.Width, window.Height));
        Frames(2);
        const std::string where = std::format("{}x{}", window.Width, window.Height);
        CHECK_EQ(where + std::format(" lines {}", ScreenWindow()->Height()),
                 where + std::format(" lines {}", window.Lines));
        const auto shown = display->ReadShownScreen();
        REQUIRE(shown.has_value());
        const std::shared_ptr<MCFriendlyMechIcon> card = TacticalInterface()->MechBar->GetButton(0);
        REQUIRE(card != nullptr);
        int32_t mixed = 0;

        for (int32_t y = card->GlobalY(); y < card->GlobalY() + card->Height(); y++)
        {
            for (int32_t x = card->GlobalX(); x < card->GlobalX() + card->Width(); x++)
            {
                const auto at = [&](int32_t across, int32_t down)
                {
                    const SDL_Color color = shown->Pixels[static_cast<size_t>((y * window.Each + down) * shown->Width +
                                                                              x * window.Each + across)];
                    return std::array<uint8_t, 3>{color.r, color.g, color.b};
                };

                for (int32_t i = 1; i < window.Each * window.Each; i++)
                {
                    mixed += at(i % window.Each, i / window.Each) != at(0, 0) ? 1 : 0;
                }
            }
        }

        CHECK_EQ(where + std::format(" mixed {}", mixed), where + " mixed 0");
    }

    MCScreenInput::SaveWindowShot("classic_cards_whole");
}

/// <summary>
/// Port-only (Redux HD): with HD art on and the smooth font off, CLASSIC's battle at AUTO's interface size takes a whole
/// number of the window's pixels for each of its own at 1080, 1200, 1440 and 2160 lines, so a card's callsign shows each of
/// its font's pixels as the same square of them, in the font's colour. With the smooth font on, switched in the battle, the
/// callsign is smooth, and AUTO keeps its 540 lines where 600 would make the interface smaller (1200).
/// </summary>
TEST_CASE_ISOLATED(
    "game: CLASSIC's battle words over HD art are smooth, and their font's pixels with the smooth font off")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCRenderer::RequestGpuDrawing(MCGpuDrawing::On);
    MCTestGame::BootOptions.Started = []
    {
        GInterfaceSize = AutoInterfaceSize;
        GHdArt = 1;
        TacticalInterface()->SetStyle(MCInterfaceStyle::Classic);
    };

    REQUIRE(MCTestGame::StartMission(1));
    Frames(2);
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);

    if (!display->SharpScreen())
    {
        MCTest::ReportSkip(MCTestGame::NoGpuRenderer);
        return;
    }

    /// <summary>
    /// A window, the screen's lines it gets, the window pixels each screen pixel takes across and down, and the lines it
    /// gets with the smooth font on.
    /// </summary>
    struct MCWholeWindow
    {
        int32_t Width = 0;
        int32_t Height = 0;
        int32_t Lines = 0;
        int32_t Each = 0;
        int32_t SmoothLines = 0;
    };

    constexpr MCWholeWindow Windows[] = {
        {1920, 1080, 540, 2, 540}, {1920, 1200, 600, 2, 540}, {2560, 1440, 480, 3, 480}, {3840, 2160, 540, 4, 540}};
    // The callsign's place on its card (MCFriendlyMechIcon's NameX and NameY) and its font's white.
    constexpr int32_t NameX = 5;
    constexpr int32_t NameY = 3;
    constexpr uint8_t NameWhite = 0x1f;

    /// <summary>A callsign's pixels as shown: those of its font's white, and the window's that aren't the font's.</summary>
    struct MCNameShown
    {
        int32_t Letters = 0;
        int32_t Wrong = 0;
    };

    const auto nameShown = [&](int32_t each)
    {
        const std::vector<uint8_t> indices = display->ComposeScreen();
        std::array<SDL_Color, 256> colors{};
        display->GetShownColors(colors);
        const auto shown = display->ReadShownScreen();
        REQUIRE(shown.has_value());
        const std::shared_ptr<MCFriendlyMechIcon> card = TacticalInterface()->MechBar->GetButton(0);
        REQUIRE(card != nullptr);
        MCNameShown name;

        for (int32_t y = card->GlobalY() + NameY; y < card->GlobalY() + NameY + WhiteFont->Height(); y++)
        {
            for (int32_t x = card->GlobalX() + NameX; x < card->GlobalX() + NameX + MCFriendlyMechIcon::NameRoom; x++)
            {
                const uint8_t index = indices[static_cast<size_t>(y) * static_cast<size_t>(display->Width()) + x];
                const SDL_Color wanted = colors[index];
                name.Letters += index == NameWhite ? 1 : 0;

                for (int32_t i = 0; i < each * each; i++)
                {
                    const SDL_Color seen =
                        shown->Pixels[static_cast<size_t>((y * each + i / each) * shown->Width + x * each + i % each)];
                    name.Wrong += seen.r != wanted.r || seen.g != wanted.g || seen.b != wanted.b ? 1 : 0;
                }
            }
        }

        return name;
    };

    for (const MCWholeWindow& window : Windows)
    {
        MCTest::Scope scope(std::format("{}x{}", window.Width, window.Height));
        GSmoothFont = 0;
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, window.Width, window.Height));
        Frames(2);
        REQUIRE_EQ(ScreenWindow()->Height(), window.Lines);
        const MCNameShown pixels = nameShown(window.Each);
        CHECK(pixels.Letters > 0);
        CHECK_EQ(pixels.Wrong, 0);

        GSmoothFont = 1;
        Frames(2);
        CHECK_EQ(ScreenWindow()->Height(), window.SmoothLines);

        if (window.SmoothLines == window.Lines)
        {
            CHECK(nameShown(window.Each).Wrong > 0);
        }
    }

    GHdArt = 0;
}

/// <summary>
/// Port-only (Redux HD): CLASSIC's battle at AUTO's interface size, which shows it a whole number of times its size (a
/// 1440-line window's an eighth bigger than 200%), on each page: every piece is as big as at 200% in the interface's own
/// pixels, keeps its distance from the edges it kept it from and lies on the screen, and the mouse is over the pixel
/// shown under it.
/// </summary>
TEST_CASE_ISOLATED(
    "game: every piece of CLASSIC's battle keeps its size and its edge at AUTO, and the mouse is over it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t DoubleSize = 200;
    constexpr int32_t LeastPieces = 20;
    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Classic); };
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    ClickMiddle(Card(FirstMech));

    /// <summary>A window, and whether HD art is on (its screen then drawn at the size it is shown, on a GPU).</summary>
    struct MCWholeWindow
    {
        MCMenusPictures::MCWindowSize Size;
        bool Hd = false;
    };

    constexpr MCWholeWindow Windows[] = {
        {{2560, 1440}, true}, {{3440, 1440}, true}, {{1920, 1440}, false}, {{1920, 1200}, false}};
    constexpr MCKeyCommand Pages[] = {MCKeyCommand::MapPage, MCKeyCommand::InfoPage, MCKeyCommand::MissionPage,
                                      MCKeyCommand::SalvagePage};

    for (const auto& [window, hd] : Windows)
    {
        MCTest::Scope scope(std::format("{}x{}, HD art {}", window.Width, window.Height, hd));
        GHdArt = hd ? 1 : 0;
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, window.Width, window.Height));

        for (const MCKeyCommand page : Pages)
        {
            PressCommandKey(page);
            GInterfaceSize = DoubleSize;
            Frames(2);
            const std::map<std::string, MCShownPiece> before = ShownPieces();
            const int32_t oldWidth = ScreenWindow()->Width();
            const int32_t oldHeight = ScreenWindow()->Height();
            GInterfaceSize = AutoInterfaceSize;
            Frames(2);
            const std::map<std::string, MCShownPiece> after = ShownPieces();
            const int32_t width = ScreenWindow()->Width();
            const int32_t height = ScreenWindow()->Height();
            CHECK(height != oldHeight);
            CHECK(std::cmp_greater(after.size(), LeastPieces));

            for (const auto& [name, was] : before)
            {
                const auto found = after.find(name);
                MCTest::Scope pieceScope(name);
                REQUIRE(found != after.end());
                const MCShownPiece& now = found->second;

                // The battlefield, as big as the screen.
                if (was.Width == oldWidth && was.Height == oldHeight)
                {
                    CHECK_EQ(now.Width, width);
                    CHECK_EQ(now.Height, height);
                    continue;
                }

                CHECK_EQ(now.Width, was.Width);
                CHECK_EQ(now.Height, was.Height);

                if (was.OnTheField)
                {
                    continue;
                }

                CHECK((now.X == was.X || now.X - width == was.X - oldWidth));
                CHECK((now.Y == was.Y || now.Y - height == was.Y - oldHeight));

                if (now.Leaf && was.X >= 0 && was.Y >= 0)
                {
                    CHECK((now.X >= 0 && now.X + now.Width <= width));
                    CHECK((now.Y >= 0 && now.Y + now.Height <= height));
                }
            }
        }

        CHECK_EQ(MovesOffTheirPixel(window), 0);
        MCTestGame::ParkCursor();
        MCScreenInput::SaveWindowShot(std::format("classic_battle_{}x{}", window.Width, window.Height));
    }

    GHdArt = 0;
}

namespace
{
    /// <summary>
    /// A tab of the co-op panel's strip: its page, its first row and its word's, and 1998's picture with that tab open,
    /// with its word's rows there.
    /// </summary>
    struct MCCoopTab
    {
        MCTacmapPage Page = MCTacmapPage::Map;
        int32_t Top = 0;
        int32_t Word = 0;
        std::string_view Lit;
        int32_t LitWord = 0;
        int32_t LitWordEnd = 0;
    };

    constexpr std::array<MCCoopTab, 5> CoopTabs = {{{MCTacmapPage::Map, 28, 35, "mfdmts01.tga", 43, 62},
                                                    {MCTacmapPage::Info, 60, 66, "mfddts01.tga", 84, 106},
                                                    {MCTacmapPage::Mission, 94, 100, "mfdbts01.tga", 124, 164},
                                                    {MCTacmapPage::Salvage, 146, 152, "mfdsts01.tga", 182, 221},
                                                    {MCTacmapPage::Chat, 197, 203, "mfdsts03.tga", 193, 215}}};
    /// <summary>The row after the strip's last that opens a page.</summary>
    constexpr int32_t TabsEnd = 0xe3;

    /// <summary>
    /// The strip's bands on this panel, in order: each page's first row and the row after its last ("0 28-60, ...").
    /// </summary>
    std::string TabBands(const MCTabStrip& strip)
    {
        std::string bands;
        std::optional<MCTacmapPage> open;

        for (int32_t row = 0; row <= TabsEnd; row++)
        {
            const std::optional<MCTacmapPage> page = strip.TabAt(row);

            if (page == open)
            {
                continue;
            }

            bands += open.has_value() ? std::format("-{} ", row) : "";
            bands += page.has_value() ? std::format("{} {}", std::to_underlying(*page), row) : "";
            open = page;
        }

        return bands;
    }

    /// <summary>
    /// Whether the screen shows <paramref name="tab"/>'s word on <paramref name="strip"/> as 1998's picture with that tab
    /// open has it, letter for letter (its transparent pixels aside).
    /// </summary>
    bool WordLit(MCGuiObject& strip, const MCCoopTab& tab)
    {
        MCGuiPort picture;
        REQUIRE_EQ(picture.Init(tab.Lit), 0);
        const std::vector<uint8_t> screen = ShownScreen();
        const int32_t screenWidth = ScreenPort()->Width();

        for (int32_t row = tab.LitWord; row < tab.LitWordEnd; row++)
        {
            for (int32_t x = 0; x < picture.Width(); x++)
            {
                const uint8_t drawn = picture.Pixels()[static_cast<size_t>(row * picture.Width() + x)];
                const int32_t shownRow = strip.GlobalY() + tab.Word + row - tab.LitWord;
                const uint8_t shown = screen[static_cast<size_t>(shownRow * screenWidth + strip.GlobalX() + x)];

                if (drawn != 0 && drawn != shown)
                {
                    return false;
                }
            }
        }

        return true;
    }

    /// <summary>A key with its modifiers pressed and let go, whatever it is bound to.</summary>
    void PressKey(uint32_t key)
    {
        SendBoundKey(key, true);
        SendBoundKey(key, false);
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Artillery and salvage"; fork issue 9): a co-op mission's panel has
/// SALVAGE and CHAT, a match's CHAT alone, as in 1998. In CLASSIC: the strip's bands; each page by its tab, the open
/// one's word alone lit, in 1998's letters; alt+S and alt+C, and Enter with the chat's line taking the keys; a line said
/// while SALVAGE is open waits, its blinker on the CHAT tab, until CHAT is opened; the Uller's salvage listed as single
/// player's. In MODERN: a tab for each, opening its page. Red before: co-op had no SALVAGE.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op mission's battle panel has SALVAGE beside CHAT, each with its tab and its key")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "28741";
    constexpr int32_t Places = 2;
    constexpr uint32_t AltS = 0x1fu | KeyAlt;
    constexpr uint32_t AltC = 0x2eu | KeyAlt;
    // 1998's bands with CHAT last, and co-op's five.
    constexpr std::string_view MatchBands = "0 28-76 1 76-116 2 116-174 4 174-227 ";
    constexpr std::string_view CoopBands = "0 28-60 1 60-94 2 94-146 3 146-197 4 197-227 ";

    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Modern); };
    REQUIRE(MCTestGame::StartMission(1));
    REQUIRE(MCTestGuest::HostMatch(Port, "ANN", "COOPPANEL", Places) != nullptr);
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();

    for (const bool coop : {false, true})
    {
        MCTest::Scope scope(coop ? "co-op" : "a match");
        MCSetMatchFeaturesInForce(coop ? MCMatchFeature::Coop : 0);
        iface->SetStyle(MCInterfaceStyle::Classic);
        iface->TakePlayerKeys();
        Frames(SettleFrames);
        const std::shared_ptr<MCTacticalMap> map = TacticalMap();
        REQUIRE(map != nullptr);
        const std::shared_ptr<MCTabStrip> strip = map->TabStrip.Lock();
        REQUIRE(strip != nullptr);
        CHECK_EQ(TabBands(*strip), coop ? CoopBands : MatchBands);
        CHECK_EQ(iface->Key(MCKeyCommand::SalvagePage), coop ? AltS : AltC);

        // By key.
        iface->ShowPage(MCTacmapPage::Map);
        PressKey(AltS);
        CHECK(iface->Battle().Page == (coop ? MCTacmapPage::Salvage : MCTacmapPage::Map));
        PressKey(AltC);
        CHECK(iface->Battle().Page == MCTacmapPage::Chat);
        iface->ShowPage(MCTacmapPage::Map);
        PressCommandKey(MCKeyCommand::Chat);
        CHECK(iface->Battle().Page == MCTacmapPage::Chat);
        CHECK(GuiSystem().TextObject() == map->ChatWindow->ChatInput.Lock());
        // What the touchpad's taps go by (iface/MCTouchpadTaps.h).
        CHECK(MCInput::TakesText());
        GuiSystem().SetText({});
        CHECK(!MCInput::TakesText());

        // A player's own alt+C comes first.
        uint32_t& lights = iface->Keys[static_cast<size_t>(MCKeyCommand::Lights)];
        const uint32_t lightsKey = std::exchange(lights, coop ? AltC : lights);
        iface->ShowPage(MCTacmapPage::Map);
        PressKey(AltC);
        CHECK(iface->Battle().Page == (coop ? MCTacmapPage::Map : MCTacmapPage::Chat));
        lights = lightsKey;

        if (!coop)
        {
            iface->SetStyle(MCInterfaceStyle::Modern);
            Frames(2);
            const std::shared_ptr<MCBattleDeck> deck = ShownDeck();
            REQUIRE(deck != nullptr);
            CHECK_EQ(DeckElements(*deck, "tab").size(), 3u);
            continue;
        }

        // By tab, the open one's word alone lit.
        for (const MCCoopTab& open : CoopTabs)
        {
            MCTest::Scope page(std::format("page {}", std::to_underlying(open.Page)));
            Click(strip->GlobalX() + strip->Width() / 2, strip->GlobalY() + open.Top + 1);
            MCTestGame::ParkCursor();
            Frames(SettleFrames);
            CHECK(iface->Battle().Page == open.Page);

            for (const MCCoopTab& tab : CoopTabs)
            {
                CHECK_EQ(WordLit(*strip, tab), &tab == &open);
            }
        }

        // A line said while SALVAGE is open: the CHAT tab blinks, its picture inside the tab, till CHAT is opened.
        iface->ShowPage(MCTacmapPage::Salvage);
        iface->NoteChatLine();
        CHECK(iface->Battle().ChatUnread);
        const std::shared_ptr<MCGuiObject> blinker = map->ChatBlinkerOff.Lock();
        REQUIRE(blinker != nullptr);
        CHECK(strip->TabAt(blinker->Y() - strip->Y()) == MCTacmapPage::Chat);
        CHECK(blinker->Y() + blinker->Height() <= strip->Y() + strip->Height());
        iface->ShowPage(MCTacmapPage::Chat);
        CHECK(!iface->Battle().ChatUnread);

        // The Uller left whole by its pilot (its roll pinned: 0 blows it apart).
        const std::shared_ptr<MCBattleMech> uller = std::dynamic_pointer_cast<MCBattleMech>(GetMoverFromPartId(Uller));
        REQUIRE(uller != nullptr);
        uller->SalvageRoll = 1;
        uller->HandleEjection();
        Frames(EjectFrames);
        iface->ShowPage(MCTacmapPage::Salvage);
        Frames(SettleFrames);
        CHECK_EQ(iface->Battle().Salvage.Pins().size(), 1u);
        CHECK_EQ(map->SalvageText->NumLines, static_cast<int32_t>(MCSalvageLines::Of(*uller).size()));

        // MODERN's.
        iface->SetStyle(MCInterfaceStyle::Modern);
        Frames(2);
        const std::shared_ptr<MCBattleDeck> deck = ShownDeck();
        REQUIRE(deck != nullptr);
        const std::vector<Rml::Element*> tabs = DeckElements(*deck, "tab");
        constexpr auto DeckTabs =
            std::to_array<std::pair<std::string_view, MCTacmapPage>>({{"Data", MCTacmapPage::Info},
                                                                      {"Briefing", MCTacmapPage::Mission},
                                                                      {"Salvage", MCTacmapPage::Salvage},
                                                                      {"Chat", MCTacmapPage::Chat}});
        REQUIRE(tabs.size() == DeckTabs.size());

        for (size_t tab = 0; tab < tabs.size(); tab++)
        {
            CHECK(tabs[tab]->GetInnerRML().contains(DeckTabs[tab].first));
            ClickDeck(*tabs[tab]);
            Frames(1);
            CHECK(iface->Battle().Page == DeckTabs[tab].second);
        }
    }

    MCSetMatchFeaturesInForce(0);
}
