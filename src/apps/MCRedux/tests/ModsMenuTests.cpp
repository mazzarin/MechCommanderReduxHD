#include "stdafx.h"
#include "MCMenusPictures.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "MCTestFans.h"
#include "MCTestGuest.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCScreenChange.h"
#include "lib/MCFile.h"
#include "lib/MCFitText.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMapPackage.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCMods.h"
#include "logistics/MCModsAsk.h"
#include "logistics/MCModsMenu.h"
#include "logistics/MCSaves.h"
#include "logistics/MCSavesMenu.h"
#include "main/MCLogistics.h"
#include "main/MCPrefs.h"
#include "main/MCSystemConfig.h"
#include "platform/MCDisplay.h"
#include "mission/MCMission.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"
#include "platform/MCTrash.h"
#include "ui/MCRmlChecks.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlMenus.h"

#include <RmlUi/Core/Element.h>

#include <fstream>
#include <iostream>

// Port-only (Redux HD; the workspace's SPEC-mods.md, "Single player"): the player's mods in the game: MODS' screen, the
// campaign started with them, its save opened with others, and a battle's save, which goes on with its own alone.

namespace
{
    using MCRemadeTest::DragTo;
    using MCTestGuest::ClickOn;
    using MCTestGuest::ElementOf;
    using MCTestGuest::OnMainMenu;
    using MCTestGuest::RowsOf;
    using MCTestGuest::SettleUntil;

    constexpr std::string_view Group = "mc_mods_menu_tests";
    constexpr std::string_view Carrier = "data/missions/profiles/pv20400.fit";
    constexpr std::string_view CarrierInGame = "data\\missions\\profiles\\pv20400.fit";
    constexpr const char* SaveName = "WithMods";
    constexpr float FlowFrame = 1.0f / 60.0f;

    void RunWhileChanging()
    {
        MCTestGame::RunWhileChanging(FlowFrame);
    }

    void Settle()
    {
        for (int32_t frame = 0; frame < 4; frame++)
        {
            MCTestGame::RunFrame(FlowFrame);
        }
    }

    std::string GameFile(std::string_view path)
    {
        MCFile file;
        REQUIRE_EQ(file.Open(std::string(path)), 0);
        std::string text(static_cast<size_t>(file.FileSize()), '\0');
        file.Read(std::span(reinterpret_cast<uint8_t*>(text.data()), text.size()));
        return text;
    }

    /// <summary>The carrier's name in the game's data now.</summary>
    std::string CarrierName()
    {
        return MCFitText(GameFile(CarrierInGame)).Value("General", "Name").value_or("");
    }

    /// <summary>A mod in <paramref name="root"/>'s Mods that names the carrier <paramref name="name"/>.</summary>
    void WriteMod(const std::filesystem::path& root, std::string_view folder, std::string_view name)
    {
        MCFitText carrier(GameFile(CarrierInGame));
        carrier.Set("General", "st", "Name", std::format("\"{}\"", name));
        const std::filesystem::path file = root / "Mods" / folder / Carrier;
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << carrier.Text();
    }

    MCModsScreen& ModsScreen()
    {
        const MCOptionalRef<MCModsScreen> screen = MCModsMenu::Screen();
        REQUIRE(screen.has_value());
        return screen->get();
    }

    bool OnMods()
    {
        return MCRemadeTest::OnTop<MCModsScreen>() != nullptr && !MCScreenChange::Running();
    }

    /// <summary>MODS opened from the main menu, its mods read.</summary>
    MCModsScreen& OpenMods()
    {
        ClickOn(MCMainPanel::Main, "mods");
        RunWhileChanging();
        REQUIRE(OnMods());
        REQUIRE(SettleUntil([] { return !MCMods::Game().Looking(); }));
        Settle();
        return ModsScreen();
    }

    void ClickMods(const char* id)
    {
        Rml::Element* const element = ElementOf(ModsScreen(), id);
        REQUIRE(element != nullptr);
        MCTestGuest::RealClickOn(*element);
        RunWhileChanging();
        REQUIRE(SettleUntil([] { return !MCMods::Game().Looking(); }));
        Settle();
    }

    std::vector<std::string> NamesShown()
    {
        std::vector<std::string> names;
        std::ranges::transform(ModsScreen().Rows(), std::back_inserter(names), &MCModsScreen::MCRow::Name);
        return names;
    }

    std::shared_ptr<MCRmlDialog> Dialog()
    {
        return MCRemadeTest::OnTop<MCRmlDialog>();
    }

    bool OnBriefing()
    {
        return GlobalLog() != nullptr && MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing) &&
               MCCampaignMenu::Shown() && MCCampaignMenu::Ready() && !MCScreenChange::Running();
    }

    void ToMainMenu()
    {
        MCMenuScreens::LeaveCampaign();
        RunWhileChanging();
        REQUIRE(OnMainMenu());
        GlobalLog()->CurrentMission = -1;
    }

    /// <summary>LOAD GAME's LOAD of the save, as far as its question or its briefing.</summary>
    void LoadIt()
    {
        MCSavesMenu::OpenLoad(std::nullopt);
        RunWhileChanging();
        const MCOptionalRef<MCSavesScreen> screen = MCSavesMenu::Screen();
        REQUIRE(screen.has_value());
        // The newest is picked: the one just made.
        REQUIRE(!screen->get().Rows().empty());
        Rml::Element* const main = ElementOf(screen->get(), "main");
        REQUIRE(main != nullptr);
        MCTestGuest::RealClickOn(*main);
        RunWhileChanging();
        Settle();
    }
}

TEST_CASE("mods: a file thrown away goes into a desktop's Trash with where it was")
{
    const MCScratchFolder scratch(Group, "trash");
    const std::filesystem::path root = scratch.Path();
    std::filesystem::create_directories(root / "Mods" / "50% off");
    std::ofstream(root / "Mods" / "50% off" / "a.fst") << "x";
    REQUIRE(MCTrash::PutInto(root / "Mods" / "50% off", root / "Trash", root / "none").has_value());
    CHECK(!std::filesystem::exists(root / "Mods" / "50% off"));
    CHECK(std::filesystem::exists(root / "Trash" / "files" / "50% off" / "a.fst"));
    std::ifstream in(root / "Trash" / "info" / "50% off.trashinfo");
    const std::string info(std::istreambuf_iterator<char>(in), {});
    CHECK(info.starts_with("[Trash Info]\nPath="));
    CHECK(info.contains("50%25%20off\nDeletionDate=20"));
#if !defined(_WIN32)
    // No Windows desktop has such a Trash: its paths have a drive and backslashes.
    CHECK(info.starts_with("[Trash Info]\nPath=/"));
    CHECK(info.contains("/Mods/50%25%20off\n"));
#endif

    // Another of the name beside it.
    std::filesystem::create_directories(root / "Mods" / "50% off");
    REQUIRE(MCTrash::PutInto(root / "Mods" / "50% off", root / "Trash", root / "none").has_value());
    CHECK(std::filesystem::exists(root / "Trash" / "files" / "50% off.2"));
    CHECK(!MCTrash::PutInto(root / "Mods" / "gone", root / "Trash", root / "none").has_value());
    CHECK(!std::filesystem::exists(root / "Trash" / "info" / "gone.trashinfo"));
}

TEST_CASE_ISOLATED(
    "mods: MODS lists the folder, turns mods on, orders them by a drag or the keys, and says what differs")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCScratchFolder scratch(Group, "screen");
    MCMods::SetRootForTests(scratch.Path());
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    REQUIRE(OnMainMenu());

    // Nothing there yet: how to put a mod there.
    MCModsScreen& screen = OpenMods();
    CHECK(screen.Rows().empty());
    CHECK(MCRemadeTest::Visible(screen, "empty-folder"));
    CHECK(!MCRemadeTest::Visible(screen, "main"));
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    RunWhileChanging();
    REQUIRE(OnMainMenu());

    WriteMod(scratch.Path(), "Alpha", "Maxim");
    WriteMod(scratch.Path(), "Beta", "Hauler");
    WriteMod(scratch.Path(), "Gamma", "Mule");
    std::ofstream(scratch.Path() / "Mods" / "START0.PKK") << "x";
    OpenMods();
    CHECK_EQ(NamesShown(), (std::vector<std::string>{"Alpha", "Beta", "Gamma", "Loose files in Mods"}));
    CHECK_EQ(screen.Count(), "3 mods · 0 on");
    CHECK_EQ(screen.Rows().front().Line, "1 vehicle");
    CHECK_EQ(screen.Rows().front().Word, "Off");
    CHECK(screen.Rows().back().Word.empty());
    CHECK_EQ(screen.MainWord(), "Turn on");

    // The top one of two that differ is used, and the other says so.
    ClickMods("main");
    CHECK_EQ(screen.Rows().front().Word, "On");
    CHECK_EQ(screen.MainWord(), "Turn off");
    screen.Toggle(1);
    REQUIRE(SettleUntil([] { return !MCMods::Game().Looking(); }));
    Settle();
    CHECK_EQ(screen.Count(), "3 mods · 2 on");
    CHECK_EQ(screen.Picked(), 1);
    CHECK_EQ(screen.Rows()[1].Line, "Alpha goes before it");
    REQUIRE_EQ(screen.Clashes().size(), size_t{1});
    CHECK_EQ(screen.Clashes().front().With, "With Alpha");
    CHECK_EQ(screen.Clashes().front().Text, "Both change the Elem. Carrier. Alpha's are used.");
    CHECK(screen.Clashes().front().Usable);

    // USE THIS MOD'S: just above the other.
    screen.UseThis(0);
    REQUIRE(SettleUntil([] { return !MCMods::Game().Looking(); }));
    Settle();
    CHECK_EQ(NamesShown().front(), "Beta");
    CHECK_EQ(screen.Picked(), 0);
    CHECK_EQ(screen.Clashes().front().Text, "Both change the Elem. Carrier. This mod's are used.");

    // Shift and Down, its row's keys kept with it.
    screen.Pick(0);
    CHECK(screen.OnKey(Rml::Input::KI_DOWN, Rml::Input::KM_SHIFT));
    Settle();
    CHECK_EQ(NamesShown(), (std::vector<std::string>{"Alpha", "Beta", "Gamma", "Loose files in Mods"}));
    CHECK_EQ(screen.Picked(), 1);

    // Gamma dragged to the top; then under the loose files, which stay at the foot.
    REQUIRE(SettleUntil([] { return !MCMods::Game().Looking(); }));
    Settle();
    std::vector<Rml::Element*> rows = RowsOf(screen, "rows");
    REQUIRE_EQ(rows.size(), size_t{4});
    DragTo(*rows[2], *rows[0]);
    Settle();
    CHECK_EQ(NamesShown().front(), "Gamma");
    CHECK_EQ(screen.Picked(), 0);
    REQUIRE(SettleUntil([] { return !MCMods::Game().Looking(); }));
    Settle();
    rows = RowsOf(screen, "rows");
    DragTo(*rows[0], *rows[3]);
    Settle();
    CHECK_EQ(NamesShown(), (std::vector<std::string>{"Alpha", "Beta", "Gamma", "Loose files in Mods"}));

    // The list stays for the next start of the game.
    const std::vector<MCModsFolder::MCListed> list = MCModsFolder::Read(MCFileSystem::UserRoot());
    CHECK(list == (std::vector<MCModsFolder::MCListed>{{"Alpha", true}, {"Beta", true}, {"Gamma", false}}));
    screen.Pick(3);
    CHECK_EQ(screen.Says().front(), "Put each mod in its own folder.");
    CHECK_EQ(screen.Says().back(), "START0.PKK");

    // Whole and legible at every player's window, with a clash, and with the loose files' page.
    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
    REQUIRE(menus.has_value());

    for (const int row : {1, 3})
    {
        screen.Pick(row);

        for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::PlayersWindows)
        {
            menus->get().SetWindow(window.Width, window.Height);
            menus->get().Frame();
            const std::string where = std::format("row {} {}x{}: ", row, window.Width, window.Height);
            CHECK_EQ(where + MCRmlChecks::BoxProblems(menus->get().Menus().Context()), where);
            CHECK_EQ(where + MCRmlChecks::Illegible(menus->get().Menus().Context(),
                                                    MCRmlMenus::MenusUnit(window.Width, window.Height)),
                     where);
        }
    }
}

TEST_CASE_ISOLATED(
    "mods: a campaign plays with the mods it was started with, and its save opens with others when asked")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCScratchFolder scratch(Group, "campaign");
    MCMods::SetRootForTests(scratch.Path());
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    WriteMod(scratch.Path(), "Alpha", "Maxim");
    WriteMod(scratch.Path(), "Beta", "Hauler");
    const std::string own = CarrierName();
    MCModsScreen& screen = OpenMods();
    screen.Toggle(0);
    // Nothing in play changes with the list.
    REQUIRE(SettleUntil([] { return !MCMods::Game().Looking(); }));
    CHECK_EQ(CarrierName(), own);
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    RunWhileChanging();

    NewCampaign();
    RunWhileChanging();
    REQUIRE(SettleUntil(OnBriefing));
    CHECK_EQ(CarrierName(), "Maxim");
    REQUIRE_EQ(MCLogistics::SaveCampaign(SaveName), 0);
    // The load is over: the next start asks nothing.
    CHECK(!std::filesystem::exists(MCFileSystem::UserRoot() / "mods-loading.txt"));

    // The menus keep the campaign's mods; a match plays the game's own data.
    ToMainMenu();
    CHECK_EQ(CarrierName(), "Maxim");
    REQUIRE(MCFanCampaign::Change(std::nullopt));
    CHECK_EQ(CarrierName(), own);
    REQUIRE(MCFanCampaign::Change(MCFanCampaign::HeldData()));
    CHECK_EQ(CarrierName(), "Maxim");

    // The save's mods are those on: no question.
    LoadIt();
    CHECK(Dialog() == nullptr);
    REQUIRE(SettleUntil(OnBriefing));
    CHECK_EQ(CarrierName(), "Maxim");
    ToMainMenu();

    // Others on: the save's own, or those.
    MCMods::Game().SetOn("Alpha", false);
    MCMods::Game().SetOn("Beta", true);
    LoadIt();
    REQUIRE(Dialog() != nullptr);
    CHECK_EQ(MCRemadeTest::Words(*Dialog(), "heading"), "Which mods?");
    // Both its buttons are answers: its hint line says what Escape does, as no other dialog's does.
    REQUIRE_EQ(Dialog()->Keys.size(), size_t{1});
    CHECK_EQ(Dialog()->Keys.front().Does, std::string("Cancel"));
    Dialog()->PressMain();
    REQUIRE(SettleUntil(OnBriefing));
    CHECK_EQ(CarrierName(), "Maxim");
    ToMainMenu();
    LoadIt();
    REQUIRE(Dialog() != nullptr);
    Dialog()->PressOther();
    REQUIRE(SettleUntil(OnBriefing));
    CHECK_EQ(CarrierName(), "Hauler");
    ToMainMenu();

    // None on, and the mod gone: its save has what it needs.
    std::vector<std::string> names;
    std::ranges::transform(MCMods::Game().Rows(), std::back_inserter(names), &MCMods::MCRow::Name);
    MCMods::Game().TurnOff(names);
    std::filesystem::rename(scratch.Path() / "Mods" / "Alpha", scratch.Path() / "Alpha");
    LoadIt();
    REQUIRE(Dialog() != nullptr);
    Dialog()->PressMain();
    REQUIRE(SettleUntil(OnBriefing));
    CHECK_EQ(CarrierName(), "Maxim");
    ToMainMenu();
    LoadIt();
    REQUIRE(Dialog() != nullptr);
    Dialog()->PressOther();
    REQUIRE(SettleUntil(OnBriefing));
    CHECK_EQ(CarrierName(), own);
    // Saved so, it's a save without mods, as one always was.
    REQUIRE_EQ(MCLogistics::SaveCampaign(SaveName), 0);
    const std::expected<std::vector<uint8_t>, int32_t> plain = MCSaves::ReadFile(SaveName, std::nullopt);
    REQUIRE(plain.has_value());
    CHECK(!MCMods::RecordIn(*plain).has_value());
}

/// <summary>
/// A fan campaign started, saved, left and loaded while the player has a mod on: the mod never plays in it, nothing is
/// asked, and it plays in the game's own campaign before and after it.
/// </summary>
TEST_CASE_ISOLATED("mods: a fan campaign starts, saves and loads without the player's mods, which the game's own has")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view FanId = "fan-of-mods";
    // Its missions are the game's own: a package gives only what it changes.
    constexpr std::array<MCTestFans::MCFanManifest, 1> Fans{
        {{FanId, R"j({"id": "fan-of-mods", "name": "Fans", "version": "1",
        "campaigns": [{"slot": "original", "name": "Fans", "credit": "A fan", "missions": 1}]})j"}}};
    const MCScratchFolder scratch(Group, "fan");
    MCMods::SetRootForTests(scratch.Path());
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    const MCTestFans::MCFansGot fans(Group, Fans);

    if (!fans.Linked())
    {
        return;
    }

    const MCTestFans::MCPackageWrites writes(FanId);
    WriteMod(scratch.Path(), "Alpha", "Maxim");
    const std::string own = CarrierName();
    OpenMods().Toggle(0);
    REQUIRE(SettleUntil([] { return !MCMods::Game().Looking(); }));
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    RunWhileChanging();

    // As CAMPAIGNS starts the game's own, whichever is in play.
    const auto startOwn = []
    {
        MCMainMenuModel::NewCampaign(MCSaves::MCCampaign::Original, std::nullopt);
        RunWhileChanging();
        REQUIRE(SettleUntil(OnBriefing));
        CHECK(!MCFanCampaign::InPlayId().has_value());
        CHECK_EQ(CarrierName(), "Maxim");
        ToMainMenu();
    };

    const auto checkFan = [&own, FanId]
    {
        CHECK(MCFanCampaign::InPlayId() == std::string(FanId));
        CHECK(MCFanCampaign::InPlayData().Mods == nullptr);
        CHECK_EQ(CarrierName(), own);
    };

    startOwn();
    MCMainMenuModel::NewCampaign(MCSaves::MCCampaign::Original, std::string(FanId));
    RunWhileChanging();
    REQUIRE(SettleUntil(OnBriefing));
    checkFan();
    REQUIRE_EQ(MCLogistics::SaveCampaign(SaveName), 0);
    ToMainMenu();
    checkFan();

    // Its save says no mods, so none are asked about, though one is on.
    MCSaves::Game().Refresh();
    LoadIt();
    CHECK(Dialog() == nullptr);
    REQUIRE(SettleUntil(OnBriefing));
    checkFan();
    ToMainMenu();
    startOwn();
}

TEST_CASE_ISOLATED("mods: the game closed while loading with mods on asks at the next main menu")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCScratchFolder scratch(Group, "closed");
    MCMods::SetRootForTests(scratch.Path());
    std::filesystem::create_directories(scratch.Path() / "Mods" / "Alpha");
    // The test's own from here, not the game's folder: the list is written before the game starts.
    std::filesystem::create_directories(MCTestGame::UserFolder());
    MCFileSystem::SetUserRoot(MCTestGame::UserFolder());
    const std::filesystem::path marker = MCFileSystem::UserRoot() / "mods-loading.txt";
    const std::array list = {MCModsFolder::MCListed{"Alpha", true}};
    REQUIRE(MCModsFolder::Write(MCFileSystem::UserRoot(), list));
    std::ofstream(marker) << "Alpha\n";
    MCMods::Game().Start();
    CHECK(!std::filesystem::exists(marker));
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    REQUIRE(SettleUntil([] { return Dialog() != nullptr; }));
    CHECK_EQ(MCRemadeTest::Words(*Dialog(), "heading"), "The game closed while loading with mods on.");
    Dialog()->PressMain();
    Settle();
    CHECK(!MCMods::Game().AnyOn());
    CHECK(Dialog() == nullptr);
}

/// <summary>
/// Tool: <c>--mods-shots &lt;width&gt;x&lt;height&gt;</c>, with <c>--shots &lt;folder&gt;</c> and <c>--game</c> an install with a
/// Mods folder: MODS with every mod off, each picked; then all turned on, each picked again; and the main menu.
/// </summary>
TEST_CASE_ISOLATED("tool: --mods-shots saves MODS with each mod picked, off and on")
{
    const std::optional<std::string_view> shots = MCTest::Option("mods-shots");

    if (!shots.has_value() || !MCTestGame::Available())
    {
        return;
    }

    int width = 0;
    int height = 0;
    const size_t by = shots->find('x');
    REQUIRE(by != std::string_view::npos);
    std::from_chars(shots->data(), shots->data() + by, width);
    std::from_chars(shots->data() + by + 1, shots->data() + shots->size(), height);
    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(MCMenusPictures::SetWindowPixels(*display, width, height));
    RunWhileChanging();
    Settle();
    std::cout << MCMenusPictures::WindowNow(*display, "mods_main_menu") << '\n';
    MCModsScreen& screen = OpenMods();

    for (const bool on : {false, true})
    {
        for (int row = 0; row < static_cast<int>(screen.Rows().size()); row++)
        {
            if (on)
            {
                screen.Toggle(row);
                REQUIRE(SettleUntil([] { return !MCMods::Game().Looking(); }, std::chrono::seconds(60)));
            }

            screen.Pick(row);
            Settle();
            std::cout << std::format(
                "  {}: {}: {}\n", screen.Rows()[static_cast<size_t>(row)].Name,
                screen.Rows()[static_cast<size_t>(row)].Line,
                MCMenusPictures::WindowNow(*display, std::format("mods_{}_{}", on ? "on" : "off", row)));
        }
    }

    screen.PressRemove();
    Settle();
    std::cout << MCMenusPictures::WindowNow(*display, "mods_remove") << '\n';
}
