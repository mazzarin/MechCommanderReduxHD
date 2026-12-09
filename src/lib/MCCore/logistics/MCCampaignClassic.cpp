#include "stdafx.h"
#include "logistics/MCCampaignClassic.h"
#include "MCPort.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "logistics/MCChatView.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCOperationVideo.h"
#include "logistics/MCSmuti.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCGameStrings.h"
#include "main/MCLogMech.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "network/MCMultiPlayer.h"
#include "sound/MCSoundSystem.h"
#include "ui/MCRmlClassic.h"
#include "main/MCGameContext.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlModel.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <type_traits>

namespace
{
    using namespace MCClassicTokens::Colour;
    using namespace MCClassicTokens::Screen;
    using namespace MCClassicTokens::Scroll;
    using namespace MCClassicTokens::Tile;
    using namespace MCClassicTokens::Rating;
    using namespace MCClassicTokens::Blink;

    using MCTab = MCCampaignScreen::MCTab;

    /// <summary>Release 12's palette entries for the parts the page painted itself.</summary>
    constexpr uint8_t TickerBack = 0xed;

    /// <summary>The bar (release 12's DrawScreenChrome): its buttons, the ticker, RP and the clock.</summary>
    constexpr int Buttons = 4;
    constexpr int ButtonLeft = 2;
    constexpr int ButtonTop = 0x10;
    constexpr int ButtonStep = 0x12;
    constexpr int ButtonWidth = 207;
    constexpr int ButtonHeight = 18;
    constexpr std::array<std::string_view, 3> FaceLetters = {"n", "h", "g"};
    constexpr int PlainFace = 0;
    constexpr int LitFace = 1;
    constexpr int OwnFace = 2;
    constexpr int TickerLeft = 3;
    constexpr int TickerTop = 3;
    constexpr int TickerWidth = 0xcd;
    constexpr int TickerHeight = 10;
    constexpr int PointsLeft = 0x209;
    constexpr int PointsTop = 2;
    constexpr int PointsWidth = 0x3d;
    constexpr int PointsRight = 0x244;
    constexpr int FiguresTop = 4;
    constexpr int ClockLeft = 0x24c;
    constexpr int ClockWidth = 0x32;
    constexpr int BackHeight = 0xc;
    constexpr int ClockTextLeft = 0x254;

    /// <summary>The bar's zones (release 12's ShowHoverHelp and HandleClick), inclusive, and their help.</summary>
    struct MCZone
    {
        int Left = 0;
        int Top = 0;
        int Right = 0;
        int Bottom = 0;

        bool Holds(int x, int y) const { return x >= Left && x <= Right && y >= Top && y <= Bottom; }
    };

    constexpr MCZone TickerZone{2, 2, 207, 12};
    constexpr std::array<MCZone, Buttons> ButtonHover = {
        {{2, 16, 207, 32}, {2, 34, 207, 50}, {2, 52, 207, 68}, {2, 70, 207, 86}}};
    constexpr std::array<MCZone, Buttons> ButtonClick = {
        {{2, 16, 208, 32}, {2, 34, 208, 51}, {2, 52, 208, 68}, {2, 70, 208, 86}}};
    constexpr MCZone PointsZone{524, 2, 588, 12};

    /// <summary>
    /// The bar's button <paramref name="button"/>'s face <paramref name="which"/> (plain, lit, its page's own): button 0
    /// the main menu's, or in a match the exit's.
    /// </summary>
    std::string BarFace(int button, int which)
    {
        const std::string_view letter = FaceLetters[static_cast<size_t>(which)];
        return button == 0 && MultiPlayer() != nullptr ? std::format("art:b{}_exit", letter)
                                                       : std::format("art:logart/lscb{}{:02}", letter, button);
    }

    constexpr uint32_t TickerHelp = 0x1d;
    constexpr std::array<uint32_t, Buttons> ButtonHelp = {0x286, 0x1e, 0x41, 0x42};
    constexpr uint32_t PointsHelp = 0x1f;
    constexpr int StringBuffer = 0xfe;
    constexpr uint32_t ButtonSound = MCClassicParts::TabSound;
    using MCClassicParts::PickedUpSound;
    using MCClassicParts::PlacedSound;
    using MCClassicParts::RefusedSound;
    constexpr uint32_t TooHeavyString = 0x4c;
    constexpr uint32_t TooHeavyBetty = 0;
    constexpr uint32_t LaunchRefusedBetty = 0x1b;
    constexpr uint32_t IncomingBetty = 0x1a;

    /// <summary>
    /// Release 12's slide between pages (MCLogistics::Transition): its place over the screen's right part, its time, its
    /// sound; a pane's picture with its emblem in place or a pixel right (PaneSlide's backX).
    /// </summary>
    constexpr int SlideX = 0xd3;
    constexpr int SlideY = 0x10;
    constexpr int SlideWidth = 0x1ab;
    constexpr int SlideHeight = 0x1ce;
    constexpr uint64_t SlideMs = 250;
    constexpr uint32_t SlideSound = 0x36;
    constexpr int EmblemInPlace = 0;
    constexpr int EmblemShifted = 1;

    /// <summary>
    /// Port-only: the widest window PURCHASING and the 'MECH BAY keep 1998's scale in (16:9): past its stage's width their
    /// right part (right of the left column, below the bar's row) is drawn larger, in 16:9's shares of the stage.
    /// </summary>
    constexpr int WidestPlainWidth = 1920;
    constexpr int WidestPlainHeight = 1080;
    constexpr int PaneWidth = MCRmlClassic::ScreenWidth - MCClassicTokens::Screen::PaneLeft;
    constexpr int PaneHeight = MCRmlClassic::ScreenHeight - MCClassicTokens::Screen::PaneTop;

    /// <summary>BRIEFING's pictures and places (release 12's MCBriefingScreen).</summary>
    constexpr std::string_view Background = "art:logart/lsbbk00";

    /// <summary>
    /// Port-only: BRIEFING's picture's bands, top to bottom, for a stage wider than 640 (its left column taking the extra
    /// width): each band's slice, a stretch of the left column alike across (the bar's under the ticker, a header's metal,
    /// a pane's black between its edges), repeated across the extra width.
    /// </summary>
    constexpr std::array<MCPainter::MCBand, 6> Bands = {{{0, 14, 100, 40},
                                                         {14, 88, 150, 40},
                                                         {88, 102, 150, 40},
                                                         {102, 330, 100, 60},
                                                         {330, 345, 150, 40},
                                                         {345, 480, 100, 60}}};
    /// <summary>The page buttons' slice past their words, repeated across the extra width.</summary>
    constexpr int ButtonSliceLeft = 170;
    constexpr int ButtonSliceWidth = 30;
    constexpr int MapLeft = 0x159;
    constexpr int MapTop = 0x1a;
    /// <summary>
    /// The map's box: release 12's (and 1998's) VfxMapPolygon corners are its first and last pixels, 283 across and down,
    /// which a campaign's 283 x 283 briefing map fills one picture pixel to a screen pixel.
    /// </summary>
    constexpr int MapSize = 0x273 - 0x159 + 1;
    constexpr std::array<int, MCDeploy::Groups> LabelTops = {0x18, 0x88, 0xf8};
    constexpr std::string_view LabelFormat = "art:logart/lsbdf0{}";
    constexpr int LabelLeft = 0xd6;
    constexpr int LabelWidth = 129;
    constexpr int LabelHeight = 14;
    constexpr int LabelTonsRight = 0x13f;
    constexpr int LabelTonsDown = 4;
    constexpr std::string_view PanelArt = "art:logart/lsbdf07";
    constexpr int PanelLeft = 0x157;
    constexpr int PanelTop = 0x13f;
    constexpr int PanelWidth = 157;
    constexpr int PanelHeight = 39;
    constexpr int TonsRight = 0x1d9;
    constexpr int TonsTop = 0x149;
    constexpr std::string_view RampArt = "art:logart/lsbdf05";
    constexpr int RampLeft = 0x15b;
    constexpr int RampTop = 0x155;
    constexpr int RampWidth = 0x95;
    constexpr int RampHeight = 0xe;
    constexpr double RampPixels = 149.0;
    constexpr int LaunchLeft = 0x20d;
    constexpr int LaunchTop = 0x148;
    constexpr int LaunchWidth = 94;
    constexpr int LaunchHeight = 19;
    constexpr std::string_view LaunchPressedArt = "art:logart/lsbdf01";
    constexpr std::string_view LaunchReadyArt = "art:logart/lsbdf00";
    constexpr std::string_view LaunchOffArt = "art:logart/lsbdf00a";
    constexpr int TabLeft = 0xc4;
    constexpr int TabTop = 0x65;
    constexpr int TabWidth = 13;
    constexpr int TabHeight = 231;
    constexpr std::string_view OperationTabArt = "art:logart/lsbdw00";
    constexpr std::string_view MissionTabArt = "art:logart/lsbdw01";
    constexpr int OperationLeft = 0xc;
    constexpr int OperationTop = 0x6f;
    constexpr int OperationWidth = 176;
    constexpr int OperationHeight = 132;
    constexpr std::string_view OperationArt = "art:logart/lsb_op0";
    constexpr std::string_view OperationPictureFormat = "art:logart/lsb_op{}";
    constexpr std::string_view OperationEndArt = "art:logart/lsb_op6";
    constexpr uint64_t MovieDelayMs = 500;
    constexpr std::string_view MovieSource = "live:classic-video";

    /// <summary>A match's tab art: the chat's (its upper tab) in front, or the mission's (release 12's).</summary>
    constexpr std::string_view ChatTabArt = "art:logart/lsbdw02";
    constexpr std::string_view ChatMissionTabArt = "art:logart/lsbdw03";
    /// <summary>The chat's tab lit while a line waits unread, over the mission's tab art (release 12's ChatBlinkPort).</summary>
    constexpr std::string_view ChatBlinkArt = "art:logart/lsbdw08";
    constexpr int ChatBlinkLeft = 0xc5;
    constexpr int ChatBlinkWidth = 12;
    constexpr int ChatBlinkHeight = 121;
    /// <summary>Release 12's chat buttons' timers: a quarter second each way.</summary>
    constexpr uint64_t ChatBlinkMs = 250;
    /// <summary>The bar's BRIEFING button, lit while the chat's tab blinks (on PURCHASING and the 'MECH BAY).</summary>
    constexpr int BriefingButton = 1;

    /// <summary>
    /// Release 12's chat window on a match's BRIEFING (its MCLogChatWindow, made at (7, 68) 191 x 257 and moved to (2,
    /// 101), 231 rows high, by SetUpBriefingScreen): its frame along its bottom (194 wide, cut at the window's edge),
    /// its history pane 6 in (184 wide with its column, as high as the window less the frame and 7), its box 33 rows up
    /// from its bottom; on a wide stage as much wider as the left column.
    /// </summary>
    constexpr int ChatLeft = 2;
    constexpr int ChatTop = 0x65;
    constexpr int ChatWidth = 0xbf;
    constexpr int ChatHeight = 0xe7;
    constexpr std::string_view ChatFrameArt = "art:logart/lsbdw04";
    constexpr int ChatFrameWidth = 194;
    constexpr int ChatFrameHeight = 37;
    constexpr MCPainter::MCBand ChatFrameBand{.Bottom = ChatFrameHeight, .SliceLeft = 100, .SliceWidth = 40};
    constexpr int ChatInset = 6;
    constexpr int ChatPaneWidth = 0xb8;
    constexpr int ChatPaneHeight = ChatHeight - ChatFrameHeight - 7;
    constexpr int ChatHistoryWidth = ChatPaneWidth - MCClassicTokens::Scroll::SliderWidth;
    constexpr int ChatBoxUp = 0x21;
    constexpr int ChatBoxLeft = ChatLeft + ChatInset;
    constexpr int ChatBoxTop = ChatTop + ChatHeight - ChatBoxUp;
    /// <summary>The caret's colour (release 12's 0x1f; the history's and the box's ground are Colour::Black).</summary>
    constexpr uint8_t CaretColour = 0x1f;

    /// <summary>Release 12's DrawDropZoneMarker: from x 0x157 at each lance's line, bent halfway to its zone's cross.</summary>
    constexpr int MarkFromX = 0x157;
    constexpr float MarkBendFrom = 351.0f;
    constexpr float MarkBendShare = 0.5f;
    constexpr std::array<int, MCDeploy::Groups> MarkLines = {0x24, 0x94, 0x104};
    constexpr float MarkArm = 2.0f;
    constexpr float MarkCorner = 1.0f;
    constexpr uint8_t MarkColour = 0x1f;
    constexpr std::string_view CoveredArt = "art:logart/lsbdf06";
    constexpr int CoveredWidth = 50;
    constexpr int CoveredHeight = 43;
    constexpr int SlotFillWidth = 0x32;
    constexpr int SlotFillHeight = 0x2c;
    constexpr std::array<int, 6> SlotTops = {0x28, 0x58, 0x98, 0xc8, 0x108, 0x138};
    constexpr int EvenSlotLeft = 0xdf;
    constexpr int OddSlotLeft = 0x115;
    constexpr int BoxLeft = 0xd3;
    constexpr int BoxTop = 0x16f;
    constexpr int BoxWidth = 0x1ab;
    constexpr int BoxHeight = 0x6f;
    constexpr int BoxBlankWidth = 0x1aa;
    constexpr int BoxBlankHeight = 0x6e;
    constexpr int BoxListLeft = 0x143;
    constexpr int BoxListTop = 0x11;
    constexpr int BoxListWidth = 0x62;
    constexpr int BoxListHeight = 0x58;
    constexpr int BoxTonsLeft = 0x16c;
    constexpr double BoxTonsPixels = 55.0;

    /// <summary>The mission pane (its MCScrollPane, Init(0xb9, 0xdb, 7, 0x6b)) and its text's margin.</summary>
    constexpr int MissionLeft = 7;
    constexpr int MissionTop = 0x6b;
    constexpr int MissionWidth = 0xb9;
    constexpr int MissionHeight = 0xdb;
    constexpr int MissionTextWidth = MissionWidth - 0x11;
    /// <summary>The text's port: as wide as the pane less its column and its own margin (0xb3).</summary>
    constexpr int MissionPortWidth = 0xb3;
    constexpr int MissionLeast = 0xbf;
    constexpr int MissionMargin = 2;
    constexpr int MissionBottom = 10;

    /// <summary>READY AREA (its MCListView, Init(0xc4, 0x7a, 7, 0x15e)) and its tiles' layout.</summary>
    constexpr int ReadyLeft = 7;
    constexpr int ReadyTop = 0x15e;
    constexpr int ReadyWidth = 0xc4;
    constexpr int ReadyHeight = 0x7a;
    constexpr int ReadyColumns = 3;
    constexpr int ReadyColumnWidth = 0x38;
    constexpr int ReadyRowHeight = 0x34;
    constexpr int ReadyInLeft = 4;
    constexpr int ReadyInTop = 3;

    /// <summary>The drag icon's place under the mouse (release 12's MCDragIcon).</summary>
    constexpr int IconFromMouseX = 0x1a;
    constexpr int IconFromMouseY = 0x17;

    /// <summary>BRIEFING's zones (release 12's ShowHoverHelp, HandleClick), inclusive.</summary>
    constexpr MCZone SlotsZone{222, 26, 329, 355};
    constexpr MCZone LaunchHover{525, 328, 617, 345};
    constexpr MCZone BoxZone{211, 367, 637, 477};
    constexpr MCZone ReadyZone{7, 349, 202, 471};
    constexpr MCZone UpperTabHover{194, 103, 206, 221};
    constexpr MCZone LowerTabHover{194, 224, 206, 329};
    constexpr MCZone UpperTabClick{194, 103, 208, 221};
    constexpr MCZone LowerTabClick{194, 223, 208, 329};
    constexpr MCZone LaunchClick{517, 330, 622, 347};
    constexpr uint32_t EmptySlotHelp = 0x20;
    constexpr uint32_t FilledSlotHelp = 0x21;
    constexpr uint32_t LaunchHelp = 0x22;
    constexpr uint32_t BoxHelp = 0x23;
    constexpr uint32_t ReadyHelp = 0x24;
    constexpr uint32_t ReplayHelp = 0x26;
    constexpr uint32_t OperationHelp = 0x27;
    constexpr uint32_t MissionHelp = 0x28;
    /// <summary>A tile's hover help: READY AREA's left of this x, a slot's right of it.</summary>
    constexpr int TileHelpSplit = 0xd1;

    /// <summary>The mouse's events as the document reports them.</summary>
    using MCClassicParts::LeftButton;
    using MCClassicParts::MouseMove;
    using MCClassicParts::MousePress;
    using MCClassicParts::MouseRelease;
    using MCClassicParts::MouseWheel;
    using MCClassicParts::NowMs;
    using MCClassicParts::RightButton;
    constexpr uint64_t ArrowRepeatMs = MCClassicTokens::Scroll::RepeatMs;

    /// <summary>
    /// Release 12's message box (MCReusableDialog): its pieces (a top, two lines a middle piece, a bottom) centred on the
    /// screen, its text, its OK (MCLogDialogButton's 0x3f x 0xe, 0x17 above the bottom) and the OK's sound.
    /// </summary>
    constexpr std::string_view MessageTopArt = "art:dbox_top";
    constexpr std::string_view MessageMiddleArt = "art:dbox_middle";
    constexpr std::string_view MessageBottomArt = "art:dbox_bottom";
    constexpr std::string_view MessageOkArt = "art:bh_okay";
    constexpr int MessageWidth = 178;
    constexpr int MessageTopHeight = 26;
    constexpr int MessageMiddleHeight = 30;
    constexpr int MessageBottomHeight = 31;
    constexpr int MessageCentreX = 0x140;
    constexpr int MessageCentreY = 0xf0;
    constexpr int MessageTextLeft = 0xc;
    constexpr int MessageTextDown = 2;
    constexpr int MessageLineGap = 3;
    constexpr int MessageWrapWidth = MessageWidth - 0x19;
    constexpr int MessageOkLeft = 0x68;
    constexpr int MessageOkUp = 0x17;
    constexpr int MessageOkWidth = 0x3f;
    constexpr int MessageOkHeight = 0xe;
    constexpr uint8_t MessageWipe = 0;
    constexpr uint32_t MessageOkSound = MCClassicParts::PlacedSound;
    constexpr int LinesPerPiece = 2;
    /// <summary>
    /// The refit question (release 12's MCRefitDialog): its words (string 0x54, then 0x62: six lines with the gaps), its
    /// parts' column, its OK left of CANCEL.
    /// </summary>
    constexpr std::string_view MessageCancelArt = "art:bh_cancl";
    constexpr uint32_t RefitQuestionString = 0x54;
    constexpr uint32_t RefitLastString = 0x62;
    constexpr int RefitWordsLines = 6;
    constexpr int RefitItemLeft = 0x14;
    constexpr int RefitOkLeft = 0x23;

    /// <summary>A zone <paramref name="by"/> wider to the right.</summary>
    MCZone Widened(MCZone zone, int by)
    {
        zone.Right += by;
        return zone;
    }

    /// <summary>A zone moved <paramref name="by"/> right.</summary>
    MCZone Moved(MCZone zone, int by)
    {
        zone.Left += by;
        zone.Right += by;
        return zone;
    }

    /// <summary>A match's chat history pane on the stage (its column included), on a stage <paramref name="extra"/> wider.</summary>
    MCZone ChatPaneZone(int extra)
    {
        constexpr int left = ChatLeft + ChatInset;
        constexpr int top = ChatTop + ChatInset;
        return MCZone{left, top, left + ChatPaneWidth + extra - 1, top + ChatPaneHeight - 1};
    }

    /// <summary>The chat box's TEAM button on the stage.</summary>
    constexpr MCZone TeamZone{
        ChatBoxLeft + MCClassicTokens::ChatBox::TeamLeft, ChatBoxTop + MCClassicTokens::ChatBox::TeamTop,
        ChatBoxLeft + MCClassicTokens::ChatBox::TeamLeft + MCClassicTokens::ChatBox::TeamWidth - 1,
        ChatBoxTop + MCClassicTokens::ChatBox::TeamTop + MCClassicTokens::ChatBox::TeamHeight - 1};

    /// <summary>A match's chat box on the stage (TEAM included), on a stage <paramref name="extra"/> wider.</summary>
    MCZone ChatBoxZone(int extra)
    {
        return MCZone{ChatBoxLeft, ChatBoxTop, ChatBoxLeft + MCClassicTokens::ChatBox::Width + extra - 1,
                      ChatBoxTop + MCClassicTokens::ChatBox::Height - 1};
    }

    MCZone SlotRect(size_t slot)
    {
        const int left = slot % 2 != 0 ? OddSlotLeft : EvenSlotLeft;
        const int top = SlotTops[slot / 2];
        return MCZone{left, top, left + MCClassicTokens::Tile::TileWidth - 1,
                      top + MCClassicTokens::Tile::TileHeight - 1};
    }

    std::string GameString(uint32_t id)
    {
        return LoadGameString(id, StringBuffer);
    }

    /// <summary>A message's paragraphs, each wrapped on lines of its own (release 12's Paragraphs).</summary>
    std::vector<std::string_view> Paragraphs(std::string_view text)
    {
        std::vector<std::string_view> paragraphs;
        size_t start = 0;

        for (size_t end = text.find('\n'); end != std::string_view::npos; end = text.find('\n', start))
        {
            paragraphs.push_back(text.substr(start, end - start));
            start = end + 1;
        }

        paragraphs.push_back(text.substr(start));
        return paragraphs;
    }

    int MessageLineHeight()
    {
        return MedBlueFont->Height() + MessageLineGap;
    }

    size_t MessageFit(std::string_view rest)
    {
        return static_cast<size_t>(MedBlueFont->CharactersToWidth(rest, MessageWrapWidth, true));
    }

    /// <summary>The 'Mech <paramref name="part"/> is, else none.</summary>
    std::shared_ptr<MCLogMech> MechOf(const std::shared_ptr<MCLogPart>& part)
    {
        return part != nullptr && part->PartType == MCClassicParts::MechPartType
                   ? std::static_pointer_cast<MCLogMech>(part)
                   : nullptr;
    }
}

MCCampaignClassic::MCCampaignClassic(MCCampaignScreen& screen)
    : _Screen(screen)
    , _MissionScroll(MissionHeight)
    , _ReadyScroll(ReadyHeight)
    , _BoxScroll(BoxListHeight)
    , _ChatScroll(ChatPaneHeight)
{
}

MCCampaignClassic::~MCCampaignClassic()
{
    if (_MovieShown)
    {
        if (const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running(); menus.has_value())
        {
            menus->get().ShowLive(std::string(MovieSource), nullptr);
        }
    }
}

template <typename T> void MCCampaignClassic::Keep(MCRmlModel& model, const char* name, T& value, T now)
{
    if constexpr (std::is_same_v<T, std::vector<MCDrawn>>)
    {
        MCPainter::PadTo(now, value.size());
        MCPainter::Style(now, value);
    }

    model.Keep(name, value, std::move(now));
}

void MCCampaignClassic::Bind(MCRmlModel& model)
{
    _Model = model;
    model.Value("c_page", _PageModel);
    model.Value("c_stage_width", _StageWidth);
    model.Value("c_box_fade_left", _BoxFadeLeft);
    model.Value("c_video_left", _VideoLeft);
    model.Value("c_video_top", _VideoTop);
    model.Value("c_video_width", _VideoWidth);
    MCPainter::Bind(model, "c_look", _Look);
    model.Value("c_box_fade", _BoxFade);
    model.Value("c_pane_transform", _PaneTransform);
    model.Value("c_pane_height", _PaneHeightShown);
    MCPainter::Bind(model, "c_pane", _PaneDrawn);
    MCPainter::Bind(model, "c_bar", _Bar);
    MCPainter::Bind(model, "c_mission", _MissionDrawn);
    MCPainter::Bind(model, "c_ready", _ReadyDrawn);
    MCPainter::Bind(model, "c_inventory", _InventoryDrawn);
    MCPainter::Bind(model, "c_store", _StoreDrawn);
    model.Value("c_movie_shown", _MovieShown);
    model.Value("c_movie_height", _MovieHeight);
    MCPainter::Bind(model, "c_icon", _Icon);
    MCPainter::Bind(model, "c_slide_stage", _SlideStageDrawn);
    MCPainter::Bind(model, "c_slide", _SlideDrawn);
    MCPainter::Bind(model, "c_dialog", _DialogDrawn);
    model.Value("c_chat_on", _ChatOn);
    model.Value("c_say_width", _SayWidth);

    const auto argument = [](const Rml::VariantList& arguments, size_t at)
    { return arguments.size() > at ? arguments[at].Get<int>() : 0; };
    model.Event("c_mouse",
                [this, argument](const Rml::VariantList& arguments)
                {
                    const int kind = argument(arguments, 0);

                    if (kind != MCClassicParts::MouseWheel)
                    {
                        OnMouse(kind, argument(arguments, 1), argument(arguments, 2), argument(arguments, 3));
                        return;
                    }

                    // Port-only: the wheel's turn is a float (a trackpad's a small part of a notch), passed on in parts of a
                    // notch, what's left of a part kept for the next turn.
                    constexpr size_t TurnAt = 3;
                    _WheelTurn += (arguments.size() > TurnAt ? arguments[TurnAt].Get<float>() : 0.0f) *
                                  static_cast<float>(MCClassicParts::WheelParts);
                    const float parts = std::trunc(_WheelTurn);
                    _WheelTurn -= parts;

                    if (parts != 0.0f)
                    {
                        OnMouse(kind, 0, 0, static_cast<int>(parts));
                    }
                });
}

void MCCampaignClassic::SetUp(MCTab tab)
{
    // A mission's logistics afresh: the briefing's video and text are the mission's.
    const std::string mission = GlobalLog() != nullptr ? GlobalLog()->BriefingTextPath : std::string();

    if (mission != _Mission)
    {
        _Mission = mission;
        StopMovie();
        _MovieOver = 0;
        _OperationShown = false;
        _OperationPictureShown = false;
        const MCCampaignMenu::MCMissionRead read = MCCampaignMenu::ReadMission();
        _MapSource = read.MapSource;
        _OperationPicture = std::format(OperationPictureFormat, read.Operation);

        WrapMission();
    }

    // Set up afresh (release 12's SetUp*Screen(false)): shown at once.
    _Slide.reset();
    _SlideFrom.reset();
    ShowPage(tab);
    GrowLists();
}

void MCCampaignClassic::WrapMission()
{
    // The mission's text formatted as release 12's MissionTextPort did: its height (at least 0xbf), then its runs; on a
    // wide stage, as wide as the pane now is.
    _WrappedExtra = _Extra;
    MCSmuti& formatter = GuiSystem().TextFormatter;
    const std::string text = _Mission.empty() ? std::string() : MCSmuti::ReadFile(_Mission);
    const int width = MissionTextWidth + _Extra;
    _MissionHeight = std::max(formatter.Process(text, std::nullopt, width, 0), MissionLeast);
    _MissionRuns.clear();
    formatter.Runs = _MissionRuns;
    formatter.Process(text, std::nullopt, width, 0);
    formatter.Runs.reset();
    _MissionScroll.Show(_MissionHeight + MissionBottom, false);
}

void MCCampaignClassic::ShowPage(MCTab tab)
{
    if (_Page == MCTab::Briefing && tab != MCTab::Briefing)
    {
        StopMovie();
    }

    if (_Page == MCTab::Purchasing)
    {
        _Purchase.OnHide();
    }
    else if (_Page == MCTab::MechBay)
    {
        _MechBay.OnHide();
    }

    _Page = tab;
    _Lit.reset();
    ShowHelp(std::nullopt);

    if (tab == MCTab::Briefing)
    {
        BriefingSetUp();
    }
    else if (tab == MCTab::Purchasing)
    {
        _Purchase.SetUp();
    }
    else
    {
        _MechBay.SetUp();
    }

    // A press of the bar: the slide from the page it left (release 12's SetUp*Screen with animate).
    if (_SlideFrom.has_value() && *_SlideFrom != tab)
    {
        StartSlide(*_SlideFrom);
    }

    _SlideFrom.reset();
    ListPagesPictures();
}

void MCCampaignClassic::OnHide()
{
    StopMovie();
    _Slide.reset();
    _Purchase.OnHide();
    _MechBay.OnHide();
    _Message.reset();
    PutCarryBack();
    LetGoColumns();
}

void MCCampaignClassic::LetGoColumns()
{
    _Grabbed = MCPane::None;
    _MissionScroll.Release(false);
    _ReadyScroll.Release(false);
    _BoxScroll.Release(false);
    _ChatScroll.Release(false);
}

void MCCampaignClassic::PutCarryBack()
{
    if (!_Carry.has_value())
    {
        return;
    }

    if (const std::shared_ptr<MCLogPart> part = _Carry->Part.lock(); part != nullptr)
    {
        MCDeploy::Unlift(*part);
    }

    _Carry.reset();
}

bool MCCampaignClassic::Back()
{
    // Original behaviour (OB-074): Escape is the message box's OK.
    if (_Message.has_value())
    {
        CloseMessage(true);
        return true;
    }

    if (_Page == MCTab::Purchasing && _Purchase.Key(false))
    {
        return true;
    }

    if (_Page == MCTab::Briefing && _Video != nullptr)
    {
        StopMovie();
        return true;
    }

    return false;
}

bool MCCampaignClassic::OnKey(int key)
{
    if (key != Rml::Input::KI_RETURN && key != Rml::Input::KI_NUMPADENTER)
    {
        return false;
    }

    if (_Message.has_value())
    {
        CloseMessage(true);
        return true;
    }

    return _Page == MCTab::Purchasing && _Purchase.Key(true);
}

void MCCampaignClassic::ShowInventory(MCClassicInventory::MCTab tab)
{
    if (_Page == MCTab::MechBay)
    {
        _MechBay.ShowInventory(tab);
        return;
    }

    _Purchase.ShowInventory(tab);
}

void MCCampaignClassic::ShowMessage(std::string text)
{
    text = text.substr(0, text.find('\0'));
    MCMessage message;
    int lines = 0;
    int lineY = MessageTopHeight + MessageTextDown;
    const auto write = [&message, &lineY](std::string_view line)
    {
        message.Lines.push_back(MCMessageLine{.X = MessageTextLeft, .Y = lineY, .Text = std::string(line)});
        lineY += MessageLineHeight();
    };

    for (const std::string_view paragraph : Paragraphs(text))
    {
        // Release 12's Draw: each line ends where the font says the words fit, the character there (a space) skipped.
        std::string_view rest = paragraph;
        size_t fit = MessageFit(rest);

        if (fit == rest.size())
        {
            write(rest);
        }
        else
        {
            while (fit > 0 && fit <= rest.size())
            {
                write(rest.substr(0, fit));
                rest = rest.substr(fit < rest.size() ? fit + 1 : fit);
                fit = MessageFit(rest);
            }
        }

        // Its SetText: the frame's lines counted as it counted them.
        rest = paragraph;
        fit = MessageFit(rest);
        lines++;

        while (fit >= 1 && fit < rest.size())
        {
            rest = rest.substr(fit + 1);
            lines++;
            fit = MessageFit(rest);
        }
    }

    message.Pieces = (lines + 1) / LinesPerPiece;
    _Message = std::move(message);
}

void MCCampaignClassic::ShowRefit(std::string missing, std::function<void()> strip)
{
    // Release 12's MCRefitDialog: its question wrapped, the parts a line each (cut at the commas), its last words
    // wrapped; the frame's pieces counted from the commas (six lines of words besides the parts).
    missing = missing.substr(0, missing.find('\0'));
    MCMessage message{.TwoButton = true, .Strip = std::move(strip)};
    const auto lines = static_cast<int>(RefitWordsLines + 1 + std::ranges::count(missing, ','));
    message.Pieces = lines / LinesPerPiece;
    const int items = lines - RefitWordsLines;

    // Its WrapText: the line it wrote last (one line) or the line after the last (more).
    const auto wrap = [&message](std::string_view text, int y)
    {
        text = text.substr(0, text.find('\0'));
        size_t fit = MessageFit(text);

        if (fit == text.size())
        {
            message.Lines.push_back(MCMessageLine{.X = MessageTextLeft, .Y = y, .Text = std::string(text)});
            return y;
        }

        while (fit > 0)
        {
            message.Lines.push_back(
                MCMessageLine{.X = MessageTextLeft, .Y = y, .Text = std::string(text.substr(0, fit))});
            y += MessageLineHeight();

            if (fit >= text.size())
            {
                break;
            }

            text = text.substr(fit + 1);
            fit = MessageFit(text);
        }

        return y;
    };

    int lineY = wrap(GameString(RefitQuestionString), MessageTopHeight + MessageTextDown) + MessageLineHeight();
    std::string_view rest = missing;

    for (int item = 0; item < items; ++item)
    {
        const size_t comma = rest.find(',');
        message.Lines.push_back(
            MCMessageLine{.X = RefitItemLeft, .Y = lineY, .Text = std::string(rest.substr(0, comma))});
        lineY += MessageLineHeight();

        if (comma != std::string_view::npos)
        {
            rest = rest.substr(comma + 1);
        }
    }

    wrap(GameString(RefitLastString), lineY + MessageLineHeight());
    _Message = std::move(message);
}

void MCCampaignClassic::CloseMessage(bool ok)
{
    std::function<void()> strip = ok ? std::move(_Message->Strip) : nullptr;
    _Message.reset();

    if (strip)
    {
        strip();
    }
}

void MCCampaignClassic::MessageMouse(int kind, int x, int y, int button)
{
    // The box holds the mouse: only its OK's press does anything, at once (MCLogDialogButton's).
    if (kind != MousePress || button != LeftButton)
    {
        return;
    }

    const int height = MessageTopHeight + _Message->Pieces * MessageMiddleHeight + MessageBottomHeight;
    const int boxLeft = MessageCentreX + _Extra / 2 - MessageWidth / 2;
    const int top = MessageCentreY - height / 2 + height - MessageOkUp;
    const auto on = [x, y, top](int left)
    { return x >= left && x < left + MessageOkWidth && y >= top && y < top + MessageOkHeight; };
    const bool two = _Message->TwoButton;

    if (on(boxLeft + (two ? RefitOkLeft : MessageOkLeft)))
    {
        PlayLogSound(MessageOkSound);
        CloseMessage(true);
    }
    else if (two && on(boxLeft + MessageOkLeft))
    {
        PlayLogSound(MessageOkSound);
        CloseMessage(false);
    }
}

void MCCampaignClassic::ShowHelp(std::optional<uint32_t> id)
{
    _Ticker = id.has_value() ? GameString(*id) : std::string();
}

bool MCCampaignClassic::BarHover(int x, int y)
{
    // Release 12's screens put every button's light off first (DrawScreenButtons), then lit the one under the mouse.
    _Lit.reset();

    // A match's light names its player on the ticker, which keeps it (release 12's MCMPPlayerLightsView).
    if (const int light =
            MCClassicMatch::LightAt(x - MCClassicTokens::Lights::LightsLeft - LeftExtra(), _Lights.size());
        light > 0 && y >= 0 && y < MCClassicTokens::Lights::LightHeight && GlobalLog() != nullptr)
    {
        const std::vector<MCRoomModel::MCPlayer> players = GlobalLog()->Room.Players();

        if (static_cast<size_t>(light) <= players.size())
        {
            _Ticker = players[static_cast<size_t>(light) - 1].Name;
        }

        return true;
    }

    // On a wide stage the ticker and the buttons are as wide as the page's left column, RP moved to the stage's end.
    const int leftExtra = LeftExtra();

    if (Widened(TickerZone, leftExtra).Holds(x, y))
    {
        ShowHelp(TickerHelp);
        return true;
    }

    const int own = static_cast<int>(_Page) + 1;

    for (int button = 0; button < Buttons; ++button)
    {
        if (!Widened(ButtonHover[static_cast<size_t>(button)], leftExtra).Holds(x, y))
        {
            continue;
        }

        ShowHelp(ButtonHelp[static_cast<size_t>(button)]);

        if (button != own && (button == 0 || !_Locked))
        {
            _Lit = button;
        }

        return true;
    }

    if (Moved(PointsZone, _Extra).Holds(x, y))
    {
        ShowHelp(PointsHelp);
        return true;
    }

    return false;
}

bool MCCampaignClassic::BarClick(int x, int y)
{
    const int own = static_cast<int>(_Page) + 1;

    for (int button = 0; button < Buttons; ++button)
    {
        if (button == own || !Widened(ButtonClick[static_cast<size_t>(button)], LeftExtra()).Holds(x, y))
        {
            continue;
        }

        if (button == 0)
        {
            StopMovie();
            PlayLogSound(ButtonSound);
            MCMenuScreens::LeaveCampaign();
            return true;
        }

        if (!_Locked)
        {
            // The pages' own presses show the page (the screen's flow keeps its tab, and waits for its pictures), sliding
            // in over the old one as it shows (ShowPage).
            _SlideFrom = _Page;
            _Screen.ChooseTab(static_cast<MCTab>(button - 1));
        }

        return true;
    }

    return false;
}

void MCCampaignClassic::OnMouse(int kind, int x, int y, int button)
{
    // The wheel's event has no point: it turns where the mouse last was.
    if (kind != MouseWheel)
    {
        const Rml::Vector2i window = _Screen.Layer().Context().GetDimensions();
        std::tie(_MouseX, _MouseY) = MCRmlClassic::StagePoint(window.x, window.y, x, y, ScreenWidth + _Extra);
    }

    const int stageX = _MouseX;
    const int stageY = _MouseY;

    // The message box holds the mouse over every page (release 12's grabbed dialog).
    if (_Message.has_value())
    {
        MessageMouse(kind, stageX, stageY, button);
        return;
    }

    if (_Page == MCTab::MechBay)
    {
        const auto [x, y] = PagePoint(stageX, stageY, _MechBay.HoldsPane());
        _MechBay.Mouse(kind, x, y, button);
        return;
    }

    if (_Page == MCTab::Briefing)
    {
        BriefingMouse(kind, stageX, stageY, button);
        return;
    }

    if (_Page == MCTab::Purchasing)
    {
        // Its purchase dialog is on the stage, unscaled.
        const auto [x, y] =
            _Purchase.DialogShown() ? std::pair{stageX, stageY} : PagePoint(stageX, stageY, _Purchase.HoldsPane());
        _Purchase.Mouse(kind, x, y, button);
        return;
    }

    if (kind == MouseMove || kind == MousePress)
    {
        if (!BarHover(stageX, stageY))
        {
            ShowHelp(std::nullopt);
        }
    }

    if (kind == MousePress && button == LeftButton)
    {
        BarClick(stageX, stageY);
    }
}

int MCCampaignClassic::LeftExtra() const
{
    return _Page == MCTab::Briefing ? _Extra : _PaneLeft - MCClassicTokens::Screen::PaneLeft;
}

int MCCampaignClassic::PaneLeft() const
{
    return MCClassicTokens::Screen::PaneLeft + LeftExtra();
}

double MCCampaignClassic::PaneScale() const
{
    return _Page == MCTab::Briefing ? 1.0 : _PaneScale;
}

int MCCampaignClassic::PaneCut() const
{
    return _Page == MCTab::Briefing ? 0 : _PaneCut;
}

std::pair<int, int> MCCampaignClassic::PagePoint(int x, int y, bool held) const
{
    // The right part's own point (1998's moved right by the left column's extra width), as at 16:9 and narrower; a
    // column or knob held there keeps the mouse in its terms wherever it goes.
    if (_PaneScale <= 1.0 || (!held && (x < _PaneLeft || y < MCClassicTokens::Screen::PaneTop)))
    {
        return {x, y};
    }

    return {_PaneLeft + static_cast<int>(std::floor((x - _PaneLeft) / _PaneScale)),
            MCClassicTokens::Screen::PaneTop +
                static_cast<int>(std::floor((y - MCClassicTokens::Screen::PaneTop) / _PaneScale))};
}

void MCCampaignClassic::PlacePane()
{
    // Up to 16:9 the right part is 1998's moved right; past it, drawn larger by the stage's width over 16:9's, as wide
    // as it was there, the left column taking the rest.
    const int stageWidth = ScreenWidth + _Extra;

    if (stageWidth > MCRmlClassic::FillingWidth(WidestPlainWidth, WidestPlainHeight))
    {
        _PaneScale = static_cast<double>(stageWidth) * WidestPlainHeight /
                     (static_cast<double>(WidestPlainWidth) * ScreenHeight);
        _PaneLeft = stageWidth - static_cast<int>(std::floor(PaneWidth * _PaneScale));
    }
    else
    {
        _PaneScale = 1.0;
        _PaneLeft = MCClassicTokens::Screen::PaneLeft + _Extra;
    }

    _PaneCut = PaneHeight - static_cast<int>(std::floor(PaneHeight / _PaneScale));
}

// BRIEFING

void MCCampaignClassic::BriefingSetUp()
{
    // Release 12's SetUpBriefingScreen: on the mission's tab, both panes at their tops, the box on READY AREA's first
    // unit, the tonnage counted; its Display then plays the operation's video once, the first time.
    _MovieStarted = false;
    PutCarryBack();
    LetGoColumns();
    _LaunchPressed = false;
    SetUpMission();

    // A match's opens on its chat, its history at its end (release 12's chat window resized there).
    if (MultiPlayer() != nullptr)
    {
        SetUpOperation();
        _ChatFrom.reset();
    }

    _MissionScroll.SetScrollPos(0.0f);
    _ReadyScroll.SetScrollPos(0.0f);
    MCDeploy::CountTons();
    const std::vector<std::shared_ptr<MCLogPart>> ready = MCDeploy::ReadyUnits();
    _BoxUnit.reset();
    _BoxLines = -1;

    if (!ready.empty())
    {
        ShowBox(ready.front());
    }
}

void MCCampaignClassic::SetUpOperation()
{
    // A match's tab is the chat, its lines read: no operation, no video (release 12's).
    if (MultiPlayer() != nullptr)
    {
        SetUpMission();
        _OperationTab = true;
        _OperationShown = false;
        _OperationPictureShown = false;
        MCChatView::SetUnread(false);
        return;
    }

    if (GlobalLog() != nullptr)
    {
        GlobalLog()->AutoPlayMovie = false;
    }

    _MovieOver = 0;
    _OperationShown = true;

    // OB-191 (fixed in release 12): one start waits at a time, from the last click.
    if (!_PlayMovie)
    {
        _MovieDelayFrom = NowMs();
    }

    StopMovie();
    _OperationTab = true;

    if (!_PlayMovie || GlobalLog() == nullptr)
    {
        return;
    }

    // The operation's picture under Betty's "incoming transmission", then the video in its place.
    _OperationPictureShown = true;

    if (const std::string& cinema = GlobalLog()->OperationCinema; !cinema.empty())
    {
        std::expected<std::unique_ptr<MCOperationVideo>, std::string> video = MCOperationVideo::Open(cinema, true);

        if (!video)
        {
            SDL_Log("CLASSIC: the operation's video %s can't play: %s", cinema.c_str(), video.error().c_str());
            return;
        }

        _Video = std::move(*video);
        _PlayMovie = true;
    }
    else if (const std::shared_ptr<MCSoundSystem> sound = SoundSystem(); sound != nullptr)
    {
        sound->PlayBettySample(IncomingBetty);
    }
}

void MCCampaignClassic::SetUpMission()
{
    _OperationTab = false;
    _MovieDelayFrom.reset();
    StopMovie();
}

void MCCampaignClassic::StopMovie()
{
    if (_Video == nullptr)
    {
        return;
    }

    // Ending the movie (its end, Escape, a tab, leaving) puts the closing art up (release 12's MovieOver).
    _Video.reset();
    _PlayMovie = false;
    _MovieOver = 1;
}

void MCCampaignClassic::ShowBox(const std::shared_ptr<MCLogPart>& part)
{
    if (part == _BoxUnit.lock())
    {
        return;
    }

    _BoxUnit = part;
    _BoxLines = -1;
    _BoxScroll = MCClassicParts::MCScroll(BoxListHeight);
}

std::optional<size_t> MCCampaignClassic::SlotAt(int x, int y) const
{
    for (size_t slot = 0; slot < MCDeploy::Slots; ++slot)
    {
        if (MCDeploy::Open(slot) && SlotRect(slot).Holds(x, y))
        {
            return slot;
        }
    }

    return std::nullopt;
}

std::optional<size_t> MCCampaignClassic::ReadyAt(int x, int y) const
{
    const int inX = x - ReadyLeft - ReadyInLeft;
    const int inY = y - ReadyTop - ReadyInTop + _ReadyScroll.Offset();

    if (inX < 0 || inY < 0 || x >= ReadyLeft + ReadyWidth + _Extra - MCClassicTokens::Scroll::SliderWidth)
    {
        return std::nullopt;
    }

    const int column = inX / ReadyColumnWidth;
    const int row = inY / ReadyRowHeight;
    const int columns = ReadyColumnCount();

    if (column >= columns || inX % ReadyColumnWidth >= MCClassicTokens::Tile::TileWidth ||
        inY % ReadyRowHeight >= MCClassicTokens::Tile::TileHeight)
    {
        return std::nullopt;
    }

    const auto at = static_cast<size_t>(row * columns + column);
    return at < _Ready.size() ? std::optional(at) : std::nullopt;
}

void MCCampaignClassic::PickUp(const std::shared_ptr<MCLogPart>& part, std::optional<size_t> slot, int button, int x,
                               int y)
{
    // Release 12's MCMechBriefBlock::PickUp: the box shows the unit; a local unit, the buttons not locked, is lifted.
    ShowBox(part);

    if (MCDeploy::Locked() || (MultiPlayer() != nullptr && !part->LocalPart))
    {
        return;
    }

    PlayLogSound(PickedUpSound);

    if (slot.has_value())
    {
        if (!MCDeploy::TakeOut(*slot))
        {
            return;
        }

        static_cast<void>(MCDeploy::Lift(*part));
    }
    else if (const MCDeploy::MCRefusal refusal = MCDeploy::Lift(*part); refusal != MCDeploy::MCRefusal::None)
    {
        if (const std::optional<uint32_t> string = MCDeploy::RefusalString(refusal); string.has_value())
        {
            ShowMessage(GameString(*string));
        }

        return;
    }

    _Carry = MCCarry{.Part = part,
                     .FromSlot = slot,
                     .Right = button == RightButton,
                     .IconX = x - IconFromMouseX,
                     .IconY = y - IconFromMouseY};
}

void MCCampaignClassic::Drop(int x, int y)
{
    const MCCarry carry = *_Carry;
    _Carry.reset();
    const std::shared_ptr<MCLogPart> part = carry.Part.lock();

    if (part == nullptr)
    {
        return;
    }

    // A right-button drop from READY AREA goes to a free slot; a left-button drop to the slot under the mouse, whatever
    // was there going back to READY AREA.
    MCDeploy::MCRefusal placed = MCDeploy::MCRefusal::NoSlot;

    if (carry.Right)
    {
        if (!carry.FromSlot.has_value())
        {
            placed = MCDeploy::Send(*part, std::nullopt);
        }
    }
    else if (const std::optional<size_t> slot = SlotAt(x - _Extra, y); slot.has_value())
    {
        placed = MCDeploy::Place(*part, *slot);
    }

    if (placed == MCDeploy::MCRefusal::None)
    {
        PlayLogSound(PlacedSound);
        return;
    }

    if (placed == MCDeploy::MCRefusal::TooHeavy)
    {
        ShowMessage(GameString(TooHeavyString));

        if (const std::shared_ptr<MCSoundSystem> sound = SoundSystem(); sound != nullptr)
        {
            sound->PlayBettySample(TooHeavyBetty);
        }
    }

    // Nowhere to go: back to READY AREA (a refusal's sound when dropped off it).
    const bool overPane =
        x > ReadyLeft && x < ReadyLeft + ReadyWidth + _Extra && y > ReadyTop && y < ReadyTop + ReadyHeight;
    PlayLogSound(!carry.FromSlot.has_value() && !overPane ? RefusedSound : PlacedSound);
    MCDeploy::Unlift(*part);
}

void MCCampaignClassic::Launch()
{
    if (MCDeploy::Locked())
    {
        return;
    }

    if (!MCDeploy::CanBegin())
    {
        if (const std::shared_ptr<MCSoundSystem> sound = SoundSystem(); sound != nullptr)
        {
            sound->PlayBettySample(LaunchRefusedBetty);
        }

        return;
    }

    _LaunchPressed = true;

    if (MCDeploy::Begin() == MCDeploy::MCBegin::TooManyUnits)
    {
        PlayLogSound(RefusedSound);
        ShowMessage(MCDeploy::TooManyUnitsText());
    }
}

void MCCampaignClassic::BriefingHover(int x, int y)
{
    _TeamLit = ChatOpen() && TeamZone.Holds(x, y);

    if (BarHover(x, y))
    {
        return;
    }

    // On a wide stage READY AREA is wider; the rest, right of the left column, is 1998's moved right.
    const bool ready = Widened(ReadyZone, _Extra).Holds(x, y);
    x -= _Extra;

    // A local slot: its lance's walk stops at its first slot the player can't fill.
    if (SlotsZone.Holds(x, y))
    {
        for (size_t group = 0; group < MCDeploy::Groups; ++group)
        {
            for (size_t at = 0; at < MCDeploy::GroupSlots; ++at)
            {
                const size_t slot = group * MCDeploy::GroupSlots + at;

                if (!MCDeploy::Open(slot))
                {
                    break;
                }

                if (SlotRect(slot).Holds(x, y))
                {
                    ShowHelp(MCDeploy::SlotUnit(slot) != nullptr ? FilledSlotHelp : EmptySlotHelp);
                    return;
                }
            }
        }
    }

    if (LaunchHover.Holds(x, y))
    {
        ShowHelp(LaunchHelp);
    }
    else if (BoxZone.Holds(x, y))
    {
        ShowHelp(BoxHelp);
    }
    else if (ready)
    {
        ShowHelp(ReadyHelp);
    }
    else if (UpperTabHover.Holds(x, y))
    {
        ShowHelp(_OperationTab ? ReplayHelp : OperationHelp);
    }
    else if (LowerTabHover.Holds(x, y))
    {
        if (_OperationTab)
        {
            ShowHelp(MissionHelp);
        }
    }
    else
    {
        ShowHelp(std::nullopt);
    }
}

void MCCampaignClassic::BriefingClick(int x, int y)
{
    if (BarClick(x, y))
    {
        return;
    }

    // A match's TEAM, pressed in or out (release 12's MCLogToolButton, a toggle).
    if (ChatOpen() && TeamZone.Holds(x, y))
    {
        _TeamChat = !_TeamChat;
        return;
    }

    if (ChatOpen() && ChatBoxZone(_Extra).Holds(x, y))
    {
        FocusChatBox();
        return;
    }

    x -= _Extra;

    if (UpperTabClick.Holds(x, y))
    {
        // OB-191 (fixed in release 12): the tab restarts the video.
        PlayLogSound(ButtonSound);
        StopMovie();
        _PlayMovie = false;
        SetUpOperation();
    }
    else if (LowerTabClick.Holds(x, y))
    {
        PlayLogSound(ButtonSound);
        SetUpMission();
    }
    else if (LaunchClick.Holds(x, y))
    {
        Launch();
    }
}

void MCCampaignClassic::FocusChatBox()
{
    const MCOptionalRef<Rml::ElementDocument> document = _Screen.Document();

    if (!document.has_value())
    {
        return;
    }

    if (Rml::Element* say = document->get().GetElementById(MCCampaignMenu::ClassicSayId); say != nullptr)
    {
        say->Focus();
    }
}

void MCCampaignClassic::BriefingMouse(int kind, int x, int y, int button)
{
    // What holds the mouse first: a carried unit, then a scroll column held.
    if (_Carry.has_value())
    {
        if (kind == MouseMove)
        {
            _Carry->IconX = x - IconFromMouseX;
            _Carry->IconY = y - IconFromMouseY;
        }
        else if (kind == MouseRelease && button == (_Carry->Right ? RightButton : LeftButton))
        {
            // A release ends its own button's carry (release 12's MCMechBriefBlock).
            Drop(x, y);
        }

        return;
    }

    if (kind == MouseRelease && _LaunchPressed)
    {
        _LaunchPressed = false;
    }

    const auto scrollOf = [this](MCPane pane) -> std::pair<MCClassicParts::MCScroll*, MCZone>
    {
        switch (pane)
        {
            case MCPane::Mission:
                return {&_MissionScroll, MCZone{MissionLeft, MissionTop, MissionLeft + MissionWidth + _Extra - 1,
                                                MissionTop + MissionHeight - 1}};
            case MCPane::Ready:
                return {&_ReadyScroll,
                        MCZone{ReadyLeft, ReadyTop, ReadyLeft + ReadyWidth + _Extra - 1, ReadyTop + ReadyHeight - 1}};
            case MCPane::Chat:
                return {&_ChatScroll, ChatPaneZone(_Extra)};
            case MCPane::Box:
                return {&_BoxScroll,
                        Moved(MCZone{BoxLeft + BoxListLeft, BoxTop + BoxListTop,
                                     BoxLeft + BoxListLeft + BoxListWidth - 1, BoxTop + BoxListTop + BoxListHeight - 1},
                              _Extra)};
            case MCPane::None:
                break;
        }

        return {nullptr, MCZone{}};
    };

    if (_Grabbed != MCPane::None)
    {
        const auto [scroll, zone] = scrollOf(_Grabbed);

        if (kind == MouseMove)
        {
            scroll->Drag(y - zone.Top);
        }
        else if (kind == MouseRelease)
        {
            // Release 12's column took a release from a pixel left of it.
            scroll->Release(x >= zone.Right + 1 - MCClassicTokens::Scroll::SliderWidth - 1);
            _Grabbed = MCPane::None;
        }

        return;
    }

    // The part under the mouse, the front one first (release 12's children; the page itself where none is).
    const bool missionShown = !_OperationTab;
    const std::shared_ptr<MCLogPart> boxUnit = _BoxUnit.lock();

    for (const MCPane pane : {MCPane::Ready, MCPane::Mission, MCPane::Chat, MCPane::Box})
    {
        if ((pane == MCPane::Mission && !missionShown) || (pane == MCPane::Chat && !ChatOpen()) ||
            (pane == MCPane::Box && boxUnit == nullptr))
        {
            continue;
        }

        const auto [scroll, zone] = scrollOf(pane);
        const bool box = pane == MCPane::Box;
        const MCZone whole = box ? Moved(BoxZone, _Extra) : zone;

        if (!whole.Holds(x, y))
        {
            continue;
        }

        const bool onColumn = zone.Holds(x, y) && x > zone.Right - MCClassicTokens::Scroll::SliderWidth;

        if (kind == MouseWheel)
        {
            scroll->Wheel(button);
            return;
        }

        if (kind == MousePress && button == LeftButton && onColumn && scroll->ContentHeight() > 0)
        {
            _Grabbed = pane;
            scroll->Press(y - zone.Top);
            _RepeatAt = NowMs() + ArrowRepeatMs;
            return;
        }

        if (pane == MCPane::Ready)
        {
            if (const std::optional<size_t> at = ReadyAt(x, y); at.has_value())
            {
                const std::shared_ptr<MCLogPart> part = _Ready[*at].lock();

                if (kind == MouseMove)
                {
                    ShowHelp(x < TileHelpSplit + _Extra ? LaunchHelp : FilledSlotHelp);
                }
                else if (kind == MousePress && part != nullptr && (button == LeftButton || button == RightButton))
                {
                    PickUp(part, std::nullopt, button, x, y);
                }
            }
        }

        return;
    }

    // A filled slot's tile.
    for (size_t slot = 0; slot < MCDeploy::Slots; ++slot)
    {
        const std::shared_ptr<MCLogPart> part = MCDeploy::SlotUnit(slot);

        if (part == nullptr || !SlotRect(slot).Holds(x - _Extra, y))
        {
            continue;
        }

        if (kind == MouseMove)
        {
            ShowHelp(SlotRect(slot).Left < TileHelpSplit ? LaunchHelp : FilledSlotHelp);
        }
        else if (kind == MousePress && (button == LeftButton || button == RightButton))
        {
            PickUp(part, slot, button, x, y);
        }

        return;
    }

    // The page itself: its hover help on every event, its presses.
    if (kind == MouseWheel)
    {
        return;
    }

    BriefingHover(x, y);

    if (kind == MousePress && button == LeftButton)
    {
        BriefingClick(x, y);
    }
}

void MCCampaignClassic::BriefingFrame()
{
    // Release 12's Display: the video played once by itself, the frame after the first; a video over closes.
    if (_MovieOver == 0 && MultiPlayer() == nullptr && GlobalLog() != nullptr && GlobalLog()->AutoPlayMovie &&
        MCCampaignMenu::AutoPlaysVideo)
    {
        if (_MovieStarted)
        {
            SetUpOperation();
        }
        else
        {
            _MovieStarted = true;
        }
    }

    if (_MovieDelayFrom.has_value() && NowMs() >= *_MovieDelayFrom + MovieDelayMs)
    {
        _MovieDelayFrom.reset();
        _PlayMovie = true;
        SetUpOperation();
    }

    if (_Video != nullptr)
    {
        _Video->Step();

        if (_Video->Over())
        {
            StopMovie();
        }
    }

    // A scroll arrow held repeats.
    if (_Grabbed != MCPane::None && NowMs() >= _RepeatAt)
    {
        _RepeatAt = NowMs() + ArrowRepeatMs;
        MCClassicParts::MCScroll& scroll = _Grabbed == MCPane::Mission ? _MissionScroll
                                           : _Grabbed == MCPane::Ready ? _ReadyScroll
                                           : _Grabbed == MCPane::Chat  ? _ChatScroll
                                                                       : _BoxScroll;
        const int top = _Grabbed == MCPane::Mission ? MissionTop
                        : _Grabbed == MCPane::Ready ? ReadyTop
                        : _Grabbed == MCPane::Chat  ? ChatPaneZone(_Extra).Top
                                                    : BoxTop + BoxListTop;

        if (scroll.HeldArrow() != 0)
        {
            scroll.Repeat(_MouseY - top);
        }
    }
}

void MCCampaignClassic::PaintBriefingLook(MCPainter& painter)
{
    const bool multiplayer = MultiPlayer() != nullptr;
    PaintBackground(painter);
    // Right of the left column, 1998's page moved right on a wide stage.
    MCPainter right = painter.At(_Extra, 0);

    if (!_MapSource.empty())
    {
        right.Picture(MapLeft, MapTop, MapSize, MapSize, _MapSource);
    }

    // The lance labels, with their tonnage. (Release 12 measured the first lance's figure in the black font and the
    // others' in the blue one, and wrote them all in black.)
    for (size_t group = 0; group < MCDeploy::Groups; ++group)
    {
        if (!MCDeploy::GroupShown(group))
        {
            continue;
        }

        const int top = LabelTops[group];
        right.Picture(LabelLeft, top, LabelWidth, LabelHeight, std::format(LabelFormat, group + 2));
        const std::string tons = std::to_string(MCDeploy::GroupTons(group));
        const int width = group == 0 && !multiplayer ? BlackFont->Width(tons) : BlueFont->Width(tons);
        right.Text(LabelTonsRight - width, top + LabelTonsDown, *BlackFont, tons);
    }

    PaintZoneMarks(right);

    // The tonnage panel: its figures and the weight's rising bars.
    right.Picture(PanelLeft, PanelTop, PanelWidth, PanelHeight, PanelArt);
    const bool hammer = GlobalLog() != nullptr && GlobalLog()->HammerDown;
    const std::string most = std::to_string(MaxDeployTonnage);
    right.Text(TonsRight - BlueFont->Width(most), PanelTop, hammer ? *RedFont : *YellowDropFont, most);
    const std::string tons = std::to_string(CurDeployTonnage);
    const bool over = MaxDeployTonnage < CurDeployTonnage;
    right.Text(TonsRight - (over ? RedFont : BlueFont)->Width(tons), TonsTop, over ? *RedFont : *YellowDropFont, tons);

    if (MaxDeployTonnage != 0)
    {
        const int ramp = std::min(
            static_cast<int32_t>(static_cast<double>(CurDeployTonnage) / MaxDeployTonnage * RampPixels), RampWidth);

        if (ramp > 0)
        {
            right.Picture(RampLeft, RampTop, RampWidth, RampHeight, RampArt, ramp, RampHeight);
        }
    }

    // BEGIN MISSION: pressed while clicked or locked, lit when the drop can go.
    bool ready = CurDeployTonnage >= 1;

    if (ready && (MaxDeployTonnage < CurDeployTonnage || GlobalLog() == nullptr || !GlobalLog()->RequiredAssigned()))
    {
        ready = hammer;
    }

    right.Picture(LaunchLeft, LaunchTop, LaunchWidth, LaunchHeight,
                  _LaunchPressed || MCDeploy::Locked() ? LaunchPressedArt
                  : ready                              ? LaunchReadyArt
                                                       : LaunchOffArt);
    right.Picture(TabLeft, TabTop, TabWidth, TabHeight,
                  _OperationTab ? (multiplayer ? ChatTabArt : OperationTabArt)
                                : (multiplayer ? ChatMissionTabArt : MissionTabArt));

    if (multiplayer && ChatBlinkLit())
    {
        right.Picture(ChatBlinkLeft, TabTop, ChatBlinkWidth, ChatBlinkHeight, ChatBlinkArt);
    }

    // The operation area: its art, the operation picture over it before the video, the closing art after it.
    const MCRmlClassic::MCView operation = OperationView();

    if (_OperationShown)
    {
        painter.Picture(operation.X, operation.Y, operation.Width, operation.Height, OperationArt);
    }

    if (_OperationPictureShown)
    {
        painter.Picture(operation.X, operation.Y, operation.Width, operation.Height, _OperationPicture);
    }

    if (_MovieOver != 0)
    {
        painter.Picture(operation.X, operation.Y, operation.Width, operation.Height, OperationEndArt);
    }

    // The drop slots: covered when the player can't fill them, else blank, and the unit placed in it.
    for (size_t slot = 0; slot < MCDeploy::Slots; ++slot)
    {
        const MCZone area = SlotRect(slot);

        if (!MCDeploy::Open(slot))
        {
            right.Picture(area.Left + 1, area.Top + 1, CoveredWidth, CoveredHeight, CoveredArt);
        }
        else
        {
            right.Fill(area.Left, area.Top, SlotFillWidth, SlotFillHeight, Black);
        }

        if (const std::shared_ptr<MCLogPart> part = MCDeploy::SlotUnit(slot); part != nullptr)
        {
            MCPainter tile = right.At(area.Left, area.Top);
            MCClassicParts::PaintTile(tile, *part, true);
        }
    }

    // The box: the unit shown, darkened (#box-fade: release 12's darkening as its GPU drew it), or blank.
    const std::shared_ptr<MCLogPart> shown = _BoxUnit.lock();
    const std::shared_ptr<MCLogMech> mech = MechOf(shown);

    if (mech != nullptr)
    {
        mech->CalcBR();
        const MCPainter box = right.At(BoxLeft, BoxTop);
        MCPainter block = box;
        MCClassicParts::PaintBriefingBlock(block, *mech);
        const MCClassicParts::MCWeaponLists lists = MCClassicParts::WeaponLists(*mech);
        const int height = MCClassicParts::WeaponListHeight(lists, BoxListHeight);

        if (lists.Lines != _BoxLines)
        {
            _BoxScroll.Show(height, _BoxLines >= 0);
            _BoxLines = lists.Lines;
        }

        MCPainter list =
            box.Clipped(BoxListLeft, BoxListTop, BoxListWidth - MCClassicTokens::Scroll::SliderWidth, BoxListHeight)
                .At(BoxListLeft, BoxListTop - _BoxScroll.Offset());
        MCClassicParts::PaintWeaponList(list, *mech, lists, BoxListWidth - MCClassicTokens::Scroll::SliderWidth,
                                        height);
        MCPainter top = box;
        MCClassicParts::PaintColumn(top, BoxListLeft + BoxListWidth - MCClassicTokens::Scroll::SliderWidth, BoxListTop,
                                    BoxListHeight, _BoxScroll);
        MCClassicParts::PaintTonnageBar(
            top, BoxTonsLeft,
            static_cast<int32_t>(static_cast<double>(mech->WeaponTonnage) / mech->FreeTonnage * BoxTonsPixels));
    }
    else if (shown != nullptr)
    {
        // A vehicle: its 'MECH BAY row as the briefing draws it (release 12's MCBriefingBox, its VehiclePanel).
        MCPainter box = right.At(BoxLeft, BoxTop);
        MCClassicParts::PaintVehicleRow(box, static_cast<const MCLogVehicle&>(*shown), true, false);
    }
    else
    {
        right.Fill(BoxLeft, BoxTop, BoxBlankWidth, BoxBlankHeight, Black);
    }
}

void MCCampaignClassic::PaintBackground(MCPainter& painter) const
{
    painter.PictureInBands(ScreenWidth, ScreenHeight, Background, _Extra, Bands);
}

MCRmlClassic::MCView MCCampaignClassic::OperationView() const
{
    // As large as the wider pane holds, its shape kept, 1998's margins round it: at 1998's top, centred across (at
    // 1998's place until the pane holds more than 1998's art, so it doesn't jump as the window widens past 4:3).
    const int paneWidth = MissionWidth + _Extra - MCClassicTokens::Scroll::SliderWidth;
    const double across = static_cast<double>(paneWidth - 2 * (OperationLeft - MissionLeft)) / OperationWidth;
    const double down = static_cast<double>(MissionHeight - 2 * (OperationTop - MissionTop)) / OperationHeight;
    const double scale = std::max(1.0, std::min(across, down));
    MCRmlClassic::MCView view{.Y = OperationTop,
                              .Width = static_cast<int>(OperationWidth * scale),
                              .Height = static_cast<int>(OperationHeight * scale)};
    view.X = std::max(OperationLeft, MissionLeft + (paneWidth - view.Width) / 2);
    return view;
}

int MCCampaignClassic::ReadyColumnCount() const
{
    // As many tiles across as fit left of its column (release 12's three at 640).
    const int room =
        ReadyWidth + _Extra - MCClassicTokens::Scroll::SliderWidth - ReadyInLeft - MCClassicTokens::Tile::TileWidth;
    return std::max(ReadyColumns, room / ReadyColumnWidth + 1);
}

void MCCampaignClassic::PaintMission(MCPainter& painter) const
{
    // The mission pane (on the mission's tab): the text scrolled in its view, its column. A match's operation tab is
    // its chat.
    if (_OperationTab)
    {
        if (MultiPlayer() != nullptr)
        {
            PaintChat(painter);
        }

        return;
    }

    MCPainter scrolled = painter
                             .Clipped(MissionLeft, MissionTop,
                                      MissionWidth + _Extra - MCClassicTokens::Scroll::SliderWidth, MissionHeight)
                             .At(MissionLeft, MissionTop - _MissionScroll.Offset());
    scrolled.Fill(0, 0, MissionPortWidth + _Extra, _MissionHeight + MissionBottom, Black);

    for (const MCSmuti::MCRun& run : _MissionRuns)
    {
        if (run.Font != nullptr)
        {
            scrolled.Text(MissionMargin + run.X, MissionMargin + run.Y, *run.Font, run.Text);
        }
    }

    MCClassicParts::PaintColumn(painter, MissionLeft + MissionWidth + _Extra - MCClassicTokens::Scroll::SliderWidth,
                                MissionTop, MissionHeight, _MissionScroll);
}

bool MCCampaignClassic::ChatOpen() const
{
    return MultiPlayer() != nullptr && _Page == MCTab::Briefing && _OperationTab;
}

bool MCCampaignClassic::ChatBlinkLit()
{
    return MultiPlayer() != nullptr && MCChatView::Unread() && (NowMs() / ChatBlinkMs) % 2 == 0;
}

void MCCampaignClassic::Said(const std::string& line)
{
    // TEAM pressed in, a player on a team says it to the team.
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::vector<MCRoomModel::MCPlayer> players =
        logistics != nullptr ? logistics->Room.Players() : std::vector<MCRoomModel::MCPlayer>();
    const auto me = std::ranges::find(players, true, &MCRoomModel::MCPlayer::Me);
    MCChatView::Say(line, _TeamChat && me != players.end() && me->Team != MCRoomModel::NoTeam);
}

void MCCampaignClassic::Ask(std::string text, std::function<void()> ok)
{
    ShowMessage(std::move(text));
    _Message->TwoButton = true;
    _Message->Strip = std::move(ok);
}

void MCCampaignClassic::FollowChat(MCRmlModel& model)
{
    const bool open = ChatOpen();
    Keep(model, "c_chat_on", _ChatOn, open);
    Keep(model, "c_say_width", _SayWidth, MCClassicTokens::ChatBox::KeysWidth + _Extra);
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (!open || logistics == nullptr || logistics->Chat == nullptr)
    {
        return;
    }

    // The history laid out again for new lines (or a clear) or a new width: a new width's from its end, as release 12's
    // set up anew.
    const MCLogChat& chat = *logistics->Chat;
    const int width = ChatHistoryWidth + _Extra;
    const std::array<size_t, 3> from = {chat.LinesAdded, chat.Clears, static_cast<size_t>(width)};

    if (_ChatFrom != from)
    {
        const bool fresh = !_ChatFrom.has_value() || (*_ChatFrom)[2] != from[2];
        _ChatFrom = from;
        _ChatRuns = MCClassicMatch::HistoryRuns(chat, width, 0);

        if (fresh)
        {
            constexpr float End = 100.0f;
            _ChatScroll.Show(MCClassicMatch::HistoryHeight(width), false);
            _ChatScroll.SetScrollPos(End);
        }
    }

    // The box: the line in the document's box and whether it has the keys.
    const MCOptionalRef<Rml::ElementDocument> document = _Screen.Document();
    Rml::Context* context = document.has_value() ? document->get().GetContext() : nullptr;
    const Rml::Element* focused = context != nullptr ? context->GetFocusElement() : nullptr;
    Rml::Element* say = document.has_value() ? document->get().GetElementById(MCCampaignMenu::ClassicSayId) : nullptr;

    if (say != nullptr)
    {
        MCClassicMatch::TypeAtEnd(*say);
    }

    const std::string typed =
        say != nullptr ? MCChatView::AsChatBytes(say->GetAttribute<Rml::String>("value", "")) : std::string();
    _Box.Place(ChatBoxLeft, ChatBoxTop, _Extra);
    _Box.Update(focused != nullptr && focused == say, typed, MCPort::Milliseconds());
}

void MCCampaignClassic::PaintChat(MCPainter& painter) const
{
    using MCBox = MCClassicMatch::MCChatBox;
    MCPainter window = painter.At(ChatLeft, ChatTop);
    const int width = ChatWidth + _Extra;
    const int frameTop = ChatHeight - ChatFrameHeight;

    // Its frame along its bottom, cut at its edge.
    MCPainter frame = window.Clipped(0, frameTop, width, ChatFrameHeight);

    if (_Extra > 0)
    {
        frame.PictureWidened(0, frameTop, ChatFrameWidth, ChatFrameHeight, ChatFrameArt, _Extra, ChatFrameBand);
    }
    else
    {
        frame.Picture(0, frameTop, ChatFrameWidth, ChatFrameHeight, ChatFrameArt);
    }

    // The history in its pane, scrolled; each run cut at its line's strip.
    const int historyWidth = ChatHistoryWidth + _Extra;
    window.Fill(ChatInset, ChatInset, historyWidth, ChatPaneHeight, Black);
    const int offset = _ChatScroll.Offset();
    MCPainter view =
        window.Clipped(ChatInset, ChatInset, historyWidth, ChatPaneHeight).At(ChatInset, ChatInset - offset);

    for (const MCClassicMatch::MCHistoryRun& piece : _ChatRuns)
    {
        const MCSmuti::MCRun& run = piece.Run;

        if (run.Y + piece.Shown <= offset || run.Y >= offset + ChatPaneHeight)
        {
            continue;
        }

        view.Clipped(run.X, run.Y, MCPainter::Uncut, piece.Shown).Text(run.X, run.Y, *run.Font, run.Text);
    }

    MCClassicParts::PaintColumn(window, ChatInset + historyWidth, ChatInset, ChatPaneHeight, _ChatScroll);

    // The box: its black, TEAM (pressed in, lit under the mouse), the line's rows and the caret.
    window.Fill(ChatInset, ChatHeight - ChatBoxUp, ChatPaneWidth + _Extra, MCClassicTokens::ChatBox::Height, Black);
    constexpr size_t Up = 0;
    constexpr size_t Lit = 1;
    constexpr size_t Pressed = 2;
    painter.Picture(TeamZone.Left, TeamZone.Top, MCClassicTokens::ChatBox::TeamWidth,
                    MCClassicTokens::ChatBox::TeamHeight,
                    MCBox::TeamArt[_TeamChat  ? Pressed
                                   : _TeamLit ? Lit
                                              : Up]);

    for (const MCBox::MCRow& row : _Box.Rows())
    {
        painter.Text(row.X, row.Y, *WhiteFont, row.Text);
    }

    if (_Box.CaretOn())
    {
        painter.Fill(_Box.CaretX(), _Box.CaretY(), 1, MCBox::CaretHeight(), CaretColour);
    }
}

void MCCampaignClassic::PaintLights(MCPainter& painter) const
{
    // Right of the left column, over the bar's top.
    MCPainter lights = painter.At(MCClassicTokens::Lights::LightsLeft + LeftExtra(), 0);
    int left = 0;

    for (const MCClassicMatch::MCLight& light : _Lights)
    {
        lights.Picture(left, 0, MCClassicTokens::Lights::LightWidth, MCClassicTokens::Lights::LightHeight,
                       std::format(MCClassicMatch::LightFormat, light.Number));

        if (!light.Status.empty())
        {
            lights.Picture(left, MCClassicTokens::Lights::StatusTop, MCClassicTokens::Lights::StatusSize,
                           MCClassicTokens::Lights::StatusSize, light.Status);
        }

        left += MCClassicTokens::Lights::LightWidth;
    }
}

void MCCampaignClassic::PaintZoneMarks(MCPainter& right) const
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (MultiPlayer() == nullptr || logistics == nullptr)
    {
        return;
    }

    // The team's three zones (the Clans' the last three), each from its lance's line to a cross at the zone.
    const MCLogistics::MCZoneMarks& marks = logistics->ZoneMarks;

    if (marks.Zone < 0 || !(marks.Scale > 0.0f))
    {
        return;
    }

    for (size_t group = 0; group < MarkLines.size(); ++group)
    {
        const size_t zone = static_cast<size_t>(marks.Zone) + group;

        // Port fix: only the zones the mission has (release 12 drew past them, to another mission's or none).
        if (zone >= logistics->DropZonePositions.size() || zone >= marks.Zones)
        {
            break;
        }

        const MCLogistics::DropZonePosition& at = logistics->DropZonePositions[zone];
        const SDL_FPoint point = MCCampaignMenu::MapPointOf(at.X, at.Y, marks.Scale);
        const int line = MarkLines[group];
        const auto bend = static_cast<int>((point.x - MarkBendFrom) * MarkBendShare + MarkBendFrom);
        const auto x = static_cast<int>(point.x);
        const auto y = static_cast<int>(point.y);
        right.Line(MarkFromX, line, bend, line, MarkColour);
        right.Line(bend, line, x, y, MarkColour);
        right.Line(static_cast<int>(point.x - MarkArm), y, static_cast<int>(point.x + MarkArm), y, MarkColour);
        right.Line(x, static_cast<int>(point.y - MarkArm), x, static_cast<int>(point.y + MarkArm), MarkColour);
        const auto left = static_cast<int>(point.x - MarkCorner);
        const auto rightX = static_cast<int>(point.x + MarkCorner);
        const auto top = static_cast<int>(point.y - MarkCorner);
        const auto bottom = static_cast<int>(point.y + MarkCorner);
        right.Pixel(left, top, MarkColour);
        right.Pixel(rightX, top, MarkColour);
        right.Pixel(rightX, bottom, MarkColour);
        right.Pixel(left, bottom, MarkColour);
    }
}

void MCCampaignClassic::PaintReady(MCPainter& painter, const std::vector<std::shared_ptr<MCLogPart>>& units) const
{
    // READY AREA: its tiles on the pane's black, its column.
    const int columns = ReadyColumnCount();
    MCPainter tiles =
        painter.Clipped(ReadyLeft, ReadyTop, ReadyWidth + _Extra - MCClassicTokens::Scroll::SliderWidth, ReadyHeight)
            .At(ReadyLeft, ReadyTop - _ReadyScroll.Offset());
    tiles.Fill(0, 0, ReadyWidth + _Extra - MCClassicTokens::Scroll::SliderWidth, _ReadyScroll.ContentHeight(), Black);

    for (size_t at = 0; at < units.size(); ++at)
    {
        MCPainter tile = tiles.At(ReadyInLeft + ReadyColumnWidth * static_cast<int>(at % static_cast<size_t>(columns)),
                                  ReadyInTop + ReadyRowHeight * static_cast<int>(at / static_cast<size_t>(columns)));
        MCClassicParts::PaintTile(tile, *units[at], false);
    }

    MCClassicParts::PaintColumn(painter, ReadyLeft + ReadyWidth + _Extra - MCClassicTokens::Scroll::SliderWidth,
                                ReadyTop, ReadyHeight, _ReadyScroll);
}

void MCCampaignClassic::PaintBriefing(MCRmlModel& model)
{
    std::vector<MCDrawn> look;
    MCPainter painter(look);
    PaintBriefingLook(painter);
    Keep(model, "c_look", _Look, std::move(look));
    Keep(model, "c_box_fade", _BoxFade,
         _BoxUnit.lock() != nullptr ? MCPainter::FadeOverColour() : std::string(MCPainter::NoColour));

    std::vector<MCDrawn> mission;
    MCPainter missionPainter(mission);
    PaintMission(missionPainter);
    Keep(model, "c_mission", _MissionDrawn, std::move(mission));

    // READY AREA's rows as its units stand. (Release 12 counted the vehicles in the drop too.)
    const std::vector<std::shared_ptr<MCLogPart>> units = MCDeploy::ReadyUnits();
    _Ready.assign(units.begin(), units.end());
    size_t blocks = units.size();

    for (size_t slot = 0; slot < MCDeploy::Slots; ++slot)
    {
        const std::shared_ptr<MCLogPart> part = MCDeploy::SlotUnit(slot);
        blocks += part != nullptr && part->LocalPart && part->PartType != MCClassicParts::MechPartType ? 1 : 0;
    }

    const int columns = ReadyColumnCount();
    const int rows = (static_cast<int>(blocks) + columns - 1) / columns;

    if (const int content = std::max(rows * ReadyRowHeight, ReadyHeight); content != _ReadyScroll.ContentHeight())
    {
        _ReadyScroll.Show(content, true);
    }

    std::vector<MCDrawn> readyDrawn;
    MCPainter readyPane(readyDrawn);
    PaintReady(readyPane, units);
    Keep(model, "c_ready", _ReadyDrawn, std::move(readyDrawn));

    // The video, in release 12's window over the operation's art.
    const bool movie = _Video != nullptr && _Video->Picture() != nullptr;

    if (const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running(); menus.has_value() && (movie || _MovieShown))
    {
        menus->get().ShowLive(std::string(MovieSource), movie ? _Video->Picture() : nullptr);
    }

    Keep(model, "c_movie_shown", _MovieShown, movie);
    // On a wide stage, as much larger as the operation's art.
    const MCRmlClassic::MCView operation = OperationView();
    Keep(model, "c_movie_height", _MovieHeight, movie ? _Video->Height() * operation.Width / OperationWidth : 0);

    // The carried unit's icon (release 12's MCDragIcon), in its own box: from a slot, its tile framed over the first
    // slot's piece of the screen; from READY AREA, on black; a green edge round it.
    std::vector<MCDrawn> icon;

    if (_Carry.has_value())
    {
        if (const std::shared_ptr<MCLogPart> part = _Carry->Part.lock(); part != nullptr)
        {
            MCPainter drawn = MCPainter(icon)
                                  .Clipped(_Carry->IconX, _Carry->IconY, MCClassicTokens::Tile::TileWidth,
                                           MCClassicTokens::Tile::TileHeight)
                                  .At(_Carry->IconX, _Carry->IconY);
            drawn.Fill(0, 0, MCClassicTokens::Tile::TileWidth, MCClassicTokens::Tile::TileHeight, Black);

            if (_Carry->FromSlot.has_value())
            {
                const MCZone first = SlotRect(0);
                drawn.Picture(-first.Left, -first.Top, ScreenWidth, ScreenHeight, Background);
            }

            MCClassicParts::PaintTile(drawn, *part, _Carry->FromSlot.has_value());
            drawn.Line(0, 0, MCClassicTokens::Tile::TileWidth - 1, 0, IconEdge);
            drawn.Line(0, MCClassicTokens::Tile::TileHeight - 1, MCClassicTokens::Tile::TileWidth - 1,
                       MCClassicTokens::Tile::TileHeight - 1, IconEdge);
            drawn.Line(0, 0, 0, MCClassicTokens::Tile::TileHeight - 1, IconEdge);
            drawn.Line(MCClassicTokens::Tile::TileWidth - 1, 0, MCClassicTokens::Tile::TileWidth - 1,
                       MCClassicTokens::Tile::TileHeight - 1, IconEdge);
        }
    }

    Keep(model, "c_icon", _Icon, std::move(icon));
}

void MCCampaignClassic::StartSlide(MCTab from)
{
    // Release 12's SetUpPurchaseScreen, SetUpRepairScreen and SetUpBriefingScreen with animate: each change's two
    // pictures, as each passed them to its Transition, and whether the new one comes in.
    const auto pane = [](MCTab page, int shift) { return MCSlidePicture{.Page = page, .EmblemShift = shift}; };
    const MCSlidePicture briefing{};
    MCSlide slide{.StartMs = NowMs()};

    if (_Page == MCTab::Purchasing)
    {
        const bool fromBay = from == MCTab::MechBay;
        slide.From = fromBay ? pane(MCTab::MechBay, EmblemInPlace) : briefing;
        slide.To = pane(MCTab::Purchasing, EmblemInPlace);
        slide.In = !fromBay;
    }
    else if (_Page == MCTab::MechBay)
    {
        slide.From = from == MCTab::Purchasing ? pane(MCTab::Purchasing, EmblemInPlace) : briefing;
        slide.To = pane(MCTab::MechBay, EmblemShifted);
    }
    else
    {
        slide.From = pane(from, EmblemShifted);
        slide.To = briefing;
        slide.In = false;
    }

    _Slide = slide;
    PlayLogSound(SlideSound);
}

void MCCampaignClassic::PaintSlide(MCPainter& painter, MCPainter& stage)
{
    if (!_Slide.has_value())
    {
        return;
    }

    // Release 12's loop: each frame at the slide's offset as the time stood before it, the slide gone at its end.
    const uint64_t elapsed = NowMs() - _Slide->StartMs;

    if (elapsed >= SlideMs)
    {
        _Slide.reset();
        return;
    }

    // Whole under it: the old picture while the new comes in, else the new one the old goes off.
    const MCSlidePicture& under = _Slide->In ? _Slide->From : _Slide->To;
    const MCSlidePicture& over = _Slide->In ? _Slide->To : _Slide->From;

    // Port-only: past 16:9, to or from BRIEFING, across the larger of the two pages' right parts, PURCHASING's or the
    // 'MECH BAY's drawn larger (from its left to the stage's right edge, under the bar's row), each picture as its page
    // shows it: BRIEFING's (always the one under) on the stage, unscaled, where it is, its left column's own drawing
    // where its right part doesn't reach; the pane's in the right part's element, drawn larger.
    if (_PaneScale > 1.0 && under.Page == MCTab::Briefing)
    {
        const int stageWidth = ScreenWidth + _Extra;
        MCPainter box = stage.Clipped(_PaneLeft, MCClassicTokens::Screen::PaneTop, stageWidth - _PaneLeft, PaneHeight);
        PaintBriefingPicture(box, _PaneLeft, MCClassicTokens::Screen::PaneTop, stageWidth - _PaneLeft, PaneHeight);
        PaintMission(box);
        PaintReady(box, MCDeploy::ReadyUnits());
        const auto offset = static_cast<int>(elapsed * PaneWidth / SlideMs);
        const int shown = _Slide->In ? offset : PaneWidth - offset;

        if (shown > 0)
        {
            MCPainter part =
                painter.Clipped(MCClassicTokens::Screen::PaneLeft, MCClassicTokens::Screen::PaneTop, shown, PaneHeight)
                    .At(_Slide->In ? offset - PaneWidth : -offset, 0);

            // The page's own right part round the slide's box, as the page shows it.
            if (over.Page == MCTab::Purchasing)
            {
                MCPurchaseClassic::PaintPaneLook(part);
            }
            else
            {
                MCMechBayClassic::PaintPaneLook(part);
            }

            PaintSlidePicture(part, over);
        }

        return;
    }

    const auto offset = static_cast<int>(elapsed * SlideWidth / SlideMs);
    MCPainter whole = painter.Clipped(SlideX, SlideY, SlideWidth, SlideHeight);
    PaintSlidePicture(whole, under);

    // The new picture's right part at the slide's left, or the old one's from the offset on.
    const int shown = _Slide->In ? offset : SlideWidth - offset;

    if (shown > 0)
    {
        MCPainter part =
            painter.Clipped(SlideX, SlideY, shown, SlideHeight).At(_Slide->In ? offset - SlideWidth : -offset, 0);
        PaintSlidePicture(part, over);
    }
}

void MCCampaignClassic::PaintSlidePicture(MCPainter& painter, const MCSlidePicture& picture)
{
    if (picture.Page == MCTab::Briefing)
    {
        // On the stage: BRIEFING's right part is 1998's moved right, as the panes' up to 16:9.
        MCPainter stage = painter.At(-_Extra, 0);
        PaintBriefingPicture(stage, SlideX + _Extra, SlideY, SlideWidth, SlideHeight);
        return;
    }

    // Release 12's PaneSlide: the pane over a picture wiped to 0x10.
    painter.Fill(SlideX, SlideY, SlideWidth, SlideHeight, Black);

    if (picture.Page == MCTab::Purchasing)
    {
        _Purchase.PaintPane(painter, picture.EmblemShift);
    }
    else
    {
        _MechBay.PaintPane(painter, picture.EmblemShift);
    }
}

void MCCampaignClassic::PaintBriefingPicture(MCPainter& stage, int x, int y, int width, int height)
{
    // Release 12's BriefingSlide: the page's look over a picture wiped to 0, the box darkened as the page shows it.
    stage.Fill(x, y, width, height, Wiped);
    PaintBriefingLook(stage);

    if (_BoxUnit.lock() != nullptr)
    {
        stage.Shade(BoxLeft + _Extra, BoxTop, BoxWidth, BoxHeight);
    }
}

void MCCampaignClassic::PaintBar(MCPainter& painter) const
{
    // Button 0 is the main menu (exit in a match); the page's own button is pressed in, the one under the mouse lit.
    const int own = static_cast<int>(_Page) + 1;

    for (int button = 0; button < Buttons; ++button)
    {
        const int top = ButtonTop + button * ButtonStep;
        const auto face = [button](int which) { return BarFace(button, which); };

        // On a wide stage, each as much wider as the left column.
        const auto draw = [&painter, top, this](const std::string& source)
        {
            if (const int extra = LeftExtra(); extra > 0)
            {
                painter.PictureWidened(
                    ButtonLeft, top, ButtonWidth, ButtonHeight, source, extra,
                    {.Bottom = ButtonHeight, .SliceLeft = ButtonSliceLeft, .SliceWidth = ButtonSliceWidth});
                return;
            }

            painter.Picture(ButtonLeft, top, ButtonWidth, ButtonHeight, source);
        };

        draw(face(button == own ? OwnFace : PlainFace));

        // Release 12's BRIEFING button blinks while a match's chat has a line unread.
        if (button != own && (_Lit == button || (button == BriefingButton && ChatBlinkLit())))
        {
            draw(face(LitFace));
        }
    }

    // The ticker: wider than its line, release 12 drew none of it (OB-072). On a wide stage, as much wider as the left
    // column.
    const int tickerWidth = TickerWidth + LeftExtra();
    painter.Fill(TickerLeft, TickerTop, tickerWidth, TickerHeight, TickerBack);

    if (MedWhiteFont->Width(_Ticker) <= tickerWidth)
    {
        painter.Text(TickerLeft, TickerTop, *MedWhiteFont, _Ticker, tickerWidth);
    }

    const std::string points = std::to_string(ResourcePoints);
    MCPainter right = painter.At(_Extra, 0);
    right.Fill(PointsLeft, PointsTop, PointsWidth, BackHeight, Black);
    right.Text(PointsRight - MedWhiteFont->Width(points), FiguresTop, *MedWhiteFont, points);
    right.Fill(ClockLeft, PointsTop, ClockWidth, BackHeight, Black);
    right.Text(ClockTextLeft, FiguresTop, *MedWhiteFont, MCPort::StrTime());
    PaintLights(painter);
}

MCPainter MCCampaignClassic::PanePainter(std::vector<MCDrawn>& drawn)
{
    return MCPainter(drawn, -MCClassicTokens::Screen::PaneLeft, -MCClassicTokens::Screen::PaneTop);
}

template <typename T> MCCampaignClassic::MCPagePainted MCCampaignClassic::PaintPage(T& page)
{
    MCPagePainted painted;
    MCPainter lookPainter(painted.Look);
    page.PaintLook(lookPainter);
    MCPainter paneLookPainter = PanePainter(painted.PaneLook);
    page.PaintPaneLook(paneLookPainter);
    MCPainter inventoryPainter(painted.Inventory);
    page.PaintInventory(inventoryPainter);
    MCPainter panePainter = PanePainter(painted.Pane);
    page.PaintPane(panePainter);
    MCPainter iconPainter(painted.Icon);
    page.PaintIcon(iconPainter);
    return painted;
}

template <typename T> void MCCampaignClassic::PaintInventoryPage(MCRmlModel& model, T& page)
{
    page.Frame();
    MCPagePainted painted = PaintPage(page);
    Keep(model, "c_look", _Look, std::move(painted.Look));
    Keep(model, "c_pane", _PaneDrawn, std::move(painted.PaneLook));
    Keep(model, "c_box_fade", _BoxFade, std::string(MCPainter::NoColour));
    Keep(model, "c_mission", _MissionDrawn, {});
    Keep(model, "c_ready", _ReadyDrawn, {});
    Keep(model, "c_movie_shown", _MovieShown, false);
    Keep(model, "c_inventory", _InventoryDrawn, std::move(painted.Inventory));
    Keep(model, "c_store", _StoreDrawn, std::move(painted.Pane));
    Keep(model, "c_icon", _Icon, std::move(painted.Icon));
}

void MCCampaignClassic::ListPagesPictures()
{
    // Each page painted every way it can show (copies), the message box with one button and two, the bar's faces.
    std::vector<MCDrawn> drawn;
    MCPainter painter(drawn);
    _Purchase.PaintAll(painter);
    _MechBay.PaintAll(painter);

    for (const bool twoButton : {false, true})
    {
        PaintMessage(painter, MCMessage{.Pieces = 1, .TwoButton = twoButton});
    }

    // The bar's buttons' faces, each as the mouse lights it or its page presses it in.
    std::vector<std::string> pictures;

    for (int button = 0; button < Buttons; ++button)
    {
        for (size_t face = 0; face < FaceLetters.size(); ++face)
        {
            pictures.push_back(BarFace(button, static_cast<int>(face)));
        }
    }

    for (MCDrawn& thing : drawn)
    {
        if (thing.Kind == MCPainter::PictureKind)
        {
            pictures.push_back(std::move(thing.Source));
        }
    }

    std::ranges::sort(pictures);
    const auto [end, last] = std::ranges::unique(pictures);
    pictures.erase(end, last);

    if (pictures != _PagesPictures)
    {
        _PagesPictures = std::move(pictures);
        _Screen.ReadLaterPictures();
    }
}

void MCCampaignClassic::GrowLists()
{
    if (!_Model.has_value())
    {
        return;
    }

    // Each page (a copy) on each tab, its lists' lengths; a slide's, the two pictures it shows at once at most.
    size_t inventory = 0;
    size_t pane = 0;
    size_t store = 0;
    std::array<size_t, 3> slides{};
    const auto measure = [&](auto page, size_t slide)
    {
        for (size_t tab = 0; tab < MCClassicInventory::Tabs; ++tab)
        {
            page.ShowAsOn(static_cast<MCClassicInventory::MCTab>(tab));
            const MCPagePainted painted = PaintPage(page);
            inventory = std::max(inventory, painted.Inventory.size());
            pane = std::max(pane, painted.PaneLook.size());
            store = std::max(store, painted.Pane.size());
            slides[slide] = std::max(slides[slide], painted.PaneLook.size() + painted.Pane.size());
        }
    };

    measure(_Purchase, 0);
    measure(_MechBay, 1);
    std::vector<MCDrawn> briefing;
    MCPainter briefingPainter = PanePainter(briefing);
    PaintSlidePicture(briefingPainter, MCSlidePicture{});
    slides[2] = briefing.size();
    std::ranges::sort(slides);

    const auto grow = [this](const char* name, std::vector<MCDrawn>& list, size_t length)
    {
        std::vector<MCDrawn> now = list;
        MCPainter::PadTo(now, length);
        Keep(_Model->get(), name, list, std::move(now));
    };

    grow("c_inventory", _InventoryDrawn, inventory);
    grow("c_pane", _PaneDrawn, pane);
    grow("c_store", _StoreDrawn, store);
    grow("c_slide", _SlideDrawn, slides[1] + slides[2]);
}

void MCCampaignClassic::PaintMessage(MCPainter& painter, const MCMessage& message) const
{
    // Release 12's DrawFrame over its port's black, its text, its OK over black (MCLogDialogButton's face).
    const int height = MessageTopHeight + message.Pieces * MessageMiddleHeight + MessageBottomHeight;
    MCPainter box = painter.At(MessageCentreX + _Extra / 2 - MessageWidth / 2, MessageCentreY - height / 2);
    box.Fill(0, 0, MessageWidth, height, MessageWipe);
    box.Picture(0, 0, MessageWidth, MessageTopHeight, MessageTopArt);
    int pieceY = MessageTopHeight;

    for (int piece = 0; piece < message.Pieces; ++piece)
    {
        box.Picture(0, pieceY, MessageWidth, MessageMiddleHeight, MessageMiddleArt);
        pieceY += MessageMiddleHeight;
    }

    box.Picture(0, pieceY, MessageWidth, MessageBottomHeight, MessageBottomArt);

    for (const MCMessageLine& line : message.Lines)
    {
        box.Text(line.X, line.Y, *MedBlueFont, line.Text);
    }

    // OK alone at CANCEL's place, or both (release 12's SetTwoButton).
    const auto button = [&box, height](int left, std::string_view art)
    {
        box.Fill(left, height - MessageOkUp, MessageOkWidth, MessageOkHeight, Black);
        box.Picture(left, height - MessageOkUp, MessageOkWidth, MessageOkHeight, art);
    };

    if (message.TwoButton)
    {
        button(RefitOkLeft, MessageOkArt);
        button(MessageOkLeft, MessageCancelArt);
        return;
    }

    button(MessageOkLeft, MessageOkArt);
}

void MCCampaignClassic::Show(MCRmlModel& model)
{
    _Locked = MCDeploy::Locked();

    // Port-only: every page fills a window wider than 4:3, its left column as much wider, the rest moved right.
    const Rml::Vector2i window = _Screen.Layer().Context().GetDimensions();
    _Extra = MCRmlClassic::FillingWidth(window.x, window.y) - ScreenWidth;
    Keep(model, "c_stage_width", _StageWidth, ScreenWidth + _Extra);
    PlacePane();
    Keep(model, "c_pane_transform", _PaneTransform,
         std::format("translate({}px, 0px) scale({})", _PaneLeft - MCClassicTokens::Screen::PaneLeft, _PaneScale));
    Keep(model, "c_pane_height", _PaneHeightShown, std::format("{}px", PaneHeight / _PaneScale));
    Keep(model, "c_box_fade_left", _BoxFadeLeft, BoxLeft + _Extra);
    const MCRmlClassic::MCView operation = OperationView();
    Keep(model, "c_video_left", _VideoLeft, operation.X);
    Keep(model, "c_video_top", _VideoTop, operation.Y);
    Keep(model, "c_video_width", _VideoWidth, operation.Width);

    if (_Page == MCTab::Briefing && _WrappedExtra != _Extra)
    {
        WrapMission();
    }

    Keep(model, "c_page", _PageModel, static_cast<int>(_Page));
    _Lights = MultiPlayer() != nullptr && GlobalLog() != nullptr ? MCClassicMatch::Lights(GlobalLog()->Room.Players())
                                                                 : std::vector<MCClassicMatch::MCLight>();
    FollowChat(model);

    if (_Page == MCTab::Purchasing)
    {
        PaintInventoryPage(model, _Purchase);
    }
    else if (_Page == MCTab::MechBay)
    {
        PaintInventoryPage(model, _MechBay);
    }
    else
    {
        Keep(model, "c_inventory", _InventoryDrawn, {});
        Keep(model, "c_pane", _PaneDrawn, {});
        Keep(model, "c_store", _StoreDrawn, {});
        BriefingFrame();
        PaintBriefing(model);
    }

    std::vector<MCDrawn> bar;
    MCPainter painter(bar);
    PaintBar(painter);
    Keep(model, "c_bar", _Bar, std::move(bar));
    std::vector<MCDrawn> slide;
    MCPainter slidePainter = PanePainter(slide);
    std::vector<MCDrawn> slideStage;
    MCPainter slideStagePainter(slideStage);
    PaintSlide(slidePainter, slideStagePainter);
    Keep(model, "c_slide_stage", _SlideStageDrawn, std::move(slideStage));
    Keep(model, "c_slide", _SlideDrawn, std::move(slide));

    // The dialogs over it all: PURCHASING's, then the message box (release 12's depth 100).
    std::vector<MCDrawn> dialog;
    MCPainter dialogPainter(dialog);

    if (_Page == MCTab::Purchasing)
    {
        _Purchase.PaintDialog(dialogPainter);
    }

    if (_Message.has_value())
    {
        PaintMessage(dialogPainter, *_Message);
    }

    Keep(model, "c_dialog", _DialogDrawn, std::move(dialog));
}
