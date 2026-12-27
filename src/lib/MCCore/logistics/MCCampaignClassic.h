#pragma once

// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): the campaign's pages as release 12 (0.7.3) drew them, pixel for
// pixel, as one RmlUi document (ui/classic/campaign.rml) on the campaign screen's model: BRIEFING/DEPLOYMENT,
// PURCHASING (logistics/MCPurchaseClassic) and the 'MECH BAY (logistics/MCMechBayClassic) under the bar they share (the
// four buttons, the ticker, RP and the clock), and release 12's message box and refit question over them. Each part of a
// page is a list of things drawn (logistics/MCClassicPainter, logistics/MCClassicParts) as release 12 painted it, made
// from the game's state each frame; the mouse is read on the stage and routed as release 12's screens routed it (by
// their own rectangles, to the part under it or to the page). The drop's rules are MCDeploy's, the screen's flow
// MCCampaignScreen's. In a match, release 12's too: the chat on BRIEFING's operation tab (with TEAM, its line typed in
// the document's box), the chat's tab or BRIEFING's button blinking while a line waits unread, the players' lights,
// each lance's line to its drop zone, and its question before the match is left.

#include "logistics/MCCampaignMenu.h"
#include "logistics/MCClassicLetters.h"
#include "logistics/MCClassicMatch.h"
#include "logistics/MCClassicPainter.h"
#include "logistics/MCClassicParts.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCMechBayClassic.h"
#include "logistics/MCPurchaseClassic.h"
#include "logistics/MCTradeClassic.h"
#include "logistics/MCSmuti.h"
#include "ui/MCRmlClassic.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class MCLogPart;
class MCOperationVideo;
class MCRmlModel;

class MCCampaignClassic : public MCClassicHost
{
public:
    /// <summary>The CLASSIC campaign's document.</summary>
    static constexpr const char* Document = "classic/campaign.rml";

    explicit MCCampaignClassic(MCCampaignScreen& screen);
    ~MCCampaignClassic() override;
    MCCampaignClassic(const MCCampaignClassic&) = delete;
    MCCampaignClassic& operator=(const MCCampaignClassic&) = delete;

    /// <summary>The CLASSIC values and events put in the campaign's model.</summary>
    void Bind(MCRmlModel& model);
    /// <summary>The screen set up for the mission logistics has now, on <paramref name="tab"/>.</summary>
    void SetUp(MCCampaignScreen::MCTab tab);
    /// <summary>A page shown: release 12's SetUpBriefingScreen, SetUpPurchaseScreen or SetUpRepairScreen.</summary>
    void ShowPage(MCCampaignScreen::MCTab tab);
    void OnHide();

    /// <summary>Port-only: whether something is held half done: a carry, a deal, a knob, a message, a slide.</summary>
    bool Holds() const;
    /// <summary>Port-only: whether the pages are set up for the mission logistics has now.</summary>
    bool SetUpOnce() const;
    /// <summary>Port-only: CLASSIC left for MODERN: the video stopped, its model let go.</summary>
    void Leave();
    /// <summary>
    /// Port-only: back from MODERN on <paramref name="tab"/> (<see cref="Bind"/> done): the page where it was left, its
    /// lists as scrolled, or another shown, the first time set up as it opens; on what MODERN has open (<see cref="Open"/>).
    /// </summary>
    void Resume(MCCampaignScreen::MCTab tab);
    /// <summary>The chat's line MODERN had, whole.</summary>
    void TakeSaid(const std::string& typed) { _Box.Take(typed); }
    /// <summary>
    /// Escape: a message closed, a yes-or-no question's CANCEL (OB-074, fixed; the refit question's too), PURCHASING's
    /// dialog's CANCEL, a thing in hand put back, the operation's video stopped while it plays (release 12's); whether
    /// it did anything.
    /// </summary>
    bool Back();
    /// <summary>A key on the page: Return is the message box's OK and PURCHASING's dialog's ACCEPT; whether it took it.</summary>
    bool OnKey(int key);
    void Ask(std::string text, std::function<void()> ok) override;
    /// <summary>Port-only (Redux HD): <see cref="Ask"/>, its box going unanswered once <paramref name="stands"/> says no.</summary>
    void AskWhile(std::function<bool()> stands, std::string text, std::function<void()> ok);
    /// <summary>Whether a match's chat shows (BRIEFING on its operation tab): lines coming then aren't unread.</summary>
    bool ChatOpen() const;
    /// <summary>Release 12's SetUp*Inv(true, true) on PURCHASING or the 'MECH BAY alone: its logistics test's steps.</summary>
    void ShowInventory(MCClassicInventory::MCTab tab);
    /// <summary>The values as the campaign stands, the model told of those that changed.</summary>
    void Show(MCRmlModel& model);
    /// <summary>Whether a slide between pages shows (until the first frame drawn after its quarter-second).</summary>
    bool Sliding() const { return _Slide.has_value(); }
    /// <summary>
    /// How far from its place the slide's picture over is drawn <paramref name="elapsed"/> ms into it, in 1998's pixels:
    /// coming in from the left (<paramref name="in"/>) or going off to it, across <paramref name="width"/>. Release 12's
    /// place (whole pixels of 1998's), then left to the window's next whole pixel (<paramref name="pixels"/> of the
    /// window's to one), so it never shows past that place: nothing of it as it starts in.
    /// </summary>
    static double SlideShift(bool in, uint64_t elapsed, int width, double pixels);
    /// <summary>The 'MECH BAY's page: a test's look.</summary>
    const MCMechBayClassic& MechBay() const { return _MechBay; }
    /// <summary>The red help line as it stands (a test's look).</summary>
    const std::string& HelpLine() const { return _Ticker; }
    /// <summary>
    /// The ticker's line as drawn, in the game fonts' characters: the help line, or port-only (Redux HD) the host's REMOVE
    /// on the player it names, or that the game is reconnecting (MCRoomEnd::ReconnectingLine) while it is.
    /// </summary>
    std::string TickerLine() const;
    /// <summary>The message box's words, its lines joined by a space; empty with none up (a test's look).</summary>
    std::string MessageWords() const;
    const MCPurchaseClassic& Purchase() const { return _Purchase; }
    /// <summary>Co-op's TRADE: a test's look.</summary>
    const MCTradeClassic& TradePage() const { return _TradePage; }
    /// <summary>The unit BRIEFING's box shows (the tests); null with none.</summary>
    std::shared_ptr<MCLogPart> BoxUnit() const;
    MCPlanningActions::MCOpen& Open() const override;
    /// <summary>How much wider than 640 the stage is as last shown (a window wider than 4:3).</summary>
    int Extra() const override { return _Extra; }
    int LeftExtra() const override;
    int PaneCut() const override;
    int RowsDown() const override { return _Trades ? MCClassicTokens::Campaign::ButtonStep : 0; }
    std::pair<int, int> StageMouse() const override { return {_MouseX, _MouseY}; }
    /// <summary>
    /// Port-only: where the page's right part (1998's right of x 0xd2, below the bar's row) begins on the stage, and the
    /// scale it's drawn at (more than 1 on PURCHASING and the 'MECH BAY past 16:9).
    /// </summary>
    int PaneLeft() const;
    double PaneScale() const;
    /// <summary>
    /// Port-only (SPEC-menus.md: no late read): every picture PURCHASING and the 'MECH BAY can draw, as the pages stood
    /// when one last showed (each page's PaintAll: every tab's rows, the store's variants, the force's rows each way,
    /// the dialogs, the message box), which the screen reads ahead (MCCampaignScreen::LaterPictures) and a press of
    /// the bar waits for.
    /// </summary>
    const std::vector<std::string>& PagesPictures() const { return _PagesPictures; }
    /// <summary>
    /// Port-only (0.9.2's menus' delays): the pictures every part of the page draws as painted now, each once, so the
    /// change to the campaign reads them off the game's thread before its first layout would make them there
    /// (MCCampaignScreen::ReadPagePictures).
    /// </summary>
    std::vector<std::string> ShownPictures() const;
    /// <summary>
    /// Port-only: the page's list under the window's pixel <paramref name="point"/> (MCRmlScreen::DrawnListAt), while
    /// nothing is held or stands over the page; and it scrolled (MCRmlScreen::ScrollDrawnList).
    /// </summary>
    std::optional<MCRmlScreen::MCDrawnList> ListAt(Rml::Vector2i point);
    bool ScrollList(int which, float pixels);
    /// <summary>How far down the list <paramref name="which"/> of <see cref="ListAt"/> is, in its pixel rows (a test's look).</summary>
    int ListOffset(int which);
    /// <summary>Port-only: how many of the lists drawn were made anew so far: none in a frame that draws what shows.</summary>
    uint64_t ListsMade() const { return _ListsMade; }

private:
    /// <summary>A unit carried from READY AREA or a slot (release 12's MCDragIcon), and the icon's top left.</summary>
    struct MCCarry
    {
        std::weak_ptr<MCLogPart> Part;
        std::optional<size_t> FromSlot;
        bool Right = false;
        int IconX = 0;
        int IconY = 0;
    };

    /// <summary>The pane whose scroll column holds the mouse's press.</summary>
    enum class MCPane : uint8_t
    {
        None,
        Mission,
        Ready,
        Box,
        Chat,
    };

    /// <summary>
    /// A page's picture in release 12's slide (MCLogistics::Transition's BriefingSlide, PaneSlide): BRIEFING's look, or
    /// PURCHASING's or the 'MECH BAY's pane with its emblem <see cref="EmblemShift"/> pixels right.
    /// </summary>
    struct MCSlidePicture
    {
        MCCampaignScreen::MCTab Page = MCCampaignScreen::MCTab::Briefing;
        int EmblemShift = 0;
    };

    /// <summary>
    /// Release 12's slide between pages pressed on the bar (MCLogistics::Transition): over the screen's right part for a
    /// quarter of a second, the new page's picture coming in from the left over the old one's (<see cref="In"/>), or the
    /// old one's going out to the left off the new one's.
    /// </summary>
    struct MCSlide
    {
        MCSlidePicture From;
        MCSlidePicture To;
        bool In = true;
        uint64_t StartMs = 0;
    };

    /// <summary>A line of the message box's text at its place in the box.</summary>
    struct MCMessageLine
    {
        int X = 0;
        int Y = 0;
        std::string Text;
    };

    /// <summary>
    /// Release 12's message box (its MCReusableDialog with one button, or its MCRefitDialog with OK and CANCEL): the
    /// text's lines as it wrote them, the middle pieces its frame takes (two lines each), the refit question's OK.
    /// </summary>
    struct MCMessage
    {
        std::vector<MCMessageLine> Lines;
        int Pieces = 0;
        bool TwoButton = false;
        std::function<void()> Strip;
        /// <summary>Port-only (Redux HD): whether there's still something to ask (<see cref="AskWhile"/>).</summary>
        std::function<bool()> Stands;
    };

    template <typename T> void Keep(MCRmlModel& model, const char* name, T& value, T now);
    /// <summary>A mouse event at a point of the window: 0 a move, 1 a press, 2 a release, 3 the wheel.</summary>
    void OnMouse(int kind, int x, int y, int button);
    /// <summary>The ticker's help line: release 12's string <paramref name="id"/>, or none (cleared).</summary>
    void ShowHelp(std::optional<uint32_t> id) override;
    void ShowHelpLine(std::string_view words) override;
    /// <summary>A match's player whose light the stage's point is on; none elsewhere.</summary>
    std::optional<MCRoomModel::MCPlayer> PlayerAt(int x, int y) const;
    /// <summary>The bar's zones the page's own hover help shares (release 12's ShowHoverHelp's first five); handled.</summary>
    bool BarHover(int x, int y) override;
    /// <summary>The bar's buttons pressed (release 12's HandleClick's): handled.</summary>
    bool BarClick(int x, int y) override;
    /// <summary>Release 12's ShowMenuMessage: the message box up over the page, taking every event until its OK.</summary>
    void ShowMessage(std::string text) override;
    void ShowRefit(std::string missing, std::function<void()> strip) override;
    void LetGoLists(int first) override;
    /// <summary>The box closed by its OK (the refit question's stripping what it lists), or its CANCEL.</summary>
    void CloseMessage(bool ok);
    void MessageMouse(int kind, int x, int y, int button);
    void PaintMessage(MCPainter& painter, const MCMessage& message) const;
    /// <summary>PURCHASING's or the 'MECH BAY's parts as painted: the page's look, the inventory, the pane, the icon.</summary>
    struct MCPagePainted
    {
        std::vector<MCDrawn> Look;
        std::vector<MCDrawn> PaneLook;
        std::vector<MCDrawn> Inventory;
        std::vector<MCDrawn> Pane;
        std::vector<MCDrawn> Icon;
    };

    template <typename T> static MCPagePainted PaintPage(T& page);
    /// <summary>PURCHASING's or the 'MECH BAY's parts painted: the page's look, the inventory, the pane, the icon.</summary>
    template <typename T> void PaintInventoryPage(MCRmlModel& model, T& page);
    /// <summary>
    /// Port-only (SPEC-menus.md: no late read): <see cref="PagesPictures"/> listed afresh, those new read ahead.
    /// </summary>
    void ListPagesPictures();
    /// <summary>
    /// Port-only: the lists PURCHASING and the 'MECH BAY show (their inventory, their pane, a slide between pages) made
    /// as long as their pages show them on any tab (copies painted), at the campaign's set-up in the change's dark, so a
    /// page's first show, or a slide's, makes none of their rows (RmlUi's making of a list's rows: PURCHASING's first
    /// show 12 to 23 ms more on the M4 Pro at 1920x1080; all at the set-up, 80 ms; a few a frame, a list's whole update
    /// each frame).
    /// </summary>
    void GrowLists();
    /// <summary>
    /// Port-only: a painter in 1998's places onto <paramref name="drawn"/>, a list in the right part's own element
    /// (campaign.rml's pane, its top left 1998's (0xd2, 0xe), drawn larger past 16:9).
    /// </summary>
    static MCPainter PanePainter(std::vector<MCDrawn>& drawn);
    /// <summary>Port-only: PURCHASING's and the 'MECH BAY's right part's place and scale for the stage as it is now.</summary>
    void PlacePane();
    /// <summary>Where <paramref name="page"/>'s right part goes, and its scale (TRADE's stops at 21:9's).</summary>
    MCRmlClassic::MCPanePlace PaneFor(MCCampaignScreen::MCTab page) const;
    /// <summary>
    /// Port-only: a stage point as PURCHASING and the 'MECH BAY take it: in their right part drawn larger past 16:9 (or
    /// anywhere while <paramref name="held"/> holds a column or knob there), its 1998 point moved right by the left
    /// column's extra width, as at 16:9; elsewhere the stage's.
    /// </summary>
    std::pair<int, int> PagePoint(int x, int y, bool held) const;

    /// <summary>The mission's text formatted for its pane as wide as the page now makes it (release 12's MissionTextPort).</summary>
    void WrapMission();
    /// <summary>
    /// BRIEFING's picture (lsbbk00) on a stage <see cref="_Extra"/> wider than 640: each band across it drawn to a
    /// column of the left part, that column's slice repeated across the extra width, the rest of the band after it.
    /// </summary>
    void PaintBackground(MCPainter& painter) const;
    /// <summary>
    /// Port-only (co-op's TRADE): whether its button is on the bar now (every game in the room trades), the left column's
    /// panes as tall as it leaves them.
    /// </summary>
    void FollowTrades();
    /// <summary>The bar's buttons: 1998's four, and TRADE's.</summary>
    int BarButtons() const
    {
        return _Trades ? MCClassicTokens::Campaign::MostButtons : MCClassicTokens::Campaign::Buttons;
    }

    /// <summary>TRADE's button <paramref name="face"/> (plain, lit, its page's own) on the bar, and its lamp.</summary>
    void PaintTradeButton(MCPainter& painter, int face) const;
    /// <summary>TRADE's button's word, over it.</summary>
    std::vector<MCClassicLetters::MCWords> BarWords() const;
    /// <summary>The window's pixels a 1998 pixel of the right part is drawn at (TRADE's lettered words').</summary>
    double PanePixels() const;
    /// <summary>BRIEFING's row <paramref name="y"/> as 1998's tabs had it, where TRADE's button moved them down.</summary>
    int TabRow(int y) const;
    /// <summary>
    /// The operation's art and video: release 12's 176 x 132 at 640, as large as a wider mission pane holds (its shape
    /// and margins kept), centred in it.
    /// </summary>
    MCRmlClassic::MCView OperationView() const;
    /// <summary>READY AREA's tiles across: release 12's three, more as the pane is wider.</summary>
    int ReadyColumnCount() const;
    /// <summary>Port-only: the kind of goods the page shows, or (BRIEFING) PURCHASING last did.</summary>
    MCClassicInventory::MCTab KindShown() const;
    void BriefingSetUp();
    /// <summary>A unit carried in BRIEFING put back where it was lifted from (MCDeploy::PutDown), the carry ended.</summary>
    void PutCarryBack();
    /// <summary>BRIEFING's columns let go (one held when the page is left draws its arrow up again on its return).</summary>
    void LetGoColumns();
    void BriefingFrame();
    void BriefingMouse(int kind, int x, int y, int button);
    /// <summary>BRIEFING's pane's scroll and its place on the stage, its column included (the unit box's is its list's).</summary>
    MCClassicParts::MCScroll& ScrollOf(MCPane pane);
    /// <summary>The scroll of list <paramref name="which"/> of <see cref="ListAt"/>, on the page shown.</summary>
    MCClassicParts::MCScroll& ListScroll(int which);
    MCClassicTokens::Campaign::MCZone ZoneOf(MCPane pane) const;
    /// <summary>Whether BRIEFING's pane shows now: the tab's in front, the chat's while open, the unit box's with its unit.</summary>
    bool Shows(MCPane pane) const;
    /// <summary>BRIEFING's pane shown at a point of the stage, the front one first.</summary>
    MCPane PaneAt(int x, int y) const;
    /// <summary>Whether a point of the stage is on <paramref name="pane"/>'s scroll column.</summary>
    bool OnColumn(MCPane pane, int x, int y) const;
    void BriefingHover(int x, int y);
    void BriefingClick(int x, int y);
    /// <summary>A match's chat box given the keys (a click on it: the box itself takes no mouse).</summary>
    void FocusChatBox();
    void SetUpOperation();
    void SetUpMission();
    void StopMovie();
    void ShowBox(const std::shared_ptr<MCLogPart>& part);
    void PickUp(const std::shared_ptr<MCLogPart>& part, std::optional<size_t> slot, int button, int x, int y);
    void Drop(int x, int y);
    void Launch();
    static std::optional<size_t> SlotAt(int x, int y);
    std::optional<size_t> ReadyAt(int x, int y) const;

    void PaintBar(MCPainter& painter) const;
    /// <summary>With HD art on, the bar's one metal strip from the lights' end and RP on it (MCClassicTokens::BarStrip).</summary>
    void PaintBarStrip(MCPainter& painter) const;
    /// <summary>The page in view's picture and retail's page (MCClassicTokens' RetailPicture).</summary>
    std::pair<std::string_view, MCRmlArt::MCRetailPage> PagePicture() const;
    /// <summary>
    /// The switch to MODERN's icon's colour on the page in view: its picture's RP's lettering's, else retail's
    /// (MCClassicTokens::StyleSwitch::RetailInk); read once a page.
    /// </summary>
    std::string SwitchInk();
    /// <summary>BRIEFING's own (release 12's PaintLook): its picture and what's on it, the unit box.</summary>
    void PaintBriefingLook(MCPainter& painter);
    /// <summary>The mission's pane (on the mission's tab): its text scrolled in its view, its column.</summary>
    void PaintMission(MCPainter& painter) const;
    /// <summary>A match's chat window (release 12's MCLogChatWindow): its frame, history, column and box.</summary>
    void PaintChat(MCPainter& painter) const;
    /// <summary>The chat's history laid out again for new lines or a new width, its box's line and caret.</summary>
    void FollowChat(MCRmlModel& model);
    /// <summary>
    /// Port-only (co-op in CLASSIC): a co-op guest's order answered: refused, its one sentence in the message box
    /// with release 12's refused sound ("Atlas AS7-D wasn't bought: not enough RP.").
    /// </summary>
    void TakeAnswer();
    /// <summary>A match's lights along the bar's top (release 12's MCMPPlayerLightsView), right of the left column.</summary>
    void PaintLights(MCPainter& painter) const;
    /// <summary>A match's lances' lines to their drop zones on the map (release 12's DrawDropZoneMarker).</summary>
    static void PaintZoneMarks(MCPainter& right);
    /// <summary>Whether a blinking chat button shows lit now (a line unread; release 12's quarter-second timers).</summary>
    static bool ChatBlinkLit();
    /// <summary>READY AREA: <paramref name="units"/>' tiles on the pane's black, its column.</summary>
    void PaintReady(MCPainter& painter, const std::vector<std::shared_ptr<MCLogPart>>& units) const;
    void PaintBriefing(MCRmlModel& model);
    /// <summary>The slide from page <paramref name="from"/> to the one shown now, its sound played.</summary>
    void StartSlide(MCCampaignScreen::MCTab from);
    /// <summary>
    /// The slide as it stands (none once its quarter-second is up): the picture under and the one moving over it, each
    /// in its list in the right part's element; past 16:9, BRIEFING's picture on the stage under them.
    /// </summary>
    void PaintSlide(MCRmlModel& model);
    void PaintSlidePicture(MCPainter& painter, const MCSlidePicture& picture);
    /// <summary>
    /// BRIEFING's picture in a slide (release 12's BriefingSlide) on the stage, over the box <paramref name="width"/> x
    /// <paramref name="height"/> at (<paramref name="x"/>, <paramref name="y"/>) wiped first.
    /// </summary>
    void PaintBriefingPicture(MCPainter& stage, int x, int y, int width, int height);

    MCCampaignScreen& _Screen;
    MCOptionalRef<MCRmlModel> _Model;
    MCCampaignScreen::MCTab _Page = MCCampaignScreen::MCTab::Briefing;
    int _PageShown = 0;
    bool _IsSetUp = false;
    /// <summary>
    /// Port-only: how much wider than 640 the stage is (each page fills a window wider than 4:3, its left column taking
    /// the width, the rest moved right).
    /// </summary>
    int _Extra = 0;
    int _StageWidth = MCRmlClassic::ScreenWidth;
    /// <summary>
    /// Port-only: PURCHASING's and the 'MECH BAY's right part: its left on the stage, its scale, the rows of 1998's it
    /// cuts off at the stage's bottom, its element's transform and height (in 1998's rows) as shown.
    /// </summary>
    int _PaneLeft = MCClassicTokens::Screen::PaneLeft;
    double _PaneScale = 1.0;
    int _PaneCut = 0;
    bool _Trades = false;
    std::vector<MCClassicLetters::MCWords> _BarWords;
    std::string _PaneTransform;
    std::string _PaneHeightShown;
    int _BoxFadeLeft = 0;
    int _VideoLeft = 0;
    int _VideoTop = 0;
    int _VideoWidth = 0;
    /// <summary>The extra width the mission's text was last formatted for.</summary>
    int _WrappedExtra = -1;

    // The bar.
    std::optional<int> _Lit;
    std::string _Ticker;
    /// <summary>Port-only (Redux HD): the player it names, pointed at by their light; 0 for any other line.</summary>
    uint32_t _TickerPlayer = 0;
    bool _Locked = false;

    // BRIEFING: the tab in front, the operation's art and video, the mission's text, READY AREA, the box, a carry.
    std::string _Mission;
    bool _OperationTab = false;
    bool _MovieStarted = false;
    int _MovieOver = 0;
    bool _PlayMovie = false;
    bool _OperationShown = false;
    bool _OperationPictureShown = false;
    std::optional<uint64_t> _MovieDelayFrom;
    std::unique_ptr<MCOperationVideo> _Video;
    std::string _OperationPicture;
    std::string _MapSource;
    std::vector<MCSmuti::MCRun> _MissionRuns;
    int _MissionHeight = 0;
    MCClassicParts::MCScroll _MissionScroll;
    std::vector<std::weak_ptr<MCLogPart>> _Ready;
    MCClassicParts::MCScroll _ReadyScroll;
    /// <summary>The box's parts' list, and the unit it was scrolled for.</summary>
    MCClassicParts::MCScroll _BoxScroll;
    std::weak_ptr<MCLogPart> _BoxListed;
    int _BoxLines = -1;
    std::optional<MCCarry> _Carry;
    MCPane _Grabbed = MCPane::None;
    uint64_t _RepeatAt = 0;
    int _MouseX = 0;
    int _MouseY = 0;
    /// <summary>Port-only: the wheel's turn not yet a whole part of a notch (MCClassicParts::WheelParts).</summary>
    float _WheelTurn = 0.0f;
    /// <summary>
    /// A match's chat on BRIEFING: its history's column, its lines laid out (and the chat's lines, clears and the
    /// history's width they were laid out for), its box's line and caret, TEAM pressed in and under the mouse; whether
    /// the document's box shows, and its width. The lights as last shown (pointing at one names its player).
    /// </summary>
    MCClassicParts::MCScroll _ChatScroll;
    std::vector<MCClassicMatch::MCHistoryRun> _ChatRuns;
    std::optional<MCClassicMatch::MCHistoryFrom> _ChatFrom;
    MCClassicMatch::MCChatBox _Box;
    bool _TeamLit = false;
    bool _ChatOn = false;
    int _SayWidth = 0;
    std::vector<MCClassicMatch::MCLight> _Lights;
    bool _LaunchPressed = false;

    // PURCHASING, the 'MECH BAY, co-op's TRADE, and the message box over every page.
    MCPurchaseClassic _Purchase{*this};
    MCMechBayClassic _MechBay{*this};
    MCTradeClassic _TradePage{*this};
    std::optional<MCMessage> _Message;
    std::optional<MCSlide> _Slide;
    /// <summary>The page a press of the bar left, until the page it pressed shows (the screen may wait for its pictures).</summary>
    std::optional<MCCampaignScreen::MCTab> _SlideFrom;
    std::vector<std::string> _PagesPictures;
    uint64_t _ListsMade = 0;

    // What the document draws (each a part of the page, in release 12's draw order).
    int _PageModel = 0;
    /// <summary>The page's own (its picture and what's on it, the unit box), and the box's darkening over it when scaled.</summary>
    std::vector<MCDrawn> _Look;
    std::string _BoxFade{MCPainter::NoColour};
    std::string _SwitchInk{MCClassicTokens::StyleSwitch::RetailInk};
    /// <summary>Each page picture's switch ink, as read (<see cref="SwitchInk"/>).</summary>
    std::map<std::string_view, std::string> _SwitchInks;
    std::vector<MCDrawn> _Bar;
    std::vector<MCDrawn> _MissionDrawn;
    std::vector<MCDrawn> _ReadyDrawn;
    bool _MovieShown = false;
    int _MovieHeight = 0;
    std::vector<MCDrawn> _InventoryDrawn;
    /// <summary>The page's picture's right part, in the right part's element under its pane.</summary>
    std::vector<MCDrawn> _PaneDrawn;
    std::vector<MCDrawn> _StoreDrawn;
    /// <summary>TRADE's words over it, and over its picture in a slide.</summary>
    std::vector<MCClassicLetters::MCWords> _PaneWords;
    std::vector<MCClassicLetters::MCWords> _SlideWords;
    std::vector<MCDrawn> _Icon;
    /// <summary>
    /// Port-only: past 16:9, BRIEFING's picture in a slide to or from it, on the stage (unscaled) under the slide's
    /// element.
    /// </summary>
    std::vector<MCDrawn> _SlideStageDrawn;
    /// <summary>
    /// The slide between pages (release 12's wipe, depth 100: over the pages, under the dialogs): the picture under,
    /// then the one over it where it rests; the box the slide is cut to, and how far the one over is moved now.
    /// </summary>
    std::vector<MCDrawn> _SlideDrawn;
    std::vector<MCDrawn> _SlideOverDrawn;
    std::string _SlideBox;
    std::string _SlideShift;
    /// <summary>The dialogs: PURCHASING's purchase dialog, then the message box.</summary>
    std::vector<MCDrawn> _DialogDrawn;
};
