#include "stdafx.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "TestGame.h"
#include "lib/MCFitText.h"
#include "logistics/MCModsFolder.h"
#include "logistics/MCModsSave.h"
#include "logistics/MCModsWords.h"
#include "logistics/MCPackedFiles.h"
#include "platform/MCFileSystem.h"

#include <fstream>

// Port-only (Redux HD; the workspace's SPEC-mods.md, "Single player"): the Mods folder and the player's list of it
// (logistics/MCModsFolder.h), a save's own mods and a save fitted to others (logistics/MCModsSave.h), and a mod's page in
// words (logistics/MCModsWords.h), on the game's own data with made-up changes.

namespace
{
    using namespace std::string_literals;
    using Files = std::map<std::string, std::vector<uint8_t>, std::less<>>;
    using Packets = std::vector<std::vector<uint8_t>>;

    constexpr std::string_view Group = "mc_mods_tests";
    constexpr std::string_view Carrier = "data/missions/profiles/pv20400.fit";
    constexpr std::string_view Start = "data/savegame/start0.pkk";
    constexpr size_t MachineGun = 105;
    constexpr size_t PriceField = 7;
    constexpr uint64_t MostBytes = 16ull << 20;

    std::vector<uint8_t> BytesOf(std::string_view text)
    {
        return {text.begin(), text.end()};
    }

    std::string TextOf(const std::vector<uint8_t>& bytes)
    {
        return {bytes.begin(), bytes.end()};
    }

    const MCModBase& Game()
    {
        static const std::expected<MCModBase, std::string> game =
            MCModBase::Open(MCFileSystem::FromUtf8(MCTest::Option("game").value_or(".")));
        REQUIRE(game.has_value());
        return *game;
    }

    std::string GameText(std::string_view path)
    {
        const std::optional<std::vector<uint8_t>> file = Game().Read(path);
        CHECK(file.has_value());
        return TextOf(file.value_or(std::vector<uint8_t>()));
    }

    /// <summary>The carrier as a mod makes it: faster, lighter, with other armor.</summary>
    std::string FastCarrier()
    {
        MCFitText unit(GameText(Carrier));
        unit.Set("General", "st", "Name", "\"Maxim\"");
        unit.Set("General", "f", "CurTonnage", "50");
        unit.Set("Engine", "uc", "MaxMoveSpeed", "24");
        unit.Set("Front", "uc", "MaxArmorPoints", "30");
        unit.Set("Left", "uc", "MaxArmorPoints", "10");
        return unit.Text();
    }

    MCModRead ReadOf(const Files& files, std::string name = "A mod")
    {
        return MCModChanges::Read(MCModPackage::MCMod{.Facts = {.Name = std::move(name)}, .Files = files}, Game());
    }

    MCModBase With(const MCModRead& mod)
    {
        return Game().With(MCModChanges::Join(std::span(&mod, 1), Game()).Files);
    }

    std::vector<std::string> PathsOf(const MCModRead& mod)
    {
        std::vector<std::string> paths;
        std::ranges::copy(MCModChanges::Join(std::span(&mod, 1), Game()).Files | std::views::keys,
                          std::back_inserter(paths));
        return paths;
    }

    /// <summary>A campaign's save with <paramref name="unit"/> among its units: the start's, as a save's packets are.</summary>
    Packets SaveWith(std::string_view unit)
    {
        Packets packets = MCPackedFiles::PacketsIn(*Game().Read(Start), MostBytes).value_or(Packets());
        REQUIRE(packets.size() > size_t{2});
        packets.insert(packets.end() - 1, BytesOf(unit));
        return packets;
    }

    /// <summary>The first part of the game's that shoots.</summary>
    size_t FirstWeapon()
    {
        const MCModParts parts(GameText(MCModParts::Path));

        for (size_t part = 0; part < parts.Count(); part++)
        {
            const std::vector<std::string> fields = parts.Fields(part);
            constexpr size_t Form = 3;

            if (parts.IsUsed(part) && fields.size() > Form &&
                std::ranges::contains(MCModParts::ColumnsOf(fields[Form]), std::string_view("effect"),
                                      &MCModParts::MCColumn::Name))
            {
                return part;
            }
        }

        return 0;
    }

    void WriteFile(const std::filesystem::path& path, std::string_view text)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }
}

TEST_CASE("mods: a save's mods are read as they were written, and damaged ones refused")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCModRead mod = ReadOf({{std::string(Carrier), BytesOf(FastCarrier())},
                            {"data/missions/warriors/pcrewe.abl", BytesOf("module x;\nendmodule.\n")},
                            {"data/art/logart/lspilc60.tga", BytesOf("a picture")}});
    mod.Facts.Version = "1.2";
    mod.Facts.Authors = {"Someone", "Another"};
    const std::vector<uint8_t> packed = MCModsSave::Packed(std::span(&mod, 1));
    std::expected<std::vector<MCModRead>, std::string> read = MCModsSave::Unpacked(packed);
    REQUIRE(read.has_value());
    REQUIRE_EQ(read->size(), size_t{1});
    CHECK(read->front().Facts == mod.Facts);
    CHECK(read->front().Changes == mod.Changes);
    CHECK_EQ(MCModsSave::PrintOf(*read), MCModsSave::PrintOf(std::span(&mod, 1)));
    CHECK(MCModsSave::PrintOf({}).empty());

    // Its script plays, so it's carried; its picture is the mod's to give.
    CHECK_EQ(read->front().Files.size(), size_t{1});
    CHECK(MCModsSave::Complete(*read, std::span(&mod, 1)).empty());
    CHECK_EQ(read->front().Files.size(), size_t{2});

    // With the mod gone, the game's own picture shows.
    read = MCModsSave::Unpacked(packed);
    CHECK(MCModsSave::Complete(*read, {}).empty());
    CHECK_EQ(read->front().Changes.size(), mod.Changes.size() - 1);

    // A script it doesn't carry, the mod gone: told, and what's left still makes its files.
    std::vector<MCModRead> bare = *MCModsSave::Unpacked(packed);
    bare.front().Files.clear();
    CHECK_EQ(MCModsSave::Complete(bare, {}), std::vector<std::string>{mod.Facts.Name});
    CHECK_EQ(MCModChanges::Join(bare, Game()).Files.size(), size_t{1});

    for (size_t size = 0; size < packed.size(); size += 7)
    {
        CHECK(!MCModsSave::Unpacked(std::span(packed).first(size)).has_value());
    }

    // Read back through a mod's own checks, a save's mods make the files they made.
    CHECK(MCModChanges::JoinChecked(std::span(&mod, 1), Game()).Files ==
          MCModChanges::Join(std::span(&mod, 1), Game()).Files);

    // Changes no mod's reading makes: each would read or write outside the game's lists as they're joined.
    const std::string parts(MCModParts::Path);
    const std::array<MCModChange, 9> hostile = {{
        {.Kind = MCModKind::Part, .Path = parts, .Item = "162", .Now = "162,Gun"},
        {.Kind = MCModKind::Part, .Path = parts, .Item = "-1", .Now = MCModParts(GameText(parts)).Row(1)},
        {.Kind = MCModKind::PartValue, .Path = parts, .Item = "1", .Name = "price", .Now = "5,6"},
        {.Kind = MCModKind::Entry, .Path = std::string(Carrier), .Item = "General", .Name = "Name", .Type = "st"},
        {.Kind = MCModKind::Sold, .Path = parts, .Item = "Mech:x"},
        {.Kind = MCModKind::Order, .Path = "data/objects/objsort.rsp", .Item = "2000000000", .Now = "1"},
        {.Kind = MCModKind::Order, .Path = "data/objects/objsort.rsp", .Item = "-5", .Now = "1"},
        {.Kind = MCModKind::Points, .Path = std::string(Carrier), .Now = "1"},
        {.Kind = MCModKind::File, .Path = "data/art/con.tga", .Now = "00"},
    }};

    for (const MCModChange& change : hostile)
    {
        MCModRead bad = mod;
        bad.Changes.push_back(change);
        CHECK(!MCModsSave::Unpacked(MCModsSave::Packed(std::span(&bad, 1))).has_value());
    }

    // What a mod may change to, though it's no plain number or line: no place in the order list, and a list over two lines.
    MCModRead plain = mod;
    const std::string order = GameText("data/objects/objsort.rsp");
    size_t placed = 0;

    for (size_t at = 0; order.compare(at, 2, "-1") == 0; placed++)
    {
        at = order.find('\n', at) + 1;
        REQUIRE(at != 0);
    }

    plain.Changes.push_back({.Kind = MCModKind::Order,
                             .Path = "data/objects/objsort.rsp",
                             .Item = std::to_string(placed),
                             .Was = "0",
                             .Now = "-1"});
    plain.Changes.push_back({.Kind = MCModKind::Entry,
                             .Path = "data/missions/gamesys.fit",
                             .Item = "Warrior",
                             .Name = "SkillWeightings",
                             .Type = "f[4]",
                             .Was = "1 1 1 1",
                             .Now = "1 1\n1 2"});
    CHECK(MCModsSave::Unpacked(MCModsSave::Packed(std::span(&plain, 1))).has_value());
    CHECK(TextOf(MCModChanges::Join(std::span(&plain, 1), Game()).Files.at("data/objects/objsort.rsp")) != order);
    CHECK(MCModChanges::JoinChecked(std::span(&plain, 1), Game()).Files ==
          MCModChanges::Join(std::span(&plain, 1), Game()).Files);

    // A list's count, which the game reads from what's listed, is never a change of its own.
    MCModRead counted = mod;
    counted.Changes.push_back({.Kind = MCModKind::Entry,
                               .Path = "data/missions/ispur.fit",
                               .Item = "Header",
                               .Name = "NumMechs",
                               .Type = "l",
                               .Now = "100000"});
    CHECK(!TextOf(MCModChanges::JoinChecked(std::span(&counted, 1), Game()).Files["data/missions/ispur.fit"])
               .contains("100000"));

    // New values stand in the mod's order however often they're read: the game finds the first whose name starts alike.
    MCModRead ordered = ReadOf({{"data/missions/gamesys.fit", [&]
                                 {
                                     MCFitText system(GameText("data/missions/gamesys.fit"));
                                     system.Set("Warrior", "f[4]", "SkillWeightings", "0 0 0 1");
                                     system.Set("Warrior", "f[4]", "SkillWeightingsOld", "1 0 0 0");
                                     return BytesOf(system.Text());
                                 }()}});
    REQUIRE_EQ(ordered.Changes.size(), size_t{2});
    const std::string once =
        TextOf(MCModChanges::Join(std::span(&ordered, 1), Game()).Files.at("data/missions/gamesys.fit"));
    CHECK(once.find("SkillWeightingsOld") < once.find("SkillWeightings "));
    CHECK_EQ(TextOf(MCModChanges::JoinChecked(std::span(&ordered, 1), Game()).Files.at("data/missions/gamesys.fit")),
             once);

    // A block whose name ends early would never be found again.
    ordered.Changes.front().Item = "War]rior";
    CHECK(!MCModsSave::Unpacked(MCModsSave::Packed(std::span(&ordered, 1))).has_value());

    // But not a second entry behind the first.
    plain.Changes.back().Now = "1 1 1 1\n[Other]\nl Number = 5";
    CHECK(!MCModsSave::Unpacked(MCModsSave::Packed(std::span(&plain, 1))).has_value());

    // A value past what the game takes, in a shape it could have: the game's own is used.
    MCModRead wild = mod;
    const std::vector<std::string> laser = MCModParts(GameText(parts)).Fields(FirstWeapon());
    wild.Changes.push_back({.Kind = MCModKind::PartValue,
                            .Path = parts,
                            .Item = laser.front(),
                            .Name = "effect",
                            .Was = "1",
                            .Now = "9999"});
    REQUIRE(MCModsSave::Unpacked(MCModsSave::Packed(std::span(&wild, 1))).has_value());
    CHECK(!MCModChanges::JoinChecked(std::span(&wild, 1), Game()).Files.contains(parts));

    mod.Changes.front().Path = "data/../../elsewhere.fit";
    CHECK(!MCModsSave::Unpacked(MCModsSave::Packed(std::span(&mod, 1))).has_value());
}

TEST_CASE("mods: a unit owned takes a mod's values as its save opens with it, and the game's again without it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCModRead mod = ReadOf({{std::string(Carrier), BytesOf(FastCarrier())}});
    const MCModBase modded = With(mod);
    MCFitText own(GameText(Carrier));
    // Hit in front, whole at its sides, with a gun its player fitted.
    own.Set("Front", "uc", "CurArmorPoints", "11");
    own.Set("General", "l", "Morale", "7");
    const Packets save = SaveWith(own.Text());
    const size_t unit = save.size() - 2;
    const MCModsSave::MCFitted with = MCModsSave::FitTo(save, Game(), modded, PathsOf(mod));
    REQUIRE_EQ(with.Packets.size(), save.size());
    const MCFitText fitted(TextOf(with.Packets[unit]));
    CHECK_EQ(fitted.Value("General", "Name").value_or(""), "Maxim"s);
    CHECK_EQ(fitted.Number("Engine", "MaxMoveSpeed").value_or(0), 24.0);
    CHECK_EQ(fitted.Number("Front", "MaxArmorPoints").value_or(0), 30.0);
    CHECK_EQ(fitted.Number("Front", "CurArmorPoints").value_or(0), 11.0);
    CHECK_EQ(fitted.Number("Left", "MaxArmorPoints").value_or(0), 10.0);
    CHECK_EQ(fitted.Number("Left", "CurArmorPoints").value_or(0), 10.0);
    CHECK_EQ(fitted.Number("General", "Morale").value_or(0), 7.0);
    // What isn't the carrier is as it was, the shop too.
    CHECK(std::ranges::equal(std::span(save).first(unit), std::span(with.Packets).first(unit)));
    CHECK(save.back() == with.Packets.back());

    const MCModsSave::MCFitted back = MCModsSave::FitTo(with.Packets, modded, Game(), PathsOf(mod));
    const MCFitText again(TextOf(back.Packets[unit]));

    for (const MCFitEntry& entry : own.Entries())
    {
        CHECK(MCModChanges::SaysSame(again.Value(entry.Block, entry.Name).value_or("none"),
                                     own.Value(entry.Block, entry.Name).value_or("")));
    }
}

TEST_CASE("mods: a campaign's shop gets what a mod sells the first time it's played with it, and loses it without")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    Packets start = MCPackedFiles::PacketsIn(*Game().Read(Start), MostBytes).value_or(Packets());
    MCFitText shop(TextOf(start.back()));
    const auto count = static_cast<int32_t>(shop.Number("Header", "NumComponants").value_or(0));
    shop.Set("Header", "l", "NumComponants", std::format("{}", count + 1));
    shop.Add(std::format("\n[Componant{}]\nuc ComponantID={}\nl NumAvailable=99\n", count, MachineGun));
    start.back() = BytesOf(shop.Text());
    const MCModRead mod = ReadOf({{std::string(Start), MCPackedFiles::PacketFileOf(start)}});
    CHECK_EQ(mod.Changes.size(), size_t{1});
    const MCModBase modded = With(mod);
    const Packets save = SaveWith(GameText(Carrier));
    const auto sells = [](const Packets& packets)
    {
        const MCFitText fit(TextOf(packets.back()));
        const auto parts = static_cast<int32_t>(fit.Number("Header", "NumComponants").value_or(0));
        return std::ranges::count_if(
            std::views::iota(0, parts),
            [&](int32_t part) { return fit.Number(std::format("Componant{}", part), "ComponantID") == MachineGun; });
    };

    REQUIRE_EQ(sells(save), 0);
    const MCModsSave::MCFitted with = MCModsSave::FitTo(save, Game(), modded, PathsOf(mod));
    CHECK_EQ(sells(with.Packets), 1);
    CHECK(TextOf(with.Packets.back()).contains("NumAvailable=99"));
    // Opened with it again, nothing more comes: what's between the two data is nothing.
    CHECK_EQ(sells(MCModsSave::FitTo(with.Packets, modded, modded, PathsOf(mod)).Packets), 1);
    CHECK_EQ(sells(MCModsSave::FitTo(with.Packets, modded, Game(), PathsOf(mod)).Packets), 0);
}

TEST_CASE("mods: a campaign on ALL gets back what a mod left out of the other side's list")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Clan = "data/missions/clanpur.fit";
    MCFitText list(GameText(Clan));
    list.Set("Header", "l", "NumComponants", "0");
    const MCModRead mod = ReadOf({{std::string(Clan), BytesOf(list.Text())}});
    const MCModBase modded = With(mod);
    const auto parts = [](const Packets& packets)
    { return MCFitText(TextOf(packets.back())).Number("Header", "NumComponants").value_or(0); };
    Packets save = SaveWith(GameText(Carrier));
    const double own = parts(save);
    CHECK_EQ(parts(MCModsSave::FitTo(save, modded, Game(), PathsOf(mod)).Packets), own);

    MCFitText settings(TextOf(save.front()));
    settings.Set("General", "l", "AllTech", "1");
    save.front() = BytesOf(settings.Text());
    const MCModsSave::MCFitted back = MCModsSave::FitTo(save, modded, Game(), PathsOf(mod));
    CHECK(parts(back.Packets) > own);
    CHECK_EQ(parts(MCModsSave::FitTo(back.Packets, Game(), modded, PathsOf(mod)).Packets), own);
}

TEST_CASE("mods: what a mod sold is off sale once its file is gone, and nothing of the game's own")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // Nothing changed: each of the game's shops keeps all it sells.
    for (const std::string_view start : {Start, std::string_view("data/savegame/xstart0.pkk")})
    {
        const Packets own = MCPackedFiles::PacketsIn(*Game().Read(start), MostBytes).value_or(Packets());
        CHECK(MCModsSave::FitTo(own, Game(), Game(), {}).Packets == own);
    }

    Packets save = SaveWith(GameText(Carrier));
    MCFitText shop(TextOf(save.back()));
    const auto mechs = static_cast<int32_t>(shop.Number("Header", "NumMechs").value_or(0));
    REQUIRE(mechs > 0);
    shop.Set("Mech0", "st", "TypeWFile", "\"modw\"");
    shop.Set("Mech0", "l", "TypeWAvailable", "1");
    shop.Set("Header", "l", "NumMechs", std::format("{}", mechs + 1));
    shop.Add(std::format("\n[Mech{}]\nst TypeAFile=\"moda\"\nl TypeAAvailable=1\n", mechs));
    save.back() = BytesOf(shop.Text());
    const std::array<std::string, 2> gone = {"data/missions/profiles/moda.fit", "data/missions/profiles/modw.fit"};
    const MCFitText fitted(TextOf(MCModsSave::FitTo(save, Game(), Game(), gone).Packets.back()));
    CHECK_EQ(fitted.Number("Header", "NumMechs").value_or(0), static_cast<double>(mechs));
    CHECK(!fitted.Text().contains("moda"));
    CHECK(!fitted.Text().contains("modw"));
    CHECK_EQ(fitted.Number("Mech0", "TypeWAvailable").value_or(1), 0.0);
}

TEST_CASE("mods: a part only a mod has is taken out without it and paid back")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr size_t NewPart = 162;
    constexpr int64_t Price = 2150;
    MCModParts parts(GameText(MCModParts::Path));
    REQUIRE(!parts.IsUsed(NewPart));
    parts.SetRow(NewPart, parts.Row(MachineGun));
    parts.SetField(NewPart, 0, std::to_string(NewPart));
    parts.SetField(NewPart, 1, "Chaingun");
    parts.SetField(NewPart, PriceField, std::to_string(Price));
    const MCModRead mod = ReadOf({{std::string(MCModParts::Path), BytesOf(parts.Text())}});
    REQUIRE_EQ(mod.Changes.size(), size_t{1});
    const MCModBase modded = With(mod);

    // A 'Mech whose first weapon is the part, among others.
    MCFitText mech(GameText("data/missions/profiles/pm100100.fit"));
    const auto others = static_cast<int32_t>(mech.Number("InventoryInfo", "NumOther").value_or(0));
    const auto weapons = static_cast<int32_t>(mech.Number("InventoryInfo", "NumWeapons").value_or(0));
    REQUIRE(weapons > 1);
    const std::string after = mech.Value(std::format("Item:{}", others + 1), "MasterID").value_or("none");
    mech.Set(std::format("Item:{}", others), "uc", "MasterID", std::to_string(NewPart));
    Packets save = SaveWith(mech.Text());
    const size_t unit = save.size() - 2;

    // And two more in the company's stores.
    MCFitText company(TextOf(save.front()));
    const auto spares = static_cast<int32_t>(company.Number("Components", "NumComponents").value_or(0));
    const double points = company.Number("ResourcePoints", "numPoints").value_or(0);
    company.Set("Components", "ul", "NumComponents", std::format("{}", spares + 1));
    company.Add(std::format("\n[Componant{}]\nuc ComponantId={}\nl NumAvailable=2\n", spares, NewPart));
    save.front() = BytesOf(company.Text());

    const MCModsSave::MCFitted without = MCModsSave::FitTo(save, modded, Game(), PathsOf(mod));
    CHECK_EQ(without.TakenOut, std::vector<std::string>{"Chaingun"});
    CHECK_EQ(without.PaidBack, 3 * Price);
    const MCFitText left(TextOf(without.Packets.front()));
    CHECK_EQ(left.Number("ResourcePoints", "numPoints").value_or(0), points + 3 * Price);
    CHECK_EQ(left.Number("Components", "NumComponents").value_or(0), spares);

    // The 'Mech's things are numbered through again, and its places point at the same ones.
    const MCFitText fitted(TextOf(without.Packets[unit]));
    CHECK_EQ(fitted.Number("InventoryInfo", "NumWeapons").value_or(0), weapons - 1);
    CHECK_EQ(fitted.Value(std::format("Item:{}", others), "MasterID").value_or(""), after);
    size_t held = 0;

    for (const MCFitEntry& entry : fitted.Entries())
    {
        if (entry.Name.starts_with("Component:"))
        {
            const double was = mech.Number(entry.Block, entry.Name).value_or(-1);
            const double now = fitted.Number(entry.Block, entry.Name).value_or(-1);
            const bool isEmpty = was == 255 || was == others;
            CHECK_EQ(now, isEmpty ? 255 : was > others ? was - 1 : was);
            held += isEmpty ? 0 : 1;
        }
    }

    CHECK(held > size_t{0});
}

TEST_CASE("mods: the folder is the list, what's new at its foot and off")
{
    const MCScratchFolder scratch(Group, "folder");
    const std::filesystem::path root = scratch.Path();
    CHECK(MCModsFolder::In(root).Mods.empty());
    CHECK(MCModsFolder::Read(root).empty());
    WriteFile(root / "Mods" / "Machine Guns" / "MISC.FST", "x");
    WriteFile(root / "Mods" / "faster.ZIP", "x");
    WriteFile(root / "Mods" / "START0.PKK", "x");
    WriteFile(root / "Mods" / ".DS_Store", "x");
    const MCModsFolder::MCHeld held = MCModsFolder::In(root);
    CHECK_EQ(held.Mods, (std::vector<std::string>{"faster.ZIP", "Machine Guns"}));
    CHECK_EQ(held.Loose, std::vector<std::string>{"START0.PKK"});

    const std::vector<MCModsFolder::MCListed> list = {{"Gone", true}, {"Machine Guns", true}};
    CHECK(MCModsFolder::Write(root, list));
    CHECK(MCModsFolder::Read(root) == list);
    CHECK(MCModsFolder::Ordered(list, held.Mods) ==
          (std::vector<MCModsFolder::MCListed>{{"Machine Guns", true}, {"faster.ZIP", false}}));

    // A file of it changed: another stamp, so it's read again.
    const std::string stamp = MCModsFolder::StampOf(root / "Mods" / "Machine Guns");
    CHECK_EQ(MCModsFolder::StampOf(root / "Mods" / "Machine Guns"), stamp);
    WriteFile(root / "Mods" / "Machine Guns" / "MISC.FST", "xy");
    CHECK(MCModsFolder::StampOf(root / "Mods" / "Machine Guns") != stamp);

    WriteFile(root / "mods.json", "{\"mods\": [1, {\"name\": 2}, {\"on\": true}, {\"name\": \"A\", \"on\": 3}, "
                                  "{\"name\": \"..\"}, {\"name\": \"B/C\"}]}");
    CHECK(MCModsFolder::Read(root) == (std::vector<MCModsFolder::MCListed>{{"A", false}}));
}

TEST_CASE("mods: what the mods make is written once, and what isn't used any more is cleared away")
{
    const MCScratchFolder scratch(Group, "unpacked");
    const std::filesystem::path root = scratch.Path();
    const Files files = {{"data/objects/compbas.csv", BytesOf("parts")}, {"data/sound/a.wav", BytesOf("sound")}};
    const auto laid = MCModsFolder::Unpack(root, files);
    REQUIRE(laid.has_value());
    REQUIRE_EQ(laid->size(), size_t{2});
    const std::filesystem::path parts = laid->at("data\\objects\\compbas.csv");
    std::ifstream in(parts, std::ios::binary);
    CHECK_EQ(std::string(std::istreambuf_iterator<char>(in), {}), "parts"s);
    // Windows removes no file that's open.
    in.close();
    const auto written = std::filesystem::last_write_time(parts);
    CHECK(MCModsFolder::Unpack(root, files) == laid);
    CHECK(std::filesystem::last_write_time(parts) == written);

    // A file of it lost: made again.
    std::filesystem::remove(parts);
    CHECK(MCModsFolder::Unpack(root, files) == laid);
    CHECK(std::filesystem::exists(parts));

    // Unused for weeks, it goes when others are written.
    const std::filesystem::path folder =
        root / "Unpacked mods" / *parts.lexically_relative(root / "Unpacked mods").begin();
    // Nothing else there does: it may be the player's own.
    const std::filesystem::path theirs = root / "Unpacked mods" / "My mods";
    std::filesystem::create_directories(theirs);

    for (const std::filesystem::path& old : {folder, theirs})
    {
        std::filesystem::last_write_time(old,
                                         std::filesystem::file_time_type::clock::now() - std::chrono::hours(24 * 30));
    }

    CHECK(MCModsFolder::Unpack(root, {{"data/objects/compbas.csv", BytesOf("others")}}).has_value());
    CHECK(!std::filesystem::exists(folder));
    CHECK(std::filesystem::exists(theirs));
    CHECK(MCModsFolder::Unpack(root, {})->empty());
}

TEST_CASE("mods: a mod's page says what it changes in the player's words")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCModParts parts(GameText(MCModParts::Path));
    const std::string gun = parts.NameOf(MachineGun);
    parts.SetField(MachineGun, PriceField, "2150");
    parts.SetField(MachineGun, 1, "Big Gun");
    const MCModRead mod = ReadOf({{std::string(Carrier), BytesOf(FastCarrier())},
                                  {std::string(MCModParts::Path), BytesOf(parts.Text())},
                                  {"data/art/logart/lspilc60.tga", BytesOf("a picture")}});
    const MCModsWords words(Game());
    CHECK_EQ(words.LineOf(mod), "1 weapon, 1 vehicle"s);
    const std::vector<MCModsRow> page = words.PageOf(mod);
    CHECK(std::ranges::contains(page, MCModsRow{.Group = "Weapons", .Columns = true}));
    CHECK(std::ranges::contains(page, MCModsRow{.Item = gun, .What = "Price", .Was = "0", .Now = "2,150"}));
    CHECK(std::ranges::contains(page, MCModsRow{.Group = "Vehicles"}));
    CHECK(std::ranges::contains(
        page, MCModsRow{.Item = "Elem. Carrier", .What = "Name", .Was = "Elem. Carrier", .Now = "Maxim"}));
    CHECK(std::ranges::contains(page, MCModsRow{.What = "Speed", .Was = "15", .Now = "24"}));
    CHECK(std::ranges::contains(page, MCModsRow{.What = "Left armor", .Was = "20", .Now = "10"}));
    CHECK(std::ranges::contains(page, MCModsRow{.Text = "1 part name and 1 picture."}));
    const std::array clashes = {
        MCModClash{.Kind = MCModKind::PartValue, .Item = std::to_string(MachineGun), .Names = {"price"}},
        MCModClash{.Kind = MCModKind::Entry, .Path = std::string(Carrier), .Item = "Engine"}};
    CHECK_EQ(words.ThingsOf(clashes, std::span(&mod, 1)), std::format("the {} and Elem. Carrier", gun));
}

TEST_CASE("tool: --mods-pages prints the page of each mod in the folder it names")
{
    const std::optional<std::string_view> named = MCTest::Option("mods-pages");

    if (!named.has_value())
    {
        return;
    }

    const std::filesystem::path folder = MCFileSystem::FromUtf8(*named);

    const MCModsWords words(Game());

    for (const std::string& name : MCModsFolder::In(folder).Mods)
    {
        const auto start = std::chrono::steady_clock::now();
        std::expected<MCModPackage::MCMod, std::string> mod =
            MCModPackage::Read(folder / "Mods" / MCFileSystem::FromUtf8(name), Game());
        REQUIRE(mod.has_value());
        const MCModRead read = MCModChanges::Read(std::move(*mod), Game());
        const std::vector<uint8_t> packed = MCModsSave::Packed(std::span(&read, 1));
        std::printf("== %s: %s\n   (%.0f ms, %zu bytes in a save)\n", name.c_str(), words.LineOf(read).c_str(),
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(),
                    packed.size());

        for (const MCModsRow& row : words.PageOf(read))
        {
            std::printf("%s\n",
                        !row.Group.empty() ? ("[" + row.Group + "]").c_str()
                        : !row.Text.empty()
                            ? row.Text.c_str()
                            : std::format("  {:22}{:16}{:>16}{:>16}", row.Item, row.What, row.Was, row.Now).c_str());
        }
    }
}

TEST_CASE("tool: --mod-in-save says whether a mod's changes come back from a save as they went in")
{
    const std::optional<std::string_view> path = MCTest::Option("mod-in-save");

    if (!path.has_value())
    {
        return;
    }

    std::expected<MCModPackage::MCMod, std::string> mod = MCModPackage::Read(MCFileSystem::FromUtf8(*path), Game());
    REQUIRE(mod.has_value());
    const MCModRead read = MCModChanges::Read(std::move(*mod), Game());
    std::expected<std::vector<MCModRead>, std::string> back =
        MCModsSave::Unpacked(MCModsSave::Packed(std::span(&read, 1)));
    REQUIRE(back.has_value());
    CHECK(back->front().Changes == read.Changes);
    CHECK(MCModsSave::Complete(*back, std::span(&read, 1)).empty());
    const MCModJoined joined = MCModChanges::Join(std::span(&read, 1), Game());
    const MCModJoined checked = MCModChanges::JoinChecked(*back, Game());
    CHECK_EQ(checked.Files.size(), joined.Files.size());

    for (const auto& [file, bytes] : joined.Files)
    {
        const auto same = checked.Files.find(file);
        CHECK_EQ(file + (same != checked.Files.end() && same->second == bytes ? "" : " differs"), file);
    }
}
