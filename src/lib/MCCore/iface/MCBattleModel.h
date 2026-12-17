#pragma once

#include "iface/MCInterfaceTypes.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

enum class MCChatKind : uint8_t;
class MCBaseObject;
class MCGameObject;
class MCGuiPort;
class MCMechWarrior;
class MCMinimap;
class MCMoverGroup;

/// <summary>
/// The battle's salvage list: the salvageable objects, in the order they were added. It refers to them
/// (<c>weak_ptr</c>): one gone from the world reads as none (<see cref="LockObject"/>).
/// </summary>
class MCSalvageList
{
    // Port-only: the save's routines (save/MCSaveFields.h) go through every field.
    friend struct MCSaveFields;

public:
    /// <summary>Adds <paramref name="obj"/> unless it is listed.</summary>
    /// <returns>Whether it was added.</returns>
    bool Add(std::shared_ptr<MCGameObject> obj);

    /// <summary>Removes <paramref name="obj"/>.</summary>
    /// <returns>Whether it was listed.</returns>
    bool Remove(const MCGameObject& obj);

    /// <summary>Whether <paramref name="obj"/> is listed.</summary>
    bool Contains(const MCGameObject& obj) const;

    /// <summary>Removes the objects <paramref name="drop"/> picks (it is given each one's pin, null when gone).</summary>
    void RemoveIf(const std::function<bool(const std::shared_ptr<MCGameObject>&)>& drop);

    /// <summary>Empties the list.</summary>
    void Clear() { _Objects.clear(); }

    size_t size() const { return _Objects.size(); }
    /// <summary>Object <paramref name="index"/> (null once it left the world).</summary>
    std::shared_ptr<MCGameObject> operator[](size_t index) const;
    /// <summary>The objects in order, each pinned (null for one gone from the world).</summary>
    std::vector<std::shared_ptr<MCGameObject>> Pins() const;

private:
    std::vector<std::weak_ptr<MCGameObject>> _Objects;
};

/// <summary>
/// Port-only (Redux HD): one of the player's units with a card: its lance, whether it leads it, whether it is in play.
/// The battle model keeps it; the card shares it (1998 kept these on the cards).
/// </summary>
struct MCForceUnit
{
    /// <summary>The unit's part id.</summary>
    int32_t PartId = 0;
    /// <summary>The unit (none once it left the world), as its card shows it.</summary>
    std::weak_ptr<MCBaseObject> Mover;
    /// <summary>Its lance (0-3), or <see cref="NoLance"/>; indexes the cards' lance colours.</summary>
    int32_t Lance = NoLance;
    /// <summary>Whether it is its lance's point (leader).</summary>
    bool IsPoint = false;
    /// <summary>Whether it is in play (its card shown, counting in its lance).</summary>
    bool Active = false;
};

/// <summary>Port-only (Redux HD): a support's targeting (1998 kept it on its button).</summary>
struct MCSupportArming
{
    /// <summary>Armed: the next click on the map or the active view is its target.</summary>
    bool Armed = false;
    /// <summary>Armed by a key held (MCTacticalInterface::SupportKey) rather than a click.</summary>
    bool KeyArmed = false;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Pause, ending early and marks"): the player who paused a co-op
/// mission for everyone, as a guest's banner names them.
/// </summary>
struct MCPausedBy
{
    /// <summary>Their name as the session has it (UTF-8).</summary>
    std::string Name;
    /// <summary>Their player number: the chat's colour for them (MCChatView::ColourOf).</summary>
    int32_t PlayerNumber = -1;

    bool operator==(const MCPausedBy&) const = default;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Pause, ending early and marks"): a co-op player's mark, a spot
/// on every minimap in their colour for <see cref="MCBattleModel::MarkLife"/>.
/// </summary>
struct MCMapMark
{
    /// <summary>The spot, in world units (its height the ground's).</summary>
    float X = 0.0f;
    float Y = 0.0f;
    /// <summary>The player's number: their colour (MCChatView::ColourOf's, the minimap's nearest).</summary>
    int32_t PlayerNumber = 0;
    /// <summary>When it was made, on this game's steady clock.</summary>
    std::chrono::steady_clock::time_point Made;
};

/// <summary>
/// Port-only (Redux HD): the battle's model, what the battle's interface keeps for the player whichever style draws
/// it (SPEC-menus.md, "The same play in both styles"). The controller owns it (<see cref="MCTacticalInterface::Battle"/>)
/// and clears it as each scenario starts and ends; the views read it.
/// </summary>
/// <summary>A line of the match's chat (<see cref="MCBattleModel::Chat"/>).</summary>
struct MCBattleChatLine
{
    /// <summary>
    /// As 1998's chat formatter takes it: a player's "%fc&lt;colour&gt;name: %fc&lt;colour&gt;text", the game's own
    /// "%fc&lt;colour&gt;text". CLASSIC's chat box shows it so.
    /// </summary>
    std::string Text;
    /// <summary>Its sayer as the session names them (a player's line; "?" for one no longer in it), never its text's.</summary>
    std::optional<std::string> Sender;
    /// <summary>
    /// What its sender's game said it is, a player's line or a notice (MCChatKindOf); none from a game that doesn't say
    /// (1998's, an earlier build's): then by its text, as the lobby's chat reads such lines (MCChatView).
    /// </summary>
    std::optional<MCChatKind> Kind;
};

class MCBattleModel
{
    // Port-only: the save's routines (save/MCSaveFields.h) go through every field.
    friend struct MCSaveFields;

public:
    MCBattleModel();
    /// <summary>Closes the minimap and the fog (<see cref="CloseMinimap"/>, <see cref="CloseFog"/>).</summary>
    ~MCBattleModel();
    MCBattleModel(const MCBattleModel&) = delete;
    MCBattleModel& operator=(const MCBattleModel&) = delete;

    /// <summary>The lances a commander has (and the bar shows).</summary>
    static constexpr size_t NumLances = 4;
    /// <summary>The most units the force holds (1998's mech bar's buttons); a unit past them gets none.</summary>
    static constexpr size_t MaxForce = 12;

    /// <summary>How long a co-op player's mark shows.</summary>
    static constexpr std::chrono::milliseconds MarkLife{5000};

    /// <summary>
    /// Empties the salvage, the force, the lances' links, the supports' targeting, the chat, the DATA page's unit, the
    /// speaker, who paused and the marks (a scenario's start and end); the fog starts and ends with
    /// <see cref="OpenFog"/>.
    /// </summary>
    void Clear();

    /// <summary>
    /// A unit for a card of the unit with part id <paramref name="partId"/>, not yet in the force: <see cref="Force"/>
    /// or <see cref="Reserve"/> takes it once its card is made.
    /// </summary>
    static std::shared_ptr<MCForceUnit> MakeUnit(int32_t partId);
    /// <summary>The unit with a card on the bar with part id <paramref name="partId"/>, or null.</summary>
    std::shared_ptr<MCForceUnit> FindUnit(int32_t partId) const;
    /// <summary>
    /// Port-only: whether part <paramref name="partId"/> is the player's to pick and order: not a unit of the force still
    /// to be found or brought in, whose card is hidden (<see cref="MCForceUnit::Active"/>).
    /// </summary>
    bool Commands(int32_t partId) const;
    /// <summary>Port-only: whether <paramref name="lance"/> has units and all are still to be found or brought in.</summary>
    bool IsHidden(const MCMoverGroup& lance) const;
    /// <summary>
    /// Points <paramref name="unit"/> at its mover, found by its part id, as a card's SetID did where there is no card:
    /// unchanged when none is found, or it isn't a mech, vehicle, elemental or mover.
    /// </summary>
    static void FindMover(MCForceUnit& unit);
    /// <summary>Whether lance <paramref name="lance"/> (0-3) is linked: picked as a whole, not unit by unit.</summary>
    bool IsLinked(int32_t lance) const { return _LanceLinked.at(static_cast<size_t>(lance)); }
    /// <summary>Links lance <paramref name="lance"/> (0-3), or unlinks it.</summary>
    void SetLinked(int32_t lance, bool linked) { _LanceLinked.at(static_cast<size_t>(lance)) = linked; }
    /// <summary>Every lance unlinked, as a mission's new lance icons start (whatever the mission file says).</summary>
    void UnlinkLances() { _LanceLinked = {}; }

    /// <summary>
    /// The supports' command ids in their keys' order (Artillery1-4, 1998's buttons from the left): the small strike,
    /// the large strike, the sensor probe and the camera drone.
    /// </summary>
    static constexpr std::array<int32_t, 4> SupportCommands = {0xf9, 0xf8, 0xfa, 0x204};
    /// <summary>The home commander's strikes left of support <paramref name="commandId"/>, or none for another id.</summary>
    static std::optional<int32_t> StrikesLeft(int32_t commandId);
    /// <summary>The targeting of support <paramref name="commandId"/> (one of <see cref="SupportCommands"/>).</summary>
    MCSupportArming& Support(int32_t commandId) { return _Supports[commandId]; }
    /// <summary>Whether support <paramref name="commandId"/> waits for its target.</summary>
    bool IsArmed(int32_t commandId) const
    {
        const auto found = _Supports.find(commandId);
        return found != _Supports.end() && found->second.Armed;
    }

    /// <summary>
    /// Makes the fog port over the home side's visible bits (<paramref name="side"/> vertices square), a kept frame
    /// surface, and marks the objectives unrevealed, to be marked as big as a map at
    /// <paramref name="revealMetersPerPixel"/> (the tactical map's first zoom) draws them. The terrain opens it as a map
    /// loads, whichever style shows it, and closes it as the map goes.
    /// </summary>
    void OpenFog(int32_t side, float revealMetersPerPixel);
    /// <summary>Drops the fog port, the frame surface first (its pixels are the visible bits').</summary>
    void CloseFog();
    /// <summary>
    /// A map's deck as it starts, whichever style draws it: on its map page, out, the palette away (windows.fit brings
    /// it back), no DATA unit. The terrain calls it as a map loads, after <see cref="OpenFog"/>.
    /// </summary>
    void StartDeck();
    /// <summary>Whether the fog is open: a map is loaded (<see cref="OpenFog"/>).</summary>
    bool IsOpen() const { return FogPort != nullptr; }

    /// <summary>
    /// Opens the minimap over the mission's map picture, at 1x and in 1998's square (MCMinimap::Load). The terrain
    /// opens it as a map loads, after the fog, whichever style shows it, and closes it as the map goes.
    /// </summary>
    void OpenMinimap();
    /// <summary>Drops the minimap.</summary>
    void CloseMinimap();
    /// <summary>The minimap, while a map is loaded (<see cref="OpenMinimap"/>).</summary>
    MCMinimap& Minimap() const { return *_Minimap; }
    /// <summary>Whether the minimap is open (<see cref="OpenMinimap"/>).</summary>
    bool HasMinimap() const { return _Minimap != nullptr; }

    /// <summary>Draws <c>&lt;terrainPath&gt;&lt;name&gt;.gif</c>, the mission's pre-revealed parts, into the fog.</summary>
    void DrawRevealedPicture(std::string_view fileName) const;

    /// <summary>
    /// Once a pending objective with a position exists, marks every objective's area in the fog (byte 0x14, which no
    /// sight check counts as seen, over what it covers), as big as the tactical map's first zoom draws it. Once a
    /// mission, the first frame there is one: the side's sight can't wait on a page (SPEC-menus.md, "The same play in
    /// both styles"). The tactical map calls it as it draws its map page, where 1998 did it, and the controller each
    /// frame the map page doesn't draw (MCTacticalInterface::RevealObjectivesOffMap). Nothing while the fog is closed.
    /// </summary>
    void RevealObjectives();

    /// <summary>
    /// Drops the units wrecked since they were listed: SALVAGE's rule, every half second while it is open in single
    /// player (1998's), whichever style shows it.
    /// </summary>
    void DropWreckedSalvage();

    /// <summary>
    /// What is salvaged, in the order listed: the SALVAGE page shows it, and in single player the results and the
    /// campaign take it as it is left.
    /// </summary>
    MCSalvageList Salvage;

    /// <summary>
    /// The home side's fog as a port: its pixels are the side's visible bits (MCTerrain::HomeVisibleBits), kept as a
    /// frame surface so that what draws into it draws on the GPU too, and the map page samples the GPU's copy.
    /// </summary>
    std::unique_ptr<MCGuiPort> FogPort;

    /// <summary>Set once the objectives' areas are marked in the fog (<see cref="RevealObjectives"/>).</summary>
    bool ObjectivesRevealed = false;

    /// <summary>
    /// The mode the next click's order is given in, set by a click, a key or what the mouse is over
    /// (MCTacticalInterface::SetMode), never by a drawn piece. Kept from one mission to the next until the interface's
    /// start sets <see cref="MCInterfaceMode::None"/>.
    /// </summary>
    MCInterfaceMode Mode = MCInterfaceMode::Unset;
    /// <summary>
    /// Set when the mode was picked for one order only (a command palette button): the parser goes back to
    /// <see cref="MCInterfaceMode::None"/> after sending it.
    /// </summary>
    bool OneShot = false;

    /// <summary>
    /// The force: the units with a card on the bar, in the order their cards were added (a box picks them in this
    /// order, whatever order the cards are drawn in), each shared with its card. Its units are "ours".
    /// </summary>
    std::vector<std::shared_ptr<MCForceUnit>> Force;
    /// <summary>The units whose cards are kept aside (reserve cards), never on the bar.</summary>
    std::vector<std::shared_ptr<MCForceUnit>> Reserve;

    /// <summary>
    /// The deck's page. The deck's state (this, <see cref="DeckHidden"/> and <see cref="PaletteShown"/>) is set as the
    /// deck is made each scenario (MCTacticalMap::Init), then by the player.
    /// </summary>
    MCTacmapPage Page = MCTacmapPage::Map;
    /// <summary>Whether the player put the deck away (CLASSIC's tactical map slides off the screen).</summary>
    bool DeckHidden = false;
    /// <summary>Whether the command palette is open.</summary>
    bool PaletteShown = false;
    /// <summary>Whether the deck is out on its map page, where the speaking pilot's video plays.</summary>
    bool ShowsMapPage() const { return !DeckHidden && Page == MCTacmapPage::Map; }

    /// <summary>
    /// The match's chat, oldest first, every line of it, with its sayer and kind as the lobby's chat keeps them
    /// (MCChatView reads both: a player who types the game's sentence is shown saying it). CLASSIC's chat page shows the
    /// last lines that fit.
    /// </summary>
    std::vector<MCBattleChatLine> Chat;
    /// <summary>A chat line came while the chat page wasn't on show; cleared as the deck or its chat page shows.</summary>
    bool ChatUnread = false;

    /// <summary>
    /// The unit the DATA page shows. Shown another while DATA is open, it keeps the last unit that moves (a building
    /// clicked leaves it); while closed, it takes any (MCTacticalInterface::SetDataUnit).
    /// </summary>
    std::weak_ptr<MCGameObject> DataObject;

    /// <summary>
    /// The pilot whose radio message plays with its video, on the deck's map page (the scenario owns the pilots): its
    /// name heads the video, and its unit blinks on its card and is pointed at on the map. Set and ended by
    /// MCVideoWindow::SetStar.
    /// </summary>
    std::weak_ptr<MCMechWarrior> Speaker;

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Pause, ending early and marks"): on a co-op guest's game, the
    /// host who paused the mission for everyone, while it is paused (MCCoopMission::TakePause); its banner names them.
    /// </summary>
    std::optional<MCPausedBy> PausedBy;

    /// <summary>Port-only: <paramref name="mark"/> on the minimap, in place of its player's last.</summary>
    void AddMark(const MCMapMark& mark);
    /// <summary>Port-only: the marks that still show at <paramref name="now"/>, oldest first; those past go.</summary>
    const std::vector<MCMapMark>& MarksAt(std::chrono::steady_clock::time_point now);
    /// <summary>Port-only: every mark gone (the mission's end).</summary>
    void ClearMarks() { _Marks.clear(); }

private:
    /// <summary>Each lance's link: set by MCTacticalInterface::SetUnit, cleared when its point dies.</summary>
    std::array<bool, NumLances> _LanceLinked = {};
    /// <summary>The objectives' areas' scale: the tactical map's metres per pixel at its first zoom (OpenFog).</summary>
    float _RevealMetersPerPixel = 1.0f;
    /// <summary>The supports' targeting, by command id; one not listed is unarmed.</summary>
    std::map<int32_t, MCSupportArming> _Supports;
    /// <summary>The minimap, while a map is loaded (<see cref="OpenMinimap"/>).</summary>
    std::unique_ptr<MCMinimap> _Minimap;
    /// <summary>The co-op players' marks, oldest first, at most one a player (<see cref="AddMark"/>).</summary>
    std::vector<MCMapMark> _Marks;
};
