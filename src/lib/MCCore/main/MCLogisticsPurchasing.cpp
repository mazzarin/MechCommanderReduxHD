#include "stdafx.h"
#include "main/MCLogistics.h"
#include "ai/MCMoveGeometry.h"
#include "lib/MCFatal.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCPurVehicleList.h"
#include "main/MCFanCampaign.h"
#include "main/MCGamePaths.h"
#include "main/MCLogisticsShared.h"
#include "main/MCWeaponBans.h"
#include "mission/MCMission.h"
#include "network/MCMultiPlayer.h"

int GCampaignAllTech = 0;

namespace
{
    /// <summary>The counts read from a purchase file's Header block.</summary>
    struct MCPurchaseHeader
    {
        int32_t NumMechs = 0;
        int32_t NumVehicles = 0;
        int32_t NumComponents = 0;
        int32_t NumWarriors = 0;
        int32_t NumGifts = 0;
    };

    /// <summary>
    /// The shop's Mech# blocks as their reading goes, last first: the next one's number (-1: none left), and the file
    /// names and counts that carry over from block to block.
    /// </summary>
    struct MCMechBlocks
    {
        int32_t Next = -1;
        std::string FileA;
        std::string FileJ;
        std::string FileW;
        int32_t CountA = 0;
        int32_t CountJ = 0;
        int32_t CountW = 0;
    };

    /// <summary>The longest names read of a mission's store and of a MechWarrior's profile.</summary>
    constexpr size_t MaxStoreName = 0xf9;
    constexpr size_t MaxPilotProfile = 0x7f;

    /// <summary>What a match's list without a component's block says.</summary>
    constexpr std::string_view MatchComponentError = " Could not find Purchasing Component block";

    /// <summary>How long a frame's slice of the shop's mechs may read (a mech is three profiles, about 1 ms on the M4 Pro).</summary>
    constexpr double ShopMechsSliceMs = MCScreenChange::FrameBudgetMs / 2;

    /// <summary>Opens purchase file <paramref name="name"/><c>.fit</c> under <c>MissionPath</c>.</summary>
    void OpenPurchaseFile(MCFitIniFile& file, std::string_view name, std::string_view error)
    {
        const int32_t result = file.Open(GamePath(MissionPath, name, ".fit"));
        Assert(result == 0, 0, error);
    }

    /// <summary>Reads the Header block of an open purchase file (NumGifts too when <paramref name="gifts"/>).</summary>
    MCPurchaseHeader ReadPurchaseHeader(MCFitIniFile& file, bool gifts)
    {
        MCPurchaseHeader header{};
        const int32_t result = file.SeekBlock("Header");
        Assert(result == 0, 0, " could not find header block in purchasing file ");
        header.NumMechs = ReadRequired<int32_t>(file, "NumMechs", " could not read NumMechs in purchasing file ");
        header.NumVehicles =
            ReadRequired<int32_t>(file, "NumVehicles", " could not read NumVehicles in purchasing file ");
        header.NumComponents =
            ReadRequired<int32_t>(file, "NumComponants", " could not read NumComponants in purchasing file ");
        header.NumWarriors =
            ReadRequired<int32_t>(file, "NumWarriors", " could not read NumWarriors in purchasing file ");

        if (gifts)
        {
            header.NumGifts = file.Read<int32_t>("NumGifts").value_or(0);
        }

        return header;
    }

    /// <summary>
    /// Adds the Gift# blocks' mechs and vehicles (all "pv" profiles) to the player's lists. A block without a count
    /// gives none and keeps the file name of the block before it, as the original's buffers did.
    /// </summary>
    void ReadPurchaseGifts(MCFitIniFile& file, int32_t numGifts, MCLogMechList& mechs, MCLogVehicleList& vehicles)
    {
        std::string fileName;
        int32_t numAvailable = 0;

        for (int32_t gift = 0; gift < numGifts; ++gift)
        {
            int32_t result = file.SeekBlock(std::format("Gift{}", gift));
            Assert(result == 0, 0, " could not find Gift block in purchasing file ");
            std::string giftType;
            Assert(ReadText(file, "GiftType", 2, giftType), 0, " No gift type ");
            bool read = ReadEntry(file, "NumAvailable", numAvailable);

            if (read)
            {
                read = ReadText(file, "Filename", 9, fileName);
            }

            Assert(read, 0, "Error reading Gift data ");
            const std::string profile = "pv" + fileName;
            const bool required = file.Read<bool>("Required").value_or(false);

            if (giftType.starts_with('V'))
            {
                for (int32_t i = 0; i < numAvailable; ++i)
                {
                    vehicles.AddVehicle(profile, required, false, true);
                }
            }
            else if (giftType.starts_with('M'))
            {
                for (int32_t i = 0; i < numAvailable; ++i)
                {
                    mechs.AddMech(profile, required, true, true);
                }
            }
        }
    }

    /// <summary>
    /// Adds the next Mech# block (<see cref="MCMechBlocks::Next"/>, counting down) to the shop. A variant without a count
    /// has none; its file name carries over from the block before, as the original's buffers did.
    /// </summary>
    void ReadMechBlock(MCFitIniFile& file, MCMechBlocks& blocks, MCPurMechList& mechs)
    {
        const int32_t result = file.SeekBlock(std::format("Mech{}", blocks.Next));
        Assert(result == 0, 0, " could not find mech block in purchasing file ");
        blocks.Next--;

        if (ReadEntry(file, "TypeAAvailable", blocks.CountA))
        {
            ReadText(file, "TypeAFile", 9, blocks.FileA);
        }

        if (ReadEntry(file, "TypeJAvailable", blocks.CountJ))
        {
            ReadText(file, "TypeJFile", 9, blocks.FileJ);
        }

        if (ReadEntry(file, "TypeWAvailable", blocks.CountW))
        {
            ReadText(file, "TypeWFile", 9, blocks.FileW);
        }

        mechs.AddMech(blocks.FileA, blocks.CountA, blocks.FileJ, blocks.CountJ, blocks.FileW, blocks.CountW);
    }

    /// <summary>Adds the Mech# blocks (last first) to the shop (<see cref="ReadMechBlock"/>).</summary>
    void ReadPurchaseMechs(MCFitIniFile& file, int32_t numMechs, MCPurMechList& mechs)
    {
        MCMechBlocks blocks{.Next = numMechs - 1};

        while (blocks.Next >= 0)
        {
            ReadMechBlock(file, blocks, mechs);
        }
    }

    /// <summary>
    /// Adds the Vehicle# blocks (last first) to the shop. <paramref name="prefix"/>: whether the file name gets "pv"
    /// in front (the multiplayer files; the campaign ones name the profile in full).
    /// </summary>
    void ReadPurchaseVehicles(MCFitIniFile& file, int32_t numVehicles, MCPurVehicleList& vehicles, bool prefix)
    {
        std::string fileName;
        int32_t numAvailable = 0;

        for (int32_t vehicle = numVehicles - 1; vehicle >= 0; --vehicle)
        {
            const int32_t result = file.SeekBlock(std::format("Vehicle{}", vehicle));
            Assert(result == 0, 0, " could not find vehicle block in purchasing file ");
            bool read = ReadEntry(file, "NumAvailable", numAvailable);

            if (read)
            {
                read = ReadText(file, "Filename", 9, fileName);
            }

            Assert(read, 0, "Error reading Purchasing vehicle data ");
            vehicles.AddVehicle(prefix ? "pv" + fileName : fileName, numAvailable);
        }
    }

    /// <summary>
    /// Adds the Componant# blocks to the shop's component list, each with its widgets. <paramref name="blockError"/>:
    /// the campaign files' message has a typo ("omponent") the multiplayer one lacks. Port-only (Redux HD):
    /// <paramref name="firstNumber"/> is the number the first takes, past another list's; from there on, a component the
    /// shop has already is left as it is.
    /// </summary>
    void ReadPurchaseComponents(MCFitIniFile& file, int32_t numComponents, MCInventoryList& components,
                                std::string_view blockError, int32_t firstNumber = 0)
    {
        for (int32_t component = 0; component < numComponents; ++component)
        {
            const int32_t result = file.SeekBlock(std::format("Componant{}", component));
            Assert(result == 0, static_cast<uint32_t>(result), blockError);
            const auto masterID =
                ReadRequired<uint8_t>(file, "ComponantID", " Could not find Purchasing Component masterID");
            const auto numAvailable =
                ReadRequired<int32_t>(file, "NumAvailable", " Could not find Purchasing Component Num Available");

            if (firstNumber > 0 && components.GetItemInfo(components.GetIndexFromMasterID(masterID)) != nullptr)
            {
                continue;
            }

            components.AddItem(masterID,
                               components.CreateStat(static_cast<uint8_t>(firstNumber + component), 0, 0,
                                                     static_cast<int16_t>(numAvailable), 0xff),
                               true);
            components.LoadDescription(components.GetIndexFromMasterID(masterID), std::nullopt);
        }
    }

    /// <summary>
    /// Reads Warrior# block <paramref name="warrior"/>'s Profile (and Status into <paramref name="status"/> when it
    /// isn't null).
    /// </summary>
    std::string ReadPurchaseWarrior(MCFitIniFile& file, int32_t warrior, MCOptionalRef<int32_t> status)
    {
        const int32_t result = file.SeekBlock(std::format("Warrior{}", warrior));
        Assert(result == 0, static_cast<uint32_t>(result), " Could not find Purchasing Warrior block");
        std::string profile =
            ReadRequiredText(file, "Profile", MaxPilotProfile, " Could not find Purchasing Warrior profile");

        if (status.has_value())
        {
            status->get() = ReadRequired<int32_t>(file, "Status", " Could not find Purchasing Warrior Status");
        }

        return profile;
    }

    /// <summary>The two tech bases' match lists, whose 'Mechs and components a campaign's ALL adds.</summary>
    constexpr std::array<std::string_view, 2> TechBaseLists = {"ispur", "clanpur"};

    /// <summary>
    /// Whether <paramref name="mechs"/> sells any 'Mech of the <paramref name="numMechs"/> Mech# blocks of an open purchase
    /// file (by its A variant's file, which carries over from block to block as the shop's reading has it).
    /// </summary>
    bool SellsAnyMech(MCFitIniFile& file, int32_t numMechs, const MCPurMechList& mechs)
    {
        std::string fileA;
        int32_t countA = 0;

        for (int32_t mech = numMechs - 1; mech >= 0; --mech)
        {
            if (file.SeekBlock(std::format("Mech{}", mech)) != 0)
            {
                continue;
            }

            if (ReadEntry(file, "TypeAAvailable", countA))
            {
                ReadText(file, "TypeAFile", 9, fileA);
            }

            if (std::ranges::any_of(mechs.Mechs, [&fileA](const std::shared_ptr<MCPurMech>& sold)
                                    { return MCIEquals(sold->Variants[0]->FileName, fileA); }))
            {
                return true;
            }
        }

        return false;
    }
}

namespace
{
    /// <summary>Replaces the shop's lists (mechs, vehicles, pilots, components) with new, empty ones.</summary>
    void ResetShop(MCLogistics& logistics)
    {
        logistics.PurMechList = std::make_unique<MCPurMechList>();
        logistics.PurVehicleList = std::make_unique<MCPurVehicleList>();
        logistics.PurPilotList = std::make_unique<MCPurPilotList>();
        logistics.PurchaseComponents = std::make_unique<MCInventoryList>();
    }
}

struct MCLogistics::MCShopReading
{
    /// <summary>The shop's packet of the campaign file, open.</summary>
    MCFitIniFile File;
    MCPurchaseHeader Header;
    MCMechBlocks Mechs;
    /// <summary>The current mission's purchase file (SetUpCampaignPurchasing's result).</summary>
    std::string MissionPurchaseFile;
};

auto MCLogistics::SetUpCampaignPurchasing(std::string_view purchaseFile, MCPacketFile& file) -> std::string
{
    const std::shared_ptr<MCShopReading> shop = BeginCampaignShop(purchaseFile, file);

    while (ReadShopMechs(*shop))
    {
    }

    ReadShopGoods(*shop);
    return EndCampaignShop(*shop);
}

auto MCLogistics::BeginCampaignShop(std::string_view purchaseFile, MCPacketFile& file) -> std::shared_ptr<MCShopReading>
{
    MCFitIniFile purchasing;
    int32_t result = OpenKept(purchasing, GamePath(MissionPath, purchaseFile, ".fit"));
    Assert(result == 0, 0, " could not open purchasing file ");
    result = purchasing.SeekBlock("PurchaseCosts");
    Assert(result == 0, static_cast<uint32_t>(result), "Could not find PurchaseCosts block in purchasing file");
    ArmorCost = ReadRequired<int32_t>(purchasing, "Armor", "Could not read Armor in purchasing file");
    InternalCost = ReadRequired<int32_t>(purchasing, "Internal", "Could not read Internal in purchasing file");
    EngineCost = ReadRequired<int32_t>(purchasing, "Engine", "Could not read Engine in purchasing file");
    ClanCostFactor = ReadRequired<float>(purchasing, "clan", "Could not read clan in purchasing file.");
    result = purchasing.SeekBlock("PilotCosts");
    Assert(result == 0, static_cast<uint32_t>(result), "Could not find PilotCosts block in purchasing file");
    PilotCosts[0] = ReadRequired<int32_t>(purchasing, "Green", "Could not read Green pilot in purchasing file");
    PilotCosts[1] = ReadRequired<int32_t>(purchasing, "Regular", "Could not read Regular pilot in purchasing file");
    PilotCosts[2] = ReadRequired<int32_t>(purchasing, "Veteran", "Could not read Veteran pilot in purchasing file");
    PilotCosts[3] = ReadRequired<int32_t>(purchasing, "Elite", "Could not read Elite pilot in purchasing file.");
    CampaignBriefingName.clear();

    if (purchasing.SeekBlock("CampaignBriefing") == 0)
    {
        CampaignBriefingName =
            ReadRequiredText(purchasing, "Filename", 0x29, "Could not read Campaign Briefing cinema name");
    }

    // Original behaviour: a missing Mission block leaves the block before it current.
    purchasing.SeekBlock(std::format("Mission{}", CurrentMission));
    auto shop = std::make_shared<MCShopReading>();
    shop->MissionPurchaseFile =
        ReadRequiredText(purchasing, "PurchaseFile", MaxStoreName, " could not read PurchaseFile in purchasing file");

    if (!ReadText(purchasing, "OperationCinema", 0x29, OperationCinema))
    {
        OperationCinema.clear();
    }

    AutoPlayMovie = purchasing.Read<int32_t>("AutoPlay").value_or(0) != 0;

    if (const MCFitResult<int32_t> operation = purchasing.Read<int32_t>("Operation"); operation.has_value())
    {
        // (The 1998 briefing loaded the operation's picture here, lsb_op or mcxcard.)
        Operation = *operation;
    }
    else
    {
        Operation = 0;
    }

    purchasing.Close();

    // The shop: the campaign file's last packet.
    ResetShop(*this);
    file.SeekPacket(file.GetNumPackets() - 1);
    const int32_t size = file.GetPacketSize();
    Assert(size > 0, static_cast<uint32_t>(size), " Bad Purchase Data in Campaign File ");
    result = shop->File.Open(file, static_cast<uint32_t>(size));
    Assert(result == 0, 0, " could not open mission purchasing file ");
    shop->Header = ReadPurchaseHeader(shop->File, true);
    ReadPurchaseGifts(shop->File, shop->Header.NumGifts, *MechList, *VehicleList);
    shop->Mechs.Next = shop->Header.NumMechs - 1;
    return shop;
}

auto MCLogistics::ReadShopMechs(MCShopReading& shop) -> bool
{
    const int64_t started = MCPort::PerformanceCounter();
    const auto msSince = [started]
    {
        return static_cast<double>(MCPort::PerformanceCounter() - started) * 1000.0 /
               static_cast<double>(MCPort::PerformanceFrequency());
    };

    // At least one a slice.
    do
    {
        if (shop.Mechs.Next < 0)
        {
            break;
        }

        ReadMechBlock(shop.File, shop.Mechs, *PurMechList);
    } while (msSince() < ShopMechsSliceMs);

    return shop.Mechs.Next >= 0;
}

auto MCLogistics::ReadShopGoods(MCShopReading& shop) -> void
{
    ReadPurchaseVehicles(shop.File, shop.Header.NumVehicles, *PurVehicleList, false);
    ReadPurchaseComponents(shop.File, shop.Header.NumComponents, *PurchaseComponents,
                           " Could not find Purchasing omponent block");
}

auto MCLogistics::EndCampaignShop(MCShopReading& shop) -> std::string
{
    MCFitIniFile& purchasing = shop.File;
    const MCPurchaseHeader& header = shop.Header;

    for (int32_t warrior = 0; warrior < header.NumWarriors; ++warrior)
    {
        int32_t status = 0;
        const std::string profile = ReadPurchaseWarrior(purchasing, warrior, status);
        const int32_t descIndex = MCPurPilotList::ReadPilot(profile).DescIndex;
        // A pilot the player has (or had) shows as sold, alive or dead.
        PurPilotList->AddPilot(profile, OwnPilotStatus(*WarriorList, *AssignedWarriorList, descIndex, status));
    }

    purchasing.Close();
    return shop.MissionPurchaseFile;
}

auto MCLogistics::SetUpMPPurchasing(std::string_view purchaseFile, std::string_view fileToo) -> void
{
    MCFitIniFile purchasing;
    ResetShop(*this);
    OpenPurchaseFile(purchasing, purchaseFile, " could not open mission purchasing file ");
    const MCPurchaseHeader header = ReadPurchaseHeader(purchasing, true);
    ReadPurchaseGifts(purchasing, header.NumGifts, *MechList, *VehicleList);
    ReadPurchaseMechs(purchasing, header.NumMechs, *PurMechList);
    ReadPurchaseVehicles(purchasing, header.NumVehicles, *PurVehicleList, true);
    ReadPurchaseComponents(purchasing, header.NumComponents, *PurchaseComponents, MatchComponentError);

    // Port-only (Redux HD): All tech's other side: no 'Mech is on both lists, and a component on both is sold once.
    if (!fileToo.empty())
    {
        MCFitIniFile too;
        OpenPurchaseFile(too, fileToo, " could not open mission purchasing file ");
        const MCPurchaseHeader more = ReadPurchaseHeader(too, true);
        ReadPurchaseMechs(too, more.NumMechs, *PurMechList);
        ReadPurchaseComponents(too, more.NumComponents, *PurchaseComponents, MatchComponentError, header.NumComponents);
        too.Close();
    }

    for (int32_t warrior = 0; warrior < header.NumWarriors; ++warrior)
    {
        const std::string profile = ReadPurchaseWarrior(purchasing, warrior, std::nullopt);
        const std::string callsign = MCPurPilotList::ReadPilot(profile).Callsign;

        // Only pilots the player does not already have are for hire.
        if (!WarriorList->Exists(callsign) && !AssignedWarriorList->Exists(callsign))
        {
            PurPilotList->AddPilot(profile, 0);
        }
    }

    // Port: the match's MOST SKILLED PILOT takes those more skilled off the shop, its weapon bans the banned weapons.
    HidePilotsAbove(MCMostSkilledPilot(MultiPlayer()->Played.Rules.value_or(0)));
    HideBannedWeapons(MCPlayedWeaponBans());
    purchasing.Close();
}

auto MCLogistics::AddOtherTechToShop() -> void
{
    // Each list decided on the shop as the campaign sells it, before either adds.
    std::vector<std::string_view> adding;

    for (const std::string_view list : TechBaseLists)
    {
        MCFitIniFile file;

        if (const int32_t result = file.Open(GamePath(MissionPath, list, ".fit")); result != 0)
        {
            SDL_Log("MCLogistics: ALL's list %.*s.fit didn't open (%d): the shop goes without it",
                    static_cast<int>(list.size()), list.data(), result);
            continue;
        }

        const MCPurchaseHeader header = ReadPurchaseHeader(file, false);

        if (!SellsAnyMech(file, header.NumMechs, *PurMechList))
        {
            adding.push_back(list);
        }
    }

    // The lists' components numbered past the shop's and each other's (a number a list skips stays unused).
    int32_t nextNumber = std::max(PurchaseComponents->NumItems(), 1);

    for (const std::string_view list : adding)
    {
        MCFitIniFile file;
        OpenPurchaseFile(file, list, " could not open a tech base's purchasing file ");
        const MCPurchaseHeader header = ReadPurchaseHeader(file, false);
        ReadPurchaseMechs(file, header.NumMechs, *PurMechList);
        // A component the shop has already is left as it is, as a match's second list's.
        ReadPurchaseComponents(file, header.NumComponents, *PurchaseComponents, MatchComponentError, nextNumber);
        nextNumber += header.NumComponents;
        SDL_Log("MCLogistics: ALL: %.*s's %d 'Mechs and %d components join the campaign's shop",
                static_cast<int>(list.size()), list.data(), header.NumMechs, header.NumComponents);
    }
}

auto MCLogistics::HideBannedWeapons(uint32_t bans) const -> void
{
    if (bans == 0)
    {
        return;
    }

    // The banned components aren't sold.
    std::erase_if(PurchaseComponents->Items, [bans](const std::shared_ptr<MCLogInventoryItem>& item)
                  { return MCComponentBanned(item->MasterID, bans); });

    // A mech for sale comes without them, and costs that much less: their space is free for others.
    for (const std::shared_ptr<MCPurMech>& mech : PurMechList->Mechs)
    {
        for (const std::unique_ptr<MCPurMechData>& variant : mech->Variants)
        {
            if (variant != nullptr && variant->Inventory != nullptr)
            {
                variant->Cost -= MCRemoveBanned(*variant->Inventory, bans);
                variant->CalcBR();
            }
        }
    }

    // A vehicle can't be refitted, so one carrying a banned weapon isn't sold.
    std::erase_if(PurVehicleList->Vehicles,
                  [bans](const std::shared_ptr<MCPurVehicle>& vehicle)
                  {
                      return std::ranges::any_of(vehicle->Data->Inventory->Items,
                                                 [bans](const std::shared_ptr<MCLogInventoryItem>& item)
                                                 { return MCComponentBanned(item->MasterID, bans); });
                  });
}

auto MCLogistics::HidePilotsAbove(MCPilotRank most) const -> void
{
    for (const std::shared_ptr<MCPurPilotData>& pilot : PurPilotList->Pilots)
    {
        if (pilot->Rank > static_cast<int32_t>(most) && pilot->Status == MCPurPilotData::ForHire)
        {
            pilot->Status = MCPurPilotData::OffShop;
        }
    }
}

auto MCLogistics::SetUpOldPurchasing(std::string_view purchaseFile) const -> void
{
    MCFitIniFile purchasing;
    OpenPurchaseFile(purchasing, purchaseFile, " could not open mission purchasing file ");
    const MCPurchaseHeader header = ReadPurchaseHeader(purchasing, false);

    // Changes to the shop: the counts are added to what is there (the J and W variants' files are read, unused).
    std::string fileA;
    std::string unusedFile;
    int32_t countA = 0;
    int32_t countJ = 0;
    int32_t countW = 0;

    for (int32_t mech = header.NumMechs - 1; mech >= 0; --mech)
    {
        const int32_t result = purchasing.SeekBlock(std::format("Mech{}", mech));
        Assert(result == 0, 0, " could not find mech block in purchasing file ");

        if (ReadEntry(purchasing, "TypeAAvailable", countA))
        {
            ReadText(purchasing, "TypeAFile", 9, fileA);
        }

        if (ReadEntry(purchasing, "TypeJAvailable", countJ))
        {
            ReadText(purchasing, "TypeJFile", 9, unusedFile);
        }

        if (ReadEntry(purchasing, "TypeWAvailable", countW))
        {
            ReadText(purchasing, "TypeWFile", 9, unusedFile);
        }

        PurMechList->ModMech(fileA, countA, countJ, countW);
    }

    std::string fileName;
    int32_t numAvailable = 0;

    for (int32_t vehicle = header.NumVehicles - 1; vehicle >= 0; --vehicle)
    {
        const int32_t result = purchasing.SeekBlock(std::format("Vehicle{}", vehicle));
        Assert(result == 0, 0, " could not find vehicle block in purchasing file ");
        bool read = ReadEntry(purchasing, "NumAvailable", numAvailable);

        if (read)
        {
            read = ReadText(purchasing, "Filename", 9, fileName);
        }

        Assert(read, 0, "Error reading Purchasing vehicle data ");
        PurVehicleList->ModVehicle("pv" + fileName, numAvailable);
    }

    for (int32_t component = 0; component < header.NumComponents; ++component)
    {
        const int32_t result = purchasing.SeekBlock(std::format("Componant{}", component));
        Assert(result == 0, static_cast<uint32_t>(result), " Could not find Purchasing omponent block");
        const auto masterID =
            ReadRequired<uint8_t>(purchasing, "ComponantID", " Could not find Purchasing Component masterID");
        const auto count =
            ReadRequired<int32_t>(purchasing, "NumAvailable", " Could not find Purchasing Component Num Available");
        PurchaseComponents->AddCountToItem(count, masterID);
    }

    for (int32_t warrior = 0; warrior < header.NumWarriors; ++warrior)
    {
        int32_t status = -1;
        const int32_t descIndex = MCPurPilotList::ReadPilot(ReadPurchaseWarrior(purchasing, warrior, status)).DescIndex;

        // Status 4 takes a pilot for hire off the shop; status 0 puts one back.
        for (int32_t i = 0; i < PurPilotList->GetPilotCount(); ++i)
        {
            std::shared_ptr<MCPurPilotData> pilot;
            PurPilotList->GetPilotInfo(i, pilot);

            if (pilot->DescIndex == descIndex)
            {
                if (pilot->Status == 0 && status == 4)
                {
                    PurPilotList->SetPilotStatus(descIndex, 4);
                }

                if (pilot->Status == 4 && status == 0)
                {
                    PurPilotList->SetPilotStatus(descIndex, 0);
                }
            }
        }
    }

    purchasing.Close();
}

auto MCLogistics::NextPilotsForHire(size_t most, const std::set<std::string>& held) const
    -> std::vector<std::shared_ptr<MCPurPilotData>>
{
    std::vector<std::shared_ptr<MCPurPilotData>> next;
    MCFitIniFile campaign;

    if (most == 0 || Mission() == nullptr || PurPilotList == nullptr)
    {
        return next;
    }

    if (campaign.Open(GamePath(MissionPath, PurchaseFile, ".fit")) != 0)
    {
        SDL_Log("Shop: the campaign's %s doesn't open: nobody is for hire early", PurchaseFile.c_str());
        return next;
    }

    // To the campaign's last mission: past it 1998's lists more, whose store (a match's) has every MechWarrior.
    const auto missions =
        static_cast<int32_t>(MCFanCampaign::PlayedScenarios(Mission()->Scenarios, Mission()->LastScenario).size());

    for (int32_t mission = CurrentMission + 1; mission < missions && next.size() < most; ++mission)
    {
        std::string store;
        MCFitIniFile purchasing;

        // (A mission without a store of its own: some fan campaigns' last.)
        if (campaign.SeekBlock(std::format("Mission{}", mission)) != 0 ||
            !ReadText(campaign, "PurchaseFile", MaxStoreName, store) ||
            purchasing.Open(GamePath(MissionPath, store, ".fit")) != 0 || purchasing.SeekBlock("Header") != 0)
        {
            continue;
        }

        const int32_t warriors = purchasing.Read<int32_t>("NumWarriors").value_or(0);

        for (int32_t warrior = 0; warrior < warriors && next.size() < most; ++warrior)
        {
            std::string profile;

            // As the mission's own shop reads them (SetUpOldPurchasing): without a status, for hire; and the one listed by
            // the description, as a store may name another file of theirs (Bengal Lancers').
            if (purchasing.SeekBlock(std::format("Warrior{}", warrior)) != 0 ||
                !ReadText(purchasing, "Profile", MaxPilotProfile, profile) ||
                purchasing.Read<int32_t>("Status").value_or(MCPurPilotData::ForHire) != MCPurPilotData::ForHire)
            {
                continue;
            }

            const int32_t descIndex = MCPurPilotList::ReadPilot(profile).DescIndex;
            const auto pilot = std::ranges::find_if(
                PurPilotList->Pilots, [descIndex](const std::shared_ptr<MCPurPilotData>& listed)
                { return listed->Status == MCPurPilotData::OffShop && listed->DescIndex == descIndex; });

            if (pilot != PurPilotList->Pilots.end() && !held.contains((*pilot)->Callsign) &&
                !std::ranges::contains(next, *pilot))
            {
                next.push_back(*pilot);
            }
        }
    }

    return next;
}
