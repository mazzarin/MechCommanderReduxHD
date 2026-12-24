#include "stdafx.h"
#include "logistics/MCLogChat.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerMessages.h"
#include "network/MCNameFilter.h"

namespace
{
    /// <summary>Between a name and its text in a line of MCO's room, as MCMcoSeats words it ("Clanner: text").</summary>
    constexpr std::string_view McoNameEnd = ": ";
    /// <summary>The sayer of a line whose name the chat's bytes have nothing of (Chinese letters).</summary>
    constexpr std::string_view UnwrittenName = "Player";

    /// <summary>The text formatter's code character (MCSmuti), and what it draws one for.</summary>
    constexpr char Code = '%';
    constexpr std::string_view PlainCode = "%%";

    /// <summary>
    /// What a player's game sent as its line, <paramref name="text"/>, as they could have typed it: to its NUL, at most
    /// MaxLength characters, no control characters, and each '%' one the formatter draws (a "%%" is one already, a name's
    /// in a notice: MCChatView::AsNameBytes), so it's one line in one colour, whatever sent it. Typed lines have neither
    /// (MCChatView::AsChatBytes).
    /// </summary>
    std::string AsTyped(std::string_view text)
    {
        text = text.substr(0, text.find('\0'));
        std::string plain;
        size_t characters = 0;

        for (size_t at = 0; at < text.size() && characters < static_cast<size_t>(MCLogChat::MaxLength); ++at)
        {
            if (text[at] == Code)
            {
                plain += PlainCode;
                at += text.substr(at).starts_with(PlainCode) ? 1 : 0;
            }
            else if (SDL_iscntrl(static_cast<unsigned char>(text[at])) != 0)
            {
                continue;
            }
            else
            {
                plain += text[at];
            }

            ++characters;
        }

        return plain;
    }

    /// <summary>
    /// Port-only (Redux HD): the chat's bytes <paramref name="text"/>, a sentence of the game's or of MCO's own with a name
    /// already in it (an earlier version's), a slur in it starred out; a player's own words are left alone. The starred
    /// line is the chat's bytes again (a '%' in it left out, as in one typed).
    /// </summary>
    std::string NameStarred(std::string text)
    {
        const std::string starred = MCNameFilter::Starred(text);
        return starred == text ? std::move(text) : MCChatView::AsChatBytes(starred);
    }
}

auto MCLogChat::NetworkLine(uint32_t fromPlayerId, std::span<const uint8_t> message) -> HistoryLine
{
    const std::span<const uint8_t> text = message.subspan(sizeof(MCMPChatMessage));
    const bool toAll = ReadLinkupMessage<MCMPChatMessage>(message).ToAll != 0;
    return PlayerLine(fromPlayerId, std::string_view(reinterpret_cast<const char*>(text.data()), text.size()),
                      toAll ? ToAllColour : ToTeamColour, MCChatKindOf(message));
}

auto MCLogChat::PlayerLine(uint32_t fromPlayerId, std::string_view text, int32_t textColour,
                           std::optional<MCChatKind> kind) -> HistoryLine
{
    auto player = MultiPlayer()->SessionManager->GetPlayer(fromPlayerId);
    // OB-162 (fixed): a sender no longer in the session shows as "?" in player 0's colour (the original read its name
    // and number through null).
    std::string name = fromPlayerId != 0 && player != nullptr ? player->Name : std::string(MCChatView::UnknownSender);

    // Port-only (Redux HD): the name boxes take any letter (UTF-8), the chat's text is 1998's bytes: the line's bytes
    // hold the name as those bytes can (each converted once, never the name's UTF-8 read as 1998's bytes), the name
    // itself kept beside them, as the team cards show it. Port fix: as a name (AsNameBytes), its ™ kept and a '%' the
    // formatter's "%%", which the typed line's bytes left out (the user's 21 Dec).
    // OB-271 (fixed): a sayer the room hasn't numbered yet (-1) has no colour of the players' (the original read before
    // them).
    const int32_t playerNumber = player != nullptr ? player->PlayerNumber : 0;
    const int32_t nameColour = playerNumber >= 0 && static_cast<size_t>(playerNumber) < PlayerColours.size()
                                   ? PlayerColours[static_cast<size_t>(playerNumber)]
                                   : UnnumberedColour;
    std::string words = AsTyped(text);

    if (MCChatView::IsNotice(words, kind))
    {
        words = NameStarred(std::move(words));
    }

    return {.Text = std::format("%fc{}{}: %fc{}{}", nameColour, MCChatView::AsNameBytes(name), textColour, words),
            .Kind = kind,
            .Sender = std::move(name)};
}

auto MCLogChat::HandleNetworkMessage(uint32_t fromPlayerId, std::span<const uint8_t> message) -> void
{
    Append(NetworkLine(fromPlayerId, message));
}

auto MCLogChat::ProcessChatString(uint32_t fromPlayerId, std::string_view text, int32_t textColour,
                                  std::optional<MCChatKind> kind) -> void
{
    Append(PlayerLine(fromPlayerId, text, textColour, kind));
}

auto MCLogChat::AddLine(std::string_view line, std::optional<MCChatKind> kind) -> void
{
    Append(HistoryLine{.Text = std::string(line), .Kind = kind});
}

auto MCLogChat::AddMcoLine(std::string_view line) -> void
{
    const std::string plain = AsTyped(line);
    const size_t nameEnd = plain.find(McoNameEnd);

    if (nameEnd == plain.npos || nameEnd + McoNameEnd.size() >= plain.size())
    {
        AddLine(NameStarred(plain));
        return;
    }

    // Port-only (Redux HD): the sayer's name checked: an earlier version's host sends MCO's as it had it. One the chat's
    // bytes have nothing of, or only its spaces, is a player's all the same: their words aren't a notice's, to be starred.
    const std::string said = MCChatView::AsUtf8(std::string_view(plain).substr(0, nameEnd));
    std::string sayer =
        said.find_first_not_of(' ') == said.npos ? std::string(UnwrittenName) : MCNameFilter::PlayerName(said);
    std::string text = sayer == said ? plain : sayer + plain.substr(nameEnd);
    Append(HistoryLine{.Text = std::move(text), .Sender = std::move(sayer), .FromMco = true});
}

auto MCLogChat::TakeBack(uint64_t line) -> void
{
    if (std::erase_if(Lines, [line](const HistoryLine& said) { return said.Id == line; }) > 0)
    {
        Version = NextVersion();
    }
}

auto MCLogChat::Append(HistoryLine line) -> void
{
    // The original moved the history picture up by the text's height, wiped the strip along the bottom and wrote the
    // text there, so it kept what the pane held. Port-only (hotfix 0.8.1): the remade chat scrolls back through the
    // last MostLines.
    Version = NextVersion();
    line.Id = Version;
    Lines.push_back(std::move(line));

    if (Lines.size() > MostLines)
    {
        Lines.erase(Lines.begin(), Lines.begin() + static_cast<std::ptrdiff_t>(Lines.size() - MostLines));
    }
}

auto MCLogChat::Clear() -> void
{
    Lines.clear();
    Version = NextVersion();
    Match = Version;
    ToTeam = false;
}

auto MCLogChat::StartMatch() -> void
{
    Match = NextVersion();
    ToTeam = false;
}

auto MCLogChat::NextVersion() -> uint64_t
{
    static uint64_t next = 0;
    return ++next;
}
