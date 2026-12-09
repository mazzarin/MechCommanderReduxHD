#include "stdafx.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "camera/MCMainWindow.h"
#include "engine/MCByteFlag.h"
#include "gui/MCGuiGlobals.h"
#include "iface/MCBattleModel.h"
#include "iface/MCMechBar.h"
#include "iface/MCTacticalInterface.h"
#include "gui/MCScreenChange.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCLogisticsTabs.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCOperationVideo.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogistics.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectQueue.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"

// Port-only: 1998's cheat codes typed where 1998 took them. Before a mission, the logistics codes on the remade campaign
// screen's BRIEFING, PURCHASING and 'MECH BAY (1998's three logistics screens), a letter that carries on a code pressing
// none of the screen's keys (MCCampaignScreen::OnTyped); in a mission, the battle's codes, as typed in 1998.

namespace
{
    constexpr float FlowFrame = 1.0f / 60.0f;
    constexpr int32_t MostChangeFrames = 600;
    /// <summary>POUNDOFFLESH's resource points.</summary>
    constexpr int32_t MillionPoints = 1000000;
    /// <summary>BRIEFING's Ctrl+Alt+= resource points.</summary>
    constexpr int32_t BriefingPoints = 1000;

    /// <summary>What a logistics code does (1998's).</summary>
    enum class MCDoes : uint8_t
    {
        /// <summary>MITCHLOVESYOU: the force repaired.</summary>
        Repair,
        /// <summary>HEREITCOMES: one more of every component.</summary>
        MoreComponents,
        /// <summary>POUNDOFFLESH: a million resource points.</summary>
        MillionPoints,
        /// <summary>ROCKANDROLLPEOPLE: no drop tonnage limit.</summary>
        NoTonnageLimit,
        /// <summary>KEEPTHEHAMMERDOWN, INFO, COCKADOODLEDOO: nothing in logistics (MCLogisticsCheats.cpp says why).</summary>
        Nothing,
    };

    struct MCCode
    {
        std::string_view Letters;
        MCDoes Does;
    };

    constexpr std::array<MCCode, 7> Codes = {{
        {"MITCHLOVESYOU", MCDoes::Repair},
        {"HEREITCOMES", MCDoes::MoreComponents},
        {"POUNDOFFLESH", MCDoes::MillionPoints},
        {"KEEPTHEHAMMERDOWN", MCDoes::Nothing},
        {"ROCKANDROLLPEOPLE", MCDoes::NoTonnageLimit},
        {"INFO", MCDoes::Nothing},
        {"COCKADOODLEDOO", MCDoes::Nothing},
    }};

    constexpr std::array<MCCampaignScreen::MCTab, 3> Tabs = {
        MCCampaignScreen::MCTab::Briefing, MCCampaignScreen::MCTab::Purchasing, MCCampaignScreen::MCTab::MechBay};

    /// <summary>Frames until the change of screen running (and one queued behind it) is done.</summary>
    void RunWhileChanging()
    {
        for (int32_t pass = 0; pass < 2; pass++)
        {
            for (int32_t frame = 0; frame < MostChangeFrames && MCScreenChange::Running(); frame++)
            {
                MCTestGame::RunFrame(FlowFrame);
            }

            MCTestGame::RunFrame(FlowFrame);
        }
    }

    /// <summary>What the player sees the screen's keys change: the tab, the INVENTORY's and the store's lists, the video.</summary>
    struct MCSeen
    {
        MCCampaignScreen::MCTab Tab = MCCampaignScreen::MCTab::Briefing;
        MCLogisticsTabs::MCStock Stock = MCLogisticsTabs::MCStock::Mechs;
        MCLogisticsTabs::MCKind Kind = MCLogisticsTabs::MCKind::Mechs;
        bool Video = false;

        bool operator==(const MCSeen&) const = default;
    };

    MCSeen Seen(const MCCampaignScreen& screen)
    {
        return {.Tab = screen.Tab(),
                .Stock = screen.Logistics().Stock(),
                .Kind = screen.Logistics().Kind(),
                .Video = MCVideoMenu::Shown()};
    }

    /// <summary>The key of capital <paramref name="letter"/>.</summary>
    SDL_Scancode LetterKey(char letter)
    {
        return static_cast<SDL_Scancode>(SDL_SCANCODE_A + (letter - 'A'));
    }

    /// <summary><paramref name="letter"/> pressed and let go as the player types it, a frame after.</summary>
    void Type(char letter)
    {
        MCScreenInput::RealKey(LetterKey(letter));
        MCTestGame::RunFrame(FlowFrame);
    }

    void Type(std::string_view letters)
    {
        for (const char letter : letters)
        {
            Type(letter);
        }
    }

    /// <summary>The components in the INVENTORY, each one's count.</summary>
    std::vector<int32_t> ComponentCounts()
    {
        std::vector<int32_t> counts;

        for (const std::shared_ptr<MCLogInventoryItem>& item : GlobalLog()->ComponentInventory->Items)
        {
            counts.push_back(item->Count);
        }

        return counts;
    }

    /// <summary>A stat of a part fitted to the force's first 'Mech (to be hit, which the repair mends).</summary>
    MCLogInventoryStat& ForceStat()
    {
        MCLogInventoryStat* stat = nullptr;

        for (const std::shared_ptr<MCLogMech>& mech : GlobalLog()->ForceMechList->Mechs)
        {
            for (const std::shared_ptr<MCLogInventoryItem>& item : mech->Inventory->Items)
            {
                if (stat == nullptr && !item->Stats.empty())
                {
                    stat = item->Stats.front().get();
                }
            }
        }

        REQUIRE(stat != nullptr);
        return *stat;
    }

    /// <summary>The tabs' names, for what a check says.</summary>
    std::string_view TabName(MCCampaignScreen::MCTab tab)
    {
        constexpr std::array<std::string_view, 3> names = {"BRIEFING", "PURCHASING", "'MECH BAY"};
        return names[static_cast<size_t>(tab)];
    }

    /// <summary>Resource points given or taken, in a check's words.</summary>
    std::string PointsWords(int32_t points)
    {
        return std::format(" {:+} RP", points);
    }

    /// <summary>What a code does, in a check's words.</summary>
    std::string DoesWords(MCDoes does)
    {
        switch (does)
        {
            case MCDoes::Repair:
                return " repaired";
            case MCDoes::MoreComponents:
                return " components";
            case MCDoes::MillionPoints:
                return PointsWords(MillionPoints);
            case MCDoes::NoTonnageLimit:
                return " no limit";
            case MCDoes::Nothing:
                break;
        }

        return "";
    }

    /// <summary>The campaign's screen on <paramref name="tab"/>, the lists on MECHS and no video, nothing typed.</summary>
    MCSeen ShowTab(MCCampaignScreen& screen, MCCampaignScreen::MCTab tab)
    {
        if (MCVideoMenu::Shown())
        {
            MCVideoMenu::Close();
            RunWhileChanging();
        }

        screen.ChooseTab(tab);
        screen.Logistics().ChooseStock(MCLogisticsTabs::MCStock::Mechs);
        screen.Logistics().ChooseKind(MCLogisticsTabs::MCKind::Mechs);
        MCTestGame::RunFrame(FlowFrame);
        LogCurCheatChar = 0;
        const MCSeen seen = Seen(screen);
        REQUIRE(seen == MCSeen{.Tab = tab});
        return seen;
    }

    /// <summary>Restores the cheats as they were when made (the test's own switch).</summary>
    class MCCheatsScope
    {
    public:
        explicit MCCheatsScope(bool on) : _Cheats(CheatsOn), _Points(ResourcePoints) { CheatsOn = on; }
        ~MCCheatsScope()
        {
            CheatsOn = _Cheats;
            ResourcePoints = _Points;
            LogCurCheatChar = 0;
        }

        MCCheatsScope(const MCCheatsScope&) = delete;
        MCCheatsScope& operator=(const MCCheatsScope&) = delete;

    private:
        bool _Cheats;
        int32_t _Points;
    };

    /// <summary>A new campaign's first briefing, logistics up; its screen.</summary>
    MCCampaignScreen& StartFirstBriefing()
    {
        REQUIRE(MCTestGame::StartLogistics());
        RunWhileChanging();
        NewCampaign();
        RunWhileChanging();
        REQUIRE(MCCampaignMenu::Screen().has_value());
        REQUIRE(MCCampaignMenu::Shown());
        return MCCampaignMenu::Screen()->get();
    }
}

TEST_CASE_ISOLATED("game: 1998's logistics codes typed on BRIEFING, PURCHASING and the 'MECH BAY, pressing no key")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCCampaignScreen& screen = StartFirstBriefing();
    MCCheatsScope cheats(true);

    for (const MCCampaignScreen::MCTab tab : Tabs)
    {
        for (const MCCode& code : Codes)
        {
            MCSeen expected = ShowTab(screen, tab);
            GlobalLog()->HammerDown = false;
            MCLogInventoryStat& stat = ForceStat();
            stat.Hits = 1;
            const int32_t points = ResourcePoints;
            const std::vector<int32_t> components = ComponentCounts();

            // The keys that pressed something on the way (letter and place), and what the code did.
            std::string pressed;

            for (size_t at = 0; at < code.Letters.size(); at++)
            {
                Type(code.Letters[at]);

                // A code's first letter does what it does: COCKADOODLEDOO's C steps the INVENTORY's list where it shows.
                if (at == 0 && code.Letters[at] == 'C' && tab != MCCampaignScreen::MCTab::Briefing)
                {
                    CHECK(Seen(screen).Stock != expected.Stock);
                    expected = Seen(screen);
                }

                if (Seen(screen) != expected)
                {
                    pressed += std::format(" {}@{}", code.Letters[at], at + 1);
                    expected = Seen(screen);
                }
            }

            std::vector<int32_t> more = components;
            std::ranges::for_each(more, [](int32_t& count) { count++; });
            std::string did;
            did += stat.Hits == 0 ? " repaired" : "";
            did +=
                ComponentCounts() == more ? " components" : (ComponentCounts() != components ? " some components" : "");
            did += ResourcePoints != points ? PointsWords(ResourcePoints - points) : "";
            did += GlobalLog()->HammerDown ? " no limit" : "";
            const std::string named = std::format("{} on {}:", code.Letters, TabName(tab));
            CHECK_EQ(named + pressed, named);
            CHECK_EQ(named + did, named + DoesWords(code.Does));
            stat.Hits = 0;
            ResourcePoints = points;
        }
    }

    GlobalLog()->HammerDown = false;
    const int32_t points = ResourcePoints;

    // Each key alone does what it does, cheats on: E's tab, C's list, V's video.
    MCSeen seen = ShowTab(screen, MCCampaignScreen::MCTab::Purchasing);
    Type('E');
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::MechBay);
    seen = ShowTab(screen, MCCampaignScreen::MCTab::Purchasing);
    Type('C');
    CHECK(screen.Logistics().Stock() != seen.Stock);
    ShowTab(screen, MCCampaignScreen::MCTab::Briefing);
    REQUIRE(screen.HasVideo());
    Type('V');
    CHECK(MCVideoMenu::Shown());

    // With the operation's video docked over BRIEFING (passing it the keys), a code typed is BRIEFING's as without it.
    seen = Seen(screen);
    const std::vector<int32_t> unplayed = ComponentCounts();
    Type("HEREITCOMES");
    CHECK(Seen(screen) == seen);
    CHECK(ComponentCounts() != unplayed);

    // A key that ends what was typed does what it does: H, then Q's tab.
    ShowTab(screen, MCCampaignScreen::MCTab::Purchasing);
    Type("HQ");
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::Briefing);

    // A code left unfinished: its letters pressed nothing, and the next E is E's.
    seen = ShowTab(screen, MCCampaignScreen::MCTab::Purchasing);
    Type("HERX");
    CHECK(Seen(screen) == seen);
    Type('E');
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::MechBay);

    // A code's letter held down repeats as the code's: KE, E held, then the code typed on.
    seen = ShowTab(screen, MCCampaignScreen::MCTab::Purchasing);
    Type("KE");
    MCScreenInput::SendKeyEvent(SDL_SCANCODE_E, true);
    MCScreenInput::SendKeyEvent(SDL_SCANCODE_E, true, SDL_KMOD_NONE, true);
    MCScreenInput::SendKeyEvent(SDL_SCANCODE_E, false);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(Seen(screen) == seen);
    Type("PTHEHAMMERDOWN");
    CHECK(Seen(screen) == seen);
    CHECK_EQ(LogCurCheatChar, 0);

    // A code typed in capitals, Shift held: Shift is no key of it.
    ShowTab(screen, MCCampaignScreen::MCTab::Purchasing);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_LSHIFT, true, SDL_KMOD_LSHIFT);

    for (const char letter : std::string_view("POUNDOFFLESH"))
    {
        MCScreenInput::RealKey(LetterKey(letter), SDL_KMOD_LSHIFT);
    }

    MCScreenInput::RealKeyEvent(SDL_SCANCODE_LSHIFT, false, SDL_KMOD_NONE);
    CHECK_EQ(ResourcePoints, points + MillionPoints);
    ResourcePoints = points;

    // BRIEFING's Ctrl+Alt+= gives a thousand resource points; PURCHASING's and the 'MECH BAY's never did (OB-077).
    for (const MCCampaignScreen::MCTab tab : Tabs)
    {
        ShowTab(screen, tab);
        constexpr auto CtrlAlt = static_cast<SDL_Keymod>(SDL_KMOD_LCTRL | SDL_KMOD_LALT);
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_LCTRL, true, SDL_KMOD_LCTRL);
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_LALT, true, CtrlAlt);
        MCScreenInput::RealKey(SDL_SCANCODE_EQUALS, CtrlAlt);
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_LALT, false, SDL_KMOD_LCTRL);
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_LCTRL, false, SDL_KMOD_NONE);
        const int32_t given = tab == MCCampaignScreen::MCTab::Briefing ? BriefingPoints : 0;
        CHECK_EQ(std::string(TabName(tab)) + PointsWords(ResourcePoints - points),
                 std::string(TabName(tab)) + PointsWords(given));
        ResourcePoints = points;
    }

    // Cheats off (no cheats' file): no code, every key as it was.
    CheatsOn = false;
    const std::vector<int32_t> components = ComponentCounts();
    ShowTab(screen, MCCampaignScreen::MCTab::Purchasing);
    Type("HE");
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::MechBay);
    Type("REITCOMES");
    CHECK(ComponentCounts() == components);
}

/// <summary>
/// The battle's codes (MCGuiInput's), typed in a mission with the cheats on, each switch toggled as in 1998; their
/// letters are the battle's keys too, as they were then.
/// </summary>
TEST_CASE_ISOLATED("game: 1998's codes typed in a mission switch their cheats")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    MCCheatsScope cheats(true);

    struct MCSwitch
    {
        std::string_view Letters;
        bool* On;
    };

    const std::array<MCSwitch, 5> switches = {{
        {"FRAMEGRAPH", &AndyFramerate},
        {"OSMIUS", &CantHitMe},
        {"GLENNROCKSTHEHOUSE", &CantBlowSalvage},
        {"LORDBUNNY", &BunnyStrikesOn},
        {"DUH", &Duh},
    }};

    for (const MCSwitch& cheat : switches)
    {
        const bool was = *cheat.On;
        Type(cheat.Letters);
        CHECK_EQ(std::format("{}: {}", cheat.Letters, *cheat.On != was ? "switched" : "not switched"),
                 std::format("{}: switched", cheat.Letters));
        *cheat.On = was;
    }
}

namespace
{
    /// <summary>The frames a won mission may take to leave its battle (a minute at 15 frames a second).</summary>
    constexpr int32_t WinFrames = 900;
    /// <summary>The share of the map, in percent, MINEEYESHAVESEENTHEGLORY leaves seen (its 10 km about the middle).</summary>
    constexpr size_t RevealedPercent = 99;
    /// <summary>DEADEYE's gunnery.</summary>
    constexpr int8_t DeadEyeGunnery = 120;
    /// <summary>The scenario's result Ctrl+Alt+W gives: won.</summary>
    constexpr int32_t WonResult = 5;

    /// <summary>The bits set in the home side's fog.</summary>
    size_t HomeFogBitsSet()
    {
        size_t set = 0;

        for (const uint8_t bits : Terrain()->HomeVisibleBits().Data())
        {
            set += static_cast<size_t>(std::popcount(bits));
        }

        return set;
    }

    /// <summary>The artillery strikes in the world.</summary>
    int32_t StrikesInWorld()
    {
        int32_t strikes = 0;

        for (const std::shared_ptr<MCBaseObject>& object : ObjectList()->DefaultList())
        {
            strikes += object->ObjectClass == MCObjectClass::Artillery ? 1 : 0;
        }

        return strikes;
    }

    /// <summary><paramref name="key"/> pressed with Ctrl and Alt held, as the player presses it, then a frame.</summary>
    void CtrlAltKey(SDL_Scancode key)
    {
        constexpr auto held = static_cast<SDL_Keymod>(SDL_KMOD_LCTRL | SDL_KMOD_LALT);
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_LCTRL, true, SDL_KMOD_LCTRL);
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_LALT, true, held);
        MCScreenInput::RealKeyEvent(key, true, held);
        MCScreenInput::RealKeyEvent(key, false, held);
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_LALT, false, SDL_KMOD_LCTRL);
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_LCTRL, false, SDL_KMOD_NONE);
        MCTestGame::RunFrame(FlowFrame);
    }

    /// <summary>
    /// Port-only (Redux HD): the battle's codes that act on the battle, typed in mission 1 in <paramref name="style"/>:
    /// MINEEYESHAVESEENTHEGLORY sees the whole map, LORRIE repairs and rearms the force, DEADEYE makes its pilots
    /// dead shots, LORDBUNNY's strike lands where clicked, and Ctrl+Alt+W wins, the battle ending whatever interface
    /// it had.
    /// </summary>
    void BattleCodes(MCInterfaceStyle style)
    {
        MCTestGame::BootOptions.Started = [style] { TacticalInterface()->SetStyle(style); };
        REQUIRE(MCTestGame::StartMission(1));
        MCCheatsScope cheats(true);
        const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
        CHECK_EQ(TacticalMap() != nullptr, style == MCInterfaceStyle::Classic);
        CHECK_EQ(iface->MechBar != nullptr, style == MCInterfaceStyle::Classic);

        // MINEEYESHAVESEENTHEGLORY: the map seen.
        const size_t allBits = Terrain()->HomeVisibleBits().Data().size() * 8;
        const size_t seenBefore = HomeFogBitsSet();
        Type("MINEEYESHAVESEENTHEGLORY");
        const size_t seenAfter = HomeFogBitsSet();
        std::cout << std::format("  fog seen: {} of {} bits, then {}\n", seenBefore, allBits, seenAfter);
        CHECK(seenAfter > seenBefore);
        CHECK(seenAfter * 100 >= allBits * RevealedPercent);

        // LORRIE: the force's first unit, its armour, structure and a weapon broken, made whole.
        REQUIRE(!iface->Battle().Force.empty());
        const auto mover = std::static_pointer_cast<MCMover>(LockObject(iface->Battle().Force.front()->Mover));
        REQUIRE(mover != nullptr);
        REQUIRE(mover->NumWeapons > 0);
        mover->Armor[0].CurArmor = 0.0f;
        mover->BodyAt(0).CurInternalStructure = static_cast<float>(mover->BodyAt(0).MaxInternalStructure) / 2.0f;
        mover->Inventory[mover->NumOther].Disabled = 1;
        Type("LORRIE");
        CHECK_EQ(mover->Armor[0].CurArmor, static_cast<float>(mover->Armor[0].MaxArmor));
        CHECK_EQ(mover->BodyAt(0).CurInternalStructure, static_cast<float>(mover->BodyAt(0).MaxInternalStructure));
        CHECK_EQ(mover->Inventory[mover->NumOther].Disabled, 0);

        // DEADEYE: every pilot of the force a dead shot.
        Type("DEADEYE");

        for (const std::shared_ptr<MCForceUnit>& unit : iface->Battle().Force)
        {
            const auto unitMover = std::static_pointer_cast<MCMover>(LockObject(unit->Mover));

            if (unitMover != nullptr && unitMover->GetPilot() != nullptr && unitMover->IsDisabled() == 0)
            {
                CHECK_EQ(unitMover->GetPilot()->Skills[SkillGunnery], DeadEyeGunnery);
            }
        }

        // LORDBUNNY, then a click on the battlefield with B held: a large strike where clicked.
        Type("LORDBUNNY");
        REQUIRE(BunnyStrikesOn);
        const std::shared_ptr<MCGuiObject> view = MainHolder()->GetActivePane();
        REQUIRE(view != nullptr);
        const int32_t viewX = view->GlobalX() + view->Width() / 2;
        const int32_t viewY = view->GlobalY() + view->Height() / 2;
        const int32_t strikesBefore = StrikesInWorld();
        MCScreenInput::RealMove(viewX, viewY);
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_B, true, SDL_KMOD_NONE);
        CHECK(iface->CurrentMode() == MCInterfaceMode::DebugStrike);
        MCScreenInput::RealClick(viewX, viewY);
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_B, false, SDL_KMOD_NONE);
        CHECK_EQ(StrikesInWorld(), strikesBefore + 1);
        BunnyStrikesOn = false;

        // Ctrl+Alt+W: won, the battle over and the results up (they read the battle model, emptied as they close).
        CtrlAltKey(SDL_SCANCODE_W);
        CHECK_EQ(ScenarioResult, WonResult);

        for (int32_t frame = 0; frame < WinFrames && Mission()->State == MCMissionState::Scenario; frame++)
        {
            MCTestGame::RunFrame(FlowFrame);
        }

        CHECK_EQ(std::to_underlying(Mission()->State), std::to_underlying(MCMissionState::Results));
        CHECK(!iface->Battle().Force.empty());
    }
}

TEST_CASE_ISOLATED("game: 1998's codes that act on the battle work with 1998's interface (CLASSIC)")
{
    if (MCTestGame::Available())
    {
        BattleCodes(MCInterfaceStyle::Classic);
    }
}

/// <summary>Port-only (Redux HD): the same codes with none of 1998's interface made (MODERN).</summary>
TEST_CASE_ISOLATED("game: 1998's codes that act on the battle work with none of 1998's interface made (MODERN)")
{
    if (MCTestGame::Available())
    {
        BattleCodes(MCInterfaceStyle::Modern);
    }
}
