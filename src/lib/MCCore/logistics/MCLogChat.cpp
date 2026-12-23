#include "stdafx.h"
#include "logistics/MCLogChat.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerMessages.h"

namespace
{
    /// <summary>
    /// OB-271 (fixed): the name's colour code of a sayer the room hasn't numbered yet: none of the players'
    /// colours (MCLogChat::PlayerColours), so the remade chat shows the name as no player's (MCChatView::Read).
    /// </summary>
    constexpr int32_t UnnumberedColour = 0;
    /// <summary>Between a name and its text in a line of MCO's room, as MCMcoSeats words it ("Clanner: text").</summary>
    constexpr std::string_view McoNameEnd = ": ";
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
    text = text.substr(0, text.find('\0'));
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
    return {.Text = std::format("%fc{}{}: %fc{}{}", nameColour, MCChatView::AsNameBytes(name), textColour, text),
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
    const size_t nameEnd = line.find(McoNameEnd);

    if (nameEnd == 0 || nameEnd == line.npos || nameEnd + McoNameEnd.size() >= line.size())
    {
        AddLine(line);
        return;
    }

    Append(
        HistoryLine{.Text = std::string(line), .Sender = MCChatView::AsUtf8(line.substr(0, nameEnd)), .FromMco = true});
}

auto MCLogChat::Append(HistoryLine line) -> void
{
    // The original moved the history picture up by the text's height, wiped the strip along the bottom and wrote the
    // text there, so it kept what the pane held. Port-only (hotfix 0.8.1): the remade chat scrolls back through the
    // last MostLines.
    Lines.push_back(std::move(line));
    Version = NextVersion();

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
}

auto MCLogChat::StartMatch() -> void
{
    Match = NextVersion();
}

auto MCLogChat::NextVersion() -> uint64_t
{
    static uint64_t next = 0;
    return ++next;
}
