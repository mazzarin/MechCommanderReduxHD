#include "stdafx.h"
#include "logistics/MCCampaignClassic.h"
#include "MCPort.h"
#include "gui/MCFontGlyphs.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "logistics/MCChatView.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCOperationVideo.h"
#include "logistics/MCRemovable.h"
#include "logistics/MCSmuti.h"
#include "logistics/MCStore.h"
#include "logistics/MCTradeTable.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCGameStrings.h"
#include "main/MCLogMech.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "network/MCMultiPlayer.h"
#include "network/MCRemove.h"
#include "network/MCRoomEnd.h"
#include "sprite/MCHdArt.h"
#include "ui/MCRmlArt.h"
#include "sound/MCSoundSystem.h"
#include "ui/MCRmlClassic.h"
#include "main/MCGameContext.h"
#include "ui/MCRmlGameFonts.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlModel.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <map>
#include <type_traits>

namespace
{
    using namespace MCClassicTokens::Colour;
    using namespace MCClassicTokens::Screen;
    using namespace MCClassicTokens::Scroll;
    using namespace MCClassicTokens::Tile;
    using namespace MCClassicTokens::Rating;
    using namespace MCClassicTokens::Blink;

    using namespace MCClassicTokens::Campaign;

    static_assert(LabelTops.size() == MCDeploy::Groups && MarkLines.size() == MCDeploy::Groups);

    using MCTab = MCCampaignScreen::MCTab;

    /// <summary>The bar's buttons' faces: plain, lit, its page's own.</summary>
    constexpr std::array<std::string_view, 3> FaceLetters = {"n", "h", "g"};
    constexpr int PlainFace = 0;
    constexpr int LitFace = 1;
    constexpr int OwnFace = 2;

    /// <summary>
    /// The bar's button <paramref name="button"/>'s face <paramref name="which"/> (plain, lit, its page's own): button 0
    /// the main menu's, or in a match the exit's.
    /// </summary>
    std::string BarFace(int button, int which)
    {
        if (button == TradeButton)
        {
            return BarFace(TradeFace, which);
        }

        const std::string_view letter = FaceLetters[static_cast<size_t>(which)];
        return button == 0 && MultiPlayer() != nullptr ? std::format("art:b{}_exit", letter)
                                                       : std::format("art:logart/lscb{}{:02}", letter, button);
    }

    constexpr uint32_t TickerHelp = 0x1d;
    constexpr std::array<uint32_t, Buttons> ButtonHelp = {0x286, 0x1e, 0x41, 0x42};
    /// <summary>
    /// Port-only: TRADE's button: the 'MECH BAY's, its word covered; its lamp's colour of its own as each of 1998's has
    /// (tools/upscale/trade_lamp.py), lit under the mouse and on its page; its word, 1998's white over black.
    /// </summary>
    constexpr MCClassicParts::MCPlate TradePlate{.Width = ButtonWidth,
                                                 .Height = ButtonHeight,
                                                 .LeftEnd = 22,
                                                 .RightEnd = 7,
                                                 .SliceLeft = ButtonSliceLeft,
                                                 .SliceWidth = ButtonSliceWidth};
    constexpr std::array<std::string_view, 3> TradeLampArt = {"", "art/trade_lamp_lit.png", "art/trade_lamp.png"};
    /// <summary>What a picture of the app's is named by from the page's document's folder.</summary>
    constexpr std::string_view FromDocument = "../";
    constexpr int TradeLampSize = 18;
    constexpr MCClassicLetters::MCFace TradeWordFace{.Weight = 700, .Capitals = 11.1, .Width = 0.88, .Lean = 0.19};
    constexpr std::string_view TradeWord = "TRADE";
    constexpr double TradeWordLeft = 24.2;
    constexpr double TradeWordTop = 4.2;
    constexpr std::string_view TradeWordInk = "#eeeeee";
    constexpr std::string_view TradeWordShade = "#000000";
    constexpr double TradeWordShadeBy = 0.9;
    /// <summary>The red line's words for an offer: its maker's name, or without it where there's no room.</summary>
    constexpr std::string_view OfferLine = "{} offers you a trade.";
    constexpr std::string_view OfferWord = "A trade is offered.";
    constexpr uint32_t PointsHelp = 0x1f;
    constexpr int StringBuffer = 0xfe;
    using MCMenuSounds::BeginRefusedBetty;
    using MCMenuSounds::BeginSound;
    using MCMenuSounds::IncomingBetty;
    using MCMenuSounds::PickedUpSound;
    using MCMenuSounds::PlacedSound;
    using MCMenuSounds::RefusedSound;
    using MCMenuSounds::TabSound;
    using MCMenuSounds::TooHeavyBetty;
    constexpr uint32_t TooHeavyString = 0x4c;

    /// <summary>BRIEFING's pictures (release 12's MCBriefingScreen).</summary>
    constexpr std::string_view Background = MCClassicTokens::Campaign::Picture;
    constexpr std::string_view LabelFormat = "art:logart/lsbdf0{}";
    constexpr std::string_view PanelArt = "art:logart/lsbdf07";
    constexpr std::string_view RampArt = "art:logart/lsbdf05";
    constexpr std::string_view LaunchPressedArt = "art:logart/lsbdf01";
    constexpr std::string_view LaunchReadyArt = "art:logart/lsbdf00";
    constexpr std::string_view LaunchOffArt = "art:logart/lsbdf00a";
    constexpr std::string_view OperationTabArt = "art:logart/lsbdw00";
    constexpr std::string_view MissionTabArt = "art:logart/lsbdw01";
    constexpr std::string_view OperationArt = "art:logart/lsb_op0";
    constexpr std::string_view OperationPictureFormat = "art:logart/lsb_op{}";
    constexpr std::string_view OperationEndArt = "art:logart/lsb_op6";
    constexpr std::string_view MovieSource = "live:classic-video";

    /// <summary>A match's tab art: the chat's (its upper tab) in front, or the mission's (release 12's).</summary>
    constexpr std::string_view ChatTabArt = "art:logart/lsbdw02";
    constexpr std::string_view ChatMissionTabArt = "art:logart/lsbdw03";
    /// <summary>The chat's tab lit while a line waits unread, over the mission's tab art (release 12's ChatBlinkPort).</summary>
    constexpr std::string_view ChatBlinkArt = "art:logart/lsbdw08";
    /// <summary>The bar's BRIEFING button, lit while the chat's tab blinks (on PURCHASING and the 'MECH BAY).</summary>
    constexpr int BriefingButton = 1;

    /// <summary>The match's chat window's frame along its bottom.</summary>

    constexpr std::string_view CoveredArt = "art:logart/lsbdf06";

    /// <summary>BRIEFING's help (release 12's ShowHoverHelp, HandleClick).</summary>
    constexpr uint32_t EmptySlotHelp = 0x20;
    constexpr uint32_t FilledSlotHelp = 0x21;
    constexpr uint32_t LaunchHelp = 0x22;
    constexpr uint32_t BoxHelp = 0x23;
    constexpr uint32_t ReadyHelp = 0x24;
    constexpr uint32_t ReplayHelp = 0x26;
    constexpr uint32_t OperationHelp = 0x27;
    constexpr uint32_t MissionHelp = 0x28;

    /// <summary>The mouse's events as the document reports them.</summary>
    /// <summary>Port-only: the numbers <see cref="MCCampaignClassic::ListAt"/> keeps for each page's lists.</summary>
    constexpr int ListsAPage = 1000;
    using MCClassicParts::LeftButton;
    using MCClassicParts::MouseMove;
    using MCClassicParts::MousePress;
    using MCClassicParts::MouseRelease;
    using MCClassicParts::MouseWheel;
    using MCClassicParts::NowMs;
    using MCClassicParts::RightButton;

    /// <summary>Release 12's message box (MCReusableDialog): its pieces' art and the OK's sound.</summary>
    constexpr std::string_view MessageTopArt = "art:dbox_top";
    constexpr std::string_view MessageMiddleArt = "art:dbox_middle";
    constexpr std::string_view MessageBottomArt = "art:dbox_bottom";
    constexpr std::string_view MessageOkArt = "art:bh_okay";
    constexpr uint32_t MessageOkSound = PlacedSound;
    /// <summary>The refit question (release 12's MCRefitDialog): its CANCEL, its words (string 0x54, then 0x62).</summary>
    constexpr std::string_view MessageCancelArt = "art:bh_cancl";
    constexpr uint32_t RefitQuestionString = 0x54;
    constexpr uint32_t RefitLastString = 0x62;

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

    /// <summary>
    /// A match's chat history pane on the stage (its column included), on a stage <paramref name="extra"/> wider, its top
    /// <paramref name="down"/> rows lower.
    /// </summary>
    MCZone ChatPaneZone(int extra, int down)
    {
        constexpr int left = ChatLeft + ChatInset;
        constexpr int top = ChatTop + ChatInset;
        return MCZone{left, top + down, left + ChatPaneWidth + extra - 1, top + ChatPaneHeight - 1};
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
        // Drawn as it shows, as every list of a page left alone is: its padding and styles, hundreds of strings a list
        // each frame, aren't made again.
        if (!MCPainter::Finish(now, value))
        {
            return;
        }

        ++_ListsMade;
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
    model.Value("c_switch_ink", _SwitchInk);
    model.Value("c_pane_transform", _PaneTransform);
    model.Value("c_pane_height", _PaneHeightShown);
    MCPainter::Bind(model, "c_pane", _PaneDrawn);
    MCPainter::Bind(model, "c_bar", _Bar);
    MCClassicLetters::Bind(model, "c_bar_words", _BarWords);
    MCPainter::Bind(model, "c_mission", _MissionDrawn);
    MCPainter::Bind(model, "c_ready", _ReadyDrawn);
    MCPainter::Bind(model, "c_inventory", _InventoryDrawn);
    MCPainter::Bind(model, "c_store", _StoreDrawn);
    MCClassicLetters::Bind(model, "c_pane_words", _PaneWords);
    model.Value("c_movie_shown", _MovieShown);
    model.Value("c_movie_height", _MovieHeight);
    MCPainter::Bind(model, "c_icon", _Icon);
    MCPainter::Bind(model, "c_slide_stage", _SlideStageDrawn);
    MCPainter::Bind(model, "c_slide", _SlideDrawn);
    MCPainter::Bind(model, "c_slide_over", _SlideOverDrawn);
    MCClassicLetters::Bind(model, "c_slide_words", _SlideWords);
    model.Value("c_slide_box", _SlideBox);
    model.Value("c_slide_shift", _SlideShift);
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
    _Trades = MCTradeTable::Here();
    FollowTrades();
    ShowPage(tab);
    GrowLists();
    _IsSetUp = true;
}

void MCCampaignClassic::WrapMission()
{
    // The mission's text formatted as release 12's MissionTextPort did: its height (at least 0xbf), then its runs; on a
    // wide stage, as wide as the pane now is.
    _WrappedExtra = _Extra;
    MCSmuti& formatter = GuiSystem().TextFormatter;
    const std::string text = _Mission.empty() ? std::string() : MCSmuti::ReadFile(_Mission);
    const int width = MissionTextWidth + _Extra;
    // Wider than 1998's, the bullets and objectives fill the pane: the texts break them by hand at 1998's width.
    formatter.JoinsItems = _Extra > 0;
    _MissionHeight = std::max(formatter.Process(text, std::nullopt, width, 0), MissionLeast);
    _MissionRuns.clear();
    formatter.Runs = _MissionRuns;
    formatter.Process(text, std::nullopt, width, 0);
    formatter.Runs.reset();
    formatter.JoinsItems = false;
    _MissionScroll.Show(_MissionHeight + MissionBottom, false);
}

void MCCampaignClassic::ShowPage(MCTab tab)
{
    if (_Page == MCTab::Briefing && tab != MCTab::Briefing)
    {
        StopMovie();
        // Port-only: what's in hand goes back as BRIEFING is left (the page changing by itself, once its pictures are
        // in): put back as BRIEFING returned, it had left the force by then, and went into the drop without it.
        PutCarryBack();
    }

    if (_Page == MCTab::Purchasing)
    {
        _Purchase.OnHide();
    }
    else if (_Page == MCTab::MechBay)
    {
        _MechBay.OnHide();
    }
    else if (_Page == MCTab::Trade)
    {
        _TradePage.OnHide();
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
    else if (tab == MCTab::Trade)
    {
        _TradePage.SetUp();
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
    _TradePage.OnHide();
    _Message.reset();
    PutCarryBack();
    LetGoColumns();
}

bool MCCampaignClassic::SetUpOnce() const
{
    return _IsSetUp && GlobalLog() != nullptr && GlobalLog()->BriefingTextPath == _Mission;
}

bool MCCampaignClassic::Holds() const
{
    return _Carry.has_value() || _Message.has_value() || _Slide.has_value() || _Purchase.Holds() || _MechBay.Holds() ||
           _TradePage.Holds();
}

void MCCampaignClassic::Leave()
{
    OnHide();
    _Model.reset();
    // The mouse is over nothing here as it comes back.
    ShowHelp(std::nullopt);
}

MCClassicInventory::MCTab MCCampaignClassic::KindShown() const
{
    return _Page == MCTab::MechBay ? _MechBay.ShownTab()
           : _Page == MCTab::Trade ? _TradePage.ShownTab()
                                   : _Purchase.StoreTab();
}

void MCCampaignClassic::Resume(MCTab tab)
{
    // (A page set up afresh empties the box.)
    const MCPlanningActions::MCOpenUnit boxed = Open().Unit;
    const auto kind = static_cast<MCClassicInventory::MCTab>(Open().Kind);
    const std::optional<MCClassicInventory::MCTab> turned = kind != KindShown() ? std::optional(kind) : std::nullopt;
    // (PURCHASING set up afresh shows each 'Mech's first variant on sale: the one picked in the other look stays picked.)
    const std::map<std::string, int32_t> variants = MCStore::ShownVariants();

    if (!SetUpOnce())
    {
        SetUp(tab);
    }
    else if (tab != _Page)
    {
        ShowPage(tab);
    }
    else if (tab == MCTab::Purchasing)
    {
        _Purchase.Resume(turned);
    }
    else if (tab == MCTab::MechBay)
    {
        _MechBay.Resume(turned);
    }
    else if (tab == MCTab::Trade)
    {
        _TradePage.Resume(turned);
    }
    else
    {
        MCDeploy::CountTons();
    }

    _Purchase.ShowVariants(variants);
    ShowBox(boxed.Get());
    ListPagesPictures();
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
        static_cast<void>(MCDeploy::PutDown(*part, _Carry->FromSlot));
    }

    _Carry.reset();
}

bool MCCampaignClassic::Back()
{
    // OB-074 (fixed): Escape is a yes-or-no question's CANCEL, as the remade screens' is (at the refit question it was
    // OK, which took the damaged parts off); it closes a message with one button.
    if (_Message.has_value())
    {
        CloseMessage(!_Message->TwoButton);
        return true;
    }

    // (What's in hand is put back where it was picked up, as on the remade pages: it left the campaign with it.)
    if ((_Page == MCTab::Purchasing && _Purchase.Back()) || (_Page == MCTab::MechBay && _MechBay.Back()) ||
        (_Page == MCTab::Trade && _TradePage.Back()))
    {
        return true;
    }

    if (_Carry.has_value())
    {
        PutCarryBack();
        PlayLogSound(PlacedSound);
        return true;
    }

    if (_Page == MCTab::Briefing && _Video != nullptr)
    {
        StopMovie();
        return true;
    }

    return false;
}

MCPlanningActions::MCOpen& MCCampaignClassic::Open() const
{
    return _Screen.Open();
}

std::shared_ptr<MCLogPart> MCCampaignClassic::BoxUnit() const
{
    return Open().Unit.Get();
}

std::string MCCampaignClassic::MessageWords() const
{
    std::string words;

    if (_Message.has_value())
    {
        for (const MCMessageLine& line : _Message->Lines)
        {
            words += words.empty() ? line.Text : " " + line.Text;
        }
    }

    return words;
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

    return _Page == MCTab::Purchasing && _Purchase.Accept();
}

void MCCampaignClassic::ShowInventory(MCClassicInventory::MCTab tab)
{
    if (_Page == MCTab::MechBay)
    {
        _MechBay.ShowInventory(tab);
        return;
    }

    if (_Page == MCTab::Trade)
    {
        _TradePage.ShowInventory(tab);
        return;
    }

    _Purchase.ShowInventory(tab);
}

void MCCampaignClassic::ShowMessage(std::string text)
{
    // (Its OK takes the mouse's release.)
    _TradePage.LetGoArrow();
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
    _TickerPlayer = 0;
}

void MCCampaignClassic::ShowHelpLine(std::string_view words)
{
    _Ticker = words;
    _TickerPlayer = 0;
}

std::string MCCampaignClassic::TickerLine() const
{
    const auto fits = [width = TickerWidth + LeftExtra()](const std::string& line)
    { return MCRmlGameFonts::WidthShown(*MedWhiteFont, line) <= width; };

    // Port-only (Redux HD): this game's own link to the match gone, with its host's name if there's room for it.
    for (const bool named : {true, false})
    {
        if (std::string line = MCFontGlyphs::TextOf(MCRoomEnd::ReconnectingLine(named)); !line.empty() && fits(line))
        {
            return line;
        }
    }

    // Port-only (Redux HD): co-op's trades: an offer to this player, till it's the one TRADE has open.
    if (const std::optional<std::string> maker = MCTradeTable::OfferedBy();
        maker.has_value() && !(_Page == MCTab::Trade && Open().Trade.Stage() == MCTradeTable::MCStage::Offered))
    {
        for (const std::string& line : {std::format(OfferLine, MCFontGlyphs::TextOf(*maker)), std::string(OfferWord)})
        {
            if (fits(line))
            {
                return line;
            }
        }
    }

    // Port-only (Redux HD): a player's name with what their light's right-click does, while it does it (not once they
    // have left), if there's room for both.
    if (std::string removes = std::format("{} {}", MCRemovable::TickerHelp, _Ticker);
        MCRemove::Can(_TickerPlayer) && fits(removes))
    {
        return removes;
    }

    // Wider than its line, release 12 drew none of it (OB-072).
    return fits(_Ticker) ? _Ticker : std::string();
}

std::optional<MCRoomModel::MCPlayer> MCCampaignClassic::PlayerAt(int x, int y) const
{
    const int light = MCClassicMatch::LightAt(x - MCClassicTokens::Lights::LightsLeft - LeftExtra(), _Lights.size());
    const std::vector<MCRoomModel::MCPlayer> players =
        GlobalLog() != nullptr ? GlobalLog()->Room.Players() : std::vector<MCRoomModel::MCPlayer>();
    const bool on =
        light > 0 && static_cast<size_t>(light) <= players.size() && y >= 0 && y < MCClassicTokens::Lights::LightHeight;
    return on ? std::optional(players[static_cast<size_t>(light) - 1]) : std::nullopt;
}

bool MCCampaignClassic::BarHover(int x, int y)
{
    // Release 12's screens put every button's light off first (DrawScreenButtons), then lit the one under the mouse.
    _Lit.reset();
    _TickerPlayer = 0;

    // A match's light names its player on the ticker, which keeps it (release 12's MCMPPlayerLightsView).
    if (const std::optional<MCRoomModel::MCPlayer> player = PlayerAt(x, y); player.has_value())
    {
        // The session's UTF-8 in the fonts' bytes, as the painter's words are.
        _Ticker = MCFontGlyphs::TextOf(player->Name);
        _TickerPlayer = player->Id;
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

    for (int button = 0; button < BarButtons(); ++button)
    {
        if (!Widened(ButtonHover[static_cast<size_t>(button)], leftExtra).Holds(x, y))
        {
            continue;
        }

        if (button == TradeButton)
        {
            _Ticker = TradeHelp;
        }
        else
        {
            ShowHelp(ButtonHelp[static_cast<size_t>(button)]);
        }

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

    if (Moved(MCClassicTokens::StyleSwitch::Zone, _Extra).Holds(x, y))
    {
        _Ticker = MCClassicTokens::StyleSwitch::Help;
        return true;
    }

    return false;
}

bool MCCampaignClassic::BarClick(int x, int y)
{
    const int own = static_cast<int>(_Page) + 1;

    for (int button = 0; button < BarButtons(); ++button)
    {
        if (button == own || !Widened(ButtonClick[static_cast<size_t>(button)], LeftExtra()).Holds(x, y))
        {
            continue;
        }

        if (button == 0)
        {
            StopMovie();
            PlayLogSound(TabSound);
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

    // Port-only (Redux HD): the host's REMOVE on a player's light, on every page, before the page takes the mouse. Only
    // on the player the ticker names: as one before them leaves, another's light comes under a pointer that hasn't moved.
    if (const std::optional<MCRoomModel::MCPlayer> player = PlayerAt(stageX, stageY);
        kind == MousePress && button == RightButton && player.has_value())
    {
        if (player->Id != _TickerPlayer)
        {
            BarHover(stageX, stageY);
            return;
        }

        if (_Screen.PressRemove(player->Id))
        {
            return;
        }
    }

    if (_Page == MCTab::MechBay)
    {
        const auto [x, y] = PagePoint(stageX, stageY, _MechBay.HoldsPane());
        _MechBay.Mouse(kind, x, y, button);
        return;
    }

    if (_Page == MCTab::Trade)
    {
        const auto [x, y] = PagePoint(stageX, stageY, _TradePage.HoldsPane());
        _TradePage.Mouse(kind, x, y, button);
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

    if ((kind == MouseMove || kind == MousePress) && !BarHover(stageX, stageY))
    {
        ShowHelp(std::nullopt);
    }

    if (kind == MousePress && button == LeftButton)
    {
        BarClick(stageX, stageY);
    }
}

std::optional<MCRmlScreen::MCDrawnList> MCCampaignClassic::ListAt(Rml::Vector2i point)
{
    // What's held, and what stands over the page, keeps the mouse.
    if (Holds())
    {
        return std::nullopt;
    }

    const Rml::Vector2i window = _Screen.Layer().Context().GetDimensions();
    const auto [stageX, stageY] = MCRmlClassic::StagePoint(window.x, window.y, point.x, point.y, ScreenWidth + _Extra);
    const auto [x, y] = PagePoint(stageX, stageY, false);
    std::optional<MCRmlScreen::MCDrawnList> list;

    if (_Page == MCTab::MechBay)
    {
        list = _MechBay.ListAt(x, y);
    }
    else if (_Page == MCTab::Purchasing)
    {
        list = _Purchase.ListAt(x, y);
    }
    else if (_Page == MCTab::Trade)
    {
        list = _TradePage.ListAt(x, y);
    }
    else if (const MCPane pane = PaneAt(stageX, stageY);
             _Page == MCTab::Briefing && pane != MCPane::None && ScrollOf(pane).Scrolls())
    {
        list = {.Which = static_cast<int>(pane), .OnColumn = OnColumn(pane, stageX, stageY)};
    }

    if (list.has_value())
    {
        list->Which += static_cast<int>(_Page) * ListsAPage;
        const MCClassicParts::MCScroll& scroll = ListScroll(list->Which);
        list->Offset = scroll.Offset();
        list->Length = scroll.ContentHeight();
    }

    return list;
}

int MCCampaignClassic::ListOffset(int which)
{
    return ListScroll(which).Offset();
}

MCClassicParts::MCScroll& MCCampaignClassic::ListScroll(int which)
{
    const int list = which % ListsAPage;
    return _Page == MCTab::MechBay      ? _MechBay.ScrollOf(list)
           : _Page == MCTab::Purchasing ? _Purchase.ScrollOf(list)
           : _Page == MCTab::Trade      ? _TradePage.ScrollOf(list)
                                        : ScrollOf(static_cast<MCPane>(list));
}

void MCCampaignClassic::LetGoLists(int first)
{
    const int page = static_cast<int>(_Page) * ListsAPage;
    _Screen.Layer().LetGoLists(page + first, page + ListsAPage);
}

bool MCCampaignClassic::ScrollList(int which, float pixels)
{
    if (which / ListsAPage != static_cast<int>(_Page) || Holds())
    {
        return false;
    }

    const int list = which % ListsAPage;
    const float rows =
        pixels / MCRmlClassic::PixelsAStagePixel(_Screen.Layer().Context().GetDimensions(), ScreenWidth + _Extra);
    // PURCHASING's, the 'MECH BAY's and TRADE's right part is drawn larger than the stage past 16:9.
    const float paneRows = rows / static_cast<float>(PaneScale());

    if (_Page == MCTab::MechBay)
    {
        return _MechBay.ScrollOf(list).Move(MCMechBayClassic::OnTheRight(list) ? paneRows : rows);
    }

    if (_Page == MCTab::Purchasing)
    {
        return _Purchase.ScrollOf(list).Move(MCPurchaseClassic::OnTheRight(list) ? paneRows : rows);
    }

    if (_Page == MCTab::Trade)
    {
        return _TradePage.ScrollOf(list).Move(MCTradeClassic::OnTheRight(list) ? paneRows : rows);
    }

    const auto pane = static_cast<MCPane>(list);
    return Shows(pane) && ScrollOf(pane).Move(rows);
}

void MCCampaignClassic::FollowTrades()
{
    const bool traded = std::exchange(_Trades, MCTradeTable::OnScreen(_Trades));

    // (The chat's newest lines stay in sight as its pane grows shorter.)
    if (traded != _Trades)
    {
        _ChatFrom.reset();
    }

    _MissionScroll.SetPaneHeight(MissionHeight - RowsDown());
    _ChatScroll.SetPaneHeight(ChatPaneHeight - RowsDown());
}

int MCCampaignClassic::TabRow(int y) const
{
    return TabTop + MCClassicParts::UnfoldedRow(y - TabTop - RowsDown(), Folded(TabFolds));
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

MCRmlClassic::MCPanePlace MCCampaignClassic::PaneFor(MCTab page) const
{
    return page == MCTab::Trade ? MCRmlClassic::PaneOf(ScreenWidth + _Extra, MCClassicTokens::Trade::MostPaneScale)
                                : MCRmlClassic::PaneOf(ScreenWidth + _Extra);
}

void MCCampaignClassic::PlacePane()
{
    // (Going to BRIEFING, the right part is the page's that slides off.)
    const MCTab page = _Page == MCTab::Briefing && _Slide.has_value() ? _Slide->From.Page : _Page;
    const MCRmlClassic::MCPanePlace pane = PaneFor(page);
    _PaneLeft = pane.Left;
    _PaneScale = pane.Scale;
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
    Open().Unit = {};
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
    if (part == _BoxListed.lock() && part == BoxUnit())
    {
        return;
    }

    Open().Unit = part;
    _BoxListed = part;
    _BoxLines = -1;
    _BoxScroll = MCClassicParts::MCScroll(BoxListHeight);
}

std::optional<size_t> MCCampaignClassic::SlotAt(int x, int y)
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

    if (const MCDeploy::MCRefusal refusal = MCDeploy::PickUp(*part, slot); refusal != MCDeploy::MCRefusal::None)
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

    // A right-button drop from READY AREA goes to a free slot, of the group whose key (1, 2 or 3) is held; a left-button
    // drop to the slot under the mouse, whatever was there going back to READY AREA. Nowhere to go: back to READY AREA.
    const MCDeploy::MCRefusal placed =
        carry.Right && !carry.FromSlot.has_value()
            ? MCDeploy::Send(*part, MCDeploy::HeldGroup())
            : MCDeploy::PutDown(*part, carry.Right ? std::nullopt : SlotAt(x - _Extra, y));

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

    // A refusal's sound when dropped off READY AREA.
    const bool overPane =
        x > ReadyLeft && x < ReadyLeft + ReadyWidth + _Extra && y > ReadyTop && y < ReadyTop + ReadyHeight;
    PlayLogSound(!carry.FromSlot.has_value() && !overPane ? RefusedSound : PlacedSound);
}

void MCCampaignClassic::Launch()
{
    _LaunchPressed = _LaunchPressed || (!MCDeploy::Locked() && MCDeploy::CanBegin());

    switch (MCDeploy::Begin())
    {
        case MCDeploy::MCBegin::Ready:
        {
            if (MultiPlayer() == nullptr)
            {
                PlayLogSound(BeginSound);
            }

            break;
        }
        case MCDeploy::MCBegin::Refused:
        {
            if (const std::shared_ptr<MCSoundSystem> sound = SoundSystem(); sound != nullptr)
            {
                sound->PlayBettySample(BeginRefusedBetty);
            }

            break;
        }
        case MCDeploy::MCBegin::TooManyUnits:
        {
            PlayLogSound(RefusedSound);
            ShowMessage(MCDeploy::TooManyUnitsText());
            break;
        }
        case MCDeploy::MCBegin::PickedAgain:
        {
            // Port-only (Redux HD): the button comes up again.
            PlayLogSound(TabSound);
            break;
        }
        case MCDeploy::MCBegin::Held:
            break;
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

    // A slot the player can fill.
    if (const std::optional<size_t> slot = SlotsZone.Holds(x, y) ? SlotAt(x, y) : std::nullopt; slot.has_value())
    {
        ShowHelp(MCDeploy::SlotUnit(*slot) != nullptr ? FilledSlotHelp : EmptySlotHelp);
        return;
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
    else if (UpperTabHover.Holds(x, TabRow(y)))
    {
        ShowHelp(_OperationTab ? ReplayHelp : OperationHelp);
    }
    else if (LowerTabHover.Holds(x, TabRow(y)))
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
        _Screen.ChooseWhoReads(!_Screen.ToTeam());
        return;
    }

    if (ChatOpen() && ChatBoxZone(_Extra).Holds(x, y))
    {
        FocusChatBox();
        return;
    }

    x -= _Extra;

    if (UpperTabClick.Holds(x, TabRow(y)))
    {
        // OB-191 (fixed in release 12): the tab restarts the video.
        PlayLogSound(TabSound);
        StopMovie();
        _PlayMovie = false;
        SetUpOperation();
    }
    else if (LowerTabClick.Holds(x, TabRow(y)))
    {
        PlayLogSound(TabSound);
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

MCClassicParts::MCScroll& MCCampaignClassic::ScrollOf(MCPane pane)
{
    switch (pane)
    {
        case MCPane::Mission:
            return _MissionScroll;
        case MCPane::Ready:
            return _ReadyScroll;
        case MCPane::Chat:
            return _ChatScroll;
        case MCPane::Box:
        case MCPane::None:
            break;
    }

    return _BoxScroll;
}

MCZone MCCampaignClassic::ZoneOf(MCPane pane) const
{
    switch (pane)
    {
        case MCPane::Mission:
            return {MissionLeft, MissionTop + RowsDown(), MissionLeft + MissionWidth + _Extra - 1,
                    MissionTop + MissionHeight - 1};
        case MCPane::Ready:
            return {ReadyLeft, ReadyTop, ReadyLeft + ReadyWidth + _Extra - 1, ReadyTop + ReadyHeight - 1};
        case MCPane::Chat:
            return ChatPaneZone(_Extra, RowsDown());
        case MCPane::Box:
        case MCPane::None:
            break;
    }

    return Moved(MCZone{BoxLeft + BoxListLeft, BoxTop + BoxListTop, BoxLeft + BoxListLeft + BoxListWidth - 1,
                        BoxTop + BoxListTop + BoxListHeight - 1},
                 _Extra);
}

bool MCCampaignClassic::Shows(MCPane pane) const
{
    return (pane != MCPane::Mission || !_OperationTab) && (pane != MCPane::Chat || ChatOpen()) &&
           (pane != MCPane::Box || BoxUnit() != nullptr);
}

MCCampaignClassic::MCPane MCCampaignClassic::PaneAt(int x, int y) const
{
    for (const MCPane pane : {MCPane::Ready, MCPane::Mission, MCPane::Chat, MCPane::Box})
    {
        if (Shows(pane) && (pane == MCPane::Box ? Moved(BoxZone, _Extra) : ZoneOf(pane)).Holds(x, y))
        {
            return pane;
        }
    }

    return MCPane::None;
}

bool MCCampaignClassic::OnColumn(MCPane pane, int x, int y) const
{
    const MCZone zone = ZoneOf(pane);
    return zone.Holds(x, y) && x > zone.Right - MCClassicTokens::Scroll::SliderWidth;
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

    if (_Grabbed != MCPane::None)
    {
        MCClassicParts::MCScroll& scroll = ScrollOf(_Grabbed);
        const MCZone zone = ZoneOf(_Grabbed);

        if (kind == MouseMove)
        {
            scroll.Drag(y - zone.Top);
        }
        else if (kind == MouseRelease)
        {
            // Release 12's column took a release from a pixel left of it.
            scroll.Release(x >= zone.Right + 1 - MCClassicTokens::Scroll::SliderWidth - 1);
            _Grabbed = MCPane::None;
        }

        return;
    }

    // The part under the mouse, the front one first (release 12's children; the page itself where none is).
    if (const MCPane pane = PaneAt(x, y); pane != MCPane::None)
    {
        MCClassicParts::MCScroll& scroll = ScrollOf(pane);

        if (kind == MouseWheel)
        {
            scroll.Wheel(button);
            return;
        }

        if (kind == MousePress && button == LeftButton && OnColumn(pane, x, y) && scroll.ContentHeight() > 0)
        {
            _Grabbed = pane;
            scroll.Press(y - ZoneOf(pane).Top);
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
    // Port-only (co-op): a carried unit holds the host's seat state back until it's put down, as on the other pages.
    if (_Carry.has_value())
    {
        MCPlanningActions::Busy();
    }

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

        if (MCClassicParts::MCScroll& scroll = ScrollOf(_Grabbed); scroll.HeldArrow() != 0)
        {
            scroll.Repeat(_MouseY - ZoneOf(_Grabbed).Top);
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
        const std::string tons = std::to_string(MCDeploy::ShownGroupTons(group));
        const int width = MCRmlGameFonts::WidthShown(group == 0 && !multiplayer ? *BlackFont : *BlueFont, tons);
        right.Text(LabelTonsRight - width, top + LabelTonsDown, *BlackFont, tons);
    }

    PaintZoneMarks(right);

    // The tonnage panel: its figures and the weight's rising bars.
    right.Picture(PanelLeft, PanelTop, PanelWidth, PanelHeight, PanelArt);
    const bool hammer = GlobalLog() != nullptr && GlobalLog()->HammerDown;
    const std::string most = std::to_string(MaxDeployTonnage);
    right.Text(TonsRight - MCRmlGameFonts::WidthShown(*BlueFont, most), PanelTop, hammer ? *RedFont : *YellowDropFont,
               most);
    // Port-only (co-op in CLASSIC): a co-op drop's weight the players' one pool (MCDeploy::TeamTons), the mission's
    // weight shared; single player's and a match's their own.
    const int32_t dropped = MCDeploy::TeamTons();
    const std::string tons = std::to_string(dropped);
    const bool over = MaxDeployTonnage < dropped;
    right.Text(TonsRight - MCRmlGameFonts::WidthShown(over ? *RedFont : *BlueFont, tons), TonsTop,
               over ? *RedFont : *YellowDropFont, tons);

    if (MaxDeployTonnage != 0)
    {
        const int ramp =
            std::min(static_cast<int32_t>(static_cast<double>(dropped) / MaxDeployTonnage * RampPixels), RampWidth);

        if (ramp > 0)
        {
            right.Picture(RampLeft, RampTop, RampWidth, RampHeight, RampArt, ramp, RampHeight);
        }
    }

    // BEGIN MISSION: pressed while clicked or locked, lit when the drop can go.
    right.Picture(LaunchLeft, LaunchTop, LaunchWidth, LaunchHeight,
                  _LaunchPressed || MCDeploy::Locked() ? LaunchPressedArt
                  : MCDeploy::CanBegin()               ? LaunchReadyArt
                                                       : LaunchOffArt);
    const int tabTop = TabTop + RowsDown();
    MCClassicParts::PaintFolded(right, TabLeft, tabTop, TabWidth, TabHeight,
                                _OperationTab ? (multiplayer ? ChatTabArt : OperationTabArt)
                                              : (multiplayer ? ChatMissionTabArt : MissionTabArt),
                                Folded(TabFolds));

    if (multiplayer && ChatBlinkLit())
    {
        MCClassicParts::PaintFolded(right, ChatBlinkLeft, tabTop, ChatBlinkWidth, ChatBlinkHeight, ChatBlinkArt,
                                    Folded(TabFolds));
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
            right.Picture(area.Left + CoveredInset, area.Top + CoveredInset, CoveredWidth, CoveredHeight, CoveredArt);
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
    const std::shared_ptr<MCLogPart> shown = BoxUnit();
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
    const auto paint = [this](MCPainter& part)
    { part.PictureInBands(ScreenWidth, ScreenHeight, Background, _Extra, Bands, RetailPicture); };

    if (!_Trades)
    {
        paint(painter);
        return;
    }

    // Its left column with TRADE's button, the rest as it is.
    const int left = MCClassicTokens::Screen::PaneLeft + _Extra;
    MCClassicParts::PaintLowered(painter, left, RowsDown(), paint);
    MCPainter right = painter.Clipped(left, 0, ScreenWidth - MCClassicTokens::Screen::PaneLeft, ScreenHeight);
    paint(right);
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

    const int top = MissionTop + RowsDown();
    const int height = MissionHeight - RowsDown();
    MCPainter scrolled =
        painter.Clipped(MissionLeft, top, MissionWidth + _Extra - MCClassicTokens::Scroll::SliderWidth, height)
            .At(MissionLeft, top - _MissionScroll.Offset());
    scrolled.Fill(0, 0, MissionPortWidth + _Extra, _MissionHeight + MissionBottom, Black);

    MCClassicParts::MCRunPlaces places;

    for (const MCSmuti::MCRun& run : _MissionRuns)
    {
        if (run.Font != nullptr)
        {
            scrolled.Text(MissionMargin + places.LeftOf(run), MissionMargin + run.Y, *run.Font, run.Text);
        }
    }

    MCClassicParts::PaintColumn(painter, MissionLeft + MissionWidth + _Extra - MCClassicTokens::Scroll::SliderWidth,
                                top, height, _MissionScroll);
}

bool MCCampaignClassic::ChatOpen() const
{
    return MultiPlayer() != nullptr && _Page == MCTab::Briefing && _OperationTab;
}

bool MCCampaignClassic::ChatBlinkLit()
{
    return MultiPlayer() != nullptr && MCChatView::Unread() && (NowMs() / ChatBlinkMs) % 2 == 0;
}

void MCCampaignClassic::Ask(std::string text, std::function<void()> ok)
{
    ShowMessage(std::move(text));
    _Message->TwoButton = true;
    _Message->Strip = std::move(ok);
}

void MCCampaignClassic::AskWhile(std::function<bool()> stands, std::string text, std::function<void()> ok)
{
    Ask(std::move(text), std::move(ok));
    _Message->Stands = std::move(stands);
}

void MCCampaignClassic::FollowChat(MCRmlModel& model)
{
    const bool open = ChatOpen();
    Keep(model, "c_chat_on", _ChatOn, open);
    Keep(model, "c_say_width", _SayWidth, MCClassicTokens::ChatBox::KeysWidth + _Extra);
    const MCOptionalRef<MCLogChat> chat = MenusChat();

    if (!open || !chat.has_value())
    {
        return;
    }

    MCClassicMatch::FollowHistory(chat->get(), ChatHistoryWidth + _Extra, _ChatFrom, _ChatRuns, _ChatScroll);

    // The box: the line in the document's box and whether it has the keys.
    const MCOptionalRef<Rml::ElementDocument> document = _Screen.Document();
    Rml::Context* context = document.has_value() ? document->get().GetContext() : nullptr;
    const Rml::Element* focused = context != nullptr ? context->GetFocusElement() : nullptr;
    Rml::Element* say = document.has_value() ? document->get().GetElementById(MCCampaignMenu::ClassicSayId) : nullptr;

    if (say != nullptr)
    {
        MCClassicMatch::TypeAtEnd(*say);
    }

    _Box.Place(ChatBoxLeft, ChatBoxTop, _Extra);
    const std::string typed = say != nullptr ? _Box.Typed(*say) : std::string();
    _Box.Update(focused != nullptr && focused == say, typed, MCPort::Milliseconds());
}

void MCCampaignClassic::TakeAnswer()
{
    // A message or question open holds the host's seat state back until it's answered (its OK may act on its thing), and
    // the next refusal, which would take its place unread.
    if (_Message.has_value())
    {
        MCPlanningActions::Busy();
        return;
    }

    const std::optional<MCPlanningActions::MCAnswered> answered = MCPlanningActions::TakeAnswer();

    // (Only a refusal is answered: what the host did shows already.)
    if (!answered.has_value())
    {
        return;
    }

    PlayLogSound(RefusedSound);
    ShowMessage(answered->Sentence);
}

void MCCampaignClassic::PaintChat(MCPainter& painter) const
{
    // TEAM pressed in while the chat goes to the team, lit under the mouse.
    constexpr size_t Up = 0;
    constexpr size_t Lit = 1;
    constexpr size_t Pressed = 2;
    MCClassicMatch::PaintChatWindow(painter, {.Left = ChatLeft,
                                              .Top = ChatTop + RowsDown(),
                                              .Height = ChatHeight - RowsDown(),
                                              .Extra = _Extra,
                                              .Runs = _ChatRuns,
                                              .Scroll = _ChatScroll,
                                              .Box = _Box,
                                              .Team = _Screen.ToTeam() ? Pressed
                                                      : _TeamLit       ? Lit
                                                                       : Up});
}

void MCCampaignClassic::PaintLights(MCPainter& painter) const
{
    // Right of the left column, over the bar's top, on their backing.
    if (_Lights.empty())
    {
        return;
    }

    painter.Picture(MCClassicTokens::Lights::BackLeft + LeftExtra(), 0, MCClassicTokens::Lights::BackWidth,
                    MCClassicTokens::Lights::LightHeight, MCClassicTokens::Lights::BackArt);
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

void MCCampaignClassic::PaintZoneMarks(MCPainter& right)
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
         BoxUnit() != nullptr ? MCPainter::FadeOverColour() : std::string(MCPainter::NoColour));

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
    const auto rests = [&pane, &briefing](MCTab page)
    { return page == MCTab::Briefing ? briefing : pane(page, EmblemInPlace); };

    if (_Page == MCTab::Trade || from == MCTab::Trade)
    {
        // Port-only: the bar's last page comes in over any other, and goes off it.
        slide.From = rests(from);
        slide.To = rests(_Page);
        slide.In = _Page == MCTab::Trade;
    }
    else if (_Page == MCTab::Purchasing)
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

    // (Past 21:9 TRADE's right part is another size than PURCHASING's and the 'MECH BAY's: no slide, or one of the two jumped.)
    if (from == MCTab::Briefing || _Page == MCTab::Briefing || PaneFor(from).Scale == PaneFor(_Page).Scale)
    {
        _Slide = slide;
    }

    PlayLogSound(TabSound);
}

double MCCampaignClassic::SlideShift(bool in, uint64_t elapsed, int width, double pixels)
{
    const auto offset = static_cast<int>(elapsed * width / SlideMs);
    return std::floor((in ? offset - width : -offset) * pixels) / pixels;
}

void MCCampaignClassic::PaintSlide(MCRmlModel& model)
{
    std::vector<MCDrawn> stageDrawn;
    std::vector<MCDrawn> underDrawn;
    std::vector<MCDrawn> overDrawn;
    std::vector<MCClassicLetters::MCWords> overWords;
    // Release 12's loop: each frame at the slide's offset as the time stood before it, the slide gone at its end.
    const uint64_t elapsed = _Slide.has_value() ? NowMs() - _Slide->StartMs : SlideMs;

    if (elapsed >= SlideMs)
    {
        _Slide.reset();
    }
    else
    {
        // Whole under it: the old picture while the new comes in, else the new one the old goes off.
        const MCSlidePicture& under = _Slide->In ? _Slide->From : _Slide->To;
        const MCSlidePicture& over = _Slide->In ? _Slide->To : _Slide->From;
        SDL_Rect box{SlideX, SlideY, SlideWidth, SlideHeight};

        // Port-only: past 16:9, to or from BRIEFING, across the larger of the two pages' right parts, PURCHASING's or the
        // 'MECH BAY's drawn larger (from its left to the stage's right edge, under the bar's row), each picture as its
        // page shows it: BRIEFING's (always the one under) on the stage, unscaled, where it is, its left column's own
        // drawing where its right part doesn't reach; the pane's in the right part's element, drawn larger.
        const bool wide = _PaneScale > 1.0 && under.Page == MCTab::Briefing;
        const int stageWidth = ScreenWidth + _Extra;

        if (wide)
        {
            MCPainter stage(stageDrawn);
            MCPainter part =
                stage.Clipped(_PaneLeft, MCClassicTokens::Screen::PaneTop, stageWidth - _PaneLeft, PaneHeight);
            PaintBriefingPicture(part, _PaneLeft, MCClassicTokens::Screen::PaneTop, stageWidth - _PaneLeft, PaneHeight);
            PaintMission(part);
            PaintReady(part, MCDeploy::ReadyUnits());
            box = SDL_Rect{MCClassicTokens::Screen::PaneLeft, MCClassicTokens::Screen::PaneTop, PaneWidth, PaneHeight};
        }
        else
        {
            MCPainter whole = PanePainter(underDrawn).Clipped(box.x, box.y, box.w, box.h);
            PaintSlidePicture(whole, under);
        }

        MCPainter part = MCPainter(overDrawn, -box.x, -box.y).OnPane().Clipped(box.x, box.y, box.w, box.h);

        if (wide)
        {
            // The page's own right part round the slide's box, as the page shows it.
            if (over.Page == MCTab::Purchasing)
            {
                MCPurchaseClassic::PaintPaneLook(part);
            }
            else if (over.Page == MCTab::Trade)
            {
                MCTradeClassic::PaintPaneLook(part);
            }
            else
            {
                MCMechBayClassic::PaintPaneLook(part);
            }
        }

        PaintSlidePicture(part, over);

        // (TRADE's is always the one over.)
        if (over.Page == MCTab::Trade)
        {
            overWords = _TradePage.Words(PanePixels(), box.x, box.y);
        }

        // Port-only: both pictures are drawn once and the one over is only moved (release 12 moved two finished
        // pictures), by the window's whole pixels, so each of its pieces keeps its size. Painted again at each offset,
        // every piece of both was laid out and scaled again each frame, most of a switch's time on the CPU renderer.
        const Rml::Vector2i window = _Screen.Layer().Context().GetDimensions();
        const double pixels = MCRmlClassic::ViewOf(window.x, window.y, stageWidth).Width * _PaneScale / stageWidth;
        Keep(model, "c_slide_box", _SlideBox,
             std::format("left:{}px;top:{}px;width:{}px;height:{}px", box.x - MCClassicTokens::Screen::PaneLeft,
                         box.y - MCClassicTokens::Screen::PaneTop, box.w, box.h));
        Keep(model, "c_slide_shift", _SlideShift,
             std::format("translateX({}px)", SlideShift(_Slide->In, elapsed, box.w, pixels)));
    }

    Keep(model, "c_slide_stage", _SlideStageDrawn, std::move(stageDrawn));
    Keep(model, "c_slide", _SlideDrawn, std::move(underDrawn));
    Keep(model, "c_slide_over", _SlideOverDrawn, std::move(overDrawn));
    Keep(model, "c_slide_words", _SlideWords, std::move(overWords));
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
    else if (picture.Page == MCTab::Trade)
    {
        _TradePage.PaintPane(painter);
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

    if (BoxUnit() != nullptr)
    {
        stage.Shade(BoxLeft + _Extra, BoxTop, BoxWidth, BoxHeight);
    }
}

void MCCampaignClassic::PaintBar(MCPainter& painter) const
{
    // Button 0 is the main menu (exit in a match); the page's own button is pressed in, the one under the mouse lit.
    const int own = static_cast<int>(_Page) + 1;

    for (int button = 0; button < BarButtons(); ++button)
    {
        if (button == TradeButton)
        {
            PaintTradeButton(painter, button == own ? OwnFace : _Lit == button ? LitFace : PlainFace);
            continue;
        }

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

    // The ticker: on a wide stage, as much wider as the left column.
    const int tickerWidth = TickerWidth + LeftExtra();
    painter.Fill(TickerLeft, TickerTop, tickerWidth, TickerHeight, TickerBack);

    painter.Text(TickerLeft, TickerTop, *MedWhiteFont, TickerLine(), tickerWidth);

    const bool strip = MCHdArt::Active();

    if (strip)
    {
        // The lights first: the strip's feather lies over the last one's metal.
        PaintLights(painter);
        PaintBarStrip(painter);
    }

    const std::string points = std::to_string(ResourcePoints);
    MCPainter right = painter.At(_Extra, 0);
    right.Fill(PointsLeft, PointsTop, PointsWidth, BackHeight, Black);
    right.Text(PointsRight - MCRmlGameFonts::WidthShown(*MedWhiteFont, points), FiguresTop, *MedWhiteFont, points);
    right.Fill(ClockLeft, PointsTop, ClockWidth, BackHeight, Black);

    if (!strip)
    {
        // The gap between the two boxes: the lights' backing's plain metal, as on every page.
        const int gapLeft = PointsLeft + PointsWidth;
        right.Clipped(gapLeft, PointsTop, ClockLeft - gapLeft, BackHeight)
            .Picture(gapLeft - MCClassicTokens::Lights::PlainLeft, 0, MCClassicTokens::Lights::BackWidth,
                     MCClassicTokens::Lights::LightHeight, MCClassicTokens::Lights::BackArt);
    }

    right.Text(ClockTextLeft, FiguresTop, *MedWhiteFont, MCPort::StrTime());

    if (!strip)
    {
        PaintLights(painter);
    }
}

void MCCampaignClassic::PaintTradeButton(MCPainter& painter, int face) const
{
    constexpr int top = ButtonTop + TradeButton * ButtonStep;
    MCClassicParts::PaintPlate(painter, ButtonLeft, top, ButtonWidth + LeftExtra(), BarFace(TradeButton, face),
                               TradePlate);

    if (const std::string_view lamp = TradeLampArt[static_cast<size_t>(face)]; !lamp.empty())
    {
        painter.Picture(ButtonLeft, top, TradeLampSize, TradeLampSize, std::format("{}{}", FromDocument, lamp));
    }
}

double MCCampaignClassic::PanePixels() const
{
    return MCRmlClassic::PixelsAStagePixel(_Screen.Layer().Context().GetDimensions(), ScreenWidth + _Extra) *
           _PaneScale;
}

std::vector<MCClassicLetters::MCWords> MCCampaignClassic::BarWords() const
{
    if (!_Trades)
    {
        return {};
    }

    const double pixels =
        MCRmlClassic::PixelsAStagePixel(_Screen.Layer().Context().GetDimensions(), ScreenWidth + _Extra);
    const auto word = [pixels](std::string_view ink, double by)
    {
        return MCClassicLetters::Letter(TradeWord, TradeWordFace,
                                        {.Left = ButtonLeft + TradeWordLeft + by,
                                         .Top = ButtonTop + TradeButton * ButtonStep + TradeWordTop + by,
                                         .Width = ButtonWidth - TradeWordLeft},
                                        ink, pixels);
    };

    return {word(TradeWordShade, TradeWordShadeBy), word(TradeWordInk, 0.0)};
}

void MCCampaignClassic::PaintBarStrip(MCPainter& painter) const
{
    using namespace MCClassicTokens::BarStrip;
    const int left = Left + LeftExtra();
    const int end = Right + _Extra;
    // Port-only (the user's, 13 Dec): the page's own strip and RP (a fan campaign's page's), the app's on retail's, else
    // none: the page's own bar under them shows.
    const auto [page, retail] = PagePicture();
    const auto piece = [page, retail](int key, int width, std::string_view app)
    {
        return MCRmlArt::WideSource(MCRmlArt::MCWide{.Top = key,
                                                     .Width = width,
                                                     .Height = Rows,
                                                     .Retail = retail,
                                                     .AppPiece = std::string(app),
                                                     .Page = std::string(page)});
    };

    const std::string strip = piece(StripKey, Width, Art);

    // Past the art's width (a stage wider than 32:9), the strip again, fading in over its own end.
    for (int at = left; at < end; at += Width - StripFeather)
    {
        painter.Clipped(at, 0, std::min(Width, end - at), Rows).Picture(at, 0, Width, Rows, strip);
    }

    painter.Picture(RpLeft + _Extra, 0, RpWidth, Rows, piece(RpKey, RpWidth, RpArt));
}

std::string MCCampaignClassic::SwitchInk()
{
    using namespace MCClassicTokens;
    const std::string_view page = PagePicture().first;

    if (const auto known = _SwitchInks.find(page); known != _SwitchInks.end())
    {
        return known->second;
    }

    std::string ink = MCPainter::LetteringInk(
        page, {.Left = BarStrip::RpLeft, .Top = 0, .Width = BarStrip::RpWidth, .Height = BarStrip::Rows},
        StyleSwitch::RetailInk);
    return _SwitchInks.emplace(page, std::move(ink)).first->second;
}

std::pair<std::string_view, MCRmlArt::MCRetailPage> MCCampaignClassic::PagePicture() const
{
    switch (_Page)
    {
        // TRADE's black is PURCHASING's.
        case MCTab::Purchasing:
        case MCTab::Trade:
            return {MCClassicTokens::InventoryList::PurchasePicture,
                    MCClassicTokens::InventoryList::PurchaseRetailPicture};
        case MCTab::MechBay:
            return {MCClassicTokens::InventoryList::MechBayPicture,
                    MCClassicTokens::InventoryList::MechBayRetailPicture};
        case MCTab::Briefing:
            break;
    }

    return {Background, MCClassicTokens::Campaign::RetailPicture};
}

MCPainter MCCampaignClassic::PanePainter(std::vector<MCDrawn>& drawn)
{
    return MCPainter(drawn, -MCClassicTokens::Screen::PaneLeft, -MCClassicTokens::Screen::PaneTop).OnPane();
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

    if (_Trades)
    {
        _TradePage.PaintAll(painter);
    }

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

    if (_Trades)
    {
        pictures.insert(pictures.end(), {std::string(TradeLampArt[LitFace]), std::string(TradeLampArt[OwnFace])});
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

    // Each page (a copy) on each tab, its lists' lengths; a slide's two, any page's picture at most.
    size_t inventory = 0;
    size_t pane = 0;
    size_t store = 0;
    size_t slide = 0;
    // A pane's black ground in a slide (PaintSlidePicture's fill).
    constexpr size_t SlideGround = 1;
    const auto measure = [&](auto page)
    {
        for (size_t tab = 0; tab < MCClassicInventory::Tabs; ++tab)
        {
            page.ShowAsOn(static_cast<MCClassicInventory::MCTab>(tab));
            const MCPagePainted painted = PaintPage(page);
            inventory = std::max(inventory, painted.Inventory.size());
            pane = std::max(pane, painted.PaneLook.size());
            store = std::max(store, painted.Pane.size());
            slide = std::max(slide, painted.PaneLook.size() + SlideGround + painted.Pane.size());
        }
    };

    measure(_Purchase);
    measure(_MechBay);

    if (_Trades)
    {
        measure(_TradePage);
    }

    std::vector<MCDrawn> briefing;
    MCPainter briefingPainter = PanePainter(briefing);
    PaintSlidePicture(briefingPainter, MCSlidePicture{});
    slide = std::max(slide, briefing.size());

    const auto grow = [this](const char* name, std::vector<MCDrawn>& list, size_t length)
    {
        std::vector<MCDrawn> now = list;
        MCPainter::PadTo(now, length);
        Keep(_Model->get(), name, list, std::move(now));
    };

    grow("c_inventory", _InventoryDrawn, inventory);
    grow("c_pane", _PaneDrawn, pane);
    grow("c_store", _StoreDrawn, store);
    grow("c_slide", _SlideDrawn, slide);
    grow("c_slide_over", _SlideOverDrawn, slide);
}

void MCCampaignClassic::PaintMessage(MCPainter& painter, const MCMessage& message) const
{
    // Release 12's DrawFrame over its port's black, its text, its OK over black (MCLogDialogButton's face).
    const int height = MessageTopHeight + message.Pieces * MessageMiddleHeight + MessageBottomHeight;
    MCPainter box = painter.At(MessageCentreX + _Extra / 2 - MessageWidth / 2, MessageCentreY - height / 2);
    box.Fill(0, 0, MessageWidth, height, Wiped);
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

    // TRADE come to the bar, or gone from it: its pictures read ahead with the others'.
    const bool traded = _Trades;
    FollowTrades();

    if (traded != _Trades)
    {
        ListPagesPictures();
    }

    // Port-only: every page fills a window wider than 4:3, its left column as much wider, the rest moved right.
    const Rml::Vector2i window = _Screen.Layer().Context().GetDimensions();
    _Extra = MCRmlClassic::FillingWidth(window.x, window.y) - ScreenWidth;
    Keep(model, "c_stage_width", _StageWidth, ScreenWidth + _Extra);
    PlacePane();
    // Both ways' scale, as the stage's (MCRmlClassic): RmlUi 6.3 compares what follows a text's first function with names
    // of up to 11 letters, read past the end of a shorter one ("scale(1)").
    Keep(model, "c_pane_transform", _PaneTransform,
         std::format("translate({0}px, 0px) scale({1}, {1})", _PaneLeft - MCClassicTokens::Screen::PaneLeft,
                     _PaneScale));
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
    TakeAnswer();

    if (_Message.has_value() && _Message->Stands && !_Message->Stands())
    {
        _Message.reset();
    }

    Open().Unit.Follow();

    if (_Page == MCTab::Purchasing)
    {
        PaintInventoryPage(model, _Purchase);
    }
    else if (_Page == MCTab::MechBay)
    {
        PaintInventoryPage(model, _MechBay);
    }
    else if (_Page == MCTab::Trade)
    {
        PaintInventoryPage(model, _TradePage);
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
    Keep(model, "c_bar_words", _BarWords, BarWords());
    Keep(model, "c_pane_words", _PaneWords,
         _Page == MCTab::Trade
             ? _TradePage.Words(PanePixels(), MCClassicTokens::Screen::PaneLeft, MCClassicTokens::Screen::PaneTop)
             : std::vector<MCClassicLetters::MCWords>());
    Keep(model, "c_switch_ink", _SwitchInk, SwitchInk());
    PaintSlide(model);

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

std::vector<std::string> MCCampaignClassic::ShownPictures() const
{
    std::vector<std::string> pictures;

    for (const std::vector<MCDrawn>* const part :
         {&_Look, &_Bar, &_MissionDrawn, &_ReadyDrawn, &_InventoryDrawn, &_PaneDrawn, &_StoreDrawn, &_Icon,
          &_SlideStageDrawn, &_SlideDrawn, &_SlideOverDrawn, &_DialogDrawn})
    {
        for (const MCDrawn& thing : *part)
        {
            if (thing.Kind == MCPainter::PictureKind && !thing.Source.empty())
            {
                pictures.push_back(thing.Source);
            }
        }
    }

    std::ranges::sort(pictures);
    const auto [end, last] = std::ranges::unique(pictures);
    pictures.erase(end, last);
    return pictures;
}
