#include "stdafx.h"
#include "BusyBattle.h"
#include "MCTest.h"
#include "TestGame.h"
#include "camera/MCCamera.h"
#include "camera/MCCameraList.h"
#include "camera/MCViewWindow.h"
#include "gui/MCGuiGlobals.h"
#include "iface/MCTacticalInterface.h"
#include "mission/MCScenario.h"
#include "mission/MCStagedBattle.h"
#include "mission/MCTrailerMission.h"
#include "object/MCMover.h"
#include "platform/MCPresenter.h"
#include "platform/MCRenderer.h"
#include "terrain/MCKeptGround.h"
#include "terrain/MCMinimap.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"

// Port-only (Redux HD; the software renderer): the ground kept between frames (terrain/MCKeptGround.h) and the minimap's
// kept square (MCMinimap::LayKeptSquare), each checked every frame against the original's drawing: the ground drawn
// whole, the map picture and fog drawn over what lay there.

namespace
{
    constexpr float FrameSeconds = 1.0f / 15.0f;
    /// <summary>The window the tests play in: the size the software renderer's players have (1600x900).</summary>
    constexpr int WindowWidth = 1600;
    constexpr int WindowHeight = 900;

    /// <summary>The checks on, for the test's life.</summary>
    class MCCheckKept
    {
    public:
        MCCheckKept()
        {
            MCKeptGround::CheckEveryFrame(true);
            MCMinimap::CheckEveryFrame(true);
        }

        ~MCCheckKept()
        {
            MCKeptGround::CheckEveryFrame(false);
            MCMinimap::CheckEveryFrame(false);
        }

        MCCheckKept(const MCCheckKept&) = delete;
        MCCheckKept& operator=(const MCCheckKept&) = delete;
    };

    /// <summary>The boot the tests share: the player's window, the zoom free, the software renderer drawing.</summary>
    void BootAsPlayer()
    {
        MCTestGame::BootOptions.WindowWidth = WindowWidth;
        MCTestGame::BootOptions.WindowHeight = WindowHeight;
        MCTestGame::BootOptions.FixedZoomHeight = 0.0f;
        MCRenderer::RequestGpuDrawing(MCGpuDrawing::Off);
    }

    /// <summary>The CLASSIC map page, where the minimap is, shown.</summary>
    void ShowMapPage()
    {
        TacticalInterface()->ShowPage(MCTacmapPage::Map);
        REQUIRE(TacticalMap() != nullptr);
        CHECK(TacticalMap()->IsShowing());
    }

    /// <summary>
    /// Moves the view by (<paramref name="across"/>, <paramref name="down"/>) window pixels, then runs a frame. East and
    /// north alike move it straight across, east alone and south alike straight down (MCTerrain::ProjectTerrain).
    /// </summary>
    void PanFrame(float across, float down)
    {
        const float east = 1.0f / (2.0f * MCTerrain::ProjectionCos);
        const float south = 1.0f / (2.0f * MCTerrain::ProjectionSin);
        MCVector3D position = Eye()->GetPosition();
        position.X += across * east + down * south;
        position.Y += across * east - down * south;
        Eye()->SetPosition(position);
        MCTestGame::RunFrame(FrameSeconds);
    }

    /// <summary>The kept ground's and minimap's counts over a stretch of play, printed and checked.</summary>
    class MCKeptStretch
    {
    public:
        explicit MCKeptStretch(std::string_view name)
            : _Name(name), _Ground(MCKeptGround::Counts()), _Square(MCMinimap::KeptCounts())
        {
        }

        /// <summary>The counts since the stretch began, printed; every frame checked, none different.</summary>
        MCKeptGroundCounts End()
        {
            const MCKeptGroundCounts& ground = MCKeptGround::Counts();
            const MCKeptSquareCounts& square = MCMinimap::KeptCounts();
            const MCKeptGroundCounts made{.Still = ground.Still - _Ground.Still,
                                          .Shifted = ground.Shifted - _Ground.Shifted,
                                          .Whole = ground.Whole - _Ground.Whole,
                                          .WholeNew = ground.WholeNew - _Ground.WholeNew,
                                          .WholeUnalike = ground.WholeUnalike - _Ground.WholeUnalike,
                                          .WholeBusy = ground.WholeBusy - _Ground.WholeBusy,
                                          .WholeCovered = ground.WholeCovered - _Ground.WholeCovered,
                                          .Boxes = ground.Boxes - _Ground.Boxes,
                                          .BoxPixels = ground.BoxPixels - _Ground.BoxPixels,
                                          .UnderPixels = ground.UnderPixels - _Ground.UnderPixels,
                                          .Checked = ground.Checked - _Ground.Checked,
                                          .Different = ground.Different - _Ground.Different};
            std::cout << std::format(
                "  {}: the ground {} kept, {} moved, {} whole ({} new, {} unalike, {} busy, {} covered); "
                "{} boxes, {} pixels; {} pixels put back; {} checked, {} different; the minimap {} kept, {} fog drawn, "
                "{} drawn, {} checked, {} different\n",
                _Name, made.Still, made.Shifted, made.Whole, made.WholeNew, made.WholeUnalike, made.WholeBusy,
                made.WholeCovered, made.Boxes, made.BoxPixels, made.UnderPixels, made.Checked, made.Different,
                square.Kept - _Square.Kept, square.FogDrawn - _Square.FogDrawn, square.Drawn - _Square.Drawn,
                square.Checked - _Square.Checked, square.Different - _Square.Different);

            if (made.Different != 0 && !ground.First.empty())
            {
                std::cout << "  the first difference: " << ground.First << "\n";
            }

            if (square.Different != _Square.Different && !square.First.empty())
            {
                std::cout << "  the minimap's first difference: " << square.First << "\n";
            }

            CHECK(made.Checked > 0);
            CHECK_EQ(made.Checked, made.Still + made.Shifted + made.Whole);
            CHECK_EQ(made.Different, 0);
            CHECK_EQ(square.Different - _Square.Different, 0);
            return made;
        }

    private:
        std::string _Name;
        MCKeptGroundCounts _Ground;
        MCKeptSquareCounts _Square;
    };

    /// <summary>
    /// The tour a mission's view takes: still frames, pans every way slow and fast, a zoom in and out (easing), a jump
    /// across the map and back; each stretch's frames checked, the pans' laid from the kept ground.
    /// </summary>
    void TourTheView()
    {
        // The camera lets go of the unit it follows, as a scroll does, and the cursor rests mid-screen (at a corner, the
        // edge's scroll moves the view).
        Eye()->ChangeTarget(nullptr, false);
        MCTestGame::ParkCursor();
        MCTestGame::RunFrame(FrameSeconds);

        {
            MCKeptStretch still("still");

            for (int32_t frame = 0; frame < 20; frame++)
            {
                MCTestGame::RunFrame(FrameSeconds);
            }

            const MCKeptGroundCounts counts = still.End();
            CHECK(counts.Whole <= 1);
        }

        struct Pan
        {
            float Across = 0.0f;
            float Down = 0.0f;
        };

        // Every way, a pixel or less a frame up to the fastest scroll's (MCGuiInput's edge scroll at a high frame rate
        // moves a few pixels; a fast drag dozens).
        constexpr std::array<Pan, 8> Ways = {Pan{1.0f, 0.0f},  Pan{1.0f, 1.0f},   Pan{0.0f, 1.0f},  Pan{-1.0f, 1.0f},
                                             Pan{-1.0f, 0.0f}, Pan{-1.0f, -1.0f}, Pan{0.0f, -1.0f}, Pan{1.0f, -1.0f}};
        constexpr std::array<float, 5> Speeds = {0.5f, 1.0f, 3.0f, 13.0f, 47.0f};
        constexpr int32_t FramesEach = 6;

        {
            MCKeptStretch pans("pans");

            for (const float speed : Speeds)
            {
                for (const Pan& way : Ways)
                {
                    for (int32_t frame = 0; frame < FramesEach; frame++)
                    {
                        PanFrame(way.Across * speed, way.Down * speed);
                    }
                }
            }

            const MCKeptGroundCounts counts = pans.End();
            // Most frames moved the kept ground: whole only where the grid's vertices didn't all move alike.
            CHECK(counts.Shifted * 2 > counts.Checked);
        }

        {
            MCKeptStretch zooms("zooms");
            const std::shared_ptr<MCViewWindow> view = Eye()->View();
            REQUIRE(view != nullptr);

            for (const float factor : {0.8f, 1.25f, 1.6f, 0.625f})
            {
                view->ZoomBy(factor);

                for (int32_t frame = 0; frame < 10; frame++)
                {
                    PanFrame(2.0f, 1.0f);
                }
            }

            zooms.End();
        }

        {
            MCKeptStretch jumps("jumps");
            const MCVector3D start = Eye()->GetPosition();

            for (const float far : {3000.0f, -2500.0f})
            {
                MCVector3D there = start;
                there.X += far;
                there.Y -= far * 0.5f;
                Eye()->SetPosition(there);

                for (int32_t frame = 0; frame < 4; frame++)
                {
                    PanFrame(-3.0f, 2.0f);
                }
            }

            Eye()->SetPosition(start);
            MCTestGame::RunFrame(FrameSeconds);
            jumps.End();
        }
    }
}

/// <summary>
/// Mission 1 on the software renderer: the kept ground is the ground drawn whole, pixel for pixel, every frame of the
/// view's tour (still, pans every way slow and fast, zooms, jumps), then while the player's mechs walk to the Uller and
/// fight it, the view following one and the fog of war opening as they go; the minimap's kept square is what the original
/// draws, every frame.
/// </summary>
TEST_CASE_ISOLATED("game: the software renderer's kept ground and minimap draw mission 1 as drawn whole, every frame")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    BootAsPlayer();
    REQUIRE(MCTestGame::StartMission(1));
    REQUIRE(MCRenderer::Hardware() == nullptr || MCRenderer::GpuDrawing() == MCGpuDrawing::Off);
    ShowMapPage();
    const MCCheckKept check;
    TourTheView();

    MCKeptStretch battle("the battle");
    const std::shared_ptr<MCMover> uller = MCTestGame::OrderMissionOneAttack();
    REQUIRE(uller != nullptr);
    const std::shared_ptr<MCMover> follow = GetMoverFromPartId(0x200);
    REQUIRE(follow != nullptr);
    Eye()->ChangeTarget(follow, false);

    // The minimap zoomed in a while (its picture drawn again, then scrolled after the view), then out.
    constexpr int32_t BattleFrames = 300;
    constexpr int32_t ZoomInAt = 100;
    constexpr int32_t ZoomOutAt = 200;

    for (int32_t frame = 0; frame < BattleFrames; frame++)
    {
        if (frame == ZoomInAt || frame == ZoomOutAt)
        {
            TacticalInterface()->ZoomMinimap(frame == ZoomInAt);
        }

        MCTestGame::RunFrame(FrameSeconds);
    }

    const MCKeptGroundCounts counts = battle.End();
    // The fog moved as they walked: boxes drawn into the kept ground; the ground under them put back.
    CHECK(counts.Boxes > 0);
    CHECK(counts.UnderPixels > 0);
    const MCKeptSquareCounts& square = MCMinimap::KeptCounts();
    CHECK(square.Kept > 0);
    CHECK(square.FogDrawn > 0);
    CHECK(square.Drawn > 1);
    CHECK(square.Checked > 0);
}

/// <summary>
/// The busy battle (BusyBattle.h: walls and a forest knocked down, their overlays changed, trees falling, a tank burning,
/// jumps, a strike), the view on it as it moves, the map page shown: the ground and minimap as drawn whole, every frame.
/// </summary>
TEST_CASE_ISOLATED(
    "game: the software renderer's kept ground and minimap draw the busy battle as drawn whole, every frame")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    BootAsPlayer();
    REQUIRE(MCTestGame::StartMission(MCBusyBattle::StageSegment));
    ShowMapPage();
    const MCCheckKept check;
    MCKeptStretch battle("the busy battle");

    for (int32_t turn = 0; turn < MCBusyBattle::StageTurns; turn++)
    {
        MCBusyBattle::Stage(turn);
        ActiveMainCamera()->SetPosition(MCBusyBattle::InView(turn));
        MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
    }

    const MCKeptGroundCounts counts = battle.End();
    CHECK(counts.Shifted > 0);
    CHECK(counts.Boxes > 0);
    CHECK(counts.UnderPixels > 0);
}

/// <summary>Mission 8's ground (another map, its water and roads) through the same tour, every frame as drawn whole.</summary>
TEST_CASE_ISOLATED("game: the software renderer's kept ground and minimap draw mission 8 as drawn whole, every frame")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    BootAsPlayer();
    REQUIRE(MCTestGame::StartMission(8));
    ShowMapPage();
    const MCCheckKept check;
    TourTheView();

    MCKeptStretch play("play");

    for (int32_t frame = 0; frame < 120; frame++)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    play.End();
}

/// <summary>A match map (ARENA, previewed: paused, every side's units, the map revealed) through the same tour.</summary>
TEST_CASE_ISOLATED("game: the software renderer's kept ground draws a match map as drawn whole, every frame")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    BootAsPlayer();
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartPreview("ARENA"));
    const MCCheckKept check;
    TourTheView();
}

/// <summary>
/// The canyon benchmark's battle (the trailer's, staged as the benchmark plays it: its pans, its zooms, mechs walking,
/// fighting and falling, mines going off), every frame as drawn whole.
/// </summary>
TEST_CASE_ISOLATED("game: the software renderer's kept ground draws the canyon battle as drawn whole, every frame")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::optional<std::string_view> text = MCBattleSpec::BuiltIn("canyon");
    REQUIRE(text.has_value());
    const std::expected<MCBattleSpec, std::string> spec = MCBattleSpec::Parse(*text);
    REQUIRE(spec.has_value());
    const std::expected<void, std::string> put = MCTrailerMission::Put(spec->Force);
    REQUIRE(put.has_value());
    BootAsPlayer();
    REQUIRE(MCTestGame::StartMission(spec->Mission));
    const MCCheckKept check;
    MCKeptStretch canyon("the canyon");
    MCStagedBattle battle(*spec, [](MCBattleLine, std::string_view) {});
    const std::expected<void, std::string> begun = battle.Begin();
    REQUIRE(begun.has_value());

    for (int32_t frame = 0; frame < spec->Frames; ++frame)
    {
        battle.Stage(frame);
        MCTestGame::RunFrame(1.0f / MCBattleSpec::FramesPerSecond);
        battle.Staged(frame);
    }

    const MCKeptGroundCounts counts = canyon.End();
    CHECK(counts.Shifted > 0);
    CHECK(counts.Still > 0);
}
