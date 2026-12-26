// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "logistics/MCCampaignFiles.h"

#include "lib/MCFitText.h"
#include "lib/MCJsonText.h"
#include "lib/MCLz.h"
#include "platform/MCWindows1252.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstring>
#include <format>

using MCMapPackage::MCCampaignFacts;
using MCMapPackage::MCList;

namespace
{
    constexpr std::string_view ManifestPath = "campaign.json";
    // MechCommander's names and Desperate Measures': the game goes by the start file's planet, so each has the same.
    constexpr std::array<std::string_view, 2> MasterPaths = {"data/missions/mechcmdr1.fit",
                                                             "data/missions/xmechcmdr1.fit"};
    constexpr std::array<std::string_view, 2> ShopPaths = {"data/missions/purchase.fit", "data/missions/xpur.fit"};
    constexpr std::array<std::string_view, 2> SaveStarts = {"data/savegame/start0.pkk", "data/savegame/xstart0.pkk"};
    constexpr std::array<std::string_view, 2> Slots = {"original", "expansion"};

    // A game's states (MCMissionState), as 1998's campaign files name them: the start, its first mission, the others.
    constexpr int32_t StartsState = 0;
    constexpr int32_t FirstMissionState = 3;
    constexpr int32_t MissionState = 11;
    constexpr int32_t AfterStartState = 10;
    constexpr int32_t AfterMissionState = 16;

    // The planet a save says its campaign is on: Port Arthur, MechCommander's, or Cermak, Desperate Measures'.
    constexpr int32_t OriginalPlanet = 0;
    constexpr int32_t ExpansionPlanet = 1;

    // A start file is one of numbered packets (lib/MCPacketFile.h, which the editor doesn't build): a word the game checks
    // the rest by, or this one, which leaves it unchecked; where the first packet starts; where each does, with how it's
    // stored in the top bits; and the packets, each up to the next.
    constexpr uint32_t UncheckedWord = 0xFEEDFACE;
    constexpr size_t PacketHeaderWords = 2;
    constexpr uint32_t PlaceBits = 29;
    constexpr uint32_t RawPacket = 0;
    constexpr uint32_t LzPacket = 2;
    /// <summary>The most a start's settings may say they unpack to, far past any campaign's.</summary>
    constexpr uint32_t MostSettings = 4 * 1024 * 1024;

    struct MCStartPacket
    {
        uint32_t Storage = RawPacket;
        std::span<const uint8_t> Bytes;
    };

    /// <summary>The word <paramref name="index"/> of <paramref name="file"/>, which has it.</summary>
    uint32_t WordOf(std::span<const uint8_t> file, size_t index)
    {
        uint32_t word = 0;
        std::memcpy(&word, file.data() + index * sizeof(word), sizeof(word));
        return word;
    }

    /// <summary>The packets of <paramref name="file"/> as stored; none when it isn't such a file.</summary>
    std::optional<std::vector<MCStartPacket>> PacketsIn(std::span<const uint8_t> file)
    {
        constexpr size_t HeaderBytes = PacketHeaderWords * sizeof(uint32_t);
        const size_t first = file.size() > HeaderBytes ? WordOf(file, 1) : 0;

        if (first <= HeaderBytes || first > file.size() || first % sizeof(uint32_t) != 0)
        {
            return std::nullopt;
        }

        std::vector<MCStartPacket> packets(first / sizeof(uint32_t) - PacketHeaderWords);
        size_t end = file.size();

        for (size_t i = packets.size(); i-- > 0;)
        {
            const uint32_t entry = WordOf(file, PacketHeaderWords + i);
            const size_t from = entry & ((1U << PlaceBits) - 1);

            if (from < first || from > end)
            {
                return std::nullopt;
            }

            packets[i] = {.Storage = entry >> PlaceBits, .Bytes = file.subspan(from, end - from)};
            end = from;
        }

        return packets;
    }

    /// <summary>The text of <paramref name="packet"/>; none for one stored in a way no start's settings are.</summary>
    std::optional<std::string> TextOf(const MCStartPacket& packet)
    {
        if (packet.Storage == RawPacket)
        {
            return std::string(packet.Bytes.begin(), packet.Bytes.end());
        }

        const uint32_t size =
            packet.Storage == LzPacket && packet.Bytes.size() > sizeof(uint32_t) ? WordOf(packet.Bytes, 0) : 0;

        if (size == 0 || size > MostSettings)
        {
            return std::nullopt;
        }

        std::vector<uint8_t> text(size);
        return LZDecomp(text, packet.Bytes.subspan(sizeof(uint32_t))) == static_cast<int32_t>(size)
                   ? std::optional(std::string(text.begin(), text.end()))
                   : std::nullopt;
    }

    /// <summary>A file of <paramref name="packets"/>, stored as they are.</summary>
    std::vector<uint8_t> PacketFileOf(std::span<const MCStartPacket> packets)
    {
        std::vector<uint8_t> file;
        const auto add = [&file](uint32_t word)
        {
            const auto bytes = std::bit_cast<std::array<uint8_t, sizeof(word)>>(word);
            file.insert(file.end(), bytes.begin(), bytes.end());
        };

        auto place = static_cast<uint32_t>((PacketHeaderWords + packets.size()) * sizeof(uint32_t));
        add(UncheckedWord);
        add(place);

        for (const MCStartPacket& packet : packets)
        {
            add(packet.Storage << PlaceBits | place);
            place += static_cast<uint32_t>(packet.Bytes.size());
        }

        for (const MCStartPacket& packet : packets)
        {
            file.insert(file.end(), packet.Bytes.begin(), packet.Bytes.end());
        }

        return file;
    }

    std::string SegmentText(size_t segment, int32_t state, int32_t next, int32_t movie, size_t mission)
    {
        return std::format(
            "[GameSegment{}]\r\nul GameState = {}\r\nul NextGameState = {}\r\nul NextGameSegment = {}\r\n"
            "ul SmackerMovieId = {}\r\nul ScenarioId = {}\r\n\r\n",
            segment, state, next, segment + 1, movie, mission);
    }

    /// <summary>The campaign's missions and operations, as 1998's mechcmdr1.fit has its own.</summary>
    std::string MasterText(const MCCampaignFacts& campaign)
    {
        const std::vector<std::string> missions = MCCampaignMissions(campaign.Operations);
        // It has no movies of its own: the two after the last mission aren't there, and the game goes on past them.
        std::string text = "FITini\r\n\r\n[HeapInfo]\r\nul heapSize = 8192\r\n\r\n[Movies]\r\nul numMovies = 5\r\n"
                           "st movie0 = \"logos1\"\r\nst movie1 = \"opening\"\r\nst movie2 = \"credits\"\r\n"
                           "st movie3 = \"none\"\r\nst movie4 = \"none\"\r\n\r\n";
        text += std::format("[Scenarios]\r\nul numScenarios = {}\r\nul LastScenario = {}\r\n", missions.size(),
                            missions.size() - 1);

        for (size_t i = 0; i < missions.size(); i++)
        {
            text += std::format("st Scenario{} = \"{}\"\r\n", i, missions[i]);
        }

        text += "\r\n[OpInfo]\r\n";
        size_t scenario = 0;

        for (size_t operation = 0; operation < campaign.Operations.size(); operation++)
        {
            const MCCampaignOperation& played = campaign.Operations[operation];
            // Checked as it was read (MCCampaignLineMistake): the game's letters, and no quotes in it.
            const std::string name = MCWindows1252::BytesOf(played.Name).value_or(std::string());

            for (size_t mission = 0; mission < played.Missions.size(); mission++, scenario++)
            {
                text += std::format("l Scenario{0}Operation = {1}\r\nl Scenario{0}Mission = {2}\r\n", scenario,
                                    operation + 1, mission + 1);

                if (!name.empty())
                {
                    text += std::format("st Scenario{}OperationName = \"{}\"\r\n", scenario, name);
                }
            }
        }

        text += "\r\n" + SegmentText(0, StartsState, AfterStartState, 0, 0);

        for (size_t i = 0; i < missions.size(); i++)
        {
            text += SegmentText(i + 1, i == 0 ? FirstMissionState : MissionState, AfterMissionState, -1, i);
        }

        return text + "FITend\r\n";
    }

    /// <summary>
    /// The shop's costs, 1998's, the same in its campaigns' and its single-player missions' purchase files. Each mission's
    /// own changes to the shop are this file's, which has none.
    /// </summary>
    std::string ShopText(const MCCampaignFacts& campaign)
    {
        std::string text =
            std::format("FITini\r\n\r\n[Header]\r\nl NumCampaignMissions = {}\r\nst MultiplayerFile = \"\"\r\n"
                        "l NumGifts = 0\r\nl NumMechs = 0\r\nl NumVehicles = 0\r\nl NumComponants = 0\r\n"
                        "l NumWarriors = 0\r\n\r\n[PurchaseCosts]\r\nl Armor = 40\r\nl Internal = 50\r\n"
                        "l Engine = 750\r\nf clan = 4.0\r\n\r\n[PilotCosts]\r\nl Green = 3200\r\nl Regular = 5000\r\n"
                        "l Veteran = 7200\r\nl Elite = 9800\r\n\r\n",
                        MCCampaignMissions(campaign.Operations).size());
        size_t scenario = 0;

        for (size_t operation = 0; operation < campaign.Operations.size(); operation++)
        {
            for (size_t mission = 0; mission < campaign.Operations[operation].Missions.size(); mission++, scenario++)
            {
                text += std::format("[Mission{}]\r\nst PurchaseFile = \"purchase\"\r\nl Operation = {}\r\n\r\n",
                                    scenario, operation + 1);
            }
        }

        return text + "FITend\r\n";
    }

    /// <summary>The campaign as the game's fan campaigns are described (MCFanCampaign reads it).</summary>
    std::string ManifestText(const MCList& list)
    {
        const MCMapPackage::MCFacts& facts = list.Facts;
        uint64_t bytes = 0;

        for (const MCMapPackage::MCListedFile& file : list.Files)
        {
            bytes += file.Bytes;
        }

        MCOrderedJson campaign = {{"slot", Slots[facts.Campaign.Expansion ? 1 : 0]},
                                  {"name", facts.Name},
                                  {"authors", facts.Authors},
                                  {"credit", MCMapPackage::AuthorsOf(facts)},
                                  {"missions", MCCampaignMissions(facts.Campaign.Operations).size()},
                                  {"summary", facts.Campaign.Summary}};
        const MCOrderedJson json = {{"format", 1},
                                    {"id", facts.Id},
                                    {"version", facts.Version},
                                    {"name", facts.Name},
                                    {"title", facts.Name},
                                    {"made", facts.Made},
                                    {"campaigns", MCOrderedJson::array({std::move(campaign)})},
                                    {"bytes", bytes}};
        return json.dump(1, ' ', false, MCOrderedJson::error_handler_t::replace) + "\n";
    }
}

std::vector<MCCampaignFiles::MCTextFile> MCCampaignFiles::MadeOf(const MCList& list)
{
    std::vector<MCTextFile> files = {{.Path = ManifestPath, .Text = ManifestText(list)}};
    const std::string master = MasterText(list.Facts.Campaign);
    const std::string shop = ShopText(list.Facts.Campaign);

    for (size_t slot = 0; slot < Slots.size(); slot++)
    {
        files.push_back({.Path = MasterPaths[slot], .Text = master});
        files.push_back({.Path = ShopPaths[slot], .Text = shop});
    }

    return files;
}

std::optional<std::vector<uint8_t>> MCCampaignFiles::StartFor(std::span<const uint8_t> start, bool expansion)
{
    const std::optional<std::vector<MCStartPacket>> packets = PacketsIn(start);
    const std::optional<std::string> settings = packets.has_value() ? TextOf(packets->front()) : std::nullopt;

    if (!settings.has_value())
    {
        return std::nullopt;
    }

    constexpr std::string_view Block = "Planet";
    constexpr std::string_view Entry = "Setting";
    const std::string planet = std::to_string(expansion ? ExpansionPlanet : OriginalPlanet);
    MCFitText text(*settings);

    // MechCommander's without one, as the game reads it.
    if (text.Value(Block, Entry).value_or(std::to_string(OriginalPlanet)) == planet)
    {
        return std::nullopt;
    }

    text.Set(Block, "l", Entry, planet);
    const std::string changed = text.Text();
    std::vector<MCStartPacket> written = *packets;
    written.front() = {.Storage = RawPacket,
                       .Bytes = {reinterpret_cast<const uint8_t*>(changed.data()), changed.size()}};
    return PacketFileOf(written);
}

std::span<const std::string_view> MCCampaignFiles::StartPaths()
{
    return SaveStarts;
}
