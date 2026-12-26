// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a unit's own equipment (mission/MCUnitEquipment.h) and a
// solo mission's starting force and shop in the game's files (mission/MCMissionForce.h), on the game's own.
#include "stdafx.h"
#include "MCTest.h"

#include "TestGame.h"
#include "lib/MCFile.h"
#include "lib/MCFitText.h"
#include "mission/MCMissionForce.h"
#include "mission/MCUnitEquipment.h"
#include "object/MCMasterComponent.h"

#include <algorithm>
#include <expected>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace
{
    std::string TextOf(const std::string& path)
    {
        MCFile file;
        REQUIRE_EQ(file.Open(path), 0);
        std::string text(file.FileSize(), '\0');
        REQUIRE_EQ(file.Read(std::span(reinterpret_cast<uint8_t*>(text.data()), text.size())),
                   static_cast<int32_t>(text.size()));
        return text;
    }

    std::string ProfileText(std::string_view name)
    {
        return TextOf(std::format("data\\missions\\profiles\\{}.fit", name));
    }

    /// <summary>The game's parts, as the map editor reads them.</summary>
    const std::vector<MCMasterComponent>& Parts()
    {
        static const std::vector<MCMasterComponent> parts = MCMasterComponentsOf(TextOf("data\\objects\\compbas.csv"));
        return parts;
    }

    /// <summary>The mistakes of a unit of <paramref name="profile"/> with <paramref name="equipment"/>, a line each.</summary>
    std::string MistakesOf(std::string_view profile, const std::vector<MCNamedCount>& equipment)
    {
        std::string mistakes;

        for (const MCEquipmentMistake& mistake : MCEquipUnit(ProfileText(profile), equipment, Parts()).Mistakes)
        {
            mistakes += std::format("{}{}: {}", mistakes.empty() ? "" : "\n", mistake.Part, mistake.What);
        }

        return mistakes;
    }

    /// <summary>"C ER PPC 2, Laser 1": a unit's equipment by its profile.</summary>
    std::string EquipmentText(std::string_view profile)
    {
        std::string text;

        for (const MCNamedCount& part : MCEquipmentOf(profile, Parts()))
        {
            text += std::format("{}{} {}", text.empty() ? "" : ", ", part.Name, part.Count);
        }

        return text;
    }

    /// <summary>The profiles of the game's 'Mechs, by the shops that sell them, and of its vehicles.</summary>
    std::vector<std::string> SoldProfiles()
    {
        std::vector<std::string> profiles;

        for (const char* shop : {"teditor\\issolo.pur", "teditor\\clansolo.pur"})
        {
            const MCShopFile sold = MCShopOf(TextOf(shop));

            for (const MCShopFile::MCMech& mech : sold.Mechs)
            {
                std::ranges::transform(mech, std::back_inserter(profiles), &MCProfileCount::Profile);
            }

            std::ranges::transform(sold.Vehicles, std::back_inserter(profiles), &MCProfileCount::Profile);
        }

        return profiles;
    }
}

TEST_CASE("equipment: every unit the shops sell may keep what it comes with, and weighs what the 'MECH BAY says")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const std::vector<std::string> profiles = SoldProfiles();
    CHECK(profiles.size() > 60);

    for (const std::string& name : profiles)
    {
        const std::string profile = ProfileText(name);
        const MCEquippedUnit same = MCEquipUnit(profile, MCEquipmentOf(profile, Parts()), Parts());
        CHECK_EQ(std::format("{} {}", name, same.Mistakes.size()), std::format("{} 0", name));
        // Its variant's own profile does.
        CHECK(!same.Profile.has_value());

        // Emptied of its weapons and given them again, it's the same unit, unless it's too heavy as it comes.
        const MCEquippedUnit bare = MCEquipUnit(profile, {}, Parts());
        CHECK_EQ(bare.Mistakes.size(), size_t{0});

        if (same.FreeTons >= 0 && bare.Profile.has_value())
        {
            const MCEquippedUnit again = MCEquipUnit(*bare.Profile, MCEquipmentOf(profile, Parts()), Parts());
            CHECK_EQ(std::format("{} {}", name, again.Mistakes.size()), std::format("{} 0", name));
            CHECK_EQ(EquipmentText(again.Profile.value_or("")), EquipmentText(profile));
            CHECK_EQ(again.FreeTons, same.FreeTons);
        }
    }
}

TEST_CASE("equipment: what a unit can't have is said as the refit has it, with the tons it's over")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    CHECK_EQ(EquipmentText(ProfileText("pm207100")),
             "C ER PPC 2, C LR Missile Rack 4, C Large PS Laser 1, C Heavy Flamer 1, C Sensor - Basic 1");
    CHECK_EQ(MistakesOf("pm207100", {{"c er ppc", 2}, {"C Pulse Laser", 1}}), "");
    CHECK_EQ(MistakesOf("pm207100", {{"C ER PCP", 2}}),
             "C ER PCP: there is no weapon or sensor \"C ER PCP\"; did you mean \"C ER PPC\"?");
    CHECK_EQ(MistakesOf("pm207100", {{"LRM Ammo", 1}}), "LRM Ammo: \"LRM Ammo\" comes with its weapon: leave it out");
    CHECK_EQ(MistakesOf("pm207100", {{"jump jets", 1}}),
             "jump jets: \"jump jets\" can't be changed: a unit's armor, engine, heat sinks and jump jets are its "
             "variant's");
    CHECK_EQ(MistakesOf("pm207100", {{"C ER PPC", 6}}),
             ": 24 tons too heavy: it can carry 57 tons of weapons and sensors, and has 81 tons");
    CHECK_EQ(MistakesOf("pm207100", {{"Beagle Probe", 1}}),
             "Beagle Probe: only a Cougar, a Raven or an Uller can have a \"Beagle Probe\"");
    CHECK_EQ(MistakesOf("pm201100", {{"Beagle Probe", 1}}), "");
    CHECK_EQ(MistakesOf("pm207100", {{"C Sensor - Adv", 2}}),
             "C Sensor - Adv: it can have one sensor, and has one already");
    CHECK_EQ(MistakesOf("pm207100", {{"Machine Gun", 33}}), ": it has 33 weapons, and may have 32");
    // As many weapons as there may be, and no slot for all their ammunition.
    CHECK_EQ(MistakesOf("pm207100", {{"Machine Gun", 32}}),
             ": its arms and side torsos have no room for all its ammunition");
    CHECK_EQ(MistakesOf("pv20500", {{"Heavy Flamer", 1}}), "Heavy Flamer: a vehicle can't have a \"Heavy Flamer\"");
    CHECK_EQ(MistakesOf("pv20500", {{"Laser", 1}}), "");
}

TEST_CASE("equipment: a gun without rounds, and a part past those the game reads, are none a unit can have")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    constexpr std::string_view Rifle = "C Gauss Rifle";
    const std::expected<uint8_t, std::string> rifle = MCPartNamed(Parts(), Rifle);
    REQUIRE(rifle.has_value());
    std::vector<MCMasterComponent> parts = Parts();
    // A map maker's own table may have a gun and not its rounds.
    parts[parts[*rifle].AmmoMasterId].Form = MCComponentForm::Simple;
    const std::vector<MCNamedCount> equipment = {{std::string(Rifle), 1}};
    const MCEquippedUnit unit = MCEquipUnit(ProfileText("pm207100"), equipment, parts);
    REQUIRE_EQ(unit.Mistakes.size(), size_t{1});
    CHECK_EQ(unit.Mistakes.front().What, "the game's parts have no ammunition for a \"C Gauss Rifle\"");
    CHECK(!unit.Profile.has_value());

    // A row past those the game reads is none.
    std::string table = TextOf("data\\objects\\compbas.csv");
    const size_t sensor = table.find("\n13,Sensor - Basic,");
    const size_t last = table.find("\n254,");
    REQUIRE(sensor != std::string::npos);
    REQUIRE(last != std::string::npos);
    std::string row = table.substr(sensor, table.find('\n', sensor + 1) - sensor);
    row.replace(row.find("13,Sensor - Basic"), std::string_view("13,Sensor - Basic").size(), "255,Sensor - Own");
    const size_t end = table.find('\n', last + 1);
    table.insert(end != std::string::npos ? end : table.size(), row);
    CHECK(!MCPartNamed(MCMasterComponentsOf(table), "Sensor - Own").has_value());
}

TEST_CASE("equipment: a profile of its own is its variant's with the items it says, each weapon in a slot")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const std::string stock = ProfileText("pm207100");
    const MCEquippedUnit unit = MCEquipUnit(
        stock, std::vector<MCNamedCount>{{"C ER PPC", 1}, {"C Gauss Rifle", 1}, {"C Sensor - Adv", 1}}, Parts());
    REQUIRE(unit.Profile.has_value());
    CHECK_EQ(EquipmentText(*unit.Profile), "C ER PPC 1, C Gauss Rifle 1, C Sensor - Adv 1");
    const MCFitText fit(*unit.Profile);
    // Its variant's other items, the sensor swapped; one gun has ammunition.
    CHECK_EQ(fit.Number("InventoryInfo", "NumOther").value_or(0), 13.0);
    CHECK_EQ(fit.Number("InventoryInfo", "NumWeapons").value_or(0), 2.0);
    CHECK_EQ(fit.Number("InventoryInfo", "NumAmmo").value_or(0), 1.0);
    CHECK_EQ(fit.Value("Item:15", "MasterID").value_or(""), "213");
    CHECK_EQ(fit.Value("Item:15", "Amount").value_or(""), "-1");
    CHECK(!fit.HasBlock("Item:16"));
    CHECK_EQ(fit.Value("General", "Name").value_or(""), "Mad Cat A");
    // Large ones go to the side torsos first.
    CHECK_EQ(fit.Value("LeftTorso", "Component:0").value_or(""), "13,0");
    CHECK_EQ(fit.Value("RightTorso", "Component:0").value_or(""), "14,0");
    // The rest of the file is as it was, its line ends too.
    CHECK_EQ(unit.Profile->substr(0, stock.find("[InventoryInfo]")), stock.substr(0, stock.find("[InventoryInfo]")));
    CHECK(unit.Profile->ends_with("\r\n\r\nFITEnd\r\n"));
}

/// <summary>
/// A profile of its own says which unit it was made of and with what: every unit the shops sell with its weapons gone, with
/// other ones, and with its sensor out.
/// </summary>
TEST_CASE("equipment: a profile of its own reads back as its variant and its list")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const std::vector<std::string> profiles = SoldProfiles();
    std::map<std::string, std::string> stocks;

    for (const std::string& profile : profiles)
    {
        stocks[profile] = ProfileText(profile);
    }

    size_t made = 0;

    for (const auto& [profile, stock] : stocks)
    {
        std::vector<std::vector<MCNamedCount>> lists = {{}, {{"Laser", 1}}, {{"Flamer", 2}, {"Machine Gun", 1}}};

        for (const MCNamedCount& has : MCEquipmentOf(stock, Parts()))
        {
            lists.push_back({{has.Name, 0}});
            // One more of what it has, after another's part: the first ones stay where they are.
            lists.push_back({{"Laser", 1}, {has.Name, has.Count + 1}});
        }

        for (const std::vector<MCNamedCount>& list : lists)
        {
            const MCEquippedUnit unit = MCEquipUnit(stock, list, Parts());

            if (!unit.Profile.has_value())
            {
                continue;
            }

            made++;
            const auto read = MCEquipmentFrom(stock, *unit.Profile, Parts());
            REQUIRE(read.has_value());
            const MCEquippedUnit again = MCEquipUnit(stock, *read, Parts());
            CHECK_EQ(std::format("{}: {}", profile, EquipmentText(again.Profile.value_or(stock))),
                     std::format("{}: {}", profile, EquipmentText(*unit.Profile)));
            CHECK(again.Profile == unit.Profile);
        }

        // One without a weapon is no other unit's.
        if (const std::optional<std::string> bare = MCEquipUnit(stock, {}, Parts()).Profile; bare.has_value())
        {
            for (const auto& [other, otherStock] : stocks)
            {
                CHECK_EQ(std::format("{} as {}: {}", profile, other,
                                     MCEquipmentFrom(otherStock, *bare, Parts()).has_value()),
                         std::format("{} as {}: {}", profile, other, other == profile));
            }
        }
    }

    CHECK(made > stocks.size());

    // The list says what isn't the variant's: a sensor in another's place, or none.
    const std::string stock = ProfileText("pm207100");
    const auto listed = [&stock](const std::vector<MCNamedCount>& list)
    {
        std::string text;

        for (const MCNamedCount& part :
             MCEquipmentFrom(stock, MCEquipUnit(stock, list, Parts()).Profile.value_or(stock), Parts())
                 .value_or(std::vector<MCNamedCount>{{"unread", 1}}))
        {
            text += std::format("{}{} {}", text.empty() ? "" : ", ", part.Name, part.Count);
        }

        return text;
    };

    CHECK_EQ(listed({{"C ER PPC", 1}}), "C ER PPC 1");
    CHECK_EQ(listed({{"C ER PPC", 1}, {"C Sensor - Adv", 1}}), "C ER PPC 1, C Sensor - Adv 1");
    CHECK_EQ(listed({{"C ER PPC", 1}, {"C Sensor - Basic", 0}}), "C ER PPC 1, C Sensor - Basic 0");
    CHECK_EQ(listed({{"Laser", 1}, {"C Heavy Flamer", 2}}), "Laser 1, C Heavy Flamer 2");

    // One changed by hand: another armor, a gun without its ammunition or with an empty bin, or one in another place.
    const std::string own =
        MCEquipUnit(stock, std::vector<MCNamedCount>{{"C Gauss Rifle", 1}}, Parts()).Profile.value();
    MCFitText armor(own);
    armor.Set("Armor", "f", "Tonnage", "1.0");
    CHECK(!MCEquipmentFrom(stock, armor.Text(), Parts()).has_value());
    MCFitText ammo(own);
    ammo.Set("InventoryInfo", "uc", "NumAmmo", "0");
    CHECK(!MCEquipmentFrom(stock, ammo.Text(), Parts()).has_value());

    std::string emptied = own;
    constexpr std::string_view Full = "l Amount = -1";
    REQUIRE(emptied.contains(Full));
    emptied.replace(emptied.find(Full), Full.size(), "l Amount = 0");
    CHECK(!MCEquipmentFrom(stock, emptied, Parts()).has_value());
    MCFitText moved(own);
    moved.Set(MechLocationNames[0], "uc[2]", "Component:0", "9,9");
    CHECK(!MCEquipmentFrom(stock, moved.Text(), Parts()).has_value());
}

TEST_CASE("force and shop: 1998's shops read and write again as themselves, and a starting force goes in its file")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    for (const char* path : {"teditor\\issolo.pur", "teditor\\clansolo.pur"})
    {
        const MCShopFile shop = MCShopOf(TextOf(path));
        CHECK(shop.Mechs.size() > 10);
        CHECK_EQ(shop.Pilots.size(), size_t{30});
        CHECK((MCShopOf(MCPurchasesOf(shop)) == shop));
    }

    constexpr std::string_view Start = "FITini \r\n\r\n[Warriors]\r\nul NumWarriors=0\r\n\r\n[Mechs]\r\nul "
                                       "NumMechs=0\r\n\r\n[Vehicles]\r\nul NumVehicles=0\r\n\r\n[Components]\r\nul "
                                       "NumComponents=0\r\n\r\nFITend \r\n";
    const std::string text = MCStartWithForce(Start, {.Mechs = {{"PM207400", 2}, {"x0000100", 1}},
                                                      .Vehicles = {{"PV20500", 3}},
                                                      .Pilots = {"pmw00052"},
                                                      .Parts = {{143, 4}}});
    const MCFitText fit(text);
    CHECK_EQ(fit.Value("Mechs", "NumMechs").value_or(""), "2");
    CHECK_EQ(fit.Value("Mech1", "Profile").value_or(""), "x0000100");
    CHECK_EQ(fit.Value("Vehicle0", "NumAvailable").value_or(""), "3");
    CHECK_EQ(fit.Value("Warrior0", "Profile").value_or(""), "pmw00052");
    CHECK_EQ(fit.Value("Componant0", "ComponantID").value_or(""), "143");
    CHECK(text.ends_with("l NumAvailable = 4\r\n\r\nFITend \r\n"));
}
