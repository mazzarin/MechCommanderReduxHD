#include "stdafx.h"
#include "mission/MCCoopMission.h"
#include "color/MCPalette.h"
#include "gui/MCGuiGlobals.h"
#include "iface/MCBattleModel.h"
#include "iface/MCCoopBanner.h"
#include "iface/MCTacticalInterface.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "logistics/MCCoopRows.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCSaves.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCCoopIds.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlSystem.h"
#include "vfx/MCVfxFunctions.h"

#include <array>
#include <charconv>
#include <set>

namespace
{
    /// <summary>The early end's question (its object the mission, as its rows name it) and its act.</summary>
    constexpr std::string_view EndEarlyFormat = "Abort {} for everyone?";
    /// <summary>A mission no co-op campaign names.</summary>
    constexpr std::string_view ThisMission = "the mission";

    /// <summary>The strikes' names in the chat's line, by CallArtillery's type (4-7 a match's same).</summary>
    constexpr std::array<std::string_view, 4> StrikeNames = {"a small artillery strike", "a large artillery strike",
                                                             "a sensor probe", "a camera drone"};
    /// <summary>The chat's line for a strike: its caller, then its name.</summary>
    constexpr std::string_view StrikeFormat = "{} called {}.";

    /// <summary>A mark's ring as it is made, in the minimap's pixels, closing to <see cref="MarkHeldRing"/>.</summary>
    constexpr int32_t MarkFirstRing = 10;
    constexpr int32_t MarkHeldRing = 4;
    /// <summary>How long a mark's ring takes to close in on its spot.</summary>
    constexpr std::chrono::milliseconds MarkClosing{500};

    /// <summary>A look colour's token's prefix (tokens.rcss: <c>--c-orange</c>), and the colour of a player with none.</summary>
    constexpr std::string_view ColourTokenPrefix = "--c-";
    constexpr std::string_view FallbackColour = "#fcfcfc";
    /// <summary>A token's colour: <c>#rrggbb</c>, maybe with alpha after (left out).</summary>
    constexpr size_t RgbDigits = 6;
    constexpr int HexBase = 16;
    /// <summary>8-bit components to the palette's 6.</summary>
    constexpr int PaletteShift = 2;

    /// <summary>The multiplayer game while it plays a co-op mission, else none.</summary>
    MCMultiPlayer* CoopGame()
    {
        MCMultiPlayer* game = MultiPlayer().get();
        return game != nullptr && game->SessionManager != nullptr && MCCoopIds::InForce() ? game : nullptr;
    }

    /// <summary>Player <paramref name="playerId"/> of the session, if there.</summary>
    std::shared_ptr<MCFidpPlayer> PlayerOf(MCMultiPlayer& game, uint32_t playerId)
    {
        return game.SessionManager->GetPlayer(playerId);
    }

    /// <summary>Whether player <paramref name="playerId"/> sits in a seat of the session's co-op campaign.</summary>
    bool Seated(const MCMultiPlayer& game, uint32_t playerId)
    {
        return game.CoopSession != nullptr && game.CoopSession->Campaign.SeatOf(playerId).has_value();
    }

    /// <summary>The mark of player <paramref name="playerNumber"/> at <paramref name="spot"/>, made now, on the battle model.</summary>
    void AddMark(int32_t playerNumber, const MCVector3D& spot)
    {
        TacticalInterface()->Battle().AddMark(MCMapMark{
            .X = spot.X, .Y = spot.Y, .PlayerNumber = playerNumber, .Made = std::chrono::steady_clock::now()});
    }

    /// <summary>
    /// Logs <paramref name="what"/> the first time only: a mark's colour is looked up each frame it shows, so a missing
    /// or misshapen token would otherwise be logged every frame.
    /// </summary>
    void TellOnce(const std::string& what)
    {
        static std::set<std::string> told;

        if (told.insert(what).second)
        {
            SDL_Log("%s", what.c_str());
        }
    }

    /// <summary>The <c>#rrggbb</c> of look colour class <paramref name="colour"/> (MCChatView::ColourOf's).</summary>
    std::string ColourValue(std::string_view colour)
    {
        if (const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running(); menus.has_value())
        {
            const MCRmlFiles::MCTokens& tokens = menus->get().Files().Tokens();

            if (const auto found = tokens.find(std::format("{}{}", ColourTokenPrefix, colour)); found != tokens.end())
            {
                return found->second;
            }
        }

        TellOnce(std::format("Co-op: no colour token for a mark's {}; white", colour));
        return std::string(FallbackColour);
    }

    /// <summary>The 8-bit components of <c>#rrggbb</c> <paramref name="value"/>; white when it isn't one.</summary>
    std::array<int, 3> Components(std::string_view value)
    {
        if (value.size() > RgbDigits && value.front() == '#')
        {
            uint32_t rgb = 0;
            const char* digits = value.data() + 1;

            if (const auto [end, error] = std::from_chars(digits, digits + RgbDigits, rgb, HexBase);
                error == std::errc{} && end == digits + RgbDigits)
            {
                return {static_cast<int>((rgb >> 16) & 0xff), static_cast<int>((rgb >> 8) & 0xff),
                        static_cast<int>(rgb & 0xff)};
            }
        }

        TellOnce(std::format("Co-op: a mark's colour {} isn't #rrggbb; white", value));
        return {0xfc, 0xfc, 0xfc};
    }
}

bool MCCoopMission::InMission()
{
    const MCMultiPlayer* game = CoopGame();
    return game != nullptr && game->InMission && Scenario() != nullptr && EventsToMissionResultsScreen == 0 &&
           BattleOpen();
}

bool MCCoopMission::CanPause()
{
    const std::shared_ptr<MCScenario> scenario = Scenario();
    return InMission() && CoopGame()->IsServer && !scenario->StartingUp && scenario->StartUpTurns < Turn;
}

void MCCoopMission::HostPause(bool paused)
{
    MCMultiPlayer* game = CoopGame();

    // Let go here whatever else has gone (the host's session lost under its pause): a pause never outlives its screen.
    if (!paused)
    {
        GamePaused = false;
    }

    if (game == nullptr || !game->IsServer)
    {
        return;
    }

    GamePaused = paused;
    game->SendCoopPause(paused);
}

void MCCoopMission::TakePause(uint32_t hostId, bool paused)
{
    MCMultiPlayer* game = CoopGame();

    if (game == nullptr || !BattleOpen())
    {
        return;
    }

    std::optional<MCPausedBy>& pausedBy = TacticalInterface()->Battle().PausedBy;
    GamePaused = paused;

    if (paused)
    {
        const std::shared_ptr<MCFidpPlayer> host = PlayerOf(*game, hostId);
        pausedBy = MCPausedBy{.Name = host != nullptr ? host->Name : std::string(),
                              .PlayerNumber = host != nullptr ? host->PlayerNumber : -1};
    }
    else
    {
        pausedBy.reset();
    }

    MCCoopBanner::Follow();
}

bool MCCoopMission::PausedByHost()
{
    return BattleOpen() && TacticalInterface()->Battle().PausedBy.has_value();
}

bool MCCoopMission::Paused()
{
    return GamePaused && MultiPlayer() != nullptr && MCCoopIds::InForce();
}

void MCCoopMission::MissionEnding()
{
    if (BattleOpen())
    {
        MCBattleModel& battle = TacticalInterface()->Battle();

        // A guest's pause the host's (its end may never come: the host's game gone); a host's the pause screen's.
        if (std::exchange(battle.PausedBy, std::nullopt).has_value())
        {
            GamePaused = false;
        }

        battle.ClearMarks();
    }

    MCCoopBanner::MissionEnding();
}

std::string MCCoopMission::MissionName()
{
    const MCMultiPlayer* game = CoopGame();

    if (game == nullptr || game->CoopSession == nullptr)
    {
        return std::string(ThisMission);
    }

    const MCCoopCampaign& campaign = game->CoopSession->Campaign;
    const MCSaves::MCSave named =
        MCSaves::ReleaseMission(MCCoopRows::CampaignOf(MCCoopCopy{.Planet = campaign.Planet}), campaign.Mission);
    return named.Read ? MCMainMenuModel::Stands(named.Operation, named.Mission) : std::string(ThisMission);
}

std::string MCCoopMission::EndEarlyQuestion()
{
    return std::format(EndEarlyFormat, MissionName());
}

void MCCoopMission::EndEarly()
{
    MCMultiPlayer* game = CoopGame();
    // The pause let go first, whatever follows: an end refused leaves no game held.
    HostPause(false);

    if (game == nullptr || !game->IsServer || !InMission())
    {
        SDL_Log("Co-op: the early end asked for outside a co-op host's mission; nothing ended, the pause let go");
        return;
    }

    ScenarioResult = EarlyEndResult;
    game->SendEndScenario(static_cast<int32_t>(EarlyEndResult));
    SDL_Log("Co-op: the host ended %s early for everyone", MissionName().c_str());
}

bool MCCoopMission::CanMark()
{
    const MCMultiPlayer* game = CoopGame();
    return game != nullptr && InMission() && game->SessionManager->MyPlayer() != nullptr &&
           Seated(*game, game->SessionManager->MyPlayer()->Id);
}

void MCCoopMission::Mark(const MCVector3D& spot)
{
    if (!CanMark())
    {
        return;
    }

    MCMultiPlayer& game = *CoopGame();
    AddMark(game.SessionManager->MyPlayer()->PlayerNumber, spot);
    game.SendCoopMark(spot);
}

bool MCCoopMission::TakeMark(uint32_t playerId, const MCVector3D& spot)
{
    MCMultiPlayer* game = CoopGame();

    if (game == nullptr || !BattleOpen() || !Seated(*game, playerId))
    {
        return false;
    }

    const std::shared_ptr<MCFidpPlayer> player = PlayerOf(*game, playerId);

    if (player == nullptr)
    {
        return false;
    }

    AddMark(player->PlayerNumber, spot);
    return true;
}

uint8_t MCCoopMission::MarkColor(int32_t playerNumber)
{
    const std::array<int, 3> rgb = Components(ColourValue(MCChatView::ColourOf(playerNumber)));
    return FindClosest(GamePalette().Colors(), rgb[0] >> PaletteShift, rgb[1] >> PaletteShift, rgb[2] >> PaletteShift);
}

int32_t MCCoopMission::MarkRing(std::chrono::steady_clock::duration age)
{
    if (age >= MCBattleModel::MarkLife || age < std::chrono::steady_clock::duration::zero())
    {
        return 0;
    }

    if (age >= MarkClosing)
    {
        return MarkHeldRing;
    }

    const double closed = std::chrono::duration<double>(age) / std::chrono::duration<double>(MarkClosing);
    return MarkFirstRing - static_cast<int32_t>(closed * static_cast<double>(MarkFirstRing - MarkHeldRing));
}

std::string MCCoopMission::StrikeLine(std::string_view name, int32_t strikeType)
{
    if (strikeType < 0 || strikeType >= static_cast<int32_t>(StrikeNames.size() * 2))
    {
        return {};
    }

    return std::format(StrikeFormat, name, StrikeNames[static_cast<size_t>(strikeType) % StrikeNames.size()]);
}

void MCCoopMission::SayStrike(int32_t commanderId, int32_t strikeType)
{
    MCMultiPlayer* game = CoopGame();

    if (game == nullptr || !BattleOpen())
    {
        return;
    }

    const std::shared_ptr<MCFidpPlayer> caller = game->SessionManager->GetPlayerNumber(commanderId);

    if (caller == nullptr)
    {
        SDL_Log("Co-op: a strike of type %d called by commander %d, no player of the session's; not named", strikeType,
                commanderId);
        return;
    }

    TacticalInterface()->ShowScriptLine(StrikeLine(MCChatView::AsNameBytes(caller->Name), strikeType));
}
