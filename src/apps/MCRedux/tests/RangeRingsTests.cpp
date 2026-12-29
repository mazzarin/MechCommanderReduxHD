#include "stdafx.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "camera/MCCamera.h"
#include "camera/MCViewWindow.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCCommandParser.h"
#include "iface/MCJumpRing.h"
#include "iface/MCKeyBindings.h"
#include "iface/MCMechBar.h"
#include "iface/MCRangeRings.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFitIniFile.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCSettingsModel.h"
#include "main/MCMissionGlobals.h"
#include "main/MCHdSettings.h"
#include "main/MCSystemConfig.h"
#include "object/MCBattleMech.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechWarrior.h"
#include "object/MCObjectSystem.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"
#include "platform/MCRenderer.h"
#include "sprite/MCHdArt.h"
#include "terrain/MCTerrain.h"

// Port-only (Redux HD): range rings (iface/MCRangeRings.h). V, held or pressed, shows each selected unit's weapons' reach
// on the ground, a ring for each of the payload screen's range bands it has a working weapon in. While a jump is aimed, the
// jump ring (iface/MCJumpRing.h) shows the ground every selected unit can jump to.

namespace
{
    using MCMechBay::MCFitList;
    using MCRangeRings::MCRing;
    using MCRangeRings::MCRingKind;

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
/// the next press hides them, the mouse over the empty end of CLASSIC's units bar too. They follow the selection. A text
/// line opened, the window's focus lost, a menu over the battle and another setting tried and cancelled leave them on,
/// where a held V lets go; the next mission's battle starts with them off, and so does TOGGLE accepted after another.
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

    // The mouse over the empty end of the units' bar: a press is one press there too. Red before: the bar gave the key to
    // the battle a second time, and the rings went as they came.
    {
        const std::shared_ptr<MCMechBar> bar = iface->MechBar.Lock();
        REQUIRE(bar != nullptr);
        const int32_t emptyX = bar->GlobalX() + bar->Width() - bar->Height() / 2;
        const int32_t emptyY = bar->GlobalY() + bar->Height() / 2;
        REQUIRE(ScreenWindow()->FindObject(emptyX, emptyY) == bar);
        MCScreenInput::RealMove(emptyX, emptyY);
        MCScreenInput::RealKey(SDL_SCANCODE_V);
        CHECK(MCRangeRings::Shown());
        MCScreenInput::RealKey(SDL_SCANCODE_V);
        CHECK(!MCRangeRings::Shown());
    }

    // On again as the next mission's battle starts: off there.
    MCScreenInput::RealKey(SDL_SCANCODE_V);
    CHECK(MCRangeRings::Shown());
    iface->StartScenario();
    CHECK(!MCRangeRings::Shown());

    // Held from one mission into the next (let go of where the interface doesn't hear it): let go of there.
    GRangeRings = RangeRingsHold;
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, true, SDL_KMOD_NONE);
    CHECK(MCRangeRings::Shown());
    iface->StartScenario();
    CHECK(!MCRangeRings::Shown());
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, false, SDL_KMOD_NONE);
    GRangeRings = RangeRingsToggle;

    // OFF tried in Preferences with them on: they go while it's tried, and CANCEL has them back. Red before: they stayed off.
    MCScreenInput::RealKey(SDL_SCANCODE_V);
    CHECK(MCRangeRings::Shown());
    GRangeRings = RangeRingsOff;
    MCTestGame::RunFrame(1.0f / 15.0f);
    CHECK(!MCRangeRings::Shown());
    GRangeRings = RangeRingsToggle;
    CHECK(MCRangeRings::Shown());

    // OFF accepted: a press shows nothing, and TOGGLE accepted again starts off.
    GRangeRings = RangeRingsOff;
    iface->TakePlayerKeys();
    MCScreenInput::RealKey(SDL_SCANCODE_V);
    CHECK(!MCRangeRings::Shown());
    GRangeRings = RangeRingsToggle;
    iface->TakePlayerKeys();
    CHECK(!MCRangeRings::Shown());

    // Their key cleared with them on, and accepted: no press could hide them, so they go.
    MCScreenInput::RealKey(SDL_SCANCODE_V);
    CHECK(MCRangeRings::Shown());
    const MCKeyBindings::MCKeyTable playersKeys = MCKeyBindings::Player();
    MCKeyBindings::MCKeyTable without = playersKeys;
    without[static_cast<size_t>(MCKeyCommand::RangeRings)] = MCKeyBindings::NoKey;
    MCKeyBindings::SetPlayer(without);
    iface->TakePlayerKeys();
    CHECK(!MCRangeRings::Shown());
    MCKeyBindings::SetPlayer(playersKeys);
    iface->TakePlayerKeys();
    MCInput::SetCapture();
    GRangeRings = RangeRingsOff;
}

namespace
{
    /// <summary>The jump ring's dashes as the window shows them.</summary>
    struct MCDashesShown
    {
        /// <summary>The places on them looked at (the middle of each of their lines in view), and those that show them.</summary>
        int32_t Looked = 0;
        int32_t Showing = 0;
        /// <summary>How thick they are where they show, in the window's pixels, on average.</summary>
        float Thickness = 0.0f;
        /// <summary>How much of that, at most 1, is pixels between their colour and the ground's: a smooth line's sides.</summary>
        float Between = 0.0f;
    };

    /// <summary>
    /// The jump ring's dashes in the window now, a jump aimed: a frame with them against one a moment sooner without, across
    /// each of their lines at its middle.
    /// </summary>
    MCDashesShown JumpRingShown()
    {
        // Too short for anything else to change.
        constexpr float MomentSeconds = 0.0001f;
        // How far to each side of a line's place it's looked for, and how finely (the window's pixels).
        constexpr float Reach = 8.0f;
        constexpr float Step = 0.25f;
        constexpr float ShowingThickness = 0.5f;
        constexpr float LeastCovered = 0.1f;
        const auto windowWith = [](int ring)
        {
            GJumpRing = ring;
            MCTestGame::RunFrame(MomentSeconds);
            auto window = MCInput::Display()->ReadWindow();
            REQUIRE(window.has_value());
            return *std::move(window);
        };

        const MCDisplay::MCShownScreen without = windowWith(0);
        const MCDisplay::MCShownScreen with = windowWith(1);
        std::array<SDL_Color, 256> colors{};
        MCInput::Display()->GetShownColors(colors);
        const SDL_Color& ring = colors[MCRangeRings::JumpRingColor()];
        const std::shared_ptr<MCViewWindow> view = MCMainView();
        const float toWindow = static_cast<float>(with.Width) / static_cast<float>(ScreenWindow()->Width());

        // How much of a pixel the ring has covered, from the ground's colour (0) to its own (1).
        const auto covered = [&](float x, float y)
        {
            if (x < 0.0f || y < 0.0f || x >= static_cast<float>(with.Width) || y >= static_cast<float>(with.Height))
            {
                return 0.0f;
            }

            const size_t at = static_cast<size_t>(y) * static_cast<size_t>(with.Width) + static_cast<size_t>(x);
            const SDL_Color& now = with.Pixels[at];
            const SDL_Color& before = without.Pixels[at];
            const std::array changed = {now.r - before.r, now.g - before.g, now.b - before.b};
            const std::array whole = {ring.r - before.r, ring.g - before.g, ring.b - before.b};
            const auto along = static_cast<float>(std::inner_product(changed.begin(), changed.end(), whole.begin(), 0));
            const auto all = static_cast<float>(std::inner_product(whole.begin(), whole.end(), whole.begin(), 0));
            return all > 0.0f ? std::clamp(along / all, 0.0f, 1.0f) : 0.0f;
        };

        MCDashesShown shown;

        for (const MCRangeRings::MCRingLine& line : MCRangeRings::Lines(*Eye(), true, MCRingKind::Jump))
        {
            const MCVector2D from = view->WorldToScreen(line.From);
            const MCVector2D to = view->WorldToScreen(line.To);
            const MCVector2D middle((from.X + to.X) / 2.0f, (from.Y + to.Y) / 2.0f);

            // Off the view, or under the interface.
            if (ScreenWindow()->FindObject(static_cast<int32_t>(middle.X), static_cast<int32_t>(middle.Y)) != view)
            {
                continue;
            }

            shown.Looked++;
            const float length = std::hypot(to.X - from.X, to.Y - from.Y);
            float thickness = 0.0f;
            float between = 0.0f;

            for (float off = -Reach; off <= Reach; off += Step)
            {
                const float share = covered(middle.X * toWindow - (to.Y - from.Y) / length * off,
                                            middle.Y * toWindow + (to.X - from.X) / length * off);
                thickness += share * Step;
                between += share > LeastCovered && share < 1.0f - LeastCovered ? share * Step : 0.0f;
            }

            if (thickness >= ShowingThickness)
            {
                shown.Showing++;
                shown.Thickness += thickness;
                shown.Between += between;
            }
        }

        REQUIRE(shown.Showing > 0);
        shown.Between /= shown.Thickness;
        shown.Thickness /= static_cast<float>(shown.Showing);
        return shown;
    }

    /// <summary>
    /// How much of <paramref name="unit"/>'s <paramref name="ring"/> changes the window's picture at PREFS
    /// "BattleResolution"'s <paramref name="battleLines"/>, of what the interface doesn't cover: less than all of it, as
    /// trees stand over some. Leaves the rings off.
    /// </summary>
    float ShareShown(const MCMover& unit, const MCRing& ring, int battleLines)
    {
        GBattleResolution = battleLines;
        constexpr int32_t Samples = 720;
        // How far off its worked out place its line may be, in the window's pixels: less than an even stretch of it is long.
        constexpr int32_t Near = 2;
        const auto shown = [](int rings)
        {
            GRangeRings = rings;
            MCTestGame::RunFrame(0.0f);
            return MCInput::Display()->ReadWindow();
        };

        const bool wasPaused = GamePaused;
        GamePaused = true;
        const auto without = shown(RangeRingsOff);
        const auto with = shown(RangeRingsHold);
        REQUIRE(without.has_value());
        REQUIRE(with.has_value());
        const float toWindow = static_cast<float>(with->Width) / static_cast<float>(ScreenWindow()->Width());
        const std::shared_ptr<MCViewWindow> view = MCMainView();
        const auto changes = [&](int32_t x, int32_t y)
        {
            if (x < 0 || x >= with->Width || y < 0 || y >= with->Height)
            {
                return false;
            }

            const size_t at = static_cast<size_t>(y) * static_cast<size_t>(with->Width) + static_cast<size_t>(x);
            const SDL_Color& one = without->Pixels[at];
            const SDL_Color& other = with->Pixels[at];
            return one.r != other.r || one.g != other.g || one.b != other.b;
        };

        int32_t looked = 0;
        int32_t showing = 0;

        for (int32_t sample = 0; sample < Samples; sample++)
        {
            MCVector3D point = RoundPoint(unit.Position, ring.Radius, SampleAngle(sample, Samples));
            point.Z = MCTerrain::GetTerrainElevation(point);
            const MCVector2D at = view->WorldToScreen(Eye()->Project(point));

            if (ScreenWindow()->FindObject(static_cast<int32_t>(at.X), static_cast<int32_t>(at.Y)) != view)
            {
                continue;
            }

            looked++;
            bool isThere = false;

            for (int32_t dy = -Near; dy <= Near && !isThere; dy++)
            {
                for (int32_t dx = -Near; dx <= Near && !isThere; dx++)
                {
                    isThere =
                        changes(static_cast<int32_t>(at.X * toWindow) + dx, static_cast<int32_t>(at.Y * toWindow) + dy);
                }
            }

            showing += isThere ? 1 : 0;
        }

        REQUIRE(looked > 0);
        GRangeRings = RangeRingsOff;
        GamePaused = wasPaused;
        return static_cast<float>(showing) / static_cast<float>(looked);
    }

    /// <summary>
    /// In a 1080-line window, drawn as <paramref name="drawing"/> says: the selected 'Mech's ring without HD art, and its jump
    /// ring with it (<paramref name="hdArt"/>) or without, at each zoom, at the original's interface size and the one AUTO
    /// picks for the window (twice that), about two of the window's pixels thick all round, however many of them a pixel of
    /// the world's picture takes. The jump ring's lines are smooth where HD art's are and the picture is shown larger than
    /// it is, and whole pixels of it elsewhere. With --shots, the window at the furthest and the closest.
    /// With PREFS "BattleResolution" at <paramref name="battleLines"/> the weapons' ring shows all round with HD art too.
    /// </summary>
    void RingsShowThick(MCGpuDrawing drawing, bool hdArt = false, int battleLines = 0)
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
        // The least of a smooth line's thickness its sides are, and more than whole pixels ever have.
        constexpr float SmoothSides = 0.2f;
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
        constexpr uint8_t Jets = 4;
        lead->NumJumpJets = Jets;
        // A pack of no pictures: the original's, and the lines smooth.
        const MCScratchFolder pack("mc_range_rings_tests", "no-pictures");

        if (hdArt)
        {
            GHdArt = 1;
            MCHdArt::SetPackFolder(pack.Path());
            REQUIRE(MCHdArt::Active());
        }

        MCScreenInput::RealKeyEvent(SDL_SCANCODE_J, true, SDL_KMOD_NONE);
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, true, SDL_KMOD_NONE);
        const MCRing ring = MCRangeRings::RingsOf(*lead).front();
        const uint8_t color = MCRangeRings::ColorOf(ring.Band);

        GBattleResolution = battleLines;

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

                GRangeRings = RangeRingsOff;

                {
                    const MCDashesShown jump = JumpRingShown();
                    GJumpRing = 0;
                    MCTest::Scope found(
                        std::format("{} of {} places on the jump ring show it, {:.2f} pixels thick, {:.2f} of "
                                    "that its smooth sides",
                                    jump.Showing, jump.Looked, jump.Thickness, jump.Between));
                    CHECK(jump.Showing * 5 >= jump.Looked * 4);
                    CHECK(jump.Thickness >= Thinnest);
                    CHECK(jump.Thickness <= Thickest);

                    // A smaller picture made larger has soft sides everywhere.
                    if (battleLines == 0)
                    {
                        CHECK_EQ(jump.Between >= SmoothSides, hdArt && zoom < static_cast<float>(WindowHeight));
                    }
                }

                // The weapons' are a pixel thick with HD art.
                if (hdArt)
                {
                    if (battleLines > 0)
                    {
                        // Of a line that shows whole at full size, nearly all does.
                        constexpr float Nearly = 0.95f;
                        const float whole = ShareShown(*lead, ring, 0);
                        const float fewer = ShareShown(*lead, ring, battleLines);
                        MCTest::Scope found(std::format("{:.3f} of it shows, {:.3f} at full size", fewer, whole));
                        CHECK(fewer >= whole * Nearly);
                    }

                    continue;
                }

                GRangeRings = RangeRingsHold;
                MCTestGame::RunFrame(FrameSeconds);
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
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_J, false, SDL_KMOD_NONE);
        GRangeRings = RangeRingsOff;
        GJumpRing = 0;
        GHdArt = 0;
        GBattleResolution = MCPrefsDefaults::BattleResolution;
        MCHdArt::SetPackFolder({});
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

/// <summary>
/// With HD art the jump ring is as thick as without. At a zoom that shows the world's picture no larger than it is, the
/// GPU's smooth lines are one of its pixels wide whatever is asked, so it's whole pixels there.
/// </summary>
TEST_CASE_ISOLATED(
    "jump ring: with HD art it's about two pixels thick at every zoom too, smooth where the picture is enlarged")
{
    RingsShowThick(MCGpuDrawing::On, true);
}

/// <summary>
/// With PREFS "BattleResolution" the battlefield's picture is drawn smaller than it is and made larger: a line a pixel of it
/// thick fell between the pixels drawn, and whole stretches of a weapon's ring were gone.
/// </summary>
TEST_CASE_ISOLATED("range rings: with HD art they show all round at a lower battle resolution")
{
    RingsShowThick(MCGpuDrawing::On, true, 720);
}

/// <summary>
/// PREFS "JumpRing" is off in the original's game and on in the personal build, with HD or without (NeedsNoHd), not a
/// gameplay setting; DISPLAY's "Jump range" row, beside the range rings', turns it off or on, and ORIGINAL (HD's) leaves it.
/// Its colour is none of the weapons' rings'.
/// </summary>
TEST_CASE(
    "jump ring: the option is off by default, on in the personal build with HD or without, and DISPLAY's row sets it")
{
    const MCHdSettings::MCSetting& setting = MCHdSettings::Find("JumpRing");
    CHECK(&setting.Value.get() == &GJumpRing);
    CHECK_EQ(setting.Original, 0);
    CHECK_EQ(setting.Personal, 1);
    CHECK(setting.Boolean);
    CHECK(!setting.Gameplay);
    CHECK(setting.NeedsNoHd);
    CHECK_EQ(MCHdSettings::Default(setting), 0);

    const MCOptionalRef<const MCSettingsModel::MCSetting> found = MCSettingsModel::Find("jump-range");
    REQUIRE(found.has_value());
    const MCSettingsModel::MCSetting& row = found->get();
    const MCOptionalRef<const MCSettingsModel::MCSetting> rings = MCSettingsModel::Find("range-rings");
    REQUIRE(rings.has_value());
    CHECK(row.Section == rings->get().Section);
    CHECK_EQ(row.Group, rings->get().Group);
    CHECK_EQ(row.Name, "Jump range");
    const std::vector<std::string> choices = {"Off", "On"};
    CHECK(row.Choices() == choices);
    CHECK(!row.UseOriginal);

    const int kept = GJumpRing;
    row.Set(1);
    CHECK_EQ(GJumpRing, 1);
    row.UseDefault();
    CHECK_EQ(GJumpRing, 0);
    GJumpRing = kept;

    for (const MCFitList band : {MCFitList::ShortRange, MCFitList::MediumRange, MCFitList::LongRange})
    {
        CHECK(MCRangeRings::JumpRingColor() != MCRangeRings::ColorOf(band));
    }
}

namespace
{
    /// <summary>The jump ring's lines, its dashes', on the main view's picture now.</summary>
    std::vector<MCRangeRings::MCRingLine> JumpLines()
    {
        return MCRangeRings::Lines(*Eye(), true, MCRingKind::Jump);
    }

    /// <summary>The lines of <paramref name="edge"/>, a closed one, end to end.</summary>
    std::vector<MCRangeRings::MCRingLine> LinesOf(std::span<const MCVector2D> edge)
    {
        std::vector<MCRangeRings::MCRingLine> lines;

        for (size_t i = 0; i < edge.size(); i++)
        {
            lines.push_back(MCRangeRings::MCRingLine{
                .Color = MCRangeRings::JumpRingColor(), .From = edge[i], .To = edge[(i + 1) % edge.size()]});
        }

        return lines;
    }

    /// <summary>
    /// The closed edge the jump ring's dashes lie on, on the main view's picture now: the ground's a click checks the
    /// jump of <paramref name="iface"/>'s selection against, eased.
    /// </summary>
    std::vector<MCRangeRings::MCRingLine> JumpEdge(const MCTacticalInterface& iface)
    {
        std::vector<MCJumpReach> jumps;
        iface.SelectionJumps(iface.ForcingOrder, jumps);
        MCJumpRing::MCWork work;
        std::vector<MCJumpRing::MCEdge> edges;
        MCJumpRing::Outline(jumps, work, edges);
        std::vector<MCRangeRings::MCRingLine> lines;

        for (MCJumpRing::MCEdge& edge : edges)
        {
            MCJumpRing::Ease(edge, work);
            std::ranges::transform(edge, edge.begin(),
                                   [](const MCVector2D& at)
                                   {
                                       return MCVector2D((at.X - Eye()->ScreenUL.X) + Eye()->HalfWidth,
                                                         (at.Y - Eye()->ScreenUL.Y) + Eye()->HalfHeight);
                                   });
            std::ranges::copy(LinesOf(edge), std::back_inserter(lines));
        }

        return lines;
    }

    /// <summary>
    /// <paramref name="lines"/>, end to end or apart, as dashes: how many lines each is of, one after another.
    /// </summary>
    std::vector<size_t> DashesOf(std::span<const MCRangeRings::MCRingLine> lines)
    {
        std::vector<size_t> dashes;

        for (size_t i = 0; i < lines.size(); i++)
        {
            const bool carriesOn =
                i > 0 && lines[i].From.X == lines[i - 1].To.X && lines[i].From.Y == lines[i - 1].To.Y;
            carriesOn ? dashes.back()++ : dashes.emplace_back(1);
        }

        return dashes;
    }

    /// <summary>Whether <paramref name="point"/> of the world's picture is inside what <paramref name="lines"/> enclose.</summary>
    bool Enclosed(std::span<const MCRangeRings::MCRingLine> lines, const MCVector2D& point)
    {
        bool inside = false;

        for (const MCRangeRings::MCRingLine& line : lines)
        {
            if ((line.From.Y > point.Y) != (line.To.Y > point.Y) &&
                point.X < line.From.X + (line.To.X - line.From.X) * (point.Y - line.From.Y) / (line.To.Y - line.From.Y))
            {
                inside = !inside;
            }
        }

        return inside;
    }

    /// <summary>How far <paramref name="point"/> is from the nearest of <paramref name="lines"/>, in pixels.</summary>
    float FromEdge(std::span<const MCRangeRings::MCRingLine> lines, const MCVector2D& point)
    {
        float nearest = std::numeric_limits<float>::max();

        for (const MCRangeRings::MCRingLine& line : lines)
        {
            const float dx = line.To.X - line.From.X;
            const float dy = line.To.Y - line.From.Y;
            const float square = dx * dx + dy * dy;
            const float along =
                square > 0.0f
                    ? std::clamp(((point.X - line.From.X) * dx + (point.Y - line.From.Y) * dy) / square, 0.0f, 1.0f)
                    : 0.0f;
            nearest =
                std::min(nearest, std::hypot(line.From.X + dx * along - point.X, line.From.Y + dy * along - point.Y));
        }

        return nearest;
    }

    /// <summary>The ground <paramref name="edge"/>, a closed one, goes round, in square pixels.</summary>
    float AreaIn(std::span<const MCVector2D> edge)
    {
        float twice = 0.0f;

        for (size_t i = 0; i < edge.size(); i++)
        {
            const MCVector2D from = edge[i] - edge[0];
            const MCVector2D to = edge[(i + 1) % edge.size()] - edge[0];
            twice += from.X * to.Y - from.Y * to.X;
        }

        return std::abs(twice) / 2.0f;
    }

    /// <summary>
    /// How far in <paramref name="eased"/> is from <paramref name="edge"/>, both closed, on average all round, in pixels.
    /// </summary>
    float PulledIn(std::span<const MCVector2D> edge, std::span<const MCVector2D> eased)
    {
        float length = 0.0f;

        for (const MCRangeRings::MCRingLine& line : LinesOf(eased))
        {
            length += std::hypot(line.To.X - line.From.X, line.To.Y - line.From.Y);
        }

        return (AreaIn(edge) - AreaIn(eased)) / length;
    }

    /// <summary>Whether two parts of <paramref name="edge"/>, a closed one, cross.</summary>
    bool CrossesItself(std::span<const MCVector2D> edge)
    {
        const auto side = [](const MCVector2D& from, const MCVector2D& to, const MCVector2D& point)
        { return (to.X - from.X) * (point.Y - from.Y) - (to.Y - from.Y) * (point.X - from.X); };

        for (size_t i = 0; i < edge.size(); i++)
        {
            const MCVector2D& from = edge[i];
            const MCVector2D& to = edge[(i + 1) % edge.size()];

            for (size_t j = i + 2; j < edge.size(); j++)
            {
                const MCVector2D& otherFrom = edge[j];
                const MCVector2D& otherTo = edge[(j + 1) % edge.size()];

                if (side(from, to, otherFrom) * side(from, to, otherTo) < 0.0f &&
                    side(otherFrom, otherTo, from) * side(otherFrom, otherTo, to) < 0.0f)
                {
                    return true;
                }
            }
        }

        return false;
    }

    /// <summary>The sharpest turn <paramref name="edge"/>, a closed one, takes at a point of it, in degrees.</summary>
    float SharpestTurn(std::span<const MCVector2D> edge)
    {
        float sharpest = 0.0f;

        for (size_t i = 0; i < edge.size(); i++)
        {
            const MCVector2D before = edge[(i + 1) % edge.size()] - edge[i];
            const MCVector2D after = edge[(i + 2) % edge.size()] - edge[(i + 1) % edge.size()];
            const float turn =
                std::atan2(before.X * after.Y - before.Y * after.X, before.X * after.X + before.Y * after.Y);
            sharpest = std::max(sharpest, std::abs(turn) * 180.0f / std::numbers::pi_v<float>);
        }

        return sharpest;
    }

    /// <summary>
    /// How far into the ground <paramref name="edge"/> goes round, its reached ground on its right, the deepest of
    /// <paramref name="corners"/> on it is, from a line between points a little way off on either side of it, in pixels.
    /// </summary>
    float DeepestCorner(std::span<const MCVector2D> edge, std::span<const MCVector2D> corners)
    {
        // About a quarter of a tile's side.
        constexpr size_t PointsOff = 5;
        float deepest = 0.0f;

        for (size_t i = 0; i < edge.size(); i++)
        {
            const auto isHere = [&at = edge[i]](const MCVector2D& corner)
            { return corner.X == at.X && corner.Y == at.Y; };

            if (edge.size() <= 2 * PointsOff || std::ranges::none_of(corners, isHere))
            {
                continue;
            }

            const MCVector2D from = edge[(i + edge.size() - PointsOff) % edge.size()];
            const MCVector2D across = edge[(i + PointsOff) % edge.size()] - from;
            const MCVector2D in = edge[i] - from;
            deepest = std::max(deepest, (across.X * in.Y - across.Y * in.X) / std::hypot(across.X, across.Y));
        }

        return deepest;
    }

    /// <summary>
    /// The jump ring's edge on level ground, <paramref name="across"/> to a side and a little over half that up and down,
    /// each of its points <paramref name="outOf"/> its angle further out.
    /// </summary>
    MCJumpRing::MCEdge RingEdge(float across, const std::function<float(int32_t)>& outOf)
    {
        constexpr float DownToAcross = 0.58f;
        constexpr int32_t Degrees = 360;
        MCJumpRing::MCEdge edge;

        for (int32_t degree = 0; degree < Degrees; degree++)
        {
            const float angle = SampleAngle(degree, Degrees);
            const float out = across + outOf(degree);
            edge.emplace_back(out * std::cos(angle), out * DownToAcross * std::sin(angle));
        }

        return edge;
    }

    /// <summary>
    /// The jump ring held against the click's own check, MCTacticalInterface::CanSelectionJumpTo at the point a click there
    /// gives, at points <paramref name="off"/> pixels from its edge all the way round, on either side of it: what it
    /// encloses is accepted (but where nobody can stand) and what it doesn't is refused. Returns the share it has wrong.
    /// </summary>
    float ShareWrong(const MCTacticalInterface& iface, float off)
    {
        constexpr float Rounding = 0.1f;
        constexpr size_t FewestLines = 60;
        const std::vector<MCRangeRings::MCRingLine> lines = JumpEdge(iface);
        REQUIRE(lines.size() >= FewestLines);
        int32_t accepted = 0;
        int32_t refused = 0;
        int32_t wrong = 0;

        for (const MCRangeRings::MCRingLine& line : lines)
        {
            const float length = std::hypot(line.To.X - line.From.X, line.To.Y - line.From.Y);

            if (length < 1.0f)
            {
                continue;
            }

            for (const float side : {-off, off})
            {
                const MCVector2D at((line.From.X + line.To.X) / 2.0f - (line.To.Y - line.From.Y) / length * side,
                                    (line.From.Y + line.To.Y) / 2.0f + (line.To.X - line.From.X) / length * side);
                MCVector3D click;
                Eye()->InverseProject(at, click);

                // In a bend of the edge, another part of it is nearer.
                if (GameMap().CellPassable(click) == 0 || FromEdge(lines, at) < off - Rounding)
                {
                    continue;
                }

                const bool enclosed = Enclosed(lines, at);
                (enclosed ? accepted : refused)++;
                wrong += iface.CanSelectionJumpTo(click, nullptr, iface.ForcingOrder) != enclosed ? 1 : 0;
            }
        }

        // Trees and water stand under some of it.
        CHECK(accepted * 2 >= static_cast<int32_t>(lines.size()));
        CHECK(refused * 2 >= static_cast<int32_t>(lines.size()));
        return static_cast<float>(wrong) / static_cast<float>(accepted + refused);
    }

    /// <summary>How the jump ring's edge may miss the click's own check, at points so far (pixels) off it.</summary>
    struct MCMissed
    {
        float Off = 0.0f;
        /// <summary>The most of them that may be told wrong.</summary>
        float Share = 0.0f;
    };

    /// <summary>
    /// On level ground the edge is where the click's check stops accepting the jump, as near as the ground's tiles, drawn on
    /// whole pixels, are to their places: measured round every unit of five missions that stands on level ground, 0.5% told
    /// wrong at 4 pixels (0.8% before it's eased) and none at 6.
    /// </summary>
    constexpr std::array OnLevelGround = {MCMissed{.Off = 5.0f, .Share = 0.0f}};

    /// <summary>
    /// Two 'Mechs' there too, the corners where their ranges cross among it: measured the same way, 0.2% told wrong at 5
    /// pixels and 0.02% at 8. Red before the corners were left as they are: up to 5% here at 5 and 3% at 8.
    /// </summary>
    constexpr std::array TwoOnLevelGround = {MCMissed{.Off = 5.0f, .Share = 0.01f},
                                             MCMissed{.Off = 8.0f, .Share = 0.0f}};

    /// <summary>
    /// On hills the check breaks where one tile meets the next, and the edge bends past that. Measured round every unit of
    /// five missions, alone or with another: 5% told wrong 6 pixels off it, 2% at 10, 0.5% at 20, 0.2% at 30 and 0.1% at 40,
    /// most of the last two before it's eased too (patches smaller than a tile, not drawn). Here, where these tests' 'Mechs
    /// stand, none at 30.
    /// </summary>
    constexpr std::array OnHills = {MCMissed{.Off = 6.0f, .Share = 0.1f}, MCMissed{.Off = 10.0f, .Share = 0.03f},
                                    MCMissed{.Off = 20.0f, .Share = 0.015f}, MCMissed{.Off = 30.0f, .Share = 0.0f}};

    /// <summary>
    /// The jump ring's edge is where the click's own check stops accepting the jump, but for <paramref name="allowed"/>, and
    /// its dashes lie on it.
    /// </summary>
    void CheckEdgeIsTheClicks(const MCTacticalInterface& iface, std::span<const MCMissed> allowed)
    {
        for (const auto& [off, share] : allowed)
        {
            const float wrong = ShareWrong(iface, off);
            MCTest::Scope scope(std::format("{} pixels off the edge, {:.4f} of it told wrong", off, wrong));
            CHECK(wrong <= share);
        }

        constexpr float OnIt = 0.1f;
        constexpr size_t FewestDashes = 8;
        const std::vector<MCRangeRings::MCRingLine> edge = JumpEdge(iface);
        const std::vector<MCRangeRings::MCRingLine> dashes = JumpLines();
        CHECK(std::ranges::all_of(dashes, [&edge](const MCRangeRings::MCRingLine& line)
                                  { return FromEdge(edge, line.From) < OnIt && FromEdge(edge, line.To) < OnIt; }));
        CHECK(DashesOf(dashes).size() >= FewestDashes);
    }

    /// <summary>
    /// The first place on the loaded map a 'Mech can stand with level ground all round it, to <paramref name="reach"/>
    /// (world units), most of it ground to stand on too.
    /// </summary>
    std::optional<MCVector2D> LevelPlace(float reach)
    {
        const MCScenarioMap& map = GameMap();
        const float side = MCTerrain::MetersPerVertex;
        const auto tiles = static_cast<int32_t>(std::ceil(reach / side));
        const auto middleOf = [side](int32_t row, int32_t col)
        {
            return MCVector3D(MCTerrain::MapTopLeft3d100.X + (static_cast<float>(col) + 0.5f) * side,
                              MCTerrain::MapTopLeft3d100.Y - (static_cast<float>(row) + 0.5f) * side, 0.0f);
        };

        // At most one tile in so many that nobody can stand on.
        constexpr int32_t TilesToOneBlocked = 4;
        const auto levelRound = [&](int32_t row, int32_t col)
        {
            int32_t blocked = 0;

            for (int32_t r = row - tiles; r <= row + tiles; r++)
            {
                for (int32_t c = col - tiles; c <= col + tiles; c++)
                {
                    if (map.TileAt(r, c).Elevation() != map.TileAt(row, col).Elevation())
                    {
                        return false;
                    }

                    blocked += map.CellPassable(middleOf(r, c)) == 0 ? 1 : 0;
                }
            }

            const int32_t across = 2 * tiles + 1;
            return map.CellPassable(middleOf(row, col)) != 0 && blocked * TilesToOneBlocked <= across * across;
        };

        for (int32_t row = tiles; row < map.Height - tiles; row++)
        {
            for (int32_t col = tiles; col < map.Width - tiles; col++)
            {
                if (levelRound(row, col))
                {
                    const MCVector3D middle = middleOf(row, col);
                    return MCVector2D(middle.X, middle.Y);
                }
            }
        }

        return std::nullopt;
    }

    /// <summary>
    /// <paramref name="lines"/> with the main view's scroll and size taken off: where they lie on the ground, whatever the
    /// view shows.
    /// </summary>
    std::vector<MCRangeRings::MCRingLine> OnGround(std::vector<MCRangeRings::MCRingLine> lines)
    {
        const MCVector2D off = Eye()->ScreenUL - MCVector2D(Eye()->HalfWidth, Eye()->HalfHeight);

        for (MCRangeRings::MCRingLine& line : lines)
        {
            line.From += off;
            line.To += off;
        }

        return lines;
    }

    /// <summary>Whether <paramref name="lines"/> are <paramref name="others"/>, but for a float's rounding.</summary>
    bool SameLines(std::span<const MCRangeRings::MCRingLine> lines, std::span<const MCRangeRings::MCRingLine> others)
    {
        constexpr float Rounding = 0.01f;
        const auto same = [](const MCVector2D& a, const MCVector2D& b)
        { return std::abs(a.X - b.X) < Rounding && std::abs(a.Y - b.Y) < Rounding; };
        return std::ranges::equal(lines, others,
                                  [&same](const MCRangeRings::MCRingLine& a, const MCRangeRings::MCRingLine& b)
                                  { return same(a.From, b.From) && same(a.To, b.To); });
    }

    /// <summary>
    /// The most a point of the jump ring falls short of <paramref name="range"/> round <paramref name="from"/>, level
    /// ground's circle, in world units.
    /// </summary>
    float MostShort(const MCVector3D& from, float range)
    {
        float most = 0.0f;

        for (const MCRangeRings::MCRingLine& line : JumpLines())
        {
            MCVector3D point;
            Eye()->InverseProject(line.From, point);
            most = std::max(most, range - std::hypot(point.X - from.X, point.Y - from.Y));
        }

        return most;
    }
}

/// <summary>
/// The jump ring's edge eased: level ground's stays where it was; notches as deep as a slope's leave no corner in it nor
/// any of its size; and an edge no larger than a tile keeps its size too and doesn't cross itself.
/// </summary>
TEST_CASE("jump ring: easing takes the notches out of its edge and keeps its size, a small edge's too")
{
    constexpr float FourJetsAcross = 418.0f;
    constexpr float TwoJetsAcross = 209.0f;
    constexpr float NotchDepth = 28.0f;
    constexpr int32_t NotchEvery = 45;
    constexpr int32_t NotchDegrees = 5;
    constexpr float Corner = 60.0f;
    constexpr float Bend = 6.0f;
    constexpr float MostPulledIn = 2.0f;
    MCJumpRing::MCWork work;

    for (const float across : {TwoJetsAcross, FourJetsAcross})
    {
        MCTest::Scope scope(std::format("{} pixels across", across));
        const MCJumpRing::MCEdge level = RingEdge(across, [](int32_t) { return 0.0f; });
        const std::vector<MCRangeRings::MCRingLine> levelLines = LinesOf(level);
        MCJumpRing::MCEdge eased = level;
        MCJumpRing::Ease(eased, work);
        CHECK(std::ranges::all_of(eased,
                                  [&](const MCVector2D& point) { return FromEdge(levelLines, point) < MostPulledIn; }));

        const MCJumpRing::MCEdge notched =
            RingEdge(across, [](int32_t degree) { return degree % NotchEvery < NotchDegrees ? -NotchDepth : 0.0f; });
        CHECK(SharpestTurn(notched) > Corner);
        eased = notched;
        MCJumpRing::Ease(eased, work);
        MCTest::Scope turns(std::format("its sharpest turn {} degrees", SharpestTurn(eased)));
        CHECK(SharpestTurn(eased) < Bend);
        CHECK(!CrossesItself(eased));
        CHECK(std::abs(PulledIn(notched, eased)) < MostPulledIn);
    }

    // A tile, and a strip of as much ground, over three times as long as it's wide.
    constexpr float TileAcross = 110.0f;
    constexpr float TileDown = 64.0f;
    const MCJumpRing::MCEdge tile = {{0.0f, -TileDown}, {TileAcross, 0.0f}, {0.0f, TileDown}, {-TileAcross, 0.0f}};
    const MCJumpRing::MCEdge strip = {{-TileAcross, -TileDown / 2.0f},
                                      {TileAcross, -TileDown / 2.0f},
                                      {TileAcross, TileDown / 2.0f},
                                      {-TileAcross, TileDown / 2.0f}};

    for (const MCJumpRing::MCEdge& small : {tile, strip})
    {
        MCJumpRing::MCEdge eased = small;
        MCJumpRing::Ease(eased, work);
        MCTest::Scope scope(std::format("pulled in by {} pixels", PulledIn(small, eased)));
        CHECK(std::abs(PulledIn(small, eased)) < MostPulledIn);
        CHECK(!CrossesItself(eased));
    }
}

/// <summary>
/// Round a closed edge of any length the jump ring's dashes are all as long, a few lines each, and the gaps after them are,
/// the last one's to the first too: a whole number of them, about 45 pixels long and 40 apart.
/// </summary>
TEST_CASE("jump ring: its dashes run evenly round a closed edge, none short and no gap wide where it closes")
{
    constexpr float DashLength = 45.0f;
    constexpr float GapLength = 40.0f;
    constexpr float Rounding = 0.05f;
    MCJumpRing::MCWork work;

    for (const float across : {110.0f, 209.0f, 313.0f, 418.0f, 627.0f})
    {
        MCTest::Scope scope(std::format("{} pixels across", across));
        // Level ground's, spread evenly, so how far round it a point is goes by the points before it.
        MCJumpRing::MCEdge edge = RingEdge(across, [](int32_t) { return 0.0f; });
        MCJumpRing::Ease(edge, work);
        std::vector<MCJumpRing::MCLine> lines;
        int32_t count = 0;
        MCJumpRing::Dashes(edge, work, count, lines);
        std::vector<float> dashes;
        std::vector<float> gaps;

        for (size_t i = 0; i < lines.size(); i++)
        {
            const MCVector2D& to = lines[i].To;
            const MCVector2D gap = lines[(i + 1) % lines.size()].From - to;
            const MCVector2D line = to - lines[i].From;

            if (dashes.size() == gaps.size())
            {
                dashes.push_back(0.0f);
            }

            dashes.back() += std::hypot(line.X, line.Y);

            if (gap.X != 0.0f || gap.Y != 0.0f)
            {
                gaps.push_back(std::hypot(gap.X, gap.Y));
            }
        }

        REQUIRE_EQ(dashes.size(), gaps.size());
        CHECK_EQ(dashes.size(), static_cast<size_t>(count));
        const auto [shortest, longest] = std::ranges::minmax(dashes);
        const auto [narrowest, widest] = std::ranges::minmax(gaps);
        MCTest::Scope found(
            std::format("{} dashes of {} to {}, {} to {} apart", dashes.size(), shortest, longest, narrowest, widest));
        // A gap is measured straight across the ring's curve, and the smallest's ends are the sharpest.
        CHECK(longest - shortest < DashLength * Rounding);
        CHECK(widest - narrowest < GapLength * Rounding * 2.0f);
        // Stretched or squeezed by half a dash and its gap in all, so the fewer they are the more.
        const float stretched = 0.5f / static_cast<float>(dashes.size()) + Rounding;
        CHECK(std::abs(longest / DashLength - 1.0f) <= stretched);
        CHECK(std::abs(widest / GapLength - 1.0f) <= stretched);
    }
}

/// <summary>
/// An edge that grows and shrinks round a length where one dash more fits as well as one fewer, as a walking 'Mech's does
/// over hills, keeps the number it has; one that goes on growing or shrinking takes the number that fits. Red before: at
/// each crossing of the half they all jumped, by up to half a dash and its gap. Round a little ground there are three, and
/// round less than they'd have room on, no gaps: one line all round. Red before: a dash or two, which looked like a stray
/// line.
/// </summary>
TEST_CASE("jump ring: an edge whose length wavers between two numbers of dashes keeps the one it has, three at least")
{
    constexpr float DashAndGap = 85.0f;
    MCJumpRing::MCWork work;
    int32_t dashes = 0;
    std::vector<MCJumpRing::MCLine> lines;
    // A square edge so many dashes and their gaps round, and how many it's drawn with.
    const auto drawn = [&](float round)
    {
        const float side = round * DashAndGap / 4.0f;
        const MCJumpRing::MCEdge edge = {{0.0f, 0.0f}, {side, 0.0f}, {side, side}, {0.0f, side}};
        lines.clear();
        MCJumpRing::Dashes(edge, work, dashes, lines);
        return dashes;
    };

    // Where a line ends and the next, or the first after the last, starts elsewhere.
    const auto gaps = [&lines]
    {
        constexpr float Rounding = 0.01f;
        int32_t found = 0;

        for (size_t i = 0; i < lines.size(); i++)
        {
            const MCVector2D apart = lines[(i + 1) % lines.size()].From - lines[i].To;
            found += std::hypot(apart.X, apart.Y) > Rounding ? 1 : 0;
        }

        return found;
    };

    CHECK_EQ(drawn(20.4f), 20);

    for (const float round : {20.6f, 20.4f, 20.7f, 20.45f})
    {
        CHECK_EQ(drawn(round), 20);
    }

    CHECK_EQ(drawn(20.8f), 21);

    for (const float round : {20.45f, 20.6f, 20.3f, 21.7f})
    {
        CHECK_EQ(drawn(round), 21);
    }

    CHECK_EQ(drawn(20.2f), 20);
    CHECK_EQ(gaps(), 20);
    // Another edge altogether, and ones round less and less ground.
    CHECK_EQ(drawn(7.4f), 7);
    CHECK_EQ(drawn(1.6f), 3);
    CHECK_EQ(gaps(), 3);
    CHECK_EQ(drawn(1.4f), 3);
    CHECK_EQ(gaps(), 0);
    CHECK(!lines.empty());
}

/// <summary>
/// The jump ring's corners, which its easing leaves where they are, on mission 12: where one of two 'Mechs' reach gives way
/// to the other's for good, round every unit's place, not at each turn they take from tile to tile in a slope's notch, which
/// is eased as any (red before: up to 6 of them round a ring), nor at a notch's inner end (red before: up to 13 pixels in);
/// and the two where the map ends one's reach (red before: the line up to 22 pixels short of them).
/// </summary>
TEST_CASE_ISOLATED("jump ring: a corner stays where two ranges cross and where the map ends, not at a slope's notches")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t HillsMission = 12;
    constexpr int32_t LastPartId = 2000;
    constexpr uint8_t Jets = 4;
    // Two where the ranges cross, and two more where a slope brings one's inside the other's in between.
    constexpr size_t MostCorners = 4;
    constexpr float MostIn = 2.0f;
    constexpr float MostOff = 5.0f;
    MCRenderer::RequestGpuDrawing(MCGpuDrawing::Off);
    REQUIRE(MCTestGame::StartMission(HillsMission));
    const auto lead = std::dynamic_pointer_cast<MCBattleMech>(GetMoverFromPartId(MCMover::FirstPartId));
    REQUIRE(lead != nullptr);
    lead->NumJumpJets = Jets;
    const float range = lead->GetJumpRange();
    const auto reachFrom = [range](float x, float y)
    {
        MCVector3D from(x, y, 0.0f);
        from.Z = MCTerrain::GetTerrainElevation(from);
        return MCJumpReach{.From = from, .Range = range};
    };

    MCJumpRing::MCWork work;
    std::vector<MCJumpRing::MCEdge> edges;
    size_t most = 0;
    int32_t rings = 0;
    float deepest = 0.0f;

    for (int32_t part = MCMover::FirstPartId; part < LastPartId; part++)
    {
        const std::shared_ptr<MCMover> mover = GetMoverFromPartId(part);

        if (mover == nullptr)
        {
            continue;
        }

        for (const float apart : {0.5f, 1.0f, 1.4f})
        {
            const MCVector3D at = mover->GetPosition();
            MCJumpRing::Outline(std::array{reachFrom(at.X, at.Y), reachFrom(at.X + range * apart, at.Y)}, work, edges);
            most = std::max(most, work.Corners.size());
            rings++;

            for (const MCJumpRing::MCEdge& edge : edges)
            {
                deepest = std::max(deepest, DeepestCorner(edge, work.Corners));
            }
        }
    }

    {
        MCTest::Scope scope(
            std::format("at most {} corners round {} rings, {:.1f} pixels in at most", most, rings, deepest));
        CHECK(rings > 0);
        CHECK(most >= 2);
        CHECK(most <= MostCorners);
        CHECK(deepest <= MostIn);
    }

    // Two tiles in from the map's left side, every few rows: its edge is the map's end there.
    constexpr float TilesIn = 1.5f;
    constexpr int32_t RowsApart = 5;
    const float side = MCTerrain::MetersPerVertex;
    const auto rowsClear = static_cast<int32_t>(std::ceil(range / side)) + 1;
    float furthest = 0.0f;

    for (int32_t row = rowsClear; row < GameMap().Height - rowsClear; row += RowsApart)
    {
        MCTest::Scope scope(std::format("row {}", row));
        MCJumpRing::Outline(std::array{reachFrom(MCTerrain::MapTopLeft3d100.X + TilesIn * side,
                                                 MCTerrain::MapTopLeft3d100.Y - static_cast<float>(row) * side)},
                            work, edges);
        REQUIRE_EQ(edges.size(), 1u);
        CHECK_EQ(work.Corners.size(), 2u);
        MCJumpRing::Ease(edges.front(), work);

        for (const MCVector2D& corner : work.Corners)
        {
            furthest = std::max(furthest, FromEdge(LinesOf(edges.front()), corner));
        }
    }

    MCTest::Scope scope(std::format("the line {:.1f} pixels off the map's corners at most", furthest));
    CHECK(furthest <= MostOff);
}

/// <summary>
/// Mission 12's hills, on the CPU: J held, the jump ring's edge is where the click's own check stops accepting the jump, all
/// the way round, but where it bends past a slope's notches: for one 'Mech, for two apart (the ground both reach), and for
/// one with a queued order while a forced jump is aimed (from its last way point); and on level ground, everywhere, for one
/// and for two. None with a 'Mech that can't jump among them, where two share no ground, or with V alone; and none of the
/// weapons' rings with it. A still selection's dashes are worked out once, and lie where they were on the ground as the view
/// scrolls and zooms; a walking one's go from one number to another half as often as its edge's length would have them, or
/// less. With --shots, each.
/// </summary>
TEST_CASE_ISOLATED(
    "jump ring: on hills its edge is where the click's own check stops accepting the jump, all the way round")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t HillsMission = 12;
    constexpr int WindowWidth = 1920;
    constexpr int WindowHeight = 1080;
    // The whole ring on the picture, wherever its 'Mech stands on it.
    constexpr float Lines = 1440.0f;
    constexpr float FrameSeconds = 1.0f / 15.0f;
    constexpr uint8_t LeadJets = 4;
    constexpr uint8_t MateJets = 3;
    MCTestGame::BootOptions.WindowWidth = WindowWidth;
    MCTestGame::BootOptions.WindowHeight = WindowHeight;
    MCTestGame::BootOptions.FixedZoomHeight = Lines;
    MCRenderer::RequestGpuDrawing(MCGpuDrawing::Off);
    REQUIRE(MCTestGame::StartMission(HillsMission));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface != nullptr);
    const auto lead = std::dynamic_pointer_cast<MCBattleMech>(GetMoverFromPartId(MCMover::FirstPartId));
    const auto mate = std::dynamic_pointer_cast<MCBattleMech>(GetMoverFromPartId(MCMover::FirstPartId + 1));
    REQUIRE(lead != nullptr);
    REQUIRE(mate != nullptr);
    lead->NumJumpJets = LeadJets;
    mate->NumJumpJets = MateJets;
    GJumpRing = 1;

    const auto select = [&iface](std::initializer_list<int32_t> parts)
    {
        iface->ClearMechSelection();

        for (const int32_t part : parts)
        {
            iface->SelectMech(part);
            iface->CommandParser->AddSubject(part);
        }
    };

    const auto shown = [] { return MCRangeRings::Shown(MCRingKind::Jump); };
    const auto putAt = [](MCBattleMech& mech, float x, float y)
    {
        MCVector3D at(x, y, 0.0f);
        at.Z = MCTerrain::GetTerrainElevation(at);
        mech.SetPosition(at);
    };

    const auto settle = [&]
    {
        Eye()->ChangeTarget(lead, true);

        for (int32_t frame = 0; frame < 3; frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }
    };

    // One 'Mech. V alone shows none; J, held, the jump's alone.
    select({lead->PartId});
    settle();
    GRangeRings = RangeRingsHold;
    CHECK(!shown());
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, true, SDL_KMOD_NONE);
    CHECK(MCRangeRings::Shown());
    CHECK(!shown());
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, false, SDL_KMOD_NONE);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_J, true, SDL_KMOD_NONE);
    CHECK(iface->CurrentMode() == MCInterfaceMode::Jump);
    CHECK(shown());
    CHECK(!MCRangeRings::Shown());
    settle();
    CheckEdgeIsTheClicks(*iface, OnHills);
    MCScreenInput::SaveShot("jump_ring_one", MCScreenInput::ScreenHash());
    // The hills bring it in somewhere from the circle it is on level ground.
    constexpr float BroughtIn = 8.0f;
    CHECK(MostShort(lead->GetPosition(), lead->GetJumpRange()) > BroughtIn);

    // Standing still, and the view scrolled or zoomed: the dashes worked out before, where they were on the ground.
    {
        constexpr float ScrollPixels = 6.0f;
        const uint64_t rebuilds = MCRangeRings::Rebuilds(MCRingKind::Jump);
        MCTestGame::RunFrame(FrameSeconds);
        const std::vector<MCRangeRings::MCRingLine> dashes = OnGround(JumpLines());
        Eye()->ScrollCamera(ScrollPixels, ScrollPixels);
        MCTestGame::RunFrame(FrameSeconds);
        CHECK_EQ(MCRangeRings::Rebuilds(MCRingKind::Jump), rebuilds);
        CHECK(!SameLines(JumpLines(), OnGround(JumpLines())));
        CHECK(SameLines(OnGround(JumpLines()), dashes));

        for (const float zoom : {MCViewWindow::ZoomClosest, MCViewWindow::ZoomFurthest, Lines})
        {
            MCTest::Scope scope(std::format("{} lines of the world", zoom));
            const float halfWas = Eye()->HalfHeight;
            MCFixedZoomHeight = zoom;
            MCTestGame::RunFrame(FrameSeconds);
            MCTestGame::RunFrame(FrameSeconds);
            CHECK(Eye()->HalfHeight != halfWas);
            CHECK_EQ(MCRangeRings::Rebuilds(MCRingKind::Jump), rebuilds);
            CHECK(SameLines(OnGround(JumpLines()), dashes));
        }

        Eye()->ScrollCamera(-ScrollPixels, -ScrollPixels);
        MCTestGame::RunFrame(FrameSeconds);
        CHECK_EQ(MCRangeRings::Rebuilds(MCRingKind::Jump), rebuilds);
        CHECK(JumpLines() == MCRangeRings::Lines(*Eye(), false, MCRingKind::Jump));
    }

    // Walking over them: the number of dashes goes from one to the next less often than its edge's length would have it.
    {
        const MCVector3D from = lead->GetPosition();
        const auto dashesNow = [](bool kept)
        { return DashesOf(MCRangeRings::Lines(*Eye(), kept, MCRingKind::Jump)).size(); };
        size_t kept = dashesNow(true);
        size_t fitting = dashesNow(false);
        int32_t keptChanges = 0;
        int32_t fittingChanges = 0;
        constexpr int32_t Steps = 400;
        constexpr float StepLength = 3.0f;

        for (int32_t step = 1; step <= Steps; step++)
        {
            putAt(*lead, from.X + StepLength * static_cast<float>(step), from.Y);
            const size_t keptBefore = std::exchange(kept, dashesNow(true));
            const size_t fittingBefore = std::exchange(fitting, dashesNow(false));
            keptChanges += kept != keptBefore ? 1 : 0;
            fittingChanges += fitting != fittingBefore ? 1 : 0;
        }

        MCTest::Scope scope(
            std::format("{} changes of the number, {} of the one that fits", keptChanges, fittingChanges));
        CHECK(keptChanges > 0);
        CHECK(keptChanges * 2 <= fittingChanges);
        putAt(*lead, from.X, from.Y);
    }

    // Two apart: the ground both reach.
    select({lead->PartId, mate->PartId});
    settle();
    CheckEdgeIsTheClicks(*iface, OnHills);
    MCScreenInput::SaveShot("jump_ring_two", MCScreenInput::ScreenHash());

    // One of them without jets: none.
    mate->NumJumpJets = 0;
    CHECK(shown());
    CHECK(JumpLines().empty());
    mate->NumJumpJets = MateJets;
    CHECK(!JumpLines().empty());

    // Too far apart to share any ground: none.
    const MCVector3D matesPlace = mate->GetPosition();
    const float tooFar = lead->GetJumpRange() + mate->GetJumpRange() + MCTerrain::MetersPerVertex;
    putAt(*mate, lead->GetPosition().X - tooFar, lead->GetPosition().Y);
    CHECK(JumpLines().empty());
    putAt(*mate, matesPlace.X, matesPlace.Y);

    // Level ground alone in reach: the edge is the click's everywhere.
    {
        const MCVector3D leadsPlace = lead->GetPosition();
        const std::optional<MCVector2D> level = LevelPlace(lead->GetJumpRange());
        REQUIRE(level.has_value());
        select({lead->PartId});
        putAt(*lead, level->X, level->Y);
        settle();
        CheckEdgeIsTheClicks(*iface, OnLevelGround);
        MCScreenInput::SaveShot("jump_ring_level", MCScreenInput::ScreenHash());

        // Two there, the mate a little way off and further (all the ground both reach is level): the corners where their
        // ranges cross are the click's too.
        select({lead->PartId, mate->PartId});

        for (const float apart : {0.5f, 1.0f, 1.4f})
        {
            MCTest::Scope scope(std::format("the mate {} of the lead's range away", apart));
            putAt(*mate, level->X + lead->GetJumpRange() * apart, level->Y);
            settle();
            CheckEdgeIsTheClicks(*iface, TwoOnLevelGround);
            MCScreenInput::SaveShot(std::format("jump_ring_level_two_{}", apart), MCScreenInput::ScreenHash());
        }

        putAt(*mate, matesPlace.X, matesPlace.Y);
        select({lead->PartId});
        putAt(*lead, leadsPlace.X, leadsPlace.Y);
        settle();
    }

    // A queued order: a jump forced from there is aimed from its point, a plain one from where the 'Mech stands.
    select({lead->PartId});
    const std::vector<MCRangeRings::MCRingLine> fromHere = JumpLines();
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_J, false, SDL_KMOD_NONE);
    CHECK(!shown());
    constexpr float WayPointAway = 160.0f;
    const auto queueMove = [&lead](float x, float y)
    {
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
        MCWayPathPoint wayPoint;
        wayPoint.Location = lead->GetPosition();
        wayPoint.Location.X += x;
        wayPoint.Location.Y += y;
        wayPoint.Location.Z = MCTerrain::GetTerrainElevation(wayPoint.Location);
        order.InitWayPath(std::span(&wayPoint, 1));
        order.Pack();
        REQUIRE_EQ(lead->GetPilot()->AddQueuedTacOrder(order), 0);
        return wayPoint.Location;
    };

    queueMove(-WayPointAway, 0.0f);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_J, true, SDL_KMOD_NONE);
    CHECK(JumpLines() == fromHere);
    iface->ForcingOrder = true;
    CHECK(JumpLines() != fromHere);
    CheckEdgeIsTheClicks(*iface, OnHills);

    // Two more queued behind the one under way: from the last of them (the ring and the click ask the same function, so
    // its point is checked itself).
    {
        queueMove(0.0f, WayPointAway);
        const MCVector3D last = queueMove(0.0f, -WayPointAway);
        std::vector<MCJumpReach> jumps;
        iface->SelectionJumps(true, jumps);
        REQUIRE_EQ(jumps.size(), size_t{1});
        CHECK_EQ(jumps.front().From.X, last.X);
        CHECK_EQ(jumps.front().From.Y, last.Y);
        CHECK_EQ(jumps.front().From.Z, last.Z);
    }

    iface->ForcingOrder = false;

    // The option off: none, however long J is held.
    GJumpRing = 0;
    CHECK(!shown());
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_J, false, SDL_KMOD_NONE);
    MCInput::SetCapture();
    GRangeRings = RangeRingsOff;
}

/// <summary>
/// Mission 1 on the CPU: the jump ring is there while a jump is aimed and drawn on the ground, whichever way it was picked
/// (J, the command palette's button), and gone as the aim ends: by the click that gives the jump, by Escape, and by a
/// key that picks another selection. While J stays held over a new selection the ring is the new one's, and V, tapped over
/// an aim, shows the weapons' rings with it and leaves it as it was.
/// </summary>
TEST_CASE_ISOLATED("jump ring: it shows while a jump is aimed, and goes with a click, Escape or a new selection")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr float FrameSeconds = 1.0f / 15.0f;
    constexpr uint8_t Jets = 4;
    MCRenderer::RequestGpuDrawing(MCGpuDrawing::Off);
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface != nullptr);

    for (int32_t part = MCMover::FirstPartId; part < MCMover::FirstPartId + 3; part++)
    {
        if (const auto mech = std::dynamic_pointer_cast<MCBattleMech>(GetMoverFromPartId(part)); mech != nullptr)
        {
            mech->NumJumpJets = Jets;
        }
    }

    const std::shared_ptr<MCMover> lead = GetMoverFromPartId(MCMover::FirstPartId);
    REQUIRE(lead != nullptr);
    iface->ClearMechSelection();
    iface->SelectMech(lead->PartId);
    iface->CommandParser->AddSubject(lead->PartId);
    Eye()->ChangeTarget(lead, true);
    GJumpRing = 1;
    const float zoomWas = MCFixedZoomHeight;
    MCFixedZoomHeight = MCViewWindow::ZoomFurthest;

    for (int32_t settle = 0; settle < 4; settle++)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    const auto shown = [] { return MCRangeRings::Shown(MCRingKind::Jump); };
    // How much of the ring's edge shows its colour on the world's picture.
    const auto shareDrawn = [&](std::span<const MCRangeRings::MCRingLine> lines)
    {
        const std::shared_ptr<MCViewWindow> view = Eye()->View();
        const std::span<const uint8_t> world = view->WorldWindow->Bytes();
        int32_t drawn = 0;

        for (const MCRangeRings::MCRingLine& line : lines)
        {
            const auto x = static_cast<int32_t>(std::lround(line.From.X));
            const auto y = static_cast<int32_t>(std::lround(line.From.Y));
            const bool on = x >= 0 && x < view->WorldWidth() && y >= 0 && y < view->WorldHeight();
            drawn += on && world[static_cast<size_t>(y) * static_cast<size_t>(view->WorldWidth()) +
                                 static_cast<size_t>(x)] == MCRangeRings::JumpRingColor()
                         ? 1
                         : 0;
        }

        return static_cast<float>(drawn) / static_cast<float>(std::max(lines.size(), size_t{1}));
    };

    constexpr float MostDrawn = 0.75f;
    constexpr float NoneDrawn = 0.1f;

    // J held, then let go.
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_J, true, SDL_KMOD_NONE);
    MCTestGame::RunFrame(FrameSeconds);
    CHECK(shown());
    const std::vector<MCRangeRings::MCRingLine> leads = JumpLines();
    CHECK(shareDrawn(leads) >= MostDrawn);
    MCScreenInput::SaveShot("jump_ring_on", MCScreenInput::ScreenHash());

    // Another selected with J still down: the ring is theirs.
    iface->ClearMechSelection();
    iface->SelectMech(lead->PartId + 1);
    iface->CommandParser->AddSubject(lead->PartId + 1);
    CHECK(shown());
    CHECK(JumpLines() != leads);
    iface->ClearMechSelection();
    CHECK(JumpLines().empty());
    iface->SelectMech(lead->PartId);
    iface->CommandParser->AddSubject(lead->PartId);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_J, false, SDL_KMOD_NONE);
    MCTestGame::RunFrame(FrameSeconds);
    CHECK(!shown());
    CHECK(shareDrawn(leads) <= NoneDrawn);

    // Escape with J held: the pause comes up and the aim is over, the menu gone too.
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_J, true, SDL_KMOD_NONE);
    CHECK(shown());
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    CHECK(!shown());
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    MCTestGame::RunFrame(FrameSeconds);
    CHECK(!shown());

    // V tapped over an aim: the weapons' rings come and go beside it, and it stays, J's until J is let go and the palette's
    // until its click. Red before: V let go ended the aim, as any key does, and the next click walked.
    GRangeRings = RangeRingsHold;
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_J, true, SDL_KMOD_NONE);
    MCScreenInput::RealKey(SDL_SCANCODE_V);
    CHECK(shown());
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_J, false, SDL_KMOD_NONE);
    CHECK(!shown());
    iface->SetOneShotMode(MCInterfaceMode::Jump);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, true, SDL_KMOD_NONE);
    MCTestGame::RunFrame(FrameSeconds);
    CHECK(MCRangeRings::Shown());
    CHECK(shown());
    CHECK(shareDrawn(JumpLines()) >= MostDrawn);
    // The weapons' rings one unbroken line each, the jump's in dashes.
    CHECK_EQ(DashesOf(MCRangeRings::Lines(*Eye(), true)).size(), MCRangeRings::RingsOf(*lead).size());
    CHECK(DashesOf(JumpLines()).size() > MCRangeRings::RingsOf(*lead).size());
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, false, SDL_KMOD_NONE);
    CHECK(!MCRangeRings::Shown());
    CHECK(shown());
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    CHECK(!shown());

    // Ctrl held too, for a jump to queue: V works the same, unless Ctrl+V is another command's. Red before: it showed no
    // rings, and let go ended the aim, so the next click queued a walk.
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_LCTRL, true, SDL_KMOD_LCTRL);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_J, true, SDL_KMOD_LCTRL);
    CHECK(iface->ForcingOrder);
    CHECK(shown());
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, true, SDL_KMOD_LCTRL);
    CHECK(MCRangeRings::Shown());
    CHECK(shown());
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, false, SDL_KMOD_LCTRL);
    CHECK(!MCRangeRings::Shown());
    CHECK(shown());
    uint32_t& otherKey = iface->Keys[static_cast<size_t>(MCKeyCommand::Unbound)];
    const uint32_t otherKeyWas = std::exchange(otherKey, RingsKey | KeyCtrl);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, true, SDL_KMOD_LCTRL);
    CHECK(!MCRangeRings::Shown());
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_V, false, SDL_KMOD_LCTRL);
    otherKey = otherKeyWas;
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_J, false, SDL_KMOD_LCTRL);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_LCTRL, false, SDL_KMOD_NONE);
    CHECK(!shown());
    CHECK(!iface->ForcingOrder);
    GRangeRings = RangeRingsOff;

    // The palette's button, then a key that selects (F1, the first lance): its key-up ends the aim.
    iface->SetOneShotMode(MCInterfaceMode::Jump);
    MCTestGame::RunFrame(FrameSeconds);
    CHECK(shown());
    MCScreenInput::RealKey(SDL_SCANCODE_F1);
    CHECK(!shown());

    // The palette's button, then the click that gives the jump.
    iface->ClearMechSelection();
    iface->SelectMech(lead->PartId);
    iface->CommandParser->AddSubject(lead->PartId);
    iface->SetOneShotMode(MCInterfaceMode::Jump);
    MCTestGame::RunFrame(FrameSeconds);
    CHECK(shown());
    std::optional<MCVector2D> spot;

    for (float x = lead->GetPosition().X - lead->GetJumpRange() / 2.0f;
         x < lead->GetPosition().X + lead->GetJumpRange() / 2.0f && !spot.has_value();
         x += MCTerrain::MetersPerVertexDivMapcellDim)
    {
        MCVector3D at(x, lead->GetPosition().Y, 0.0f);
        at.Z = MCTerrain::GetTerrainElevation(at);
        const MCVector2D onScreen = MCMainView()->WorldToScreen(Eye()->Project(at));

        if (iface->CanSelectionJumpTo(at, nullptr, false) &&
            ScreenWindow()->FindObject(static_cast<int32_t>(onScreen.X), static_cast<int32_t>(onScreen.Y)) ==
                MCMainView())
        {
            spot = onScreen;
        }
    }

    REQUIRE(spot.has_value());
    MCScreenInput::RealClick(static_cast<int32_t>(spot->X), static_cast<int32_t>(spot->Y));
    CHECK(!shown());
    MCFixedZoomHeight = zoomWas;
    MCInput::SetCapture();
    GJumpRing = 0;
}
