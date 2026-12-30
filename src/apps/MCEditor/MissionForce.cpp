#include "stdafx.h"
#include "MissionForce.h"
#include "MissionScriptText.h"

#include "DaoDatabase.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorPath.h"
#include "MissionFile.h"
#include "MissionStock.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "lib/MCFnvHash.h"
#include "platform/MCWindows1252.h"

#include <expected>
#include <format>
#include <fstream>
#include <iterator>
#include <ranges>
#include <set>

namespace
{
    const char* const PROFILES_FOLDER = "\\Data\\Missions\\Profiles\\";
    const char* const MISSIONS_FOLDER = "\\Data\\Missions\\";
    constexpr std::string_view PROFILE_EXTENSION = ".fit";
    const char* const SHOP_EXTENSION = ".pur";
    /// <summary>The mistakes a save's message names at most.</summary>
    constexpr size_t MISTAKES_SAID = 5;

    // The name of a profile of a mission's own: a letter none of the game's starts with, and seven digits, in base 36, of
    // what's in it, its mission's name too. No two that differ have the same name, whoever made them, which a player with
    // both their maps needs. Eight characters are all a match's start file reads of one.
    constexpr char OWN_LETTER = 'x';
    constexpr std::string_view OWN_DIGITS = "0123456789abcdefghijklmnopqrstuvwxyz";
    constexpr size_t OWN_DIGIT_COUNT = 7;

    std::string lower(std::string_view text)
    {
        std::string result(text);
        std::ranges::transform(result, result.begin(), [](char letter)
                               { return static_cast<char>(std::tolower(static_cast<unsigned char>(letter))); });
        return result;
    }

    std::string ownNameOf(std::string_view text)
    {
        uint64_t hash = MCFnvHash::Basis;

        for (const char letter : text)
        {
            MCFnvHash::Mix(hash, static_cast<uint8_t>(letter));
        }

        std::string name(1, OWN_LETTER);

        for (size_t i = 0; i < OWN_DIGIT_COUNT; i++)
        {
            name += OWN_DIGITS[hash % OWN_DIGITS.size()];
            hash /= OWN_DIGITS.size();
        }

        return name;
    }

    bool isOwnName(std::string_view profile)
    {
        return profile.size() == 1 + OWN_DIGIT_COUNT && profile.starts_with(OWN_LETTER);
    }

    /// <summary>How the second line of every profile of a mission's own starts.</summary>
    constexpr std::string_view OWN_MARK = "// Of the mission \"";

    /// <summary>The second line of every profile of the mission <paramref name="name"/>'s own, which tells them.</summary>
    std::string ownMarkOf(const CString& name)
    {
        return std::format("{}{}\", made by the map editor.", OWN_MARK, lower(static_cast<LPCTSTR>(name)));
    }

    std::string bytesOf(const CString& path)
    {
        std::ifstream file(filePath(path), std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    CString profilePathOf(const std::string& profile)
    {
        return EditorDataPath() + PROFILES_FOLDER + profile.c_str() + PROFILE_EXTENSION.data();
    }

    CString shopPathOf(const CString& name)
    {
        return EditorDataPath() + MISSIONS_FOLDER + name + SHOP_EXTENSION;
    }

    /// <summary>Whether <paramref name="shop"/> isn't one of 1998's as it is: it has lines, or starts with nothing.</summary>
    bool hasOwnShop(const MCMissionShop& shop)
    {
        const bool startsEmpty =
            shop.Start.has_value() && static_cast<MCShopStart>(*shop.Start) == MCShopStart::Nothing;
        return startsEmpty || MCMissionShop{.Start = shop.Start} != shop;
    }

    /// <summary>The profiles of a mission's own as they're made: a text the same as another's is that one.</summary>
    class ProfileMaker
    {
    public:
        explicit ProfileMaker(const CString& name) : _mark(ownMarkOf(name)) {}

        /// <summary>
        /// The name of the profile of a unit with <paramref name="equipment"/>, whose variant's is
        /// <paramref name="stock"/>: that one where it has the same, or can't have what's asked.
        /// </summary>
        std::string make(const std::string& stock, const std::vector<MCNamedCount>& equipment)
        {
            const std::optional<std::string> text = _stock.profile(stock);
            std::optional<std::string> own =
                text.has_value() ? MCEquipUnit(*text, equipment, _stock.parts()).Profile : std::nullopt;

            if (!own.has_value())
            {
                return stock;
            }

            // The mark has a line of its own after the file's first, which its reader wants as it is.
            own->insert(own->find('\n') + 1, _mark + "\r\n");
            std::string name = ownNameOf(*own);

            if (const CString path = profilePathOf(name); !std::ranges::contains(_files, path, &OwnFile::path))
            {
                _files.push_back({.path = path, .text = std::move(*own)});
            }

            return name;
        }

        std::vector<OwnFile> takeFiles() { return std::move(_files); }
        MissionStock& stock() { return _stock; }

    private:
        MissionStock _stock;
        std::string _mark;
        std::vector<OwnFile> _files;
    };

    /// <summary>The checks of <see cref="mistakesInForces"/>.</summary>
    class ForceChecks
    {
    public:
        explicit ForceChecks(const MCMissionSource& mission) : _mission(mission) {}

        std::vector<ForceMistake> run()
        {
            constexpr std::string_view MechFile = "PM";

            for (const MCMissionUnitSource& unit : _mission.Units)
            {
                const auto type = unitProfilesNamed(unit.Type);

                if (type.has_value() && unit.Equipment.has_value())
                {
                    checkEquipment(std::format("units/{}", unit.Name), unit.Name, type->own, *unit.Equipment);
                }

                checkFile(std::format("units/{}/unit file", unit.Name), unit.Name, unit.UnitFile,
                          &MissionStock::hasProfile);
                checkFile(std::format("units/{}/pilot file", unit.Name), unit.Name, unit.PilotFile,
                          &MissionStock::hasPilot);

                if (type.has_value() && type->own.starts_with(MechFile) && unit.JoinsPlayer &&
                    _stock.hasPilot(unit.PilotFile) && !_stock.isPlayersPilot(unit.PilotFile))
                {
                    note(std::format("units/{}/pilot file", unit.Name), unit.Name,
                         std::format(
                             "\"{}\" is a pilot of the computer's: a 'Mech that joins the player needs one of the "
                             "player's, such as \"PMW00057\"",
                             unit.PilotFile));
                }
            }

            for (size_t i = 0; i < _mission.TrainCars.size(); i++)
            {
                const std::string& file = _mission.TrainCars[i].File;
                checkFile(std::format("train cars/{}/file", i + 1), "a train car", file, &MissionStock::hasProfile);
            }

            for (const MCMissionBuilding& building : _mission.Buildings)
            {
                checkParts(std::format("buildings/{}/salvage", building.Name), building.Name, building.Salvage);
            }

            checkForce();
            checkShop();
            return std::move(_mistakes);
        }

    private:
        static constexpr std::string_view FORCE = "force";
        static constexpr std::string_view SHOP = "shop";

        void note(std::string path, std::string_view who, std::string_view what)
        {
            _mistakes.push_back({.path = std::move(path), .what = std::format("{}: {}", who, what)});
        }

        /// <summary>Notes a <paramref name="file"/> of the game's that isn't there; one that isn't a name isn't looked for.</summary>
        void checkFile(std::string path, std::string_view who, const std::string& file,
                       bool (MissionStock::*isThere)(std::string_view) const)
        {
            if (!file.empty() && !(isFileName(file) && (_stock.*isThere)(file)))
            {
                note(std::move(path), who, std::format("the game has no file {}{}", file, PROFILE_EXTENSION));
            }
        }

        /// <summary>Checks one unit's equipment; <paramref name="who"/> starts its mistakes.</summary>
        void checkEquipment(const std::string& path, std::string_view who, const std::string& profile,
                            const std::vector<MCNamedCount>& equipment)
        {
            const std::optional<std::string> text = _stock.profile(profile);

            if (!text.has_value())
            {
                note(path, who, std::format("the game has no file {}{} for it", profile, PROFILE_EXTENSION));
                return;
            }

            const std::string at = path + "/equipment";

            for (const MCEquipmentMistake& mistake : MCEquipUnit(*text, equipment, _stock.parts()).Mistakes)
            {
                note(mistake.Part.empty() ? at : std::format("{}/{}", at, mistake.Part), who, mistake.What);
            }
        }

        /// <summary>Notes a name the game hasn't, or one of a thing another line named already.</summary>
        template <typename Found>
        void checkNamed(std::string path, std::string_view who, std::string_view name,
                        const std::expected<Found, std::string>& found, std::set<Found>& before)
        {
            if (!found.has_value())
            {
                note(std::move(path), who, found.error());
            }
            else if (!before.insert(*found).second)
            {
                note(std::move(path), who, std::format("\"{}\" is given twice", name));
            }
        }

        /// <summary>Checks the parts at <paramref name="path"/>; <paramref name="who"/> starts their mistakes.</summary>
        void checkParts(std::string_view path, std::string_view who, const std::vector<MCNamedCount>& parts)
        {
            std::set<uint8_t> before;

            for (const MCNamedCount& part : parts)
            {
                checkNamed(std::format("{}/{}", path, part.Name), who, part.Name,
                           MCPartNamed(_stock.parts(), part.Name), before);
            }
        }

        static std::expected<std::string, std::string> typeNamed(std::string_view name)
        {
            return unitProfilesNamed(name).transform([](const UnitProfiles& type) { return type.own; });
        }

        void checkForce()
        {
            const MCMissionForce& force = _mission.Force;
            std::set<std::string> pilots;

            for (size_t i = 0; i < force.Units.size(); i++)
            {
                const MCStartingUnit& unit = force.Units[i];
                const std::string path = std::format("{}/units/{}", FORCE, i + 1);
                const std::expected<std::string, std::string> type = typeNamed(unit.Type);

                if (!type.has_value())
                {
                    note(path + "/type", FORCE, type.error());
                }
                else if (unit.Equipment.has_value())
                {
                    checkEquipment(path, std::format("{}, {}", FORCE, unit.Type), *type, *unit.Equipment);
                }
            }

            for (size_t i = 0; i < force.Pilots.size(); i++)
            {
                checkNamed(std::format("{}/pilots/{}", FORCE, i), FORCE, force.Pilots[i],
                           _stock.pilotNamed(force.Pilots[i]), pilots);
            }

            checkParts(std::format("{}/parts", FORCE), FORCE, force.Parts);
        }

        void checkShop()
        {
            const MCMissionShop& shop = _mission.Shop;
            std::set<std::string> types;
            std::set<std::string> pilots;

            for (const MCNamedCount& unit : shop.Units)
            {
                checkNamed(std::format("{}/units/{}", SHOP, unit.Name), SHOP, unit.Name, typeNamed(unit.Name), types);
            }

            checkParts(std::format("{}/parts", SHOP), SHOP, shop.Parts);

            for (const MCNamedCount& pilot : shop.Pilots)
            {
                checkNamed(std::format("{}/pilots/{}", SHOP, pilot.Name), SHOP, pilot.Name,
                           _stock.pilotNamed(pilot.Name), pilots);
            }
        }

        const MCMissionSource& _mission;
        MissionStock _stock;
        std::vector<ForceMistake> _mistakes;
    };

    bool isSameFile(std::string_view a, std::string_view b)
    {
        return lower(a) == lower(b);
    }

    /// <summary>Puts <paramref name="count"/> of a unit in a shop: its line's new number, or a line of its own.</summary>
    void putInShop(MCShopFile& shop, const UnitProfiles& type, int32_t count)
    {
        const auto isType = [&type](const MCProfileCount& sold) { return isSameFile(sold.Profile, type.own); };

        if (type.variants.empty())
        {
            const auto vehicle = std::ranges::find_if(shop.Vehicles, isType);
            MCProfileCount& line = vehicle != shop.Vehicles.end()
                                       ? *vehicle
                                       : shop.Vehicles.emplace_back(MCProfileCount{.Profile = type.own});
            line.Count = count;
            return;
        }

        auto mech = std::ranges::find_if(shop.Mechs, [&](const MCShopFile::MCMech& sold)
                                         { return std::ranges::any_of(sold, isType); });

        if (mech == shop.Mechs.end())
        {
            MCShopFile::MCMech added;

            for (size_t variant = 0; variant < added.size(); variant++)
            {
                added[variant] = {.Profile = type.variants[variant], .Count = MCShopCount::None};
            }

            shop.Mechs.push_back(std::move(added));
            mech = std::prev(shop.Mechs.end());
        }

        std::ranges::find_if(*mech, isType)->Count = count;
    }

    // The names below are all the game's: the checks have passed (mistakesInForces), or the save stopped.

    MCForceFile forceFileOf(const MCMissionForce& force, ProfileMaker& maker)
    {
        MissionStock& stock = maker.stock();
        MCForceFile file;

        for (const MCStartingUnit& unit : force.Units)
        {
            const std::expected<UnitProfiles, std::string> type = unitProfilesNamed(unit.Type);

            if (!type.has_value())
            {
                continue;
            }

            std::string profile = unit.Equipment.has_value() ? maker.make(type->own, *unit.Equipment) : type->own;
            (type->variants.empty() ? file.Vehicles : file.Mechs)
                .push_back({.Profile = std::move(profile), .Count = unit.Number});
        }

        for (const std::string& pilot : force.Pilots)
        {
            if (std::expected<std::string, std::string> profile = stock.pilotNamed(pilot); profile.has_value())
            {
                file.Pilots.push_back(std::move(*profile));
            }
        }

        for (const MCNamedCount& part : force.Parts)
        {
            if (const std::expected<uint8_t, std::string> id = MCPartNamed(stock.parts(), part.Name); id.has_value())
            {
                file.Parts.push_back({.MasterID = *id, .Count = part.Count});
            }
        }

        return file;
    }

    /// <summary>The shop <paramref name="start"/> with <paramref name="shop"/>'s lines.</summary>
    MCShopFile shopFileOf(const MCMissionShop& shop, const MCShopFile& start, MissionStock& stock)
    {
        MCShopFile sold = start;

        for (const MCNamedCount& unit : shop.Units)
        {
            if (const std::expected<UnitProfiles, std::string> type = unitProfilesNamed(unit.Name); type.has_value())
            {
                putInShop(sold, *type, unit.Count);
            }
        }

        for (const MCNamedCount& part : shop.Parts)
        {
            if (const std::expected<uint8_t, std::string> id = MCPartNamed(stock.parts(), part.Name); id.has_value())
            {
                const auto line = std::ranges::find(sold.Parts, *id, &MCPartCount::MasterID);
                (line != sold.Parts.end() ? *line : sold.Parts.emplace_back(MCPartCount{.MasterID = *id})).Count =
                    part.Count;
            }
        }

        for (const MCNamedCount& pilot : shop.Pilots)
        {
            const std::expected<std::string, std::string> profile = stock.pilotNamed(pilot.Name);

            if (!profile.has_value())
            {
                continue;
            }

            const auto isPilot = [&profile](const std::string& other) { return isSameFile(other, *profile); };

            if (pilot.Count == MCShopCount::None)
            {
                std::erase_if(sold.Pilots, isPilot);
            }
            else if (std::ranges::none_of(sold.Pilots, isPilot))
            {
                sold.Pilots.push_back(*profile);
            }
        }

        return sold;
    }
}

std::vector<ForceMistake> mistakesInForces(const MCMissionSource& mission)
{
    const bool hasEquipment = std::ranges::any_of(
        mission.Units, [](const MCMissionUnitSource& unit)
        { return unit.Equipment.has_value() || !unit.UnitFile.empty() || !unit.PilotFile.empty(); });
    const bool hasSalvage = std::ranges::any_of(mission.Buildings, [](const MCMissionBuilding& building)
                                                { return !building.Salvage.empty(); });
    // The game's files are only read for a mission that has any.
    return hasEquipment || hasSalvage || !mission.TrainCars.empty() || mission.Force != MCMissionForce{} ||
                   mission.Shop != MCMissionShop{}
               ? ForceChecks(mission).run()
               : std::vector<ForceMistake>();
}

CString ownFilesRefusal(const std::vector<OwnFile>& files)
{
    CString message;

    for (const OwnFile& file : files)
    {
        const bool isShop = file.text.contains(MCOwnShopMark);
        const std::string before = bytesOf(file.path);

        if (!before.empty() && !before.contains(isShop ? MCOwnShopMark : OWN_MARK))
        {
            message.Format(
                "%s was made by hand. This mission's own %s would be written over it: move it to another folder first.",
                static_cast<LPCTSTR>(file.path), isShop ? "shop" : "equipment");
            break;
        }
    }

    return message;
}

CString forceRefusal(EditorMap& map)
{
    // One the player pastes or sets in the window: the text has its own check.
    const auto joining = std::ranges::count_if(map.movers, [&map](const EditorObject* object)
                                               { return map.isJoiningUnit(static_cast<const MoverObject&>(*object)); });

    if (const std::optional<std::string> mistake = MCJoiningMistake(joining, map.dropZones.size()); mistake.has_value())
    {
        return mistake->c_str();
    }

    const bool hasEquipment =
        std::ranges::any_of(map.movers,
                            [](const EditorObject* object)
                            {
                                const auto& unit = static_cast<const MoverObject&>(*object);
                                return unit.equipment.has_value() || !unit.unitFile.empty() || !unit.pilotFile.empty();
                            });
    const bool hasStart = !map.isMatchMap() && (static_cast<SingleMap&>(map).force != MCMissionForce{} ||
                                                static_cast<SingleMap&>(map).shop != MCMissionShop{} ||
                                                !static_cast<SingleMap&>(map).trainCars.empty());

    // The mission as its text names the objects on the map: not for one with nothing to check.
    if (!hasEquipment && !hasStart)
    {
        return "";
    }

    CString message;
    const std::vector<ForceMistake> mistakes = mistakesInForces(missionOf(map));

    for (const ForceMistake& mistake : mistakes | std::views::take(MISTAKES_SAID))
    {
        message += message.IsEmpty() ? "" : "\n";
        message += MCWindows1252::BytesOf(mistake.what).value_or(mistake.what).c_str();
    }

    return message;
}

std::optional<MCEquippedUnit> equipUnit(MissionStock& stock, std::string_view type,
                                        const std::vector<MCNamedCount>& equipment)
{
    const std::expected<UnitProfiles, std::string> named = unitProfilesNamed(type);
    const std::optional<std::string> profile = named.has_value() ? stock.profile(named->own) : std::nullopt;
    return profile.has_value() ? std::optional(MCEquipUnit(*profile, equipment, stock.parts())) : std::nullopt;
}

std::vector<MCNamedCount> equipmentOfType(MissionStock& stock, std::string_view type)
{
    const std::expected<UnitProfiles, std::string> named = unitProfilesNamed(type);
    const std::optional<std::string> profile = named.has_value() ? stock.profile(named->own) : std::nullopt;
    return profile.has_value() ? MCEquipmentOf(*profile, stock.parts()) : std::vector<MCNamedCount>();
}

OwnProfiles unitProfilesOf(const EditorMap& map, const CString& name)
{
    OwnProfiles own;
    std::optional<ProfileMaker> maker;

    for (const EditorObject* object : map.movers)
    {
        const auto& unit = static_cast<const MoverObject&>(*object);

        if (!unit.unitFile.empty())
        {
            own.ofUnits[&unit] = unit.unitFile;
            continue;
        }

        if (!unit.equipment.has_value())
        {
            continue;
        }

        if (!maker.has_value())
        {
            maker.emplace(name);
        }

        const std::string stock = unitProfileOf(unit);

        if (std::string profile = maker->make(stock, *unit.equipment); profile != stock)
        {
            own.ofUnits[&unit] = std::move(profile);
        }
    }

    own.files = maker.has_value() ? maker->takeFiles() : std::vector<OwnFile>();
    return own;
}

std::vector<std::string> pilotFilesOf(const EditorMap& map)
{
    std::vector<std::string> files;
    std::ranges::transform(map.unitsAsWritten, std::back_inserter(files), &MoverObject::pilotFile);

    if (!map.hasJoiningUnits())
    {
        return files;
    }

    MissionStock stock;
    std::set<std::string> taken;

    for (const std::string& callsign : static_cast<const SingleMap&>(map).force.Pilots)
    {
        taken.insert(lowerOf(stock.pilotNamed(callsign).value_or(std::string())));
    }

    for (const std::string& file : files)
    {
        taken.insert(lowerOf(file));
    }

    for (size_t i = 0; i < files.size(); i++)
    {
        const MoverObject& unit = *map.unitsAsWritten[i];

        if (!files[i].empty() || !map.isJoiningUnit(unit) || objectIdClass(unit.id) != OBJECT_CLASS_MECH)
        {
            continue;
        }

        // The nearest skill there is one left of.
        const MissionStock::Pilot* chosen = nullptr;
        const auto distance = [&unit](const MissionStock::Pilot& pilot) { return std::abs(pilot.rank - unit.rank); };

        for (const MissionStock::Pilot& pilot : stock.pilots())
        {
            if (!taken.contains(lowerOf(pilot.profile)) && (chosen == nullptr || distance(pilot) < distance(*chosen)))
            {
                chosen = &pilot;
            }
        }

        if (chosen != nullptr)
        {
            files[i] = chosen->profile;
            taken.insert(lowerOf(chosen->profile));
        }
    }

    return files;
}

std::optional<UnitOfProfile> unitOfProfile(MissionStock& stock, std::string_view profile)
{
    const size_t mark = profile.find(OWN_MARK);
    const size_t end = mark != std::string_view::npos ? profile.find('\n', mark) : mark;

    if (end == std::string_view::npos)
    {
        return std::nullopt;
    }

    const std::string text = std::string(profile.substr(0, mark)) + std::string(profile.substr(end + 1));

    for (const NamedUnitType& type : namedUnitTypes())
    {
        const std::optional<std::string> variant = stock.profile(type.profiles.own);
        std::optional<std::vector<MCNamedCount>> equipment =
            variant.has_value() ? MCEquipmentFrom(*variant, text, stock.parts()) : std::nullopt;

        if (equipment.has_value())
        {
            return UnitOfProfile{.stock = type.profiles.own, .equipment = std::move(*equipment)};
        }
    }

    return std::nullopt;
}

SoloStartFiles soloStartFilesOf(const MCMissionForce& force, const MCMissionShop& shop, const CString& name,
                                std::string_view start, MCShopStart base)
{
    const auto from = shop.Start.has_value() ? static_cast<MCShopStart>(*shop.Start) : base;
    SoloStartFiles files{.start = std::string(start), .files = {}, .shopPath = {}};

    if (force != MCMissionForce{})
    {
        ProfileMaker maker(name);
        files.start = MCStartWithForce(start, forceFileOf(force, maker));
        files.files = maker.takeFiles();
    }

    if (!hasOwnShop(shop))
    {
        files.shopPath = MissionStock::shopPath(from);
        return files;
    }

    MissionStock stock;
    const MCShopFile before = stock.shop(from);
    const MCShopFile sold = shopFileOf(shop, before, stock);

    // One of 1998's goes in as it is.
    if (from != MCShopStart::Nothing && sold == before)
    {
        files.shopPath = MissionStock::shopPath(from);
        return files;
    }

    files.shopPath = shopPathOf(name);
    files.files.push_back({.path = files.shopPath, .text = MCPurchasesOf(sold)});
    return files;
}

CString ownProfilesToPack(const EditorMap& map, const CString& name)
{
    CString lines;

    for (const OwnFile& file : map.ownFiles(name))
    {
        // The shop is in the save game.
        if (file.path.Right(static_cast<int>(PROFILE_EXTENSION.size())) == PROFILE_EXTENSION.data())
        {
            lines += file.path.Mid(EditorDataPath().GetLength() + 1) + "\n";
        }
    }

    return lines;
}

void writeOwnFiles(const std::vector<OwnFile>& files)
{
    for (const OwnFile& own : files)
    {
        CreateDirectoryA(own.path.Left(own.path.ReverseFind('\\')), nullptr);
        std::ofstream file(filePath(own.path), std::ios::binary);
        file << own.text;
        file.close();

        if (!file)
        {
            ThrowCannotWrite(own.path);
        }
    }
}

std::vector<CString> ownFilesThere(const CString& name)
{
    const std::string mark = ownMarkOf(name);
    std::vector<CString> files;
    const auto isOwn = [](const CString& path, std::string_view with)
    {
        const std::optional<std::vector<uint8_t>> bytes = FileBytes(path);
        return bytes.has_value()
                   ? std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()).contains(with)
                   : GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
    };

    for (const std::string& profile : MissionStock::looseProfiles())
    {
        if (const CString path = profilePathOf(profile); isOwnName(profile) && isOwn(path, mark))
        {
            files.push_back(path);
        }
    }

    if (const CString shop = shopPathOf(name); isOwn(shop, MCOwnShopMark))
    {
        files.push_back(shop);
    }

    return files;
}

void deleteOwnFiles(const CString& name, const std::vector<OwnFile>& kept)
{
    for (const CString& path : ownFilesThere(name))
    {
        const bool isKept =
            std::ranges::any_of(kept, [&path](const OwnFile& file)
                                { return isSameFile(static_cast<LPCTSTR>(file.path), static_cast<LPCTSTR>(path)); });

        // One that can't be read may be another mission's.
        if (!isKept && !isFileUnread(path))
        {
            DeleteFile(path);
        }
    }
}
