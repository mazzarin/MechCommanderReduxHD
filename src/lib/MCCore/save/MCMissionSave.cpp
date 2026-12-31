#include "stdafx.h"
#include "save/MCMissionSave.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCScreenChange.h"
#include "iface/MCBattleModel.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFitIniFile.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMods.h"
#include "logistics/MCModsAsk.h"
#include "logistics/MCPauseScreen.h"
#include "logistics/MCSaves.h"
#include "logistics/MCSavesMenu.h"
#include "main/MCLogistics.h"
#include "mission/MCMission.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "object/MCForces.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"
#include "save/MCBattleSave.h"
#include "save/MCSaveArchive.h"
#include "terrain/MCMinimap.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlFlow.h"

namespace
{
    constexpr std::string_view BattlePart = "battle";
    constexpr std::string_view SaveBlock = "MissionSave";
    constexpr std::string_view SettingsBlock = "PlayedSettings";
    /// <summary>The map's files, each by itself: how many, and each one's kind and digest.</summary>
    constexpr std::string_view MapFilesBlock = "MapFiles";
    constexpr std::string_view MapFileCount = "Count";
    constexpr std::string_view MapFileFormat = "File{}";
    /// <summary>More than any map has.</summary>
    constexpr int32_t MostMapFiles = 64;
    constexpr std::string_view HeaderName = "a mission save's header";

    /// <summary>What a refused load says (the spec's "A save that can't be loaded").</summary>
    constexpr std::string_view SayEyebrow = "Load game";
    constexpr std::string_view NeedsPackageFormat = "This save needs {}.";
    constexpr std::string_view BattleGoneText = "This battle can't be restored.";
    constexpr std::string_view StartMissionWord = "Start mission";
    /// <summary>Asked before a load takes down a battle that couldn't come back if it failed.</summary>
    constexpr std::string_view LoadOverUnsavedText = "This battle can't be saved. Load anyway?";
    constexpr std::string_view CancelWord = "Cancel";

    constexpr std::string_view SavedChange = "to a saved battle";

    using MCTelemetry::MCLoadRefusal;
    /// <summary>The files' kinds, as the reports name them (MCTelemetry::MCRefusedLoad's Kind).</summary>
    constexpr std::string_view MissionSaveKind = "battle";
    constexpr std::string_view CampaignSaveKind = "sav";

    struct MCBuild
    {
        std::string Version;
        std::string Commit;
    };

    MCBuild& Build()
    {
        static MCBuild build;
        return build;
    }

    MCMissionSave::MCHeader HeaderNow(const MCMissionLaunch& launch, MCMissionSave::MCMadeBy by)
    {
        return {.Format = MCMissionSave::FormatVersion,
                .Version = Build().Version,
                .Commit = Build().Commit,
                .Scenario = launch.Scenario,
                .Operation = launch.Operation,
                .Number = launch.Number,
                .Title = launch.Title,
                .SoloFile = launch.SoloFile,
                .Package = launch.Package,
                .PackageTitle = MCFanCampaign::InPlay().has_value() ? MCFanCampaign::InPlay()->Title : std::string(),
                .Time = ScenarioTime,
                .Date = std::format("{:%FT%TZ}",
                                    std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now())),
                .Force = MCMissionSave::ForcePlace(),
                .Data = launch.Data,
                .Settings = MCPlayedSettings::All(),
                .Quick = by == MCMissionSave::MCMadeBy::QuickSave};
    }

    /// <summary>The header as a FIT, what a campaign's save says of itself in the same blocks (MCSaves::ReadSettings).</summary>
    std::string Text(const MCMissionSave::MCHeader& header, const MCMissionLaunch& launch)
    {
        MCFitIniFile file;
        file.Open(HeaderName, MCFileMode::CreateInMemory);
        file.WriteBlock(SaveBlock);
        file.WriteIdLong("Format", header.Format);
        file.WriteIdString("Version", header.Version);
        file.WriteIdString("Commit", header.Commit);
        file.WriteIdString("Scenario", header.Scenario);
        file.WriteIdLong("Operation", header.Operation);
        file.WriteIdLong("Number", header.Number);
        file.WriteIdString("Title", header.Title);

        if (header.SoloFile.has_value())
        {
            file.WriteIdString("SoloFile", *header.SoloFile);
        }

        if (header.Package.has_value())
        {
            file.WriteIdString("Package", *header.Package);
            file.WriteIdString("PackageTitle", header.PackageTitle);
        }

        if (header.Quick)
        {
            file.WriteIdLong("Quick", 1);
        }

        file.WriteIdFloat("Time", header.Time);
        file.WriteIdString("Date", header.Date);

        if (header.Force.has_value())
        {
            file.WriteIdFloat("ForceX", header.Force->X);
            file.WriteIdFloat("ForceY", header.Force->Y);
        }

        file.WriteIdString("MissionData", std::format("{:016x}", header.Data.Mission));
        file.WriteIdString("MapData", std::format("{:016x}", header.Data.Map));
        file.WriteBlock(MapFilesBlock);
        // (More than the reader takes: none, rather than some of them.)
        const size_t files = header.Data.MapFiles.size();
        const size_t mapFiles = files <= static_cast<size_t>(MostMapFiles) ? files : 0;
        file.WriteIdLong(MapFileCount, static_cast<int32_t>(mapFiles));

        for (size_t at = 0; at < mapFiles; at++)
        {
            const auto& [kind, digest] = header.Data.MapFiles[at];
            file.WriteIdString(std::format(MapFileFormat, at), std::format("{} {}", kind, digest));
        }

        file.WriteBlock("Planet");
        file.WriteIdLong("Setting", launch.Planet);
        file.WriteBlock("General");
        file.WriteIdLong("MissionNumber", launch.Mission);
        file.WriteIdLong(MCLogistics::AllTechEntry, launch.AllTech ? 1 : 0);
        file.WriteBlock("ResourcePoints");
        file.WriteIdULong("numPoints", static_cast<uint32_t>(launch.Points));
        file.WriteBlock(SettingsBlock);

        for (const auto& [name, value] : header.Settings)
        {
            file.WriteIdLong(name, value);
        }

        if (!header.SoloFile.has_value())
        {
            MCFanCampaign::WriteSaveRecord(file, header.Scenario);
        }

        // Port-only (SPEC-mods.md): for LOAD GAME's page; its campaign has them whole.
        MCMods::WriteSaveRecord(file, launch.Mods, 0);
        const std::vector<uint8_t> bytes = file.CloseToImage();
        return {bytes.begin(), bytes.end()};
    }

    uint64_t Hash(MCFitIniFile& file, std::string_view name)
    {
        const std::string text = file.Read<std::string>(name).value_or("");
        uint64_t hash = 0;
        // One that doesn't read is no file's.
        std::from_chars(text.data(), text.data() + text.size(), hash, 16);
        return hash;
    }

    std::unexpected<MCMissionSave::MCRefused> Refuse(MCMissionSave::MCRefusal refusal, MCLoadRefusal reason,
                                                     std::string why)
    {
        SDL_Log("Mission save: not loaded: %s", why.c_str());
        return std::unexpected(MCMissionSave::MCRefused{.Refusal = refusal, .Why = std::move(why), .Reason = reason});
    }

    /// <summary>
    /// The reports' account of the build that made <paramref name="header"/>'s save; none for a campaign's save, which
    /// has no header (format 0: <see cref="KindOf"/>).
    /// </summary>
    MCTelemetry::MCSaveDetail MadeBy(const MCMissionSave::MCHeader& header)
    {
        if (header.Format <= 0)
        {
            return {};
        }

        return {.Format = header.Format,
                .MadeVersion = MCSaveReportVersion(header.Version),
                .MadeCommit = MCSaveReportCommit(header.Commit),
                .Quick = header.Quick};
    }

    /// <summary><paramref name="refused"/>, the reports told which build made <paramref name="save"/>.</summary>
    std::unexpected<MCMissionSave::MCRefused> Of(std::unexpected<MCMissionSave::MCRefused> refused,
                                                 const MCMissionSave::MCChecked& save)
    {
        refused.error().Detail = MadeBy(save.Header);
        return refused;
    }

    /// <summary>Why <paramref name="save"/>'s campaign wouldn't load, its data in play; none for one that would.</summary>
    std::optional<MCMissionSave::MCRefused> CampaignRefusal(const MCMissionSave::MCChecked& save)
    {
        const int32_t ahead = save.Launch.RefusalAhead();

        if (ahead == 0)
        {
            return std::nullopt;
        }

        MCMissionSave::MCRefused refused = Of(Refuse(MCMissionSave::MCRefusal::Unreadable, MCLoadRefusal::Campaign,
                                                     std::format("its campaign wouldn't load ({})", ahead)),
                                              save)
                                               .error();
        refused.Says = MCSaves::RefusalText(ahead);
        return refused;
    }

    /// <summary>
    /// The mission up taken out and <paramref name="save"/>'s campaign put back, in the dark: for its battle, its mission
    /// the next to load and the loading screen up; with <paramref name="briefing"/>, the campaign at that mission's
    /// briefing.
    /// </summary>
    std::expected<void, MCMissionSave::MCRefused> Ready(const MCMissionSave::MCChecked& save, bool briefing)
    {
        Mission()->LeaveMission();
        MCMissionLaunch launch = save.Launch;

        if (const std::expected<void, std::string> back = briefing ? launch.PutBackCampaign() : launch.PutBack();
            !back.has_value())
        {
            return Of(Refuse(MCMissionSave::MCRefusal::Unreadable, MCLoadRefusal::Campaign, back.error()), save);
        }

        if (!briefing)
        {
            launch.Data = MCScenarioDataHash(launch.Scenario);
            MCPlayedSettings::Put(save.Header.Settings);
            Mission()->ReadySaved(std::move(launch));
        }

        return {};
    }

    /// <summary>
    /// The battlefield as <paramref name="save"/> left it, its mission loaded (<paramref name="keys"/>,
    /// MCMission::LoadSaved's); where it can't be restored, its campaign again, at the mission's briefing.
    /// </summary>
    std::expected<void, MCMissionSave::MCRefused> Enter(const MCMissionSave::MCChecked& save,
                                                        const std::expected<MCSaveKeys, MCSaveFailure>& keys)
    {
        const std::expected<void, MCSaveFailure> restored = Mission()->EnterSaved(*save.Battle, keys);

        if (restored.has_value())
        {
            MCSaves::NoteLoaded({.Campaign = static_cast<MCSaves::MCCampaign>(save.Launch.Planet),
                                 .Package = save.Launch.Package,
                                 .Solos = save.Launch.SoloFile.has_value()});
            return {};
        }

        // The mission's load took logistics down: the campaign again, for START MISSION.
        const std::expected<void, std::string> back = save.Launch.PutBackCampaign();

        // Port-only (Redux HD): the battle wasn't read at all (MCMission::LoadSaved).
        if (Mission()->GroundRefused() && back.has_value())
        {
            return Of(Refuse(MCMissionSave::MCRefusal::NoGraphicsMemory, MCLoadRefusal::Ground, restored.error().Why),
                      save);
        }

        const MCSaveFailure& failure = restored.error();
        std::unexpected<MCMissionSave::MCRefused> refused =
            Of(Refuse(back.has_value() ? MCMissionSave::MCRefusal::BattleGone : MCMissionSave::MCRefusal::Unreadable,
                      MCLoadRefusal::BattleUnread, failure.Why),
               save);
        refused.error().Detail.Fault = MCSaveFaultName(failure.Fault);
        refused.error().Detail.Section = failure.Section;
        refused.error().Detail.Field = failure.Field;
        return refused;
    }

    /// <summary>Where a save leads: its battle, paused or playing on, or START MISSION's briefing.</summary>
    enum class MCWay : uint8_t
    {
        IntoTheBattle,
        IntoTheBattlePlayingOn,
        ToItsBriefing,
    };

    /// <summary>
    /// The battle a load took out, coming back as that load failed: what to say over it then, and the save that
    /// wouldn't load, for its START MISSION.
    /// </summary>
    struct MCGoingBack
    {
        MCMissionSave::MCRefused Refused;
        std::shared_ptr<const MCMissionSave::MCChecked> Save;
    };

    void Start(const std::shared_ptr<const MCMissionSave::MCChecked>& save, MCWay way,
               const std::shared_ptr<const MCGoingBack>& back = nullptr);

    /// <summary>The battle up as a save of it would have it, to come back to; none where there is none to save.</summary>
    std::shared_ptr<const MCMissionSave::MCChecked> Outgoing()
    {
        if (!MCMissionSave::CanSave())
        {
            return nullptr;
        }

        std::expected<MCMissionSave::MCChecked, MCMissionSave::MCRefused> battle =
            MCMissionSave::Check(MCMissionSave::Take(), true);
        return battle.has_value() ? std::make_shared<const MCMissionSave::MCChecked>(std::move(*battle)) : nullptr;
    }

    /// <summary>
    /// Whether the mission up is past its battle: its end decided, or its results up. Nothing is loaded in its place
    /// then, as its end goes on over whatever comes up (its results, the campaign's save).
    /// </summary>
    bool Ending()
    {
        return Scenario() != nullptr && (Mission()->State == MCMissionState::Results || ScenarioResult != 0 ||
                                         Mission()->EndScenarioRequested != 0);
    }

    /// <summary>What the reports call a save's file: a battle's, or a campaign's made between missions (no header).</summary>
    std::string_view KindOf(const MCMissionSave::MCChecked& save)
    {
        return save.Header.Format > 0 ? MissionSaveKind : CampaignSaveKind;
    }

    MCMissionSave::MCRefused Unopened(int32_t error)
    {
        return Refuse(MCMissionSave::MCRefusal::Unreadable, MCLoadRefusal::Unopened,
                      std::format("it can't be opened ({})", error))
            .error();
    }

    /// <summary>
    /// The battle up paused under words said over it; what's returned lets it go on. One already paused stays so after.
    /// </summary>
    std::function<void()> HoldBattle()
    {
        const bool pauses = Scenario() != nullptr && !std::exchange(GamePaused, true);
        return [pauses]
        {
            if (pauses)
            {
                GamePaused = false;
            }
        };
    }

    /// <summary>
    /// Says why a save isn't loaded, over the menus or the battle, which waits meanwhile; one whose battle is gone offers
    /// START MISSION, <paramref name="save"/>'s mission from its briefing. The reports say it too, the file by its
    /// <paramref name="kind"/>.
    /// </summary>
    void Tell(const MCMissionSave::MCRefused& refused, std::shared_ptr<const MCMissionSave::MCChecked> save,
              std::string_view kind)
    {
        // (A ground refused was reported as it was: MCScenario::Load.)
        if (refused.Refusal != MCMissionSave::MCRefusal::NoGraphicsMemory)
        {
            MCTelemetry::LoadRefused(
                {.Reason = refused.Reason, .Kind = std::string(kind), .Player = true, .Save = refused.Detail});
        }

        const bool inBattle = Scenario() != nullptr;
        const std::function<void()> goOn = HoldBattle();
        MCRmlDialog::MCSay say{.Eyebrow = std::string(SayEyebrow), .OnMain = goOn};

        switch (refused.Refusal)
        {
            case MCMissionSave::MCRefusal::Unreadable:
            case MCMissionSave::MCRefusal::NeedsPackage:
                say.Text = MCSavesMenu::RefusedLine(refused.Says);
                break;
            case MCMissionSave::MCRefusal::BattleGone:
            {
                say.Text = BattleGoneText;

                if (save != nullptr)
                {
                    say.Main = StartMissionWord;
                    say.Other = CancelWord;
                    // The battle let go first: one that can't be left either goes on from its own words (Start's pause).
                    say.OnMain = [save, goOn]
                    {
                        goOn();
                        Start(save, MCWay::ToItsBriefing);
                    };

                    say.OnOther = goOn;
                }
                break;
            }
            case MCMissionSave::MCRefusal::NoGraphicsMemory:
                say.Text = MCMission::NoGraphicsMemoryText;
                break;
        }

        MCRmlDialogs::Show(std::move(say), inBattle ? MCRmlFlow::MCOn::Mission : MCRmlFlow::MCOn::Menus);
    }

    /// <summary>The screen after a save that didn't load once its way in had begun: its briefing, or the main menu.</summary>
    void ShowAfterRefusal(MCMissionSave::MCRefusal refusal)
    {
        if (refusal == MCMissionSave::MCRefusal::BattleGone || refusal == MCMissionSave::MCRefusal::NoGraphicsMemory)
        {
            MCSaves::ShowSavedGame(0);

            // The mission can be begun again as it was launched: its drop in its slots (MCMissionLaunch::PutBack kept it).
            if (refusal == MCMissionSave::MCRefusal::NoGraphicsMemory && !MCDeploy::PutBackKept())
            {
                SDL_Log("Mission save: its drop didn't all go back in its slots");
            }

            return;
        }

        Mission()->BringLogistics();
        MCMainMenuModel::ToMainMenu();
    }

    /// <summary>
    /// <paramref name="save"/>'s way, in a change of screen: its campaign's data, then itself. The battle up comes back
    /// if it fails on the way (<paramref name="back"/>: it's that one's way).
    /// </summary>
    void Start(const std::shared_ptr<const MCMissionSave::MCChecked>& save, MCWay way,
               const std::shared_ptr<const MCGoingBack>& back)
    {
        if (Ending())
        {
            return;
        }

        // The battle up stands still as the screen goes dark: it would play on, to its end even.
        const bool pauses = Scenario() != nullptr && !std::exchange(GamePaused, true);
        const auto outgoing = std::make_shared<std::shared_ptr<const MCMissionSave::MCChecked>>();
        const auto refused = std::make_shared<std::optional<MCMissionSave::MCRefused>>();
        // Whether the mission or campaign up has been taken out for it.
        const auto left = std::make_shared<bool>(false);
        const bool briefing = way == MCWay::ToItsBriefing;
        const bool playsOn = way == MCWay::IntoTheBattlePlayingOn;

        // The screen dark: refused still with nothing changed but the data, which goes back to the campaign held.
        const auto ready = [save, briefing, refused, left]
        {
            if (!refused->has_value())
            {
                *refused = briefing ? CampaignRefusal(*save) : MCMissionSave::Refusal(*save);
            }

            if (refused->has_value())
            {
                if (MCFanCampaign::Change(MCFanCampaign::HeldData()))
                {
                    MCFanCampaign::Shown();
                }

                return;
            }

            *left = true;

            if (const std::expected<void, MCMissionSave::MCRefused> is = Ready(*save, briefing); !is.has_value())
            {
                *refused = is.error();
                ShowAfterRefusal(is.error().Refusal);
            }
            else if (briefing)
            {
                MCFanCampaign::Shown();
                MCSaves::ShowSavedGame(0);
            }
        };

        const auto enter = [save, refused, playsOn](const std::expected<MCSaveKeys, MCSaveFailure>& keys)
        {
            // The screens before it are gone: so are the pictures of the data before it.
            MCFanCampaign::Shown();

            if (const std::expected<void, MCMissionSave::MCRefused> entered = Enter(*save, keys); !entered.has_value())
            {
                *refused = entered.error();
                ShowAfterRefusal(entered.error().Refusal);
                return;
            }

            if (playsOn)
            {
                // Nothing moves until the battlefield is in full view (tell). The keys held before the load are let go.
                GamePaused = true;
                MCInput::LetGoOfKeys();

                // And the battle's own: a scroll key pressed in the load's fade, its release gone with the screen the
                // load left, scrolled the view on.
                if (const std::shared_ptr<MCTacticalInterface> tactical = TacticalInterface(); tactical != nullptr)
                {
                    tactical->ReleaseHeldKeys();
                }

                return;
            }

            // Nothing moves until the player resumes.
            MCPauseScreen::OpenOverMission();
        };

        // What's said once a screen is up again: refused on the way, the battle before it comes back first.
        const auto tell = [save, refused, outgoing, back, playsOn]
        {
            if (playsOn && !refused->has_value())
            {
                GamePaused = false;
                return;
            }

            if (refused->has_value() && *outgoing != nullptr)
            {
                Start(*outgoing, MCWay::IntoTheBattle,
                      std::make_shared<const MCGoingBack>(MCGoingBack{.Refused = **refused, .Save = save}));
            }
            else if (back != nullptr)
            {
                // Back in the battle; or not even there, and it's the first that's told.
                Tell(back->Refused, refused->has_value() ? nullptr : back->Save, KindOf(*back->Save));
            }
            else if (refused->has_value())
            {
                Tell(**refused, nullptr, KindOf(*save));
            }
        };

        MCScreenChange::Start(
            {.Name = std::string(SavedChange),
             .Dark = {{.Part = "change.battle kept",
                       .Run =
                           [outgoing, back]
                       {
                           if (back == nullptr)
                           {
                               *outgoing = Outgoing();
                           }
                       }},
                      MCFanCampaign::ChangePiece(
                          save->Launch.PlayedData(), {{.Part = "change.saved mission", .Run = ready}},
                          [refused, save](const std::string& why)
                          {
                              *refused =
                                  Of(Refuse(MCMissionSave::MCRefusal::Unreadable, MCLoadRefusal::NeedsPackage, why),
                                     *save)
                                      .error();
                          })},
             .Then = [save, briefing, refused, left, enter, pauses, back, tell]
             {
                 if (refused->has_value())
                 {
                     // (On the way back with the battle gone, the load that failed first is what's told.)
                     if (*left || back != nullptr)
                     {
                         tell();
                         return;
                     }

                     if (pauses)
                     {
                         GamePaused = false;
                     }

                     Tell(**refused, save, KindOf(*save));
                     return;
                 }

                 if (!briefing)
                 {
                     const auto keys =
                         std::make_shared<std::expected<MCSaveKeys, MCSaveFailure>>(std::unexpected(MCSaveFailure{}));
                     MCMission::IntoTheBattle([save, keys] { *keys = Mission()->LoadSaved(*save->Battle); },
                                              [enter, keys] { enter(*keys); }, tell);
                 }
                 else if (save->Arrived)
                 {
                     save->Arrived();
                 }
             }});
    }

    /// <summary>
    /// <paramref name="save"/>'s way (<see cref="Start"/>), asked about first where the battle up couldn't come back if it
    /// failed: one whose save its own load would refuse (<see cref="MCMissionSaveFile::Misfits"/>).
    /// </summary>
    void StartOrAsk(const std::shared_ptr<const MCMissionSave::MCChecked>& save, MCWay way)
    {
        if (!MCMissionSave::CanSave() || MCMissionSave::Take().Misfits.empty())
        {
            Start(save, way);
            return;
        }

        // Asked already: pressed again, it stands as it is.
        if (MCRmlDialogs::Shown())
        {
            return;
        }

        SDL_Log("Mission save: the battle up can't be saved: asked before another is loaded in its place");
        const std::function<void()> goOn = HoldBattle();
        MCRmlDialogs::Show({.Eyebrow = std::string(SayEyebrow),
                            .Text = std::string(LoadOverUnsavedText),
                            .Main = std::string(MCSavesMenu::LoadWord),
                            .Other = std::string(CancelWord),
                            .OnMain =
                                [save, way, goOn]
                            {
                                goOn();
                                Start(save, way);
                            },
                            .OnOther = goOn,
                            .Leaves = true},
                           MCRmlFlow::MCOn::Mission);
    }
}

auto MCMissionSave::SetBuild(std::string version, std::string commit) -> void
{
    Build() = {.Version = std::move(version), .Commit = std::move(commit)};
}

auto MCMissionSave::CanSave() -> bool
{
    return MultiPlayer() == nullptr && Mission() != nullptr && Mission()->State == MCMissionState::Scenario &&
           Mission()->Launch().has_value() && Scenario() != nullptr && !Scenario()->StartingUp && ScenarioResult == 0 &&
           Mission()->EndScenarioRequested == 0;
}

auto MCMissionSave::ForcePlace() -> std::optional<MCMapPlace>
{
    std::vector<MCVector3D> units;

    for (const std::shared_ptr<MCMoverGroup>& group : HomeCommander()->Groups)
    {
        if (group == nullptr)
        {
            continue;
        }

        for (const std::shared_ptr<MCMover>& unit : group->GetMovers())
        {
            if (unit != nullptr && unit->IsDisabled() == 0)
            {
                units.push_back(unit->GetPosition());
            }
        }
    }

    if (units.empty())
    {
        return std::nullopt;
    }

    const auto count = static_cast<float>(units.size());
    const float middleX =
        std::ranges::fold_left(units, 0.0f, [](float sum, const auto& at) { return sum + at.X; }) / count;
    const float middleY =
        std::ranges::fold_left(units, 0.0f, [](float sum, const auto& at) { return sum + at.Y; }) / count;
    const auto nearest = std::ranges::min_element(units, {}, [=](const MCVector3D& at)
                                                  { return std::hypot(at.X - middleX, at.Y - middleY); });
    return TacticalInterface()->Battle().Minimap().PlaceOf(*nearest);
}

auto MCMissionSave::Take(MCMadeBy by) -> MCMissionSaveFile
{
    MCMissionSaveFile file;
    const MCMissionLaunch& launch = Mission()->Launch()->get();
    file.Header = Text(HeaderNow(launch, by), launch);
    launch.AddTo(file);
    MCBattleSave::MCWritten battle = MCBattleSave::Written();
    file.Add(BattlePart, battle.Text);
    file.Misfits = std::move(battle.Misfits);
    return file;
}

auto MCMissionSave::ReadHeader(const MCMissionSaveFile& file) -> std::optional<MCHeader>
{
    MCFitIniFile fit;
    return fit.OpenImage(HeaderName, {file.Header.begin(), file.Header.end()}) == 0 ? ReadHeader(fit) : std::nullopt;
}

auto MCMissionSave::ReadHeader(MCFitIniFile& fit) -> std::optional<MCHeader>
{
    if (fit.SeekBlock(SaveBlock) != 0)
    {
        return std::nullopt;
    }

    const auto text = [&fit](std::string_view name) -> std::optional<std::string>
    {
        const MCFitResult<std::string> value = fit.Read<std::string>(name);
        return value.has_value() ? std::optional(*value) : std::nullopt;
    };

    MCHeader header{.Format = fit.Read<int32_t>("Format").value_or(0),
                    .Version = text("Version").value_or(""),
                    .Commit = text("Commit").value_or(""),
                    .Scenario = text("Scenario").value_or(""),
                    .Operation = fit.Read<int32_t>("Operation").value_or(0),
                    .Number = fit.Read<int32_t>("Number").value_or(0),
                    // A battle saved in 0.9.3 has its briefing's own letters (Windows-1252's) in its title.
                    .Title = MCFileSystem::MendUtf8(text("Title").value_or("")),
                    .SoloFile = text("SoloFile"),
                    .Package = text("Package"),
                    .PackageTitle = text("PackageTitle").value_or(""),
                    .Time = fit.Read<float>("Time").value_or(0.0f),
                    .Date = text("Date").value_or(""),
                    .Force = {},
                    .Data = {.Mission = Hash(fit, "MissionData"), .Map = Hash(fit, "MapData"), .MapFiles = {}},
                    .Settings = {},
                    .Quick = fit.Read<int32_t>("Quick").value_or(0) != 0};

    if (const MCFitResult<float> x = fit.Read<float>("ForceX"), y = fit.Read<float>("ForceY");
        x.has_value() && y.has_value())
    {
        header.Force = MCMapPlace{.X = std::clamp(*x, 0.0f, 1.0f), .Y = std::clamp(*y, 0.0f, 1.0f)};
    }

    if (fit.SeekBlock(SettingsBlock) == 0)
    {
        for (auto [name, now] : MCPlayedSettings::All())
        {
            if (const MCFitResult<int32_t> value = fit.Read<int32_t>(name); value.has_value())
            {
                header.Settings.emplace_back(std::move(name), *value);
            }
        }
    }

    if (fit.SeekBlock(MapFilesBlock) == 0)
    {
        const int32_t count = std::clamp(fit.Read<int32_t>(MapFileCount).value_or(0), 0, MostMapFiles);

        for (int32_t at = 0; at < count; at++)
        {
            const std::string file = text(std::format(MapFileFormat, at)).value_or("");

            if (const size_t space = file.find(' '); space != std::string::npos)
            {
                header.Data.MapFiles.push_back({.Kind = MCMapFileKindSaid(std::string_view(file).substr(0, space)),
                                                .Digest = file.substr(space + 1)});
            }
        }
    }

    return header.Format > 0 && !header.Scenario.empty() ? std::optional(std::move(header)) : std::nullopt;
}

auto MCMissionSave::MapChangeOf(const MCScenarioDataHashes& saved, const MCScenarioDataHashes& now) -> MCMapChange
{
    if (saved.MapFiles.empty())
    {
        return {.Fault = "mapUnlisted", .Kinds = {}};
    }

    constexpr std::string_view Changed = "mapChanged";

    const auto sorted = [](std::vector<MCScenarioDataHashes::MCMapFile> files)
    {
        std::ranges::sort(files);
        return files;
    };

    const std::vector<MCScenarioDataHashes::MCMapFile> before = sorted(saved.MapFiles);
    const std::vector<MCScenarioDataHashes::MCMapFile> after = sorted(now.MapFiles);
    std::vector<MCScenarioDataHashes::MCMapFile> only;
    const auto kindsOnlyIn = [&only](const auto& these, const auto& those)
    {
        only.clear();
        std::ranges::set_difference(these, those, std::back_inserter(only));
        std::set<std::string> kinds;
        std::ranges::transform(only, std::inserter(kinds, kinds.end()), &MCScenarioDataHashes::MCMapFile::Kind);
        return kinds;
    };

    // The same files under each other's names: only the other kind has more than one.
    if (before == after)
    {
        return {.Fault = std::string(Changed), .Kinds = MCMapFileKindSaid({})};
    }

    const std::set<std::string> gone = kindsOnlyIn(before, after);
    const std::set<std::string> come = kindsOnlyIn(after, before);
    std::set<std::string> changed;
    std::ranges::set_intersection(gone, come, std::inserter(changed, changed.end()));
    const bool someGone = !gone.empty();
    const std::string_view fault = !changed.empty() ? Changed : someGone ? "mapMissing" : "mapAdded";
    std::string kinds;

    for (const std::string& kind : !changed.empty() ? changed : someGone ? gone : come)
    {
        kinds += kinds.empty() ? kind : "." + kind;
    }

    return {.Fault = std::string(fault), .Kinds = std::move(kinds)};
}

auto MCMissionSave::Check(const MCMissionSaveFile& file, bool isUp) -> std::expected<MCChecked, MCRefused>
{
    std::optional<MCHeader> header = ReadHeader(file);

    if (!header.has_value())
    {
        return Refuse(MCRefusal::Unreadable, MCLoadRefusal::Unreadable, "its header can't be read");
    }

    std::expected<MCMissionLaunch, std::string> launch = MCMissionLaunch::From(file);

    if (!launch.has_value())
    {
        MCRefused refused = Refuse(MCRefusal::Unreadable, MCLoadRefusal::Unreadable, launch.error()).error();
        refused.Detail = MadeBy(*header);
        return std::unexpected(std::move(refused));
    }

    if (launch->Package.has_value() && launch->Package != MCFanCampaign::InPlayId() &&
        !MCFanCampaign::Find(MCFileSystem::GameRoot(), MCFileSystem::UserRoot(), *launch->Package).has_value())
    {
        MCRefused refused = Refuse(MCRefusal::NeedsPackage, MCLoadRefusal::NeedsPackage,
                                   std::format("its package {} isn't installed", *launch->Package))
                                .error();
        refused.Says =
            std::format(NeedsPackageFormat, header->PackageTitle.empty() ? *launch->Package : header->PackageTitle);
        refused.Detail = MadeBy(*header);
        return std::unexpected(std::move(refused));
    }

    // Port-only (SPEC-mods.md): a battle goes on with the mods it was fought with, and no others: the one up with what it
    // has, though a picture of theirs is gone; one from disk looks for it again.
    if (const std::optional<MCModsRecord> record =
            launch->Package.has_value() ? std::nullopt : MCMods::RecordIn(launch->Campaign);
        record.has_value())
    {
        if (const std::shared_ptr<const MCModSet>& played = MCFanCampaign::InPlayData().Mods;
            played != nullptr && played->Print == record->Print && (isUp || !played->Lacks))
        {
            launch->Mods = played;
        }
        else
        {
            const std::shared_ptr<MCModsOpening> opening = MCMods::Open(launch->Campaign, false);
            opening->Finish();

            if (!opening->Refused.empty())
            {
                MCRefused refused =
                    Refuse(MCRefusal::NeedsPackage, MCLoadRefusal::NeedsPackage, opening->Refused).error();
                refused.Says = opening->Refused;
                refused.Detail = MadeBy(*header);
                return std::unexpected(std::move(refused));
            }

            launch->Mods = opening->Set;
        }
    }

    // A battle goes with the settings and the map its header names: with the header damaged, it isn't known whose.
    // With a file of its launch's gone, its mission and the way on from it would read another launch's, or none.
    const std::optional<std::string_view> battle =
        file.HeaderWhole() && launch->Whole ? file.Text(BattlePart) : std::nullopt;
    return MCChecked{.Header = std::move(*header),
                     .Launch = std::move(*launch),
                     .Battle = battle.transform([](std::string_view text) { return std::string(text); })};
}

auto MCMissionSave::Refusal(const MCChecked& save) -> std::optional<MCRefused>
{
    if (std::optional<MCRefused> campaign = CampaignRefusal(save); campaign.has_value())
    {
        return campaign;
    }

    if (save.Header.Format > FormatVersion)
    {
        return Of(Refuse(MCRefusal::BattleGone, MCLoadRefusal::BattleLater,
                         std::format("a later build's layout ({})", save.Header.Format)),
                  save)
            .error();
    }

    if (!save.Battle.has_value())
    {
        return Of(Refuse(MCRefusal::BattleGone, MCLoadRefusal::BattleDamaged, "its battle is damaged"), save).error();
    }

    if (const MCScenarioDataHashes now = MCScenarioDataHash(save.Launch.Scenario); now.Map != save.Header.Data.Map)
    {
        const auto [fault, kinds] = MapChangeOf(save.Header.Data, now);
        MCRefused refused = Of(Refuse(MCRefusal::BattleGone, MCLoadRefusal::BattleMap,
                                      std::format("its map has changed ({} {})", fault, kinds)),
                               save)
                                .error();
        refused.Detail.Fault = fault;
        refused.Detail.Field = kinds;
        return refused;
    }

    return std::nullopt;
}

auto MCMissionSave::Load(const MCMissionSaveFile& file) -> std::expected<void, MCRefused>
{
    const std::expected<MCChecked, MCRefused> save = Check(file);

    if (!save.has_value())
    {
        return std::unexpected(save.error());
    }

    if (std::string why; !MCFanCampaign::Change(save->Launch.PlayedData(), why))
    {
        return Of(Refuse(MCRefusal::Unreadable, MCLoadRefusal::NeedsPackage, why), *save);
    }

    const std::optional<MCRefused> refused = Refusal(*save);

    if (refused.has_value() && refused->Refusal != MCRefusal::BattleGone)
    {
        return std::unexpected(*refused);
    }

    if (const std::expected<void, MCRefused> ready = Ready(*save, refused.has_value()); !ready.has_value())
    {
        return ready;
    }

    if (refused.has_value())
    {
        return std::unexpected(*refused);
    }

    return Enter(*save, Mission()->LoadSaved(*save->Battle));
}

auto MCMissionSave::Play(std::string_view name, const std::optional<std::string>& package, MCComesIn comesIn) -> void
{
    if (MCScreenChange::Running())
    {
        return;
    }

    const std::expected<std::vector<uint8_t>, int32_t> bytes = MCSaves::ReadFile(name, package);

    if (!bytes.has_value())
    {
        Tell(Unopened(bytes.error()), nullptr, MissionSaveKind);
        return;
    }

    const std::expected<MCMissionSaveFile, std::string> file = MCMissionSaveFile::Read(name, *bytes);

    if (!file.has_value())
    {
        Tell(Refuse(MCRefusal::Unreadable, MCLoadRefusal::NotPacked, file.error()).error(), nullptr, MissionSaveKind);
        return;
    }

    std::expected<MCChecked, MCRefused> checked = Check(*file);

    if (!checked.has_value())
    {
        Tell(checked.error(), nullptr, MissionSaveKind);
        return;
    }

    const auto save = std::make_shared<const MCChecked>(std::move(*checked));

    // Its data in play (a battle's own quick slot, a campaign's own saves): refused with nothing changed.
    if (save->Launch.PlayedData() == MCFanCampaign::InPlayData())
    {
        if (const std::optional<MCRefused> refused = Refusal(*save); refused.has_value())
        {
            Tell(*refused, save, MissionSaveKind);
            return;
        }
    }

    StartOrAsk(save, comesIn == MCComesIn::PlayingOn ? MCWay::IntoTheBattlePlayingOn : MCWay::IntoTheBattle);
}

auto MCMissionSave::LeaveForCampaign(std::string_view name, const std::optional<std::string>& package,
                                     const std::shared_ptr<MCModsOpening>& opening) -> void
{
    if (MCScreenChange::Running())
    {
        return;
    }

    std::expected<std::vector<uint8_t>, int32_t> bytes = MCSaves::ReadFile(name, package);

    if (!bytes.has_value())
    {
        Tell(Unopened(bytes.error()), nullptr, CampaignSaveKind);
        return;
    }

    const auto save = std::make_shared<MCChecked>();
    save->Launch.Scenario = name;
    save->Launch.Package = package;
    save->Launch.Campaign = std::move(*bytes);

    if (!package.has_value())
    {
        opening->Finish();

        if (!opening->Refused.empty())
        {
            MCRefused refused = Refuse(MCRefusal::NeedsPackage, MCLoadRefusal::NeedsPackage, opening->Refused).error();
            refused.Says = opening->Refused;
            Tell(refused, nullptr, CampaignSaveKind);
            return;
        }

        save->Launch.Mods = opening->Set;
        save->Arrived = [opening] { MCModsAsk::SayTakenOut(opening); };

        if (opening->Image != nullptr)
        {
            save->Launch.Campaign = *opening->Image;
        }
    }

    if (save->Launch.PlayedData() == MCFanCampaign::InPlayData())
    {
        if (const std::optional<MCRefused> refused = CampaignRefusal(*save); refused.has_value())
        {
            Tell(*refused, nullptr, CampaignSaveKind);
            return;
        }
    }

    StartOrAsk(save, MCWay::ToItsBriefing);
}
