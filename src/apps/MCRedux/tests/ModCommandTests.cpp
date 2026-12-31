// Port-only (Redux HD; the workspace's SPEC-mods.md, "For authors"): the mod command (MCEditor/MapCommand.h's
// MOD_COMMAND_OPTION), run as the game's --mod runs it, on a game's folder of a few made-up files. What it does with a mod
// is ModPackageTests.cpp's. Built as MapCommandTests.cpp is.
#ifndef _WIN32

#include "../../MCEditor/stdafx.h"

#include "../../MCEditor/EditorFiles.h"
#include "../../MCEditor/MapCommand.h"
#include "MCFastFileFixture.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "lib/MCJsonText.h"
#include "logistics/MCMapPackage.h"
#include "logistics/MCModsFolder.h"
#include "platform/MCTrash.h"

#include <array>
#include <filesystem>
#include <format>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    constexpr int Done = 0;
    constexpr int LeftOut = 1;
    constexpr int NotRun = 2;
    constexpr std::string_view Picture = "data/art/logart/gun.tga";

    std::vector<uint8_t> BytesOf(std::string_view text)
    {
        return {text.begin(), text.end()};
    }

    void WriteFile(const std::filesystem::path& path, std::string_view text)
    {
        std::filesystem::create_directories(path.parent_path());
        REQUIRE(MCMapPackage::WriteBytes(path, BytesOf(text)));
    }

    /// <summary>What a command said, and its exit code.</summary>
    struct Ran
    {
        int Code = NotRun;
        std::string Text;

        MCOrderedJson Json() const
        {
            MCOrderedJson json = MCOrderedJson::parse(Text, nullptr, false);
            REQUIRE(json.is_object());
            return json;
        }
    };

    /// <summary>Runs --mod with <paramref name="arguments"/>, as the program's command line gives them.</summary>
    Ran Run(std::vector<std::string> arguments)
    {
        arguments.insert(arguments.begin(), std::string(MOD_COMMAND_OPTION));
        std::ostringstream out;
        const int code = runMapCommand(arguments, out);
        return {.Code = code, .Text = out.str()};
    }

    /// <summary>
    /// For its length, the game's folder the command works in, a player's folder and a Trash, all the test's own; the
    /// current folder is an author's, beside them.
    /// </summary>
    class ModGame
    {
    public:
        explicit ModGame(std::string_view name) : _Scratch("mc_editor_tests", name), _Before(EditorDataPath())
        {
            WriteFile(Game() / "system.cfg", "x");

            for (const char* archive : {"ART.FST", "MISC.FST", "SHAPES.FST", "TERRAIN.FST", "MISSION.FST"})
            {
                const bool isArt = std::string_view(archive) == "ART.FST";
                const std::string path =
                    isArt ? std::string("data\\art\\logart\\gun.tga") : std::string("data\\none.txt");
                REQUIRE(MCMapPackage::WriteBytes(
                    Game() / archive, MCFastFileFixture::BuildFastFile({{.Name = path, .Data = BytesOf("1998's")}})));
            }

            std::filesystem::create_directories(Author());
            std::filesystem::create_directories(Player());
            std::filesystem::current_path(Author());
            SetEditorDataPath(Game().c_str());
            setMapCommandPlayer(Player());
            MCTrash::SetForTests(Trash());
        }

        ~ModGame()
        {
            MCTrash::SetForTests({});
            setMapCommandPlayer({});
            SetEditorDataPath(_Before);
            std::error_code error;
            std::filesystem::current_path(_Current, error);
        }

        ModGame(const ModGame&) = delete;
        ModGame& operator=(const ModGame&) = delete;

        std::filesystem::path Game() const { return Root() / "game"; }
        std::filesystem::path Author() const { return Root() / "author"; }
        std::filesystem::path Player() const { return Root() / "player"; }
        std::filesystem::path Trash() const { return Root() / "trash"; }

    private:
        /// <summary>As the system has it: the current folder's path is, on a Mac, not the temp folder's.</summary>
        std::filesystem::path Root() const { return std::filesystem::canonical(_Scratch.Path()); }

        MCScratchFolder _Scratch;
        CString _Before;
        std::filesystem::path _Current = std::filesystem::current_path();
    };
}

TEST_CASE("Mod command: a mod is packed, added off, listed and removed to the Trash")
{
    const ModGame game("mod-command");
    CHECK_EQ(Run({"list"}).Text, "No mods are added: Mods has none.\n");
    WriteFile(game.Author() / "Big Guns" / Picture, "the mod's");

    // Packed: its mod.json written in its folder, and the zip where the command was run.
    const std::string zip = (game.Author() / "Big Guns.zip").string();
    const std::string facts = (game.Author() / "Big Guns" / "mod.json").string();
    const Ran packed = Run({"pack", "Big Guns", "--author", "Wren, Alder", "--version", "1.2"});
    CHECK_EQ(packed.Code, Done);
    CHECK_EQ(
        packed.Text,
        std::format("{}\n  Big Guns 1.2, by Wren and Alder, 2 files, 1 KB\n  {}\n  It's new: it says the mod's name, "
                    "version and authors. Change it as you like, but not its id.\n  Whoever gets it puts it in the "
                    "Mods folder of the game's folder.\n",
                    zip, facts));
    REQUIRE(std::filesystem::exists(facts));

    // Again: over its own last zip, with the facts its folder has.
    const Ran again = Run({"pack", "Big Guns/", "--json"});
    CHECK_EQ(again.Code, Done);
    CHECK_EQ(again.Json()["file"], zip);
    CHECK_EQ(again.Json()["version"], "1.2");
    CHECK(!again.Json().contains("written"));
    CHECK_EQ(Run({"pack", "Big Guns", "--version", "2"}).Text,
             "Big Guns has a mod.json already. Write its author and version there.\n");

    // Added: a copy, off.
    const std::string at = (game.Game() / "Mods" / "Big Guns.zip").string();
    const Ran added = Run({"add", "Big Guns.zip"});
    CHECK_EQ(added.Code, Done);
    CHECK_EQ(
        added.Text,
        std::format("Added Big Guns 1.2, by Wren and Alder\n  {}\n  It's off. Turn it on in MODS, in the game's main "
                    "menu.\n",
                    at));
    CHECK(std::filesystem::exists(at));
    CHECK(std::filesystem::exists(zip));
    CHECK_EQ(Run({"add", "Big Guns.zip"}).Text,
             std::format("It was there already: Big Guns 1.2, by Wren and Alder\n  {}\n", at));

    // Listed: with one that can't be read, and files in no folder of their own.
    WriteFile(game.Game() / "Mods" / "broken.zip", "x");
    WriteFile(game.Game() / "Mods" / "START0.PKK", "x");
    REQUIRE(MCModsFolder::Write(game.Player(), std::array{MCModsFolder::MCListed{"Big Guns.zip", true}}));
    const Ran listed = Run({"list"});
    CHECK_EQ(listed.Code, Done);
    CHECK_EQ(listed.Text, "2 mods added:\n"
                          "  Big Guns 1.2, by Wren and Alder: Big Guns.zip, on\n"
                          "  broken.zip, off\n"
                          "    The game can't use it. It isn't a zip the game can read.\n"
                          "Put each mod in its own folder. These files in Mods are in none: START0.PKK.\n");
    const MCOrderedJson json = Run({"list", "--json"}).Json();
    REQUIRE_EQ(json["mods"].size(), size_t{2});
    CHECK_EQ(json["mods"][0]["name"], "Big Guns");
    CHECK_EQ(json["mods"][0]["on"], true);
    CHECK_EQ(json["mods"][1]["file"], "broken.zip");
    CHECK_EQ(json["mods"][1]["why"], "It isn't a zip the game can read.");
    CHECK_EQ(json["loose"], MCOrderedJson::array({"START0.PKK"}));

    // Removed, by its name.
    const Ran removed = Run({"remove", "big guns"});
    CHECK_EQ(removed.Code, Done);
    CHECK_EQ(removed.Text, std::format("Removed Big Guns 1.2, by Wren and Alder\n  It's in the {}.\n", MCTrash::Name));
    CHECK(!std::filesystem::exists(at));
    CHECK(std::filesystem::exists(game.Trash() / "files" / "Big Guns.zip"));
    CHECK_EQ(Run({"remove", "Big Guns"}).Text, "No mod called Big Guns is added.\n");
    CHECK_EQ(Run({"remove", "broken"}).Text, std::format("Removed broken.zip\n  It's in the {}.\n", MCTrash::Name));
}

TEST_CASE("Mod command: check tells what a mod changes and what's left out of it, with its fingerprint in the JSON")
{
    const ModGame game("mod-check");
    WriteFile(game.Author() / "Guns" / Picture, "the mod's");
    const Ran whole = Run({"check", "Guns"});
    CHECK_EQ(whole.Code, Done);
    CHECK_EQ(whole.Text, "Guns\nIt changes:\n  data/art/logart/gun.tga\n    the whole file\n\n");
    const std::string print = Run({"check", "Guns", "--json"}).Json()["mods"][0]["fingerprint"].get<std::string>();
    CHECK_EQ(print.size(), size_t{16});

    WriteFile(game.Author() / "Others" / Picture, "another's");
    WriteFile(game.Author() / "Others" / "Setup.exe", "MZ");
    const Ran both = Run({"check", "Guns", "Others"});
    CHECK_EQ(both.Code, LeftOut);
    CHECK(both.Text.contains("The game leaves out:\n  Setup.exe: A mod's programs are never used.\n"));
    CHECK(both.Text.contains("  data/art/logart/gun.tga. Guns is used, not Others.\n"));

    // A zip without the program it's told of.
    const Ran packed = Run({"pack", "Others"});
    CHECK_EQ(packed.Code, LeftOut);
    CHECK(packed.Text.contains("  The game leaves out:\n    Setup.exe: A mod's programs are never used.\n"));
    CHECK_EQ(Run({"check", "Others.zip"}).Code, Done);
}

TEST_CASE("Mod command: what it can't run is said, its exit code is 2, and nothing is written over")
{
    const ModGame game("mod-refusals");
    WriteFile(game.Author() / "Guns" / Picture, "the mod's");
    const auto refused = [](const std::vector<std::string>& arguments)
    {
        const Ran ran = Run(arguments);
        CHECK_EQ(ran.Code, NotRun);
        return ran.Text;
    };

    CHECK(refused({}).starts_with("Say what to do with the mod.\n\n--mod <what>"));
    CHECK(refused({"chek", "Guns"}).starts_with("\"chek\" isn't something --mod does; did you mean check?\n"));
    CHECK_EQ(refused({"check"}), "check needs a mod: its folder or zip.\n");
    CHECK_EQ(refused({"pack"}), "pack needs a mod's folder.\n");
    CHECK_EQ(refused({"list", "Guns"}), "list doesn't take \"Guns\".\n");
    // Neither's: a map's name would be a mod's.
    constexpr std::array<std::string_view, 4> both = {"--map", "remove", "Guns", "--mod"};
    CHECK(refused(mapCommandLineOf(both).arguments).starts_with("Say what to do with the mod."));
    CHECK_EQ(refused({"pack", "Guns", "a.zip", "b.zip"}),
             "pack doesn't take \"b.zip\" as well. A name with a space goes in quotes.\n");
    CHECK_EQ(refused({"pack", "Guns", "--author"}), "--author needs a value after it.\n");
    CHECK_EQ(refused({"add", "Guns", "--version", "1"}), "add has no option --version.\n");
    CHECK_EQ(refused({"check", "None"}), "None can't be used. There's no such file.\n");
    CHECK_EQ(refused({"add", "None"}), "None wasn't added. There's no such file.\n");
    CHECK_EQ(refused({"pack", "None"}), "None isn't a folder. Put the mod's files in a folder of their own.\n");
    CHECK_EQ(refused({"pack", "Guns", "--version", "one"}), "A version is a number, as 1 or 1.2, not \"one\".\n");
    const std::string authors = "--author takes a name, or up to 8 with commas between them.\n";
    CHECK_EQ(refused({"pack", "Guns", "--author", ","}), authors);
    CHECK_EQ(refused({"pack", "Guns", "--author", "a,b,c,d,e,f,g,h,i"}), authors);
    CHECK_EQ(refused({"pack", "Guns", "Guns.rar"}), "The mod's file must be a .zip file, not Guns.rar.\n");
    CHECK_EQ(refused({"pack", "Guns", "Guns/Guns.zip"}),
             "The mod's file can't be in the mod's folder. Name a file in another folder.\n");
    std::filesystem::create_directory_symlink(game.Author() / "Guns", game.Author() / "Alias");
    CHECK_EQ(refused({"pack", "Guns", "Alias/Guns.zip"}),
             "The mod's file can't be in the mod's folder. Name a file in another folder.\n");

    // The zip it came in, or anybody else's: not this mod's last one.
    WriteFile(game.Author() / "Guns.zip", "somebody's");
    CHECK_EQ(refused({"pack", "Guns"}),
             std::format("{} is there already, and it isn't this mod's last file. Name another file.\n",
                         (game.Author() / "Guns.zip").string()));
    CHECK(MCMapPackage::BytesOf(game.Author() / "Guns.zip") == BytesOf("somebody's"));
    CHECK(!std::filesystem::exists(game.Author() / "Guns" / "mod.json"));

    SetEditorDataPath(game.Author().c_str());
    CHECK(refused({"list"}).contains("isn't a MechCommander folder: it has no SYSTEM.CFG. Name the game's folder with "
                                     "--data.\n"));
}

#endif
