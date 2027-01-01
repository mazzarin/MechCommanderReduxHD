#pragma once

#include "gui/MCGuiRef.h"
#include "iface/MCInterfaceTypes.h"
#include "lib/MCVector2D.h"
#include "lib/MCOptionalRef.h"
#include "lib/MCVector3D.h"

#include <functional>
#include <memory>
#include <optional>

class MCBaseObject;
class MCBattleDeck;
class MCBattleModel;
class MCCommandParser;
class MCFloatHelp;
class MCFriendlyMechIcon;
class MCGameObject;
class MCGuiCallback;
class MCGuiEvent;
class MCGuiObject;
class MCMechBar;
class MCMechWarrior;
class MCMover;
class MCMoverGroup;
class MCOrderSink;
class MCTacticalOrder;
class MCViewWindow;
struct MCHdMovieHold;
struct MCJumpReach;
struct MCSmackTag;

/// <summary>
/// The player's command interface in a mission: the mech bar, the current selection of movers and lances, the mode,
/// the key bindings and the mouse state over the map. The game has one (<see cref="TacticalInterface"/>), made at
/// start-up and kept until shutdown; a scenario starts and ends it.
/// </summary>
/// <remarks>
/// Original source: <c>iface\iface.cpp</c> (<c>InterfaceObject</c>).
/// <para>
/// Each key binding in <see cref="Keys"/> packs a key code in bits 0-15 and the modifiers the event must carry:
/// <see cref="KeyShift"/>, <see cref="KeyCtrl"/>, <see cref="KeyAlt"/>. Assigning a key code keeps the modifier bits
/// (a bitfield struct in the original).
/// </para>
/// </remarks>
class MCTacticalInterface
{
public:
    /// <summary>
    /// The movers that can be selected at once (kept: a player's force; the multiplayer order and group messages carry
    /// a player's movers as 12 bits).
    /// </summary>
    static constexpr size_t MaxSelectedMovers = 12;
    /// <summary>The lances that can be selected at once (kept: the commander's four lances).</summary>
    static constexpr size_t MaxSelectedLances = 4;
    /// <summary>How far a zoom key press zooms (about four presses from one end to the other).</summary>
    static constexpr float ZoomKeyStep = 1.5f;
    /// <summary>How far a notch of the mouse wheel zooms.</summary>
    static constexpr float ZoomWheelStep = 1.1f;

    /// <summary>An interface with no windows yet (<see cref="Init"/> makes them).</summary>
    MCTacticalInterface();
    /// <summary>Takes down the mech bar, the parser and the floating tags.</summary>
    ~MCTacticalInterface();
    MCTacticalInterface(const MCTacticalInterface&) = delete;
    MCTacticalInterface& operator=(const MCTacticalInterface&) = delete;

    /// <summary>
    /// Makes the mech bar and the twelve floating tags, reads <c>iface.fit</c> (drag distance, scroll speeds, shuffle
    /// frames) and sets the default key bindings.
    /// </summary>
    /// <returns>0, or the ini error.</returns>
    int32_t Init();

    /// <summary>
    /// Every tactical-screen event: keys (modes, map pages, zoom, lances), clicks and drags on the map and the order
    /// they give, and part-object creation/destruction messages.
    /// </summary>
    void HandleEvent(MCGuiEvent& event);
    /// <summary>
    /// The zoom-in key: the camera's view shows <paramref name="factor"/> times fewer lines of the world (eased), down
    /// to the closest zoom, with the original's sound; the tactical map's zoom button follows. (The original switched
    /// the camera between scales 100 and 1.) The mouse wheel zooms without the sound.
    /// </summary>
    static void ZoomIn(float factor = ZoomKeyStep, bool sound = true);
    /// <summary>The zoom-out key, as <see cref="ZoomIn"/>: <paramref name="factor"/> times more lines.</summary>
    static void ZoomOut(float factor = ZoomKeyStep, bool sound = true);

    /// <summary>Makes the command parser, starts the edge scrolling and the lance icons, and takes the player's keys.</summary>
    void StartScenario();

    /// <summary>
    /// Port: takes the player's key bindings (<see cref="MCKeyBindings::Player"/>), with the salvage page's key
    /// swapped for the chat page's in multiplayer unless the player gave it another (StartScenario calls it, and
    /// Preferences' ACCEPT over a mission). Range rings toggled on go when no press can hide them now.
    /// </summary>
    void TakePlayerKeys();
    /// <summary>Drops the selection, parser, buttons, lance icons and reserve icons, and empties the battle model.</summary>
    void EndScenario();

    /// <summary>Port-only (Redux HD): the battle's model, which the views read (SPEC-menus.md).</summary>
    MCBattleModel& Battle() const { return *_Battle; }
    /// <summary>Port-only (Redux HD): the interface style, whether 1998's map, bar and cards are made.</summary>
    MCInterfaceStyle Style() const { return _Style; }
    /// <summary>
    /// Port-only (Redux HD): switches the style at once, mid-battle too: CLASSIC makes the mech bar and, in a battle,
    /// its cards and the tactical map from the battle model; MODERN drops them. What is going on stays: the force, the
    /// picked units, an armed support or order, the open page (SPEC-menus.md).
    /// </summary>
    void SetStyle(MCInterfaceStyle style);
    /// <summary>
    /// Port-only: CLASSIC's cards and tactical map made again from the battle model, which a loaded battle filled.
    /// MODERN's deck reads it each frame.
    /// </summary>
    void RemakeStyle();
    /// <summary>
    /// Port-only (Redux HD): the style switched to the player's (<see cref="InterfaceStyle"/>) when they picked another
    /// since the last call, in Preferences or the pause (a style set otherwise, as the tests' <see cref="SetStyle"/>,
    /// stays until they do). Each battle frame, and as a mission loads.
    /// </summary>
    void FollowStyleSetting();

    /// <summary>
    /// Makes an icon for the mover with part id <paramref name="partId"/>: on the mech bar in lance
    /// <paramref name="lance"/> when <paramref name="onBar"/>, else kept aside as a reserve icon (<see cref="MCMechBar::AddReserveIcon"/>).
    /// </summary>
    void AddMech(int32_t partId, int32_t lance, bool active, bool onBar);
    /// <summary>
    /// Brings a mover's icon into play and re-places the buttons. Port-only: picked with its lance when that is picked, as
    /// the lance's orders go to it from here on.
    /// </summary>
    void ActivateMech(int32_t partId);
    /// <summary>Drops a (dead) mover from the selection, its lance's selection and the parser.</summary>
    void RemoveMech(int32_t partId);
    /// <summary>Redraws the mech bar.</summary>
    void UpdateInterface() const;
    /// <summary>Moves 1998's cards to their places by lance (the mech bar's PlaceButtons), where they are made.</summary>
    void PlaceCards() const;

    /// <summary>
    /// A click on the card of the unit with part id <paramref name="partId"/> (<paramref name="mover"/>): the order
    /// mode's order for it, or with none the unit picked (<paramref name="shift"/> adds it or takes it out). A lance
    /// linked with it as its point calls <paramref name="rehover"/> (the card's hover, the mode now none), as 1998's.
    /// </summary>
    void ClickUnit(int32_t partId, const std::shared_ptr<MCMover>& mover, bool shift,
                   const std::function<void()>& rehover);
    /// <summary>The active view's camera on <paramref name="mover"/>, its tag shown (a card's right click).</summary>
    void FocusUnit(std::shared_ptr<MCBaseObject> mover) const;
    /// <summary>The deck out (from its hidden slide) on <paramref name="page"/>.</summary>
    void ShowPage(MCTacmapPage page) const;
    /// <summary>The deck out on the DATA page of the unit with part id <paramref name="partId"/>.</summary>
    void ShowUnitData(int32_t partId);
    /// <summary>
    /// Makes the unit with part id <paramref name="partId"/> the DATA page's (MCBattleModel::DataObject): the tactical
    /// map, where it is made, shows it and sets it as it loads its pictures.
    /// </summary>
    void SetDataUnit(int32_t partId) const;
    /// <summary>
    /// The cursor over the card of <paramref name="shown"/> in the order mode, or none to leave it as it is (an attack
    /// mode with no armed unit picked). One refit vehicle picked, over a unit needing a refit, sets REFIT: a card
    /// counts as its unit.
    /// </summary>
    std::optional<MCInterfaceCursor> HoverUnitCursor(const std::shared_ptr<MCGameObject>& shown);
    /// <summary>
    /// The mouse came onto <paramref name="shown"/>'s card, in either style: the cursor as over the unit
    /// (<see cref="HoverUnitCursor"/>), unless that leaves it as it is.
    /// </summary>
    void EnterCard(const std::shared_ptr<MCGameObject>& shown);
    /// <summary>
    /// A click on <paramref name="lance"/>'s icon: EJECT, POWER UP and POWER DOWN go to the whole lance; otherwise the
    /// lance is picked (<paramref name="shift"/> adds it or takes it out).
    /// </summary>
    void ClickLance(const std::weak_ptr<MCMoverGroup>& lance, bool shift);

    /// <summary>
    /// Lists <paramref name="obj"/> as salvage when it is a mech (not status 2), a ground vehicle or a building, and not
    /// listed yet; a building in single player plays Betty's line.
    /// </summary>
    /// <returns>Nonzero (-1) when it is (now) listed.</returns>
    int AddSalvage(std::shared_ptr<MCGameObject> obj);
    /// <summary>Takes <paramref name="obj"/> off the salvage list (and rebuilds the page if <paramref name="refresh"/>).</summary>
    /// <returns>Nonzero (-1) when it was listed.</returns>
    int RemoveSalvage(const MCGameObject& obj, int refresh);

    /// <summary>
    /// Port-only (Redux HD): a mission script's printed <paramref name="text"/> in a match, kept and shown as the game's
    /// own line (the original showed it as from "?") and announced as a message; in single player, which has no chat, over
    /// the battlefield (<see cref="MCBattleNotice::Tell"/>; the original showed nothing).
    /// </summary>
    void ShowScriptLine(std::string_view text);
    /// <summary>
    /// A line came in the match's chat: while the chat page isn't on show it is unread (its tab blinks), and the chat
    /// sound plays.
    /// </summary>
    void NoteChatLine();

    /// <summary>
    /// Port-only (Redux HD): marks the objectives' areas in the fog (MCBattleModel::RevealObjectives) unless the
    /// tactical map draws its map page this frame, which marks them as it draws, as 1998's did. Each frame.
    /// </summary>
    void RevealObjectivesOffMap() const;

    bool IsSelected(int32_t partId) const;
    bool IsSelected(const MCMoverGroup& group) const;
    /// <summary>Selects the mover with part id <paramref name="partId"/> (unless it is disabled, or the selection is full).</summary>
    void SelectMech(int32_t partId);
    /// <summary>Selects every player mover on screen.</summary>
    void SelectVisibleMechs();
    /// <summary>
    /// Deselects the mover; a lance it was selected through breaks up, its other movers staying selected on their own.
    /// </summary>
    void DeselectMech(int32_t partId);
    void DeselectEnemy() const;
    /// <summary>Selects a lance: a linked lance as a whole, an unlinked one mover by mover.</summary>
    void SelectLance(std::weak_ptr<MCMoverGroup> group);
    void DeselectLance(std::shared_ptr<MCMoverGroup> group);
    void ClearMechSelection();
    /// <summary>Whether part id <paramref name="partId"/> is one of the player's movers on the mech bar.</summary>
    bool IsOurs(int32_t partId) const;
    /// <summary>
    /// Whether anything is selected; with <paramref name="armed"/>, whether a selected mover is alive with weapons
    /// (can take an attack).
    /// </summary>
    bool AnySelected(bool armed = false) const;

    /// <summary>
    /// Works out what the mouse is over (icon, object, terrain), whether it can be captured, and sets the cursor for
    /// the current mode. <paramref name="event"/> may be null (the per-frame callback).
    /// </summary>
    void UpdateMouseState(MCOptionalRef<MCGuiEvent> event);

    /// <summary>
    /// Calls an artillery strike of <paramref name="strikeType"/> at <paramref name="position"/> (or at
    /// <paramref name="target"/>'s): for the home commander's team when <paramref name="forCommander"/>, else for the
    /// Inner Sphere (or the clans with <paramref name="forClans"/>); in multiplayer it goes over the network. One that
    /// does damage is called only where that team sees.
    /// </summary>
    static void CallStrike(int32_t strikeType, std::optional<MCVector3D> position, std::shared_ptr<MCGameObject> target,
                           bool forCommander, bool forClans, float delay);
    /// <summary>
    /// OB-332 (fixed): a strike <paramref name="caller"/>'s script calls in a match, its own and for its side
    /// (<see cref="::CallUnitStrike"/>), whatever side the script names: 1998's scripts all name the Clans. One that does
    /// damage is called only where that side sees; none where the match has no artillery (or probes), by a game that
    /// isn't the host's, or by the map's script (no caller), which an event calls its strikes for.
    /// </summary>
    static void CallUnitStrike(MCOptionalRef<MCGameObject> caller, int32_t strikeType, const MCVector3D& location,
                               float delay);
    /// <summary>
    /// Port-only (Redux HD): an event for support <paramref name="commandId"/>, as 1998's button took it, whichever
    /// style shows the supports (SPEC-menus.md, "The same play in both styles"). A press takes the mouse and its
    /// release arms the support ("Calling ..." on CLASSIC's status line); the next click calls it where the battlefield
    /// shows or on CLASSIC's map, or lets it go elsewhere; Backspace or Escape coming up lets it go. A spent support's
    /// press only sounds. Any other event goes on to what lies under the mouse, unless that is
    /// <paramref name="from"/>, the object the event reached.
    /// </summary>
    void SupportEvent(int32_t commandId, MCGuiEvent& event, MCGuiObject& from);
    /// <summary>
    /// Port-only (Redux HD): support key <paramref name="index"/> (Artillery1-4) going down arms its support as a
    /// click on 1998's button did, aimed while the key is held; coming up lets it go.
    /// </summary>
    void SupportKey(size_t index, bool down);
    /// <summary>
    /// Port-only (Redux HD): a click on support <paramref name="index"/>'s button in MODERN's bar: armed as a click on
    /// 1998's button armed it, another armed let go first; let go when it is armed.
    /// </summary>
    void ClickSupport(size_t index);
    /// <summary>Port-only (Redux HD): whether support <paramref name="commandId"/> holds the mouse, pressed or armed.</summary>
    bool HoldsSupport(int32_t commandId) const;
    /// <summary>Port-only: whether an armed support holds the mouse, waiting for its target.</summary>
    bool AimsSupport() const;
    /// <summary>
    /// Port-only (Redux HD): the world point on the map shown under screen point (<paramref name="x"/>,
    /// <paramref name="y"/>), CLASSIC's map page's or MODERN's well's; none off it (a support's target).
    /// </summary>
    std::optional<MCVector3D> MapTarget(int32_t x, int32_t y) const;
    /// <summary>
    /// Port-only (Redux HD): the world point under screen point (<paramref name="x"/>, <paramref name="y"/>): on the map
    /// shown (<see cref="MapTarget"/>), else on the battlefield where it shows; none elsewhere (a co-op mark's spot).
    /// </summary>
    std::optional<MCVector3D> SpotUnder(int32_t x, int32_t y) const;
    /// <summary>
    /// Port-only (Redux HD): the minimap zoomed in a step (<paramref name="in"/>) or out, with 1998's sounds (MODERN's
    /// buttons; CLASSIC's map has its own).
    /// </summary>
    void ZoomMinimap(bool in) const;
    /// <summary>Port-only (Redux HD): the picked units' headlights off, or on again if all are off (the LIGHTS key).</summary>
    void ToggleLights() const;
    /// <summary>Port-only (Redux HD): whether MODERN's deck has the mouse (the battle is then over nothing).</summary>
    bool DeckHasMouse() const;
    /// <summary>Port-only (Redux HD; SPEC-menus.md, MODERN): whether MODERN's deck is made, to play a pilot's radio video.</summary>
    bool DeckPlaysRadio() const;
    /// <summary>
    /// Port-only (Redux HD; SPEC-menus.md, MODERN): <paramref name="pilot"/> speaks on the radio, their video
    /// (<paramref name="movie"/>, its HD frames read ahead in <paramref name="held"/> or none) played in MODERN's deck,
    /// top right, until <see cref="EndRadio"/> (CLASSIC's map plays it in its video window).
    /// </summary>
    void PlayRadio(const std::shared_ptr<MCMechWarrior>& pilot, std::unique_ptr<MCSmackTag> movie,
                   std::shared_ptr<const MCHdMovieHold> held);
    /// <summary>Port-only (Redux HD): the radio's message over: MODERN's deck's video ends, its speaker with it.</summary>
    void EndRadio();
    /// <summary>
    /// Port-only (Redux HD): makes MODERN's deck over a loaded battle (MCTerrain, once the minimap is open), when the
    /// style is MODERN and the menus' RmlUi runs.
    /// </summary>
    void MakeModern();
    /// <summary>Port-only (Redux HD): drops MODERN's deck and its minimap.</summary>
    void DropModern();
    /// <summary>
    /// Port-only (SPEC-first-use.md): MODERN's deck's pictures, its model's too, made now (a load, the switch), so
    /// play's frames read and unpack none.
    /// </summary>
    void MakeDeckPictures() const;
    /// <summary>The support whose press or targeting holds the mouse, when one does (<see cref="HoldsSupport"/>).</summary>
    int32_t AimedSupport() const { return _AimedSupport; }
    /// <summary>
    /// Port-only (Redux HD): redraws support <paramref name="commandId"/>'s button where CLASSIC's map shows the
    /// supports, or every one's with none (a strike called).
    /// </summary>
    static void DrawSupports(std::optional<int32_t> commandId = std::nullopt);
    /// <summary>Hides the twelve floating tags.</summary>
    void HideTags();
    /// <summary>Makes the selected <paramref name="movers"/> lance <paramref name="groupId"/> and relinks their icons.</summary>
    void SetUnit(int32_t groupId, std::span<const std::shared_ptr<MCMover>> movers, int32_t pointIndex) const;
    /// <summary>Marks (or unmarks) a mover's icon as its lance's point.</summary>
    void SetPoint(int32_t partId, bool isPoint) const;
    /// <summary>Picks the cursor's direction (<see cref="CursorOffset"/>) from the selection's centre to <paramref name="screenPos"/>.</summary>
    void SetCursorOffset(MCVector2D screenPos);
    /// <summary>Whether the one selected mover, a live refit vehicle, can refit <paramref name="target"/>.</summary>
    bool RefitCheck(std::shared_ptr<MCGameObject> target) const;
    /// <summary>
    /// Whether <paramref name="target"/>, a repair bay of the player's with repair points, can fix the one selected
    /// mover (mech bays fix mechs, vehicle bays vehicles) within 100 units.
    /// </summary>
    bool GetFixedCheck(std::shared_ptr<MCGameObject> target) const;
    /// <summary>The icon of the mover with part id <paramref name="partId"/> (on the bar or in reserve), or null.</summary>
    std::shared_ptr<MCFriendlyMechIcon> GetMechIconFromID(int32_t partId) const;

    /// <summary>
    /// Whether every selected mover still in the fight can jump, and there is one (the tactical map's jump button too).
    /// Original name lost.
    /// </summary>
    bool CanSelectionJump() const;
    /// <summary>
    /// Whether the selection (movers and lances) can jump to <paramref name="position"/>: passable, not onto one of the
    /// player's movers, and within the jump range of every mover still in the fight (from its last queued point with
    /// <paramref name="fromWayPoint"/>). Original name lost.
    /// </summary>
    bool CanSelectionJumpTo(MCVector3D position, std::shared_ptr<MCGameObject> target, bool fromWayPoint) const;
    /// <summary>
    /// Port-only (Redux HD): into <paramref name="jumps"/>, what <see cref="CanSelectionJumpTo"/> checks a jump's length
    /// against with <paramref name="fromWayPoint"/>: each selected unit's reach, and from where (the jump ring's too).
    /// </summary>
    void SelectionJumps(bool fromWayPoint, std::vector<MCJumpReach>& jumps) const;

    /// <summary>Sets the battle model's mode, for more than one order (MCBattleModel::OneShot cleared).</summary>
    void SetMode(MCInterfaceMode mode);
    /// <summary>Port-only (Redux HD): sets the mode for one order only (a command palette button's).</summary>
    void SetOneShotMode(MCInterfaceMode mode);
    /// <summary>The battle model's mode (MCBattleModel::Mode).</summary>
    MCInterfaceMode CurrentMode() const;

    /// <summary>Where the interface's orders go: the game's sink unless a test put its own in.</summary>
    MCOrderSink& Orders() const;
    /// <summary>Sends the orders to <paramref name="sink"/> (null: the game's).</summary>
    void SetOrderSink(std::shared_ptr<MCOrderSink> sink) { _OrderSink = std::move(sink); }

    /// <summary>The binding of <paramref name="command"/>.</summary>
    uint32_t Key(MCKeyCommand command) const { return Keys[static_cast<size_t>(command)]; }

    /// <summary>
    /// Lets go of every held key: the scroll keys, RANGE RINGS, a forced order's, a mode's and a support's (their
    /// key-ups never come once the window loses focus, or go to a menu over the battle). Range rings a press showed stay.
    /// </summary>
    void ReleaseHeldKeys();
    /// <summary>
    /// Port-only: a press of the mouse on the battlefield given up (gui/MCGuiInput's DropPress): its release will give no
    /// order, and the box being drawn is gone, the selection as it was.
    /// </summary>
    void DropPress();

    /// <summary>Restores every live mech bar mover's armour, internal structure, weapons and ammunition (a cheat).</summary>
    void CheatHealAll() const;
    /// <summary>Sets every live mech bar mover's pilot gunnery skill to 120 (a cheat).</summary>
    void CheatDeadEye() const;

    /// <summary>Shows <paramref name="mover"/>'s callsign and name on <paramref name="tag"/> (not yet shown).</summary>
    static void TagMover(MCFloatHelp& tag, MCGameObject& mover);

    /// <summary>The world point under the last map click.</summary>
    MCVector3D MouseWorldPos;
    /// <summary>The key that rotates the camera while held (0x38, alt).</summary>
    int16_t RotateKey = 0;
    /// <summary>The direction the arrow keys scroll the map (0-7 clockwise from up; -1 = none).</summary>
    int32_t ScrollDirection = -1;
    /// <summary>The direction the ctrl+arrow keys scroll the tactical map (-1 = none).</summary>
    int32_t TacScrollDirection = -1;
    /// <summary>Which map scroll keys are held: up, down, left, right (the order of their bindings).</summary>
    std::array<bool, 4> ScrollKeysHeld{};
    /// <summary>Which tactical map scroll keys are held, as <see cref="ScrollKeysHeld"/>.</summary>
    std::array<bool, 4> TacScrollKeysHeld{};
    /// <summary>How many frames the mech bar's buttons take to dance into place (<c>Shuffle Frames</c>, 15).</summary>
    int16_t ShuffleFrames = 0;
    /// <summary>
    /// Whether the object under the mouse can be captured: capturable, in sight, not the player's, and the mode is
    /// none or run (<see cref="UpdateMouseState"/>).
    /// </summary>
    bool CanCapture = false;
    /// <summary>Whether that capture is blocked (the object has a capture blocker against the player).</summary>
    bool CaptureBlocked = false;
    /// <summary>The cursor's direction variant, from <see cref="SetCursorOffset"/>.</summary>
    int32_t CursorOffset = 0;
    std::unique_ptr<MCCommandParser> CommandParser;
    /// <summary>The mech bar (a child of the screen window, made by <see cref="Init"/>).</summary>
    MCGuiHandle<MCMechBar> MechBar;
    /// <summary>How far the mouse must move with a button down to start a drag (<c>Drag Distance</c>).</summary>
    int16_t DragDistance = 10;
    /// <summary><c>Scroll Speed</c>.</summary>
    int16_t ScrollSpeed = 4;
    /// <summary><c>Tac Scroll Speed</c>.</summary>
    int16_t TacScrollSpeed = 1;
    /// <summary><c>Scroll Start</c>: the delay before edge scrolling starts.</summary>
    int16_t ScrollStart = 500;
    /// <summary>Part ids of the selected movers.</summary>
    std::vector<int32_t> SelectedMovers;
    /// <summary>The selected lances.</summary>
    std::vector<std::weak_ptr<MCMoverGroup>> SelectedLances;
    /// <summary>Where the left button went down (screen), to tell a click from a drag.</summary>
    float MouseDownX = 0.0f;
    float MouseDownY = 0.0f;
    /// <summary>Whether the left button is down on the map.</summary>
    bool MouseDown = false;
    /// <summary>What the mouse is over.</summary>
    MCMouseTarget MouseTarget = MCMouseTarget::NotYetUpdated;
    /// <summary>The object (or icon's mover) under the mouse.</summary>
    std::weak_ptr<MCBaseObject> MouseObject;
    /// <summary>The enemy selected as the target.</summary>
    std::weak_ptr<MCGameObject> SelectedEnemy;
    /// <summary>The key bindings by <see cref="MCKeyCommand"/>, packed as described in the class remarks.</summary>
    std::array<uint32_t, NumKeyCommands> Keys{};
    /// <summary>Whether the tactical map's large view is held up (<see cref="MCKeyCommand::HoldTacticalMap"/>).</summary>
    bool TacMapShown = false;
    /// <summary>Port-only (Redux HD): whether RANGE RINGS is held (<see cref="MCKeyCommand::RangeRings"/>).</summary>
    bool RangeRingsHeld = false;
    /// <summary>
    /// Port-only (Redux HD): whether a press of RANGE RINGS has the rings on where it toggles them (iface/MCRangeRings.h);
    /// off as each mission starts, a loaded one too, and once another setting is accepted.
    /// </summary>
    bool RangeRingsOn = false;
    /// <summary>The floating tags shown over movers (kept: one per mover of a full force).</summary>
    std::array<MCGuiHandle<MCFloatHelp>, MaxSelectedMovers> FloatingTags;
    /// <summary>Whether a forced-order key is held: the next click's order is queued.</summary>
    bool ForcingOrder = false;
    /// <summary>
    /// Port-only (Redux HD): the scan code of the key held that began <see cref="ForcingOrder"/>, whose release ends it
    /// whatever modifiers are held by then.
    /// </summary>
    int16_t ForcingKey = 0;
    /// <summary>The forced order a click gives where the mouse is now.</summary>
    MCForcedOrder ForcedOrder = MCForcedOrder::None;
    /// <summary>The map view a selection box is being dragged on, or null.</summary>
    std::weak_ptr<MCViewWindow> DragTarget;

private:
    // Port-only: the save's routines (save/MCSaveFields.h) go through every field.
    friend struct MCSaveFields;
    /// <summary>Makes the mech bar along the screen's bottom, hidden until a scenario starts.</summary>
    void MakeMechBar();
    /// <summary>Makes 1998's interface: the mech bar and, in a battle, its cards and the tactical map, from the model.</summary>
    void MakeClassic();
    /// <summary>Drops 1998's interface: the bar, its cards and the tactical map (and the pilot's movie in it).</summary>
    void DropClassic();
    /// <summary>Port-only: makes the force's units' part diagrams ahead as line art, for the DATA page.</summary>
    void MakeOwnPartDiagrams() const;
    /// <summary>Port-only (Redux HD): makes <see cref="_SupportAim"/>, hidden, on the screen window.</summary>
    void MakeSupportAim();
    /// <summary>Support <paramref name="commandId"/> takes the mouse until its target's click (1998's button took it).</summary>
    void HoldSupport(int32_t commandId);
    /// <summary>Support <paramref name="commandId"/>'s targeting click at screen point (<paramref name="x"/>, <paramref name="y"/>).</summary>
    void AimSupport(int32_t commandId, int32_t x, int32_t y);
    /// <summary>A support's targeting over: CLASSIC's status line and the cursor let go.</summary>
    static void ReleaseSupportLine();
    /// <summary>
    /// Port-only (Redux HD): whether screen point (<paramref name="x"/>, <paramref name="y"/>) is where the battlefield
    /// shows: the active view, or CLASSIC's mech bar over it.
    /// </summary>
    bool OverBattlefield(int32_t x, int32_t y) const;
    /// <summary>
    /// Port-only: the ground under screen point (<paramref name="x"/>, <paramref name="y"/>) of the battlefield, on the
    /// view's world surface through its zoom; none without a view or camera there.
    /// </summary>
    static std::optional<MCVector3D> GroundUnder(int32_t x, int32_t y);

    /// <summary>The battle's model (<see cref="Battle"/>), kept from start-up to shutdown.</summary>
    std::unique_ptr<MCBattleModel> _Battle;
    /// <summary>
    /// Port-only (Redux HD): what holds the mouse while a support is pressed or armed, whichever style shows the
    /// supports: a hidden child of the screen window that hands its events to <see cref="SupportEvent"/>.
    /// </summary>
    MCGuiHandle<MCGuiObject> _SupportAim;
    /// <summary>The support whose press or targeting <see cref="_SupportAim"/> holds the mouse for.</summary>
    int32_t _AimedSupport = 0;
    /// <summary>Port-only (Redux HD): MODERN's deck, while a battle shows in MODERN.</summary>
    MCGuiHandle<MCBattleDeck> _Deck;
    /// <summary>The interface style (<see cref="Style"/>).</summary>
    MCInterfaceStyle _Style = MCInterfaceStyle::Classic;
    /// <summary>The player's style when <see cref="FollowStyleSetting"/> last looked.</summary>
    MCInterfaceStyle _StylePicked = MCInterfaceStyle::Classic;
    /// <summary>A key going down: the mode, map page, zoom, scroll or lance it picks.</summary>
    void HandleKeyDown(MCGuiEvent& event);
    /// <summary>A key coming up: forced orders end, scrolling stops, held keys act (lance links, artillery).</summary>
    void HandleKeyUp(MCGuiEvent& event);
    /// <summary>A mouse event on the map: a click's order, a forced order, or a selection box.</summary>
    void HandleMouse(MCGuiEvent& event);
    /// <summary>The order a click gives, by what it is on (<see cref="MouseTarget"/>) and the mode.</summary>
    void HandleClick(MCGuiEvent& event);
    /// <summary>Sends <paramref name="order"/> as a forced order to the selected movers' pilots (and the server).</summary>
    void QueueForcedOrder(MCTacticalOrder& order);
    /// <summary>
    /// Port-only (Redux HD): the mouse taken off the battle (a menu over it or MODERN's deck has it): it's over nothing,
    /// nothing is named, lit in the bar or shows its health bar. The pointer stays as it was.
    /// </summary>
    void MouseOffBattle();
    /// <summary>No building shows its health bar for the mouse any more (<see cref="_HighlightedObject"/>).</summary>
    void DropHighlight();
    /// <summary>Picks the cursor for the mode over what the mouse is on (<see cref="UpdateMouseState"/>'s end).</summary>
    void UpdateCursor(MCGuiObject& window, MCVector2D mousePos);
    /// <summary>The cursor over an ally or a plain spot, by the mode.</summary>
    void PlainCursor(MCGuiObject& window, MCVector2D mousePos);

    /// <summary>The order sink a test put in, or null for the game's.</summary>
    std::shared_ptr<MCOrderSink> _OrderSink;
    /// <summary>The edge-scrolling callback (<c>ScrollScreen</c>), live during a mission.</summary>
    std::shared_ptr<MCGuiCallback> _ScrollCallback;
    /// <summary>
    /// The building, turret, gate or terrain object the mouse last highlighted (<c>setSelected(1)</c>); unhighlighted
    /// when the mouse leaves it.
    /// </summary>
    std::weak_ptr<MCGameObject> _HighlightedObject;
};

/// <summary>The game's tactical interface (null before start-up makes it).</summary>
std::shared_ptr<MCTacticalInterface> TacticalInterface();

/// <summary>
/// Port-only (Redux HD): whether a battle is on: a map loaded, its fog open in the battle model, whichever style shows
/// it (where the game's code asked whether the tactical map was made).
/// </summary>
bool BattleOpen();

/// <summary>Per-frame callback: updates the mouse state once the mission is past its first turn.</summary>
void UpdateMouseStateCallback();

/// <summary>
/// The cursor's owner line for <paramref name="unit"/> in a match (its tag's last line): the name of the network player
/// whose mover roster holds it, or an empty string; Port-only (Redux HD): the map's third side's name for one of its
/// units (MCMatchFeature::Renegades), by its commander (MCForces::RenegadesCommander), whichever team it fights alongside.
/// The player's name is in the game fonts' characters (MCFontGlyphs::TextOf).
/// </summary>
std::string MCOwnerLineName(MCMover& unit);
