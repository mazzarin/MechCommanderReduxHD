#pragma once

#include "logistics/MCSteamDeckSetup.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

class MCUpdateDisk;

/// <summary>
/// Port-only (Linux): the game's controls on a Steam Deck, put in Steam for the player who asks for them
/// (logistics/MCSteamDeckSetup.h). Steam gives a maker's layout by itself only to the games it sells, so this does as the
/// tools and ports that add games to it do: the layout goes in with Steam's own templates, the file that says which
/// layout each game has names it for this one, and Steam, running, is asked to add the game as SteamOS's
/// steamos-add-to-steam asks it.
///
/// Only this game's entry is changed, the first file is kept beside it, and a layout the player chose stays. POSIX alone,
/// so the Mac's tests try it all with folders of their own. Built without the precompiled header.
/// </summary>
namespace MCSteamDeck
{
    /// <summary>The layout's file: the name Steam's templates for a Deck begin with, then the game's.</summary>
    constexpr std::string_view LayoutName = "controller_neptune_mechcommander_redux_hd.vdf";
    /// <summary>The layout Steam gives a game added by hand, which no one chose.</summary>
    constexpr std::string_view SteamsLayoutName = "controller_neptune_wasd.vdf";
    /// <summary>The game's name in Steam.</summary>
    constexpr std::string_view GameName = "MechCommander Redux HD";
    /// <summary>In each account's folder: the layout each game has on a Deck. And what its first copy's name ends in.</summary>
    constexpr std::string_view ChosenName = "configset_controller_neptune.vdf";
    constexpr std::string_view KeptEnd = ".redux-hd-backup";
    /// <summary>What Steam starts the game by (<see cref="DesktopEntry"/>), and the picture it shows.</summary>
    constexpr std::string_view EntryName = "mechcommander-redux-hd-steam.desktop";
    constexpr std::string_view PictureName = "mechcommander-redux-hd.png";

    /// <summary>Whether <paramref name="product"/>, the machine's name for itself, is a Steam Deck's (LCD or OLED).</summary>
    bool IsDeckName(std::string_view product);

    /// <summary>Whether this is a Steam Deck: by the machine's name, or as Steam says in Gaming Mode.</summary>
    bool IsDeck();

    /// <summary>
    /// What Steam calls the game named <paramref name="name"/> in <see cref="ChosenName"/>: in small letters, without the
    /// characters a file's name can't have, or its dots.
    /// </summary>
    std::string ChosenKey(std::string_view name);

    /// <summary>What came of a game's entry in <see cref="ChosenName"/>.</summary>
    enum class MCEntry : uint8_t
    {
        /// <summary>It names our layout (or, taken out, doesn't).</summary>
        Done,
        /// <summary>The player chose another layout, which stays.</summary>
        PlayersOwn,
    };

    /// <summary><see cref="ChosenName"/>'s text after a change, and what came of it.</summary>
    struct MCChosen
    {
        std::string Text;
        MCEntry Entry = MCEntry::Done;
    };

    /// <summary>
    /// <paramref name="text"/>, a <see cref="ChosenName"/> file's (empty: there's none yet), with the entry of
    /// <paramref name="key"/> naming our layout: a new entry, or in place of Steam's own (<see cref="SteamsLayoutName"/>)
    /// where <paramref name="overSteams"/>. Every other byte stays. Or why it can't be read, with nothing to write.
    /// </summary>
    std::expected<MCChosen, std::string> WithLayout(std::string_view text, std::string_view key,
                                                    bool overSteams = true);

    /// <summary>The same without the entry of <paramref name="key"/>, where it names our layout: Steam's own is back.</summary>
    std::expected<MCChosen, std::string> WithoutLayout(std::string_view text, std::string_view key);

    /// <summary>Whether any game's entry in <paramref name="text"/> names our layout, or may: it can't be read.</summary>
    bool MayName(std::string_view text);

    /// <summary>A game added to Steam by hand, as its shortcuts.vdf has it.</summary>
    struct MCShortcut
    {
        std::string Name;
        /// <summary>The program, without the quotes Steam puts round it, and what it's started with.</summary>
        std::string Program;
        std::string Options;
    };

    /// <summary>The games in <paramref name="bytes"/>, a shortcuts.vdf (Steam's binary form); or why it can't be read.</summary>
    std::expected<std::vector<MCShortcut>, std::string> ReadShortcuts(std::string_view bytes);

    /// <summary>Where everything is.</summary>
    struct MCPlaces
    {
        /// <summary>Steam's folder.</summary>
        std::filesystem::path Steam;
        /// <summary>The player's folder for programs' files (~/.local/share), for the entry and its picture.</summary>
        std::filesystem::path Data;
        /// <summary>The game's file, which Steam starts.</summary>
        std::filesystem::path AppImage;
        /// <summary>The layout and the picture packed with the game.</summary>
        std::filesystem::path Layout;
        std::filesystem::path Picture;
        /// <summary>Whether Steam started this game, so it's there already.</summary>
        bool StartedBySteam = false;
    };

    /// <summary>
    /// The places on this machine, for the game's file <paramref name="appImage"/> with <paramref name="program"/> running
    /// from it; or why there's nothing to set up (no Steam here, no layout packed).
    /// </summary>
    std::expected<MCPlaces, std::string> Places(const std::filesystem::path& appImage,
                                                const std::filesystem::path& program);

    /// <summary>
    /// What Steam starts <paramref name="appImage"/> by, a desktop entry's text with the picture at <paramref
    /// name="picture"/> (empty: none); empty for a path no entry can hold (a line break in it). The game unpacks itself to
    /// start: where Steam starts it, nothing can be mounted.
    /// </summary>
    std::string DesktopEntry(const std::filesystem::path& appImage, const std::filesystem::path& picture);

    /// <summary>The address that asks Steam, running, to add the desktop entry at <paramref name="entry"/>.</summary>
    std::string AddAddress(const std::filesystem::path& entry);

    /// <summary>How Steam is given an address; or why it wasn't.</summary>
    using MCAskSteam = std::function<std::expected<void, std::string>(const std::string& address)>;

    /// <summary>Asks Steam as steamos-add-to-steam does: its mark that the address is this machine's own, then steam itself.</summary>
    std::expected<void, std::string> AskSteam(const std::string& address);

    /// <summary>Whether Steam has the game: an account's shortcut starts its file, or started this copy.</summary>
    bool InSteam(MCUpdateDisk& disk, const MCPlaces& places);

    /// <summary>What a setup did.</summary>
    struct MCSet
    {
        /// <summary>The player has a layout of their own for the game, which stays, in every account that has one.</summary>
        bool PlayersOwn = false;
        /// <summary>Steam was asked to add the game.</summary>
        bool Added = false;
        /// <summary>Steam doesn't have the game, and couldn't be asked to add it.</summary>
        bool NotAdded = false;
    };

    /// <summary>
    /// Puts the layout in Steam and gives it to the game, by the name each account has it under and by <see
    /// cref="GameName"/>, in place of Steam's own where <paramref name="overSteams"/>; then, where <paramref name="ask"/>
    /// is given and no account has the game, asks Steam to add it. Done again it changes nothing, and writes nothing.
    /// </summary>
    /// <returns>What it did, or what failed, for the player; the log says more.</returns>
    std::expected<MCSet, std::string> SetUp(MCUpdateDisk& disk, const MCPlaces& places, bool overSteams,
                                            const MCAskSteam& ask);

    /// <summary>
    /// Takes the layout out of Steam again: the game has Steam's own, or the player's. Its file stays while another entry
    /// names it (the game under a name it no longer has). The game stays in Steam, where the player removes it.
    /// </summary>
    std::expected<void, std::string> TakeOut(MCUpdateDisk& disk, const MCPlaces& places);

    /// <summary>What the menus set the controls up by (<see cref="MCSteamDeckSetup::SetSystem"/>), on the disk.</summary>
    MCSteamDeckSetup::MCSystem MakeSystem(MCPlaces places, MCAskSteam ask);
}
