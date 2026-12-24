#include "stdafx.h"
#include "network/MCRematch.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerMessages.h"
#include "network/MCRoomEnd.h"
#include <algorithm>
#include <utility>

namespace
{
    constexpr std::string_view RematchWord = "Rematch";
    constexpr std::string_view DoneWord = "Done";

    /// <summary>The match's players and their choices, from its start (MCRematch::MatchStarts).</summary>
    std::vector<MCRematch::MCPlayer> Match;
    bool Begun = false;
    bool RematchStarted = false;
    uint32_t ChangeCount = 0;

    /// <summary>A choice as the log says it.</summary>
    const char* Logged(MCRematch::MCChoice choice)
    {
        switch (choice)
        {
            case MCRematch::MCChoice::Rematch:
                return "REMATCH";
            case MCRematch::MCChoice::Done:
                return "DONE";
            case MCRematch::MCChoice::None:
                break;
        }

        return "nothing";
    }

    /// <summary>The match's player named <paramref name="name"/>.</summary>
    MCRematch::MCPlayer* PlayerNamed(std::string_view name)
    {
        const auto found = std::ranges::find(Match, name, &MCRematch::MCPlayer::Name);
        return found != Match.end() ? &*found : nullptr;
    }

    /// <summary>The name of the session's player <paramref name="playerId"/> (empty if it has none).</summary>
    std::string NameOf(uint32_t playerId)
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        const std::shared_ptr<MCFidpPlayer> player =
            game != nullptr && game->SessionManager != nullptr ? game->SessionManager->GetPlayer(playerId) : nullptr;
        return player != nullptr ? player->Name : std::string();
    }

    /// <summary>Whether session player <paramref name="playerId"/> is this game's own.</summary>
    bool IsOwn(uint32_t playerId)
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        return game != nullptr && game->SessionManager != nullptr && playerId == game->SessionManager->MyPlayerID;
    }

    /// <summary>The match's player this game's own is.</summary>
    MCRematch::MCPlayer* OwnPlayer()
    {
        const auto me = std::ranges::find(Match, true, &MCRematch::MCPlayer::Me);
        return me != Match.end() ? &*me : nullptr;
    }

    /// <summary>
    /// Whether session player <paramref name="playerId"/> is in this game's session: one who leaves is out of it with their
    /// number, though the session still lists them as this game hears of it.
    /// </summary>
    bool InSession(uint32_t playerId)
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        const std::shared_ptr<MCFidpPlayer> player = playerId != 0 && game != nullptr && game->SessionManager != nullptr
                                                         ? game->SessionManager->GetPlayer(playerId)
                                                         : nullptr;
        return player != nullptr && player->HasPlayerNumber;
    }

    /// <summary>
    /// Whether the match's <paramref name="player"/> is another session player than <paramref name="playerId"/>, still
    /// here: a newcomer of their name isn't them.
    /// </summary>
    bool IsAnother(const MCRematch::MCPlayer& player, uint32_t playerId)
    {
        return player.HeardFrom != playerId && InSession(player.HeardFrom);
    }

    /// <summary>
    /// The match's player session player <paramref name="playerId"/> is: the one it was in the battle or last heard for
    /// (MCRematch::MCPlayer::HeardFrom), else the first of its name whose player has left (it comes back with another
    /// id in the next session), else the first of its name (which SpeaksFor turns away). Two players of one name each
    /// keep their own choice, this game's own never another's. The id counts only under its name (or for one gone, whose
    /// name the session no longer knows): a battle's id given to another player in the next session isn't that player's.
    /// </summary>
    MCRematch::MCPlayer* PlayerOf(uint32_t playerId, std::string_view name)
    {
        // Port fix (Redux HD): this game's own is itself, by its number: by its name, it was another of that name who
        // isn't back yet. A host took himself for a guest still on the results: no row in his room, no team, no START.
        if (IsOwn(playerId))
        {
            return OwnPlayer();
        }

        if (const auto heard = std::ranges::find_if(
                Match, [playerId, name](const MCRematch::MCPlayer& player)
                { return !player.Me && player.HeardFrom == playerId && (name.empty() || player.Name == name); });
            heard != Match.end())
        {
            return &*heard;
        }

        const auto free =
            std::ranges::find_if(Match, [name](const MCRematch::MCPlayer& player)
                                 { return !player.Me && player.Name == name && !InSession(player.HeardFrom); });
        return free != Match.end() ? &*free : PlayerNamed(name);
    }

    /// <summary>
    /// Whether session player <paramref name="playerId"/> speaks for the match's <paramref name="player"/>: the one it was
    /// heard from, or any of its name once that one has gone (it comes back with another id in the next session).
    /// </summary>
    bool SpeaksFor(MCRematch::MCPlayer& player, uint32_t playerId)
    {
        if (IsAnother(player, playerId))
        {
            SDL_Log("Rematch: player %u says it's %s, heard from player %u still here; ignored", playerId,
                    player.Name.c_str(), player.HeardFrom);
            return false;
        }

        player.HeardFrom = playerId;
        return true;
    }

    /// <summary>Sets <paramref name="player"/>'s choice, counted as a change when it is one.</summary>
    void Set(MCRematch::MCPlayer& player, MCRematch::MCChoice choice)
    {
        if (player.Choice != choice)
        {
            player.Choice = choice;
            ChangeCount++;
        }
    }

    /// <summary>
    /// Tells everyone in this game's session whose build takes REMATCH for every player its own choice: each player but
    /// those known to lack MCMatchFeature::RematchAll (a newcomer whose features this guest hasn't heard yet is told).
    /// </summary>
    void Tell(MCRematch::MCChoice choice)
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (game == nullptr || game->SessionManager == nullptr || game->SessionManager->CurrentSession() == nullptr)
        {
            return;
        }

        MCSessionManager& manager = *game->SessionManager;
        MCMPLongMessage message{};
        message.Header = PlainHeader(MCMPMessageType::RematchChoice);
        message.Value = std::to_underlying(choice);

        for (const std::shared_ptr<MCFidpPlayer>& player : manager.GetPlayers(nullptr))
        {
            const auto features =
                player != nullptr ? game->PlayerFeatures.find(player->Id) : game->PlayerFeatures.end();

            if (player == nullptr || player->Id == manager.MyPlayerID ||
                (features != game->PlayerFeatures.end() && (features->second & MCMatchFeature::RematchAll) == 0))
            {
                continue;
            }

            manager.SendPlainMessage(player->Id, LinkupBytes(message));
        }
    }
}

auto MCRematch::MatchStarts(std::vector<MCPlayer> players) -> void
{
    Match = std::move(players);

    for (MCPlayer& player : Match)
    {
        player.Choice = MCChoice::None;
    }

    Begun = true;
    RematchStarted = false;
    ChangeCount++;
}

auto MCRematch::BattleStarts() -> void
{
    for (MCPlayer& player : Match)
    {
        if (player.Me || InSession(player.HeardFrom))
        {
            Set(player, MCChoice::None);
        }
    }
}

auto MCRematch::Forget() -> void
{
    if (Begun)
    {
        Match.clear();
        Begun = false;
        RematchStarted = false;
        ChangeCount++;
    }
}

auto MCRematch::Kept() -> bool
{
    return Begun;
}

auto MCRematch::Choose(MCChoice choice) -> void
{
    MCPlayer* me = OwnPlayer();

    if (me == nullptr)
    {
        return;
    }

    SDL_Log("Rematch: this game chooses %s", Logged(choice));
    Set(*me, choice);
    Tell(choice);
}

auto MCRematch::Own() -> MCChoice
{
    const MCPlayer* me = OwnPlayer();
    return me != nullptr ? me->Choice : MCChoice::None;
}

auto MCRematch::Heard(uint32_t playerId, int32_t value) -> void
{
    const std::string name = NameOf(playerId);
    MCPlayer* player = PlayerOf(playerId, name);

    if (player == nullptr || player->Me || value < std::to_underlying(MCChoice::None) ||
        value > std::to_underlying(MCChoice::Done))
    {
        SDL_Log("Rematch: a choice %d from player %u (\"%s\"), not one of the match's, ignored", value, playerId,
                name.c_str());
        return;
    }

    // Port-only (Redux HD): read after its leave, which comes first: gone from a kept room it isn't coming along.
    if (MCRoomEnd::KeepsRoom() && !InSession(playerId))
    {
        SDL_Log("Rematch: a choice of %s's, who has left the room, ignored", player->Name.c_str());
        return;
    }

    if (!SpeaksFor(*player, playerId))
    {
        return;
    }

    SDL_Log("Rematch: %s chooses %s", name.c_str(), Logged(static_cast<MCChoice>(value)));
    Set(*player, static_cast<MCChoice>(value));
}

auto MCRematch::PlayerLeft(uint32_t playerId) -> void
{
    MCPlayer* player = PlayerOf(playerId, NameOf(playerId));

    if (player != nullptr && !player->Me && (player->Choice != MCChoice::Rematch || MCRoomEnd::KeepsRoom()) &&
        SpeaksFor(*player, playerId))
    {
        SDL_Log("Rematch: %s left, done", player->Name.c_str());
        Set(*player, MCChoice::Done);
    }
}

auto MCRematch::JoinedAgain(uint32_t playerId) -> void
{
    const std::string name = NameOf(playerId);

    // Another of its name hasn't been heard here yet, and may be the one who came, following the room on its results: not
    // guessed at, its room's opening says it (RoomOpenedBy).
    if (std::ranges::any_of(Match,
                            [&name](const MCPlayer& other)
                            {
                                return !other.Me && other.Name == name && other.Choice != MCChoice::Done &&
                                       !InSession(other.HeardFrom);
                            }))
    {
        return;
    }

    MCPlayer* player = PlayerOf(playerId, name);

    if (player != nullptr && !player->Me && player->HeardFrom != playerId && player->Choice == MCChoice::Done &&
        SpeaksFor(*player, playerId))
    {
        SDL_Log("Rematch: %s had left and joins again: it chose REMATCH", player->Name.c_str());
        Set(*player, MCChoice::Rematch);
    }
}

auto MCRematch::RoomOpenedBy(uint32_t playerId) -> void
{
    MCPlayer* player = PlayerOf(playerId, NameOf(playerId));

    if (player != nullptr && !player->Me && player->Chooses && player->Choice != MCChoice::Rematch &&
        SpeaksFor(*player, playerId))
    {
        SDL_Log("Rematch: %s's room is open: it chose REMATCH", player->Name.c_str());
        Set(*player, MCChoice::Rematch);
    }
}

auto MCRematch::TellAgain() -> void
{
    if (const MCChoice own = Own(); own != MCChoice::None)
    {
        Tell(own);
    }
}

auto MCRematch::Other(std::string_view name) -> const MCPlayer*
{
    const MCPlayer* player = PlayerNamed(name);
    return player != nullptr && !player->Me ? player : nullptr;
}

auto MCRematch::OtherOf(uint32_t playerId) -> const MCPlayer*
{
    const MCPlayer* player = PlayerOf(playerId, NameOf(playerId));
    return player != nullptr && !player->Me && !IsAnother(*player, playerId) ? player : nullptr;
}

auto MCRematch::AtStart(uint32_t playerId) -> uint32_t
{
    if (!Begun)
    {
        return playerId;
    }

    if (IsOwn(playerId))
    {
        const MCPlayer* me = OwnPlayer();
        return me != nullptr ? me->AtStart : 0;
    }

    MCPlayer* player = PlayerOf(playerId, NameOf(playerId));

    if (player == nullptr || player->Me || IsAnother(*player, playerId))
    {
        return 0;
    }

    player->HeardFrom = playerId;
    return player->AtStart;
}

auto MCRematch::Players() -> std::span<const MCPlayer>
{
    return Match;
}

auto MCRematch::ChoiceOf(std::string_view name) -> MCChoice
{
    const MCPlayer* player = PlayerNamed(name);
    return player != nullptr ? player->Choice : MCChoice::None;
}

auto MCRematch::Changes() -> uint32_t
{
    return ChangeCount;
}

auto MCRematch::Started() -> void
{
    if (!RematchStarted)
    {
        SDL_Log("Rematch: the rematch has started without this game");
        RematchStarted = true;
        ChangeCount++;
    }
}

auto MCRematch::HasStarted() -> bool
{
    return RematchStarted;
}

auto MCRematch::WordOf(MCChoice choice) -> std::string_view
{
    switch (choice)
    {
        case MCChoice::Rematch:
            return RematchWord;
        case MCChoice::Done:
            return DoneWord;
        case MCChoice::None:
            break;
    }

    return {};
}
