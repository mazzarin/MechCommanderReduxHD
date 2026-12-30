#pragma once

// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): the parts release 12's (0.7.3's) campaign pages drew by hand,
// painted into lists of things drawn (logistics/MCClassicPainter) where and as release 12 painted them: a unit's tile
// (its MCMechBriefBlock), the 'Mech's repair block's pieces (its MCMechRepairBlock: the base, the pilot, the battle
// rating, the sliders, the diagram, the weapon list), a scroll pane's column and slider (its MCScrollPane). The pages
// (logistics/MCCampaignClassic) put them together; each is a part that can be swapped for a modern one on its own.

#include "logistics/MCClassicPainter.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCPlanningActions.h"
#include "logistics/MCSmuti.h"
#include "main/MCLogisticsShared.h"
#include "sound/MCMenuSounds.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class MCLogMech;
class MCLogPart;
class MCLogVehicle;
class MCLogWarrior;
struct MCLogInventoryItem;

/// <summary>What a CLASSIC page's parts ask of the campaign screen they're on (logistics/MCCampaignClassic).</summary>
class MCClassicHost
{
public:
    MCClassicHost() = default;
    MCClassicHost(const MCClassicHost&) = delete;
    MCClassicHost& operator=(const MCClassicHost&) = delete;
    virtual ~MCClassicHost() = default;

    /// <summary>The ticker's help line: release 12's string <paramref name="id"/>, or none (cleared).</summary>
    virtual void ShowHelp(std::optional<uint32_t> id) = 0;
    /// <summary>Port-only: the ticker's help line in our own words, over what 1998 has no string for.</summary>
    virtual void ShowHelpLine(std::string_view words) = 0;
    /// <summary>The bar's zones' hover help, its buttons' lights off first (release 12's): whether one holds the mouse.</summary>
    virtual bool BarHover(int x, int y) = 0;
    /// <summary>The bar's buttons pressed: whether one took it.</summary>
    virtual bool BarClick(int x, int y) = 0;
    /// <summary>What the planning pages have open, MODERN's too (MCCampaignScreen's).</summary>
    virtual MCPlanningActions::MCOpen& Open() const = 0;
    /// <summary>Release 12's ShowLogMessage: its message box, which takes every event till its OK.</summary>
    virtual void ShowMessage(std::string text) = 0;
    /// <summary>
    /// Release 12's two-button message box (its CheckExit's): <paramref name="ok"/> done on its OK (Return), nothing on its
    /// CANCEL (Escape).
    /// </summary>
    virtual void Ask(std::string text, std::function<void()> ok) = 0;
    /// <summary>
    /// Release 12's REFIT ALL question (its MCRefitDialog): the damaged parts with no spare, <paramref name="missing"/>
    /// comma-separated, and its OK (Return), which runs <paramref name="strip"/>; CANCEL (Escape) leaves them.
    /// </summary>
    virtual void ShowRefit(std::string missing, std::function<void()> strip) = 0;
    /// <summary>
    /// Port-only: the page's lists from <paramref name="first"/> on replaced, each another's now: one scrolled by the
    /// pressed wheel or a finger is let go.
    /// </summary>
    virtual void LetGoLists(int first) = 0;
    /// <summary>
    /// Port-only: how much wider than 640 the stage is (a window wider than 4:3): the bar's RP and clock move right by it,
    /// the dialogs centred on the stage.
    /// </summary>
    virtual int Extra() const = 0;
    /// <summary>
    /// Port-only: how much wider than 1998's the page's left column (left of x 0xd2) is on a wide stage: the stage's
    /// extra width up to 16:9; past it, what PURCHASING's and the 'MECH BAY's right part, drawn larger, leaves. The rest
    /// of the page is 1998's moved right by it, as the pages see the mouse (MCCampaignClassic::OnMouse).
    /// </summary>
    virtual int LeftExtra() const = 0;
    /// <summary>
    /// Port-only: the rows of 1998's right part that a stage wider than 16:9 cuts off at its bottom (PURCHASING's and the
    /// 'MECH BAY's right part drawn larger, its panes shorter); 0 up to 16:9.
    /// </summary>
    virtual int PaneCut() const = 0;
    /// <summary>
    /// Port-only: the rows the left column's list and its tabs start lower by, and are shorter by: TRADE's button's in a
    /// co-op campaign whose games all trade, else 0.
    /// </summary>
    virtual int RowsDown() const = 0;
    /// <summary>The rows a tab strip's picture is drawn without: <paramref name="folds"/> with TRADE's button, else none.</summary>
    std::span<const MCClassicTokens::MCFold> Folded(std::span<const MCClassicTokens::MCFold> folds) const
    {
        return RowsDown() > 0 ? folds : std::span<const MCClassicTokens::MCFold>();
    }

    /// <summary>The mouse's point on the stage (where a carried icon follows it, unscaled).</summary>
    virtual std::pair<int, int> StageMouse() const = 0;
    /// <summary>A carried icon's top left: <paramref name="from"/> up and left of the mouse on the stage.</summary>
    std::pair<int, int> IconAt(int from) const
    {
        const auto [x, y] = StageMouse();
        return {x - from, y - from};
    }
};

namespace MCClassicParts
{
    /// <summary>A unit's part type when it's a 'Mech (MCLogPart::PartType).</summary>
    inline constexpr int32_t MechPartType = MCLogPart::MechPart;
    using MCClassicTokens::MCZone;

    /// <summary>The mouse's events as the campaign page passes them on (MCCampaignClassic::OnMouse), and its buttons.</summary>
    inline constexpr int MouseMove = 0;
    inline constexpr int MousePress = 1;
    inline constexpr int MouseRelease = 2;
    inline constexpr int MouseWheel = 3;
    /// <summary>
    /// Port-only: a wheel notch's parts, the wheel event's steps (the 1998 game's whole notches, a row each, cut a
    /// trackpad's small turns to nothing or a whole row): a pane scrolls by a part of its step for each.
    /// </summary>
    inline constexpr int WheelParts = 16;
    inline constexpr int LeftButton = 0;
    inline constexpr int RightButton = 1;

    /// <summary>
    /// Port-only (co-op; the workspace's SPEC-coop.md, "Between missions"): whether a planning action (MCPlanningActions)
    /// was done here; one that wasn't (its thing not in the seat's lists, or the store without it) plays the refused
    /// sound. Both looks'.
    /// </summary>
    template <class T> bool Done(const MCPlanningActions::MCActed<T>& acted)
    {
        if (!acted.has_value())
        {
            PlayLogSound(MCMenuSounds::RefusedSound);
        }

        return acted.has_value();
    }

    /// <summary>
    /// Port-only (co-op in CLASSIC): whether a co-op seat's lists were replaced (a seat's state or a save read,
    /// MCCoopCompany::ImagesRead) since <paramref name="seen"/>, which is brought up to date; never outside a co-op
    /// campaign. Another player's order done on the host changes the shop's stock alone (MCPlanningActions::Replaced).
    /// </summary>
    bool ListsReplaced(uint64_t& seen);

    /// <summary>The clock the pages' repeats and blinks run on, in milliseconds.</summary>
    uint64_t NowMs();

    /// <summary>A MechWarrior's speech <paramref name="speech"/> in their voice <paramref name="audio"/>.</summary>
    void PlayPilotSpeech(const std::string& audio, int32_t speech);
    /// <summary>A MechWarrior picked up, in their voice <paramref name="audio"/>: their name, unless the voice is
    /// another's (MCSoundSystem::PlayPilotPicked).</summary>
    void PlayPilotPicked(const std::string& audio, const std::string& callsign);

    /// <summary>
    /// Port-only: the picture <paramref name="source"/> (<paramref name="width"/> x <paramref name="height"/>) at
    /// (<paramref name="x"/>, <paramref name="y"/>) without the rows of <paramref name="folds"/>, those under each moved up
    /// over it.
    /// </summary>
    void PaintFolded(MCPainter& painter, int x, int y, int width, int height, std::string_view source,
                     std::span<const MCClassicTokens::MCFold> folds);

    /// <summary>Port-only: the picture's row drawn <paramref name="row"/> rows from its top without <paramref name="folds"/>'.</summary>
    int UnfoldedRow(int row, std::span<const MCClassicTokens::MCFold> folds);

    /// <summary>
    /// Port-only: a page's picture's left column, <paramref name="width"/> wide, as <paramref name="paint"/> paints it, its
    /// list's head moved <paramref name="down"/> rows down for TRADE's button (MCClassicHost::RowsDown) and its list as
    /// much shorter; 1998's with none.
    /// </summary>
    template <class T> void PaintLowered(MCPainter& painter, int width, int down, const T& paint)
    {
        using namespace MCClassicTokens::Campaign;

        if (down == 0)
        {
            paint(painter);
            return;
        }

        const int below = LoweredTo + down;
        MCPainter above = painter.Clipped(0, 0, width, LoweredFrom);
        MCPainter moved = painter.Clipped(0, LoweredFrom, width, below - LoweredFrom).At(0, down);
        MCPainter rest = painter.Clipped(0, below, width, MCClassicTokens::Screen::ScreenHeight - below);
        paint(above);
        paint(moved);
        paint(rest);
    }

    /// <summary>
    /// Port-only: a picture of 1998's that can be drawn at another width: its size, its two ends' widths, and a stretch
    /// alike all the way across (at the columns beside it too), drawn over all that's between them, its word with it.
    /// </summary>
    struct MCPlate
    {
        int Width = 0;
        int Height = 0;
        int LeftEnd = 0;
        int RightEnd = 0;
        int SliceLeft = 0;
        int SliceWidth = 0;
    };

    /// <summary>The plate <paramref name="source"/> drawn <paramref name="width"/> wide at (<paramref name="x"/>, <paramref name="y"/>).</summary>
    void PaintPlate(MCPainter& painter, int x, int y, int width, std::string_view source, const MCPlate& plate);

    /// <summary>A carried icon's edge (release 12's MCDragIcon::Begin), round a box <paramref name="width"/> x <paramref name="height"/>.</summary>
    void PaintIconEdge(MCPainter& painter, int width, int height);

    /// <summary>The pilot <paramref name="mech"/> carries (a match's other player's from the network); none.</summary>
    std::shared_ptr<MCLogWarrior> PilotOf(const MCLogMech& mech);

    /// <summary>A MechWarrior's portrait by its picture's file name (<c>pilot03.tga</c>): logart's, as the rows drew it.</summary>
    std::string PortraitSource(std::string_view picture);

    /// <summary>
    /// Release 12's DrawPilotSkillBar: a skill <paramref name="value"/> as a bar <paramref name="width"/> wide at
    /// (<paramref name="x"/>, <paramref name="y"/>), four rows high.
    /// </summary>
    void PaintSkillBar(MCPainter& painter, int32_t value, int x, int y, int width);

    /// <summary>A MechWarrior's health as <paramref name="pips"/> red pips from (<paramref name="x"/>, <paramref name="y"/>), three apart.</summary>
    void PaintPips(MCPainter& painter, int x, int y, int pips);

    /// <summary>
    /// Port-only: where the game's formatter's runs are drawn, asked for each in turn, where the letters are smaller than
    /// their place (MCRmlGameFonts::WidthShown): a run that goes on from the one before (a line changing colour, as a
    /// name's in the chat) starts where that one's letters end, and a centred line is centred as it's drawn.
    /// </summary>
    class MCRunPlaces
    {
    public:
        int LeftOf(const MCSmuti::MCRun& run, MCRmlGameFonts::MCPart part = MCRmlGameFonts::MCPart::Stage);

    private:
        /// <summary>The run before's line and end by the formatter (none: no run yet), and its letters' end.</summary>
        std::optional<int> _Line;
        int _End = 0;
        int _ShownEnd = 0;
    };

    /// <summary>
    /// Release 12's DrawInfoDescription: <paramref name="description"/> as its formatter wrote it, its first font
    /// made the blue drop font's (PrepareInfoDescription), in a view <paramref name="width"/> x
    /// <paramref name="height"/> at (<paramref name="x"/>, <paramref name="y"/>) that cuts it.
    /// </summary>
    void PaintDescription(MCPainter& painter, std::string_view description, int x, int y, int width, int height);

    /// <summary>
    /// <paramref name="part"/>'s tile at the painter's (0, 0) (release 12's PaintBlock): its art, the pilot's callsign
    /// (a vehicle's file name), the outline, the pilot's picture, the status and health bars; framed in a drop slot.
    /// </summary>
    void PaintTile(MCPainter& painter, const MCLogPart& part, bool framed);

    /// <summary>
    /// Release 12's MCScrollPane's place in content taller than its pane: its percent scrolled, the slider's place and
    /// size, an arrow held, the slider dragged. Its arrows and the wheel step the slider by the black font's height, or
    /// a list's by whole rows (its MCListView's, while it has a row).
    /// </summary>
    class MCScroll
    {
    public:
        /// <summary>The pane <paramref name="paneHeight"/> rows high.</summary>
        explicit MCScroll(int paneHeight = 0) : _PaneHeight(paneHeight) {}

        /// <summary>
        /// Content <paramref name="height"/> rows high shown (ShowContent): from its top, or with
        /// <paramref name="keep"/> where it was scrolled to.
        /// </summary>
        void Show(int height, bool keep);
        void SetScrollPos(float position);
        void SetSliderPos(int position);
        /// <summary>How far the content is scrolled, in rows.</summary>
        int Offset() const;
        int PaneHeight() const { return _PaneHeight; }
        /// <summary>
        /// Port-only: the pane made <paramref name="height"/> rows high (a wide stage's shorter right part), its content
        /// kept where it was scrolled to.
        /// </summary>
        void SetPaneHeight(int height);
        int ContentHeight() const { return _ContentHeight; }
        int SliderPos() const { return _SliderPos; }
        int SliderHeight() const { return _SliderHeight; }
        /// <summary>The arrow shown pressed: 0 none, -1 up, 1 down.</summary>
        int HeldArrow() const { return _Grabbed && _SliderHeight > 0 ? _Arrow : 0; }
        bool Grabbed() const { return _Grabbed; }

        /// <summary>The left button down in the column at <paramref name="y"/> rows from the pane's top.</summary>
        void Press(int y);
        /// <summary>The left button up, over the column or not.</summary>
        void Release(bool overColumn);
        /// <summary>The mouse moved to <paramref name="y"/> rows from the pane's top while grabbed.</summary>
        void Drag(int y);
        /// <summary>The arrow's 200 ms repeat while held, the mouse <paramref name="y"/> rows from the pane's top.</summary>
        void Repeat(int y);
        /// <summary>
        /// The wheel turned <paramref name="parts"/> parts of a notch (<see cref="WheelParts"/>, up negative): a notch a
        /// row (release 12's), a part of one for a part of a notch, not caught to a row's top; whether it scrolled.
        /// </summary>
        bool Wheel(int parts);
        /// <summary>
        /// Port-only: the content scrolled <paramref name="rows"/> of its pixel rows down (up negative), a part of one kept
        /// (the wheel pressed and moved, a finger); whether it has more than its pane shows.
        /// </summary>
        bool Move(float rows);
        /// <summary>
        /// Port-only: a list's rows (<see cref="SetRowHeight"/>) scrolled <paramref name="rows"/> of them down (up
        /// negative), one's top at the pane's, as its arrows step (the keys); whether it has more than its pane shows.
        /// </summary>
        bool ScrollRows(int rows);
        /// <summary>Port-only: whether it has more than its pane shows.</summary>
        bool Scrolls() const { return _SliderHeight != 0; }
        /// <summary>A list's rows <paramref name="height"/> rows high (0: no rows), which its arrows and wheel step by.</summary>
        void SetRowHeight(int height) { _RowHeight = height; }

    private:
        void SetUpSlider();
        /// <summary>A press on the track over or under the slider: a pane's height up or <paramref name="down"/>.</summary>
        void Page(bool down);
        /// <summary>
        /// An arrow's step where there are no rows: the slider moved by the black font's height, or a page in content so
        /// long that it would pass over lines.
        /// </summary>
        void StepSlider(bool down);
        /// <summary>Release 12's ScrollToRow: <paramref name="row"/>'s top at the pane's.</summary>
        void ScrollToRow(int row);
        /// <summary>Release 12's NextRow: the row below the one at the pane's top (or the one cut there).</summary>
        int NextRow() const;
        /// <summary>The row an arrow's or the wheel's step up goes to: the one cut at the top, else the one above.</summary>
        int RowAbove() const;

        int _PaneHeight = 0;
        int _ContentHeight = 0;
        float _ScrollPos = 0.0f;
        float _ScrollUnit = 0.0f;
        float _MaxScroll = 0.0f;
        int _SliderPos = MCClassicTokens::Scroll::ArrowHeight;
        int _SliderHeight = 0;
        int _SliderMax = 0;
        int _LastOffset = 0;
        int _RowHeight = 0;
        int _Arrow = 0;
        bool _Grabbed = false;
        bool _Dragging = false;
        int _DragY = -1;
    };

    /// <summary>
    /// Port-only: the mouse on a document's scroll column and list (the room's chat, the results' salvage), taken as events
    /// of its model: a press on the column (its arrows, its track, its slider), the slider dragged, the wheel, a held
    /// arrow's repeat.
    /// </summary>
    class MCScrollHand
    {
    public:
        explicit MCScrollHand(MCScroll& scroll) : _Scroll(scroll) {}

        /// <summary>
        /// The events <paramref name="name"/><c>_press(ev.mouse_y, ev.button)</c>, <c>_drag(ev.mouse_y)</c>,
        /// <c>_release</c> and <c>_wheel(ev.wheel_delta_y)</c>, the column's top on the stage <paramref name="top"/>'s;
        /// <paramref name="moved"/> told after each (none: the screen looks each frame).
        /// </summary>
        void Bind(MCRmlModel& model, const std::string& name, std::function<int()> top,
                  std::function<void()> moved = {});
        /// <summary>Each frame: a held arrow's repeat, when it's due; whether it scrolled.</summary>
        bool Repeat();
        /// <summary>The column let go of (its document goes).</summary>
        void Release() { _Scroll.Release(false); }

    private:
        MCScroll& _Scroll;
        /// <summary>The mouse on the column, in rows from its top.</summary>
        int _Mouse = 0;
        /// <summary>When a held arrow steps again (<see cref="NowMs"/>).</summary>
        uint64_t _RepeatAt = 0;
        /// <summary>What's left of a wheel's turn: a trackpad's small ones add up to parts of a notch.</summary>
        float _Wheel = 0.0f;
    };

    /// <summary>
    /// The lines <paramref name="text"/> wraps over at <paramref name="width"/> pixels in the white font: broken at
    /// spaces, a word wider than a line cut where it fills one (release 12's WrapLines).
    /// </summary>
    std::vector<std::string> WrapLines(std::string_view text, int32_t width);

    /// <summary>Where a list (release 12's MCListView) is: its content's left, top and width, its rows' size.</summary>
    struct MCListPlace
    {
        int Left = 0;
        int Top = 0;
        int ContentWidth = 0;
        int RowWidth = 0;
        int RowHeight = 0;
    };

    /// <summary>
    /// The row of <paramref name="rows"/> a mouse event at (<paramref name="x"/>, <paramref name="y"/>) goes to, and its
    /// <paramref name="top"/> (release 12's MCListView's: a press to the first whose rows hold it; any other event, left of
    /// the column, to the first whose box, its right and bottom edges too, holds it).
    /// </summary>
    std::optional<size_t> ListRowAt(const MCListPlace& list, const MCScroll& scroll, size_t rows, int x, int y,
                                    bool press, int& top);

    /// <summary>A slider's column's pictures: its track and its arrows, plain and held (none: an arrow held looks plain).</summary>
    struct MCColumnArt
    {
        std::string_view Track;
        std::string_view Up;
        std::string_view Down;
        std::string_view UpHeld;
        std::string_view DownHeld;
    };

    /// <summary>The logistics pages' column, and the splash screens' (LOAD GAME's, LOAD MAP's: no held arrows).</summary>
    inline constexpr MCColumnArt LogisticsColumn = {.Track = "art:logart/scroll",
                                                    .Up = "art:logart/supbup",
                                                    .Down = "art:logart/sdnbup",
                                                    .UpHeld = "art:logart/lscsb03",
                                                    .DownHeld = "art:logart/lscsb04"};
    inline constexpr MCColumnArt SplashColumn = {
        .Track = "art:logart/splashscroll", .Up = "art:logart/splashsupbup", .Down = "art:logart/splashsdnbup"};

    /// <summary>
    /// A pane's slider column <paramref name="height"/> rows high at the painter's (<paramref name="x"/>,
    /// <paramref name="y"/>) (release 12's DrawSliderColumn): its track, arrows, an arrow held, the slider.
    /// </summary>
    void PaintColumn(MCPainter& painter, int x, int y, int height, const MCScroll& scroll,
                     const MCColumnArt& art = LogisticsColumn);

    /// <summary>A 'Mech's weapons and equipment as release 12's repair block listed them (SetWeaponLists).</summary>
    struct MCWeaponLists
    {
        std::vector<int32_t> Short;
        std::vector<int32_t> Medium;
        std::vector<int32_t> Long;
        std::vector<int32_t> Equipment;
        /// <summary>Each entry's copy's damage, the lists' in order.</summary>
        std::vector<int32_t> Hits;
        /// <summary>
        /// Each entry's copy (its place among the item's copies), the lists' in order: OB-291 (fixed), the copy a line
        /// shows, which the sort moves with its entry.
        /// </summary>
        std::vector<int32_t> Copies;
        /// <summary>The copies of weapons and equipment the list's height counts (SetInventory).</summary>
        int Lines = 0;
    };

    MCWeaponLists WeaponLists(const MCLogMech& mech);
    /// <summary>The weapon list's height in a pane <paramref name="paneHeight"/> rows high (SetInventory).</summary>
    int WeaponListHeight(const MCWeaponLists& lists, int paneHeight);
    /// <summary>A weapon list's line's fitted copy: its item, and that copy's item number.</summary>
    struct MCListedCopy
    {
        std::shared_ptr<MCLogInventoryItem> Item;
        uint8_t ItemNum = 0;
    };

    /// <summary>
    /// The copy on line <paramref name="line"/> of <paramref name="mech"/>'s weapon list (release 12's
    /// GetItemFromScrollPane: a heading, the short-range weapons, a heading, the medium, a heading, the long, a heading,
    /// the equipment); none on a heading or past the list.
    /// </summary>
    std::optional<MCListedCopy> CopyAtLine(const MCLogMech& mech, const MCWeaponLists& lists, int line);

    /// <summary>The weapon list <paramref name="width"/> wide at the painter's (0, 0) (release 12's DrawWeaponList).</summary>
    void PaintWeaponList(MCPainter& painter, const MCLogMech& mech, const MCWeaponLists& lists, int width, int height);

    /// <summary>A repair block's weapon tonnage bar at <paramref name="x"/>, filled <paramref name="fill"/> pixels.</summary>
    void PaintTonnageBar(MCPainter& painter, int x, int fill);

    /// <summary>
    /// <paramref name="mech"/>'s repair block in the briefing box's layout (release 12's MCMechRepairBlock::DrawBackground
    /// with a port): its base, the pilot, the buttons off, the diagram, the battle rating and the three sliders, at the
    /// painter's (0, 0). The weapon list, its column and the tonnage bar are the box's (MCBriefingBox::PaintBox).
    /// </summary>
    void PaintBriefingBlock(MCPainter& painter, const MCLogMech& mech);

    /// <summary>The <c>classic-diagram:</c> source of <paramref name="mech"/>'s damage diagram as it stands.</summary>
    std::string DiagramSource(const MCLogMech& mech);

    /// <summary>
    /// The <c>classic-diagram:</c> source of the diagram of the 'Mech drawn <paramref name="nameIndex"/>, undamaged, as
    /// release 12's store rows drew it.
    /// </summary>
    std::string WholeDiagramSource(int32_t nameIndex);

    /// <summary>
    /// The source of the height line beside the diagram of the 'Mech drawn <paramref name="nameIndex"/> (<c>lscdsm##</c>:
    /// the line its height, "11M" at its foot), as release 12's briefing box, 'MECH BAY and store rows drew it.
    /// </summary>
    std::string HeightSource(int32_t nameIndex);

    /// <summary><see cref="HeightSource(int32_t)"/> of <paramref name="mech"/>.</summary>
    std::string HeightSource(const MCLogMech& mech);

    /// <summary>A 'MECH BAY row's button shown pressed (release 12's _PressedButton).</summary>
    enum class MCRepairButton : uint8_t
    {
        None,
        /// <summary>REFIT ALL (lsrupm03).</summary>
        Refit,
        /// <summary>REPAIR ALL (lsrupm04).</summary>
        Repair,
    };

    /// <summary>What a 'MECH BAY row shows besides its 'Mech (release 12's MCMechRepairBlock's state).</summary>
    struct MCRepairLook
    {
        /// <summary>The picked unit's row (framed; the others darkened).</summary>
        bool Selected = false;
        /// <summary>The button held down.</summary>
        MCRepairButton Pressed = MCRepairButton::None;
        /// <summary>Its MechWarrior carried off (the panel blank under the icon).</summary>
        bool PilotLifted = false;
    };

    /// <summary>
    /// <paramref name="mech"/>'s 'MECH BAY row at the painter's (0, 0) (release 12's MCMechRepairBlock::DrawRow): its
    /// base, name and tonnage, the frame when picked, the status and the pilot, the buttons, the diagram, the battle
    /// rating, the three sliders, the payload, the weapon list <paramref name="list"/> scrolled, darkened when not picked.
    /// </summary>
    void PaintRepairRow(MCPainter& painter, const MCLogMech& mech, const MCRepairLook& look, const MCScroll& list,
                        const MCWeaponLists& lists);

    /// <summary>
    /// <paramref name="vehicle"/>'s row at the painter's (0, 0) (release 12's MCVehicleRepairBlock::PaintRow): the
    /// 'MECH BAY's (framed when <paramref name="selected"/>, else darkened) or, with <paramref name="briefing"/>, the
    /// briefing box's.
    /// </summary>
    void PaintVehicleRow(MCPainter& painter, const MCLogVehicle& vehicle, bool briefing, bool selected);
}
