#include "stdafx.h"

// Port-only (Linux): the game's controls put in Steam on a Steam Deck (MCSteamDeck.h) with folders of the test's own in
// Steam's place, and the menus' question and switch for them (logistics/MCSteamDeckSetup.h). Windows' builds have only the
// menus' part. What Steam itself does with the files is a Deck's to show.

#include "MCContentFixture.h"
#include "MCMenusPictures.h"
#include "MCScratchFolder.h"
#include "ScreenInput.h"
#include "MCTest.h"
#include "MCTestMenus.h"
#include "RemadeScreens.h"
#include "TestGame.h"
#include "gui/MCGuiGlobals.h"
#include "iface/MCKeyBindings.h"
#include "lib/MCFitIniFile.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCSettingsModel.h"
#include "logistics/MCSteamDeckSetup.h"
#include "main/MCPrefs.h"
#include "main/MCSystemConfig.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"
#include "platform/MCPresenter.h"
#include "ui/MCRmlDialog.h"
#include "update/MCUpdateDisk.h"

#include <chrono>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>

#ifndef _WIN32
#include "../MCSteamDeck.h"
#include "MCTestVariable.h"

#include <unistd.h>
#endif

namespace
{
    constexpr std::string_view LayoutFile = "controller_neptune_mechcommander_redux_hd.vdf";

    std::string Read(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        std::ostringstream text;
        text << file.rdbuf();
        return text.str();
    }

    /// <summary>The layout in the source (src/linux), found as MapCommandTests finds the guide; empty when it isn't.</summary>
    std::string PackedLayout()
    {
        const std::filesystem::path place = std::filesystem::path("src/linux") / LayoutFile;
        std::filesystem::path path = std::filesystem::path(__FILE__).parent_path() / "../../../.." / place;

        for (std::filesystem::path folder = std::filesystem::absolute(MCTest::Program());
             !std::filesystem::exists(path) && folder.has_relative_path(); folder = folder.parent_path())
        {
            path = folder.parent_path() / place;
        }

        return Read(path);
    }
}

/// <summary>
/// The layout presses the original's keys: each is one of a command's as the game starts with them, so a key changed in the
/// game's table can't leave a Deck's button dead: whole, so one that needs Shift, Ctrl or Alt too isn't it (Alt alone has
/// Alt's bit). Shift, Ctrl and Escape alone are no command's: they go with a click,
/// and with F1 to F4, or are the menus' own.
/// </summary>
TEST_CASE("Steam Deck: every key of the layout is one the game listens to")
{
    const std::map<std::string, uint32_t, std::less<>> codes = {{"1", 0x02},           {"2", 0x03},
                                                                {"3", 0x04},           {"4", 0x05},
                                                                {"BACKSPACE", 0x0e},   {"TAB", 0x0f},
                                                                {"E", 0x12},           {"T", 0x14},
                                                                {"I", 0x17},           {"O", 0x18},
                                                                {"A", 0x1e},           {"S", 0x1f},
                                                                {"F", 0x21},           {"G", 0x22},
                                                                {"J", 0x24},           {"L", 0x26},
                                                                {"X", 0x2d},           {"C", 0x2e},
                                                                {"V", 0x2f},           {"N", 0x31},
                                                                {"M", 0x32},           {"LEFT_ALT", 0x38 | KeyAlt},
                                                                {"SPACE", 0x39},       {"F1", 0x3b},
                                                                {"F2", 0x3c},          {"F3", 0x3d},
                                                                {"F4", 0x3e},          {"F5", 0x3f},
                                                                {"F6", 0x40},          {"KEYPAD_7", 0x47},
                                                                {"KEYPAD_8", 0x48},    {"KEYPAD_9", 0x49},
                                                                {"KEYPAD_4", 0x4b},    {"KEYPAD_5", 0x4c},
                                                                {"KEYPAD_6", 0x4d},    {"KEYPAD_1", 0x4f},
                                                                {"KEYPAD_3", 0x51},    {"HOME", 0x147},
                                                                {"UP_ARROW", 0x148},   {"PAGE_UP", 0x149},
                                                                {"LEFT_ARROW", 0x14b}, {"RIGHT_ARROW", 0x14d},
                                                                {"DOWN_ARROW", 0x150}, {"PAGE_DOWN", 0x151}};
    const std::set<std::string, std::less<>> besides = {"LEFT_SHIFT", "LEFT_CONTROL", "ESCAPE"};

    std::set<uint32_t> commands;

    for (const uint32_t key : MCKeyBindings::Defaults())
    {
        if (key != MCKeyBindings::NoKey)
        {
            commands.insert(key);
        }
    }

    const std::string layout = PackedLayout();
    REQUIRE(!layout.empty());
    const std::regex press("key_press ([A-Z0-9_]+)");
    int pressed = 0;

    for (std::sregex_iterator at(layout.begin(), layout.end(), press), end; at != end; ++at)
    {
        const std::string name = (*at)[1];
        MCTest::Scope scope(name);
        pressed++;

        if (!besides.contains(name))
        {
            const auto code = codes.find(name);
            REQUIRE(code != codes.end());
            CHECK(commands.contains(code->second));
        }
    }

    CHECK(pressed > 40);
}

#ifndef _WIN32

namespace
{
    using MCSteamDeck::MCEntry;

    constexpr std::string_view Group = "mc_steam_deck_tests";
    constexpr std::string_view Key = "mechcommander redux hd";
    /// <summary>A file as Steam writes it: two games, one the player gave a layout of their own.</summary>
    constexpr std::string_view Two = "\"controller_config\"\n{\n\t\"old game\"\n\t{\n\t\t\"template\"\t\t"
                                     "\"controller_neptune_wasd.vdf\"\n\t}\n\t\"other game\"\n\t{\n\t\t\"autosave\"\t\t"
                                     "\"1\"\n\t}\n}\n";
    constexpr std::string_view Ours = "\t\"mechcommander redux hd\"\n\t{\n\t\t\"template\"\t\t"
                                      "\"controller_neptune_mechcommander_redux_hd.vdf\"\n\t}\n";

    /// <summary>A game's entry that says <paramref name="says"/>, in a file of its own.</summary>
    std::string One(std::string_view says)
    {
        return std::format("\"controller_config\"\n{{\n\t\"{}\"\n\t{{\n\t\t{}\n\t}}\n}}\n", Key, says);
    }

    /// <summary>A field of Steam's binary form: its kind, its name, its value's bytes.</summary>
    std::string Field(char kind, std::string_view name, std::string_view value)
    {
        return std::string(1, kind) + std::string(name) + '\0' + std::string(value);
    }

    std::string TextField(std::string_view name, std::string_view value)
    {
        return Field('\x01', name, std::string(value) + '\0');
    }

    /// <summary>A shortcuts.vdf as Steam writes it, with a game for each name, program and options.</summary>
    std::string Shortcuts(std::initializer_list<std::array<std::string_view, 3>> games)
    {
        std::string bytes = Field('\0', "shortcuts", "");
        int number = 0;

        for (const auto& [name, program, options] : games)
        {
            bytes += Field('\0', std::to_string(number++), "");
            bytes += Field('\x02', "appid", std::string("\xf0\x9f\x8e\xae", 4));
            bytes += TextField("AppName", name) + TextField("Exe", program) + TextField("StartDir", "\"/home/deck/\"");
            bytes += TextField("LaunchOptions", options) + Field('\x02', "IsHidden", std::string(4, '\0'));
            bytes += Field('\0', "tags", TextField("0", "favorite") + '\x08') + '\x08';
        }

        return bytes + "\x08\x08";
    }

    /// <summary>A Steam folder with accounts, the game's AppImage and what's packed in it, in a scratch folder.</summary>
    class MCDeck
    {
    public:
        explicit MCDeck(std::string_view name, std::initializer_list<std::string_view> accounts = {"12345678"})
            : _Folder(Group, name)
        {
            const std::filesystem::path& root = _Folder.Path();
            Places = {.Steam = root / "Steam",
                      .Data = root / "share",
                      .AppImage = root / "Games" / "Redux HD.AppImage",
                      .Layout = root / "packed" / LayoutFile,
                      .Picture = root / "packed" / "MCRedux.png"};
            Write(Templates() / "controller_neptune_wasd.vdf", "Steam's");
            Write(Places.AppImage, "the game");
            Write(Places.Layout, "the layout");
            Write(Places.Picture, "the picture");

            for (const std::string_view account : accounts)
            {
                std::filesystem::create_directories(Chosen(account).parent_path());
                std::filesystem::create_directories(Places.Steam / "userdata" / account / "config");
            }
        }

        static void Write(const std::filesystem::path& path, std::string_view bytes)
        {
            std::filesystem::create_directories(path.parent_path());
            std::ofstream(path, std::ios::binary) << bytes;
        }

        std::filesystem::path Templates() const { return Places.Steam / "controller_base/templates"; }

        std::filesystem::path Chosen(std::string_view account = "12345678") const
        {
            return Places.Steam / "steamapps/common/Steam Controller Configs" / account / "config" /
                   MCSteamDeck::ChosenName;
        }

        std::filesystem::path ShortcutsFile(std::string_view account = "12345678") const
        {
            return Places.Steam / "userdata" / account / "config/shortcuts.vdf";
        }

        /// <summary>The setup, asking this for Steam: each address is kept.</summary>
        std::expected<MCSteamDeck::MCSet, std::string> SetUp(bool overSteams = true)
        {
            return MCSteamDeck::SetUp(*Disk, Places, overSteams,
                                      [this](const std::string& address) -> std::expected<void, std::string>
                                      {
                                          Asked.push_back(address);
                                          return {};
                                      });
        }

        /// <summary>Every file under the scratch folder, what's in it and when it was written.</summary>
        std::map<std::string, std::pair<std::string, std::filesystem::file_time_type>> Files() const
        {
            std::map<std::string, std::pair<std::string, std::filesystem::file_time_type>> files;

            for (const auto& entry : std::filesystem::recursive_directory_iterator(_Folder.Path()))
            {
                if (entry.is_regular_file())
                {
                    files[entry.path().lexically_relative(_Folder.Path()).string()] = {Read(entry.path()),
                                                                                       entry.last_write_time()};
                }
            }

            return files;
        }

        /// <summary>Every file's time put back, so one written again can't have the time it had.</summary>
        void Age() const
        {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(_Folder.Path()))
            {
                if (entry.is_regular_file())
                {
                    std::filesystem::last_write_time(entry.path(), entry.last_write_time() - std::chrono::hours(1));
                }
            }
        }

        /// <summary>Who has signed in, as Steam's file says it: each one's Steam number and what's said of them.</summary>
        void SignedIn(std::initializer_list<std::array<std::string_view, 2>> users) const
        {
            std::string text = "\"users\"\n{\n";

            for (const auto& [number, says] : users)
            {
                text += std::format("\t\"{}\"\n\t{{\n\t\t\"AccountName\"\t\t\"a\"\n\t\t{}\n\t}}\n", number, says);
            }

            Write(Places.Steam / "config/loginusers.vdf", text + "}\n");
        }

        MCSteamDeck::MCPlaces Places;
        std::unique_ptr<MCUpdateDisk> Disk = MakeDisk();
        std::vector<std::string> Asked;

    private:
        MCScratchFolder _Folder;
    };
}

TEST_CASE("Steam Deck: the machine's name says it's one, or Steam does")
{
    CHECK(MCSteamDeck::IsDeckName("Jupiter"));
    CHECK(MCSteamDeck::IsDeckName("Galileo\n"));
    CHECK(!MCSteamDeck::IsDeckName("82WK"));
    CHECK(!MCSteamDeck::IsDeckName(""));
    CHECK(!MCSteamDeck::IsDeckName("Jupiter 2"));
    const MCVariable deck("SteamDeck", "1");
    CHECK(MCSteamDeck::IsDeck());
}

TEST_CASE("Steam Deck: Steam's name for a game's layout is its own in small letters, without a file name's signs")
{
    CHECK_EQ(MCSteamDeck::ChosenKey(MCSteamDeck::GameName), std::string(Key));
    CHECK_EQ(MCSteamDeck::ChosenKey("MechCommander-Redux-HD.AppImage"), std::string("mechcommander-redux-hdappimage"));
    CHECK_EQ(MCSteamDeck::ChosenKey("A: \"B\"?"), std::string("a b"));
}

TEST_CASE("Steam Deck: the layout goes in beside the other games', and comes out leaving them as they were")
{
    const auto in = MCSteamDeck::WithLayout(Two, Key);
    REQUIRE(in.has_value());
    CHECK(in->Entry == MCEntry::Done);
    CHECK_EQ(in->Text, std::string(Two.substr(0, Two.size() - 2)) + std::string(Ours) + "}\n");

    // Again: nothing changes. Out: the file as it was, to the byte.
    CHECK_EQ(MCSteamDeck::WithLayout(in->Text, Key)->Text, in->Text);
    const auto out = MCSteamDeck::WithoutLayout(in->Text, Key);
    REQUIRE(out.has_value());
    CHECK_EQ(out->Text, std::string(Two));

    // With no file yet, one is made that reads back.
    const auto made = MCSteamDeck::WithLayout("", Key);
    REQUIRE(made.has_value());
    CHECK_EQ(made->Text, "\"controller_config\"\n{\n" + std::string(Ours) + "}\n");
    CHECK_EQ(MCSteamDeck::WithLayout(made->Text, Key)->Text, made->Text);

    // One line, its closing brace after the last game's.
    const auto line = MCSteamDeck::WithLayout("\"controller_config\" { \"a\" { \"template\" \"b.vdf\" } }", Key);
    REQUIRE(line.has_value());
    CHECK_EQ(MCSteamDeck::WithLayout(line->Text, Key)->Text, line->Text);
    CHECK(line->Text.starts_with("\"controller_config\" { \"a\" { \"template\" \"b.vdf\" } \n"));
}

TEST_CASE("Steam Deck: Steam's own layout gives way to the game's, one the player chose doesn't")
{
    for (const std::string_view steams : {"\"template\"\t\t\"controller_neptune_wasd.vdf\"", ""})
    {
        const auto in = MCSteamDeck::WithLayout(One(steams), Key);
        REQUIRE(in.has_value());
        CHECK(in->Entry == MCEntry::Done);
        CHECK_EQ(in->Text, "\"controller_config\"\n{\n" + std::string(Ours) + "}\n");
    }

    for (const std::string_view chosen :
         {"\"template\"\t\t\"controller_neptune_mouse.vdf\"", "\"autosave\"\t\t\"1\"", "\"workshop\"\t\t\"2872348763\"",
          "\"template\"\t\t\"controller_neptune_wasd.vdf\"\n\t\t\"autosave\"\t\t\"1\"", "\"new\"\n\t\t{\n\t\t}"})
    {
        MCTest::Scope scope(chosen);
        const std::string before = One(chosen);
        const auto in = MCSteamDeck::WithLayout(before, Key);
        REQUIRE(in.has_value());
        CHECK(in->Entry == MCEntry::PlayersOwn);
        CHECK_EQ(in->Text, before);
        CHECK_EQ(MCSteamDeck::WithoutLayout(before, Key)->Text, before);
    }

    // Its name in capitals is the same game's; a longer one isn't.
    CHECK(MCSteamDeck::WithLayout("\"controller_config\"\n{\n\t\"MechCommander Redux HD\"\n\t{\n\t\t\"autosave\"\t\t"
                                  "\"1\"\n\t}\n}\n",
                                  Key)
              ->Entry == MCEntry::PlayersOwn);
    CHECK(MCSteamDeck::WithLayout("\"controller_config\"\n{\n\t\"mechcommander redux hd 2\"\n\t{\n\t\t\"autosave\"\t\t"
                                  "\"1\"\n\t}\n}\n",
                                  Key)
              ->Entry == MCEntry::Done);
}

TEST_CASE("Steam Deck: a list of layouts in no form known is left alone")
{
    for (const std::string_view text :
         {"\"controller_config\"\n{\n", "\"controller_config\"", "\"other\"\n{\n}\n", "{\n}\n", "\"controller_config",
          "\"controller_config\"\n{\n\t\"a\"\n}\n", "\"controller_config\"\n{\n}\n}\n",
          "\"controller_config\"\n{\n\t{\n\t}\n}\n", "\"controller_config\"\n{\n}\n\"more\"\n{\n}\n",
          "\"controller_config\"\n{\n\t\"a\\c\"\n\t{\n\t}\n}\n",
          "\"controller_config\"\n{\n\t\"a\"\n\t{\n\t}\n\t[$DECK]\n}\n",
          "\"controller_config\"\n{\n\t\"a\"\n\t{\n\t\t\"template\"\t\t\"b\" [$DECK] \"c\"\n\t}\n}\n",
          "\"controller_config\"\n{\n\t\"a\"\n\t{\n\t\t\"template\"\n\t}\n}\n"})
    {
        MCTest::Scope scope(text);
        CHECK(!MCSteamDeck::WithLayout(text, Key).has_value());
        CHECK(!MCSteamDeck::WithoutLayout(text, Key).has_value());
    }

    // The game twice: neither is changed.
    CHECK(!MCSteamDeck::WithLayout("\"controller_config\"\n{\n\t\"MechCommander Redux HD\"\n\t{\n\t}\n\t"
                                   "\"mechcommander redux hd\"\n\t{\n\t}\n}\n",
                                   Key)
               .has_value());

    // Blocks in blocks past any Steam writes end the reading, not the game.
    std::string deep = "\"controller_config\"\n{\n\"a\" {";

    for (int depth = 0; depth < 10000; depth++)
    {
        deep += "\"b\" {";
    }

    CHECK(!MCSteamDeck::WithLayout(deep, Key).has_value());
}

TEST_CASE("Steam Deck: the games added to Steam by hand are read, and a file cut short isn't")
{
    const std::string bytes = Shortcuts({{"Another", "\"/usr/bin/another\" --run", "run"},
                                         {"MechCommander", "\"/home/deck/Redux HD.AppImage\"", "%command%"},
                                         {"Plain", "/opt/plain", ""}});
    const auto games = MCSteamDeck::ReadShortcuts(bytes);
    REQUIRE(games.has_value());
    REQUIRE_EQ(games->size(), size_t{3});
    CHECK_EQ((*games)[0].Program, std::string("/usr/bin/another"));
    CHECK_EQ((*games)[1].Name, std::string("MechCommander"));
    CHECK_EQ((*games)[1].Program, std::string("/home/deck/Redux HD.AppImage"));
    CHECK_EQ((*games)[1].Options, std::string("%command%"));
    CHECK_EQ((*games)[2].Program, std::string("/opt/plain"));
    CHECK(MCSteamDeck::ReadShortcuts("").value().empty());

    // The last byte closes the file itself, which not every program that writes one adds.
    for (size_t length = 1; length + 1 < bytes.size(); length++)
    {
        CHECK(!MCSteamDeck::ReadShortcuts(std::string_view(bytes).substr(0, length)).has_value());
    }

    CHECK(MCSteamDeck::ReadShortcuts(std::string_view(bytes).substr(0, bytes.size() - 1)).has_value());
}

TEST_CASE("Steam Deck: what Steam starts the game by keeps any path whole")
{
    CHECK_EQ(MCSteamDeck::DesktopEntry("/home/deck/My Games/Redux HD.AppImage", "/home/deck/p.png"),
             std::string("[Desktop Entry]\nType=Application\nName=MechCommander Redux HD\n"
                         "Exec=\"/home/deck/My Games/Redux HD.AppImage\" --appimage-extract-and-run\n"
                         "Path=/home/deck/My Games\nIcon=/home/deck/p.png\nTerminal=false\nNoDisplay=true\n"));
    CHECK(!MCSteamDeck::DesktopEntry("/a/b.AppImage", {}).contains("Icon="));
    CHECK(MCSteamDeck::DesktopEntry("/a/$5 100%.AppImage", {}).contains("Exec=\"/a/\\\\$5 100%%.AppImage\" "));
    CHECK(MCSteamDeck::DesktopEntry("/a/b\nExec=c.AppImage", {}).empty());
    CHECK_EQ(MCSteamDeck::AddAddress("/home/deck/a b.desktop"),
             std::string("steam://addnonsteamgame/%2Fhome%2Fdeck%2Fa%20b.desktop"));
}

TEST_CASE("Steam Deck: set up once, the game is in Steam with its layout; again, nothing is written")
{
    MCDeck deck("once");
    MCDeck::Write(deck.Chosen(), Two);
    CHECK(MCSteamDeck::InSteam(*deck.Disk, deck.Places) == false);
    const auto set = deck.SetUp();
    REQUIRE(set.has_value());
    CHECK(set->Added);
    CHECK(!set->PlayersOwn);
    CHECK_EQ(Read(deck.Templates() / LayoutFile), std::string("the layout"));
    CHECK_EQ(Read(deck.Templates() / "controller_neptune_wasd.vdf"), std::string("Steam's"));
    CHECK_EQ(Read(deck.Chosen()), MCSteamDeck::WithLayout(Two, Key)->Text);
    CHECK_EQ(Read(deck.Chosen().string() + std::string(MCSteamDeck::KeptEnd)), std::string(Two));
    const std::filesystem::path entry = deck.Places.Data / "applications" / MCSteamDeck::EntryName;
    const std::filesystem::path picture = deck.Places.Data / "icons/hicolor/256x256/apps" / MCSteamDeck::PictureName;
    CHECK_EQ(Read(entry), MCSteamDeck::DesktopEntry(deck.Places.AppImage, picture));
    CHECK_EQ(Read(picture), std::string("the picture"));
    REQUIRE_EQ(deck.Asked.size(), size_t{1});
    CHECK_EQ(deck.Asked[0], MCSteamDeck::AddAddress(entry));

    // Steam has it now: a new version's layout goes in, and nothing else is written or asked.
    MCDeck::Write(deck.ShortcutsFile(),
                  Shortcuts({{MCSteamDeck::GameName, std::format("\"{}\"", deck.Places.AppImage.string()), ""}}));
    CHECK(MCSteamDeck::InSteam(*deck.Disk, deck.Places) == true);
    deck.Age();
    const auto before = deck.Files();
    REQUIRE(deck.SetUp().has_value());
    CHECK(deck.Files() == before);
    CHECK_EQ(deck.Asked.size(), size_t{1});
    MCDeck::Write(deck.Places.Layout, "a newer layout");
    REQUIRE(MCSteamDeck::SetUp(*deck.Disk, deck.Places, false, nullptr).has_value());
    CHECK_EQ(Read(deck.Templates() / LayoutFile), std::string("a newer layout"));

    // Out: every list as it was, the player's first copy still there, the layout still one to choose and the game still
    // Steam's to remove.
    REQUIRE(MCSteamDeck::TakeOut(*deck.Disk, deck.Places).has_value());
    CHECK_EQ(Read(deck.Chosen()), std::string(Two));
    CHECK(std::filesystem::exists(deck.Templates() / LayoutFile));
    CHECK(std::filesystem::exists(entry));
    REQUIRE(MCSteamDeck::TakeOut(*deck.Disk, deck.Places).has_value());
}

TEST_CASE("Steam Deck: a game added by hand gets the layout under the name Steam has it by, and isn't added twice")
{
    MCDeck deck("by-hand");
    MCDeck::Write(
        deck.ShortcutsFile(),
        Shortcuts({{"Not it", "\"/usr/bin/other\"", ""},
                   {"Redux HD.AppImage", std::format("\"{}\"", deck.Places.AppImage.string()), ""},
                   {"Wrapped", "\"/usr/bin/env\"", std::format("A=/b/c \"{}\" --run", deck.Places.AppImage.string())},
                   {"Backup", "\"/usr/bin/cp\"", std::format("\"{}\"", deck.Places.AppImage.string())},
                   {"Older", "\"/usr/bin/env\"", std::format("\"{}.old\"", deck.Places.AppImage.string())},
                   {"Told of it", "\"/usr/bin/env\"",
                    std::format("A=1 /usr/bin/other \"{}\"", deck.Places.AppImage.string())}}));
    const auto set = deck.SetUp();
    REQUIRE(set.has_value());
    CHECK(!set->Added);
    CHECK(deck.Asked.empty());
    const std::string chosen = Read(deck.Chosen());
    CHECK(chosen.contains("\"redux hdappimage\""));
    CHECK(chosen.contains("\"wrapped\""));
    // The name it's added under isn't its own here: a game that has it keeps what it has.
    CHECK(!chosen.contains(std::format("\"{}\"", Key)));
    CHECK(!chosen.contains("\"not it\""));
    CHECK(!chosen.contains("\"backup\""));
    CHECK(!chosen.contains("\"older\""));
    CHECK(!chosen.contains("\"told of it\""));

    // Started by Steam under a shortcut this can't tell, it's there already.
    MCDeck other("by-steam");
    other.Places.StartedBySteam = true;
    REQUIRE(other.SetUp().has_value());
    CHECK(other.Asked.empty());
}

TEST_CASE("Steam Deck: the player's own layout stays, and is told of")
{
    MCDeck deck("own");
    const std::string theirs = "\"controller_config\"\n{\n\t\"mine\"\n\t{\n\t\t\"autosave\"\t\t\"1\"\n\t}\n}\n";
    MCDeck::Write(deck.Chosen(), theirs);
    MCDeck::Write(deck.ShortcutsFile(), Shortcuts({{"Mine", deck.Places.AppImage.string(), ""}}));
    const auto set = deck.SetUp();
    REQUIRE(set.has_value());
    CHECK(set->PlayersOwn);
    CHECK(Read(deck.Chosen()).contains("\t\"mine\"\n\t{\n\t\t\"autosave\"\t\t\"1\"\n\t}\n"));
    // It's in Steam's templates for them all the same.
    CHECK(std::filesystem::exists(deck.Templates() / LayoutFile));

    // Another account on the Deck without one gets the game's.
    MCDeck two("own-and-not", {"1", "2"});
    MCDeck::Write(two.Chosen("1"), One("\"autosave\"\t\t\"1\""));
    const auto both = two.SetUp();
    REQUIRE(both.has_value());
    CHECK(!both->PlayersOwn);
    CHECK_EQ(Read(two.Chosen("1")), One("\"autosave\"\t\t\"1\""));
    CHECK_EQ(Read(two.Chosen("2")), MCSteamDeck::WithLayout("", Key)->Text);
}

TEST_CASE("Steam Deck: what can't be set up says why, and leaves Steam's lists as they were")
{
    MCDeck unknown("unknown");
    MCDeck::Write(unknown.Chosen(), "\"controller_config\"\n{\n");
    CHECK(!unknown.SetUp().has_value());
    CHECK_EQ(Read(unknown.Chosen()), std::string("\"controller_config\"\n{\n"));
    CHECK(unknown.Asked.empty());

    MCDeck none("no-accounts", {});
    CHECK(!none.SetUp().has_value());
    CHECK(!std::filesystem::exists(none.Templates() / LayoutFile));

    MCDeck unpacked("no-layout");
    std::filesystem::remove(unpacked.Places.Layout);
    CHECK(!unpacked.SetUp().has_value());

    // Steam not answering is told of, the layout in all the same for a player who adds the game by hand.
    MCDeck silent("silent");
    const auto set =
        MCSteamDeck::SetUp(*silent.Disk, silent.Places, true, [](const std::string&) -> std::expected<void, std::string>
                           { return std::unexpected("no answer"); });
    REQUIRE(set.has_value());
    CHECK(set->NotAdded);
    CHECK(!set->Added);
    CHECK(std::filesystem::exists(silent.Chosen()));
}

TEST_CASE("Steam Deck: Steam's own layout, chosen once ours has been used, stays at every start after")
{
    MCDeck deck("chosen-later");
    REQUIRE(deck.SetUp().has_value());
    const std::string steams = One("\"template\"\t\t\"controller_neptune_wasd.vdf\"");
    MCDeck::Write(deck.Chosen(), steams);
    const auto later = deck.SetUp(false);
    REQUIRE(later.has_value());
    CHECK(later->PlayersOwn);
    CHECK_EQ(Read(deck.Chosen()), steams);

    // Just set up, it's what Steam put there as it added the game: ours goes in.
    REQUIRE(deck.SetUp(true).has_value());
    CHECK_EQ(Read(deck.Chosen()), MCSteamDeck::WithLayout(steams, Key)->Text);

    // An entry that's gone is put back either way.
    MCDeck::Write(deck.Chosen(), Two);
    REQUIRE(deck.SetUp(false).has_value());
    CHECK_EQ(Read(deck.Chosen()), MCSteamDeck::WithLayout(Two, Key)->Text);
}

TEST_CASE("Steam Deck: the menus' side sets up, renews and takes out, and asks Steam once a run")
{
    MCDeck deck("system");
    int asked = 0;
    MCSteamDeckSetup::MCSystem system =
        MCSteamDeck::MakeSystem(deck.Places,
                                [&asked](const std::string&) -> std::expected<void, std::string>
                                {
                                    asked++;
                                    return {};
                                });
    CHECK(!system.InSteam);
    CHECK(system.Turn(true).value() == MCSteamDeckSetup::MCDone::Set);
    CHECK_EQ(asked, 1);
    CHECK(system.Turn(false).has_value());
    CHECK(!Read(deck.Chosen()).contains(LayoutFile));
    CHECK(system.Turn(true).value() == MCSteamDeckSetup::MCDone::Set);
    CHECK_EQ(asked, 1);

    // Renewed: Steam's own gives way only while they're just on, and only Steam's start of the game ends that.
    const std::string steams = One("\"template\"\t\t\"controller_neptune_wasd.vdf\"");
    MCDeck::Write(deck.Chosen(), steams);
    CHECK(!system.Renew(false));
    CHECK_EQ(Read(deck.Chosen()), steams);
    CHECK(!system.Renew(true));
    CHECK(Read(deck.Chosen()).contains(LayoutFile));
    CHECK_EQ(asked, 1);
    deck.Places.StartedBySteam = true;
    CHECK(MCSteamDeck::MakeSystem(deck.Places, nullptr).Renew(true));

    // What failed is for the next start: they're still just on.
    MCDeck::Write(deck.Chosen(), "\"controller_config\"\n{\n");
    CHECK(!MCSteamDeck::MakeSystem(deck.Places, nullptr).Renew(true));

    MCDeck silent("system-silent");
    const auto refused = [](const std::string&) -> std::expected<void, std::string>
    { return std::unexpected("no answer"); };
    CHECK(MCSteamDeck::MakeSystem(silent.Places, refused).Turn(true).value() == MCSteamDeckSetup::MCDone::NotAdded);
}

TEST_CASE("Steam Deck: taken out, what can't be changed is told of and the rest is as it was")
{
    // One account's list can't be read: the other's is as it was, and the layout is there for the one that may name it.
    MCDeck two("one-unreadable", {"1", "2"});
    MCDeck::Write(two.Chosen("2"), Two);
    REQUIRE(two.SetUp().has_value());
    MCDeck::Write(two.Chosen("1"), "\"controller_config\"\n{\n");
    CHECK(!MCSteamDeck::TakeOut(*two.Disk, two.Places).has_value());
    CHECK_EQ(Read(two.Chosen("2")), std::string(Two));
    CHECK_EQ(Read(two.Chosen("1")), std::string("\"controller_config\"\n{\n"));
    CHECK(std::filesystem::exists(two.Templates() / LayoutFile));

    // The names it has in Steam can't be read, so one may still have it: none is taken out, as the switch stays on.
    MCDeck unread("shortcuts-unread");
    REQUIRE(unread.SetUp().has_value());
    MCDeck::Write(unread.ShortcutsFile(), "not Steam's");
    const std::string set = Read(unread.Chosen());
    CHECK(!MCSteamDeck::TakeOut(*unread.Disk, unread.Places).has_value());
    CHECK_EQ(Read(unread.Chosen()), set);
    CHECK(set.contains(LayoutFile));
}

TEST_CASE("Steam Deck: what Steam writes in its list while the game writes its own stays")
{
    for (const bool there : {true, false})
    {
        MCTest::Scope scope(there ? "changed" : "made");
        MCDeck deck("meanwhile");
        const std::filesystem::path chosen = deck.Chosen();
        const std::string steams = One("\"autosave\"\t\t\"1\"");

        if (there)
        {
            MCDeck::Write(chosen, Two);
        }

        // Steam's comes once the game's new list is written beside it, the last moment there is.
        MCContentFixture::MCTestDisk disk;
        disk.OnWritten = [&chosen, &steams](const std::filesystem::path& path)
        {
            const std::string name = path.filename().string();

            if (name.starts_with(MCSteamDeck::ChosenName) && !name.contains(MCSteamDeck::KeptEnd))
            {
                MCDeck::Write(chosen, steams);
            }
        };

        CHECK(!MCSteamDeck::SetUp(disk, deck.Places, true, nullptr).has_value());
        CHECK_EQ(Read(chosen), steams);
        int files = 0;

        for (const auto& entry : std::filesystem::directory_iterator(chosen.parent_path()))
        {
            files += entry.is_regular_file() ? 1 : 0;
        }

        // Steam's, and the first copy where there was one: nothing half written.
        CHECK_EQ(files, there ? 2 : 1);
    }
}

TEST_CASE("Steam Deck: with shortcuts that can't be read, Steam isn't asked to add the game again")
{
    MCDeck deck("shortcuts-cut");
    const std::string bytes = Shortcuts({{"Mine", deck.Places.AppImage.string(), ""}});
    MCDeck::Write(deck.ShortcutsFile(), std::string_view(bytes).substr(0, bytes.size() / 2));
    CHECK(!MCSteamDeck::InSteam(*deck.Disk, deck.Places).has_value());
    const auto set = deck.SetUp();
    REQUIRE(set.has_value());
    CHECK(set->NotAdded);
    CHECK(deck.Asked.empty());

    // Another file of the same form isn't Steam's list, nor is one with more after its end.
    std::string other = bytes;
    other.replace(1, std::string_view("shortcuts").size(), "otherwise");
    CHECK(!MCSteamDeck::ReadShortcuts(other).has_value());
    CHECK(!MCSteamDeck::ReadShortcuts(bytes + "more").has_value());
}

TEST_CASE("Steam Deck: with two accounts, the one signed in is added to and told of")
{
    // 76561197960265728 and the account's number are its Steam number.
    MCDeck deck("two-accounts", {"1", "2"});
    deck.SignedIn({{"76561197960265729", "\"MostRecent\"\t\t\"0\""}, {"76561197960265730", "\"MostRecent\"\t\t\"1\""}});
    MCDeck::Write(deck.ShortcutsFile("1"), Shortcuts({{"Mine", deck.Places.AppImage.string(), ""}}));
    CHECK(MCSteamDeck::InSteam(*deck.Disk, deck.Places) == false);
    const auto set = deck.SetUp();
    REQUIRE(set.has_value());
    CHECK(set->Added);
    CHECK_EQ(deck.Asked.size(), size_t{1});
    CHECK(Read(deck.Chosen("1")).contains("\"mine\""));
    CHECK(Read(deck.Chosen("2")).contains(std::format("\"{}\"", Key)));

    // The first's layout can't stand for the second's own, nor for a list of the second's that can't be read.
    MCDeck::Write(deck.Chosen("2"), One("\"autosave\"\t\t\"1\""));
    CHECK(deck.SetUp().value().PlayersOwn);
    MCDeck::Write(deck.Chosen("2"), "\"controller_config\"\n{\n");
    CHECK(!deck.SetUp().has_value());

    // Steam's file not saying who, or saying it of both, any account's shortcut is the game's.
    deck.SignedIn({});
    CHECK(MCSteamDeck::InSteam(*deck.Disk, deck.Places) == true);
    deck.SignedIn({{"76561197960265729", "\"AutoLogin\"\t\t\"1\""}, {"76561197960265730", "\"AutoLogin\"\t\t\"1\""}});
    CHECK(MCSteamDeck::InSteam(*deck.Disk, deck.Places) == true);

    // A newer Steam's word for it, which isn't the one that every account it remembers has.
    deck.SignedIn({{"76561197960265729", "\"AllowAutoLogin\"\t\t\"1\""},
                   {"76561197960265730", "\"AllowAutoLogin\"\t\t\"1\"\n\t\t\"AutoLogin\"\t\t\"1\""}});
    CHECK(MCSteamDeck::InSteam(*deck.Disk, deck.Places) == false);
}

TEST_CASE("Steam Deck: an account signed in that never had a layout is given the game's")
{
    // Another account's folder is there, whose own layout says nothing of this one.
    MCDeck deck("new-account", {"1"});
    MCDeck::Write(deck.Chosen("1"), One("\"autosave\"\t\t\"1\""));
    deck.SignedIn({{"76561197960265729", "\"MostRecent\"\t\t\"0\""}, {"76561197960265730", "\"MostRecent\"\t\t\"1\""}});
    const auto set = deck.SetUp();
    REQUIRE(set.has_value());
    CHECK(!set->PlayersOwn);
    CHECK(set->Added);
    CHECK_EQ(Read(deck.Chosen("2")), MCSteamDeck::WithLayout("", Key)->Text);
    CHECK_EQ(Read(deck.Chosen("1")), One("\"autosave\"\t\t\"1\""));
}

TEST_CASE("Steam Deck: a list that's a link stays one, keeps its mode, and is left alone when it's read-only")
{
    MCDeck deck("linked");
    const std::filesystem::path real = deck.Places.Steam / "synced.vdf";
    MCDeck::Write(real, Two);
    std::filesystem::permissions(real, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
    std::filesystem::create_symlink(real, deck.Chosen());
    REQUIRE(deck.SetUp().has_value());
    CHECK(std::filesystem::is_symlink(deck.Chosen()));
    CHECK_EQ(Read(real), MCSteamDeck::WithLayout(Two, Key)->Text);
    CHECK(std::filesystem::status(real).permissions() ==
          (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));

    // Root may write it all the same.
    if (geteuid() == 0)
    {
        return;
    }

    MCDeck locked("read-only");
    MCDeck::Write(locked.Chosen(), Two);
    std::filesystem::permissions(locked.Chosen(), std::filesystem::perms::owner_read);
    CHECK(!locked.SetUp().has_value());
    CHECK_EQ(Read(locked.Chosen()), std::string(Two));
}

TEST_CASE("Steam Deck: Steam is found in the player's data folder or by its own link, and nowhere else")
{
    const MCScratchFolder home(Group, "places");
    const MCVariable homeSet("HOME", home.Path().string());
    const MCVariable dataSet("XDG_DATA_HOME", std::nullopt);
    const MCVariable game("SteamGameId", "13835058055282163712");
    const std::filesystem::path program = home.Path() / "mount/usr/bin/MCRedux";
    const std::filesystem::path layout = home.Path() / "mount/usr/share/MCRedux" / LayoutFile;
    const std::filesystem::path appImage = home.Path() / "a.AppImage";
    CHECK(!MCSteamDeck::Places(appImage, program).has_value());

    std::filesystem::create_directories(home.Path() / "real/controller_base/templates");
    std::filesystem::create_directories(home.Path() / "real/userdata");
    std::filesystem::create_directories(home.Path() / ".steam");
    std::filesystem::create_directory_symlink(home.Path() / "real", home.Path() / ".steam/steam");
    // This copy has no layout: nothing to set up.
    CHECK(!MCSteamDeck::Places(appImage, program).has_value());
    MCDeck::Write(layout, "the layout");
    const auto places = MCSteamDeck::Places(appImage, program);
    REQUIRE(places.has_value());
    CHECK_EQ(places->Steam, home.Path() / ".steam/steam");
    CHECK_EQ(places->Data, home.Path() / ".local/share");
    CHECK_EQ(places->Layout, layout);
    CHECK(places->StartedBySteam);
}
#endif

namespace
{
    using MCSteamDeckSetup::MCDone;

    constexpr float FrameSeconds = 1.0f / 15.0f;
    /// <summary>Frames a notice takes to show, and to be laid out.</summary>
    constexpr int32_t SettleFrames = 5;
    /// <summary>The switch in Preferences, and its choices.</summary>
    constexpr const char* RowId = "steam-deck";
    constexpr int OffChoice = 0;
    constexpr int OnChoice = 1;

    /// <summary>Steam on a Deck, answered by the test: what it's told is kept. Let go of with it.</summary>
    class MCFakeSteam
    {
    public:
        explicit MCFakeSteam(bool inSteam = false) : _InSteam(inSteam) { NextRun(); }
        ~MCFakeSteam() { MCSteamDeckSetup::SetSystem(std::nullopt); }

        MCFakeSteam(const MCFakeSteam&) = delete;
        MCFakeSteam& operator=(const MCFakeSteam&) = delete;

        /// <summary>The program's side given to the menus again, as the next run of the game does.</summary>
        void NextRun()
        {
            MCSteamDeckSetup::SetSystem(MCSteamDeckSetup::MCSystem{.InSteam = _InSteam,
                                                                   .Turn =
                                                                       [this](bool on)
                                                                   {
                                                                       Turned.push_back(on);
                                                                       return Answers;
                                                                   },
                                                                   .Renew =
                                                                       [this](bool justOn)
                                                                   {
                                                                       Renewed.push_back(justOn);
                                                                       return BySteam;
                                                                   }});
        }

        std::vector<bool> Turned;
        /// <summary>Each renewal, and whether they were just on.</summary>
        std::vector<bool> Renewed;
        /// <summary>Whether Steam starts the game.</summary>
        bool BySteam = false;
        std::expected<MCDone, std::string> Answers = MCDone::Set;

    private:
        bool _InSteam;
    };

    void RunFrames(int32_t frames = SettleFrames)
    {
        for (int32_t frame = 0; frame < frames; frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }
    }

    /// <summary>The main menu up, in software, with no answer given yet.</summary>
    void OnTheMainMenu()
    {
        GRenderer = static_cast<int>(MCRendererKind::Software);
        REQUIRE(MCTestGame::StartLogistics());
        GSteamDeckControls = MCSteamDeckControls::NotAsked;
        MCTestGame::RunWhileChanging(FrameSeconds);
    }

    /// <summary>The answer as the next run reads it from PREFS.</summary>
    int32_t KeptAnswer()
    {
        FinishPrefsWrites();
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Open(MCFileSystem::SettingsToWrite("prefs.cfg")), 0);
        REQUIRE_EQ(prefs.SeekBlock("MechCommander"), 0);
        return prefs.Read<int32_t>("SteamDeckControls").value_or(-1);
    }

    /// <summary>What's wrong with the menus shown, at each of the frames' windows, saved by --shots.</summary>
    void CheckShown(std::string_view name)
    {
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        REQUIRE(display != nullptr);

        for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::FrameWindows)
        {
            REQUIRE(MCMenusPictures::SetWindowPixels(*display, window.Width, window.Height));
            RunFrames();
            CHECK_EQ(MCMenusPictures::MenusProblems(), std::string());
            MCScreenInput::SaveWindowShot(std::format("{}_{}x{}", name, window.Width, window.Height));
        }
    }

    /// <summary>Preferences opened on CONTROLS, as the main menu opens it.</summary>
    std::shared_ptr<MCPrefsScreen> OpenControls()
    {
        MCScreenFlow::Open(MCMenuScreens::Preferences());
        MCTestGame::RunWhileChanging(FrameSeconds);
        std::shared_ptr<MCPrefsScreen> prefs = MCRemadeTest::OnTop<MCPrefsScreen>();
        REQUIRE(prefs != nullptr);
        prefs->ShowSection(MCSettingsModel::MCSection::Controls);
        RunFrames();
        return prefs;
    }
}

TEST_CASE_ISOLATED("main menu: on a Steam Deck the controls are asked about once, and set up")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    OnTheMainMenu();
    MCFakeSteam steam;
    RunFrames();
    REQUIRE_EQ(MCTestGuest::DialogText(), std::string(MCSteamDeckSetup::AddText));
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Heading, std::string(MCSteamDeckSetup::Heading));
    CHECK(steam.Turned.empty());
    CheckShown("steam_deck_question");

    MCRmlDialogs::Dialog()->PressMain();
    RunFrames();
    CHECK(steam.Turned == std::vector{true});
    REQUIRE_EQ(MCTestGuest::DialogText(), std::string(MCSteamDeckSetup::OnText));
    CheckShown("steam_deck_set");
    MCTestGuest::PressDialogOk();
    RunFrames();
    CHECK(!MCRmlDialogs::Shown());
    CHECK_EQ(KeptAnswer(), 2);
    CHECK(steam.Renewed.empty());

    // The next runs ask nothing: each puts back what an update changed, once. They're just on until Steam starts it.
    steam.NextRun();
    RunFrames();
    CHECK_EQ(KeptAnswer(), 2);
    steam.BySteam = true;
    steam.NextRun();
    RunFrames();
    CHECK_EQ(KeptAnswer(), 1);
    steam.NextRun();
    RunFrames();
    CHECK(!MCRmlDialogs::Shown());
    CHECK((steam.Renewed == std::vector{true, true, false}));
    CHECK_EQ(steam.Turned.size(), size_t{1});
}

TEST_CASE_ISOLATED("main menu: NOT NOW leaves Steam as it is, and isn't asked again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    OnTheMainMenu();
    MCFakeSteam steam(true);
    RunFrames();
    // Steam has the game: nothing is added.
    REQUIRE_EQ(MCTestGuest::DialogText(), std::string(MCSteamDeckSetup::ControlsText));
    MCRmlDialogs::Dialog()->PressOther();
    RunFrames();
    CHECK(!MCRmlDialogs::Shown());
    CHECK_EQ(KeptAnswer(), 0);
    steam.NextRun();
    RunFrames();
    CHECK(!MCRmlDialogs::Shown());
    CHECK(steam.Turned.empty());
    CHECK(steam.Renewed.empty());
}

TEST_CASE_ISOLATED("main menu: a Steam Deck's controls that couldn't be set up, or gave way to the player's, say so")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    OnTheMainMenu();
    MCFakeSteam steam;
    steam.Answers = std::unexpected("Steam's folder can't be written to");
    RunFrames();
    MCRmlDialogs::Dialog()->PressMain();
    RunFrames();
    CHECK_EQ(MCTestGuest::DialogText(),
             std::string("The controls couldn't be changed: Steam's folder can't be written to."));
    CheckShown("steam_deck_failed");
    MCTestGuest::PressDialogOk();
    CHECK_EQ(KeptAnswer(), 0);

    GSteamDeckControls = MCSteamDeckControls::NotAsked;
    steam.Answers = MCDone::PlayersOwn;
    steam.NextRun();
    RunFrames();
    MCRmlDialogs::Dialog()->PressMain();
    RunFrames();
    CHECK_EQ(MCTestGuest::DialogText(), std::string(MCSteamDeckSetup::PlayersOwnText));
    CheckShown("steam_deck_own");
    MCTestGuest::PressDialogOk();
    CHECK_EQ(KeptAnswer(), 2);

    GSteamDeckControls = MCSteamDeckControls::NotAsked;
    steam.Answers = MCDone::NotAdded;
    steam.NextRun();
    RunFrames();
    MCRmlDialogs::Dialog()->PressMain();
    RunFrames();
    CHECK_EQ(MCTestGuest::DialogText(), std::string(MCSteamDeckSetup::NotAddedText));
    CheckShown("steam_deck_not_added");
    MCTestGuest::PressDialogOk();
    CHECK_EQ(KeptAnswer(), 2);
}

TEST_CASE_ISOLATED("game: CONTROLS has a Steam Deck's switch there alone, done by ACCEPT and not by CANCEL")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    OnTheMainMenu();
    RunFrames();
    CHECK(!MCRmlDialogs::Shown());
    CHECK(MCRemadeTest::Find(*OpenControls(), RowId) == nullptr);
    REQUIRE(MCRemadeTest::Press(*MCRemadeTest::OnTop<MCPrefsScreen>(), "cancel"));
    MCTestGame::RunWhileChanging(FrameSeconds);

    MCFakeSteam steam;
    GSteamDeckControls = MCSteamDeckControls::Off;
    std::shared_ptr<MCPrefsScreen> prefs = OpenControls();
    CHECK_EQ(MCRemadeTest::ChosenWords(*prefs, RowId), std::string("Off"));
    CheckShown("steam_deck_prefs");
    REQUIRE(MCRemadeTest::ClickChoice(*prefs, RowId, OnChoice));
    REQUIRE(MCRemadeTest::Press(*prefs, "cancel"));
    MCTestGame::RunWhileChanging(FrameSeconds);
    RunFrames();
    CHECK(steam.Turned.empty());
    CHECK(GSteamDeckControls == MCSteamDeckControls::Off);

    prefs = OpenControls();
    REQUIRE(MCRemadeTest::ClickChoice(*prefs, RowId, OnChoice));
    CHECK(steam.Turned.empty());
    REQUIRE(MCRemadeTest::Press(*prefs, "accept"));
    MCTestGame::RunWhileChanging(FrameSeconds);
    RunFrames();
    CHECK(steam.Turned == std::vector{true});
    CHECK_EQ(MCTestGuest::DialogText(), std::string(MCSteamDeckSetup::OnText));
    MCTestGuest::PressDialogOk();
    CHECK_EQ(KeptAnswer(), 2);

    // Kept with it as it was, nothing is done again; off, Steam's own are back.
    prefs = OpenControls();
    REQUIRE(MCRemadeTest::ClickChoice(*prefs, RowId, OffChoice));
    REQUIRE(MCRemadeTest::ClickChoice(*prefs, RowId, OnChoice));
    REQUIRE(MCRemadeTest::Press(*prefs, "accept"));
    MCTestGame::RunWhileChanging(FrameSeconds);
    RunFrames();
    CHECK_EQ(steam.Turned.size(), size_t{1});
    CHECK(!MCRmlDialogs::Shown());
    CHECK_EQ(KeptAnswer(), 2);

    // Off, and Steam's files can't be changed: they're as they were.
    steam.Answers = std::unexpected("Steam's folder can't be written to");
    prefs = OpenControls();
    REQUIRE(MCRemadeTest::ClickChoice(*prefs, RowId, OffChoice));
    REQUIRE(MCRemadeTest::Press(*prefs, "accept"));
    MCTestGame::RunWhileChanging(FrameSeconds);
    RunFrames();
    CHECK(MCRmlDialogs::Shown());
    MCTestGuest::PressDialogOk();
    CHECK_EQ(KeptAnswer(), 2);
    steam.Turned.pop_back();
    steam.Answers = MCDone::Set;
    prefs = OpenControls();
    REQUIRE(MCRemadeTest::ClickChoice(*prefs, RowId, OffChoice));
    REQUIRE(MCRemadeTest::Press(*prefs, "accept"));
    MCTestGame::RunWhileChanging(FrameSeconds);
    RunFrames();
    CHECK((steam.Turned == std::vector{true, false}));
    CHECK_EQ(MCTestGuest::DialogText(), std::string(MCSteamDeckSetup::OffText));
    CHECK_EQ(KeptAnswer(), 0);
}
