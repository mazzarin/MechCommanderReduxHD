#include "stdafx.h"
#include "iface/MCRangeRings.h"
#include "ai/MCMoveSystem.h"
#include "ai/MCScenarioMap.h"
#include "camera/MCCamera.h"
#include "camera/MCViewWindow.h"
#include "engine/MCElement.h"
#include "engine/MCElementBuffer.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCCommandParser.h"
#include "iface/MCJumpRing.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFatal.h"
#include "logistics/MCMechBay.h"
#include "main/MCMissionGlobals.h"
#include "object/MCMasterComponent.h"
#include "object/MCMover.h"
#include "platform/MCDisplay.h"
#include "platform/MCRenderer.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCSceneLights.h"
#include "terrain/MCTerrain.h"
#include "vfx/MCVfxFunctions.h"

int GRangeRings = RangeRingsOff;

namespace
{
    using MCMechBay::MCFitList;
    using MCRangeRings::MCRing;
    using MCRangeRings::MCRingKind;
    /// <summary>A line of a ring on the terrain's projection.</summary>
    using MCRingSegment = MCJumpRing::MCLine;

    /// <summary>The bands a ring stands for, in the order a mover's rings come: the payload screen's weapon lists.</summary>
    constexpr std::array RingBands = {MCFitList::ShortRange, MCFitList::MediumRange, MCFitList::LongRange};

    /// <summary>A weapon's long range: the last of its four (min, short, medium, long: MCMasterComponent::WeaponRange).</summary>
    constexpr size_t LongRangeIndex = 3;

    /// <summary>
    /// The colours of the command palette's own range buttons, ATTACK SHORT, MEDIUM and LONG RANGE (1998's art: the
    /// brackets round S, M and L): the same in every mission's palette (hb and ghb), none of them the water's cycling
    /// colours or a translucent one.
    /// </summary>
    constexpr uint8_t ShortColor = 0xe2;  // #009800
    constexpr uint8_t MediumColor = 0xe5; // #00387c
    constexpr uint8_t LongColor = 0xee;   // #a80000

    /// <summary>
    /// The jump ring's, the objectives' numbers' yellow on the map: none of theirs nor the queued orders' lines' (0xeb), as
    /// they are the same in every mission's palette, and the one of the palette's brighter ones that shows on grass, bare
    /// ground, snow, water and at night.
    /// </summary>
    constexpr uint8_t JumpColor = 0xf2; // #e4f400

    /// <summary>
    /// The rings' group in the draw list: after the ground's (the terrain, the craters, buildings' tiles, the terrain's
    /// overlays and the shadows, MCSceneLights::ShadowDepth), before every object's (their screen heights, or less), so
    /// a ring lies on the ground under every unit and object, the markers and the interface.
    /// </summary>
    constexpr int32_t RingDepth = MCSceneLights::ShadowDepth - 1000000;

    /// <summary>
    /// About how far apart a ring's points are on the screen (pixels), and its fewest and most points: the most enough
    /// for a long range ring zoomed in on a 4K window (an LRM's 225 m at 0.2 metres to the unit, 1125 units) to keep
    /// its points about that far apart.
    /// </summary>
    constexpr float PointSpacing = 6.0f;
    constexpr int32_t FewestPoints = 24;
    constexpr int32_t MostPoints = 1024;

    /// <summary>A ring's width on the screen (pixels) where the GPU draws lines at the screen's resolution (HD art).</summary>
    constexpr float RingScreenWidth = 1.0f;

    /// <summary>
    /// About a ring's width in the window (its pixels, whatever the interface's size) without HD art, where it's whole
    /// pixels of the world's picture: one of them was lost here and there as the picture was drawn smaller in the window
    /// (a player's report, 23 Dec). In a window of more lines than these it's as many times wider, to look the same. The
    /// jump ring's with HD art too: its dashes, one pixel wide, don't show at a glance.
    /// </summary>
    constexpr float WideRingWidth = 2.0f;
    constexpr float WideRingLines = 1080.0f;

    /// <summary>Halvings of a ring's step that find where it crosses another's edge.</summary>
    constexpr int32_t EdgeHalvings = 6;

    /// <summary>
    /// How far beyond another ring's edge (world units) this one must lie before the two are taken as apart, or inside
    /// it before this one is taken as covered whole: well past the float rounding of a point on a ring's edge, so a ring
    /// left out could never have covered a point.
    /// </summary>
    constexpr float RingSlack = 1.0f;

    /// <summary>A ring of one of the selected units, on the ground round it.</summary>
    struct MCGroundRing
    {
        MCVector3D Centre;
        MCFitList Band{};
        float Radius = 0.0f;
    };

    /// <summary>Whether <paramref name="a"/> and <paramref name="b"/> are the same ring, exactly.</summary>
    bool SameRing(const MCGroundRing& a, const MCGroundRing& b)
    {
        return a.Centre.X == b.Centre.X && a.Centre.Y == b.Centre.Y && a.Centre.Z == b.Centre.Z && a.Band == b.Band &&
               a.Radius == b.Radius;
    }

    /// <summary>
    /// A ring's lines in its colour, placed by the terrain's projection (MCTerrain::ProjectTerrain) before the
    /// camera's place is taken off: the same however the view scrolls.
    /// </summary>
    struct MCRingPath
    {
        uint8_t Color = 0;
        std::vector<MCRingSegment> Segments;
    };

    using MCRingPaths = std::vector<MCRingPath>;

    /// <summary>
    /// Everything the rings' lines are worked out from: the selection's rings (or its jumps, for the jump ring), the
    /// world's picture's scale on the screen (how many points a ring has), the camera's angle, the terrain's projection
    /// and the map under them (each point's height). While all are the same the lines are too, and a frame draws the ones
    /// worked out before.
    /// </summary>
    /// <remarks>
    /// A bridge or wall knocked down under a ring's edge changes the ground's height there without changing these: the
    /// ring follows it once anything here changes (a unit moves, the zoom, RANGE RINGS let go and held again).
    /// </remarks>
    struct MCRingInputs
    {
        std::vector<MCGroundRing> Rings;
        std::vector<MCJumpReach> Jumps;
        float Scale = 0.0f;
        float CosAngle = 0.0f;
        float SinAngle = 0.0f;
        float ProjectionCos = 0.0f;
        float ProjectionSin = 0.0f;
        MCVector2D TopLeft2d;
        MCVector3D TopLeft3d;
        const MCScenarioMap* Map = nullptr;
        const MCMapTile* Tiles = nullptr;
    };

    /// <summary>Whether <paramref name="a"/> and <paramref name="b"/> give the same lines.</summary>
    bool SameInputs(const MCRingInputs& a, const MCRingInputs& b)
    {
        return a.Scale == b.Scale && a.CosAngle == b.CosAngle && a.SinAngle == b.SinAngle &&
               a.ProjectionCos == b.ProjectionCos && a.ProjectionSin == b.ProjectionSin &&
               a.TopLeft2d.X == b.TopLeft2d.X && a.TopLeft2d.Y == b.TopLeft2d.Y && a.TopLeft3d.X == b.TopLeft3d.X &&
               a.TopLeft3d.Y == b.TopLeft3d.Y && a.TopLeft3d.Z == b.TopLeft3d.Z && a.Map == b.Map &&
               a.Tiles == b.Tiles && std::ranges::equal(a.Rings, b.Rings, SameRing) && a.Jumps == b.Jumps;
    }

    /// <summary>Working space for a ring's lines, kept from one ring and frame to the next.</summary>
    struct MCRingWork
    {
        /// <summary>The other rings of its band that reach it (indices into the rings).</summary>
        std::vector<size_t> Others;
        /// <summary>Each point's side: outside every other ring (1) or inside one (0); the last the first's.</summary>
        std::vector<uint8_t> PointOutside;
        /// <summary>Each point's place on the terrain's projection, once worked out (PointMade 1).</summary>
        std::vector<MCVector2D> Points;
        std::vector<uint8_t> PointMade;
        /// <summary>The jump ring's, its edges before they're dashes, and how many dashes each has.</summary>
        MCJumpRing::MCWork Jump;
        std::vector<MCJumpRing::MCEdge> JumpEdges;
        std::vector<int32_t> JumpDashes;
    };

    /// <summary>
    /// The lines the frames draw while the rings show, and what they were worked out from. A frame's element shares
    /// them; they're worked out again in place when no element holds them any more, else afresh.
    /// </summary>
    struct MCRingCache
    {
        bool Valid = false;
        MCRingInputs Inputs;
        std::shared_ptr<MCRingPaths> Paths;
        MCRingWork Work;
        /// <summary>The frame's inputs, gathered into a kept buffer before they're compared.</summary>
        MCRingInputs Now;
        uint64_t Rebuilds = 0;
    };

    /// <summary>The weapons' rings' and the jump ring's: either shows with or without the other.</summary>
    MCRingCache& Cache(MCRingKind kind)
    {
        static std::array<MCRingCache, MCRangeRings::RingKinds.size()> caches;
        return caches[std::to_underlying(kind)];
    }

    /// <summary>
    /// <paramref name="projected"/>, a point on the terrain's projection, on the camera's picture: as MCCamera::Project
    /// places it, the camera's <paramref name="screenUL"/> taken off and half the view, <paramref name="half"/>, added.
    /// </summary>
    MCVector2D OnPicture(const MCVector2D& projected, const MCVector2D& screenUL, const MCVector2D& half)
    {
        return MCVector2D((projected.X - screenUL.X) + half.X, (projected.Y - screenUL.Y) + half.Y);
    }

    /// <summary>
    /// A line of <paramref name="color"/> from (<paramref name="x0"/>, <paramref name="y0"/>) to (<paramref name="x1"/>,
    /// <paramref name="y1"/>) on the world's picture, <paramref name="thickness"/> of its pixels across: a filled
    /// rectangle for each step the line takes across its longer way, as few as the steps, however thick.
    /// </summary>
    void DrawThickLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t color, int32_t thickness)
    {
        const bool flat = std::abs(x1 - x0) >= std::abs(y1 - y0);
        // Along the longer way and across it, the end that comes first along it first.
        std::array from = flat ? std::array{x0, y0} : std::array{y0, x0};
        std::array to = flat ? std::array{x1, y1} : std::array{y1, x1};

        if (from[0] > to[0])
        {
            std::swap(from, to);
        }

        const int32_t length = to[0] - from[0] + 1;
        const int32_t steps = std::abs(to[1] - from[1]) + 1;
        const int32_t way = to[1] < from[1] ? -1 : 1;
        MCPane fill = *GlobalPane;

        for (int32_t step = 0; step < steps; step++)
        {
            const int32_t first = from[0] + step * length / steps;
            const int32_t last = from[0] + (step + 1) * length / steps - 1;
            const int32_t side = from[1] + step * way - (thickness - 1) / 2;
            const int32_t otherSide = side + thickness - 1;
            const MCRect at = flat ? MCRect{first, side, last, otherSide} : MCRect{side, first, otherSide, last};
            fill.X0 = std::max(GlobalPane->X0 + at.X0, GlobalPane->X0);
            fill.Y0 = std::max(GlobalPane->Y0 + at.Y0, GlobalPane->Y0);
            fill.X1 = std::min(GlobalPane->X0 + at.X1, GlobalPane->X1);
            fill.Y1 = std::min(GlobalPane->Y0 + at.Y1, GlobalPane->Y1);

            if (fill.X0 <= fill.X1 && fill.Y0 <= fill.Y1)
            {
                VfxPaneWipe(fill, color);
            }
        }
    }

    /// <summary>
    /// Whether the GPU draws the rings smooth, at the screen's resolution (HD art); each is whole pixels of the world's
    /// picture otherwise.
    /// </summary>
    bool RingsSmooth()
    {
        return MCRenderer::GpuDrawing() != MCGpuDrawing::Off && MCHdArt::Active();
    }

    /// <summary>How a wide ring (<see cref="WideRingWidth"/>) is drawn on the world's picture.</summary>
    struct MCWideRing
    {
        /// <summary>Its width in the picture's pixels.</summary>
        float Width = 1.0f;
        /// <summary>
        /// Whether the picture is drawn larger than it is: a line of any width is then drawn smooth with HD art. At its own
        /// size or smaller, the GPU's lines are one of its pixels wide, however wide they're asked to be.
        /// </summary>
        bool Enlarged = false;
        /// <summary>
        /// How many of the picture's pixels a line takes to show all along it: more than one where the picture is drawn
        /// smaller than it is (PREFS "BattleResolution"), some of its rows and columns then left out.
        /// </summary>
        int32_t Least = 1;
    };

    /// <summary>A wide ring on the picture shown at <paramref name="scale"/> of the screen's pixels to one of its own.</summary>
    MCWideRing WideRing(float scale)
    {
        // The renderer draws the picture at whole pixels of the window: a hair over its own size is its own size.
        constexpr float LeastEnlarged = 1.001f;
        const std::shared_ptr<MCDisplay> display = GuiSystem().Display();
        // The window's pixels to one of the screen's: a bigger interface is a screen of fewer lines, shown larger.
        const float shown = display != nullptr ? display->ScreenScale() : 1.0f;
        const float lines = display != nullptr ? static_cast<float>(display->Height()) * shown : WideRingLines;
        const float width = WideRingWidth * std::max(lines / WideRingLines, 1.0f);
        const float drawn = scale * shown * (display != nullptr ? display->WorldScale() : 1.0f);
        return {.Width = width / (scale * shown),
                .Enlarged = drawn > LeastEnlarged,
                .Least = drawn * LeastEnlarged < 1.0f ? static_cast<int32_t>(std::ceil(1.0f / drawn)) : 1};
    }

    /// <summary>Rings' lines on the world's picture, each ring in its colour.</summary>
    class MCRingElement : public MCElement
    {
    public:
        /// <summary>With <paramref name="scale"/> of the screen's pixels to one of the world's picture's.</summary>
        MCRingElement(MCRingKind kind, std::shared_ptr<const MCRingPaths> paths, MCVector2D screenUL, MCVector2D half,
                      float scale)
            : MCElement(RingDepth)
            , _Kind(kind)
            , _Paths(std::move(paths))
            , _ScreenUL(screenUL)
            , _Half(half)
            , _Scale(scale)
        {
        }

        void Draw() override
        {
            const MCWideRing wide = WideRing(_Scale);
            const bool jump = _Kind == MCRingKind::Jump;
            const bool smooth = RingsSmooth() && (jump ? wide.Enlarged : wide.Least == 1);
            const float width = jump ? wide.Width : RingScreenWidth / _Scale;
            // With HD art a weapon's ring stays as thin as it can.
            const bool isThin = RingsSmooth() && !jump;
            const auto thickness = std::max(isThin ? 1 : static_cast<int32_t>(std::lround(wide.Width)), wide.Least);

            for (const MCRingPath& path : *_Paths)
            {
                for (const MCRingSegment& segment : path.Segments)
                {
                    const MCVector2D from = OnPicture(segment.From, _ScreenUL, _Half);
                    const MCVector2D to = OnPicture(segment.To, _ScreenUL, _Half);
                    const auto x0 = static_cast<int32_t>(std::lround(from.X));
                    const auto y0 = static_cast<int32_t>(std::lround(from.Y));
                    const auto x1 = static_cast<int32_t>(std::lround(to.X));
                    const auto y1 = static_cast<int32_t>(std::lround(to.Y));

                    // Points closer than a pixel: the next line carries on from this one.
                    if (x0 == x1 && y0 == y1)
                    {
                        continue;
                    }

                    if (smooth)
                    {
                        VfxLineDrawWide(*GlobalPane, x0, y0, x1, y1, path.Color, width);
                    }
                    else
                    {
                        DrawThickLine(x0, y0, x1, y1, path.Color, thickness);
                    }
                }
            }
        }

    private:
        MCRingKind _Kind;
        std::shared_ptr<const MCRingPaths> _Paths;
        MCVector2D _ScreenUL;
        MCVector2D _Half;
        float _Scale = 1.0f;
    };

    /// <summary>The point <paramref name="angle"/> round <paramref name="ring"/>, on its edge (at no height).</summary>
    MCVector3D EdgePoint(const MCGroundRing& ring, float angle)
    {
        return {ring.Centre.X + ring.Radius * std::cos(angle), ring.Centre.Y + ring.Radius * std::sin(angle), 0.0f};
    }

    /// <summary>
    /// <paramref name="ring"/>'s edge point <paramref name="angle"/> on the ground, on the terrain's projection.
    /// </summary>
    MCVector2D GroundEdgePoint(const MCGroundRing& ring, float angle)
    {
        MCVector3D point = EdgePoint(ring, angle);
        point.Z = MCTerrain::GetTerrainElevation(point);
        return MCTerrain::ProjectTerrain(point);
    }

    /// <summary>
    /// Whether <paramref name="point"/> is inside one of <paramref name="rings"/>' rings <paramref name="others"/>:
    /// there the band's outline is that ring's, not this one's.
    /// </summary>
    bool InsideAnother(std::span<const MCGroundRing> rings, std::span<const size_t> others, const MCVector3D& point)
    {
        for (const size_t other : others)
        {
            const MCGroundRing& ring = rings[other];
            const float dx = point.X - ring.Centre.X;
            const float dy = point.Y - ring.Centre.Y;

            if (dx * dx + dy * dy < ring.Radius * ring.Radius)
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>
    /// Into <paramref name="segments"/>, the lines of <paramref name="inputs"/>' ring <paramref name="self"/> on the
    /// terrain's projection, each point on the ground there, but where another ring of its band covers it: the
    /// selection's rings of a band drawn as the edge of their reach together. Only the rings of its band that reach it
    /// are tried, and each point on the ground is worked out once, however many lines end there.
    /// </summary>
    void RingSegments(const MCRingInputs& inputs, size_t self, MCRingWork& work, std::vector<MCRingSegment>& segments)
    {
        segments.clear();
        const std::span<const MCGroundRing> rings = inputs.Rings;
        const MCGroundRing& ring = rings[self];
        work.Others.clear();

        for (size_t other = 0; other < rings.size(); other++)
        {
            const MCGroundRing& them = rings[other];

            if (other == self || them.Band != ring.Band)
            {
                continue;
            }

            const float between = std::hypot(them.Centre.X - ring.Centre.X, them.Centre.Y - ring.Centre.Y);

            // Wholly inside the other: none of this ring drawn.
            if (between + ring.Radius + RingSlack < them.Radius)
            {
                return;
            }

            // Near enough to cover some of this ring (apart from it, it covers none).
            if (between <= ring.Radius + them.Radius + RingSlack)
            {
                work.Others.push_back(other);
            }
        }

        // On flat ground a circle is drawn as an ellipse radius * sqrt(2) * CosAngle across and * SinAngle down
        // (MCCamera's projection turns the world 45 degrees).
        const float across = ring.Radius * std::numbers::sqrt2_v<float> * inputs.CosAngle;
        const float down = ring.Radius * std::numbers::sqrt2_v<float> * inputs.SinAngle;
        const float length = 2.0f * std::numbers::pi_v<float> * std::max(across, down) * inputs.Scale;
        // Clamped before it's a whole number: a huge ring's (a mission's tiny scale) would overflow one.
        const auto count = static_cast<int32_t>(std::clamp(
            std::ceil(length / PointSpacing), static_cast<float>(FewestPoints), static_cast<float>(MostPoints)));
        const float step = 2.0f * std::numbers::pi_v<float> / static_cast<float>(count);
        const std::span<const size_t> others = work.Others;
        const auto outside = [&](float angle) { return !InsideAnother(rings, others, EdgePoint(ring, angle)); };

        // Where the ring crosses another's edge between an angle outside and one inside.
        const auto crossing = [&](float out, float in)
        {
            for (int32_t halving = 0; halving < EdgeHalvings; halving++)
            {
                const float middle = (out + in) / 2.0f;
                (outside(middle) ? out : in) = middle;
            }

            return out;
        };

        const auto points = static_cast<size_t>(count) + 1;
        work.PointOutside.assign(points, 1);
        work.Points.resize(points);
        work.PointMade.assign(points, 0);

        if (!others.empty())
        {
            for (int32_t i = 0; i < count; i++)
            {
                work.PointOutside[static_cast<size_t>(i)] = outside(step * static_cast<float>(i)) ? 1 : 0;
            }

            work.PointOutside.back() = work.PointOutside.front();
        }

        // Point i on the ground, worked out the first time a line ends there.
        const auto pointAt = [&](size_t i)
        {
            if (work.PointMade[i] == 0)
            {
                work.Points[i] = GroundEdgePoint(ring, step * static_cast<float>(i));
                work.PointMade[i] = 1;
            }

            return work.Points[i];
        };

        for (int32_t i = 0; i < count; i++)
        {
            const auto at = static_cast<size_t>(i);
            const bool fromOutside = work.PointOutside[at] != 0;
            const bool toOutside = work.PointOutside[at + 1] != 0;

            if (!fromOutside && !toOutside)
            {
                continue;
            }

            if (!toOutside)
            {
                const float to = crossing(step * static_cast<float>(i), step * static_cast<float>(i + 1));
                segments.push_back(MCRingSegment{pointAt(at), GroundEdgePoint(ring, to)});
            }
            else if (!fromOutside)
            {
                const float from = crossing(step * static_cast<float>(i + 1), step * static_cast<float>(i));
                segments.push_back(MCRingSegment{GroundEdgePoint(ring, from), pointAt(at + 1)});
            }
            else
            {
                segments.push_back(MCRingSegment{pointAt(at), pointAt(at + 1)});
            }
        }
    }

    /// <summary>
    /// Into <paramref name="paths"/>, the lines of every ring of <paramref name="inputs"/>, in order, or the jump ring's
    /// dashes.
    /// </summary>
    void RingPaths(MCRingKind kind, const MCRingInputs& inputs, MCRingWork& work, MCRingPaths& paths)
    {
        if (kind == MCRingKind::Jump)
        {
            paths.resize(1);
            paths.front().Color = JumpColor;
            paths.front().Segments.clear();
            MCJumpRing::Outline(inputs.Jumps, work.Jump, work.JumpEdges);
            work.JumpDashes.resize(work.JumpEdges.size());

            for (size_t i = 0; i < work.JumpEdges.size(); i++)
            {
                MCJumpRing::Ease(work.JumpEdges[i], work.Jump);
                MCJumpRing::Dashes(work.JumpEdges[i], work.Jump, work.JumpDashes[i], paths.front().Segments);
            }

            return;
        }

        paths.resize(inputs.Rings.size());

        for (size_t ring = 0; ring < inputs.Rings.size(); ring++)
        {
            paths[ring].Color = MCRangeRings::ColorOf(inputs.Rings[ring].Band);
            RingSegments(inputs, ring, work, paths[ring].Segments);
        }
    }

    /// <summary>Into <paramref name="rings"/>, the weapons' rings of <paramref name="iface"/>'s selection.</summary>
    void GatherRings(const MCTacticalInterface& iface, std::vector<MCGroundRing>& rings)
    {
        rings.clear();

        for (const std::shared_ptr<MCMover>& mover : iface.CommandParser->SubjectMovers())
        {
            if (mover->IsDestroyed() != 0)
            {
                continue;
            }

            for (const MCRing& ring : MCRangeRings::RingsOf(*mover))
            {
                rings.push_back(MCGroundRing{.Centre = mover->Position, .Band = ring.Band, .Radius = ring.Radius});
            }
        }
    }

    /// <summary>
    /// Into <paramref name="jumps"/>, what a click now checks the jump of <paramref name="iface"/>'s selection against;
    /// none when one of them can't jump.
    /// </summary>
    void GatherJumps(const MCTacticalInterface& iface, std::vector<MCJumpReach>& jumps)
    {
        iface.SelectionJumps(iface.ForcingOrder, jumps);

        if (!std::ranges::all_of(jumps, [](const MCJumpReach& jump) { return jump.Range > 0.0f; }))
        {
            jumps.clear();
        }
    }

    /// <summary>
    /// Into <paramref name="inputs"/>, what the selection's rings for <paramref name="camera"/> are worked out from now
    /// (its rings' and jumps' buffers kept); false when the interface has no command parser.
    /// </summary>
    bool GatherInputs(MCRingKind kind, const MCCamera& camera, MCRingInputs& inputs)
    {
        const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();

        if (iface == nullptr || iface->CommandParser == nullptr)
        {
            return false;
        }

        if (kind == MCRingKind::Jump)
        {
            GatherJumps(*iface, inputs.Jumps);
        }
        else
        {
            GatherRings(*iface, inputs.Rings);
        }

        const MCOptionalRef<const MCScenarioMap> map = LoadedGameMap();
        // The jump ring's lines are the same at every zoom.
        inputs.Scale = kind == MCRingKind::Jump ? 0.0f : std::max(MCOverlay.ScaleX, MCOverlay.ScaleY);
        inputs.CosAngle = camera.CosAngle;
        inputs.SinAngle = camera.SinAngle;
        inputs.ProjectionCos = MCTerrain::ProjectionCos;
        inputs.ProjectionSin = MCTerrain::ProjectionSin;
        inputs.TopLeft2d = MCTerrain::MapTopLeft2d100;
        inputs.TopLeft3d = MCTerrain::MapTopLeft3d100;
        inputs.Map = map.has_value() ? &map->get() : nullptr;
        inputs.Tiles = map.has_value() ? map->get().Map.data() : nullptr;
        return true;
    }

    /// <summary>
    /// The selection's rings' lines for <paramref name="camera"/> now: the ones worked out before while nothing they
    /// come from has changed, else worked out again; none when the interface has no command parser.
    /// </summary>
    std::shared_ptr<const MCRingPaths> CurrentPaths(MCRingKind kind, const MCCamera& camera)
    {
        MCRingCache& cache = Cache(kind);

        if (!GatherInputs(kind, camera, cache.Now))
        {
            return nullptr;
        }

        if (!cache.Valid || cache.Paths == nullptr || !SameInputs(cache.Now, cache.Inputs))
        {
            std::swap(cache.Inputs, cache.Now);

            // Last frame's element gone (the draw list is emptied each frame): its buffers are worked out again.
            if (cache.Paths == nullptr || cache.Paths.use_count() > 1)
            {
                cache.Paths = std::make_shared<MCRingPaths>();
            }

            RingPaths(kind, cache.Inputs, cache.Work, *cache.Paths);
            cache.Valid = true;
            cache.Rebuilds++;
        }

        return cache.Paths;
    }

    /// <summary>The lines of <paramref name="paths"/> on <paramref name="camera"/>'s picture, ring by ring.</summary>
    std::vector<MCRangeRings::MCRingLine> PlacedLines(const MCRingPaths& paths, const MCCamera& camera)
    {
        const MCVector2D half(camera.HalfWidth, camera.HalfHeight);
        std::vector<MCRangeRings::MCRingLine> lines;

        for (const MCRingPath& path : paths)
        {
            for (const MCRingSegment& segment : path.Segments)
            {
                lines.push_back(MCRangeRings::MCRingLine{.Color = path.Color,
                                                         .From = OnPicture(segment.From, camera.ScreenUL, half),
                                                         .To = OnPicture(segment.To, camera.ScreenUL, half)});
            }
        }

        return lines;
    }

    /// <summary>Adds the rings of <paramref name="kind"/> to the draw list for <paramref name="camera"/> when they show.</summary>
    void DrawRings(MCRingKind kind, const MCCamera& camera)
    {
        if (!MCRangeRings::Shown(kind))
        {
            // Shown again, they're worked out afresh.
            Cache(kind).Valid = false;
            Cache(kind).Work.JumpDashes.clear();
            return;
        }

        // The main view's camera only (the world's units place themselves by it).
        if (&camera != Eye().get())
        {
            return;
        }

        const std::shared_ptr<const MCRingPaths> paths = CurrentPaths(kind, camera);

        if (paths == nullptr || paths->empty())
        {
            return;
        }

        MCElementBuffer& elements = ElementList();
        elements.OpenGroup(RingDepth, false);

        if (std::ranges::any_of(*paths, [](const MCRingPath& path) { return !path.Segments.empty(); }))
        {
            const float scale = std::max(MCOverlay.ScaleX, MCOverlay.ScaleY);
            elements.Add(elements.Make<MCRingElement>(kind, paths, camera.ScreenUL,
                                                      MCVector2D(camera.HalfWidth, camera.HalfHeight),
                                                      scale > 0.0f ? scale : 1.0f));
        }
    }
}

auto MCRangeRings::RingsOf(MCMover& mover) -> std::vector<MCRing>
{
    std::array<float, RingBands.size()> farthest{};

    for (int32_t i = mover.NumOther; i < mover.NumOther + mover.NumWeapons; i++)
    {
        const MCInventoryItem& item = mover.Inventory[static_cast<size_t>(i)];

        if (item.Disabled != 0 || mover.GetWeaponShots(i) <= 0)
        {
            continue;
        }

        const std::optional<MCFitList> band = MCMechBay::FitListOf(item.MasterID);
        const auto at = band.has_value() ? std::ranges::find(RingBands, *band) : RingBands.end();

        if (at == RingBands.end())
        {
            continue;
        }

        float& reach = farthest[static_cast<size_t>(std::distance(RingBands.begin(), at))];
        reach = std::max(reach, MasterComponentList[item.MasterID].WeaponRange[LongRangeIndex]);
    }

    std::vector<MCRing> rings;

    // A mission without its scale (a fan mission's zero) draws none rather than rings without end.
    if (!(MetersPerWorldUnit > 0.0f))
    {
        return rings;
    }

    for (size_t band = 0; band < RingBands.size(); band++)
    {
        if (farthest[band] > 0.0f)
        {
            // Port fix: a weapon's ranges are metres (MCGameObject::DistanceFrom measures a target in them), drawn in
            // world units: 0.2 to 0.3 metres each, so the rings were a third to a fifth of the weapons' reach.
            rings.push_back(MCRing{.Band = RingBands[band], .Radius = farthest[band] / MetersPerWorldUnit});
        }
    }

    return rings;
}

auto MCRangeRings::ColorOf(MCFitList band) -> uint8_t
{
    switch (band)
    {
        case MCFitList::ShortRange:
            return ShortColor;
        case MCFitList::MediumRange:
            return MediumColor;
        case MCFitList::LongRange:
            return LongColor;
        case MCFitList::Equipment:
            break;
    }

    FatalMsg(std::format("MCRangeRings::ColorOf: band {} has no ring", static_cast<int32_t>(band)));
}

auto MCRangeRings::JumpRingColor() -> uint8_t
{
    return JumpColor;
}

auto MCRangeRings::Shown(MCRingKind kind) -> bool
{
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();

    if (iface == nullptr)
    {
        return false;
    }

    if (kind == MCRingKind::Jump)
    {
        return GJumpRing != 0 && iface->CurrentMode() == MCInterfaceMode::Jump;
    }

    // The keys go to a text line (the chat's, opened with V still down): V's key-up won't reach the interface.
    if (HasGuiSystem() && GuiSystem().TextObject() != nullptr)
    {
        iface->RangeRingsHeld = false;
    }

    return GRangeRings == RangeRingsToggle ? iface->RangeRingsOn
                                           : GRangeRings != RangeRingsOff && iface->RangeRingsHeld;
}

auto MCRangeRings::Draw(const MCCamera& camera) -> void
{
    for (const MCRingKind kind : RingKinds)
    {
        DrawRings(kind, camera);
    }
}

auto MCRangeRings::Lines(const MCCamera& camera, bool cached, MCRingKind kind) -> std::vector<MCRingLine>
{
    if (cached)
    {
        const std::shared_ptr<const MCRingPaths> paths = CurrentPaths(kind, camera);
        return paths == nullptr ? std::vector<MCRingLine>{} : PlacedLines(*paths, camera);
    }

    MCRingInputs inputs;

    if (!GatherInputs(kind, camera, inputs))
    {
        return {};
    }

    MCRingWork work;
    MCRingPaths paths;
    RingPaths(kind, inputs, work, paths);
    return PlacedLines(paths, camera);
}

auto MCRangeRings::Rebuilds(MCRingKind kind) -> uint64_t
{
    return Cache(kind).Rebuilds;
}
