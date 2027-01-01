#include "stdafx.h"
#include "logistics/MCCoopCampaign.h"
#include "ai/MCMoveGeometry.h"
#include "lib/MCFatal.h"
#include "lib/MCFile.h"
#include "lib/MCDiskFile.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCNewestJob.h"
#include "lib/MCPacketFile.h"
#include "lib/MCRandomId.h"
#include "lib/MCSha256.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCSaves.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCFanCampaign.h"
#include "main/MCGamePaths.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogisticsShared.h"
#include "main/MCWeaponBans.h"
#include "mission/MCMission.h"
#include "network/MCCoopSeatMessages.h"
#include "network/MCNameFilter.h"
#include "platform/MCFileSystem.h"
#include "update/MCUpdateDisk.h"

namespace
{
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): how many seat images have been read into
    /// the logistics (MCCoopCompany::ImagesRead).
    /// </summary>
    uint64_t TheImagesRead = 0;
    /// <summary>How many this thread has packed (MCCoopImagesPacked).</summary>
    thread_local uint64_t TheImagesPacked = 0;
}

namespace
{
    /// <summary>A drop slot holding no unit.</summary>
    constexpr MCLogistics::DeploySlot EmptyDropSlot = {.Unit = -1, .Vehicle = -1};

    /// <summary>A mech's MCLogMech::PilotIndex when no pilot flies it.</summary>
    constexpr int32_t NoPilot = -1;

    /// <summary>The first place of a list: where the deal puts each unit and pilot, the start's last first.</summary>
    constexpr int32_t FirstPlace = 0;

    /// <summary>A spare component copy's location (none: not mounted) and its damage, as a load makes them.</summary>
    constexpr uint8_t NoLocation = 0xff;
    constexpr uint8_t NoHits = 0;
    constexpr uint8_t NoFacing = 0;
    constexpr int16_t NoAmount = 0;

    /// <summary>A start file's extension, as NEW CAMPAIGN reads it (MCMainMenuModel's CampaignStartPieces).</summary>
    constexpr std::string_view StartExtension = ".pkk";

    /// <summary>The seat the deal's running turn gives its item at place <paramref name="turn"/> (from 0) among <paramref name="seats"/>.</summary>
    size_t SeatAt(size_t turn, size_t seats)
    {
        return turn % seats;
    }

    /// <summary>
    /// Gives <paramref name="share"/> each component <paramref name="start"/> lists, with no copies, as a load lists every
    /// component before its save's counts (MCLogistics::ReadCampaignComponents): each its one record, numbered as the
    /// start's first.
    /// </summary>
    void ListComponents(const MCInventoryList& start, MCInventoryList& share)
    {
        for (const std::shared_ptr<MCLogInventoryItem>& item : start.Items)
        {
            const auto itemNum = static_cast<uint8_t>(item->Stats.empty() ? 0 : item->Stats.front()->ItemNum);
            share.AddItem(item->MasterID, share.CreateStat(itemNum, NoHits, NoFacing, NoAmount, NoLocation), true);
        }
    }

    /// <summary>
    /// Deals <paramref name="start"/>'s force mechs, each with the pilot flying it, from turn 0: the start's last first,
    /// each at the head of its seat's force and its pilot at the head of the seat's assigned pilots (the other pilots'
    /// places a step on), so each seat's lists keep the start's order. The pilot leaves the start's list by its place,
    /// the start's other mechs' pilot indexes a step back (as a mission's ejected pilot leaves the force).
    /// </summary>
    void DealForce(MCCoopCompany& start, std::vector<MCCoopCompany>& shares)
    {
        for (int32_t index = start.ForceMechList->GetMechCount() - 1; index >= 0; index--)
        {
            std::shared_ptr<MCLogMech> mech = start.ForceMechList->ExtractMech(index);
            std::shared_ptr<MCLogWarrior> pilot;

            // (A negative place would take the list's first: none is no pilot.)
            if (mech->PilotIndex >= FirstPlace)
            {
                pilot = start.AssignedWarriorList->ExtractWarrior(mech->PilotIndex);
            }

            if (pilot != nullptr)
            {
                start.ForceMechList->ShiftPilots(mech->PilotIndex, -1);
            }

            MCCoopCompany& share = shares[SeatAt(static_cast<size_t>(index), shares.size())];
            mech->PilotIndex = NoPilot;

            if (pilot != nullptr)
            {
                share.ForceMechList->ShiftPilots(FirstPlace, 1);
                share.AssignedWarriorList->AddWarrior(std::move(pilot), false);
                mech->PilotIndex = FirstPlace;
            }

            share.ForceMechList->AddMech(std::move(mech), false);
        }
    }

    /// <summary>
    /// Deals the units or pilots of one kind: list <paramref name="of"/> of the start and of each share, its first from
    /// turn <paramref name="firstTurn"/>, the start's last first, each at the head of its seat's list (so each keeps the
    /// start's order), moved by the list's own <paramref name="extract"/> and <paramref name="add"/>.
    /// </summary>
    /// <returns>The turn after the kind's last.</returns>
    template <typename List, typename Count, typename Extract, typename Add>
    size_t DealKind(MCCoopCompany& start, std::vector<MCCoopCompany>& shares, std::unique_ptr<List> MCCoopCompany::* of,
                    size_t firstTurn, Count count, Extract extract, Add add)
    {
        const int32_t units = count(*(start.*of));

        for (int32_t index = units - 1; index >= 0; index--)
        {
            const size_t seat = SeatAt(firstTurn + static_cast<size_t>(index), shares.size());
            add(*(shares[seat].*of), extract(*(start.*of), index));
        }

        return firstTurn + static_cast<size_t>(units);
    }

    /// <summary>
    /// Deals the start's assigned pilots flying no mech (left once its force is dealt) from turn
    /// <paramref name="firstTurn"/>, unassigned, each into its seat's pilots by rank as a load puts a spare pilot.
    /// </summary>
    /// <returns>The turn after the last.</returns>
    size_t DealPilotsWithoutMechs(MCCoopCompany& start, std::vector<MCCoopCompany>& shares, size_t firstTurn)
    {
        size_t turn = firstTurn;

        while (std::shared_ptr<MCLogWarrior> pilot = start.AssignedWarriorList->ExtractWarrior(FirstPlace))
        {
            pilot->Assigned = false;
            shares[SeatAt(turn++, shares.size())].WarriorList->AddWarrior(std::move(pilot), true);
        }

        return turn;
    }

    /// <summary>
    /// Deals the start's spare components, each component's copies one at a time from turn <paramref name="firstTurn"/>,
    /// in the start's order: each share lists every component the start does first (<see cref="ListComponents"/>), and a
    /// copy dealt adds to its count as a load adds its save's counts. A component counts as many copies as it has past
    /// what it counts with none (ammunition counts one).
    /// </summary>
    void DealComponents(MCCoopCompany& start, std::vector<MCCoopCompany>& shares, size_t firstTurn)
    {
        for (MCCoopCompany& share : shares)
        {
            ListComponents(*start.ComponentInventory, *share.ComponentInventory);
        }

        size_t turn = firstTurn;

        for (const std::shared_ptr<MCLogInventoryItem>& item : start.ComponentInventory->Items)
        {
            const int32_t copies = item->Count - shares.front().ComponentInventory->GetItemCount(item->MasterID);

            for (int32_t copy = 0; copy < copies; copy++)
            {
                shares[SeatAt(turn++, shares.size())].ComponentInventory->AddCountToItem(1, item->MasterID);
            }

            start.ComponentInventory->AddCountToItem(-std::max(copies, 0), item->MasterID);
        }
    }

    /// <summary>Gives each share all of the start's resource points: a seat has units to mend and replace of its own.</summary>
    void GivePoints(MCCoopCompany& start, std::vector<MCCoopCompany>& shares)
    {
        for (MCCoopCompany& share : shares)
        {
            share.ResourcePoints = start.ResourcePoints;
        }

        start.ResourcePoints = 0;
    }

    /// <summary>
    /// What three finishers are paid between them, for each <see cref="ThreePaidOf"/> points a mission earns: 40% each,
    /// where a third each left all three short of what one player or two could buy.
    /// </summary>
    constexpr int64_t ThreePaid = 6;
    constexpr int64_t ThreePaidOf = 5;
    constexpr size_t ThreeFinishers = 3;

    /// <summary>
    /// The co-op save's layout this game writes (MCCoopCampaign's remarks), and the oldest it reads; another's is
    /// refused. 4: each seat's things are numbered (MCLogistics::GiveSeatNumbers); a version 3 save's are as it's read,
    /// in its lists' order. 3: its seats keep their players' public keys (MCCoopSeatKey), each campaign's its own;
    /// versions 1 and 2 kept keys and prints that seated by being known.
    /// </summary>
    constexpr int32_t CoopSaveVersion = 4;
    constexpr int32_t OldestCoopSave = 3;

    /// <summary>The co-op save's packet holding its header (a FIT file); each seat's and opening's image follows it.</summary>
    constexpr int32_t HeaderPacket = 0;

    /// <summary>The co-op save's header's blocks (a seat's and an opening's followed by its index) and entries.</summary>
    constexpr std::string_view CoopBlock = "Coop";
    constexpr std::string_view SeatBlock = "Seat";
    constexpr std::string_view OpeningBlock = "Opening";
    constexpr std::string_view VersionEntry = "Version";
    constexpr std::string_view IdEntry = "Id";
    constexpr std::string_view SerialEntry = "Serial";
    constexpr std::string_view PlanetEntry = "Planet";
    constexpr std::string_view MissionEntry = "Mission";
    /// <summary>The campaign finished (none in a save made before it was written: not finished).</summary>
    constexpr std::string_view WonEntry = "Won";
    /// <summary>Port-only (Redux HD; SPEC-campaigns.md, "ALL"): a campaign whose tech base is ALL (written only then).</summary>
    constexpr std::string_view AllTechEntry = "AllTech";
    constexpr std::string_view DealTurnEntry = "DealTurn";
    /// <summary>A fan campaign's package and its mission's scenario (MCCoopCopy::Package), which 1998's saves haven't.</summary>
    constexpr std::string_view PackageEntry = "Package";
    constexpr std::string_view ScenarioEntry = "Scenario";
    constexpr std::string_view SeatsEntry = "Seats";
    constexpr std::string_view OpeningsEntry = "Openings";
    constexpr std::string_view KeyEntry = "Key";
    constexpr std::string_view NameEntry = "Name";
    constexpr std::string_view DigestEntry = "Digest";

    /// <summary>
    /// A save's packet holding its campaign file, and that file's entries naming its mission and planet
    /// (MCMissionLogisticsBridge::PackSaveGame's).
    /// </summary>
    constexpr int32_t SaveCampaignPacket = 0;
    constexpr std::string_view SaveGeneralBlock = "General";
    constexpr std::string_view SaveMissionEntry = "MissionNumber";
    constexpr std::string_view SavePlanetBlock = "Planet";
    constexpr std::string_view SavePlanetEntry = "Setting";

    /// <summary>
    /// A save's units of one kind: how many its campaign file names, spare and in the force (each block's entry), and
    /// each one's own block (this and its index, the force's numbered on from the spare ones').
    /// </summary>
    struct MCSaveUnits
    {
        std::string_view Block;
        std::array<std::pair<std::string_view, std::string_view>, 2> Counts;
    };

    constexpr std::string_view SaveMechBlock = "Mech";
    constexpr std::array<MCSaveUnits, 3> SaveUnits{
        {{.Block = "Warrior", .Counts = {{{"Warriors", "NumWarriors"}, {"AssWarriors", "NumAssWarriors"}}}},
         {.Block = SaveMechBlock, .Counts = {{{"Mechs", "NumMechs"}, {"AssMechs", "NumAssMechs"}}}},
         {.Block = "Vehicle", .Counts = {{{"Vehicles", "NumVehicles"}, {"AssVehicles", "NumAssVehicles"}}}}}};
    /// <summary>In a unit's block: the packet its profile is in, counted from the campaign file's next.</summary>
    constexpr std::string_view SavePacketEntry = "PacketNum";
    constexpr std::string_view SaveProfileEntry = "Profile";
    /// <summary>In a 'Mech's profile: the packet of its chassis in the game's object file.</summary>
    constexpr std::string_view SaveChassisEntry = "Chassis";

    /// <summary>The fewest packets a save holds: its campaign file and its shop (PackSaveGame's first and last).</summary>
    constexpr int32_t LeastSavePackets = 2;

    /// <summary>The planets a campaign plays (CurPlanet): 1998's campaign's (0) and the expansion's (1).</summary>
    constexpr int32_t Planets = 2;

    /// <summary>
    /// The longest seat's image read, and the most its campaign file unpacks to: a save file's and packet's
    /// (MCLogisticsCampaign.cpp's MostSaveFile and MostSavePacket, over a thousand times a real save's), which the
    /// load refuses past anyway.
    /// </summary>
    constexpr uint32_t MostSeatImage = 16 << 20;
    constexpr int32_t MostSeatPacket = 16 << 20;

    /// <summary>The longest co-op save read: its images at their longest, and room for its header.</summary>
    constexpr uint32_t MostHeader = 1 << 16;
    constexpr uint32_t MostImage = static_cast<uint32_t>(MCCoopCampaign::MostSeats) * MostSeatImage + MostHeader;

    /// <summary>The most bytes of a player's name a co-op save keeps: the multiplayer screens' name boxes hold 63.</summary>
    constexpr size_t MostNameBytes = 63;

    /// <summary>The name a seat's image is made and read under in memory (for the log's lines: it's never on the disk).</summary>
    constexpr std::string_view SeatImageName = "coopseat";

    /// <summary>A seat's image's extension while the load reads it (the reports' kind of save).</summary>
    constexpr std::string_view SeatExtension = ".seat";

    /// <summary>The name a co-op save is made and read under in memory (for the log's lines).</summary>
    constexpr std::string_view CoopImageName = "co-op save";

    /// <summary><paramref name="reason"/> logged, as the error returned.</summary>
    std::unexpected<std::string> Refused(std::string reason)
    {
        SDL_Log("Co-op: %s", reason.c_str());
        return std::unexpected(std::move(reason));
    }

    /// <summary>An error code of the file layer or the load, as the log shows them (0xBADF000A).</summary>
    std::string CodeText(int32_t code)
    {
        return std::format("{:#x}", static_cast<uint32_t>(code));
    }

    /// <summary>
    /// Puts each of <paramref name="company"/>'s 'Mechs' copies of a component back in the order its file numbers them.
    /// Single player's load, as the original's, puts a copy numbered above the first in front of it, so a seat read and
    /// made again swapped which copy carried a hit: the image a guest's game made of a seat it read wasn't the host's,
    /// and its mission's start file put a damaged weapon in the other arm.
    /// </summary>
    void CopiesInFileOrder(const MCCoopCompany& company)
    {
        for (const MCLogMechList* list : {company.MechList.get(), company.ForceMechList.get()})
        {
            for (const std::shared_ptr<MCLogMech>& mech : list->Mechs)
            {
                MCCoopCopiesInFileOrder(*mech);
            }
        }
    }

    /// <summary>
    /// Single player's load (MCLogistics::LoadCampaign) of save <paramref name="name"/><paramref name="extension"/> in the
    /// save folder, or of <paramref name="image"/>'s bytes by that name, into <paramref name="company"/>, put in
    /// <paramref name="logistics"/> while it reads; a co-op
    /// campaign's file, never a single mission's (Solo off: the load names a single mission's master file after its
    /// save), read as a seat's (MCCampaignLoad::CoopSeat: single player's in a session too, its planning left as it is).
    /// The load's result.
    /// </summary>
    int32_t LoadCompany(MCCoopCompany& company, MCLogistics& logistics, std::string_view name,
                        std::string_view extension, bool loadForce, std::string_view results = {},
                        std::span<const uint8_t> image = {})
    {
        const MCCoopSeatInUse inUse(company, logistics);
        // Port-only (the 0.8.6 trial's review): every weapon the seat has, whatever the room's host bans in a match.
        const MCWeaponBansLifted bansLifted;
        Solo = false;
        return logistics.LoadCampaign(name, extension, false, loadForce, MCLogistics::MCCampaignLoad::CoopSeat, results,
                                      image);
    }

    /// <summary>
    /// While it lives, what a save writes that isn't a co-op campaign's is held as none, so the same campaign gives the
    /// same image (MCCoopCompany::Image): the clocks of time played (TotalScenarioTime, TotalLogisticsTime, which no load
    /// reads) 0, and no vehicle of the logistics' in the drop (Deployed: the drop isn't saved, and the load takes a force
    /// vehicle out of it).
    /// </summary>
    class MCHeldForImage
    {
    public:
        explicit MCHeldForImage(MCLogistics& logistics)
            : _ScenarioTime(TotalScenarioTime), _LogisticsTime(TotalLogisticsTime)
        {
            TotalScenarioTime = 0.0f;
            TotalLogisticsTime = 0.0f;

            const auto hold = [this](const MCLogVehicleList& list)
            {
                for (const std::shared_ptr<MCLogVehicle>& vehicle : list.Vehicles)
                {
                    if (vehicle->Deployed)
                    {
                        vehicle->Deployed = false;
                        _Deployed.push_back(vehicle);
                    }
                }
            };

            hold(*logistics.VehicleList);
            hold(*logistics.ForceVehicleList);
        }

        ~MCHeldForImage()
        {
            TotalScenarioTime = _ScenarioTime;
            TotalLogisticsTime = _LogisticsTime;

            for (const std::shared_ptr<MCLogVehicle>& vehicle : _Deployed)
            {
                vehicle->Deployed = true;
            }
        }

        MCHeldForImage(const MCHeldForImage&) = delete;
        MCHeldForImage& operator=(const MCHeldForImage&) = delete;

    private:
        float _ScenarioTime;
        float _LogisticsTime;
        /// <summary>The vehicles in the drop, taken out while it lives.</summary>
        std::vector<std::shared_ptr<MCLogVehicle>> _Deployed;
    };

    /// <summary>The save folder's folder of the games' temp folders, each a game's process's (SaveTempPath's).</summary>
    constexpr std::string_view TempFolder = "temp";

    /// <summary>A new seat opened in <paramref name="campaign"/>, holding the next of its openings (an empty company with none).</summary>
    MCCoopSeat& OpenSeat(MCCoopCampaign& campaign)
    {
        MCCoopSeat& opened = campaign.Seats.emplace_back();

        if (!campaign.Openings.empty())
        {
            opened.Company = std::move(campaign.Openings.front());
            campaign.Openings.erase(campaign.Openings.begin());
        }

        return opened;
    }
}

std::string MCCoopTempName(std::string_view name)
{
    return std::format("{}\\{}\\{}", TempFolder, MCPort::ProcessId(), name);
}

std::optional<float> MCCoopLightestDrop(const MCLogMechList& mechs, const MCLogMechList& storedMechs,
                                        const MCLogVehicleList& vehicles, const MCLogVehicleList& storedVehicles)
{
    std::optional<float> lightest;
    const auto weigh = [&](const MCLogPart& part)
    {
        if (!lightest.has_value() || part.CurTonnage < *lightest)
        {
            lightest = part.CurTonnage;
        }
    };

    for (const MCLogMechList* list : {&mechs, &storedMechs})
    {
        for (const std::shared_ptr<MCLogMech>& mech : list->Mechs)
        {
            if (MCDeploy::DamageRefusal(*mech) == MCDeploy::MCRefusal::None)
            {
                weigh(*mech);
            }
        }
    }

    for (const MCLogVehicleList* list : {&vehicles, &storedVehicles})
    {
        for (const std::shared_ptr<MCLogVehicle>& vehicle : list->Vehicles)
        {
            weigh(*vehicle);
        }
    }

    return lightest;
}

int32_t MCCoopDropWeight(int32_t missionTons, std::span<const std::optional<float>> lightest)
{
    float least = 0.0f;

    for (const std::optional<float>& tons : lightest)
    {
        least += tons.value_or(0.0f);
    }

    return std::max(missionTons, static_cast<int32_t>(std::ceil(least)));
}

namespace
{
    /// <summary>
    /// Player name <paramref name="name"/> as a co-op save writes it: what a FIT text can't hold left out, and cut to
    /// <see cref="MostNameBytes"/> at a character's start (UTF-8's).
    /// </summary>
    std::string FitName(std::string_view name)
    {
        std::string kept;
        std::ranges::copy_if(name, std::back_inserter(kept), MCFitIniFile::TextHolds);
        return std::string(MCFileSystem::WholeCharacters(kept, MostNameBytes));
    }

    /// <summary>Whether <paramref name="key"/> may be a seat's: none, or a public key as games spell them (MCCoopIsKey).</summary>
    bool IsSeatKey(std::string_view key)
    {
        return key.empty() || MCCoopIsKey(key);
    }

    /// <summary>The digest of an image the co-op save's header names it by: its SHA-256, in hex.</summary>
    std::string DigestOf(std::span<const uint8_t> image)
    {
        return MCSha256::Hex(MCSha256::Of(image));
    }

    /// <summary>A co-op save's header block <paramref name="block"/>'s <paramref name="index"/>th: "Seat0".</summary>
    std::string IndexedBlock(std::string_view block, size_t index)
    {
        return std::format("{}{}", block, index);
    }

    /// <summary>Packet <paramref name="packet"/> of <paramref name="file"/>, unpacked; none when it doesn't read whole, or is empty.</summary>
    std::optional<std::vector<uint8_t>> PacketBytes(MCPacketFile& file, int32_t packet)
    {
        if (file.SeekPacket(packet) != NO_ERR || file.GetPacketSize() <= 0)
        {
            return std::nullopt;
        }

        const int32_t size = file.GetPacketSize();
        std::vector<uint8_t> bytes(static_cast<size_t>(size));

        if (file.ReadPacket(packet, bytes) != size)
        {
            return std::nullopt;
        }

        return bytes;
    }

    /// <summary>
    /// Seat's image <paramref name="image"/> opened as <paramref name="file"/>, held to a save's sizes; or why it isn't one.
    /// </summary>
    std::optional<std::string> OpenSeatImage(MCPacketFile& file, std::span<const uint8_t> image)
    {
        if (image.size() > MostSeatImage)
        {
            return std::format("it's {} bytes, past a save's {}", image.size(), MostSeatImage);
        }

        file.SetMostLength(MostSeatImage);

        if (const int32_t opened = file.OpenImage(SeatImageName, std::vector<uint8_t>(image.begin(), image.end()));
            opened != NO_ERR)
        {
            return std::format("it isn't a save (its checksum or table: {})", CodeText(opened));
        }

        file.SetMostUnpacked(MostSeatPacket);

        if (file.GetNumPackets() < LeastSavePackets)
        {
            return std::format("it holds {} packets, a save {} at least", file.GetNumPackets(), LeastSavePackets);
        }

        return std::nullopt;
    }

    /// <summary>Entry <paramref name="entry"/> of block <paramref name="block"/> of <paramref name="file"/>, or why it isn't there.</summary>
    template <MCFitValue T>
    std::expected<T, std::string> ReadEntry(MCFitIniFile& file, std::string_view block, std::string_view entry)
    {
        if (file.SeekBlock(block) != 0)
        {
            return std::unexpected(std::format("it has no [{}]", block));
        }

        MCFitResult<T> value = file.Read<T>(entry);

        if (!value.has_value())
        {
            return std::unexpected(std::format("its [{}] has no {}", block, entry));
        }

        return std::move(*value);
    }

    /// <summary>The first of <paramref name="reads"/>' errors (ReadEntry's), in their order; none when each read.</summary>
    template <typename... Reads> std::optional<std::string> FirstMissing(const Reads&... reads)
    {
        std::optional<std::string> missing;
        const auto note = [&missing](const auto& read)
        {
            if (!missing.has_value() && !read.has_value())
            {
                missing = read.error();
            }
        };

        (note(reads), ...);
        return missing;
    }

    /// <summary>The campaigns of fan campaign package <paramref name="package"/> as the log says them; none: 1998's.</summary>
    std::string CampaignsOf(const std::optional<std::string>& package)
    {
        return package.value_or("1998's campaigns");
    }

    /// <summary>The mission and planet a seat's image is a save of.</summary>
    struct MCSeatFacts
    {
        int32_t Mission = 0;
        int32_t Planet = 0;
        /// <summary>The fan campaign's package it says it's of (MCFanCampaign::ReadSaveRecord); none when it says none.</summary>
        std::optional<std::string> Package;
    };

    /// <summary>Whether a save's 'Mechs' chassis are looked up in the game's files: the game's thread's alone.</summary>
    enum class MCChassisCheck : uint8_t
    {
        Looked,
        /// <summary>Not: a save checked already, or made here of companies that were.</summary>
        Known,
    };

    /// <summary>
    /// Port fix (Redux HD): why the load of a seat's save would end the game at one of its units of the kind
    /// <paramref name="units"/> (the entries of its campaign file <paramref name="campaign"/>, each a packet of
    /// <paramref name="file"/>'s): AddWarrior, AddMech and AddVehicle stop it at a profile with no [General] block, and
    /// AddMech at a chassis that isn't a 'Mech's. Single player's own saves have none such; a co-op save comes from
    /// another game. None: each reads.
    /// </summary>
    std::optional<std::string> UnitRefusal(MCPacketFile& file, MCFitIniFile& campaign, const MCSaveUnits& units,
                                           MCChassisCheck chassisCheck)
    {
        size_t entries = 0;

        for (const auto& [block, count] : units.Counts)
        {
            entries += campaign.SeekBlock(block) == 0 ? campaign.Read<uint32_t>(count).value_or(0) : 0;
        }

        const auto packets = static_cast<uint32_t>(file.GetNumPackets());

        for (size_t index = 0; index < entries; index++)
        {
            const std::string entry = IndexedBlock(units.Block, index);
            const std::expected<uint32_t, std::string> number = ReadEntry<uint32_t>(campaign, entry, SavePacketEntry);

            if (!number.has_value())
            {
                return std::format("its campaign file: {}", number.error());
            }

            // (A profile of the game's own instead of a packet: a start file's way, never a seat's save's.)
            const uint32_t packet = *number + SaveCampaignPacket + 1;
            std::optional<std::vector<uint8_t>> profile =
                packet < packets && !campaign.Read<std::string>(SaveProfileEntry).has_value()
                    ? PacketBytes(file, static_cast<int32_t>(packet))
                    : std::nullopt;
            MCFitIniFile unit;

            if (!profile.has_value() || unit.OpenImage(SeatImageName, std::move(*profile)) != 0 ||
                unit.SeekBlock(SaveGeneralBlock) != 0)
            {
                return std::format("its {} has no [{}]", entry, SaveGeneralBlock);
            }

            if (const uint32_t chassis = unit.Read<uint32_t>(SaveChassisEntry).value_or(0);
                units.Block == SaveMechBlock && chassisCheck == MCChassisCheck::Looked &&
                !MechChassisInternals(chassis).has_value())
            {
                return std::format("its {}'s chassis {} isn't a 'Mech's", entry, chassis);
            }
        }

        return std::nullopt;
    }

    /// <summary>
    /// The mission and planet seat's image <paramref name="image"/> is a save of (its campaign file's [General]
    /// MissionNumber and [Planet] Setting), checked as the load opens a save (its length, checksum and table) and its
    /// campaign file read; or why it isn't a save.
    /// </summary>
    std::expected<MCSeatFacts, std::string> SeatFacts(std::span<const uint8_t> image,
                                                      MCChassisCheck chassisCheck = MCChassisCheck::Looked)
    {
        MCPacketFile file;

        if (std::optional<std::string> refused = OpenSeatImage(file, image); refused.has_value())
        {
            return std::unexpected(std::move(*refused));
        }

        std::optional<std::vector<uint8_t>> settings = PacketBytes(file, SaveCampaignPacket);

        if (!settings.has_value())
        {
            return std::unexpected("its campaign file doesn't read");
        }

        MCFitIniFile campaign;

        if (const int32_t opened = campaign.OpenImage(SeatImageName, std::move(*settings)); opened != 0)
        {
            return std::unexpected(std::format("its campaign file isn't a FIT file ({})", CodeText(opened)));
        }

        const std::expected<int32_t, std::string> mission =
            ReadEntry<int32_t>(campaign, SaveGeneralBlock, SaveMissionEntry);
        const std::expected<int32_t, std::string> planet =
            ReadEntry<int32_t>(campaign, SavePlanetBlock, SavePlanetEntry);

        if (const std::optional<std::string> missing = FirstMissing(mission, planet); missing.has_value())
        {
            return std::unexpected(std::format("its campaign file: {}", *missing));
        }

        for (const MCSaveUnits& units : SaveUnits)
        {
            if (std::optional<std::string> refused = UnitRefusal(file, campaign, units, chassisCheck);
                refused.has_value())
            {
                return std::unexpected(std::move(*refused));
            }
        }

        return MCSeatFacts{.Mission = *mission,
                           .Planet = *planet,
                           .Package = MCFanCampaign::ReadSaveRecord(campaign).transform(
                               [](const MCFanCampaign::MCSaveRecord& record) { return record.Package; })};
    }

    /// <summary>A co-op save read and checked: its facts, its header's other parts, and each seat's and opening's image.</summary>
    struct MCCoopRead
    {
        MCCoopCopy Facts;
        uint32_t DealTurn = 0;
        /// <summary>Each seat's key, in seat order (its name is the facts').</summary>
        std::vector<std::string> Keys;
        std::vector<std::vector<uint8_t>> Seats;
        std::vector<std::vector<uint8_t>> Openings;
    };

    /// <summary>
    /// The image of a co-op save's company named <paramref name="what"/> in a refusal ("seat 1"): packet
    /// <paramref name="packet"/> of <paramref name="file"/>, read, its digest the header's <paramref name="digest"/>, and
    /// a save of <paramref name="facts"/>' mission and planet.
    /// </summary>
    std::expected<std::vector<uint8_t>, std::string> ReadCompanyImage(MCPacketFile& file, int32_t packet,
                                                                      std::string_view digest, const MCCoopCopy& facts,
                                                                      std::string_view what,
                                                                      MCChassisCheck chassisCheck)
    {
        std::optional<std::vector<uint8_t>> image = PacketBytes(file, packet);

        if (!image.has_value())
        {
            return std::unexpected(std::format("{}'s image doesn't read", what));
        }

        if (DigestOf(*image) != digest)
        {
            return std::unexpected(std::format("{}'s image isn't the one its header names (its digest)", what));
        }

        const std::expected<MCSeatFacts, std::string> seat = SeatFacts(*image, chassisCheck);

        if (!seat.has_value())
        {
            return std::unexpected(std::format("{}'s image: {}", what, seat.error()));
        }

        if (seat->Mission != facts.Mission || seat->Planet != facts.Planet)
        {
            return std::unexpected(std::format("{}'s image is a save of planet {}'s mission {}, the header's {}'s {}",
                                               what, seat->Planet, seat->Mission, facts.Planet, facts.Mission));
        }

        // Port-only (the workspace's SPEC-coop.md, "Seats and the save"): (one at a fan campaign's end names no package.)
        if (seat->Package.has_value() && seat->Package != facts.Package)
        {
            return std::unexpected(std::format("{}'s image is a save of {}, the header's of {}", what, *seat->Package,
                                               CampaignsOf(facts.Package)));
        }

        return std::move(*image);
    }

    /// <summary>
    /// Co-op save <paramref name="image"/> read, every part checked (MCCoopCampaign::Facts); or why it isn't one this
    /// game reads. Nothing is logged: the caller says what it was.
    /// </summary>
    std::expected<MCCoopRead, std::string> ReadCoopImage(std::span<const uint8_t> image,
                                                         MCChassisCheck chassisCheck = MCChassisCheck::Looked)
    {
        if (image.size() > MostImage)
        {
            return std::unexpected(std::format("it's {} bytes, past a co-op save's {}", image.size(), MostImage));
        }

        MCPacketFile file;
        file.SetMostLength(MostImage);

        if (const int32_t opened = file.OpenImage(CoopImageName, std::vector<uint8_t>(image.begin(), image.end()));
            opened != NO_ERR || file.GetNumPackets() <= HeaderPacket)
        {
            return std::unexpected(
                std::format("it isn't a packet file, or its checksum is wrong ({})", CodeText(opened)));
        }

        // Each packet (its header, a seat's image) unpacks to a seat's image at most: a packet claiming more is refused
        // before its size is allocated (PacketBytes), as a seat's save's are.
        file.SetMostUnpacked(MostSeatPacket);
        std::optional<std::vector<uint8_t>> headerBytes = PacketBytes(file, HeaderPacket);
        MCFitIniFile header;

        if (!headerBytes.has_value() || header.OpenImage(CoopImageName, std::move(*headerBytes)) != 0)
        {
            return std::unexpected("its header isn't a FIT file");
        }

        const std::expected<int32_t, std::string> version = ReadEntry<int32_t>(header, CoopBlock, VersionEntry);

        if (!version.has_value())
        {
            return std::unexpected(version.error());
        }

        if (*version < OldestCoopSave || *version > CoopSaveVersion)
        {
            return std::unexpected(std::format("it's a co-op save of version {}; this game reads versions {} to {}",
                                               *version, OldestCoopSave, CoopSaveVersion));
        }

        std::expected<std::string, std::string> id = ReadEntry<std::string>(header, CoopBlock, IdEntry);
        const std::expected<uint32_t, std::string> serial = ReadEntry<uint32_t>(header, CoopBlock, SerialEntry);
        const std::expected<int32_t, std::string> planet = ReadEntry<int32_t>(header, CoopBlock, PlanetEntry);
        const std::expected<int32_t, std::string> mission = ReadEntry<int32_t>(header, CoopBlock, MissionEntry);
        const std::expected<uint32_t, std::string> dealTurn = ReadEntry<uint32_t>(header, CoopBlock, DealTurnEntry);
        const std::expected<uint32_t, std::string> seats = ReadEntry<uint32_t>(header, CoopBlock, SeatsEntry);
        const std::expected<uint32_t, std::string> openings = ReadEntry<uint32_t>(header, CoopBlock, OpeningsEntry);

        if (std::optional<std::string> missing = FirstMissing(id, serial, planet, mission, dealTurn, seats, openings);
            missing.has_value())
        {
            return std::unexpected(std::move(*missing));
        }

        if (!MCIsRandomId(*id))
        {
            return std::unexpected("its id isn't a co-op campaign's");
        }

        if (*planet < 0 || *planet >= Planets || *mission < 0)
        {
            return std::unexpected(std::format("it names planet {}'s mission {}", *planet, *mission));
        }

        if (*seats > MCCoopCampaign::MostSeats || *openings > MCCoopCampaign::MostSeats ||
            *seats + *openings > MCCoopCampaign::MostSeats || *seats + *openings == 0)
        {
            return std::unexpected(std::format("it holds {} seats and {} openings: none, or past {} in all", *seats,
                                               *openings, MCCoopCampaign::MostSeats));
        }

        const auto packets = static_cast<int32_t>(1 + *seats + *openings);

        if (file.GetNumPackets() != packets)
        {
            return std::unexpected(std::format("it holds {} packets, its header {}", file.GetNumPackets(), packets));
        }

        MCCoopRead read{.Facts = {.Id = std::move(*id),
                                  .Serial = *serial,
                                  .Planet = *planet,
                                  .Mission = *mission,
                                  .Won = ReadEntry<bool>(header, CoopBlock, WonEntry).value_or(false),
                                  .AllTech = ReadEntry<bool>(header, CoopBlock, AllTechEntry).value_or(false)},
                        .DealTurn = *dealTurn};

        if (std::expected<std::string, std::string> package = ReadEntry<std::string>(header, CoopBlock, PackageEntry);
            package.has_value())
        {
            if (!MCFanCampaign::IsId(*package))
            {
                return std::unexpected("its package isn't a fan campaign's");
            }

            read.Facts.Package = std::move(*package);
            read.Facts.Scenario = ReadEntry<std::string>(header, CoopBlock, ScenarioEntry).value_or(std::string());
        }

        int32_t packet = HeaderPacket + 1;

        for (size_t seat = 0; seat < *seats; seat++, packet++)
        {
            const std::string block = IndexedBlock(SeatBlock, seat);
            std::expected<std::string, std::string> key = ReadEntry<std::string>(header, block, KeyEntry);
            std::expected<std::string, std::string> name = ReadEntry<std::string>(header, block, NameEntry);
            const std::expected<std::string, std::string> digest = ReadEntry<std::string>(header, block, DigestEntry);

            if (std::optional<std::string> missing = FirstMissing(key, name, digest); missing.has_value())
            {
                return std::unexpected(std::move(*missing));
            }

            if (!IsSeatKey(*key) || FitName(*name) != *name)
            {
                return std::unexpected(std::format("its seat {}'s key or name isn't one a co-op save writes", seat));
            }

            std::expected<std::vector<uint8_t>, std::string> company =
                ReadCompanyImage(file, packet, *digest, read.Facts, std::format("seat {}", seat), chassisCheck);

            if (!company.has_value())
            {
                return std::unexpected(company.error());
            }

            read.Keys.push_back(std::move(*key));
            // Port-only (Redux HD): an offensive name an earlier version saved; the seat goes by its key.
            read.Facts.Names.push_back(MCNameFilter::PlayerName(*name));
            read.Seats.push_back(std::move(*company));
        }

        for (size_t opening = 0; opening < *openings; opening++, packet++)
        {
            const std::expected<std::string, std::string> digest =
                ReadEntry<std::string>(header, IndexedBlock(OpeningBlock, opening), DigestEntry);

            if (!digest.has_value())
            {
                return std::unexpected(digest.error());
            }

            std::expected<std::vector<uint8_t>, std::string> company =
                ReadCompanyImage(file, packet, *digest, read.Facts, std::format("opening {}", opening), chassisCheck);

            if (!company.has_value())
            {
                return std::unexpected(company.error());
            }

            read.Openings.push_back(std::move(*company));
        }

        return read;
    }

    /// <summary>Co-op save <paramref name="image"/> read and checked (ReadCoopImage), or why not (logged).</summary>
    std::expected<MCCoopRead, std::string> CheckedRead(std::span<const uint8_t> image)
    {
        std::expected<MCCoopRead, std::string> read = ReadCoopImage(image);

        if (!read.has_value())
        {
            return Refused(std::format("a co-op save refused: {}", read.error()));
        }

        return read;
    }

    /// <summary>
    /// The co-op save's header <paramref name="campaign"/> (MCCoopCampaign's remarks), its images' digests
    /// <paramref name="digests"/> (the seats', then the openings'): a FIT file's bytes, or why it wasn't made.
    /// </summary>
    std::expected<std::vector<uint8_t>, std::string> HeaderImage(const MCCoopHeader& campaign,
                                                                 std::span<const std::string> digests)
    {
        MCFitIniFile file;

        if (const int32_t opened = file.Open(CoopImageName, MCFileMode::CreateInMemory); opened != 0)
        {
            return std::unexpected(std::format("its header wasn't made ({})", CodeText(opened)));
        }

        file.WriteBlock(CoopBlock);
        file.WriteIdLong(VersionEntry, CoopSaveVersion);
        file.WriteIdString(IdEntry, campaign.Id);
        file.WriteIdULong(SerialEntry, campaign.Serial);
        file.WriteIdLong(PlanetEntry, campaign.Planet);
        file.WriteIdLong(MissionEntry, campaign.Mission);
        file.WriteIdBoolean(WonEntry, campaign.Won);

        if (campaign.AllTech)
        {
            file.WriteIdBoolean(AllTechEntry, true);
        }

        file.WriteIdULong(DealTurnEntry, campaign.DealTurn);

        if (campaign.Package.has_value())
        {
            file.WriteIdString(PackageEntry, *campaign.Package);
            file.WriteIdString(ScenarioEntry, campaign.Scenario);
        }

        file.WriteIdULong(SeatsEntry, static_cast<uint32_t>(campaign.Seats.size()));
        file.WriteIdULong(OpeningsEntry, static_cast<uint32_t>(campaign.Openings));
        size_t image = 0;

        for (size_t seat = 0; seat < campaign.Seats.size(); seat++)
        {
            file.WriteBlock(IndexedBlock(SeatBlock, seat));
            file.WriteIdString(KeyEntry, campaign.Seats[seat].Key);
            file.WriteIdString(NameEntry, FitName(campaign.Seats[seat].Name));
            file.WriteIdString(DigestEntry, digests[image++]);
        }

        for (size_t opening = 0; opening < campaign.Openings; opening++)
        {
            file.WriteBlock(IndexedBlock(OpeningBlock, opening));
            file.WriteIdString(DigestEntry, digests[image++]);
        }

        std::vector<uint8_t> bytes = file.CloseToImage();

        if (file.WriteFailed())
        {
            return std::unexpected("its header came up short");
        }

        return bytes;
    }

    /// <summary>
    /// <paramref name="header"/>, then <paramref name="images"/>, as a co-op save's file: checksummed, each raw (the
    /// images are packed already); or why it wasn't made.
    /// </summary>
    std::expected<std::vector<uint8_t>, std::string> PackCoopFile(std::span<const uint8_t> header,
                                                                  std::span<const std::vector<uint8_t>> images)
    {
        MCPacketFile file;

        if (const int32_t opened = file.Open(CoopImageName, MCFileMode::CreateInMemory); opened != NO_ERR)
        {
            return std::unexpected(std::format("its file wasn't made ({})", CodeText(opened)));
        }

        file.Reserve(static_cast<int32_t>(images.size() + 1), true);
        file.WritePacket(HeaderPacket, header, MCPacketStorage::Raw);

        for (size_t image = 0; image < images.size(); image++)
        {
            file.WritePacket(static_cast<int32_t>(HeaderPacket + 1 + image), images[image], MCPacketStorage::Raw);
        }

        std::vector<uint8_t> bytes = file.CloseToImage();

        if (file.WriteFailed())
        {
            return std::unexpected("its file came up short");
        }

        return bytes;
    }

    /// <summary>The game path of campaign <paramref name="id"/>'s kept copy, in the save folder.</summary>
    std::string CopyPath(std::string_view id)
    {
        return GamePath(SavePath, id, MCCoopCampaign::CopyExtension);
    }

    /// <summary>
    /// Where campaign <paramref name="Id"/>'s kept copy is on the disk: found on the game's thread, whose campaigns'
    /// folders change where a save is, for the copies' writer too (MCCoopCampaign::KeepLater).
    /// </summary>
    struct MCCopyPlace
    {
        explicit MCCopyPlace(std::string_view id)
            : Id(id)
            , Package(MCFanCampaign::InPlayId())
            , Read(MCFileSystem::Resolve(CopyPath(id)))
            , Write(MCFileSystem::ResolveWrite(CopyPath(id)))
        {
        }

        /// <summary>One only read, of a campaign whose data isn't in play: where <paramref name="reader"/> finds it.</summary>
        MCCopyPlace(std::string_view id, MCFanCampaign::MCReader& reader)
            : Id(id), Package(reader.Id()), Read(reader.Resolve(CopyPath(id)))
        {
        }

        /// <summary>
        /// Whether a save of <paramref name="facts"/> goes here: each package's campaigns have a save folder of their own,
        /// 1998's the game's (logged when it doesn't).
        /// </summary>
        bool Takes(const MCCoopCopy& facts) const
        {
            if (facts.Id == Id && facts.Package == Package)
            {
                return true;
            }

            SDL_Log("Co-op: a save of campaign %s of %s refused as campaign %s's of %s", facts.Id.c_str(),
                    CampaignsOf(facts.Package).c_str(), Id.c_str(), CampaignsOf(Package).c_str());
            return false;
        }

        std::string Id;
        /// <summary>The fan campaign whose save folder it is in (MCFanCampaign::MCPackage::Id); none: the game's.</summary>
        std::optional<std::string> Package;
        std::filesystem::path Read;
        std::filesystem::path Write;
    };

    /// <summary>A kept copy read (<see cref="ReadKept"/>): its bytes and its facts.</summary>
    struct MCKeptCopy
    {
        std::vector<uint8_t> Bytes;
        MCCoopCopy Facts;
    };

    /// <summary>A file's size and when it was written: the same two, the same file as it was last read or written.</summary>
    struct MCFileStamp
    {
        std::uintmax_t Size = 0;
        std::filesystem::file_time_type Written;

        bool operator==(const MCFileStamp&) const = default;
    };

    /// <summary><paramref name="file"/>'s; none for one the disk can't tell (none there, one a test holds in memory).</summary>
    std::optional<MCFileStamp> StampOf(const std::filesystem::path& file)
    {
        std::error_code sizeError;
        std::error_code timeError;
        const MCFileStamp stamp{.Size = std::filesystem::file_size(file, sizeError),
                                .Written = std::filesystem::last_write_time(file, timeError)};
        return sizeError || timeError ? std::nullopt : std::optional(stamp);
    }

    /// <summary>
    /// Why a kept copy wasn't read: none is kept, or what's wrong with the one that is; and its bytes when they read
    /// whole but aren't a save of the campaign this game reads (another version's, damaged, another campaign's).
    /// </summary>
    struct MCCopyUnread
    {
        bool None = false;
        std::string Reason;
        std::optional<std::vector<uint8_t>> Bytes;
    };

    /// <summary>The bytes of the copy kept at <paramref name="place"/>, whatever they are; or why there are none.</summary>
    std::expected<std::vector<uint8_t>, MCCopyUnread> ReadKeptBytes(const MCCopyPlace& place)
    {
        std::optional<MCDiskFile> file = MCDiskFile::Open(place.Read, MCDiskFileMode::Read, MCDiskFileReads::Direct);

        if (!file.has_value())
        {
            // One there that this game may not read is a copy all the same: never written over as if none were kept.
            std::error_code error;
            const bool isThere = std::filesystem::exists(place.Read, error) || error;
            return std::unexpected(MCCopyUnread{.None = !isThere, .Reason = "it doesn't open"});
        }

        const uint32_t size = file->Length();

        if (size > MostImage)
        {
            return std::unexpected(
                MCCopyUnread{.Reason = std::format("it's {} bytes, past a co-op save's {}", size, MostImage)});
        }

        std::vector<uint8_t> bytes(size);

        if (const size_t read = file->Read(bytes); read != size)
        {
            return std::unexpected(MCCopyUnread{.Reason = std::format("it read short ({} of {} bytes)", read, size)});
        }

        return bytes;
    }

    /// <summary>
    /// The copy kept at <paramref name="place"/> (its id checked: MCIsRandomId), read and checked (ReadCoopImage), and its
    /// campaign's; or why not. Nothing is logged: the caller says what it was.
    /// </summary>
    std::expected<MCKeptCopy, MCCopyUnread> ReadKept(const MCCopyPlace& place,
                                                     MCChassisCheck chassisCheck = MCChassisCheck::Looked)
    {
        std::expected<std::vector<uint8_t>, MCCopyUnread> whole = ReadKeptBytes(place);

        if (!whole.has_value())
        {
            return std::unexpected(std::move(whole.error()));
        }

        std::vector<uint8_t> bytes = std::move(*whole);
        std::expected<MCCoopRead, std::string> read = ReadCoopImage(bytes, chassisCheck);

        if (!read.has_value())
        {
            return std::unexpected(MCCopyUnread{.Reason = std::move(read.error()), .Bytes = std::move(bytes)});
        }

        if (read->Facts.Id != place.Id)
        {
            return std::unexpected(MCCopyUnread{.Reason = std::format("it holds campaign {}'s save", read->Facts.Id),
                                                .Bytes = std::move(bytes)});
        }

        return MCKeptCopy{.Bytes = std::move(bytes), .Facts = std::move(read->Facts)};
    }
}

void MCCoopEmptyDrop(MCCoopDrop& drop)
{
    for (auto& lance : drop)
    {
        lance.fill(EmptyDropSlot);
    }
}

MCCoopCompany::MCCoopCompany()
    : WarriorList(std::make_unique<MCLogWarriorList>())
    , AssignedWarriorList(std::make_unique<MCLogWarriorList>())
    , MechList(std::make_unique<MCLogMechList>())
    , VehicleList(std::make_unique<MCLogVehicleList>())
    , ForceMechList(std::make_unique<MCLogMechList>())
    , ForceVehicleList(std::make_unique<MCLogVehicleList>())
    , ComponentInventory(std::make_unique<MCInventoryList>())
{
    MCCoopEmptyDrop(DeploySlots);
}

MCCoopCompany::~MCCoopCompany() = default;
MCCoopCompany::MCCoopCompany(MCCoopCompany&&) noexcept = default;
MCCoopCompany& MCCoopCompany::operator=(MCCoopCompany&&) noexcept = default;

void MCCoopCompany::SwapWith(MCLogistics& logistics)
{
    std::swap(WarriorList, logistics.WarriorList);
    std::swap(AssignedWarriorList, logistics.AssignedWarriorList);
    std::swap(MechList, logistics.MechList);
    std::swap(VehicleList, logistics.VehicleList);
    std::swap(ForceMechList, logistics.ForceMechList);
    std::swap(ForceVehicleList, logistics.ForceVehicleList);
    std::swap(ComponentInventory, logistics.ComponentInventory);
    std::swap(DeploySlots, logistics.DeploySlots);
    std::swap(ResourcePoints, ::ResourcePoints);
    std::swap(NextSeatNumber, logistics.NextSeatNumber);
    std::swap(ComStar, logistics.ComStar);
}

std::optional<MCCoopCompany> MCCoopCompany::ReadStart(std::string_view startFile)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (logistics == nullptr)
    {
        SDL_Log("Co-op: no logistics to read the start file %.*s with", static_cast<int>(startFile.size()),
                startFile.data());
        return std::nullopt;
    }

    MCCoopCompany start;
    // As NEW CAMPAIGN reads it (MCMainMenuModel's CampaignStartPieces): not a new campaign's flag, nor a save's force.
    const int32_t result = LoadCompany(start, *logistics, startFile, StartExtension, false);

    if (result != 0)
    {
        SDL_Log("Co-op: the start file %.*s was refused (%d)", static_cast<int>(startFile.size()), startFile.data(),
                result);
        return std::nullopt;
    }

    return start;
}

std::vector<MCCoopCompany> MCCoopCompany::Deal(MCCoopCompany& start, size_t seats)
{
    std::vector<MCCoopCompany> shares(std::max<size_t>(seats, 1));
    // The running turn: the force mechs with their pilots from turn 0, then each kind after the last.
    const auto forceMechs = static_cast<size_t>(start.ForceMechList->GetMechCount());
    DealForce(start, shares);
    const auto mechCount = [](const MCLogMechList& list) { return list.GetMechCount(); };
    const auto extractMech = [](MCLogMechList& list, int32_t index) { return list.ExtractMech(index); };
    const auto addMech = [](MCLogMechList& list, std::shared_ptr<MCLogMech> mech)
    { list.AddMech(std::move(mech), false); };
    const auto vehicleCount = [](const MCLogVehicleList& list) { return list.GetVehicleCount(); };
    const auto extractVehicle = [](MCLogVehicleList& list, int32_t index) { return list.ExtractVehicle(index); };
    const auto addVehicle = [](MCLogVehicleList& list, std::shared_ptr<MCLogVehicle> vehicle)
    { list.AddVehicle(std::move(vehicle), false); };
    size_t turn = DealKind(start, shares, &MCCoopCompany::MechList, forceMechs, mechCount, extractMech, addMech);
    turn = DealKind(start, shares, &MCCoopCompany::VehicleList, turn, vehicleCount, extractVehicle, addVehicle);
    turn = DealKind(start, shares, &MCCoopCompany::ForceVehicleList, turn, vehicleCount, extractVehicle, addVehicle);
    turn = DealKind(
        start, shares, &MCCoopCompany::WarriorList, turn,
        [](const MCLogWarriorList& list) { return list.GetWarriorCount(); },
        [](MCLogWarriorList& list, int32_t index) { return list.ExtractWarrior(index); },
        [](MCLogWarriorList& list, std::shared_ptr<MCLogWarrior> pilot) { list.AddWarrior(std::move(pilot), false); });
    turn = DealPilotsWithoutMechs(start, shares, turn);
    DealComponents(start, shares, turn);
    GivePoints(start, shares);

    for (MCCoopCompany& share : shares)
    {
        const MCCoopSeatInUse inUse(share);

        if (const std::shared_ptr<MCLogistics> logistics = GlobalLog())
        {
            logistics->NumberHoldings();
            logistics->GiveSeatNumbers(true);
        }
    }

    return shares;
}

namespace
{
    /// <summary>The 'Mechs and vehicles <paramref name="company"/> has, in the force and spare.</summary>
    size_t UnitsOf(const MCCoopCompany& company)
    {
        return company.ForceMechList->Mechs.size() + company.MechList->Mechs.size() +
               company.ForceVehicleList->Vehicles.size() + company.VehicleList->Vehicles.size();
    }
}

std::optional<std::vector<MCCoopCompany>> MCCoopCompany::DealFor(size_t seats, const MCStartReader& read)
{
    std::optional<MCCoopCompany> start = read();

    while (start.has_value() && UnitsOf(*start) < seats)
    {
        std::optional<MCCoopCompany> again = read();

        if (!again.has_value())
        {
            return std::nullopt;
        }

        MCLogVehicleList& vehicles = *again->ForceVehicleList;

        if (vehicles.GetVehicleCount() == 0)
        {
            SDL_Log("Co-op: a start of %zu units for %zu players has no vehicle to deal again", UnitsOf(*start), seats);
            break;
        }

        // At the force's end, so it's dealt after all the start has: to the first seat without.
        while (vehicles.GetVehicleCount() > 0 && UnitsOf(*start) < seats)
        {
            start->ForceVehicleList->Vehicles.push_back(vehicles.ExtractVehicle(FirstPlace));
        }
    }

    if (!start.has_value())
    {
        return std::nullopt;
    }

    return Deal(*start, seats);
}

std::expected<std::vector<uint8_t>, std::string> MCCoopCompany::Image()
{
    return Parts().and_then([](const MCCoopParts& parts) { return MCCoopImageOf(parts); });
}

std::expected<MCCoopParts, std::string> MCCoopCompany::Parts()
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (logistics == nullptr)
    {
        return Refused("no logistics to make a seat's image with");
    }

    const MCCoopSeatInUse inUse(*this, *logistics);
    const MCHeldForImage held(*logistics);
    logistics->GiveSeatNumbers();
    std::expected<MCMissionLogisticsBridge::MCSaveParts, int32_t> parts =
        MCMissionLogisticsBridge::PackSaveGame(SeatImageName);

    if (!parts.has_value())
    {
        return Refused(std::format("a seat's save wasn't made ({})", CodeText(parts.error())));
    }

    return std::move(parts->Packets);
}

std::expected<MCCoopParts, std::string> MCCoopImageParts(std::span<const uint8_t> image)
{
    MCPacketFile file;

    if (std::optional<std::string> refused = OpenSeatImage(file, image); refused.has_value())
    {
        return std::unexpected(std::move(*refused));
    }

    // (Another game's bytes: the parts together held to what a state is laid out in, not each one alone.)
    MCCoopParts parts;
    size_t left = MCCoopMostLaidOut;

    for (int32_t packet = 0; packet < file.GetNumPackets(); packet++)
    {
        // (None left is one byte, which no packet left fits either: 0 would be any size.)
        file.SetMostUnpacked(static_cast<int32_t>(std::clamp(left, size_t{1}, static_cast<size_t>(MostSeatPacket))));
        std::optional<std::vector<uint8_t>> part = PacketBytes(file, packet);

        if (!part.has_value() || part->size() > left)
        {
            return std::unexpected(std::format("its packet {} of {} doesn't read, or takes it past {} bytes", packet,
                                               file.GetNumPackets(), MCCoopMostLaidOut));
        }

        left -= part->size();
        parts.push_back(std::move(*part));
    }

    return parts;
}

uint64_t MCCoopImagesPacked()
{
    return TheImagesPacked;
}

std::expected<std::vector<uint8_t>, std::string> MCCoopImageOf(std::span<const std::vector<uint8_t>> parts)
{
    ++TheImagesPacked;
    std::expected<std::vector<uint8_t>, int32_t> packed = MCMissionLogisticsBridge::PackSaveImage(SeatImageName, parts);

    if (!packed.has_value())
    {
        return Refused(std::format("a seat's save wasn't packed ({})", CodeText(packed.error())));
    }

    return std::move(*packed);
}

std::optional<std::string> MCCoopImageRefusal(std::span<const uint8_t> image)
{
    const std::expected<MCSeatFacts, std::string> facts = SeatFacts(image);
    return facts.has_value() ? std::nullopt : std::optional(facts.error());
}

std::expected<std::vector<uint8_t>, std::string> MCCoopShopOf(std::span<const uint8_t> image)
{
    MCPacketFile file;

    if (std::optional<std::string> refused = OpenSeatImage(file, image); refused.has_value())
    {
        return std::unexpected(std::move(*refused));
    }

    std::optional<std::vector<uint8_t>> shop = PacketBytes(file, file.GetNumPackets() - 1);

    if (!shop.has_value())
    {
        return std::unexpected("its shop doesn't read");
    }

    return std::move(*shop);
}

std::expected<std::vector<uint8_t>, std::string> MCCoopWithShop(std::span<const uint8_t> image,
                                                                std::span<const uint8_t> shop)
{
    std::expected<MCCoopParts, std::string> parts = MCCoopImageParts(image);

    if (!parts.has_value())
    {
        return std::unexpected(std::move(parts.error()));
    }

    // The same shop, the same bytes: not packed again.
    if (std::ranges::equal(parts->back(), shop))
    {
        return std::vector<uint8_t>(image.begin(), image.end());
    }

    parts->back().assign(shop.begin(), shop.end());
    return MCCoopImageOf(*parts);
}

std::vector<uint8_t> MCCoopShopFor(const MCCoopCompany& company, std::span<const uint8_t> shop)
{
    // A MechWarrior's two lines in the purchase file, as the save writes them (MCMissionLogisticsBridge's
    // WritePurchaseFile).
    constexpr std::string_view Profile = "st Profile=\"";
    constexpr std::string_view Status = "\"\r\nl Status=";
    constexpr char LineEnd = '\r';
    std::string text(shop.begin(), shop.end());

    for (size_t name = text.find(Profile); name != std::string::npos; name = text.find(Profile, name))
    {
        name += Profile.size();
        const size_t nameEnd = text.find(Status, name);
        const size_t status = nameEnd == std::string::npos ? nameEnd : nameEnd + Status.size();
        const size_t end = text.find(LineEnd, status);

        if (end == std::string::npos)
        {
            break;
        }

        const int32_t descIndex = MCPurPilotList::ReadPilot(text.substr(name, nameEnd - name)).DescIndex;

        if (const int32_t own = OwnPilotStatus(*company.WarriorList, *company.AssignedWarriorList, descIndex, -1);
            own != -1)
        {
            text.replace(status, end - status, std::to_string(own));
        }
    }

    return {text.begin(), text.end()};
}

void MCCoopCopiesInFileOrder(const MCLogMech& mech)
{
    for (const std::shared_ptr<MCLogInventoryItem>& item : mech.Inventory->Items)
    {
        std::ranges::stable_sort(item->Stats, {}, &MCLogInventoryStat::ItemNum);
    }
}

uint64_t MCCoopCompany::ImagesRead()
{
    return TheImagesRead;
}

std::expected<MCCoopCompany, std::string> MCCoopCompany::FromImage(std::span<const uint8_t> image,
                                                                   std::string_view results, uint32_t next)
{
    if (const std::expected<MCSeatFacts, std::string> facts = SeatFacts(image); !facts.has_value())
    {
        return Refused(std::format("a seat's image refused: {}", facts.error()));
    }

    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (logistics == nullptr)
    {
        return Refused("no logistics to read a seat's image with");
    }

    // The shop's lists made again by the load, and the company's own new: counted for the screens' picks.
    ++TheImagesRead;

    MCCoopCompany company;

    if (next > MCLogistics::MostSeatNumber)
    {
        SDL_Log("Co-op: a seat's next number %u isn't one a game gives: its image's taken", next);
    }
    else
    {
        company.NextSeatNumber = next;
    }

    // As LOAD GAME loads a save: no new campaign, the save's force. With results, as single player's way back from a
    // won mission loads its start: the time passing, the results applied, the next mission's shop. Read from its bytes:
    // an order the disk refuses (a full one) is undone from the image before it, which needs no disk of its own.
    if (const int32_t result =
            LoadCompany(company, *logistics, SeatImageName, SeatExtension, results.empty(), results, image);
        result != 0)
    {
        return Refused(std::format("a seat's image was refused by the load ({})", CodeText(result)));
    }

    // Port fix (Redux HD): nor one with a 'Mech without an engine: 'MECH BAY reads every 'Mech's.
    for (const MCLogMechList& mechs : {std::cref(*company.ForceMechList), std::cref(*company.MechList)})
    {
        if (const auto bare = std::ranges::find_if(mechs.Mechs, [](const std::shared_ptr<MCLogMech>& mech)
                                                   { return MCMechBay::EngineOf(*mech) == nullptr; });
            bare != mechs.Mechs.end())
        {
            return Refused(std::format("a seat's image refused: its {} has no engine", (*bare)->MechName));
        }
    }

    CopiesInFileOrder(company);
    return company;
}

MCCoopSeatInUse::MCCoopSeatInUse(MCCoopCompany& company, MCOptionalRef<MCLogistics> logistics)
    : _Company(company)
    , _Held(logistics.has_value() ? nullptr : GlobalLog())
    , _Logistics(logistics.has_value() ? logistics : MCOptionalOf(_Held))
{
    Assert(_Logistics.has_value(), 0, "Co-op: no logistics to put a seat in");

    if (_Logistics.has_value())
    {
        _Company.SwapWith(*_Logistics);
    }
}

MCCoopSeatInUse::~MCCoopSeatInUse()
{
    if (_Logistics.has_value())
    {
        _Company.SwapWith(*_Logistics);
    }
}

std::optional<size_t> MCCoopCampaign::Seat(std::string_view key, std::string_view name, uint32_t player)
{
    const auto sitDown = [&](size_t seat)
    {
        MCCoopSeat& taken = Seats[seat];
        taken.Key = key;
        taken.Name = name;
        taken.Present = true;
        taken.Player = player;
        return seat;
    };

    // One player sits in one seat: seated under this key (none included), the player keeps it; under another, leaves it
    // first.
    if (const std::optional<size_t> sitting = SeatOf(player); sitting.has_value())
    {
        if (Seats[*sitting].Key == key)
        {
            return sitDown(*sitting);
        }

        Leave(player);
    }

    // The seat kept for the key, unless another player sits there now.
    if (!key.empty())
    {
        const auto kept = std::ranges::find_if(Seats, [&](const MCCoopSeat& seat)
                                               { return seat.Key == key && (!seat.Present || seat.Player == player); });

        if (kept != Seats.end())
        {
            return sitDown(static_cast<size_t>(kept - Seats.begin()));
        }

        // Port fix (Redux HD): another player sits in the key's seat: no second one is given it.
        if (HasOtherSeat(key, Seats.size()))
        {
            return std::nullopt;
        }
    }

    // A newcomer: the first seat whose player is away.
    if (const auto away = std::ranges::find_if(Seats, [](const MCCoopSeat& seat) { return !seat.Present; });
        away != Seats.end())
    {
        return sitDown(static_cast<size_t>(away - Seats.begin()));
    }

    if (Seats.size() >= MostSeats)
    {
        return std::nullopt;
    }

    OpenSeat(*this);
    return sitDown(Seats.size() - 1);
}

bool MCCoopCampaign::KeptFor(std::string_view key, uint32_t player) const
{
    return !key.empty() && std::ranges::any_of(Seats, [&](const MCCoopSeat& seat)
                                               { return seat.Key == key && (!seat.Present || seat.Player == player); });
}

bool MCCoopCampaign::HasOtherSeat(std::string_view key, size_t seat) const
{
    return !key.empty() && std::ranges::any_of(std::views::iota(size_t{0}, Seats.size()),
                                               [&](size_t at) { return at != seat && Seats[at].Key == key; });
}

bool MCCoopCampaign::SeatAt(std::string_view key, std::string_view name, uint32_t player, size_t seat)
{
    const bool opens = seat == Seats.size() && Seats.size() < MostSeats;

    if ((!opens && (seat >= Seats.size() || Seats[seat].Present)) || HasOtherSeat(key, seat))
    {
        return false;
    }

    // One player sits in one seat.
    Leave(player);

    if (opens)
    {
        OpenSeat(*this);
    }

    MCCoopSeat& taken = Seats[seat];
    taken.Key = key;
    taken.Name = name;
    taken.Present = true;
    taken.Player = player;
    return true;
}

std::optional<size_t> MCCoopCampaign::SeatOf(uint32_t player) const
{
    const auto found =
        std::ranges::find_if(Seats, [&](const MCCoopSeat& seat) { return seat.Present && seat.Player == player; });
    return found != Seats.end() ? std::optional(static_cast<size_t>(found - Seats.begin())) : std::nullopt;
}

bool MCCoopCampaign::Leave(uint32_t player)
{
    const std::optional<size_t> seat = SeatOf(player);

    if (!seat.has_value())
    {
        return false;
    }

    Seats[*seat].Present = false;
    return true;
}

bool MCCoopCampaign::MoveSeat(uint32_t player, size_t seat)
{
    const std::optional<size_t> from = SeatOf(player);

    if (!from.has_value() || seat >= Seats.size())
    {
        return false;
    }

    if (*from == seat)
    {
        return true;
    }

    MCCoopSeat& left = Seats[*from];
    MCCoopSeat& taken = Seats[seat];
    std::swap(left.Key, taken.Key);
    std::swap(left.Name, taken.Name);
    std::swap(left.Present, taken.Present);
    std::swap(left.Player, taken.Player);
    return true;
}

bool MCCoopCampaign::DealStart(std::string_view startFile)
{
    const size_t seated = std::min(Seats.size(), MostSeats);
    // Seat index n's company: the seats taken share one deal; each later seat its share of an n+1 seat deal.
    std::vector<MCCoopCompany> dealt;

    // Port-only (Redux HD; SPEC-campaigns.md, "ALL"): each read of the start file with the campaign's tech base.
    const auto readStart = [this, startFile]
    {
        if (const std::shared_ptr<MCLogistics> logistics = GlobalLog(); logistics != nullptr)
        {
            logistics->StartAllTech = AllTech;
        }

        return MCCoopCompany::ReadStart(startFile);
    };

    if (seated > 0)
    {
        std::optional<std::vector<MCCoopCompany>> shares = MCCoopCompany::DealFor(seated, readStart);

        if (!shares.has_value())
        {
            return false;
        }

        dealt = std::move(*shares);
    }

    for (size_t seat = seated; seat < MostSeats; seat++)
    {
        std::optional<std::vector<MCCoopCompany>> shares = MCCoopCompany::DealFor(seat + 1, readStart);

        if (!shares.has_value())
        {
            return false;
        }

        dealt.push_back(std::move((*shares)[seat]));
    }

    if (Id.empty())
    {
        Id = MCRandomId();
    }

    Package = MCFanCampaign::InPlayId();
    Serial = 0;
    DealTurn = 0;
    Planet = CurPlanet;
    Mission = GlobalLog()->CurrentMission;

    for (size_t seat = 0; seat < seated; seat++)
    {
        Seats[seat].Company = std::move(dealt[seat]);
    }

    Openings.clear();
    std::ranges::move(dealt | std::views::drop(seated), std::back_inserter(Openings));
    return true;
}

std::expected<std::vector<uint8_t>, std::string> MCCoopCampaign::Image()
{
    return Pack().and_then([this](const MCCoopPacked& packed) { return SaveOf(packed); });
}

std::optional<std::string> MCCoopCampaign::NotPacked() const
{
    if (!MCIsRandomId(Id))
    {
        return "a co-op campaign with no id (never dealt) isn't saved";
    }

    const size_t companies = Seats.size() + Openings.size();

    if (companies == 0 || companies > MostSeats)
    {
        return std::format("co-op campaign {} holds {} companies: none, or past {}", Id, companies, MostSeats);
    }

    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (logistics == nullptr)
    {
        return std::format("no logistics to save co-op campaign {} with", Id);
    }

    // Each image holds the logistics' mission, planet and shop: the campaign's.
    if (logistics->CurrentMission != Mission || CurPlanet != Planet)
    {
        return std::format("co-op campaign {} is at planet {}'s mission {}, the logistics at {}'s {}", Id, Planet,
                           Mission, CurPlanet, logistics->CurrentMission);
    }

    for (size_t seat = 0; seat < Seats.size(); seat++)
    {
        if (!IsSeatKey(Seats[seat].Key))
        {
            return std::format("co-op campaign {}'s seat {} has a key that isn't one", Id, seat);
        }
    }

    return std::nullopt;
}

std::expected<MCCoopPacked, std::string> MCCoopCampaign::Pack()
{
    if (std::optional<std::string> refused = NotPacked(); refused.has_value())
    {
        return Refused(std::move(*refused));
    }

    MCCoopPacked packed;
    std::string refusal;
    const auto add = [&](MCCoopCompany& company, std::string_view what)
    {
        std::expected<std::vector<uint8_t>, std::string> image = company.Image();

        if (!image.has_value())
        {
            refusal = std::format("co-op campaign {}'s {}'s image wasn't made: {}", Id, what, image.error());
            return false;
        }

        packed.Digests.push_back(DigestOf(*image));
        packed.Images.push_back(std::move(*image));
        return true;
    };

    for (size_t seat = 0; seat < Seats.size(); seat++)
    {
        if (!add(Seats[seat].Company, std::format("seat {}", seat)))
        {
            return Refused(std::move(refusal));
        }
    }

    for (size_t opening = 0; opening < Openings.size(); opening++)
    {
        if (!add(Openings[opening], std::format("opening {}", opening)))
        {
            return Refused(std::move(refusal));
        }
    }

    return packed;
}

namespace
{
    /// <summary>Co-op campaign <paramref name="header"/>'s save made of its companies <paramref name="packed"/>, or why not (logged).</summary>
    std::expected<std::vector<uint8_t>, std::string> SaveMade(const MCCoopHeader& header, const MCCoopPacked& packed)
    {
        const std::expected<std::vector<uint8_t>, std::string> file =
            HeaderImage(header, packed.Digests)
                .and_then([&packed](const std::vector<uint8_t>& bytes) { return PackCoopFile(bytes, packed.Images); });

        if (!file.has_value())
        {
            return Refused(std::format("co-op campaign {}'s save: {}", header.Id, file.error()));
        }

        return file;
    }
}

std::expected<std::vector<uint8_t>, std::string> MCCoopCampaign::SaveOf(const MCCoopPacked& packed) const
{
    return SaveMade(Header(), packed);
}

std::expected<std::vector<uint8_t>, std::string> MCCoopCampaign::SaveOf(const MCCoopImages& images) const
{
    return Header().SaveOf(images);
}

MCCoopHeader MCCoopCampaign::Header() const
{
    MCCoopHeader header{.Id = Id,
                        .Serial = Serial,
                        .Planet = Planet,
                        .Mission = Mission,
                        .Won = Won,
                        .AllTech = AllTech,
                        .DealTurn = DealTurn,
                        .Openings = Openings.size(),
                        .Package = Package};

    if (const std::shared_ptr<MCMission> mission = ::Mission();
        header.Package.has_value() && header.Package == MCFanCampaign::InPlayId() && mission != nullptr &&
        Mission >= 0 && static_cast<size_t>(Mission) < mission->Scenarios.size())
    {
        header.Scenario = mission->Scenarios[static_cast<size_t>(Mission)];
    }

    std::ranges::transform(Seats, std::back_inserter(header.Seats), [](const MCCoopSeat& seat)
                           { return MCCoopHeader::MCSeat{.Key = seat.Key, .Name = seat.Name}; });
    return header;
}

std::expected<std::vector<uint8_t>, std::string> MCCoopHeader::SaveOf(const MCCoopImages& images) const
{
    if (images.Seats.size() != Seats.size() || images.Openings.size() != Openings)
    {
        return Refused(std::format("co-op campaign {}'s save: {} seats' and {} openings' images, not {} and {}", Id,
                                   images.Seats.size(), images.Openings.size(), Seats.size(), Openings));
    }

    MCCoopPacked packed{.Images = images.Seats};
    std::ranges::copy(images.Openings, std::back_inserter(packed.Images));
    std::ranges::transform(packed.Images, std::back_inserter(packed.Digests),
                           [](const std::vector<uint8_t>& image) { return DigestOf(image); });
    return SaveMade(*this, packed);
}

bool MCCoopNewer::PutIn(MCCoopImages& images) const
{
    if (Shop.empty())
    {
        return true;
    }

    bool taken = true;
    const auto take = [&taken](std::vector<uint8_t>& image, std::expected<std::vector<uint8_t>, std::string> now)
    {
        if (now.has_value())
        {
            image = std::move(*now);
        }
        else
        {
            SDL_Log("Co-op: a seat's or an opening's image stays as it came: %s", now.error().c_str());
            taken = false;
        }
    };

    for (size_t seat = 0; seat < images.Seats.size(); seat++)
    {
        if (const auto changed = Seats.find(seat); changed != Seats.end())
        {
            MCCoopParts parts = changed->second;
            parts.back() = Shop;
            take(images.Seats[seat], MCCoopImageOf(parts));
        }
        else
        {
            take(images.Seats[seat], MCCoopWithShop(images.Seats[seat], Shop));
        }
    }

    for (size_t opening = 0; opening < images.Openings.size(); opening++)
    {
        take(images.Openings[opening],
             MCCoopWithShop(images.Openings[opening],
                            opening < OpeningShops.size() ? std::span(OpeningShops[opening]) : std::span(Shop)));
    }

    return taken;
}

std::expected<std::vector<uint8_t>, std::string> MCCoopUnpacked::Pack() const
{
    MCCoopImages images = Images;

    if (!Newer.PutIn(images))
    {
        return Refused(std::format("co-op campaign {}'s last changes aren't in its images", Header.Id));
    }

    return Header.SaveOf(images);
}

std::expected<MCCoopCampaign, std::string> MCCoopCampaign::FromImage(std::span<const uint8_t> image)
{
    std::expected<MCCoopRead, std::string> read = CheckedRead(image);

    if (!read.has_value())
    {
        return std::unexpected(std::move(read.error()));
    }

    // Port-only (the workspace's SPEC-coop.md, "Seats and the save"): on its own campaign's data alone.
    if (read->Facts.Package != MCFanCampaign::InPlayId())
    {
        return Refused(std::format("co-op campaign {} is of {}, and the game's data are {}'s", read->Facts.Id,
                                   CampaignsOf(read->Facts.Package), CampaignsOf(MCFanCampaign::InPlayId())));
    }

    MCCoopCampaign campaign;
    campaign.Id = read->Facts.Id;
    campaign.Package = read->Facts.Package;
    campaign.Serial = read->Facts.Serial;
    campaign.Planet = read->Facts.Planet;
    campaign.Mission = read->Facts.Mission;
    campaign.Won = read->Facts.Won;
    campaign.AllTech = read->Facts.AllTech;
    campaign.DealTurn = read->DealTurn;

    // Port-only (the workspace's SPEC-coop.md, "Seats and the save"): the openings read before the seats. Each read leaves
    // the logistics its image's shop, a MechWarrior the company holds as its own copy has them (EndCampaignShop): an
    // opening's copy of one a seat lost (killed, sold) would say they're still with it. Read last, a seat's image leaves
    // the shop as the host holds it, so the campaign read gives the host's bytes again, a guest's copy among them.
    for (size_t opening = 0; opening < read->Openings.size(); opening++)
    {
        std::expected<MCCoopCompany, std::string> company = MCCoopCompany::FromImage(read->Openings[opening]);

        if (!company.has_value())
        {
            return Refused(
                std::format("co-op campaign {}'s opening {} didn't read: {}", campaign.Id, opening, company.error()));
        }

        campaign.Openings.push_back(std::move(*company));
    }

    for (size_t seat = 0; seat < read->Seats.size(); seat++)
    {
        std::expected<MCCoopCompany, std::string> company = MCCoopCompany::FromImage(read->Seats[seat]);

        if (!company.has_value())
        {
            return Refused(
                std::format("co-op campaign {}'s seat {} didn't read: {}", campaign.Id, seat, company.error()));
        }

        MCCoopSeat& taken = campaign.Seats.emplace_back();
        taken.Key = std::move(read->Keys[seat]);
        taken.Name = std::move(read->Facts.Names[seat]);
        taken.Company = std::move(*company);
    }

    // Every image a save of the campaign's mission and planet (ReadCoopImage), the loads leave the logistics there.
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    // Port-only (the workspace's SPEC-coop.md, "Seats and the save"): but for a fan campaign's mission an update of its
    // package moved, found by its name as single player's saves find it (MCLogistics' SavedMissionNow).
    if (logistics != nullptr && read->Facts.Package.has_value() && logistics->CurrentMission != campaign.Mission)
    {
        SDL_Log("Co-op: campaign %s's mission %d, %s, is mission %d now", campaign.Id.c_str(), campaign.Mission,
                read->Facts.Scenario.c_str(), logistics->CurrentMission);
        campaign.Mission = logistics->CurrentMission;
    }

    if (logistics == nullptr || logistics->CurrentMission != campaign.Mission || CurPlanet != campaign.Planet)
    {
        return Refused(std::format("co-op campaign {} read, the logistics isn't at its planet {}'s mission {}",
                                   campaign.Id, campaign.Planet, campaign.Mission));
    }

    return campaign;
}

std::expected<MCCoopCopy, std::string> MCCoopCampaign::Facts(std::span<const uint8_t> image)
{
    return CheckedRead(image).transform([](MCCoopRead&& read) { return std::move(read.Facts); });
}

bool MCCoopCampaign::Keeps(std::span<const uint8_t> image, std::string_view key)
{
    return !key.empty() &&
           CheckedRead(image)
               .transform([key](const MCCoopRead& read) { return std::ranges::contains(read.Keys, key); })
               .value_or(false);
}

std::expected<MCCoopImages, std::string> MCCoopCampaign::Images(std::span<const uint8_t> image)
{
    return CheckedRead(image).transform(
        [](MCCoopRead&& read)
        { return MCCoopImages{.Seats = std::move(read.Seats), .Openings = std::move(read.Openings)}; });
}

namespace
{
    /// <summary>
    /// Port-only (Redux HD): the copy this game last wrote or read, and its file as it then stood: each planning order
    /// writes the next over it, which read the one before back whole (and checked it) though nothing else had touched it.
    /// </summary>
    /// <remarks>Threads: the copies' writer's, and the game's once it has finished (MCCoopCampaign::FinishKeeping).</remarks>
    struct MCKnownCopy
    {
        std::filesystem::path File;
        MCFileStamp Stamp;
        MCKeptCopy Copy;
    };

    std::optional<MCKnownCopy>& TheKnownCopy()
    {
        static std::optional<MCKnownCopy> known;
        return known;
    }

    /// <summary>The copy kept at <paramref name="place"/>, known already while its file is as this game left it; none otherwise.</summary>
    std::optional<MCKeptCopy> KnownCopy(const MCCopyPlace& place)
    {
        const std::optional<MCKnownCopy>& known = TheKnownCopy();
        return known.has_value() && known->Copy.Facts.Id == place.Id && known->File == place.Read &&
                       StampOf(place.Read) == known->Stamp
                   ? std::optional(known->Copy)
                   : std::nullopt;
    }

    /// <summary><paramref name="copy"/>, <paramref name="file"/> as just written or read: known (<see cref="KnownCopy"/>) while the file stays as it is.</summary>
    void Know(const std::filesystem::path& file, MCKeptCopy copy)
    {
        const std::optional<MCFileStamp> stamp = StampOf(file);
        TheKnownCopy() = stamp.has_value()
                             ? std::optional(MCKnownCopy{.File = file, .Stamp = *stamp, .Copy = std::move(copy)})
                             : std::nullopt;
    }

    /// <summary>When the kept copy <paramref name="file"/> was last written (MCCoopCampaign::CopySaved).</summary>
    SDL_Time SavedTime(const std::filesystem::path& file)
    {
        std::error_code error;
        const std::filesystem::file_time_type written = std::filesystem::last_write_time(file, error);

        if (error)
        {
            SDL_Log("Co-op: %s's time can't be told (%s)", MCFileSystem::ToUtf8(file).c_str(), error.message().c_str());
            return 0;
        }

        return MCSaves::TimeOf(written);
    }

    /// <summary>
    /// <paramref name="image"/>, a save checked (<paramref name="facts"/> its), written at <paramref name="place"/> as its
    /// campaign's copy over <paramref name="kept"/> (or why that wasn't read), when newer unless it's the host's (<paramref name="hosts"/>); with
    /// <paramref name="backUp"/>, a copy kept that differs written beside it first, as its backup.
    /// </summary>
    MCCoopKept WriteCopy(const MCCopyPlace& place, const MCCoopCopy& facts, std::span<const uint8_t> image, bool hosts,
                         bool backUp, const std::expected<MCKeptCopy, MCCopyUnread>& kept)
    {
        const std::string gamePath = CopyPath(facts.Id);
        const auto bytesOf = [](std::span<const uint8_t> bytes)
        { return std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()); };
        // Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a copy kept, backed up beside it
        // before the save offered takes its place, named by its serial (none: 0) and when it was written, so two copies
        // at one serial (a campaign played on apart) each keep their own; its bytes as read, or with none (too long to
        // read) copied as they are. Whether it was written (logged).
        const auto backUpKept = [&](const std::optional<std::vector<uint8_t>>& bytes, uint32_t serial)
        {
            const std::string backup =
                std::format("{}-{}-{}{}", facts.Id, serial, SavedTime(place.Read), MCCoopCampaign::BackupExtension);
            const std::filesystem::path file = place.Write.parent_path() / backup;
            std::error_code error;

            if (bytes.has_value() ? !PutBytesDurably(*MakeDisk(), file, bytesOf(*bytes))
                                  : !std::filesystem::copy_file(
                                        place.Read, file, std::filesystem::copy_options::overwrite_existing, error))
            {
                SDL_Log("Co-op: %s wasn't written: %s stays, the save offered (serial %u) not kept", backup.c_str(),
                        gamePath.c_str(), facts.Serial);
                return false;
            }

            SDL_Log("Co-op: %s backed up as %s: the save offered, serial %u, takes its place", gamePath.c_str(),
                    backup.c_str(), facts.Serial);
            return true;
        };

        if (kept.has_value())
        {
            if ((!hosts && kept->Facts.Serial >= facts.Serial) || std::ranges::equal(kept->Bytes, image))
            {
                return MCCoopKept::NotNewer;
            }

            if (backUp && !backUpKept(kept->Bytes, kept->Facts.Serial))
            {
                return MCCoopKept::NotWritten;
            }
        }
        else if (!kept.error().None)
        {
            // Port-only (the r16 review): a copy this game doesn't read (a later version's, damaged) may still be the
            // campaign's furthest: backed up first, whatever the caller asked; one that doesn't read at all (the disk
            // failing) stays, the save offered not kept.
            SDL_Log("Co-op: %s refused (%s): the save offered, serial %u, takes its place once it's backed up",
                    gamePath.c_str(), kept.error().Reason.c_str(), facts.Serial);

            if (!backUpKept(kept.error().Bytes, 0))
            {
                return MCCoopKept::NotWritten;
            }
        }

        if (!PutBytesDurably(*MakeDisk(), place.Write, bytesOf(image)))
        {
            SDL_Log("Co-op: %s, serial %u, wasn't written; the copy kept, if any, stays", gamePath.c_str(),
                    facts.Serial);
            return MCCoopKept::NotWritten;
        }

        Know(place.Write, {.Bytes = {image.begin(), image.end()}, .Facts = facts});
        return MCCoopKept::Kept;
    }

    /// <summary>
    /// MCCoopCampaign::KeepCopy's and KeepHostsCopy's: <paramref name="image"/> checked, then kept (<see
    /// cref="WriteCopy"/>).
    /// </summary>
    MCCoopKept KeepImage(std::span<const uint8_t> image, bool hosts, bool backUp)
    {
        MCCoopCampaign::FinishKeeping();
        const std::expected<MCCoopRead, std::string> read = ReadCoopImage(image);

        if (!read.has_value())
        {
            SDL_Log("Co-op: a co-op save offered to keep refused: %s", read.error().c_str());
            return MCCoopKept::Refused;
        }

        const MCCopyPlace place(read->Facts.Id);

        if (!place.Takes(read->Facts))
        {
            return MCCoopKept::Refused;
        }

        std::optional<MCKeptCopy> known = KnownCopy(place);
        return WriteCopy(place, read->Facts, image, hosts, backUp,
                         known.has_value() ? std::expected<MCKeptCopy, MCCopyUnread>(std::move(*known))
                                           : ReadKept(place));
    }

    /// <summary>
    /// MCCoopCampaign::KeepLater's, on the writer's thread: the disk's work alone (the game's files aren't looked in). A
    /// copy kept that isn't known is unread here, so backed up whatever it holds.
    /// </summary>
    MCCoopKept KeepOnWriter(const MCCopyPlace& place, const std::vector<uint8_t>& image, const MCCoopKeepAs& as)
    {
        const std::expected<MCCoopRead, std::string> read = ReadCoopImage(image, MCChassisCheck::Known);

        if (!read.has_value())
        {
            SDL_Log("Co-op: a co-op save to keep refused: %s", read.error().c_str());
            return MCCoopKept::Refused;
        }

        if (!place.Takes(read->Facts))
        {
            return MCCoopKept::Refused;
        }

        const auto kept = [&place]() -> std::expected<MCKeptCopy, MCCopyUnread>
        {
            if (std::optional<MCKeptCopy> known = KnownCopy(place); known.has_value())
            {
                return std::move(*known);
            }

            std::expected<std::vector<uint8_t>, MCCopyUnread> bytes = ReadKeptBytes(place);

            if (!bytes.has_value())
            {
                return std::unexpected(std::move(bytes.error()));
            }

            return std::unexpected(
                MCCopyUnread{.Reason = "not as this game last read or wrote it", .Bytes = std::move(*bytes)});
        };

        const bool backUp = as.Line != nullptr && as.Line->Own;
        const MCCoopKept result = WriteCopy(place, read->Facts, image, as.Hosts, backUp, kept());

        if (as.Line != nullptr && (result == MCCoopKept::Kept || result == MCCoopKept::NotNewer))
        {
            as.Line->Own = false;
            as.Line->Kept = image;
            as.Line->From = as.From;
        }

        return result;
    }

    /// <summary>The copies' writer: a newer save of the campaign holds all an older one did.</summary>
    MCNewestJob<MCCoopKept>& CopyWrites()
    {
        // (Made first, so it's there until the thread that uses it has ended.)
        static_cast<void>(TheKnownCopy());
        static MCNewestJob<MCCoopKept> writes;
        return writes;
    }
}

namespace
{
    /// <summary>
    /// The save <paramref name="make"/> gives, on the writer's thread, kept there as campaign <paramref name="id"/>'s copy
    /// (<see cref="KeepOnWriter"/>); not written when there's none (logged). The job's number.
    /// </summary>
    uint64_t KeepMadeLater(std::string_view id, std::function<std::expected<std::vector<uint8_t>, std::string>()> make,
                           MCCoopKeepAs as)
    {
        return CopyWrites().Ask(
            [place = MCCopyPlace(id), make = std::move(make), as = std::move(as)]
            {
                try
                {
                    const std::expected<std::vector<uint8_t>, std::string> image = make();
                    return image.has_value() ? KeepOnWriter(place, *image, as) : MCCoopKept::NotWritten;
                }
                catch (const std::exception& failed)
                {
                    SDL_Log("Co-op: a save of campaign %s wasn't kept: %s", place.Id.c_str(), failed.what());
                    return MCCoopKept::NotWritten;
                }
            });
    }
}

uint64_t MCCoopCampaign::KeepLater(std::string_view id, std::vector<uint8_t> image, MCCoopKeepAs as)
{
    return KeepMadeLater(
        id, [image = std::move(image)] { return std::expected<std::vector<uint8_t>, std::string>(image); },
        std::move(as));
}

uint64_t MCCoopCampaign::KeepLater(MCCoopUnpacked save, MCCoopKeepAs as)
{
    const std::string id = save.Header.Id;
    return KeepMadeLater(id, [save = std::move(save)] { return save.Pack(); }, std::move(as));
}

std::optional<MCCoopKept> MCCoopCampaign::KeptLater(uint64_t number)
{
    return CopyWrites().Ended(number);
}

void MCCoopCampaign::FinishKeeping()
{
    CopyWrites().Finish();
}

MCCoopKept MCCoopCampaign::KeepCopy(std::span<const uint8_t> image)
{
    return KeepImage(image, false, false);
}

MCCoopKept MCCoopCampaign::KeepHostsCopy(std::span<const uint8_t> image, bool backUp)
{
    return KeepImage(image, true, backUp);
}

std::expected<std::vector<uint8_t>, std::string> MCCoopCampaign::ReadCopy(std::string_view id)
{
    if (!MCIsRandomId(id))
    {
        return Refused(
            std::format("no copy is read for an id that isn't a co-op campaign's ({} characters)", id.size()));
    }

    FinishKeeping();
    const MCCopyPlace place(id);
    std::expected<MCKeptCopy, MCCopyUnread> kept = ReadKept(place);

    if (!kept.has_value())
    {
        if (kept.error().None)
        {
            return std::unexpected(std::format("no copy of co-op campaign {} is kept", id));
        }

        return Refused(std::format("{} refused: {}", CopyPath(id), kept.error().Reason));
    }

    Know(place.Read, *kept);
    return std::move(kept->Bytes);
}

namespace
{
    /// <summary>
    /// Port-only (Redux HD): a kept copy's file as it stood when <see cref="MCCoopCampaign::Copies"/> last read it
    /// whole: its size, when it was written, and its facts.
    /// </summary>
    struct MCCopyRead
    {
        MCFileStamp Stamp;
        MCCoopCopy Facts;
    };

    /// <summary>
    /// Port-only (Redux HD): each kept copy's last read whole, by its file (resolved), so HOST GAME's and CHOOSE
    /// CAMPAIGN's lists read only the copies written since (unpacking one and checking its seats' digests is over half
    /// a millisecond late in a campaign). Loading a copy (ReadCopy) always reads it whole.
    /// </summary>
    std::map<std::filesystem::path, MCCopyRead>& CopyReads()
    {
        static std::map<std::filesystem::path, MCCopyRead> reads;
        return reads;
    }

    /// <summary>
    /// The kept copy at <paramref name="place"/>'s facts, its saved time its file's (<see cref="MCCoopCampaign::Copies"/>),
    /// or why it's refused: read whole unless its file's size and time are those it was last read whole at.
    /// </summary>
    std::expected<MCCoopCopy, std::string> CopyFacts(const MCCopyPlace& place, MCChassisCheck chassisCheck)
    {
        const std::filesystem::path& file = place.Read;
        // A file the disk can't tell the size or time of (one a test holds in memory) is read whole each time.
        const std::optional<MCFileStamp> stamp = StampOf(file);
        std::map<std::filesystem::path, MCCopyRead>& reads = CopyReads();

        if (stamp.has_value())
        {
            if (const auto read = reads.find(file); read != reads.end() && read->second.Stamp == *stamp)
            {
                return read->second.Facts;
            }
        }

        std::expected<MCKeptCopy, MCCopyUnread> kept = ReadKept(place, chassisCheck);

        if (!kept.has_value())
        {
            // Not remembered: what refused it may pass (another program holding the file), its size and time the same.
            return std::unexpected(std::move(kept.error().Reason));
        }

        // Port-only (the workspace's SPEC-coop.md, "Hosting"): its file's time, the copy's date in HOST GAME.
        kept->Facts.Saved = stamp.has_value() ? MCSaves::TimeOf(stamp->Written) : SavedTime(file);

        if (stamp.has_value())
        {
            reads.insert_or_assign(file, MCCopyRead{.Stamp = *stamp, .Facts = kept->Facts});
        }

        return std::move(kept->Facts);
    }
}

std::vector<MCCoopCopy> MCCoopCampaign::Copies()
{
    return Copies(MCFanCampaign::InPlayId());
}

std::vector<MCCoopCopy> MCCoopCampaign::Copies(const std::optional<std::string>& package)
{
    FinishKeeping();
    std::vector<MCCoopCopy> copies;
    std::optional<MCFanCampaign::MCReader> reader;
    std::vector<std::string> names;
    const std::string pattern = GamePath(SavePath, "*", MCCoopCampaign::CopyExtension);

    if (package == MCFanCampaign::InPlayId())
    {
        names = MCFileSystem::FindFiles(pattern);
    }
    else
    {
        reader.emplace(package);
        std::ranges::transform(reader->FindFileSources(pattern), std::back_inserter(names), &MCFoundFile::Name);
    }

    // (Each name ends with the extension, the pattern's, case ignored.)
    for (const std::string& name : names)
    {
        const std::string_view id =
            std::string_view(name).substr(0, name.size() - std::min(name.size(), CopyExtension.size()));

        if (!MCIsRandomId(id))
        {
            SDL_Log("Co-op: %s%s isn't named as a co-op campaign's copy (its id): left out", SavePath.c_str(),
                    name.c_str());
            continue;
        }

        std::expected<MCCoopCopy, std::string> facts = reader.has_value()
                                                           ? CopyFacts(MCCopyPlace(id, *reader), MCChassisCheck::Known)
                                                           : CopyFacts(MCCopyPlace(id), MCChassisCheck::Looked);

        if (!facts.has_value())
        {
            SDL_Log("Co-op: %s refused: %s", CopyPath(id).c_str(), facts.error().c_str());
            continue;
        }

        // Port-only (the workspace's SPEC-coop.md, "Hosting"): one found under the package's folder (1998's, where the
        // game folder is the user folder) is another's.
        if (facts->Package != package)
        {
            continue;
        }

        copies.push_back(std::move(*facts));
    }

    return copies;
}

SDL_Time MCCoopCampaign::CopySaved(std::string_view id)
{
    FinishKeeping();
    return SavedTime(MCFileSystem::Resolve(CopyPath(id)));
}

bool MCCoopCampaign::DeleteCopy(std::string_view id)
{
    return DeleteCopy(id, MCFanCampaign::InPlayId());
}

bool MCCoopCampaign::DeleteCopy(std::string_view id, const std::optional<std::string>& package)
{
    if (!MCIsRandomId(id))
    {
        SDL_Log("Co-op: no copy is deleted for an id that isn't a co-op campaign's (%zu characters)", id.size());
        return false;
    }

    FinishKeeping();

    if (!(package == MCFanCampaign::InPlayId() ? MCFileSystem::RemoveSave(CopyPath(id))
                                               : MCFanCampaign::MCReader(package).RemoveSave(CopyPath(id))))
    {
        SDL_Log("Co-op: %s couldn't be deleted", CopyPath(id).c_str());
        return false;
    }

    SDL_Log("Co-op: this game's copy of campaign %.*s deleted", static_cast<int>(id.size()), id.data());
    return true;
}

std::vector<size_t> MCCoopCampaign::DealRound(std::span<const size_t> finishers, uint32_t dealTurn)
{
    std::vector<size_t> round(finishers.begin(), finishers.end());
    std::ranges::sort(round);
    const auto [first, last] = std::ranges::unique(round);
    round.erase(first, last);

    // From the first finisher at or after the turn's seat, on round.
    const auto from = std::ranges::lower_bound(round, static_cast<size_t>(dealTurn));
    std::ranges::rotate(round, from);
    return round;
}

std::vector<int32_t> MCCoopCampaign::SplitEarnings(int32_t points, std::span<const size_t> finishers, size_t seats,
                                                   uint32_t dealTurn)
{
    std::vector<int32_t> shares(seats, 0);
    std::vector<size_t> round = DealRound(finishers, dealTurn);
    std::erase_if(round, [seats](size_t seat) { return seat >= seats; });

    if (round.empty() || points <= 0)
    {
        return shares;
    }

    const int64_t pay = round.size() == ThreeFinishers ? points * ThreePaid / ThreePaidOf : points;
    const auto paid = static_cast<int64_t>(round.size());
    const auto each = static_cast<int32_t>(pay / paid);
    const auto rest = static_cast<int32_t>(pay % paid);

    for (size_t place = 0; place < round.size(); place++)
    {
        shares[round[place]] = each + (std::cmp_less(place, rest) ? 1 : 0);
    }

    return shares;
}

namespace
{
    /// <summary>The lower of two prices, either of them none.</summary>
    std::optional<int32_t> Lower(std::optional<int32_t> first, std::optional<int32_t> second)
    {
        return first.has_value() && second.has_value() ? std::min(*first, *second) : first.has_value() ? first : second;
    }

    /// <summary>
    /// The least that makes <paramref name="mech"/> fit to drop again (MCDeploy::DamageRefusal): its engine mended, and
    /// a point of structure in each location destroyed; 0 when it's fit as it is.
    /// </summary>
    int32_t LeastRepair(const MCLogistics& logistics, const MCLogMech& mech)
    {
        if (MCDeploy::DamageRefusal(mech) == MCDeploy::MCRefusal::None)
        {
            return 0;
        }

        const std::shared_ptr<MCLogInventoryStat> engine = MCMechBay::EngineOf(mech);
        const auto destroyed = static_cast<int32_t>(std::ranges::count_if(
            mech.Internals, [](const MCLogMech::ArmorPoints& location) { return location.CurArmor == 0; }));
        return (engine != nullptr ? engine->Hits * logistics.EngineCost : 0) + destroyed * logistics.InternalCost;
    }

    /// <summary>
    /// The <paramref name="buyer"/>th cheapest (from 1) of <paramref name="prices"/>, what the last of that many buyers
    /// pays for one each; the dearest when there are fewer, none when there are none.
    /// </summary>
    std::optional<int32_t> PriceFor(std::vector<int32_t> prices, size_t buyer)
    {
        if (prices.empty())
        {
            return std::nullopt;
        }

        std::ranges::sort(prices);
        return prices[std::clamp(buyer, size_t{1}, prices.size()) - 1];
    }

    /// <summary>What the last of <paramref name="buyers"/> pays for the cheapest 'Mech left in the store; none: none in stock.</summary>
    std::optional<int32_t> MechPrice(const MCLogistics& logistics, size_t buyers)
    {
        std::vector<int32_t> prices;

        for (const std::shared_ptr<MCPurMech>& mech : logistics.PurMechList->Mechs)
        {
            for (const std::unique_ptr<MCPurMechData>& variant : mech->Variants)
            {
                if (variant != nullptr && variant->NumAvailable != 0)
                {
                    // Below none is a store that never runs out of it.
                    const size_t stock =
                        variant->NumAvailable < 0 ? buyers : static_cast<size_t>(variant->NumAvailable);
                    prices.insert(prices.end(), std::min(stock, buyers), variant->Cost);
                }
            }
        }

        return PriceFor(std::move(prices), buyers);
    }

    /// <summary>What the last of <paramref name="buyers"/> pays for the cheapest MechWarrior left for hire; none: none is.</summary>
    std::optional<int32_t> HirePrice(const MCLogistics& logistics, size_t buyers)
    {
        std::vector<int32_t> prices;

        for (const std::shared_ptr<MCPurPilotData>& pilot : logistics.PurPilotList->Pilots)
        {
            if (pilot->Status == MCPurPilotData::ForHire)
            {
                prices.push_back(pilot->Cost);
            }
        }

        return PriceFor(std::move(prices), buyers);
    }

    /// <summary>Whether <paramref name="company"/> has a MechWarrior, aboard a 'Mech or spare.</summary>
    bool HasPilot(const MCCoopCompany& company)
    {
        return !company.WarriorList->Warriors.empty() || !company.AssignedWarriorList->Warriors.empty();
    }
}

std::set<std::string> MCCoopCallsignsHeld(const MCCoopCampaign& campaign)
{
    std::set<std::string> held;

    for (const MCCoopSeat& seat : campaign.Seats)
    {
        for (const MCLogWarriorList* list : {seat.Company.WarriorList.get(), seat.Company.AssignedWarriorList.get()})
        {
            if (list == nullptr)
            {
                continue;
            }

            for (const std::shared_ptr<MCLogWarrior>& warrior : list->Warriors)
            {
                held.insert(warrior->Callsign);
            }
        }
    }

    return held;
}

std::vector<std::shared_ptr<MCPurPilotData>> MCCoopHireEarly(const MCCoopCampaign& campaign,
                                                             const MCLogistics& logistics)
{
    if (logistics.PurPilotList == nullptr)
    {
        SDL_Log("Co-op: no store to hire the campaign's next MechWarriors from");
        return {};
    }

    const auto without = static_cast<size_t>(
        std::ranges::count_if(campaign.Seats, [](const MCCoopSeat& seat) { return !HasPilot(seat.Company); }));
    const auto forHire = static_cast<size_t>(logistics.PurPilotList->GetVisiblePilotCount());

    if (without <= forHire)
    {
        return {};
    }

    std::vector<std::shared_ptr<MCPurPilotData>> early =
        logistics.NextPilotsForHire(without - forHire, MCCoopCallsignsHeld(campaign));

    for (const std::shared_ptr<MCPurPilotData>& pilot : early)
    {
        pilot->Status = MCPurPilotData::ForHire;
    }

    return early;
}

int32_t MCCoopTopUp(const MCCoopCompany& company, const MCLogistics& logistics, size_t buyers)
{
    if (logistics.PurMechList == nullptr || logistics.PurPilotList == nullptr)
    {
        SDL_Log("Co-op: no store to price a seat's way back to the field by");
        return 0;
    }

    const std::optional<int32_t> forSale = MechPrice(logistics, buyers);
    std::optional<int32_t> own;

    for (const MCLogMechList* list : {company.ForceMechList.get(), company.MechList.get()})
    {
        for (const std::shared_ptr<MCLogMech>& mech : list->Mechs)
        {
            own = Lower(own, LeastRepair(logistics, *mech));
        }
    }

    const bool hasPilot = HasPilot(company);
    const std::optional<int32_t> hire = HirePrice(logistics, buyers);
    const std::optional<int32_t> mech = Lower(own, forSale);

    // Nothing the points could put right: no 'Mech owned or for sale, or nobody to fly one.
    if (!mech.has_value() || (!hasPilot && !hire.has_value()))
    {
        return 0;
    }

    if (company.ResourcePoints >= *mech + (hasPilot ? 0 : *hire))
    {
        return 0;
    }

    return std::max(forSale.value_or(*mech) + hire.value_or(0) - company.ResourcePoints, 0);
}

std::vector<size_t> MCCoopCampaign::DealInTurn(std::span<const size_t> finishers, uint32_t dealTurn, size_t things)
{
    const std::vector<size_t> round = DealRound(finishers, dealTurn);
    std::vector<size_t> dealt;

    if (round.empty())
    {
        return dealt;
    }

    dealt.reserve(things);

    for (size_t thing = 0; thing < things; thing++)
    {
        dealt.push_back(round[thing % round.size()]);
    }

    return dealt;
}

void MCCoopCampaign::RotateDeal()
{
    DealTurn = Seats.empty() ? 0 : static_cast<uint32_t>((DealTurn + 1) % Seats.size());
}
