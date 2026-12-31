#include "stdafx.h"
#include "BusyBattle.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "MCTestFans.h"
#include "MCTestMenus.h"
#include "MCTestArchive.h"
#include "NamedBuilding.h"
#include "RemadeScreens.h"
#include "SavedPlay.h"
#include "lib/MCPacketFile.h"
#include "ai/MCTacticalOrder.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "camera/MCCamera.h"
#include "camera/MCCameraList.h"
#include "fakes/MCMemoryFileSource.h"
#include "gui/MCGuiSmackerWindow.h"
#include "gui/MCScreenChange.h"
#include "lib/MCFile.h"
#include "lib/MCFirstUse.h"
#include "lib/MCFitIniFile.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCCampaignsMenu.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCBriefingText.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCLogisticsTabs.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCMissionNames.h"
#include "logistics/MCMods.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCSaves.h"
#include "logistics/MCSavesMenu.h"
#include "logistics/MCSoloMenu.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCPurVehicleList.h"
#include "logistics/MCRegistrySettings.h"
#include "main/MCArtModes.h"
#include "main/MCFanCampaign.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCGameStrings.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "main/MCMissionGlobals.h"
#include "main/MCSystemConfig.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCPrefs.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "network/MCGameDataHash.h"
#include "object/MCBattleMech.h"
#include "object/MCForces.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCTeam.h"
#include "object/MCObjectType.h"
#include "network/MCRoomEnd.h"
#include "platform/MCFileSystem.h"
#include "save/MCMissionLaunch.h"
#include "platform/MCFrameLog.h"
#include "platform/MCMemoryLedger.h"
#include "platform/MCMemoryRoom.h"
#include "sound/MCSoundSystem.h"
#include "gui/MCGuiGlobals.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCHoldLists.h"
#include "sprite/MCOpeningLists.h"
#include "sprite/MCMechActor.h"
#include "sprite/MCSpriteTree.h"
#include "sprite/MCSceneLights.h"
#include "platform/MCRenderer.h"
#include "platform/MCUploadSlots.h"
#include "platform/MCInput.h"
#include "platform/MCDisplay.h"

#include <nlohmann/json.hpp>

#include <fstream>
#include <thread>

// The menus, the briefing screen and the mission/logistics bridge (P3-log-3): the registry version, the starting
// fit's components, a pilot's profile, the temp folder's clean-up, the menus' screens and states, the drop slots'
// tonnage limit and the operation movie's start delay.

using namespace MCScreenInput;

TEST_CASE("logistics: the stored version matches the build on its first 13 characters and a dot")
{
    constexpr std::string_view build = "MCX v1.8 1234";
    REQUIRE_EQ(build.size(), size_t{13});
    CHECK(RegistryVersionMatches("MCX v1.8 1234.", build));
    // What follows the dot doesn't matter; the build string past 13 characters neither.
    CHECK(RegistryVersionMatches("MCX v1.8 1234.5", build));
    CHECK(RegistryVersionMatches("MCX v1.8 1234.", "MCX v1.8 1234 extra"));
    // No dot, another character there, another build.
    CHECK(!RegistryVersionMatches("MCX v1.8 1234", build));
    CHECK(!RegistryVersionMatches("MCX v1.8 1234-", build));
    CHECK(!RegistryVersionMatches("MCX v1.8 1235.", build));
    CHECK(!RegistryVersionMatches("", build));
    // A build string shorter than 13 characters never matches: the stored one has the dot where the build ended.
    CHECK(!RegistryVersionMatches("MCX v1.8 1.", "MCX v1.8 1"));
    CHECK(!RegistryVersionMatches("MCX v1.8 1", "MCX v1.8 1"));
}

TEST_CASE("logistics: a starting fit counts 50 components, each once, each with its comment")
{
    CHECK_EQ(FitComponents.size(), size_t{50});
    std::set<uint8_t> ids;

    for (const MCFitComponent& component : FitComponents)
    {
        MCTest::Scope scope(std::string(component.Comment));
        CHECK(component.Comment.starts_with("// "));
        CHECK(ids.insert(component.Id).second);
    }

    // The first and the last of the file format's blocks.
    CHECK_EQ(FitComponents.front().Id, uint8_t{0x90});
    CHECK_EQ(FitComponents.back().Id, uint8_t{0xa1});
}

namespace
{
    /// <summary>A test context whose files are in memory (writes land in its scratch folder).</summary>
    struct MemoryFiles
    {
        MemoryFiles() : Files(Scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>())) {}

        MCTestContextScope Scope;
        MCMemoryFileSource& Files;
    };

    /// <summary>Entry <paramref name="name"/> of block <paramref name="block"/> of <paramref name="file"/>.</summary>
    template <MCFitValue T> T Entry(MCFitIniFile& file, std::string_view block, std::string_view name)
    {
        REQUIRE_EQ(file.SeekBlock(block), 0);
        const MCFitResult<T> value = file.Read<T>(name);
        REQUIRE(value.has_value());
        return *value;
    }
}

TEST_CASE("logistics: a pilot's profile from logistics holds its traits, skills and wounds")
{
    MemoryFiles memory;
    std::string name = "Jane Doe";
    std::string callsign = "Ghost";
    std::string picture = "pilot05.tga";
    std::string video = "video5";
    std::string audio = "audio5";
    std::string brain = "pbrain";
    MCLogWarrior warrior;
    warrior.Name = name;
    warrior.Callsign = callsign;
    warrior.Picture = picture;
    warrior.PilotVideo = video;
    warrior.PilotAudio = audio;
    warrior.Brain = brain;
    warrior.PaintScheme = 3;
    warrior.NameIndex = 7;
    warrior.DescIndex = 9;
    warrior.Assigned = true;
    warrior.Personality = {0x0a, 0x14, 0x1e, 0x28};
    warrior.Skills = {0x32, 0x33, 0x34, 0x35};
    warrior.OriginalSkills = {0x28, 0x29, 0x2a, 0x2b};
    warrior.StartingSkills = {0x2d, 0x2e, 0x2f, 0x30};
    warrior.SkillPoints[2] = 1.5f;
    warrior.Wounds = 2.0f;
    // A longer name was there: the profile's name replaces it.
    warrior.FileName = "oldprofile1";

    REQUIRE_EQ(MCMissionLogisticsBridge::LogisticsWarriorProfileWriter("tpak3", warrior), 0);
    CHECK_EQ(warrior.FileName, std::string("tpak3"));

    MCFitIniFile file;
    REQUIRE_EQ(file.Open(GamePath(SaveTempPath, "tpak3", ".fit")), 0);
    CHECK_EQ(Entry<std::string>(file, "General", "Name"), name);
    CHECK_EQ(Entry<std::string>(file, "General", "Callsign"), callsign);
    CHECK_EQ(Entry<std::string>(file, "General", "Picture"), picture);
    CHECK_EQ(Entry<std::string>(file, "General", "Brain"), brain);
    CHECK_EQ(Entry<int32_t>(file, "General", "paintScheme"), 3);
    CHECK_EQ(Entry<int32_t>(file, "General", "NameIndex"), 7);
    CHECK_EQ(Entry<int32_t>(file, "General", "DescIndex"), 9);
    CHECK(Entry<bool>(file, "General", "Assigned"));
    CHECK(!Entry<bool>(file, "General", "NotMineYet"));
    CHECK_EQ(Entry<char>(file, "PersonalityTraits", "Professionalism"), char{0x0a});
    CHECK_EQ(Entry<char>(file, "PersonalityTraits", "Courage"), char{0x28});
    CHECK_EQ(Entry<char>(file, "Skills", "Piloting"), char{0x32});
    CHECK_EQ(Entry<char>(file, "Skills", "Gunnery"), char{0x35});
    CHECK_EQ(Entry<char>(file, "OriginalSkills", "Jumping"), char{0x29});
    // "LatestSkills" are the skills the pilot started the mission with.
    CHECK_EQ(Entry<char>(file, "LatestSkills", "Sensors"), char{0x2f});
    CHECK_EQ(Entry<float>(file, "SkillPoints", "Sensors"), 1.5f);
    CHECK_EQ(Entry<char>(file, "Status", "Wounds"), char{2});
}

TEST_CASE("logistics: the temp folder's FIT files are deleted, nothing else")
{
    MemoryFiles memory;
    const std::string folder = SaveTempPath;
    memory.Files.AddUserFile(folder + "tpak0.fit", std::vector<uint8_t>{'a'});
    memory.Files.AddUserFile(folder + "bridge.fit", std::vector<uint8_t>{'b'});
    memory.Files.AddUserFile(folder + "keep.pak", std::vector<uint8_t>{'c'});
    memory.Files.AddUserFile("data\\save\\other.fit", std::vector<uint8_t>{'d'});
    DestroyAllFitFiles(folder);
    CHECK(!MCFileSystem::Exists(folder + "tpak0.fit"));
    CHECK(!MCFileSystem::Exists(folder + "bridge.fit"));
    CHECK(MCFileSystem::Exists(folder + "keep.pak"));
    CHECK(MCFileSystem::Exists("data\\save\\other.fit"));
}

namespace
{
    /// <summary>Runs the logistics screens for two seconds: a screen change or a dialog settles.</summary>
    void Settle()
    {
        for (int32_t frame = 0; frame < 30; frame++)
        {
            MCTestGame::RunFrame(1.0f / 15.0f);
        }
    }
}

namespace
{
    /// <summary>A unit's part type: a mech's.</summary>
    constexpr int32_t MechPartType = 1;

    /// <summary>The remade campaign screen on BRIEFING.</summary>
    MCCampaignScreen& ShowDeploy()
    {
        return MCRemadeTest::CampaignScreen(MCCampaignScreen::MCTab::Briefing);
    }

    /// <summary>BRIEFING's left drag of drop slot <paramref name="slot"/>'s card back onto READY AREA.</summary>
    void CarryOut(MCCampaignScreen& screen, size_t slot)
    {
        screen.PickUpSlot(slot, false);
        REQUIRE(screen.Carried() != nullptr);
        screen.HoldOver(std::nullopt);
        screen.PutDown();
        MCTestGame::RunFrame(MCRemadeTest::FrameSeconds);
    }

    /// <summary>
    /// On BRIEFING, READY AREA's first unit (a mech) carried into the first drop slot, the drop's limit made its tons more.
    /// </summary>
    std::shared_ptr<MCLogMech> DeployFirstReady(MCCampaignScreen& screen)
    {
        const std::vector<std::shared_ptr<MCLogPart>> ready = MCDeploy::ReadyUnits();
        REQUIRE(!ready.empty());
        REQUIRE_EQ(ready.front()->PartType, MechPartType);
        const std::shared_ptr<MCLogMech> mech = std::static_pointer_cast<MCLogMech>(ready.front());
        MaxDeployTonnage = CurDeployTonnage + static_cast<int32_t>(mech->CurTonnage);
        MCRemadeTest::CarryInto(screen, *mech, 0);
        REQUIRE(MCDeploy::SlotUnit(0) == mech);
        return mech;
    }

    /// <summary>BRIEFING's BEGIN MISSION, then frames until the scenario is up; whether it is.</summary>
    bool BeginMission(MCCampaignScreen& screen)
    {
        constexpr int32_t mostFrames = 300;
        REQUIRE(MCRemadeTest::Press(screen, "begin"));
        const auto playing = [] { return Scenario() != nullptr && Mission()->State == MCMissionState::Scenario; };

        for (int32_t frame = 0; frame < mostFrames && !playing(); frame++)
        {
            MCTestGame::RunFrame(MCRemadeTest::FrameSeconds);
        }

        return playing();
    }
}

namespace
{
    /// <summary>
    /// Writes the HD pack's archive of <paramref name="folder"/> in <paramref name="pack"/>: a numbered frame of each of
    /// <paramref name="frameBytes"/>' sizes, its bytes its number.
    /// </summary>
    /// <returns>The bytes it stores, all of which the hold keeps.</returns>
    size_t WriteFramesArchive(const std::filesystem::path& pack, const std::filesystem::path& folder,
                              std::span<const size_t> frameBytes)
    {
        std::vector<MCTestArchive::ArchiveEntry> entries;
        size_t stored = 0;

        for (size_t frame = 0; frame < frameBytes.size(); frame++)
        {
            entries.push_back(
                MCTestArchive::Raw(std::format("{}.hdf", frame),
                                   std::vector<uint8_t>(frameBytes[frame], static_cast<uint8_t>(frame + 1))));
            stored += frameBytes[frame];
        }

        const std::filesystem::path file = std::filesystem::path(pack / folder).concat(".hda");
        std::filesystem::create_directories(file.parent_path());
        MCTestArchive::WriteBytes(file, MCTestArchive::BuildArchive(entries));
        return stored;
    }
}

/// <summary>
/// Port-only (SPEC-memory.md's "From the briefing"): a mech put in the lance on BRIEFING, in an empty slot or dropped on
/// another's, has its HD art read from then on, behind the screen, and held for the mission
/// (MCHdArt::HoldMechAhead); taken out before those reads are made, they're still made, and it stays held.
/// </summary>
TEST_CASE_ISOLATED("game: a mech put in the lance at the briefing is held from then, and stays held when taken out")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCScratchFolder pack("mc_briefing_tests", "lance-hold");
    MCTestGame::BootOptions.Started = [folder = pack.Path()]
    {
        GHdArt = 1;
        MCHdArt::ReaderSettings settings = MCHdArt::GetReaderSettings();
        settings.Hold = true;
        MCHdArt::SetReaderSettings(settings);
        MCHdArt::SetPackFolder(folder);
    };

    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    NewCampaign();
    MCCampaignScreen& screen = ShowDeploy();
    const std::string mission = Mission()->Scenarios.at(static_cast<size_t>(Mission()->CurrentScenario));
    REQUIRE(MCHdArt::HoldsFor(mission));

    // Two mechs from READY AREA, standing in for mechs of chassis the mission doesn't list (one bought at the store):
    // mission 1's own force is in the mission's list, read from the briefing's start.
    const std::vector<std::shared_ptr<MCLogPart>> ready = MCDeploy::ReadyUnits();
    REQUIRE(!ready.empty());
    REQUIRE_EQ(ready.front()->PartType, MechPartType);
    const std::shared_ptr<MCLogMech> first = std::static_pointer_cast<MCLogMech>(ready.front());
    const auto other = std::ranges::find_if(ready, [&first](const auto& unit)
                                            { return unit->PartType == MechPartType && unit != first; });
    REQUIRE(other != ready.end());
    const std::shared_ptr<MCLogMech> second = std::static_pointer_cast<MCLogMech>(*other);

    // Two chassis with a folder each of their own (in neither the mission's list nor the other's), and in the pack an
    // archive for each of those folders: every mech chassis in the object file, its folders worked out as a picked
    // mech's are (MechTreeFolders).
    std::map<uint32_t, std::vector<std::filesystem::path>> chassisFolders;
    MCPacketFile objects;
    REQUIRE_EQ(objects.Open(GamePath(ObjectPath, ObjectPakName)), 0);

    for (int32_t number = 1; number < objects.GetNumPackets(); ++number)
    {
        if (std::vector<std::filesystem::path> folders = MechTreeFolders(static_cast<uint32_t>(number));
            !folders.empty())
        {
            chassisFolders.emplace(static_cast<uint32_t>(number), std::move(folders));
        }
    }

    const std::vector<std::filesystem::path> missionFolders = MCHdArt::BriefingFolders(mission);
    const auto ownFolder = [&](uint32_t chassis, uint32_t otherChassis)
    {
        const std::vector<std::filesystem::path>& folders = chassisFolders.at(chassis);
        const std::vector<std::filesystem::path>& others = chassisFolders.at(otherChassis);
        const auto found = std::ranges::find_if(
            folders, [&](const std::filesystem::path& folder)
            { return !std::ranges::contains(missionFolders, folder) && !std::ranges::contains(others, folder); });
        return found != folders.end() ? *found : std::filesystem::path();
    };

    std::filesystem::path firstFolder;
    std::filesystem::path secondFolder;

    for (const uint32_t a : std::views::keys(chassisFolders))
    {
        for (const uint32_t b : std::views::keys(chassisFolders))
        {
            if (firstFolder.empty() && a != b && !ownFolder(a, b).empty() && !ownFolder(b, a).empty())
            {
                first->Chassis = a;
                first->HdFolders = chassisFolders.at(a);
                second->Chassis = b;
                second->HdFolders = chassisFolders.at(b);
                firstFolder = ownFolder(a, b);
                secondFolder = ownFolder(b, a);
            }
        }
    }

    REQUIRE(!firstFolder.empty());
    constexpr std::array<size_t, 3> FirstFrameBytes{3000, 5000, 7000};
    constexpr std::array<size_t, 2> SecondFrameBytes{4000, 6000};
    const size_t stored = WriteFramesArchive(pack.Path(), firstFolder, FirstFrameBytes) +
                          WriteFramesArchive(pack.Path(), secondFolder, SecondFrameBytes);
    MCHdArt::WaitForHold();
    const size_t before = MCHdArt::HeldBytes();

    // With the readers paused (nothing read meanwhile): the first in an empty slot, the second dropped on it (the first
    // out), then the second taken out.
    MCHdArt::HoldReads(true);
    MaxDeployTonnage = CurDeployTonnage + static_cast<int32_t>(first->CurTonnage + second->CurTonnage);
    MCRemadeTest::CarryInto(screen, *first, 0);
    REQUIRE(first->Deployed != 0);
    MCRemadeTest::CarryInto(screen, *second, 0);
    REQUIRE(second->Deployed != 0);
    REQUIRE(first->Deployed == 0);
    CarryOut(screen, 0);
    REQUIRE(second->Deployed == 0);
    CHECK_EQ(MCHdArt::HeldBytes(), before);

    // Let go: the reads both placings asked for are made, and what they read stays held.
    MCHdArt::HoldReads(false);
    MCHdArt::WaitForHold();
    CHECK_EQ(MCHdArt::HeldBytes(), before + stored);
    Settle();
    CHECK_EQ(MCHdArt::HeldBytes(), before + stored);
    CHECK(MCHdArt::HoldsFor(mission));
}

/// <summary>
/// Port-only (SPEC-memory.md's "From the briefing"): every mission of the game's two campaigns has its row in both lists
/// the program carries, what its load holds and what its opening draws first (the expansion's last had neither, its HD
/// art all read under the loading bar).
/// </summary>
TEST_CASE_ISOLATED("game: every mission of the two campaigns is in the program's hold and opening lists")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // Booted first: the campaigns' files lie in the game's archives.
    REQUIRE(MCTestGame::StartLogistics());
    std::string missing;

    for (const MCSaves::MCCampaign campaign : {MCSaves::MCCampaign::Original, MCSaves::MCCampaign::Expansion})
    {
        const std::expected<MCMissionLists, int32_t> lists =
            MCMission::ReadCampaignLists(MCSaves::MasterFileOf(campaign));
        REQUIRE(lists.has_value());
        const std::span<const std::string> played =
            MCFanCampaign::PlayedScenarios(lists->Scenarios, lists->LastScenario);
        REQUIRE(!played.empty());

        for (const std::string& scenario : played)
        {
            const auto lacks = [&scenario](const auto& missions)
            {
                return std::ranges::none_of(missions,
                                            [&](const auto& listed) { return MCIEquals(listed.Name, scenario); });
            };

            if (lacks(MCHoldLists::Missions))
            {
                missing += std::format("{} (hold) ", scenario);
            }

            if (lacks(MCOpeningLists::Missions))
            {
                missing += std::format("{} (opening) ", scenario);
            }
        }
    }

    CHECK_EQ(missing, std::string());
}

/// <summary>
/// Port-only (SPEC-memory.md's manifest: the players' part, worked out as each mech is picked): a mech's HD folders
/// worked out from its chassis with no mission loaded (MechTreeFolders, as a mech joining the force has them) are
/// those its mission's load draws it from, for every mech in the campaign's first mission, player's and enemy's; and
/// every stock mission names the sprite file the work-out reads (MechSpriteFile).
/// </summary>
TEST_CASE_ISOLATED("game: a picked mech's HD folders are worked out as its mission's load draws it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // Booted first: the missions' files lie in the game's archives.
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());

    for (const MCHoldLists::Mission& listed : MCHoldLists::Missions)
    {
        MCTest::Scope scope{std::string(listed.Name)};
        MCFitIniFile file;
        REQUIRE_EQ(file.Open(GamePath(MissionPath, listed.Name, ".fit")), 0);
        REQUIRE_EQ(file.SeekBlock("SpriteSystem"), 0);
        CHECK(MCIEquals(file.Read<std::string>("SpriteFileName").value_or(""), MechSpriteFile));
    }

    const std::shared_ptr<MCSpriteManager> sprites = SpriteManager();
    REQUIRE(sprites != nullptr);
    size_t mechs = 0;

    for (const MCPart& part : Scenario()->Parts)
    {
        const auto object = std::dynamic_pointer_cast<MCGameObject>(part.Object.lock());

        if (object == nullptr || object->ObjectClass != MCObjectClass::BattleMech)
        {
            continue;
        }

        const auto actor = std::static_pointer_cast<MCMechActor>(object->GetAppearance());
        const auto tree = std::static_pointer_cast<MCSpriteTree>(actor->GetAppearanceType());
        REQUIRE(tree != nullptr);
        const uint32_t chassis = static_cast<uint32_t>(object->GetObjectType()->ObjTypeNum);
        MCTest::Scope scope{std::format("chassis {}", chassis)};
        std::vector<std::filesystem::path> drawn = tree->HdFolders(sprites->Uses90PixelParts());

        for (std::filesystem::path& folder : drawn)
        {
            folder /= "0";
        }

        CHECK(MechTreeFolders(chassis) == drawn);
        ++mechs;
    }

    CHECK(mechs > 1);
}

namespace
{
    /// <summary>The most frames a mission ended at once takes to bring its results up.</summary>
    constexpr int32_t MostFramesToResults = 300;

    /// <summary>The game to boot with HD art on from <paramref name="folder"/>, its missions' art held.</summary>
    void HoldHdFrom(const std::filesystem::path& folder)
    {
        MCTestGame::BootOptions.Started = [folder]
        {
            GHdArt = 1;
            MCHdArt::ReaderSettings settings = MCHdArt::GetReaderSettings();
            settings.Hold = true;
            MCHdArt::SetReaderSettings(settings);
            MCHdArt::SetPackFolder(folder);
        };
    }

    /// <summary>
    /// The campaign's first mission started (MCTestGame::StartCampaignMission), ended as <paramref name="result"/> (as a
    /// quick-start mission's when <paramref name="solo"/>), and its results closed: the way back done.
    /// </summary>
    void PlayToResultsAndBack(uint32_t result, bool solo);

    /// <summary>
    /// The mission playing ended as <paramref name="result"/> (as a quick-start mission's when <paramref name="solo"/>):
    /// its results up.
    /// </summary>
    void EndToResults(uint32_t result, bool solo)
    {
        Solo = solo;
        ScenarioResult = result;
        Mission()->EndScenarioRequested = -1;

        for (int32_t frame = 0; frame < MostFramesToResults && Mission()->State != MCMissionState::Results; frame++)
        {
            MCTestGame::RunFrame(1.0f / 15.0f);
        }

        REQUIRE(Mission()->State == MCMissionState::Results);
    }

    /// <summary><see cref="EndToResults"/>, and the results closed: the way back done.</summary>
    void EndToResultsAndBack(uint32_t result, bool solo)
    {
        EndToResults(result, solo);
        Mission()->CloseResultsScreen();
        Settle();
    }

    void PlayToResultsAndBack(uint32_t result, bool solo)
    {
        REQUIRE(MCTestGame::StartCampaignMission());
        EndToResultsAndBack(result, solo);
    }
}

/// <summary>
/// Port-only (F066; SPEC-memory.md's "Between missions"): a mission lost and replayed counts its lance's HD art for the
/// play to come alone: the last play's mechs come off as it ends, and the lance is placed again as the briefing puts the
/// lost drop back (CHANGE FORCE) or by RETRY (each replay counted it once more, so its art never left the mission's
/// size on the GPU).
/// </summary>
TEST_CASE_ISOLATED("game: a mission lost and replayed counts its lance's HD art once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCScratchFolder pack("mc_briefing_tests", "replayed-lance");
    HoldHdFrom(pack.Path());
    REQUIRE(MCTestGame::StartLogistics());
    constexpr uint32_t Lost = 0;

    // The briefing's first ready mech placed in the first slot: the folders placed then.
    const auto place = []
    {
        const std::vector<std::shared_ptr<MCLogPart>> ready = MCDeploy::ReadyUnits();
        REQUIRE(!ready.empty());
        REQUIRE_EQ(ready.front()->PartType, MechPartType);
        REQUIRE(MCDeploy::Lift(*ready.front()) == MCDeploy::MCRefusal::None);
        REQUIRE(MCDeploy::Place(*ready.front(), 0) == MCDeploy::MCRefusal::None);
        return MCHdArt::MechFoldersPlaced();
    };

    REQUIRE(MCTestGame::StartCampaignMission());
    EndToResultsAndBack(Lost, false);
    const std::string& mission = Mission()->Scenarios.front();
    CHECK(MCHdArt::HoldsFor(mission));
    const size_t lance = place();
    REQUIRE(lance > 0);

    Mission()->RequestScenario(mission);
    REQUIRE(MCTestGame::CampaignScenarioStarts());
    CHECK_EQ(MCHdArt::MechFoldersPlaced(), lance);
    EndToResultsAndBack(Lost, false);
    CHECK(MCHdArt::HoldsFor(mission));
    CHECK_EQ(MCHdArt::MechFoldersPlaced(), lance);

    // RETRY puts the same force back itself.
    Mission()->RequestScenario(mission);
    REQUIRE(MCTestGame::CampaignScenarioStarts());
    EndToResults(Lost, false);
    Settle();
    REQUIRE(Mission()->CanRetry());
    Mission()->Retry();
    REQUIRE(MCTestGame::CampaignScenarioStarts());
    CHECK(MCHdArt::HoldsFor(mission));
    CHECK_EQ(MCHdArt::MechFoldersPlaced(), lance);
}

/// <summary>
/// Port-only (SPEC-memory.md's "Between missions"): a mission's held art is kept past its end only where a mission plays
/// next. A campaign mission's win holds the next one from its results' close, a loss keeps its own; a won quick-start
/// mission, back to SOLO MISSIONS, lets go of it, as a match does unless its rematch follows.
/// </summary>
TEST_CASE_ISOLATED("game: the hold is kept past a mission's end only where a mission plays next")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCScratchFolder pack("mc_briefing_tests", "between-missions");
    HoldHdFrom(pack.Path());
    REQUIRE(MCTestGame::StartLogistics());
    constexpr uint32_t Lost = 0;
    constexpr uint32_t Won = 4;

    REQUIRE(MCTestGame::StartCampaignMission());

    // What the way back keeps, by where it goes: a loss replays the mission; a quick-start win goes to SOLO
    // MISSIONS; a match keeps it for its rematch alone. (Asked in the mission: once it has ended, its way on is taken.)
    const auto keeps = [](uint32_t result, bool solo)
    {
        const uint32_t wasResult = ScenarioResult;
        const bool wasSolo = Solo;
        ScenarioResult = result;
        Solo = solo;
        const bool kept = Mission()->KeepsHoldPastEnd();
        ScenarioResult = wasResult;
        Solo = wasSolo;
        return kept;
    };

    CHECK(keeps(Lost, false));
    CHECK(keeps(Won, false));
    CHECK(!keeps(Won, true));
    MCGameContext::Current().SetMultiPlayer(std::make_shared<MCMultiPlayer>());
    CHECK(!MCRoomEnd::RematchAfterMatch());
    CHECK(!keeps(Won, false));
    MCGameContext::Current().SetMultiPlayer(nullptr);

    // The campaign's win: its next mission held from the results' close, its own let go of.
    EndToResultsAndBack(Won, false);
    const std::vector<std::string>& missions = Mission()->Scenarios;
    REQUIRE(missions.size() > 1);
    CHECK(MCHdArt::HoldsFor(missions[1]));
    CHECK(!MCHdArt::HoldsFor(missions[0]));

    // A quick-start mission won: SOLO MISSIONS (stage 2's landing; a screen of its own over the main menu since 6 Dec),
    // and nothing held.
    PlayToResultsAndBack(Won, true);
    CHECK(MCMenuScreens::Top() == MCMenuScreens::Main());
    CHECK(MCTestGuest::OnSolo());
    CHECK(!MCHdArt::HoldsFor(missions[0]));
    CHECK(!MCHdArt::HoldsFor(missions[1]));
    CHECK_EQ(MCHdArt::HeldBytes(), 0u);
}

/// <summary>
/// Port-only (SPEC-menus.md's stage 2: the menus' data outlives a mission): the mission keeps the logistics' art while it
/// plays, and the way back takes it instead of loading it again; art loaded from other files (the game's files switched
/// meanwhile) is loaded again.
/// </summary>
TEST_CASE_ISOLATED("game: the way back from a mission takes the menus' art kept across it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    constexpr uint32_t Won = 4;
    const std::span<const uint8_t> shapes = GlobalLog()->MechIconShapes[0].Bytes();
    REQUIRE(!shapes.empty());

    REQUIRE(MCTestGame::StartCampaignMission());
    REQUIRE(Mission()->KeptLogisticsArt != nullptr);
    CHECK(Mission()->KeptLogisticsArt->Files.MechIconShapes[0].Bytes().data() == shapes.data());
    EndToResultsAndBack(Won, false);
    CHECK(Mission()->KeptLogisticsArt == nullptr);
    CHECK(GlobalLog()->MechIconShapes[0].Bytes().data() == shapes.data());

    // Kept from other files: loaded again (the old shapes, still held here, aren't the new ones).
    REQUIRE(MCTestGame::StartCampaignMission());
    const std::shared_ptr<MCLogisticsArt> kept = Mission()->KeptLogisticsArt;
    REQUIRE(kept != nullptr);
    kept->Key.Switches++;
    const std::span<const uint8_t> keptShapes = kept->Files.MechIconShapes[0].Bytes();
    EndToResultsAndBack(Won, false);
    REQUIRE(!GlobalLog()->MechIconShapes[0].Bytes().empty());
    CHECK(GlobalLog()->MechIconShapes[0].Bytes().data() != keptShapes.data());
}

/// <summary>
/// A unit in a drop slot taken out of the force on another screen, then sold, is gone when the briefing screen shows
/// again: its slot shows empty (release 8 kept the slot's block of the unit that no longer was, and drew it).
/// </summary>
TEST_CASE_ISOLATED("game: a deployed unit sold on another screen leaves its drop slot empty")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    NewCampaign();
    MCCampaignScreen& screen = ShowDeploy();
    std::weak_ptr<MCLogMech> sold = DeployFirstReady(screen);
    REQUIRE(!sold.expired());

    // On the 'MECH BAY the mech dragged out of the force (off its drop slot) into the INVENTORY; on PURCHASING sold
    // from there, dragged onto the store (gone).
    MCLogisticsTabs& tabs = screen.Logistics();
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(MCRemadeTest::FrameSeconds);
    const auto cardOf =
        [&tabs, &sold](MCLogisticsTabs::MCPlace place, const std::vector<MCCampaignScreen::MCCard>& cards)
    {
        size_t card = 0;

        while (card < cards.size() && tabs.UnitAt(place, card) != sold.lock())
        {
            card++;
        }

        REQUIRE(card < cards.size());
        return card;
    };

    tabs.Drop(MCLogisticsTabs::MCPlace::Force, cardOf(MCLogisticsTabs::MCPlace::Force, tabs.ForceCards()),
              MCLogisticsTabs::MCPlace::Stored);
    MCTestGame::RunFrame(MCRemadeTest::FrameSeconds);
    CHECK(MCDeploy::SlotUnit(0) == nullptr);
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    MCTestGame::RunFrame(MCRemadeTest::FrameSeconds);
    tabs.Drop(MCLogisticsTabs::MCPlace::Stored, cardOf(MCLogisticsTabs::MCPlace::Stored, tabs.StoredCards()),
              MCLogisticsTabs::MCPlace::Store);
    REQUIRE(tabs.DealOpen());
    tabs.DealConfirm();
    MCTestGame::RunFrame(MCRemadeTest::FrameSeconds);
    // Owned no more: in neither the force nor the INVENTORY.
    const auto owned = [&sold](const MCLogMechList& list) { return std::ranges::contains(list.Mechs, sold.lock()); };
    REQUIRE(!owned(*GlobalLog()->ForceMechList));
    REQUIRE(!owned(*GlobalLog()->MechList));

    // Back to BRIEFING: shown with the slot empty.
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(MCRemadeTest::FrameSeconds);
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    CHECK(MCDeploy::SlotUnit(0) == nullptr);
    REQUIRE(!screen.Groups().empty());
    CHECK_EQ(screen.Groups()[0].Cards[0].Kind, std::to_underlying(MCCampaignScreen::MCCardKind::Empty));
}

/// <summary>
/// An art mode the debug console showed is the run's only: with the player's own HD LIGHTING at NIGHT, the mode
/// "original" turns it off; PREFS saved while it shows (as the in-mission INTERFACE SIZE keys save it) keeps NIGHT and
/// the mode stays shown; opening the preferences puts NIGHT back, and accepting them saves NIGHT, not the mode's.
/// </summary>
TEST_CASE_ISOLATED("game: an art mode the debug console showed ends at the preferences, which save the player's own")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    const std::filesystem::path prefsPath = MCTestGame::PrefsPath();
    const auto savedLighting = [&]
    {
        FinishPrefsWrites();
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Open(MCFileSystem::ToUtf8(prefsPath)), 0);
        REQUIRE_EQ(prefs.SeekBlock("MechCommander"), 0);
        return prefs.Read<int32_t>("HDLighting");
    };

    std::filesystem::remove(prefsPath);
    GHdLighting = HdLightingNight;
    const std::optional<MCArtMode> original = ArtModeNamed("original");
    REQUIRE(original.has_value());
    REQUIRE(ShowArtMode(*original).has_value());
    CHECK_EQ(GHdLighting, static_cast<int>(HdLightingOff));

    SavePrefs();
    CHECK_EQ(savedLighting(), MCFitResult<int32_t>(HdLightingNight));
    CHECK_EQ(GHdLighting, static_cast<int>(HdLightingOff));

    // The main menu's PREFERENCES, then ACCEPT.
    std::shared_ptr<MCPrefsScreen> prefs = MCRemadeTest::OpenPreferences(MCSettingsModel::MCSection::Hd);
    REQUIRE(prefs != nullptr);
    CHECK_EQ(GHdLighting, static_cast<int>(HdLightingNight));
    REQUIRE(MCRemadeTest::LeavePreferences(*prefs, "accept"));
    CHECK_EQ(savedLighting(), MCFitResult<int32_t>(HdLightingNight));

    // No mode shown now: the preferences change nothing.
    prefs = MCRemadeTest::OpenPreferences(MCSettingsModel::MCSection::Hd);
    REQUIRE(prefs != nullptr);
    CHECK_EQ(GHdLighting, static_cast<int>(HdLightingNight));
    REQUIRE(MCRemadeTest::LeavePreferences(*prefs, "cancel"));
    GHdLighting = HdLightingOff;
    std::filesystem::remove(prefsPath);
}

/// <summary>
/// A setting changed on Preferences' HD section reaches the mission launched next: HD LIGHTING stepped from OFF to NIGHT
/// there and accepted is written to PREFS, and the new campaign's first mission, begun from the remade briefing, shows
/// at night, its world much darker than with HD LIGHTING off.
/// </summary>
TEST_CASE_ISOLATED("game: HD LIGHTING set to NIGHT on the HD OPTIONS page darkens the mission launched next")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    REQUIRE(MCRenderer::GpuDrawing() == MCGpuDrawing::On);
    const std::filesystem::path prefsPath = MCTestGame::PrefsPath();
    std::filesystem::remove(prefsPath);
    REQUIRE_EQ(GHdLighting, static_cast<int>(HdLightingOff));

    // The preferences, HD, three steps of HD LIGHTING's switch (ON, DUSK, NIGHT), ACCEPT.
    const std::shared_ptr<MCPrefsScreen> prefs = MCRemadeTest::OpenPreferences(MCSettingsModel::MCSection::Hd);
    REQUIRE(prefs != nullptr);
    constexpr int32_t stepsToNight = 3;
    REQUIRE(MCRemadeTest::KeyOn(*prefs, "hd-lighting", SDL_SCANCODE_RIGHT, stepsToNight));
    CHECK_EQ(MCRemadeTest::ChosenWords(*prefs, "hd-lighting"), "Night");
    REQUIRE(MCRemadeTest::LeavePreferences(*prefs, "accept"));
    CHECK_EQ(GHdLighting, static_cast<int>(HdLightingNight));
    FinishPrefsWrites();

    {
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Open(MCFileSystem::ToUtf8(prefsPath)), 0);
        REQUIRE_EQ(prefs.SeekBlock("MechCommander"), 0);
        CHECK_EQ(prefs.Read<int32_t>("HDLighting"), MCFitResult<int32_t>(HdLightingNight));
    }

    // The new campaign's first mission begun from the remade briefing (its BEGIN MISSION's request).
    REQUIRE(MCTestGame::StartCampaignMission());
    CHECK(MCSceneLights::TimeOfDay() == MCTimeOfDay::Night);

    // Until units move, as MCTestGame::StartMission waits.
    constexpr int32_t startedTurn = 30;
    constexpr int32_t mostStartFrames = 3000;

    for (int32_t frame = 0; frame < mostStartFrames && Turn <= startedTurn; frame++)
    {
        MCTestGame::RunFrame(1.0f / 15.0f);
    }

    REQUIRE(Turn > startedTurn);

    // Paused, the world (clear of the interface: the panels at the left, the mech bar at the bottom) at night, then
    // with HD LIGHTING off.
    GamePaused = true;
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    const int32_t width = display->Width();
    const int32_t height = display->Height();
    const auto worldLuma = [&]
    {
        constexpr int32_t settleFrames = 2;

        for (int32_t frame = 0; frame < settleFrames; frame++)
        {
            MCTestGame::RunFrame(1.0f / 15.0f);
        }

        const std::expected<std::vector<SDL_Color>, std::string> frame = display->ReadFrame();
        REQUIRE(frame.has_value());
        REQUIRE_EQ(frame->size(), static_cast<size_t>(width) * height);
        double sum = 0.0;
        size_t count = 0;

        for (int32_t y = height / 4; y < height - height / 8; y++)
        {
            for (int32_t x = width / 3; x < width; x++)
            {
                const SDL_Color color = (*frame)[static_cast<size_t>(y) * width + x];
                sum += 0.299 * color.r + 0.587 * color.g + 0.114 * color.b;
                count++;
            }
        }

        return sum / static_cast<double>(std::max<size_t>(count, 1));
    };

    const double night = worldLuma();
    MCScreenInput::SaveShownShot("hd options night mission");
    GHdLighting = HdLightingOff;
    const double off = worldLuma();
    MCScreenInput::SaveShownShot("hd options night mission lighting off");
    std::cout << std::format("  world luma: night {:.1f}, HD lighting off {:.1f}\n", night, off);
    // Night's world light is a third of the day's (MCSceneLights' night look).
    constexpr double atMostOfOff = 0.6;
    CHECK(night < off * atMostOfOff);

    GamePaused = false;
    std::filesystem::remove(prefsPath);
}

namespace
{
    /// <summary>What a campaign save holds that a load brings back: the units, pilots, spare parts and points.</summary>
    struct CampaignState
    {
        std::vector<std::string> Mechs;
        std::vector<std::string> ForceMechs;
        std::vector<int32_t> ForcePilots;
        std::vector<std::string> Pilots;
        std::vector<std::string> AssignedPilots;
        std::vector<std::string> Vehicles;
        std::vector<std::pair<int32_t, int32_t>> Components;
        int32_t Points = 0;
        int32_t Mission = 0;

        bool operator==(const CampaignState&) const = default;
    };

    /// <summary>The current campaign's <see cref="CampaignState"/>.</summary>
    CampaignState TakeState(const MCLogistics& logistics)
    {
        CampaignState state;

        for (const std::shared_ptr<MCLogMech>& mech : logistics.MechList->Mechs)
        {
            state.Mechs.push_back(mech->FileName);
        }

        for (const std::shared_ptr<MCLogMech>& mech : logistics.ForceMechList->Mechs)
        {
            state.ForceMechs.push_back(mech->FileName);
            state.ForcePilots.push_back(mech->PilotIndex);
        }

        for (const std::shared_ptr<MCLogWarrior>& warrior : logistics.WarriorList->Warriors)
        {
            state.Pilots.push_back(warrior->Callsign);
        }

        for (const std::shared_ptr<MCLogWarrior>& warrior : logistics.AssignedWarriorList->Warriors)
        {
            state.AssignedPilots.push_back(warrior->Callsign);
        }

        for (const MCLogVehicleList& list : {std::cref(*logistics.VehicleList), std::cref(*logistics.ForceVehicleList)})
        {
            for (const std::shared_ptr<MCLogVehicle>& vehicle : list.Vehicles)
            {
                state.Vehicles.push_back(vehicle->FileName);
            }
        }

        for (const std::shared_ptr<MCLogInventoryItem>& item : logistics.ComponentInventory->Items)
        {
            state.Components.emplace_back(item->MasterID, item->Count);
        }

        state.Points = ResourcePoints;
        state.Mission = logistics.CurrentMission;
        return state;
    }
}

TEST_CASE_ISOLATED("game: a saved campaign loads back with its units, pilots, spare parts and points")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    NewCampaign();
    Settle();
    std::shared_ptr<MCLogistics> logistics = GlobalLog();
    REQUIRE(!logistics->ForceMechList->Mechs.empty());
    REQUIRE(!logistics->ComponentInventory->Items.empty());
    // A spare part and some points of the player's own, so the save holds more than the campaign's start.
    logistics->ComponentInventory->Items.front()->Count += 3;
    ResourcePoints += 1234;
    const CampaignState saved = TakeState(*logistics);
    REQUIRE_EQ(logistics->SaveCampaign("p3roundtrip"), 0);

    // Spent and sold since: the load puts it all back (a reload of the force: no time passes, nobody heals).
    ResourcePoints = 1;
    logistics->MechList->Clear();
    REQUIRE_EQ(logistics->LoadCampaign("p3roundtrip", ".sav", false, true), 0);
    const CampaignState loaded = TakeState(*logistics);
    CHECK(loaded.Mechs == saved.Mechs);
    CHECK(loaded.ForceMechs == saved.ForceMechs);
    CHECK(loaded.ForcePilots == saved.ForcePilots);
    CHECK(loaded.Pilots == saved.Pilots);
    CHECK(loaded.AssignedPilots == saved.AssignedPilots);
    CHECK(loaded.Vehicles == saved.Vehicles);
    CHECK(loaded.Components == saved.Components);
    CHECK_EQ(loaded.Points, saved.Points);
    CHECK_EQ(loaded.Mission, saved.Mission);
    MCFileSystem::RemoveFile(GamePath(SavePath, "p3roundtrip", ".sav"));
    MCFileSystem::RemoveFile(GamePath(SavePath, "p3roundtrip", ".pur"));
}

namespace
{
    /// <summary>A component outside the 50 a save lists, 1998's table's undefined: a missile weapon in these tests.</summary>
    constexpr uint8_t UnlistedPart = 0xa2;
    /// <summary>How many spares of it the tests hold, and how many a mission salvages.</summary>
    constexpr int32_t UnlistedSpares = 3;
    constexpr int32_t UnlistedSalvaged = 2;
    constexpr std::string_view UnlistedSave = "p3unlisted";
    constexpr std::string_view UnlistedStart = "p3unlistedstart";
    constexpr std::string_view UnlistedResults = "p3unlistedresults";

    /// <summary>A save's, a start's or a mission's results' component entries in their order: each id and count.</summary>
    std::vector<std::pair<uint8_t, int32_t>> ComponentsIn(MCFitIniFile& file)
    {
        REQUIRE_EQ(file.SeekBlock("Components"), 0);
        const MCFitResult<uint32_t> count = file.Read<uint32_t>("NumComponents");
        REQUIRE(count.has_value());
        std::vector<std::pair<uint8_t, int32_t>> components;

        for (uint32_t index = 0; index < *count; index++)
        {
            REQUIRE_EQ(file.SeekBlock(std::format("Componant{}", index)), 0);
            components.emplace_back(file.Read<uint8_t>("ComponantID").value_or(0),
                                    file.Read<int32_t>("NumAvailable").value_or(-1));
        }

        CHECK_EQ(file.SeekBlock(std::format("Componant{}", *count)), BLOCK_NOT_FOUND);
        return components;
    }

    /// <summary><see cref="ComponentsIn"/> packed file <paramref name="name"/> (a start's or results'), its first packet.</summary>
    std::vector<std::pair<uint8_t, int32_t>> ComponentsPacked(std::string_view name)
    {
        MCPacketFile packed;
        REQUIRE_EQ(packed.Open(GamePath(SavePath, name, ".pkk")), 0);
        REQUIRE_EQ(packed.SeekPacket(0), 0);
        MCFitIniFile file;
        REQUIRE_EQ(file.Open(packed, packed.GetPacketSize()), 0);
        return ComponentsIn(file);
    }

    /// <summary>Checks that <paramref name="components"/> are the 50 in their order, then <paramref name="others"/>.</summary>
    void CheckComponents(const std::vector<std::pair<uint8_t, int32_t>>& components,
                         const std::vector<std::pair<uint8_t, int32_t>>& others)
    {
        REQUIRE_EQ(components.size(), FitComponents.size() + others.size());

        for (size_t index = 0; index < FitComponents.size(); index++)
        {
            CHECK_EQ(components[index].first, FitComponents[index].Id);
        }

        CHECK(std::ranges::equal(components | std::views::drop(FitComponents.size()), others));
    }
}

/// <summary>
/// Port-only (the release 16 review): a spare part outside the 50 a save lists (LosTech's campaigns have 'Mechs with over
/// 60 kinds of weapon and sensor that aren't among them) is kept by a save, a mission's start and its results, after
/// the 50 in their order. It was gone at the next save or mission. Without one, a save lists the 50 alone, as 1998's,
/// and ammunition or another part that's never a spare isn't listed.
/// </summary>
TEST_CASE_ISOLATED("game: a spare part outside the 50 a save lists is kept through a save, a mission and its salvage")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> saves;
    REQUIRE(MCTestGame::StartLogistics([&saves] { saves.emplace(); }));
    Settle();
    NewCampaign();
    Settle();
    MCLogistics& logistics = *GlobalLog();
    MasterComponentList[UnlistedPart].Form = MCComponentForm::WeaponMissile;
    const auto saved = []
    {
        const std::expected<MCMissionLogisticsBridge::MCSaveParts, int32_t> parts =
            MCMissionLogisticsBridge::PackSaveGame(UnlistedSave);
        REQUIRE(parts.has_value());
        return parts->Packets;
    };

    const auto spares = [&logistics] { return logistics.ComponentInventory->GetItemCount(UnlistedPart); };
    const std::vector<std::vector<uint8_t>> before = saved();

    // Listed with none (the last one sold): the save is the one it was, byte for byte.
    const std::shared_ptr<MCLogInventoryItem> spare = MCMechBay::AddSpare(UnlistedPart);
    REQUIRE_EQ(spare->Count, 0);
    CHECK(saved() == before);

    // Some of it: through a save and its load, twice.
    spare->Count = UnlistedSpares;

    for (int32_t time = 0; time < 2; time++)
    {
        MCTest::Scope scope(std::format("time {}", time));
        REQUIRE_EQ(logistics.SaveCampaign(UnlistedSave), 0);
        REQUIRE_EQ(logistics.LoadCampaign(UnlistedSave, ".sav", false, true), 0);
        CHECK_EQ(spares(), UnlistedSpares);
        // Every part with copies has a row of its own in the INVENTORY.
        const auto rows = static_cast<int32_t>(std::ranges::count_if(
            logistics.ComponentInventory->Items, [](const auto& item) { return item->Count != 0; }));
        CHECK_EQ(logistics.ReIndexInventory(), rows);
    }

    // A mission's start: the 50, then it.
    REQUIRE_EQ(MCMissionLogisticsBridge::LogisticsStartingFitWriter(UnlistedStart, false), 0);
    CheckComponents(ComponentsPacked(UnlistedStart), {{UnlistedPart, UnlistedSpares}});

    // A mission's results with some of it salvaged (and ammunition, which is no spare), taken by a company with none.
    const auto ammo = std::ranges::find(MasterComponentList, MCComponentForm::Ammo, &MCMasterComponent::Form);
    REQUIRE(ammo != MasterComponentList.end());
    MCMissionLogisticsBridge::MCCoopSeatResults results;
    results.Parts[UnlistedPart] = UnlistedSalvaged;
    results.Parts[FitComponents.front().Id] = 1;
    results.Parts[static_cast<uint8_t>(ammo - MasterComponentList.begin())] = 1;
    int32_t firstSpare = 0;
    REQUIRE_EQ(MCMissionLogisticsBridge::CoopSeatResultsWriter(UnlistedResults, results, firstSpare), 0);
    CheckComponents(ComponentsPacked(UnlistedResults), {{UnlistedPart, UnlistedSalvaged}});

    for (const int32_t had : {0, UnlistedSpares})
    {
        MCTest::Scope scope(std::format("{} before the mission", had));
        const std::shared_ptr<MCLogInventoryItem> item =
            logistics.ComponentInventory->GetItemInfo(logistics.ComponentInventory->GetIndexFromMasterID(UnlistedPart));

        if (item == nullptr)
        {
            MCMechBay::AddSpare(UnlistedPart)->Count = had;
        }
        else
        {
            item->Count = had;
        }

        // The mission's start written, then loaded with its results, as the next briefing does.
        const int32_t mission = logistics.CurrentMission;
        REQUIRE_EQ(MCMissionLogisticsBridge::LogisticsStartingFitWriter(UnlistedStart, false), 0);
        logistics.CurrentMission = mission + 1;
        REQUIRE_EQ(logistics.LoadCampaign(UnlistedStart, ".pkk", false, false, MCLogistics::MCCampaignLoad::Played,
                                          UnlistedResults),
                   0);
        CHECK_EQ(spares(), had + UnlistedSalvaged);
    }
}

TEST_CASE_ISOLATED("game: a save naming a mission the campaign doesn't have is refused")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // Its saves in a folder of its own, gone with it whatever its result: a refused one left behind would be the
    // next test's to read.
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    Settle();
    NewCampaign();
    Settle();
    std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const int32_t goodMission = logistics->CurrentMission;
    const auto scenarios = static_cast<int32_t>(Mission()->Scenarios.size());

    // One past the last scenario is the campaign's end and loads; further on, or below 0, picks no scenario.
    for (const int32_t mission : {scenarios + 1, scenarios + 1000, -1, std::numeric_limits<int32_t>::min()})
    {
        MCTest::Scope entry(std::format("mission {}", mission));
        logistics->CurrentMission = mission;
        REQUIRE_EQ(logistics->SaveCampaign("p3badmission"), 0);
        CHECK(logistics->LoadCampaign("p3badmission", ".sav", false, true) != 0);
    }

    logistics->CurrentMission = goodMission;
    REQUIRE_EQ(logistics->SaveCampaign("p3badmission"), 0);
    CHECK_EQ(logistics->LoadCampaign("p3badmission", ".sav", false, true), 0);
    CHECK_EQ(logistics->CurrentMission, goodMission);
}

namespace
{
    /// <summary>Replaces the one <paramref name="from"/> in <paramref name="text"/> with <paramref name="to"/>.</summary>
    void ReplaceOnce(std::string& text, std::string_view from, std::string_view to)
    {
        const size_t at = text.find(from);
        REQUIRE(at != std::string::npos);
        REQUIRE(text.find(from, at + 1) == std::string::npos);
        text.replace(at, from.size(), to);
    }

    /// <summary>A save's packets as stored, each with its storage.</summary>
    struct SavePackets
    {
        std::vector<std::vector<uint8_t>> Packets;
        std::vector<MCPacketStorage> Storages;
    };

    /// <summary>Save <paramref name="name"/>'s packets.</summary>
    SavePackets ReadSave(std::string_view name)
    {
        SavePackets save;
        MCPacketFile in;
        REQUIRE_EQ(in.Open(GamePath(SavePath, name, ".sav")), 0);

        for (int32_t packet = 0; packet < in.GetNumPackets(); ++packet)
        {
            REQUIRE_EQ(in.SeekPacket(packet), 0);
            std::vector<uint8_t> bytes(static_cast<size_t>(in.GetPacketSize()));
            REQUIRE_EQ(in.ReadPacket(packet, bytes), static_cast<int32_t>(bytes.size()));
            save.Packets.push_back(std::move(bytes));
            save.Storages.push_back(in.GetStorageType());
        }

        REQUIRE(!save.Packets.empty());
        return save;
    }

    /// <summary>
    /// Writes save <paramref name="name"/> as <paramref name="save"/>, its settings (its first packet, a FIT file's
    /// text) changed by <paramref name="change"/>.
    /// </summary>
    void WriteSave(std::string_view name, SavePackets save, const std::function<void(std::string&)>& change)
    {
        std::string settings(save.Packets.front().begin(), save.Packets.front().end());
        change(settings);
        save.Packets.front().assign(settings.begin(), settings.end());
        MCPacketFile out;
        REQUIRE_EQ(out.Create(GamePath(SavePath, name, ".sav")), 0);
        out.Reserve(static_cast<int32_t>(save.Packets.size()));

        for (size_t packet = 0; packet < save.Packets.size(); ++packet)
        {
            out.WritePacket(static_cast<int32_t>(packet), save.Packets[packet], save.Storages[packet]);
        }
    }

    /// <summary>The most copies a save's unit entry may ask for (MCLogisticsCampaign.cpp's MostCopies).</summary>
    constexpr int32_t MostCopies = 1000;

    /// <summary>
    /// A new campaign's save settings with the force's first mech made a spare one (the spares' blocks come first:
    /// Mech0).
    /// </summary>
    void MakeSpareMech(std::string& settings)
    {
        ReplaceOnce(settings, "ul NumMechs=0", "ul NumMechs=1");
        ReplaceOnce(settings, "ul NumAssMechs=3", "ul NumAssMechs=2");
    }

    /// <summary>Save settings whose spare mech's entry (Mech0) asks for <paramref name="count"/> copies.</summary>
    void AskCopies(std::string& settings, int32_t count)
    {
        const size_t block = settings.find("[Mech0]");
        REQUIRE(block != std::string::npos);
        const size_t lineEnd = settings.find('\n', block);
        REQUIRE(lineEnd != std::string::npos);
        const std::string_view newline = settings[lineEnd - 1] == '\r' ? "\r\n" : "\n";
        settings.insert(lineEnd + 1, std::format("l NumAvailable={}{}", count, newline));
    }
}

/// <summary>
/// Port fix: a save asking for more copies of a spare unit than a campaign could hold (NumAvailable past 1000; one
/// asking 2^31 hung the load making them) is refused, where the same save asking for none past it loads them. A new
/// campaign's save, its first mech made a spare one.
/// </summary>
TEST_CASE_ISOLATED("game: a save asking for more copies of a spare mech than a campaign could hold is refused")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Save = "p3copies";
    // Its save in a folder of its own, gone with it whatever its result.
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    Settle();
    NewCampaign();
    Settle();
    std::shared_ptr<MCLogistics> logistics = GlobalLog();
    REQUIRE_EQ(logistics->SaveCampaign(Save), 0);

    // The force's first mech saved as a spare one, kept to start each try from.
    WriteSave(Save, ReadSave(Save), MakeSpareMech);
    const SavePackets spare = ReadSave(Save);
    REQUIRE_EQ(logistics->LoadCampaign(Save, ".sav", false, true), 0);
    CHECK_EQ(logistics->MechList->GetMechCount(), 1);

    // The spare mech's entry asking for that many copies.
    const auto askFor = [&](int32_t count)
    { WriteSave(Save, spare, [count](std::string& settings) { AskCopies(settings, count); }); };

    askFor(MostCopies);
    CHECK_EQ(logistics->LoadCampaign(Save, ".sav", false, true), 0);
    CHECK_EQ(logistics->MechList->GetMechCount(), MostCopies);
    askFor(MostCopies + 1);
    CHECK(logistics->LoadCampaign(Save, ".sav", false, true) != 0);
    CHECK_EQ(logistics->MechList->GetMechCount(), 0);
}

namespace
{
    /// <summary>
    /// Loads save <paramref name="name"/> as a player does: the main menu's LOAD GAME (stage 5's), the save picked,
    /// LOAD pressed.
    /// </summary>
    void LoadFromScreen(std::string_view name)
    {
        REQUIRE(MCScreenFlow::Open(MCMenuScreens::Load()));
        Settle();
        REQUIRE(MCSavesMenu::Screen().has_value());
        MCSavesScreen& screen = MCSavesMenu::Screen()->get();
        const auto save = std::ranges::find(screen.Saves(), name);
        REQUIRE(save != screen.Saves().end());
        screen.Pick(static_cast<int>(save - screen.Saves().begin()));
        screen.PressMain();
        Settle();
    }
}

namespace
{
    /// <summary>A package of the tests whose campaign is MechCommander's, its missions as each version lists them.</summary>
    constexpr std::string_view VersionsId = "versions-pack";
    constexpr std::string_view VersionsGroup = "mc_campaign_versions_tests";

    /// <summary>
    /// The package's campaign file: the game's own, its first scenarios <paramref name="missions"/>, those up to
    /// <paramref name="last"/> the ones it plays.
    /// </summary>
    MCTestFans::MCFanFile VersionsMaster(std::span<const std::string_view> missions, size_t last)
    {
        const std::optional<std::vector<uint8_t>> master =
            MCFanCampaign::MCReader(std::nullopt).Read(GamePath(MissionPath, "mechcmdr1", ".fit"));
        REQUIRE(master.has_value());
        std::istringstream lines(std::string(master->begin(), master->end()));
        std::string text;

        for (std::string line; std::getline(lines, line);)
        {
            size_t index = missions.size();

            if (line.starts_with("st Scenario"))
            {
                index = static_cast<size_t>(std::atoi(line.c_str() + std::string_view("st Scenario").size()));
            }

            text += line.starts_with("ul LastScenario") ? std::format("ul LastScenario = {}\r", last)
                    : index < missions.size() ? std::format("st Scenario{} = \"{}\"\r", index, missions[index])
                                              : line;
            text += '\n';
        }

        return MCTestFans::MCFanFile{.Path = "data/missions/mechcmdr1.fit",
                                     .Bytes = std::vector<uint8_t>(text.begin(), text.end())};
    }

    /// <summary>The package's campaign.json at <paramref name="version"/>.</summary>
    std::string VersionsManifest(std::string_view version)
    {
        return std::format(R"j({{"id": "{}", "name": "Versions {}", "version": "{}",
            "campaigns": [{{"slot": "original", "name": "Versions", "missions": 4}}]}})j",
                           VersionsId, version, version);
    }

    /// <summary>The bytes of the tests' package's save <paramref name="name"/> on the disk.</summary>
    std::vector<char> VersionsSaveBytes(std::string_view name)
    {
        std::ifstream file(MCFileSystem::Resolve(GamePath(SavePath, name, ".sav")), std::ios::binary);
        REQUIRE(file.good());
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    /// <summary>The user folder's part for the tests' package (its saves), gone before the test and after it.</summary>
    class VersionsSaves
    {
    public:
        VersionsSaves() { Remove(); }
        ~VersionsSaves() { Remove(); }
        VersionsSaves(const VersionsSaves&) = delete;
        VersionsSaves& operator=(const VersionsSaves&) = delete;

    private:
        static void Remove()
        {
            std::error_code error;
            std::filesystem::remove_all(MCTestGame::UserFolder() / MCFileSystem::FromUtf8(MCFanCampaign::Folder) /
                                            MCFileSystem::FromUtf8(VersionsId),
                                        error);

            if (error)
            {
                std::cout << "  can't remove the package's saves: " << error.message() << "\n";
            }
        }
    };
}

/// <summary>
/// Port-only (SPEC-campaigns.md): a fan campaign's save says its package's version and names the mission it opens on, so
/// after an update that puts a mission before it, or moves it, LOAD GAME opens that mission; one whose mission the
/// campaign no longer plays is refused in a sentence naming the campaign, the save left alone. A save without the record
/// opens the mission at its number, as before; an update that changes only art changes nothing. The game's own campaigns'
/// saves hold no record.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a fan campaign's save opens its mission after an update moves it, and is refused once it's gone")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // The save folder as it is in play (a pinned one is in the user's folder, where a package in play isn't read), the
    // package's folder for its saves gone before and after.
    const VersionsSaves packageSaves;
    const MCTestGame::SaveGameCleanup ownSaves;
    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    NewCampaign();
    Settle();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const auto settingsOf = [](std::string_view name)
    {
        const std::vector<uint8_t> bytes = ReadSave(name).Packets.front();
        return std::string(bytes.begin(), bytes.end());
    };

    REQUIRE_EQ(logistics->SaveCampaign("p3own"), 0);
    CHECK(!settingsOf("p3own").contains("[FanCampaign]"));

    constexpr std::string_view Named = "Third mission";
    constexpr std::string_view Unnamed = "Third mission, unnamed";
    constexpr std::string_view ThirdMission = "mis0103";
    constexpr int32_t Number = 2;

    struct MCVersion
    {
        std::string_view What;
        std::string_view Version;
        std::vector<std::string_view> Missions;
        size_t Last;
        /// <summary>Where the save's mission is in it; none when it's gone.</summary>
        std::optional<int32_t> Place;
    };

    const std::array<MCVersion, 6> versions{{
        {"as saved", "1", {"mis0101", "mis0102", "mis0103", "mis0104"}, 3, Number},
        {"art only", "1.1", {"mis0101", "mis0102", "mis0103", "mis0104"}, 3, Number},
        {"one inserted", "2", {"mis0101", "mis0201", "mis0102", "mis0103", "mis0104"}, 4, 3},
        {"moved first", "3", {"mis0103", "mis0101", "mis0102", "mis0104"}, 3, 0},
        {"gone", "4", {"mis0101", "mis0102", "mis0104", "mis0105"}, 3, std::nullopt},
        {"left unplayed", "5", {"mis0101", "mis0102", "mis0104", "mis0103"}, 2, std::nullopt},
    }};
    std::vector<char> saved;

    for (const MCVersion& version : versions)
    {
        MCTest::Scope entry(version.What);
        const std::string manifest = VersionsManifest(version.Version);
        const std::array<MCTestFans::MCFanFile, 1> files{VersionsMaster(version.Missions, version.Last)};
        const std::array<MCTestFans::MCFanManifest, 1> packages{{{VersionsId, manifest, files}}};
        MCSoloMissions::Game().Settle();
        MCSaves::Game().Settle();
        const MCTestFans::MCFansGot fans(VersionsGroup, packages);

        if (!fans.Linked())
        {
            return;
        }

        logistics->SetUpMainScreen();
        Settle();
        REQUIRE(MCFanCampaign::Change(std::string(VersionsId)));

        // The saves made with the first version: one naming its mission, one as a game before the record made it.
        if (saved.empty())
        {
            NewCampaign();
            Settle();
            logistics->CurrentMission = Number;
            REQUIRE_EQ(logistics->SaveCampaign(Named), 0);
            REQUIRE_EQ(logistics->SaveCampaign(Unnamed), 0);
            const std::string settings = settingsOf(Named);
            CHECK(settings.contains(std::format("[FanCampaign]\r\nst Package=\"{}\"\r\nst Version=\"1\"\r\n"
                                                "st Mission=\"{}\"\r\nul Bases=0\r\n",
                                                VersionsId, ThirdMission)));
            WriteSave(Unnamed, ReadSave(Unnamed),
                      [](std::string& text) { ReplaceOnce(text, "[FanCampaign]", "[Unnamed]"); });
            saved = VersionsSaveBytes(Named);

            // A co-op seat's image with a package in play (no co-op plays one yet): read back, it gives the same bytes.
            std::optional<MCCoopCompany> company = MCCoopCompany::ReadStart("start0");
            REQUIRE(company.has_value());
            const std::expected<std::vector<uint8_t>, std::string> image = company->Image();
            REQUIRE(image.has_value());
            std::expected<MCCoopCompany, std::string> read = MCCoopCompany::FromImage(*image);
            REQUIRE(read.has_value());
            const std::expected<std::vector<uint8_t>, std::string> again = read->Image();
            REQUIRE(again.has_value());
            CHECK(*again == *image);
            logistics->SetUpMainScreen();
            Settle();
        }

        // A save without the record opens the mission at its number, whichever that is now.
        LastLogisticsMissionState = 0;
        MCSaves::Game().Refresh();
        LoadFromScreen(Unnamed);
        CHECK_EQ(logistics->CurrentMission, Number);
        REQUIRE(std::cmp_greater(Mission()->Scenarios.size(), Number));
        CHECK_EQ(Mission()->Scenarios[Number], std::string(version.Missions[Number]));

        logistics->SetUpMainScreen();
        Settle();
        LoadFromScreen(Named);

        if (version.Place.has_value())
        {
            CHECK_EQ(logistics->CurrentMission, *version.Place);
            CHECK_EQ(Mission()->Scenarios[static_cast<size_t>(logistics->CurrentMission)], std::string(ThirdMission));
            CHECK_EQ(Mission()->CurrentScenario, *version.Place);
            CHECK(!MCSavesMenu::Screen()->get().Shown());
        }
        else
        {
            MCSavesScreen& load = MCSavesMenu::Screen()->get();
            CHECK(load.Shown());
            REQUIRE(load.Dialog());
            CHECK(load.Dialog()->Shown());
            CHECK_EQ(load.Dialog()->Saying().Question, std::string("Versions no longer has this save's mission."));
            CHECK_EQ(logistics->CurrentMission, Number);
            MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
            Settle();
        }

        CHECK(VersionsSaveBytes(Named) == saved);
        logistics->SetUpMainScreen();
        Settle();
        MCSaves::Game().Settle();
        REQUIRE(MCFanCampaign::Change(std::nullopt));
        MCFanCampaign::Hold();
    }
}

/// <summary>
/// Port-only (Redux HD): a save its load would refuse once begun is refused before the campaign playing is let go
/// (MCLogistics::RefusalAhead; the load empties the campaign's lists as it begins): one naming a mission past the
/// campaign's end, its end (which picks no scenario) or none, one whose spare mech asks for more copies than a campaign
/// could hold, and one with a component entry gone. The load screen says the save couldn't be loaded, and RETURN TO
/// GAME goes back to the campaign as it was.
///
/// A load refused once begun has emptied the lists, so it leaves no campaign: the main menu's RETURN TO GAME and SAVE
/// GAME wait for the next load. A player's crashes on 0.6.3 came back through RETURN TO GAME: in the mech lab, a mech
/// dragged to the inventory or a portrait clicked read a pilot gone from the emptied list, and on a new start the store,
/// and the mission start's save, read the shop's lists that no campaign had made (here they're there, empty, from the
/// start).
/// </summary>
TEST_CASE_ISOLATED(
    "game: a save its load would refuse is refused with the campaign kept; one refused in its load leaves none")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // Its saves in a folder of its own, gone with it whatever its result: the refused one left behind (as a failed run
    // left it, 24 Nov) was every later test's in its worker to read as the game started.
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    Settle();
    std::shared_ptr<MCLogistics> logistics = GlobalLog();
    REQUIRE(logistics->PurMechList != nullptr);
    REQUIRE(logistics->PurVehicleList != nullptr);
    REQUIRE(logistics->PurPilotList != nullptr);
    CHECK(logistics->PurMechList->Mechs.empty());
    CHECK(logistics->PurVehicleList->Vehicles.empty());
    CHECK(logistics->PurPilotList->Pilots.empty());
    const auto scenarios = static_cast<int32_t>(Mission()->Scenarios.size());

    // A campaign, with a good save of it and the refused ones made from that.
    NewCampaign();
    Settle();
    const int32_t goodMission = logistics->CurrentMission;
    REQUIRE(goodMission >= 0);
    REQUIRE_EQ(logistics->SaveCampaign("p3good"), 0);
    const SavePackets good = ReadSave("p3good");
    const size_t mechs = logistics->ForceMechList->Mechs.size();
    const size_t pilots = logistics->AssignedWarriorList->Warriors.size();
    REQUIRE(mechs > 0);
    const std::string mission = std::format("l MissionNumber={}\r\n", goodMission);
    const auto naming = [&mission](std::string_view becomes)
    {
        return [&mission, becomes = std::string(becomes)](std::string& settings)
        { ReplaceOnce(settings, mission, becomes); };
    };

    const std::array<std::pair<std::string_view, std::function<void(std::string&)>>, 5> refused = {{
        {"p3past", naming(std::format("l MissionNumber={}\r\n", scenarios + 1))},
        {"p3end", naming(std::format("l MissionNumber={}\r\n", scenarios))},
        {"p3none", naming("")},
        {"p3copies",
         [](std::string& settings)
         {
             MakeSpareMech(settings);
             AskCopies(settings, MostCopies + 1);
         }},
        {"p3component", [](std::string& settings) { ReplaceOnce(settings, "[Componant0]", "[Xomponant]"); }},
    }};

    for (const auto& [name, change] : refused)
    {
        MCTest::Scope entry(name);
        REQUIRE_EQ(logistics->SaveCampaign(name), 0);
        WriteSave(name, good, change);

        // The main menu, and the save refused: the load screen stays up, saying so, the campaign as it was.
        logistics->SetUpMainScreen();
        Settle();
        REQUIRE(MCMenuScreens::Top() == MCMenuScreens::Main());
        LoadFromScreen(name);
        REQUIRE(MCSavesMenu::Screen().has_value());
        MCSavesScreen& loadGame = MCSavesMenu::Screen()->get();
        CHECK(loadGame.Shown());
        REQUIRE(loadGame.Dialog());
        CHECK(loadGame.Dialog()->Shown());
        CHECK_EQ(loadGame.Dialog()->Saying().Question, std::string(MCSavesMenu::RefusedText));
        CHECK_EQ(logistics->CurrentMission, goodMission);
        CHECK_EQ(logistics->ForceMechList->Mechs.size(), mechs);
        CHECK_EQ(logistics->AssignedWarriorList->Warriors.size(), pilots);
        CHECK(!logistics->PurMechList->Mechs.empty());

        // OK, then Escape: the main menu's RETURN TO GAME and SAVE GAME, and RETURN TO GAME back to the campaign.
        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
        Settle();
        CHECK(!loadGame.Dialog()->Shown());
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        Settle();
        REQUIRE(MCMenuScreens::Top() == MCMenuScreens::Main());
        CHECK(MCRemadeTest::Visible(MCTestGuest::Panel(MCMainPanel::Main), "return"));
        CHECK(MCRemadeTest::Visible(MCTestGuest::Panel(MCMainPanel::Main), "save"));
        ReturnToGame();
        Settle();
        CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
        CHECK_EQ(logistics->CurrentMission, goodMission);
        CHECK_EQ(logistics->ForceMechList->Mechs.size(), mechs);
    }

    // A load refused once begun (the game's own, as a mission's start reads it): no campaign behind the main menu, where
    // neither shows, and RETURN TO GAME's way goes nowhere.
    logistics->SetUpMainScreen();
    Settle();
    REQUIRE(MCMenuScreens::Top() == MCMenuScreens::Main());
    CHECK(logistics->LoadCampaign("p3past", ".sav", false, true) != 0);
    CHECK_EQ(logistics->CurrentMission, -1);
    MCTestGuest::Panel(MCMainPanel::Main).Refresh();
    Settle();
    CHECK(!MCRemadeTest::Visible(MCTestGuest::Panel(MCMainPanel::Main), "return"));
    CHECK(!MCRemadeTest::Visible(MCTestGuest::Panel(MCMainPanel::Main), "save"));
    ReturnToGame();
    Settle();
    CHECK(MCMenuScreens::Top() == MCMenuScreens::Main());

    // The next load fills the lists again and opens the campaign.
    LoadFromScreen("p3good");
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    REQUIRE(MCSavesMenu::Screen().has_value());
    CHECK(!MCSavesMenu::Screen()->get().Shown());
    CHECK_EQ(logistics->CurrentMission, goodMission);
    CHECK(!logistics->ForceMechList->Mechs.empty());
    CHECK(!logistics->AssignedWarriorList->Warriors.empty());
    CHECK(!logistics->PurMechList->Mechs.empty());
    logistics->SetUpMainScreen();
    Settle();
}

namespace
{
    /// <summary>The save whose campaign file is broken under it.</summary>
    constexpr std::string_view UnreadCampaignSave = "p3master";
    /// <summary>The campaign file's block every load reads (MCMission::ReadMissionLists), and the name that hides it.</summary>
    constexpr std::string_view MoviesBlock = "[Movies]";
    constexpr std::string_view HiddenMoviesBlock = "[Xovies]";

    /// <summary>The files the test put (MCFileSystem::PutImage) taken away, however the test ends.</summary>
    class PutFiles
    {
    public:
        PutFiles() = default;
        PutFiles(const PutFiles&) = delete;
        PutFiles& operator=(const PutFiles&) = delete;

        ~PutFiles() { MCFileSystem::ClearPutImages(); }
    };

    /// <summary>The game file <paramref name="gamePath"/>'s text.</summary>
    std::string GameFileText(const std::string& gamePath)
    {
        MCFile file;
        REQUIRE_EQ(file.Open(gamePath), 0);
        std::string text(file.FileSize(), '\0');
        REQUIRE_EQ(file.Read(std::span(reinterpret_cast<uint8_t*>(text.data()), text.size())),
                   static_cast<int32_t>(text.size()));
        return text;
    }
}

/// <summary>
/// Port-only (the WIP 15 review): a save whose campaign file doesn't read (a fan campaign's without a Movies block, here
/// the game's own with it hidden) is refused with the campaign playing kept. RefusalAhead read only the Scenarios block,
/// and the load went on past ReloadCampaign's failure, playing the last campaign's scenarios with the save's force; the
/// game's own load (a mission's start) now stops there, leaving no campaign, as any load refused once begun.
/// </summary>
TEST_CASE_ISOLATED("game: a save whose campaign file doesn't read is refused with the campaign kept")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    Settle();
    std::shared_ptr<MCLogistics> logistics = GlobalLog();
    NewCampaign();
    Settle();
    const int32_t goodMission = logistics->CurrentMission;
    REQUIRE(goodMission >= 0);
    REQUIRE_EQ(logistics->SaveCampaign(UnreadCampaignSave), 0);
    const size_t mechs = logistics->ForceMechList->Mechs.size();
    REQUIRE(mechs > 0);

    {
        // The campaign's file read as itself with its Movies block hidden.
        const PutFiles put;
        const std::string master = GamePath(MissionPath, MissionName, ".fit");
        std::string text = GameFileText(master);
        ReplaceOnce(text, MoviesBlock, HiddenMoviesBlock);
        MCFileSystem::PutImage(master, [text = std::move(text)]
                               { return std::optional(std::vector<uint8_t>(text.begin(), text.end())); });

        // LOAD refuses it, saying so, the campaign as it was.
        logistics->SetUpMainScreen();
        Settle();
        REQUIRE(MCMenuScreens::Top() == MCMenuScreens::Main());
        LoadFromScreen(UnreadCampaignSave);
        REQUIRE(MCSavesMenu::Screen().has_value());
        MCSavesScreen& loadGame = MCSavesMenu::Screen()->get();
        CHECK(loadGame.Shown());
        REQUIRE(loadGame.Dialog());
        CHECK(loadGame.Dialog()->Shown());
        CHECK_EQ(loadGame.Dialog()->Saying().Question, std::string(MCSavesMenu::RefusedText));
        CHECK_EQ(logistics->CurrentMission, goodMission);
        CHECK_EQ(logistics->ForceMechList->Mechs.size(), mechs);
        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
        Settle();
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        Settle();
        REQUIRE(MCMenuScreens::Top() == MCMenuScreens::Main());

        // The game's own load stops at the campaign file.
        CHECK(logistics->LoadCampaign(UnreadCampaignSave, ".sav", false, true) != 0);
        CHECK_EQ(logistics->CurrentMission, -1);
    }

    // With the file whole, the save loads.
    LoadFromScreen(UnreadCampaignSave);
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    CHECK_EQ(logistics->CurrentMission, goodMission);
    CHECK_EQ(logistics->ForceMechList->Mechs.size(), mechs);
    logistics->SetUpMainScreen();
    Settle();
}

namespace
{
    /// <summary>The good save beside the damaged ones, and how long before them it was written.</summary>
    constexpr std::string_view GoodSave = "Kaio, good";
    constexpr int64_t GoodSaveHoursAgo = 2;
    constexpr int64_t SecondsPerHour = 60 * 60;
    /// <summary>A foreign file's length and the pattern of its bytes (no packet file's header).</summary>
    constexpr size_t ForeignBytes = 256;
    constexpr uint32_t ForeignStep = 37;
    constexpr uint32_t ForeignStart = 11;
    /// <summary>How much of its settings a short save has lost.</summary>
    constexpr size_t ShortBy = 40;
    /// <summary>A mission number no campaign has, and a campaign (the [Planet] Setting) the game hasn't.</summary>
    constexpr int32_t NoSuchMission = 9999;
    constexpr int32_t NoSuchCampaign = 5;

    /// <summary>
    /// The settings (a save's first packet) of campaign <paramref name="setting"/>'s mission <paramref name="mission"/>
    /// (without its General block for none).
    /// </summary>
    std::string SettingsOf(int32_t setting, std::optional<int32_t> mission)
    {
        const std::string general =
            mission.has_value() ? std::format("[General]\r\nl MissionNumber={}\r\n", *mission) : std::string();
        return std::format(
            "FITini\r\n[Planet]\r\nl Setting={}\r\n{}[ResourcePoints]\r\nul numPoints=1000\r\nFITend\r\n", setting,
            general);
    }

    /// <summary>Writes <paramref name="bytes"/> as save <paramref name="name"/>'s whole file.</summary>
    void WriteSaveFile(std::string_view name, std::span<const uint8_t> bytes)
    {
        MCFile file;
        REQUIRE_EQ(file.Create(GamePath(SavePath, name, ".sav")), 0);
        REQUIRE_EQ(file.Write(bytes), static_cast<int32_t>(bytes.size()));
    }

    /// <summary>Writes save <paramref name="name"/> as a packet file whose one packet is <paramref name="settings"/>.</summary>
    void WriteSettingsSave(std::string_view name, std::string_view settings)
    {
        MCPacketFile out;
        REQUIRE_EQ(out.Create(GamePath(SavePath, name, ".sav")), 0);
        out.Reserve(1);
        out.WritePacket(0, std::span(reinterpret_cast<const uint8_t*>(settings.data()), settings.size()),
                        MCPacketStorage::Raw);
    }

    /// <summary>Save <paramref name="name"/>'s whole file.</summary>
    std::vector<uint8_t> SaveFileBytes(std::string_view name)
    {
        MCFile file;
        REQUIRE_EQ(file.Open(GamePath(SavePath, name, ".sav")), 0);
        std::vector<uint8_t> bytes(file.FileSize());
        REQUIRE_EQ(file.Read(bytes), static_cast<int32_t>(bytes.size()));
        return bytes;
    }

    /// <summary>
    /// The damaged saves a player's folder can hold, by name: an empty file, a foreign one, a packet file whose settings
    /// aren't a FIT file, one cut short inside its settings (its points gone), one naming no mission, and ones naming a
    /// campaign the game hasn't and missions their campaign hasn't (below it, and past it).
    /// </summary>
    std::vector<std::string> WriteDamagedSaves()
    {
        std::vector<std::string> names;
        const auto named = [&names](std::string_view name) -> std::string_view { return names.emplace_back(name); };

        WriteSaveFile(named("Damaged, empty"), {});
        std::vector<uint8_t> foreign(ForeignBytes);

        for (size_t index = 0; index < foreign.size(); index++)
        {
            foreign[index] = static_cast<uint8_t>(ForeignStart + ForeignStep * index);
        }

        WriteSaveFile(named("Damaged, foreign"), foreign);
        WriteSettingsSave(named("Damaged, not settings"),
                          std::string_view(reinterpret_cast<const char*>(foreign.data()), foreign.size()));
        WriteSettingsSave("Damaged, short", SettingsOf(0, 0));
        std::vector<uint8_t> whole = SaveFileBytes(named("Damaged, short"));
        REQUIRE(whole.size() > ShortBy);
        whole.resize(whole.size() - ShortBy);
        WriteSaveFile("Damaged, short", whole);
        WriteSettingsSave(named("Damaged, no mission"), SettingsOf(0, std::nullopt));
        WriteSettingsSave(named("Damaged, campaign"), SettingsOf(NoSuchCampaign, 0));
        WriteSettingsSave(named("Damaged, mission below"), SettingsOf(0, -1));
        WriteSettingsSave(named("Damaged, mission past"), SettingsOf(0, NoSuchMission));
        return names;
    }
}

/// <summary>
/// Damaged saves in the save folder (a player's, or one a test left: the refused test's naming the campaign's end, which
/// tripped 1998's load and save screens' asserts in every later test of its worker as each start made them, 24 Nov)
/// don't stop the menus reading the others: each is logged by its name, kept off CONTINUE and CAMPAIGNS, and listed by
/// its name alone, on LOAD GAME (whose LOAD says it couldn't be loaded) and 1998's screens. The good save beside them
/// still shows and plays. They're there before the main menu first shows.
/// </summary>
TEST_CASE_ISOLATED(
    "game: damaged saves are left off CONTINUE and CAMPAIGNS and named on LOAD GAME; the rest still play")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    std::vector<std::string> damaged;
    REQUIRE(MCTestGame::StartLogistics(
        [&]
        {
            pinned.emplace();
            damaged = WriteDamagedSaves();
        }));
    Settle();
    std::shared_ptr<MCLogistics> logistics = GlobalLog();
    // As the game starts: no CONTINUE (no save can be read).
    CHECK(MCTestGuest::Panel(MCMainPanel::Main).ContinueLine().empty());

    // A good save, older than the damaged ones, and the game's own save of the campaign's end (the refused test's).
    NewCampaign();
    Settle();
    const int32_t goodMission = logistics->CurrentMission;
    REQUIRE_EQ(logistics->SaveCampaign(GoodSave), 0);
    std::filesystem::last_write_time(MCFileSystem::Resolve(GamePath(SavePath, GoodSave, ".sav")),
                                     std::filesystem::file_time_type::clock::now() -
                                         std::chrono::seconds(GoodSaveHoursAgo * SecondsPerHour));
    logistics->CurrentMission = static_cast<int32_t>(Mission()->Scenarios.size());
    REQUIRE_EQ(logistics->SaveCampaign("Damaged, the campaign's end"), 0);
    damaged.emplace_back("Damaged, the campaign's end");
    logistics->CurrentMission = goodMission;

    // The main menu as a start finds it (no campaign loaded): CONTINUE the good save.
    logistics->SetUpMainScreen();
    Settle();
    logistics->CurrentMission = -1;
    MCTestGuest::Panel(MCMainPanel::Main).Refresh();
    Settle();
    MCSaves& saves = MCSaves::Game();
    REQUIRE(saves.Latest().has_value());
    CHECK_EQ(saves.Latest()->get().Name, std::string(GoodSave));
    CHECK_EQ(MCTestGuest::Panel(MCMainPanel::Main).ContinueLine(), "Original campaign · Operation 1, Mission 1");

    for (const std::string& name : damaged)
    {
        MCTest::Scope entry(name);
        const MCOptionalRef<const MCSaves::MCSave> save = saves.Find(name);
        REQUIRE(save.has_value());
        CHECK(!save->get().Read);
    }

    // CAMPAIGNS: the original's CONTINUE the good save; the expansion not started.
    const MCMainMenuModel::MCCampaignList campaigns = MCMainMenuModel::Campaigns();
    REQUIRE_EQ(campaigns.Campaigns.size(), size_t{2});
    CHECK_EQ(campaigns.Campaigns[0].Name, "MechCommander");
    CHECK_EQ(campaigns.Campaigns[0].Played, "Operation 1, Mission 1");
    CHECK_EQ(campaigns.Campaigns[0].Latest, std::string(GoodSave));
    CHECK_EQ(campaigns.Campaigns[1].Name, "Desperate Measures");
    CHECK_EQ(campaigns.Campaigns[1].Played, std::string(MCMainMenuModel::NotStarted));
    CHECK(campaigns.Campaigns[1].Latest.empty());

    // LOAD GAME: MechCommander's saves, the damaged ones too (they can't tell their campaign) by name alone; LOAD on one
    // says it couldn't be loaded. (The main menu's change goes by real time: ended first, however fast the frames ran.
    // From Lukas-tek-no-logic's Linux build, pull request 7.)
    REQUIRE(MCTestGuest::SettleUntil([] { return !MCScreenChange::Running(); }));
    REQUIRE(MCScreenFlow::Open(MCMenuScreens::Load()));
    Settle();
    REQUIRE(MCSavesMenu::Screen().has_value());
    MCSavesScreen& loadGame = MCSavesMenu::Screen()->get();
    REQUIRE_EQ(loadGame.Saves().size(), damaged.size() + 1);

    for (size_t row = 0; row < loadGame.Saves().size(); row++)
    {
        MCTest::Scope entry(loadGame.Saves()[row]);
        // A named save is listed by its name too, as every save the game can read; only it has its facts.
        const bool good = loadGame.Saves()[row] == GoodSave;
        CHECK_EQ(loadGame.Rows()[row].Mission, loadGame.Saves()[row]);
        CHECK_EQ(!loadGame.Rows()[row].When.empty(), good);
    }

    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Settle();
    LoadFromScreen("Damaged, the campaign's end");
    REQUIRE(loadGame.Dialog());
    CHECK(loadGame.Dialog()->Shown());
    CHECK_EQ(loadGame.Dialog()->Saying().Question, std::string(MCSavesMenu::RefusedText));
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Settle();
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Settle();

    // The good one plays.
    LoadFromScreen(GoodSave);
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    CHECK_EQ(logistics->CurrentMission, goodMission);
    logistics->SetUpMainScreen();
    Settle();
}

namespace
{
    /// <summary>
    /// A new campaign saved as <paramref name="name"/> with spare mechs making <paramref name="units"/> units (as a
    /// player with MoreUnits buys, or a mission's salvage brings), the inventory sold off since, then loaded from the
    /// load screen as a player does: its briefing comes up.
    /// </summary>
    void LoadCampaignOwning(std::string_view name, int32_t units)
    {
        NewCampaign();
        Settle();
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        MCTestGame::OwnUnits(units);
        REQUIRE_EQ(NumUnits(), units);
        REQUIRE_EQ(logistics->SaveCampaign(name), 0);
        logistics->MechList->Clear();
        LoadFromScreen(name);
        REQUIRE(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    }

    /// <summary>
    /// BRIEFING's BEGIN MISSION, refused with <paramref name="units"/> owned over the limit of <paramref name="most"/>: no
    /// mission, and the message saying how many units to sell first.
    /// </summary>
    void BeginRefused(MCCampaignScreen& screen, int32_t units, int32_t most)
    {
        REQUIRE(MCRemadeTest::Press(screen, "begin"));
        Settle();
        CHECK(Scenario() == nullptr);
        MCRemadeTest::CloseDialog(MCFormatPrintf(LoadGameString(0x373, 0xfe), units, most, units - most));
    }

    /// <summary>Spare mechs sold off (the inventory's first) until the player owns <paramref name="units"/>.</summary>
    void SellDownTo(int32_t units)
    {
        while (NumUnits() > units)
        {
            REQUIRE_EQ(GlobalLog()->MechList->RemoveMech(0), 0);
        }
    }

    /// <summary>Save <paramref name="name"/>'s files deleted.</summary>
    void RemoveSave(std::string_view name)
    {
        MCFileSystem::RemoveFile(GamePath(SavePath, name, ".sav"));
        MCFileSystem::RemoveFile(GamePath(SavePath, name, ".pur"));
    }
}

/// <summary>
/// Port-only (MoreUnits): with MoreUnits a save holding more than the original's 50 units loads whole, the shop has
/// room for more, and BRIEFING's BEGIN MISSION starts the mission; past 200 (a mission's salvage can take it there) BEGIN
/// MISSION asks to sell down to 200 first.
/// </summary>
TEST_CASE_ISOLATED("game: with MoreUnits a save holding more than 50 units is bought into and launched")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Save = "p3moreunits";
    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    GMoreUnits = 1;
    LoadCampaignOwning(Save, 201);
    RemoveSave(Save);
    CHECK_EQ(NumUnits(), 201);
    MCCampaignScreen& screen = ShowDeploy();
    DeployFirstReady(screen);
    BeginRefused(screen, 201, 200);

    // Sold down to 60: room in the shop for 140 more, and the mission starts.
    SellDownTo(60);
    CHECK_EQ(MaxPurchase(-1), 140);
    CHECK(NumUnits() < MaxUnits());
    CHECK(BeginMission(screen));
}

/// <summary>
/// A save holding more units than the original's 50 (60: one made with MoreUnits, loaded without it or by an older
/// build) loads whole, as the original's did a save taken past its limit by salvage: the shop sells nothing more, and
/// BRIEFING's BEGIN MISSION asks to sell down to 50 first, then starts the mission.
/// </summary>
TEST_CASE_ISOLATED("game: without MoreUnits a save holding more than 50 units launches once sold down to 50")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Save = "p3overlimit";
    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    REQUIRE_EQ(GMoreUnits, 0);
    LoadCampaignOwning(Save, 60);
    RemoveSave(Save);
    CHECK_EQ(NumUnits(), 60);
    CHECK(NumUnits() >= MaxUnits());
    MCCampaignScreen& screen = ShowDeploy();
    DeployFirstReady(screen);
    BeginRefused(screen, 60, 50);
    SellDownTo(50);
    CHECK(BeginMission(screen));
}

TEST_CASE_ISOLATED("game: the mission's start file puts the deployed mech and its pilot at the drop zone")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    NewCampaign();
    Settle();
    std::shared_ptr<MCLogistics> logistics = GlobalLog();
    std::shared_ptr<MCLogMech> mech;
    REQUIRE_EQ(logistics->ForceMechList->GetMechInfo(0, mech), 0);
    REQUIRE(mech->PilotIndex >= 0);
    std::shared_ptr<MCLogWarrior> pilot;
    REQUIRE_EQ(logistics->AssignedWarriorList->GetWarriorInfo(mech->PilotIndex, pilot), 0);
    REQUIRE(logistics->LocalDropSlot[0]);

    // The force's first mech in the first lance's first slot.
    logistics->DeploySlots[0][0].Unit = 0;
    mech->Deployed = true;
    const std::string scenario = Mission()->Scenarios[static_cast<size_t>(Mission()->CurrentScenario)];
    REQUIRE_EQ(logistics->PrepareScenario(scenario, "p3plain"), 0);
    const MCBuildingLabel label{.PartId = 0x1000, .Text = "West Pump"};
    const MCNamedBuilding named(scenario, label);
    REQUIRE_EQ(logistics->PrepareScenario(scenario, "p3start"), 0);
    // Its map maker's names for buildings go with it, and are all that a mission without them doesn't have.
    CHECK(MCNamedBuilding::InStart("p3start") == std::vector{label});
    std::string unnamed = MCNamedBuilding::StartText("p3start");
    const std::string names = "\r\n" + MCNamedBuilding::BlockOf(label);
    const size_t at = unnamed.find(names);
    REQUIRE(at != std::string::npos);
    CHECK(MCNamedBuilding::StartText("p3plain") == unnamed.erase(at, names.size()));

    MCFitIniFile start;
    REQUIRE_EQ(start.Open(GamePath(SaveTempPath, "p3start", ".fit")), 0);
    REQUIRE_EQ(start.SeekBlock("Parts"), 0);
    const auto numParts = start.Read<uint32_t>("NumParts");
    REQUIRE(numParts.has_value());
    REQUIRE_EQ(start.SeekBlock("Warriors"), 0);
    const auto numWarriors = start.Read<uint32_t>("NumWarriors");
    REQUIRE(numWarriors.has_value());

    // The mech is the last part: player controlled, a mech, from the profile written for the first deployed unit
    // (mech0000; its pilot's is warr0000), at the zone plus the slot's offset.
    const uint32_t part = *numParts;
    REQUIRE_EQ(start.SeekBlock(std::format("Part{}", part)), 0);
    CHECK_EQ(start.Read<uint32_t>("ControlType").value_or(0), 2u);
    CHECK_EQ(start.Read<uint32_t>("ControlDataType").value_or(0), 1u);
    CHECK_EQ(start.Read<uint32_t>("ObjectNumber").value_or(0), mech->Chassis);
    CHECK_EQ(start.Read<std::string>("ObjectProfile").value_or(""), std::string("mech0000"));
    CHECK_EQ(start.Read<float>("PositionX").value_or(0.0f),
             logistics->DeploySlotPlacements[0][0].OffsetX + logistics->DropZonePositions[0].X);
    CHECK_EQ(start.Read<float>("PositionY").value_or(0.0f),
             logistics->DeploySlotPlacements[0][0].OffsetY + logistics->DropZonePositions[0].Y);
    CHECK_EQ(start.Read<int32_t>("Active").value_or(0), 1);
    CHECK_EQ(mech->PartNumber, static_cast<int32_t>(part));

    // Its pilot is the last warrior, with the profile written for it and the pilot's brain.
    CHECK_EQ(start.Read<uint32_t>("Pilot").value_or(0), *numWarriors);
    REQUIRE_EQ(start.SeekBlock(std::format("Warrior{}", *numWarriors)), 0);
    CHECK_EQ(start.Read<std::string>("Profile").value_or(""), std::string("warr0000"));
    CHECK_EQ(start.Read<std::string>("Brain").value_or(""), pilot->Brain);

    // The player's commander has one group: that mech.
    REQUIRE_EQ(start.SeekBlock("Commander0Group:0"), 0);
    const auto mates = start.ReadArray<int32_t>("Mates");
    REQUIRE(mates.has_value());
    REQUIRE_EQ(mates->size(), 12u);
    CHECK_EQ((*mates)[0], static_cast<int32_t>(part));
    CHECK_EQ((*mates)[1], 0);
    CHECK_EQ(start.SeekBlock("Commander0Group:1"), BLOCK_NOT_FOUND);
}

/// <summary>
/// OB-275: a won mission's gifted pilot whom the player has already (on the roster, or given by an earlier gift of the
/// same mission) stays out of its results, and the gifted mech comes back without a pilot. The results match their
/// pilots to the roster by callsign, so the original's second copy overwrote the player's own, and the next briefing's
/// load found a mech whose pilot slot pointed past the list (Prometheus's 64th mission, BURNOUT given again).
/// </summary>
TEST_CASE("logistics: a mission's gifted pilot the player has already isn't given again (OB-275)")
{
    const std::vector<std::string> roster = {"HAWK", "BURNOUT", "ROOSTER"};
    // BURNOUT is the player's; LANCER is new, then given again; ISIS is new.
    const std::vector<std::string> gifts = {"BURNOUT", "LANCER", "LANCER", "ISIS"};
    const std::vector<bool> withRoster = {true, false, true, false};
    const std::vector<bool> withoutRoster = {false, false, true, false};
    CHECK_EQ(MCMissionLogisticsBridge::GiftsHadAlready(roster, gifts), withRoster);
    CHECK(MCMissionLogisticsBridge::GiftsHadAlready(roster, {}).empty());
    CHECK_EQ(MCMissionLogisticsBridge::GiftsHadAlready({}, gifts), withoutRoster);
}

/// <summary>
/// OB-283: a force mech without a MechWarrior (its pilot taken out on the 'MECH BAY, the mech left in the force) stays
/// in the force when a mission's results release the mechs whose pilots ejected or died. The original read its pilot
/// (none) as the first pilot, so it left in that pilot's place, the pilot's own mech stayed in the force without one,
/// and the game could crash (here it did, on a pilot it no longer had). First found by bertbargo1-YES's
/// MechCommanderCoop.
/// </summary>
TEST_CASE_ISOLATED("logistics: a mission's results release the mechs of ejected and dead pilots, never a pilotless "
                   "one (OB-283)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    NewCampaign();
    Settle();
    MCLogistics& logistics = *GlobalLog();
    REQUIRE(logistics.ForceMechList->GetMechCount() >= 3);
    // The first force mech's MechWarrior leaves it for the spares; the mech stays in the force.
    const std::shared_ptr<MCLogMech> pilotless = logistics.ForceMechList->Mechs.front();
    REQUIRE(MCMechBay::PilotOut(*pilotless) != nullptr);
    REQUIRE(pilotless->PilotIndex < 0);
    const auto flownBy = [&logistics](int32_t pilotIndex)
    {
        const auto found = std::ranges::find(logistics.ForceMechList->Mechs, pilotIndex, &MCLogMech::PilotIndex);
        REQUIRE(found != logistics.ForceMechList->Mechs.end());
        return *found;
    };

    // The first pilot ejected and lives; the second died.
    const std::shared_ptr<MCLogMech> ejectedMech = flownBy(0);
    const std::shared_ptr<MCLogMech> deadMech = flownBy(1);
    const std::shared_ptr<MCLogWarrior> ejected = logistics.AssignedWarriorList->Warriors[0];
    const std::shared_ptr<MCLogWarrior> dead = logistics.AssignedWarriorList->Warriors[1];
    ejected->Ejected = true;
    REQUIRE(ejected->Health > 0.0f);
    dead->Health = 0.0f;
    logistics.ReleaseFallen();
    // Both pilots' mechs go to the mech bay, the pilots to the pilots' list; the pilotless mech stays.
    CHECK(std::ranges::contains(logistics.ForceMechList->Mechs, pilotless));
    CHECK(pilotless->PilotIndex < 0);
    CHECK(std::ranges::contains(logistics.MechList->Mechs, ejectedMech));
    CHECK(std::ranges::contains(logistics.MechList->Mechs, deadMech));
    CHECK(std::ranges::contains(logistics.WarriorList->Warriors, ejected));
    CHECK(std::ranges::contains(logistics.WarriorList->Warriors, dead));
}

/// <summary>
/// OB-273: a mission's results save takes the campaign's name for the mission, which the next mission's load reads,
/// not its script's: X-Ray Remastered's PARedux runs the expansion's MCXS0404, and its results went where the campaign
/// never looked. Outside the campaign's list (none playing), the script's name, as the original's.
/// </summary>
TEST_CASE("mission: a mission's results save is named as its campaign names the mission (OB-273)")
{
    const std::vector<std::string> scenarios = {"MCXS0403", "PARedux", "471b94a0_547e_11d5_bd33_00a0cc360eca"};
    CHECK_EQ(MCMission::ResultsName(scenarios, 1, "MCXS0404"), "PARedux");
    CHECK_EQ(MCMission::ResultsName(scenarios, 0, "MCXS0403"), "MCXS0403");
    CHECK_EQ(MCMission::ResultsName(scenarios, -1, "MCXS0404"), "MCXS0404");
    CHECK_EQ(MCMission::ResultsName(scenarios, 3, "MCXS0404"), "MCXS0404");
    CHECK_EQ(MCMission::ResultsName({}, 0, "MCXS0404"), "MCXS0404");
}

namespace
{
    /// <summary>The tools' frame, the original's 15 a second.</summary>
    constexpr float ToolFrameSeconds = 1.0f / 15.0f;
    /// <summary>The tools' frames a second.</summary>
    constexpr int32_t ToolFramesPerSecond = 15;
    /// <summary>The seconds a tool plays a mission by default: a minute.</summary>
    constexpr int32_t DefaultPlaySeconds = 60;
    /// <summary>The seconds between a tool's lines while a mission plays.</summary>
    constexpr int32_t ProgressSeconds = 10;
    /// <summary>The result a won mission ends with (above 3 a win).</summary>
    constexpr uint32_t WonResult = 4;
    /// <summary>The bytes of a megabyte, for the tools' lines.</summary>
    constexpr double ToolBytesPerMb = 1024.0 * 1024.0;
    /// <summary>A gigabyte's bytes as a shift (--campaign-memory, --campaign-card).</summary>
    constexpr int BytesPerGbShift = 30;
    /// <summary>The most frames a mission's load (its screen change and start-up) takes before a tool gives up.</summary>
    constexpr int32_t MostFramesToLoad = 3000;
    /// <summary>The most frames the next briefing takes to come up after a won mission's results close.</summary>
    constexpr int32_t MostFramesToBriefing = 600;
    /// <summary>The frames a tool keeps the results screen up for: two seconds drawn.</summary>
    constexpr int32_t ResultsFrames = 30;

    /// <summary>Option <paramref name="name"/> as a whole number, else <paramref name="fallback"/>.</summary>
    int32_t NumberOption(std::string_view name, int32_t fallback)
    {
        const std::optional<std::string_view> given = MCTest::Option(name);
        int32_t number = fallback;

        if (given.has_value())
        {
            REQUIRE(std::from_chars(given->data(), given->data() + given->size(), number).ec == std::errc());
        }

        return number;
    }

    /// <summary>How many of <paramref name="team"/>'s units are in play (not disabled).</summary>
    int32_t UnitsInPlay(const std::shared_ptr<MCTeam>& team)
    {
        if (team == nullptr)
        {
            return 0;
        }

        int32_t count = 0;

        for (const std::shared_ptr<MCMover>& mover : team->GetRoster())
        {
            count += mover != nullptr && mover->IsDisabled() == 0 ? 1 : 0;
        }

        return count;
    }

    /// <summary>
    /// The main camera over the player's first unit in play, a few frames drawn: a battle shot shows the force, not
    /// the fog where the camera last was.
    /// </summary>
    void LookAtForce()
    {
        constexpr int32_t FramesToDraw = 4;
        const std::shared_ptr<MCTeam> team = HomeTeam();
        const std::shared_ptr<MCCamera> camera = ActiveMainCamera();

        if (team == nullptr || camera == nullptr)
        {
            return;
        }

        for (const std::shared_ptr<MCMover>& mover : team->GetRoster())
        {
            if (mover != nullptr && mover->IsDisabled() == 0)
            {
                camera->SetPosition(mover->GetPosition());
                break;
            }
        }

        for (int32_t frame = 0; frame < FramesToDraw; frame++)
        {
            MCTestGame::RunFrame(ToolFrameSeconds);
        }
    }

    /// <summary>
    /// The player's units sent at the enemy's nearest (MCBusyBattle::AttackNearest). With <c>--campaign-jumps yes</c>,
    /// each 'Mech that can jump jumps toward it instead; with <c>--campaign-jump-falls yes</c> too, its pilot has no
    /// jumping skill, so a landing's piloting roll fails, as a poor jumper's does: a check's falls after a jump.
    /// </summary>
    void SendAtNearest()
    {
        const bool jumps = MCTest::Option("campaign-jumps") == std::optional<std::string_view>("yes");
        const bool falls = MCTest::Option("campaign-jump-falls") == std::optional<std::string_view>("yes");
        const auto [jumped, canJump] = MCBusyBattle::AttackNearest(jumps, falls);
        std::cout << std::format("  jumps: {} ordered, of {} 'Mechs that can jump\n", jumped, canJump);
    }

    /// <summary>A stock as the store shows it: a count, "sold out" at none, "unlimited" below none.</summary>
    std::string StockText(int32_t stock)
    {
        return stock < 0 ? std::string("unlimited") : stock == 0 ? std::string("sold out") : std::to_string(stock);
    }

    /// <summary>
    /// A line naming what the briefing's store sells (a fan campaign's store that sells nothing it means to: a forum
    /// report, 4 Dec, of Prometheus's vehicles): how many 'Mechs are on sale of those listed, and each vehicle's stock.
    /// </summary>
    void PrintStore(std::string_view label)
    {
        const MCLogistics& logistics = *GlobalLog();
        int32_t mechsOnSale = 0;

        for (const std::shared_ptr<MCPurMech>& mech : logistics.PurMechList->Mechs)
        {
            mechsOnSale += std::ranges::any_of(mech->Variants, [](const std::unique_ptr<MCPurMechData>& variant)
                                               { return variant != nullptr && variant->NumAvailable != 0; })
                               ? 1
                               : 0;
        }

        std::string vehicles;

        for (const std::shared_ptr<MCPurVehicle>& vehicle : logistics.PurVehicleList->Vehicles)
        {
            vehicles += std::format("{}{} {}", vehicles.empty() ? "" : ", ", vehicle->Data->Name,
                                    StockText(vehicle->Data->NumAvailable));
        }

        std::cout << std::format("  {}: store: {} of {} 'Mechs on sale; {} vehicles: {}\n", label, mechsOnSale,
                                 logistics.PurMechList->Mechs.size(), logistics.PurVehicleList->Vehicles.size(),
                                 vehicles.empty() ? std::string("none") : vehicles);
    }

    /// <summary>
    /// A line counting the player's MechWarriors, alive and not sold back, naming any callsign held twice (OB-275: a
    /// mission's gift of a pilot the player had), and the 'Mechs that joined the 'Mech bay since <paramref name="bay"/>,
    /// which then holds the bay's 'Mechs.
    /// </summary>
    void PrintRoster(std::string_view label, std::vector<std::string>& bay)
    {
        const MCLogistics& logistics = *GlobalLog();
        std::map<std::string, int32_t> callsigns;
        int32_t pilots = 0;

        auto countList = [&callsigns, &pilots](const MCLogWarriorList& list)
        {
            for (const std::shared_ptr<MCLogWarrior>& warrior : list.Warriors)
            {
                if (!warrior->Sold && 0.0f < warrior->Health)
                {
                    ++callsigns[warrior->Callsign];
                    ++pilots;
                }
            }
        };

        countList(*logistics.WarriorList);
        countList(*logistics.AssignedWarriorList);
        std::string twice;

        for (const auto& [callsign, count] : callsigns)
        {
            if (1 < count)
            {
                twice += std::format("{}{} x{}", twice.empty() ? "" : ", ", callsign, count);
            }
        }

        std::vector<std::string> now;

        for (const std::shared_ptr<MCLogMech>& mech : logistics.MechList->Mechs)
        {
            now.push_back(mech->MechName);
        }

        std::ranges::sort(now);
        std::vector<std::string> joined;
        std::ranges::set_difference(now, bay, std::back_inserter(joined));
        std::string joinedText;

        for (const std::string& name : joined)
        {
            joinedText += std::format("{}{}", joinedText.empty() ? "" : ", ", name);
        }

        std::cout << std::format("  {}: roster: {} MechWarriors, {}; 'Mech bay: {}, joined: {}\n", label, pilots,
                                 twice.empty() ? std::string("none twice") : "twice: " + twice, now.size(),
                                 joinedText.empty() ? std::string("none") : joinedText);
        bay = std::move(now);
    }

    /// <summary>A line naming the scenario playing, its objectives and both sides' units in play.</summary>
    void PrintScenario(std::string_view label)
    {
        const MCObjectiveList& objectives = Scenario()->Objectives;
        std::cout << std::format(
            "  {}: {} objectives, the player's {} units and the enemy's {} in play, {} kept back for its script\n",
            label, objectives.Count(), UnitsInPlay(HomeTeam()), UnitsInPlay(MCBusyBattle::EnemyTeam()),
            Scenario()->CreatedParts.size());

        for (int32_t at = 0; at < objectives.Count(); ++at)
        {
            std::cout << std::format("    objective {}: \"{}\" (type {})\n", at + 1, objectives[at].Name,
                                     objectives.Type(at));
        }
    }

    /// <summary>
    /// With <c>--solo-carried yes</c>, a line for each of a side's units in play: its weapons (by their master ids, with
    /// their body locations and ammunition left), how many have fired, and its other sensors.
    /// </summary>
    void PrintCarried(std::string_view label, std::string_view when)
    {
        if (MCTest::Option("solo-carried") != "yes")
        {
            return;
        }

        for (const std::shared_ptr<MCTeam>& team : {HomeTeam(), MCBusyBattle::EnemyTeam()})
        {
            for (const std::shared_ptr<MCMover>& mover : team->GetRoster())
            {
                if (mover == nullptr)
                {
                    continue;
                }

                std::string carried;
                int32_t fired = 0;

                for (size_t item = 0; item < mover->Inventory.size(); item++)
                {
                    const MCInventoryItem& part = mover->Inventory[item];
                    const MCMasterComponent& component = MasterComponentList[part.MasterID];

                    if (IsWeapon(component.Form))
                    {
                        const int32_t rounds = UsesAmmo(part.MasterID)
                                                   ? mover->AmmoTypeTotal[static_cast<size_t>(part.AmmoIndex)].CurAmount
                                                   : 0;
                        carried += std::format(" {}@{}{}", component.Name, part.BodyLocation,
                                               UsesAmmo(part.MasterID) ? std::format("({})", rounds) : "");
                        fired += part.ReadyTime > 0.0f ? 1 : 0;
                    }
                    else if (IsEquipment(component.Form))
                    {
                        carried += std::format(" +{}", component.Name);
                    }
                }

                std::cout << std::format("  {}: {}: {} {}:{}; {} weapons fired\n", label, when,
                                         team == HomeTeam() ? "player's" : "enemy's", mover->GetIfaceName(), carried,
                                         fired);
            }
        }
    }

    /// <summary>
    /// With HD on, the mission's fill on the GPU <paramref name="when"/> (MCHdArt::GpuFillNow): whether the whole mission
    /// fits, its frames asked for and up, those waiting in the slots, the opening's walk, and the HD pictures' bytes on
    /// the GPU (the memory ledger's).
    /// </summary>
    void PrintGpuFill(std::string_view label, std::string_view when)
    {
        if (!MCTest::Option("campaign-hd").has_value())
        {
            return;
        }

        const MCHdArt::GpuFill fill = MCHdArt::GpuFillNow();
        std::cout << std::format(
            "  {}: the GPU fill {}: {}, {:.0f} MB for the mission, {} frames asked, {} up ({:.0f} MB), "
            "{} waiting, {}reading; the opening {} asked ({:.0f} MB), {}; the player's mechs' "
            "part archives {}; the HD pictures on the GPU {:.0f} MB\n",
            label, when, fill.Fits ? "fits" : "doesn't fit", static_cast<double>(fill.MissionBytes) / ToolBytesPerMb,
            fill.Asked, fill.Up, static_cast<double>(fill.UpBytes) / ToolBytesPerMb, fill.Waiting,
            fill.Reading ? "" : "not ", fill.OpeningAsked, static_cast<double>(fill.OpeningBytes) / ToolBytesPerMb,
            fill.OpeningDone ? "walked" : "not walked", MCHdArt::OpeningLance().size(),
            static_cast<double>(MCMemoryLedger::Of(MCMemoryLedger::MCHolder::GpuHdPictures).Payload) / ToolBytesPerMb);
    }

    /// <summary>Frame <paramref name="frame"/>'s orders in a walked mission, at <paramref name="rate"/> a second.</summary>
    void OrderAt(int32_t rate, int32_t frame)
    {
        if (frame % (ProgressSeconds * rate) == 0)
        {
            SendAtNearest();
        }
    }

    void PlayFrame(int32_t rate, int32_t frame)
    {
        OrderAt(rate, frame);
        MCTestGame::RunFrame(1.0f / static_cast<float>(rate));
    }

    /// <summary>The mission up as its kept saves are named: its campaign's package and its scenario.</summary>
    std::string KeptName()
    {
        const std::string& scenario = Mission()->Launch()->get().Scenario;
        const std::optional<std::string> package = MCFanCampaign::InPlayId();
        return package.has_value() ? std::format("{} {}", *package, scenario) : scenario;
    }

    /// <summary>
    /// The scenario playing played for <paramref name="seconds"/> of game time, the player's units sent at the nearest
    /// enemy every ten seconds, a line each time; it may end itself first (its script's win or loss).
    /// </summary>
    /// <returns>Whether it was still playing at the end.</returns>
    bool PlayFor(int32_t seconds, std::string_view label)
    {
        // With --campaign-hz <n>, frames of 1/n s, each given 1/n s of the clock as a display of that rate shows them
        // (the readers' time between frames a player's); without, the tool's frames of 1/15 s, each as soon as the last.
        const std::optional<std::string_view> hzOption = MCTest::Option("campaign-hz");
        const int32_t hz = NumberOption("campaign-hz", ToolFramesPerSecond);
        REQUIRE(hz > 0);
        const auto period = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(1.0 / static_cast<double>(hz)));
        auto next = std::chrono::steady_clock::now();

        const auto orders = [hz](int32_t frame) { OrderAt(hz, frame); };

        // With --campaign-saves <seconds> (SPEC-mission-save.md, "Every mission"), saves on the way, each then loaded and
        // played that long again, the last to the end.
        std::optional<MCSavedPlay::MCMoments> saves;

        if (MCTest::Option("campaign-saves").has_value())
        {
            saves.emplace([hz](int32_t frame) { PlayFrame(hz, frame); }, seconds * hz,
                          NumberOption("campaign-saves", 0) * hz);

            // With --campaign-saves-keep <folder>, each save kept there, for --mission-saves-load.
            if (const std::optional<std::string_view> folder = MCTest::Option("campaign-saves-keep");
                folder.has_value())
            {
                saves->KeepIn(MCFileSystem::FromUtf8(*folder), KeptName(), hz);
            }

            // (Compared by the scenario's name, which the label holds: "mission 19 (mis0402)".)
            if (const std::optional<std::string_view> why = MCTest::Option("campaign-saves-why");
                why.has_value() && label.contains(*why))
            {
                saves->KeepListings();
            }
        }

        // With --campaign-fits <n>, the battle written after every nth frame: would each load?
        const int32_t fitsEvery = NumberOption("campaign-fits", 0);

        for (int32_t frame = 0; frame < seconds * hz; ++frame)
        {
            if (Scenario() == nullptr || Mission()->State != MCMissionState::Scenario)
            {
                std::cout << std::format("  {}: the mission ended itself after {} s, {}\n", label, frame / hz,
                                         ScenarioResult >= WonResult ? "won" : "lost");
                return false;
            }

            orders(frame);

            if (hzOption.has_value() && fitsEvery == 0)
            {
                std::this_thread::sleep_until(next);
                next = std::max(next + period, std::chrono::steady_clock::now());
            }

            MCTestGame::RunFrame(1.0f / static_cast<float>(hz));

            if (saves.has_value())
            {
                saves->Played(frame);
            }

            if (fitsEvery > 0 && frame % fitsEvery == 0 && Scenario() != nullptr &&
                Mission()->State == MCMissionState::Scenario)
            {
                CHECK(MCSavedPlay::Fits(MCBattleSave::Written(), std::format("{}, frame {}", label, frame)));
            }

            if (frame + 1 == hz)
            {
                PrintGpuFill(label, "after a second of play");
            }

            if ((frame + 1) % (ProgressSeconds * hz) == 0 && Scenario() != nullptr)
            {
                std::cout << std::format("  {}: {} s, the player's {} units and the enemy's {} in play\n", label,
                                         (frame + 1) / hz, UnitsInPlay(HomeTeam()),
                                         UnitsInPlay(MCBusyBattle::EnemyTeam()));
            }
        }

        PrintGpuFill(label, "at play's end");

        if (saves.has_value())
        {
            CHECK(saves->Replay(label));
        }

        return true;
    }

    /// <summary>The mission playing (or just ended by its script) ended as won, and frames until its results are up.</summary>
    /// <returns>Whether the results came up.</returns>
    bool WinToResults()
    {
        if (Mission()->State == MCMissionState::Scenario)
        {
            ScenarioResult = WonResult;
            Mission()->EndScenarioRequested = -1;
        }

        for (int32_t frame = 0; frame < MostFramesToResults && Mission()->State != MCMissionState::Results; frame++)
        {
            MCTestGame::RunFrame(ToolFrameSeconds);
        }

        if (Mission()->State != MCMissionState::Results)
        {
            return false;
        }

        for (int32_t frame = 0; frame < ResultsFrames; frame++)
        {
            MCTestGame::RunFrame(ToolFrameSeconds);
        }

        return true;
    }

    /// <summary>
    /// The HD pack <c>--campaign-hd &lt;pack&gt;</c> names, on for the boot as a player's is, when given; else the game's
    /// own art. With <c>--campaign-next-starts off</c>, the frames a transition's next gesture and the gun up start on
    /// aren't read at the facings a turn comes to (MCHdArt::ReaderSettings::NextStartsAhead), and with
    /// <c>--campaign-moves-ahead off</c>, the player's mechs' aren't read by where their moves take them
    /// (MCHdArt::ReaderSettings::MovesAhead), to measure them (with no pack too). With
    /// <c>--campaign-memory &lt;GB&gt;</c>, the game plans as a machine with that much memory
    /// (MCMemoryRoom::SetMachineBytes: a memory tier's, as <c>-hdmemory</c>), and with <c>--campaign-card &lt;GB&gt;</c>
    /// as one drawing on a card of its own with that much (MCMemoryRoom::SetCardBytes, as <c>-hdcard</c>); both only
    /// with a pack.
    /// </summary>
    void BootWithHdOption()
    {
        const std::optional<std::string_view> pack = MCTest::Option("campaign-hd");
        const bool movesAhead = MCTest::Option("campaign-moves-ahead") != std::optional<std::string_view>("off");

        // Without a pack, the setting alone: what it changes with no HD art (nothing, as it reads only that).
        if (!pack.has_value())
        {
            MCTestGame::BootOptions.Started = [movesAhead]
            {
                MCHdArt::ReaderSettings settings = MCHdArt::GetReaderSettings();
                settings.MovesAhead = movesAhead;
                MCHdArt::SetReaderSettings(settings);
            };

            return;
        }

        const int32_t memoryGb = NumberOption("campaign-memory", 0);
        const int32_t cardGb = NumberOption("campaign-card", 0);
        REQUIRE(memoryGb >= 0);
        REQUIRE(cardGb >= 0);

        MCTestGame::BootOptions.Started = [folder = MCFileSystem::FromUtf8(*pack), memoryGb, cardGb, movesAhead]
        {
            if (memoryGb > 0)
            {
                MCMemoryRoom::SetMachineBytes(static_cast<uint64_t>(memoryGb) << BytesPerGbShift);
            }

            if (cardGb > 0)
            {
                MCMemoryRoom::SetCardBytes(static_cast<uint64_t>(cardGb) << BytesPerGbShift);
            }

            GHdArt = 1;
            MCHdArt::ReaderSettings settings = MCHdArt::GetReaderSettings();
            settings.Hold = true;
            settings.NextStartsAhead = MCTest::Option("campaign-next-starts") != std::optional<std::string_view>("off");
            settings.MovesAhead = movesAhead;
            MCHdArt::SetReaderSettings(settings);
            MCHdArt::SetPackFolder(folder);
        };
    }

    /// <summary>
    /// With <c>--campaign-framelog &lt;file&gt;</c> and <c>--campaign-trace &lt;file&gt;</c>, a walk's frame log
    /// (MCFrameLog: the fill's and the load's notes) and HD trace (MCHdArt::OpenTrace: each read asked, each frame's
    /// first use), open while it lives.
    /// </summary>
    class MCWalkLogs
    {
    public:
        MCWalkLogs()
        {
            if (const std::optional<std::string_view> log = MCTest::Option("campaign-framelog"); log.has_value())
            {
                REQUIRE(MCFrameLog::Open(MCFileSystem::FromUtf8(*log)));
            }

            // The frame log closed first when the trace fails, as the destructor doesn't run then.
            if (const std::optional<std::string_view> trace = MCTest::Option("campaign-trace"); trace.has_value())
            {
                const bool traced = MCHdArt::OpenTrace(MCFileSystem::FromUtf8(*trace));

                if (!traced)
                {
                    MCFrameLog::Close();
                }

                REQUIRE(traced);
            }
        }

        ~MCWalkLogs()
        {
            MCFrameLog::Close();
            MCHdArt::CloseTrace();
        }

        MCWalkLogs(const MCWalkLogs&) = delete;
        MCWalkLogs& operator=(const MCWalkLogs&) = delete;
        MCWalkLogs(MCWalkLogs&&) = delete;
        MCWalkLogs& operator=(MCWalkLogs&&) = delete;
    };

    /// <summary>The save holding the walk's campaign as NEW CAMPAIGN starts it: its starting force.</summary>
    constexpr std::string_view WalkStartSave = "campaign-walk-start";

    using MCTestGuest::NewFromCampaigns;

    /// <summary>
    /// LOAD GAME opened as the main menu opens it, the first campaign at its left listing a save named
    /// <paramref name="name"/> chosen, that save picked and LOAD pressed, as a player loads one: a save of another
    /// campaign's changes the data to it first (SPEC-campaigns.md).
    /// </summary>
    void LoadFromAll(std::string_view name)
    {
        MCSavesMenu::OpenLoad(std::nullopt);
        Settle();
        const MCOptionalRef<MCSavesScreen> screen = MCSavesMenu::Screen();
        REQUIRE(screen.has_value());
        const std::vector<std::string>& names = screen->get().Saves();
        auto found = std::ranges::find(names, name);

        for (int choice = 0; found == names.end() && static_cast<size_t>(choice) < screen->get().Choices().size();
             choice++)
        {
            screen->get().Choose(choice);
            found = std::ranges::find(names, name);
        }

        REQUIRE(found != names.end());
        screen->get().Pick(static_cast<int>(found - names.begin()));
        std::cout << std::format("  LOAD GAME ({}'s {} saves): {} picked, of {}\n",
                                 screen->get().Choices().at(static_cast<size_t>(screen->get().Chosen())).Name,
                                 names.size(), name, screen->get().PickedPackage().value_or("the release's own data"));
        screen->get().PressMain();
        Settle();
    }

    /// <summary>The data's name: the package in play's id, or the release's own.</summary>
    std::string DataInPlay()
    {
        return MCFanCampaign::InPlayId().value_or("the release's own");
    }

    /// <summary>
    /// The campaign at mission <paramref name="mission"/> with its starting force (<see cref="WalkStartSave"/>): saved
    /// there and loaded back (MCSaves' LoadSavedGameAhead and ShowSavedGame, at once), on its briefing.
    /// </summary>
    void JumpWithStartingForce(int32_t mission)
    {
        constexpr std::string_view JumpSave = "campaign-walk";
        REQUIRE(GlobalLog() != nullptr);
        LastLogisticsMissionState = 0;
        REQUIRE_EQ(GlobalLog()->LoadCampaign(WalkStartSave, ".sav", false, true), 0);
        GlobalLog()->CurrentMission = mission;
        REQUIRE_EQ(GlobalLog()->SaveCampaign(JumpSave), 0);
        LastLogisticsMissionState = 0;
        REQUIRE_EQ(GlobalLog()->LoadCampaign(JumpSave, ".sav", false, true), 0);
        GlobalLog()->SetUpBriefingScreen();
        Settle();
        REQUIRE_EQ(GlobalLog()->CurrentMission, mission);
    }
}

/// <summary>
/// Tool (Redux HD's fan campaigns' text pass, tools/fan-maps/campaign_files.py): <c>--briefing-parts &lt;list&gt;</c> reads
/// each briefing file the list names (a path a line) as the remade BRIEFING does (MCBriefingText::Read) and prints a line
/// each: its objectives and their time limits, the mission's time limit, the fire support, how many orders' paragraphs
/// and its warnings. A corrected briefing's line is compared with its original's: the words may change, the parts not.
/// <c>--mods-on 1</c> plays the game's own campaign with every mod in its Mods folder (SPEC-mods.md).
/// </summary>
TEST_CASE("tool: --briefing-parts prints the parts the remade BRIEFING reads from each briefing file listed")
{
    const std::optional<std::string_view> list = MCTest::Option("briefing-parts");

    if (!list.has_value())
    {
        return;
    }

    std::ifstream paths{std::filesystem::path(*list)};
    REQUIRE(paths.good());

    for (std::string path; std::getline(paths, path);)
    {
        if (path.empty())
        {
            continue;
        }

        std::ifstream file{std::filesystem::path(path), std::ios::binary};
        REQUIRE(file.good());
        const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        const MCBriefingText::MCRead read = MCBriefingText::Read(text);
        std::string limits;

        for (const MCBriefingText::MCObjective& objective : read.Objectives)
        {
            limits += std::format("[{}]", objective.TimeLimit);
        }

        const MCBriefingText::MCFireSupport support = read.FireSupport.value_or(MCBriefingText::MCFireSupport{});
        std::cout << std::format(
            "parts\t{}\tobjectives {} {}\ttime [{}]\tsupport {} {} {} {} {}\torders {}\twarnings [{}] {}\n", path,
            read.Objectives.size(), limits, read.TimeLimit, read.FireSupport.has_value(), support.SmallArtillery,
            support.LargeArtillery, support.SensorProbes, support.CameraDrones, read.Orders.size(), read.WarningsHead,
            read.Warnings.size());
    }
}

/// <summary>
/// Tool (Redux HD's fan campaigns' checks, tools/fan-maps/campaign_lint.py): <c>--briefing-json &lt;list&gt;</c> prints a
/// JSON line for each briefing file the list names (a path a line): what the remade BRIEFING shows of it (its title and
/// operation by the menus' names, each objective as the menus word it, the parts MCBriefingText::Read finds) and the
/// lines they're read from, the file's Latin-1 as UTF-8.
/// </summary>
TEST_CASE("tool: --briefing-json prints what the remade BRIEFING shows of each briefing file listed")
{
    const std::optional<std::string_view> list = MCTest::Option("briefing-json");

    if (!list.has_value())
    {
        return;
    }

    const auto utf8 = [](std::string_view latin1)
    {
        std::string out;

        for (const char c : latin1)
        {
            const auto byte = static_cast<unsigned char>(c);

            if (byte < 0x80)
            {
                out += c;
            }
            else
            {
                out += static_cast<char>(0xc0 | (byte >> 6));
                out += static_cast<char>(0x80 | (byte & 0x3f));
            }
        }

        return out;
    };

    const auto utf8All = [&utf8](const std::vector<std::string>& texts)
    {
        nlohmann::json all = nlohmann::json::array();

        for (const std::string& text : texts)
        {
            all.push_back(utf8(text));
        }

        return all;
    };

    std::ifstream paths{std::filesystem::path(*list)};
    REQUIRE(paths.good());

    for (std::string path; std::getline(paths, path);)
    {
        if (path.empty())
        {
            continue;
        }

        std::ifstream file{std::filesystem::path(path), std::ios::binary};
        REQUIRE(file.good());
        const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        const std::string name = std::filesystem::path(path).filename().string();
        const MCBriefingText::MCRead read = MCBriefingText::Read(text);
        const MCMissionNames::MCWritten written = MCMissionNames::FromBriefing(text);
        nlohmann::json out;
        out["path"] = utf8(path);
        out["title"] = utf8(MCMissionNames::Title(name, text, ""));
        out["operation"] = utf8(MCMissionNames::Operation(written.Operation));
        out["written"] = {{"operation", utf8(written.Operation)}, {"mission", utf8(written.Mission)}};
        out["objectives"] = nlohmann::json::array();

        for (size_t i = 0; i < read.Objectives.size(); ++i)
        {
            const MCBriefingText::MCObjective& objective = read.Objectives[i];
            out["objectives"].push_back(
                {{"text", utf8(objective.Text)},
                 {"shown", utf8(MCMissionNames::Objective(name, static_cast<int32_t>(i + 1), objective.Text))},
                 {"time", objective.TimeLimit}});
        }

        out["time"] = read.TimeLimit;
        out["support"] = nullptr;

        if (read.FireSupport.has_value())
        {
            out["support"] = {{"small", read.FireSupport->SmallArtillery},
                              {"large", read.FireSupport->LargeArtillery},
                              {"probes", read.FireSupport->SensorProbes},
                              {"drones", read.FireSupport->CameraDrones}};
        }

        out["orders"] = utf8All(read.Orders);
        out["warnings_head"] = utf8(read.WarningsHead);
        out["warnings"] = utf8All(read.Warnings);
        out["lines"] = nlohmann::json::array();

        for (const MCBriefingText::MCLine& line : MCBriefingText::Lines(text))
        {
            out["lines"].push_back({{"text", utf8(line.Text)}, {"centred", line.Centred}, {"tabbed", line.Tabbed}});
        }

        std::cout << "json\t" << out.dump() << '\n';
    }
}

namespace
{
    /// <summary>
    /// With <c>--campaign-first-uses &lt;file&gt;</c>, the first uses the game's thread made in mission
    /// <paramref name="mission"/>'s play (lib/MCFirstUse.h; a wait on HD art's readers is a read late) appended to the
    /// file, a line each: the data in play, the mission, the frame, the kind, its milliseconds, its bytes and what;
    /// their count by kind to the output. Without it, none taken.
    /// </summary>
    void ReportFirstUses(std::string_view label, std::string_view mission)
    {
        const std::optional<std::string_view> out = MCTest::Option("campaign-first-uses");

        if (!out.has_value())
        {
            return;
        }

        const std::vector<MCFirstUse> uses = MCFirstUses::Take();
        std::ofstream file(MCFileSystem::FromUtf8(*out), std::ios::app);
        REQUIRE(file.good());
        std::map<std::string_view, size_t> kinds;
        double ms = 0.0;

        for (const MCFirstUse& use : uses)
        {
            file << std::format("{}\t{}\t{}\t{}\t{:.3f}\t{}\t{}\n", DataInPlay(), mission, use.Frame,
                                MCFirstUses::KindName(use.Kind), use.Ms, use.Bytes, use.What);
            ++kinds[MCFirstUses::KindName(use.Kind)];
            ms += use.Ms;
        }

        std::string counts;

        for (const auto& [kind, count] : kinds)
        {
            counts += std::format(", {} {}", count, kind);
        }

        std::cout << std::format("  {}: {} first uses in play ({:.1f} ms){}, {} past the list\n", label, uses.size(),
                                 ms, counts, MCFirstUses::Dropped());
    }

    /// <summary>
    /// With <c>--campaign-briefing-hold yes</c>, BEGIN MISSION waits as a player reading the briefing does: until the hold
    /// has read every archive the mission's lists and its lance handed it (SPEC-memory.md's "From the briefing"), then a
    /// second of the briefing's frames for the GPU's fill beside it. Without it, no wait.
    /// </summary>
    void WaitAsBriefingRead(std::string_view label)
    {
        if (!MCTest::Option("campaign-briefing-hold").has_value())
        {
            return;
        }

        const auto holding = std::chrono::steady_clock::now();
        MCHdArt::WaitForHold();
        const std::chrono::duration<double> read = std::chrono::steady_clock::now() - holding;

        for (int32_t frame = 0; frame < ToolFramesPerSecond; frame++)
        {
            MCTestGame::RunFrame(ToolFrameSeconds);
        }

        std::cout << std::format("  {}: the hold read in {:.2f} s, {:.0f} MB held\n", label, read.count(),
                                 static_cast<double>(MCHdArt::HeldBytes()) / ToolBytesPerMb);
    }

    /// <summary>
    /// BEGIN MISSION on the briefing's deploy, then frames until the mission plays; the load's time, BEGIN MISSION to
    /// play, printed.
    /// </summary>
    void LaunchToPlay(std::string_view label)
    {
        const auto launched = std::chrono::steady_clock::now();
        REQUIRE(MCRemadeTest::Press(ShowDeploy(), "begin"));

        for (int32_t frame = 0;
             frame < MostFramesToLoad &&
             !(Scenario() != nullptr && Mission()->State == MCMissionState::Scenario && !Scenario()->StartingUp);
             frame++)
        {
            MCTestGame::RunFrame(ToolFrameSeconds);
        }

        REQUIRE(Scenario() != nullptr);
        REQUIRE(Mission()->State == MCMissionState::Scenario);
        const std::chrono::duration<double> load = std::chrono::steady_clock::now() - launched;
        std::cout << std::format("  {}: loaded in {:.2f} s\n", label, load.count());
        PrintGpuFill(label, "at play's start");
    }

    /// <summary>Every mod in the game's Mods folder turned on, as in MODS, and read (<c>--mods-on 1</c>).</summary>
    void TurnModsOn()
    {
        MCMods& mods = MCMods::Game();
        mods.Look();
        const auto looked = [&mods]
        {
            mods.Update();
            return !mods.Looking();
        };

        REQUIRE(MCTestGuest::SettleUntil(looked));
        std::vector<std::string> keys;
        std::ranges::transform(mods.Rows(), std::back_inserter(keys), &MCMods::MCRow::Key);

        for (const std::string& key : keys)
        {
            mods.SetOn(key, true);
        }

        REQUIRE(MCTestGuest::SettleUntil(looked));

        for (const MCMods::MCRow& row : mods.Rows())
        {
            std::cout << std::format("  mod on: {}: {}\n", row.Name(), row.Line);
        }
    }
}

/// <summary>
/// Tool (Redux HD's fan campaigns, SPEC-campaigns.md): <c>--campaign-walk original|expansion</c> starts that slot's NEW
/// CAMPAIGN from the main menu and plays its missions in turn, as a player does: each briefing's READY AREA units into
/// the drop, BEGIN MISSION, <c>--campaign-seconds</c> of play (a minute by default), the mission ended won, its results
/// closed, the next briefing; to the campaign's end. A line a mission, for the campaign's whole way through logistics,
/// its start file and each mission's force, roster and store. With <c>--campaign-hd &lt;pack&gt;</c>, HD art on. With
/// <c>--campaign-from &lt;n&gt;</c> it starts at mission n with the campaign's starting force (saved at mission n and
/// loaded back, as LOAD GAME loads a save), and with <c>--campaign-to &lt;n&gt;</c> it stops after mission n: one
/// mission alone, or the rest of a walk a mission stopped; with <c>--campaign-save &lt;name&gt;</c> too, the next
/// mission's briefing is saved as SAVE GAME saves it. With <c>--campaign &lt;id&gt;</c> or <c>--campaign-pick
/// &lt;id&gt;</c>, a fan campaign's package plays (main/MCFanCampaign.h), its campaign picked from CAMPAIGNS. A
/// briefing whose force is all lost (the walk's minute of attacks against a mission's whole garrison) gets the
/// campaign's starting force back the same way, and says so. With <c>--shots &lt;folder&gt;</c>, each briefing's
/// picture is saved there, and each battle's as its seconds of play end. With <c>--campaign-first-uses &lt;file&gt;</c>, each mission's first uses in play
/// (SPEC-first-use.md's guard) are appended there and counted, a mission's first play (SPEC-campaigns.md's "Its
/// read-ahead lists": its package's lists, a fresh user folder) showing whether any read is late. With
/// <c>--campaign-briefing-hold yes</c>, each briefing waits for the hold before BEGIN MISSION, as a player reading it
/// does. Each load's time from BEGIN MISSION to play is printed. With <c>--campaign-hz &lt;n&gt;</c>, play's frames are
/// of 1/n s each and given 1/n s of the clock, as a display of that rate shows them (a player's at 240); without, the
/// tool's frames of 1/15 s, each as soon as the last (a mech's next frames a frame's time after it asks for them). With
/// <c>--campaign-framelog &lt;file&gt;</c> and <c>--campaign-trace &lt;file&gt;</c>, the run's frame log and HD trace.
/// With <c>--campaign-saves &lt;n&gt;</c> (SPEC-mission-save.md; <c>--campaign-saves-keep &lt;folder&gt;</c> keeps them), each mission is saved at its start, the first contact,
/// each objective and halfway, and each save loaded as a player loads it and played n seconds again, the same, the last
/// to the end, from where the walk goes on (<c>--campaign-saves-why &lt;scenario&gt;</c>: that mission's every frame
/// kept as text, so a save of it that parts says which lines do); and with <c>--campaign-books &lt;folder&gt;</c> the campaign at each
/// briefing is written there, so a walk with saves and one without can be compared. With <c>--campaign-fits
/// &lt;n&gt;</c>, the battle is written after every nth frame of play, and each would load (the frames as fast as they go).
/// </summary>
TEST_CASE_ISOLATED("tool: --campaign-walk plays a campaign's missions in turn from its briefings, each ended won")
{
    const std::optional<std::string_view> slot = MCTest::Option("campaign-walk");

    if (!slot.has_value() || !MCTestGame::Available())
    {
        return;
    }

    REQUIRE((*slot == "original" || *slot == "expansion"));
    const int32_t seconds = NumberOption("campaign-seconds", DefaultPlaySeconds);
    const MCWalkLogs logs;
    BootWithHdOption();
    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    const MCSaves::MCCampaign campaign =
        *slot == "original" ? MCSaves::MCCampaign::Original : MCSaves::MCCampaign::Expansion;

    // With --campaign-pick <id>, the game starts in its own data and package <id>'s campaign is picked from CAMPAIGNS:
    // its NEW CAMPAIGN changes the data in place. With --campaign <id> the same: the boot's package, held by no
    // campaign, is changed back to the game's own as the main menu shows (MCMainMenuScreen's OnShow), so it's picked as
    // a player starts it.
    const std::optional<std::string_view> pick =
        MCTest::Option("campaign-pick").has_value() ? MCTest::Option("campaign-pick") : MCTest::Option("campaign");

    if (pick.has_value())
    {
        REQUIRE(!MCFanCampaign::InPlay().has_value());
        NewFromCampaigns(*pick, campaign);
        REQUIRE(MCFanCampaign::InPlayId() == std::string(*pick));
        std::cout << std::format("  the data changed in place to {}'s\n", *pick);
    }
    else
    {
        if (MCTest::Option("mods-on").has_value())
        {
            TurnModsOn();
        }

        MCMainMenuModel::NewCampaign(campaign);
    }

    Settle();
    const int32_t from = NumberOption("campaign-from", 0);
    const int32_t to = NumberOption("campaign-to", std::numeric_limits<int32_t>::max());
    const std::optional<std::string_view> saveAs = MCTest::Option("campaign-save");
    REQUIRE(GlobalLog() != nullptr);
    REQUIRE_EQ(GlobalLog()->SaveCampaign(WalkStartSave), 0);

    if (from > 0)
    {
        JumpWithStartingForce(from);
    }

    std::vector<std::string> bay;
    // The mission played last, and how often in a row: one its script ends lost is at its briefing again.
    int32_t last = -1;
    int32_t plays = 0;

    for (;;)
    {
        REQUIRE(GlobalLog() != nullptr);
        REQUIRE(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
        const int32_t index = GlobalLog()->CurrentMission;
        plays = index == last ? plays + 1 : 1;
        last = index;
        const std::string mission = Mission()->Scenarios.at(static_cast<size_t>(Mission()->CurrentScenario));
        const std::string label = std::format("mission {} ({})", index, mission);

        // With --shots, each briefing's picture as it first shows (the cleanup's review of what the remade BRIEFING
        // reads from each fan briefing).
        if (MCTest::Option("shots").has_value())
        {
            Settle();
            SaveWindowShot(std::format("walk {} {:02} {}", *slot, index, mission));
        }

        PrintStore(label);
        PrintRoster(label, bay);

        // With --campaign-books <folder>, the campaign as each briefing has it, to compare two walks by.
        if (const std::optional<std::string_view> books = MCTest::Option("campaign-books"); books.has_value())
        {
            std::ofstream(MCFileSystem::FromUtf8(*books) / std::format("{:02}.txt", index))
                << MCSavedPlay::CampaignText();
        }

        size_t deployed = MCRemadeTest::CrewAndDeploy(label);

        // (Darkest Hours' mission 36 ends lost at once with two units, all the walk's battles had left it.)
        REQUIRE(plays <= 2);

        if (deployed == 0 || plays > 1)
        {
            std::cout << std::format("  {}: {}, the campaign's starting force given back\n", label,
                                     deployed == 0 ? "no units left to deploy" : "lost with what was left");
            JumpWithStartingForce(index);
            deployed = MCRemadeTest::CrewAndDeploy(label);
        }

        std::cout << std::format("  {}: briefing up, {} units deployed, {} tons of {}\n", label, deployed,
                                 CurDeployTonnage, MaxDeployTonnage);
        REQUIRE(deployed > 0);

        WaitAsBriefingRead(label);
        LaunchToPlay(label);
        PrintScenario(label);
        const bool last = Mission()->CurrentScenario >= static_cast<int32_t>(Mission()->LastScenario);
        const bool played = PlayFor(seconds, label);

        // With --shots, the battle too as its seconds end: its ground, units and trees as a player sees them (the
        // Repulse's standalone ships no 90-pixel ground, which drew black and smeared in 1998's widescreen builds).
        if (MCTest::Option("shots").has_value() && played)
        {
            LookAtForce();
            SaveWindowShot(std::format("walk {} {:02} {} battle", *slot, index, mission));
        }

        ReportFirstUses(label, mission);
        REQUIRE(WinToResults());
        std::cout << std::format("  {}: {}, won\n", label,
                                 played ? std::format("played {} s", seconds) : std::string("ended by its script"));

        for (int32_t number = 0; Scenario()->Objectives.IsValid(number); number++)
        {
            const MCScenarioObjective& objective = Scenario()->Objectives[number];
            std::cout << std::format("    objective {} \"{}\": status {}, type {}, {} RP\n", number, objective.Name,
                                     objective.Status, objective.Type, objective.Points);
        }

        // Won, whatever its script said, so the campaign moves on to the next mission.
        ScenarioResult = WonResult;
        Mission()->CloseResultsScreen();

        if (index >= to && !saveAs.has_value())
        {
            Settle();
            std::cout << std::format("  the walk stopped after mission {}, as asked\n", index);
            break;
        }

        if (last)
        {
            Settle();
            std::cout << std::format("  the campaign's last mission won (mission state {})\n",
                                     std::to_underlying(Mission()->State));
            break;
        }

        for (int32_t frame = 0;
             frame < MostFramesToBriefing &&
             !(GlobalLog() != nullptr && GlobalLog()->CurrentMission == index + 1 &&
               MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing) && !MCScreenChange::Running());
             frame++)
        {
            MCTestGame::RunFrame(ToolFrameSeconds);
        }

        // With --campaign-save, the next briefing saved as SAVE GAME saves it, for a later start to load.
        if (index >= to)
        {
            Settle();
            REQUIRE(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
            REQUIRE(MCSaves::Game().Write(*saveAs) == MCSaves::MCWritten::Saved);
            std::cout << std::format(
                "  the walk stopped after mission {}, as asked; mission {}'s briefing ({}) saved as "
                "{} in {}\n",
                index, GlobalLog()->CurrentMission,
                Mission()->Scenarios.at(static_cast<size_t>(Mission()->CurrentScenario)), *saveAs,
                MCFileSystem::ToUtf8(MCFileSystem::Resolve(GamePath(SavePath, *saveAs, ".sav"))));
            break;
        }
    }
}

namespace
{
    /// <summary>The 'Mech and MechWarrior a solo mission's force gets when it has none to deploy (Gold's own files).</summary>
    constexpr std::string_view SoloStandInMech = "PM206100";
    constexpr std::string_view SoloStandInPilot = "PMW00074";

    /// <summary>MCTestGame::RunWhileChanging, at these tests' frames.</summary>
    void RunWhileChanging()
    {
        MCTestGame::RunWhileChanging(ToolFrameSeconds);
    }

    /// <summary>The longest a tool waits for SOLO MISSIONS after its click (far past any disk's).</summary>
    constexpr std::chrono::seconds MostSoloWait{60};

    /// <summary>
    /// The main menu's SOLO MISSIONS clicked, then frames until the screen shows, and on until every package's missions
    /// are in its list, as long as each takes a player (at most <see cref="MostSoloWait"/>): the seconds from the click
    /// printed.
    /// </summary>
    void OpenSolo(std::string_view name)
    {
        MCTestGuest::ClickOn(MCMainPanel::Main, "solo");
        const auto clicked = std::chrono::steady_clock::now();
        const auto since = [&clicked] { return std::chrono::steady_clock::now() - clicked; };

        while (!MCTestGuest::OnSolo() && since() < MostSoloWait)
        {
            MCTestGame::RunFrame(ToolFrameSeconds);
        }

        const std::chrono::duration<double> shown = since();

        while (MCSoloMissions::Game().Looking() && since() < MostSoloWait)
        {
            MCTestGame::RunFrame(ToolFrameSeconds);
        }

        const std::chrono::duration<double> listed = since();
        std::cout << std::format("  solo {}: SOLO MISSIONS shown {:.2f} s after its click, every package's missions in "
                                 "{:.2f} s\n",
                                 name, shown.count(), listed.count());
    }
}

/// <summary>
/// Tool (Port-only; SPEC-mission-save.md, "Every release's saves, kept"): <c>--mission-saves-load &lt;folder&gt;</c> loads
/// every save kept there (a walk's <c>--campaign-saves-keep</c>), another machine's or an earlier release's: each value
/// read back from the battle is the file's, and the battle goes on as it did there. With <c>--mission-saves-rules
/// changed</c>, for a release whose battle has changed since, one that goes on another way is said, not failed;
/// <c>--mission-saves-only &lt;text&gt;</c> takes those whose name holds it.
/// </summary>
TEST_CASE_ISOLATED("tool: --mission-saves-load loads the saves kept in a folder, and each goes on as it did")
{
    const std::optional<std::string_view> folder = MCTest::Option("mission-saves-load");

    if (!folder.has_value() || !MCTestGame::Available())
    {
        return;
    }

    const bool rulesChanged = MCTest::Option("mission-saves-rules") == "changed";
    const std::string_view only = MCTest::Option("mission-saves-only").value_or("");
    std::vector<std::filesystem::path> saves;

    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator(MCFileSystem::FromUtf8(*folder)))
    {
        if (entry.path().extension() == ".sav" && MCFileSystem::ToUtf8(entry.path().stem()).contains(only))
        {
            saves.push_back(entry.path());
        }
    }

    std::ranges::sort(saves);
    REQUIRE(!saves.empty());
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::FinishChanges());
    int32_t same = 0;

    for (const std::filesystem::path& path : saves)
    {
        const MCSavedPlay::MCKeptLoad load = MCSavedPlay::LoadKept(path, PlayFrame);
        CHECK(load.Loaded);
        CHECK(load.ValuesSame);
        CHECK(load.PlayedSame || rulesChanged);
        same += load.Loaded && load.ValuesSame && load.PlayedSame ? 1 : 0;
    }

    std::cout << std::format("  {} of {} saves load and go on the same\n", same, saves.size());
}

/// <summary>
/// Tool (Redux HD's fan campaigns' solo missions, tools/fan-maps/solo_test.py): <c>--solo-walk &lt;name&gt;</c> plays the
/// single mission whose .sol is <c>&lt;name&gt;</c> as a player starts it: SOLO MISSIONS, its source on the stepper
/// (<c>--solo-package &lt;id&gt;</c>'s, a fan campaign's package installed in the game folder; else MechCommander Gold or
/// YOUR MISSIONS, whichever lists it; a copy an earlier package carries, under that one), its row picked, PLAY (the data
/// changed in place to its package's, as a player's PLAY does), its briefing's READY AREA units into the drop (spare
/// 'Mechs crewed in the 'MECH BAY first when none is ready; a force with none at all gets one of Gold's 'Mechs and
/// MechWarriors, and the line says so), BEGIN MISSION, <c>--campaign-seconds</c> of play (a minute by default), the
/// mission ended won and its results closed: back on SOLO MISSIONS, the mission marked WON (one its own script ends as
/// lost goes on as a loss, and the line says so). With <c>--campaign-hd
/// &lt;pack&gt;</c>, HD art on. One that SOLO MISSIONS refuses prints why and fails. As the campaign walk: with
/// <c>--campaign-briefing-hold yes</c> the briefing waits for the hold before BEGIN MISSION, with
/// <c>--campaign-first-uses &lt;file&gt;</c> its first uses in play are appended there (its read-ahead lists' recording
/// and check, tools/campaigns/hold_lists.py), and the load's time from BEGIN MISSION to play is printed; and
/// <c>--campaign-hz</c>, <c>--campaign-framelog</c> and <c>--campaign-trace</c> as there. With <c>--solo-carried yes</c>
/// each unit's weapons are printed, as play starts and ends.
/// </summary>
TEST_CASE_ISOLATED("tool: --solo-walk plays a solo mission from SOLO MISSIONS' PLAY, its force in the drop, ended won")
{
    const std::optional<std::string_view> name = MCTest::Option("solo-walk");

    if (!name.has_value() || !MCTestGame::Available())
    {
        return;
    }

    const int32_t seconds = NumberOption("campaign-seconds", DefaultPlaySeconds);
    const MCWalkLogs logs;
    BootWithHdOption();
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    OpenSolo(*name);
    REQUIRE(MCTestGuest::OnSolo());
    MCSoloScreen& screen = MCTestGuest::SoloScreen();
    const std::optional<std::string_view> package = MCTest::Option("solo-package");
    const auto isIt = [&name](const MCSoloMissions::MCMission& mission)
    { return MCPort::StrICmp(mission.Solo.Name, *name) == 0; };
    const auto lists = [&isIt](const MCSoloScreen::MCChoice& choice)
    { return std::ranges::any_of(choice.Missions, isIt); };

    // Its source: the package named; else the first that lists it (Gold's, then YOUR MISSIONS).
    const std::vector<MCSoloScreen::MCChoice>& choices = screen.Choices();
    auto source = std::ranges::find_if(choices, [&](const MCSoloScreen::MCChoice& choice)
                                       { return package.has_value() ? choice.Package == *package : lists(choice); });
    REQUIRE(source != choices.end());

    // A copy an earlier package carries is listed there alone (its win is that one's): played from there.
    if (!lists(*source))
    {
        const auto carries = [&](const MCSoloMissions::MCMission& mission)
        { return isIt(mission) && std::ranges::find(mission.AlsoIn, *package) != mission.AlsoIn.end(); };
        source = std::ranges::find_if(choices, [&carries](const MCSoloScreen::MCChoice& choice)
                                      { return std::ranges::any_of(choice.Missions, carries); });
        REQUIRE(source != choices.end());
        std::cout << std::format("  solo {}: a copy, listed under {}\n", *name, source->Name);
    }

    const auto chosen = static_cast<size_t>(source - choices.begin());
    screen.Choose(static_cast<int>(chosen));
    const MCSoloScreen::MCChoice& choice = screen.Choices().at(chosen);
    const auto found = std::ranges::find_if(choice.Missions, isIt);
    REQUIRE(found != choice.Missions.end());
    const auto row = static_cast<size_t>(found - choice.Missions.begin());
    const std::string label = std::format("solo {} ({})", found->Solo.Name, found->Solo.MissionName);
    std::cout << std::format("  {}: listed {} of {} under {}, {} tons, {} RP\n", label, row + 1, choice.Missions.size(),
                             choice.Name, screen.Rows().at(row).Tons, screen.Rows().at(row).Points);
    screen.Pick(static_cast<int>(row));
    Settle();

    if (screen.MainOff())
    {
        std::cout << std::format("  {}: SOLO MISSIONS refuses it: {}\n", label, screen.PageSay());
    }

    REQUIRE(!screen.MainOff());
    MCTestGuest::ClickSolo("main");
    Settle();
    REQUIRE(GlobalLog() != nullptr);
    REQUIRE(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    REQUIRE(Solo);
    const std::string mission = Mission()->Scenarios.at(static_cast<size_t>(Mission()->CurrentScenario));
    std::cout << std::format("  {}: briefing of mission {}, {} RP\n", label, mission, ResourcePoints);
    std::vector<std::string> bay;
    PrintStore(label);
    PrintRoster(label, bay);
    size_t deployed = MCRemadeTest::CrewAndDeploy(label);

    if (deployed == 0)
    {
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        REQUIRE(logistics->MechList->AddMech(SoloStandInMech, false, false, true) != nullptr);
        REQUIRE(logistics->WarriorList->AddWarrior(SoloStandInPilot, false) >= 0);
        std::cout << std::format("  {}: no units to deploy, {} and {} given as a player would buy them\n", label,
                                 SoloStandInMech, SoloStandInPilot);
        deployed = MCRemadeTest::CrewAndDeploy(label);
    }

    std::cout << std::format("  {}: {} units deployed, {} tons of {}\n", label, deployed, CurDeployTonnage,
                             MaxDeployTonnage);
    REQUIRE(deployed > 0);
    WaitAsBriefingRead(label);
    LaunchToPlay(label);
    PrintScenario(label);
    PrintCarried(label, "at the start");
    const bool played = PlayFor(seconds, label);
    PrintCarried(label, "after play");
    const bool lost = !played && ScenarioResult < WonResult;
    ReportFirstUses(label, mission);
    REQUIRE(WinToResults());

    // Lost by its own script (a stand-in force can't hold some): what its results say stands, so it goes on as a loss.
    if (lost)
    {
        Mission()->CloseResultsScreen();
        Settle();
        CHECK(!MCTestGuest::OnSolo());
        std::cout << std::format("  {}: ended by its script, lost\n", label);
        return;
    }

    std::cout << std::format("  {}: {}, won\n", label,
                             played ? std::format("played {} s", seconds) : std::string("ended by its script"));
    ScenarioResult = WonResult;
    Mission()->CloseResultsScreen();
    Settle();
    const bool back = MCTestGuest::OnSolo();
    CHECK(back);
    std::cout << std::format("  {}: back to SOLO MISSIONS: {}\n", label, back ? "yes" : "no");

    // Marked WON on its row, picked (the screen as the data changed back may be another: asked again).
    if (back)
    {
        const MCSoloScreen& after = MCTestGuest::SoloScreen();
        const bool marked = after.Picked() >= 0 && !after.Rows().at(static_cast<size_t>(after.Picked())).Won.empty();
        CHECK(marked);
        std::cout << std::format("  {}: marked WON: {}\n", label, marked ? "yes" : "no");
    }
}

namespace
{
    /// <summary>The game's own save before (or after) mission <paramref name="mission"/> of operation 1.</summary>
    std::filesystem::path GamesSave(uint32_t format, int32_t mission)
    {
        constexpr int32_t FormatLength = 199;
        const std::string name = MCFormatPrintf(LoadGameString(format, FormatLength).c_str(), 1, mission);
        return MCFileSystem::ResolveWrite(GamePath(SavePath, name, ".sav"));
    }

    /// <summary>A folder where each save goes, so the disk doesn't take it; gone with the test, however it ends.</summary>
    struct MCSavesBlocked
    {
        MCSavesBlocked() = default;
        MCSavesBlocked(const MCSavesBlocked&) = delete;
        MCSavesBlocked& operator=(const MCSavesBlocked&) = delete;
        ~MCSavesBlocked() { Clear(); }

        void Block(const std::filesystem::path& save)
        {
            std::filesystem::remove_all(save);
            REQUIRE(std::filesystem::create_directories(save / "in the way"));
            Saves.push_back(save);
        }

        void Clear()
        {
            for (const std::filesystem::path& save : Saves)
            {
                // (A save made since is left to the tests' own clean-up.)
                std::error_code ignored;

                if (std::filesystem::is_directory(save, ignored))
                {
                    std::filesystem::remove_all(save, ignored);
                }
            }
        }

        std::vector<std::filesystem::path> Saves;
    };

    /// <summary>The change into the mission BEGIN MISSION starts, from the next frame, run to its end; whether it ran.</summary>
    bool RanTheChange()
    {
        bool changed = false;

        for (int32_t frame = 0; frame < MostFramesToLoad && (!changed || MCScreenChange::Running()); frame++)
        {
            MCTestGame::RunFrame(ToolFrameSeconds);
            changed = changed || MCScreenChange::Running();
        }

        return changed;
    }
}

/// <summary>
/// The game's own saves the disk doesn't take (the scan's main program 1; a folder in each one's place), before the
/// mission and after it's won: the player is told and the save tried again, the mission waiting for the answer, where
/// both went by in silence and the next LOAD GAME was a mission back.
/// </summary>
TEST_CASE_ISOLATED("game: a campaign save the disk doesn't take, before a mission or after it, is told and tried again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint32_t BeforeFormat = 0x37b;
    constexpr uint32_t AfterFormat = 0x37a;
    const std::string label = "saves";
    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    NewCampaign();
    Settle();
    const std::filesystem::path before = GamesSave(BeforeFormat, 1);
    MCSavesBlocked beforeBlocked;
    beforeBlocked.Block(before);
    REQUIRE(MCRemadeTest::CrewAndDeploy(label) > 0);
    REQUIRE(MCRemadeTest::Press(ShowDeploy(), "begin"));
    Settle();
    REQUIRE(MCRmlDialogs::Shown());
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Text, std::string(MCLogistics::CampaignNotSavedText));
    CHECK(Mission()->State == MCMissionState::Logistics);

    // Still in the way: asked again. Then made, and the mission plays.
    MCRmlDialogs::Dialog()->PressMain();
    Settle();
    REQUIRE(MCRmlDialogs::Shown());
    CHECK(Mission()->State == MCMissionState::Logistics);
    beforeBlocked.Clear();
    MCRmlDialogs::Dialog()->PressMain();
    CHECK(std::filesystem::is_regular_file(before));

    for (int32_t frame = 0; frame < MostFramesToLoad && Mission()->State != MCMissionState::Scenario; frame++)
    {
        MCTestGame::RunFrame(ToolFrameSeconds);
    }

    REQUIRE(Mission()->State == MCMissionState::Scenario);

    // Won, the save after it in the way: told on the results, and again when tried again there. Left unanswered (a room
    // takes a mission out so), the question goes with the results, and the next briefing asks again and makes the save.
    MCSavesBlocked after;

    for (const int32_t mission : {1, 2})
    {
        after.Block(GamesSave(AfterFormat, mission));
    }

    while (Scenario()->StartingUp)
    {
        MCTestGame::RunFrame(ToolFrameSeconds);
    }

    REQUIRE(WinToResults());
    const auto asked = []
    {
        return MCRmlDialogs::Shown() && MCRmlDialogs::Dialog(MCRmlFlow::MCOn::Mission)->Said().Text ==
                                            std::string(MCLogistics::CampaignNotSavedText);
    };

    REQUIRE(asked());
    MCRmlDialogs::Dialog(MCRmlFlow::MCOn::Mission)->PressMain();
    MCTestGame::RunFrame(ToolFrameSeconds);
    CHECK(asked());
    CHECK(!Mission()->WinKept());
    Mission()->CloseResultsScreen();
    CHECK(!MCRmlDialogs::Dialog(MCRmlFlow::MCOn::Mission)->Shown());

    for (int32_t frame = 0; frame < MostFramesToBriefing && !MCRmlDialogs::Shown(); frame++)
    {
        MCTestGame::RunFrame(ToolFrameSeconds);
    }

    REQUIRE(MCRmlDialogs::Shown());
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Text, std::string(MCLogistics::CampaignNotSavedText));
    CHECK_EQ(GlobalLog()->CurrentMission, 1);

    after.Clear();
    MCRmlDialogs::Dialog()->PressMain();
    Settle();
    CHECK(!MCRmlDialogs::Shown());
    CHECK_EQ(std::ranges::count_if(after.Saves, [](const std::filesystem::path& made)
                                   { return std::filesystem::is_regular_file(made); }),
             1);
}

namespace
{
    /// <summary>
    /// The force (in no order: a load puts each unit it reads at its list's front), its RP and the drop, slot by slot.
    /// </summary>
    std::string CompanyNow()
    {
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        REQUIRE(logistics != nullptr);
        std::vector<std::string> units;

        for (const std::shared_ptr<MCLogMech>& mech : logistics->ForceMechList->Mechs)
        {
            units.push_back(mech->FileName);
        }

        for (const std::shared_ptr<MCLogVehicle>& vehicle : logistics->ForceVehicleList->Vehicles)
        {
            units.push_back(vehicle->FileName);
        }

        for (const std::shared_ptr<MCLogWarrior>& warrior : logistics->AssignedWarriorList->Warriors)
        {
            units.push_back(warrior->Callsign);
        }

        std::ranges::sort(units);
        std::string said = std::format("{} RP", ResourcePoints);

        for (const std::string& unit : units)
        {
            said += "; " + unit;
        }

        for (size_t slot = 0; slot < MCDeploy::Slots; slot++)
        {
            const std::shared_ptr<MCLogPart> part = MCDeploy::SlotUnit(slot);
            said += std::format(" [{}]", part != nullptr ? part->FileName : std::string("-"));
        }

        return said;
    }
}

/// <summary>
/// Port-only (Redux HD 0.9.1; the design review's "A full disk can lose your company at launch"): LAUNCH ANYWAY, the
/// campaign's save not made, on a disk that takes no more (no room, and a folder in the mission's start file's place):
/// the launch stops at the briefing with the company as it was launched and the drop in its slots, and says why. CANCEL
/// stays there, and BEGIN MISSION asks again; TRY AGAIN, with room, saves and plays the mission. The start went unwritten
/// and logistics was let go of, the company with it and no save of it on the disk.
/// </summary>
TEST_CASE_ISOLATED("game: LAUNCH ANYWAY on a full disk stops at the briefing, the company kept, and says why")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint32_t BeforeFormat = 0x37b;
    const std::string label = "full disk";
    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    NewCampaign();
    Settle();
    MCSavesBlocked blocked;
    blocked.Block(GamesSave(BeforeFormat, 1));
    blocked.Block(MCFileSystem::ResolveWrite(GamePath(SaveTempPath, "bridge", ".fit")));
    // (What the disk's room says: the campaign's own save goes by its file alone.)
    MCSaves::Game().SetRoom([] { return std::uintmax_t{0}; });
    REQUIRE(MCRemadeTest::CrewAndDeploy(label) > 0);

    const std::string launched = CompanyNow();
    const auto launchAnyway = [&launched]
    {
        REQUIRE(MCRemadeTest::Press(ShowDeploy(), "begin"));
        Settle();
        REQUIRE(MCRmlDialogs::Shown());
        CHECK_EQ(MCRmlDialogs::Dialog()->Said().Text, std::string(MCLogistics::CampaignNotSavedText));
        MCRmlDialogs::Dialog()->PressOther();
        CHECK(RanTheChange());
        CHECK(!MCScreenChange::Running());
        CHECK(Mission()->State == MCMissionState::Logistics);
        CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
        REQUIRE(MCRmlDialogs::Shown());
        CHECK_EQ(MCRmlDialogs::Dialog()->Said().Text, std::string(MCMission::DiskFullText));
        CHECK_EQ(MCRmlDialogs::Dialog()->Said().Main, std::string(MCLogistics::SaveAgainWord));
        CHECK_EQ(CompanyNow(), launched);
        CHECK(MCDeploy::CanBegin());
    };

    launchAnyway();
    Settle();
    MCScreenInput::SaveWindowShot("launch_stopped");
    MCRmlDialogs::Dialog()->PressOther();
    Settle();
    CHECK(!MCRmlDialogs::Shown());
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    launchAnyway();

    // Room again: TRY AGAIN saves, and the mission plays.
    MCSaves::Game().SetRoom({});
    blocked.Clear();
    MCRmlDialogs::Dialog()->PressMain();
    CHECK(std::filesystem::is_regular_file(GamesSave(BeforeFormat, 1)));

    for (int32_t frame = 0; frame < MostFramesToLoad && Mission()->State != MCMissionState::Scenario; frame++)
    {
        MCTestGame::RunFrame(ToolFrameSeconds);
    }

    REQUIRE(Mission()->State == MCMissionState::Scenario);
}

namespace
{
    void RunFramesUntil(const std::function<bool()>& until)
    {
        for (int32_t frame = 0; frame < MostFramesToLoad && !until(); frame++)
        {
            MCTestGame::RunFrame(ToolFrameSeconds);
        }
    }

    /// <summary>
    /// A launch whose ground is refused, waited for: its mission gone, its briefing back with the company as
    /// <paramref name="launched"/> (<see cref="CompanyNow"/>) and the drop in its slots, saying why.
    /// </summary>
    void CheckRefusedAtBriefing(const std::string& launched)
    {
        RunFramesUntil([] { return MCRmlDialogs::Shown() && !MCScreenChange::Running(); });
        REQUIRE(MCRmlDialogs::Shown());
        CHECK_EQ(MCRmlDialogs::Dialog()->Said().Text, std::string(MCMission::NoGraphicsMemoryText));
        CHECK_EQ(MCRmlDialogs::Dialog()->Said().Main, std::string(MCLogistics::SaveAgainWord));
        CHECK(Mission()->State == MCMissionState::Logistics);
        CHECK(Scenario() == nullptr);
        CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
        CHECK_EQ(CompanyNow(), launched);
        CHECK(MCDeploy::CanBegin());
    }
}

/// <summary>
/// Port-only (Redux HD): BEGIN MISSION with the GPU's driver refusing the mission's ground at every try (it has no memory
/// for it): once loaded the mission goes, unplayed, and the briefing is back with the company as it was launched and the
/// drop in its slots, saying why; CANCEL stays there. TRY AGAIN, refused twice more and then not, plays the mission. The
/// game closed at the first refusal.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a mission whose ground the GPU refuses goes back to its briefing, the company kept, and says why")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t EveryTry = 1000;
    constexpr int32_t AllButTheLastTry = 2;
    MCRenderer::RequestGpuDrawing(MCGpuDrawing::On);
    REQUIRE(MCTestGame::StartLogistics());

    if (MCRenderer::Hardware() == nullptr || MCRenderer::GpuDrawing() != MCGpuDrawing::On)
    {
        MCTest::ReportSkip(MCTestGame::NoGpuRenderer);
        return;
    }

    Settle();
    NewCampaign();
    Settle();
    REQUIRE(MCRemadeTest::CrewAndDeploy("ground refused") > 0);
    const std::string launched = CompanyNow();
    MCUploadBatch::RefuseGroundForTests(EveryTry);
    REQUIRE(MCRemadeTest::Press(ShowDeploy(), "begin"));
    CheckRefusedAtBriefing(launched);
    Settle();
    MCScreenInput::SaveWindowShot("ground_refused");
    MCRmlDialogs::Dialog()->PressOther();
    Settle();
    CHECK(!MCRmlDialogs::Shown());
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));

    // BEGIN MISSION again, and TRY AGAIN from there.
    REQUIRE(MCRemadeTest::Press(ShowDeploy(), "begin"));
    CheckRefusedAtBriefing(launched);
    MCUploadBatch::RefuseGroundForTests(AllButTheLastTry);
    MCRmlDialogs::Dialog()->PressMain();
    RunFramesUntil([] { return Mission()->State == MCMissionState::Scenario; });
    REQUIRE(Mission()->State == MCMissionState::Scenario);
    CHECK(!Mission()->GroundRefused());
    MCTestGame::RunFrame(ToolFrameSeconds);
    CHECK(!MCRmlDialogs::Shown());
}

/// <summary>
/// Port-only (Redux HD): a solo mission whose ground the GPU refuses goes back to its briefing as a campaign's does, still
/// the solo mission with its own units, and plays from there once there's room.
/// </summary>
TEST_CASE_ISOLATED("game: a solo mission whose ground the GPU refuses goes back to its briefing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t EveryTry = 1000;
    MCRenderer::RequestGpuDrawing(MCGpuDrawing::On);
    REQUIRE(MCTestGame::StartLogistics());

    if (MCRenderer::Hardware() == nullptr || MCRenderer::GpuDrawing() != MCGpuDrawing::On)
    {
        MCTest::ReportSkip(MCTestGame::NoGpuRenderer);
        return;
    }

    Settle();
    OpenSolo("the first");
    REQUIRE(MCTestGuest::OnSolo());
    Settle();
    REQUIRE(!MCTestGuest::SoloScreen().MainOff());
    MCTestGuest::ClickSolo("main");
    Settle();
    REQUIRE(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    REQUIRE(Solo);
    // (Gold's first gives RP and no units: these as a player would buy them.)
    REQUIRE(GlobalLog()->MechList->AddMech(SoloStandInMech, false, false, true) != nullptr);
    REQUIRE(GlobalLog()->WarriorList->AddWarrior(SoloStandInPilot, false) >= 0);
    REQUIRE(MCRemadeTest::CrewAndDeploy("solo ground refused") > 0);
    const std::string launched = CompanyNow();
    const std::vector<std::string> missions = Mission()->Scenarios;

    MCUploadBatch::RefuseGroundForTests(EveryTry);
    REQUIRE(MCRemadeTest::Press(ShowDeploy(), "begin"));
    CheckRefusedAtBriefing(launched);
    CHECK(Solo);
    CHECK(Mission()->Scenarios == missions);
    MCUploadBatch::RefuseGroundForTests(0);
    MCRmlDialogs::Dialog()->PressMain();
    RunFramesUntil([] { return Mission()->State == MCMissionState::Scenario; });
    REQUIRE(Mission()->State == MCMissionState::Scenario);
    CHECK(Solo);
    CHECK(!Mission()->GroundRefused());
}

/// <summary>
/// Port-only (Redux HD 0.9.1, the Astra review of fixes-091): BEGIN MISSION, its campaign saved, stops at the briefing
/// when the campaign's state for after the mission (start&lt;n&gt;.pkk, packed whole) can't be written, on a disk with
/// room: "Couldn't start the mission."
/// </summary>
TEST_CASE_ISOLATED("game: BEGIN MISSION stops at the briefing when the state for after the mission isn't written")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    NewCampaign();
    Settle();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    REQUIRE(logistics != nullptr);
    MCSavesBlocked blocked;
    blocked.Block(
        MCFileSystem::ResolveWrite(GamePath(SavePath, std::format("start{}", logistics->CurrentMission + 1), ".pkk")));
    REQUIRE(MCRemadeTest::CrewAndDeploy("state unwritten") > 0);
    REQUIRE(MCRemadeTest::Press(ShowDeploy(), "begin"));
    CHECK(RanTheChange());
    CHECK(Mission()->State == MCMissionState::Logistics);
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    REQUIRE(MCRmlDialogs::Shown());
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Text, std::string(MCMission::StartNotWrittenText));
    CHECK(MCDeploy::CanBegin());

    // Written now: TRY AGAIN plays.
    blocked.Clear();
    MCRmlDialogs::Dialog()->PressMain();

    for (int32_t frame = 0; frame < MostFramesToLoad && Mission()->State != MCMissionState::Scenario; frame++)
    {
        MCTestGame::RunFrame(ToolFrameSeconds);
    }

    REQUIRE(Mission()->State == MCMissionState::Scenario);
}

/// <summary>
/// Port-only (Redux HD 0.9.1, the review of LAUNCH ANYWAY on a full disk): a vehicle's profile the disk doesn't take
/// says so, as a mech's does, so a campaign's start with a vehicle in its drop stops too (MCLogistics::PrepareScenario).
/// </summary>
TEST_CASE_ISOLATED("game: a vehicle's profile the disk doesn't take says so, as a mech's does")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    NewCampaign();
    Settle();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    REQUIRE(logistics != nullptr);
    const std::vector<std::shared_ptr<MCPurVehicle>>& sold = logistics->PurVehicleList->Vehicles;
    REQUIRE(!sold.empty());
    REQUIRE(logistics->ForceVehicleList->AddVehicle(sold.front()->Data->FileName, false, true, true) != nullptr);
    REQUIRE(logistics->ForceMechList->GetMechCount() > 0);

    constexpr std::string_view Profile = "mech0000";
    MCSavesBlocked blocked;
    blocked.Block(MCFileSystem::ResolveWrite(GamePath(SaveTempPath, Profile, ".fit")));
    CHECK(logistics->ForceVehicleList->SaveVehicleText(Profile, 0) != 0);
    CHECK(logistics->ForceMechList->SaveMechText(Profile, 0) != 0);
    blocked.Clear();
    CHECK_EQ(logistics->ForceVehicleList->SaveVehicleText(Profile, 0), 0);
}

/// <summary>
/// Tool (Redux HD's fan campaigns, SPEC-campaigns.md): <c>--campaign-load &lt;save&gt;</c> lists the saves as LOAD GAME's
/// ALL does (every campaign's), then picks that one there and presses LOAD, and prints the briefing it opens on and the
/// data in play: a fan campaign's save, made by the walk's <c>--campaign-save</c> in another run, loaded after a start
/// again, the data changed in place to its campaign's. With <c>--campaign-multiplayer yes</c>, the main menu and
/// MULTIPLAYER opened after: the match data's hash there is the one the game started with.
/// </summary>
TEST_CASE_ISOLATED("tool: --campaign-load lists the saves and loads one as LOAD GAME does, on its briefing")
{
    const std::optional<std::string_view> name = MCTest::Option("campaign-load");

    if (!name.has_value() || !MCTestGame::Available())
    {
        return;
    }

    BootWithHdOption();
    REQUIRE(MCTestGame::StartLogistics());
    Settle();
    const std::string started = DataInPlay();
    const uint64_t startHash = MCSharedDataHash();
    std::cout << std::format("  started in {} data, match data hash {:016x}\n", started, startHash);
    MCSaves& saves = MCSaves::Game();
    saves.Refresh();

    for (const MCSaves::MCSave& save : saves.All())
    {
        std::cout << std::format("  listed: {} ({} of {}, opens on operation {} mission {}, {} RP{})\n", save.Name,
                                 MCSaves::CampaignShortName(save.Campaign),
                                 save.Package.value_or("the release's own data"), save.OpensOperation,
                                 save.OpensMission, save.ResourcePoints, save.Removed ? ", removed" : "");
    }

    LoadFromAll(*name);
    REQUIRE(GlobalLog() != nullptr);
    REQUIRE(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    std::cout << std::format(
        "  {} loaded: mission {}'s briefing ({}), {} RP, {} data in play\n", *name, GlobalLog()->CurrentMission,
        Mission()->Scenarios.at(static_cast<size_t>(Mission()->CurrentScenario)), ResourcePoints, DataInPlay());

    if (MCTest::Option("campaign-multiplayer").has_value())
    {
        REQUIRE(MCScreenFlow::Open(MCMenuScreens::Main()));
        Settle();
        std::cout << std::format("  main menu: {} data in play\n", DataInPlay());
        REQUIRE(MCScreenFlow::Open(MCMenuScreens::Multiplayer()));
        Settle();
        const uint64_t multiplayerHash = MCSharedDataHash();
        std::cout << std::format("  MULTIPLAYER: {} data in play, match data hash {:016x} ({} the start's)\n",
                                 DataInPlay(), multiplayerHash, multiplayerHash == startHash ? "the same as" : "NOT");
        CHECK(!MCFanCampaign::InPlay().has_value());
        CHECK_EQ(multiplayerHash, startHash);
    }
}
