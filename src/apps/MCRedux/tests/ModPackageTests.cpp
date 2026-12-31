#include "stdafx.h"
#include "MCContentFixture.h"
#include "MCFastFileFixture.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "lib/MCFitText.h"
#include "logistics/MCMapPackage.h"
#include "logistics/MCModChanges.h"
#include "logistics/MCModsFolder.h"
#include "logistics/MCModsSave.h"
#include "platform/MCFileSystem.h"
#include "platform/MCTrash.h"

// Port-only (Redux HD; the workspace's SPEC-mods.md): a mod read against the game and mods joined
// (logistics/MCModPackage.h, logistics/MCModChanges.h), one packed, put in the Mods folder and taken out
// (logistics/MCModsFolder.h), on a game of a few made-up files. No player's mod is among them:
// the last test takes a folder of real ones.

namespace
{
    using namespace MCFastFileFixture;
    using namespace std::string_literals;
    using namespace std::string_view_literals;
    using MCModPackage::FromZip;
    using MCModPackage::MCMod;
    using Files = std::map<std::string, std::vector<uint8_t>, std::less<>>;

    constexpr std::string_view Group = "mc_mod_package_tests";
    constexpr std::string_view Unit = "data/missions/profiles/pv001.fit";
    constexpr std::string_view Shop = "data/missions/ispur.fit";
    constexpr std::string_view Start = "data/savegame/start0.pkk";
    constexpr std::string_view Picture = "data/art/logart/gun.tga";
    constexpr size_t Rows = 255;
    constexpr size_t GunPart = 3;
    constexpr size_t CannonPart = 4;
    constexpr size_t UnusedPart = 9;

    std::vector<uint8_t> BytesOf(std::string_view text)
    {
        return {text.begin(), text.end()};
    }

    std::string TextOf(const std::vector<uint8_t>& bytes)
    {
        return {bytes.begin(), bytes.end()};
    }

    std::string WeaponRow(size_t part, std::string_view name, std::string_view weight, std::string_view price,
                          std::string_view damage)
    {
        return std::format(
            "{},{},{},BallisticWeapon,1,1,{},{},Yes,Yes,Yes,Yes,Yes,Yes,No,No,Yes,No,Both,Yes,0,1,5,{},2,0,1,"
            "0,0,30,60,90,1,2,50,0,\r\n",
            part, name, name, weight, price, damage);
    }

    /// <summary>A parts list with <paramref name="rows"/> in place of the unused rows of their numbers.</summary>
    std::string PartsList(const std::map<size_t, std::string>& rows)
    {
        std::string table = "header\r\n1,2\r\n3,4\r\n5,6\r\n7,8\r\n\r\nid,name\r\n";

        for (size_t part = 0; part < Rows; part++)
        {
            const auto row = rows.find(part);
            table += row != rows.end() ? row->second : std::format("{},undefined,undefined,undefined,0\r\n", part);
        }

        return table;
    }

    std::string Parts(std::string_view weight = "1", std::string_view price = "100", std::string_view damage = "0.5")
    {
        return PartsList({{GunPart, WeaponRow(GunPart, "Gun", weight, price, damage)},
                          {CannonPart, WeaponRow(CannonPart, "Cannon", "8", "900", "5")}});
    }

    std::string UnitText(std::string_view speed = "15.0", std::string_view paint = "3", std::string_view crew = "crew1",
                         size_t carries = GunPart)
    {
        return std::format(
            "FITini\r\n\r\n[General]\r\nst Crew = \"{}\"\r\nuc Paint = {} // its colour\r\n\r\n[Engine]\r\n"
            "f MaxSpeed = {}\r\n\r\n[InventoryInfo]\r\nuc NumWeapons = 1\r\n\r\n[Item:0]\r\nuc MasterID = "
            "{}\r\nuc FacesForward = 1\r\n\r\nFITend\r\n",
            crew, paint, speed, carries);
    }

    std::string ShopText(const std::vector<std::pair<size_t, int>>& parts)
    {
        std::string text =
            std::format("FITini\r\n\r\n[Header]\r\nl NumGifts = 0\r\nl NumMechs = 0\r\nl NumVehicles = 0\r\nl "
                        "NumComponants = {}\r\nl NumWarriors = 0\r\n\r\n",
                        parts.size());

        for (size_t i = 0; i < parts.size(); i++)
        {
            text += std::format("[Componant{}]\r\nuc ComponantID = {}\r\nl NumAvailable = {}\r\n\r\n", i,
                                parts[i].first, parts[i].second);
        }

        return text + "FITend\r\n";
    }

    std::vector<uint8_t> StartFile(int points, std::string_view mech, std::string_view shop)
    {
        const std::array packets = {
            BytesOf(std::format(
                "FITini\r\n\r\n[ResourcePoints]\r\nul numPoints = {}\r\n\r\n[Components]\r\nul NumComponents = "
                "1\r\n\r\n[Componant0]\r\nuc ComponantID = 3\r\nl NumAvailable = 2\r\n\r\nFITend\r\n",
                points)),
            BytesOf(std::format("FITini\r\n\r\n[General]\r\nst Name = \"{}\"\r\n\r\nFITend\r\n", mech)), BytesOf(shop)};
        return MCPackedFiles::PacketFileOf(packets);
    }

    Files GameFiles()
    {
        return {{std::string(MCModParts::Path), BytesOf(Parts())},
                {std::string(Unit), BytesOf(UnitText())},
                {"data/missions/warriors/crew1.fit", BytesOf("FITini\n[General]\nst Brain = \"brain1\"\n\nFITend\n")},
                {"data/missions/warriors/brain1.abl", BytesOf("module brain1;\nendmodule.\n")},
                {std::string(Shop), BytesOf(ShopText({{GunPart, 2}, {CannonPart, 1}}))},
                {std::string(Start), StartFile(1000, "Raven", ShopText({{GunPart, 1}}))},
                {"data/objects/objsort.rsp", BytesOf("0,0,a\r\n1,1,b\r\n2,2,c\r\n3,3,Gun\r\n")},
                {"data/art/logart/comp.rsp", BytesOf("3\r\n4\r\n")},
                {std::string(Picture), BytesOf("1998's picture")},
                {"data/art/one/twice.tga", BytesOf("one")},
                {"data/art/two/twice.tga", BytesOf("two")}};
    }

    MCModBase Game()
    {
        return MCModBase().With(GameFiles());
    }

    std::vector<uint8_t> ZipOf(const std::vector<std::pair<std::string, std::vector<uint8_t>>>& files)
    {
        std::vector<std::pair<std::string, std::string>> entries;
        std::ranges::transform(files, std::back_inserter(entries),
                               [](const auto& file) { return std::pair(file.first, TextOf(file.second)); });
        return BytesOf(MCContentFixture::StoredZip(entries));
    }

    /// <summary>The mod of <paramref name="files"/>, by their paths in its zip.</summary>
    MCMod ModOf(const std::vector<std::pair<std::string, std::vector<uint8_t>>>& files, std::string_view name = "A mod")
    {
        const std::vector<uint8_t> zip = ZipOf(files);
        std::expected<MCMod, std::string> mod = FromZip(zip, name, Game());
        CHECK(mod.has_value());
        return mod.has_value() ? std::move(*mod) : MCMod();
    }

    MCModRead ReadOf(std::string_view path, std::string_view text, std::string_view name = "A mod")
    {
        return MCModChanges::Read(ModOf({{std::string(path), BytesOf(text)}}, name), Game());
    }

    /// <summary>The game's file <paramref name="path"/> with <paramref name="mods"/> joined, as text.</summary>
    std::string JoinedText(std::span<const MCModRead> mods, std::string_view path)
    {
        const MCModJoined joined = MCModChanges::Join(mods, Game());
        const auto file = joined.Files.find(path);
        CHECK(file != joined.Files.end());
        return file == joined.Files.end() ? std::string() : TextOf(file->second);
    }

    /// <summary>What <paramref name="mod"/> changes of the game with its own changes made: nothing, when all were.</summary>
    std::vector<MCModChange> LeftAfter(const MCMod& mod, const MCModBase& base)
    {
        const std::array mods = {MCModChanges::Read(mod, base)};
        return MCModChanges::Read(mod, base.With(MCModChanges::Join(mods, base).Files)).Changes;
    }

    void WriteFile(const std::filesystem::path& path, const std::vector<uint8_t>& bytes)
    {
        std::filesystem::create_directories(path.parent_path());
        CHECK(MCMapPackage::WriteBytes(path, bytes));
    }

    /// <summary>A mod's folder, <paramref name="folder"/>: a unit made faster, and the mod.json its author wrote, if any.</summary>
    void WriteFaster(const std::filesystem::path& folder, std::string_view speed, std::string_view facts = {})
    {
        WriteFile(folder / std::filesystem::path(Unit), BytesOf(UnitText(speed)));

        if (!facts.empty())
        {
            WriteFile(folder / "mod.json", BytesOf(facts));
        }
    }

    /// <summary>For its length, a game's folder and a player's of the test's own, and a Trash.</summary>
    struct MCModFolders
    {
        explicit MCModFolders(std::string_view name) : Scratch(Group, name) { MCTrash::SetForTests(Trash); }
        ~MCModFolders() { MCTrash::SetForTests({}); }
        MCModFolders(const MCModFolders&) = delete;
        MCModFolders& operator=(const MCModFolders&) = delete;

        std::expected<MCModsFolder::MCAdded, std::string> Add(const std::filesystem::path& from) const
        {
            return MCModsFolder::Add(Install, User, from, Game());
        }

        std::string Refusal(const std::filesystem::path& from) const
        {
            const std::expected<MCModsFolder::MCAdded, std::string> added = Add(from);
            return added.has_value() ? std::string("it was added") : added.error();
        }

        /// <summary>Sets what's on, as MODS does.</summary>
        void SetList(const std::vector<MCModsFolder::MCListed>& list) const { CHECK(MCModsFolder::Write(User, list)); }

        std::vector<MCModsFolder::MCListed> List() const
        {
            return MCModsFolder::Ordered(MCModsFolder::Read(User), MCModsFolder::In(Install).Mods);
        }

        bool IsTrashed(std::string_view name) const { return std::filesystem::exists(Trash / "files" / name); }

        MCScratchFolder Scratch;
        std::filesystem::path Install = Scratch.Path() / "game";
        std::filesystem::path User = Made(Scratch.Path() / "player");
        std::filesystem::path Author = Scratch.Path() / "author";
        std::filesystem::path Trash = Scratch.Path() / "trash";

    private:
        static std::filesystem::path Made(std::filesystem::path folder)
        {
            std::filesystem::create_directories(folder);
            return folder;
        }
    };
}

TEST_CASE("mods: a mod's files are found wherever its author put them")
{
    const std::vector<uint8_t> changed = BytesOf("a mod's picture");

    for (const std::string_view path :
         {"data/art/logart/gun.tga", "My mod/DATA/Art/LogArt/GUN.TGA", "a/b/data/art/logart/gun.tga",
          "art/logart/gun.tga", "My mod/art/logart/gun.tga", "gun.tga", "My mod/Gun.tga"})
    {
        const MCMod mod = ModOf({{std::string(path), changed}});
        CHECK_EQ(mod.Files.size(), size_t{1});
        CHECK(mod.Files.contains(Picture));
        CHECK(mod.LeftOut.empty());
    }

    // Two of the game's have this name, and none has the other.
    const MCMod unknown = ModOf({{"gun.tga", changed}, {"twice.tga", changed}, {"nowhere.tga", changed}});
    CHECK_EQ(unknown.Files.size(), size_t{1});
    CHECK_EQ(unknown.LeftOut.size(), size_t{2});
}

TEST_CASE("mods: an archive's files count, a loose one before them")
{
    const std::vector<uint8_t> first =
        BuildFastFile({{"data\\art\\logart\\gun.tga", BytesOf("archived"), false},
                       {"data\\missions\\ispur.fit", BytesOf(ShopText({{GunPart, 9}})), true}});
    const std::vector<uint8_t> second =
        BuildFastFile({{"data\\missions\\ispur.fit", BytesOf(ShopText({{GunPart, 5}})), false}});
    const MCMod mod = ModOf({{"MISSION.FST", second}, {"AA_MISC.FST", first}, {"gun.tga", BytesOf("loose")}});
    CHECK_EQ(TextOf(mod.Files.at(std::string(Picture))), "loose"s);
    // Of two archives', the first by name, as the game finds it.
    CHECK_EQ(TextOf(mod.Files.at(std::string(Shop))), ShopText({{GunPart, 9}}));
    CHECK(mod.LeftOut.empty());
}

TEST_CASE("mods: what no mod uses is left out, and litter isn't spoken of")
{
    const std::vector<uint8_t> some = BytesOf("some");
    const MCMod mod = ModOf({{"gun.tga", some},
                             {"tool.exe", some},
                             {"readme.txt", some},
                             {".DS_Store", some},
                             {"__MACOSX/._gun.tga", some},
                             {"data/objects/.~lock.compbas.csv#", some},
                             {"data/savegame/mine.pkk", some},
                             {"data/savegame/map.mpk", some}});
    CHECK_EQ(mod.Files.size(), size_t{1});
    std::vector<std::string> left;
    std::ranges::transform(mod.LeftOut, std::back_inserter(left), &MCModPackage::MCLeftOut::File);
    std::ranges::sort(left);
    CHECK_EQ(left, (std::vector<std::string>{"data/savegame/map.mpk", "data/savegame/mine.pkk", "tool.exe"}));
}

TEST_CASE("mods: what its author says of it is read, and a mistake in it leaves the mod usable")
{
    const std::vector<uint8_t> picture = BytesOf("a mod's picture");
    const MCMod said = ModOf({{"My mod/mod.json", BytesOf(R"({"format": 1, "id": "big-guns", "name": "Big Guns",
        "version": "1.2", "authors": ["Someone"], "summary": "Louder."})")},
                              {"My mod/gun.tga", picture}});
    CHECK_EQ(said.Facts.Id, "big-guns"s);
    CHECK_EQ(said.Facts.Name, "Big Guns"s);
    CHECK_EQ(said.Facts.Version, "1.2"s);
    CHECK_EQ(said.Facts.Authors, std::vector<std::string>{"Someone"});
    CHECK_EQ(ModOf({{"gun.tga", picture}}, "Its zip").Facts.Name, "Its zip"s);

    for (const std::string_view wrong :
         {"{", "[]", "{}", R"({"format": 99})", R"({"format": 1, "id": "../up"})", R"({"format": 1, "name": 5})",
          R"({"format": 1, "authors": "one"})", R"({"format": 1, "version": "latest"})"})
    {
        const MCMod mod = ModOf({{"mod.json", BytesOf(wrong)}, {"gun.tga", picture}}, "Its zip");
        CHECK_EQ(mod.Facts.Name, "Its zip"s);
        CHECK_EQ(mod.Files.size(), size_t{1});
        CHECK_EQ(mod.LeftOut.size(), size_t{1});
    }
}

TEST_CASE("mods: a part's changed values are found, however they're written")
{
    // The weight is the same, in another way.
    const MCModRead mod = ReadOf(MCModParts::Path, Parts("1.0", "50", "3"));
    CHECK_EQ(mod.Changes.size(), size_t{2});
    CHECK_EQ(mod.Changes[0].Name, "price"s);
    CHECK_EQ(mod.Changes[0].Was, std::optional("100"s));
    CHECK_EQ(mod.Changes[0].Now, std::optional("50"s));
    CHECK_EQ(mod.Changes[1].Name, "damage"s);
    const std::array mods = {mod};
    const MCModParts joined(JoinedText(mods, MCModParts::Path));
    CHECK_EQ(joined.Row(GunPart), std::string(MCModParts(Parts("1", "50", "3")).Row(GunPart)));
    CHECK_EQ(joined.Row(CannonPart), std::string(MCModParts(Parts()).Row(CannonPart)));
}

TEST_CASE("mods: a part the game doesn't use can be added, and a value that would stop it can't")
{
    const auto withPart = [](size_t part, std::string row)
    {
        return PartsList({{GunPart, WeaponRow(GunPart, "Gun", "1", "100", "0.5")},
                          {CannonPart, WeaponRow(CannonPart, "Cannon", "8", "900", "5")},
                          {part, std::move(row)}});
    };

    const MCModRead added = ReadOf(MCModParts::Path, withPart(UnusedPart, WeaponRow(UnusedPart, "New", "1", "1", "1")));
    CHECK_EQ(added.Changes.size(), size_t{1});
    CHECK(added.Changes[0].Kind == MCModKind::Part);
    CHECK(added.LeftOut.empty());

    // Another's number, no recharge (its place is after the damage), and an effect past the game's.
    std::string noRecharge = WeaponRow(UnusedPart, "New", "1", "1", "1");
    noRecharge.replace(noRecharge.find(",5,1,2,0,") + 5, 1, "0");
    std::string noEffect = WeaponRow(UnusedPart, "New", "1", "1", "1");
    noEffect.replace(noEffect.find(",1,2,50,") + 3, 1, "99");

    for (const std::string& row :
         {WeaponRow(GunPart, "New", "1", "1", "1"), noRecharge, noEffect, "9,New,N,NoForm,1\r\n"s, "9,New\r\n"s})
    {
        const MCModRead mod = ReadOf(MCModParts::Path, withPart(UnusedPart, row));
        CHECK(mod.Changes.empty());
        CHECK_EQ(mod.LeftOut.size(), size_t{1});
    }

    // A part that units have can't be taken away.
    const MCModRead gone =
        ReadOf(MCModParts::Path, PartsList({{GunPart, WeaponRow(GunPart, "Gun", "1", "100", "0.5")}}));
    CHECK(gone.Changes.empty());
    CHECK_EQ(gone.LeftOut.size(), size_t{1});
}

TEST_CASE("mods: two mods of one unit are joined value by value")
{
    const std::array mods = {ReadOf(Unit, UnitText("24"), "Fast"), ReadOf(Unit, UnitText("15", "7"), "Red")};
    CHECK_EQ(mods[0].Changes.size(), size_t{1});
    CHECK_EQ(mods[1].Changes.size(), size_t{1});
    CHECK(MCModChanges::Join(mods, Game()).Clashes.empty());
    const MCFitText joined(JoinedText(mods, Unit));
    CHECK_EQ(joined.Number("Engine", "MaxSpeed"), std::optional(24.0));
    CHECK_EQ(joined.Number("General", "Paint"), std::optional(7.0));
}

TEST_CASE("mods: of two that differ the first in the list is used, and told")
{
    const std::array mods = {ReadOf(MCModParts::Path, Parts("0.5", "50", "3"), "One"),
                             ReadOf(MCModParts::Path, Parts("0.25", "50", "2"), "Two")};
    const MCModJoined joined = MCModChanges::Join(mods, Game());
    // The price is the same in both.
    CHECK_EQ(joined.Clashes.size(), size_t{1});
    CHECK_EQ(joined.Clashes[0].Names, (std::vector<std::string>{"weight", "damage"}));
    CHECK_EQ(joined.Clashes[0].Used, size_t{0});
    CHECK_EQ(joined.Clashes[0].Unused, size_t{1});
    CHECK_EQ(JoinedText(mods, MCModParts::Path), Parts("0.5", "50", "3"));
}

TEST_CASE("mods: a shop's things go by what they are, not by their places")
{
    // The cannon isn't sold, the gun is last, and there's one more.
    const std::string changed = ShopText({{CannonPart, 1}, {GunPart, 7}});
    const MCModRead more = ReadOf(Shop, changed, "More guns");
    CHECK_EQ(more.Changes.size(), size_t{1});
    const MCModRead fewer = ReadOf(Shop, ShopText({{GunPart, 2}}), "No cannon");
    CHECK_EQ(fewer.Changes.size(), size_t{1});
    CHECK(!fewer.Changes[0].Now.has_value());
    const std::array mods = {more, fewer};
    const MCFitText joined(JoinedText(mods, Shop));
    CHECK_EQ(joined.Number("Header", "NumComponants"), std::optional(1.0));
    CHECK_EQ(joined.Number("Componant0", "ComponantID"), std::optional(static_cast<double>(GunPart)));
    CHECK_EQ(joined.Number("Componant0", "NumAvailable"), std::optional(7.0));
    CHECK(!joined.HasBlock("Componant1"));

    // A part the game hasn't, and a list shorter than it says.
    CHECK_EQ(ReadOf(Shop, ShopText({{GunPart, 2}, {CannonPart, 1}, {UnusedPart, 1}})).LeftOut.size(), size_t{1});
    std::string shortened = ShopText({{GunPart, 2}});
    shortened.replace(shortened.find("NumComponants = 1"), "NumComponants = 1"sv.size(), "NumComponants = 9");
    const MCModRead broken = ReadOf(Shop, shortened);
    CHECK(broken.Changes.empty());
    CHECK_EQ(broken.LeftOut.size(), size_t{1});
}

TEST_CASE("mods: a campaign's start is joined by its points, its company and its shop")
{
    const std::string shop = ShopText({{GunPart, 1}});
    const auto readStart = [](std::vector<uint8_t> file)
    { return MCModChanges::Read(ModOf({{"START0.PKK", std::move(file)}}), Game()); };
    const std::array mods = {readStart(StartFile(1000, "Atlas", shop)), readStart(StartFile(5000, "Raven", shop)),
                             readStart(StartFile(1000, "Raven", ShopText({{GunPart, 1}, {CannonPart, 3}})))};

    for (const MCModRead& mod : mods)
    {
        CHECK_EQ(mod.Changes.size(), size_t{1});
        CHECK(mod.LeftOut.empty());
    }

    const MCModJoined joined = MCModChanges::Join(mods, Game());
    CHECK(joined.Clashes.empty());
    const auto packets = MCPackedFiles::PacketsIn(joined.Files.at(std::string(Start)), 1 << 20);
    CHECK(packets.has_value() && packets->size() == 3);
    CHECK_EQ(MCFitText(TextOf((*packets)[0])).Number("ResourcePoints", "numPoints"), std::optional(5000.0));
    CHECK(TextOf((*packets)[1]).contains("Atlas"));
    CHECK_EQ(MCFitText(TextOf((*packets)[2])).Number("Header", "NumComponants"), std::optional(2.0));
}

TEST_CASE("mods: what the game would misread, or stop on, isn't used")
{
    // A number with letters after it, an effect past the table, a gift of billions, a list with no count, one of a type
    // the game doesn't look for, a unit that says it carries more than it does, and one with a slot past what it carries.
    const auto partsWith = [](std::string_view from, std::string_view to)
    {
        std::string text = Parts();
        const size_t at = text.find(from);
        REQUIRE(at != std::string::npos);
        return text.replace(at, from.size(), to);
    };

    const auto changed = [](std::string text, std::string_view from, std::string_view to)
    {
        const size_t at = text.find(from);
        REQUIRE(at != std::string::npos);
        return text.replace(at, from.size(), to);
    };

    const std::string shop = ShopText({{GunPart, 2}, {CannonPart, 1}});

    for (const auto& [path, text] :
         {std::pair(MCModParts::Path, partsWith(",1,2,50,0,", ",1,99x,50,0,")),
          std::pair(MCModParts::Path, partsWith(",1,2,50,0,", ",1,99,50,0,")),
          std::pair(Shop, changed(shop, "NumAvailable = 2", "NumAvailable = 0x7fffffff")),
          std::pair(Shop, changed(shop, "l NumComponants = 2\r\n", "")),
          std::pair(Shop, changed(shop, "uc ComponantID = 3", "l ComponantID = 3")),
          std::pair(Unit, changed(UnitText(), "NumWeapons = 1", "NumWeapons = 2")),
          std::pair(Unit,
                    changed(UnitText(), "[Engine]\r\n", "[LeftArm]\r\nuc[2] Component:0 = 1,0\r\n\r\n[Engine]\r\n"))})
    {
        const MCModRead mod = ReadOf(path, text);
        CHECK(mod.Changes.empty());
        CHECK_EQ(mod.LeftOut.size(), size_t{1});
    }
}

TEST_CASE("mods: a list over several lines is read to its last value")
{
    const std::string_view list = "f[4] Ranks = 60 75\n85 999\n";
    const MCFitText fit(std::format("FITini\n[A]\n{}l After = 1\n\nFITend\n", list));
    CHECK_EQ(fit.Entries().size(), size_t{2});
    CHECK_EQ(fit.Entries()[0].Value, "60 75\n85 999"s);
}

TEST_CASE("mods: a script's include goes by its module's folder")
{
    const auto readOf = [](std::string_view local)
    {
        return MCModChanges::Read(
            ModOf({{"data/missions/warriors/new.abl",
                    BytesOf("#include \"data\\missions\\shared.abi\"\nmodule new;\nendmodule.\n")},
                   {"data/missions/shared.abi", BytesOf("#include_ \"local.abi\"\n")},
                   {std::string(local), BytesOf("// nothing\n")}}),
            Game());
    };

    CHECK(readOf("data/missions/warriors/local.abi").LeftOut.empty());
    CHECK_EQ(readOf("data/missions/warriors/other.abi").LeftOut.size(), size_t{2});
}

TEST_CASE("mods: values of a part that two mods change clash with each of them when a third makes it another kind")
{
    std::string other = WeaponRow(GunPart, "Gun", "1", "100", "0.5");
    other.replace(other.find("Ballistic"), 9, "Energy");
    const std::array mods = {
        ReadOf(MCModParts::Path, Parts("2")), ReadOf(MCModParts::Path, Parts("1", "100", "0.7")),
        ReadOf(MCModParts::Path,
               PartsList({{GunPart, other}, {CannonPart, WeaponRow(CannonPart, "Cannon", "8", "900", "5")}}))};
    CHECK_EQ(MCModChanges::Join(mods, Game()).Clashes.size(), size_t{2});
}

TEST_CASE("mods: how many of a unit a start has is a change of its company")
{
    const auto startOf = [](int copies)
    {
        std::vector<std::vector<uint8_t>> packets =
            *MCPackedFiles::PacketsIn(GameFiles().at(std::string(Start)), 1 << 20);
        const std::string roster = std::format(
            "[Mechs]\r\nul NumMechs = 1\r\n\r\n[Mech0]\r\nul PacketNum = 0\r\nl NumAvailable = {}\r\n\r\nFITend",
            copies);
        std::string state = TextOf(packets.front());
        packets.front() = BytesOf(state.replace(state.find("FITend"), 6, roster));
        return MCPackedFiles::PacketFileOf(packets);
    };

    const std::array mods = {ReadOf(Start, TextOf(startOf(1))), ReadOf(Start, TextOf(startOf(2)))};
    const MCModJoined joined = MCModChanges::Join(mods, Game());
    CHECK_EQ(joined.Clashes.size(), size_t{1});
    const auto packets = MCPackedFiles::PacketsIn(joined.Files.at(std::string(Start)), 1 << 20);
    REQUIRE(packets.has_value());
    CHECK_EQ(MCFitText(TextOf(packets->front())).Number("Mech0", "NumAvailable"), std::optional(1.0));
    CHECK_EQ(MCFitText(TextOf(packets->front())).Number("ResourcePoints", "numPoints"), std::optional(1000.0));
}

TEST_CASE("mods: a start whose 'Mechs carry what isn't there, or has more packets than a start can, isn't used")
{
    const auto readStart = [](std::vector<uint8_t> file)
    { return MCModChanges::Read(ModOf({{"START0.PKK", std::move(file)}}), Game()); };
    const std::vector<std::vector<uint8_t>> own =
        *MCPackedFiles::PacketsIn(GameFiles().at(std::string(Start)), 1 << 20);
    const std::array withUnused = {own.front(), BytesOf(UnitText("15", "3", "crew1", UnusedPart)), own.back()};
    const MCModRead mod = readStart(MCPackedFiles::PacketFileOf(withUnused));
    CHECK(mod.Changes.empty());
    CHECK_EQ(mod.LeftOut.size(), size_t{1});
    const std::vector<std::vector<uint8_t>> many(5000);
    CHECK(!MCPackedFiles::PacketsIn(MCPackedFiles::PacketFileOf(many), 1 << 20).has_value());
}

TEST_CASE("mods: a value a mod's file hasn't stays the game's, and is told")
{
    std::string text = UnitText("24");
    const std::string_view paint = "uc Paint = 3 // its colour\r\n";
    text.erase(text.find(paint), paint.size());
    const std::array mods = {ReadOf(Unit, text)};
    CHECK_EQ(mods[0].Changes.size(), size_t{1});
    CHECK(mods[0].LeftOut.empty());
    CHECK_EQ(mods[0].Lacking,
             (std::vector<MCModPackage::MCLeftOut>{{std::string(Unit), "1 value, [General] Paint first."}}));
    CHECK_EQ(MCFitText(JoinedText(mods, Unit)).Number("General", "Paint"), std::optional(3.0));
}

TEST_CASE("mods: a unit or pilot whose script, crew or part isn't there is left out")
{
    CHECK_EQ(ReadOf(Unit, UnitText("15", "3", "nobody")).LeftOut.size(), size_t{1});
    CHECK(ReadOf(Unit, UnitText("15", "3", "Null")).LeftOut.empty());
    CHECK_EQ(ReadOf(Unit, UnitText("15", "3", "crew1", UnusedPart)).LeftOut.size(), size_t{1});
    CHECK_EQ(ReadOf(Unit, UnitText("fast")).LeftOut.size(), size_t{1});
    CHECK_EQ(ReadOf(Unit, UnitText("15", "300")).LeftOut.size(), size_t{1});

    // A crew of the mod's own, whose script is the mod's too; and one whose script includes what isn't there.
    const std::vector<uint8_t> crew = BytesOf("FITini\n[General]\nst Brain = \"brain2\"\n\nFITend\n");
    const auto withBrain = [&crew](std::string_view brain)
    {
        return MCModChanges::Read(ModOf({{std::string(Unit), BytesOf(UnitText("15", "3", "crew2"))},
                                         {"data/missions/warriors/crew2.fit", crew},
                                         {"data/missions/warriors/brain2.abl", BytesOf(brain)}}),
                                  Game());
    };

    const MCModRead whole = withBrain("module brain2;\nendmodule.\n");
    CHECK(whole.LeftOut.empty());
    CHECK_EQ(whole.Changes.size(), size_t{3});
    const MCModRead lacking = withBrain("module brain2;\n#include_ \"gone.abi\"\nendmodule.\n");
    CHECK(lacking.Changes.empty());
    CHECK_EQ(lacking.LeftOut.size(), size_t{3});
}

TEST_CASE("mods: no mod, or one that's as the game is, changes nothing")
{
    CHECK(MCModChanges::Join({}, Game()).Files.empty());
    const Files game = GameFiles();
    const MCMod same = ModOf({game.begin(), game.end()});
    CHECK_EQ(same.Same, game.size());
    const std::array mods = {MCModChanges::Read(same, Game())};
    CHECK(mods[0].Changes.empty());
    CHECK(MCModChanges::Join(mods, Game()).Files.empty());
}

TEST_CASE("mods: a mod that isn't one, is damaged or reaches out of its folder is refused or left out")
{
    const MCModBase game = Game();
    CHECK(!FromZip(BytesOf("not a zip"), "x", game).has_value());
    CHECK(!FromZip(ZipOf({{"readme.txt", BytesOf("hello")}}), "x", game).has_value());

    // The zip writer takes no name from the root: one is made so after.
    constexpr std::string_view written = "?gun.tga";
    std::string zip = TextOf(
        ZipOf({{"../../gun.tga", BytesOf("out")}, {std::string(written), BytesOf("out")}, {"gun.tga", BytesOf("in")}}));

    for (size_t at = zip.find(written); at != std::string::npos; at = zip.find(written, at))
    {
        zip[at] = '/';
    }

    const std::expected<MCMod, std::string> read = FromZip(BytesOf(zip), "x", game);
    REQUIRE(read.has_value());
    const MCMod& outside = *read;
    CHECK_EQ(TextOf(outside.Files.at(std::string(Picture))), "in"s);
    CHECK_EQ(outside.LeftOut.size(), size_t{2});

    // Each byte of a small mod wrong in turn, and the mod cut at each: read, or refused, and never past its end.
    const std::vector<uint8_t> archive =
        BuildFastFile({{"data\\missions\\ispur.fit", BytesOf(ShopText({{GunPart, 5}})), true}});
    const std::vector<uint8_t> start = StartFile(7, "Atlas", ShopText({{CannonPart, 1}}));
    const auto tryEach = [&game](const std::string& name, const std::vector<uint8_t>& whole)
    {
        const auto tryOne = [&](std::vector<uint8_t> bytes)
        {
            if (std::expected<MCMod, std::string> mod = FromZip(ZipOf({{name, std::move(bytes)}}), "x", game);
                mod.has_value())
            {
                const std::array mods = {MCModChanges::Read(std::move(*mod), game)};
                static_cast<void>(MCModChanges::Join(mods, game));
            }
        };

        for (size_t i = 0; i < whole.size(); i++)
        {
            std::vector<uint8_t> wrong = whole;
            wrong[i] ^= 0xFF;
            tryOne(std::move(wrong));
            tryOne({whole.begin(), whole.begin() + static_cast<ptrdiff_t>(i)});
        }
    };

    tryEach("a.fst", archive);
    tryEach("start0.pkk", start);
}

TEST_CASE("mods: a mod in a folder reads as its zip does, and a link in it isn't followed")
{
    const MCScratchFolder scratch(Group, "folder");
    const std::filesystem::path folder = scratch.Path() / "Big Guns";
    std::filesystem::create_directories(folder / "data" / "objects");
    CHECK(MCMapPackage::WriteBytes(folder / "data" / "objects" / "COMPBAS.CSV", BytesOf(Parts("1", "50", "3"))));
    CHECK(MCMapPackage::WriteBytes(scratch.Path() / "gun.tga", BytesOf("outside")));
    std::error_code error;
    std::filesystem::create_symlink(scratch.Path() / "gun.tga", folder / "gun.tga", error);
    const std::expected<MCMod, std::string> mod = MCModPackage::Read(folder, Game());
    CHECK(mod.has_value());
    CHECK_EQ(mod->Facts.Name, "Big Guns"s);
    CHECK_EQ(mod->Files.size(), size_t{1});
    CHECK(mod->Files.contains(MCModParts::Path));
    CHECK(!MCModPackage::Read(scratch.Path() / "none", Game()).has_value());
    // As a shell completes it.
    CHECK_EQ(MCModPackage::Read(folder / "", Game())->Facts.Name, "Big Guns"s);
}

TEST_CASE("mods: a mod is packed with its facts written, and its zip reads back as its folder does")
{
    const MCModFolders folders("packed");
    const std::filesystem::path folder = folders.Author / "Faster & Maxim";
    WriteFaster(folder, "24.0");
    WriteFile(folder / "Read me.txt", BytesOf("How it was made"));
    WriteFile(folder / "Setup.exe", BytesOf("MZ"));
    WriteFile(folder / ".DS_Store", BytesOf("x"));
    const auto packed = MCModPackage::Pack(folder, "1.2", {"Wren", "Alder"}, Game());
    REQUIRE(packed.has_value());
    CHECK_EQ(packed->Files, size_t{3});
    const MCModPackage::MCFacts& facts = packed->Mod.Facts;
    CHECK_EQ(facts.Name, "Faster & Maxim"s);
    CHECK_EQ(facts.Version, "1.2"s);
    CHECK_EQ(facts.Authors, (std::vector<std::string>{"Wren", "Alder"}));
    // Its own for good: the name's letters and a number.
    CHECK(facts.Id.starts_with("faster-maxim-"));
    CHECK_EQ(facts.Id.size(), "faster-maxim-"s.size() + 8);
    CHECK_EQ(packed->Mod.LeftOut,
             (std::vector<MCModPackage::MCLeftOut>{{"Setup.exe", "A mod's programs are never used."}}));

    // The zip has all but the program and the litter.
    MCPackedFiles::MCZipIn zip(packed->Zip, 10, {.NotOne = "no", .TooLarge = "no"});
    CHECK(!zip.Look().has_value());
    CHECK_EQ(zip.Names(), (std::vector<std::string>{"Read me.txt", std::string(Unit), "mod.json"}));

    // With those facts in its folder, as the command writes them, the next zip is the same mod's.
    WriteFile(folder / "mod.json", BytesOf(packed->Facts));
    const auto again = MCModPackage::Pack(folder, "9", {"Nobody"}, Game());
    REQUIRE(again.has_value());
    CHECK(again->Facts.empty());
    CHECK(again->Mod.Facts == facts);
    CHECK(again->Mod.Files == packed->Mod.Files);

    // A mistake in them stops it; the mod itself would play.
    WriteFile(folder / "mod.json", BytesOf("{\"format\": 1, \"version\": \"new\"}"));
    CHECK_EQ(MCModPackage::Pack(folder, "1", {}, Game()).error(),
             "Its mod.json can't be used. Its \"version\" is wrong."s);
    WriteFile(folders.Author / "Empty" / "notes.txt", BytesOf("x"));
    CHECK_EQ(MCModPackage::Pack(folders.Author / "Empty", "1", {}, Game()).error(),
             "It has none of the game's files in it."s);
}

TEST_CASE("mods: one mod.json says whose a mod is, and its author's saved games aren't packed")
{
    constexpr std::string_view Alpha = R"({"format": 1, "id": "alpha", "name": "Alpha"})";
    constexpr std::string_view Beta = R"({"format": 1, "id": "beta", "version": "9"})";
    constexpr std::string_view OneFacts = "A mod has one mod.json, at its top.";
    const std::pair unit(std::string(Unit), BytesOf(UnitText("24.0")));

    // The one at the top, whatever others say.
    const MCMod top = ModOf({unit, {"mod.json", BytesOf(Alpha)}, {"z/mod.json", BytesOf(Beta)}});
    CHECK_EQ(top.Facts.Id, "alpha"s);
    CHECK(top.Facts.Version.empty());
    CHECK_EQ(top.LeftOut, (std::vector<MCModPackage::MCLeftOut>{{"z/mod.json", std::string(OneFacts)}}));

    // Its one folder's; of two folders', neither.
    CHECK_EQ(ModOf({{"My mod/" + unit.first, unit.second}, {"Read me.txt", {}}, {"My mod/mod.json", BytesOf(Alpha)}})
                 .Facts.Id,
             "alpha"s);
    // Another mod's, kept beside this one's files.
    CHECK(ModOf({unit, {"backup/mod.json", BytesOf(Alpha)}}).Facts.Id.empty());
    const MCMod two = ModOf({unit, {"a/mod.json", BytesOf(Alpha)}, {"b/mod.json", BytesOf(Beta)}});
    CHECK(two.Facts.Id.empty());
    CHECK_EQ(two.Facts.Name, "A mod"s);
    CHECK_EQ(two.LeftOut.size(), size_t{2});

    // A hidden folder's isn't its own: it gets one. A campaign of the author's stays with them.
    const MCModFolders folders("one-facts");
    const std::filesystem::path folder = folders.Author / "Faster";
    WriteFaster(folder, "24.0");
    WriteFile(folder / ".backup" / "mod.json", BytesOf(Alpha));
    const std::array<std::string, 4> saves = {"data/backup/mine.sav", "data/savegame/mine.coop",
                                              "data/savegame/mine.pkk", "data/savegame/mine.sav"};
    std::vector<MCModPackage::MCLeftOut> leftOut;

    for (const std::string& save : saves)
    {
        WriteFile(folder / save, BytesOf("a save"));
        leftOut.push_back({save, "A mod's saved games are never used."});
    }

    const auto packed = MCModPackage::Pack(folder, "1", {}, Game());
    REQUIRE(packed.has_value());
    CHECK(!packed->Facts.empty());
    CHECK(packed->Mod.Facts.Id.starts_with("faster-"));
    CHECK_EQ(packed->Mod.LeftOut, leftOut);
    MCPackedFiles::MCZipIn zip(packed->Zip, 10, {.NotOne = "no", .TooLarge = "no"});
    CHECK(!zip.Look().has_value());
    CHECK_EQ(zip.Names(), (std::vector<std::string>{std::string(Unit), "mod.json"}));
}

TEST_CASE("mods: a Mods folder that's a link to the game's files is left alone")
{
    const MCModFolders folders("mods-link");
    WriteFaster(folders.Author / "Faster", "20.0");
    WriteFile(folders.Install / std::filesystem::path(Picture), BytesOf("1998's picture"));
    const std::filesystem::path mods = folders.Install / "Mods";
    const std::string refusal = "Mods is a link to files of the game. Make it a folder of its own.";
    CHECK(!MCModsFolder::LeadsToGame(folders.Install));

    for (const std::filesystem::path& to : {folders.Install / "data", folders.Install, folders.Scratch.Path()})
    {
        std::error_code error;
        std::filesystem::create_directory_symlink(to, mods, error);

        // Windows makes links only for administrators or in developer mode.
        if (error)
        {
            return;
        }

        CHECK(MCModsFolder::LeadsToGame(folders.Install));
        CHECK_EQ(folders.Refusal(folders.Author / "Faster"), refusal);
        CHECK_EQ(MCModsFolder::Remove(folders.Install, folders.User, "art", Game()).error(), refusal);
        CHECK(std::filesystem::exists(folders.Install / std::filesystem::path(Picture)));
        std::filesystem::remove(mods);
    }

    // The player's own folder for them, on another disk say, is as good as one there.
    const std::filesystem::path elsewhere = folders.Scratch.Path() / "elsewhere";
    std::filesystem::create_directories(elsewhere);
    std::filesystem::create_directory_symlink(elsewhere, mods);
    CHECK(folders.Add(folders.Author / "Faster").has_value());
    CHECK(std::filesystem::exists(elsewhere / "Faster"));
}

TEST_CASE("mods: a mod added is a copy, off, and takes the place of its earlier version alone")
{
    const MCModFolders folders("added");
    const std::filesystem::path folder = folders.Author / "Faster";
    constexpr std::string_view First = R"({"format": 1, "id": "faster", "version": "1"})";
    constexpr std::string_view Second = R"({"format": 1, "id": "faster", "version": "1.1"})";
    WriteFaster(folder, "20.0", First);
    // One of its name was on, and is gone from the folder since.
    folders.SetList({{"Faster", true}, {"Other", true}});
    const auto added = folders.Add(folder / "");
    REQUIRE(added.has_value());
    CHECK(!added->WasThere);
    CHECK(added->At == folders.Install / "Mods" / "Faster");
    CHECK_EQ(folders.List(), (std::vector<MCModsFolder::MCListed>{{"Faster", false}}));
    CHECK(std::filesystem::exists(added->At / std::filesystem::path(Unit)));
    CHECK(std::filesystem::exists(folder / "mod.json"));

    // The same again: nothing changes, on or off.
    folders.SetList({{"Faster", true}});
    const auto same = folders.Add(folder);
    REQUIRE(same.has_value());
    CHECK(same->WasThere);
    CHECK_EQ(folders.List(), (std::vector<MCModsFolder::MCListed>{{"Faster", true}}));

    // Its next version, in a zip of another name: the one before goes to the Trash, and this one is off.
    const std::filesystem::path zip = folders.Author / "Faster 1.1.zip";
    WriteFaster(folder, "24.0", Second);
    WriteFile(zip, MCModPackage::Pack(folder, "1", {}, Game())->Zip);
    const auto next = folders.Add(zip);
    REQUIRE(next.has_value());
    CHECK_EQ(next->Replaced, std::optional("1"s));
    CHECK_EQ(folders.List(), (std::vector<MCModsFolder::MCListed>{{"Faster 1.1.zip", false}}));
    CHECK(folders.IsTrashed("Faster"));

    // Back to the first isn't an update.
    WriteFaster(folder, "20.0", First);
    CHECK_EQ(folders.Refusal(folder), "The game has version 1.1 of it already, a newer one: Faster 1.1.zip."s);

    // Another mod of the same name stays, whatever its letters' case.
    WriteFaster(folders.Author / "other" / "FASTER 1.1.zip", "30.0");
    CHECK_EQ(folders.Refusal(folders.Author / "other" / "FASTER 1.1.zip"),
             "Mods has another Faster 1.1.zip already. Give this one another name."s);
    CHECK_EQ(folders.List().size(), size_t{1});

    // Two copies of it there, and the later one added again: neither goes.
    WriteFaster(folders.Install / "Mods" / "Faster", "20.0", First);
    folders.SetList({{"Faster", false}, {"Faster 1.1.zip", true}});
    const auto later = folders.Add(zip);
    REQUIRE(later.has_value());
    CHECK(later->WasThere);
    CHECK(!later->Replaced.has_value());
    CHECK_EQ(folders.List(), (std::vector<MCModsFolder::MCListed>{{"Faster", false}, {"Faster 1.1.zip", true}}));
    std::filesystem::remove_all(folders.Install / "Mods" / "Faster");

    // Nothing unfinished is left there.
    CHECK_EQ(std::ranges::distance(std::filesystem::directory_iterator(folders.Install / "Mods")), 1);
}

TEST_CASE("mods: a link to a mod adds what it leads to, and a name the disk takes for another's replaces nothing")
{
    const MCModFolders folders("linked");
    WriteFaster(folders.Install / "Mods" / "Faster", "20.0", R"({"format": 1, "id": "faster", "version": "1"})");
    WriteFaster(folders.Author / "work", "24.0", R"({"format": 1, "id": "faster", "version": "2"})");
    const std::filesystem::path link = folders.Author / "Faster";
    std::error_code error;
    std::filesystem::create_directory_symlink(folders.Author / "work", link, error);

    // Windows makes links only for administrators or in developer mode.
    if (!error)
    {
        const auto added = folders.Add(link);
        REQUIRE(added.has_value());
        CHECK_EQ(added->Replaced, std::optional("1"s));
        CHECK(!std::filesystem::is_symlink(added->At));
        CHECK(MCMapPackage::BytesOf(added->At / std::filesystem::path(Unit)) == BytesOf(UnitText("24.0")));
        CHECK(folders.IsTrashed("Faster"));
    }

    const std::filesystem::path mods = folders.Install / "Mods";
    WriteFaster(mods / u8"\u00dcber", "10.0");
    WriteFaster(folders.Author / u8"\u00fcber", "12.0");

    // Most disks of Windows and the Mac do.
    if (std::filesystem::exists(mods / u8"\u00fcber"))
    {
        CHECK_EQ(folders.Refusal(folders.Author / u8"\u00fcber"),
                 "Mods has another \u00fcber already. Give this one another name."s);
        CHECK(MCMapPackage::BytesOf(mods / u8"\u00dcber" / std::filesystem::path(Unit)) == BytesOf(UnitText("10.0")));
    }
}

TEST_CASE("mods: what isn't a mod isn't added, nor a folder that the game is in")
{
    const MCModFolders folders("not-added");
    CHECK_EQ(folders.Refusal(folders.Author / "none"), "There's no such file."s);
    WriteFile(folders.Author / "Notes" / "a.txt", BytesOf("x"));
    CHECK_EQ(folders.Refusal(folders.Author / "Notes"), "It has none of the game's files in it."s);
    WriteFaster(folders.Author / "Faster", "20.0");
    WriteFile(folders.Author / "Faster.mod", MCModPackage::Pack(folders.Author / "Faster", "1", {}, Game())->Zip);
    CHECK_EQ(folders.Refusal(folders.Author / "Faster.mod"), "A mod is a folder or a .zip file."s);
    WriteFaster(folders.Install, "20.0");
    const std::string inIt = "The game's Mods folder is in it. Name the mod's own folder.";
    CHECK_EQ(folders.Refusal(folders.Install), inIt);
    CHECK_EQ(folders.Refusal(folders.Scratch.Path()), inIt);
    CHECK_EQ(folders.Refusal(folders.Install / "."), inIt);
    CHECK(MCModsFolder::In(folders.Install).Mods.empty());
}

TEST_CASE("mods: a mod is taken out by its folder's or zip's name or its own, to the Trash, and nothing else is")
{
    const MCModFolders folders("removed");
    const std::filesystem::path mods = folders.Install / "Mods";
    WriteFaster(mods / "faster", "20.0", R"({"format": 1, "name": "Faster Maxim"})");
    WriteFaster(mods / "slower", "10.0", R"({"format": 1, "name": "Two Alike"})");
    WriteFaster(mods / "slowest", "5.0", R"({"format": 1, "name": "Two Alike"})");
    WriteFile(mods / "broken.zip", BytesOf("x"));
    folders.SetList({{"faster", true}, {"slower", true}});
    const auto remove = [&folders](std::string_view name)
    {
        const auto removed = MCModsFolder::Remove(folders.Install, folders.User, name, Game());
        return removed.has_value() ? removed->Listed.Name : removed.error();
    };

    CHECK_EQ(remove("Two Alike"), "Mods has more than one mod called Two Alike. Give the name of its folder or zip."s);
    // One mod's zip, and what another calls itself.
    WriteFile(mods / "Scout.zip", MCModPackage::Pack(mods / "slower", "1", {}, Game())->Zip);
    WriteFaster(mods / "other", "7.0", R"({"format": 1, "name": "Scout"})");
    CHECK_EQ(remove("Scout"), "Mods has more than one mod called Scout. Give the name of its folder or zip."s);
    CHECK_EQ(remove("scout.zip"), "Scout.zip"s);
    CHECK_EQ(remove("Scout"), "other"s);
    CHECK_EQ(remove("../player"), "No mod called ../player is added."s);
    CHECK_EQ(remove(""), "No mod called  is added."s);
    CHECK_EQ(remove("faster maxim"), "faster"s);
    CHECK_EQ(MCModsFolder::Read(folders.User), (std::vector<MCModsFolder::MCListed>{{"slower", true}}));
    // One that can't be read, without its .zip.
    CHECK_EQ(remove("Broken"), "broken.zip"s);
    CHECK_EQ(remove("SLOWEST"), "slowest"s);
    CHECK(folders.IsTrashed("faster"));
    CHECK(folders.IsTrashed("broken.zip"));
    CHECK_EQ(folders.List(), (std::vector<MCModsFolder::MCListed>{{"slower", true}}));
}

TEST_CASE("mods: a mod's fingerprint is what it changes, whatever it's called, and a save's own mods have it too")
{
    const MCModRead mod = ReadOf(Unit, UnitText("24.0"), "Faster");
    const std::string print = MCModChanges::Fingerprint(mod);
    CHECK_EQ(print.size(), MCModChanges::FingerprintDigits);
    CHECK(std::ranges::all_of(print, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }));
    CHECK_EQ(MCModChanges::Fingerprint(ReadOf(Unit, UnitText("24.0"), "Another name")), print);
    CHECK(MCModChanges::Fingerprint(ReadOf(Unit, UnitText("25.0"), "Faster")) != print);
    // A value gone isn't one that's empty.
    MCModRead changed = mod;
    changed.Changes.front().Now.reset();
    const std::string gone = MCModChanges::Fingerprint(changed);
    changed.Changes.front().Now = "";
    CHECK(MCModChanges::Fingerprint(changed) != gone);
    const auto saved = MCModsSave::Unpacked(MCModsSave::Packed(std::span(&mod, 1)));
    REQUIRE(saved.has_value());
    REQUIRE_EQ(saved->size(), size_t{1});
    CHECK_EQ(MCModChanges::Fingerprint(saved->front()), print);
}

TEST_CASE("tool: --mods reads each mod in the folder it names and makes it again as its author made it")
{
    const std::optional<std::string_view> folder = MCTest::Option("mods");
    const std::optional<std::string_view> game = MCTest::Option("game");

    if (!folder.has_value() || !game.has_value())
    {
        return;
    }

    const std::expected<MCModBase, std::string> base = MCModBase::Open(MCFileSystem::FromUtf8(*game));
    REQUIRE(base.has_value());

    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator(MCFileSystem::FromUtf8(*folder)))
    {
        const std::expected<MCMod, std::string> mod = MCModPackage::Read(entry.path(), *base);

        if (!mod.has_value())
        {
            FAIL_CHECK(std::format("{}: {}", MCFileSystem::ToUtf8(entry.path().filename()), mod.error()));
            continue;
        }

        CHECK(!MCModChanges::Read(*mod, *base).Changes.empty());
        CHECK(LeftAfter(*mod, *base).empty());
    }
}
