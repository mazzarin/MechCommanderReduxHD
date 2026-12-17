#pragma once
// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): release 12's (0.7.3's) LOAD MAP screen, which the CLASSIC room's
// CHOOSE MAP and CHOOSE CAMPAIGN windows both wear (ui/classic/choose_map.rml, ui/classic/choose_campaign.rml): the main
// menu's painting, the LOAD MISSION window at its right with its list, its slider's column, its three boxes and its
// buttons, pixel for pixel. A skin: what's listed and picked is each window's own (MCChooseMapWindow's,
// MCChooseCampaignModel's), given here as rows; a row pressed, or the keys, pick through it.
// Port-only: in a wide window the painting runs on to the sides, the 1998 screen in its middle; what 1998's window had
// no place for (a map's picture, authors and words) stands in a window of the same art at the left.

#include "lib/MCOptionalRef.h"
#include "logistics/MCClassicPainter.h"
#include "logistics/MCClassicParts.h"
#include "logistics/MCClassicTokens.h"
#include "ui/MCRmlScreen.h"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

class MCRmlModel;

/// <summary>LOAD MAP's look and list in the model of a window that chooses from one.</summary>
class MCChooserClassic
{
public:
    /// <summary>A line of the list.</summary>
    struct MCRow
    {
        enum class MCKind : uint8_t
        {
            /// <summary>One to pick.</summary>
            Choice,
            /// <summary>One to pick, its own lines listed under it now (the campaign picked).</summary>
            Open,
            /// <summary>A heading, never picked.</summary>
            Heading,
        };

        /// <summary>Its words, in the 1998 font's bytes.</summary>
        std::string Name;
        MCKind Kind = MCKind::Choice;
        /// <summary>How far in it stands, in pixels.</summary>
        int Inset = 0;

        bool operator==(const MCRow&) const = default;
    };

    /// <summary>The window's three boxes under its list: OPERATION#, MISSION# and RESOURCE POINTS.</summary>
    using MCBoxes = std::array<std::string, 3>;

    /// <summary>The skin of <paramref name="screen"/>; <paramref name="title"/> (a picture's source) is lettered over LOAD MISSION.</summary>
    MCChooserClassic(MCRmlScreen& screen, std::string title);

    /// <summary>What a row picked does (its place in the rows), and LOAD (a second press of the row picked).</summary>
    std::function<void(int row)> Picking;
    std::function<void()> Loading;

    /// <summary>The skin's values and events put in the window's model.</summary>
    void Bind(MCRmlModel& model);
    /// <summary>
    /// The list's rows and the one picked (-1: none), scrolled to it when either's new and it isn't in view; the boxes'
    /// words.
    /// </summary>
    void List(const std::vector<MCRow>& rows, int picked, MCBoxes boxes);
    /// <summary>
    /// The first of <paramref name="forms"/> whose words fit box <paramref name="box"/> whole, inset at both ends (the
    /// last if none does): a box's words written shorter where 0.7.3's had none so long.
    /// </summary>
    static std::string Fitting(size_t box, std::span<const std::string> forms);
    /// <summary>The window opens anew: the next <see cref="List"/> shows its picked row, wherever the list was left.</summary>
    void Forget() { _Picked = -1; }
    /// <summary>The values as the window stands, each frame: the stage as wide as the game's window, a held arrow's step.</summary>
    void Show(MCRmlModel& model);
    /// <summary>The arrows, PAGE UP and DOWN, HOME and END (RmlUi's key) pick along the list; whether it was one.</summary>
    bool Key(int key);
    /// <summary>The window leaves CLASSIC: a slider or arrow held is let go.</summary>
    void LetGo() { _Scroll.Release(false); }

    /// <summary>
    /// Port-only: the list under the window's pixel <paramref name="point"/> while it has more than it shows
    /// (MCRmlScreen::DrawnListAt); and it scrolled <paramref name="pixels"/> of the window's down.
    /// </summary>
    std::optional<MCRmlScreen::MCDrawnList> ListAt(Rml::Vector2i point) const;
    bool ScrollList(float pixels);

    /// <summary>For the tests: how the skin stands.</summary>
    struct MCSeen
    {
        std::vector<std::string> Rows;
        int Picked = -1;
        int Offset = 0;
        int Left = 0;
        MCBoxes Boxes;
    };

    MCSeen Seen() const;
    /// <summary>For the tests: the middle of row <paramref name="row"/> on the stage, as the list is scrolled.</summary>
    std::pair<int, int> PointOf(int row) const;

private:
    void PaintLook();
    void PaintList();
    template <typename T> void Keep(const char* name, T& value, T now);
    /// <summary>The row the mouse is on, the headings left out; none past the last.</summary>
    std::optional<int> RowAt(int y) const;
    /// <summary>The nearest row to pick from <paramref name="from"/> on, going <paramref name="step"/>; none past the end.</summary>
    std::optional<int> Next(int from, int step) const;
    void Pick(int row);
    /// <summary>The list scrolled just enough that row <paramref name="row"/> is whole.</summary>
    void ScrollTo(int row);
    void Press(int x, int y);

    MCRmlScreen& _Screen;
    MCOptionalRef<MCRmlModel> _Model;
    std::string _Title;
    std::vector<MCRow> _Rows;
    int _Picked = -1;
    MCBoxes _Boxes;
    MCClassicParts::MCScroll _Scroll;
    uint64_t _RepeatAt = 0;
    /// <summary>Presses on rows since the list last changed under them: a double click loads only a row that stood still.</summary>
    int _Presses = 0;
    int _MouseY = 0;
    float _Wheel = 0.0f;
    int _StageWidth = MCClassicTokens::Screen::ScreenWidth;
    /// <summary>How much wider than 640 the stage is, and the 1998 screen's left on it.</summary>
    int _Wide = 0;
    int _Left = 0;
    std::vector<MCDrawn> _Look;
    std::vector<MCDrawn> _ListDrawn;
};
