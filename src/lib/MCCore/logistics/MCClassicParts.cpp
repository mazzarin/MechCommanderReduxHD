#include "stdafx.h"
#include "logistics/MCClassicParts.h"
#include "logistics/MCCoopSession.h"
#include "MCPort.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "logistics/MCCampaignMenu.h"
#include "gui/MCGuiSystem.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCSmuti.h"
#include "main/MCGamePaths.h"
#include "main/MCGameStrings.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "mission/MCMission.h"
#include "object/MCMasterComponent.h"
#include "sound/MCSoundSystem.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlGameFonts.h"
#include "ui/MCRmlModel.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>

namespace
{
    using namespace MCClassicTokens::Colour;
    using namespace MCClassicTokens::Screen;
    using namespace MCClassicTokens::Scroll;
    using namespace MCClassicTokens::Tile;
    using namespace MCClassicTokens::Rating;
    using namespace MCClassicTokens::Blink;
    using namespace MCClassicTokens::UnitRow;
    using namespace MCClassicTokens::Parts;

    constexpr std::string_view ArtScheme = "art:logart/";
    constexpr std::string_view MechTileArt = "art:logart/lscupm00";
    constexpr std::string_view VehicleTileArt = "art:logart/lscupv00";
    constexpr std::string_view NoPilotPicture = "art:pilot{:02}";
    constexpr std::string_view NoPilotPortrait = "art:logart/pilot{:02}";

    /// <summary>The weapon list's ranges (by long range) and its headings' strings.</summary>
    constexpr int ListCount = 4;
    constexpr uint32_t ShortTitle = 0x55;
    constexpr uint32_t MediumTitle = 0x50;
    constexpr uint32_t LongTitle = 0x6d;
    constexpr uint32_t SensorTitle = 0x6f;
    constexpr char ShortGlyph = 0x1d;
    constexpr char MediumGlyph = 0x1e;
    constexpr char LongGlyph = 0x1f;
    constexpr char InnerSphereGlyphs = 0x5e;
    constexpr int ClanTech = 1;
    constexpr int StringBuffer = 0xfe;

    /// <summary>The briefing box's block's art and its tonnage's string.</summary>
    constexpr std::string_view BriefingBase = "art:logart/lsbbkm00";
    constexpr std::array<std::string_view, 3> ChassisNames = {"lscflma", "lscflmw", "lscflmj"};
    constexpr uint32_t TonnageString = 0x4e;
    constexpr std::string_view ItemsOff = "art:logart/lsrupm06";
    constexpr std::string_view StructureOff = "art:logart/lsrupm07";

    /// <summary>The 'MECH BAY's 'Mech row's art (release 12's MCMechRepairBlock::DrawRow).</summary>
    constexpr std::string_view RepairBase = "art:logart/lsrupm00";
    constexpr int RepairButtonsLeft = MCMechBay::KnobLeft;
    constexpr std::string_view ItemsOn = "art:logart/lsrupm01";
    constexpr std::string_view StructureOn = "art:logart/lsrupm02";
    constexpr std::string_view ItemsPressed = "art:logart/lsrupm03";
    constexpr std::string_view StructurePressed = "art:logart/lsrupm04";
    constexpr std::string_view LiftedPilotArt = "art:logart/lsrupm10";

    /// <summary>A vehicle's row's art (release 12's MCVehicleRepairBlock::PaintRow) in the 'MECH BAY and the briefing box.</summary>
    constexpr std::string_view VehicleRepairBase = "art:logart/lsrupv00";
    constexpr std::string_view VehicleBriefingBase = "art:logart/lsbbkv00";
    constexpr std::string_view VehicleNameArt = "art:logart/lscflv{:02}";
    constexpr std::string_view VehicleMaskArt = "art:logart/vmask{:02}";
    constexpr uint32_t VehicleTonnageString = 0x53;
    constexpr int VehicleLocations = 5;

    /// <summary>Release 12's RepairShade of the share left: 0 none, 1 from 76%, 2 from 51%, 3 from 26%, 4 under.</summary>
    int RepairShade(uint32_t current, uint32_t maximum)
    {
        const uint32_t percent = maximum == 0 ? 0 : current * 100 / maximum;
        return percent >= 0x33 ? (percent < 0x4c ? 2 : 1) : (percent >= 0x1a ? 3 : (percent != 0 ? 4 : 0));
    }

    /// <summary>
    /// <paramref name="vehicle"/>'s damage diagram as release 12's DrawDamageDiagram drew it: each location's armour
    /// frame in its shade's colour, in passes by shade (a later shade over an earlier).
    /// </summary>
    std::string VehicleDiagramSource(const MCLogVehicle& vehicle)
    {
        std::string frames;

        for (int pass = 0; pass < static_cast<int>(MCRmlArt::ClassicArmourShades.size()); ++pass)
        {
            for (int location = 0; location < VehicleLocations; ++location)
            {
                const auto at = static_cast<size_t>(location);

                if (RepairShade(vehicle.CurArmorPoints[at], vehicle.MaxArmorPoints[at]) != pass)
                {
                    continue;
                }

                frames += std::format("{}{}:{:02x}", frames.empty() ? "" : ",", location,
                                      MCRmlArt::ClassicArmourShades[static_cast<size_t>(pass)]);
            }
        }

        return std::format("{}vr1{:02}/{}/{:02x}", MCRmlArt::ClassicShapesScheme, vehicle.NameIndex, frames,
                           MCRmlArt::ClassicArmourDrawn);
    }

    /// <summary>The pilot's ranks, skills and description in the block (release 12's PaintPilot).</summary>
    constexpr uint32_t FirstRank = 0x70;
    constexpr int Ranks = 4;
    constexpr std::array<std::pair<size_t, int>, 4> SkillBars = {
        {{3, SkillBarTops[0]}, {0, SkillBarTops[1]}, {1, SkillBarTops[2]}, {2, SkillBarTops[3]}}};
    /// <summary>A description's first font, %fc4, made %fc9 (the blue drop font: release 12's PrepareInfoDescription).</summary>
    constexpr size_t DescriptionFontAt = 3;
    constexpr char DescriptionFont = '9';

    /// <summary>The battle rating's gauge's art (release 12's PaintBR).</summary>
    constexpr std::string_view RatingArt = "art:logart/lsrupm09";

    /// <summary>The three sliders' tracks and knob's art (release 12's PaintSlider).</summary>
    constexpr std::string_view SliderTrackFormat = "art:logart/lsrupm{}";
    constexpr int FirstSliderArt = 0xb;
    constexpr std::string_view KnobArt = "art:logart/lsrupm05";

    std::string Without(std::string_view picture, std::string_view ending)
    {
        std::string name(picture);

        if (name.size() > ending.size() && std::equal(ending.rbegin(), ending.rend(), name.rbegin(),
                                                      [](char a, char b) { return a == std::tolower(b); }))
        {
            name.resize(name.size() - ending.size());
        }

        std::ranges::replace(name, '\\', '/');
        return name;
    }

    uint8_t StatusColour(float status)
    {
        return !(status < GoodStatus) ? Good : (status > FairStatus ? Fair : Poor);
    }

    /// <summary>Release 12's PaintStatusBar: the 'Mech's status along the block's top.</summary>
    void PaintStatusBar(MCPainter& painter, float status, bool repairLayout)
    {
        const int left = repairLayout ? RepairStatusLeft : BriefingStatusLeft;
        const int right = repairLayout ? RepairStatusRight : BriefingStatusRight;

        for (int y = StatusBarTop; y <= StatusBarBottom; ++y)
        {
            painter.Line(left, y, right, y, BoxTrack);
        }

        if (status == 0.0f)
        {
            return;
        }

        const auto end = static_cast<int32_t>(static_cast<double>(status) * StatusBarSpan +
                                              (repairLayout ? RepairStatusFrom : BriefingStatusFrom));

        for (int y = StatusBarTop; y <= StatusBarBottom; ++y)
        {
            painter.Line(left, y, end, y, StatusColour(status));
        }
    }

    /// <summary>Release 12's PaintPilot: the status bar, the portrait, the callsign, rank, skills and health.</summary>
    void PaintPilot(MCPainter& painter, const MCLogMech& mech, float status, bool repairLayout)
    {
        const std::shared_ptr<MCLogWarrior> warrior = MCClassicParts::PilotOf(mech);
        PaintStatusBar(painter, status, repairLayout);
        const std::string portrait = warrior == nullptr ? std::format(NoPilotPortrait, mech.PilotIndex)
                                                        : MCClassicParts::PortraitSource(warrior->Picture);
        painter.Picture(PortraitLeft, PortraitTop, PortraitSize, PortraitSize, portrait);

        if (warrior == nullptr)
        {
            return;
        }

        painter.Text(CallsignLeft, CallsignTop, *YellowDropFont, warrior->Callsign);
        // An out-of-range rank shows the portrait's file name, which the text buffer last held.
        const std::string rank = warrior->Rank >= 0 && warrior->Rank < Ranks
                                     ? LoadGameString(FirstRank + static_cast<uint32_t>(warrior->Rank), StringBuffer)
                                     : std::format("{}logart\\{}", ArtPath, warrior->Picture);
        painter.Text(CallsignLeft, RankTop, *YellowDropFont, rank);

        for (const auto& [skill, top] : SkillBars)
        {
            MCClassicParts::PaintSkillBar(painter, warrior->Skills[skill], SkillLeft, top, SkillWidth);
        }

        MCClassicParts::PaintPips(painter, PipLeft, PipTop, static_cast<int32_t>(warrior->Health));
    }

    /// <summary>Release 12's PaintBR: the battle rating's gauge, the pilot's modifier on it.</summary>
    void PaintRating(MCPainter& painter, const MCLogMech& mech)
    {
        const int32_t rating = mech.BattleRating;
        const auto clamped = static_cast<int32_t>(rating > MostRating ? MostRating : static_cast<double>(rating));
        const auto bar = static_cast<int32_t>(static_cast<double>(clamped) * (1.0 / MostRating) * RatingPixels);
        painter.Picture(RatingLeft, RatingTop, RatingWidth, RatingHeight, RatingArt);
        const int barTop = RatingBodyBottom - bar;
        painter.Line(RatingBarLeft, RatingBottomLine, RatingBarRight, RatingBottomLine, BarDark);
        painter.Line(RatingBarLeft, barTop, RatingBarRight, barTop, BarLight);
        const int top0 = RatingBottomLine - bar;
        painter.Line(RatingEdgeLeft, RatingBodyBottom, RatingEdgeLeft, top0, BarLight);
        painter.Line(RatingEdgeRight, RatingBodyBottom, RatingEdgeRight, top0, BarDark);

        for (int x = RatingBarLeft; x <= RatingBarRight; ++x)
        {
            painter.Line(x, RatingBodyBottom, x, top0, BarMid);
        }

        painter.Line(RatingBarLeft, RatingCapLine - bar, RatingBarRight, RatingCapLine - bar, Black);
        painter.Pixel(RatingEdgeLeft, barTop, Black);
        painter.Pixel(RatingEdgeRight, barTop, Black);
        const int32_t modifier = mech.PilotModifier;

        if (modifier > 0)
        {
            // A good pilot: a red extension on top (up to the 18010 mark, and at least 7 pixels down from the top).
            const double extra =
                clamped + modifier <= MostRating ? static_cast<double>(modifier) : MostRating - clamped;
            const auto added = static_cast<int32_t>(static_cast<double>(static_cast<int32_t>(extra)) *
                                                    (1.0 / MostRating) * RatingPixels);
            int extensionTop = RatingBottomLine - added - bar;

            if (extensionTop < ExtensionMinTop)
            {
                extensionTop = ExtensionShortTop - bar;
            }

            if (extensionTop != 0)
            {
                painter.Line(RatingEdgeLeft, barTop, RatingEdgeLeft, extensionTop, ExtensionEdge);

                for (int x = RatingBarLeft; x <= RatingBarRight; ++x)
                {
                    painter.Line(x, barTop, x, extensionTop, ExtensionMid);
                }

                painter.Line(RatingEdgeRight, barTop, RatingEdgeRight, extensionTop, ExtensionDark);
                painter.Line(RatingBarLeft, extensionTop - 1, RatingBarRight, extensionTop - 1, ExtensionEdge);
            }
        }
        else if (modifier < 0)
        {
            // A poor pilot: the top of the bar turns dark.
            int taken = ~static_cast<int32_t>(static_cast<double>(modifier) * (1.0 / MostRating) * RatingPixels);
            taken = std::min(taken, bar);

            if (taken != 0)
            {
                painter.Line(RatingBarLeft, barTop, RatingBarRight, barTop, TonsLow);
                const int bottom = taken - bar + RatingBottomLine;
                painter.Line(RatingEdgeLeft, top0, RatingEdgeLeft, bottom, TonsLow);

                for (int x = RatingBarLeft; x <= RatingBarRight; ++x)
                {
                    painter.Line(x, top0, x, bottom, TonsMid);
                }

                painter.Line(RatingEdgeRight, top0, RatingEdgeRight, bottom, TonsTop);
            }
        }
    }

    /// <summary>Release 12's PaintSlider: a repair slider's track, the parts repaired, the knob.</summary>
    void PaintSlider(MCPainter& painter, const MCLogMech& mech, int slider, bool briefing)
    {
        const MCMechBay::MCKnobs knobs = MCMechBay::KnobsOf(mech);
        const std::array<int, 3> starts = {knobs.ArmorStart, knobs.InternalStart, knobs.EngineStart};
        const std::array<int, 3> positions = {mech.RepairSliders.Armor, mech.RepairSliders.Internal,
                                              mech.RepairSliders.Engine};
        const int start = starts[static_cast<size_t>(slider)];
        const int position = positions[static_cast<size_t>(slider)];
        const int y = SliderTops[static_cast<size_t>(slider)];
        painter.Picture(briefing ? ButtonsLeft : MCMechBay::KnobLeft, y, SliderTrackWidth, SliderTrackHeight,
                        std::format(SliderTrackFormat, slider + FirstSliderArt));
        // The track left of the knob: the part repaired before (grey), then the part repaired by this drag (red).
        const int shift = briefing ? BriefingShift : 0;

        if (SliderReachStart < position)
        {
            const int left = shift + SliderReachStart;
            const int startX = start + shift;

            if (left < startX - 1)
            {
                painter.Line(left, y + SliderTopRow, startX - 1, y + SliderTopRow, BarLight);

                for (int row = y + SliderBodyFirstRow; row <= y + SliderBodyLastRow; ++row)
                {
                    painter.Line(left, row, startX - 1, row, BarMid);
                }

                painter.Line(left, y + SliderBottomRow, startX - 1, y + SliderBottomRow, BarDark);
                painter.Line(shift + SliderReachEdge, y + SliderBodyFirstRow, shift + SliderReachEdge,
                             y + SliderBodyLastRow, BarLight);
            }

            if (start < position)
            {
                const int right = shift - 1 + position;
                const int from = startX < SliderReachStart ? SliderReachStart : startX;
                painter.Line(from, y + SliderTopRow, right, y + SliderTopRow, ExtensionEdge);

                for (int row = y + SliderBodyFirstRow; row <= y + SliderBodyLastRow; ++row)
                {
                    painter.Line(from, row, right, row, ExtensionMid);
                }

                painter.Line(from, y + SliderBottomRow, right, y + SliderBottomRow, DragDark);
                painter.Line(from - 1, y + SliderBodyFirstRow, from - 1, y + SliderBodyLastRow, ExtensionEdge);
            }
        }

        painter.Picture(shift + position, y, KnobWidth, KnobHeight, KnobArt);
    }
}

std::shared_ptr<MCLogWarrior> MCClassicParts::PilotOf(const MCLogMech& mech)
{
    std::shared_ptr<MCLogWarrior> warrior;

    if (!mech.LocalPart)
    {
        warrior = mech.NetworkPilot.lock();
    }
    else if (GlobalLog() != nullptr && GlobalLog()->AssignedWarriorList != nullptr)
    {
        GlobalLog()->AssignedWarriorList->GetWarriorInfo(mech.PilotIndex, warrior);
    }

    return warrior;
}

std::string MCClassicParts::PortraitSource(std::string_view picture)
{
    return std::string(ArtScheme) + Without(picture, ".tga");
}

void MCClassicParts::PaintSkillBar(MCPainter& painter, int32_t value, int x, int y, int width)
{
    const int right = x + width;
    painter.Line(x, y, right - 1, y, SkillWell);
    painter.Line(x, y + SkillBodyTop, x, y + SkillBodyBottom, SkillWell);
    painter.Line(x + 1, y + SkillBottomRow, right - 1, y + SkillBottomRow, SkillWellLow);
    painter.Line(right, y + SkillBodyTop, right, y + SkillBodyBottom, SkillWellLow);
    painter.Line(x + 1, y + SkillBodyTop, right - 1, y + SkillBodyTop, SkillWellMid);
    painter.Line(x + 1, y + SkillBodyBottom, right - 1, y + SkillBodyBottom, SkillWellMid);

    if (value == 0)
    {
        return;
    }

    const double scale =
        static_cast<double>(width) / (static_cast<double>(MaxPilotSkill) - static_cast<double>(MinPilotSkill));
    const int end = static_cast<int32_t>((static_cast<double>(value) - static_cast<double>(MinPilotSkill)) * scale) + x;
    painter.Line(x + 1, y, end - 1, y, BarLight);
    painter.Line(x, y + SkillBodyTop, x, y + SkillBodyBottom, BarLight);
    painter.Line(x + 1, y + SkillBottomRow, end - 1, y + SkillBottomRow, BarDark);
    painter.Line(end, y + SkillBodyTop, end, y + SkillBodyBottom, BarDark);
    painter.Line(x + 1, y + SkillBodyTop, end - 1, y + SkillBodyTop, BarMid);
    painter.Line(x + 1, y + SkillBodyBottom, end - 1, y + SkillBodyBottom, BarMid);
    painter.Line(end + 1, y + SkillBodyTop, end + 1, y + SkillBodyBottom, Black);
    painter.Pixel(end, y, Black);
    painter.Pixel(end, y + SkillBottomRow, Black);
}

uint64_t MCClassicParts::NowMs()
{
    return SDL_GetTicks();
}

void MCClassicParts::PlayPilotSpeech(const std::string& audio, int32_t speech)
{
    if (const std::shared_ptr<MCSoundSystem> sound = SoundSystem(); sound != nullptr)
    {
        sound->PlayPilotSpeech(audio, speech);
    }
}

void MCClassicParts::PlayPilotPicked(const std::string& audio, const std::string& callsign)
{
    if (const std::shared_ptr<MCSoundSystem> sound = SoundSystem(); sound != nullptr)
    {
        sound->PlayPilotPicked(audio, callsign);
    }
}

void MCClassicParts::PaintIconEdge(MCPainter& painter, int width, int height)
{
    painter.Line(0, 0, width - 1, 0, IconEdge);
    painter.Line(0, 1, 0, height - 2, IconEdge);
    painter.Line(width - 1, 1, width - 1, height - 2, IconEdge);
    painter.Line(0, height - 1, width - 1, height - 1, IconEdge);
}

void MCClassicParts::PaintPips(MCPainter& painter, int x, int y, int pips)
{
    for (; pips > 0; --pips)
    {
        painter.Pixel(x, y, PipLight);
        painter.Pixel(x + 1, y, PipLight);
        painter.Pixel(x + 1, y + 1, PipDark);
        painter.Pixel(x, y + 1, PipLight);
        x += PipStep;
    }
}

int MCClassicParts::MCRunPlaces::LeftOf(const MCSmuti::MCRun& run, MCRmlGameFonts::MCPart part)
{
    // Letters as large as their place: where the formatter put them.
    if (run.Font == nullptr || MCRmlGameFonts::Lettering(part).Share == 1.0f)
    {
        return run.X;
    }

    const int width = run.Font->Width(run.Text);
    const int shown = MCRmlGameFonts::WidthShown(width, part);
    const bool goesOn = _Line == run.Y && _End == run.X;
    const int left = goesOn ? _ShownEnd : run.X + (run.Centred ? (width - shown) / 2 : 0);
    _Line = run.Y;
    _End = run.X + width;
    _ShownEnd = left + shown;
    return left;
}

void MCClassicParts::PaintDescription(MCPainter& painter, std::string_view description, int x, int y, int width,
                                      int height)
{
    if (description.empty())
    {
        return;
    }

    std::string text(description);

    if (text.size() > DescriptionFontAt)
    {
        text[DescriptionFontAt] = DescriptionFont;
    }

    std::vector<MCSmuti::MCRun> runs;
    MCSmuti& formatter = GuiSystem().TextFormatter;
    formatter.Runs = runs;
    formatter.Process(text, std::nullopt, width, 0);
    formatter.Runs.reset();
    MCPainter view = painter.Clipped(x, y, width, height).At(x, y);

    MCRunPlaces places;

    for (const MCSmuti::MCRun& run : runs)
    {
        if (run.Font != nullptr)
        {
            view.Text(places.LeftOf(run, view.Part()), run.Y, *run.Font, run.Text);
        }
    }
}

void MCClassicParts::PaintTile(MCPainter& painter, const MCLogPart& part, bool framed)
{
    const bool isMech = part.PartType == MCClassicParts::MechPartType;
    painter.Picture(0, 0, TileWidth, TileHeight, isMech ? MechTileArt : VehicleTileArt);
    const auto writeName = [&painter](std::string_view name)
    {
        const std::string text(name);
        painter.Text((TileWidth - MCRmlGameFonts::WidthShown(*GreenFont, text)) / 2, NameTop, *GreenFont, text);
    };

    if (!isMech)
    {
        writeName(part.FileName);
        painter.Picture(VehicleLeft, BodyTop, BodyWidth, BodyHeight,
                        MCRmlArt::UnitSource(part) + std::string(MCRmlArt::AsReleased));
    }
    else
    {
        const auto& mech = static_cast<const MCLogMech&>(part);
        const std::shared_ptr<MCLogWarrior> warrior = PilotOf(mech);
        // Port fix: a mech without a pilot shows no callsign (the original read through null).
        writeName(warrior != nullptr ? warrior->Callsign : "");
        painter.Fill(BodyLeft, BodyTop, BodyWidth, BodyHeight, Black);
        painter.Picture(BodyLeft, BodyTop, BodyWidth, BodyHeight,
                        MCRmlArt::UnitSource(part) + std::string(MCRmlArt::AsReleased));
        const std::string picture = warrior == nullptr ? std::format(NoPilotPicture, mech.PilotIndex)
                                                       : MCCampaignMenu::PilotSource(warrior->Picture);
        painter.Picture(PilotLeft, BodyTop, PilotWidth, PilotHeight, picture);

        // The mech's status bar (green, yellow, red) and the pilot's health bar.
        painter.Line(StatusLeft, StatusRows, StatusRight, StatusRows, TileTrack);
        painter.Line(StatusLeft, StatusRows + 1, StatusRight, StatusRows + 1, TileTrack);
        const float status = mech.CalcStatus();

        if (status != 0.0f)
        {
            const int barEnd = static_cast<int32_t>(status * StatusSpan) + StatusLeft;
            painter.Line(StatusLeft, StatusRows, barEnd, StatusRows, StatusColour(status));
            painter.Line(StatusLeft, StatusRows + 1, barEnd, StatusRows + 1, StatusColour(status));
        }

        if (warrior != nullptr && warrior->Health < MCLogWarrior::FullHealth)
        {
            const auto healthEnd = static_cast<int32_t>(warrior->Health * HealthPixels + HealthLeft);
            painter.Line(healthEnd, StatusRows, HealthRight, StatusRows, Black);
            painter.Line(healthEnd, StatusRows + 1, HealthRight, StatusRows + 1, Black);
        }
    }

    if (framed)
    {
        // In a slot: a bevelled frame.
        painter.Line(0, 0, TileWidth - 1, 0, FrameDark);
        painter.Line(0, 1, 0, TileHeight - 2, FrameDark);
        painter.Line(0, TileHeight - 1, TileWidth - 1, TileHeight - 1, FrameLight);
        painter.Line(TileWidth - 1, 0, TileWidth - 1, TileHeight - 2, FrameLight);
    }
}

void MCClassicParts::MCScroll::Show(int height, bool keep)
{
    _ContentHeight = height;
    _ScrollUnit = static_cast<float>(height * Hundredth);
    _MaxScroll = static_cast<float>(height - _PaneHeight) / _ScrollUnit;
    float newScrollPos = 0.0f;

    if (keep && _PaneHeight <= height)
    {
        newScrollPos = static_cast<float>(_LastOffset) / static_cast<float>(height) * static_cast<float>(Percent);
    }

    _LastOffset = 0;
    SetUpSlider();
    _SliderMax = _PaneHeight - _SliderHeight - ArrowHeight;
    SetScrollPos(0.0f);

    if (newScrollPos != 0.0f)
    {
        SetScrollPos(newScrollPos);
    }
}

void MCClassicParts::PaintFolded(MCPainter& painter, int x, int y, int width, int height, std::string_view source,
                                 std::span<const MCClassicTokens::MCFold> folds)
{
    if (folds.empty())
    {
        painter.Picture(x, y, width, height, source);
        return;
    }

    int from = 0;
    int up = 0;
    const auto rowsTo = [&](int end)
    {
        if (from < end)
        {
            painter.Clipped(x, y + from - up, width, end - from).Picture(x, y - up, width, height, source);
        }
    };

    for (const MCClassicTokens::MCFold& fold : folds)
    {
        // (A shorter picture over the strip's top, its lit tab, ends before the last folds.)
        if (fold.From >= height)
        {
            break;
        }

        rowsTo(fold.From);
        from = fold.From + fold.Rows;
        up += fold.Rows;
    }

    rowsTo(height);
}

int MCClassicParts::UnfoldedRow(int row, std::span<const MCClassicTokens::MCFold> folds)
{
    for (const MCClassicTokens::MCFold& fold : folds)
    {
        row += row >= fold.From ? fold.Rows : 0;
    }

    return row;
}

void MCClassicParts::PaintPlate(MCPainter& painter, int x, int y, int width, std::string_view source,
                                const MCPlate& plate)
{
    const auto piece = [&](int left, int across, int pictureLeft, int pictureWidth)
    {
        painter.Clipped(x + left, y, across, plate.Height)
            .Picture(x + pictureLeft, y, pictureWidth, plate.Height, source);
    };

    const int middle = width - plate.LeftEnd - plate.RightEnd;
    const double stretch = static_cast<double>(middle) / plate.SliceWidth;
    piece(0, plate.LeftEnd, 0, plate.Width);
    piece(plate.LeftEnd, middle, plate.LeftEnd - static_cast<int>(std::lround(plate.SliceLeft * stretch)),
          static_cast<int>(std::lround(plate.Width * stretch)));
    piece(width - plate.RightEnd, plate.RightEnd, width - plate.Width, plate.Width);
}

void MCClassicParts::MCScroll::SetPaneHeight(int height)
{
    if (height == _PaneHeight)
    {
        return;
    }

    _PaneHeight = height;
    Show(_ContentHeight, true);
}

void MCClassicParts::MCScroll::SetUpSlider()
{
    if (_ContentHeight <= _PaneHeight)
    {
        _SliderHeight = 0;
        return;
    }

    // The slider's share of the track (the column less its two arrows) is the pane's share of the content.
    const auto paneHeight = static_cast<float>(_PaneHeight);
    _SliderHeight = std::max(
        static_cast<int32_t>(static_cast<double>(paneHeight) / _ContentHeight * (_PaneHeight - 2 * ArrowHeight)),
        SliderMinHeight);
    _SliderPos = ArrowHeight;
}

void MCClassicParts::MCScroll::SetScrollPos(float position)
{
    _ScrollPos = std::max(std::min(position, _MaxScroll), 0.0f);

    if (_SliderHeight != 0)
    {
        const auto sliderPos = static_cast<int32_t>(
            (_PaneHeight - 2 * ArrowHeight) * SliderScale * static_cast<double>(_ScrollPos) + ArrowHeight);
        _LastOffset = Offset();
        // (One at its least height would pass its track's foot, and a drag up from there go to the content's.)
        _SliderPos = std::min(sliderPos, _SliderMax);
    }
}

void MCClassicParts::MCScroll::SetSliderPos(int position)
{
    if (_SliderHeight == 0)
    {
        return;
    }

    _SliderPos = std::max(std::min(position, _SliderMax), ArrowHeight);
    const auto scrollPos = static_cast<float>(static_cast<double>(_SliderPos - ArrowHeight) /
                                              static_cast<double>(_PaneHeight - 2 * ArrowHeight) * Percent);
    // The slider at its track's foot shows the content's: one kept at its least height, over a very long list, stands
    // for more than its share of the track, and stopped short of the last lines.
    _ScrollPos = _SliderPos == _SliderMax ? _MaxScroll : std::min(scrollPos, _MaxScroll);
    _LastOffset = Offset();
}

int MCClassicParts::MCScroll::Offset() const
{
    return static_cast<int32_t>(static_cast<double>(_ScrollPos) * _ScrollUnit);
}

void MCClassicParts::MCScroll::Press(int y)
{
    _Grabbed = true;

    if (y < ArrowHeight)
    {
        _Arrow = -1;

        if (_RowHeight > 0)
        {
            ScrollToRow(RowAbove());
            return;
        }

        StepSlider(false);
        return;
    }

    if (y > _PaneHeight - ArrowHeight)
    {
        if (_RowHeight > 0)
        {
            ScrollToRow(NextRow());
        }
        else
        {
            StepSlider(true);
        }

        _Arrow = 1;
        return;
    }

    // The track: grab the slider, or page toward the click.
    if (_SliderPos <= y && y < _SliderHeight + _SliderPos)
    {
        _DragY = y;
        _Dragging = true;
        return;
    }

    // OB-320 (fixed): the original took a press as under the slider from an arrow's height below its top, so one just
    // under a shorter slider (a long list's) paged up.
    Page(_SliderPos + _SliderHeight <= y);
}

void MCClassicParts::MCScroll::Page(bool down)
{
    // The pane's own height, not the slider's as the original's: a long list's slider, in whole rows of its track, stands
    // for more, and a page by it passed over lines never shown. (Half a row more, so the place comes to that row whatever
    // a float's rounding.)
    const int offset = Offset() + (down ? _PaneHeight : -_PaneHeight);
    SetScrollPos(offset <= 0 ? 0.0f : (static_cast<float>(offset) + 0.5f) / _ScrollUnit);
}

void MCClassicParts::MCScroll::StepSlider(bool down)
{
    const int step = BlackFont->Height();

    // (A row more: the slider's place is a whole one.)
    if ((step + 1) * _ContentHeight > _PaneHeight * (_PaneHeight - 2 * ArrowHeight))
    {
        Page(down);
        return;
    }

    SetSliderPos(down ? _SliderPos + step : _SliderPos - step);
}

void MCClassicParts::MCScroll::Release(bool overColumn)
{
    _Grabbed = false;
    _Dragging = false;
    _DragY = -1;
    const int released = std::exchange(_Arrow, 0);

    if (overColumn && released != 0)
    {
        SetScrollPos(_ScrollPos);
    }
}

void MCClassicParts::MCScroll::Drag(int y)
{
    // (Moved across alone, it stays: a very long list's slider is at its track's foot before the last lines show.)
    if (!_Grabbed || _Arrow != 0 || !_Dragging || y == _DragY)
    {
        return;
    }

    SetSliderPos(_SliderPos - _DragY + y);
    _DragY = y;
}

void MCClassicParts::MCScroll::Repeat(int y)
{
    if (_RowHeight <= 0)
    {
        StepSlider(y >= ArrowHeight);
        return;
    }

    // Held up, release 12's timer went a row further than a press (to the one above the one cut at the top).
    if (y < ArrowHeight)
    {
        const int offset = Offset();
        ScrollToRow(std::max(offset / _RowHeight + (offset % _RowHeight == 0 ? -1 : -2), 0));
        return;
    }

    ScrollToRow(NextRow());
}

void MCClassicParts::MCScroll::ScrollToRow(int row)
{
    const auto rowTop = static_cast<float>(_RowHeight * row);
    SetScrollPos(rowTop / static_cast<float>(_ContentHeight) * static_cast<float>(Percent));
}

int MCClassicParts::MCScroll::NextRow() const
{
    const int offset = Offset();
    return offset % _RowHeight == 0 ? offset / _RowHeight + 1 : offset / _RowHeight + 2;
}

int MCClassicParts::MCScroll::RowAbove() const
{
    const int offset = Offset();
    return offset % _RowHeight == 0 ? offset / _RowHeight - 1 : offset / _RowHeight;
}

bool MCClassicParts::MCScroll::Wheel(int parts)
{
    // A notch a row (a line of text where there are no rows), a part of a notch the same part of it: a trackpad's
    // small turns scroll as they come, none lost and none a whole row.
    const int step = _RowHeight > 0 ? _RowHeight : BlackFont->Height();
    return Move(static_cast<float>(parts) * static_cast<float>(step) / static_cast<float>(WheelParts));
}

bool MCClassicParts::MCScroll::Move(float rows)
{
    if (!Scrolls())
    {
        return false;
    }

    SetScrollPos(_ScrollPos + rows / _ScrollUnit);
    return true;
}

bool MCClassicParts::MCScroll::ScrollRows(int rows)
{
    if (!Scrolls() || _RowHeight == 0)
    {
        return false;
    }

    ScrollToRow(rows < 0 ? RowAbove() + rows + 1 : NextRow() + rows - 1);
    return true;
}

void MCClassicParts::MCScrollHand::Bind(MCRmlModel& model, const std::string& name, std::function<int()> top,
                                        std::function<void()> moved)
{
    const auto argument = [](const Rml::VariantList& arguments, size_t at)
    { return arguments.size() > at ? arguments[at].Get<int>() : 0; };
    const auto tell = [moved = std::move(moved)]
    {
        if (moved)
        {
            moved();
        }
    };

    model.Event(name + "_press",
                [this, argument, top, tell](const Rml::VariantList& arguments)
                {
                    // The left button alone, and only once there's a line to scroll (BRIEFING's panes' rule).
                    if (argument(arguments, 1) == LeftButton && _Scroll.ContentHeight() > 0)
                    {
                        _Mouse = argument(arguments, 0) - top();
                        _Scroll.Press(_Mouse);
                        _RepeatAt = NowMs() + RepeatMs;
                        tell();
                    }
                });
    model.Event(name + "_drag",
                [this, argument, top, tell](const Rml::VariantList& arguments)
                {
                    _Mouse = argument(arguments, 0) - top();

                    if (_Scroll.Grabbed())
                    {
                        _Scroll.Drag(_Mouse);
                        tell();
                    }
                });
    model.Event(name + "_release",
                [this, tell](const Rml::VariantList&)
                {
                    _Scroll.Release(true);
                    tell();
                });
    model.Event(name + "_wheel",
                [this, tell](const Rml::VariantList& arguments)
                {
                    const float delta = !arguments.empty() ? arguments[0].Get<float>() : 0.0f;
                    // A trackpad's small turns add up to parts of a notch, as BRIEFING's panes take them.
                    _Wheel += delta * static_cast<float>(WheelParts);
                    const float parts = std::trunc(_Wheel);
                    _Wheel -= parts;
                    _Scroll.Wheel(static_cast<int>(parts));
                    tell();
                });
}

bool MCClassicParts::MCScrollHand::Repeat()
{
    if (_Scroll.HeldArrow() == 0 || NowMs() < _RepeatAt)
    {
        return false;
    }

    _RepeatAt = NowMs() + RepeatMs;
    _Scroll.Repeat(_Mouse);
    return true;
}

std::vector<std::string> MCClassicParts::WrapLines(std::string_view text, int32_t width)
{
    std::vector<std::string> lines;

    while (!text.empty())
    {
        int32_t fits = WhiteFont->CharactersToWidth(text, width, true);

        if (fits <= 0)
        {
            fits = std::max(WhiteFont->CharactersToWidth(text, width, false), 1);
        }

        lines.emplace_back(text.substr(0, static_cast<size_t>(fits)));
        text.remove_prefix(static_cast<size_t>(fits));

        while (text.starts_with(' '))
        {
            text.remove_prefix(1);
        }
    }

    return lines;
}

std::optional<size_t> MCClassicParts::ListRowAt(const MCListPlace& list, const MCScroll& scroll, size_t rows, int x,
                                                int y, bool press, int& top)
{
    if (!press && x >= list.Left + list.ContentWidth - 1)
    {
        return std::nullopt;
    }

    for (size_t at = 0; at < rows; ++at)
    {
        top = list.Top + static_cast<int>(at) * list.RowHeight - scroll.Offset();

        if (y >= top && y <= top + list.RowHeight && (press || (x >= list.Left && x <= list.Left + list.RowWidth)))
        {
            return at;
        }
    }

    return std::nullopt;
}

void MCClassicParts::PaintColumn(MCPainter& painter, int x, int y, int height, const MCScroll& scroll,
                                 const MCColumnArt& art)
{
    // The column, drawn in place: wiped, its track tiles, its arrows.
    painter.Fill(x, y, SliderWidth, height, Wiped);

    for (int tile = 0; tile < height / TrackHeight - 1; ++tile)
    {
        painter.Picture(x, y + TrackHeight * tile + 1, SliderWidth, TrackHeight, art.Track);
    }

    painter.Picture(x, y, SliderWidth, UpHeight, art.Up);
    painter.Picture(x, y + height - DownHeight, SliderWidth, DownHeight, art.Down);

    if (scroll.HeldArrow() < 0 && !art.UpHeld.empty())
    {
        painter.Picture(x, y, SliderWidth, UpHeldHeight, art.UpHeld);
    }
    else if (scroll.HeldArrow() > 0 && !art.DownHeld.empty())
    {
        painter.Picture(x, y + height - DownHeldHeight, SliderWidth, DownHeldHeight, art.DownHeld);
    }

    const int rows = scroll.SliderHeight();

    if (rows <= 0)
    {
        return;
    }

    // Every row: dark edges, a light left bevel, a mid fill and a shadowed right bevel; the top row has a highlight
    // and the bottom row a shadow.
    const int top = y + scroll.SliderPos();
    int at = x;

    for (const auto& [width, colour] : SliderColumns)
    {
        painter.Fill(at, top, width, rows, colour);
        at += width;
    }

    painter.Fill(x + SliderHighlightLeft, top, SliderHighlightWidth, 1, SliderLight);
    painter.Fill(x + SliderShadowLeft, top + rows - 1, SliderShadowWidth, 1, SliderShadow);
}

MCClassicParts::MCWeaponLists MCClassicParts::WeaponLists(const MCLogMech& mech)
{
    MCWeaponLists lists;
    std::array<std::vector<int32_t>*, ListCount> entries = {&lists.Short, &lists.Medium, &lists.Long, &lists.Equipment};
    std::array<std::vector<int32_t>, ListCount> hits;
    std::array<std::vector<int32_t>, ListCount> copies;
    int32_t position = 0;

    // One entry per copy, the item's position in the inventory; weapons go by long range.
    for (const std::shared_ptr<MCLogInventoryItem>& item : mech.Inventory->Items)
    {
        const int32_t at = position++;
        const MCMasterComponent& component = MasterComponentList[item->MasterID];
        size_t list = 0;

        if (IsWeapon(component.Form))
        {
            list = component.WeaponRange[3] < ShortRange ? 0 : component.WeaponRange[3] < MediumRange ? 1 : 2;
        }
        else if (IsEquipment(component.Form))
        {
            list = 3;
        }
        else
        {
            continue;
        }

        if (const MCComponentForm form = ComponentForm(item->MasterID); IsWeapon(form) || IsEquipment(form))
        {
            lists.Lines += item->Count;
        }

        // Port fix (release 12's): a count above the copies read past them; the missing copies count as undamaged.
        for (int32_t copy = 0; copy < item->Count; ++copy)
        {
            entries[list]->push_back(at);
            hits[list].push_back(
                static_cast<size_t>(copy) < item->Stats.size() ? item->Stats[static_cast<size_t>(copy)]->Hits : 0);
            copies[list].push_back(copy);
        }
    }

    // An exchange sort by damage, lowest first; the hits follow their entries, and the copies (OB-291 (fixed)).
    for (size_t list = 0; list + 1 < ListCount; ++list)
    {
        std::vector<int32_t>& sorted = *entries[list];
        const auto damage = [&mech](int32_t entry)
        { return MasterComponentList[static_cast<size_t>(mech.Inventory->GetMasterIDFromIndex(entry))].Damage; };

        for (size_t i = 0; i + 1 < sorted.size(); ++i)
        {
            for (size_t j = i + 1; j < sorted.size(); ++j)
            {
                if (damage(sorted[j]) < damage(sorted[i]))
                {
                    std::swap(sorted[i], sorted[j]);
                    std::swap(hits[list][i], hits[list][j]);
                    std::swap(copies[list][i], copies[list][j]);
                }
            }
        }
    }

    for (size_t list = 0; list < ListCount; ++list)
    {
        lists.Hits.insert(lists.Hits.end(), hits[list].begin(), hits[list].end());
        lists.Copies.insert(lists.Copies.end(), copies[list].begin(), copies[list].end());
    }

    return lists;
}

std::optional<MCClassicParts::MCListedCopy> MCClassicParts::CopyAtLine(const MCLogMech& mech,
                                                                       const MCWeaponLists& lists, int line)
{
    const std::array<const std::vector<int32_t>*, ListCount> listed = {&lists.Short, &lists.Medium, &lists.Long,
                                                                       &lists.Equipment};
    // Each list's heading's line, and the entries of the lists above it.
    int heading = 0;
    size_t above = 0;

    for (const std::vector<int32_t>* list : listed)
    {
        const int entry = line - heading;
        const auto size = static_cast<int>(list->size());

        if (entry <= size)
        {
            if (entry <= 0)
            {
                return std::nullopt;
            }

            // OB-291 (fixed): release 12's GetInvItem took the copy as how many entries just before it were the same
            // item, which the sort by damage had moved: two Lasers behind an SR Missile Pack, the second hit, listed
            // the hit one first, and its line took off the whole one. The copy is the one the line shows.
            const auto index = static_cast<size_t>(entry - 1);
            const size_t at = above + index;

            if (at >= lists.Copies.size())
            {
                return std::nullopt;
            }

            const auto copy = static_cast<size_t>(lists.Copies[at]);
            std::shared_ptr<MCLogInventoryItem> item = mech.Inventory->GetItemInfo((*list)[index]);

            // Port fix (release 12's lists): a count above the copies has no copy to take.
            if (item == nullptr || copy >= item->Stats.size())
            {
                return std::nullopt;
            }

            const auto itemNum = static_cast<uint8_t>(item->Stats[copy]->ItemNum);
            return MCListedCopy{.Item = std::move(item), .ItemNum = itemNum};
        }

        heading += size + 1;
        above += list->size();
    }

    return std::nullopt;
}

int MCClassicParts::WeaponListHeight(const MCWeaponLists& lists, int paneHeight)
{
    const int lineHeight = GreenFont->Height() + ListLineGap;
    return std::max(lineHeight * (lists.Lines + 4) + ListFoot, paneHeight);
}

void MCClassicParts::PaintWeaponList(MCPainter& painter, const MCLogMech& mech, const MCWeaponLists& lists, int width,
                                     int height)
{
    const int lineHeight = GreenFont->Height() + ListLineGap;
    painter.Fill(0, 0, width, height, Black);

    // The four headings: a coloured stripe (the first three with a black line under it) and the title.
    const auto heading = [&](int top, uint8_t colour, bool underline, uint32_t title, int titleY)
    {
        painter.Fill(0, top, width - 1, lineHeight, colour);

        if (underline)
        {
            painter.Fill(0, top + lineHeight, width - 1, ListUnderlineHeight, Black);
        }

        painter.Text(ListTitleLeft, titleY, *WhiteFont, LoadGameString(title, StringBuffer));
    };

    const auto numShort = static_cast<int>(lists.Short.size());
    const auto numMedium = static_cast<int>(lists.Medium.size());
    const auto numLong = static_cast<int>(lists.Long.size());
    heading(0, ShortStripe, true, ShortTitle, ListTitleTop);
    heading(lineHeight * (numShort + 1) + MediumStripeGap, MediumStripe, true, MediumTitle,
            lineHeight * (numShort + 1) + MediumTitleGap);
    const int shortAndMedium = numShort + numMedium;
    heading(lineHeight * (shortAndMedium + 2) + LongStripeGap, LongStripe, true, LongTitle,
            lineHeight * (shortAndMedium + 2) + LongTitleGap);
    const int weapons = shortAndMedium + numLong;
    heading(lineHeight * (weapons + 3) + SensorStripeGap, SensorStripe, false, SensorTitle,
            lineHeight * (weapons + 3) + SensorTitleGap);

    // The entries: a range glyph (clan technology has its own) and the name, grey when damaged.
    const MCInventoryList& inventory = *mech.Inventory;
    size_t hitsIndex = 0;
    const auto hitAt = [&lists](size_t index) { return index < lists.Hits.size() ? lists.Hits[index] : 0; };
    const auto weaponLine = [&](int32_t entry, char glyph, int line, int gap)
    {
        const MCMasterComponent& component =
            MasterComponentList[static_cast<size_t>(inventory.GetMasterIDFromIndex(entry))];
        const char shown = component.TechBase != ClanTech ? static_cast<char>(glyph + InnerSphereGlyphs) : glyph;
        const std::string name = std::format("{} {}", shown, component.Name);
        const MCGuiFont& font = hitAt(hitsIndex++) == 0 ? *BlueFont : *GreyFont;
        painter.Text(EntryLeft, (font.Height() + ListLineGap) * line + gap, font, name);
    };

    int line = 1;

    for (const int32_t entry : lists.Short)
    {
        weaponLine(entry, ShortGlyph, line++, ShortEntryGap);
    }

    ++line;

    for (const int32_t entry : lists.Medium)
    {
        weaponLine(entry, MediumGlyph, line++, MediumEntryGap);
    }

    ++line;

    for (const int32_t entry : lists.Long)
    {
        weaponLine(entry, LongGlyph, line++, LongEntryGap);
    }

    for (const int32_t entry : lists.Equipment)
    {
        ++line;
        const MCMasterComponent& component =
            MasterComponentList[static_cast<size_t>(inventory.GetMasterIDFromIndex(entry))];
        const MCGuiFont& font = hitAt(hitsIndex++) == 0 ? *BlueFont : *GreyFont;
        painter.Text(EntryLeft, lineHeight * line + EquipmentEntryGap, font, component.Name);
    }
}

void MCClassicParts::PaintTonnageBar(MCPainter& painter, int x, int fill)
{
    painter.Line(x + 1, TonsTopRow, x + TonsBarRight, TonsTopRow, TonsTop);
    painter.Line(x, TonsMidFirstRow, x + TonsBarRight, TonsMidFirstRow, TonsMid);
    painter.Line(x, TonsMidLastRow, x + TonsBarRight, TonsMidLastRow, TonsMid);
    painter.Line(x + 1, TonsBottomRow, x + TonsBarRight, TonsBottomRow, TonsLow);
    painter.Line(x + TonsCapRight, TonsMidFirstRow, x + TonsCapRight, TonsMidLastRow, TonsLow);

    if (fill == 0)
    {
        return;
    }

    const int end = fill + x;
    painter.Line(x + 1, TonsTopRow, end, TonsTopRow, BarLight);
    painter.Line(x, TonsMidFirstRow, x, TonsMidLastRow, BarLight);
    painter.Line(x + 1, TonsBottomRow, end, TonsBottomRow, BarDark);
    painter.Line(end + 1, TonsMidFirstRow, end + 1, TonsMidLastRow, BarDark);
    painter.Line(x + 1, TonsMidFirstRow, end, TonsMidFirstRow, BarMid);
    painter.Line(x + 1, TonsMidLastRow, end, TonsMidLastRow, BarMid);
    painter.Line(end + 2, TonsMidFirstRow, end + 2, TonsMidLastRow, Black);
    painter.Pixel(end + 1, TonsTopRow, Black);
    painter.Pixel(end + 1, TonsBottomRow, Black);
}

void MCClassicParts::PaintBriefingBlock(MCPainter& painter, const MCLogMech& mech)
{
    // The base: its art copied as it is, the chassis's name and side pictures, the tonnage line.
    painter.Picture(0, 0, BaseWidth, BaseHeight, BriefingBase);

    if (mech.NameVariant >= 0 && static_cast<size_t>(mech.NameVariant) < ChassisNames.size())
    {
        painter.Picture(
            ChassisLeft, ChassisTop, ChassisWidth, ChassisHeight,
            std::format("{}{}{:02}", ArtScheme, ChassisNames[static_cast<size_t>(mech.NameVariant)], mech.NameIndex));
    }

    painter.Picture(SideLeft, SideTop, SideWidth, SideHeight, HeightSource(mech));
    painter.Text(TonnageLeft, TonnageTop, *BlueDropFont,
                 MCFormatPrintf(LoadGameString(TonnageString, StringBuffer).c_str(),
                                static_cast<double>(mech.CurTonnage), mech.WeightClassName.c_str()));

    if (mech.PilotIndex >= 0 || !mech.NetworkPilot.expired())
    {
        PaintPilot(painter, mech, mech.CalcStatus(), false);
    }

    // Painting the briefing box, release 12 found nothing to repair: its buttons are off.
    painter.Picture(ButtonsLeft, ItemsTop, ButtonWidth, ButtonHeight, ItemsOff);
    painter.Picture(ButtonsLeft, StructureTop, ButtonWidth, ButtonHeight, StructureOff);
    painter.Fill(DiagramLeft, DiagramTop, DiagramWidth, DiagramHeight, Black);
    painter.Picture(DiagramLeft, DiagramTop, DiagramWidth, DiagramHeight, DiagramSource(mech));
    PaintRating(painter, mech);

    for (int slider = 0; slider < static_cast<int>(SliderTops.size()); ++slider)
    {
        PaintSlider(painter, mech, slider, true);
    }
}

std::string MCClassicParts::DiagramSource(const MCLogMech& mech)
{
    // Each location's shade (release 12's RepairShade) as a digit.
    const auto shade = [](const MCLogMech::ArmorPoints& points)
    { return static_cast<char>('0' + RepairShade(points.CurArmor, points.MaxArmor)); };

    std::string shades;

    for (size_t location = 0; location < MCRmlArt::ClassicDiagramLocations; ++location)
    {
        shades += shade(mech.Internals[location]);
    }

    for (size_t location = 0; location < MCRmlArt::ClassicDiagramLocations; ++location)
    {
        shades += shade(mech.Armor[location]);
    }

    return std::format("{}{}/{}", MCRmlArt::ClassicDiagramScheme, mech.NameIndex, shades);
}

std::string MCClassicParts::WholeDiagramSource(int32_t nameIndex)
{
    // Every location's structure and armour whole (release 12's RepairShade 1).
    constexpr char Whole = '1';
    return std::format("{}{}/{}", MCRmlArt::ClassicDiagramScheme, nameIndex,
                       std::string(2 * MCRmlArt::ClassicDiagramLocations, Whole));
}

std::string MCClassicParts::HeightSource(int32_t nameIndex)
{
    return std::format("{}lscdsm{:02}", ArtScheme, nameIndex);
}

std::string MCClassicParts::HeightSource(const MCLogMech& mech)
{
    return HeightSource(mech.NameIndex);
}

void MCClassicParts::PaintRepairRow(MCPainter& painter, const MCLogMech& mech, const MCRepairLook& look,
                                    const MCScroll& list, const MCWeaponLists& lists)
{
    // The ground: the base over black (its holes stay black where nothing covers them), the name, the side picture,
    // the tonnage line, the picked row's frame.
    painter.Fill(0, 0, RepairRowWidth, RepairRowHeight, Wiped);
    painter.Picture(0, 0, RepairRowWidth, RepairRowHeight, RepairBase);

    if (mech.NameVariant >= 0 && static_cast<size_t>(mech.NameVariant) < ChassisNames.size())
    {
        painter.Picture(
            ChassisLeft, ChassisTop, ChassisWidth, ChassisHeight,
            std::format("{}{}{:02}", ArtScheme, ChassisNames[static_cast<size_t>(mech.NameVariant)], mech.NameIndex));
    }

    painter.Picture(RepairSideLeft, SideTop, SideWidth, SideHeight, HeightSource(mech));
    painter.Text(TonnageLeft, TonnageTop, *BlueDropFont,
                 MCFormatPrintf(LoadGameString(TonnageString, StringBuffer).c_str(),
                                static_cast<double>(mech.CurTonnage), mech.WeightClassName.c_str()));

    if (look.Selected)
    {
        painter.Line(FrameLeft, 0, FrameRight, 0, Fair);
        painter.Line(FrameLeft, 0, FrameLeft, FrameBottom, Fair);
        painter.Line(FrameLeft, FrameBottom, FrameRight, FrameBottom, Fair);
        painter.Line(FrameRight, 0, FrameRight, FrameBottom, Fair);
    }

    // The status bar, and the pilot with one aboard (OB-134 (fixed): none left the last pilot's picture).
    const float status = mech.CalcStatus();

    if (mech.PilotIndex >= 0 || !mech.NetworkPilot.expired())
    {
        PaintPilot(painter, mech, status, true);
    }
    else
    {
        PaintStatusBar(painter, status, true);
    }

    painter.Picture(RepairButtonsLeft, ItemsTop, ButtonWidth, ButtonHeight,
                    MCMechBay::ItemsDamaged(mech) ? ItemsOn : ItemsOff);
    painter.Picture(RepairButtonsLeft, StructureTop, ButtonWidth, ButtonHeight,
                    MCMechBay::StructureDamaged(mech) ? StructureOn : StructureOff);
    painter.Fill(RepairDiagramLeft, DiagramTop, DiagramWidth, DiagramHeight, Black);
    painter.Picture(RepairDiagramLeft, DiagramTop, DiagramWidth, DiagramHeight, DiagramSource(mech));
    PaintRating(painter, mech);

    for (int slider = 0; slider < static_cast<int>(SliderTops.size()); ++slider)
    {
        PaintSlider(painter, mech, slider, false);
    }

    PaintTonnageBar(painter, RowTonsLeft,
                    static_cast<int32_t>(static_cast<double>(mech.WeaponTonnage) / mech.FreeTonnage * RowTonsPixels));

    // The weapon list in its pane, scrolled, its column beside it.
    if (mech.Assigned)
    {
        constexpr int listWidth = RowListWidth - SliderWidth;
        MCPainter view = painter.Clipped(RowListLeft, RowListTop, listWidth, RowListHeight)
                             .At(RowListLeft, RowListTop - list.Offset());
        PaintWeaponList(view, mech, lists, listWidth, WeaponListHeight(lists, RowListHeight));
        PaintColumn(painter, RowListLeft + listWidth, RowListTop, RowListHeight, list);
    }

    if (!look.Selected)
    {
        painter.Shade(0, 0, RepairRowWidth, RepairRowHeight);
    }

    if (look.PilotLifted)
    {
        painter.Picture(LiftedPilotLeft, LiftedPilotTop, LiftedPilotWidth, LiftedPilotHeight, LiftedPilotArt);
    }

    if (look.Pressed == MCRepairButton::Refit)
    {
        painter.Picture(RepairButtonsLeft, ItemsTop, ButtonWidth, ButtonHeight, ItemsPressed);
    }
    else if (look.Pressed == MCRepairButton::Repair)
    {
        painter.Picture(RepairButtonsLeft, StructureTop, ButtonWidth, ButtonHeight, StructurePressed);
    }
}

void MCClassicParts::PaintVehicleRow(MCPainter& painter, const MCLogVehicle& vehicle, bool briefing, bool selected)
{
    const int width = briefing ? VehicleBriefingWidth : RepairRowWidth;
    const int height = briefing ? VehicleBriefingHeight : RepairRowHeight;
    MCPainter back = painter.Clipped(0, 0, width, height);
    back.Picture(0, 0, width, height, briefing ? VehicleBriefingBase : VehicleRepairBase);
    back.Picture(ChassisLeft, ChassisTop, VehicleNameWidth, ChassisHeight,
                 std::format(VehicleNameArt, vehicle.NameIndex));

    // The damage diagram over the vehicle's mask, the status bar along the top.
    const int diagramLeft = briefing ? VehicleBriefingDiagramLeft : VehicleRepairDiagramLeft;
    back.Picture(diagramLeft, DiagramTop, DiagramWidth, DiagramHeight, std::format(VehicleMaskArt, vehicle.NameIndex));
    back.Picture(diagramLeft, DiagramTop, DiagramWidth, DiagramHeight, VehicleDiagramSource(vehicle));
    const double status = vehicle.CalcStatus();
    const auto end = static_cast<int32_t>(status * StatusBarSpan + diagramLeft);

    for (int y = StatusBarTop; y <= StatusBarBottom; ++y)
    {
        back.Line(diagramLeft, y, end, y, StatusColour(static_cast<float>(status)));
    }

    // Its weapons and equipment, a "count name" line each; its tonnage, speed and class.
    int line = 0;

    for (const std::shared_ptr<MCLogInventoryItem>& item : vehicle.Inventory->Items)
    {
        const MCComponentForm form = MasterComponentList[item->MasterID].Form;

        if (IsEquipment(form) || IsWeapon(form) || form == MCComponentForm::Weapon)
        {
            back.Text(VehicleItemsLeft, (GreenFont->Height() + VehicleItemsGap) * line + VehicleItemsTop, *GreenFont,
                      std::format("{} {}", item->Count, std::string_view(item->Name)));
            ++line;
        }
    }

    back.Text(VehicleTextLeft, VehicleTonnageTop, *BlueFont,
              MCFormatPrintf(LoadGameString(VehicleTonnageString, StringBuffer).c_str(),
                             static_cast<double>(vehicle.CurTonnage), vehicle.WeightClassName.c_str()));
    back.Text(VehicleTextLeft, VehicleSpeedTop, *YellowDropFont, std::format("{} m/s", vehicle.MaxMoveSpeed));
    back.Text(VehicleTextLeft, VehicleClassTop, *YellowDropFont, vehicle.WeightClassName);

    if (briefing)
    {
        return;
    }

    if (selected)
    {
        back.Line(FrameLeft, 0, VehicleFrameRight, 0, Fair);
        back.Line(FrameLeft, 0, FrameLeft, VehicleFrameBottom, Fair);
        back.Line(FrameLeft, VehicleFrameBottom, VehicleFrameRight, VehicleFrameBottom, Fair);
        back.Line(VehicleFrameRight, 0, VehicleFrameRight, VehicleFrameBottom, Fair);
    }
    else
    {
        back.Shade(0, 0, width, height);
    }
}

bool MCClassicParts::ListsReplaced(uint64_t& seen)
{
    const uint64_t replaced = MCCoopCompany::ImagesRead();
    return std::exchange(seen, replaced) != replaced && MCCoopSession::Current().has_value();
}
