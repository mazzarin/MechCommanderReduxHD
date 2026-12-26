#pragma once

class MCBattleMech;
class MCLogMech;
class MCLogVehicle;
class MCLogWarrior;
class MCMechWarrior;

/// <summary>
/// Passes the force between the mission and logistics as FIT files in the save folder: the starting fit (the
/// force and inventory), one profile per mech, vehicle and pilot, and the logistics save game. Each writer returns 0,
/// or the first file error.
/// </summary>
/// <remarks>
/// Original source: <c>logistics\misslog.cpp</c> (<c>MissionLogisticsBridge</c>, a class with no data that callers made
/// on the stack to call its methods). Its readers and the mission's vehicle profile writer were never called.
/// </remarks>
namespace MCMissionLogisticsBridge
{
    /// <summary>After a mission: writes the surviving force, the salvage and the component counts to <paramref name="fileName"/>.</summary>
    int32_t MissionResultsStartingFitWriter(std::string_view fileName);

    /// <summary>
    /// After a mission: writes <paramref name="mech"/>'s profile (<paramref name="notAssigned"/>: it has no pilot slot).
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op seat's own names itself by its
    /// number there, <paramref name="seatNumber"/> (0: none).
    /// </summary>
    int32_t MissionResultsMechProfileWriter(std::string_view fileName, MCBattleMech& mech, bool notAssigned,
                                            uint32_t seatNumber = 0);

    /// <summary>
    /// After a mission: writes <paramref name="warrior"/>'s profile; port-only, a co-op seat's own with its number there
    /// (<paramref name="seatNumber"/>; 0: none), and one joining a seat's spare pilots in no 'Mech
    /// (<paramref name="spare"/>), as single player leaves one: a save skips a spare pilot marked as assigned.
    /// </summary>
    int32_t MissionResultsWarriorProfileWriter(std::string_view fileName, MCMechWarrior& warrior,
                                               uint32_t seatNumber = 0, bool spare = false);

    /// <summary>What a mission salvaged, as its results count it (<see cref="MissionSalvage"/>).</summary>
    struct MCMissionSalvage
    {
        /// <summary>The salvaged 'Mechs, in the salvage's order.</summary>
        std::vector<std::shared_ptr<MCBattleMech>> Mechs;
        /// <summary>The salvaged components' copies, by master id: every salvage's items (a 'Mech's too) summed.</summary>
        std::map<uint8_t, int32_t> Parts;
    };

    /// <summary>
    /// The mission's salvage as single player's results write it (<see cref="MissionResultsStartingFitWriter"/>): the
    /// salvaged 'Mechs and the components the salvage holds (captures and the script's stocks).
    /// </summary>
    MCMissionSalvage MissionSalvage();

    /// <summary>The scenario's MechWarrior <paramref name="index"/> (its start file's Warrior&lt;n&gt;, 1-based); null out of range.</summary>
    std::shared_ptr<MCMechWarrior> ScenarioWarrior(uint32_t index);

    /// <summary>A 'Mech a won mission hands over (single player's NotMineYet) and the MechWarrior aboard it.</summary>
    struct MCMissionGift
    {
        std::shared_ptr<MCBattleMech> Mech;
        std::shared_ptr<MCMechWarrior> Pilot;
    };

    /// <summary>
    /// What the mission hands over as single player's results give it, in the scenario's MechWarriors' order: each 'Mech
    /// still NotMineYet on the player's side, its MechWarrior aboard; none unless the mission was won.
    /// </summary>
    std::vector<MCMissionGift> MissionGifts();

    /// <summary>Port-only (Redux HD): one of a co-op seat's own 'Mechs in the mission, with its MechWarrior.</summary>
    struct MCCoopSeatUnit
    {
        std::shared_ptr<MCBattleMech> Mech;
        std::shared_ptr<MCMechWarrior> Warrior;
        /// <summary>Their numbers in the seat (MCLogPart::SeatNumber, MCLogWarrior::SeatNumber), which the results name them by.</summary>
        uint32_t Number = 0;
        uint32_t WarriorNumber = 0;
    };

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): what a co-op mission gives one seat, as
    /// single player's results give the player (<see cref="CoopSeatResultsWriter"/>).
    /// </summary>
    struct MCCoopSeatResults
    {
        /// <summary>The seat's share of the earnings.</summary>
        uint32_t Points = 0;
        /// <summary>The seat's own 'Mechs in the mission, each with its MechWarrior (its pilot slot's).</summary>
        std::vector<MCCoopSeatUnit> Units;
        /// <summary>'Mechs joining the seat's 'Mech bay with no pilot slot: its salvage, a handed-over 'Mech.</summary>
        std::vector<std::shared_ptr<MCBattleMech>> Bay;
        /// <summary>MechWarriors the mission hands over joining its spare pilots, after the results' own (not read by the load).</summary>
        std::vector<std::shared_ptr<MCMechWarrior>> Spares;
        /// <summary>The components dealt it, by master id.</summary>
        std::map<uint8_t, int32_t> Parts;
    };

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): writes a co-op seat's results to
    /// <paramref name="fileName"/> (a .pkk in the save folder, the name may name a folder in it) as single player's results file is written, for
    /// MCLogistics::ReadCampaignMission: its points, its own 'Mechs' MechWarriors then its 'Mechs, the bay's 'Mechs with no
    /// pilot slot, no vehicle, its components; then each spare MechWarrior's profile, packet <paramref name="firstSpare"/>
    /// on (set). 0 or the first file error.
    /// </summary>
    int32_t CoopSeatResultsWriter(std::string_view fileName, const MCCoopSeatResults& results, int32_t& firstSpare);

    /// <summary>
    /// Which of a won mission's gifted pilots (its NotMineYet mechs' pilots, by callsign, in the mission's order) the
    /// player has already: one of <paramref name="roster"/> (the pilots the mission's start file holds, which its
    /// results are matched to by callsign) or a gift before it. OB-275 (fixed): such a pilot isn't given again; the gifted mech comes back without one.
    /// </summary>
    std::vector<bool> GiftsHadAlready(std::span<const std::string> roster, std::span<const std::string> gifts);

    /// <summary>
    /// Port-only (the workspace's SPEC-mission-save.md): the pilots' callsigns in the last start file written, which the
    /// mission's gifts are matched to (<see cref="GiftsHadAlready"/>); and those a mission save's launch had, put back.
    /// </summary>
    const std::vector<std::string>& StartRoster();
    void SetStartRoster(std::vector<std::string> callsigns);

    /// <summary>
    /// Writes the force and inventory from logistics; with <paramref name="skipDeployed"/>, the force's deployed mechs
    /// are left out.
    /// </summary>
    int32_t LogisticsStartingFitWriter(std::string_view fileName, bool skipDeployed);

    /// <summary>
    /// Port-only: gives <paramref name="mech"/>'s copies the item numbers its profile would (<see
    /// cref="LogisticsMechProfileWriter"/>), in the inventory's order.
    /// </summary>
    void NumberMechItems(MCLogMech& mech);

    /// <summary>Writes <paramref name="mech"/>'s profile from logistics (<paramref name="writeRequired"/> adds its Required flag).</summary>
    int32_t LogisticsMechProfileWriter(std::string_view fileName, MCLogMech& mech, bool writeRequired);

    /// <summary>Writes <paramref name="vehicle"/>'s profile from logistics (<paramref name="writeRequired"/> adds its Required flag).</summary>
    int32_t LogisticsVehicleProfileWriter(std::string_view fileName, MCLogVehicle& vehicle, bool writeRequired);

    /// <summary>Writes <paramref name="warrior"/>'s profile from logistics.</summary>
    int32_t LogisticsWarriorProfileWriter(std::string_view fileName, MCLogWarrior& warrior);

    /// <summary>
    /// Writes the logistics state (campaign, force, inventory, pilots) to save game <paramref name="fileName"/>. OB-200
    /// (fixed): written beside it and renamed over it once whole, so one that fails leaves the old save as it was. Its
    /// two halves, <see cref="PackSaveGame"/> then <see cref="CommitSave"/>.
    /// </summary>
    int32_t LogisticsSaveGame(std::string_view fileName);

    /// <summary>
    /// A save's parts as its packets hold them (<see cref="PackSaveGame"/>): its campaign file, each profile, then its
    /// shop; and where it goes (<see cref="Save"/>).
    /// </summary>
    struct MCSaveParts
    {
        std::vector<std::vector<uint8_t>> Packets;
        std::filesystem::path Save;
    };

    /// <summary>
    /// Port-only (Redux HD): <see cref="LogisticsSaveGame"/>'s first half, the game's thread's: the logistics state, as
    /// save <paramref name="fileName"/>'s parts, made in memory (the WIP 15 review's Other 4: nothing packed or written
    /// to the disk here); the first error when one fails.
    /// </summary>
    std::expected<MCSaveParts, int32_t> PackSaveGame(std::string_view fileName);

    /// <summary>
    /// Port-only (Redux HD): <paramref name="packets"/> (a save's parts, <see cref="PackSaveGame"/>'s) packed in memory
    /// as save <paramref name="name"/>'s file is (LZ, its checksum), every packet checked: <see cref="CommitSave"/>'s
    /// packing, and a co-op seat's image (logistics/MCCoopCampaign.h). The file's bytes, or WRITE_ERR when a packet came
    /// up short (logged, naming <paramref name="name"/>).
    /// </summary>
    std::expected<std::vector<uint8_t>, int32_t> PackSaveImage(std::string_view name,
                                                               std::span<const std::vector<uint8_t>> packets);

    /// <summary>
    /// Port-only (Redux HD): <see cref="LogisticsSaveGame"/>'s second half, from any thread (SAVE GAME's own): the parts
    /// packed (LZ, checksums) in memory, every packet checked, then written beside the old save under a name of its own,
    /// flushed, renamed over it, its folder flushed; 0, or WRITE_ERR, nothing left beside it and the old save kept.
    /// </summary>
    int32_t CommitSave(const MCSaveParts& parts);

    /// <summary>
    /// Port-only, for the tests: asked before each packet the bridge packs (a save's, a mission's start's) is written,
    /// with its number; false fails the file there as a write that came up short does (a full disk, a failing drive).
    /// None: every packet is written.
    /// </summary>
    void SetPacketCheck(std::function<bool(int32_t packet)> check);
}

/// <summary>Deletes every <c>*.fit</c> file in folder <paramref name="path"/>.</summary>
void DestroyAllFitFiles(std::string_view path);

/// <summary>A component block of a starting fit: its master component id and the comment line written before it.</summary>
struct MCFitComponent
{
    /// <summary>The master component id.</summary>
    uint8_t Id = 0;
    /// <summary>The comment line ("// Medium Pulse Laser (IS)", ...).</summary>
    std::string_view Comment;
};

/// <summary>
/// The 50 components a starting fit counts, in block order (<c>Componant0</c> .. <c>Componant49</c>; the count is the
/// file format's).
/// </summary>
inline constexpr std::array<MCFitComponent, 50> FitComponents = {{
    {0x90, "// Medium Pulse Laser (IS) "},
    {0x99, "// Medium Pulse Laser (Clan)"},
    {0x7b, "// Short-Range Missile/2 (IS) "},
    {0x85, "// Short-Range Missile/2 (CLAN)"},
    {0x8f, "// Medium Laser (IS)"},
    {0x7d, "// Streak Short-Range Missile/2 (IS) "},
    {0x87, "// Streak Short-Range Missile/2 (Clan)"},
    {0x93, "// Flamer (IS) "},
    {0x9b, "// Flamer (Clan)"},
    {0x66, "// Heavy Autocannon (IS) "},
    {0x70, "// Heavy Ultra AC (Clan)"},
    {0x8e, "// Large Pulse Laser (IS) "},
    {0x98, "// Medium ER Laser (Clan)"},
    {0x97, "// Large Pulse Laser (Clan)"},
    {0x8c, "// Large Laser (IS)"},
    {0x65, "// Medium Autocannon (IS) "},
    {0x6f, "// Medium Ultra AC (Clan)"},
    {0x91, "// Particle Projector Cannon (IS) "},
    {0x78, "// Long-Range Missile/5 (IS) "},
    {0x82, "// Long-Range Missile/5 (CLAN)"},
    {0x64, "// Light Autocannon (IS) "},
    {0x67, "// Light Ultra Autocannon (IS) "},
    {0x6e, "// Light Ultra AC (Clan)"},
    {0x8d, "// Large ER Laser (IS) "},
    {0x96, "// Large ER Laser (Clan)"},
    {0x92, "// ER Particle Projector Cannon (IS) "},
    {0x68, "// Gauss Rifle (IS) "},
    {0x71, "// Gauss Rifle (Clan)"},
    {0x9a, "// ER Particle Projector (Clan)"},
    {0x0d, "// Sensor (Basic) (IS) "},
    {0x10, "// Sensor (Basic) (Clan)"},
    {0x0e, "// Sensor (Intermediate) (IS) "},
    {0x0f, "// Sensor (Advanced) (IS) "},
    {0x11, "// Sensor (Advanced) (Clan)"},
    {0x25, "// Beagle Probe (IS) "},
    {0x26, "// Guardian ECM (IS) "},
    {0x2a, "// ECM Suite (Clan) "},
    {0x2b, "// Active Probe (Clan) "},
    {0x62, "// Heavy Gauss Cannon (IS) "},
    {0x63, "// Light Gauss Cannon (IS) "},
    {0x6b, "// Light LBX AutoCannon (IS) "},
    {0x6c, "// Medium LBX AutoCannon (IS) "},
    {0x6d, "// Heavy LBX AutoCannon (IS) "},
    {0x74, "// Light LBX AutoCannon (Clan) "},
    {0x75, "// Medium LBX AutoCannon (Clan) "},
    {0x76, "// Heavy LBX AutoCannon (Clan) "},
    {0x7e, "// Heavy Thunderbolt "},
    {0x8b, "// Large X Pulse Laser "},
    {0xa0, "// Long Tom "},
    {0xa1, "// Sniper Cannon "},
}};

/// <summary>Seconds spent in missions over the campaign.</summary>
extern float TotalScenarioTime;

/// <summary>Seconds spent in logistics over the campaign.</summary>
extern float TotalLogisticsTime;
