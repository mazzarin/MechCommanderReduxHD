#include "stdafx.h"
#include "iface/MCRangeRings.h"
#include "camera/MCCamera.h"
#include "camera/MCViewWindow.h"
#include "engine/MCElement.h"
#include "engine/MCElementBuffer.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCCommandParser.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFatal.h"
#include "logistics/MCMechBay.h"
#include "object/MCMasterComponent.h"
#include "object/MCMover.h"
#include "sprite/MCSceneLights.h"
#include "terrain/MCTerrain.h"
#include "vfx/MCVfxFunctions.h"

int GRangeRings = 0;

namespace
{
    using MCMechBay::MCFitList;
    using MCRangeRings::MCRing;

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
    /// The rings' group in the draw list: after the ground's (the terrain, the craters, buildings' tiles, the terrain's
    /// overlays and the shadows, MCSceneLights::ShadowDepth), before every object's (their screen heights, or less), so
    /// a ring lies on the ground under every unit and object, the markers and the interface.
    /// </summary>
    constexpr int32_t RingDepth = MCSceneLights::ShadowDepth - 1000000;

    /// <summary>About how far apart a ring's points are on the screen (pixels), and its fewest and most points.</summary>
    constexpr float PointSpacing = 6.0f;
    constexpr int32_t FewestPoints = 24;
    constexpr int32_t MostPoints = 192;

    /// <summary>
    /// A ring's width on the screen (pixels) where the GPU draws lines at the screen's resolution (HD art); the CPU's,
    /// and the GPU's without HD art, are a pixel of the world's picture.
    /// </summary>
    constexpr float RingScreenWidth = 1.0f;

    /// <summary>Halvings of a ring's step that find where it crosses another's edge.</summary>
    constexpr int32_t EdgeHalvings = 6;

    /// <summary>A ring of one of the selected units, on the ground round it.</summary>
    struct MCGroundRing
    {
        MCVector3D Centre;
        MCFitList Band{};
        float Radius = 0.0f;
    };

    /// <summary>A line from one point to the next on the world's picture.</summary>
    struct MCRingSegment
    {
        MCVector2D From;
        MCVector2D To;
    };

    /// <summary>Rings' lines on the world's picture, in one colour.</summary>
    class MCRingElement : public MCElement
    {
    public:
        MCRingElement(std::vector<MCRingSegment> segments, uint8_t color, float width)
            : MCElement(RingDepth), _Segments(std::move(segments)), _Color(color), _Width(width)
        {
        }

        void Draw() override
        {
            for (const MCRingSegment& segment : _Segments)
            {
                const auto x0 = static_cast<int32_t>(std::lround(segment.From.X));
                const auto y0 = static_cast<int32_t>(std::lround(segment.From.Y));
                const auto x1 = static_cast<int32_t>(std::lround(segment.To.X));
                const auto y1 = static_cast<int32_t>(std::lround(segment.To.Y));

                // Points closer than a pixel: the next line carries on from this one.
                if (x0 != x1 || y0 != y1)
                {
                    VfxLineDrawWide(*GlobalPane, x0, y0, x1, y1, _Color, _Width);
                }
            }
        }

    private:
        std::vector<MCRingSegment> _Segments;
        uint8_t _Color = 0;
        float _Width = 1.0f;
    };

    /// <summary>The point <paramref name="angle"/> round <paramref name="ring"/>, on its edge (at no height).</summary>
    MCVector3D EdgePoint(const MCGroundRing& ring, float angle)
    {
        return {ring.Centre.X + ring.Radius * std::cos(angle), ring.Centre.Y + ring.Radius * std::sin(angle), 0.0f};
    }

    /// <summary>
    /// <paramref name="camera"/>'s picture of <paramref name="ring"/>'s edge point <paramref name="angle"/>, on the
    /// ground.
    /// </summary>
    MCVector2D GroundEdgePoint(const MCCamera& camera, const MCGroundRing& ring, float angle)
    {
        MCVector3D point = EdgePoint(ring, angle);
        point.Z = MCTerrain::GetTerrainElevation(point);
        return camera.Project(point);
    }

    /// <summary>
    /// Whether <paramref name="point"/> is inside another of <paramref name="rings"/> than <paramref name="self"/>'s,
    /// of its band: there the band's outline is that ring's, not this one's.
    /// </summary>
    bool InsideAnother(std::span<const MCGroundRing> rings, size_t self, const MCVector3D& point)
    {
        for (size_t other = 0; other < rings.size(); other++)
        {
            const MCGroundRing& ring = rings[other];
            const float dx = point.X - ring.Centre.X;
            const float dy = point.Y - ring.Centre.Y;

            if (other != self && ring.Band == rings[self].Band && dx * dx + dy * dy < ring.Radius * ring.Radius)
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>
    /// The lines of <paramref name="rings"/>' ring <paramref name="self"/> on <paramref name="camera"/>'s picture of
    /// the world, each point on the ground there, but where another ring of its band covers it: the selection's rings
    /// of a band drawn as the edge of their reach together. <paramref name="scale"/> is the screen's pixels per picture
    /// pixel.
    /// </summary>
    std::vector<MCRingSegment> RingSegments(const MCCamera& camera, std::span<const MCGroundRing> rings, size_t self,
                                            float scale)
    {
        const MCGroundRing& ring = rings[self];

        // On flat ground a circle is drawn as an ellipse radius * sqrt(2) * CosAngle across and * SinAngle down
        // (MCCamera's projection turns the world 45 degrees).
        const float across = ring.Radius * std::numbers::sqrt2_v<float> * camera.CosAngle;
        const float down = ring.Radius * std::numbers::sqrt2_v<float> * camera.SinAngle;
        const float length = 2.0f * std::numbers::pi_v<float> * std::max(across, down) * scale;
        const int32_t count =
            std::clamp(static_cast<int32_t>(std::ceil(length / PointSpacing)), FewestPoints, MostPoints);
        const float step = 2.0f * std::numbers::pi_v<float> / static_cast<float>(count);
        const auto outside = [&](float angle) { return !InsideAnother(rings, self, EdgePoint(ring, angle)); };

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

        // Each point's side, the last the first's (the ring closes).
        std::vector<bool> pointOutside(static_cast<size_t>(count) + 1);

        for (int32_t i = 0; i < count; i++)
        {
            pointOutside[static_cast<size_t>(i)] = outside(step * static_cast<float>(i));
        }

        pointOutside.back() = pointOutside.front();
        std::vector<MCRingSegment> segments;

        for (int32_t i = 0; i < count; i++)
        {
            float from = step * static_cast<float>(i);
            float to = step * static_cast<float>(i + 1);
            const bool fromOutside = pointOutside[static_cast<size_t>(i)];
            const bool toOutside = pointOutside[static_cast<size_t>(i) + 1];

            if (!fromOutside && !toOutside)
            {
                continue;
            }

            if (!toOutside)
            {
                to = crossing(from, to);
            }
            else if (!fromOutside)
            {
                from = crossing(to, from);
            }

            segments.push_back(MCRingSegment{GroundEdgePoint(camera, ring, from), GroundEdgePoint(camera, ring, to)});
        }

        return segments;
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

    for (size_t band = 0; band < RingBands.size(); band++)
    {
        if (farthest[band] > 0.0f)
        {
            rings.push_back(MCRing{.Band = RingBands[band], .Radius = farthest[band]});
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

auto MCRangeRings::Shown() -> bool
{
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();

    if (iface == nullptr)
    {
        return false;
    }

    // The keys go to a text line (the chat's, opened with V still down): V's key-up won't reach the interface.
    if (HasGuiSystem() && GuiSystem().TextObject() != nullptr)
    {
        iface->RangeRingsHeld = false;
    }

    return GRangeRings != 0 && iface->RangeRingsHeld;
}

auto MCRangeRings::Draw(const MCCamera& camera) -> void
{
    // The main view's camera only (the world's units place themselves by it).
    if (!Shown() || &camera != Eye().get())
    {
        return;
    }

    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();

    if (iface->CommandParser == nullptr)
    {
        return;
    }

    const float scale = std::max(MCOverlay.ScaleX, MCOverlay.ScaleY);
    const float width = scale > 0.0f ? RingScreenWidth / scale : RingScreenWidth;
    std::vector<MCGroundRing> rings;

    for (const std::shared_ptr<MCMover>& mover : iface->CommandParser->SubjectMovers())
    {
        if (mover->IsDestroyed() != 0)
        {
            continue;
        }

        for (const MCRing& ring : RingsOf(*mover))
        {
            rings.push_back(MCGroundRing{.Centre = mover->Position, .Band = ring.Band, .Radius = ring.Radius});
        }
    }

    if (rings.empty())
    {
        return;
    }

    MCElementBuffer& elements = ElementList();
    elements.OpenGroup(RingDepth, false);

    for (size_t ring = 0; ring < rings.size(); ring++)
    {
        if (std::vector<MCRingSegment> segments = RingSegments(camera, rings, ring, scale); !segments.empty())
        {
            elements.Add(elements.Make<MCRingElement>(std::move(segments), ColorOf(rings[ring].Band), width));
        }
    }
}
