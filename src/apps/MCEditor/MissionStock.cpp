#include "stdafx.h"
#include "MissionStock.h"

#include "EditorFiles.h"
#include "MissionScriptText.h"
#include "lib/MCFitText.h"
#include "lib/packet.h"
#include "mission/MCMissionSource.h"
#include "mission/MCUnitEquipment.h"
#include "object/MCBaseObject.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>

namespace
{
    constexpr std::string_view PARTS_TABLE = "data\\objects\\compbas.csv";
    constexpr std::string_view PROFILES_FOLDER = "data\\missions\\profiles";
    constexpr std::string_view PILOTS_FOLDER = "data\\missions\\warriors";
    constexpr std::string_view PROFILE_EXTENSION = ".fit";
    /// <summary>The game's types, by their numbers.</summary>
    constexpr const char* BODIES = "data\\objects\\object2.pak";
    /// <summary>1998's two shops, under Teditor, by <see cref="MCShopStart"/>.</summary>
    constexpr std::string_view SHOP_FILES[] = {"teditor\\issolo.pur", "teditor\\clansolo.pur"};

    std::string profilePathOf(std::string_view name)
    {
        return std::format("{}\\{}{}", PROFILES_FOLDER, name, PROFILE_EXTENSION);
    }

    std::string pilotPathOf(std::string_view name)
    {
        return std::format("{}\\{}{}", PILOTS_FOLDER, name, PROFILE_EXTENSION);
    }

    /// <summary>
    /// Whether <paramref name="pilot"/> has all that the game reads of one of the player's (MCLogWarriorList::AddWarrior):
    /// it stops at one without.
    /// </summary>
    bool isPlayers(const MCFitText& pilot)
    {
        constexpr std::string_view General = "General";
        constexpr std::array<std::string_view, 8> Entries = {"Name",       "NameIndex",  "Callsign", "Picture",
                                                             "pilotVideo", "pilotAudio", "Brain",    "paintScheme"};
        return std::ranges::all_of(Entries, [&](std::string_view entry)
                                   { return !pilot.Value(General, entry).value_or(std::string()).empty(); }) &&
               pilot.HasBlock("PersonalityTraits") && pilot.HasBlock("Skills");
    }

    bool isLooseAlone(const GameFiles& files, const std::string& path)
    {
        return files.isLoose(path) && !files.isArchived(path);
    }
}

MissionStock::MissionStock() : _files(EditorGamePath())
{
}

std::optional<std::string> MissionStock::read(std::string_view gamePath) const
{
    const std::optional<std::vector<uint8_t>> bytes = _files.read(gamePath);
    return bytes.has_value() ? std::optional(std::string(bytes->begin(), bytes->end())) : std::nullopt;
}

MCRefitRules::MCComponents MissionStock::parts()
{
    if (!_parts.has_value())
    {
        const std::optional<std::string> table = read(PARTS_TABLE);
        _parts = table.has_value() ? MCMasterComponentsOf(*table) : std::vector<MCMasterComponent>();
    }

    return *_parts;
}

std::vector<std::string> MissionStock::partNames()
{
    return MCPartNames(parts());
}

std::optional<std::string> MissionStock::profile(std::string_view name) const
{
    return read(profilePathOf(name));
}

bool MissionStock::hasProfile(std::string_view name) const
{
    return has(profilePathOf(name));
}

std::optional<bool> MissionStock::isMechBody(int32_t number) const
{
    PacketFile types;

    if (types.open(_files.folder() + BODIES) != NO_ERR || number < 0 || number >= types.getNumPackets())
    {
        return std::nullopt;
    }

    const std::vector<uint8_t> type = PacketBytes(types, number);
    const int32_t kind =
        FitText({reinterpret_cast<const char*>(type.data()), type.size()}).whole("ObjectClass", "ObjectTypeNum");
    const bool isMech = kind == static_cast<int32_t>(MCObjectClass::BattleMech);
    return isMech || kind == static_cast<int32_t>(MCObjectClass::GroundVehicle) ? std::optional(isMech) : std::nullopt;
}

bool MissionStock::hasPilot(std::string_view name) const
{
    return has(pilotPathOf(name));
}

bool MissionStock::isPlayersPilot(std::string_view name) const
{
    const std::optional<std::string> text = read(pilotPathOf(name));
    return text.has_value() && isPlayers(MCFitText(*text));
}

std::optional<std::string> MissionStock::addedProfile(std::string_view name) const
{
    return added(profilePathOf(name));
}

std::optional<std::string> MissionStock::addedPilot(std::string_view name) const
{
    return added(pilotPathOf(name));
}

bool MissionStock::isLooseProfile(std::string_view name) const
{
    return isLooseAlone(_files, profilePathOf(name));
}

bool MissionStock::isLoosePilot(std::string_view name) const
{
    return isLooseAlone(_files, pilotPathOf(name));
}

bool MissionStock::has(const std::string& path) const
{
    // A save copies an added map's, so it has to be one that reads.
    return _files.isLoose(path) || _files.isArchived(path) || read(path).has_value();
}

std::optional<std::string> MissionStock::added(const std::string& path) const
{
    return _files.isLoose(path) || _files.isArchived(path) ? std::nullopt : read(path);
}

const std::vector<MissionStock::Pilot>& MissionStock::pilots()
{
    if (_pilots.has_value())
    {
        return *_pilots;
    }

    _pilots.emplace();

    for (const MCShopStart start : {MCShopStart::InnerSphere, MCShopStart::Clan})
    {
        for (const std::string& profile : shop(start).Pilots)
        {
            const std::optional<std::string> text = read(pilotPathOf(profile));
            const MCFitText pilot(text.value_or(std::string()));
            const std::string callsign = pilot.Value("General", "Callsign").value_or("");

            if (isPlayers(pilot) && !std::ranges::contains(*_pilots, callsign, &Pilot::callsign))
            {
                _pilots->push_back({.callsign = callsign,
                                    .profile = profile,
                                    .rank = wholeNumberOf(pilot.Value("General", "Rank").value_or("")).value_or(0)});
            }
        }
    }

    return *_pilots;
}

std::expected<std::string, std::string> MissionStock::pilotNamed(std::string_view callsign)
{
    std::vector<std::string_view> names;

    for (const Pilot& pilot : pilots())
    {
        if (MCIsSameName(pilot.callsign, callsign))
        {
            return pilot.profile;
        }

        // A pilot has one name.
        if (MCIsSameName(pilot.profile, callsign))
        {
            return std::unexpected(std::format("the name of the pilot \"{}\" is \"{}\"", callsign, pilot.callsign));
        }

        names.push_back(pilot.callsign);
    }

    // The game has another file of some of them, with other skills. One that's not in an archive would have to go with a
    // copy of the mission.
    if (isFileName(callsign) && _files.isArchived(pilotPathOf(callsign)) && isPlayersPilot(callsign))
    {
        std::string profile(callsign);
        std::ranges::transform(profile, profile.begin(),
                               [](unsigned char letter) { return static_cast<char>(std::toupper(letter)); });
        return profile;
    }

    const std::optional<std::string_view> nearest = MCNearestWord(callsign, names);
    return std::unexpected(std::format("there is no pilot \"{}\"{}", callsign,
                                       nearest.has_value() ? std::format("; did you mean \"{}\"?", *nearest) : ""));
}

MCShopFile MissionStock::shop(MCShopStart start) const
{
    if (start == MCShopStart::Nothing)
    {
        return {};
    }

    return MCShopOf(read(SHOP_FILES[static_cast<size_t>(start)]).value_or(""));
}

CString MissionStock::shopPath(MCShopStart start)
{
    return EditorGamePath() + "\\" + std::string(SHOP_FILES[static_cast<size_t>(start)]).c_str();
}

std::vector<std::string> MissionStock::looseProfiles()
{
    return GameFiles(EditorDataPath()).looseNames(PROFILES_FOLDER, PROFILE_EXTENSION);
}
