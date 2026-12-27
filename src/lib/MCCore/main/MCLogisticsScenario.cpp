#include "stdafx.h"
#include "main/MCLogistics.h"
#include "gui/MCScreenChange.h"
#include "ai/MCMoveGeometry.h"
#include "lib/MCFatal.h"
#include "lib/MCFile.h"
#include "lib/MCFitIniFile.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCSaves.h"
#include "main/MCGamePaths.h"
#include "main/MCLogisticsShared.h"
#include "main/MCSystemConfig.h"
#include "main/MCMissionGlobals.h"
#include "main/MCGameStrings.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "mission/MCCoopIds.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "object/MCBuildingName.h"
#include "object/MCMoverGroup.h"
#include "ui/MCRmlDialog.h"

namespace
{
    /// <summary>The most of the mission's own inactive or capturable player-side parts that join the force (a game rule).</summary>
    constexpr int32_t MaxRavenParts = 4;

    /// <summary>
    /// Copies a mission's scenario file into a start file entry by entry. The values read go through one set of
    /// variables, as the original's did: an entry that can't be read writes what the last read of its type left.
    /// </summary>
    class MCScenarioCopier
    {
    public:
        MCScenarioCopier(MCFitIniFile& in, MCFitIniFile& out) : In(in), Out(out) {}

        /// <summary>Reports a failed step (the game goes on).</summary>
        static void Check(bool ok, std::string_view message) { Assert(ok, 0, message); }

        /// <summary>Copies block <paramref name="block"/>'s header (the entries are copied one by one).</summary>
        void Block(std::string_view block, std::string_view findMessage, std::string_view writeMessage)
        {
            Check(In.SeekBlock(block) == 0, findMessage);
            Check(Out.WriteBlock(block) > 0, writeMessage);
        }

        void Long(std::string_view name, std::string_view findMessage, std::string_view writeMessage)
        {
            Check(ReadEntry(In, name, LongValue), findMessage);
            Check(Out.WriteIdLong(name, LongValue) > 0, writeMessage);
        }

        void ULong(std::string_view name, std::string_view findMessage, std::string_view writeMessage)
        {
            Check(ReadEntry(In, name, ULongValue), findMessage);
            Check(Out.WriteIdULong(name, ULongValue) > 0, writeMessage);
        }

        void Float(std::string_view name, std::string_view findMessage, std::string_view writeMessage)
        {
            Check(ReadEntry(In, name, FloatValue), findMessage);
            Check(Out.WriteIdFloat(name, FloatValue) > 0, writeMessage);
        }

        void String(std::string_view name, size_t maxLength, std::string_view findMessage,
                    std::string_view writeMessage)
        {
            Check(ReadText(In, name, maxLength, Text), findMessage);
            Check(Out.WriteIdString(name, Text) > 0, writeMessage);
        }

        void Char(std::string_view name, std::string_view findMessage, std::string_view writeMessage)
        {
            char value = 0;
            Check(ReadEntry(In, name, value), findMessage);
            Check(Out.WriteIdChar(name, value) > 0, writeMessage);
        }

        MCFitIniFile& In;
        MCFitIniFile& Out;
        int32_t LongValue = 0;
        uint32_t ULongValue = 0;
        float FloatValue = 0.0f;
        std::string Text;
    };

    /// <summary>
    /// Port-only (Redux HD): a co-op start file's commander blocks' strikes (small, large, sensor probes, cameras), as a
    /// match's load reads them (MCScenario::LoadGroups), and the mission's enemy's of each (MCScenario::LoadForces).
    /// </summary>
    constexpr size_t CoopStrikeKinds = 4;
    constexpr std::array<std::string_view, CoopStrikeKinds> CoopStrikeKeys = {"NumSmallStrikes", "NumLargeStrikes",
                                                                              "NumSensorStrikes", "NumCameraDrones"};
    constexpr int32_t EnemyStrikes = 999;

    /// <summary>A salvaged part's place on the map.</summary>
    struct MCPartPlace
    {
        float X = 0;
        float Y = 0;
        float Rotation = 0;
    };

    /// <summary>The brain in pilot profile <paramref name="profile"/>'s General block, as a pilot added from it has.</summary>
    std::string ProfileBrain(std::string_view profile)
    {
        MCFitIniFile file;
        const int32_t result = file.Open(GamePath(WarriorPath, profile, ".fit"));
        Assert(result == 0, static_cast<uint32_t>(result), std::format(" could not open pilot profile {} ", profile));
        Assert(file.SeekBlock("General") == 0, 0, std::format(" no General block in pilot profile {} ", profile));
        std::string brain;
        Assert(ReadText(file, "Brain", 0xff, brain), 0, std::format(" no Brain in pilot profile {} ", profile));
        return brain;
    }

    /// <summary>
    /// Port-only (Redux HD): the object number in unit profile <paramref name="profile"/> (its chassis), as the force's
    /// unit made from it has.
    /// </summary>
    uint32_t ProfileChassis(std::string_view profile)
    {
        MCFitIniFile file;
        const int32_t result = file.Open(GamePath(ProfilePath, profile, ".fit"));
        Assert(result == 0, static_cast<uint32_t>(result), std::format(" could not open unit profile {} ", profile));
        Assert(file.SeekBlock("General") == 0, 0, std::format(" no General block in unit profile {} ", profile));
        uint32_t chassis = 0;
        Assert(ReadEntry(file, "Chassis", chassis), 0, std::format(" no Chassis in unit profile {} ", profile));
        return chassis;
    }

    /// <summary>The crew in vehicle profile <paramref name="profile"/>, as the force's vehicle made from it has.</summary>
    std::string VehicleCrew(std::string_view profile)
    {
        MCFitIniFile file;
        const int32_t result = file.Open(GamePath(ProfilePath, profile, ".fit"));
        Assert(result == 0, static_cast<uint32_t>(result), std::format(" could not open vehicle profile {} ", profile));
        Assert(file.SeekBlock("General") == 0, 0, std::format(" no General block in vehicle profile {} ", profile));
        std::string crew;
        Assert(ReadText(file, "Crew", CrewFieldBytes, crew), 0,
               std::format(" no Crew in vehicle profile {} ", profile));
        return crew;
    }

    /// <summary>
    /// Port-only (Redux HD 0.9.1): the mission's start <paramref name="out"/> (<paramref name="startFile"/>) closed, and
    /// WRITE_ERR when the disk didn't take it whole, said (the original asserted nothing).
    /// </summary>
    int32_t CloseStart(MCFitIniFile& out, std::string_view startFile)
    {
        out.Close();

        if (out.WriteFailed())
        {
            SDL_Log("Logistics: the mission's start %.*s came up short", static_cast<int>(startFile.size()),
                    startFile.data());
            return WRITE_ERR;
        }

        return 0;
    }
}

auto MCLogistics::BeforeMissionName() const -> std::string
{
    // The automatic "before the mission" save, named after the operation and mission.
    MCFitIniFile masterFile;
    int32_t result = masterFile.Open(GamePath(MissionPath, MissionName, ".fit"));
    Assert(result == 0, 0, " could not open master mission file ");
    result = masterFile.SeekBlock("OpInfo");
    Assert(result == 0, 0, " could not find operation information in master mission file");
    const auto operationNumber = ReadRequired<int32_t>(masterFile, std::format("Scenario{}Operation", CurrentMission),
                                                       " could not find operation number in master mission file ");
    const auto missionNumber = ReadRequired<int32_t>(masterFile, std::format("Scenario{}Mission", CurrentMission),
                                                     " could not find mission number in master mission file ");
    // "Operation %d Mission %d" (a printf format from the string table).
    const std::string format = LoadGameString(CurPlanet == 0 ? 0x37b : 0x387, 199);
    return MCSaves::GamesOwnName(MCFormatPrintf(format.c_str(), operationNumber, missionNumber));
}

auto MCLogistics::SaveOrAsk(const std::string& name, std::string_view goOn, const std::function<void()>& then) -> void
{
    if (SaveCampaign(name) != 0)
    {
        AskToSaveAgain(name, goOn, then);
    }
    else if (then != nullptr)
    {
        then();
    }
}

auto MCLogistics::AskToSaveAgain(const std::string& name, std::string_view goOn, const std::function<void()>& then)
    -> void
{
    SDL_Log("The campaign's save %s wasn't made: the player is asked", name.c_str());
    MCRmlDialogs::Show(
        MCRmlDialog::MCSay{.Text = std::string(CampaignNotSavedText),
                           .Main = std::string(SaveAgainWord),
                           .Other = std::string(goOn),
                           .OnMain = [name, again = std::string(goOn), then] { SaveOrAsk(name, again, then); },
                           .OnOther = then});
}

auto MCLogistics::SaveThenLaunch(const std::function<void()>& launch) -> void
{
    if (Solo)
    {
        launch();
        return;
    }

    LastLogisticsMissionState = CurrentMission;
    // Saved or given up on: not again as the mission loads (PrepareScenario).
    _SavedMission = CurrentMission;
    SaveOrAsk(BeforeMissionName(), LaunchUnsavedWord, launch);
}

auto MCLogistics::TellNotSaved() -> void
{
    if (_NotSaved.has_value() && !MCScreenChange::Running() && !MCRmlDialogs::Shown())
    {
        AskToSaveAgain(*std::exchange(_NotSaved, std::nullopt), GoOnUnsavedWord, {});
    }
}

auto MCLogistics::PrepareScenario(std::string_view scenarioName, std::string_view startFile) -> int32_t
{
    LastLogisticsMissionState = CurrentMission;

    if (MultiplayerInitialized)
    {
        return PrepareMultiplayerScenario(scenarioName, startFile);
    }

    // Port-only (Redux HD): saved already as it was launched (SaveThenLaunch), where a save not made can be tried again.
    if (!Solo && std::exchange(_SavedMission, std::nullopt) != CurrentMission)
    {
        SaveCampaign(BeforeMissionName());
    }

    // Port-only (Redux HD 0.9.1): the first of the start's files the disk didn't take, which stops a campaign's launch
    // with its company kept (MCMission::WriteStart).
    int32_t written = 0;
    const auto keep = [&written](int32_t result)
    {
        if (written == 0)
        {
            written = result;
        }
    };

    {
        // Write the deployed mechs (with their pilots) and vehicles as mech####/warr#### profiles.
        int32_t profileNumber = 0;

        for (const auto& lance : DeploySlots)
        {
            for (const DeploySlot& deploy : lance)
            {
                if (deploy.Unit < 0)
                {
                    std::shared_ptr<MCLogVehicle> vehicle;

                    if (deploy.Vehicle < 0 || ForceVehicleList->GetVehicleInfo(deploy.Vehicle, vehicle) != 0)
                    {
                        continue;
                    }

                    keep(ForceVehicleList->SaveVehicleText(std::format("mech{:04}", profileNumber), deploy.Vehicle));
                    profileNumber++;
                    continue;
                }

                std::shared_ptr<MCLogMech> mech;

                if (ForceMechList->GetMechInfo(deploy.Unit, mech) != 0)
                {
                    continue;
                }

                keep(ForceMechList->SaveMechText(std::format("mech{:04}", profileNumber), deploy.Unit));
                keep(AssignedWarriorList->SaveWarriorText(std::format("warr{:04}", profileNumber),
                                                          ForceMechList->GetMechPilotIndex(deploy.Unit)));
                profileNumber++;
            }
        }
    }

    keep(WriteStartFile(scenarioName, startFile, false));
    return written;
}

auto MCLogistics::WriteCoopBlocks(MCFitIniFile& mission, MCFitIniFile& out) const -> void
{
    const auto check = [](bool ok, std::string_view message) { MCScenarioCopier::Check(ok, message); };
    check(mission.SeekBlock("Campaign") == 0, " Could not find the mission's Campaign block ");
    const MCFitResult<std::string> briefing = mission.Read<std::string>("BriefingFile");
    check(briefing.has_value(), " Could not find the mission's BriefingFile ");
    check(out.WriteBlock("Campaign") > 0 && out.WriteIdString("BriefingFile", *briefing) > 0,
          " Could not write the briefing in the Campaign block ");

    // The players' pool: the mission's strikes, probes and cameras, as single player's commander has them.
    check(mission.SeekBlock("Artillery") == 0, " could not find Artillery block in Scenario File ");
    const std::array<int32_t, CoopStrikeKinds> pool = {
        mission.Read<int32_t>("NumSmallStrikes").value_or(0), mission.Read<int32_t>("NumLargeStrikes").value_or(0),
        mission.Read<int32_t>("NumSensorStrikes").value_or(0), mission.Read<int32_t>("NumCameraStrikes").value_or(0)};
    const auto commander = [&](int32_t id, const std::array<int32_t, CoopStrikeKinds>& strikes)
    {
        check(out.WriteBlock(std::format("Commander:{}", id)) > 0, " Could not write a commander's block ");

        for (size_t kind = 0; kind < CoopStrikeKinds; kind++)
        {
            check(out.WriteIdLong(CoopStrikeKeys[kind], strikes[kind]) > 0, " Could not write a commander's strikes ");
        }
    };

    // (Those in the mission, as its host's word to load had them: MCLogistics::CoopForceText.)
    if (const std::optional<MCCoopRoster>& roster = MultiPlayer()->CoopRoster; roster.has_value())
    {
        for (size_t player = 0; player < roster->Seats.size(); player++)
        {
            if (roster->Seats[player] != MCCoopRoster::NoSeat)
            {
                commander(static_cast<int32_t>(player), pool);
            }
        }
    }
    else
    {
        for (const std::shared_ptr<MCFidpPlayer>& player : MultiPlayer()->SessionManager->GetPlayers(nullptr))
        {
            commander(static_cast<int32_t>(player->PlayerNumber), pool);
        }
    }

    // The mission's enemy's, as single player's (MCScenario::LoadForces), for its script's strikes.
    std::array<int32_t, CoopStrikeKinds> enemy{};
    enemy.fill(EnemyStrikes);
    commander(MCCoopIds::GameCommander(1), enemy);
}

auto MCLogistics::WriteCoopHeldParts(MCFitIniFile& in, MCFitIniFile& out, int32_t warriors, int32_t parts,
                                     uint32_t controlType, int32_t group) -> MCHeldParts
{
    const int32_t host = MCCoopIds::HostCommander();
    const auto check = [](bool ok, std::string_view message) { MCScenarioCopier::Check(ok, message); };

    // A held part as the mission has it: its profile and object, its pilot's profile (a vehicle's crew's), its place.
    struct MCHeldPart
    {
        int32_t Number = 0;
        std::string Profile;
        uint32_t ObjectNumber = 0;
        bool Mech = false;
        std::string WarriorProfile;
        MCPartPlace Place;
    };

    std::vector<MCHeldPart> held;
    uint32_t numParts = 0;
    check(in.SeekBlock("Parts") == 0 && ReadEntry(in, "NumParts", numParts), " Could not read Num Parts ");

    for (int32_t part = 1; part <= static_cast<int32_t>(numParts) && held.size() < MaxRavenParts; part++)
    {
        const std::string partBlock = std::format("Part{}", part);
        check(in.SeekBlock(partBlock) == 0, " Could not locate part block");
        char teamId = 0;
        int32_t active = 0;
        check(ReadEntry(in, "TeamId", teamId), "Could not read alignment");

        if (teamId != 0 || !ReadEntry(in, "Active", active) ||
            (active != 0 && !in.Read<bool>("Capturable").value_or(false)))
        {
            continue;
        }

        MCHeldPart& one = held.emplace_back(MCHeldPart{.Number = part});
        uint32_t pilot = 0;
        check(ReadText(in, "ObjectProfile", 9, one.Profile) && ReadEntry(in, "Pilot", pilot) &&
                  ReadEntry(in, "PositionX", one.Place.X) && ReadEntry(in, "PositionY", one.Place.Y) &&
                  ReadEntry(in, "Rotation", one.Place.Rotation),
              std::format(" Could not read the mission's held part {} ", part));
        // The profile's, as single player's force has it, not the mission's: some fan missions give a held vehicle a
        // 'Mech's (1998's agree), and co-op's game couldn't load it.
        one.ObjectNumber = ProfileChassis(one.Profile);
        one.Mech = !one.Profile.contains('v') && !one.Profile.contains('V');

        if (one.Mech)
        {
            check(in.SeekBlock(std::format("Warrior{}", pilot)) == 0 &&
                      ReadText(in, "Profile", 0x31, one.WarriorProfile),
                  std::format(" Could not read the pilot of the mission's held part {} ", part));
        }
        else
        {
            one.WarriorProfile = VehicleCrew(one.Profile);
        }
    }

    // Original behaviour (single player's Raven system, WriteStartFile): each kind's held parts join the force's list
    // at its head, so last first, but take their places, and their numbers, in the mission's order: the first and last
    // of a kind trade places (3-5's Mine Layer stands where its first Pegasus is, and is numbered first; the
    // workspace's "Same battle" notes). Port-only (Redux HD): a co-op start file holds them so, each kind's last first
    // at its first's place, so the host's battle is single player's. A held 'Mech's pilot stays its own (each campaign
    // mission holds one at most).

    // Each kind's held parts (vehicles, then 'Mechs), in the mission's order; and how many of each are written.
    std::array<std::vector<size_t>, 2> kinds;
    std::array<size_t, 2> written{};

    for (size_t at = 0; at < held.size(); at++)
    {
        kinds[held[at].Mech ? 1 : 0].push_back(at);
    }

    std::array<int32_t, MCMoverGroup::MaxMovers> mates{};

    for (size_t at = 0; at < held.size(); at++)
    {
        const bool mech = held[at].Mech;
        const std::vector<size_t>& kind = kinds[mech ? 1 : 0];
        size_t& rank = written[mech ? 1 : 0];
        const MCHeldPart& part = held[kind[kind.size() - 1 - rank++]];
        const MCPartPlace& place = held[at].Place;

        check(out.WriteBlock(std::format("Warrior{}", ++warriors)) > 0, " Could not write Warrior Number Block ");
        check(out.WriteIdString("Profile", part.WarriorProfile) > 0, " Could not write Warrior Profile ");
        check(out.WriteIdString("Brain", ProfileBrain(part.WarriorProfile)) > 0, " Could not write Warrior Brain ");

        if (mech)
        {
            check(out.WriteIdBoolean("NotMineYet", true) > 0, " Could not write NotMineYet ");
        }

        check(out.WriteBlock(std::format("Part{}", ++parts)) > 0, " Could not write PartNumber Block ");
        check(out.WriteIdULong("ControlType", controlType) > 0 &&
                  out.WriteIdULong("ControlDataType", mech ? 1 : 2) > 0 &&
                  out.WriteIdULong("ObjectNumber", part.ObjectNumber) > 0 &&
                  out.WriteIdString("ObjectProfile", part.Profile) > 0 && out.WriteIdChar("TeamId", 0) > 0 &&
                  out.WriteIdChar("CommanderId", static_cast<char>(host)) > 0 &&
                  out.WriteIdULong("Pilot", static_cast<uint32_t>(warriors)) > 0 &&
                  out.WriteIdFloat("PositionX", place.X) > 0 && out.WriteIdFloat("PositionY", place.Y) > 0 &&
                  out.WriteIdFloat("PositionZ", -1.0f) > 0 && out.WriteIdFloat("Rotation", place.Rotation) > 0 &&
                  out.WriteIdULong("Gesture", 2) > 0 && out.WriteIdFloat("Velocity", 0.0f) > 0 &&
                  out.WriteIdLong("Active", 0) > 0 && out.WriteIdLong("Exists", 1) > 0 &&
                  out.WriteIdChar("MyIcon", 0) > 0,
              std::format(" Could not write the mission's held part {} ", part.Number));
        mates[at] = parts;
    }

    if (!held.empty())
    {
        check(out.WriteBlock(std::format("Commander{}Group:{}", host, group)) > 0 &&
                  out.WriteIdLongArray("Mates", mates) > 0,
              " Could not write the host's held group ");
    }

    return {.Warriors = warriors, .Parts = parts};
}

auto MCLogistics::WriteStartFile(std::string_view scenarioName, std::string_view startFile, bool coop) -> int32_t
{
    // Copy the mission's scenario file into the start file, block by block, then add the player's force.
    // Port: the original allocated both FitIniFiles (asserting it got the memory).
    MCFitIniFile in;
    int32_t result = in.Open(GamePath(MissionPath, scenarioName, ".fit"));
    Assert(result == 0, static_cast<uint32_t>(result), " could not open logistics scenario file ");
    MCFitIniFile out;
    result = out.Create(GamePath(SaveTempPath, startFile, ".fit"));

    // Port-only (Redux HD 0.9.1): one the disk doesn't take is said, not written into (the original asserted, then wrote
    // into the file it hadn't made).
    if (result != 0)
    {
        SDL_Log("Logistics: the mission's start %.*s can't be made (%d)", static_cast<int>(startFile.size()),
                startFile.data(), result);
        return result;
    }

    MCScenarioCopier copy(in, out);
    const auto check = [](bool ok, std::string_view message) { MCScenarioCopier::Check(ok, message); };

    copy.Block("ContactManager", " could not find ContactManager Block ", " could not write ContactManager Block ");
    copy.Long("MaxContacts", " could not find MaxContacts in ContactManager Block ",
              " could not write MaxContacts in ContactManager Block ");
    copy.Block("PotentialContactManager", " could not find PotentialContactManager Block ",
               " could not write PotentialContactManager Block ");
    copy.Long("MaxPotentialContacts", " could not find MaxPotentialContacts in PotentialContactManager Block ",
              " could not write MaxPotentialContacts in PotentialContactManager Block ");
    copy.Block("ABLibraries", " could not find ABLibraries Block ", " could not write ABLibraries Block ");

    for (int32_t index = 0;; index++)
    {
        const std::string name = std::format("Library{}", index);

        if (!ReadText(in, name, 0xff, copy.Text))
        {
            break;
        }

        check(out.WriteIdString(name, copy.Text) > 0, " could not write library string in ABLibraries Block ");
    }

    copy.Block("Smoke Manager", " could not find Smoke Manager Block ", " could not write Smoke Manager Block ");
    int32_t numSmokeTypes = 0;
    check(ReadEntry(in, "NumSmokeTypes", numSmokeTypes), " could not find NumSmokeTypes in Smoke Manager Block ");
    check(out.WriteIdLong("NumSmokeTypes", numSmokeTypes) > 0,
          " could not write NumSmokeTypes in Smoke Manager Block ");
    copy.Long("MaxSmokesPerType", " could not find MaxSmokesPerType in Smoke Manager Block ",
              " could not write MaxSmokesPerType in Smoke Manager Block ");
    copy.ULong("SmokeSphereHeapSize", " could not find SmokeSphereHeapSize in Smoke Manager Block ",
               " could not write SmokeSphereHeapSize in Smoke Manager Block ");

    for (int32_t index = 0; index < numSmokeTypes; index++)
    {
        copy.Block(std::format("Smoke{}", index), " could not find smoke Block ", " could not write smoke Block ");
        copy.Long("SmokeType", " could not find SmokeType in Smoke Block ",
                  " could not write SmokeType in Smoke Block ");
    }

    copy.Block("CollisionSystem", " could not find CollisionSystem Block ", " could not write CollisionSystem Block ");
    copy.ULong("XGridSize", " could not find XGridSize in CollisionSystem Block ",
               " could not write XGridSize in CollisionSystem Block ");
    copy.ULong("YGridSize", " could not find YGridSize in CollisionSystem Block ",
               " could not write YGridSize in CollisionSystem Block ");
    copy.ULong("GridRadius", " could not find GridRadius in CollisionSystem Block ",
               " could not write GridRadius in CollisionSystem Block ");
    copy.ULong("MaxObjects", " could not find MaxObjects in CollisionSystem Block ",
               " could not write MaxObjects in CollisionSystem Block ");
    copy.ULong("MaxCollisions", " could not find MaxCollisions in CollisionSystem Block ",
               " could not write MaxCollisions in CollisionSystem Block ");
    copy.ULong("MaxPending", " could not find MaxPending in CollisionSystem Block ",
               " could not write MaxPending in CollisionSystem Block ");
    copy.ULong("CollisionHeapSize", " could not find CollisionHeapSize in CollisionSystem Block ",
               " could not write CollisionHeapSize in CollisionSystem Block ");
    copy.Float("WarningDist", " could not find WarningDist in CollisionSystem Block ",
               " could not write WarningDist in CollisionSystem Block ");
    copy.Float("AlertTime", " could not find AlertTime in CollisionSystem Block ",
               " could not write AlertTime in CollisionSystem Block ");
    copy.ULong("NumAlerts", " could not find NumAlerts in CollisionSystem Block ",
               " could not write NumAlerts in CollisionSystem Block ");

    if (in.SeekBlock("StatusWindow") == 0)
    {
        check(out.WriteBlock("StatusWindow") > 0, " could not write StatusWindow Block ");
        copy.ULong("PosX", " could not find PosX in StatusWindow Block ",
                   " could not write PosX in StatusWindow Block ");
        copy.ULong("PosY", " could not find PosY in StatusWindow Block ",
                   " could not write PosY in StatusWindow Block ");
        copy.ULong("Width", " could not find Width in StatusWindow Block ",
                   " could not write Width in StatusWindow Block ");
        copy.ULong("Height", " could not find Height in StatusWindow Block ",
                   " could not write Height in StatusWindow Block ");
    }

    copy.Block("PaletteSystem", " could not find PaletteSystem Block ", " could not write PaletteSystem Block ");
    copy.String("PaletteSystem", 0xff, " could not find PaletteSystem in PaletteSystem Block ",
                " could not write PaletteSystem in PaletteSystem Block ");
    copy.Block("Music", " could not find Music block in Scenario File ",
               " could not write Music block in Scenario File ");
    uint8_t tuneNumber = 0;
    check(ReadEntry(in, "scenarioTuneNum", tuneNumber),
          " could not find ScenarioTuneNum in Music block in Scenario File ");
    check(out.WriteIdUChar("scenarioTuneNum", tuneNumber) > 0,
          " could not write ScenarioTuneNum in Music block in Scenario File ");
    copy.Block("Artillery", " could not find Artillery block in Scenario File ",
               " could not write Artillery block in Scenario File ");

    // Original behaviour: the old format (NumStrikes) is not copied at all; the new one is copied without checks
    // after the first count. Port fix: the counts start at 0 (the original wrote leftovers when one was missing).
    if (!ReadEntry(in, "NumStrikes", copy.ULongValue))
    {
        int32_t strikes = 0;
        Assert(ReadEntry(in, "NumLargeStrikes", strikes), 0, " Artillery is in neither of the two known states ");
        out.WriteIdLong("NumLargeStrikes", strikes);

        for (const std::string_view name : {"NumSmallStrikes", "NumSensorStrikes", "NumCameraStrikes"})
        {
            strikes = 0;
            ReadEntry(in, name, strikes);
            out.WriteIdLong(name, strikes);
        }
    }

    copy.Block("GameScale", " could not find GameScale block in Scenario File ",
               " could not write GameScale block in Scenario File ");
    copy.Float("WorldUnitsPerMeter", " could not find worldUnitsperMeter in GameScale block in Scenario File ",
               " could not write worldUnitsperMeter in GameScale block in Scenario File ");
    copy.Float("MetersPerWorldUnit", " could not find MetersperWorldUnit in GameScale block in Scenario File ",
               " could not write MetersperWorldUnit in GameScale block in Scenario File ");
    copy.ULong("Duration", " could not find Duration in GameScale block in Scenario File ",
               " could not write Duration in GameScale block in Scenario File ");
    copy.Float("CycleLength", " could not find CycleLength in GameScale block in Scenario File ",
               " could not write CycleLength in GameScale block in Scenario File ");
    // Original behaviour: SingleStep is copied unchecked (0 when missing).
    ReadEntry(in, "SingleStep", copy.ULongValue);
    out.WriteIdULong("SingleStep", copy.ULongValue);
    copy.Block("ElementSystem", " could not find ElementSystem block in Scenario File ",
               " could not write ElementSystem block in Scenario File ");
    copy.ULong("ElementHeapSize", " could not find ElementHeapSize in ElementSystem block in Scenario File ",
               " could not write ElementHeapSize in ElementSystem block in Scenario File ");
    copy.ULong("MaxElements", " could not find MaxElements in ElementSystem block in Scenario File ",
               " could not write MaxElements in ElementSystem block in Scenario File ");
    copy.ULong("MaxGroups", " could not find MaxGroups in ElementSystem block in Scenario File ",
               " could not write MaxGroups in ElementSystem block in Scenario File ");
    copy.Block("SensorContactShape", " could not find SensorContactShape block in Scenario File ",
               " could not write SensorContactShape block in Scenario File ");
    copy.String("shapeName", 0x4f, " could not find ShapeName in SensorContactShape block in Scenario File ",
                " could not write ShapeName in SensorContactShape block in Scenario File ");
    copy.Block("CraterSystem", " could not find CraterSystem Block in Scenario File ",
               " could not write CraterSystem Block in Scenario File ");
    copy.Long("NumCraters", " could not find NumCraters in CraterSystem Block in Scenario File ",
              " could not write NumCraters in CraterSystem Block in Scenario File ");
    copy.ULong("CraterShapeSize", " could not find CraterShapeSize in CraterSystem Block in Scenario File ",
               " could not write CraterShapeSize in CraterSystem Block in Scenario File ");
    copy.String("CraterFile", 0xf, " could not find CraterFile in CraterSystem Block in Scenario File ",
                " could not write CraterFile in CraterSystem Block in Scenario File ");
    copy.Block("CameraSystem", " could not Find CameraSystem Block ", " could not write CameraSystem Block ");
    copy.ULong("CameraHeapSize", " could not Find CameraHeapSize in CameraSystem Block ",
               " could not write CameraHeapSize in CameraSystem Block ");
    copy.String("CameraFileName", 0x4f, " could not Find CameraFileName in CameraSystem Block ",
                " could not write CameraFileName in CameraSystem Block ");
    copy.Block("ObjectSystem", " could not Find ObjectSystem Block ", " could not write ObjectSystem Block ");
    copy.ULong("ObjectHeapSize", " could not Find objectHeapSize in ObjectSystem Block ",
               " could not write objectHeapSize in ObjectSystem Block ");
    copy.ULong("ObjectTypeHeapSize", " could not Find ObjectTypeHeapSzize in ObjectSystem Block ",
               " could not write ObjectTypeHeapSzize in ObjectSystem Block ");
    copy.ULong("NumObjects", " could not Find NumObjects in ObjectSystem Block ",
               " could not write NumObjects in ObjectSystem Block ");
    copy.String("ObjectFileName", 0x4f, " could not Find ObjectFileName in ObjectSystem Block ",
                " could not write ObjectFileName in ObjectSystem Block ");
    copy.Block("SpriteSystem", " could not Find SpriteSystem Block ", " could not write SpriteSystem Block ");
    copy.ULong("SpriteHeapSize", " could not Find SpriteHeapSize in SpriteSystem Block ",
               " could not write SpriteHeapSize in SpriteSystem Block ");
    copy.ULong("SpriteManagerHeapSize", " could not Find SpriteManagerHeapSize in SpriteSystem Block ",
               " could not write SpriteManagerHeapSize in SpriteSystem Block ");
    copy.ULong("SpriteDataHeapSize", " could not Find SpriteDataHeapSize in SpriteSystem Block ",
               " could not write SpriteDataHeapSize in SpriteSystem Block ");
    copy.String("SpriteFileName", 0x4f, " could not Find SpriteFileName in SpriteSystem Block ",
                " could not write SpriteFileName in SpriteSystem Block ");
    copy.String("ShapeFileName", 0x4f, " could not Find ShapeFileName in SpriteSystem Block ",
                " could not write ShapeFileName in SpriteSystem Block ");
    copy.Block("SpriteManager", " could not Find SpriteManager Block ", " could not write SpriteManager Block ");
    copy.ULong("LegHeapSize", " could not Find LegHeapSize in SpriteManager Block ",
               " could not write LegHeapSize in SpriteManager Block ");
    copy.ULong("TorsoHeapSize", " could not Find TorsoHeapSize in SpriteManager Block ",
               " could not write TorsoHeapSize in SpriteManager Block ");
    copy.ULong("RightArmHeapSize", " could not Find RightArmHeapSize in SpriteManager Block ",
               " could not write RightArmHeapSize in SpriteManager Block ");
    copy.ULong("LeftArmHeapSize", " could not Find LeftArmHeapSize in SpriteManager Block ",
               " could not write LeftArmHeapSize in SpriteManager Block ");
    copy.ULong("TotalMechs", " could not Find TotalMechs in SpriteManager Block ",
               " could not write TotalMechs in SpriteManager Block ");
    // Original behaviour: Use90Pixel is copied unchecked (0 when missing).
    ReadEntry(in, "Use90Pixel", copy.ULongValue);
    out.WriteIdULong("Use90Pixel", copy.ULongValue);
    copy.Block("TerrainSystem", " could not find TerrainSystem block ", " could not write TerrainSystem block ");
    copy.String("TerrainFileName", 0x4f, " could not find TerrainFileName in TerrainSystem block ",
                " could not write TerrainFileName in TerrainSystem block ");
    // Original behaviour: without a TacMapGifName the terrain file name is written under its name.
    ReadText(in, "TacMapGifName", 0x4f, copy.Text);
    out.WriteIdString("TacMapGifName", copy.Text);
    copy.Block("Script", " could not find Script Block ", " could not write Script Block ");
    copy.String("ScenarioScript", 0x4f, " could not find ScenarioScript in Script Block ",
                " could not write ScenarioScript in Script Block ");

    // Port-only (Redux HD): the names the map maker gave its buildings, whose numbers are the map's and stay. A mission
    // without any has the file it always had.
    const std::vector<std::string> labels = MCBuildingLabels::Lines(MCBuildingLabelsOf(in));

    if (!labels.empty())
    {
        check(out.WriteText("\r\n") > 0, " could not write the buildings' names ");
    }

    for (const std::string& line : labels)
    {
        check(out.WriteText(line + "\r\n") > 0, " could not write the buildings' names ");
    }

    // Port-only (Redux HD): a co-op match's mission units' control: the server's, or the other games' (as a match's).
    const uint32_t coopControlType = MultiPlayer() != nullptr && MultiPlayer()->IsServer != 0 ? 2 : 3;

    // The computer-controlled parts and their pilots are copied renumbered from 1 (the player's parts are left
    // out; the force is added after them).
    result = in.SeekBlock("Warriors");
    Assert(result == 0, 0, " Could not find Warriors Block ");
    uint32_t numWarriors = 0;
    check(ReadEntry(in, "NumWarriors", numWarriors), " Could not find NumWarriors in Warriors Block ");
    // Per warrior number: the part that uses it (first half) and its new number (second half, from numWarriors).
    // Port fix: the buffer is always made and cleared (with no warriors the original used the start file's name); its
    // numbers are int32_t (the original's char wrapped a 128th part or pilot).
    std::vector<int32_t> pilotMap(static_cast<size_t>(numWarriors) * 2 + 2, 0);
    check(in.SeekBlock("Parts") == 0, " Could not find Parts Block ");
    uint32_t numParts = 0;
    check(ReadEntry(in, "NumParts", numParts), " Could not find NumParts in Parts Block ");

    // Whether part block <paramref name="part"/> (just made current) is one of the player's.
    auto playerPart = [&] { return in.Read<bool>("PlayerPart").value_or(false); };

    for (int32_t part = 1; part < static_cast<int32_t>(numParts + 1); part++)
    {
        check(in.SeekBlock(std::format("Part{}", part)) == 0, " Could not find PartNumber Block ");

        if (!playerPart())
        {
            check(ReadEntry(in, "Pilot", copy.ULongValue), " Could not find Pilot in PartNumber Block ");

            // Port fix: a pilot number past the scenario's warriors wrote past the map.
            if (copy.ULongValue < pilotMap.size())
            {
                pilotMap[copy.ULongValue] = part;
            }
        }
    }

    int32_t nextWarrior = 1;

    for (uint32_t warrior = 1; static_cast<int32_t>(warrior) < static_cast<int32_t>(numWarriors + 1); warrior++)
    {
        if (pilotMap[warrior] == 0)
        {
            continue;
        }

        pilotMap[numWarriors + warrior] = nextWarrior;
        result = in.SeekBlock(std::format("Warrior{}", warrior));
        Assert(result == 0, warrior, " Could not find Warrior Number Block ");
        result = out.WriteBlock(std::format("Warrior{}", nextWarrior++));
        Assert(result > 0, warrior, " Could not find Warrior Number Block ");
        Assert(ReadText(in, "Profile", 99, copy.Text), 0, " Could not find Warrior Profile in Warrior Number Block ");
        Assert(out.WriteIdString("Profile", copy.Text) > 0, 0,
               " Could not write Warrior Profile in Warrior Number Block ");
        copy.String("Brain", 0x7f, " Could not find Warrior Brain in Warrior Number Block ",
                    " Could not write Warrior Brain in Warrior Number Block ");
    }

    const int32_t firstForceWarrior = nextWarrior;

    // Old part number -> new part number (-1 for the player's parts, and for the numbers past the scenario's parts).
    std::vector<int32_t> partMap(std::max<size_t>(numParts + 1, 0x40), -1);
    auto newPartNumber = [&](int32_t part)
    { return part >= 0 && static_cast<size_t>(part) < partMap.size() ? partMap[static_cast<size_t>(part)] : -1; };
    int32_t nextPart = 1;

    for (int32_t part = 1; part < static_cast<int32_t>(numParts + 1); part++)
    {
        check(in.SeekBlock(std::format("Part{}", part)) == 0, " Could not find PartNumber Block ");

        if (playerPart())
        {
            continue;
        }

        partMap[static_cast<size_t>(part)] = nextPart;
        check(out.WriteBlock(std::format("Part{}", nextPart++)) > 0, " Could not write PartNumber Block ");
        copy.ULong("ObjectNumber", " Could not find ObjectNumber in PartNumber Block ",
                   " Could not write ObjectNumber in PartNumber Block ");

        if (!coop)
        {
            copy.ULong("ControlType", " Could not find ControlType in PartNumber Block ",
                       " Could not write ControlType in PartNumber Block ");
        }
        else
        {
            // Port-only (Redux HD; the workspace's SPEC-coop.md): the host's game runs the mission's units, the guests'
            // follow its updates, as a match's computer units.
            check(ReadEntry(in, "ControlType", copy.ULongValue), " Could not find ControlType in PartNumber Block ");
            check(out.WriteIdULong("ControlType", coopControlType) > 0,
                  " Could not write ControlType in PartNumber Block ");
        }

        copy.ULong("ControlDataType", " Could not find ControlDataType in PartNumber Block ",
                   " Could not write ControlDataType in PartNumber Block ");
        copy.String("ObjectProfile", 9, " Could not find ObjectProfile in PartNumber Block ",
                    " Could not write ObjectProfile in PartNumber Block ");
        check(ReadEntry(in, "Pilot", copy.ULongValue), " Could not find Pilot in PartNumber Block ");
        const int32_t newPilot =
            numWarriors + copy.ULongValue < pilotMap.size() ? pilotMap[numWarriors + copy.ULongValue] : 0;
        check(out.WriteIdULong("Pilot", static_cast<uint32_t>(newPilot)) > 0,
              " Could not write Pilot in PartNumber Block ");
        copy.Float("PositionX", " Could not find PositionX in PartNumber Block ",
                   " Could not write PositionX in PartNumber Block ");
        copy.Float("PositionY", " Could not find PositionY in PartNumber Block ",
                   " Could not write PositionY in PartNumber Block ");
        copy.Float("PositionZ", " Could not find PositionZ in PartNumber Block ",
                   " Could not write PositionZ in PartNumber Block ");
        copy.Float("Rotation", " Could not find Rotation in PartNumber Block ",
                   " Could not write Rotation in PartNumber Block ");
        copy.Char("TeamId", " Could not find TeamId in PartNumber Block ",
                  " Could not write TeamId in PartNumber Block ");

        if (!coop)
        {
            copy.Char("CommanderId", " Could not find CommanderId in PartNumber Block ",
                      " Could not write CommanderId in PartNumber Block ");
        }
        else
        {
            // Port-only (Redux HD): the mission's commander moved, its enemy and allies under the computer commanders.
            char commander = 0;
            check(ReadEntry(in, "CommanderId", commander), " Could not find CommanderId in PartNumber Block ");
            check(out.WriteIdChar("CommanderId", static_cast<char>(MCCoopIds::GameCommander(commander))) > 0,
                  " Could not write CommanderId in PartNumber Block ");
        }

        copy.ULong("Gesture", " Could not find Gesture in PartNumber Block ",
                   " Could not write Gesture in PartNumber Block ");
        copy.Float("Velocity", " Could not find Velocity in PartNumber Block ",
                   " Could not write Velocity in PartNumber Block ");
        copy.Long("Active", " Could not find Active Flag in PartNumber Block ",
                  " Could not write Active Flag in PartNumber Block ");
        copy.Long("Exists", " Could not find Exists Flag in PartNumber Block ",
                  " Could not write Exists Flag in PartNumber Block ");
        copy.Char("MyIcon", " Could not find MyIcon in PartNumber Block ",
                  " Could not write MyIcon in PartNumber Block ");
    }

    const int32_t firstForcePart = nextPart;

    if (in.SeekBlock("Elemental Carriers") == 0)
    {
        // Original behaviour: the carrier part numbers are not renumbered.
        check(out.WriteBlock("Elemental Carriers") > 0, " Could not write Elemental Carriers Block ");
        int32_t numCarriers = 0;
        check(ReadEntry(in, "Carriers", numCarriers), " Could not read carriers in elemental carriers block");
        check(out.WriteIdLong("Carriers", numCarriers) > 0, " Could not write carriers in elemental carriers block");

        for (int32_t carrier = 0; carrier < numCarriers; carrier++)
        {
            copy.Block(std::format("ECarrier{}", carrier), " Could not find carrier block",
                       " Could not write carrier block");
            int32_t carrierPart = 0;
            check(ReadEntry(in, "Carrier", carrierPart), " Could not read carrier in carrier block");
            Assert(carrierPart < firstForcePart, static_cast<uint32_t>(carrierPart),
                   "Illegal part number for elemental carrier");
            check(out.WriteIdLong("Carrier", carrierPart) > 0, " Could not write carrier in carrier block");

            for (int32_t elemental = 0; elemental < 10; elemental++)
            {
                const std::string name = std::format("Elemental{}", elemental);

                if (!ReadEntry(in, name, copy.LongValue))
                {
                    break;
                }

                check(out.WriteIdLong(name, copy.LongValue) > 0, " Could not write elemental in carrier block");
            }
        }
    }

    check(in.SeekBlock("Objectives") == 0, " Could not find Objective Block ");
    check(out.WriteBlock("Objectives") > 0, " Could not write Objective Block ");
    check(out.WriteIdLong("TimeLeft", in.Read<int32_t>("TimeLeft").value_or(-1)) > 0,
          " Could not write TimeLeft in Objective Block ");
    uint32_t numObjectives = 0;
    check(ReadEntry(in, "NumObjectives", numObjectives), " Could not find numObjectives in Objective Block ");
    check(numObjectives < 9, " Too Many Objectives ");
    check(out.WriteIdULong("NumObjectives", numObjectives) > 0, " Could not write numObjectives in Objective Block ");
    const uint32_t numInnerSphereObjectives = in.Read<uint32_t>("NumInnerSphereObjectives").value_or(0);
    const uint32_t numClanObjectives = in.Read<uint32_t>("NumClanObjectives").value_or(0);
    // Original behaviour: NumObjectives is written a second time.
    check(out.WriteIdULong("NumObjectives", numObjectives) > 0, " Could not write numObjectives in Objective Block ");

    // Port-only (Redux HD): a co-op match's are every one the players' (a match's load reads each side's count).
    if (coop)
    {
        check(out.WriteIdULong("NumInnerSphereObjectives", numObjectives) > 0,
              " Could not write numInnerSphereObjectives in Objective Block ");
        check(out.WriteIdULong("NumClanObjectives", 0) > 0, " Could not write numClanObjectives in Objective Block ");
    }
    else if (numInnerSphereObjectives != 0 || numClanObjectives != 0)
    {
        check(out.WriteIdULong("NumInnerSphereObjectives", numInnerSphereObjectives) > 0,
              " Could not write numInnerSphereObjectives in Objective Block ");
        check(out.WriteIdULong("NumClanObjectives", numClanObjectives) > 0,
              " Could not write numClanObjectives in Objective Block ");
    }

    for (uint32_t objective = 0; objective < numObjectives; objective++)
    {
        const std::string block = std::format("Objective{}", objective);
        Assert(in.SeekBlock(block) == 0, objective, " Could not find ObjectiveNumber Block ");
        Assert(out.WriteBlock(block) > 0, objective, " Could not write ObjectiveNumber Block ");
        copy.String("Name", 0xff, " Could not find Name in Objective Block ",
                    " Could not write Name in Objective Block ");
        copy.ULong("Type", " Could not find Type in Objective Block ", " Could not write Type in Objective Block ");
        copy.Float("TimeLeft", " Could not find TimeLeft in Objective Block ",
                   " Could not write TimeLeft in Objective Block ");
        copy.ULong("Status", " Could not find Status in Objective Block", " Could not write Status in Objective Block");
        check(out.WriteIdLong("Points", in.Read<int32_t>("Points").value_or(0)) > 0,
              " Could not write Points in Objective Block");
        check(out.WriteIdFloat("Radius", in.Read<float>("Radius").value_or(0.0f)) > 0,
              " Could not write Radius in Objective Block");
    }

    check(in.SeekBlock("Teams") == 0, " Could not find Teams Block in Scenario ");
    check(out.WriteBlock("Teams") > 0, " Could not write Teams Block");
    bool alliedTeam = false;
    check(ReadEntry(in, "AlliedTeam", alliedTeam), " Could not find Allied Team flag in Scenario ");
    check(out.WriteIdBoolean("AlliedTeam", alliedTeam) > 0, " Could not write AlliedTeam Flag");
    std::array<int32_t, 12> mates{};

    // The computer's commanders' groups, with their first five members renumbered.
    // Port-only (Redux HD): in co-op under the commander the mission's moves to (MCCoopIds), each group its number.
    auto copyGroups = [&](int32_t commander, std::string_view writeMessage, std::string_view findMatesMessage,
                          std::string_view writeMatesMessage)
    {
        const int32_t outCommander = coop ? MCCoopIds::GameCommander(commander) : commander;

        for (int32_t group = 0;; group++)
        {
            const std::string block = std::format("Commander{}Group:{}", commander, group);

            if (in.SeekBlock(block) != 0)
            {
                break;
            }

            check(out.WriteBlock(std::format("Commander{}Group:{}", outCommander, group)) > 0, writeMessage);
            mates.fill(0);
            check(in.ReadArray("Mates", std::span<int32_t>(mates)).has_value(), findMatesMessage);

            for (size_t mate = 0; mate < 5; mate++)
            {
                if (mates[mate] > 0)
                {
                    mates[mate] = newPartNumber(mates[mate]);
                }
            }

            check(out.WriteIdLongArray("Mates", mates) > 0, writeMatesMessage);
        }
    };

    copyGroups(1, " could not write Commander1Groupx in Scenario File ",
               " could not find Mates in ClanTeam in Scenario File ",
               " could not write Mates in ClanTeam in Scenario File ");
    copyGroups(2, " could not write Commander2Groupx in Scenario File ",
               " could not find Mates in AlliedTeam in Scenario File ",
               " could not write Mates in AlliedTeam in Scenario File ");

    // The "Raven system": the mission's own inactive or capturable player-side parts (at most four) join the force
    // as salvage (not the player's yet) in a free lance.
    check(in.SeekBlock("Parts") == 0, " Could not find Parts Block ");
    check(ReadEntry(in, "NumParts", copy.ULongValue), "Could not read Num Parts ");
    std::array<bool, MaxRavenParts> ravenIsMech{};
    std::array<MCPartPlace, MaxRavenParts> ravenMechPlaces{};
    std::array<MCPartPlace, MaxRavenParts> ravenVehiclePlaces{};
    int32_t numRaven = 0;
    int32_t numRavenMechs = 0;
    int32_t numRavenVehicles = 0;
    auto readPlace = [&](MCPartPlace& place)
    {
        check(ReadEntry(in, "PositionX", place.X), " Could not find Raven Part Position ");
        check(ReadEntry(in, "PositionY", place.Y), " Could not find Raven Part Position ");
        check(ReadEntry(in, "Rotation", place.Rotation), " Could not find Raven Part Rotation ");
    };

    // Port-only (Redux HD; the workspace's SPEC-coop.md): none in co-op, whose mission's inactive player-side parts stay
    // the host's game's, as the mission has them, until the mission hands them over.
    const int32_t ravenScan = coop ? 0 : static_cast<int32_t>(copy.ULongValue);

    for (int32_t part = 1; part <= ravenScan; part++)
    {
        check(in.SeekBlock(std::format("Part{}", part)) == 0, " Could not locate part block");
        char teamID = 0;
        check(ReadEntry(in, "TeamId", teamID), "Could not read alignment");

        if (teamID != 0)
        {
            continue;
        }

        int32_t active = 0;
        check(ReadEntry(in, "Active", active), " Could not read Active ");

        if (active != 0 && !in.Read<bool>("Capturable").value_or(false))
        {
            continue;
        }

        // Port fix: a fifth such part was written past the tables after the assert; it is left out.
        Assert(numRaven < MaxRavenParts, static_cast<uint32_t>(numRaven + 1),
               " Too Many Inactive parts.  Only allowed 4!! ");

        if (numRaven >= MaxRavenParts)
        {
            continue;
        }

        numRaven++;
        check(ReadText(in, "ObjectProfile", 9, copy.Text), " Could not find ObjectProfile in PartNumber Block ");
        const std::string profile = copy.Text;

        if (!profile.contains('v') && !profile.contains('V'))
        {
            // A mech, with its pilot.
            readPlace(ravenMechPlaces[static_cast<size_t>(numRavenMechs)]);
            ForceMechList->AddMech(profile, false, false, true);
            std::shared_ptr<MCLogMech> mech;
            ForceMechList->GetMechInfo(0, mech);
            mech->Assigned = true;
            mech->Deployed = true;
            mech->NotMineYet = true;
            mech->ProfileName = profile.substr(0, 9);
            ravenIsMech[static_cast<size_t>(numRaven - 1)] = true;
            numRavenMechs++;
            uint32_t pilot = 0;
            check(ReadEntry(in, "Pilot", pilot), " No pilot for this part ");
            check(in.SeekBlock(std::format("Warrior{}", pilot)) == 0, " could not find pilot block for Raven System ");
            std::string pilotProfile;
            check(ReadText(in, "Profile", 0x31, pilotProfile), " could not find pilot profile for Raven System ");
            AssignedWarriorList->AddWarrior(pilotProfile, false);
            std::shared_ptr<MCLogWarrior> warrior;
            AssignedWarriorList->GetWarriorInfo(0, warrior);
            warrior->NotMineYet = true;
        }
        else
        {
            readPlace(ravenVehiclePlaces[static_cast<size_t>(numRavenVehicles)]);
            ForceVehicleList->AddVehicle(profile, false, false, true);
            std::shared_ptr<MCLogVehicle> vehicle;
            ForceVehicleList->GetVehicleInfo(0, vehicle);
            vehicle->Assigned = true;
            vehicle->Deployed = true;
            vehicle->NotMineYet = true;
            vehicle->ProfileName = profile.substr(0, 9);
            numRavenVehicles++;
        }
    }

    // The salvaged mechs take the first pilot indexes (their pilots went to the head of the list).
    // Original behaviour: the mech is looked up by its entry among the salvaged parts, not among the mechs.
    int32_t pilotIndex = numRavenMechs - 1;

    for (int32_t entry = numRaven - 1; entry >= 0; entry--)
    {
        if (ravenIsMech[static_cast<size_t>(entry)])
        {
            std::shared_ptr<MCLogMech> mech;
            ForceMechList->GetMechInfo(entry, mech);
            mech->PilotIndex = pilotIndex--;
        }
    }

    // They go in the third lance when it is empty.
    auto lanceUsed = [&](size_t lance)
    {
        int32_t sum = 0;

        for (const DeploySlot& slot : DeploySlots[lance])
        {
            sum += slot.Unit + slot.Vehicle;
        }

        return sum != -8;
    };

    const int32_t ravenLance = lanceUsed(2) ? -1 : 2;

    if (numRaven > 0)
    {
        Assert(ravenLance != -1, 0xffffffff, " No open lance for Raven System Vehicles/Mechs ");
    }

    // Port fix: with no open lance the original wrote the salvage's slots before the drop zone's.
    if (ravenLance >= 0)
    {
        int32_t mechIndex = numRaven - numRavenVehicles - 1;
        int32_t vehicleIndex = numRaven - numRavenMechs - 1;

        for (int32_t entry = numRaven - 1; entry >= 0; entry--)
        {
            DeploySlot& slot = DeploySlots[static_cast<size_t>(ravenLance)][static_cast<size_t>(entry)];

            if (!ravenIsMech[static_cast<size_t>(entry)])
            {
                slot.Vehicle = vehicleIndex--;
            }
            else
            {
                slot.Unit = mechIndex--;
            }
        }
    }

    // The warriors' and parts' counts (given the numbers past the last of each), and the mission's trains, as they are.
    auto writeCounts = [&](int32_t warriors, int32_t parts)
    {
        Assert(in.SeekBlock("Warriors") == 0, 0, " Could not find Warriors Block ");
        Assert(out.WriteBlock("Warriors") > 0, 0, " Could not write Warriors Block ");
        uint8_t captureChance = 0;
        Assert(ReadEntry(in, "CaptureChance", captureChance), 0, " Could not read captureChance in Warriors Block ");
        Assert(out.WriteIdUChar("CaptureChance", captureChance) > 0, 0,
               " Could not write captureChance in Warriors Block ");
        check(out.WriteIdULong("NumWarriors", static_cast<uint32_t>(warriors - 1)) > 0,
              " Could not write NumWarriors in Warriors Block ");

        if (ReadText(in, "BrainParameterFile", 0xff, copy.Text))
        {
            check(out.WriteIdString("BrainParameterFile", copy.Text) > 0,
                  " could not write BrainParameterFile in Warriors Block ");
        }

        check(out.WriteBlock("Parts") > 0, " Could not write Parts Block ");
        check(out.WriteIdULong("NumParts", static_cast<uint32_t>(parts - 1)) > 0,
              " Could not write NumParts in Parts Block ");
    };

    auto writeTrains = [&]
    {
        if (in.SeekBlock("Trains") == 0)
        {
            int32_t numTrains = 0;
            check(ReadEntry(in, "NumTrains", numTrains), " Could not read numTrains ");
            out.WriteBlock("Trains");
            out.WriteIdLong("NumTrains", numTrains);

            for (int32_t train = 0; train < numTrains; train++)
            {
                const std::string block = std::format("Train{}", train);
                check(in.SeekBlock(block) == 0, " could not find trainBlock ");
                int32_t numCars = 0;
                check(ReadEntry(in, "NumCars", numCars), " could not find numCars ");
                out.WriteBlock(block);
                out.WriteIdLong("NumCars", numCars);

                for (int32_t car = 0; car < numCars; car++)
                {
                    const std::string carName = std::format("Car{}", car);
                    int32_t carPart = 0;
                    check(ReadEntry(in, carName, carPart), " could not find carBlock ");
                    out.WriteIdLong(carName, carPart);
                }
            }
        }
    };

    // Port-only (Redux HD; the workspace's SPEC-coop.md): a co-op match's force is every player's drop, as a match's
    // start file has it; with the players' artillery and the mission's briefing.
    if (coop)
    {
        const MCCoopForce force = CoopForceText(firstForceWarrior - 1, firstForcePart - 1);
        check(out.WriteText(force.Text) > 0, " Could not write the players' units ");
        const MCHeldParts held =
            WriteCoopHeldParts(in, out, force.Warriors, force.Parts, coopControlType, force.HostGroups);
        writeCounts(held.Warriors + 1, held.Parts + 1);
        writeTrains();
        WriteCoopBlocks(in, out);
        in.Close();

        if (const int32_t closed = CloseStart(out, startFile); closed != 0)
        {
            return closed;
        }

        // Port-only (the r16 review): written whole, failed if a profile it names wasn't (MCCoopForce::Written).
        return force.Written ? 0 : WRITE_ERR;
    }

    // The force's pilots (vehicle crews from their profiles). The salvage went to the head of the lists, so the
    // other lances' indexes are past it.
    int32_t warriorNumber = firstForceWarrior;

    for (size_t lance = 0; lance < NumLances; lance++)
    {
        const bool raven = static_cast<int32_t>(lance) == ravenLance;

        for (const DeploySlot& deploy : DeploySlots[lance])
        {
            if (deploy.Unit < 0)
            {
                if (deploy.Vehicle < 0)
                {
                    continue;
                }

                Assert(out.WriteBlock(std::format("Warrior{}", warriorNumber++)) > 0, static_cast<uint32_t>(lance),
                       " Could not write Warrior Number Block ");
                std::shared_ptr<MCLogVehicle> vehicle;
                ForceVehicleList->GetVehicleInfo(deploy.Vehicle + (raven ? 0 : numRavenVehicles), vehicle);
                Assert(out.WriteIdString("Profile", vehicle->Crew) > 0, 0,
                       " Could not write Warrior Profile in Warrior Number Block ");
                MCFitIniFile crewFile;
                check(crewFile.Open(GamePath(WarriorPath, vehicle->Crew, ".fit")) == 0,
                      " Could not open vehicle profile");
                check(crewFile.SeekBlock("General") == 0, " Could not find General block in vehicle crew profile");
                check(ReadText(crewFile, "Brain", 0xff, copy.Text), " Could not read brain in vehicle crew profile");
                check(out.WriteIdString("Brain", copy.Text) > 0,
                      " Could not write Warrior Brain in Warrior Number Block ");
                crewFile.Close();
                continue;
            }

            Assert(out.WriteBlock(std::format("Warrior{}", warriorNumber++)) > 0, static_cast<uint32_t>(lance),
                   " Could not write Warrior Number Block ");
            const int32_t offset = raven ? 0 : numRavenMechs;
            const int32_t mech = deploy.Unit + offset;
            // The pilot's id, then the profile and brain of the pilot with that id (left as they were when none has).
            const int32_t id = AssignedWarriorList->GetID(ForceMechList->GetMechPilotIndex(mech) + offset);
            AssignedWarriorList->GetWarriorProfile(static_cast<uint32_t>(id), copy.Text);
            Assert(out.WriteIdString("Profile", copy.Text) > 0, 0,
                   " Could not write Warrior Profile in Warrior Number Block ");
            AssignedWarriorList->GetWarriorBrain(static_cast<uint32_t>(id), copy.Text);
            check(out.WriteIdString("Brain", copy.Text) > 0, " Could not write Warrior Brain in Warrior Number Block ");
            std::shared_ptr<MCLogWarrior> warrior;
            AssignedWarriorList->GetWarriorInfo(ForceMechList->GetMechPilotIndex(mech), warrior);
            out.WriteIdBoolean("NotMineYet", warrior->NotMineYet);
        }
    }

    // The force's parts: at the drop zone's slot offsets (the salvage where it stands, inactive).
    int32_t pilotNumber = 0;
    int32_t partNumber = firstForcePart;

    // The force's part placed in a drop slot (the salvage's lance counts from the head of the lists).
    auto deployedPart = [&](size_t lance, const DeploySlot& deploy) -> std::shared_ptr<MCLogPart>
    {
        const bool raven = static_cast<int32_t>(lance) == ravenLance;

        if (deploy.Unit < 0)
        {
            std::shared_ptr<MCLogVehicle> vehicle;
            ForceVehicleList->GetVehicleInfo(deploy.Vehicle + (raven ? 0 : numRavenVehicles), vehicle);
            return vehicle;
        }

        std::shared_ptr<MCLogMech> mech;
        ForceMechList->GetMechInfo(deploy.Unit + (raven ? 0 : numRavenMechs), mech);
        return mech;
    };

    for (size_t lance = 0; lance < NumLances; lance++)
    {
        for (size_t slot = 0; slot < LanceSlots; slot++)
        {
            const DeploySlot& deploy = DeploySlots[lance][slot];

            if (deploy.Unit < 0 && deploy.Vehicle < 0)
            {
                continue;
            }

            check(out.WriteBlock(std::format("Part{}", partNumber)) > 0, " Could not write PartNumber Block ");
            check(out.WriteIdULong("ControlType", 2) > 0, " Could not write ControlType in PartNumber Block ");
            std::shared_ptr<MCLogPart> part = deployedPart(lance, deploy);
            Assert(part != nullptr, 0,
                   deploy.Unit < 0 ? " Could not get vehicle pointer " : " Could not get mech pointer ");
            check(out.WriteIdULong("ControlDataType", deploy.Unit < 0 ? 2 : 1) > 0,
                  " Could not write ControlDataType in PartNumber Block ");
            // The part remembers its number (for the team's Mates below).
            part->PartNumber = partNumber++;
            check(out.WriteIdULong("ObjectNumber", part->Chassis) > 0,
                  " Could not write ObjectNumber in PartNumber Block ");
            check(out.WriteIdString("ObjectProfile", part->ProfileName) > 0,
                  " Could not write ObjectProfile in PartNumber Block ");
            check(out.WriteIdChar("TeamId", 0) > 0, " Could not write TeamId in PartNumber Block ");
            check(out.WriteIdChar("CommanderId", 0) > 0, " Could not write CommanderId in PartNumber Block ");
            check(out.WriteIdULong("Pilot", static_cast<uint32_t>(pilotNumber + firstForceWarrior)) > 0,
                  " Could not write Pilot in PartNumber Block ");
            const bool raven = static_cast<int32_t>(lance) == ravenLance;
            MCPartPlace place;

            if (raven)
            {
                place = deploy.Unit < 0 ? ravenVehiclePlaces[static_cast<size_t>(deploy.Vehicle)]
                                        : ravenMechPlaces[static_cast<size_t>(deploy.Unit)];
            }
            else
            {
                const DeploySlotInfo& info = DeploySlotPlacements[lance][slot];
                place = {info.OffsetX + DropZonePositions[lance].X, info.OffsetY + DropZonePositions[lance].Y,
                         info.Rotation};
            }

            check(out.WriteIdFloat("PositionX", place.X) > 0, " Could not write PositionX in PartNumber Block ");
            check(out.WriteIdFloat("PositionY", place.Y) > 0, " Could not write PositionY in PartNumber Block ");
            check(out.WriteIdFloat("PositionZ", -1.0f) > 0, " Could not write PositionZ in PartNumber Block ");
            check(out.WriteIdFloat("Rotation", place.Rotation) > 0, " Could not write Rotation in PartNumber Block ");
            check(out.WriteIdULong("Gesture", 2) > 0, " Could not write Gesture in PartNumber Block ");
            check(out.WriteIdFloat("Velocity", 0.0f) > 0, " Could not write Velocity in PartNumber Block ");
            check(out.WriteIdLong("Active", raven ? 0 : 1) > 0, " Could not write Active Flag in PartNumber Block ");
            check(out.WriteIdLong("Exists", 1) > 0, " Could not write Exists Flag in PartNumber Block ");
            check(out.WriteIdChar("MyIcon", 0) > 0, " Could not write MyIcon in PartNumber Block ");
            pilotNumber++;
        }
    }

    writeCounts(warriorNumber, partNumber);

    // The player's commander groups: one per lance in use, from the first one.
    size_t firstLance = 0;

    while (firstLance < NumLances && !lanceUsed(firstLance))
    {
        firstLance++;
    }

    Assert(firstLance < NumLances, static_cast<uint32_t>(firstLance), " No Assigned Mechs for this Mission ");
    int32_t groupNumber = 0;

    for (size_t lance = firstLance; lance < NumLances; lance++)
    {
        if (!lanceUsed(lance))
        {
            continue;
        }

        Assert(out.WriteBlock(std::format("Commander0Group:{}", groupNumber)) > 0, static_cast<uint32_t>(lance),
               " could not write Commander0Groupx Team Block ");
        mates.fill(0);
        size_t numMates = 0;

        for (const DeploySlot& deploy : DeploySlots[lance])
        {
            if (deploy.Unit < 0 && deploy.Vehicle < 0)
            {
                continue;
            }

            if (const std::shared_ptr<MCLogPart> part = deployedPart(lance, deploy); part != nullptr)
            {
                mates[numMates++] = part->PartNumber;
            }
        }

        check(out.WriteIdLongArray("Mates", mates) > 0, " could not write Mates in Inner Sphere Team Block ");
        groupNumber++;
    }

    writeTrains();
    in.Close();

    if (const int32_t closed = CloseStart(out, startFile); closed != 0)
    {
        return closed;
    }

    // And the logistics state the mission reads back: start<n>.fit for the next mission. Port-only (Redux HD 0.9.1): one
    // not written is said (the original asserted, and went on).
    result = MCMissionLogisticsBridge::LogisticsStartingFitWriter(
        std::format("{}{}", CampaignStateFile, CurrentMission + 1), false);

    if (result != 0)
    {
        SDL_Log("Logistics: the campaign's state for after the mission can't be written (%d)", result);
    }

    return result;
}
