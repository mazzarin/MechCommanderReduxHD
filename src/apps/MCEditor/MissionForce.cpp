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
#include "OwnScript.h"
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
    const char* const PILOTS_FOLDER = "\\Data\\Missions\\Warriors\\";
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

    /// <summary>
    /// What a file's name has for the game to take a unit that joins the player for a vehicle; without one, it's a 'Mech
    /// (MCLogistics::WriteStartFile).
    /// </summary>
    constexpr char VEHICLE_LETTER = 'v';

    bool isVehiclesName(std::string_view file)
    {
        return lower(file).contains(VEHICLE_LETTER);
    }

    /// <summary>
    /// The name of the profile <paramref name="text"/>. Of a unit that joins the player, it says which it is
    /// (<paramref name="isVehicle"/>).
    /// </summary>
    std::string ownNameOf(std::string_view text, std::optional<bool> isVehicle)
    {
        // Not one of the digits.
        constexpr char NoVehicleLetter = '_';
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

        if (isVehicle == std::optional(true) && !isVehiclesName(name))
        {
            name.back() = VEHICLE_LETTER;
        }
        else if (isVehicle == std::optional(false))
        {
            std::ranges::replace(name, VEHICLE_LETTER, NoVehicleLetter);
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

    /// <summary>
    /// The mission, in small letters, that the profile <paramref name="text"/> was made for (<see cref="ownMarkOf"/>), whose
    /// saves take it away; none for one that no save made.
    /// </summary>
    std::optional<std::string> ownerOf(std::string_view text)
    {
        const size_t mark = text.find(OWN_MARK);

        if (mark == std::string_view::npos)
        {
            return std::nullopt;
        }

        const std::string_view name = text.substr(mark + OWN_MARK.size());
        return std::string(name.substr(0, name.find('"')));
    }

    bool isMissionThere(const std::string& name)
    {
        return GetFileAttributesA(EditorDataPath() + MISSIONS_FOLDER + name.c_str() + PROFILE_EXTENSION.data()) !=
               INVALID_FILE_ATTRIBUTES;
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

    CString pilotPathOf(const std::string& pilot)
    {
        return EditorDataPath() + PILOTS_FOLDER + pilot.c_str() + PROFILE_EXTENSION.data();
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
        /// <paramref name="stock"/>: that one where it has the same, or can't have what's asked. For one that joins the
        /// player, <paramref name="isVehicle"/> as <see cref="ownNameOf"/> has it.
        /// </summary>
        std::string make(const std::string& stock, const std::vector<MCNamedCount>& equipment,
                         std::optional<bool> isVehicle = std::nullopt)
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
            std::string name = ownNameOf(*own, isVehicle);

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

    /// <summary>A file's name in a mission's text, in the letters the game's files have.</summary>
    std::string gamesLetters(const std::string& name)
    {
        return MCWindows1252::BytesOf(name).value_or(name);
    }

    /// <summary>A unit's file that a map names, or a pilot's.</summary>
    struct NamedFile
    {
        std::string name;
        bool isPilot = false;

        bool operator==(const NamedFile&) const = default;

        CString path() const { return isPilot ? pilotPathOf(name) : profilePathOf(name); }
    };

    /// <summary>The files that the units and the train cars of <paramref name="map"/> name, each once.</summary>
    std::vector<NamedFile> filesNamedOn(const EditorMap& map)
    {
        std::vector<NamedFile> files;
        const auto add = [&files](NamedFile file)
        {
            if (isFileName(file.name) && !std::ranges::contains(files, file))
            {
                files.push_back(std::move(file));
            }
        };

        for (const EditorObject* object : map.movers)
        {
            const auto& unit = static_cast<const MoverObject&>(*object);
            add({.name = unit.unitFile});
            add({.name = unit.pilotFile, .isPilot = true});
        }

        if (!map.isMatchMap())
        {
            for (const MCMissionTrainCar& car : static_cast<const SingleMap&>(map).trainCars)
            {
                add({.name = car.File});
            }
        }

        return files;
    }

    /// <summary>Those of <paramref name="named"/> that only an added map has.</summary>
    std::vector<OwnFile> addedAmong(const std::vector<NamedFile>& named, const MissionStock& stock)
    {
        std::vector<OwnFile> files;

        for (const NamedFile& file : named)
        {
            if (std::optional<std::string> text =
                    file.isPilot ? stock.addedPilot(file.name) : stock.addedProfile(file.name);
                text.has_value())
            {
                files.push_back({.path = file.path(), .text = *std::move(text)});
            }
        }

        return files;
    }

    /// <summary>Those of <paramref name="named"/> that a save made, for equipment: the next would take them away.</summary>
    std::vector<OwnFile> savesAmong(const std::vector<NamedFile>& named, const MissionStock& stock)
    {
        std::vector<OwnFile> files;

        for (const NamedFile& file : named)
        {
            std::optional<std::string> text =
                !file.isPilot && stock.isLooseProfile(file.name) ? stock.profile(file.name) : std::nullopt;

            if (text.has_value() && text->contains(OWN_MARK))
            {
                files.push_back({.path = file.path(), .text = *std::move(text)});
            }
        }

        return files;
    }

    /// <summary>
    /// The pilots that somebody in a mission has, by their files in small letters: those the player starts with, and
    /// <paramref name="files"/>.
    /// </summary>
    std::set<std::string> pilotsTaken(MissionStock& stock, const MCMissionForce& force,
                                      const std::vector<std::string>& files)
    {
        std::set<std::string> taken;

        for (const std::string& callsign : force.Pilots)
        {
            taken.insert(lower(stock.pilotNamed(callsign).value_or(std::string())));
        }

        std::ranges::transform(files, std::inserter(taken, taken.end()), lower);
        return taken;
    }

    /// <summary>What the game reads of the name of the file of a joining 'Mech's pilot (MCLogWarriorList::AddWarrior).</summary>
    constexpr size_t JoiningPilotNameMost = 11;

    /// <summary>Whether a 'Mech that joins the player can have <paramref name="pilot"/>, none of <paramref name="taken"/>.</summary>
    bool canJoin(const MissionStock::Pilot& pilot, const std::set<std::string>& taken)
    {
        return pilot.profile.size() <= JoiningPilotNameMost && !taken.contains(lower(pilot.profile));
    }

    /// <summary>The checks of <see cref="mistakesInForces"/>.</summary>
    class ForceChecks
    {
    public:
        explicit ForceChecks(const MCMissionSource& mission) : _mission(mission) {}

        std::vector<ForceMistake> run()
        {
            constexpr std::string_view MechFile = "PM";
            constexpr std::string_view CarrierFile = "PV20400";

            for (const MCMissionUnitSource& unit : _mission.Units)
            {
                const auto type = unitProfilesNamed(unit.Type);

                if (type.has_value() && unit.Equipment.has_value())
                {
                    checkEquipment(std::format("units/{}", unit.Name), unit.Name, type->own, *unit.Equipment);
                }

                const std::string unitFile = std::format("units/{}/unit file", unit.Name);
                checkFile(unitFile, unit.Name, unit.UnitFile, &MissionStock::hasProfile);

                if (type.has_value() && unit.JoinsPlayer && !unit.UnitFile.empty() &&
                    isVehiclesName(unit.UnitFile) == type->own.starts_with(MechFile))
                {
                    note(
                        unitFile, unit.Name,
                        std::format("the game takes a unit that joins the player for a vehicle if the name of its file "
                                    "has a V, and for a 'Mech if not: \"{}\" is the wrong kind",
                                    unit.UnitFile));
                }

                checkSaves(unitFile, unit.Name, unit.UnitFile);

                // The game stops as it starts a mission with another.
                if (const bool isMech = type.has_value() && type->own.starts_with(MechFile);
                    type.has_value() && unit.Body != 0 && _stock.isMechBody(unit.Body) != isMech)
                {
                    note(std::format("units/{}/body", unit.Name), unit.Name,
                         std::format("the game has no {} number {}", isMech ? "'Mech" : "vehicle", unit.Body));
                }

                // The game gives a unit that joins its type's, and stops at a vehicle that is to carry Elementals and can't.
                else if (type.has_value() && unit.Body != 0 &&
                         (unit.JoinsPlayer || lower(type->own) == lower(CarrierFile)))
                {
                    note(std::format("units/{}/body", unit.Name), unit.Name,
                         unit.JoinsPlayer ? "a unit that joins the player has the body of its type. Remove \"body\""
                                          : "an Elemental Carrier has the body of its type. Remove \"body\"");
                }

                checkFile(pilotFileOf(unit), unit.Name, unit.PilotFile, &MissionStock::hasPilot);

                if (type.has_value() && type->own.starts_with(MechFile) && unit.JoinsPlayer)
                {
                    checkJoiningPilot(unit);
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

            for (const MCMissionEvent& event : _mission.Events)
            {
                for (size_t i = 0; i < event.Do.size(); i++)
                {
                    checkParts(std::format("events/{}/do/{}/parts", event.Name, i + 1), event.Name, event.Do[i].Parts);
                }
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
            const std::string named = gamesLetters(file);

            if (!file.empty() && !(isFileName(named) && (_stock.*isThere)(named)))
            {
                note(std::move(path), who, std::format("the game has no file {}{}", file, PROFILE_EXTENSION));
            }
        }

        static std::string pilotFileOf(const MCMissionUnitSource& unit)
        {
            return std::format("units/{}/pilot file", unit.Name);
        }

        /// <summary>
        /// Notes the pilot of a 'Mech that joins the player who can't be one of the player's, or that there is none left for
        /// one without: the game stops as the mission starts.
        /// </summary>
        void checkJoiningPilot(const MCMissionUnitSource& unit)
        {
            const std::string file = gamesLetters(unit.PilotFile);

            if (file.empty())
            {
                if (pilotsLeft() <= 0)
                {
                    note(pilotFileOf(unit), unit.Name,
                         "no pilot is left for this 'Mech. Remove a pilot from the pilots of the starting force, or "
                         "give the unit a \"pilot file\"");
                }

                --*_pilotsLeft;
                return;
            }

            // One that isn't there is noted already.
            if (!isFileName(file) || !_stock.hasPilot(file))
            {
                return;
            }

            if (!_stock.isPlayersPilot(file))
            {
                note(pilotFileOf(unit), unit.Name,
                     std::format("\"{}\" is a pilot of the computer's: a 'Mech that joins the player needs one of the "
                                 "player's, such as \"PMW00057\"",
                                 unit.PilotFile));
            }
            else if (file.size() > JoiningPilotNameMost)
            {
                note(pilotFileOf(unit), unit.Name,
                     std::format(
                         "\"{}\" has a name of {} characters: for a 'Mech that joins the player, the name of the "
                         "file can have {}. Give the file a shorter name",
                         unit.PilotFile, file.size(), JoiningPilotNameMost));
            }
        }

        /// <summary>How many of the player's pilots nobody in the mission has, less those given to 'Mechs so far.</summary>
        int64_t pilotsLeft()
        {
            if (!_pilotsLeft.has_value())
            {
                std::vector<std::string> named;
                std::ranges::transform(_mission.Units, std::back_inserter(named), gamesLetters,
                                       &MCMissionUnitSource::PilotFile);
                const std::set<std::string> taken = pilotsTaken(_stock, _mission.Force, named);
                _pilotsLeft = std::ranges::count_if(_stock.pilots(), [&taken](const MissionStock::Pilot& pilot)
                                                    { return canJoin(pilot, taken); });
            }

            return *_pilotsLeft;
        }

        /// <summary>
        /// Notes a unit's <paramref name="file"/> that a save made for a unit's equipment: the next save of its mission
        /// takes it away. One that isn't equipment's any more can only be named.
        /// </summary>
        void checkSaves(std::string path, std::string_view who, const std::string& file)
        {
            const std::string named = gamesLetters(file);
            const std::optional<std::string> text = isOwnName(lower(named)) ? _stock.profile(named) : std::nullopt;

            if (text.has_value() && unitOfProfile(_stock, *text).has_value())
            {
                note(
                    std::move(path), who,
                    std::format("{}{} is a file that a save makes and removes. Give the unit \"equipment\" in place of "
                                "its \"unit file\"",
                                file, PROFILE_EXTENSION));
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
        /// <summary>pilotsLeft's, once asked.</summary>
        std::optional<int64_t> _pilotsLeft;
    };

    /// <summary>
    /// What a save says of the units' places in their groups: one that no group has room for, whose number would be another
    /// unit's, or a 'Mech that joins the player after a vehicle. The game finds that 'Mech's pilot by its place among all
    /// that join, and stops as the mission starts. Empty when it takes them all.
    /// </summary>
    CString placesRefusal(EditorMap& map)
    {
        // By group, then by place in it, as the mission lists them.
        std::optional<std::pair<int32_t, int32_t>> firstVehicle;
        std::optional<std::pair<int32_t, int32_t>> lastMech;
        const std::vector<MCUnitPlace> places = forceGroupsOf(map);
        auto place = places.begin();

        for (const EditorObject* const object : map.movers)
        {
            const auto& unit = static_cast<const MoverObject&>(*object);
            const std::pair at(place->Group, place->Role);
            ++place;

            if (at.first < 0)
            {
                CString message;
                message.Format(
                    "No group has room for %s. A group with a unit that keeps its place takes no others. In the "
                    "text of the mission, remove \"group\" and \"place in group\" from units of its side.",
                    unit.name.empty() ? objectLibrary->moverName(unit.id) : unit.name.c_str());
                return message;
            }

            if (!map.isJoiningUnit(unit))
            {
                continue;
            }

            if (objectIdClass(unit.id) == OBJECT_CLASS_MECH)
            {
                lastMech = (std::max)(lastMech, std::optional(at));
            }
            else
            {
                firstVehicle = (std::min)(firstVehicle.value_or(at), at);
            }
        }

        return firstVehicle.has_value() && firstVehicle < lastMech
                   ? "A 'Mech cannot join the player after a vehicle. In the text of the mission, remove \"group\" and "
                     "\"place in group\" from the units that join. Then examine the numbers of these units in your "
                     "script."
                   : "";
    }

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

    // The other way, from the game's files.

    /// <summary>A shop's count of a pilot who is for sale.</summary>
    constexpr int32_t PILOT_FOR_SALE = 1;

    /// <summary>What a note calls a part of the game's that has no name in a mission's text.</summary>
    std::string partFileOf(uint8_t id)
    {
        return std::format("part {}", id);
    }

    /// <summary>The names a mission's text has for what the game's files have.</summary>
    class StockNames
    {
    public:
        explicit StockNames(MissionStock& stock, const SavedUnits& saved = {}) : _stock(stock), _saved(saved)
        {
            for (const NamedUnitType& type : namedUnitTypes())
            {
                _types.try_emplace(lower(type.profiles.own), type.name);
            }

            for (const MissionStock::Pilot& pilot : stock.pilots())
            {
                _pilots.try_emplace(lower(pilot.profile), pilot.callsign);
            }
        }

        std::optional<std::string> typeOf(std::string_view profile) const { return in(_types, profile); }

        /// <summary>A pilot's callsign; the name of its file for another file of the same pilot, or for one with no line.</summary>
        std::optional<std::string> pilotOf(std::string_view profile) const
        {
            std::optional<std::string> callsign = in(_pilots, profile);

            if (callsign.has_value())
            {
                return callsign;
            }

            std::expected<std::string, std::string> file = _stock.pilotNamed(profile);
            return file.has_value() ? std::optional(*std::move(file)) : std::nullopt;
        }

        std::optional<std::string> partOf(uint8_t id) const
        {
            const MCRefitRules::MCComponents parts = _stock.parts();
            const auto part = std::ranges::find(parts, static_cast<int32_t>(id), &MCMasterComponent::MasterID);
            std::optional<std::string> name = part != parts.end() ? std::optional(MCPartName(*part)) : std::nullopt;
            return name.has_value() && MCPartNamed(parts, *name) == id ? std::move(name) : std::nullopt;
        }

        /// <summary>A unit of a starting force.</summary>
        struct Unit
        {
            MCStartingUnit unit;
            /// <summary>Only the type is of the one it was: that one was damaged, or is a saved game's.</summary>
            bool isTypeAlone = false;
        };

        /// <summary>
        /// The unit of a starting force that has <paramref name="profile"/>: its type's, its equipment's own, or for
        /// another file of a type, and for a saved game's unit, the type alone.
        /// </summary>
        std::optional<Unit> unitOf(const std::string& profile) const
        {
            if (std::optional<std::string> type = typeOf(profile); type.has_value())
            {
                return Unit{.unit = {.Type = *std::move(type)}};
            }

            const auto saved = _saved.find(profile);
            const std::optional<std::string> text = saved != _saved.end() ? std::optional(saved->second)
                                                    : isFileName(profile) ? _stock.profile(profile)
                                                                          : std::nullopt;

            if (!text.has_value())
            {
                return std::nullopt;
            }

            if (std::optional<UnitOfProfile> own = unitOfProfile(_stock, *text); own.has_value())
            {
                if (std::optional<std::string> type = typeOf(own->stock); type.has_value())
                {
                    return Unit{.unit = {.Type = *std::move(type), .Equipment = std::move(own->equipment)}};
                }
            }

            std::optional<std::string> type = nearestTypeOf(*text);
            return type.has_value() ? std::optional(Unit{.unit = {.Type = *std::move(type)}, .isTypeAlone = true})
                                    : std::nullopt;
        }

    private:
        static std::optional<std::string> in(const std::map<std::string, std::string>& names, std::string_view file)
        {
            const auto found = names.find(lower(file));
            return found != names.end() ? std::optional(found->second) : std::nullopt;
        }

        /// <summary>
        /// The type of the unit whose text is <paramref name="profile"/>. A 'Mech's three variants have one body, and so do
        /// some vehicles, such as the Light Transport and the Armored Car.
        /// </summary>
        std::optional<std::string> nearestTypeOf(const std::string& profile) const
        {
            if (_bodies.empty())
            {
                for (const NamedUnitType& type : namedUnitTypes())
                {
                    _bodies.emplace_back(type.name, Body(_stock.profile(type.profiles.own).value_or(std::string())));
                }
            }

            const Body body(profile);
            std::optional<std::string> nearest;
            int32_t most = 0;

            for (const auto& [type, its] : _bodies)
            {
                const int32_t alike = !body.number.has_value() || its.number != body.number
                                          ? 0
                                          : 1 + (its.variant == body.variant ? 1 : 0) + (its.name == body.name ? 1 : 0);

                if (alike > most)
                {
                    most = alike;
                    nearest = type;
                }
            }

            return nearest;
        }

        /// <summary>What the text of a unit says of its body.</summary>
        struct Body
        {
            explicit Body(const std::string& profile)
            {
                constexpr std::string_view Block = "General";
                const FitText unit(profile);
                number = unit.number(Block, "Chassis");
                variant = unit.number(Block, "NameVariant");
                name = unit.find(Block, "Name");
            }

            std::optional<double> number;
            std::optional<double> variant;
            std::optional<std::string> name;
        };

        MissionStock& _stock;
        SavedUnits _saved;
        /// <summary>The types' bodies, once one is asked for.</summary>
        mutable std::vector<std::pair<std::string, Body>> _bodies;
        std::map<std::string, std::string> _types;
        std::map<std::string, std::string> _pilots;
    };

    /// <summary>
    /// The force of <paramref name="file"/> by its names, into <paramref name="start"/>; the rest, and what is more than a
    /// player may have, goes to its notInForce.
    /// </summary>
    void readForce(const MCForceFile& file, const StockNames& names, SoloStart& start)
    {
        MCMissionForce& force = start.force;
        UnnamedThings& unnamed = start.notInForce;

        for (const std::string& profile : file.Pilots)
        {
            if (std::optional<std::string> pilot = names.pilotOf(profile);
                pilot.has_value() && !std::ranges::contains(force.Pilots, *pilot))
            {
                force.Pilots.push_back(*std::move(pilot));
            }
            else
            {
                unnamed.add(profile);
            }
        }

        int32_t owned = 0;

        for (const std::vector<MCProfileCount>& entries : {file.Mechs, file.Vehicles})
        {
            for (const MCProfileCount& entry : entries)
            {
                const int32_t copies = std::clamp(entry.Count, 0, MCForceLimit::Copies);
                std::optional<StockNames::Unit> found = copies > 0 ? names.unitOf(entry.Profile) : std::nullopt;
                const int32_t kept = found.has_value() ? (std::min)(copies, MCForceLimit::Owned - owned) : 0;

                if (kept < copies)
                {
                    unnamed.add(entry.Profile, copies - kept);
                }

                if (kept > 0)
                {
                    found->unit.Number = kept;
                    owned += kept;
                    force.Units.push_back(std::move(found->unit));

                    if (found->isTypeAlone)
                    {
                        start.notStandard.add(entry.Profile, kept);
                    }
                }
            }
        }

        for (const MCPartCount& entry : file.Parts)
        {
            const int32_t copies = std::clamp(entry.Count, 0, MCForceLimit::Copies);
            const std::optional<std::string> name = names.partOf(entry.MasterID);

            if (copies == 0)
            {
                continue;
            }

            if (!name.has_value())
            {
                unnamed.add(partFileOf(entry.MasterID), copies);
                continue;
            }

            const auto line = std::ranges::find(force.Parts, *name, &MCNamedCount::Name);
            int32_t& count =
                (line != force.Parts.end() ? *line : force.Parts.emplace_back(MCNamedCount{.Name = *name, .Count = 0}))
                    .Count;
            count = (std::min)(count + copies, MCForceLimit::Copies);
        }
    }

    /// <summary>A thing in a shop.</summary>
    struct ShopThing
    {
        enum class Kind : uint8_t
        {
            Unit,
            Part,
            Pilot
        };

        Kind kind = Kind::Unit;
        /// <summary>Its file as the shop has it, and in lower case; a part's number.</summary>
        std::string file;
        std::string key;
        /// <summary>Its name in a mission's text; none for one that has none.</summary>
        std::optional<std::string> name;
        int32_t count = MCShopCount::None;
    };

    /// <summary>What <paramref name="shop"/> has for sale, each thing once.</summary>
    std::vector<ShopThing> thingsIn(const MCShopFile& shop, const StockNames& names)
    {
        std::vector<ShopThing> things;
        std::map<std::pair<ShopThing::Kind, std::string>, size_t> places;
        const auto add = [&things, &places](ShopThing thing)
        {
            // More than a campaign could buy is no limit, as any negative number is.
            const bool hasLimit = thing.count >= 0 && thing.count <= MCForceLimit::Copies;
            thing.count = hasLimit ? thing.count : MCShopCount::NoLimit;
            thing.key = lower(thing.file);

            if (thing.count == MCShopCount::None)
            {
                return;
            }

            const auto [place, isNew] = places.try_emplace(std::pair(thing.kind, thing.key), things.size());

            if (isNew)
            {
                things.push_back(std::move(thing));
            }

            // Two lines of one thing sell what both have.
            else if (int32_t& count = things[place->second].count; thing.kind != ShopThing::Kind::Pilot)
            {
                const bool isLimited = count != MCShopCount::NoLimit && thing.count != MCShopCount::NoLimit;
                count = isLimited ? (std::min)(count + thing.count, MCForceLimit::Copies) : MCShopCount::NoLimit;
            }
        };

        const auto addUnit = [&add, &names](const MCProfileCount& unit)
        {
            add({.kind = ShopThing::Kind::Unit,
                 .file = unit.Profile,
                 .key = {},
                 .name = names.typeOf(unit.Profile),
                 .count = unit.Count});
        };

        for (const MCShopFile::MCMech& mech : shop.Mechs)
        {
            std::ranges::for_each(mech, addUnit);
        }

        std::ranges::for_each(shop.Vehicles, addUnit);

        for (const MCPartCount& part : shop.Parts)
        {
            add({.kind = ShopThing::Kind::Part,
                 .file = partFileOf(part.MasterID),
                 .key = {},
                 .name = names.partOf(part.MasterID),
                 .count = part.Count});
        }

        for (const std::string& pilot : shop.Pilots)
        {
            add({.kind = ShopThing::Kind::Pilot,
                 .file = pilot,
                 .key = {},
                 .name = names.pilotOf(pilot),
                 .count = PILOT_FOR_SALE});
        }

        return things;
    }

    /// <summary>A shop as one of the starts' with changes, and what of it they can't say.</summary>
    struct ShopChanges
    {
        MCMissionShop shop;
        UnnamedThings unnamed;

        /// <summary>How far it is from the start's.</summary>
        std::pair<int32_t, size_t> distance() const
        {
            return {unnamed.count, shop.Units.size() + shop.Parts.size() + shop.Pilots.size()};
        }
    };

    /// <summary>
    /// What makes <paramref name="sold"/> of <paramref name="start"/>; none when something would have to go that a text has
    /// no name for.
    /// </summary>
    std::optional<ShopChanges> changesFrom(const std::vector<ShopThing>& start, const std::vector<ShopThing>& sold)
    {
        ShopChanges changes;
        const auto put = [&changes](const ShopThing& thing, int32_t count)
        {
            std::vector<MCNamedCount>& lines = thing.kind == ShopThing::Kind::Unit   ? changes.shop.Units
                                               : thing.kind == ShopThing::Kind::Part ? changes.shop.Parts
                                                                                     : changes.shop.Pilots;
            lines.push_back({.Name = *thing.name, .Count = count});
        };

        std::map<std::pair<ShopThing::Kind, std::string>, const ShopThing*> before;

        for (const ShopThing& thing : start)
        {
            before.emplace(std::pair(thing.kind, thing.key), &thing);
        }

        for (const ShopThing& thing : sold)
        {
            const auto found = before.find(std::pair(thing.kind, thing.key));
            const bool isThere = found != before.end();
            const bool isSame = isThere && found->second->count == thing.count;

            if (!isSame && thing.name.has_value())
            {
                put(thing, thing.count);
            }
            else if (!isSame)
            {
                changes.unnamed.add(thing.file);
            }

            // One without a name whose number differs would have to go.
            if (isThere && (isSame || thing.name.has_value()))
            {
                before.erase(found);
            }
        }

        // In the start's order.
        for (const ShopThing& thing : start)
        {
            if (!before.contains(std::pair(thing.kind, thing.key)))
            {
                continue;
            }

            if (!thing.name.has_value())
            {
                return std::nullopt;
            }

            put(thing, MCShopCount::None);
        }

        return changes;
    }
}

std::vector<ForceMistake> mistakesInForces(const MCMissionSource& mission)
{
    const bool hasEquipment = std::ranges::any_of(
        mission.Units, [](const MCMissionUnitSource& unit)
        { return unit.Equipment.has_value() || !unit.UnitFile.empty() || !unit.PilotFile.empty() || unit.Body != 0; });
    const bool hasSalvage =
        std::ranges::any_of(mission.Buildings,
                            [](const MCMissionBuilding& building) { return !building.Salvage.empty(); }) ||
        std::ranges::any_of(
            mission.Events, [](const MCMissionEvent& event)
            { return std::ranges::any_of(event.Do, [](const MCEventAction& act) { return !act.Parts.empty(); }); });
    // The game's files are only read for a mission that has any.
    return hasEquipment || hasSalvage || !mission.TrainCars.empty() || mission.Force != MCMissionForce{} ||
                   mission.Shop != MCMissionShop{}
               ? ForceChecks(mission).run()
               : std::vector<ForceMistake>();
}

CString ownFilesRefusal(const std::vector<OwnFile>& files, const CString& name)
{
    CString message;

    for (const OwnFile& file : files)
    {
        const CString named = file.path.Mid(file.path.ReverseFind('\\') + 1);
        const std::optional<std::string> owner =
            isOwnName(lower(static_cast<LPCTSTR>(named.Left(named.ReverseFind('.'))))) ? ownerOf(file.text)
                                                                                       : std::nullopt;

        // Another mission's, that a unit of this one names: that mission's next save would take it away.
        if (owner.has_value() && *owner != lower(static_cast<LPCTSTR>(name)) && isMissionThere(*owner))
        {
            message.Format(
                "%s is a file of the mission %s. A save of that mission can remove it. Copy the file, and give "
                "the copy a name of your own. Then write that name in \"unit file\".",
                static_cast<LPCTSTR>(named), owner->c_str());
            break;
        }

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

namespace
{
    /// <summary>What a save of <paramref name="map"/> says that <see cref="mistakesInForces"/> stop; empty for none.</summary>
    CString forceRefusal(EditorMap& map)
    {
        // One the player pastes or sets in the window: the text has its own check.
        const auto joining =
            std::ranges::count_if(map.movers, [&map](const EditorObject* object)
                                  { return map.isJoiningUnit(static_cast<const MoverObject&>(*object)); });

        if (const std::optional<std::string> mistake = MCJoiningMistake(joining, map.dropZones.size());
            mistake.has_value())
        {
            return mistake->c_str();
        }

        if (const CString refusal = placesRefusal(map); !refusal.IsEmpty())
        {
            return refusal;
        }

        const bool hasEquipment = std::ranges::any_of(map.movers,
                                                      [](const EditorObject* object)
                                                      {
                                                          const auto& unit = static_cast<const MoverObject&>(*object);
                                                          return unit.equipment.has_value() || !unit.unitFile.empty() ||
                                                                 !unit.pilotFile.empty() || unit.body != 0;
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
}

CString missionRefusal(EditorMap& map, const CString& name)
{
    const CString refusal = forceRefusal(map);
    return refusal.IsEmpty() ? ownFilesRefusal(map.ownFiles(name), name) : refusal;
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
    const auto making = [&maker, &name]() -> ProfileMaker& { return maker.has_value() ? *maker : maker.emplace(name); };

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

        const std::string stock = unitProfileOf(unit);
        const std::optional<bool> isVehicle =
            map.isJoiningUnit(unit) ? std::optional(objectIdClass(unit.id) != OBJECT_CLASS_MECH) : std::nullopt;

        if (std::string profile = making().make(stock, *unit.equipment, isVehicle); profile != stock)
        {
            own.ofUnits[&unit] = std::move(profile);
        }
    }

    own.files = maker.has_value() ? maker->takeFiles() : std::vector<OwnFile>();

    if (const std::vector<NamedFile> named = filesNamedOn(map); !named.empty())
    {
        const MissionStock& stock = making().stock();
        std::ranges::move(addedAmong(named, stock), std::back_inserter(own.files));

        for (OwnFile& file : savesAmong(named, stock))
        {
            if (!std::ranges::contains(own.files, file.path, &OwnFile::path))
            {
                own.files.push_back(std::move(file));
            }
        }
    }

    std::ranges::move(addedScriptsOf(map), std::back_inserter(own.files));
    return own;
}

std::vector<int32_t> bodiesOf(const EditorMap& map)
{
    std::vector<int32_t> bodies;
    std::ranges::transform(map.unitsAsWritten, std::back_inserter(bodies), &MoverObject::body);
    return bodies;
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
    std::set<std::string> taken = pilotsTaken(stock, static_cast<const SingleMap&>(map).force, files);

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
            if (canJoin(pilot, taken) && (chosen == nullptr || distance(pilot) < distance(*chosen)))
            {
                chosen = &pilot;
            }
        }

        if (chosen != nullptr)
        {
            files[i] = chosen->profile;
            taken.insert(lower(chosen->profile));
        }
    }

    return files;
}

std::vector<OwnFile> addedFilesOf(const EditorMap& map)
{
    const std::vector<NamedFile> named = filesNamedOn(map);
    std::vector<OwnFile> files = named.empty() ? std::vector<OwnFile>() : addedAmong(named, MissionStock());
    std::ranges::move(addedScriptsOf(map), std::back_inserter(files));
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

SoloStart soloStartOf(MissionStock& stock, std::string_view start, std::string_view purchases, MCShopStart base,
                      const SavedUnits& saved)
{
    const StockNames names(stock, saved);
    SoloStart read{.base = base};
    readForce(MCForceOf(start), names, read);
    const std::vector<ShopThing> sold = thingsIn(MCShopOf(purchases), names);
    std::optional<ShopChanges> nearest;

    for (const MCShopStart from :
         {base, base == MCShopStart::Clan ? MCShopStart::InnerSphere : MCShopStart::Clan, MCShopStart::Nothing})
    {
        std::optional<ShopChanges> changes = changesFrom(thingsIn(stock.shop(from), names), sold);

        if (changes.has_value() && (!nearest.has_value() || changes->distance() < nearest->distance()))
        {
            // Of the technology bases' it's the base that says which.
            const bool isNothing = from == MCShopStart::Nothing;
            changes->shop.Start = isNothing ? std::optional(static_cast<int32_t>(from)) : std::nullopt;
            read.base = isNothing ? base : from;
            nearest = std::move(changes);
        }
    }

    // One is always there: nothing has to go from an empty shop.
    if (nearest.has_value())
    {
        read.shop = std::move(nearest->shop);
        read.notInShop = std::move(nearest->unnamed);
    }

    return read;
}

CString ownProfilesToPack(const EditorMap& map, const CString& name)
{
    std::vector<CString> paths;

    for (const OwnFile& file : map.ownFiles(name))
    {
        // The shop is in the save game.
        if (file.path.Right(static_cast<int>(PROFILE_EXTENSION.size())) == PROFILE_EXTENSION.data())
        {
            paths.push_back(file.path);
        }
    }

    if (const std::vector<NamedFile> named = filesNamedOn(map); !named.empty())
    {
        const MissionStock stock;

        for (const NamedFile& file : named)
        {
            const bool isLoose = file.isPilot ? stock.isLoosePilot(file.name) : stock.isLooseProfile(file.name);

            if (isLoose && !std::ranges::contains(paths, file.path()))
            {
                paths.push_back(file.path());
            }
        }
    }

    CString lines;

    for (const CString& path : paths)
    {
        lines += path.Mid(EditorDataPath().GetLength() + 1) + "\n";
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
