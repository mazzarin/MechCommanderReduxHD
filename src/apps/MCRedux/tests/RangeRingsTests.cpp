#include "stdafx.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "camera/MCCamera.h"
#include "camera/MCViewWindow.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCCommandParser.h"
#include "iface/MCKeyBindings.h"
#include "iface/MCRangeRings.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFitIniFile.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCSettingsModel.h"
#include "main/MCMissionGlobals.h"
#include "main/MCHdSettings.h"
#include "object/MCBattleMech.h"
#include "object/MCMasterComponent.h"
#include "object/MCObjectSystem.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"
#include "platform/MCRenderer.h"
#include "terrain/MCTerrain.h"

// Port-only (Redux HD): range rings (iface/MCRangeRings.h). V, held or pressed, shows each selected unit's weapons' reach
// on the ground, a ring for each of the payload screen's range bands it has a working weapon in.

namespace
{
    using MCMechBay::MCFitList;
    using MCRangeRings::MCRing;

    /// <summary>RANGE RINGS' default key: V, a scan code no other command has in either key set.</summary>
    constexpr uint32_t RingsKey = 0x2f;

    /// <summary>The PREFS key of their option.</summary>
    constexpr std::string_view RingsPrefsKey = "RangeRings";

    /// <summary>A weapon's long range, the last of its four.</summary>
    constexpr size_t LongRange = 3;

    /// <summary>
    /// <paramref name="mover"/>'s rings worked out from its weapons as the payload screen lists them: each list's
    /// farthest long range (a weapon that can't fire left out) in world units, short first.
    /// </summary>
    std::vector<MCRing> PayloadRings(MCMover& mover)
    {
        std::map<MCFitList, float> farthest;

        for (int32_t i = mover.NumOther; i < mover.NumOther + mover.NumWeapons; i++)
        {
            const MCInventoryItem& item = mover.Inventory[static_cast<size_t>(i)];
            const std::optional<MCFitList> list = MCMechBay::FitListOf(item.MasterID);

            if (item.Disabled == 0 && mover.GetWeaponShots(i) > 0 && list.has_value() && *list != MCFitList::Equipment)
            {
                farthest[*list] = std::max(farthest[*list], MasterComponentList[item.MasterID].WeaponRange[LongRange]);
            }
        }

        std::vector<MCRing> rings;

        for (const auto& [list, radius] : farthest)
        {
            rings.push_back(MCRing{.Band = list, .Radius = radius / MetersPerWorldUnit});
        }

        return rings;
    }

    /// <summary>
    /// Whether the ground's <paramref name="point"/> shows <paramref name="color"/> on the main view's picture of the
    /// world (its pixel or one next to it).
    /// </summary>
    bool PointShowing(MCVector3D point, uint8_t color)
    {
        const std::shared_ptr<MCViewWindow> view = Eye()->View();
        REQUIRE(view != nullptr);
        const std::span<const uint8_t> world = view->WorldWindow->Bytes();
        const int32_t width = view->WorldWidth();
        const int32_t height = view->WorldHeight();
        point.Z = MCTerrain::GetTerrainElevation(point);
        const MCVector2D at = Eye()->Project(point);
        const auto x = static_cast<int32_t>(std::lround(at.X));
        const auto y = static_cast<int32_t>(std::lround(at.Y));

        for (int32_t dy = -1; dy <= 1; dy++)
        {
            for (int32_t dx = -1; dx <= 1; dx++)
            {
                const int32_t px = x + dx;
                const int32_t py = y + dy;

                if (px >= 0 && px < width && py >= 0 && py < height &&
                    world[static_cast<size_t>(py) * static_cast<size_t>(width) + static_cast<size_t>(px)] == color)
                {
                    return true;
                }
            }
        }

        return false;
    }

    /// <summary>
    /// The ground's point <paramref name="angle"/> round <paramref name="centre"/>, <paramref name="radius"/> away.
    /// </summary>
    MCVector3D RoundPoint(const MCVector3D& centre, float radius, float angle)
    {
        return {centre.X + radius * std::cos(angle), centre.Y + radius * std::sin(angle), 0.0f};
    }

    /// <summary>The angle of sample <paramref name="sample"/> of <paramref name="samples"/> round a ring.</summary>
    float SampleAngle(int32_t sample, int32_t samples)
    {
        return 2.0f * std::numbers::pi_v<float> * static_cast<float>(sample) / static_cast<float>(samples);
    }

    /// <summary>
    /// How many of <paramref name="samples"/> points round <paramref name="centre"/>, <paramref name="radius"/> away on
    /// the ground, show <paramref name="color"/> on the main view's picture of the world.
    /// </summary>
    int32_t RingPointsShowing(const MCVector3D& centre, float radius, uint8_t color, int32_t samples)
    {
        int32_t showing = 0;

        for (int32_t sample = 0; sample < samples; sample++)
        {
            showing += PointShowing(RoundPoint(centre, radius, SampleAngle(sample, samples)), color) ? 1 : 0;
        }

        return showing;
    }

    /// <summary>
    /// How thick the line in <paramref name="color"/> is at <paramref name="x"/>, <paramref name="y"/> of the window's
    /// picture <paramref name="window"/> (its pixels, across or down, whichever is less); none where it isn't within
    /// <paramref name="near"/> pixels.
    /// </summary>
    std::optional<int32_t> LineThickness(const MCDisplay::MCShownScreen& window, int32_t x, int32_t y, SDL_Color color,
                                         int32_t near)
    {
        constexpr int32_t Most = 16;
        const auto is = [&](int32_t atX, int32_t atY)
        {
            if (atX < 0 || atX >= window.Width || atY < 0 || atY >= window.Height)
            {
                return false;
            }

            const SDL_Color& shown =
                window.Pixels[static_cast<size_t>(atY) * static_cast<size_t>(window.Width) + static_cast<size_t>(atX)];
            return shown.r == color.r && shown.g == color.g && shown.b == color.b;
        };

        // From a pixel of the line, how far it goes each way.
        const auto through = [&](int32_t fromX, int32_t fromY, int32_t stepX, int32_t stepY)
        {
            int32_t length = 1;

            for (const int32_t way : {-1, 1})
            {
                for (int32_t step = 1; step < Most && is(fromX + way * step * stepX, fromY + way * step * stepY);
                     step++)
                {
                    length++;
                }
            }

            return length;
        };

        for (int32_t dy = -near; dy <= near; dy++)
        {
            for (int32_t dx = -near; dx <= near; dx++)
            {
                if (is(x + dx, y + dy))
                {
                    return std::min(through(x + dx, y + dy, 1, 0), through(x + dx, y + dy, 0, 1));
                }
            }
        }

        return std::nullopt;
    }
}

/// <summary>
/// RANGE RINGS is V in the original's keys and the LAPTOP set, no other command's key in either; CONTROLS lists it
/// among the attack commands and PREFS keeps it as RangeRings.
/// </summary>
TEST_CASE("range rings: V is their key, in the original's keys and the LAPTOP set alike")
{
    for (const MCKeyBindings::MCKeyTable* keys : {&MCKeyBindings::Defaults(), &MCKeyBindings::Laptop()})
    {
        CHECK_EQ((*keys)[static_cast<size_t>(MCKeyCommand::RangeRings)], RingsKey);
        CHECK_EQ(MCKeyBindings::FindCommand(*keys, RingsKey, MCKeyCommand::RangeRings), MCKeyCommand::Unused);
    }

    CHECK_EQ(MCKeyBindings::KeyName(RingsKey), "V");
    CHECK_EQ(MCKeyBindings::CommandId(MCKeyCommand::RangeRings), "RangeRings");
    CHECK_EQ(MCKeyBindings::CommandLabel(MCKeyCommand::RangeRings), "RANGE RINGS");
}

/// <summary>
/// PREFS "RangeRings" is off in the original's game and held in the personal build, with HD or without (NeedsNoHd), not
/// a gameplay setting; DISPLAY's RANGE RINGS row sets it (off, held or toggled), its line saying the key's use, and
/// ORIGINAL (HD's) leaves it.
/// </summary>
TEST_CASE("range rings: the option is off by default, held in the personal build with HD or without, and DISPLAY's row "
          "sets it")
{
    const MCHdSettings::MCSetting& setting = MCHdSettings::Find(RingsPrefsKey);
    CHECK(&setting.Value.get() == &GRangeRings);
    CHECK_EQ(setting.Original, RangeRingsOff);
    CHECK_EQ(setting.Personal, RangeRingsHold);
    CHECK_EQ(setting.Most, RangeRingsToggle);
    CHECK(setting.Boolean);
    CHECK(!setting.Gameplay);
    CHECK(setting.NeedsNoHd);
    CHECK(!setting.Player);
    CHECK_EQ(MCHdSettings::Default(setting), 0);

    const MCOptionalRef<const MCSettingsModel::MCSetting> found = MCSettingsModel::Find("range-rings");
    REQUIRE(found.has_value());
    const MCSettingsModel::MCSetting& row = found->get();
    CHECK(row.Section == MCSettingsModel::MCSection::Display);
    CHECK_EQ(row.Name, "Range rings");
    CHECK(!row.UseOriginal);
    const std::vector<std::string> choices = {"Off", "Hold", "Toggle"};
    CHECK(row.Choices() == choices);
    REQUIRE(row.Line);

    const int kept = GRangeRings;
    row.Set(RangeRingsHold);
    CHECK_EQ(GRangeRings, RangeRingsHold);
    CHECK_EQ(row.Get(), RangeRingsHold);
    CHECK_EQ(row.Line(), "Hold V in a mission.");
    row.Set(RangeRingsToggle);
    CHECK_EQ(GRangeRings, RangeRingsToggle);
    CHECK_EQ(row.Get(), RangeRingsToggle);
    CHECK_EQ(row.Line(), "Press V in a mission to show or hide them.");
    row.UseDefault();
    CHECK_EQ(GRangeRings, RangeRingsOff);
    GRangeRings = kept;
}

/// <summary>
/// PREFS keeps off, held and toggled, and a build before TOGGLE, whose RangeRings was a boolean, reads either of the last
/// two as on; what such a build wrote (FALSE, TRUE) reads as off and held.
/// </summary>
TEST_CASE("range rings: PREFS keeps off, held and toggled, an older build reading any but off as on")
{
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "mc_range_rings_prefs.cfg";
    const std::vector<int32_t> kept = MCHdSettings::Now();
    const auto write = [&path](const std::function<void(MCFitIniFile&)>& settings)
    {
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Create(MCFileSystem::ToUtf8(path)), 0);
        prefs.WriteBlock("MechCommander");
        settings(prefs);
        // The last line is never read (OB-136).
        prefs.WriteIdLong("PrefsVersion", 0);
        prefs.WriteText("\r\n");
    };

    const auto read = [&path](const std::function<void(MCFitIniFile&)>& settings)
    {
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Open(MCFileSystem::ToUtf8(path)), 0);
        REQUIRE_EQ(prefs.SeekBlock("MechCommander"), 0);
        settings(prefs);
    };

    for (const int value : {RangeRingsOff, RangeRingsHold, RangeRingsToggle})
    {
        MCTest::Scope scope(std::format("RangeRings {}", value));
        GRangeRings = value;
        write([](MCFitIniFile& prefs) { MCHdSettings::Write(prefs); });
        GRangeRings = value == RangeRingsOff ? RangeRingsToggle : RangeRingsOff;
        read([](MCFitIniFile& prefs) { MCHdSettings::Read(prefs); });
        CHECK_EQ(GRangeRings, value);
        // An older build's read; the original's default isn't written.
        read(
            [&](MCFitIniFile& prefs)
            {
                const MCFitResult<bool> older = prefs.Read<bool>(RingsPrefsKey);
                CHECK_EQ(older.has_value(), value != RangeRingsOff);
                CHECK_EQ(older.value_or(false), value != RangeRingsOff);
            });
    }

    for (const bool on : {false, true})
    {
        write([on](MCFitIniFile& prefs) { prefs.WriteIdBoolean(RingsPrefsKey, on); });
        read([](MCFitIniFile& prefs) { MCHdSettings::Read(prefs); });
        CHECK_EQ(GRangeRings, on ? RangeRingsHold : RangeRingsOff);
    }

    MCHdSettings::Restore(kept);
    std::filesystem::remove(path);
}

/// <summary>
/// Mission 1 on the CPU: the lead mech's rings are its payload lists' farthest long ranges, each band's in its colour
/// (a weapon disabled or out of shots leaves its band's ring when it was the band's only one). Held V draws them round
/// the selected lead at those radii on the ground, and with a teammate selected too, its ring and the teammate's of a
/// band as one outline; V let go (shift held by then), the option off, or a text line taking V's key-up, none. With
/// --shots, the view without and with the rings.
/// </summary>
TEST_CASE_ISOLATED("range rings: held V draws the selected mech's rings at its weapons' long ranges")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCRenderer::RequestGpuDrawing(MCGpuDrawing::Off);
    REQUIRE(MCTestGame::StartMission(1));
    REQUIRE(MCRenderer::GpuDrawing() == MCGpuDrawing::Off);
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface != nullptr);
    const auto lead = std::dynamic_pointer_cast<MCBattleMech>(GetMoverFromPartId(MCMover::FirstPartId));
    REQUIRE(lead != nullptr);

    // Its rings: the payload screen's lists' reach, short first, each band's colour the command palette's S, M or L.
    const std::vector<MCRing> rings = MCRangeRings::RingsOf(*lead);
    REQUIRE(!rings.empty());
    CHECK(rings == PayloadRings(*lead));
    CHECK(std::ranges::is_sorted(rings, {}, &MCRing::Band));

    // Its Commando's weapons are all in the short list, the farthest of them reaching 75 metres: its ring's edge is
    // that far from it as the game measures a target (MCGameObject::DistanceFrom), not 75 world units.
    constexpr float LeadReachMeters = 75.0f;
    constexpr double MeasureSlack = 0.01;
    const std::vector<MCRing> leads = {
        MCRing{.Band = MCFitList::ShortRange, .Radius = LeadReachMeters / MetersPerWorldUnit}};
    CHECK(rings == leads);
    MCVector3D edge = RoundPoint(lead->Position, rings.front().Radius, 0.0f);
    CHECK(std::abs(lead->DistanceFrom(edge) - LeadReachMeters) < MeasureSlack);

    // Every unit's on the map, both sides: some in two bands or more.
    size_t mostRings = 0;

    for (int32_t part = MCMover::FirstPartId; part < MCMover::EndPartId; part++)
    {
        if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(part); mover != nullptr)
        {
            const std::vector<MCRing> its = MCRangeRings::RingsOf(*mover);
            CHECK(its == PayloadRings(*mover));
            CHECK(std::ranges::is_sorted(its, {}, &MCRing::Band));
            mostRings = std::max(mostRings, its.size());
        }
    }

    CHECK(mostRings >= 2);

    CHECK_EQ(MCRangeRings::ColorOf(MCFitList::ShortRange), uint8_t{0xe2});
    CHECK_EQ(MCRangeRings::ColorOf(MCFitList::MediumRange), uint8_t{0xe5});
    CHECK_EQ(MCRangeRings::ColorOf(MCFitList::LongRange), uint8_t{0xee});

    // A band's weapons all disabled: its ring goes; they work again, it's back.
    {
        const MCFitList band = rings.front().Band;
        std::vector<size_t> disabled;

        for (int32_t i = lead->NumOther; i < lead->NumOther + lead->NumWeapons; i++)
        {
            MCInventoryItem& item = lead->Inventory[static_cast<size_t>(i)];

            if (MCMechBay::FitListOf(item.MasterID) == band && item.Disabled == 0)
            {
                item.Disabled = 1;
                disabled.push_back(static_cast<size_t>(i));
            }
        }

        const std::vector<MCRing> without = MCRangeRings::RingsOf(*lead);
        CHECK(std::ranges::none_of(without, [band](const MCRing& ring) { return ring.Band == band; }));
        CHECK_EQ(without.size(), rings.size() - 1);

        for (const size_t i : disabled)
        {
            lead->Inventory[i].Disabled = 0;
        }

        CHECK(MCRangeRings::RingsOf(*lead) == rings);
    }

    // Out of ammo: its short ring is its energy weapons' farthest reach, or gone without any; ammo back, as it was.
    {
        std::vector<std::pair<size_t, int32_t>> emptied;
        float energyReach = 0.0f;

        for (int32_t i = lead->NumOther; i < lead->NumOther + lead->NumWeapons; i++)
        {
            const MCInventoryItem& item = lead->Inventory[static_cast<size_t>(i)];
            const MCMasterComponent& weapon = MasterComponentList[item.MasterID];

            if (weapon.MissileType == 0)
            {
                energyReach = std::max(energyReach, weapon.WeaponRange[LongRange]);
            }
            else
            {
                const auto ammo = static_cast<size_t>(item.AmmoIndex);
                emptied.emplace_back(ammo, lead->AmmoTypeTotal[ammo].CurAmount);
                lead->AmmoTypeTotal[ammo].CurAmount = 0;
            }
        }

        REQUIRE(!emptied.empty());
        const std::vector<MCRing> outOfAmmo = MCRangeRings::RingsOf(*lead);

        if (energyReach > 0.0f)
        {
            const std::vector<MCRing> energyOnly = {
                MCRing{.Band = MCFitList::ShortRange, .Radius = energyReach / MetersPerWorldUnit}};
            CHECK(outOfAmmo == energyOnly);
        }
        else
        {
            CHECK(outOfAmmo.empty());
        }

        // Back in reverse, so a tally two weapons share gets its first amount, not the 0 the second saw.
        for (const auto& [ammo, amount] : std::views::reverse(emptied))
        {
            lead->AmmoTypeTotal[ammo].CurAmount = amount;
        }

        CHECK(MCRangeRings::RingsOf(*lead) == rings);
    }

    // The lead alone selected, the view on it.
    iface->ClearMechSelection();
    iface->SelectMech(lead->PartId);
    iface->CommandParser->AddSubject(lead->PartId);
    Eye()->ChangeTarget(lead, true);
    const float frame = 1.0f / 15.0f;
    GRangeRings = RangeRingsHold;
    // The furthest zoom: the rings, at their weapons' reach, whole on the world's picture.
    const float zoomWas = MCFixedZoomHeight;
    MCFixedZoomHeight = MCViewWindow::ZoomFurthest;

    for (int32_t settle = 0; settle < 4; settle++)
    {
        MCTestGame::RunFrame(frame);
    }

    constexpr int32_t Samples = 32;
    const auto showing = [&](const MCRing& ring)
    { return RingPointsShowing(lead->Position, ring.Radius, MCRangeRings::ColorOf(ring.Band), Samples); };

    // Not held: no ring.
    CHECK(!MCRangeRings::Shown());
    MCScreenInput::SaveShot("range_rings_off", MCScreenInput::ScreenHash());

    for (const MCRing& ring : rings)
    {
        CHECK(showing(ring) < Samples / 4);
    }

    // V held: each ring on the ground at its radius (trees and units stand over a few of its points).
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, true, SDL_KMOD_NONE);
    CHECK(iface->RangeRingsHeld);
    CHECK(MCRangeRings::Shown());
    MCTestGame::RunFrame(frame);
    MCScreenInput::SaveShot("range_rings_on", MCScreenInput::ScreenHash());

    for (const MCRing& ring : rings)
    {
        MCTest::Scope scope(std::format("band {}", static_cast<int32_t>(ring.Band)));
        CHECK(showing(ring) >= Samples * 3 / 4);
    }

    // A teammate selected too, its ring of the lead's band crossing the lead's: one outline, the edge of their reach
    // together (the lead's ring not drawn inside the teammate's, drawn outside it); the teammate let go, the whole
    // ring.
    {
        constexpr float Margin = 12.0f;
        constexpr int32_t EdgeSamples = Samples * 2;
        const MCRing& leadRing = rings.front();
        const uint8_t color = MCRangeRings::ColorOf(leadRing.Band);
        const auto apart = [&](const MCVector3D& point, const MCVector3D& from)
        { return std::hypot(point.X - from.X, point.Y - from.Y); };
        std::shared_ptr<MCMover> mate;
        float mateRadius = 0.0f;

        for (int32_t part = MCMover::FirstPartId + 1; part < MCMover::EndPartId && mate == nullptr; part++)
        {
            const std::shared_ptr<MCMover> mover = GetMoverFromPartId(part);

            if (mover == nullptr || mover->GetTeam() != lead->GetTeam() || mover->IsDestroyed() != 0)
            {
                continue;
            }

            const float between = apart(mover->Position, lead->Position);

            for (const MCRing& ring : MCRangeRings::RingsOf(*mover))
            {
                if (ring.Band == leadRing.Band && between > std::abs(ring.Radius - leadRing.Radius) + Margin &&
                    between < ring.Radius + leadRing.Radius - Margin)
                {
                    mate = mover;
                    mateRadius = ring.Radius;
                }
            }
        }

        REQUIRE(mate != nullptr);
        iface->SelectMech(mate->PartId);
        iface->CommandParser->AddSubject(mate->PartId);
        MCTestGame::RunFrame(frame);
        int32_t inside = 0;
        int32_t insideShowing = 0;
        int32_t outside = 0;
        int32_t outsideShowing = 0;

        for (int32_t sample = 0; sample < EdgeSamples; sample++)
        {
            const MCVector3D point = RoundPoint(lead->Position, leadRing.Radius, SampleAngle(sample, EdgeSamples));
            const float fromMate = apart(point, mate->Position);

            if (fromMate < mateRadius - Margin)
            {
                inside++;
                insideShowing += PointShowing(point, color) ? 1 : 0;
            }
            else if (fromMate > mateRadius + Margin)
            {
                outside++;
                outsideShowing += PointShowing(point, color) ? 1 : 0;
            }
        }

        REQUIRE(inside > 0);
        REQUIRE(outside > 0);
        CHECK(insideShowing <= inside / 4);
        CHECK(outsideShowing >= outside * 3 / 4);

        // The selection standing still, and the view scrolled: each frame draws the lines worked out before, the
        // same as worked out afresh.
        {
            constexpr float ScrollPixels = 6.0f;
            const uint64_t rebuilds = MCRangeRings::Rebuilds();
            MCTestGame::RunFrame(frame);
            Eye()->ScrollCamera(ScrollPixels, ScrollPixels);
            MCTestGame::RunFrame(frame);
            CHECK_EQ(MCRangeRings::Rebuilds(), rebuilds);
            Eye()->ScrollCamera(-ScrollPixels, -ScrollPixels);
            MCTestGame::RunFrame(frame);
            CHECK_EQ(MCRangeRings::Rebuilds(), rebuilds);

            // Out of a frame's draw the picture's scale is another: worked out once for it, then kept.
            const std::vector<MCRangeRings::MCRingLine> kept = MCRangeRings::Lines(*Eye(), true);
            const uint64_t keptRebuilds = MCRangeRings::Rebuilds();
            CHECK(!kept.empty());
            CHECK(MCRangeRings::Lines(*Eye(), true) == kept);
            CHECK_EQ(MCRangeRings::Rebuilds(), keptRebuilds);
            CHECK(MCRangeRings::Lines(*Eye(), false) == kept);
        }

        iface->ClearMechSelection();
        iface->SelectMech(lead->PartId);
        iface->CommandParser->AddSubject(lead->PartId);
        MCTestGame::RunFrame(frame);
        CHECK(showing(leadRing) >= Samples * 3 / 4);
    }

    // The option off: none, held or not.
    GRangeRings = RangeRingsOff;
    MCTestGame::RunFrame(frame);
    CHECK(!MCRangeRings::Shown());
    CHECK(showing(rings.front()) < Samples / 4);
    GRangeRings = RangeRingsHold;

    // V let go with shift down by then: gone.
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, false, SDL_KMOD_LSHIFT);
    CHECK(!iface->RangeRingsHeld);
    MCTestGame::RunFrame(frame);
    CHECK(showing(rings.front()) < Samples / 4);

    // Losing focus lets go of it too.
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, true, SDL_KMOD_NONE);
    CHECK(iface->RangeRingsHeld);
    iface->ReleaseHeldKeys();
    CHECK(!iface->RangeRingsHeld);

    // A text line opened with V down (the console here, as the chat's in a match) gets V's key-up: the rings go at
    // once, and stay gone once the line is closed.
    const bool debugWas = DebugOn;
    DebugOn = true;
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, true, SDL_KMOD_NONE);
    CHECK(MCRangeRings::Shown());
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(GuiSystem().TextObject() != nullptr);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, false, SDL_KMOD_NONE);
    MCTestGame::RunFrame(frame);
    CHECK(!MCRangeRings::Shown());
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    CHECK(GuiSystem().TextObject() == nullptr);
    MCTestGame::RunFrame(frame);
    CHECK(!iface->RangeRingsHeld);
    CHECK(showing(rings.front()) < Samples / 4);
    DebugOn = debugWas;
    MCFixedZoomHeight = zoomWas;
    MCInput::SetCapture();
    GRangeRings = RangeRingsOff;
}

/// <summary>
/// RANGE RINGS as TOGGLE, mission 1 on the CPU: a press of V shows the rings, its release and its repeats leave them, and
/// the next press hides them. They follow the selection. A text line opened, the window's focus lost and a menu over the
/// battle leave them on, where a held V lets go; the next mission's battle starts with them off.
/// </summary>
TEST_CASE_ISOLATED(
    "range rings: as TOGGLE, a press of V shows them until the next, through a text line and a loss of focus")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCRenderer::RequestGpuDrawing(MCGpuDrawing::Off);
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface != nullptr);
    const auto select = [&iface](int32_t partId)
    {
        iface->ClearMechSelection();
        iface->SelectMech(partId);
        iface->CommandParser->AddSubject(partId);
    };

    select(MCMover::FirstPartId);
    GRangeRings = RangeRingsToggle;
    CHECK(!MCRangeRings::Shown());

    // Pressed, held through its repeats, let go: they show from the press on.
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, true, SDL_KMOD_NONE);
    CHECK(MCRangeRings::Shown());

    for (int32_t repeat = 0; repeat < 3; repeat++)
    {
        MCScreenInput::SendKeyEvent(SDL_SCANCODE_V, true, SDL_KMOD_NONE, true);
        MCTestGame::RunFrame(1.0f / 15.0f);
        CHECK(MCRangeRings::Shown());
    }

    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, false, SDL_KMOD_NONE);
    CHECK(MCRangeRings::Shown());

    // They're the selection's: another 'Mech's once it's the one selected.
    const std::vector<MCRangeRings::MCRingLine> leads = MCRangeRings::Lines(*Eye(), true);
    CHECK(!leads.empty());
    select(MCMover::FirstPartId + 1);
    CHECK(MCRangeRings::Lines(*Eye(), true) != leads);
    CHECK(MCRangeRings::Shown());

    // A text line has the keys (the console here, as the chat's in a match): V typed there switches nothing.
    const bool debugWas = DebugOn;
    DebugOn = true;
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(GuiSystem().TextObject() != nullptr);
    CHECK(MCRangeRings::Shown());
    MCScreenInput::RealKey(SDL_SCANCODE_V);
    CHECK(MCRangeRings::Shown());
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    CHECK(GuiSystem().TextObject() == nullptr);
    CHECK(MCRangeRings::Shown());
    DebugOn = debugWas;

    // The window's focus lost, or a menu over the battle.
    iface->ReleaseHeldKeys();
    CHECK(MCRangeRings::Shown());

    // The next press hides them.
    MCScreenInput::RealKey(SDL_SCANCODE_V);
    CHECK(!MCRangeRings::Shown());

    // On again as the next mission's battle starts: off there.
    MCScreenInput::RealKey(SDL_SCANCODE_V);
    CHECK(MCRangeRings::Shown());
    iface->StartScenario();
    CHECK(!MCRangeRings::Shown());

    // OFF: a press shows nothing, and TOGGLE picked again starts off.
    GRangeRings = RangeRingsOff;
    MCScreenInput::RealKey(SDL_SCANCODE_V);
    CHECK(!MCRangeRings::Shown());
    GRangeRings = RangeRingsToggle;
    CHECK(!MCRangeRings::Shown());
    MCInput::SetCapture();
    GRangeRings = RangeRingsOff;
}

namespace
{
    /// <summary>
    /// In a 1080-line window without HD art, drawn as <paramref name="drawing"/> says: the selected 'Mech's ring at each
    /// zoom, at the original's interface size and the one AUTO picks for the window (twice that), about two of the window's
    /// pixels thick all round, however many of them a pixel of the world's picture takes. With --shots, the window at the
    /// furthest and the closest.
    /// </summary>
    void RingsShowThick(MCGpuDrawing drawing)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        constexpr int WindowWidth = 1920;
        constexpr int WindowHeight = 1080;
        constexpr float FrameSeconds = 1.0f / 15.0f;
        constexpr int32_t SettleFrames = 4;
        constexpr int32_t Samples = 64;
        // Lines of the world shown: the furthest zoom, twice the closest, a pixel to a pixel, the closest.
        constexpr auto Zooms =
            std::to_array<float>({MCViewWindow::ZoomFurthest, 1440.0f, 1080.0f, 720.0f, MCViewWindow::ZoomClosest});
        // On average: at some zooms a pixel of the world's picture is one of the window's here and two there.
        constexpr float Thinnest = 1.25f;
        constexpr float Thickest = 3.0f;
        // How far off a ring's worked out place its line may be drawn (pixels of the world's picture).
        constexpr float PlaceOff = 2.0f;

        MCTestGame::BootOptions.WindowWidth = WindowWidth;
        MCTestGame::BootOptions.WindowHeight = WindowHeight;
        MCTestGame::BootOptions.FixedZoomHeight = MCViewWindow::ZoomFurthest;
        MCRenderer::RequestGpuDrawing(drawing);
        REQUIRE(MCTestGame::StartMission(1));

        if (MCRenderer::GpuDrawing() != drawing)
        {
            std::cout << "  no GPU to draw with\n";
            return;
        }

        const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
        const auto lead = std::dynamic_pointer_cast<MCBattleMech>(GetMoverFromPartId(MCMover::FirstPartId));
        REQUIRE(lead != nullptr);
        iface->ClearMechSelection();
        iface->SelectMech(lead->PartId);
        iface->CommandParser->AddSubject(lead->PartId);
        Eye()->ChangeTarget(lead, true);
        GRangeRings = RangeRingsHold;
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, true, SDL_KMOD_NONE);
        const MCRing ring = MCRangeRings::RingsOf(*lead).front();
        const uint8_t color = MCRangeRings::ColorOf(ring.Band);

        for (const int size : {OriginalInterfaceSize, AutoInterfaceSize})
        {
            MCTest::Scope sizeScope(std::format("interface size {}", size == AutoInterfaceSize ? "AUTO" : "100%"));
            GInterfaceSize = size;

            for (const float zoom : Zooms)
            {
                MCTest::Scope scope(std::format("{} lines of the world", zoom));
                MCFixedZoomHeight = zoom;

                for (int32_t frame = 0; frame < SettleFrames; frame++)
                {
                    MCTestGame::RunFrame(FrameSeconds);
                }

                REQUIRE(MCRangeRings::Shown());
                const std::shared_ptr<MCViewWindow> view = MCMainView();
                const auto window = MCInput::Display()->ReadWindow();
                REQUIRE(window.has_value());
                std::array<SDL_Color, 256> colors{};
                MCInput::Display()->GetShownColors(colors);
                const float toWindow = static_cast<float>(window->Width) / static_cast<float>(ScreenWindow()->Width());
                const auto near = static_cast<int32_t>(std::ceil(PlaceOff * view->WorldScaleY() * toWindow));
                int32_t looked = 0;
                int32_t showing = 0;
                int32_t across = 0;

                for (int32_t sample = 0; sample < Samples; sample++)
                {
                    MCVector3D point = RoundPoint(lead->Position, ring.Radius, SampleAngle(sample, Samples));
                    point.Z = MCTerrain::GetTerrainElevation(point);
                    const MCVector2D at = view->WorldToScreen(Eye()->Project(point));

                    // Off the view, or under the interface.
                    if (ScreenWindow()->FindObject(static_cast<int32_t>(at.X), static_cast<int32_t>(at.Y)) != view)
                    {
                        continue;
                    }

                    looked++;

                    if (const std::optional<int32_t> thickness =
                            LineThickness(*window, static_cast<int32_t>(at.X * toWindow),
                                          static_cast<int32_t>(at.Y * toWindow), colors[color], near);
                        thickness.has_value())
                    {
                        showing++;
                        across += *thickness;
                    }
                }

                MCTest::Scope found(
                    std::format("{} of {} places on it show it, {} pixels thick in all", showing, looked, across));
                // Trees and units stand over some of it.
                CHECK(looked > 0);
                CHECK(showing * 10 >= looked * 9);
                CHECK(static_cast<float>(across) >= Thinnest * static_cast<float>(showing));
                CHECK(static_cast<float>(across) <= Thickest * static_cast<float>(showing));

                if (zoom == Zooms.front() || zoom == Zooms.back())
                {
                    MCScreenInput::SaveWindowShot(
                        std::format("rings_{}_{}_{}", drawing == MCGpuDrawing::Off ? "software" : "gpu", size, zoom));
                }
            }
        }

        MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, false, SDL_KMOD_NONE);
        GRangeRings = RangeRingsOff;
    }
}

/// <summary>
/// Without HD art a ring is about two pixels thick on the screen at every zoom. Red before: a pixel of the world's
/// picture, half a pixel of a 1080-line window at the furthest zoom, so half the ring was lost as the picture was drawn
/// smaller, and what was left was faint.
/// </summary>
TEST_CASE_ISOLATED(
    "range rings: without HD art a ring is about two pixels thick on the screen at every zoom, in software")
{
    RingsShowThick(MCGpuDrawing::Off);
}

TEST_CASE_ISOLATED(
    "range rings: without HD art a ring is about two pixels thick on the screen at every zoom, on the GPU")
{
    RingsShowThick(MCGpuDrawing::On);
}
