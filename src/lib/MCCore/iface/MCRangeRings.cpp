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
    /// The palette's colours nearest the payload screen's bands (res/ui/tokens.rcss's --c-short-dot #63cf75,
    /// --c-medium-dot #74abf2 and --c-long-dot #ee6f7c): the same in every mission's palette (hb and ghb), none of them
    /// the water's cycling colours or a translucent one.
    /// </summary>
    constexpr uint8_t ShortColor = 0xe1;  // #70dc70
    constexpr uint8_t MediumColor = 0xe3; // #7cd4ec
    constexpr uint8_t LongColor = 0xae;   // #fc8080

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

    /// <summary>A ring: the closed line through its points on the world's picture, in one colour.</summary>
    class MCRingElement : public MCElement
    {
    public:
        MCRingElement(std::vector<MCVector2D> points, uint8_t color, float width)
            : MCElement(RingDepth), _Points(std::move(points)), _Color(color), _Width(width)
        {
        }

        void Draw() override
        {
            for (size_t i = 0; i < _Points.size(); i++)
            {
                const MCVector2D& from = _Points[i];
                const MCVector2D& to = _Points[(i + 1) % _Points.size()];
                const auto x0 = static_cast<int32_t>(std::lround(from.X));
                const auto y0 = static_cast<int32_t>(std::lround(from.Y));
                const auto x1 = static_cast<int32_t>(std::lround(to.X));
                const auto y1 = static_cast<int32_t>(std::lround(to.Y));

                // Points closer than a pixel: the next one carries on from this one.
                if (x0 != x1 || y0 != y1)
                {
                    VfxLineDrawWide(*GlobalPane, x0, y0, x1, y1, _Color, _Width);
                }
            }
        }

    private:
        std::vector<MCVector2D> _Points;
        uint8_t _Color = 0;
        float _Width = 1.0f;
    };

    /// <summary>
    /// A ring <paramref name="radius"/> round <paramref name="centre"/> on <paramref name="camera"/>'s picture of the
    /// world, each point on the ground there; <paramref name="scale"/> is the screen's pixels per picture pixel.
    /// </summary>
    std::vector<MCVector2D> RingPoints(const MCCamera& camera, const MCVector3D& centre, float radius, float scale)
    {
        // On flat ground a circle is drawn as an ellipse radius * sqrt(2) * CosAngle across and * SinAngle down
        // (MCCamera's projection turns the world 45 degrees).
        const float across = radius * std::numbers::sqrt2_v<float> * camera.CosAngle;
        const float down = radius * std::numbers::sqrt2_v<float> * camera.SinAngle;
        const float length = 2.0f * std::numbers::pi_v<float> * std::max(across, down) * scale;
        const int32_t count =
            std::clamp(static_cast<int32_t>(std::ceil(length / PointSpacing)), FewestPoints, MostPoints);
        std::vector<MCVector2D> points;
        points.reserve(static_cast<size_t>(count));

        for (int32_t i = 0; i < count; i++)
        {
            const float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(count);
            MCVector3D point(centre.X + radius * std::cos(angle), centre.Y + radius * std::sin(angle), 0.0f);
            point.Z = MCTerrain::GetTerrainElevation(point);
            points.push_back(camera.Project(point));
        }

        return points;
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
    MCElementBuffer& elements = ElementList();
    bool opened = false;

    for (const std::shared_ptr<MCMover>& mover : iface->CommandParser->SubjectMovers())
    {
        if (mover->IsDestroyed() != 0)
        {
            continue;
        }

        for (const MCRing& ring : RingsOf(*mover))
        {
            if (!opened)
            {
                elements.OpenGroup(RingDepth, false);
                opened = true;
            }

            elements.Add(elements.Make<MCRingElement>(RingPoints(camera, mover->Position, ring.Radius, scale),
                                                      ColorOf(ring.Band), width));
        }
    }
}
