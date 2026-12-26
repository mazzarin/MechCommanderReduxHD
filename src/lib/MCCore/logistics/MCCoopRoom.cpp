#include "stdafx.h"
#include "logistics/MCCoopRoom.h"

#include "MCPort.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "logistics/MCMatchMaps.h"
#include "main/MCFanCampaign.h"
#include "main/MCGamePaths.h"
#include "network/MCMapPacket.h"
#include "network/MCMatchFeatures.h"

namespace
{
    /// <summary>The room packet's block that names its mission and map.</summary>
    constexpr std::string_view MultiplayerHeading = "[Multiplayer]";
    /// <summary>A room packet's lines end as 1998's do.</summary>
    constexpr std::string_view LineEnd = "\r\n";
    /// <summary>The packet of a room packet's facts (its FIT text) and of its description.</summary>
    constexpr int32_t FactsPacket = 0;
    constexpr int32_t DescriptionPacket = 1;

    /// <summary>
    /// In a packet's name, a fan campaign's package after its mission, in brackets: its id, a dash and its key's eight hex
    /// digits ("(dh42-1a2b3c4d)"), all of it what a player's data answer may name a file by (MCDataPathSayable).
    /// </summary>
    constexpr char PackageOpens = '(';
    constexpr char PackageCloses = ')';
    constexpr char KeyMark = '-';
    constexpr size_t KeyDigits = 8;
    constexpr int KeyBase = 16;
    /// <summary>The packet's [Multiplayer] line naming its package as the game that wrote it has it.</summary>
    constexpr std::string_view PackageLineFormat = "st CoopPackage = \"{}-{:08x}\"{}";

    /// <summary><paramref name="text"/> in capitals.</summary>
    std::string Upper(std::string_view text)
    {
        std::string upper(text);
        std::ranges::transform(upper, upper.begin(),
                               [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return upper;
    }

    /// <summary>
    /// <paramref name="text"/> in lower case: how a co-op packet names its mission, however the campaign spells it (the
    /// expansion's are in capitals).
    /// </summary>
    std::string Lower(std::string_view text)
    {
        std::string lower(text);
        std::ranges::transform(lower, lower.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return lower;
    }

    /// <summary>Every packet of room packet <paramref name="path"/>; none when it can't be read.</summary>
    std::optional<std::vector<std::vector<uint8_t>>> ReadPackets(const std::string& path)
    {
        MCPacketFile file;

        if (file.Open(path) != 0)
        {
            return std::nullopt;
        }

        std::vector<std::vector<uint8_t>> packets;

        for (int32_t packet = 0; packet < file.GetNumPackets(); ++packet)
        {
            if (file.SeekPacket(packet) != 0)
            {
                SDL_Log("Co-op room: packet %d of %s can't be read", packet, path.c_str());
                return std::nullopt;
            }

            std::vector<uint8_t> bytes(static_cast<size_t>(file.GetPacketSize()));

            if (file.Read(bytes) != static_cast<int32_t>(bytes.size()))
            {
                SDL_Log("Co-op room: packet %d of %s is short", packet, path.c_str());
                return std::nullopt;
            }

            packets.push_back(std::move(bytes));
        }

        return packets;
    }

    /// <summary>The path of the room packet named <paramref name="name"/>.</summary>
    std::string PacketPath(std::string_view name)
    {
        return GamePath(SavePath, name, MCMatchMapExtension);
    }

    /// <summary>
    /// The co-op room packet of <paramref name="mission"/>: the template's packets, its facts naming the mission and its
    /// description the mission's name; none when they can't be made.
    /// </summary>
    std::optional<std::vector<std::vector<uint8_t>>> CoopPackets(std::string_view mission)
    {
        const std::optional<std::string> facts = MCCoopRoom::PacketText(mission);
        std::optional<std::vector<std::vector<uint8_t>>> packets = ReadPackets(PacketPath(MCCoopRoom::TemplatePacket));

        if (!facts.has_value() || !packets.has_value() || packets->size() <= DescriptionPacket)
        {
            return std::nullopt;
        }

        (*packets)[FactsPacket].assign(facts->begin(), facts->end());
        const std::string description = std::format("{}{}", Upper(mission), LineEnd);
        (*packets)[DescriptionPacket].assign(description.begin(), description.end());
        return packets;
    }
}

namespace
{
    /// <summary>The package <paramref name="text"/> names ("dh42-1a2b3c4d"); none when it doesn't name one.</summary>
    std::optional<MCCoopPackage> PackageIn(std::string_view text)
    {
        const size_t dash = text.find_last_of(KeyMark);

        if (dash == std::string_view::npos || text.size() - dash - 1 != KeyDigits)
        {
            return std::nullopt;
        }

        MCCoopPackage package{.Id = Lower(text.substr(0, dash))};
        const std::string_view digits = text.substr(dash + 1);
        const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), package.Key, KeyBase);
        return error == std::errc() && end == digits.data() + digits.size() && MCFanCampaign::IsId(package.Id)
                   ? std::optional(std::move(package))
                   : std::nullopt;
    }

    /// <summary>
    /// Writes the co-op room packet of <paramref name="mission"/>, from the data in play, as <paramref name="name"/> in the
    /// save folder, unless it is there so: whether it is there now.
    /// </summary>
    bool WriteAs(std::string_view mission, std::string_view name)
    {
        const std::optional<std::vector<std::vector<uint8_t>>> packets = CoopPackets(mission);

        if (!packets.has_value())
        {
            return false;
        }

        const std::string path = PacketPath(name);

        if (ReadPackets(path) == packets)
        {
            return true;
        }

        MCPacketFile out;

        if (out.Create(path) != 0)
        {
            SDL_Log("Co-op room: %s can't be written", path.c_str());
            return false;
        }

        out.Reserve(static_cast<int32_t>(packets->size()));

        for (size_t packet = 0; packet < packets->size(); ++packet)
        {
            out.WritePacket(static_cast<int32_t>(packet), (*packets)[packet], MCPacketStorage::Raw);
        }

        if (out.Finish() != 0)
        {
            SDL_Log("Co-op room: %s wasn't finished", path.c_str());
            return false;
        }

        SDL_Log("Co-op room: wrote %s for mission %.*s", path.c_str(), static_cast<int>(mission.size()),
                mission.data());
        return true;
    }
}

std::string MCCoopRoom::PacketName(std::string_view mission, const std::optional<MCCoopPackage>& package)
{
    return package.has_value() ? std::format("{}{}{}{}{}{:08x}{}", PacketPrefix, Upper(mission), PackageOpens,
                                             package->Id, KeyMark, package->Key, PackageCloses)
                               : std::format("{}{}", PacketPrefix, Upper(mission));
}

auto MCCoopRoom::Named(std::string_view packet) -> std::optional<MCNamed>
{
    const size_t folder = packet.find_last_of("\\/");
    std::string_view name = folder == std::string_view::npos ? packet : packet.substr(folder + 1);

    if (name.size() > MCMatchMapExtension.size() &&
        MCPort::StrICmp(name.substr(name.size() - MCMatchMapExtension.size()), MCMatchMapExtension) == 0)
    {
        name.remove_suffix(MCMatchMapExtension.size());
    }

    if (name.size() <= PacketPrefix.size() || MCPort::StrICmp(name.substr(0, PacketPrefix.size()), PacketPrefix) != 0)
    {
        return std::nullopt;
    }

    name.remove_prefix(PacketPrefix.size());
    const size_t mark = name.find(PackageOpens);

    if (mark == std::string_view::npos)
    {
        return MCNamed{.Mission = Lower(name)};
    }

    std::optional<MCCoopPackage> package =
        name.ends_with(PackageCloses) ? PackageIn(name.substr(mark + 1, name.size() - mark - 2)) : std::nullopt;

    if (mark == 0 || !package.has_value())
    {
        return std::nullopt;
    }

    return MCNamed{.Mission = Lower(name.substr(0, mark)), .Package = std::move(package)};
}

std::optional<std::string> MCCoopRoom::MissionOf(std::string_view packet)
{
    return Named(packet).transform([](MCNamed&& named) { return std::move(named.Mission); });
}

std::optional<std::string> MCCoopRoom::PacketText(std::string_view mission)
{
    MCFitIniFile missionFile;

    if (missionFile.Open(GamePath(MissionPath, mission, ".fit")) != 0 || missionFile.SeekBlock("Campaign") != 0)
    {
        SDL_Log("Co-op room: mission %.*s has no campaign block to read", static_cast<int>(mission.size()),
                mission.data());
        return std::nullopt;
    }

    const MCFitResult<std::string> map = missionFile.Read<std::string>("MapFile");
    const std::optional<std::vector<std::vector<uint8_t>>> packets = ReadPackets(PacketPath(TemplatePacket));

    if (!map.has_value() || !packets.has_value() || packets->empty())
    {
        SDL_Log("Co-op room: no packet for mission %.*s (its map file or the template %.*s can't be read)",
                static_cast<int>(mission.size()), mission.data(), static_cast<int>(TemplatePacket.size()),
                TemplatePacket.data());
        return std::nullopt;
    }

    // The template's [Multiplayer] block's lines in place of its own; the rest as it is.
    std::string text((*packets)[FactsPacket].begin(), (*packets)[FactsPacket].end());
    const size_t block = text.find(MultiplayerHeading);

    if (block == std::string::npos)
    {
        SDL_Log("Co-op room: the template %.*s has no multiplayer block", static_cast<int>(TemplatePacket.size()),
                TemplatePacket.data());
        return std::nullopt;
    }

    const size_t from = text.find('\n', block);
    const size_t to = text.find("\n[", from);
    const std::string name = Upper(mission);
    // Port-only (a 0.9.3 player's report): in lower case, as a guest has it from the packet's name (MissionOf): as the
    // campaign spells it, the host's packet of an expansion mission ("MCX0101") was another file than every guest's, whom
    // the room's data check then refused.
    std::string lines =
        std::format("st {} = \"{}\"{}st LongMissionName = \"{}\"{}st LongMapName = \"{}\"{}"
                    "st MapFileName = \"{}\"{}",
                    MCMissionNameKey, Lower(mission), LineEnd, name, LineEnd, *map, LineEnd, *map, LineEnd);
    // A fan campaign's, the package's files as this game has them with it; 1998's campaigns' packets stay byte for byte as
    // earlier builds write them, whose games play them together.
    const std::optional<MCCoopPackage> package = MCCoopPackages::InPlay();

    if (package.has_value())
    {
        lines += std::format(PackageLineFormat, package->Id, package->Key, LineEnd);
    }

    text.replace(from + 1, to == std::string::npos ? std::string::npos : to - from, lines);
    return MCRoomPacketWithKeys(
        text, MCMapPacketKeys{.Needs = MCNeedsWords(package.has_value() ? MCCoopPackageNeeds : MCCoopNeeds)});
}

std::optional<std::string> MCCoopRoom::Write(std::string_view mission)
{
    const std::optional<MCCoopPackage> package = MCCoopPackages::InPlay();

    // A package whose files aren't listed (a map maker's) can't be told to the other games.
    if (MCFanCampaign::InPlayId().has_value() && !package.has_value())
    {
        SDL_Log("Co-op room: the campaign %s doesn't list its files: no packet of it",
                MCFanCampaign::InPlayId()->c_str());
        return std::nullopt;
    }

    std::string name = PacketName(mission, package);
    return WriteAs(mission, name) ? std::optional(std::move(name)) : std::nullopt;
}

std::optional<std::string> MCCoopRoom::Provide(std::string_view fileName)
{
    const std::optional<MCNamed> named = Named(fileName);
    const std::optional<std::string> package =
        named.has_value() ? named->Package.transform([](const MCCoopPackage& asked) { return asked.Id; })
                          : std::nullopt;

    // A mission under way and a planning keep the data they began on, whatever the host asks about: their saves are its.
    if (MCCoopPackages::InUse() && package != MCFanCampaign::InPlayId())
    {
        SDL_Log("Co-op room: asked about %.*s with a mission or its planning under way: the data stay as they are",
                static_cast<int>(fileName.size()), fileName.data());
        return std::nullopt;
    }

    // The room's data are what its packet's mission is of: a match map's, and 1998's campaigns', the game's own.
    if (!named.has_value() || !named->Package.has_value())
    {
        MCCoopPackages::TakeOff();
    }

    if (!named.has_value())
    {
        return std::nullopt;
    }

    std::optional<std::string> lacking;

    if (named->Package.has_value())
    {
        lacking = MCCoopPackages::Lacking(*named->Package);

        // Another version is laid all the same, so its packet is written as this game has it, which the host's check
        // finds another file.
        if (std::string why; !MCCoopPackages::Lay(named->Package->Id, why))
        {
            return lacking.has_value() ? lacking : std::optional(std::move(why));
        }
    }

    // Written whenever asked (WriteAs leaves one as it would be written alone): a packet another build left, its needs not
    // this build's, would fail the room's data check (6 Dec's sweep: a guest's from before co-op needed ManyTurrets).
    if (!WriteAs(named->Mission, PacketName(named->Mission, named->Package)))
    {
        SDL_Log("Co-op room: asked about %.*s, which this game can't make", static_cast<int>(fileName.size()),
                fileName.data());
    }

    return lacking;
}
