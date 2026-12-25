#include "stdafx.h"
#include "mission/MCResultsClassic.h"
#include "ai/MCMoveGeometry.h"
#include "color/MCPalette.h"
#include "gui/MCFontGlyphs.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCFriendlyMechIcon.h"
#include "iface/MCInterfaceTypes.h"
#include "lib/MCFile.h"
#include "logistics/MCClassicTokens.h"
#include "main/MCGamePaths.h"
#include "main/MCGameStrings.h"
#include "mission/MCMission.h"
#include "mission/MCResultsMenu.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlClassic.h"
#include "ui/MCRmlGameFonts.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlModel.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/FontEngineInterface.h>
#include <RmlUi/Core/StringUtilities.h>
#include <RmlUi/Core/TextShapingContext.h>

namespace
{
    using namespace MCClassicTokens::Results;
    using namespace MCClassicTokens::Colour;
    using MCClassicTokens::Tile::OutlineHeight;
    using MCClassicTokens::Tile::OutlineWidth;
    using MCClassicTokens::Tile::TileHeight;
    using MCClassicTokens::Tile::TileWidth;

    /// <summary>1998's pictures it draws, each its file's name in the game's art.</summary>
    constexpr std::string_view PanelArt = "mr_bkgd";
    constexpr std::string_view MatchPanelArt = "mrm_bkgd";
    constexpr std::string_view WonArt = "mr_ms00";
    constexpr std::string_view LostArt = "mr_mf00";
    constexpr std::string_view MatchWonArt = "mrm_ms00";
    constexpr std::string_view FriendlyTabArt = "mrm_bkgd00";
    constexpr std::string_view EnemyTabArt = "mrm_bkgd01";
    constexpr std::string_view DoneMarkArt = "guimr08";
    constexpr std::string_view FailedMarkArt = "guimr07";
    constexpr std::string_view UpHeldArt = "mfddbg04";
    constexpr std::string_view DownHeldArt = "mfddbg05";
    constexpr std::string_view CardArt = "guiub00";
    /// <summary>The art file's: a killed pilot's portrait, the cross over a lost unit (iface/MCFriendlyMechIcon's).</summary>
    constexpr std::string_view KilledArt = "packet:3";
    constexpr std::string_view LostUnitArt = "packet:10";
    /// <summary>The app's own, made from 1998's (the workspace's tools/upscale/results_buttons.py), from the document's folder.</summary>
    constexpr std::string_view FromDocument = "../";
    constexpr std::string_view SteelArt = "../art/results_steel.png";
    constexpr std::string_view TabEndArt = "../art/results_tab_end.png";
    constexpr std::string_view TabDarkEndArt = "../art/results_tab_dark_end.png";
    /// <summary>A match's two sides, as 1998's picture words them.</summary>
    constexpr std::array<std::string_view, 2> SideWords = {"FRIENDLY UNIT STATISTICS", "ENEMY UNIT STATISTICS"};
    /// <summary>1998's steel and its lit row, where a panel can't be read.</summary>
    constexpr SDL_Color RetailSteel{0x3c, 0x3c, 0x3d, SDL_ALPHA_OPAQUE};
    constexpr SDL_Color RetailSteelLit{0x5c, 0x64, 0x6c, SDL_ALPHA_OPAQUE};

    /// <summary>A way on's word (MCResultsMenu's), and its picture up and held: the game's art's name, or the app's file.</summary>
    struct MCWay
    {
        std::string_view Word;
        std::string_view Up;
        std::string_view Held;
    };

    constexpr std::array<MCWay, 5> Ways = {{
        {MCResultsMenu::NextMissionWord, "mr_ms01", "mr_ms02"},
        {MCResultsMenu::ReplayMissionWord, "mr_mf01", "mr_mf02"},
        {MCResultsMenu::DoneWord, "art/results_done.png", "art/results_done_held.png"},
        {MCResultsMenu::ChangeForceWord, "art/results_change.png", "art/results_change_held.png"},
        {MCResultsMenu::RematchWord, "art/results_rematch.png", "art/results_rematch_held.png"},
    }};
    constexpr std::array<std::string_view, 2> RetryArt = {"art/results_retry.png", "art/results_retry_held.png"};

    /// <summary>The game's words: the buffer, a pilot's state, the objectives' headings and RP, an empty salvage.</summary>
    constexpr int StringBuffer = 0xfe;
    constexpr uint32_t KilledString = 0x356;
    constexpr uint32_t WoundedString = 0x357;
    constexpr uint32_t ActiveString = 0x358;
    constexpr uint32_t BonusString = 0x360;
    constexpr uint32_t NoSalvageString = 0x361;
    constexpr uint32_t SecondaryString = 0x362;
    constexpr uint32_t PointsString = 0x363;

    /// <summary>The haze 0.7.3 laid over the battlefield behind its results.</summary>
    constexpr int32_t BattleHaze = -7;
    /// <summary>The expansion's planet, whose pictures have names of their own.</summary>
    constexpr int32_t ExpansionPlanet = 1;
    constexpr std::string_view ExpansionPrefix = "x_";
    constexpr const char* SalvageId = "salvage";

    std::string GameWord(uint32_t id)
    {
        return LoadGameString(id, StringBuffer);
    }

    /// <summary>
    /// The game's picture <paramref name="name"/> as MCGuiPort::Init finds it: on the expansion's planet its own copy,
    /// where there is one.
    /// </summary>
    std::string Art(std::string_view name)
    {
        if (CurPlanet == ExpansionPlanet)
        {
            const std::string own = std::format("{}{}", ExpansionPrefix, name);

            if (FileSizeOf(GamePath(ArtPath, own, ".tga")).has_value())
            {
                return std::format("{}{}", MCRmlArt::Scheme, own);
            }
        }

        return std::format("{}{}", MCRmlArt::Scheme, name);
    }

    /// <summary>A way's picture <paramref name="name"/> as the document names it.</summary>
    std::string WayArt(std::string_view name)
    {
        return name.ends_with(".png") ? std::format("{}{}", FromDocument, name) : Art(name);
    }

    const MCWay& WayOf(std::string_view word)
    {
        const auto found = std::ranges::find(Ways, word, &MCWay::Word);
        return found != Ways.end() ? *found : Ways.front();
    }

    /// <summary>Entry <paramref name="index"/> of the palette the battle shows in.</summary>
    std::string BattleColour(uint8_t index)
    {
        const MCVfxRgb colour = MCRmlGameFonts::PaletteNow()[index];
        return std::format("#{:02x}{:02x}{:02x}", colour.R, colour.G, colour.B);
    }

    /// <summary>The battlefield's haze as one colour over it.</summary>
    std::string HazeColour()
    {
        const std::optional<MCColorTable> haze = GamePalette().GetHazePalette(BattleHaze);

        if (!haze.has_value())
        {
            return std::string(MCPainter::NoColour);
        }

        const std::array<MCVfxRgb, 256> palette = MCRmlGameFonts::PaletteNow();
        return MCPainter::OverColour(
            [&palette](int32_t index)
            {
                const MCVfxRgb& colour = palette[static_cast<size_t>(index)];
                return std::array<uint8_t, 3>{colour.R, colour.G, colour.B};
            },
            *haze);
    }

    /// <summary>
    /// As much of <paramref name="text"/> (the fonts' characters) as fits <paramref name="width"/>, in whole letters.
    /// </summary>
    std::string Fitted(const MCGuiFont& font, std::string_view text, int width)
    {
        return std::string(
            text.substr(0, static_cast<size_t>(std::max(font.CharactersToWidth(text, width, false), 0))));
    }

    /// <summary>A player's name (UTF-8) written with its left end at <paramref name="x"/>, as much as fits <paramref name="width"/>.</summary>
    void WriteName(MCPainter& painter, int x, int y, const MCGuiFont& font, std::string_view name, int width)
    {
        painter.Text(x, y, font, Fitted(font, MCFontGlyphs::TextOf(name), width));
    }

    void PaintTitle(MCPainter painter, const std::string& title, bool second);

    /// <summary>
    /// The panel's art, its title's bar (<paramref name="second"/>: RP EARNED moved for a second button), and the black
    /// 1998's buttons stood on, seen at their rounded corners.
    /// </summary>
    void PaintPanel(MCPainter painter, const MCResultsScreen& screen, bool second)
    {
        const bool match = screen.MatchBoxes();
        painter.Picture(0, 0, PanelWidth, PanelHeight, Art(match ? MatchPanelArt : PanelArt));
        PaintTitle(painter, Art(screen.Lost() ? LostArt : match ? MatchWonArt : WonArt), second);
        painter.Fill(MoveOnLeft, ButtonTop, ButtonWidth, ButtonHeight, Black);

        if (screen.RematchShown())
        {
            painter.Fill(RematchLeft, ButtonTop, ButtonWidth, ButtonHeight, Black);
        }

        if (screen.RetryShown())
        {
            painter.Fill(RetryLeft, ButtonTop, RetryWidth, ButtonHeight, Black);
        }
    }

    /// <summary>The title's bar, picture <paramref name="title"/>.</summary>
    void PaintTitle(MCPainter painter, const std::string& title, bool second)
    {
        if (!second)
        {
            painter.Picture(TitleLeft, TitleTop, TitleWidth, TitleHeight, title);
            return;
        }

        // The bar's stretches, each its picture's columns from From to To, moved right by By.
        struct MCStretch
        {
            int From = 0;
            int To = 0;
            int By = 0;
        };

        constexpr int BareFrom = EarnedFrom - EarnedMoves;
        constexpr std::array<MCStretch, 4> Stretches = {{{0, BareFrom, 0},
                                                         {EarnedFrom, EarnedTo, -EarnedMoves},
                                                         {BareFrom, EarnedFrom, EarnedTo - EarnedFrom},
                                                         {EarnedTo, TitleWidth, 0}}};

        for (const MCStretch& stretch : Stretches)
        {
            painter.Clipped(TitleLeft + stretch.From + stretch.By, TitleTop, stretch.To - stretch.From, TitleHeight)
                .Picture(TitleLeft + stretch.By, TitleTop, TitleWidth, TitleHeight, title);
        }
    }

    void PaintEarned(MCPainter painter, const MCResultsScreen& screen, bool second)
    {
        if (const std::optional<int32_t> points = screen.EarnedPoints(); points.has_value())
        {
            const int left = PointsLeft - (second ? EarnedMoves : 0);
            painter.Fill(left, PointsTop, PointsWidth, PointsHeight, Black);
            painter.Text(left + PointsInset, PointsTop + PointsInset, *LgWhiteFont, std::to_string(*points));
        }
    }

    void PaintNumbers(MCPainter& painter, const MCResultsScreen& screen)
    {
        const std::array<int, 5>& tops = screen.MatchBoxes() ? MatchNumbersTop : NumbersTop;
        const MCGuiFont& font = screen.MatchBoxes() ? *MedWhiteFont : *LgWhiteFont;

        for (size_t at = 0; at < std::min(tops.size(), screen.Figures().size()); ++at)
        {
            if (const MCResultsScreen::MCFigure& figure = screen.Figures()[at]; figure.Shown)
            {
                painter.Text(NumbersLeft, tops[at], font, figure.Number);
            }
        }
    }

    /// <summary>
    /// A skill's bar (its rows from <paramref name="y"/>): a bevelled bar as long as the skill was, its end in black, or
    /// with a gain the rest of it in the gain's colours.
    /// </summary>
    void PaintSkill(MCPainter& painter, const MCResultsScreen::MCSkill& skill, int x, int y)
    {
        constexpr int BodyTop = 1;
        constexpr int BodyRows = 2;
        constexpr int LastRow = SkillRows - 1;
        // The bar's length for a skill, cut to whole points and pixels as 0.7.3's.
        const auto length = [](int32_t value)
        {
            const auto above = static_cast<int32_t>(value - static_cast<double>(MinPilotSkill));
            return static_cast<int32_t>(static_cast<double>(above * SkillPixels) /
                                        (static_cast<double>(MaxPilotSkill) - MinPilotSkill));
        };

        // Rows from one column to another, both drawn, whichever is first (a skill at the least draws backwards).
        const auto rows = [&painter, y](int from, int to, int top, int count, uint8_t colour)
        { painter.Fill(std::min(from, to), y + top, std::abs(to - from) + 1, count, colour); };
        const auto body = [&rows](int from, int to, uint8_t light, uint8_t mid, uint8_t dark)
        {
            rows(from, to, 0, 1, light);
            rows(from, to, BodyTop, BodyRows, mid);
            rows(from, to, LastRow, 1, dark);
        };

        const int was = length(skill.Was);
        const int now = length(skill.Now);
        const int end = x + now;
        rows(x, x, BodyTop, BodyRows, BarLight);

        if (was == now)
        {
            rows(end - 1, end, 0, SkillRows, Black);
            rows(end - 1, end - 1, BodyTop, BodyRows, BarLight);
            body(x + 1, end - 2, BarLight, BarMid, BarDark);
            return;
        }

        body(x + 1, x + was, BarLight, BarMid, BarDark);
        body(x + was + 1, end - 2, GainLight, GainMid, GainDark);
        rows(end, end, 0, SkillRows, Black);
        rows(end - 1, end - 1, 0, SkillRows, GainDark);
    }

    /// <summary>
    /// A unit's card at the painter's (0, 0), its frame left out, as the battle's card draws it (MCFriendlyMechIcon):
    /// its condition's bar, its damage's diagram (crossed out when lost), its lance's plate with its pilot's name (a
    /// vehicle its own), the pilot's health and portrait.
    /// </summary>
    void PaintCard(const MCPainter& panel, const MCResultsScreen::MCPilotCard& card)
    {
        MCPainter painter =
            panel.Clipped(0, 0, TileWidth - 2 * CardFrame, TileHeight - 2 * CardFrame).At(-CardFrame, -CardFrame);
        painter.Picture(0, 0, TileWidth, TileHeight, Art(CardArt));
        painter.Fill(CardFrame, BarTop, card.Vehicle ? VehicleBarWell : MechBarWell, BarRows, Black);
        int length = static_cast<int>(std::floor(card.Effect * BarPixels));

        if (length == 0 && card.Effect > BarSeen)
        {
            length = BarLeast;
        }

        if (length > 0)
        {
            const uint8_t colour = card.Effect >= GoodFrom ? GoodBar : card.Effect > FairPast ? FairBar : PoorBar;
            const auto shade = static_cast<uint8_t>(colour - 1);
            const int start = card.Vehicle ? VehicleBarLeft : MechBarLeft;
            painter.Fill(start, BarTop, length, 1, colour);
            painter.Pixel(start, BarTop + 1, colour);
            painter.Pixel(start + length, BarTop, shade);
            painter.Fill(start + 1, BarTop + 1, length, 1, shade);
        }

        const int diagram = card.Vehicle ? VehicleDiagramLeft : MechDiagramLeft;

        if (!card.OutlineSource.empty())
        {
            painter.Picture(diagram, DiagramTop, OutlineWidth, OutlineHeight,
                            std::format("{}{}", card.OutlineSource, MCRmlArt::AsBattleCard));
        }

        if (card.Lost)
        {
            painter.Picture(diagram, DiagramTop, OutlineWidth, OutlineHeight, LostUnitArt);
        }

        // The lances' colours are the battle's palette's (the third's the logistics' palette has otherwise).
        if (card.Lance.has_value() && *card.Lance >= 0 && static_cast<size_t>(*card.Lance) < LanceColors.size())
        {
            painter.Fill(CardFrame, CardFrame, PlateWidth, PlateHeight,
                         BattleColour(LanceColors[static_cast<size_t>(*card.Lance)]));
        }
        else
        {
            painter.Fill(CardFrame, CardFrame, PlateWidth, PlateHeight, NoLancePlate);
        }

        painter.Text(PlateTextLeft, PlateTextTop, *WhiteFont,
                     Fitted(*WhiteFont, card.Vehicle ? MCFriendlyMechIcon::CardName(card.Name) : card.Name,
                            MCFriendlyMechIcon::NameRoom));

        if (card.Vehicle)
        {
            return;
        }

        if (card.Wounds > 0.0f)
        {
            const int left = static_cast<int16_t>(HealthFrom - card.Wounds * HealthAWound);
            painter.Fill(left, BarTop, HealthRight - left + 1, HealthRows, Black);
        }

        painter.Picture(FaceLeft, FaceTop, FaceWidth, FaceHeight, card.Gone ? KilledArt : card.FaceSource);
    }

    /// <summary>A pilot's box at the painter's (0, 0): a campaign's their state and rank, a match's whose they are.</summary>
    void PaintBox(MCPainter painter, const MCResultsScreen::MCPilotCard& card, bool match)
    {
        if (match)
        {
            WriteName(painter, StatusLeft, OwnerTop, *WhiteFont, card.Commander, OwnerWidth);
        }
        else
        {
            using MCState = MCResultsScreen::MCPilotState;
            painter.Text(StatusLeft, StatusTop, *WhiteFont,
                         GameWord(card.State == MCState::Killed    ? KilledString
                                  : card.State == MCState::Wounded ? WoundedString
                                                                   : ActiveString));
            painter.Text(RankLeft, StatusTop, card.Promoted ? *YellowFont : *WhiteFont, card.Rank);
        }

        painter.Text(KillsLeft, StatusTop, *WhiteFont, card.Kills);

        for (size_t at = 0; at < card.Skills.size(); ++at)
        {
            PaintSkill(painter, card.Skills[at], SkillsLeft, SkillsTop + static_cast<int>(at) * SkillStep);
        }

        PaintCard(painter.At(CardLeft, CardTop), card);
    }

    /// <summary>
    /// The objectives the count has reached: each its mark and name in its state's colour, its RP under it, the
    /// secondary ones' and the bonus's headings over them; a match's from its own box's top.
    /// </summary>
    void PaintObjectives(MCPainter painter, const MCResultsScreen& screen)
    {
        using MCGroup = MCResultsScreen::MCObjectiveGroup;
        using MCState = MCResultsScreen::MCObjectiveState;
        const std::string pointsName = GameWord(PointsString);
        int y = screen.MatchBoxes() ? MatchObjectivesTop : ObjectivesTop;

        for (const MCResultsScreen::MCObjectiveRow& row : screen.Objectives())
        {
            // In the count's order: past the first not reached yet, none is.
            if (!row.Shown)
            {
                return;
            }

            const bool bonus = row.Group == MCGroup::Bonus;

            if (row.Group == MCGroup::Secondary)
            {
                painter.Text(HeadLeft, y, *MedBlueFont, GameWord(SecondaryString));
                y += SecondaryStep;
            }
            else if (bonus)
            {
                painter.Text(HeadLeft, y, *BlueFont, GameWord(BonusString));
                y += BonusStep;
            }

            const MCGuiFont& font = row.Reached == MCState::Done     ? *GreenFont
                                    : row.Reached == MCState::Failed ? *RedFont
                                                                     : *GreyFont;

            if (row.Reached != MCState::Open)
            {
                painter.Picture(MarkLeft, y - MarkUp, MarkSize, MarkSize,
                                Art(row.Reached == MCState::Done ? DoneMarkArt : FailedMarkArt));
            }

            const std::vector<std::string> lines = MCClassicParts::WrapLines(row.Name, NameWidth);

            for (size_t at = 0; at < lines.size(); ++at)
            {
                painter.Text(NameLeft, y + static_cast<int>(at) * WrappedStep, font, lines[at]);
            }

            y += std::max(static_cast<int>(lines.size()) - 1, 0) * WrappedStep;

            if (row.Worth != 0)
            {
                painter.Text(WorthLeft, y + LineStep, font, std::format("{} {}", row.Worth, pointsName));
                y += LineStep + (bonus ? BonusStep : LineStep);
            }
            else
            {
                y += BareStep;
            }
        }
    }

    /// <summary>A match's best pilot, time and commanders by kills.</summary>
    void PaintMatch(MCPainter& painter, const MCResultsScreen& screen)
    {
        if (const MCOptionalRef<const MCResultsScreen::MCBestPilot> best = screen.Best(); best.has_value())
        {
            WriteName(painter, BestLeft, BestNameTop, *MedWhiteFont, best->get().Commander, NameCut);
            painter.Text(BestLeft, BestSideTop, *MedWhiteFont, best->get().Side);
            painter.Text(BestKillsLeft, BestSideTop, *MedWhiteFont, std::to_string(best->get().Kills));
            PaintCard(painter.At(BestCardLeft, BestCardTop), best->get().Card);
        }

        painter.Text(TimeLeft, TimeTop, *MedWhiteFont, screen.MatchTime());

        // Port-only: more commanders than 1998's box holds, in the smaller letters.
        const bool small = screen.Places().size() > static_cast<size_t>(PlacesRoom);
        const auto room = static_cast<size_t>(small ? PlacesSmallRoom : PlacesRoom);
        const MCGuiFont& placeFont = small ? *BlueFont : *MedBlueFont;
        const MCGuiFont& font = small ? *WhiteFont : *MedWhiteFont;
        int y = PlacesTop;

        // 1998's stripes are six rows' (they'd cut through these).
        if (small)
        {
            painter.Fill(PlacesGroundLeft, PlacesGroundTop, PlacesGroundWidth, PlacesGroundHeight, Black);
        }

        for (const MCResultsScreen::MCPlaceRow& row : screen.Places() | std::views::take(room))
        {
            painter.Text(PlaceLeft, y, placeFont, row.At);
            WriteName(painter, PlaceNameLeft, y, font, row.Name, NameCut);
            painter.Text(PlaceKillsLeft, y, font, row.Kills);
            y += small ? PlacesSmallStep : PlacesStep;
        }
    }

    /// <summary>The menus' file's name for the document's picture <paramref name="name"/>, as RmlUi joins it to its folder.</summary>
    std::string FromFiles(std::string_view name)
    {
        return std::string(name.starts_with(FromDocument) ? name.substr(FromDocument.size()) : name);
    }

    /// <summary>"#rrggbb".</summary>
    std::string Hex(const SDL_Color& colour)
    {
        return std::format("#{:02x}{:02x}{:02x}", colour.r, colour.g, colour.b);
    }

    /// <summary>The panel of the mission's end.</summary>
    std::string PanelOf(const MCResultsScreen& screen)
    {
        return Art(screen.MatchBoxes() ? MatchPanelArt : PanelArt);
    }

    /// <summary>
    /// <paramref name="room"/> shared between what wants <paramref name="wanted"/> each: all it wants where that's no
    /// more than its share, what the short ones leave going to the long.
    /// </summary>
    std::vector<int> Shared(const std::vector<int>& wanted, int room)
    {
        std::vector<size_t> shortest(wanted.size());
        std::iota(shortest.begin(), shortest.end(), size_t{0});
        std::ranges::stable_sort(shortest, {}, [&wanted](size_t at) { return wanted[at]; });
        std::vector<int> shares(wanted.size());
        auto sharing = static_cast<int>(wanted.size());

        for (const size_t at : shortest)
        {
            shares[at] = std::min(wanted[at], room / sharing--);
            room -= shares[at];
        }

        return shares;
    }

    /// <summary>The tabs' face <paramref name="size"/> window pixels tall, and how wide <paramref name="text"/> is in it.</summary>
    int WordsWidth(const std::string& text, int size)
    {
        Rml::FontEngineInterface* const fonts = Rml::GetFontEngineInterface();
        const Rml::FontFaceHandle face =
            fonts->GetFontFaceHandle(Rml::StringUtilities::ToLower(std::string(MCRmlMenus::FaceFamily)),
                                     Rml::Style::FontStyle::Normal, Rml::Style::FontWeight(TabWeight), size);
        const Rml::String language;
        return face != 0 ? fonts->GetStringWidth(face, text, Rml::TextShapingContext{language}) : 0;
    }

    /// <summary>
    /// The tabs of <paramref name="names"/> at <paramref name="size"/> window pixels, each <paramref name="least"/> wide or
    /// more.
    /// </summary>
    MCResultsClassic::MCTabsSet TabsAt(const std::vector<std::string>& names, int size, double pixels, int least = 0)
    {
        MCResultsClassic::MCTabsSet set{.Size = size};
        std::ranges::transform(names, std::back_inserter(set.Widths),
                               [size, pixels, least](const std::string& name)
                               {
                                   const auto words = static_cast<int>(std::ceil(WordsWidth(name, size) / pixels));
                                   return std::max(words + 2 * TabInset, least);
                               });
        return set;
    }

    /// <summary>A choice's word: *Rematch* in yellow, *Done* in grey.</summary>
    const MCGuiFont& ChoiceFont(const MCResultsScreen::MCChoiceRow& row)
    {
        return row.Rematch ? *YellowFont : *GreyFont;
    }

    /// <summary>
    /// The line of the others' choices under the panel (SPEC-rematch.md): each player's name and *Rematch* or *Done*
    /// once chosen, and at its end why REMATCH went or whom it waits for.
    /// </summary>
    void PaintChoices(MCPainter painter, const MCResultsScreen& screen)
    {
        if (!screen.ChoicesShown())
        {
            return;
        }

        painter.Fill(0, 0, ChoicesWidth, ChoicesHeight, Black);
        painter.Line(0, 0, ChoicesWidth - 1, 0, BarDark);
        painter.Line(0, ChoicesHeight - 1, ChoicesWidth - 1, ChoicesHeight - 1, BarDark);
        painter.Line(0, 0, 0, ChoicesHeight - 1, BarDark);
        painter.Line(ChoicesWidth - 1, 0, ChoicesWidth - 1, ChoicesHeight - 1, BarDark);
        const std::string said = MCFontGlyphs::TextOf(screen.ChoicesSaid());
        const int right = ChoicesWidth - ChoicesInset - MCRmlGameFonts::WidthShown(*WhiteFont, said);
        painter.Text(right, ChoicesTextTop, *WhiteFont, said);

        /// Each player's name: its words, the least room it takes, and its choice's beside it.
        struct MCChoice
        {
            const MCResultsScreen::MCChoiceRow& Row;
            std::string Name;
            int Natural;
            int Word;
        };

        std::vector<MCChoice> shown;
        int room = right - ChoicesInset;
        int least = 0;

        // A match of eight with long names: those there's room for, the match's first.
        for (const MCResultsScreen::MCChoiceRow& row : screen.Choices())
        {
            std::string name = MCFontGlyphs::TextOf(row.Name);
            const int word = row.Word.empty() ? 0 : ChoiceGap + MCRmlGameFonts::WidthShown(ChoiceFont(row), row.Word);
            const int natural = MCRmlGameFonts::WidthShown(*WhiteFont, name);
            const int leastName = std::min(natural, ChoiceNameLeast);

            if (least + leastName > room - word - ChoicesGap)
            {
                break;
            }

            room -= word + ChoicesGap;
            least += leastName;
            shown.push_back({row, std::move(name), natural, word});
        }

        std::vector<int> wanted;
        std::ranges::transform(shown, std::back_inserter(wanted), &MCChoice::Natural);
        const std::vector<int> shares = Shared(wanted, room);
        int left = ChoicesInset;

        for (size_t at = 0; at < shown.size(); ++at)
        {
            const MCChoice& choice = shown[at];
            const std::string name = Fitted(*WhiteFont, choice.Name, shares[at]);
            const int width = MCRmlGameFonts::WidthShown(*WhiteFont, name);
            painter.Text(left, ChoicesTextTop, *WhiteFont, name);
            painter.Text(left + width + ChoiceGap, ChoicesTextTop, ChoiceFont(choice.Row), choice.Row.Word);
            left += width + choice.Word + ChoicesGap;
        }
    }

    /// <summary>A line of the salvage's box: its words, their font, and what's at its right.</summary>
    struct MCSalvageLine
    {
        std::string Text;
        std::reference_wrapper<const MCGuiFont> Font;
        std::string Note;
    };

    /// <summary>The salvage's lines: a player's name over theirs (co-op), a 'Mech, a part.</summary>
    std::vector<MCSalvageLine> SalvageLines(const MCResultsScreen& screen)
    {
        std::vector<MCSalvageLine> lines;

        for (const MCResultsScreen::MCSalvageRow& row : screen.Salvage())
        {
            if (!row.Head.empty())
            {
                lines.push_back({.Text = MCFontGlyphs::TextOf(row.Head), .Font = *WhiteFont});
            }

            lines.push_back({.Text = row.Name, .Font = row.Mech ? *GreenFont : *BlueFont, .Note = row.Note});
        }

        return lines;
    }
}

MCResultsClassic::MCResultsClassic(MCResultsScreen& screen) : _Screen(screen), _Scroll(SalvageHeight)
{
    _Scroll.SetRowHeight(SalvageStep);

    for (const auto& [part, name] :
         {std::pair{Panel, "c_panel"}, std::pair{Earned, "c_earned"}, std::pair{Summary, "c_summary"},
          std::pair{Objectives, "c_objectives"}, std::pair{Salvage, "c_salvage"}, std::pair{Column, "c_column"},
          std::pair{Tabs, "c_tabs"}, std::pair{Choices, "c_choices"}})
    {
        _Parts[part].Name = name;
    }

    for (size_t box = 0; box < Boxes; ++box)
    {
        _Parts[FirstBox + box].Name = std::format("c_box{}", box);
    }
}

void MCResultsClassic::Bind(MCRmlModel& model)
{
    _Model = model;
    _Shared.reset();
    _Haze = HazeColour();

    for (MCPart& part : _Parts)
    {
        MCPainter::Bind(model, part.Name, part.Drawn);
    }

    model.List("c_tab_words", _TabWords, std::pair{"text", &MCTabWords::Text}, std::pair{"box", &MCTabWords::Box},
               std::pair{"words", &MCTabWords::Words});
    model.Value("c_haze", _Haze);
    model.Value("c_move_on", _MoveOn);
    model.Value("c_move_on_held", _MoveOnHeld);
    model.Value("c_rematch", _Rematch);
    model.Value("c_rematch_held", _RematchHeld);
    // (RmlUi gives an event's mouse in the stage's pixels, through its scale.)
    _Hand.Bind(model, "c_salvage", [] { return PanelTop + SalvageTop; }, [this] { ShowSalvage(); });
}

void MCResultsClassic::Unbind()
{
    _Hand.Release();
    _Model.reset();
}

template <typename Paint> void MCResultsClassic::Keep(size_t part, const Paint& paint)
{
    MCPart& kept = _Parts[part];
    std::vector<MCDrawn> now;
    now.reserve(kept.Drawn.size());
    paint(MCPainter(now, PanelLeft, PanelTop));

    if (MCPainter::Keep(_Model->get(), kept.Name, kept.Drawn, std::move(now)))
    {
        ++_Told;
    }
}

auto MCResultsClassic::PaintsFor() const -> MCPaintedFor
{
    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
    return {.Window = _Screen.Layer().Context().GetDimensions(),
            .Lettering = MCRmlGameFonts::Lettering(),
            .Hd = menus.has_value() ? menus->get().Hd() : MCRmlArt::MCHd()};
}

void MCResultsClassic::Show()
{
    if (!_Model.has_value())
    {
        return;
    }

    ++_Painted;
    _PaintedFor = PaintsFor();
    // RP EARNED's place, on a won campaign mission's bar, is the second button's: a co-op mission's has both.
    const bool second = _Screen.RematchShown() && !_Screen.Lost() && !_Screen.MatchBoxes();
    Keep(Panel, [this, second](const MCPainter& painter) { PaintPanel(painter, _Screen, second); });
    Keep(Earned, [this, second](const MCPainter& painter) { PaintEarned(painter, _Screen, second); });
    Keep(Summary,
         [this](MCPainter painter)
         {
             PaintNumbers(painter, _Screen);

             if (_Screen.MatchBoxes())
             {
                 PaintMatch(painter, _Screen);
             }
         });
    Keep(Objectives, [this](const MCPainter& painter) { PaintObjectives(painter, _Screen); });
    const std::vector<MCResultsScreen::MCPilotCard>& pilots = _Screen.Pilots();

    for (size_t box = 0; box < Boxes; ++box)
    {
        Keep(FirstBox + box,
             [this, box, &pilots](const MCPainter& painter)
             {
                 if (box < pilots.size() && pilots[box].Shown)
                 {
                     const auto at = static_cast<int>(box);
                     PaintBox(
                         painter.At(BoxLeft[static_cast<size_t>(at / BoxesDown)], BoxTop + at % BoxesDown * BoxStep),
                         pilots[box], _Screen.MatchBoxes());
                 }
             });
    }

    ShowSalvage();
    ShowTabs();
    Keep(Choices, [this](const MCPainter& painter) { PaintChoices(painter.At(0, FootTop - PanelTop), _Screen); });
    ShowWays();
}

void MCResultsClassic::ShowSalvage()
{
    if (!_Model.has_value())
    {
        return;
    }

    const std::vector<MCSalvageLine> lines =
        _Screen.SalvageShown() ? SalvageLines(_Screen) : std::vector<MCSalvageLine>();

    if (const int height = static_cast<int>(lines.size()) * SalvageStep; height != _Scroll.ContentHeight())
    {
        _Scroll.Show(height, true);
    }

    Keep(Salvage,
         [this, &lines](const MCPainter& panel)
         {
             MCPainter painter = panel.At(SalvageLeft, SalvageTop).Clipped(0, 0, SalvageWidth, SalvageHeight);

             if (_Screen.NoSalvage())
             {
                 painter.Text(SalvageInset, SalvageInset, *MedWhiteFont, GameWord(NoSalvageString));
             }

             // The lines in the box, no others.
             const int offset = _Scroll.Offset();

             for (size_t at = static_cast<size_t>(offset / SalvageStep); at < lines.size(); ++at)
             {
                 const MCSalvageLine& line = lines[at];
                 const int y = static_cast<int>(at) * SalvageStep + SalvageInset - offset;

                 if (y >= SalvageHeight)
                 {
                     break;
                 }

                 const int note = SalvageWidth - SalvageInset - MCRmlGameFonts::WidthShown(line.Font.get(), line.Note);
                 painter.Text(SalvageInset, y, line.Font.get(),
                              Fitted(line.Font.get(), line.Text, note - SalvageNoteGap - SalvageInset));
                 painter.Text(note, y, line.Font.get(), line.Note);
             }
         });
    Keep(Column,
         [this](MCPainter painter)
         {
             if (!_Scroll.Scrolls())
             {
                 return;
             }

             // The slider's bevel: lit along its top and left, shaded along its right and foot.
             const int top = SalvageTop + _Scroll.SliderPos();
             const int height = _Scroll.SliderHeight();
             painter.Fill(SliderLeft, top, SliderWidth, height, SliderFace);
             painter.Fill(SliderLeft, top, SliderWidth - 1, 1, SliderLit);
             painter.Fill(SliderLeft, top, 1, height - 1, SliderLit);
             painter.Fill(SliderLeft + SliderWidth - 1, top, 1, height, SliderShaded);
             painter.Fill(SliderLeft, top + height - 1, SliderWidth, 1, SliderShaded);

             if (const int arrow = _Scroll.HeldArrow(); arrow != 0)
             {
                 painter.Picture(ColumnLeft, arrow < 0 ? SalvageTop : DownArrowTop, ArrowPicture, ArrowPicture,
                                 Art(arrow < 0 ? UpHeldArt : DownHeldArt), ColumnWidth, ColumnWidth);
             }
         });
}

auto MCResultsClassic::FitTabs(std::vector<std::string>& names, double pixels) -> MCTabsSet
{
    const auto across = [](const MCTabsSet& set) { return std::accumulate(set.Widths.begin(), set.Widths.end(), 0); };
    const int full = std::max(static_cast<int>(TabLetters * pixels), 1);
    const int least = std::max(static_cast<int>(TabLettersLeast * pixels), 1);
    MCTabsSet set = TabsAt(names, full, pixels, TabLeast);

    if (across(set) <= TabsWidth)
    {
        return set;
    }

    // The size the room gives, then down a pixel at a time: letters are placed on whole pixels.
    const int insets = static_cast<int>(names.size()) * 2 * TabInset;
    set = TabsAt(names, std::clamp(full * (TabsWidth - insets) / (across(set) - insets), least, full), pixels);

    while (across(set) > TabsWidth && set.Size > least)
    {
        set = TabsAt(names, set.Size - 1, pixels);
    }

    set.Widths = Shared(set.Widths, TabsWidth);

    for (size_t at = 0; at < names.size(); ++at)
    {
        std::string& name = names[at];

        while (!name.empty() && WordsWidth(name, set.Size) > (set.Widths[at] - 2 * TabInset) * pixels)
        {
            const char* const last = Rml::StringUtilities::SeekBackwardUTF8(name.data() + name.size() - 1, name.data());
            name.erase(static_cast<size_t>(last - name.data()));
        }
    }

    return set;
}

void MCResultsClassic::ShowTabs()
{
    const std::vector<MCResultsScreen::MCPilotPage>& pages = _Screen.Pages();
    const size_t shown = _Screen.PageShown();
    std::vector<MCTabWords> words;
    Keep(Tabs,
         [&](const MCPainter& panel)
         {
             if (pages.size() < 2)
             {
                 return;
             }

             MCPainter strip = panel.At(TabsLeft, TabsTop).Clipped(0, 0, TabsWidth, TabFoot);
             const bool sides = _Screen.MatchBoxes() && pages.size() == SideWords.size();
             const auto box = [](int left, int width) { return std::format("left:{}px;width:{}px", left, width); };

             // 1998's own picture wherever the panel is its pixels; its letters are too worn for an HD copy.
             if (sides && !PaintsFor().Hd.For(FromFiles(SteelArt)))
             {
                 strip.Picture(0, 0, TabsWidth, TabsHeight, Art(shown == 0 ? FriendlyTabArt : EnemyTabArt));

                 for (int side = 0; side < static_cast<int>(SideWords.size()); ++side)
                 {
                     constexpr int Half = TabsWidth / static_cast<int>(SideWords.size());
                     words.push_back({.Box = box(side * Half, Half)});
                 }

                 return;
             }

             std::vector<std::string> names;
             std::vector<std::string> shorter;

             for (size_t at = 0; at < pages.size(); ++at)
             {
                 names.push_back(sides                  ? std::string(SideWords[at])
                                 : _Screen.MatchBoxes() ? Rml::StringUtilities::ToUpper(pages[at].Name)
                                                        : pages[at].Name);
                 shorter.push_back(pages[at].Places.empty() ? names.back() : pages[at].Places);
             }

             const double pixels =
                 MCRmlClassic::PixelsAStagePixel(_Screen.Layer().Context().GetDimensions(), MCRmlClassic::ScreenWidth);
             const std::vector<std::string> whole = names;
             MCTabsSet set = FitTabs(names, pixels);

             // Six tabs, two full teams' (36 a side): a side's later pages by their places alone, not cut before them.
             if (names != whole)
             {
                 names = std::move(shorter);
                 set = FitTabs(names, pixels);
             }

             PaintTabs(strip, set.Widths);
             int left = 0;

             for (size_t at = 0; at < names.size(); ++at)
             {
                 words.push_back(
                     {.Text = names[at],
                      .Box = box(left, set.Widths[at]),
                      .Words = std::format("font-size:{}px;line-height:{:.2f}px;transform:scale({:.5f})", set.Size,
                                           (at == shown ? TabLitLine : TabLine) * pixels, 1.0 / pixels)});
                 left += set.Widths[at];
             }
         });
    _Model->get().Keep("c_tab_words", _TabWords, std::move(words));
}

void MCResultsClassic::PaintTabs(MCPainter strip, const std::vector<int>& widths)
{
    const std::string panel = PanelOf(_Screen);

    if (_Steel.Panel != panel)
    {
        const auto mean = [&panel](int row, int rows, const SDL_Color& retail)
        {
            return MCRmlArt::MeanColour(panel, {.Left = SteelLeft, .Top = row, .Width = SteelWidth, .Height = rows})
                .value_or(retail);
        };

        _Steel = {.Panel = panel,
                  .Plain = mean(SteelRow, SteelHeight, RetailSteel),
                  .Lit = mean(SteelLitRow, 1, RetailSteelLit)};
    }

    const auto times = [](uint8_t channel, double by)
    { return static_cast<uint8_t>(std::min(std::lround(channel * by), long{SDL_ALPHA_OPAQUE})); };
    const auto shade = [&](double red, double green, double blue)
    {
        return Hex(
            {times(_Steel.Plain.r, red), times(_Steel.Plain.g, green), times(_Steel.Plain.b, blue), SDL_ALPHA_OPAQUE});
    };

    constexpr double ToSteel = static_cast<double>(SDL_ALPHA_OPAQUE) / SteelLevel;
    const std::string dark = shade(TabDark[0], TabDark[1], TabDark[2]);
    const std::string black = MCPainter::ColourOf(Black);
    // A row of the panel's own lit steel, along the strip's row.
    const auto litRow = [&](int row, int left, int right)
    {
        strip.Clipped(left, row, right - left, 1).Picture(-TabsLeft, row - SteelLitRow, PanelWidth, PanelHeight, panel);
    };

    const size_t shown = _Screen.PageShown();
    strip.Fill(0, 0, TabsWidth, TabsHeight - 1, Black);
    litRow(TabsHeight - 1, 0, TabsWidth);

    // The tabs, each to its black edge's column: the ones behind dark from the last one's edge (its corner shows them),
    // the lit one steel down into the panel's, its top and left lit.
    int left = 0;

    for (size_t at = 0; at < widths.size(); ++at)
    {
        const int edge = left + widths[at] - 1;

        if (at == shown)
        {
            strip.Clipped(left, 0, edge - left, TabFoot)
                .PictureTinted(0, 0, TabsWidth, TabFoot, SteelArt, shade(ToSteel, ToSteel, ToSteel));
            litRow(0, left, edge);
            strip.Fill(left, 0, 1, TabsHeight - 1, Hex(_Steel.Lit));
        }
        else
        {
            const int from = std::max(left - 1, 0);
            strip.Fill(from, 0, edge - from, TabDarkHeight, dark);
        }

        // Past its tip, the next one, or nothing.
        strip.Fill(edge - 1, 0, 1, TabTip, at + 1 < widths.size() ? dark : black);
        left = edge + 1;
    }

    // Their ends over them: 1998's corner; before the lit one, its notch.
    left = 0;

    for (size_t at = 0; at < widths.size(); ++at)
    {
        const int edge = left + widths[at] - 1;

        if (at + 1 == shown)
        {
            strip.Fill(edge, 0, 1, TabsHeight - 1, Black);
            strip.Fill(edge + 1 - TabNotch, 0, TabNotch, 1, Black);
        }
        else
        {
            strip.Picture(edge - TabEdge, 0, TabEndWidth, TabsHeight, at == shown ? TabEndArt : TabDarkEndArt);
        }

        left = edge + 1;
    }
}

void MCResultsClassic::ShowWays()
{
    MCRmlModel& model = _Model->get();
    const MCWay& moveOn = WayOf(_Screen.MoveOnWord());
    const MCWay& rematch = WayOf(_Screen.RematchWord());
    model.Keep("c_move_on", _MoveOn, WayArt(moveOn.Up));
    model.Keep("c_move_on_held", _MoveOnHeld, WayArt(moveOn.Held));
    model.Keep("c_rematch", _Rematch, WayArt(rematch.Up));
    model.Keep("c_rematch_held", _RematchHeld, WayArt(rematch.Held));
    const MCShared shared{.Rematch = _Screen.RematchShown(),
                          .RematchLeads = _Screen.RematchLeads(),
                          .RematchChosen = _Screen.RematchChosen(),
                          .Retry = _Screen.RetryShown(),
                          .Page = _Screen.PageShown(),
                          .Pages = _Screen.Pages().size()};

    if (_Shared == shared)
    {
        return;
    }

    _Shared = shared;

    for (const char* name :
         {"rematch", "rematchLeads", "rematchChosen", "retry", "pagesSwitched", "pages", "pageShown"})
    {
        model.Changed(name);
    }
}

void MCResultsClassic::OnFrame()
{
    if (!_Model.has_value())
    {
        return;
    }

    if (_Hand.Repeat())
    {
        ShowSalvage();
    }

    if (_PaintedFor.has_value() && _PaintedFor != PaintsFor())
    {
        Show();
    }
}

std::optional<MCRmlScreen::MCDrawnList> MCResultsClassic::ListAt(Rml::Vector2i point) const
{
    const MCOptionalRef<Rml::Element> list = _Screen.ElementById(SalvageId);
    const Rml::Element* at = _Screen.Layer().Context().GetElementAtPoint(Rml::Vector2f(point));
    return _Scroll.Scrolls() && list.has_value() && at == &list->get()
               ? std::optional(MCRmlScreen::MCDrawnList{.Offset = _Scroll.Offset(), .Length = _Scroll.ContentHeight()})
               : std::nullopt;
}

bool MCResultsClassic::ScrollList(float pixels)
{
    const bool scrolled = _Scroll.Move(
        pixels / MCRmlClassic::PixelsAStagePixel(_Screen.Layer().Context().GetDimensions(), MCRmlClassic::ScreenWidth));
    ShowSalvage();
    return scrolled;
}

bool MCResultsClassic::OnKey(int key)
{
    if (!_Scroll.Scrolls())
    {
        return false;
    }

    constexpr int PaneRows = SalvageHeight / SalvageStep - 1;
    int rows = 0;

    switch (key)
    {
        case Rml::Input::KI_UP:
            rows = -1;
            break;
        case Rml::Input::KI_DOWN:
            rows = 1;
            break;
        case Rml::Input::KI_PRIOR:
            rows = -PaneRows;
            break;
        case Rml::Input::KI_NEXT:
            rows = PaneRows;
            break;
        case Rml::Input::KI_HOME:
            rows = -_Scroll.ContentHeight() / SalvageStep;
            break;
        case Rml::Input::KI_END:
            rows = _Scroll.ContentHeight() / SalvageStep;
            break;
        default:
            return false;
    }

    _Scroll.ScrollRows(rows);
    ShowSalvage();
    return true;
}

std::vector<std::string> MCResultsClassic::Pictures(bool match)
{
    // Its fills' and words' colours, read once (a mission started without the campaign's pages).
    static_cast<void>(MCPainter::ColourOf(Black));
    std::vector<std::string> pictures = {std::string(KilledArt), std::string(LostUnitArt), Art(CardArt),
                                         Art(DoneMarkArt),       Art(FailedMarkArt),       Art(LostArt)};
    const auto add = [&pictures](std::initializer_list<std::string_view> names)
    { std::ranges::transform(names, std::back_inserter(pictures), [](std::string_view name) { return Art(name); }); };

    if (match)
    {
        add({MatchPanelArt, MatchWonArt, FriendlyTabArt, EnemyTabArt});
    }
    else
    {
        add({PanelArt, WonArt, UpHeldArt, DownHeldArt});
    }

    std::ranges::transform(std::array{SteelArt, TabEndArt, TabDarkEndArt}, std::back_inserter(pictures), FromFiles);
    pictures.insert(pictures.end(), RetryArt.begin(), RetryArt.end());

    for (const MCWay& way : Ways)
    {
        pictures.push_back(FromFiles(WayArt(way.Up)));
        pictures.push_back(FromFiles(WayArt(way.Held)));
    }

    return pictures;
}

auto MCResultsClassic::Seen() const -> MCSeen
{
    MCSeen seen{
        .Painted = _Painted, .Told = _Told, .SalvageOffset = _Scroll.Offset(), .SalvageScrolls = _Scroll.Scrolls()};

    for (const MCPart& part : _Parts)
    {
        for (const MCDrawn& drawn : part.Drawn)
        {
            if (drawn.CutWidth > 0 && !drawn.Text.empty())
            {
                seen.Words.push_back(drawn.Text);
            }

            if (drawn.CutWidth > 0 && !drawn.Source.empty())
            {
                seen.Pictures.push_back(drawn.Source);
            }
        }
    }

    for (const MCTabWords& tab : _TabWords)
    {
        if (!tab.Text.empty())
        {
            seen.Words.push_back(tab.Text);
        }
    }

    return seen;
}
