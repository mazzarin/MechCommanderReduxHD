#include "stdafx.h"
#include "iface/MCInterfaceTypes.h"
#include "../MCGameFolder.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "ui/MCMenusStyle.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlChecks.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "platform/MCManualClock.h"
#include "camera/MCCamera.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSmackerWindow.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCScreenChange.h"
#include "gui/MCScreenFlow.h"
#include "gui/MCUpdateDisplay.h"
#include "lib/MCFastFileSet.h"
#include "lib/MCFilesAhead.h"
#include "logistics/MCSoloMissions.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMenuDialog.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCPurVehicleList.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCUnitLimits.h"
#include "ai/MCMoveSystem.h"
#include "ai/MCScenarioMap.h"
#include "ai/MCTacticalOrder.h"
#include "appear/MCAppearanceTypeList.h"
#include "lib/MCPacketFile.h"
#include "main/MCGamePaths.h"
#include "object/MCBattleMech.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCShapeFile.h"
#include "sprite/MCSpriteTree.h"
#include "main/MCFanCampaign.h"
#include "main/MCPrefs.h"
#include "main/MCSystemConfig.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogistics.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCMover.h"
#include "object/MCMoverGameSystem.h"
#include "object/MCMechWarrior.h"
#include "object/MCObjectSystem.h"
#include "object/MCVertexPlacement.h"
#include "object/MCWeaponShotInfo.h"
#include "platform/MCDisplay.h"
#include "mission/MCStagedBattle.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"

#include <RmlUi/Core/Context.h>

#include <set>

namespace
{
    /// <summary>
    /// A failed SDL_assert prints what failed and ends the process (exit 42), so the test fails. SDL's own handler
    /// would open a prompt that nobody answers in a headless run, and its abort shows the Debug CRT's abort() box.
    /// </summary>
    SDL_AssertState SDLCALL FailOnAssert(const SDL_AssertData* data, void*)
    {
        std::cout << std::format("  {}({}): assertion failed in {}: {}\n", data->filename, data->linenum,
                                 data->function, data->condition)
                  << std::flush;
        std::_Exit(42);
    }

    /// <summary>Installs <see cref="FailOnAssert"/> before any test runs.</summary>
    const bool AssertHandlerInstalled = []
    {
        SDL_SetAssertionHandler(FailOnAssert, nullptr);
        return true;
    }();
}

namespace MCTestGame
{
    bool CellPassable(int32_t row, int32_t col)
    {
        if (row < 0 || col < 0 || row >= GameMap().Height * 3 || col >= GameMap().Width * 3)
        {
            return false;
        }

        return GameMap().Map[(row / 3) * GameMap().Width + col / 3].GetCellPassable(row % 3, col % 3) != 0;
    }

    std::pair<int32_t, int32_t> CellAt(MCVector3D position)
    {
        int32_t tileR = 0;
        int32_t tileC = 0;
        int32_t cellR = 0;
        int32_t cellC = 0;
        GameMap().WorldToMapPos(position, tileR, tileC, cellR, cellC);
        return {tileR * 3 + cellR, tileC * 3 + cellC};
    }

    std::function<void()> OnPresent;
    MCBootOptions BootOptions;

    void BootInLargeWindow(int uiResolution, int interfaceSize)
    {
        BootOptions.WindowWidth = LargeWindowWidth;
        BootOptions.WindowHeight = LargeWindowHeight;
        BootOptions.FixedZoomHeight = 0.0f;
        BootOptions.Started = [uiResolution, interfaceSize]
        {
            GUiResolution = uiResolution;
            GInterfaceSize = interfaceSize;
        };
    }

    namespace
    {
        /// <summary>The folder of the user folder's data folder that PinnedSaves makes the save folder.</summary>
        constexpr std::string_view PinnedSaveFolder = "mc_tests_saves";

        /// <summary>The extension of a campaign's saves.</summary>
        constexpr std::string_view SaveExtension = ".sav";

        /// <summary>The pinned save folder on disk.</summary>
        std::filesystem::path PinnedSaveFolderPath()
        {
            return UserFolder() / "data" / PinnedSaveFolder;
        }

        /// <summary>Makes <paramref name="folder"/> the save folder (SavePath, which LOAD GAME and SAVE GAME list).</summary>
        void SetSaveFolder(const std::string& folder)
        {
            SavePath = folder;
        }
    }

    namespace
    {
        /// <summary>The main menu up: the flow's top (MCMenuScreens::Top), the remade main menu shown in its place.</summary>
        bool MainMenuUp()
        {
            return MCMenuScreens::Top() == MCMenuScreens::Main() && MCMainMenuScreens::Shown(MCMainPanel::Main);
        }
    }

    std::filesystem::path UserFolder()
    {
        return std::filesystem::temp_directory_path() / "mc_tests_user";
    }

    void CopyRoomPacket(std::string_view from, std::string_view to, const std::function<std::string(std::string)>& edit)
    {
        MCPacketFile room;
        REQUIRE_EQ(room.Open(from), 0);
        std::vector<std::vector<uint8_t>> packets;

        for (int32_t packet = 0; packet < room.GetNumPackets(); ++packet)
        {
            REQUIRE_EQ(room.SeekPacket(packet), 0);
            std::vector<uint8_t>& bytes = packets.emplace_back(static_cast<size_t>(room.GetPacketSize()));
            REQUIRE_EQ(room.ReadPacket(packet, bytes), static_cast<int32_t>(bytes.size()));
        }

        room.Close();
        REQUIRE(!packets.empty());
        const std::string text = edit(std::string(packets.front().begin(), packets.front().end()));
        packets.front().assign(text.begin(), text.end());
        MCPacketFile made;
        REQUIRE_EQ(made.Create(to), 0);
        made.Reserve(static_cast<int32_t>(packets.size()));

        for (size_t packet = 0; packet < packets.size(); ++packet)
        {
            made.WritePacket(static_cast<int32_t>(packet), packets[packet], MCPacketStorage::Raw);
        }

        REQUIRE_EQ(made.Finish(), 0);
    }

    namespace
    {
        /// <summary>Where the value of FIT text <paramref name="text"/>'s <c>st</c> key <paramref name="key"/> lies, between its quotes.</summary>
        std::pair<size_t, size_t> FitValueAt(std::string_view text, std::string_view key)
        {
            const size_t line = text.find(std::format("st {}", key));
            REQUIRE(line != std::string_view::npos);
            const size_t open = text.find('"', line);
            const size_t close = open != std::string_view::npos ? text.find('"', open + 1) : std::string_view::npos;
            REQUIRE(close != std::string_view::npos);
            return {open + 1, close - open - 1};
        }
    }

    std::string FitText(std::string_view text, std::string_view key)
    {
        const auto [at, length] = FitValueAt(text, key);
        return std::string(text.substr(at, length));
    }

    std::string WithFitText(std::string text, std::string_view key, std::string_view value)
    {
        const auto [at, length] = FitValueAt(text, key);
        text.replace(at, length, value);
        return text;
    }

    std::string BooksOf(const MCLogistics& logistics)
    {
        std::string text = std::format("points {}\n", ResourcePoints);

        for (const auto& [word, list] :
             {std::pair{"force", logistics.ForceMechList.get()}, std::pair{"spare", logistics.MechList.get()}})
        {
            for (const std::shared_ptr<MCLogMech>& mech : list->Mechs)
            {
                std::shared_ptr<MCLogWarrior> pilot;

                if (mech->PilotIndex >= 0)
                {
                    logistics.AssignedWarriorList->GetWarriorInfo(mech->PilotIndex, pilot);
                }

                std::string armour;

                for (const MCLogMech::ArmorPoints& points : mech->Armor)
                {
                    armour += std::format(" {}", points.CurArmor);
                }

                for (const MCLogMech::ArmorPoints& points : mech->Internals)
                {
                    armour += std::format(" {}", points.CurArmor);
                }

                std::vector<std::string> parts;
                std::ranges::transform(MCMechBay::FittedCopies(*mech), std::back_inserter(parts),
                                       [](const MCMechBay::MCFittedCopy& copy)
                                       { return std::format(" {}:{}", copy.Item->MasterID, copy.Copy->Hits); });
                std::ranges::sort(parts);
                text +=
                    std::format("{} {} {}{} |", word, mech->FileName, pilot != nullptr ? pilot->Callsign : "-", armour);

                for (const std::string& part : parts)
                {
                    text += part;
                }

                text += '\n';
            }
        }

        for (const auto& [word, list] :
             {std::pair{"force", logistics.ForceVehicleList.get()}, std::pair{"spare", logistics.VehicleList.get()}})
        {
            for (const std::shared_ptr<MCLogVehicle>& vehicle : list->Vehicles)
            {
                text += std::format("{} {}\n", word, vehicle->FileName);
            }
        }

        std::vector<std::string> pilots;
        std::ranges::transform(logistics.WarriorList->Warriors, std::back_inserter(pilots),
                               [](const std::shared_ptr<MCLogWarrior>& warrior) { return warrior->Callsign; });
        std::ranges::sort(pilots);

        for (const std::string& pilot : pilots)
        {
            text += std::format("pilot {}\n", pilot);
        }

        for (const auto& [word, list] : {std::pair{"spare part", logistics.ComponentInventory.get()},
                                         std::pair{"store part", logistics.PurchaseComponents.get()}})
        {
            std::map<uint8_t, int32_t> counts;

            for (const std::shared_ptr<MCLogInventoryItem>& item : list->Items)
            {
                if (item->Count != 0)
                {
                    counts[item->MasterID] += item->Count;
                }
            }

            for (const auto& [masterID, count] : counts)
            {
                text += std::format("{} {} x{}\n", word, masterID, count);
            }
        }

        std::vector<std::string> store;

        for (const std::shared_ptr<MCPurMech>& mech : logistics.PurMechList->Mechs)
        {
            for (const std::unique_ptr<MCPurMechData>& data : mech->Variants)
            {
                if (data != nullptr)
                {
                    store.push_back(
                        std::format("store {} x{} at {}\n", data->FileName, data->NumAvailable, data->Cost));
                }
            }
        }

        for (const std::shared_ptr<MCPurVehicle>& vehicle : logistics.PurVehicleList->Vehicles)
        {
            store.push_back(std::format("store {} x{} at {}\n", vehicle->Data->FileName, vehicle->Data->NumAvailable,
                                        vehicle->Data->Cost));
        }

        for (const std::shared_ptr<MCPurPilotData>& pilot : logistics.PurPilotList->Pilots)
        {
            store.push_back(std::format("store {} {} at {}\n", pilot->FileName, pilot->Status, pilot->Cost));
        }

        std::ranges::sort(store);

        for (const std::string& line : store)
        {
            text += line;
        }

        return text;
    }

    PinnedSaves::PinnedSaves(std::span<const std::string_view> names) : _Kept(SavePath)
    {
        const std::filesystem::path folder = PinnedSaveFolderPath();
        std::filesystem::remove_all(folder);
        std::filesystem::create_directories(folder);
        const std::string pinned = std::format("data\\{}\\", PinnedSaveFolder);

        // The save folder also holds what the game ships there (campaign starts, solo missions, multiplayer maps):
        // copies of all of it but the saves, and (port-only, Redux HD) the co-op campaigns kept, which the co-op HOST GAME
        // lists.
        for (const std::string& file : MCFileSystem::FindFiles(GamePath(_Kept, "*")))
        {
            if (const std::string extension = std::filesystem::path(file).extension().string();
                MCPort::StrICmp(extension, SaveExtension) != 0 &&
                MCPort::StrICmp(extension, MCCoopCampaign::CopyExtension) != 0)
            {
                MCTest::Scope scope(std::format("pinning the saves: copying {}", file));
                REQUIRE(MCFileSystem::CopyFile(_Kept + file, pinned + file));
            }
        }

        for (const std::string_view name : names)
        {
            std::ofstream(folder / std::format("{}{}", name, SaveExtension));
        }

        SetSaveFolder(pinned);
    }

    PinnedSaves::~PinnedSaves()
    {
        SetSaveFolder(_Kept);
        std::error_code error;
        std::filesystem::remove_all(PinnedSaveFolderPath(), error);

        if (error)
        {
            std::cout << "  can't remove the pinned saves' folder: " << error.message() << "\n";
        }
    }

    SaveGameCleanup::SaveGameCleanup() : _Folder(UserFolder() / "data" / "savegame")
    {
        for (const std::filesystem::path& file : Files())
        {
            _Before.insert(file);
        }
    }

    SaveGameCleanup::~SaveGameCleanup()
    {
        for (const std::filesystem::path& file : Files())
        {
            std::error_code error;

            if (!_Before.contains(file) && !std::filesystem::remove(file, error) && error)
            {
                std::cout << "  can't remove the save " << file.string() << ": " << error.message() << "\n";
            }
        }
    }

    std::vector<std::filesystem::path> SaveGameCleanup::Files() const
    {
        std::vector<std::filesystem::path> files;
        // No save folder yet (before the game first saves) is no files.
        std::error_code error;

        for (const auto& entry : std::filesystem::directory_iterator(_Folder, error))
        {
            if (entry.is_regular_file())
            {
                files.push_back(entry.path());
            }
        }

        return files;
    }

    RepairShapes::RepairShapes()
    {
        MCShapeFile file;
        std::vector<MCHdArt::LineArtFrame> lineArt;
        const auto read = [&file](MCRegisteredBlock& shapes)
        {
            MCRegisteredBlock block(file.GetLength(), MCDataKind::Shapes);
            REQUIRE_EQ(file.Read(block.Bytes()), static_cast<int32_t>(block.Bytes().size()));
            file.Close();
            shapes = std::move(block);
        };

        // A diagram's runs of frames, a location a frame from each first, and its sold-out outline.
        const auto tie = [&lineArt](const MCRegisteredBlock& shapes, std::initializer_list<int32_t> diagram,
                                    int32_t locations, int32_t soldOut, std::optional<size_t> mech)
        {
            const MCAddressKey table = MCAddressKey::OfData(shapes.Bytes());
            const auto add = [&](int32_t frame)
            {
                lineArt.push_back({table, frame,
                                   mech.has_value() ? MCLogistics::RepairShapesDrawn(*mech, frame)
                                                    : std::vector<MCSharpLines::MCDrawnLoop>{}});
            };

            for (const int32_t first : diagram)
            {
                for (int32_t location = 0; location < locations; ++location)
                {
                    add(first + location);
                }
            }

            add(soldOut);
        };

        for (size_t mech = 0; mech < Mechs.size(); ++mech)
        {
            const std::string name = std::format("{}mechrep{:02}.shp", ArtPath, mech);
            const MCTest::Scope scope(name);
            REQUIRE_EQ(file.Open(name), 0);
            read(Mechs[mech]);
            tie(Mechs[mech], {MCLogistics::MechArmorShapes, MCLogistics::MechInternalShapes},
                MCLogistics::MechDiagramLocations, MCLogistics::MechSoldOutShape, mech);
        }

        for (size_t vehicle = 0; vehicle < Vehicles.size(); ++vehicle)
        {
            if (file.Open(std::format("{}vr1{:02}.shp", ArtPath, vehicle)) == 0)
            {
                read(Vehicles[vehicle]);
                tie(Vehicles[vehicle], {MCLogistics::VehicleArmorShapes}, MCLogistics::VehicleDiagramLocations,
                    MCLogistics::VehicleSoldOutShape, std::nullopt);
            }
        }

        MCHdArt::SetLineArtFrames(lineArt, MCHdArt::LineArtSet::Logistics);
    }

    RepairShapes::~RepairShapes()
    {
        // Before the shapes' memory goes.
        MCHdArt::SetLineArtFrames({}, MCHdArt::LineArtSet::Logistics);
    }

    std::filesystem::path PrefsPath()
    {
        // The game's saves asked before (SavePrefs writes off the game's thread) on the disk first.
        FinishPrefsWrites();
        MCCoopCampaign::FinishKeeping();
        return MCTest::SettingsFolder() / PrefsFile;
    }

    KeepPrefs::KeepPrefs() : _Path(PrefsPath())
    {
        std::ifstream file(_Path, std::ios::binary);
        _Existed = file.is_open();
        _Contents.assign(std::istreambuf_iterator<char>(file), {});
    }

    KeepPrefs::~KeepPrefs()
    {
        // A save still being written would land over what's put back.
        FinishPrefsWrites();
        MCCoopCampaign::FinishKeeping();

        if (_Existed)
        {
            if (!(std::ofstream(_Path, std::ios::binary | std::ios::trunc) << _Contents))
            {
                std::cout << "  can't put back the prefs " << _Path.string() << "\n";
            }

            return;
        }

        if (std::error_code error; !std::filesystem::remove(_Path, error) && error)
        {
            std::cout << "  can't remove the prefs " << _Path.string() << ": " << error.message() << "\n";
        }
    }

    namespace
    {
        /// <summary>
        /// The log file named by option <paramref name="option"/>, opened for appending with a <c>== &lt;test&gt;</c>
        /// line first (each isolated test runs in a process of its own and adds its section), or a closed stream
        /// without the option.
        /// </summary>
        std::ofstream OpenLog(std::string_view option)
        {
            const std::optional<std::string_view> name = MCTest::Option(option);

            if (!name)
            {
                return {};
            }

            std::ofstream log(MCFileSystem::FromUtf8(*name), std::ios::app);

            if (log.is_open())
            {
                log << "== " << MCTest::CurrentTestName() << "\n";
            }

            return log;
        }

        /// <summary>Every present: the --present-log line, the --present-shot screenshot, then <see cref="OnPresent"/>.</summary>
        void Presented()
        {
            static std::ofstream presentLog = OpenLog("present-log");
            static const std::string shotsWanted = []
            {
                const std::optional<std::string_view> shotList = MCTest::Option("present-shot");
                return shotList ? std::format(",{},", *shotList) : std::string();
            }();
            static int32_t presentIndex = 0;

            if (presentLog.is_open())
            {
                presentLog << std::format("{} 0x{:08x}\n", presentIndex, MCScreenInput::ScreenHash()) << std::flush;
            }

            const std::optional<std::string_view> shots = MCTest::Option("shots");

            if (shots && shotsWanted.contains(std::format(",{},", presentIndex)))
            {
                static_cast<void>(MCInput::Display()->SaveScreenshot(MCFileSystem::FromUtf8(*shots) /
                                                                     std::format("present{}.bmp", presentIndex)));
            }

            presentIndex++;

            if (OnPresent)
            {
                OnPresent();
            }
        }

        /// <summary>Folds <paramref name="value"/>'s bytes into the FNV-1a hash <paramref name="hash"/>.</summary>
        template <typename T> void Fold(uint32_t& hash, const T& value)
        {
            const auto bytes = std::bit_cast<std::array<uint8_t, sizeof(T)>>(value);

            for (const uint8_t byte : bytes)
            {
                hash = (hash ^ byte) * 0x01000193;
            }
        }

        /// <summary>Folds a vector's three floats into <paramref name="hash"/>.</summary>
        void FoldVector(uint32_t& hash, const MCVector3D& vector)
        {
            Fold(hash, vector.X);
            Fold(hash, vector.Y);
            Fold(hash, vector.Z);
        }
    }

    uint32_t StateHash()
    {
        uint32_t hash = 0x811c9dc5;
        Fold(hash, Turn);
        Fold(hash, ScenarioTime);
        Fold(hash, MCPort::RandState());

        if (Scenario() == nullptr)
        {
            return hash;
        }

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);

            if (mover == nullptr)
            {
                continue;
            }

            Fold(hash, partId);
            FoldVector(hash, mover->Position);
            FoldVector(hash, mover->Frame.I);
            FoldVector(hash, mover->Frame.J);
            FoldVector(hash, mover->Frame.K);
            Fold(hash, mover->Status);

            for (int32_t i = 0; i < mover->NumBodyLocations(); i++)
            {
                Fold(hash, mover->Body[i].CurInternalStructure);
                Fold(hash, mover->Body[i].DamageState);
            }

            for (int32_t i = 0; i < mover->NumArmorLocations(); i++)
            {
                Fold(hash, mover->Armor[i].CurArmor);
            }

            if (std::shared_ptr<MCMechWarrior> pilot = mover->GetPilot(); pilot != nullptr)
            {
                Fold(hash, pilot->Status);
                Fold(hash, pilot->OrderState);
                Fold(hash, pilot->CurTacOrder.Id);
                Fold(hash, pilot->CurTacOrder.Code);
            }
        }

        for (int32_t i = 0; i < Scenario()->Objectives.Count(); i++)
        {
            Fold(hash, Scenario()->Objectives[i].Status);
        }

        return hash;
    }

    bool Available()
    {
        static const bool available = []
        {
            // --game <folder>, else the current folder when it holds the game (as the game looks for SYSTEM.CFG).
            const std::optional<std::string_view> option = MCTest::Option("game");
            const std::filesystem::path root =
                option ? MCFileSystem::FromUtf8(*option) : std::filesystem::current_path();

            if (!MCGameFolder::HasGameData(root))
            {
                return false;
            }

            MCFileSystem::SetGameRoot(root);
            return true;
        }();

        if (!available)
        {
            MCTest::ReportMissingGame("pass --game <the MechCommander Gold install>");
        }

        return available;
    }

    void OpenFastFiles()
    {
        static bool opened = false;

        if (opened)
        {
            return;
        }

        opened = true;
        MCFastFileSet& fastFiles = MCGameContext::Current().FastFiles();

        for (const std::string_view name : {"art.fst", "mission.fst", "misc.fst", "terrain.fst", "shapes.fst"})
        {
            static_cast<void>(fastFiles.Open(name));
        }
    }

    namespace
    {
        /// <summary>What the process booted: 0 nothing yet, -1 logistics, -2 a map's preview, else a mission segment.</summary>
        int32_t booted = 0;
        constexpr int32_t BootedPreview = -2;

        /// <summary>Set by StartLogistics: the boot's clock moves on with the presents.</summary>
        bool clockFollowsPresents = false;

        /// <summary>
        /// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): set by StartLogistics and StartLobby: the boot shows
        /// BootOptions.MenusStyle. A mission's boot keeps the original's (CLASSIC).
        /// </summary>
        bool menusBoot = false;

        /// <summary>
        /// Port-only (CLASSIC): whether a menus' boot's last frame was a battle's (its load or play), so the style
        /// changes only as one starts or ends (FollowBattleStyle), a style a test picks in between kept.
        /// </summary>
        bool wasBattle = false;

        /// <summary>
        /// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): a menus' boot's battle in BootOptions.BattleStyle, picked
        /// as its load is about to start (MCMission::StartScenario follows the style before the terrain makes 1998's
        /// map); BootOptions.MenusStyle again once it is ending, before its results are made (MCMission::Run's end of a
        /// scenario, which a test sets between frames). A battle the game ends within a frame has its results made in
        /// BattleStyle.
        /// </summary>
        void FollowBattleStyle()
        {
            if (!menusBoot || Mission() == nullptr)
            {
                return;
            }

            const MCMissionState state = Mission()->State;
            const bool ending = (ScenarioResult != 0 || Mission()->EndScenarioRequested != 0) &&
                                Scenario() != nullptr && !Scenario()->StartingUp;
            const bool battle =
                state == MCMissionState::StartScenario || (state == MCMissionState::Scenario && !ending);

            if (battle != wasBattle)
            {
                wasBattle = battle;
                GInterfaceStyle = std::to_underlying(battle ? BootOptions.BattleStyle : MCInterfaceStyle::Classic);
            }
        }

        /// <summary>RunGame up to MCGuiSystem::Run, with <paramref name="commandLine"/>, in a hidden window.</summary>
        bool Boot(std::string commandLine);

        /// <summary>
        /// The boot's clock, a manual one the boot installs in the context current then (a test that installs a clock of
        /// its own over it fails with std::bad_cast).
        /// </summary>
        MCManualClock& BootClock()
        {
            return dynamic_cast<MCManualClock&>(MCGameContext::Current().Clock());
        }
    }

    std::shared_ptr<MCMover> OrderMissionOneAttack()
    {
        constexpr int32_t UllerPart = 896;
        constexpr int32_t FirstPlayerPart = 0x200;
        constexpr int32_t PlayerMechs = 3;
        std::shared_ptr<MCMover> uller = GetMoverFromPartId(UllerPart);

        for (int32_t partId = FirstPlayerPart; uller != nullptr && partId < FirstPlayerPart + PlayerMechs; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId); mover != nullptr)
            {
                MCTacticalOrder order;
                order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 0);
                order.Target = uller;
                order.AttackParams.Type = 1;
                order.AttackParams.Method = 0;
                order.AttackParams.Range = -1;
                order.AttackParams.Pursue = -1;
                mover->HandleTacticalOrder(order, 1, 0);
            }
        }

        return uller;
    }

    void ParkCursor()
    {
        constexpr float MiddleX = 320.5f;
        constexpr float MiddleY = 240.5f;

        if (const std::shared_ptr<MCDisplay> display = MCInput::Display(); display != nullptr)
        {
            SDL_Event motion{};
            motion.type = SDL_EVENT_MOUSE_MOTION;
            motion.motion.windowID = SDL_GetWindowID(&display->Window());
            display->LogicalToWindow(MiddleX, MiddleY, motion.motion.x, motion.motion.y);
            MCInput::HandleEvent(motion);
        }
    }

    bool StartMission(int32_t segment)
    {
        if (booted != 0)
        {
            return booted == segment && Scenario() != nullptr;
        }

        booted = segment;

        if (!Boot("-mission " + std::to_string(segment)))
        {
            return false;
        }

        ParkCursor();

        // The scenario loads and then counts down its start-up; run until units are moving.
        for (int32_t frame = 0; frame < 3000; frame++)
        {
            RunFrame(1.0f / 15.0f);

            if (Scenario() != nullptr && Mission()->State == MCMissionState::Scenario && Turn > 30)
            {
                return true;
            }
        }

        std::cout << "  the scenario never started (mission state " << std::to_underlying(Mission()->State) << ")\n";
        return false;
    }

    bool StartPreview(std::string_view map)
    {
        constexpr int32_t MostFrames = 3000;
        constexpr float FrameSeconds = 1.0f / 15.0f;

        if (booted != 0)
        {
            return false;
        }

        booted = BootedPreview;

        if (!Boot(std::format("--preview-map {}", map)))
        {
            return false;
        }

        ParkCursor();

        // The scenario loads and counts down its start-up; the preview pauses it then.
        for (int32_t frame = 0; frame < MostFrames; frame++)
        {
            RunFrame(FrameSeconds);

            if (Scenario() != nullptr && Mission()->State == MCMissionState::Scenario && GamePaused)
            {
                return true;
            }
        }

        std::cout << "  the preview never paused (mission state " << std::to_underlying(Mission()->State) << ")\n";
        return false;
    }

    bool WaitForPiecesRead(uint64_t from, uint64_t bytes)
    {
        constexpr int32_t PieceWaitMs = 10000;

        for (int32_t waited = 0; waited < PieceWaitMs && MCFilesAhead::PiecesReadBytes() - from < bytes; ++waited)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        return MCFilesAhead::PiecesReadBytes() - from >= bytes;
    }

    size_t PrintGuardedReads(std::string_view label)
    {
        const std::optional<std::vector<MCHdArt::GuardedRead>> reads = MCHdArt::GuardedReads();
        size_t total = 0;

        for (const MCHdArt::GuardedRead& read : reads.value_or(std::vector<MCHdArt::GuardedRead>{}))
        {
            total += read.Count;
            std::cout << std::format("  {}: {} x {}\n", label, read.Count, read.Kind);

            for (const std::string& example : read.Examples)
            {
                std::cout << std::format("    {}\n", example);
            }
        }

        return total;
    }

    bool StartLogistics(const std::function<void()>& afterBoot)
    {
        if (booted != 0)
        {
            return booted == -1 && GlobalLog() != nullptr;
        }

        booted = -1;
        // The screen wipes draw frames until a quarter of a second has passed.
        clockFollowsPresents = true;
        menusBoot = true;

        if (!Boot(""))
        {
            return false;
        }

        if (afterBoot)
        {
            afterBoot();
        }

        // The intro movies and the main menu's entrance.
        for (int32_t frame = 0; frame < 3000; frame++)
        {
            RunFrame(1.0f / 15.0f);

            // Escape at the first: the released game has them, though a test folder may not, and played whole they outlast
            // these frames.
            if (GuiSystem().SmackerWindow != nullptr)
            {
                GuiSystem().SmackerWindow->EndSmackerMovie();
                EscapedSmackerMovie = -1;
            }

            if (Mission()->State == MCMissionState::Logistics && MainMenuUp() && GuiSystem().SmackerWindow == nullptr &&
                !MCScreenChange::Running())
            {
                return true;
            }
        }

        std::cout << "  logistics never came up (mission state " << std::to_underlying(Mission()->State) << ")\n";
        return false;
    }

    bool StartLobby(std::string_view commandLine)
    {
        if (booted != 0)
        {
            return false;
        }

        booted = -1;
        clockFollowsPresents = true;
        menusBoot = true;

        if (!Boot(std::string(commandLine)))
        {
            return false;
        }

        for (int32_t frame = 0; frame < 3000; frame++)
        {
            RunFrame(1.0f / 15.0f);

            // The room (the flow's top, the remade room shown) once the lobby's join is done, or a dialog saying it
            // failed (the dialog's model said, or the remade one over the games list: SPEC-menus.md's stage 3).
            if (Mission()->State == MCMissionState::Logistics && GlobalLog() != nullptr &&
                ((MCMenuScreens::Top() == MCMenuScreens::Room() && RoomScreenShown()) ||
                 GlobalLog()->Message->IsShowing() || MCRmlDialogs::Shown()) &&
                GuiSystem().SmackerWindow == nullptr && !MCScreenChange::Running())
            {
                return true;
            }
        }

        std::cout << "  the lobby's logistics never came up (mission state " << std::to_underlying(Mission()->State)
                  << ")\n";
        return false;
    }

    bool StartCampaignMission()
    {
        // Two seconds settle a screen change's wipe.
        const auto settle = []
        {
            for (int32_t frame = 0; frame < 30; frame++)
            {
                RunFrame(1.0f / 15.0f);
            }
        };

        settle();
        // The remade CAMPAIGNS' NEW CAMPAIGN on the original campaign.
        MCMainMenuModel::NewCampaign(MCSaves::MCCampaign::Original);
        settle();
        {
            // Pinned only for the set-up: starting the scenario takes logistics down.
            const std::shared_ptr<MCLogistics> logistics = GlobalLog();
            REQUIRE_EQ(logistics->CurrentMission, 0);
            REQUIRE_EQ(Mission()->CurrentScenario, 0);
            std::shared_ptr<MCLogMech> mech;
            REQUIRE_EQ(logistics->ForceMechList->GetMechInfo(0, mech), 0);
            logistics->DeploySlots[0][0].Unit = 0;
            mech->Deployed = true;
        }

        // The remade briefing's BEGIN MISSION (MCDeploy::Begin's request): the loading screen's change hides the
        // campaign's screens before logistics goes. The mouse over the briefing, as a player's is (taken by the remade
        // screen, the move still moves the game's cursor).
        REQUIRE(MCCampaignMenu::Shown());
        ParkCursor();
        Mission()->RequestScenario(Mission()->Scenarios[0]);
        return CampaignScenarioStarts();
    }

    bool CampaignScenarioStarts()
    {
        // 200 seconds: a fan campaign's mission loads its own map and art.
        constexpr int32_t MostFrames = 3000;

        for (int32_t frame = 0; frame < MostFrames; frame++)
        {
            RunFrame(1.0f / 15.0f);

            if (Mission()->State == MCMissionState::Scenario && Scenario() != nullptr && !Scenario()->StartingUp)
            {
                return true;
            }
        }

        std::cout << "  the campaign's scenario never started (mission state " << std::to_underlying(Mission()->State)
                  << ")\n";
        return false;
    }

    bool ReachFirstResults(uint32_t result, const std::function<void()>& inMission)
    {
        // Twenty seconds: the scenario's end and the results' fade in.
        constexpr int32_t MostFrames = 300;

        if (!StartLogistics())
        {
            return false;
        }

        REQUIRE(StartCampaignMission());

        if (inMission)
        {
            inMission();
        }

        ScenarioResult = result;
        Mission()->EndScenarioRequested = -1;

        for (int32_t frame = 0; frame < MostFrames && Mission()->State != MCMissionState::Results; frame++)
        {
            RunFrame(1.0f / 15.0f);
        }

        REQUIRE(Mission()->State == MCMissionState::Results);
        REQUIRE(Mission()->ResultsUp());
        return true;
    }

    namespace
    {
        /// <summary>
        /// A CLASSIC problem left open while the CLASSIC menus' session fixes it (sent 13 Dec): words its message holds,
        /// and what it is.
        /// </summary>
        struct MCClassicOpen
        {
            std::string_view Has;
            std::string_view What;
        };

        /// <summary>None open: LOAD MAP's points, a waiting player's note and the right part past 16:9 fixed (14 Dec).</summary>
        constexpr std::array<MCClassicOpen, 0> ClassicOpen{};

        constexpr std::string_view Between = "; ";

        /// <summary>The problems already reported in each test, at each window: each once.</summary>
        std::set<std::string>& ClassicReported()
        {
            static std::set<std::string> reported;
            return reported;
        }

        /// <summary>
        /// Port-only (the user's, 13 Dec: "Yes check classic screens"): each frame the menus show a CLASSIC screen, what's
        /// wrong with it, each problem once a test at each window: every state the tests reach is checked.
        /// </summary>
        void CheckClassicFrame()
        {
            const MCOptionalRef<MCRmlMenus> running = MCRmlMenus::Running();

            if (!running.has_value())
            {
                return;
            }

            for (MCRmlLayer* layer : {&running->get().Menus(), &running->get().Mission()})
            {
                Rml::Context& context = layer->Context();
                const std::string wrong = ClassicProblems(context);
                const Rml::Vector2i size = context.GetDimensions();
                const std::string where = std::format("CLASSIC at {}x{}: ", size.x, size.y);

                for (size_t at = 0; at < wrong.size();)
                {
                    const size_t end = std::min(wrong.find(Between, at), wrong.size());
                    const std::string problem = wrong.substr(at, end - at);
                    at = end + Between.size();

                    if (ClassicReported()
                            .insert(std::format("{} {}{}", MCTest::CurrentTestName(), where, problem))
                            .second)
                    {
                        CHECK_EQ(where + problem, where);
                    }
                }
            }
        }
    }

    namespace
    {
        bool Boot(std::string commandLine)
        {
            // The menus stopped as the run ends, while RmlUi's own statics are all there, as the game stops them before
            // it exits (left to the statics' end, one test's crashed as RmlUi's style sheets went).
            MCTest::AtEnd(
                []
                {
                    // SOLO MISSIONS' look off the game's thread ended first, as the game's end does.
                    MCSoloMissions::Game().Settle();
                    MCRmlFlow::Stop();
                });

            // The game writes its saves and settings under the user folder; keep them out of the real one.
            const std::filesystem::path userRoot = UserFolder();
            std::filesystem::create_directories(userRoot);
            MCFileSystem::SetUserRoot(userRoot);

            // Port-only (SOLO MISSIONS' wins, logistics/MCSoloMissions): the user folder outlives a test, so each start
            // drops the wins an earlier one kept (its frames would show them).
            const std::filesystem::path wins = userRoot / MCFileSystem::FromUtf8(MCSoloMissions::WinsFile);
            std::error_code winsError;
            std::filesystem::remove(wins, winsError);

            if (winsError)
            {
                std::cout << "  the solo missions' wins kept in " << MCFileSystem::ToUtf8(wins)
                          << " can't be removed: " << winsError.message() << "\n";
                return false;
            }

            // Port-only (Redux HD's fan campaigns): --campaign <id> plays the package the game folder's Campaigns\<id>
            // holds, as the game's start does, its writes in the user folder's Campaigns\<id>.
            if (const std::optional<std::string_view> campaign = MCTest::Option("campaign"); campaign.has_value())
            {
                const auto played = MCFanCampaign::Find(MCFileSystem::GameRoot(), userRoot, *campaign);

                if (!played)
                {
                    std::cout << "  --campaign: " << played.error() << "\n";
                    return false;
                }

                MCFanCampaign::Play(std::move(*played));
            }

            // The sound system still runs (as in play), into SDL's silent driver.
            SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");

            if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS))
            {
                std::cout << "  SDL_Init failed: " << SDL_GetError() << "\n";
                return false;
            }

            // RunGame, up to MCGuiSystem::Run. SystemInit reads the paths from SYSTEM.CFG; the FastFiles it opens are
            // every *.fst, so none may be open yet.
            GHiddenWindow = 1;
            GProcessorDevice = BootOptions.ProcessorDevice;
            GNoSound = !BootOptions.Sound;
            // Deterministic runs: game time only moves with RunFrame, and the dice start the same way (RunGame seeds
            // them from the time of day). --seed <n> picks other dice. With the default, mission 1's Uller has its
            // pilot knocked out (4 wounds) in the fight the mission tests stage.
            MCManualClock& clock = MCGameContext::Current().SetClock(std::make_unique<MCManualClock>());

            if (clockFollowsPresents)
            {
                clock.AdvanceOnPresent();
            }

            const std::optional<std::string_view> seed = MCTest::Option("seed");
            MCPort::SeedRand(seed ? static_cast<uint32_t>(std::stoul(std::string(*seed))) : 10u);
            // The world view shows 480 lines (one world pixel per screen pixel in the 640x480 window) at any zoom
            // request, so what is on screen, and so updated, is the same every run.
            MCFixedZoomHeight = BootOptions.FixedZoomHeight;
            MCRmlArt::SetReadsAtOnce(BootOptions.PicturesAtOnce);
            LoadFrameGapMs = 0;
            PaletteName = "palette.gif";
            MCGameContext::Current().SetGuiSystem(std::make_unique<MCGuiSystem>());

            if (GuiSystem().Start(commandLine, 640, 480) != 0)
            {
                std::cout << "  aSystem::start failed\n";
                return false;
            }

            // The original's pace and interface size, not AUTO's size for whatever window a test opens (a test, or
            // BootOptions.Started, sets another).
            GScrollSpeed = AutoScrollSpeed;
            GInterfaceSize = OriginalInterfaceSize;

            if (const std::shared_ptr<MCDisplay> display = MCInput::Display(); display != nullptr)
            {
                display->OnPresent = Presented;

                if (menusBoot)
                {
                    GMenusStyle = std::to_underlying(BootOptions.MenusStyle);
                }

                if (BootOptions.Started)
                {
                    BootOptions.Started();
                }

                // Another window size: the screen follows it, as it does for a player's window in the menus.
                if (BootOptions.WindowWidth > 0 && BootOptions.WindowHeight > 0)
                {
                    SDL_SetWindowSize(&display->Window(), BootOptions.WindowWidth, BootOptions.WindowHeight);
                    SDL_SyncWindow(&display->Window());
                    MCFollowWindowSize();
                }
            }

            for (int32_t i = 0; i < ScreenWindow()->NumberOfChildren(); i++)
            {
                ScreenWindow()->Child(i)->Draw();
            }

            return true;
        }
    }

    bool FinishChanges(float frameSeconds)
    {
        const auto start = std::chrono::steady_clock::now();
        const auto changing = [] { return MCScreenChange::Running() || MCScreenFlow::Waiting(); };

        for (float played = 0.0f; changing() && (played < MostChangeGameSeconds ||
                                                 std::chrono::steady_clock::now() - start < MostChangeWait);
             played += frameSeconds)
        {
            RunFrame(frameSeconds);
        }

        if (!changing())
        {
            return true;
        }

        std::cout << std::format("  the change of screen {} never ended\n", MCScreenChange::Name());
        return false;
    }

    void RunWhileChanging(float frameSeconds)
    {
        // A press's change starts with the frame after it, as one queued behind another does.
        constexpr int32_t Changes = 2;

        for (int32_t change = 0; change < Changes; change++)
        {
            REQUIRE(FinishChanges(frameSeconds));
            RunFrame(frameSeconds);
        }

        // One the last frame started.
        REQUIRE(FinishChanges(frameSeconds));
    }

    std::string ClassicProblems(Rml::Context& context)
    {
        const std::string wrong = MCRmlChecks::ClassicProblems(context);
        std::string left;

        for (size_t at = 0; at < wrong.size();)
        {
            const size_t end = std::min(wrong.find(Between, at), wrong.size());
            const std::string_view problem = std::string_view(wrong).substr(at, end - at);
            at = end + Between.size();

            if (std::ranges::none_of(ClassicOpen, [&](const MCClassicOpen& known)
                                     { return problem.find(known.Has) != std::string_view::npos; }))
            {
                left += std::format("{}{}", problem, Between);
            }
        }

        return left;
    }

    void RunFrame(float seconds)
    {
        FollowBattleStyle();
        BootClock().Advance(static_cast<uint64_t>(static_cast<double>(seconds) * 1e9));
        FrameLength = seconds;
        FrameRate = 1.0f / seconds;
        GuiSystem().PumpMessages();

        if (GuiSystem().SmackerWindow == nullptr)
        {
            GuiSystem().RunFrameCallbacks(true);
        }

        int32_t staticNoise = 0;
        int32_t noiseChance = 0;

        if (Scenario() != nullptr)
        {
            staticNoise = Scenario()->StartingUp;
            noiseChance = Scenario()->StartUpCountdown;
        }

        // Port-only: as the game's frame loop, the frame may be shown after UpdateDisplay returns (MCFramesAhead).
        if (const MCFramesAhead ahead; true)
        {
            UpdateDisplay(0, staticNoise, noiseChance, 0, 0);
        }

        // Port-only: every frame a CLASSIC screen shows, its words whole, in the window and clear.
        CheckClassicFrame();

        // --frames <file>: each frame's movers, to find where two runs part.
        static std::ofstream frameLog = []
        {
            const std::optional<std::string_view> name = MCTest::Option("frames");
            return name ? std::ofstream(MCFileSystem::FromUtf8(*name)) : std::ofstream();
        }();

        if (frameLog.is_open())
        {
            static int32_t frame = 0;
            frameLog << std::format("frame {} turn {} time {:.3f} clock {}", frame++, Turn,
                                    static_cast<double>(ScenarioTime), MCPort::Milliseconds());

            for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId && Scenario() != nullptr; partId++)
            {
                if (std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId); mover != nullptr)
                {
                    const MCVector3D position = mover->GetPosition();
                    frameLog << std::format(" {}:{:.2f},{:.2f}", partId, static_cast<double>(position.X),
                                            static_cast<double>(position.Y));
                }
            }

            frameLog << "\n" << std::flush;
        }

        // --state-log <file>: each frame's state hash, to find where two builds part (tools/ci/baseline.py).
        static std::ofstream stateLog = OpenLog("state-log");

        if (stateLog.is_open() && Scenario() != nullptr)
        {
            static int32_t stateFrame = 0;
            stateLog << std::format("{} 0x{:08x}\n", stateFrame++, StateHash()) << std::flush;
        }
    }
}

std::vector<std::pair<std::string, int32_t>> MCTestGame::MechTrees()
{
    std::vector<std::pair<std::string, int32_t>> trees;
    MCPacketFile pak;

    if (pak.Open(GamePath(SpritePath, "sprites", ".pak")) != 0)
    {
        return trees;
    }

    for (int32_t packet = 0; packet < pak.GetNumPackets(); ++packet)
    {
        MCFitIniFile fit;

        if (pak.SeekPacket(packet) != 0 || pak.GetPacketSize() == 0 ||
            fit.Open(pak, static_cast<uint32_t>(pak.GetPacketSize())) != 0 || fit.SeekBlock("Parts") != 0 ||
            fit.SeekBlock("Main Info") != 0)
        {
            continue;
        }

        if (const MCFitResult<std::string> treeName = fit.Read<std::string>("Name"); treeName.has_value())
        {
            trees.emplace_back(*treeName, packet);
        }
    }

    return trees;
}

namespace
{
    /// <summary>The mech tree in packet <paramref name="packet"/> of the game's sprite PAK.</summary>
    auto MechTreeAt(int32_t packet) -> std::shared_ptr<MCSpriteTree>
    {
        constexpr uint32_t MechTreeType = 0x01000000u;
        return std::static_pointer_cast<MCSpriteTree>(
            AppearanceTypeList().GetAppearance(MechTreeType | static_cast<uint32_t>(packet)));
    }
} // namespace

std::shared_ptr<MCSpriteTree> MCTestGame::FindMechTree(std::string_view name)
{
    for (const auto& [treeName, packet] : MechTrees())
    {
        if (treeName == name)
        {
            return MechTreeAt(packet);
        }
    }

    return nullptr;
}

std::vector<std::shared_ptr<MCSpriteTree>> MCTestGame::EveryMechTree()
{
    std::vector<std::shared_ptr<MCSpriteTree>> trees;

    for (const auto& [name, packet] : MechTrees())
    {
        trees.push_back(MechTreeAt(packet));
    }

    return trees;
}

void MCTestGame::FaceMech(MCBattleMech& mech, float degrees)
{
    MCStaging::FaceMech(mech, degrees);
}

void MCTestGame::SetDownBy(MCMover& unit, MCGameObject& place, float meters)
{
    constexpr float StepMeters = 5.0f;
    constexpr float MostMeters = 200.0f;
    const MCVector3D center = place.GetPosition();

    for (float out = meters; out < MostMeters; out += StepMeters)
    {
        for (const auto [x, y] :
             {std::pair(1.0f, 0.0f), std::pair(-1.0f, 0.0f), std::pair(0.0f, 1.0f), std::pair(0.0f, -1.0f)})
        {
            MCVector3D spot(center.X + x * out * WorldUnitsPerMeter, center.Y + y * out * WorldUnitsPerMeter, 0.0f);

            if (const auto [row, col] = CellAt(spot);
                CellPassable(row, col) && GlobalMoveMap().Connects(spot, unit.GetPosition()))
            {
                spot.Z = MCTerrain::GetTerrainElevation(spot);
                unit.SetPosition(spot);
                std::cout << std::format("  unit {} set down {:.0f} m from part {}\n",
                                         static_cast<int32_t>(unit.PartId), out, static_cast<int32_t>(place.PartId));
                return;
            }
        }
    }

    FAIL("no open ground there");
}

void MCTestGame::PlaceUnit(MCMover& unit, MCVector3D at)
{
    unit.UpdatePathLock(0);
    unit.SetPosition(at);
    GameObjectMap().UpdateObject(unit);
    unit.UpdatePathLock(1);
}

void MCTestGame::SendUnit(MCMover& unit, const MCVector3D& goal, bool runs, int32_t selectionIndex)
{
    MCTacticalOrder order;
    const MCWayPathPoint way{goal, runs};
    order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
    order.InitWayPath(std::span(&way, 1));
    order.MoveParams.WayPath.Mode[0] = runs ? 1 : 0;
    order.MoveParams.Wait = 0;
    order.SelectionIndex = selectionIndex;
    unit.HandleTacticalOrder(order, 1, 0);
}

MCVector3D MCTestGame::TileMiddle(int32_t tileR, int32_t tileC)
{
    return MapCellToWorldPos(tileR * MapCellDim + MapCellDim / 2, tileC * MapCellDim + MapCellDim / 2);
}

void MCTestGame::BringDown(int32_t tileR, int32_t tileC)
{
    constexpr float MoreThanItTakes = 10000.0f;
    std::shared_ptr<MCMiscTerrainObject> feature;
    ObjectList()->FindIf(
        [&](MCBaseObject& object)
        {
            if (object.ObjectClass != MCObjectClass::MiscTerrainObject)
            {
                return false;
            }

            auto& there = static_cast<MCMiscTerrainObject&>(object);
            const MCVertexCell tile = MCVertexCell::Of(there.BlockNumber, there.VertexNumber);

            if (tile.Row != tileR || tile.Col != tileC)
            {
                return false;
            }

            feature = there.SharedAs<MCMiscTerrainObject>();
            return true;
        });

    REQUIRE(feature != nullptr);
    MCWeaponShotInfo shot;
    shot.Damage = MoreThanItTakes;
    feature->HandleWeaponHit(shot, 0);
    REQUIRE(feature->Destroyed);
}

int32_t MCTestGame::TerrainObjectPart(const MCBuildingPlace& place)
{
    constexpr int32_t BlockObjects = 400;
    constexpr int32_t PartsPerObject = 8;
    constexpr int32_t FirstTerrainPart = 0x1000;
    return (place.Block * BlockObjects + place.Index) * PartsPerObject + FirstTerrainPart;
}

void MCTestGame::StockStore(int32_t count)
{
    for (const auto& mech : GlobalLog()->PurMechList->Mechs)
    {
        for (const auto& variant : mech->Variants)
        {
            if (variant != nullptr)
            {
                variant->NumAvailable = count;
            }
        }
    }

    for (const std::shared_ptr<MCLogInventoryItem>& item : GlobalLog()->PurchaseComponents->Items)
    {
        item->Count = count;
    }

    for (const auto& vehicle : GlobalLog()->PurVehicleList->Vehicles)
    {
        vehicle->Data->NumAvailable = count;
    }
}

void MCTestGame::StripFitted(MCLogMech& mech)
{
    for (std::vector<MCMechBay::MCFittedCopy> copies = MCMechBay::FittedCopies(mech); !copies.empty();
         copies = MCMechBay::FittedCopies(mech))
    {
        const MCMechBay::MCFittedCopy& copy = copies.front();
        REQUIRE(MCMechBay::TakeOut(mech, *copy.Item, static_cast<uint8_t>(copy.Copy->ItemNum)).has_value());
    }
}

void MCTestGame::OwnUnits(int32_t units)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    REQUIRE(logistics != nullptr);
    REQUIRE(!logistics->PurMechList->Mechs.empty());
    const std::unique_ptr<MCPurMechData>& variant = logistics->PurMechList->Mechs.front()->Variants.front();
    REQUIRE(variant != nullptr);
    const std::string profile = variant->FileName;

    while (NumUnits() < units)
    {
        REQUIRE(logistics->MechList->AddMech(profile, false, true, true) != nullptr);
    }
}

bool MCTestGame::SaveWholeWindow(const std::filesystem::path& path)
{
    MCDisplay& display = *MCInput::Display();
    std::optional<MCWindowFrame> taken;

    if (!display.RecordWindow([&taken](MCWindowFrame&& frame) { taken = std::move(frame); }))
    {
        return false;
    }

    RunFrame(1.0f / 15.0f);
    // A frame run ahead is shown (and read back) once it's drawn.
    display.ShowPresented();
    display.RecordWindow({});

    if (!taken.has_value())
    {
        return false;
    }

    SDL_Surface* surface =
        SDL_CreateSurfaceFrom(taken->Width, taken->Height, SDL_PIXELFORMAT_RGBA32, taken->Pixels.data(),
                              taken->Width * static_cast<int>(sizeof(SDL_Color)));

    if (surface == nullptr)
    {
        return false;
    }

    const bool saved = SDL_SavePNG(surface, MCFileSystem::ToUtf8(path).c_str());
    SDL_DestroySurface(surface);
    return saved;
}
