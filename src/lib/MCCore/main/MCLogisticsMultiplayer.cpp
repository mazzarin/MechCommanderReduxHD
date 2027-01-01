#include "stdafx.h"
#include "gui/MCScreenFlow.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCMenuScreens.h"
#include "main/MCLogistics.h"
#include "gui/MCGuiSystem.h"
#include "lib/MCFatal.h"
#include "lib/MCFile.h"
#include "lib/MCFitIniFile.h"
#include "linkup/MCFidpMessage.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCChatView.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCMenuDialog.h"
#include "gui/MCGuiRef.h"
#include "main/MCMPPlayerLights.h"
#include "main/MCForceMessages.h"
#include "main/MCGamePaths.h"
#include "main/MCLogisticsShared.h"
#include "main/MCGameStrings.h"
#include "main/MCMatchComputerUnits.h"
#include "main/MCWeaponBans.h"
#include "mission/MCCoopIds.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMapUnits.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayerHandlers.h"
#include "network/MCRoomEnd.h"
#include "object/MCForces.h"
#include "object/MCMasterComponent.h"
#include "object/MCMoverGroup.h"
#include "sound/MCMenuSounds.h"
#include "sound/MCSoundSystem.h"
#include "sprite/MCHdArt.h"

namespace
{
    /// <summary>
    /// Reads a <c>net*.rsp</c> list from <c>ProfilePath</c>: one name per line (at most 0x28 characters), the line read
    /// when the end of the file is found left out.
    /// </summary>
    std::vector<std::string> ReadNameList(std::string_view name, std::string_view missingError)
    {
        MCFile file;
        const int32_t result = file.Open(GamePath(ProfilePath, name, ".rsp"));
        Assert(result == 0, static_cast<uint32_t>(result), missingError);
        std::vector<std::string> names;

        while (true)
        {
            std::array<char, 0x29> line{};
            file.ReadLine(line, 0x28);

            if (file.Eof())
            {
                break;
            }

            names.emplace_back(line.data());
        }

        file.Close();
        return names;
    }

    /// <summary>Item <paramref name="index"/> of a net name list (<c>netmechs.rsp</c>, ...), or empty past the end.</summary>
    std::string_view NetListItem(const std::vector<std::string>& list, size_t index)
    {
        return index < list.size() ? std::string_view(list[index]) : std::string_view();
    }

    /// <summary>Whether <paramref name="name"/> is a vehicle's profile this game has.</summary>
    bool HasVehicleProfile(std::string_view name)
    {
        MCFitIniFile file;
        std::string type;
        return !name.empty() && file.Open(GamePath(ProfilePath, name, ".fit")) == 0 && file.SeekBlock("Header") == 0 &&
               ReadText(file, "FileType", 0x7f, type) && type == "GroundVehicleProfile";
    }

    /// <summary>Whether co-op player <paramref name="playerID"/>'s seat has the unit of <paramref name="force"/>, its MechWarrior aboard.</summary>
    bool SeatHolds(uint32_t playerID, const MCDeployForce& force)
    {
        if (!force.IsMech)
        {
            return MCCoopSession::SeatVehicle(playerID, *force.SeatUnit) != nullptr;
        }

        const MCCoopSession::MCSeatMech held = MCCoopSession::SeatMech(playerID, *force.SeatUnit, force.PilotNameIndex);
        return held.Mech != nullptr && held.Pilot != nullptr;
    }

    /// <summary>The group of a deploy message's side.</summary>
    uint32_t SideGroupID(const MCDeployForce& force)
    {
        return force.ClanSide ? MultiPlayer()->ClanGroupID : MultiPlayer()->InnerSphereGroupID;
    }

    /// <summary>The master id of every component copy of <paramref name="inventory"/>, as a deploy message lists them.</summary>
    std::vector<uint8_t> DeployItems(const MCInventoryList& inventory)
    {
        std::vector<uint8_t> items;

        for (const std::shared_ptr<MCLogInventoryItem>& item : inventory.Items)
        {
            items.insert(items.end(), item->Stats.size(), item->MasterID);
        }

        return items;
    }

    /// <summary>Replaces the inventory of a part made from a deploy message with the message's components.</summary>
    void ReadDeployItems(MCLogPart& part, const MCDeployForce& force)
    {
        // A co-op seat's own (Copied) that has them already keeps them, and the damage the message doesn't say.
        if (part.Inventory != nullptr && force.SeatUnit.has_value() && DeployItems(*part.Inventory) == force.Items)
        {
            return;
        }

        part.Inventory = std::make_unique<MCInventoryList>();

        for (size_t index = 0; index < force.Items.size(); index++)
        {
            // Issue #25: a component the master list doesn't have is left out (the message comes from another machine).
            if (force.Items[index] >= NumMasterComponents())
            {
                continue;
            }

            part.Inventory->AddItem(force.Items[index],
                                    part.Inventory->CreateStat(static_cast<uint8_t>(index), 0, 0, 1, 0xff), false);
        }
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): MechWarrior
    /// <paramref name="warrior"/> as its player's campaign has it, for a co-op deploy message.
    /// </summary>
    MCDeployPilot DeployPilotOf(const MCLogWarrior& warrior)
    {
        return {.Skills = warrior.Skills,
                .OriginalSkills = warrior.OriginalSkills,
                .StartingSkills = warrior.StartingSkills,
                .SkillPoints = warrior.SkillPoints,
                .Wounds = static_cast<uint8_t>(static_cast<int32_t>(warrior.Wounds))};
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): another player's MechWarrior
    /// <paramref name="warrior"/>, made from its profile, takes its campaign's state from their deploy message.
    /// </summary>
    void TakeDeployPilot(MCLogWarrior& warrior, const MCDeployPilot& pilot)
    {
        warrior.Skills = pilot.Skills;
        warrior.OriginalSkills = pilot.OriginalSkills;
        warrior.StartingSkills = pilot.StartingSkills;
        warrior.SkillPoints = pilot.SkillPoints;
        warrior.SetWounds(static_cast<char>(pilot.Wounds));
        warrior.CalcRank();
    }

    /// <summary>Sends a message's bytes to every player.</summary>
    void SendToAll(std::vector<uint8_t>& bytes)
    {
        MultiPlayer()->SessionManager->SendMessageToGroup(0, bytes);
    }

    /// <summary>
    /// The text an old-iostream <c>ofstream</c> would have written: strings as they are, integers in decimal,
    /// doubles as <c>%.6g</c> (the default precision), and every line end as CR LF (text mode). The original wrote
    /// the multiplayer start file and nomechlist.log this way; the port collects the text and writes it through
    /// <see cref="MCFile"/>.
    /// </summary>
    class MCTextStream
    {
    public:
        MCTextStream& operator<<(std::string_view text)
        {
            _Text += text;
            return *this;
        }

        MCTextStream& operator<<(char character)
        {
            _Text += character;
            return *this;
        }

        MCTextStream& operator<<(int value)
        {
            _Text += std::to_string(value);
            return *this;
        }

        MCTextStream& operator<<(uint32_t value)
        {
            _Text += std::to_string(value);
            return *this;
        }

        MCTextStream& operator<<(double value)
        {
            _Text += std::format("{:.6g}", value);
            return *this;
        }

        /// <summary>
        /// Writes the text to <paramref name="fileName"/>, doing nothing when it can't be created (the original's start
        /// file: silently).
        /// </summary>
        /// <returns>Whether it was written.</returns>
        bool WriteFile(std::string_view fileName) const
        {
            const std::string text = Text();
            MCFile file;

            if (file.Create(fileName) != 0)
            {
                return false;
            }

            const int32_t written = file.Write(std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
            file.Close();
            return std::cmp_equal(written, text.size());
        }

        /// <summary>The text as written, every line end CR LF.</summary>
        std::string Text() const
        {
            std::string text;
            text.reserve(_Text.size() + _Text.size() / 16);

            for (const char character : _Text)
            {
                if (character == '\n')
                {
                    text += '\r';
                }

                text += character;
            }

            return text;
        }

    private:
        std::string _Text;
    };

    /// <summary>The start file a mission's load writes and reads (MCMission::LoadScenario's), in the save folder.</summary>
    constexpr std::string_view CoopStartFile = "bridge";

    /// <summary>A match's players' units' ControlType in its start file: the server's game runs them, the others follow.</summary>
    constexpr int32_t ServerControlType = 2;
    constexpr int32_t GuestControlType = 3;

    /// <summary>The ControlType this game's start file gives a match's players' units.</summary>
    int32_t PlayersControlType()
    {
        return MultiPlayer()->IsServer != 0 ? ServerControlType : GuestControlType;
    }

    /// <summary>What a match's start file says of a drop slot's unit beside the unit itself (WriteDropPart).</summary>
    struct MCDropPartFacts
    {
        int32_t PartNumber = 0;
        /// <summary>The server's 2, the other games' 3.</summary>
        int32_t ControlType = 0;
        int32_t TeamId = 0;
        /// <summary>Its commander (its player's number), and whether it's marked the player's (PlayerPart).</summary>
        int32_t Commander = 0;
        bool PlayerPart = false;
        /// <summary>Its paint: the slot's player's place among the players (MultiPlayerColors).</summary>
        size_t Colour = 0;
        /// <summary>Its drop zone and its place there.</summary>
        MCLogistics::DropZonePosition Zone;
        MCLogistics::DeploySlotInfo Place;
        /// <summary>The match's banned weapons, taken off it (MCWeaponBans.h).</summary>
        uint32_t WeaponBans = 0;
        /// <summary>A mech's pilot's warrior number.</summary>
        int32_t MechPilot = 0;
    };

    /// <summary>
    /// The profile of its own a match's start file gives a drop slot's unit <paramref name="part"/>, named
    /// <paramref name="profileName"/> ("part&lt;n&gt;"): every banned weapon of <paramref name="weaponBans"/> off first.
    /// Whether it was written.
    /// </summary>
    bool WriteUnitProfile(MCLogPart& part, std::string_view profileName, uint32_t weaponBans)
    {
        // Port: every machine takes the match's banned weapons off every unit, its own and the others', as the
        // mission is written, so none fights with one whatever its player's game let it carry (MCWeaponBans.h).
        if (part.PartType == 1)
        {
            auto& mech = static_cast<MCLogMech&>(part);
            MCRemoveBannedWeapons(mech, weaponBans);
            return MCMissionLogisticsBridge::LogisticsMechProfileWriter(profileName, mech, false) == 0;
        }

        auto& vehicle = static_cast<MCLogVehicle&>(part);
        MCRemoveBannedWeapons(vehicle, weaponBans);
        return MCMissionLogisticsBridge::LogisticsVehicleProfileWriter(profileName, vehicle, false) == 0;
    }

    /// <summary>
    /// Writes the block a match's start file gives a drop slot's unit <paramref name="part"/>: its profile
    /// <paramref name="profileName"/>, its place and side as <paramref name="facts"/> say, and its pilot, warrior
    /// <paramref name="pilot"/>.
    /// </summary>
    void WritePartBlock(MCTextStream& out, const MCLogPart& part, const MCDropPartFacts& facts,
                        std::string_view profileName, int32_t pilot)
    {
        const int32_t partNumber = facts.PartNumber;
        out << "[Part" << partNumber << "]" << '\n';
        out << "ul ObjectNumber         = " << static_cast<uint32_t>(part.Chassis) << '\n';
        out << "ul ControlType          = " << facts.ControlType << '\n';
        out << "b PlayerPart            = " << (facts.PlayerPart ? "True" : "False") << '\n';
        out << "ul ControlDataType      = " << part.PartType << '\n';
        out << "c MyIcon                = 0" << '\n';
        out << "c TeamId\t\t\t\t= " << facts.TeamId << '\n';
        out << "l CommanderId\t\t    = " << facts.Commander << '\n';
        out << "st ObjectProfile        = \"" << profileName << "\"" << '\n';
        out << "ul Gesture              = 2" << '\n';
        out << "l PaintScheme           = " << MultiPlayerColors[facts.Colour] << '\n';
        out << "f Velocity              = 0.0" << '\n';
        out << "l Active                = 1" << '\n';
        out << "l Exists                = 1" << '\n';
        // The sums were made on the x87 and printed as doubles.
        out << "f PositionX             = "
            << static_cast<double>(facts.Place.OffsetX) + static_cast<double>(facts.Zone.X) << '\n';
        out << "f PositionY             = "
            << static_cast<double>(facts.Zone.Y) + static_cast<double>(facts.Place.OffsetY) << '\n';
        out << "f PositionZ             = -1.0" << '\n';
        out << "f Rotation              = " << static_cast<double>(facts.Place.Rotation) << '\n';
        out << "ul Pilot                = " << pilot << '\n' << '\n';
    }

    /// <summary>
    /// Writes <paramref name="part"/>, a drop slot's unit, as a match's start file has it: its profile of its own
    /// (<see cref="WriteUnitProfile"/>) and its block. A vehicle's crew is a warrior of its own, after the
    /// <paramref name="numWarriors"/> before it (counted on).
    /// </summary>
    void WriteDropPart(MCTextStream& out, MCLogPart& part, const MCDropPartFacts& facts, int32_t& numWarriors)
    {
        const std::string profileName = std::format("part{}", facts.PartNumber);
        WriteUnitProfile(part, profileName, facts.WeaponBans);

        if (part.PartType == 1)
        {
            WritePartBlock(out, part, facts, profileName, facts.MechPilot);
            return;
        }

        // A vehicle gets a crew of its own.
        numWarriors++;
        WritePartBlock(out, part, facts, profileName, numWarriors);
        out << "[Warrior" << numWarriors << "]" << '\n';
        out << "st Profile=\"PCREWB\"" << '\n';
        out << "st Brain=\"pbrain\"" << '\n' << '\n';
    }

    /// <summary>
    /// The number among a match's players' pilots (<see cref="WritePlayersWarriors"/>, from 1) of mech
    /// <paramref name="part"/>'s: the local player's by its pilot index, another player's after the local player's
    /// <paramref name="numAssigned"/>, in <paramref name="others"/>; 0 for a vehicle (its crew is its own).
    /// </summary>
    int32_t PlayersPilot(const MCLogPart& part, const MCLogWarriorList& others, int32_t numAssigned)
    {
        if (part.PartType != 1)
        {
            return 0;
        }

        const auto& mech = static_cast<const MCLogMech&>(part);
        return mech.LocalPart ? mech.PilotIndex + 1
                              : others.GetWarriorIndex(mech.NetworkPilot.lock()) + numAssigned + 1;
    }

    /// <summary>
    /// The profile a match's start file names for <paramref name="warrior"/>: the file it was read from. Port-only (Redux
    /// HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op seat's pilot read from its save's packet has
    /// none, and is named by the campaign's profile of the same MechWarrior (the shop's, by name index), as a match names
    /// a pilot: its base profile.
    /// </summary>
    std::string MatchProfileOf(const MCLogWarrior& warrior)
    {
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();

        if (!warrior.FileName.empty() || logistics == nullptr || logistics->PurPilotList == nullptr)
        {
            return warrior.FileName;
        }

        const std::vector<std::shared_ptr<MCPurPilotData>>& pilots = logistics->PurPilotList->Pilots;
        const auto same = std::ranges::find(pilots, warrior.NameIndex, &MCPurPilotData::NameIndex);

        if (same == pilots.end())
        {
            SDL_Log("MCLogistics: MechWarrior %s has no profile of its own nor the campaign's",
                    warrior.Callsign.c_str());
            return warrior.FileName;
        }

        return (*same)->FileName;
    }

    /// <summary>The brain a match's start file gives its players' pilots.</summary>
    constexpr std::string_view PlayersBrain = "pbrain";

    /// <summary>Writes warrior <paramref name="number"/>'s block: its profile <paramref name="profile"/> and brain <paramref name="brain"/>.</summary>
    void WriteWarriorBlock(MCTextStream& out, int32_t number, std::string_view profile, std::string_view brain)
    {
        out << "[Warrior" << number << "]" << '\n';
        out << "st Profile = \"" << profile << "\"" << '\n';
        out << "st Brain = \"" << brain << "\"\n\n";
    }

    /// <summary>
    /// The warrior blocks of a match's players' pilots, from <paramref name="first"/>: this game's player's
    /// (<paramref name="assigned"/>), then the other players' (<paramref name="others"/>); the number after the last.
    /// </summary>
    int32_t WritePlayersWarriors(MCTextStream& out, const MCLogWarriorList& assigned, const MCLogWarriorList& others,
                                 int32_t first)
    {
        int32_t warriorNumber = first;

        for (const MCLogWarriorList* list : {&assigned, &others})
        {
            for (const std::shared_ptr<MCLogWarrior>& warrior : list->Warriors)
            {
                WriteWarriorBlock(out, warriorNumber, MatchProfileOf(*warrior), PlayersBrain);
                warriorNumber++;
            }
        }

        return warriorNumber;
    }

    /// <summary>The lance two co-op players share (MCLogistics::ShareCoopThirdLance).</summary>
    constexpr size_t CoopThirdLance = 2;

    /// <summary>
    /// A co-op start file's groups: per commander, per lance it has units in, their part numbers at their places. A
    /// commander's lances are its groups in turn, as single player's are (MCLogistics::WriteStartFile).
    /// </summary>
    using MCCoopGroups = std::map<int32_t, std::map<size_t, std::array<int32_t, MCMoverGroup::MaxMovers>>>;

    /// <summary>
    /// Puts part <paramref name="partNumber"/> at place <paramref name="place"/> of <paramref name="commander"/>'s lance
    /// <paramref name="lance"/>, the lances taken in order; the number of its group.
    /// </summary>
    int32_t GroupCoopPart(MCCoopGroups& groups, int32_t commander, size_t lance, size_t place, int32_t partNumber)
    {
        auto& lances = groups[commander];
        lances[lance][place] = partNumber;
        return static_cast<int32_t>(lances.size()) - 1;
    }

    /// <summary>How many groups the host's units take in <paramref name="groups"/>, at least the one its lance is.</summary>
    int32_t HostGroupsOf(const MCCoopGroups& groups)
    {
        const auto host = groups.find(MCCoopIds::HostCommander());
        return host != groups.end() ? static_cast<int32_t>(host->second.size()) : 1;
    }

    /// <summary>Writes <paramref name="groups"/>, a group a commander's lance, as a co-op start file has them.</summary>
    void WriteCoopGroups(MCTextStream& out, const MCCoopGroups& groups)
    {
        for (const auto& [commander, lances] : groups)
        {
            int32_t group = 0;

            for (const auto& [lance, mates] : lances)
            {
                out << "[Commander" << commander << "Group:" << group++ << "]" << '\n';
                out << "l[12] Mates             = ";

                for (size_t mate = 0; mate < mates.size(); mate++)
                {
                    out << mates[mate] << (mate + 1 < mates.size() ? ", " : "\n");
                }

                out << '\n';
            }
        }
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): writes co-op player's MechWarrior
    /// <paramref name="pilot"/>'s own profile for the start file's part <paramref name="partNumber"/>, as single
    /// player's start writes its pilots' (MCLogistics::PrepareScenario's "warr" profiles: its skills, wounds and
    /// experience as its player's campaign has them), the pilot's own file name left as it was; the profile's name, none
    /// when it wasn't written (logged).
    /// </summary>
    std::optional<std::string> WriteCoopPilotProfile(MCLogWarrior& pilot, int32_t partNumber)
    {
        std::string name = std::format("warr{:04}", partNumber);
        const std::string fileName = pilot.FileName;
        const int32_t result = MCMissionLogisticsBridge::LogisticsWarriorProfileWriter(name, pilot);
        pilot.FileName = fileName;

        if (result != 0)
        {
            SDL_Log("MCLogistics: co-op MechWarrior %s's profile %s for part %d wasn't written (%d)",
                    pilot.Callsign.c_str(), name.c_str(), partNumber, result);
            return std::nullopt;
        }

        return name;
    }

    /// <summary>
    /// The brain a co-op seat's vehicle's crew <paramref name="vehicle"/> has: its crew profile's, as single player's
    /// start file gives it; the players' brain when the profile doesn't say (logged).
    /// </summary>
    std::string CrewBrain(const MCLogVehicle& vehicle)
    {
        MCFitIniFile crew;

        if (crew.Open(GamePath(WarriorPath, vehicle.Crew, ".fit")) == 0 && crew.SeekBlock("General") == 0)
        {
            if (MCFitResult<std::string> brain = crew.Read<std::string>("Brain"); brain.has_value())
            {
                return std::move(*brain);
            }
        }

        SDL_Log("MCLogistics: vehicle %s's crew profile %s names no brain: its crew plays the players' %.*s",
                vehicle.FileName.c_str(), vehicle.Crew.c_str(), static_cast<int>(PlayersBrain.size()),
                PlayersBrain.data());
        return std::string(PlayersBrain);
    }

    /// <summary>
    /// Port-only (Redux HD): the commander co-op seat <paramref name="seat"/>'s units are under: its player's number in
    /// the session (this game's own check-in id); none when its player isn't there.
    /// </summary>
    std::optional<int32_t> CoopCommanderOf(const MCCoopSession& session, size_t seat)
    {
        // Port fix (Redux HD): as the host's word to load had them, whoever has left since: another game may not have
        // heard of it yet, and has their units.
        if (const std::optional<MCCoopRoster>& roster = MultiPlayer()->CoopRoster; roster.has_value())
        {
            const auto commander = std::ranges::find(roster->Seats, static_cast<int8_t>(seat));
            return commander != roster->Seats.end()
                       ? std::optional(static_cast<int32_t>(commander - roster->Seats.begin()))
                       : std::nullopt;
        }

        return session.CommanderNow(seat);
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md): the pilot of a player's 'Mech <paramref name="mech"/>: the
    /// local player's in <paramref name="assigned"/> by its pilot index, another player's its network pilot.
    /// </summary>
    std::shared_ptr<MCLogWarrior> PlayersPilotOf(const MCLogMech& mech, const MCLogWarriorList& assigned)
    {
        if (!mech.LocalPart)
        {
            return mech.NetworkPilot.lock();
        }

        std::shared_ptr<MCLogWarrior> warrior;

        if (mech.PilotIndex >= 0)
        {
            assigned.GetWarriorInfo(mech.PilotIndex, warrior);
        }

        return warrior;
    }

    /// <summary>
    /// Port-only (Redux HD): writes <paramref name="orders"/> (MCComputerUnitsText::Orders) as start file
    /// <paramref name="startFile"/>'s own brain parameter file beside it in the temporary save folder, where the
    /// scenario's load finds it (MCScenario::LoadWarriors); its name for the start file's [Warriors] block, none when
    /// there are no orders or it can't be written (logged: the units play without their orders).
    /// </summary>
    std::optional<std::string> WriteStartOrders(std::string_view startFile, std::string_view orders)
    {
        if (orders.empty())
        {
            return std::nullopt;
        }

        std::string name = std::format("{}{}", startFile, StartOrdersSuffix);
        const std::string path = GamePath(SaveTempPath, name, ".fit");
        MCTextStream file;
        file << "FITini\n" << orders << "FITend\n";

        if (!file.WriteFile(path))
        {
            SDL_Log("MCLogistics: could not write %s, the match's computer units' orders: they play without them",
                    path.c_str());
            return std::nullopt;
        }

        return name;
    }
}

auto MCLogistics::InitializeMultiplayer() -> void
{
    Assert(MultiPlayer() != nullptr, 0, "initializeMultiplayer failed: no MultiPlayer() object.");

    if (MultiplayerInitialized)
    {
        return;
    }

    std::ranges::fill(MultiPlayer()->PlayerSessionCheckIn, 0);
    MultiPlayer()->InLogistics = true;
    MultiPlayer()->Chat.StartMatch();
    const uint32_t localId = MultiPlayer()->SessionManager->MyPlayer()->Id;
    const std::vector<uint32_t> teammates = MultiPlayer()->Match.TeamPlayerIds(true, localId);
    const auto numTeammates = static_cast<int32_t>(teammates.size());
    const std::vector<uint32_t> opponents = MultiPlayer()->Match.TeamPlayerIds(false, localId);
    const auto numOpponents = static_cast<int32_t>(opponents.size());

    // Port fix: a side of more than three players ran past the side's lists; the extra players get none.
    for (size_t side = 0; side < 2; ++side)
    {
        const std::vector<uint32_t>& ids = side == 0 ? teammates : opponents;
        const auto count = static_cast<size_t>(std::max(side == 0 ? numTeammates : numOpponents, 0));

        for (size_t player = 0; player < std::min(count, SidePlayers); ++player)
        {
            MpMechLists[side][player] = std::make_unique<MCLogMechList>();
            MpMechLists[side][player]->PlayerID = ids[player];
            MpVehicleLists[side][player] = std::make_unique<MCLogVehicleList>();
            MpVehicleLists[side][player]->PlayerID = ids[player];
        }
    }

    NetMechNames = ReadNameList("netmechs", "File <netmechs.rsp> not found");
    NetWarriorNames = ReadNameList("netwars", "File <netwars.rsp> not found");
    NetVehicleNames = ReadNameList("netvhcls", "File <netvehicles.rsp> not found");
    int32_t localIndex = -1;

    for (int32_t i = 0; i < numTeammates; ++i)
    {
        if (teammates[static_cast<size_t>(i)] == MultiPlayer()->SessionManager->MyPlayer()->Id)
        {
            localIndex = i;
            break;
        }
    }

    Assert(localIndex != -1, 0, "Local player not in teammate list.");

    // Port fix: a player its host started on no team (an older build's room, which miscounted the players on no team
    // after one left) gets no drop slots; the original divided by its empty team or wrote before the slots.
    if (localIndex < 0)
    {
        SDL_Log("Logistics: the match started with this player on no team: it gets no drop slots");
        LocalDropSlot.fill(false);
    }
    else
    {
        SetupSlotsForMultiplayer(localIndex, numTeammates);
    }

    MpMissionName.clear();
    MpWarriorList = std::make_unique<MCLogWarriorList>();

    for (size_t lance = 0; lance < NumLances; ++lance)
    {
        for (size_t slot = 0; slot < LanceSlots; ++slot)
        {
            DropSlots[lance][slot] = {static_cast<int32_t>(lance), static_cast<int32_t>(slot), {}};
            OpponentDropSlots[lance][slot] = {static_cast<int32_t>(lance), static_cast<int32_t>(slot), {}};
        }
    }

    const MPMatchState& match = MultiPlayer()->Match;
    const int8_t techBase = MultiPlayer()->HomeTeam == 0 ? match.Team1TechBase : match.Team2TechBase;
    // Port-only (Redux HD): All's shop is the Clans' with the Inner Sphere's, whose 'Mechs are listed first: each list
    // read goes before those read already (SetUpMPPurchasing).
    PurchaseFile = techBase == MCTechBase::InnerSphere ? "ispur" : "clanpur";
    PurchaseFileToo = techBase == MCTechBase::All ? "ispur" : "";
    MultiplayerInitialized = true;
}

auto MCLogistics::SetUpPlayerLights(std::span<const uint32_t> sortedIds) -> void
{
    if (PlayerLights == nullptr)
    {
        MakePlayerLights();
    }

    PlayerLights->SetNumPlayers(static_cast<int32_t>(sortedIds.size()));

    for (size_t index = 0; index < sortedIds.size(); ++index)
    {
        PlayerLights->SetPlayerID(static_cast<int32_t>(index), sortedIds[index]);
        // On a team (the session screen's lights read 1 once a name is dropped on one).
        PlayerLights->SetPlayerStatus(sortedIds[index], 1);
    }
}

namespace
{
    /// <summary>
    /// How far across from <paramref name="places"/>, in the drop zone at <paramref name="zone"/>, as many again stand
    /// beside them: their width and a place's spacing, toward the map's middle.
    /// </summary>
    float CoopAcross(const MCLogistics::DropZonePosition& zone, std::span<const MCLogistics::DeploySlotInfo> places)
    {
        // The spacing of 1998's drop places (mission 1-1's: 71 world units between neighbours).
        constexpr float PlaceSpacing = 71.0f;
        const auto [least, most] =
            std::ranges::minmax(places | std::views::transform(&MCLogistics::DeploySlotInfo::OffsetX));
        return (most - least + PlaceSpacing) * (zone.X <= 0.0f ? 1.0f : -1.0f);
    }
}

void MCCoopFillPlaces(const MCLogistics::DropZonePosition& zone,
                      std::array<MCLogistics::DeploySlotInfo, MCLogistics::LanceSlots>& places, size_t given)
{
    if (given == 0 || given >= places.size())
    {
        return;
    }

    const float across = CoopAcross(zone, std::span(places).first(given));

    for (size_t place = given; place < places.size(); place++)
    {
        places[place] = places[place - given];
        places[place].OffsetX += across;
    }
}

MCCoopLance MCCoopBesideZone(const MCLogistics::DropZonePosition& zone,
                             const std::array<MCLogistics::DeploySlotInfo, MCLogistics::LanceSlots>& places,
                             size_t step)
{
    const float across = CoopAcross(zone, places) * static_cast<float>(step);
    return {.Zone = {.X = zone.X + across, .Y = zone.Y}, .Places = places};
}

void MCCoopLancesBeside(std::span<MCLogistics::DropZonePosition> positions,
                        std::span<std::array<MCLogistics::DeploySlotInfo, MCLogistics::LanceSlots>> placements,
                        size_t zones)
{
    const size_t lances = std::min({MCLogistics::NumLances, positions.size(), placements.size()});

    for (size_t lance = zones; zones > 0 && lance < lances; lance++)
    {
        const size_t zone = lance % zones;
        const MCCoopLance beside = MCCoopBesideZone(positions[zone], placements[zone], lance / zones);
        positions[lance] = beside.Zone;
        placements[lance] = beside.Places;
    }
}

auto MCLogistics::SetupSlotsForMultiplayer(int32_t playerIndex, int32_t numPlayers) -> void
{
    // Port-only (Redux HD; the workspace's SPEC-coop.md): a co-op player's a lance of places, the host's the first.
    const int32_t slotsEach =
        MCCoopIds::Played() ? static_cast<int32_t>(LanceSlots) : static_cast<int32_t>(NumDropSlots) / numPlayers;
    const int32_t first = slotsEach * playerIndex;
    LocalDropSlot.fill(false);

    for (int32_t slot = first; slot < first + slotsEach; ++slot)
    {
        LocalDropSlot[static_cast<size_t>(slot)] = true;
    }
}

auto MCLogistics::ShareCoopThirdLance(size_t zones) -> void
{
    const uint32_t localId = MultiPlayer()->SessionManager->MyPlayerID;
    const std::vector<uint32_t> players = MultiPlayer()->Match.TeamPlayerIds(true, localId);
    CoopThirdLanceShared = zones > CoopThirdLance && (MultiPlayer()->Played.Features & MCMatchFeature::CoopLances) != 0;

    if (players.size() != CoopSharers)
    {
        return;
    }

    for (size_t place = 0; place < LanceSlots; place++)
    {
        LocalDropSlot[CoopThirdLance * LanceSlots + place] =
            CoopThirdLanceShared && players[CoopPlayerAt(CoopThirdLance, place)] == localId;
    }
}

auto MCLogistics::CoopPlayerAt(size_t lance, size_t place) const -> size_t
{
    return CoopThirdLanceShared && lance == CoopThirdLance ? place / (LanceSlots / CoopSharers) : lance;
}

auto MCLogistics::DestroyMultiplayer() -> void
{
    if (!MultiplayerInitialized)
    {
        return;
    }

    MpMissionName.clear();
    CoopDeploys.clear();

    NetMechNames.clear();
    NetWarriorNames.clear();
    NetVehicleNames.clear();

    // OB-095 (fixed): the original freed the third teammate's lists only when the next session's overwrote them.
    for (size_t player = 0; player < SidePlayers; ++player)
    {
        MpMechLists[0][player].reset();
        MpVehicleLists[0][player].reset();
        MpMechLists[1][player].reset();
        MpVehicleLists[1][player].reset();
    }

    MpWarriorList.reset();
    MultiplayerInitialized = false;
}

auto MCLogistics::HandleDeployForceMessage(uint32_t playerID, std::span<const uint8_t> message) -> void
{
    const std::optional<MCDeployForce> unpacked = UnpackDeployForce(message);
    const std::shared_ptr<MCFidpPlayer> sender = MultiPlayer()->SessionManager->GetPlayer(playerID);

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): in a co-op campaign the unit is
    // its sender's seat's own, which every game holds: that seat's drop takes it whatever the name lists hold (they
    // show it on DEPLOY as a match's).
    if (unpacked.has_value() && sender != nullptr && MCCoopSession::Playing())
    {
        if (unpacked->SeatUnit.has_value())
        {
            MCCoopSession::TakeDropPlaced(playerID, unpacked->Lance, unpacked->Slot, unpacked->IsMech,
                                          *unpacked->SeatUnit);
        }
        else
        {
            SDL_Log("MCLogistics: player %u's co-op deploy message (lance %u, place %u) names no unit of its seat",
                    playerID, unpacked->Lance, unpacked->Slot);
        }
    }

    ShowDeployed(playerID, message);
}

auto MCLogistics::FollowCoopDeploys() -> void
{
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();

    if (CoopDeploys.empty() || !session.has_value() || !MCCoopSession::Playing() || MultiPlayer() == nullptr ||
        MultiPlayer()->SessionManager == nullptr || !MCCoopSession::SeatsReadable())
    {
        return;
    }

    const uint32_t revision = session->get().Revision;
    // (A seat is read when something shows it: MCCoopSession::TakeStateUnread.)
    const MCOptionalRef<MCCampaignScreen> screen = MCCampaignMenu::Screen();
    const bool follows =
        MCCampaignMenu::Shown() && screen.has_value() && screen->get().Tab() == MCCampaignScreen::MCTab::Briefing;

    for (auto& [from, deploy] : CoopDeploys)
    {
        if (deploy.ShownAt.has_value() && (!follows || deploy.ShownAt == revision))
        {
            continue;
        }

        const auto& [playerID, place] = from;
        const std::optional<MCDeployForce> force = UnpackDeployForce(deploy.Message);

        if (!force.has_value() || !force->SeatUnit.has_value() ||
            MultiPlayer()->SessionManager->GetPlayer(playerID) == nullptr || !SeatHolds(playerID, *force))
        {
            // Not there yet: its seat's state is still on its way. Or no more (sold, its MechWarrior another's): its
            // player's next message says what is.
            if (deploy.ShownAt.has_value())
            {
                deploy.ShownAt = revision;
            }

            continue;
        }

        // (A copy: showing it writes this entry.)
        const std::vector<uint8_t> message = deploy.Message;
        ShowDeployed(playerID, message);
    }
}

auto MCLogistics::ShowDeployed(uint32_t playerID, std::span<const uint8_t> message) -> void
{
    const std::optional<MCDeployForce> unpacked = UnpackDeployForce(message);
    const std::shared_ptr<MCFidpPlayer> sender = MultiPlayer()->SessionManager->GetPlayer(playerID);

    // Port fix (Redux HD): a co-op player's vehicle is the one every game holds in its seat, its name listed or not.
    const std::shared_ptr<const MCLogVehicle> coopVehicle =
        unpacked.has_value() && !unpacked->IsMech && unpacked->SeatUnit.has_value()
            ? MCCoopSession::SeatVehicle(playerID, *unpacked->SeatUnit)
            : nullptr;

    // Port fix (Redux HD): so are a co-op player's 'Mech and its MechWarrior. One the lists have none for was left off
    // DEPLOY, and a 'Mech they have another for (a campaign's own, numbered as one of 1998's) showed as that one.
    const MCCoopSession::MCSeatMech coopMech =
        unpacked.has_value() && unpacked->IsMech && unpacked->SeatUnit.has_value()
            ? MCCoopSession::SeatMech(playerID, *unpacked->SeatUnit, unpacked->PilotNameIndex)
            : MCCoopSession::MCSeatMech{};

    // Issue #25: the message comes from another machine, so everything it indexes is checked first (a lance past the
    // drop slots, a unit or pilot no list names, a sender already gone, or a list for it not made yet).
    const auto valid = [&]
    {
        if (!unpacked.has_value() || sender == nullptr || unpacked->Lance >= NumLances || unpacked->Slot >= LanceSlots)
        {
            return false;
        }

        const MCDeployForce& force = *unpacked;

        if (force.IsMech)
        {
            return (coopMech.Mech != nullptr ||
                    static_cast<size_t>(force.NameIndex) * 3 + force.NameVariant < NetMechNames.size()) &&
                   (coopMech.Pilot != nullptr || force.PilotNameIndex < NetWarriorNames.size());
        }

        // A co-op one is its seat's or none yet (FollowCoopDeploys). A match's always comes, as another if need be
        // (VehicleProfileOf): every game numbers the units by the slots filled, so one left out here would put this
        // game's out of step with the others'.
        return coopVehicle != nullptr ||
               (!(force.SeatUnit.has_value() && MCCoopSession::Playing()) && !VehicleProfileOf(force).empty());
    };

    // Port fix (Redux HD): one the seat hasn't got as this game holds it, or that came with the player's hand on something
    // (the seat isn't read then: MCCoopSession::SeatToShow), is shown again once it can be (FollowCoopDeploys); it stayed
    // off DEPLOY.
    if (unpacked.has_value() && unpacked->SeatUnit.has_value() && MCCoopSession::Playing() &&
        unpacked->Lance < NumLances && unpacked->Slot < LanceSlots)
    {
        const bool found =
            unpacked->IsMech ? coopMech.Mech != nullptr && coopMech.Pilot != nullptr : coopVehicle != nullptr;
        CoopDeploys.insert_or_assign(
            {playerID, unpacked->Lance * LanceSlots + unpacked->Slot},
            MCCoopDeploy{.Message = std::vector(message.begin(), message.end()),
                         .ShownAt = found && MCCoopSession::SeatsReadable()
                                        ? std::optional(MCCoopSession::Current()->get().Revision)
                                        : std::nullopt});
    }

    if (!valid())
    {
        SDL_Log("MCLogistics: dropped a deploy message from player %u", playerID);
        return;
    }

    const MCDeployForce& force = *unpacked;

    if (!MultiplayerInitialized)
    {
        InitializeMultiplayer();
    }

    Assert(playerID != MultiPlayer()->SessionManager->MyPlayer()->Id, 0, "Got a deploy message from ourselves!");
    // The sender is a teammate when the message's side is ours.
    const uint32_t homeGroup = MultiPlayer()->HomeTeamGroupID;
    const bool teammate = homeGroup == SideGroupID(force);
    Assert(homeGroup == MultiPlayer()->InnerSphereGroupID || homeGroup == MultiPlayer()->ClanGroupID, 0,
           "Local player is not on a team!");
    std::shared_ptr<MCLogPart> part;
    const int32_t commander = sender->PlayerNumber;
    const MCOptionalRef<MCLogMechList> mechList = FindMPMechList(playerID, teammate);
    const MCOptionalRef<MCLogVehicleList> vehicleList = FindMPVehicleList(playerID, teammate);
    MCDropSlot& dropSlot = teammate ? DropSlots[force.Lance][force.Slot] : OpponentDropSlots[force.Lance][force.Slot];

    // Issue #25: a slot holding another player's unit is not taken over, and a player without lists has nowhere to put
    // the unit.
    if (const std::shared_ptr<MCLogPart> held = dropSlot.Part.lock();
        (held != nullptr && held->CommanderID != commander) ||
        !(force.IsMech ? mechList.has_value() : vehicleList.has_value()))
    {
        SDL_Log("MCLogistics: dropped a deploy message from player %u", playerID);
        return;
    }

    // Port fix (Redux HD): the player's unit there before goes first, as a remove message takes it: one put over it left
    // it in the player's lists, its MechWarrior and its HD art with it.
    const std::shared_ptr<MCLogPart> before = dropSlot.Part.lock();
    RemoveForceAtDropSlot(static_cast<int32_t>(force.Lance * LanceSlots + force.Slot), playerID, teammate);

    if (!force.IsMech)
    {
        const std::shared_ptr<MCLogVehicle> vehicle =
            AddVehicleFromNetworkMessage(*vehicleList, force, MCOptionalOf(coopVehicle));
        vehicle->LocalPart = false;
        part = vehicle;
    }
    else
    {
        const std::shared_ptr<MCLogMech> mech =
            AddMechFromNetworkMessage(*mechList, force, MCOptionalOf(coopMech.Mech), MCOptionalOf(coopMech.Pilot));
        mech->LocalPart = false;
        part = mech;

        // Port-only (SPEC-memory.md's manifest: every player's mechs): the other player's mech's HD art held from now,
        // as this player's own are as they're placed.
        MCHdArt::HoldMechAhead(mech->HdFolders);
    }

    part->CommanderID = commander;
    Assert(commander != MultiPlayer()->CheckInId, 0, "Wrong commander!");
    part->DropLance = force.Lance;
    part->DropSlot = force.Slot;
    dropSlot.Part = part;

    // The same unit sent or shown again stays in BRIEFING's box.
    if (const MCOptionalRef<MCCampaignScreen> screen = MCCampaignMenu::Screen();
        screen.has_value() && before != nullptr && before->FileName == part->FileName &&
        screen->get().Open().Unit.Get() == before)
    {
        screen->get().Open().Unit = part;
    }

    if (teammate)
    {
        // A teammate's unit counts in its lance's tons (the original also made the unit's block in its slot; DEPLOY
        // shows the slots as they are).
        MCDeploy::CountTons();
    }
}

auto MCLogistics::HandleRemoveForceMessage(uint32_t playerID, std::span<const uint8_t> message) -> void
{
    const bool teammate = MultiPlayer()->IsMyTeammate(playerID);
    const std::optional<int32_t> slotIndex = UnpackRemoveForce(message);
    const std::shared_ptr<MCFidpPlayer> sender = MultiPlayer()->SessionManager->GetPlayer(playerID);

    // Issue #25: only a drop slot that exists, and only the sender's own unit in it.
    if (!slotIndex.has_value() || *slotIndex < 0 || *slotIndex >= static_cast<int32_t>(NumLances * LanceSlots) ||
        sender == nullptr)
    {
        SDL_Log("MCLogistics: dropped a remove message from player %u", playerID);
        return;
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): its seat's drop place emptied.
    if (MCCoopSession::Playing())
    {
        MCCoopSession::TakeDropEmptied(playerID, *slotIndex);
        CoopDeploys.erase({playerID, static_cast<size_t>(*slotIndex)});
    }

    const MCDropSlot& dropSlot =
        (teammate ? DropSlots : OpponentDropSlots)[static_cast<size_t>(*slotIndex) / LanceSlots]
                                                  [static_cast<size_t>(*slotIndex) % LanceSlots];

    if (const std::shared_ptr<MCLogPart> held = dropSlot.Part.lock();
        held != nullptr && held->CommanderID != sender->PlayerNumber)
    {
        SDL_Log("MCLogistics: dropped a remove message from player %u", playerID);
        return;
    }

    RemoveForceAtDropSlot(*slotIndex, playerID, teammate);
}

auto MCLogistics::NoteChatLine() const -> void
{
    // The chat's unseen mark and its sound, unless a match's briefing shows its chat (1998's operation tab: the remade
    // briefing's chat always, CLASSIC's on that tab), which blinks the chat's tab or BRIEFING's button under CLASSIC.
    if (!MCCampaignMenu::ChatShows())
    {
        MCChatView::SetUnread(true);
        SoundSystem()->PlayInterfaceSample(0x14);
    }
}

auto MCLogistics::SendRemoveForceMessage(int lance, int slot) const -> void
{
    if (!MultiplayerInitialized || MultiPlayer() == nullptr)
    {
        return;
    }

    std::vector<uint8_t> message = PackRemoveForce(static_cast<uint8_t>(lance), static_cast<uint8_t>(slot));
    SendToAll(message);
}

namespace
{
    /// <summary>A drop slot's lance or slot as a deploy message holds it (two bits; the original left them 0 from 4 on).</summary>
    uint8_t SlotBits(int value)
    {
        return value < 4 ? static_cast<uint8_t>(value & 3) : 0;
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): what a deploy message says of this
    /// player's unit <paramref name="part"/> in a co-op campaign (MCDeployForce::SeatUnit): its number in their seat,
    /// which every game finds it there by; none in a match.
    /// </summary>
    std::optional<uint32_t> CoopSeatUnit(const MCLogPart& part)
    {
        if (!MCCoopSession::Playing())
        {
            return std::nullopt;
        }

        if (part.SeatNumber == 0)
        {
            SDL_Log("MCLogistics: a co-op drop's %s has no number in its seat", part.FileName.c_str());
            return std::nullopt;
        }

        return part.SeatNumber;
    }
}

auto MCLogistics::SendAddMechMessage(const MCLogMech& mech, int lance, int slot) const -> void
{
    if (!MultiplayerInitialized || MultiPlayer() == nullptr)
    {
        return;
    }

    const uint32_t homeGroup = MultiPlayer()->HomeTeamGroupID;
    Assert(homeGroup == MultiPlayer()->InnerSphereGroupID || homeGroup == MultiPlayer()->ClanGroupID, 0,
           "Local player is not on a team!");
    std::shared_ptr<MCLogWarrior> pilot;
    AssignedWarriorList->GetWarriorInfo(mech.PilotIndex, pilot);
    MCDeployForce force;
    force.IsMech = true;
    force.ClanSide = homeGroup != MultiPlayer()->InnerSphereGroupID;
    force.NameVariant = mech.NameVariant < 4 ? static_cast<uint8_t>(mech.NameVariant & 3) : 0;
    force.Lance = SlotBits(lance);
    force.Slot = SlotBits(slot);
    force.NameIndex = static_cast<uint8_t>(mech.NameIndex);
    force.PilotNameIndex = static_cast<uint8_t>(pilot->NameIndex);
    force.Items = DeployItems(*mech.Inventory);
    force.SeatUnit = CoopSeatUnit(mech);

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): in co-op, its MechWarrior as this
    // player's campaign has it, which every game's start file gives the pilot.
    if (MCCoopIds::Played())
    {
        force.Pilot = DeployPilotOf(*pilot);
    }

    std::vector<uint8_t> message = PackDeployForce(force);
    SendToAll(message);
}

auto MCLogistics::SendAddVehicleMessage(const MCLogVehicle& vehicle, int lance, int slot) const -> void
{
    if (!MultiplayerInitialized || MultiPlayer() == nullptr)
    {
        return;
    }

    MCDeployForce force;
    force.ClanSide = MultiPlayer()->HomeTeamGroupID != MultiPlayer()->InnerSphereGroupID;
    force.Lance = SlotBits(lance);
    force.Slot = SlotBits(slot);
    force.NameIndex = static_cast<uint8_t>(vehicle.NameIndex);
    force.Items = DeployItems(*vehicle.Inventory);
    force.SeatUnit = CoopSeatUnit(vehicle);

    // OB-331 (fixed): the original sent the name index alone, which the other games looked up in netvhcls.rsp: a Mobile
    // Artillery, a Fuel Truck or an Elemental Carrier ("NULL" there) ended their games, and one of the many vehicles of
    // index 0 came as an APC. The list stays as the game's and each mod's files have it: one it doesn't give goes by its
    // profile's name too. In co-op the seat's unit says it.
    if (!force.SeatUnit.has_value() &&
        MCPort::StrICmp(NetListItem(NetVehicleNames, force.NameIndex), vehicle.StockProfile) != 0)
    {
        force.VehicleProfile = vehicle.StockProfile;
    }

    // (An older game goes by the index alone, in co-op too, and "NULL" ended it: the list's first, as VehicleProfileOf's.)
    if (!HasVehicleProfile(NetListItem(NetVehicleNames, force.NameIndex)))
    {
        if (const auto standIn = std::ranges::find_if(NetVehicleNames, HasVehicleProfile);
            standIn != NetVehicleNames.end())
        {
            force.NameIndex = static_cast<uint8_t>(standIn - NetVehicleNames.begin());
        }
    }

    std::vector<uint8_t> message = PackDeployForce(force);
    SendToAll(message);
}

auto MCLogistics::TakeOutCoopPlayer(uint32_t playerID) -> void
{
    std::erase_if(CoopDeploys, [playerID](const auto& deploy) { return deploy.first.first == playerID; });
    const int32_t commander = MultiPlayer()->SessionManager->GetPlayer(playerID)->PlayerNumber;

    for (size_t place = 0; place < NumDropSlots; place++)
    {
        if (const std::shared_ptr<MCLogPart> part = DropSlots[place / LanceSlots][place % LanceSlots].Part.lock();
            part != nullptr && !part->LocalPart && part->CommanderID == commander)
        {
            RemoveForceAtDropSlot(static_cast<int32_t>(place), playerID, true);
        }
    }
}

auto MCLogistics::HandleLostPlayer(uint32_t playerID, int) -> void
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a co-op campaign's planning goes on without a guest
    // who left it, on either INTERFACE STYLE's screens and from a launcher too, their seat waiting in the save: the chat
    // says it (the host's line). Its host leaving ends it (MCMultiPlayer::PlayerLeftGame; a launcher's as a match's, here).
    const bool coopGoesOn = game != nullptr && (!game->HostLeft || LaunchedFromLobby == 0) && MCCoopSession::Playing();
    // A launcher's match ends as 1998's did once one of its teams is empty, with no player from the menus left in it
    // (MatchPlansOn); with both teams' it goes on, as the menus' do (1998 ended every launcher's game as anyone left).
    const bool endsGame = game != nullptr && !coopGoesOn && !game->MatchPlansOn(playerID);
    const std::string name = game->SessionManager->GetPlayer(playerID)->Name;

    // Port-only (SPEC-menus.md's stage 8): the chat says it, as in the room: the host's line to every game
    // (MCMultiPlayer::PlayerLeftGame). Port fix (Redux HD): on the way there from the room's START too, the briefing not
    // up yet: 1998's dialog ("Returning you to the Main Menu") took everyone left out of a match that goes on.
    if (!endsGame)
    {
        SDL_Log("MCLogistics: %s has left, and the %s goes on: the chat says so", name.c_str(),
                coopGoesOn ? "co-op campaign's planning" : "match");

        if (coopGoesOn)
        {
            TakeOutCoopPlayer(playerID);
        }

        return;
    }

    // A launcher's game ends as 1998's did: its dialog says the words that end it, "<player> has left the game" with the
    // game's end after it, and its answer or its five seconds end the game (LostPlayerHandler, CancelBool's KillTheGame).
    HoldString = std::format("{} {}", name, LoadGameString(0x365, 0xfe)).substr(0, 0xff);
    MCMenuDialog& dialog = *Message;

    // A dialog already up whose button exits keeps showing; the message follows once it is answered.
    if (dialog.IsShowing() != 0 && dialog.Ok.Runs(DoExit))
    {
        dialog.Callback = LostPlayerHandler;
        return;
    }

    LostPlayerHandler(0);
}

auto MCLogistics::LoadMatchMission(std::string_view mission) -> bool
{
    InitializeMultiplayer();

    if (LoadCampaign(mission, ".MPK", false, false) != 0)
    {
        // What a refused file named is no mission to start (HandlePrepareScenarioMessage).
        MpMissionName.clear();
        return false;
    }

    // Port-only (the r16 review): a co-op room's guest without the host's save of its campaign leaves rather than plan
    // and play with the match store's company.
    if (MCCoopSession::Unheld())
    {
        SDL_Log(
            "MCLogistics: co-op mission %.*s refused: this game doesn't hold the host's save of the room's campaign",
            static_cast<int>(mission.size()), mission.data());
        MpMissionName.clear();
        return false;
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op campaign's planning is this
    // game's seat's: its company, the campaign's shop and points, not the match store's.
    if (MCCoopSession::Playing() && !MCCoopSession::PutOwnSeatIn())
    {
        SDL_Log("MCLogistics: co-op mission %.*s refused: this game's seat wasn't put in for its planning",
                static_cast<int>(mission.size()), mission.data());
        MpMissionName.clear();
        return false;
    }

    // Port-only (SPEC-menus.md's stage 2): the briefing through the flow, with the one fade. The room it came from is
    // gone from the stack (the match started): the briefing's way back is the main menu's, or a launcher's end.
    MCScreenFlow::Land(LaunchedFromLobby ? std::vector<MCScreenFlow::MCScreenId>{MCMenuScreens::Campaign()}
                                         : std::vector{MCMenuScreens::Main(), MCMenuScreens::Campaign()});
    MCScreenFlow::Change("match briefing",
                         []
                         {
                             if (const std::shared_ptr<MCLogistics> logistics = GlobalLog(); logistics != nullptr)
                             {
                                 logistics->SetUpBriefingScreen();
                             }
                         });
    return true;
}

auto MCLogistics::HandlePrepareScenarioMessage() -> bool
{
    if (MpMissionName.empty())
    {
        SDL_Log("MCLogistics: a match's start with no mission loaded, refused");
        return false;
    }

    // Port fix (Redux HD): an earlier build's host starts a match with nobody left on a team (this one's goes back to the
    // room, MCMultiPlayer::PrepareOnceReady), whose start file shares the drop's slots out among no players.
    if (!MCCoopIds::Played() && !MultiPlayer()->BothTeamsHavePlayers())
    {
        SDL_Log("MCLogistics: a match's start with nobody on one of its teams: this game leaves it");
        LeaveUnloadedMatch(MCRoomEnd::NoOpponentsText);
        return false;
    }

    // Port-only (the r16 review): a co-op campaign's start file written here first, from the briefing, so a game whose
    // disk doesn't take it (its units' profiles) leaves the match, as one whose mission wouldn't load does, before it
    // would play a battle the other games don't. The load writes it again (MCMission::LoadScenario).
    if (MCCoopSession::Playing() && PrepareScenario(MpMissionName, CoopStartFile) != 0)
    {
        SDL_Log("MCLogistics: co-op mission %s's start file wasn't written: this game leaves the match",
                MpMissionName.c_str());
        LeaveUnloadedMatch();
        return false;
    }

    SoundSystem()->PlayInterfaceSample(MCMenuSounds::BeginSound);
    Mission()->RequestScenario(MpMissionName);
    return true;
}

auto MCLogistics::PrepareMultiplayerScenario(std::string_view scenarioName, std::string_view startFile) -> int32_t
{
    // Port-only (Redux HD; the workspace's SPEC-coop.md): a co-op match's is single player's, with every player's drop.
    if (MCCoopIds::Played())
    {
        return WriteStartFile(scenarioName, startFile, true);
    }

    // The original wrote the start file through an ofstream; the port builds the same text (see MCTextStream).
    using DropSlotTable = std::array<std::array<MCDropSlot, LanceSlots>, NumLances>;
    MCTextStream out;
    const bool clanHome = MultiPlayer()->HomeTeamGroupID == MultiPlayer()->ClanGroupID;
    // The Inner Sphere side's drop slots come first; team 0 is the Inner Sphere, 1 the Clans.
    DropSlotTable& isSlots = clanHome ? OpponentDropSlots : DropSlots;
    DropSlotTable& clanSlots = clanHome ? DropSlots : OpponentDropSlots;
    const int32_t ownTeam = clanHome ? 1 : 0;
    const int32_t otherTeam = clanHome ? 0 : 1;
    const std::string_view side = clanHome ? "Clan" : "IS";
    // Port fix (Redux HD): each side's players as the points and the drop's weight are shared among them, one at least.
    const int32_t isPlayers = MultiPlayer()->TeamShares(MCRoomModel::Team1);
    const int32_t clanPlayers = MultiPlayer()->TeamShares(MCRoomModel::Team2);
    const int32_t homePlayers = clanHome ? clanPlayers : isPlayers;
    const std::string outName = GamePath(SaveTempPath, startFile, ".fit");
    const std::string inName = GamePath(MissionPath, scenarioName, ".fit");

    // The mission file up to its [Campaign] block goes over as it is.
    std::array<char, 0x200> line{};
    {
        MCFile missionFile;
        const int32_t result = missionFile.Open(inName);
        Assert(result == 0, static_cast<uint32_t>(result), "Could not open input mission file");

        while (missionFile.Eof() == 0)
        {
            missionFile.ReadLine(line, 0x1ff);
            const std::string_view text(line.data());

            if (text.contains("[Campaign]") || text.contains("FITend"))
            {
                break;
            }

            out << text << '\n';
        }
    }

    // Port: the original allocated the FitIniFile.
    MCFitIniFile file;
    int32_t result = file.Open(inName);
    Assert(result == 0, static_cast<uint32_t>(result), "Could not open input mission file");
    result = file.SeekBlock("Campaign");
    Assert(result == 0, static_cast<uint32_t>(result), "Could not find campaign block");
    out << "[Campaign]" << '\n';
    // A text the file lacks leaves the one read before it (the last line copied), as the original's buffer did.
    std::string text(line.data());
    Assert(ReadText(file, "MapFile", 0x1ff, text), 0, "Could not find map file");
    out << "st MapFile = \"" << text << "\"" << '\n';
    int32_t value = 0;
    Assert(ReadEntry(file, "MaxTonnage", value), 0, "Could not find max tonnage");
    // Each player on the local team gets an equal share.
    value /= homePlayers;
    out << "l MaxTonnage = " << value << '\n';
    Assert(ReadEntry(file, "NumDropZones", value), 0, "Could not find numdropzones");
    out << "l NumDropZones = " << value << '\n';
    Assert(ReadText(file, std::format("{}BriefingFile", side), 0x1ff, text), 0, "Could not find briefing file");
    out << "st BriefingFile = \"" << text << "\"" << '\n';

    // Port-only: the fan maps' table has its objectives' names by the Inner Sphere's (MCScenario::LoadObjectives).
    if (ReadText(file, "ISBriefingFile", 0x1ff, text))
    {
        out << "st ISBriefingFile = \"" << text << "\"" << '\n';
    }

    out << '\n';

    // Each side's artillery, shared out among its players ([0] Inner Sphere, [1] Clans).
    std::array<int32_t, 2> largeStrikes{};
    std::array<int32_t, 2> smallStrikes{};
    std::array<int32_t, 2> sensorStrikes{};
    std::array<int32_t, 2> cameraStrikes{};
    auto share = [](int32_t strikes, int32_t players) { return strikes / players; };
    result = file.SeekBlock("ISArtillery");
    Assert(result == 0, 0, "No [ISArtillery] section in mission file");
    ReadEntry(file, "NumLargeStrikes", value);
    largeStrikes[0] = share(value, isPlayers);
    ReadEntry(file, "NumSmallStrikes", value);
    smallStrikes[0] = share(value, isPlayers);
    ReadEntry(file, "NumSensorStrikes", value);
    sensorStrikes[0] = share(value, isPlayers);
    ReadEntry(file, "NumCameraStrikes", value);
    cameraStrikes[0] = share(value, isPlayers);
    result = file.SeekBlock("ClanArtillery");
    Assert(result == 0, 0, "No [Clan Artillery] section in mission file");
    Assert(ReadEntry(file, "NumLargeStrikes", value), 0, "No Clan NumLargeStrikes section in mission file");
    largeStrikes[1] = share(value, clanPlayers);
    Assert(ReadEntry(file, "NumSmallStrikes", value), 0, "No Clan NumSmallStrikes section in mission file");
    smallStrikes[1] = share(value, clanPlayers);
    Assert(ReadEntry(file, "NumSensorStrikes", value), 0, "No Clan NumSensorStrikes section in mission file");
    sensorStrikes[1] = share(value, clanPlayers);
    Assert(ReadEntry(file, "NumCameraStrikes", value), 0, "No Clan NumCameraStrikes section in mission file");
    cameraStrikes[1] = share(value, clanPlayers);

    // A commander block per player with its side's share.
    for (const auto& player : MultiPlayer()->SessionManager->GetPlayers(nullptr))
    {
        const size_t sideIndex = MultiPlayer()->TeamOf(player->Id) == MCRoomModel::Team1 ? 0 : 1;
        out << "[Commander:" << static_cast<int>(player->PlayerNumber) << "]" << '\n';
        out << "l NumSmallStrikes\t\t= " << smallStrikes[sideIndex] << '\n';
        out << "l NumLargeStrikes\t\t= " << largeStrikes[sideIndex] << '\n';
        out << "l NumSensorStrikes\t\t= " << sensorStrikes[sideIndex] << '\n';
        out << "l NumCameraDrones\t\t= " << cameraStrikes[sideIndex] << '\n' << '\n';
    }

    // The pilots: the local player's, then the other players' (numbered on).
    MCLogWarriorList& networkPilots = *MpWarriorList;
    const int32_t numAssigned = AssignedWarriorList->GetWarriorCount();
    int32_t numWarriors = networkPilots.GetWarriorCount() + numAssigned;
    WritePlayersWarriors(out, *AssignedWarriorList, networkPilots, 1);
    TakeLocalDropSlots();

    // Every drop slot's unit as a part: a profile of its own ("part<n>") and its place in the side's drop zones.
    const int32_t controlType = PlayersControlType();
    // Port fix: a team whose last player left as the load began shares its slots as one player's would (the original
    // asserted, then divided by none); a match with no player on a team doesn't start (PrepareOnceReady).
    const int32_t homeSlotsPerPlayer = static_cast<int32_t>(NumDropSlots) / homePlayers;
    const int32_t enemySlotsPerPlayer = static_cast<int32_t>(NumDropSlots) / (clanHome ? isPlayers : clanPlayers);
    // Each part's commander, by part number (ended by 0xff); both sides' slots, part numbers from 1.
    std::vector<int32_t> partCommanders(NumDropSlots * 2 + 2, 0);
    int32_t partNumber = 1;
    const uint32_t weaponBans = MCPlayedWeaponBans();

    for (size_t zoneBase = 0; zoneBase < MaxDropZones; zoneBase += NumLances)
    {
        DropSlotTable& table = zoneBase == 0 ? isSlots : clanSlots;
        const bool ownTable = &table == &DropSlots;
        const int32_t slotsPerPlayer = ownTable ? homeSlotsPerPlayer : enemySlotsPerPlayer;
        const int32_t commanderBase = ownTable ? 0 : 3;

        for (size_t index = 0; index < NumDropSlots; index++)
        {
            const int32_t commander = static_cast<int32_t>(index) / slotsPerPlayer + commanderBase;
            const MCDropSlot& slot = table[index / LanceSlots][index % LanceSlots];
            const std::shared_ptr<MCLogPart> part = slot.Part.lock();

            if (part == nullptr)
            {
                continue;
            }

            const size_t zone = zoneBase + static_cast<size_t>(slot.Lance);
            WriteDropPart(out, *part,
                          {.PartNumber = partNumber,
                           .ControlType = controlType,
                           .TeamId = ownTable ? ownTeam : otherTeam,
                           .Commander = part->CommanderID,
                           .PlayerPart = part->LocalPart != 0,
                           .Colour = static_cast<size_t>(commander),
                           .Zone = DropZonePositions[zone],
                           .Place = DeploySlotPlacements[zone][static_cast<size_t>(slot.Slot)],
                           .WeaponBans = weaponBans,
                           .MechPilot = PlayersPilot(*part, networkPilots, numAssigned)},
                          numWarriors);
            const int32_t commanderID = part->CommanderID;
            partCommanders[static_cast<size_t>(partNumber)] = commanderID;
            partNumber++;
        }
    }

    // Port-only (Redux HD): a map whose match carries its computer units (MCMatchFeature::ComputerUnits, which every
    // player's game has) has them after the players', on every machine alike, so the rosters number them alike.
    const int32_t playersEnd = partNumber;
    MCComputerUnitsText computerUnits;
    std::optional<std::string> ordersFile;

    if ((MultiPlayer()->Played.Features & MCMatchFeature::ComputerUnits) != 0)
    {
        const MCComputerUnits units = MCReadComputerUnits(file);
        computerUnits = MCWriteComputerUnits(units, partNumber, numWarriors + 1, static_cast<uint32_t>(controlType));
        out << computerUnits.Warriors << computerUnits.Parts;

        // Their orders, under their pilots' numbers here, in a file of the start file's own; only where every game plays
        // them (MCMatchFeature::UnitOrders: a room with an earlier build's host, which starts them without, plays them
        // without on every machine).
        if ((MultiPlayer()->Played.Features & MCMatchFeature::UnitOrders) != 0)
        {
            ordersFile = WriteStartOrders(startFile, computerUnits.Orders);
        }
        else if (!computerUnits.Orders.empty())
        {
            SDL_Log("MCLogistics: the match doesn't play its computer units' orders (a game in it predates them): they "
                    "play without them");
        }

        partNumber += static_cast<int32_t>(units.Units.size());
        numWarriors += static_cast<int32_t>(units.Units.size());
        SDL_Log("MCLogistics: the match's start file carries its map's %zu computer units, parts %d to %d, %zu with "
                "orders",
                units.Units.size(), playersEnd, partNumber - 1,
                static_cast<size_t>(std::ranges::count_if(units.Units, [](const MCComputerUnit& unit)
                                                          { return unit.Orders.has_value(); })));
    }

    out << "[Parts]" << '\n';
    out << "ul NumParts = " << static_cast<int>(partNumber - 1) << '\n';
    out << "b AlliedTeam = False" << '\n';
    out << "[Warriors]\n";
    out << "ul NumWarriors = " << numWarriors << '\n';
    out << "uc CaptureChance = 0\n";

    if (ordersFile.has_value())
    {
        out << "st BrainParameterFile = \"" << *ordersFile << "\"\n";
    }

    out << '\n';

    // A group per commander and lance: the numbers of the parts that follow each other with the same commander,
    // split at every four slots (the next group of the same commander counts up).
    partCommanders[static_cast<size_t>(playersEnd)] = 0xff;
    int32_t currentCommander = partCommanders[1];
    int32_t partsSeen = 0;

    for (int32_t pass = 0; pass < 2; pass++)
    {
        const DropSlotTable& table = pass == 0 ? isSlots : clanSlots;
        int32_t groupNumber = 0;
        int32_t inGroup = 0;

        for (size_t index = 0; index < NumDropSlots;)
        {
            if (table[index / LanceSlots][index % LanceSlots].Part.lock() != nullptr)
            {
                partsSeen++;
                inGroup++;
            }

            index++;
            const int32_t nextCommander = partCommanders[static_cast<size_t>(partsSeen + 1)];

            if (index % LanceSlots != 0 && nextCommander == currentCommander)
            {
                continue;
            }

            if (inGroup > 0)
            {
                out << "[Commander" << currentCommander << "Group:" << groupNumber << "]" << '\n';
                out << "l[12] Mates             = ";

                for (int32_t mate = partsSeen - inGroup + 1; mate <= partsSeen; mate++)
                {
                    out << static_cast<int>(mate) << ", ";
                }

                for (int32_t count = 11 - inGroup; count > 0; count--)
                {
                    out << 0 << ", ";
                }

                out << 0 << '\n';

                if (nextCommander == currentCommander)
                {
                    groupNumber++;
                }
            }

            if (nextCommander != currentCommander)
            {
                groupNumber = 0;
            }

            currentCommander = nextCommander;
            inGroup = 0;
        }
    }

    out << computerUnits.Groups;
    out << '\n';
    out << "FITend" << '\n' << '\n';
    out.WriteFile(outName);
    return 0;
}

auto MCLogistics::TakeLocalDropSlots() -> void
{
    for (size_t index = 0; index < NumDropSlots; index++)
    {
        const DeploySlot& deploy = DeploySlots[index / LanceSlots][index % LanceSlots];
        MCDropSlot& slot = DropSlots[index / LanceSlots][index % LanceSlots];
        std::shared_ptr<MCLogPart> part;

        if (deploy.Unit >= 0)
        {
            std::shared_ptr<MCLogMech> mech;
            ForceMechList->GetMechInfo(deploy.Unit, mech);
            Assert(slot.Part.lock() == nullptr, 0, "local/remote mech conflict");
            part = mech;
        }
        else if (deploy.Vehicle >= 0)
        {
            std::shared_ptr<MCLogVehicle> vehicle;
            ForceVehicleList->GetVehicleInfo(deploy.Vehicle, vehicle);
            Assert(slot.Part.lock() == nullptr, 0, "local/remote vehicle conflict");
            part = vehicle;
        }
        else
        {
            continue;
        }

        slot.Part = part;
        part->CommanderID = MultiPlayer()->CheckInId;
    }
}

auto MCLogistics::CoopForceText(int32_t warriors, int32_t parts) -> MCCoopForce
{
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a co-op campaign's players field
    // their seats' own units.
    if (const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
        session.has_value() && MCCoopSession::Playing())
    {
        return CoopSeatsForceText(*session, warriors, parts);
    }

    MCTextStream out;
    // The players' pilots after the mission's, numbered as single player numbers its force's: by the drop's slots, each
    // lance's in turn, a vehicle's crew in its slot's turn (the workspace's "Same battle" notes). Each pilot's first runs
    // are spread by its number (MCMechWarrior's), so the host's units think on the frames single player's do; a match's
    // numbering, its local player's pilots first, had them think on others.
    int32_t numWarriors = warriors;
    TakeLocalDropSlots();
    const int32_t controlType = PlayersControlType();
    const uint32_t weaponBans = MCPlayedWeaponBans();
    int32_t partNumber = parts + 1;
    // Each player's lances: their units' part numbers in their slots' order, a group of its commander's each.
    MCCoopGroups groups;

    for (size_t lance = 0; lance < NumLances; lance++)
    {
        for (size_t place = 0; place < LanceSlots; place++)
        {
            const std::shared_ptr<MCLogPart> part = DropSlots[lance][place].Part.lock();

            if (part == nullptr)
            {
                continue;
            }

            int32_t mechPilot = 0;

            if (part->PartType == 1)
            {
                const std::shared_ptr<MCLogWarrior> pilot =
                    PlayersPilotOf(static_cast<const MCLogMech&>(*part), *AssignedWarriorList);
                Assert(pilot != nullptr, static_cast<uint32_t>(lance * LanceSlots + place),
                       " A co-op drop slot's 'Mech has no pilot ");
                mechPilot = ++numWarriors;
                // Its own profile, as single player's start writes its pilots' (the workspace's "Same battle" notes: a
                // match names its pilots' profiles, so the expansion's veterans fought with their first skills); a
                // match's when it can't be written (logged).
                const std::optional<std::string> profile = WriteCoopPilotProfile(*pilot, partNumber);
                WriteWarriorBlock(out, mechPilot, profile.has_value() ? *profile : MatchProfileOf(*pilot),
                                  PlayersBrain);
            }

            WriteDropPart(out, *part,
                          {.PartNumber = partNumber,
                           .ControlType = controlType,
                           .TeamId = MCForces::InnerSphereId,
                           .Commander = part->CommanderID,
                           .PlayerPart = part->LocalPart != 0,
                           .Colour = CoopPlayerAt(lance, place),
                           .Zone = DropZonePositions[lance],
                           .Place = DeploySlotPlacements[lance][place],
                           .WeaponBans = weaponBans,
                           .MechPilot = mechPilot},
                          numWarriors);
            GroupCoopPart(groups, part->CommanderID, lance, place, partNumber);
            partNumber++;
        }
    }

    WriteCoopGroups(out, groups);
    return {.Text = out.Text(), .Warriors = numWarriors, .Parts = partNumber - 1, .HostGroups = HostGroupsOf(groups)};
}

auto MCLogistics::CoopSeatsForceText(MCCoopSession& session, int32_t warriors, int32_t parts) -> MCCoopForce
{
    MCTextStream out;
    const int32_t controlType = PlayersControlType();
    const uint32_t weaponBans = MCPlayedWeaponBans();
    const size_t seats = session.Campaign.Seats.size();
    std::vector<MCCoopDrop> drops;
    // A guest's: the seats as last told, some behind its busy screen or not read till now.
    session.TakeHeldSeatStates(true);
    session.ReadSeats();

    for (size_t seat = 0; seat < seats; seat++)
    {
        drops.push_back(session.DropOf(seat));
    }

    MCCoopGroups groups;
    session.Fielded.clear();
    int32_t fielded = 0;
    bool written = session.HoldsEverySeat();
    const auto filled = [](const DeploySlot& place) { return place.Unit >= 0 || place.Vehicle >= 0; };

    if (!written)
    {
        SDL_Log("MCLogistics: a co-op seat's state asked of the host hasn't come; the start file fails");
    }

    // Each lance's places in turn (every game the same order): the seat whose drop holds a unit there, its unit
    // written with that seat put in (this game's own is in for the planning), each under its player's commander.
    for (size_t lance = 0; lance < NumLances; lance++)
    {
        for (size_t place = 0; place < LanceSlots; place++)
        {
            std::optional<size_t> owner;

            for (size_t seat = 0; seat < seats; seat++)
            {
                if (!filled(drops[seat][lance][place]))
                {
                    continue;
                }

                if (owner.has_value())
                {
                    SDL_Log("MCLogistics: co-op seats %zu and %zu both hold lance %zu, place %zu: seat %zu's unit is "
                            "left out",
                            *owner, seat, lance, place, seat);
                    continue;
                }

                owner = seat;
            }

            if (!owner.has_value())
            {
                continue;
            }

            const DeploySlot& unit = drops[*owner][lance][place];
            const std::optional<int32_t> commander = CoopCommanderOf(session, *owner);
            const bool mech = unit.Unit >= 0;
            const int32_t index = mech ? unit.Unit : unit.Vehicle;

            if (!commander.has_value())
            {
                SDL_Log("MCLogistics: co-op seat %zu's %s %d (lance %zu, place %zu) left out: its player isn't here",
                        *owner, mech ? "'Mech" : "vehicle", index, lance, place);
                continue;
            }

            std::optional<MCCoopSeatInUse> inUse;

            if (session.OwnSeatIn != *owner)
            {
                inUse.emplace(session.Campaign.Seats[*owner].Company, *this);
            }

            const int32_t partNumber = parts + fielded + 1;
            const int32_t warriorNumber = warriors + fielded + 1;
            const std::string profileName = std::format("part{}", partNumber);
            const MCDropPartFacts facts{.PartNumber = partNumber,
                                        .ControlType = controlType,
                                        .TeamId = MCForces::InnerSphereId,
                                        .Commander = *commander,
                                        .PlayerPart = true,
                                        .Colour = CoopPlayerAt(lance, place),
                                        .Zone = DropZonePositions[lance],
                                        .Place = DeploySlotPlacements[lance][place],
                                        .WeaponBans = weaponBans};
            MCCoopFielded record{.Seat = *owner,
                                 .Kind = mech ? MCCoopUnitKind::Mech : MCCoopUnitKind::Vehicle,
                                 .Unit = index,
                                 .Part = partNumber,
                                 .Warrior = warriorNumber,
                                 .Commander = *commander,
                                 .Lance = lance,
                                 .Beside = lance >= ZoneMarks.Zones};
            std::shared_ptr<MCLogMech> fieldedMech;
            std::shared_ptr<MCLogWarrior> pilot;
            std::shared_ptr<MCLogVehicle> vehicle;

            if (mech && (ForceMechList->GetMechInfo(index, fieldedMech) != 0 ||
                         AssignedWarriorList->GetWarriorInfo(fieldedMech->PilotIndex, pilot) != 0))
            {
                SDL_Log("MCLogistics: co-op seat %zu's drop (lance %zu, place %zu) names 'Mech %d of its force, which "
                        "it hasn't or no MechWarrior flies: left out",
                        *owner, lance, place, index);
                continue;
            }

            if (!mech && ForceVehicleList->GetVehicleInfo(index, vehicle) != 0)
            {
                SDL_Log(
                    "MCLogistics: co-op seat %zu's drop (lance %zu, place %zu) names vehicle %d of its force, which "
                    "it hasn't: left out",
                    *owner, lance, place, index);
                continue;
            }

            if (mech)
            {
                // Its MechWarrior's own profile, single player's way; its brain its own. Port-only (the r16 review): one
                // not written fails the start file, the unit still fielded, so the numbers after it stay every game's
                // (a match's profile in its place, logged).
                const std::optional<std::string> profile = WriteCoopPilotProfile(*pilot, partNumber);

                if (!profile.has_value())
                {
                    SDL_Log("MCLogistics: co-op seat %zu's 'Mech %d (lance %zu, place %zu): its MechWarrior's profile "
                            "wasn't written; the start file fails",
                            *owner, index, lance, place);
                    written = false;
                }

                WriteWarriorBlock(out, warriorNumber, profile.value_or(MatchProfileOf(*pilot)),
                                  pilot->Brain.empty() ? PlayersBrain : pilot->Brain);
                record.Name = fieldedMech->FileName;
                record.Callsign = pilot->Callsign;
                record.Number = fieldedMech->SeatNumber;
                record.WarriorNumber = pilot->SeatNumber;
            }
            else
            {
                // Its crew from its profile, as single player's start file has it; in the drop on every game.
                WriteWarriorBlock(out, warriorNumber, vehicle->Crew, CrewBrain(*vehicle));
                vehicle->Deployed = true;
                record.Name = vehicle->FileName;
                record.Number = vehicle->SeatNumber;
            }

            MCLogPart& part = mech ? static_cast<MCLogPart&>(*fieldedMech) : *vehicle;

            if (!WriteUnitProfile(part, profileName, weaponBans))
            {
                SDL_Log("MCLogistics: co-op seat %zu's %s %d's profile %s wasn't written; the start file fails", *owner,
                        mech ? "'Mech" : "vehicle", index, profileName.c_str());
                written = false;
            }

            WritePartBlock(out, part, facts, profileName, warriorNumber);
            const int32_t group = GroupCoopPart(groups, *commander, lance, place, partNumber);
            record.PartId = MCUnitPartId(*commander, group, static_cast<int32_t>(place));
            session.Fielded.push_back(std::move(record));
            fielded++;
        }
    }

    WriteCoopGroups(out, groups);
    SDL_Log("MCLogistics: the co-op start file fields %d units from campaign %s's %zu seats", fielded,
            session.Campaign.Id.c_str(), seats);
    return {.Text = out.Text(),
            .Warriors = warriors + fielded,
            .Parts = parts + fielded,
            .Written = written,
            .HostGroups = HostGroupsOf(groups)};
}

auto MCLogistics::FindMPMechList(uint32_t playerID, bool teammate) -> MCOptionalRef<MCLogMechList>
{
    const auto& lists = MpMechLists[teammate ? 0 : 1];
    const auto found = std::ranges::find_if(lists, [&](const std::unique_ptr<MCLogMechList>& list)
                                            { return list != nullptr && list->PlayerID == playerID; });

    if (found == lists.end())
    {
        // Write what is known about the lists to nomechlist.log for the bug report the assert asks for.
        MCTextStream log;
        log << "Deploying mech - isTeammate = " << (teammate ? 1 : 0) << '\n';
        log << "Player is " << MultiPlayer()->SessionManager->GetPlayer(playerID)->Name
            << "with id: " << static_cast<uint32_t>(playerID) << '\n';

        for (size_t i = 0; i < SidePlayers; i++)
        {
            log << "Sanity Check!!!" << '\n';
            log << "Friendly List DPID " << static_cast<int>(i) << " = ";

            if (MpMechLists[0][i] == nullptr)
            {
                log << "NULL List!";
            }
            else
            {
                log << static_cast<int>(MpMechLists[0][i]->PlayerID);
            }

            log << '\n';
            log << "Enemy List DPID " << static_cast<int>(i) << " = ";

            if (MpMechLists[1][i] == nullptr)
            {
                log << "NULL List!";
            }
            else
            {
                log << static_cast<int>(MpMechLists[1][i]->PlayerID);
            }

            log << '\n';
        }

        log.WriteFile("nomechlist.log");
    }

    Assert(found != lists.end(), 0, " Could not find a List to add mech to.  Save nomechlist.log file!!!!!!!!! ");

    // No list is none (the original went on with the end of the table; issue #25).
    if (found == lists.end())
    {
        return std::nullopt;
    }

    return **found;
}

auto MCLogistics::FindMPVehicleList(uint32_t playerID, bool teammate) -> MCOptionalRef<MCLogVehicleList>
{
    const auto& lists = MpVehicleLists[teammate ? 0 : 1];
    const auto found = std::ranges::find_if(lists, [&](const std::unique_ptr<MCLogVehicleList>& list)
                                            { return list != nullptr && list->PlayerID == playerID; });
    Assert(found != lists.end(), 0, " Could not find a List to add vehicle to ");

    if (found == lists.end())
    {
        return std::nullopt;
    }

    return **found;
}

auto MCLogistics::AddMechFromNetworkMessage(MCLogMechList& list, const MCDeployForce& force,
                                            MCOptionalRef<const MCLogMech> coopMech,
                                            MCOptionalRef<const MCLogWarrior> coopPilot) const
    -> std::shared_ptr<MCLogMech>
{
    std::shared_ptr<MCLogMech> mech;

    if (coopMech.has_value())
    {
        mech = coopMech->get().Copied();
        list.AddMech(mech, false);
    }
    else
    {
        // netmechs.rsp lists three variants per mech name.
        const size_t nameIndex = static_cast<size_t>(force.NameIndex) * 3 + force.NameVariant;
        mech = list.AddMech(NetListItem(NetMechNames, nameIndex), false, true,
                            MultiPlayer()->HomeTeamGroupID == SideGroupID(force));
    }

    // The pilot goes into the network pilot list (unsorted, so at its head).
    if (coopPilot.has_value())
    {
        const std::shared_ptr<MCLogWarrior> copy = coopPilot->get().Copied();
        copy->Id = GlobalLog()->NextWarriorID++;
        MpWarriorList->AddWarrior(copy, false);
    }
    else
    {
        MpWarriorList->AddWarrior(NetListItem(NetWarriorNames, force.PilotNameIndex), false);
    }

    std::shared_ptr<MCLogWarrior> pilot;
    MpWarriorList->GetWarriorInfo(0, pilot);
    mech->NetworkPilot = pilot;

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a co-op player's MechWarrior as
    // their campaign has it, not its profile's.
    if (force.Pilot.has_value() && pilot != nullptr && MCCoopIds::Played())
    {
        TakeDeployPilot(*pilot, *force.Pilot);
    }

    ReadDeployItems(*mech, force);
    // Port fix (Redux HD): its payload's weight, its rating and what its MechWarrior takes off it, as it is outfitted. The
    // original left the profile's, which the briefing showed for a mech its player had refitted.
    mech->CountPayload();
    mech->CalcBR();
    mech->CalcPilotModifier();
    return mech;
}

auto MCLogistics::VehicleProfileOf(const MCDeployForce& force) const -> std::string_view
{
    const std::string_view listed = NetListItem(NetVehicleNames, force.NameIndex);

    for (const std::string_view name : {std::string_view(force.VehicleProfile), listed})
    {
        if (HasVehicleProfile(name))
        {
            return name;
        }
    }

    // OB-331 (fixed): one this game has no profile for ("NULL" in the list, from a build that doesn't say its name) ended
    // the original's game: the list's first stands in.
    const auto standIn = std::ranges::find_if(NetVehicleNames, HasVehicleProfile);
    SDL_Log("MCLogistics: no profile here for another player's vehicle (name index %u, \"%s\"): %s stands in",
            force.NameIndex, force.VehicleProfile.c_str(),
            standIn != NetVehicleNames.end() ? standIn->c_str() : "nothing");
    return standIn != NetVehicleNames.end() ? std::string_view(*standIn) : std::string_view();
}

auto MCLogistics::AddVehicleFromNetworkMessage(MCLogVehicleList& list, const MCDeployForce& force,
                                               MCOptionalRef<const MCLogVehicle> coopVehicle) const
    -> std::shared_ptr<MCLogVehicle>
{
    std::shared_ptr<MCLogVehicle> vehicle;

    if (coopVehicle.has_value())
    {
        vehicle = coopVehicle->get().Copied();
        list.AddVehicle(vehicle, false);
    }
    else
    {
        vehicle = list.AddVehicle(VehicleProfileOf(force), false, false,
                                  MultiPlayer()->HomeTeamGroupID == SideGroupID(force));
    }

    ReadDeployItems(*vehicle, force);
    return vehicle;
}

auto MCLogistics::RemoveForceAtDropSlot(int32_t slotIndex, uint32_t playerID, bool teamTable) -> bool
{
    const auto lance = static_cast<size_t>(slotIndex) / LanceSlots;
    const auto slot = static_cast<size_t>(slotIndex) % LanceSlots;
    MCDropSlot& dropSlot = teamTable ? DropSlots[lance][slot] : OpponentDropSlots[lance][slot];
    const std::shared_ptr<MCLogPart> part = dropSlot.Part.lock();

    if (part == nullptr)
    {
        return false;
    }

    dropSlot.Part.reset();

    if (teamTable)
    {
        // Its lance's tons without it (the original's block went with the unit; DEPLOY shows the slot empty).
        MCDeploy::CountTons();
    }

    if (part->PartType != 1)
    {
        if (const MCOptionalRef<MCLogVehicleList> list = FindMPVehicleList(playerID, teamTable))
        {
            list->get().RemoveVehicle(static_cast<const MCLogVehicle&>(*part));
        }
    }
    else
    {
        const auto& mech = static_cast<const MCLogMech&>(*part);
        // Port-only (SPEC-memory.md's "The GPU from the briefing"): the mission's no more, as it was held when placed
        // (HandleDeployForceMessage).
        MCHdArt::MechTakenOff(mech.HdFolders);

        // OB-098 (fixed): the pilot himself, whatever his id (MCLogWarriorList::RemoveWarrior).
        if (const std::shared_ptr<MCLogWarrior> pilot = mech.NetworkPilot.lock())
        {
            MpWarriorList->RemoveWarrior(*pilot);
        }

        if (const MCOptionalRef<MCLogMechList> list = FindMPMechList(playerID, teamTable))
        {
            list->get().RemoveMech(mech);
        }
    }

    // (The original painted the covered slot over a teammate's unit here; the screen draws its slots each frame.)
    return true;
}

auto LostPlayerHandler(int32_t answer) -> void
{
    if (answer == 1)
    {
        DoExit();
        return;
    }

    // Show HoldString (from HandleLostPlayer) with an OK button; it closes itself after five seconds.
    MCMenuDialog& dialog = *GlobalLog()->Message;
    dialog.SetText(HoldString);
    dialog.SetTwoButton(false);
    dialog.Callback = CancelBool;
    dialog.Ok.Exec = nullptr;
    dialog.Ok.SetPictures("bh_okay.tga", "bg_okay.tga");
    dialog.Ok.Disabled = false;
    dialog.Timeout = 5000;
    dialog.TimeoutResult = 1;
    dialog.Activate();
    dialog.KeepCallbacks = true;
}
