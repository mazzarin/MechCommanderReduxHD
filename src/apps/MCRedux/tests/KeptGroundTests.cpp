#include "stdafx.h"
#include "BusyBattle.h"
#include "MCTest.h"
#include "MCTestDraws.h"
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
#include "platform/MCFrameComposer.h"
#include "platform/MCKeptScreen.h"
#include "platform/MCKeptWorld.h"
#include "platform/MCPresenter.h"
#include "platform/MCRenderer.h"
#include "platform/MCSavedUnder.h"
#include "platform/MCShapeColumns.h"
#include "platform/MCSlidingPixels.h"
#include "platform/MCSoftwareRenderer.h"
#include "platform/MCWindowShade.h"
#include "sprite/MCPaletteNight.h"
#include "sprite/MCSceneLights.h"
#include "terrain/MCKeptGround.h"
#include "terrain/MCMinimap.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"
#include "vfx/MCVfxFunctions.h"
#include <random>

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
            MCFrameComposer::CheckEveryFrame(true);
            MCMinimap::CheckEveryFrame(true);
        }

        ~MCCheckKept()
        {
            MCKeptGround::CheckEveryFrame(false);
            MCFrameComposer::CheckEveryFrame(false);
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
        // Its presenter too, whose picture is checked.
        GRenderer = static_cast<int>(MCRendererKind::Software);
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

    /// <summary>A stretch's pans run out of room to move the ground in at most once in this many of their frames, and once more.</summary>
    constexpr int64_t MostOutOfRoomOf = 8;

    /// <summary>A stretch's screens drawn as they came, from a draw that couldn't be held back: at most one in this many.</summary>
    constexpr int64_t MostSettledOf = 10;

    /// <summary>
    /// The most of its draws a zoom's stretch makes again where little on the map moves (a tenth; about one in sixty is
    /// made, and more than one in three were each new size to draw all that stands on the ground again).
    /// </summary>
    constexpr double MostMadeZooming = 0.1;

    /// <summary>Whether a stretch shows the minimap (the CLASSIC map page): then it's laid, and checked, every frame.</summary>
    enum class MCMinimapShown
    {
        No,
        Yes,
    };

    /// <summary>The kept ground's and minimap's counts over a stretch of play, printed and checked.</summary>
    class MCKeptStretch
    {
    public:
        explicit MCKeptStretch(std::string_view name, MCMinimapShown minimap = MCMinimapShown::Yes)
            : _Name(name)
            , _Minimap(minimap)
            , _Ground(MCKeptGround::Counts())
            , _Square(MCMinimap::KeptCounts())
            , _Picture(MCFrameComposer::Counts())
            , _Screen(MCKeptScreen::Counts())
            , _World(MCKeptWorld::Counts())
        {
        }

        /// <summary>The counts since the stretch began, printed; every frame checked, none different.</summary>
        MCKeptGroundCounts End()
        {
            const MCKeptGroundCounts& ground = MCKeptGround::Counts();
            const MCKeptSquareCounts& square = MCMinimap::KeptCounts();
            const MCKeptGroundCounts made{.Still = ground.Still - _Ground.Still,
                                          .Shifted = ground.Shifted - _Ground.Shifted,
                                          .Zoomed = ground.Zoomed - _Ground.Zoomed,
                                          .Whole = ground.Whole - _Ground.Whole,
                                          .WholeNew = ground.WholeNew - _Ground.WholeNew,
                                          .WholeUnalike = ground.WholeUnalike - _Ground.WholeUnalike,
                                          .WholeBusy = ground.WholeBusy - _Ground.WholeBusy,
                                          .WholeLost = ground.WholeLost - _Ground.WholeLost,
                                          .Quads = ground.Quads - _Ground.Quads,
                                          .Boxes = ground.Boxes - _Ground.Boxes,
                                          .BoxPixels = ground.BoxPixels - _Ground.BoxPixels,
                                          .UnderPixels = ground.UnderPixels - _Ground.UnderPixels,
                                          .OutOfRoom = ground.OutOfRoom - _Ground.OutOfRoom,
                                          .Renders = ground.Renders - _Ground.Renders,
                                          .Checked = ground.Checked - _Ground.Checked,
                                          .Different = ground.Different - _Ground.Different};
            std::cout << std::format("  {}: the ground {} kept, {} moved, {} zoomed ({} out of room), {} whole "
                                     "({} new, {} unalike, {} busy, {} lost); {} quads, {} boxes, {} pixels; "
                                     "{} pixels put back; {} checked, {} different; the minimap {} kept, "
                                     "{} fog drawn, {} drawn, {} checked, {} different\n",
                                     _Name, made.Still, made.Shifted, made.Zoomed, made.OutOfRoom, made.Whole,
                                     made.WholeNew, made.WholeUnalike, made.WholeBusy, made.WholeLost, made.Quads,
                                     made.Boxes, made.BoxPixels, made.UnderPixels, made.Checked, made.Different,
                                     square.Kept - _Square.Kept, square.FogDrawn - _Square.FogDrawn,
                                     square.Drawn - _Square.Drawn, square.Checked - _Square.Checked,
                                     square.Different - _Square.Different);

            if (made.Different != 0 && !ground.First.empty())
            {
                std::cout << "  the first difference: " << ground.First << "\n";
            }

            if (square.Different != _Square.Different && !square.First.empty())
            {
                std::cout << "  the minimap's first difference: " << square.First << "\n";
            }

            // Every ground the terrain window drew was kept or drawn whole by the keeper, and checked.
            CHECK(made.Checked > 0);
            CHECK_EQ(made.Checked, made.Renders);
            CHECK_EQ(made.Checked, made.Still + made.Shifted + made.Zoomed + made.Whole);
            CHECK_EQ(made.Different, 0);
            // A pan moves where the ground starts, its pixels only when the room for that runs out: rarely.
            CHECK(made.OutOfRoom * MostOutOfRoomOf <= made.Shifted + made.Zoomed + MostOutOfRoomOf);
            // Every minimap laid (kept, its fog drawn again or all of it) was checked; shown, it was laid every frame the
            // ground was drawn (never drawn directly instead), most of them from the kept square.
            const int64_t kept = square.Kept - _Square.Kept;
            const int64_t laid = kept + square.FogDrawn - _Square.FogDrawn + square.Drawn - _Square.Drawn;
            CHECK_EQ(square.Checked - _Square.Checked, laid);

            if (_Minimap == MCMinimapShown::Yes)
            {
                CHECK_EQ(laid, made.Renders);
                CHECK(kept * 2 > laid);
            }

            CHECK_EQ(square.Different - _Square.Different, 0);
            EndPicture();
            EndKept("screens", _Screen, MCKeptScreen::Counts());
            CHECK(MCKeptScreen::Counts().Checked > _Screen.Checked);
            // What stands on the ground, held back wherever the ground was kept.
            EndKept("worlds", _World, MCKeptWorld::Counts());
            CHECK_EQ(MCKeptWorld::Counts().Checked - _World.Checked, made.Still + made.Shifted + made.Zoomed);
            return made;
        }

        /// <summary>How much of what was drawn on the ground since the stretch began was made again, not kept (0 to 1).</summary>
        double WorldMade() const
        {
            const MCKeptDrawsCounts& now = MCKeptWorld::Counts();
            return static_cast<double>(now.Made - _World.Made) /
                   static_cast<double>(std::max<int64_t>(now.Held - _World.Held, 1));
        }

    private:
        /// <summary>
        /// The screens or the worlds over the stretch (<paramref name="what"/>): each checked against one drawn as it came,
        /// none different; few draws ever end the holding back.
        /// </summary>
        static void EndKept(std::string_view what, const MCKeptDrawsCounts& before, const MCKeptDrawsCounts& now)
        {
            const int64_t same = now.Same - before.Same;
            const int64_t part = now.Part - before.Part;
            const int64_t whole = now.Whole - before.Whole;
            const int64_t settled = now.Settled - before.Settled;
            const int64_t outOfOps = now.OutOfOps - before.OutOfOps;
            const int64_t checked = now.Checked - before.Checked;
            const int64_t kept = std::max<int64_t>(same + part + whole, 1);
            const double pixels = static_cast<double>(std::max<int64_t>(now.Pixels - before.Pixels, 1));
            std::cout << std::format(
                "    the {}: {} the same, {} in part, {} whole ({:.1f}% drawn), {} settled{}, "
                "{} out of ops; {} draws each, {} made; {} checked, {} different\n",
                what, same, part, whole, 100.0 * static_cast<double>(now.Drawn - before.Drawn) / pixels, settled,
                settled != 0 ? std::format(" ({})", now.Why) : "", outOfOps, (now.Held - before.Held) / kept,
                (now.Made - before.Made) / kept, checked, now.Different - before.Different);

            if (now.Different != before.Different)
            {
                std::cout << "    the first difference: " << now.First << "\n";
            }

            CHECK_EQ(now.Different - before.Different, 0);
            CHECK(settled * MostSettledOf <= checked);
        }

        /// <summary>The window's pictures over the stretch: each checked against one composited whole, none different.</summary>
        void EndPicture() const
        {
            const MCFrameComposerCounts& now = MCFrameComposer::Counts();
            const int64_t whole = now.Whole - _Picture.Whole;
            const int64_t part = now.Part - _Picture.Part;
            const int64_t checked = now.Checked - _Picture.Checked;
            const double pixels = static_cast<double>(std::max<int64_t>(now.PartPixels - _Picture.PartPixels, 1));
            std::cout << std::format(
                "    the picture: {} composited in part ({:.0f}% of it, {:.0f}% uploaded), {} "
                "whole ({} new, {} moved, {} "
                "after a move, {} busy), {} with a table changed ({} tables now), {} checked, {} different\n",
                part, 100.0 * static_cast<double>(now.Composited - _Picture.Composited) / pixels,
                100.0 * static_cast<double>(now.Uploaded - _Picture.Uploaded) / pixels, whole,
                now.WholeNew - _Picture.WholeNew, now.WholeUnderlay - _Picture.WholeUnderlay,
                now.WholeUnkept - _Picture.WholeUnkept, now.WholeBusy - _Picture.WholeBusy,
                now.TablesChanged - _Picture.TablesChanged, MCRenderer::OpTableCount(), checked,
                now.Different - _Picture.Different);

            if (now.Different != _Picture.Different)
            {
                std::cout << "    the first difference: " << now.First << "\n";
            }

            CHECK(checked > 0);
            CHECK_EQ(checked, whole + part);
            CHECK_EQ(now.Different - _Picture.Different, 0);
        }

        std::string _Name;
        MCMinimapShown _Minimap;
        MCKeptGroundCounts _Ground;
        MCKeptSquareCounts _Square;
        MCFrameComposerCounts _Picture;
        MCKeptDrawsCounts _Screen;
        MCKeptDrawsCounts _World;
    };

    /// <summary>The zoom eases by the test's own clock, a sixtieth of a second a frame, for the test's life.</summary>
    class MCEaseBySixtieths
    {
    public:
        MCEaseBySixtieths()
        {
            MCZoomEaseClock = [this]
            { return static_cast<uint32_t>(_Frame * MillisecondsPerSecond / FramesPerSecond); };
        }

        ~MCEaseBySixtieths() { MCZoomEaseClock = nullptr; }
        MCEaseBySixtieths(const MCEaseBySixtieths&) = delete;
        MCEaseBySixtieths& operator=(const MCEaseBySixtieths&) = delete;

        void NextFrame() { ++_Frame; }

    private:
        static constexpr int64_t MillisecondsPerSecond = 1000;
        static constexpr int64_t FramesPerSecond = 60;
        int64_t _Frame = 0;
    };

    /// <summary>The world surface's new sizes over a stretch: how many it grew and shrank by, odd and even.</summary>
    class MCSizesTaken
    {
    public:
        explicit MCSizesTaken(const MCViewWindow& view)
            : _View(view), _Width(view.WorldWidth()), _Height(view.WorldHeight())
        {
        }

        /// <summary>A frame was drawn: whether the surface was made another size for it.</summary>
        bool Note()
        {
            const int32_t wider = _View.WorldWidth() - _Width;
            const int32_t taller = _View.WorldHeight() - _Height;
            _Width += wider;
            _Height += taller;

            if (wider == 0 && taller == 0)
            {
                return false;
            }

            const bool larger = wider > 0 || taller > 0;
            (larger ? Grew : Shrank)++;
            (wider % 2 != 0 ? OddAcross : EvenAcross)++;
            (taller % 2 != 0 ? OddDown : EvenDown)++;
            return true;
        }

        int64_t Grew = 0;
        int64_t Shrank = 0;
        int64_t OddAcross = 0;
        int64_t EvenAcross = 0;
        int64_t OddDown = 0;
        int64_t EvenDown = 0;

    private:
        const MCViewWindow& _View;
        int32_t _Width;
        int32_t _Height;
    };

    /// <summary>
    /// The tour a mission's view takes: still frames, pans every way slow and fast, zooms in and out (easing), some turned
    /// round on their way as the window's width changes, a jump across the map and back; each stretch's frames checked, the
    /// pans' and the zooms' laid from the kept ground.
    /// </summary>
    void TourTheView(MCMinimapShown minimap = MCMinimapShown::Yes)
    {
        // The camera lets go of the unit it follows, as a scroll does, and the cursor rests mid-screen (at a corner, the
        // edge's scroll moves the view).
        {
            MCKeptStretch still("still", minimap);
            Eye()->ChangeTarget(nullptr, false);
            MCTestGame::ParkCursor();
            MCTestGame::RunFrame(FrameSeconds);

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
            MCKeptStretch pans("pans", minimap);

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

        const std::shared_ptr<MCViewWindow> view = Eye()->View();
        REQUIRE(view != nullptr);
        // Sixtieths of a second: enough for the longest zoom to arrive.
        constexpr int32_t FramesAZoom = 45;

        // Zooms in and out by the keys' steps and further, eased as a player's are, the view still and panning: laid from
        // the kept ground through every new size, odd or even, larger or smaller.
        {
            MCKeptStretch zooms("zooms", minimap);
            MCEaseBySixtieths clock;
            MCSizesTaken sizes(*view);
            int64_t eased = 0;
            int64_t shaded = 0;

            struct Zoom
            {
                float Factor = 1.0f;
                Pan By;
            };

            constexpr float KeyStep = MCTacticalInterface::ZoomKeyStep;
            constexpr std::array<Zoom, 6> Zooms = {
                Zoom{1.0f / KeyStep, {}},
                Zoom{KeyStep, {}},
                Zoom{KeyStep, {2.0f, 1.0f}},
                Zoom{1.0f / KeyStep, {-3.0f, 5.0f}},
                Zoom{MCViewWindow::ZoomFurthest / MCViewWindow::ZoomClosest, {}},
                Zoom{MCViewWindow::ZoomClosest / MCViewWindow::ZoomFurthest, {1.0f, 0.0f}}};

            for (const Zoom& zoom : Zooms)
            {
                view->ZoomBy(zoom.Factor);

                for (int32_t frame = 0; frame < FramesAZoom; frame++)
                {
                    clock.NextFrame();
                    PanFrame(zoom.By.Across, zoom.By.Down);
                    eased += sizes.Note() ? 1 : 0;
                    shaded += MCWindowShade::Of(*view->WorldWindow) != nullptr ? 1 : 0;
                }

                CHECK_EQ(view->ZoomHeight, view->ZoomTarget);
            }

            const MCKeptGroundCounts counts = zooms.End();
            std::cout << std::format(
                "    {} sizes: {} larger, {} smaller; across {} odd, {} even; down {} odd, {} even\n", eased,
                sizes.Grew, sizes.Shrank, sizes.OddAcross, sizes.EvenAcross, sizes.OddDown, sizes.EvenDown);
            CHECK(sizes.Grew > 0);
            CHECK(sizes.Shrank > 0);
            CHECK(sizes.OddAcross > 0);
            CHECK(sizes.EvenAcross > 0);
            CHECK(sizes.OddDown > 0);
            CHECK(sizes.EvenDown > 0);
            // Every one of them kept the ground, and what stands on it with it.
            CHECK_EQ(counts.Zoomed, eased);
            CHECK_EQ(counts.Whole, 0);
            CHECK(zooms.WorldMade() < MostMadeZooming);
            // By night each was shown darkened (the pictures' check can't tell: it shows the world through the same shade).
            CHECK_EQ(shaded, MCPaletteNight::Shown() ? counts.Checked : 0);
        }

        // The window made narrower and its own width again before each frame, the view at rest and then through zooms
        // turned round on their way: two or three new sizes to a frame, the picture cut by one, its edges drawn again.
        {
            MCKeptStretch turns("zooms turned round, the window's width changed", minimap);
            MCEaseBySixtieths clock;
            const int32_t width = view->Width();
            const int32_t height = view->Height();
            constexpr int32_t Narrower = 160;
            constexpr int32_t FramesATurn = 5;
            constexpr int32_t Turns = 8;
            int32_t turned = 0;

            for (int32_t turn = 0; turn < Turns; turn++)
            {
                for (int32_t frame = 0; frame < FramesATurn; frame++)
                {
                    view->Resize(width - Narrower, height);
                    view->Resize(width, height);
                    clock.NextFrame();
                    PanFrame(0.0f, 0.0f);
                }

                turned += view->ZoomHeight != view->ZoomTarget ? 1 : 0;
                view->ZoomBy(turn % 2 == 0 ? MCTacticalInterface::ZoomKeyStep
                                           : 1.0f / MCTacticalInterface::ZoomKeyStep);
            }

            // The view arrives, back where it was.
            for (int32_t frame = 0; frame < FramesAZoom; frame++)
            {
                clock.NextFrame();
                PanFrame(0.0f, 0.0f);
            }

            CHECK_EQ(view->ZoomHeight, view->ZoomTarget);
            const MCKeptGroundCounts counts = turns.End();
            CHECK_EQ(turned, Turns - 1);
            CHECK(counts.Zoomed >= int64_t{Turns} * FramesATurn);
            CHECK_EQ(counts.Whole, 0);
        }

        {
            MCKeptStretch jumps("jumps", minimap);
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
    const MCCheckKept check;
    MCKeptStretch all("all of it", MCMinimapShown::No);

    {
        MCKeptStretch start("the start", MCMinimapShown::No);
        REQUIRE(MCTestGame::StartMission(1));
        start.End();
    }

    REQUIRE(MCRenderer::Hardware() == nullptr || MCRenderer::GpuDrawing() == MCGpuDrawing::Off);
    ShowMapPage();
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

    all.End();
}

/// <summary>
/// Mission 1 by night: the night is laid over the picture made of the world, the mechs' headlights lifting it as they
/// walk and turn, so the ground, the world and the picture are kept through the tour and the walk as by day, every frame
/// as drawn whole.
/// </summary>
TEST_CASE_ISOLATED("game: the software renderer's kept ground draws mission 1 by night as drawn whole, every frame")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    BootAsPlayer();
    const MCCheckKept check;
    MCKeptStretch all("all of it", MCMinimapShown::No);
    REQUIRE(MCTestGame::StartMission(1));
    REQUIRE(MCRenderer::GpuDrawing() == MCGpuDrawing::Off);
    ShowMapPage();
    MCSceneLights::SetMissionTime(MCTimeOfDay::Night);
    const int64_t inPart = MCFrameComposer::Counts().Part;
    REQUIRE(MCPaletteNight::Shown());
    TourTheView();
    const std::shared_ptr<MCViewWindow> view = Eye()->View();
    REQUIRE(view != nullptr);

    MCKeptStretch walk("the walk");
    REQUIRE(MCTestGame::OrderMissionOneAttack() != nullptr);
    const std::shared_ptr<MCMover> follow = GetMoverFromPartId(MCMover::FirstPartId);
    REQUIRE(follow != nullptr);
    Eye()->ChangeTarget(follow, false);
    constexpr int32_t WalkFrames = 150;
    std::shared_ptr<const MCWindowShade> last;
    int32_t lit = 0;
    int32_t moved = 0;

    for (int32_t frame = 0; frame < WalkFrames; frame++)
    {
        MCTestGame::RunFrame(FrameSeconds);
        const std::shared_ptr<const MCWindowShade> night = MCWindowShade::Of(*view->WorldWindow);
        REQUIRE(night != nullptr);
        lit += std::ranges::any_of(night->Own, [](uint8_t dim) { return dim < MCPaletteNight::NightDim; }) ? 1 : 0;
        bool changed = false;

        if (last != nullptr)
        {
            night->EachChange(*last, [&changed](const MCRect&) { changed = true; });
        }

        moved += changed ? 1 : 0;
        last = night;
    }

    const MCKeptGroundCounts counts = walk.End();
    CHECK(counts.Still + counts.Shifted > counts.Whole);
    // Their headlights showed, and moved with them.
    CHECK(lit * 2 > WalkFrames);
    CHECK(moved * 2 > WalkFrames);
    // The still frames' pictures were made again only where they changed (the pans' and the walk's, all of them).
    constexpr int64_t StillFrames = 15;
    CHECK(MCFrameComposer::Counts().Part - inPart >= StillFrames);

    // The day again: the world as it is.
    MCSceneLights::SetMissionTime(MCTimeOfDay::Day);
    MCTestGame::RunFrame(FrameSeconds);
    CHECK(view->WorldWindow->Shade == nullptr);
    all.End();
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
    const MCCheckKept check;
    MCKeptStretch all("all of it", MCMinimapShown::No);

    {
        MCKeptStretch start("the start", MCMinimapShown::No);
        REQUIRE(MCTestGame::StartMission(MCBusyBattle::StageSegment));
        start.End();
    }

    ShowMapPage();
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

    all.End();
}

/// <summary>
/// The busy battle with a zoom key pressed whenever the view arrives, out to the furthest zoom and in to the closest, so
/// nearly every frame is of another size: the ground and what stands on it as drawn whole, every frame, kept through the
/// zooms.
/// </summary>
TEST_CASE_ISOLATED("game: the software renderer's kept ground draws the busy battle zoomed in and out as drawn whole")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    BootAsPlayer();
    const MCCheckKept check;
    REQUIRE(MCTestGame::StartMission(MCBusyBattle::StageSegment));
    ShowMapPage();
    const std::shared_ptr<MCViewWindow> view = MCMainView();
    REQUIRE(view != nullptr);
    MCEaseBySixtieths clock;
    MCSizesTaken sizes(*view);
    MCKeptStretch battle("the busy battle, zooming");
    bool out = true;
    int64_t eased = 0;

    for (int32_t turn = 0; turn < MCBusyBattle::StageTurns; turn++)
    {
        if (view->ZoomHeight == view->ZoomTarget &&
            !view->ZoomBy(out ? MCTacticalInterface::ZoomKeyStep : 1.0f / MCTacticalInterface::ZoomKeyStep))
        {
            out = !out;
        }

        MCBusyBattle::Stage(turn);
        ActiveMainCamera()->SetPosition(MCBusyBattle::InView(turn));
        clock.NextFrame();
        MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        eased += sizes.Note() ? 1 : 0;
    }

    const MCKeptGroundCounts counts = battle.End();
    std::cout << std::format("    {} sizes: {} larger, {} smaller\n", eased, sizes.Grew, sizes.Shrank);
    CHECK(sizes.Grew > 0);
    CHECK(sizes.Shrank > 0);
    CHECK(eased * 2 > MCBusyBattle::StageTurns);
    // (Its view jumps from one part of the battle to the next now and then.)
    CHECK(counts.Zoomed * 10 > eased * 9);
    // What stood still was kept through them (a little over half of the draws were made again, not all).
    constexpr double MostMadeFighting = 0.7;
    CHECK(battle.WorldMade() < MostMadeFighting);
}

/// <summary>
/// The MODERN deck's minimap (drawn through a view on the deck, as wide as its square): kept, laid and checked every
/// frame of the tour, as on the CLASSIC map page.
/// </summary>
TEST_CASE_ISOLATED("game: the software renderer's kept minimap on the MODERN deck draws as the original, every frame")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    BootAsPlayer();
    MCTestGame::BootOptions.Started = [] { TacticalInterface()->SetStyle(MCInterfaceStyle::Modern); };
    const MCCheckKept check;
    MCKeptStretch all("all of it", MCMinimapShown::No);
    REQUIRE(MCTestGame::StartMission(1));
    REQUIRE(TacticalInterface()->Style() == MCInterfaceStyle::Modern);
    TourTheView();
    all.End();
}

/// <summary>Mission 8's ground (another map, its water and roads) through the same tour, every frame as drawn whole.</summary>
TEST_CASE_ISOLATED("game: the software renderer's kept ground and minimap draw mission 8 as drawn whole, every frame")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    BootAsPlayer();
    const MCCheckKept check;
    MCKeptStretch all("all of it", MCMinimapShown::No);

    {
        MCKeptStretch start("the start", MCMinimapShown::No);
        REQUIRE(MCTestGame::StartMission(8));
        start.End();
    }

    ShowMapPage();
    TourTheView();

    MCKeptStretch play("play");

    for (int32_t frame = 0; frame < 120; frame++)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    play.End();

    all.End();
}

/// <summary>A match map (ARENA, previewed: paused, every side's units, the map revealed) through the same tour.</summary>
TEST_CASE_ISOLATED("game: the software renderer's kept ground and minimap draw a match map as drawn whole, every frame")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    BootAsPlayer();
    const MCCheckKept check;
    MCKeptStretch all("all of it", MCMinimapShown::No);

    {
        MCKeptStretch start("the start", MCMinimapShown::No);
        REQUIRE(MCTestGame::StartPreview("ARENA"));
        start.End();
    }

    ShowMapPage();
    TourTheView();

    all.End();
}

/// <summary>
/// The canyon benchmark's battle (the trailer's, staged as the benchmark plays it: its pans, its zooms, mechs walking,
/// fighting and falling, mines going off), every frame as drawn whole.
/// </summary>
TEST_CASE_ISOLATED(
    "game: the software renderer's kept ground and minimap draw the canyon battle as drawn whole, every frame")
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
    const MCCheckKept check;
    MCKeptStretch all("all of it", MCMinimapShown::No);

    {
        MCKeptStretch start("the start", MCMinimapShown::No);
        REQUIRE(MCTestGame::StartMission(spec->Mission));
        start.End();
    }

    ShowMapPage();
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

    all.End();
}

namespace
{
    void Put32(std::vector<uint8_t>& data, int32_t value)
    {
        for (int32_t i = 0; i < 4; ++i)
        {
            data.push_back(static_cast<uint8_t>(static_cast<uint32_t>(value) >> (8 * i)));
        }
    }

    /// <summary>
    /// A one-shape table: its rows given as their tokens (each ending with its 0), its bounds (0, 0) to
    /// (<paramref name="xMax"/>, the last row).
    /// </summary>
    std::vector<uint8_t> MakeShapeTable(int32_t xMax, const std::vector<std::vector<uint8_t>>& rows)
    {
        const auto last = static_cast<int32_t>(rows.size()) - 1;
        std::vector<uint8_t> table{'1', '.', '1', '0'};
        Put32(table, 1);  // count
        Put32(table, 16); // shape 0's offset
        Put32(table, 0);  // no palette
        Put32(table, ((xMax + 1) << 16) | (last + 1));
        Put32(table, 0); // origin
        Put32(table, 0);
        Put32(table, 0);
        Put32(table, xMax);
        Put32(table, last);

        for (const std::vector<uint8_t>& row : rows)
        {
            table.insert(table.end(), row.begin(), row.end());
        }

        return table;
    }

    /// <summary>A fast-shape table of one shape: hot spot (0, 0), its rows given as packet bytes.</summary>
    std::vector<uint8_t> MakeFastShape(uint16_t widthField, const std::vector<std::vector<uint8_t>>& rows)
    {
        constexpr size_t ShapeAt = 12;
        constexpr size_t RowTable = ShapeAt + 0xc;
        std::vector<uint8_t> table(RowTable + rows.size() * 2);
        const auto put16 = [&](size_t at, uint16_t value) { std::memcpy(&table[at], &value, sizeof(value)); };
        std::memcpy(table.data(), "DNAH", 4);
        const auto shapeAt = static_cast<uint32_t>(ShapeAt);
        std::memcpy(&table[8], &shapeAt, sizeof(shapeAt));
        put16(ShapeAt + 8, static_cast<uint16_t>(rows.size()));
        put16(ShapeAt + 10, widthField);

        for (size_t r = 0; r < rows.size(); ++r)
        {
            put16(RowTable + r * 2, static_cast<uint16_t>(table.size() - ShapeAt));
            table.insert(table.end(), rows[r].begin(), rows[r].end());
        }

        return table;
    }

    /// <summary>A terrain tile: its hot spot, then each row as (its first column, its pixels).</summary>
    std::vector<uint8_t> MakeTile(uint8_t hotX, uint8_t hotY, uint8_t width,
                                  const std::vector<std::pair<uint8_t, std::vector<uint8_t>>>& rows)
    {
        std::vector<uint8_t> tile{hotX, hotY, static_cast<uint8_t>(rows.size()), width};
        const size_t table = 4 + (rows.size() + 1) * 4;
        std::vector<uint8_t> data;
        std::vector<int32_t> offsets;

        for (const auto& [first, pixels] : rows)
        {
            offsets.push_back(static_cast<int32_t>(table + data.size()));
            data.push_back(first);
            data.insert(data.end(), pixels.begin(), pixels.end());
        }

        offsets.push_back(static_cast<int32_t>(table + data.size()));

        for (const int32_t offset : offsets)
        {
            Put32(tile, offset);
        }

        tile.insert(tile.end(), data.begin(), data.end());
        return tile;
    }

    /// <summary>
    /// A window of a pattern whose software draws save what they cover (MCRenderer::SaveUnder), as the world surface's
    /// do after the kept ground is drawn: a draw, then the put-back, gives the pattern back unless the draw wrote a pixel
    /// it didn't save.
    /// </summary>
    class MCSavingWindow
    {
    public:
        explicit MCSavingWindow(int32_t width = 400, int32_t height = 300)
            : Width(width)
            , Height(height)
            , Window(MCWindow::Make(width, height))
            , Under(std::make_shared<MCSavedUnder>())
        {
            // No pixel 0 or 0xff (the colours the draws below write or leave out), none alike across a row's cells.
            const std::span<uint8_t> bytes = Window->Bytes();

            for (size_t i = 0; i < bytes.size(); ++i)
            {
                bytes[i] = static_cast<uint8_t>(0x20 + (i * 7 + i / Width * 3) % 0xc0);
            }

            Pattern.assign(bytes.begin(), bytes.end());
            Under->Size(Width, Height);
            MCRenderer::SaveUnder(*Window, Under);
            Under->On = true;
        }

        ~MCSavingWindow() { MCRenderer::SaveUnder(*Window, nullptr); }

        MCSavingWindow(const MCSavingWindow&) = delete;
        MCSavingWindow& operator=(const MCSavingWindow&) = delete;

        /// <summary>A pane on all of the window.</summary>
        MCPane Pane() const { return MCPane{Window, 0, 0, Width - 1, Height - 1}; }

        /// <summary>A pane on columns <paramref name="x0"/>..<paramref name="x1"/> and rows <paramref name="y0"/>..<paramref name="y1"/>.</summary>
        MCPane Pane(int32_t x0, int32_t y0, int32_t x1, int32_t y1) const { return MCPane{Window, x0, y0, x1, y1}; }

        /// <summary>
        /// <paramref name="draw"/> made, then the saved cells put back: it changed the window (only within
        /// <paramref name="within"/>, when given: a pane's clip), and the put-back gave the pattern back.
        /// </summary>
        void Check(std::string_view what, const std::function<void()>& draw,
                   std::optional<MCRect> within = std::nullopt)
        {
            draw();
            const std::span<uint8_t> bytes = Window->Bytes();

            if (std::ranges::equal(bytes, Pattern))
            {
                FAIL_CHECK(std::format("{} drew nothing", what));
            }

            for (int32_t i = 0; within.has_value() && i < Width * Height; ++i)
            {
                const int32_t x = i % Width;
                const int32_t y = i / Width;
                const bool inside = x >= within->X0 && x <= within->X1 && y >= within->Y0 && y <= within->Y1;

                if (!inside && bytes[static_cast<size_t>(i)] != Pattern[static_cast<size_t>(i)])
                {
                    FAIL_CHECK(std::format("{}: pixel ({}, {}) written outside its clip", what, x, y));
                    break;
                }
            }

            if (Under->Lost())
            {
                FAIL_CHECK(std::format("{} lost its cells", what));
            }

            Under->On = false;
            Under->PutBack(*Window);
            const auto at = std::ranges::mismatch(bytes, Pattern).in1;

            if (at != bytes.end())
            {
                const auto i = static_cast<int32_t>(at - bytes.begin());
                FAIL_CHECK(std::format("{}: pixel ({}, {}) written and not saved", what, i % Width, i / Width));
                std::ranges::copy(Pattern, bytes.begin());
            }

            Under->Drop();
            Under->On = true;
        }

        int32_t Width;
        int32_t Height;
        std::shared_ptr<MCWindow> Window;
        std::shared_ptr<MCSavedUnder> Under;
        std::vector<uint8_t> Pattern;
    };
}

/// <summary>
/// Any rows of a registered shape drawn from where they're known to start are the rows drawn by stepping over those above,
/// and it's those starts they're drawn from; they go with its bytes, and none are given of a shape nobody registered, one
/// whose rows run past its data, or a table cut shorter than the one walked.
/// </summary>
TEST_CASE("platform: a shape's rows drawn from their kept starts are those drawn by stepping over the rows above")
{
    constexpr int32_t ShapeWidth = 70;
    constexpr int32_t ShapeHeight = 41;
    constexpr int32_t WindowWidth = 90;
    // A shape's header, before its rows.
    constexpr size_t ShapeRowsAt = 0x18;
    std::mt19937 dice(41);
    MCShapeColumns& columns = MCShapeColumns::Instance();

    for (const bool blended : {false, true})
    {
        const std::vector<uint8_t> table = MCTestDraws::SomeShape(ShapeWidth, ShapeHeight, blended, dice);
        MCShapeCommand command{.ShapeTable = table,
                               .ShapeNum = 0,
                               .SkipRows = 0,
                               .Rows = ShapeHeight,
                               .Top = 0,
                               .Left = 5,
                               .Lo = 0,
                               .Hi = WindowWidth - 1,
                               .Op = blended ? MCShapeOp::Alpha : MCShapeOp::Draw};
        columns.Reach(command);
        CHECK(columns.RowStarts(command).empty());

        MCTestDraws::MCRegistered shape(table, MCDataKind::Shapes);
        command.ShapeTable = shape.Bytes;
        CHECK(columns.RowStarts(command).empty());
        columns.Reach(command);
        const std::span<const uint32_t> given = columns.RowStarts(command);
        const std::vector<uint32_t> starts(given.begin(), given.end());
        REQUIRE_EQ(starts.size(), static_cast<size_t>(ShapeHeight));
        const std::shared_ptr<MCWindow> before = MCWindow::Make(WindowWidth, ShapeHeight);
        std::ranges::generate(before->Bytes(), [&dice] { return static_cast<uint8_t>(dice()); });
        const auto drawn = [&](int32_t skip, int32_t rows, std::span<const uint32_t> from)
        {
            const std::shared_ptr<MCWindow> window = MCWindow::Make(WindowWidth, ShapeHeight);
            std::ranges::copy(before->Bytes(), window->Bytes().begin());
            command.SkipRows = skip;
            command.Rows = rows;
            command.RowStarts = from;
            MCSoftwareRenderer::Instance().Shape(*window, command);
            return window;
        };

        const auto same = [](const std::shared_ptr<MCWindow>& one, const std::shared_ptr<MCWindow>& other)
        { return std::ranges::equal(one->Bytes(), other->Bytes()); };

        for (int32_t skip = 0; skip < ShapeHeight; ++skip)
        {
            const int32_t rows = std::min(1 + static_cast<int32_t>(dice() % ShapeHeight), ShapeHeight - skip);

            if (!same(drawn(skip, rows, starts), drawn(skip, rows, {})))
            {
                FAIL_CHECK(std::format("{} rows from row {} aren't the same", rows, skip));
            }
        }

        // Told another start, it draws from there: the starts are used, not stepped to.
        std::vector<uint32_t> other = starts;
        other[1] = starts[2];
        CHECK(same(drawn(1, 1, other), drawn(2, 1, {})));

        // The table up to its last row's first byte.
        command.ShapeTable =
            std::span<const uint8_t>(shape.Bytes).first(MCShapeOffset(shape.Bytes, 0) + ShapeRowsAt + starts.back());
        CHECK(columns.RowStarts(command).empty());
        command.ShapeTable = shape.Bytes;
        CHECK_EQ(columns.RowStarts(command).size(), starts.size());

        MCRenderer::DataChanged(shape.Bytes);
        CHECK(columns.RowStarts(command).empty());
        columns.Reach(command);
        CHECK_EQ(columns.RowStarts(command).size(), starts.size());
        MCRenderer::UnregisterData(std::span(shape.Bytes).first(1));
        CHECK(columns.RowStarts(command).empty());

        // Its last row's end is missing.
        MCTestDraws::MCRegistered cut(std::vector<uint8_t>(table.begin(), table.end() - 1), MCDataKind::Shapes);
        command.ShapeTable = cut.Bytes;
        command.SkipRows = 0;
        command.Rows = 1;
        columns.Reach(command);
        CHECK(columns.RowStarts(command).empty());
    }
}

/// <summary>
/// A registered shape's columns are walked once and kept: drawn again, anywhere and cut any way, it saves every pixel it
/// writes; its bytes changed, or its block gone and another's in its place, it's walked again. A shape that isn't
/// registered, or whose rows below the pane run past its data, saves what it writes without them.
/// </summary>
TEST_CASE("platform: a shape's columns are kept until its bytes change, and its draws save every pixel")
{
    MCSavingWindow w;
    const MCShapeColumns& columns = MCShapeColumns::Instance();
    const std::vector<uint8_t> narrow =
        MakeShapeTable(47, {{0x01, 5, 0x03, 9, 0}, {0x28, 9, 0}, {0x01, 30, 0x0c, 7, 0}});
    // As many bytes, each row further right.
    const std::vector<uint8_t> wide =
        MakeShapeTable(47, {{0x01, 40, 0x03, 9, 0}, {0x4a, 9, 0}, {0x01, 41, 0x0c, 7, 0}});
    REQUIRE(narrow.size() == wide.size());
    std::vector<uint8_t> shape = narrow;
    const auto draw = [&](std::string_view what)
    {
        w.Check(what, [&] { AGShapeDraw(w.Pane(), shape, 0, 20, 30); });
        w.Check(
            "its left cut", [&] { AGShapeDraw(w.Pane(27, 0, 199, 119), shape, 0, 20, 30); }, MCRect{27, 0, 199, 119});
        w.Check("its right cut", [&] { AGShapeDraw(w.Pane(0, 0, 60, 119), shape, 0, 20, 60); }, MCRect{0, 0, 60, 119});
        w.Check("its top cut", [&] { VfxShapeDraw(w.Pane(10, 31, 150, 119), shape, 0, 3, -1); });
    };

    int64_t walked = columns.Walked();
    draw("a shape nobody registered");
    CHECK_EQ(columns.Walked(), walked);

    MCRenderer::RegisterData(shape, MCDataKind::Shapes);
    draw("a registered shape");
    CHECK_EQ(columns.Walked(), ++walked);
    draw("the shape again");
    CHECK_EQ(columns.Walked(), walked);

    std::ranges::copy(wide, shape.begin());
    MCRenderer::DataChanged(shape);
    draw("the shape, its bytes changed");
    CHECK_EQ(columns.Walked(), ++walked);

    MCRenderer::UnregisterData(std::span(shape).first(1));
    std::ranges::copy(narrow, shape.begin());
    draw("the shape, its block gone");
    CHECK_EQ(columns.Walked(), walked);
    MCRenderer::RegisterData(shape, MCDataKind::Shapes);
    draw("another block in its place");
    CHECK_EQ(columns.Walked(), ++walked);
    MCRenderer::UnregisterData(std::span(shape).first(1));

    // The last row's end is missing: walked whole it would run past the data; the pane shows the rows above it alone.
    std::vector<uint8_t> cut(narrow.begin(), narrow.end() - 1);
    MCRenderer::RegisterData(cut, MCDataKind::Shapes);
    w.Check("a shape cut short", [&] { AGShapeDraw(w.Pane(0, 0, 199, 31), cut, 0, 20, 30); }, MCRect{0, 0, 199, 31});
    MCRenderer::UnregisterData(std::span(cut).first(1));
}

/// <summary>
/// Each kind of software draw, through the renderer into a window whose draws save what they cover (as the world
/// surface's after the kept ground), saves every pixel it writes: put back, the window is as it was. Shapes with skips
/// and runs across cells, clipped either side; fast shapes on a narrow pane; tiles; lines, ellipses, polygons, boxes.
/// </summary>
TEST_CASE("platform: software draws save every pixel they write, and the put-back leaves the window as it was")
{
    MCSavingWindow w;
    // Rows: a skip then literals; a run across two cells; a long skip, a run; skips and literals ending a row late.
    const std::vector<uint8_t> shape = MakeShapeTable(47, {{0x01, 5, 0x09, 1, 2, 3, 4, 0},
                                                           {0x28, 9, 0},
                                                           {0x01, 30, 0x0c, 7, 0},
                                                           {0x05, 1, 2, 0x01, 3, 0x07, 3, 4, 5, 0x01, 36, 0x03, 6, 0}});
    w.Check("a shape", [&] { AGShapeDraw(w.Pane(), shape, 0, 20, 30); });
    w.Check(
        "a shape across the left clip", [&] { AGShapeDraw(w.Pane(45, 0, 199, 119), shape, 0, 20, 60); },
        MCRect{45, 0, 199, 119});
    w.Check(
        "a shape across the right clip", [&] { AGShapeDraw(w.Pane(0, 0, 70, 119), shape, 0, 40, 10); },
        MCRect{0, 0, 70, 119});
    w.Check("a shape on a pane, its top cut", [&] { VfxShapeDraw(w.Pane(10, 33, 150, 119), shape, 0, 3, -2); });
    std::array<uint8_t, 256> lookaside{};
    std::ranges::fill(lookaside, uint8_t{0x11});
    w.Check("a shape through a table", [&] { VfxShapeTranslateDraw(w.Pane(), shape, 0, 120, 80, lookaside); });

    // Literals, skips and runs (the fast shapes' packets: a literal's count with the high bit, a run's then its colour,
    // 0xff leaving pixels), each row its whole 41 pixels; on a pane a few columns wide, an opaque run and a literal
    // crossing both its edges.
    const std::vector<uint8_t> fast =
        MakeFastShape(40, {{0x85, 1, 2, 3, 4, 5, 20, 3, 0x86, 7, 8, 9, 10, 11, 12, 10, 0xff},
                           {30, 4, 0x8b, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11},
                           {2, 0xff, 0x8a, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 29, 6}});
    w.Check("a fast shape", [&] { FastShapeDraw(w.Pane(), fast, 0, 29, 40, std::nullopt); });
    // Its hot spot from the pane's corner: the shape from column 30, the pane from 33 to 36.
    w.Check(
        "a fast shape on a narrow pane", [&] { FastShapeDraw(w.Pane(33, 0, 36, 119), fast, 0, -3, 50, std::nullopt); },
        MCRect{33, 0, 36, 119});
    // A tile whose rows start and end at their own columns, the last reaching a column past its width.
    const std::vector<uint8_t> tile =
        MakeTile(4, 0, 20, {{8, {1, 2, 3, 4}}, {3, std::vector<uint8_t>(14, 5)}, {0, std::vector<uint8_t>(21, 6)}});
    w.Check("a tile", [&] { VfxNTileDraw(w.Pane(), tile, 30, 62, MCTileXlat{}); });
    w.Check(
        "a tile across the left clip", [&] { VfxNTileDraw(w.Pane(64, 0, 199, 119), tile, -10, 70, MCTileXlat{}); },
        MCRect{64, 0, 199, 119});
    w.Check("a tile filled", [&] { VfxNTileDraw(w.Pane(), tile, 90, 95, MCTileXlat{.Fill = true}); });

    w.Check("a line", [&] { VfxLineDraw(w.Pane(), 3, 117, 196, 4, 9); });
    w.Check("a wide line", [&] { VfxLineDrawWide(w.Pane(), 10, 10, 150, 90, 9, 3.0f); });
    w.Check("an ellipse", [&] { AGEllipseDraw(w.Pane(), 100, 60, 61, 33, 9); });
    w.Check("a filled ellipse", [&] { VfxEllipseFill(w.Pane(), 64, 64, 30, 17, 9); });
    const std::array<MCScreenVertex, 4> quad = {
        MCScreenVertex{.X = 31, .Y = 2, .C = 9 << 16}, MCScreenVertex{.X = 97, .Y = 40, .C = 9 << 16},
        MCScreenVertex{.X = 64, .Y = 95, .C = 3 << 16}, MCScreenVertex{.X = 5, .Y = 63, .C = 3 << 16}};
    w.Check("a flat polygon", [&] { VfxFlatPolygon(w.Pane(), quad); });
    w.Check("a shaded polygon on a pane", [&] { VfxGouraudPolygon(w.Pane(40, 20, 120, 100), quad); });
    // Past the fillers' 16 bits its right edge lands at the pane's left: all its clip is saved.
    const std::array<MCScreenVertex, 4> far = {
        MCScreenVertex{.X = 100, .Y = 10, .C = 9 << 16}, MCScreenVertex{.X = 32768, .Y = 10, .C = 9 << 16},
        MCScreenVertex{.X = 32768, .Y = 20, .C = 9 << 16}, MCScreenVertex{.X = 100, .Y = 20, .C = 9 << 16}};
    w.Check("a polygon past 16 bits", [&] { VfxFlatPolygon(w.Pane(0, 0, 150, 60), far); });
    w.Check("a box translated", [&] { VfxTranslateRect(w.Pane(), MCRect{31, 31, 64, 64}, lookaside); });
    w.Check("a status bar", [&] { AGStatusBar(w.Pane(), 60, 100, 130, 106, 9, 40); });
    w.Check("pixels", [&] { VfxPixelWrite(w.Pane(), 31, 31, 9), VfxPixelWrite(w.Pane(), 199, 119, 9); });
    w.Check("a copy", [&] { VfxPaneCopy(w.Pane(0, 0, 40, 40), 0, 0, w.Pane(), 63, 63, VfxNoColor); });
}

/// A window that moves by its first pixel's place against one whose pixels are moved: moves each way, small and large,
/// far enough one way to run out of room, and new sizes between; what a move uncovers is left to the caller, drawn alike.
TEST_CASE("platform: a picture moved in its room is the picture moved by its pixels")
{
    constexpr int32_t Moves = 400;
    constexpr uint32_t Seed = 21;
    std::mt19937 random(Seed);
    const auto between = [&random](int32_t least, int32_t most)
    { return least + static_cast<int32_t>(random() % static_cast<uint32_t>(most - least + 1)); };

    for (const bool withRoom : {true, false})
    {
        const auto window = std::make_shared<MCWindow>();
        std::vector<uint8_t> expected;
        int32_t width = 0;
        int32_t height = 0;
        int32_t inRoom = 0;
        int32_t outOfRoom = 0;

        for (int32_t move = 0; move < Moves; move++)
        {
            // A new size every so often: zeros, whatever was there.
            constexpr int32_t MovesPerSize = 80;

            if (move % MovesPerSize == 0)
            {
                width = between(3, 90);
                height = between(3, 70);
                MCSlidingPixels::Make(*window, width, height, withRoom);
                REQUIRE_EQ(window->Size(), static_cast<size_t>(width) * static_cast<size_t>(height));
                CHECK(std::ranges::all_of(window->Bytes(), [](uint8_t pixel) { return pixel == 0; }));
                std::ranges::generate(window->Bytes(), [&random] { return static_cast<uint8_t>(random()); });
                expected.assign(window->Bytes().begin(), window->Bytes().end());
            }

            // Down for a while (out of room), then any way.
            const bool down = move % MovesPerSize < MovesPerSize / 2;
            const int32_t dx = down ? 0 : between(1 - width, width - 1);
            const int32_t dy = down ? between(0, height / 4) : between(1 - height, height - 1);
            (MCSlidingPixels::Move(*window, dx, dy) ? inRoom : outOfRoom)++;
            std::vector<uint8_t> moved(expected.size());

            for (int32_t y = 0; y < height; y++)
            {
                for (int32_t x = 0; x < width; x++)
                {
                    const auto at = static_cast<size_t>(y * width + x);
                    const bool uncovered = x - dx < 0 || x - dx >= width || y - dy < 0 || y - dy >= height;

                    if (uncovered)
                    {
                        window->Bytes()[at] = static_cast<uint8_t>(move);
                    }

                    moved[at] = uncovered ? static_cast<uint8_t>(move)
                                          : expected[static_cast<size_t>((y - dy) * width + x - dx)];
                }
            }

            expected = std::move(moved);

            if (!std::ranges::equal(window->Bytes(), expected))
            {
                FAIL_CHECK(std::format("move {} by ({}, {}) of {} x {}, {} room", move, dx, dy, width, height,
                                       withRoom ? "with" : "without"));
                break;
            }
        }

        // With room most moves move no pixels; without any, all of them do.
        CHECK(withRoom ? inRoom > outOfRoom && outOfRoom > 0 : outOfRoom > inRoom);
    }
}

/// <summary>
/// A window made one size after another with its picture kept, among moves, against pixels copied one by one: each pixel
/// where it moved to, those that left the window gone, zeros where there were none.
/// </summary>
TEST_CASE("platform: a picture kept through its window's new sizes is the picture moved and cut")
{
    constexpr int32_t Sizes = 2000;
    constexpr int32_t Most = 90;
    constexpr uint32_t Seed = 22;
    std::mt19937 random(Seed);
    const auto between = [&random](int32_t least, int32_t most)
    { return least + static_cast<int32_t>(random() % static_cast<uint32_t>(most - least + 1)); };
    const auto window = std::make_shared<MCWindow>();
    int32_t width = between(1, Most);
    int32_t height = between(1, Most);
    MCSlidingPixels::Make(*window, width, height, true);
    std::ranges::generate(window->Bytes(), [&random] { return static_cast<uint8_t>(random()); });
    std::vector<uint8_t> expected(window->Bytes().begin(), window->Bytes().end());

    for (int32_t size = 0; size < Sizes; size++)
    {
        // A little larger or smaller, as a zoom is, or any size; its middle where it was, or moved anywhere.
        const bool eased = random() % 4 != 0;
        const int32_t nextWidth = eased ? std::clamp(width + between(-9, 9), 1, Most) : between(1, Most);
        const int32_t nextHeight = eased ? std::clamp(height + between(-9, 9), 1, Most) : between(1, Most);
        const int32_t dx = eased ? (nextWidth - 1) / 2 - (width - 1) / 2 : between(-Most, Most);
        const int32_t dy = eased ? (nextHeight - 1) / 2 - (height - 1) / 2 : between(-Most, Most);
        std::vector<uint8_t> next(static_cast<size_t>(nextWidth) * static_cast<size_t>(nextHeight));

        for (int32_t y = std::max(0, dy); y < std::min(nextHeight, height + dy); y++)
        {
            for (int32_t x = std::max(0, dx); x < std::min(nextWidth, width + dx); x++)
            {
                next[static_cast<size_t>(y * nextWidth + x)] = expected[static_cast<size_t>((y - dy) * width + x - dx)];
            }
        }

        MCSlidingPixels::Resize(*window, nextWidth, nextHeight, dx, dy);
        REQUIRE_EQ(window->XMax + 1, nextWidth);
        REQUIRE_EQ(window->YMax + 1, nextHeight);

        if (!std::ranges::equal(window->Bytes(), next))
        {
            FAIL_CHECK(std::format("size {}: {} x {} made {} x {}, moved ({}, {})", size, width, height, nextWidth,
                                   nextHeight, dx, dy));
            break;
        }

        width = nextWidth;
        height = nextHeight;

        // Most of the time moved on in its room too, so that it doesn't start from the middle of it; every pixel new.
        if (random() % 4 != 0)
        {
            MCSlidingPixels::Move(*window, between(1 - width, width - 1), between(1 - height, height - 1));
        }

        std::ranges::generate(window->Bytes(), [&random] { return static_cast<uint8_t>(random()); });
        expected.assign(window->Bytes().begin(), window->Bytes().end());
    }
}

/// <summary>
/// A draw over all of a window is saved and put back; a window of another size saves nothing and is lost, and a cleared one
/// holds zeros until something is drawn: both are to be drawn whole.
/// </summary>
TEST_CASE("platform: a draw over a whole window is put back, and a cleared window is zeros until drawn")
{
    MCSavingWindow w;
    std::array<uint8_t, 256> lookaside{};
    std::ranges::fill(lookaside, uint8_t{0x11});
    w.Check("all of it translated",
            [&] { VfxTranslateRect(w.Pane(), MCRect{0, 0, w.Width - 1, w.Height - 1}, lookaside); });

    MCRenderer::Cleared(*w.Window);
    CHECK(w.Under->Lost());
    CHECK(w.Under->Zeroed());
    CHECK(w.Under->On);
    VfxPixelWrite(w.Pane(), 5, 5, 9);
    CHECK(!w.Under->Zeroed());
    CHECK_EQ(w.Under->PutBack(*w.Window), 0);

    w.Under->Drop();
    w.Under->Size(w.Width, w.Height - 1);
    VfxPixelWrite(w.Pane(), 5, 5, 9);
    CHECK(w.Under->Lost());
    CHECK(!w.Under->On);
    CHECK_EQ(w.Under->PutBack(*w.Window), 0);
}
