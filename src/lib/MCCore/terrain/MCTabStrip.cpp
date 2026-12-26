#include "stdafx.h"
#include "terrain/MCTabStrip.h"
#include "gui/MCGuiPort.h"
#include "iface/MCBattleModel.h"

namespace
{
    constexpr int32_t StripWidth = 0xc;
    constexpr int32_t StripRows = 0xe7;
    /// <summary>The last row that still puts the map away, and the last of the last tab's that opens its page.</summary>
    constexpr int32_t LastRidge = 0x1b;
    constexpr int32_t LastTabRow = 0xe2;
    /// <summary>The CHAT blinkers' pictures' rows, the strip's last.</summary>
    constexpr int32_t BlinkRows = 0x3a;

    /// <summary>
    /// The strips' pictures the parts of five tabs come from, by the tab open in each; the last three have CHAT last. A
    /// campaign's own can have the wrong word last (LosTech's four are SALVAGE in a match too, and its expansion's MAP
    /// strip CHAT in single player), so SALVAGE shut is never taken from MAP's, and CHAT shut is the expansion's DATA
    /// strip's, the one such picture no campaign has its own of (1998's have the same tab in both).
    /// </summary>
    enum MCStripPicture : size_t
    {
        MapOpen,
        DataOpen,
        BriefingOpen,
        SalvageOpen,
        ChatShut,
        BriefingOpenChat,
        ChatOpen
    };

    constexpr std::array<std::string_view, 7> StripPictures = {"mfdmts01.tga", "mfddts01.tga",   "mfdbts01.tga",
                                                               "mfdsts01.tga", "x_mfddts03.tga", "mfdbts03.tga",
                                                               "mfdsts03.tga"};

    /// <summary>A tab as 1998's strips draw it: its page, its first row, its word's rows.</summary>
    struct MCDrawnTab
    {
        MCTacmapPage Page;
        int32_t Top;
        int32_t Word;
        int32_t WordEnd;
    };

    constexpr std::array<MCDrawnTab, 5> Drawn = {{{MCTacmapPage::Map, 29, 43, 62},
                                                  {MCTacmapPage::Info, 74, 84, 106},
                                                  {MCTacmapPage::Mission, 115, 124, 164},
                                                  {MCTacmapPage::Salvage, 173, 182, 221},
                                                  {MCTacmapPage::Chat, 173, 193, 215}}};
    constexpr size_t SalvageTab = 3;
    constexpr size_t ChatTab = 4;

    /// <summary>The blank rows either side of a word of five, and a tab's edge: the rows round its first one.</summary>
    constexpr int32_t Pad = 6;
    constexpr int32_t EdgeAbove = 5;
    constexpr int32_t EdgeBelow = 3;

    /// <summary>Each of five tabs' first row.</summary>
    constexpr std::array<int32_t, Drawn.size()> Tops = []
    {
        std::array<int32_t, Drawn.size()> tops{};
        tops[0] = Drawn[0].Top;

        for (size_t tab = 1; tab < tops.size(); ++tab)
        {
            tops[tab] = tops[tab - 1] + Pad + Drawn[tab - 1].WordEnd - Drawn[tab - 1].Word + Pad;
        }

        return tops;
    }();

    static_assert(Tops[ChatTab] + Pad + Drawn[ChatTab].WordEnd - Drawn[ChatTab].Word + EdgeAbove <= StripRows,
                  "five tabs' words fit the strip");

    /// <summary>The rows of five tabs' <paramref name="tab"/> that show its word, up to the next tab's edge.</summary>
    constexpr int32_t WordTop(size_t tab)
    {
        return Tops[tab] + EdgeBelow;
    }

    constexpr int32_t WordBottom(size_t tab)
    {
        return (tab + 1 < Tops.size() ? Tops[tab + 1] : StripRows) - EdgeAbove;
    }

    /// <summary>The row of a strip's picture whose word lies on row <paramref name="row"/> of tab <paramref name="tab"/>.</summary>
    constexpr int32_t DrawnRow(size_t tab, int32_t row)
    {
        return row - (Tops[tab] + Pad) + Drawn[tab].Word;
    }

    /// <summary>
    /// The picture of five tabs with <paramref name="page"/>'s open but for their last two: CHAT open, those above it are
    /// as with SALVAGE open.
    /// </summary>
    MCStripPicture OwnPicture(MCTacmapPage page)
    {
        switch (page)
        {
            case MCTacmapPage::Info:
                return DataOpen;
            case MCTacmapPage::Mission:
                return BriefingOpen;
            case MCTacmapPage::Salvage:
            case MCTacmapPage::Chat:
                return SalvageOpen;
            default:
                return MapOpen;
        }
    }

    /// <summary>1998's strip of four, <paramref name="page"/>'s tab open (<paramref name="chat"/>: the last one CHAT).</summary>
    std::string_view FourTabs(MCTacmapPage page, bool chat)
    {
        switch (page)
        {
            case MCTacmapPage::Info:
                return chat ? "mfddts03.tga" : "mfddts01.tga";
            case MCTacmapPage::Mission:
                return chat ? "mfdbts03.tga" : "mfdbts01.tga";
            case MCTacmapPage::Salvage:
            case MCTacmapPage::Chat:
                return chat ? "mfdsts03.tga" : "mfdsts01.tga";
            default:
                return chat ? "mfdmts03.tga" : "mfdmts01.tga";
        }
    }
}

MCTabStrip::MCTabStrip() = default;

MCTabStrip::~MCTabStrip() = default;

auto MCTabStrip::Make(int32_t xPos, int32_t yPos) -> int32_t
{
    SetDrawsLive();
    _Both = MCBattleModel::HasSalvagePage() && MCBattleModel::HasChatPage();

    if (_Both)
    {
        for (const std::string_view name : StripPictures)
        {
            _Pictures.push_back(std::make_unique<MCGuiPort>());
            _Pictures.back()->Init(name);
        }
    }

    const int32_t result = Init(xPos, yPos, StripWidth, StripRows, {});
    Open(MCTacmapPage::Map);
    return result;
}

auto MCTabStrip::Open(MCTacmapPage page) -> void
{
    if (!_Both)
    {
        SetBackground(FourTabs(page, MCBattleModel::HasChatPage()));
        return;
    }

    // Each tab with its edge from a strip where it, and the tab above, are open or shut as here.
    const size_t own = OwnPicture(page);
    std::array<size_t, Drawn.size()> word;
    word.fill(own);
    std::array<size_t, Drawn.size()> edge = word;

    if (page == MCTacmapPage::Map || page == MCTacmapPage::Chat)
    {
        word[SalvageTab] = DataOpen;
        edge[SalvageTab] = DataOpen;
    }

    word[ChatTab] = page == MCTacmapPage::Chat ? ChatOpen : ChatShut;
    edge[ChatTab] = page == MCTacmapPage::Salvage ? BriefingOpenChat : word[ChatTab];

    _Parts.clear();
    _Parts.push_back({.Picture = own, .From = 0, .Top = 0, .Bottom = WordTop(0)});

    for (size_t tab = 0; tab < Drawn.size(); ++tab)
    {
        if (tab > 0)
        {
            _Parts.push_back({.Picture = edge[tab],
                              .From = Drawn[tab].Top - EdgeAbove,
                              .Top = Tops[tab] - EdgeAbove,
                              .Bottom = WordTop(tab)});
        }

        _Parts.push_back({.Picture = word[tab],
                          .From = DrawnRow(tab, WordTop(tab)),
                          .Top = WordTop(tab),
                          .Bottom = WordBottom(tab)});
    }

    _Parts.push_back(
        {.Picture = word[ChatTab], .From = WordBottom(ChatTab), .Top = WordBottom(ChatTab), .Bottom = StripRows});
}

auto MCTabStrip::OnRidges(int32_t row) -> bool
{
    return row <= LastRidge;
}

auto MCTabStrip::TabAt(int32_t row) const -> std::optional<MCTacmapPage>
{
    if (OnRidges(row) || row > LastTabRow)
    {
        return std::nullopt;
    }

    // 1998's bands: each tab's to the row before these.
    constexpr int32_t MapEnd = 0x4c;
    constexpr int32_t InfoEnd = 0x74;
    constexpr int32_t MissionEnd = 0xae;

    if (!_Both)
    {
        return row < MapEnd       ? MCTacmapPage::Map
               : row < InfoEnd    ? MCTacmapPage::Info
               : row < MissionEnd ? MCTacmapPage::Mission
                                  : MCBattleModel::LastPage();
    }

    size_t tab = ChatTab;

    while (tab > 0 && row < Tops[tab])
    {
        --tab;
    }

    return Drawn[tab].Page;
}

auto MCTabStrip::ChatBlink() const -> MCBlink
{
    if (!_Both)
    {
        return {.Top = StripRows - BlinkRows, .Rows = BlinkRows, .From = 0};
    }

    // Its word's rows alone: the rest of the tab is the same lit and dark, but for its edges.
    const int32_t top = WordTop(ChatTab);
    return {.Top = top, .Rows = WordBottom(ChatTab) - top, .From = DrawnRow(ChatTab, top) - (StripRows - BlinkRows)};
}

auto MCTabStrip::Draw() -> void
{
    const MCPane& strip = DisplayPort->Frame();

    for (const MCPart& part : _Parts)
    {
        const MCPane rows{strip.Window, strip.X0, strip.Y0 + part.Top, strip.X1, strip.Y0 + part.Bottom - 1};
        _Pictures[part.Picture]->CopyTo(rows, 0, -part.From, true);
    }

    MCGuiObject::Draw();
}
