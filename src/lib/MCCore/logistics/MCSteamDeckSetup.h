#pragma once

// Port-only (Redux HD, Linux): the game's controls on a Steam Deck. Once, over the main menu, a player on one is asked
// whether to set them up; Preferences' STEAM DECK CONTROLS turns them on or off later. The program puts them in Steam
// (apps/MCRedux/MCSteamDeck.h) and tells the menus how: with none told, nothing is asked and Preferences has no row.

#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

/// <summary>The answer (PREFS "SteamDeckControls").</summary>
enum class MCSteamDeckControls : int32_t
{
    NotAsked = -1,
    Off = 0,
    On = 1,
    /// <summary>On, and Steam hasn't started the game with them yet: until then Steam may put its own back.</summary>
    JustOn = 2,
};

/// <summary>The player's answer: whether the game's controls are in Steam.</summary>
extern MCSteamDeckControls GSteamDeckControls;

/// <summary>Whether <paramref name="controls"/>, the player's answer, has them on.</summary>
bool SteamDeckControlsOn(MCSteamDeckControls controls = GSteamDeckControls);

namespace MCSteamDeckSetup
{
    /// <summary>What a setup did.</summary>
    enum class MCDone : uint8_t
    {
        /// <summary>The game has its controls in Steam, or Steam's own again.</summary>
        Set,
        /// <summary>It has them, but Steam couldn't be asked to add the game: the player adds it.</summary>
        NotAdded,
        /// <summary>The player chose a layout in Steam for the game before, which stays.</summary>
        PlayersOwn,
    };

    /// <summary>How the program sets the controls up in Steam.</summary>
    struct MCSystem
    {
        /// <summary>Whether Steam has the game; when it doesn't, turning them on adds it.</summary>
        bool InSteam = false;
        /// <summary>Turns them on or off, or says why it couldn't, for the player.</summary>
        std::function<std::expected<MCDone, std::string>(bool on)> Turn;
        /// <summary>
        /// Once a run, with them on: puts back what an update of the game or of Steam took away. Steam's own layout gives way
        /// only while they're <paramref name="justOn"/>: later the player chose it. It asks nothing, and only the log says
        /// how it went.
        /// </summary>
        /// <returns>Whether Steam started this game and nothing failed, so what it has now is what it keeps.</returns>
        std::function<bool(bool justOn)> Renew;
    };

    /// <summary>The program's side; none (every machine but a Steam Deck): there's nothing to set up.</summary>
    void SetSystem(std::optional<MCSystem> system);
    bool Available();

    /// <summary>The question's words, and what its answers say.</summary>
    inline constexpr std::string_view Eyebrow = "Steam Deck";
    inline constexpr std::string_view Heading = "Set up the controls?";
    inline constexpr std::string_view AddText =
        "This adds MechCommander Redux HD to Steam, with controls made for the Steam Deck. Change it later under "
        "Controls in Preferences.";
    inline constexpr std::string_view ControlsText =
        "This gives MechCommander Redux HD controls made for the Steam Deck. Change it later under Controls in "
        "Preferences.";
    inline constexpr std::string_view SetUpWord = "Set up";
    inline constexpr std::string_view NotNowWord = "Not now";
    inline constexpr std::string_view OnText =
        "The controls are set up. Restart your Steam Deck, then start MechCommander Redux HD in Gaming Mode.";
    inline constexpr std::string_view NotAddedText =
        "The controls are set up, but Steam couldn't be asked to add the game. If it isn't in your library, add it "
        "yourself and name it MechCommander Redux HD. Then restart your Steam Deck.";
    inline constexpr std::string_view PlayersOwnText =
        "The game keeps the controller layout you chose in Steam. To use the one made for it, open its controller "
        "settings in Steam and choose MechCommander Redux HD under Templates.";
    inline constexpr std::string_view OffText = "Restart your Steam Deck to go back to Steam's own controls.";
    /// <summary>Why it didn't work goes in it.</summary>
    inline constexpr std::string_view FailedFormat = "The controls couldn't be changed: {}.";

    /// <summary>
    /// Each frame of the menus, in the notices' turn (MCMission): the question if it was never answered, or what the
    /// last answer did, once the main menu or the room is free and no change of screens runs.
    /// </summary>
    void Frame();

    /// <summary>
    /// Turned on or off in Preferences, and kept (ACCEPT): done now, and said once the screen has closed. Where it can't be,
    /// they're as <paramref name="before"/>.
    /// </summary>
    void Chosen(MCSteamDeckControls before);
}
