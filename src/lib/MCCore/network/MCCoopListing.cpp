#include "stdafx.h"
#include "network/MCCoopListing.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopPackages.h"
#include "logistics/MCCoopRoom.h"
#include "logistics/MCCoopRows.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCSaves.h"
#include "main/MCFanCampaign.h"
#include "main/MCLogistics.h"
#include "network/MCCoopSeatMessages.h"

#include <array>
#include <mutex>
#include <set>
#include <utility>

namespace
{
    /// <summary>A byte's bits, and a byte's mask, in a session's words.</summary>
    constexpr uint32_t ByteBits = 8;
    constexpr uint32_t ByteMask = 0xff;

    /// <summary>The words' mark's letters, the first its lowest byte.</summary>
    constexpr std::array<char, 4> MarkLetters = {'C', 'O', 'O', 'P'};

    /// <summary>The first word of a co-op room's session: its mark's letters, a byte each.</summary>
    constexpr uint32_t MarkWord()
    {
        uint32_t word = 0;

        for (size_t at = 0; at < MarkLetters.size(); at++)
        {
            word |= static_cast<uint32_t>(static_cast<unsigned char>(MarkLetters[at])) << (at * ByteBits);
        }

        return word;
    }

    constexpr uint32_t Mark = MarkWord();

    /// <summary>
    /// The second word's bytes: the campaign's number (its planet's, from 1: 0 is none; a fan campaign's, from
    /// FirstFan), its operation's and its mission's; the fourth is a fan campaign's package's (MCCoopPackages::ListedAs),
    /// 0 for 1998's.
    /// </summary>
    constexpr uint32_t CampaignByte = 0;
    constexpr uint32_t OperationByte = 1;
    constexpr uint32_t MissionByte = 2;
    constexpr uint32_t PackageByte = 3;
    /// <summary>The first word's number of a fan campaign's first slot: past 1998's two.</summary>
    constexpr int32_t FirstRelease = 1;
    constexpr int32_t FirstFan = FirstRelease + MCCoopPlanets;
    /// <summary>What LAN's list calls a fan campaign whose package this game has never heard of.</summary>
    constexpr std::string_view UnknownFanCampaign = "Fan campaign";
    /// <summary>How many distinct bad co-op words LAN's reader logs (FromLan): a LAN session can say any.</summary>
    constexpr size_t MostBadWordsSaid = 64;

    uint32_t ByteOf(uint32_t word, uint32_t at)
    {
        return (word >> (at * ByteBits)) & ByteMask;
    }

    uint32_t AsByte(uint32_t value, uint32_t at)
    {
        return (value & ByteMask) << (at * ByteBits);
    }

    /// <summary>The campaign of planet <paramref name="planet"/> (one of a campaign's two slots).</summary>
    MCSaves::MCCampaign CampaignOfPlanet(int32_t planet)
    {
        return MCCoopRows::CampaignOf(MCCoopCopy{.Planet = planet});
    }

    bool IsPlanet(int64_t planet)
    {
        return planet >= 0 && planet < MCCoopPlanets;
    }

    /// <summary>
    /// A campaign's name as the lists carry it: its title, or a fan campaign's shorter one when that's past what the
    /// games service takes ("DH Expansion" for "Darkest Hours: Expansion Campaign").
    /// </summary>
    std::string ListedName(MCSaves::MCCampaign campaign, const std::optional<std::string>& package)
    {
        std::string title = MCCoopRows::TitleOf(campaign, package);
        return title.size() <= MCServiceCampaignMost
                   ? std::move(title)
                   : MCMainMenuModel::NamesOf(campaign, package, MCMainMenuModel::KnownPackages()).Short;
    }
}

auto MCCoopListings::Hosted() -> std::optional<MCHosted>
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();

    if (logistics == nullptr || !logistics->Room.Made() ||
        !MCCoopRoom::MissionOf(logistics->Room.LoadedMission).has_value() || !session.has_value() ||
        !session->get().Hosting || session->get().Campaign.Id.empty())
    {
        return std::nullopt;
    }

    return Of(session->get().Campaign.Planet, session->get().Campaign.Mission, MCFanCampaign::InPlayId());
}

auto MCCoopListings::Of(int32_t planet, int32_t mission, const std::optional<std::string>& package)
    -> std::optional<MCHosted>
{
    // Read once for each mission the room moves to (the host's room asks every frame), on the game's thread.
    static std::optional<std::tuple<int32_t, int32_t, std::optional<std::string>>> readFor;
    static std::optional<MCHosted> read;

    if (const std::tuple asked{planet, mission, package}; readFor != asked)
    {
        readFor = asked;
        read.reset();

        if (!IsPlanet(planet))
        {
            SDL_Log("Co-op listing: planet %d isn't one of a campaign's; the room is listed as a match", planet);
            return read;
        }

        const MCSaves::MCCampaign campaign = CampaignOfPlanet(planet);
        const MCSaves::MCSave named = MCSaves::CampaignMission(campaign, package, mission);

        if (!named.Read || !MCIsCoopNumber(named.Operation) || !MCIsCoopNumber(named.Mission))
        {
            SDL_Log("Co-op listing: planet %d's mission %d isn't one the lists can name (read: %d, operation %d, "
                    "mission %d); the room is listed as a match",
                    planet, mission, named.Read ? 1 : 0, named.Operation, named.Mission);
            return read;
        }

        read = MCHosted{.Planet = planet,
                        .Listing = MCCoopListing{.Campaign = ListedName(campaign, package),
                                                 .Operation = named.Operation,
                                                 .Mission = named.Mission},
                        .Package = package};
    }

    return read;
}

auto MCCoopListings::LanWords(const std::optional<MCHosted>& hosted) -> MCLanWords
{
    if (!hosted.has_value())
    {
        return {};
    }

    const bool fan = hosted->Package.has_value();
    return MCLanWords{
        .Mark = Mark,
        .Facts = AsByte(static_cast<uint32_t>(hosted->Planet + (fan ? FirstFan : FirstRelease)), CampaignByte) |
                 AsByte(static_cast<uint32_t>(hosted->Listing.Operation), OperationByte) |
                 AsByte(static_cast<uint32_t>(hosted->Listing.Mission), MissionByte) |
                 AsByte(fan ? MCCoopPackages::ListedAs(*hosted->Package) : 0, PackageByte)};
}

std::optional<MCCoopListing> MCCoopListings::FromLan(const MCLanWords& words)
{
    if (words.Mark != Mark)
    {
        return std::nullopt;
    }

    const auto campaign = static_cast<int32_t>(ByteOf(words.Facts, CampaignByte));
    const bool fan = campaign >= FirstFan;
    const int32_t planet = campaign - (fan ? FirstFan : FirstRelease);
    const auto operation = static_cast<int32_t>(ByteOf(words.Facts, OperationByte));
    const auto mission = static_cast<int32_t>(ByteOf(words.Facts, MissionByte));

    if (!IsPlanet(planet) || !MCIsCoopNumber(operation) || !MCIsCoopNumber(mission))
    {
        // Said once for each such word, the first MostBadWordsSaid of them (a LAN session can say any): LAN's list reads
        // its sessions every two seconds.
        static std::mutex lock;
        static std::set<uint32_t> said;
        const std::scoped_lock held(lock);

        if (said.size() < MostBadWordsSaid && said.insert(words.Facts).second)
        {
            SDL_Log(
                "Co-op listing: a LAN session's co-op words (0x%08x) name no campaign mission; it's listed as a match",
                words.Facts);
        }

        return std::nullopt;
    }

    std::string name;

    if (fan)
    {
        const std::optional<std::string> package =
            MCCoopPackages::ListedBy(static_cast<uint8_t>(ByteOf(words.Facts, PackageByte)));
        name = package.has_value() ? ListedName(CampaignOfPlanet(planet), package) : std::string(UnknownFanCampaign);
    }
    else
    {
        name = MCMainMenuModel::TitleOf(CampaignOfPlanet(planet));
    }

    return MCCoopListing{.Campaign = std::move(name), .Operation = operation, .Mission = mission};
}
