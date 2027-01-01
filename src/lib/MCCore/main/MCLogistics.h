#pragma once

// Original source: mcx\logistics.cpp, the logistics (between-missions) layer: the player's mechs, vehicles, pilots
// and components, the screens that buy, repair and deploy them, campaign loading and saving, and the multiplayer
// force exchange.

#include "gui/MCGuiRef.h"
#include "gui/MCScreenChange.h"
#include "gui/MCScreenFlow.h"
#include "logistics/MCBriefingText.h"
#include "logistics/MCLogPort.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCRoomModel.h"
#include "logistics/MCComStarAccount.h"
#include "main/MCDropSlot.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarriorList.h"
#include "main/MCMPPlayerLights.h"
#include "platform/MCRegisteredBlock.h"
#include "platform/MCSharpLines.h"

#include <map>
#include <set>
#include <utility>

class MCCoopSession;
struct MCCoopSeatUnit;
class MCFidpMessage;
class MCFitIniFile;
class MCMenuDialog;
class MCPacketFile;
struct MCPane;
class MCPurMechList;
class MCPurPilotData;
class MCPurPilotList;
class MCPurVehicleList;
struct MCDeployForce;
enum class MCPilotRank : int32_t;

namespace MCHdArt
{
    enum class ReadAs : uint8_t;
}

namespace MCTelemetry
{
    struct MCRefusedLoad;
}

/// <summary>
/// The logistics layer: the menus' models (the room, the chat, the dialogs, the ready lights), the player's force and
/// inventory, the art they share; it runs campaign loading/saving and the multiplayer force exchange. One instance,
/// <see cref="GlobalLog"/>, owned by the mission (shared, so the global refers to it by weak_ptr).
/// </summary>
/// <remarks>
/// Original source: <c>logistics.cpp</c>, 0x1908 bytes (allocated in <c>mission.cpp</c>). The original's
/// <c>init</c> is <see cref="Start"/> (the empty object is what tests build), its <c>destroy</c> the destructor.
/// </remarks>
/// <summary>
/// The logistics' own art files, which <see cref="MCLogistics::Start"/> loads before the screens draw from them (each is
/// only drawn from): a base of <see cref="MCLogistics"/>, so they can be kept across a mission whole
/// (<see cref="MCLogisticsArt"/>).
/// </summary>
struct MCLogisticsArtFiles
{
    /// <summary>The mech icon shapes (<c>mi##.shp</c>).</summary>
    std::array<MCRegisteredBlock, 24> MechIconShapes;
    /// <summary>The vehicle icon shapes (<c>vi1_##.shp</c>; none where the file is missing).</summary>
    std::array<MCRegisteredBlock, 35> VehicleIconShapes;
};

/// <summary>
/// Port-only (SPEC-menus.md's stage 2: the menus' data outlives a mission): what the art files were loaded from, the
/// same files only when all three are as then.
/// </summary>
struct MCLogisticsArtKey
{
    /// <summary><c>MCReleaseData::Switches()</c>: the game's files (a match's or single player's).</summary>
    uint32_t Switches = 0;
    /// <summary><c>MCHdArt::NumberedFolders()</c>: a shape file read as the pack's copy.</summary>
    bool Numbered = false;
    /// <summary><c>MCHdArt::PackFolder()</c>.</summary>
    std::filesystem::path Pack;

    bool operator==(const MCLogisticsArtKey&) const = default;
};

/// <summary>
/// Port-only (SPEC-menus.md's stage 2: the menus' data outlives a mission): a logistics' art kept by the mission while
/// it plays (<see cref="MCLogistics::TakeArt"/>) and taken back by the next logistics if it would load the same files
/// (<see cref="MCLogistics::ReuseArt"/>), so the way back makes only the screens again.
/// </summary>
struct MCLogisticsArt
{
    MCLogisticsArtKey Key;
    MCLogisticsArtFiles Files;
    /// <summary><c>LogArt</c>'s pictures (logistics/MCLogPort.h).</summary>
    MCLogArtCache Loaded;
};

/// <summary>
/// Port-only (Redux HD; SPEC-campaigns.md, "ALL"): PREFS "CampaignAllTech" (gameplay): 1 starts a new campaign with its
/// tech base ALL (MCLogistics::AddOtherTechToShop), which CAMPAIGNS can change for the campaign it starts. Off by default,
/// in every build.
/// </summary>
extern int GCampaignAllTech;

class MCLogistics
    : public std::enable_shared_from_this<MCLogistics>
    , public MCLogisticsArtFiles
{
public:
    /// <summary>The drop zone's lances.</summary>
    static constexpr size_t NumLances = 3;
    /// <summary>The slots of a lance.</summary>
    static constexpr size_t LanceSlots = 4;
    /// <summary>The drop slots (three lances of four: the force size, a game rule).</summary>
    static constexpr size_t NumDropSlots = NumLances * LanceSlots;
    /// <summary>Port-only (Redux HD): how many co-op players share a mission's third lance (three have one each).</summary>
    static constexpr size_t CoopSharers = 2;
    /// <summary>The drop zones a mission has at most: three for each side (asserted when read).</summary>
    static constexpr size_t MaxDropZones = 6;
    /// <summary>The players of one side whose units logistics keeps (six players in all, three a side).</summary>
    static constexpr size_t SidePlayers = 3;

    /// <summary>An empty logistics layer: the unit lists and inventories, no screens (tests fill what they need).</summary>
    MCLogistics();

    /// <summary>
    /// Takes down what <see cref="Start"/> made (multiplayer state, art, dialogs and lists, in the original's order),
    /// then the rest.
    /// </summary>
    ~MCLogistics();

    MCLogistics(const MCLogistics&) = delete;
    MCLogistics& operator=(const MCLogistics&) = delete;

    /// <summary>
    /// Makes the dialogs' models, loads the shared art, shapes and sort tables, and shows the main menu (or the ready
    /// room when launched from a lobby). Makes this the <see cref="GlobalLog"/> (it must be shared).
    /// </summary>
    void Start();

    /// <summary>
    /// Port-only (SPEC-menus.md's stage 2): hands over this logistics' art (<see cref="MCLogisticsArtFiles"/> and
    /// <c>LogArt</c>'s), leaving it none, for the mission to keep while it plays; none before <see cref="Start"/>.
    /// </summary>
    std::shared_ptr<MCLogisticsArt> TakeArt();

    /// <summary>
    /// Port-only: the art a logistics before this one loaded (<see cref="TakeArt"/>), which <see cref="Start"/> takes
    /// instead of loading it again when it was loaded from the same files (<see cref="MCLogisticsArtKey"/>).
    /// </summary>
    void ReuseArt(std::shared_ptr<MCLogisticsArt> art);

    /// <summary>
    /// Port-only: ties the mech and vehicle icons' damage shapes (<c>mi##.shp</c>, <c>vi1##.shp</c>) to the HD art
    /// pack's (the mech bar's icons), and marks the repair shapes' diagrams (the store's stocked rows' and the mech
    /// bay's: <see cref="MechArmorShapes"/>, <see cref="MechInternalShapes"/>, <see cref="VehicleArmorShapes"/>) and
    /// sold-out outlines (<see cref="MechSoldOutShape"/>, <see cref="VehicleSoldOutShape"/>) as line art, drawn as
    /// smooth strokes (MCHdArt::SetLineArtFrames). Start does it; again when HD art comes on.
    /// </summary>
    void AttachHdArt();

    /// <summary>
    /// Port-only: on a sharp screen (HD art, the GPU drawing), what the HD menus first show done ahead, off the game's
    /// thread: every font's sharp glyphs made (platform/MCSharpPictures) and the HD copies of the pictures the screens
    /// are made of read (MCHdArt::ReadPicturesAhead), so a screen's first frame neither redraws its text nor reads the
    /// pack. The end of Start does it, and AttachHdArtToLoaded when HD art comes on.
    /// </summary>
    void MakeAhead() const;

    /// <summary>
    /// Port-only: on a sharp screen, has the pack's reading thread read the HD copies of the pictures every live texture
    /// shows (MCHdArt::ReadPicturesAhead) as <paramref name="as"/>: MakeAhead's for the menus, and a mission's
    /// interface as its load ends and as the scenario starts.
    /// </summary>
    static void ReadTexturesAhead(MCHdArt::ReadAs as);

    /// <summary>Port-only: <see cref="ReadTexturesAhead(MCHdArt::ReadAs)"/> as a set's reads (MCHdArt::ReadAs::Set).</summary>
    static void ReadTexturesAhead();

    /// <summary>Port-only: a picture's 8-bit pixels, row by row, and its size (<see cref="BriefingMapOf"/>).</summary>
    struct MCPicturePixels
    {
        std::vector<uint8_t> Pixels;
        int32_t Width = 0;
        int32_t Height = 0;
    };

    /// <summary>
    /// Port-only: the map campaign mission <paramref name="scenario"/>'s briefing shows (its mission file's MapFile, as
    /// GetCurrentMission reads it, and the map's <c>.log.tga</c>, as MCBriefingScreen loads it); none when the mission
    /// file or the map can't be read (the briefing's set-up reports it).
    /// </summary>
    static std::optional<MCPicturePixels> BriefingMapOf(std::string_view scenario);

    /// <summary>
    /// Port-only: the map picture at game path <paramref name="path"/> (a map's <c>.log.tga</c>); none when it can't
    /// be read.
    /// </summary>
    static std::optional<MCPicturePixels> MapPictureAt(const std::string& path);

    /// <summary>
    /// Port-only: the game path of the map <see cref="BriefingMapOf"/> reads for <paramref name="scenario"/>
    /// (<c>TerrainPath</c>'s <c>&lt;MapFile&gt;.log.tga</c>); none when the mission file names none.
    /// </summary>
    static std::optional<std::string> BriefingMapFile(std::string_view scenario);

    /// <summary>
    /// Port-only (SPEC-menus.md's stage 9): the game path of the briefing text campaign mission <paramref name="scenario"/>
    /// names (its mission file's BriefingFile, as GetCurrentMission reads it into BriefingTextPath), for the loading
    /// screen of a load with no logistics before it (-mission's game segment); none when the mission file names none.
    /// </summary>
    static std::optional<std::string> BriefingTextFile(std::string_view scenario);

    /// <summary>
    /// Port-only (Redux HD's fan campaigns, 4 Dec): what mission <paramref name="scenario"/>'s file sets for the battle,
    /// as LoadObjectives and LoadForces read it: its primary and secondary objectives in order (one hidden until its
    /// script shows it left out), its time limit and its fire support; none when the file can't be read.
    /// </summary>
    static std::optional<MCBriefingText::MCBattle> BattleOf(std::string_view scenario);

    /// <summary>
    /// Port-only: on a sharp screen, has the pack's readers read the HD copy of <see cref="BriefingMapOf"/>
    /// <paramref name="scenario"/> ahead of the briefing's set-up: the way back from a mission's results asks as its
    /// fade begins, so the briefing made near black finds it read.
    /// </summary>
    static void ReadBriefingMapAhead(std::string_view scenario);

    /// <summary>
    /// The frames of a mech's repair shapes its diagram is drawn with, a frame a location: the armor (from 0) over the
    /// internal structure (from 0xb).
    /// </summary>
    static constexpr int32_t MechArmorShapes = 0;
    static constexpr int32_t MechInternalShapes = 0xb;
    static constexpr int32_t MechDiagramLocations = 8;
    /// <summary>The frames of a vehicle's repair shapes its diagram is drawn with, a frame a location (from 0).</summary>
    static constexpr int32_t VehicleArmorShapes = 0;
    static constexpr int32_t VehicleDiagramLocations = 5;
    /// <summary>The frame of a mech's repair shapes drawn as its sold-out outline (on the purchase screen).</summary>
    static constexpr int32_t MechSoldOutShape = 0x13;
    /// <summary>The frame of a vehicle's repair shapes drawn as its sold-out outline.</summary>
    static constexpr int32_t VehicleSoldOutShape = 6;

    /// <summary>
    /// Port-only: the parts of frame <paramref name="frame"/> of mech <paramref name="mech"/>'s repair shapes
    /// (<c>mechrep##.shp</c>) that line art draws by hand (the Atlas's eyes); none for the rest.
    /// </summary>
    static std::vector<MCSharpLines::MCDrawnLoop> RepairShapesDrawn(size_t mech, int32_t frame);

    /// <summary>
    /// Port: the damage state the diagrams draw location <paramref name="location"/> of a mech in (-1 undamaged, 0..3
    /// worse): the weaker of a torso's front and rear armor.
    /// </summary>
    static int32_t MechBodyLocState(const MCLogMech& mech, int32_t location);

    /// <summary>
    /// Port: the damage state the diagrams draw location <paramref name="location"/> of a vehicle in; none for a location
    /// without armor, which they don't draw.
    /// </summary>
    static std::optional<int32_t> VehicleBodyLocState(const MCLogVehicle& vehicle, int32_t location);

    /// <summary>
    /// Port: draws diagram shape <paramref name="location"/> of <paramref name="shapes"/> (a mech's or vehicle's icon
    /// shapes) in damage state <paramref name="state"/> at (<paramref name="xPos"/>, <paramref name="yPos"/>) of
    /// <paramref name="port"/>.
    /// </summary>
    static void DrawBodyLoc(std::span<const uint8_t> shapes, int32_t location, int32_t state, MCLogPort& port,
                            int32_t xPos, int32_t yPos);
    /// <summary>
    /// Port-only: the colour a body diagram's pixel of colour <paramref name="color"/> shows in damage state
    /// <paramref name="state"/> (-1: unhurt, its own), as DrawBodyLoc recolours it (the remade menus' HD diagrams too).
    /// </summary>
    static uint8_t DiagramColor(int32_t state, uint8_t color);
    /// <summary>Port-only: a diagram's state of a location gone, and that of one gone as the battle's cards show it.</summary>
    static constexpr int32_t GoneState = 3;
    static constexpr int32_t CardGoneState = 4;

    /// <summary>Makes the multiplayer lists and drop slots and reads the net mech/warrior/vehicle lists.</summary>
    void InitializeMultiplayer();

    /// <summary>Frees what <see cref="InitializeMultiplayer"/> made.</summary>
    void DestroyMultiplayer();

    /// <summary>
    /// Port: makes the ready lights (the session screen made them when it opened) for the players <paramref name="sortedIds"/>,
    /// all on a team, for a match that never showed the session screen.
    /// </summary>
    void SetUpPlayerLights(std::span<const uint32_t> sortedIds);

    /// <summary>Shows or hides the current logistics screen (activating the logistics palette when <paramref name="redraw"/>).</summary>
    void ShowLogScreen(bool show, bool redraw) const;

    /// <summary>Switches to the main menu; leaving a multiplayer game takes the session down.</summary>
    int32_t SetUpMainScreen();

    /// <summary>
    /// Port-only (stage 9, step 2): the main menu's multiplayer teardown (SetUpMainScreen's logic): the match's
    /// logistics and game let go, the chat's blinks stopped, the purchase dialog hidden.
    /// </summary>
    void LeaveMatchAtMainMenu();

    /// <summary>
    /// Reads the campaign's purchase file <paramref name="purchaseFile"/>: the costs, the campaign briefing, the
    /// current mission's purchase file, cinema and operation; then sets up the shop from <paramref name="file"/>.
    /// </summary>
    /// <returns>The current mission's purchase file.</returns>
    std::string SetUpCampaignPurchasing(std::string_view purchaseFile, MCPacketFile& file);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the shop alone read from co-op company image
    /// <paramref name="image"/> (MCCoopCompany::Image; <paramref name="name"/> in the log's lines), as
    /// <see cref="LoadCampaign"/> reads it with the company: another player's purchase. The company here stays. Its result.
    /// </summary>
    int32_t ReadShopOf(std::string_view name, std::span<const uint8_t> image);

    /// <summary>Port-only (Redux HD): one unit of a save's force, read on its own (<see cref="ReadSavedUnit"/>).</summary>
    struct MCSavedUnit
    {
        /// <summary>The 'Mech and the MechWarrior aboard (null: none), or the vehicle; null where they're as known.</summary>
        std::shared_ptr<MCLogMech> Mech;
        std::shared_ptr<MCLogWarrior> Pilot;
        std::shared_ptr<MCLogVehicle> Vehicle;
        /// <summary>The save's records of it, which are the same while it is.</summary>
        std::vector<uint8_t> Record;
    };

    /// <summary>
    /// Port-only (Redux HD): the 'Mech (or vehicle) numbered <paramref name="number"/> (MCLogPart::SeatNumber) in the force
    /// of co-op company image <paramref name="image"/>, checked before (MCCoopImageRefusal), as <see cref="LoadCampaign"/>
    /// reads it: it alone, with no company, shop or screen's list touched. One whose records are <paramref name="known"/>
    /// isn't made again. None when the force hasn't got it.
    /// </summary>
    static std::optional<MCSavedUnit> ReadSavedUnit(std::string_view name, std::span<const uint8_t> image, bool mech,
                                                    uint32_t number, std::span<const uint8_t> known);

    /// <summary>
    /// Port-only: <see cref="SetUpCampaignPurchasing"/>'s reading as it goes, a part at a time (the campaign's load's
    /// steps): the shop's packet open, how far its mechs are read.
    /// </summary>
    struct MCShopReading;

    /// <summary>
    /// <see cref="SetUpCampaignPurchasing"/> begun: the costs, the cinemas and the operation's picture read, the shop
    /// emptied and its packet in <paramref name="file"/> opened, its gifts given.
    /// </summary>
    std::shared_ptr<MCShopReading> BeginCampaignShop(std::string_view purchaseFile, MCPacketFile& file);

    /// <summary>A slice of the shop's mechs read (at least one, while any are left); whether any are left.</summary>
    bool ReadShopMechs(MCShopReading& shop);

    /// <summary>The shop's vehicles and components read.</summary>
    void ReadShopGoods(MCShopReading& shop);

    /// <summary>The rest of the shop read (its pilots): the current mission's purchase file.</summary>
    std::string EndCampaignShop(MCShopReading& shop);

    /// <summary>
    /// Sets up what can be bought in a multiplayer game: <paramref name="purchaseFile"/>'s list. Port-only (Redux HD):
    /// with the 'Mechs and components of <paramref name="fileToo"/> that aren't on it (All tech: the two sides' lists
    /// have the same vehicles and pilots), unless empty.
    /// </summary>
    void SetUpMPPurchasing(std::string_view purchaseFile, std::string_view fileToo = {});

    /// <summary>
    /// Port-only (Redux HD; SPEC-campaigns.md, "ALL"): a campaign's shop given the side it doesn't sell. Of the two tech
    /// bases' match lists (<c>ispur</c>, <c>clanpur</c>), each whose 'Mechs the shop sells none of adds its 'Mechs and the
    /// components the shop hasn't (the two lists' vehicles and pilots are the campaign's own).
    /// </summary>
    void AddOtherTechToShop();

    /// <summary>Port: takes the pilots for hire more skilled than <paramref name="most"/> off the shop (MOST SKILLED PILOT).</summary>
    void HidePilotsAbove(MCPilotRank most) const;

    /// <summary>
    /// Port: takes the components banned by <paramref name="bans"/> (MCWeaponBans.h) off the shop: not sold, off the
    /// mechs for sale (their price lowered by theirs), and the vehicles carrying one not sold.
    /// </summary>
    void HideBannedWeapons(uint32_t bans) const;

    /// <summary>Changes what can be bought by an old-style purchase file (counts added to the shop's).</summary>
    void SetUpOldPurchasing(std::string_view purchaseFile) const;

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Nobody is left out"): the MechWarriors not in the shop whom the
    /// stores of the campaign's missions after the current one put up for hire, the soonest first, in their store's
    /// order: <paramref name="most"/> at most, none whose callsign is in <paramref name="held"/>.
    /// </summary>
    std::vector<std::shared_ptr<MCPurPilotData>> NextPilotsForHire(size_t most,
                                                                   const std::set<std::string>& held) const;

    /// <summary>Reads the inventory's sort orders (ART's <c>logart\\comp.rsp</c>, <c>objsort.rsp</c>).</summary>
    void ReadSortTables();

    /// <summary>
    /// Reads <c>gamesys.fit</c>'s pilots' values (their skills' bounds, weights and ranks) and the players' colours.
    /// </summary>
    void ReadGameSystemValues();

    /// <summary>
    /// Port-only (Redux HD): reads the sort orders and the game system's values again when what's read has changed
    /// since (a match begun or ended: lib/MCReleaseData.h), so a match plays the release's and single player the game
    /// folder's.
    /// </summary>
    void ReadKeptTablesIfSwitched();
    /// <summary>Loads the art files (<see cref="MCLogisticsArtFiles"/>) but the inventory tabs' icons.</summary>
    void LoadArtFiles();
    /// <summary>Takes <see cref="ReuseArt"/>'s art when it was loaded from the files this one would load.</summary>
    /// <returns>Whether it was taken (so not to be loaded).</returns>
    bool TakeBackArt();

    /// <summary>Makes the ready lights (the remade room, briefing and loading screens show them).</summary>
    void MakePlayerLights();

    /// <summary>Takes the ready lights down (the original deleted its lights object).</summary>
    void ResetPlayerLights();

    /// <summary>Switches to the briefing's screens (the remade BRIEFING and DEPLOY).</summary>
    int32_t SetUpBriefingScreen();

    /// <summary>
    /// Switches to the multiplayer session screen. Port-only (SPEC-rematch.md): without <paramref name="palette"/> for a
    /// room on the screen already (its host's word to show it again): its palette is up, and put in again it would fade
    /// the screen down first (UpdateDisplay).
    /// </summary>
    int32_t SetUpSessionScreen(bool palette = true);

    /// <summary>
    /// Port-only (SPEC-menus.md's stage 2): <see cref="SetUpSessionScreen"/>'s set-up of the room (the last session's
    /// lists let go of, its players and picks emptied, a host's word to its guests to show it), without showing it: at a network's word, as the original set it
    /// up, so what the host says next lands in it while the screen shown fades out.
    /// </summary>
    void ReadySessionScreen();

    /// <summary>
    /// Port-only: <see cref="SetUpSessionScreen"/>'s showing of the room, readied (<see cref="ReadySessionScreen"/>), the
    /// logistics palette put in with <paramref name="palette"/>.
    /// </summary>
    void ShowSessionScreen(bool palette = true);

    /// <summary>Loads a multiplayer quick-start force (mechs, pilots, vehicles) from <paramref name="file"/>.</summary>
    void LoadQuickStart(MCFitIniFile& file);

    /// <summary>Saves the campaign as <paramref name="fileName"/>.</summary>
    static int32_t SaveCampaign(std::string_view fileName);
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a logistics to read companies with while
    /// none is up (a mission's results): its lists and sort tables, no screens; a company's load leaves the palette shown.
    /// </summary>
    static std::shared_ptr<MCLogistics> MakeToRead();
    /// <summary>
    /// Port-only (Redux HD): what the game's own saves say when the disk doesn't take them, as 1998's went by in
    /// silence (the campaign then a mission back on the next LOAD GAME), and their answers.
    /// </summary>
    static constexpr std::string_view CampaignNotSavedText = "Couldn't save the campaign.";
    static constexpr std::string_view SaveAgainWord = "Try again";
    static constexpr std::string_view LaunchUnsavedWord = "Launch anyway";
    static constexpr std::string_view GoOnUnsavedWord = "Continue";
    /// <summary>
    /// Port-only (Redux HD): the campaign's save before its mission made (a solo mission's none), then
    /// <paramref name="launch"/>; one the disk doesn't take asks first: again, or launched all the same.
    /// </summary>
    void SaveThenLaunch(const std::function<void()>& launch);
    /// <summary>Port-only (Redux HD): the save after a won mission, not made, asked about once the briefing is up.</summary>
    void TellNotSaved();
    /// <summary>
    /// Port-only (Redux HD): the save after a won mission not made, taken to be told elsewhere (at the mission's results:
    /// MCMission::TellNotKept); none when it was made.
    /// </summary>
    std::optional<std::string> TakeNotSaved() { return std::exchange(_NotSaved, std::nullopt); }

    /// <summary>What a campaign's load reads (<see cref="LoadCampaign"/>).</summary>
    enum class MCCampaignLoad : uint8_t
    {
        /// <summary>The campaign this game plays: single player's save, or in a session a match's file.</summary>
        Played,
        /// <summary>
        /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op seat's company
        /// (MCCoopCompany's loads): single player's save, its force, points and the campaign's shop, in a session too. In
        /// one, what the session's planning holds is left as it is: the briefing's mission, drop zones and weight, the
        /// players' lights, the drop's lock; and no load saves the campaign (a mission start's save).
        /// </summary>
        CoopSeat,
    };

    /// <summary>
    /// Loads a campaign (or a saved game) and its force: save <paramref name="saveName"/> with extension
    /// <paramref name="extension"/>; <paramref name="newCampaign"/> starts one, <paramref name="loadForce"/> reloads
    /// the force without the time passing; <paramref name="kind"/> what it is. A save it refuses (non-zero) leaves no
    /// campaign: the lists it had emptied stay empty and <see cref="CurrentMission"/> is -1, so nothing returns to them
    /// until a campaign loads. The reports say why it was refused (MCTelemetry::LoadRefused).
    /// </summary>
    /// <remarks>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a co-op seat's company (CoopSeat) read
    /// with <paramref name="results"/> (a results file in the save folder, as a mission's "&lt;mission&gt;.pkk") comes back
    /// from its save's mission with them, as single player's after a won mission: the time passing, the results
    /// applied, the next mission's shop. With <paramref name="image"/> the save is those bytes, the name the log's
    /// alone: a seat is read, or an order undone, with nothing written to the disk.
    /// </remarks>
    int32_t LoadCampaign(std::string_view saveName, std::string_view extension, bool newCampaign, bool loadForce,
                         MCCampaignLoad kind = MCCampaignLoad::Played, std::string_view results = {},
                         std::span<const uint8_t> image = {});

    /// <summary>
    /// Port-only (SPEC-menus.md's changes of screen): <see cref="LoadCampaign"/> as a change's pieces, one a step of its
    /// reading (the palette, the save, the force, the components, the mission, the shop, the inventory), for the job of
    /// a change from its press, so no frame holds the whole load. After the last, <paramref name="result"/> holds
    /// LoadCampaign's result; a refusal skips the steps after it. Dropped before the end (the change called off), it
    /// leaves no campaign, as a refusal does. Port-only (SPEC-mods.md): read from <paramref name="image"/>, given: the
    /// save's bytes made ready for other mods, not its file.
    /// </summary>
    std::vector<MCScreenChange::MCPiece> LoadCampaignPieces(std::string_view saveName, std::string_view extension,
                                                            bool newCampaign, bool loadForce,
                                                            const std::shared_ptr<int32_t>& result,
                                                            std::shared_ptr<const std::vector<uint8_t>> image = {});

    /// <summary>
    /// Port-only (Redux HD): what the load of save <paramref name="saveName"/> (its settings, the first packet, in
    /// <paramref name="settings"/>; <paramref name="solo"/> for a single mission's) would refuse once it had emptied the
    /// campaign's lists, told before it begins: a mission number its campaign has none to play at (past its end, or the
    /// end itself) or none at all, a spare unit asking for more copies than a campaign could hold, or a component entry
    /// that doesn't read. 0 when none; else the load's error, <paramref name="read"/> saying why as the load would.
    /// <see cref="MissionGone"/>: a fan campaign's save whose mission the campaign's installed version no longer has.
    /// </summary>
    static constexpr int32_t MissionGone = -3;
    static int32_t RefusalAhead(std::string_view saveName, bool solo, MCFitIniFile& settings,
                                MCTelemetry::MCRefusedLoad& read);

    /// <summary>
    /// Writes the deployed force into the mission's start file <paramref name="startFile"/> and the profiles. Port-only
    /// (the r16 review): 0, or WRITE_ERR when a co-op start file's profile wasn't written (the file still whole). Port-only
    /// (Redux HD 0.9.1): or the first error of any of its files the disk didn't take, the next mission's state's too
    /// (MCMission::WriteStart stops a campaign's launch on it).
    /// </summary>
    int32_t PrepareScenario(std::string_view scenarioName, std::string_view startFile);
    /// <summary>The name of the save before the mission ("Operation 1 Mission 2").</summary>
    std::string BeforeMissionName() const;
    /// <summary>
    /// Port-only (Redux HD): the campaign saved as <paramref name="name"/>, then <paramref name="then"/> (if any); one
    /// not made is asked about (<see cref="AskToSaveAgain"/>).
    /// </summary>
    static void SaveOrAsk(const std::string& name, std::string_view goOn, const std::function<void()>& then);
    /// <summary>
    /// Port-only (Redux HD): says the save <paramref name="name"/> wasn't made: tried again, or (<paramref name="goOn"/>'s
    /// answer) on without it to <paramref name="then"/>.
    /// </summary>
    static void AskToSaveAgain(const std::string& name, std::string_view goOn, const std::function<void()>& then);
    /// <summary>Port-only: made by <see cref="MakeToRead"/>.</summary>
    bool _OnlyReads = false;
    /// <summary>Port-only: the mission whose save before it SaveThenLaunch saw to; none once loaded.</summary>
    std::optional<int32_t> _SavedMission;
    /// <summary>Port-only: the save after a won mission not made, still to be told (<see cref="TellNotSaved"/>).</summary>
    std::optional<std::string> _NotSaved;

    /// <summary>Gives mech <paramref name="mechIndex"/> pilot <paramref name="pilotIndex"/> (a negative one takes it off).</summary>
    void SetPilot(int32_t mechIndex, int32_t pilotIndex) const;

    /// <summary>
    /// Takes a deployed <paramref name="mech"/> out of the drop as DEPLOY does (MCDeploy::LeaveDrop: its slot emptied,
    /// the drop's tons counted again, the other players told); it is no longer deployed.
    /// </summary>
    void UndeployMech(MCLogMech& mech);

    /// <summary>
    /// Updates the drop zone slots for force vehicle <paramref name="forceIndex"/> leaving the force list: a deployed one
    /// leaves the drop as DEPLOY takes it out (MCDeploy::LeaveDrop), and the slots of the vehicles after it move up one
    /// place with them.
    /// </summary>
    void RemoveVehicleFromSlots(int32_t forceIndex);

    /// <summary>
    /// Moves assigned mechs into the force list and unassigned ones back, then renumbers their rows and the force's
    /// (<see cref="NumberForce"/>).
    /// </summary>
    void ReorderMechs() const;

    /// <summary>As <see cref="ReorderMechs"/> for vehicles.</summary>
    void ReorderVehicles() const;

    /// <summary>Moves assigned pilots into the assigned list and unassigned ones back, then renumbers their rows.</summary>
    void ReorderWarriors() const;

    /// <summary>Shifts the force mechs' pilot indexes from <paramref name="from"/> on by <paramref name="amount"/>.</summary>
    void ShiftPilots(int32_t from, int32_t amount) const;

    /// <summary>
    /// After a mission's results are read: the force's mechs whose pilot ejected (and lives), then those whose pilot
    /// died, leave the force for the mech bay, each with its pilot for the pilots' list; the scan starts again after
    /// each.
    /// </summary>
    void ReleaseFallen();

    /// <summary>Whether every required mech and vehicle is in the drop.</summary>
    bool RequiredAssigned() const;

    /// <summary>Reads the current mission's tonnage, briefing, map and drop zones.</summary>
    void GetCurrentMission();

    /// <summary>Renumbers the component inventory's rows.</summary>
    int32_t ReIndexInventory() const;

    /// <summary>
    /// Numbers the spare mechs' rows (their <c>ListIndex</c>: the order of the mech list), as the original's
    /// CreateMechInvBlock did after each change to the list.
    /// </summary>
    void NumberMechs() const;

    /// <summary>Numbers the spare vehicles' rows (their <c>ListIndex</c>: the order of the vehicle list).</summary>
    void NumberVehicles() const;

    /// <summary>
    /// Numbers the force's units (their <c>SlotIndex</c>: the mechs in order, then the vehicles), as the 1998 'MECH BAY's
    /// force list did as it showed them, after every unit in or out (<see cref="ReorderMechs"/>).
    /// </summary>
    void NumberForce() const;

    /// <summary>
    /// Numbers every list's rows as a campaign's load ends (the spares', the inventory's, then the force's, and each force
    /// mech's battle rating worked out). Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a
    /// function of its own, so a co-op seat's lists, dealt from a start file, are numbered as the load numbers them.
    /// </summary>
    void NumberHoldings() const;

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): gives each 'Mech, vehicle and MechWarrior
    /// of the co-op seat held here that has no number its seat's next, in the lists' order: the force's 'Mechs, the
    /// spares, the vehicles so, then the MechWarriors. One with a number the seat never gave (past its next, or another
    /// thing's too: a save from another game) is given a new one. A seat with no next number is numbered from 1; so is
    /// one numbered <paramref name="anew"/> (a share just dealt), whatever numbers its things had.
    /// </summary>
    void GiveSeatNumbers(bool anew = false);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the number the co-op seat held here gives
    /// next, none given twice; 0 outside a co-op campaign, where nothing is numbered.
    /// </summary>
    uint32_t NextSeatNumber = 0;

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): what the co-op seat held here owes ComStar
    /// and leases from it; none outside a co-op campaign.
    /// </summary>
    MCComStarAccount ComStar;
    /// <summary>The entry a save keeps each of them in (a thing's profile's [General], its campaign file's).</summary>
    static constexpr std::string_view SeatNumberEntry = "SeatNumber";
    static constexpr std::string_view NextSeatNumberEntry = "NextSeatNumber";
    /// <summary>The most a seat's next number may be in a save read: one past it was never a game's.</summary>
    static constexpr uint32_t MostSeatNumber = 1u << 30;

    /// <summary>
    /// Readies the store's descriptions (each mech's variant shown, the vehicles', the components', the pilots' for
    /// hire) as the 1998 store's panes did as the shop was read (PrepareInfoDescription).
    /// </summary>
    void ReadyStoreDescriptions() const;

    /// <summary>
    /// Numbers the spare MechWarriors' rows (their <c>ListIndex</c>: the order of the pilot list), which a MechWarrior's
    /// assignment and dismissal move the others' by.
    /// </summary>
    void NumberPilots() const;

    /// <summary>Handles a multiplayer "deploy force" message: adds the other player's mech or vehicle to its drop slot.</summary>
    void HandleDeployForceMessage(uint32_t playerID, std::span<const uint8_t> message);

    /// <summary>Handles a multiplayer "remove force" message: empties the other player's drop slot.</summary>
    void HandleRemoveForceMessage(uint32_t playerID, std::span<const uint8_t> message);

    /// <summary>
    /// Port fix (Redux HD): the other co-op players' units in the drop (<see cref="CoopDeploys"/>) as their seats have them,
    /// looked at once for each change of the seats (MCPlanningActions::Tend): those not shown yet, and with BRIEFING up
    /// (DEPLOY's page) the rest.
    /// </summary>
    void FollowCoopDeploys();

    /// <summary>
    /// A line came into the multiplayer game's chat with the menus up: the chat button blinks, and its sound, unless the
    /// chat is on show.
    /// </summary>
    void NoteChatLine() const;

    void SendRemoveForceMessage(int lance, int slot) const;

    void SendAddMechMessage(const MCLogMech& mech, int lance, int slot) const;

    void SendAddVehicleMessage(const MCLogVehicle& vehicle, int lance, int slot) const;

    /// <summary>A player left: tells the player (once any exiting dialog is answered).</summary>
    void HandleLostPlayer(uint32_t playerID, int hostLeft);

    /// <summary>
    /// A match's start (the host's START, its word to a guest, a configured match's): the multiplayer lists made and
    /// <paramref name="mission"/> (a bare name, as LoadCampaign takes it) loaded, then the briefing's screens shown.
    /// </summary>
    /// <returns>
    /// Whether it loaded. Port fix: the start went on after a refusal into the mech bay with nothing loaded, and the
    /// scenario's request then quit the game (an empty name, MCScenarioLoad's Fatal): the caller leaves instead.
    /// </returns>
    bool LoadMatchMission(std::string_view mission);

    /// <summary>
    /// The host started the mission: its scenario requested. Port-only (the r16 review): a co-op campaign's start file
    /// written first; one not written leaves the match (MCMultiPlayerHandlers' LeaveUnloadedMatch).
    /// </summary>
    /// <returns>Whether it was: port fix, only a match's mission loaded is (LoadMatchMission).</returns>
    bool HandlePrepareScenarioMessage();

    /// <summary>Writes the multiplayer start file <paramref name="startFile"/> (every player's drop slots) and the profiles.</summary>
    int32_t PrepareMultiplayerScenario(std::string_view scenarioName, std::string_view startFile);

    /// <summary>
    /// Writes mission <paramref name="scenarioName"/>'s start file <paramref name="startFile"/>: the mission's own units,
    /// objectives and groups, then the force. Single player's force is the player's drop (and the mission's salvage,
    /// 1998's "Raven system"), with the logistics state the next mission reads. Port-only (Redux HD; the workspace's
    /// SPEC-coop.md, "The mission's start file"): with <paramref name="coop"/>, a co-op match's: the mission's units
    /// numbered as single player numbers them, its enemy under the Clans' computer commander and its allies under the
    /// Inner Sphere's (MCCoopIds), every objective the players'; the force every player's drop
    /// (<see cref="CoopForceText"/>), their artillery and the mission's briefing.
    /// </summary>
    int32_t WriteStartFile(std::string_view scenarioName, std::string_view startFile, bool coop);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md): a co-op start file's blocks a match's load reads where single
    /// player's reads the mission's own (<paramref name="mission"/>): its briefing ([Campaign]), and each commander's
    /// artillery: every player's the mission's whole pool, the mission's enemy's as single player gives it.
    /// </summary>
    void WriteCoopBlocks(MCFitIniFile& mission, MCFitIniFile& out) const;

    /// <summary>Port-only (Redux HD): a co-op start file's warriors and parts after the mission's held parts.</summary>
    struct MCHeldParts
    {
        /// <summary>The highest warrior and part numbers.</summary>
        int32_t Warriors = 0;
        int32_t Parts = 0;
    };

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a co-op start file's mission's
    /// inactive (or capturable) player-side parts, the ones single player's Raven system adds to the force (a rescue's
    /// mech, 2-1's Hunchback IIC, 1-2's APC), written as single player writes them, after the players' warriors and
    /// parts (<paramref name="warriors"/>, <paramref name="parts"/>: the highest numbers so far): the host's game's
    /// (MCCoopIds::HostCommander), in single player's order and at its places (1998's Raven system writes each kind's
    /// last first, at its first's place), inactive until the script switches it on, in the host's group
    /// <paramref name="group"/>, the one after its lances', where single player has them (after one lance, the scripts'
    /// PLAYER_LANCE1: 2-1 fails its escort at once without the Hunchback IIC there). Its pilot's profile is the
    /// mission's, a vehicle's crew its profile's.
    /// </summary>
    static MCHeldParts WriteCoopHeldParts(MCFitIniFile& in, MCFitIniFile& out, int32_t warriors, int32_t parts,
                                          uint32_t controlType, int32_t group = 1);

    /// <summary>Port-only (Redux HD): a co-op start file's players' units (<see cref="CoopForceText"/>).</summary>
    struct MCCoopForce
    {
        /// <summary>Their pilots', parts' and groups' blocks.</summary>
        std::string Text;
        /// <summary>The start file's warriors and parts with them (their highest numbers).</summary>
        int32_t Warriors = 0;
        int32_t Parts = 0;
        /// <summary>Port-only (the r16 review): whether every profile they name was written (the start file fails if not).</summary>
        bool Written = true;
        /// <summary>The host's groups, a lance each: the mission's held parts' comes after them (WriteCoopHeldParts).</summary>
        int32_t HostGroups = 1;
    };

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md): every player's drop as a co-op start file has it, after the
    /// mission's own <paramref name="warriors"/> warriors and <paramref name="parts"/> parts: their pilots, each with a
    /// profile of its own as single player's start writes its pilots' (its skills, experience and wounds as its player's
    /// campaign has them: another player's from their deploy message, MCDeployForce::Pilot), their units as a match's
    /// start file writes them (each under its player's commander at its lance's places), and a group a player for each
    /// lance it has units in.
    /// </summary>
    MCCoopForce CoopForceText(int32_t warriors, int32_t parts);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): <see cref="CoopForceText"/> in a
    /// co-op campaign (<paramref name="session"/>'s): each lance's places in turn, the unit the seat's drop holds there
    /// written with that seat put in (MCCoopSeatInUse) as single player's start file writes its force (the 'Mech's own
    /// profile with its damage and loadout, its MechWarrior's with its skills, wounds and experience, a vehicle with its
    /// crew), under its player's commander at its lance's places. Every game writes the same (but each unit's
    /// ControlType, the host's or a guest's), and records which seat's unit each is (MCCoopSession::Fielded).
    /// </summary>
    MCCoopForce CoopSeatsForceText(MCCoopSession& session, int32_t warriors, int32_t parts);

    /// <summary>The local player's deployed units into the match's drop slots, under its commander (its check-in id).</summary>
    void TakeLocalDropSlots();

    /// <summary>
    /// Whether the 1998 logistics codes can be typed: the cheats on (the cheats' file), in single player, outside the
    /// demo (a match's screens never take them, as in 1998).
    /// </summary>
    static bool CheatCodesOn();

    /// <summary>
    /// Feeds a typed key (a scan code) to the cheat code matcher. Port-only: whether the key carried on a code typed
    /// (its second key or later, its last included), which a remade screen's key then leaves pressing nothing: the
    /// campaign screen's letters (MCCampaignScreen::OnTyped).
    /// </summary>
    bool ProcessCheatCode(int16_t key);

protected:
    /// <summary>Marks which of the 12 drop slots are the local player's.</summary>
    void SetupSlotsForMultiplayer(int32_t playerIndex, int32_t numPlayers);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): with two co-op players, the third lance of
    /// a mission of <paramref name="zones"/> drop zones is theirs to share, two places each, the host's first, where the
    /// host says so (MCMatchFeature::CoopLances); shut on a mission with fewer zones. Three have a lance each.
    /// </summary>
    void ShareCoopThirdLance(size_t zones);

    /// <summary>
    /// Port-only (Redux HD): the co-op player, by the team's order, whose drop place <paramref name="place"/> of
    /// <paramref name="lance"/> is, and whose paint its unit wears: a lance each, but for a shared third
    /// (<see cref="ShareCoopThirdLance"/>).
    /// </summary>
    size_t CoopPlayerAt(size_t lance, size_t place) const;

    /// <summary>Port-only (Redux HD): whether two co-op players share this mission's third lance.</summary>
    bool CoopThirdLanceShared = false;

    /// <summary>
    /// The mech list of player <paramref name="playerID"/> (on the local side when <paramref name="teammate"/>); none
    /// when the player has none there.
    /// </summary>
    MCOptionalRef<MCLogMechList> FindMPMechList(uint32_t playerID, bool teammate);

    /// <summary>The vehicle list of player <paramref name="playerID"/>; none when the player has none there.</summary>
    MCOptionalRef<MCLogVehicleList> FindMPVehicleList(uint32_t playerID, bool teammate);

    /// <summary>
    /// Builds a mech (with its pilot and inventory) from a deploy force message: copies of <paramref name="coopMech"/> and
    /// <paramref name="coopPilot"/>, its co-op seat's, where there are, else the net lists' by their name indexes.
    /// </summary>
    std::shared_ptr<MCLogMech> AddMechFromNetworkMessage(MCLogMechList& list, const MCDeployForce& force,
                                                         MCOptionalRef<const MCLogMech> coopMech,
                                                         MCOptionalRef<const MCLogWarrior> coopPilot) const;

    /// <summary>
    /// The profile of a deploy force message's vehicle: the one it says, else its name index's in the list, else the list's
    /// first in its place, as this game has them; empty when it has none.
    /// </summary>
    std::string_view VehicleProfileOf(const MCDeployForce& force) const;

    /// <summary>
    /// Builds a vehicle (with its inventory) from a deploy force message: a copy of <paramref name="coopVehicle"/>, its
    /// co-op seat's, when there is one, else its profile's (<see cref="VehicleProfileOf"/>).
    /// </summary>
    std::shared_ptr<MCLogVehicle> AddVehicleFromNetworkMessage(MCLogVehicleList& list, const MCDeployForce& force,
                                                               MCOptionalRef<const MCLogVehicle> coopVehicle) const;

    /// <summary>Empties drop slot <paramref name="slot"/> of the player's (or, without <paramref name="teamTable"/>, the opponents') table.</summary>
    bool RemoveForceAtDropSlot(int32_t slot, uint32_t playerID, bool teamTable);

    /// <summary>Port fix (Redux HD): a co-op player who left the planning: their units come off the drop; they stayed on it.</summary>
    void TakeOutCoopPlayer(uint32_t playerID);

    /// <summary>
    /// Puts the unit of the deploy message <paramref name="message"/> in its drop slot (<see
    /// cref="HandleDeployForceMessage"/>): in co-op its seat's, <paramref name="coopUnit"/>.
    /// </summary>
    void ShowDeployed(uint32_t playerID, std::span<const uint8_t> message, const MCCoopSeatUnit& coopUnit);

public:
    /// <summary>A world position on the map.</summary>
    struct DropZonePosition
    {
        float X = 0;
        float Y = 0;
    };

    /// <summary>A drop slot of the local player: the index of the mech or vehicle placed there (-1 = none).</summary>
    struct DeploySlot
    {
        /// <summary>The mech's index in the force mech list, or -1.</summary>
        int32_t Unit = 0;
        /// <summary>The vehicle's index in the force vehicle list, or -1 (only read when <see cref="Unit"/> is -1).</summary>
        int32_t Vehicle = 0;
    };

    /// <summary>A drop slot's place relative to its zone (the mission's <c>OffsetX</c>, <c>OffsetY</c> and <c>Rotation</c>).</summary>
    struct DeploySlotInfo
    {
        float OffsetX = 0;
        float OffsetY = 0;
        float Rotation = 0;
    };

    /// <summary>The multiplayer ready lights (the remade screens show them), or null.</summary>
    std::shared_ptr<MCMPPlayerLights> PlayerLights;
    /// <summary>The current mission's number in the campaign (-1 = none).</summary>
    int32_t CurrentMission = 0;
    /// <summary>The campaign's purchase file (the save's "purchaseFile"; written to starting fits as PurchaseFile).</summary>
    std::string PurchaseFile;
    /// <summary>Port-only (Redux HD): a match's second list, whose goods All tech's shop adds; else empty.</summary>
    std::string PurchaseFileToo;
    /// <summary>
    /// Port-only (Redux HD; SPEC-campaigns.md, "ALL"): the campaign's tech base is ALL, set at its start
    /// (<see cref="StartAllTech"/>) and kept in its saves (General's <see cref="AllTechEntry"/>): its shop sold the side
    /// it doesn't sell from its first mission. A save without the entry is the campaign's own.
    /// </summary>
    bool CampaignAllTech = false;
    /// <summary>
    /// Port-only (Redux HD): armed for the next campaign read alone (the reading takes it, whatever it reads): a start
    /// file's read with it gives the campaign ALL (<see cref="AddOtherTechToShop"/>, <see cref="CampaignAllTech"/>).
    /// </summary>
    bool StartAllTech = false;
    /// <summary>Port-only (Redux HD): the campaign file's General entry that says its tech base is ALL (1; none: its own).</summary>
    static constexpr std::string_view AllTechEntry = "AllTech";
    /// <summary>The count of MCReleaseData::Switches the sort orders and game system's values were read at.</summary>
    uint32_t KeptTablesSwitches = 0;
    /// <summary>Every pilot the player has.</summary>
    std::unique_ptr<MCLogWarriorList> WarriorList;
    /// <summary>The pilots assigned to mechs.</summary>
    std::unique_ptr<MCLogWarriorList> AssignedWarriorList;
    /// <summary>Every mech the player has.</summary>
    std::unique_ptr<MCLogMechList> MechList;
    /// <summary>Every vehicle the player has.</summary>
    std::unique_ptr<MCLogVehicleList> VehicleList;
    /// <summary>The mechs in the force (repair and briefing screens).</summary>
    std::unique_ptr<MCLogMechList> ForceMechList;
    /// <summary>The vehicles in the force.</summary>
    std::unique_ptr<MCLogVehicleList> ForceVehicleList;
    /// <summary>The other multiplayer players' mechs: the local side's ([0]) and the other side's ([1]), per player.</summary>
    std::array<std::array<std::unique_ptr<MCLogMechList>, SidePlayers>, 2> MpMechLists;
    /// <summary>The other multiplayer players' vehicles.</summary>
    std::array<std::array<std::unique_ptr<MCLogVehicleList>, SidePlayers>, 2> MpVehicleLists;
    /// <summary>The pilots of mechs received over the network.</summary>
    std::unique_ptr<MCLogWarriorList> MpWarriorList;
    /// <summary>The mechs for sale (empty until a campaign's shop is read).</summary>
    std::unique_ptr<MCPurMechList> PurMechList;
    /// <summary>The vehicles for sale.</summary>
    std::unique_ptr<MCPurVehicleList> PurVehicleList;
    /// <summary>The pilots for hire.</summary>
    std::unique_ptr<MCPurPilotList> PurPilotList;
    /// <summary>The player's spare components.</summary>
    std::unique_ptr<MCInventoryList> ComponentInventory;
    /// <summary>The components for sale.</summary>
    std::unique_ptr<MCInventoryList> PurchaseComponents;
    /// <summary>Component master ids in range order (<c>logart\comp.rsp</c>).</summary>
    std::vector<uint32_t> RangeSortList;
    /// <summary>Which screen or sub-screen logistics is on (1 main, 2.. the others, as the callbacks set it).</summary>
    int32_t LogisticsState = 0;
    /// <summary>
    /// Which of the 12 drop slots (three lances of four) may be filled: the local player's in multiplayer; in single
    /// player the briefing screen shows the lances whose slots are set.
    /// </summary>
    std::array<bool, NumDropSlots> LocalDropSlot{};
    /// <summary>A world position per drop zone: three for side 0, then three for side 1 (MultiPlayer homeTeam 1).</summary>
    std::array<DropZonePosition, MaxDropZones> DropZonePositions{};

    /// <summary>
    /// Port-only (SPEC-menus.md's stage 9): where a match's briefing marks its team's drop zones
    /// (MCCampaignMenu::ZoneTags), and DEPLOY's briefing map a campaign's or a match's (MCCampaignMenu::DropZones), as
    /// 1998's briefing worked it out from the mission's map (<see cref="GetCurrentMission"/>).
    /// </summary>
    struct MCZoneMarks
    {
        /// <summary>The team's first drop zone (the Clans' the last three); -1 in single player.</summary>
        int32_t Zone = -1;
        /// <summary>
        /// The mission's drop zones read (its NumDropZones, at most MaxDropZones): the positions past them are another
        /// mission's or none, though a zone of more than four slots opens the next lance's.
        /// </summary>
        size_t Zones = 0;
        /// <summary>The world units to a map pixel (the 1998 briefing map's scale).</summary>
        float Scale = 0.0f;
        /// <summary>The briefing map picture's size; 0 when it can't be read.</summary>
        int32_t MapWidth = 0;
        int32_t MapHeight = 0;
    };

    MCZoneMarks ZoneMarks;
    /// <summary>The local player's drop zone: per lance and slot, the mech or vehicle placed there.</summary>
    std::array<std::array<DeploySlot, LanceSlots>, NumLances> DeploySlots{};
    /// <summary>
    /// Per drop zone and slot, the unit's place relative to the zone (read by <see cref="GetCurrentMission"/>): the
    /// six zones of <see cref="DropZonePositions"/>. <see cref="Start"/> clears only the first three.
    /// </summary>
    std::array<std::array<DeploySlotInfo, LanceSlots>, MaxDropZones> DeploySlotPlacements{};
    /// <summary>The drop slots every force of the local side is placed in (multiplayer).</summary>
    std::array<std::array<MCDropSlot, LanceSlots>, NumLances> DropSlots{};
    /// <summary>The drop slots of the players not on the local player's team (multiplayer).</summary>
    std::array<std::array<MCDropSlot, LanceSlots>, NumLances> OpponentDropSlots{};
    /// <summary>A unit another co-op player placed.</summary>
    struct MCCoopDeploy
    {
        /// <summary>Their deploy message.</summary>
        std::vector<uint8_t> Message;
        /// <summary>What the seats were at as its own was last looked at for it (MCCoopSession::SeatsToldAt).</summary>
        uint64_t SeenAt = 0;
        /// <summary>The drop's revision then (MCDeploy::Revision): one whose place another had is tried again as it changes.</summary>
        uint64_t DropAt = 0;
        /// <summary>Whether it shows as its seat has it; not yet, where the seat hadn't got it here as it was placed.</summary>
        bool Shown = false;
        /// <summary>The records it shows (MCSavedUnit::Record); none on the host, which holds the seats themselves.</summary>
        std::vector<uint8_t> Record;
    };

    /// <summary>
    /// Port fix (Redux HD): the other co-op players' units in the drop, by the player and the drop place (<see
    /// cref="FollowCoopDeploys"/>).
    /// </summary>
    std::map<std::pair<uint32_t, size_t>, MCCoopDeploy> CoopDeploys;
    /// <summary>The current mission's map file.</summary>
    std::string MissionFileName;
    /// <summary>The cost of an armor point (the purchase file's PurchaseCosts).</summary>
    int32_t ArmorCost = 0;
    /// <summary>The cost of an internal structure point.</summary>
    int32_t InternalCost = 0;
    /// <summary>The cost of engine work.</summary>
    int32_t EngineCost = 0;
    /// <summary>The cost of a green, regular, veteran and elite pilot.</summary>
    std::array<int32_t, 4> PilotCosts{};
    /// <summary>The price factor of clan technology.</summary>
    float ClanCostFactor = 0;
    /// <summary>
    /// Port-only (SPEC-menus.md's stage 9): <paramref name="id"/> (on <paramref name="page"/>) the screen logistics is
    /// on, the flow's top for the game's logistics (MCMenuScreens::Top); another than before hides the remade screens
    /// shown (its own shows), as a 1998 screen coming up did. A change of screen made outside a change of the flow's,
    /// with the menus up, is counted (MCScreenFlow::Unrouted).
    /// </summary>
    void NoteTop(MCScreenFlow::MCScreenId id,
                 MCMenuScreens::MCCampaignPage page = MCMenuScreens::MCCampaignPage::Briefing);

    /// <summary>Port-only (SPEC-menus.md's stage 4): the multiplayer room's state, which the room's screens view.</summary>
    MCRoomModel Room;
    /// <summary>
    /// The current mission's operation number (the campaign's Operation; picks the briefing's operation picture),
    /// 0 when it has none.
    /// </summary>
    int32_t Operation = 0;
    /// <summary>Colour remap tables for drawing shapes (<c>VFX_shape_lookaside</c>).</summary>
    std::array<std::array<uint8_t, 256>, 10> ShapeLookaside{};
    /// <summary>Port-only: what the icon shapes' ties to the HD art pack last while it lives (AttachHdArt).</summary>
    std::shared_ptr<const int> HdArtOwner;
    /// <summary>Each component's place in the logistics sort order (<c>objsort.rsp</c>; one per master id).</summary>
    std::array<int32_t, 256> ComponentSort{};
    /// <summary>The id the next <see cref="MCLogWarrior"/> gets.</summary>
    int32_t NextWarriorID = 0;
    /// <summary>The one-button (or yes/no) message dialog.</summary>
    std::shared_ptr<MCMenuDialog> Message;
    /// <summary>The yes/no dialog.</summary>
    std::shared_ptr<MCMenuDialog> Question;
    /// <summary>The refit list (the 1998 'MECH BAY's).</summary>
    std::shared_ptr<MCMenuDialog> Refit;
    /// <summary>The campaign's CampaignBriefing Filename (empty when it has none).</summary>
    std::string CampaignBriefingName;
    /// <summary>
    /// Port-only (SPEC-menus.md's stage 8): the briefing text's file GetCurrentMission read (the mission's BriefingFile, a
    /// match's side's), which the remade BRIEFING reads into its parts.
    /// </summary>
    std::string BriefingTextPath;
    /// <summary>The mission's OperationCinema: the briefing movie played in <c>data\movies\</c> (empty when it has none).</summary>
    std::string OperationCinema;
    /// <summary>
    /// Set when the mission file has a HammerDown1 block (or by the cheat): the drop tonnage limit is not enforced.
    /// Port-only (Redux HD): cleared as each campaign or match start is read (ReadCampaignStart).
    /// </summary>
    bool HammerDown = false;
    /// <summary>
    /// The mission's AutoPlay (the campaign file's, on each operation's first mission): the briefing starts the operation
    /// movie when first shown, and clears it (the remade BRIEFING's MCCampaignScreen::OnFrame).
    /// </summary>
    bool AutoPlayMovie = false;
    /// <summary>The mechs allowed in multiplayer (<c>netmechs.rsp</c>; three variants per name).</summary>
    std::vector<std::string> NetMechNames;
    /// <summary>The pilots allowed in multiplayer (<c>netwars.rsp</c>).</summary>
    std::vector<std::string> NetWarriorNames;
    /// <summary>The vehicles allowed in multiplayer (<c>netvhcls.rsp</c>).</summary>
    std::vector<std::string> NetVehicleNames;
    /// <summary>Set once <see cref="InitializeMultiplayer"/> ran.</summary>
    bool MultiplayerInitialized = false;
    /// <summary>The default multiplayer planning time in seconds (240).</summary>
    uint32_t DefaultPlanningTime = 0;
    /// <summary>The multiplayer planning time: a save's PlanningTime, else <see cref="DefaultPlanningTime"/>.</summary>
    uint32_t PlanningTime = 0;
    /// <summary>The multiplayer mission name.</summary>
    std::string MpMissionName;

private:
    /// <summary>
    /// A campaign's load as it goes, from one step of <see cref="LoadCampaign"/>'s reading to the next: the save named,
    /// its files open, what it read of the file and, when it refuses it, why (for the reports).
    /// </summary>
    struct MCCampaignReading;

    /// <summary>
    /// A step of <see cref="LoadCampaign"/>'s reading: its frame log part, and its reading (0, or the refusal), run again
    /// while it leaves more to do (MCCampaignReading's Again).
    /// </summary>
    struct MCCampaignStep
    {
        std::string_view Part;
        int32_t (MCLogistics::*Read)(MCCampaignReading& reading);
    };

    /// <summary>The steps of <see cref="LoadCampaign"/>'s reading, in order.</summary>
    static std::span<const MCCampaignStep> CampaignSteps();

    /// <summary>The steps: the palette and the tables kept across missions.</summary>
    int32_t ReadCampaignPalette(MCCampaignReading& reading);
    /// <summary>The lists emptied, the save opened and its start read (the planet, the shop's file, the mission).</summary>
    int32_t ReadCampaignStart(MCCampaignReading& reading);
    /// <summary>The force's pilots, its mechs, its vehicles.</summary>
    int32_t ReadCampaignForce(MCCampaignReading& reading);
    int32_t ReadCampaignMechs(MCCampaignReading& reading);
    int32_t ReadCampaignVehicles(MCCampaignReading& reading);
    /// <summary>The components the game knows, and the save's.</summary>
    int32_t ReadCampaignComponents(MCCampaignReading& reading);
    /// <summary>The mission now, or the last mission's results applied.</summary>
    int32_t ReadCampaignMission(MCCampaignReading& reading);
    /// <summary>The shop of this point in the campaign begun (a match's read whole).</summary>
    int32_t ReadCampaignShop(MCCampaignReading& reading);
    /// <summary>A slice of the shop's mechs (the step runs again while any are left).</summary>
    int32_t ReadCampaignShopMechs(MCCampaignReading& reading);
    /// <summary>The shop's vehicles and components; then its pilots, the mission start's save, the killed pilots gone.</summary>
    int32_t ReadCampaignShopGoods(MCCampaignReading& reading);
    int32_t ReadCampaignShopEnd(MCCampaignReading& reading);
    /// <summary>The inventory's blocks.</summary>
    int32_t ReadCampaignBlocks(MCCampaignReading& reading);

    /// <summary>The reading's end: a refusal leaves no campaign, and the reports say why. Its result.</summary>
    int32_t EndCampaignRead(MCCampaignReading& reading);

    /// <summary>Set by <see cref="Start"/>: the destructor takes the screens and art down.</summary>
    bool _Started = false;
    /// <summary>The art <see cref="ReuseArt"/> handed over, until <see cref="Start"/> takes it or drops it.</summary>
    std::shared_ptr<MCLogisticsArt> _ReusedArt;
    /// <summary>What <see cref="Start"/> loaded or took its art from.</summary>
    MCLogisticsArtKey _ArtKey;
    /// <summary>Port-only: set while <see cref="Start"/> makes the screens (its screen changes are the menus' first).</summary>
    bool _Starting = false;
    /// <summary>The screen logistics is on (<see cref="NoteTop"/>).</summary>
    MCScreenFlow::MCScreenId _Top = MCScreenFlow::NoScreen;
};

/// <summary>
/// The name last entered on the multiplayer screens (the registry's "Player Name"), or a launcher's: what LAN and INTERNET
/// start with. Port-only (Redux HD): never the logged-in user's, the original's default, so the computer's account name
/// never shows in a game; none when none was entered or it doesn't fit 63 characters.
/// </summary>
std::optional<std::string> SavedPlayerName();

/// <summary>Whether <paramref name="name"/> is short enough for <see cref="SavedPlayerName"/> to give back once kept.</summary>
bool KeepsPlayerName(std::string_view name);

/// <summary>
/// Port-only (Redux HD): the name a lobby's start plays under: the launcher's (<c>-player</c>), else the one last
/// entered, else "Player"; never the computer's account name.
/// </summary>
std::string LaunchPlayerName();

/// <summary>A dialog's answer: cancels (and quits a game launched from a lobby).</summary>
void CancelBool(int32_t answer);

/// <summary>The "player left" dialog's answer.</summary>
void LostPlayerHandler(int32_t answer);

/// <summary>The logistics screens while they exist (a view: <c>Mission()-&gt;Logistics</c> owns them).</summary>
/// <summary>
/// The logistics screens while they exist (null otherwise: <c>Mission()-&gt;Logistics</c> owns them); the caller keeps
/// it as its pin.
/// </summary>
std::shared_ptr<MCLogistics> GlobalLog();

/// <summary>Makes <paramref name="logistics"/> the one <see cref="GlobalLog"/> returns (empty: none).</summary>
void SetGlobalLog(std::weak_ptr<MCLogistics> logistics);
/// <summary>The logistics state last left for a mission (shared with <c>mission.cpp</c>).</summary>
extern int32_t LastLogisticsMissionState;
/// <summary>The "player left" message <see cref="LostPlayerHandler"/> shows.</summary>
extern std::string HoldString;
/// <summary>Which logistics cheat codes still match what was typed.</summary>
extern std::array<bool, 7> LogCheatActive;
/// <summary>The multiplayer players' colors (gamesys.fit's mPlayerColors).</summary>
extern std::array<int32_t, 6> MultiPlayerColors;

/// <summary>Port-only (Redux HD; the workspace's SPEC-coop.md): a co-op player's lance of drop places.</summary>
struct MCCoopLance
{
    MCLogistics::DropZonePosition Zone;
    std::array<MCLogistics::DeploySlotInfo, MCLogistics::LanceSlots> Places;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): the rest of a lance's
/// <paramref name="places"/> in the drop zone at <paramref name="zone"/>, whose mission gives only its first
/// <paramref name="given"/> (some fan missions, whose zone takes two or three units; 1998's give all four): those again,
/// beside them as MCCoopBesideZone puts a lance beside a zone. Nothing with none given.
/// </summary>
void MCCoopFillPlaces(const MCLogistics::DropZonePosition& zone,
                      std::array<MCLogistics::DeploySlotInfo, MCLogistics::LanceSlots>& places, size_t given);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "What the player sees"): the lance of places beside a mission's
/// drop zone at <paramref name="zone"/> with <paramref name="places"/>, for a co-op player past the mission's zones: the
/// same places, the zone moved across toward the map's middle <paramref name="step"/> times by their width and a place's
/// spacing (the first lance past the zones one step, a lance past them again two).
/// </summary>
MCCoopLance MCCoopBesideZone(const MCLogistics::DropZonePosition& zone,
                             const std::array<MCLogistics::DeploySlotInfo, MCLogistics::LanceSlots>& places,
                             size_t step);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): each co-op lance past a mission's
/// <paramref name="zones"/> drop zones placed in <paramref name="positions"/> and <paramref name="placements"/> beside one
/// of them (MCCoopBesideZone): lance n beside zone n % <paramref name="zones"/>, a step further out each time the lances
/// go round the zones again (on a one-zone mission a third player's past the second's). A place off open ground is moved
/// to the nearest when the mission loads (MCScenario::LoadParts).
/// </summary>
void MCCoopLancesBeside(std::span<MCLogistics::DropZonePosition> positions,
                        std::span<std::array<MCLogistics::DeploySlotInfo, MCLogistics::LanceSlots>> placements,
                        size_t zones);

/// <summary>How many characters of a cheat code have been typed.</summary>
extern int32_t LogCurCheatChar;
/// <summary>Nonzero in the demo version.</summary>
extern int InDemo;
/// <summary>
/// A single (non-campaign) mission is being played: units sell back at full price (as in multiplayer) rather than
/// half.
/// </summary>
extern bool Solo;

/// <summary>Which resource figure the screens show (0: the resource points; 1 and 2 were the logistics heap's).</summary>
extern int32_t ResourceDisplayState;
