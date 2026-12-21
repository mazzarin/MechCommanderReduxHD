#pragma once

#include "gui/MCGuiButton.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCGuiRef.h"
#include "iface/MCInterfaceTypes.h"
#include "lib/MCVector3D.h"
#include "platform/MCRegisteredBlock.h"
#include "platform/MCWin32Defs.h"
#include "terrain/MCArtilleryButton.h"
#include "terrain/MCMinimap.h"
#include "terrain/MCToolPalButton.h"
#include "terrain/MCVideoWindow.h"

class MCGuiChatWindow;
class MCGuiEvent;
class MCGuiPort;
class MCGuiScrollTextObject;
class MCGameObject;
class MCMechWarrior;
class MCMover;
struct MCArmorLocation;
struct MCBodyLocation;

/// <summary>
/// The tactical map: the MFD in the corner of the mission screen, with the revealed map, the units, the command
/// palette, the support buttons, and the info/mission/salvage (or chat) pages.
/// </summary>
/// <remarks>
/// Made by <see cref="MCTerrain::Load"/> (<see cref="TacticalMap"/>). Rectangles are (left, top, right, bottom) in the
/// MFD's coordinates.
/// </remarks>
class MCTacticalMap : public MCGuiObject
{
public:
    MCTacticalMap();
    /// <summary>Frees the watcher.</summary>
    ~MCTacticalMap() override;

    /// <summary>Frees the ports and string tables (the base destroys the children).</summary>
    void OnDestroy() override;

    /// <summary>Does nothing (the MFD has a fixed size).</summary>
    void Resize(int32_t w, int32_t h) override {}

    /// <summary>
    /// Port: draws the MFD from its state: the page's background, then its contents (the map, fog, view boxes and
    /// units; or the info page's unit), then the status line. The original's draw rebuilt the info and mission
    /// pages and drew them into the MFD's picture, over what earlier draws had left; the rebuilding is
    /// <see cref="RefreshPage"/> now, and the MFD draws itself whole each frame.
    /// </summary>
    void Draw() override;
    /// <summary>Port: the MFD draws itself each frame.</summary>
    bool DrawsLive() override { return true; }

    /// <summary>
    /// Port: what the original's draw did besides drawing: the info page's colours, weapon list and text, the
    /// mission page's objectives. Run on page and unit changes, and every frame while the MFD shows (OB-177).
    /// </summary>
    void RefreshPage();

    void HandleEvent(MCGuiEvent& event) override;
    /// <summary>
    /// Port-only: on the map page the mouse wheel zooms as the zoom buttons do (up in, down out); on the info,
    /// mission and salvage pages it scrolls the page's text as the page's arrows do.
    /// </summary>
    bool MouseWheel(int32_t steps, int32_t xPos, int32_t yPos) override;

    void Enter() override { MouseInside = true; }

    void Leave() override { MouseInside = false; }

    void Display() override;

    void HideMe(bool hide) override;
    /// <summary>Port-only (Redux HD): puts the MFD away at once, as HideMe's slide leaves it (no sound, no slide).</summary>
    void PlaceHidden();

    /// <summary>
    /// Builds the MFD at (<paramref name="xPos"/>, <paramref name="yPos"/>): the backgrounds, tabs, buttons, pages and
    /// string tables (the battle model's fog and minimap are open by then: MCTerrain opens them).
    /// </summary>
    int32_t Init(int32_t xPos, int32_t yPos);

    /// <summary>
    /// Port-only (Redux HD): the minimap the map page draws, the battle model's (MCBattleModel::Minimap), shared with
    /// MODERN's deck.
    /// </summary>
    MCMinimap& Minimap() const;

    /// <summary>
    /// Converts a world position to tactical-map pixels (rotated 45 degrees): with <paramref name="scrolled"/>, MFD
    /// pixels at the current zoom and scroll; without, pixels of the whole map's 130-pixel square
    /// (<see cref="MCMinimap::WorldToTacMap"/>).
    /// </summary>
    void WorldToTacMap(MCVector3D& pos, bool scrolled) const;

    /// <summary>The inverse of <see cref="WorldToTacMap"/>, standing the point on the ground.</summary>
    void TacMapToWorld(MCVector3D& pos, bool scrolled) const;

    /// <summary>
    /// Port-only (Redux HD): the colour of a match map's third side's dots and sensor rings on the map (SPEC-editor.md,
    /// "The third side") where it fights alongside the home side: the palette's cyan (0, 180, 224), apart from the home
    /// side's green, an enemy's red, an unidentified contact's yellow and the rings' white and red. Nothing takes it on a
    /// map without a third side, so 1998's maps look as they did.
    /// </summary>
    static constexpr uint8_t ThirdSideAllyColor = 0xe4;

    /// <summary>
    /// Port-only (Redux HD): the colour of a match map's third side's dots and sensor rings on the map where it fights
    /// the home side (both teams' enemy, or alongside the other team): the palette's deep orange (244, 116, 0), apart
    /// from an enemy's red and an unidentified contact's yellow (cyan read as a friend). An unidentified contact stays
    /// yellow, whoever's.
    /// </summary>
    static constexpr uint8_t ThirdSideEnemyColor = 0xf5;

    /// <summary>
    /// Port: the map page's per-frame state, which the original updated as it drew the page: the mission timer's
    /// text (once a second), the markers' blink, and the first reveal of the objectives' areas in the fog of war.
    /// </summary>
    void UpdateMapPage();

    /// <summary>Port: draws the info page's unit (what the original's draw drew of it).</summary>
    void DrawInfoPage();

    /// <summary>Switches the MFD page (the battle model's <c>Page</c>).</summary>
    void SetDisplayType(MCTacmapPage type);
    /// <summary>The page the MFD shows: the battle model's.</summary>
    MCTacmapPage DisplayType() const;

    /// <summary>Scrolls the minimap's picture (<see cref="MCMinimap::ScrollMap"/>).</summary>
    void ScrollMap(int32_t dx, int32_t dy);

    /// <summary>The screen area the video window's picture occupies (below its name line).</summary>
    tagRECT GetVideoRect() const;

    /// <summary>Drops salvage that has been destroyed (MCBattleModel::DropWreckedSalvage), then rebuilds the page.</summary>
    void UpdateSalvage();

    /// <summary>Appends the salvage line of <paramref name="obj"/> to the salvage page (MCTacticalInterface::AddSalvage).</summary>
    void AddSalvageString(MCGameObject& obj) const;

    /// <summary>Rebuilds the salvage page's text from the list, keeping the scroll position.</summary>
    void RefreshSalvageList();

    /// <summary>
    /// Shows the unit with part id <paramref name="partId"/> on the info page: the battle model's DATA unit, which it
    /// sets (MCTacticalInterface::SetDataUnit).
    /// </summary>
    void SetID(int32_t partId);

    /// <summary>
    /// The frame of <paramref name="mover"/>'s part diagram drawn under its parts: its dark silhouette (a mech's after
    /// its armor, internal structure and rear outline frames; another unit's after its armor frames).
    /// </summary>
    static int32_t PartSilhouette(const MCMover& mover);

    /// <summary>
    /// The part diagram file (no extension, under the art) the DATA page shows for <paramref name="unit"/>: a mech's
    /// mechrep##, a vehicle's vr##; none for another unit.
    /// </summary>
    static std::optional<std::string> PartDiagramFile(MCGameObject& unit);

    /// <summary>A mech's front armor locations (its first): the front view's; the rest the rear view's.</summary>
    static constexpr int16_t MechFrontArmor = 8;

    /// <summary>A destroyed location's colour in the part diagram, which draws it through the map's colour remap.</summary>
    static constexpr uint8_t DestroyedPartColor = 0x19;
    /// <summary>
    /// The colour the DATA page's part diagram draws a location in for what is left of it: green, yellow, orange or red
    /// by its share left, <see cref="DestroyedPartColor"/> when gone.
    /// </summary>
    static uint8_t ArmorColor(const MCArmorLocation& location);
    static uint8_t BodyColor(const MCBodyLocation& location);
    /// <summary>
    /// The palette colour a part diagram's pixels of value <paramref name="ink"/> are drawn in for a location coloured
    /// <paramref name="color"/> (<see cref="ArmorColor"/>'s, <see cref="BodyColor"/>'s): through its fade palette's row,
    /// or for a destroyed location the map's colour remap (<see cref="DestroyedInk"/>).
    /// </summary>
    static uint8_t PartInk(uint8_t color, uint8_t ink);
    /// <summary>The map's colour remap: a destroyed location's outline dark, any other value 0xff.</summary>
    static uint8_t DestroyedInk(uint8_t ink);
    /// <summary>The effectiveness bar over the diagram: its colour (green, yellow below half, red at a fifth), its length.</summary>
    static uint8_t BarColor(float effectiveness);
    static int32_t BarLength(float effectiveness);

    /// <summary>The PAYLOAD list's headers' colour.</summary>
    static constexpr uint8_t PayloadHeaderColor = 0x1f;

    /// <summary>A line of the DATA page's PAYLOAD list (<see cref="PayloadOf"/>).</summary>
    struct MCPayloadLine
    {
        /// <summary>A range's header, a weapon under it, the equipment's header, an item of it, an ammo with its count.</summary>
        enum class MCKind : uint8_t
        {
            Range,
            Weapon,
            Equipment,
            Item,
            Ammo,
        };

        MCKind Kind = MCKind::Range;
        /// <summary>A header's words, or the weapon's, item's or ammo's abbreviation.</summary>
        std::string Name;
        /// <summary>Its palette colour: red damaged or out, yellow without ammo or under half, green ready.</summary>
        uint8_t Color = 0;
        /// <summary>A range's and its weapons' bracket: short, medium, long.</summary>
        size_t Bracket = 0;
        /// <summary>A Clan weapon (1998 marks it with its bracket's Clan icon).</summary>
        bool Clan = false;
        /// <summary>An ammo's rounds left.</summary>
        int32_t Amount = 0;
    };

    /// <summary>
    /// The DATA page's PAYLOAD list for <paramref name="mover"/>, as 1998's lists it: the weapons by range bracket and
    /// damage under the brackets' headers, the equipment, the ammo; each in its state's colour.
    /// </summary>
    static std::vector<MCPayloadLine> PayloadOf(MCMover& mover);

    /// <summary>
    /// Port-only: with HD art on a sharp screen, the part diagrams of the units with part ids <paramref name="partIds"/>
    /// (the player's, at the mission's start) made ahead as line art off the game's thread, each file read once, so the
    /// DATA page draws any of them as line art from its first frame with none redrawn on the game's thread.
    /// </summary>
    static void MakePartDiagramsAhead(std::span<const int32_t> partIds);

    /// <summary>Makes the command palette match the interface's current mode.</summary>
    void UpdateOrderPalette();

    /// <summary>Selects the info page's data view (0 armor front, 1 rear, 2 payload).</summary>
    void SetDataDisplayMode(char mode, int silent);

    /// <summary>Toggles the zoom palette button.</summary>
    void ToggleZoom();

    /// <summary>Blinks the chat tab: a line came while the chat page isn't on show (MCTacticalInterface::NoteChatLine).</summary>
    void BlinkChatTab();

    /// <summary>
    /// Port-only (Redux HD): "Calling <support>..." held on the status line while support
    /// <paramref name="commandId"/> waits for its target (MCTacticalInterface::SupportEvent).
    /// </summary>
    void ShowCalling(int32_t commandId);
    /// <summary>
    /// Port-only (Redux HD): the world point under screen point (<paramref name="x"/>, <paramref name="y"/>) when it
    /// is on the map's picture with the MAP page up, or none: a support's target there.
    /// </summary>
    std::optional<MCVector3D> MapTarget(int32_t x, int32_t y);
    /// <summary>Port-only (Redux HD): redraws support <paramref name="commandId"/>'s button, or every one's with none.</summary>
    void DrawSupports(std::optional<int32_t> commandId) const;

    /// <summary>Shows or hides the command palette.</summary>
    void TogglePalette();

    /// <summary>
    /// Puts <paramref name="text"/> in the status line (none: the default text), unless a support button holds it.
    /// </summary>
    void ShowStatus(std::optional<std::string> text);

    /// <summary>Lets a support give up the status line (the controller lets the targeting cursor go).</summary>
    void ReleaseStatusLine();

    /// <summary>The zoom-in button's click area, which takes the event whole.</summary>
    tagRECT ZoomInRect{};
    /// <summary>The zoom-out button's click area, which takes the event whole.</summary>
    tagRECT ZoomOutRect{};
    /// <summary>The map area (6, 0x22, 0x87, 0xa3).</summary>
    tagRECT MapRect{};
    /// <summary>A text page's click areas, placed by SetDisplayType: the scroll-up button, the scroll-down one, the
    /// track between.</summary>
    std::array<tagRECT, 3> PageRects{};
    /// <summary>Background of the map page (mfdmwn00.tga).</summary>
    std::unique_ptr<MCGuiPort> MapBackground;
    /// <summary>Background of the info page (mfddwn00.tga).</summary>
    std::unique_ptr<MCGuiPort> InfoBackground;
    /// <summary>Background of the mission page (mfdbwn00.tga).</summary>
    std::unique_ptr<MCGuiPort> MissionBackground;
    /// <summary>Ports of the info page's pilot/passenger pictures.</summary>
    std::array<std::unique_ptr<MCGuiPort>, 4> InfoPorts;
    /// <summary>The tab strip.</summary>
    MCGuiHandle<MCGuiObject> TabStrip;
    /// <summary>The top tab.</summary>
    MCGuiHandle<MCGuiObject> TabTop;
    /// <summary>The bottom tab.</summary>
    MCGuiHandle<MCGuiObject> TabBottom;
    /// <summary>The bottom tab shows its highlighted picture.</summary>
    bool TabHighlighted = false;
    /// <summary>The salvage page.</summary>
    MCGuiHandle<MCGuiScrollTextObject> SalvageText;
    /// <summary>The info/mission page text.</summary>
    MCGuiHandle<MCGuiScrollTextObject> InfoText;
    /// <summary>The pilot video window.</summary>
    MCGuiHandle<MCVideoWindow> VideoWindow;
    /// <summary>The support buttons.</summary>
    std::array<MCGuiHandle<MCArtilleryButton>, 4> ArtilleryButtons;
    /// <summary>The palette toggle button.</summary>
    MCGuiHandle<MCGuiToolButton> PaletteButton;
    /// <summary>The command palette (the last one is the zoom/palette-toggle button).</summary>
    std::array<MCGuiHandle<MCToolPalButton>, 8> ToolButtons;
    /// <summary>The scroll buttons (up, left, down, right) and zoom in/out.</summary>
    std::array<MCGuiHandle<MCGuiButton>, 6> ScrollButtons;
    /// <summary>The command palette frame.</summary>
    MCGuiHandle<MCGuiObject> PaletteFrame;
    /// <summary>The command palette's lower half.</summary>
    MCGuiHandle<MCGuiObject> PaletteBottom;
    /// <summary>The info page's data buttons (armor front, rear, payload).</summary>
    std::array<MCGuiHandle<MCGuiToolButton>, 3> DataButtons;
    /// <summary>Info page scroll markers.</summary>
    MCGuiHandle<MCGuiObject> ScrollUpMarker;
    MCGuiHandle<MCGuiObject> ScrollDownMarker;
    /// <summary>The chat tab's blinkers (multiplayer).</summary>
    MCGuiHandle<MCGuiObject> ChatBlinkerOn;
    MCGuiHandle<MCGuiObject> ChatBlinkerOff;
    /// <summary>The chat window (multiplayer).</summary>
    MCGuiHandle<MCGuiChatWindow> ChatWindow;
    /// <summary>A chat message is unread (the tab blinks).</summary>
    bool ChatPending = false;
    /// <summary>
    /// The part diagram shapes of the info page. Port-only: their frames but the silhouette are line art
    /// (MCHdArt::LineArtSet::PartDiagram, SetPartShapes), cleared before the block goes.
    /// </summary>
    MCRegisteredBlock PartShapes;
    /// <summary>
    /// Port-only: makes <paramref name="shapes"/> (<paramref name="mover"/>'s) the part diagram shapes. With HD art on,
    /// their frames but the silhouette are drawn as line art, smooth strokes at the screen's resolution as the store's
    /// diagrams are (the same files), made ahead off the game's thread on a sharp screen; the shapes shown before have
    /// their frames taken out of the line art first.
    /// </summary>
    void SetPartShapes(MCRegisteredBlock shapes, MCMover& mover);
    /// <summary>The part diagram's colour of each armor location (GetColors).</summary>
    std::array<uint8_t, 11> ArmorColors{};
    /// <summary>The part diagram's colour of each internal structure (body) location (GetColors).</summary>
    std::array<uint8_t, 13> BodyColors{};
    /// <summary>MCPort::Milliseconds of the last salvage page update.</summary>
    uint32_t LastRefreshTime = 0;
    /// <summary>Time of the last timer update (-999 initially).</summary>
    float LastMapTime = -999.0f;
    /// <summary>The status line's text (a hovered button's help), or none for the default text.</summary>
    std::optional<std::string> StatusText;
    /// <summary>A support button holds the status line.</summary>
    bool StatusLocked = false;
    /// <summary>The info page's data view (<see cref="SetDataDisplayMode"/>).</summary>
    char DataDisplayMode = 0;
    /// <summary>The mouse is over the MFD.</summary>
    bool MouseInside = false;
    /// <summary>The map is being dragged.</summary>
    bool MapDragging = false;
    /// <summary>Colour remap for the destroyed parts of the diagram (0xff = unchanged; 0xe6 and 0xe8 map to 0x13).</summary>
    MCRegisteredBlock ColorRemap;
    /// <summary>"Calling ..." text of an armed support button.</summary>
    std::string CallingText;
    /// <summary>The unit status strings of the info page (string table 0x78-0x7b).</summary>
    std::array<std::string, 4> StatusStrings;
    /// <summary>The unit type strings of the info page (string table 0x7c-0x80).</summary>
    std::array<std::string, 5> TypeStrings;

    /// <summary>
    /// Port: the info page's data view backgrounds (mfddwn01.tga home armor, mfddwn02.tga payload, mfddwn03.tga
    /// enemy armor), which the original loaded each time it drew one.
    /// </summary>
    std::array<std::unique_ptr<MCGuiPort>, 3> InfoViewBackgrounds;
    /// <summary>Port: the mission timer as last written (once a second), and whether it is red (time up).</summary>
    std::string MapTimeText;
    bool MapTimeRed = false;
    /// <summary>Port: set once the timer has been written.</summary>
    bool MapTimeShown = false;

    /// <summary>Background of the salvage page: mfdswn01.tga in multiplayer, the mission one in single player.</summary>
    MCGuiPort& SalvageBackground() const
    {
        return _OwnedSalvageBackground != nullptr ? *_OwnedSalvageBackground : *MissionBackground;
    }

private:
    /// <summary>Draws the selected unit's effectiveness bar.</summary>
    void DrawBar();

    /// <summary>Draws the selected unit's armor/payload diagram on the info page.</summary>
    void DrawParts();

    /// <summary>Picks the colours of the part diagram from the unit's damage.</summary>
    void GetColors();

    void DrawPilot(MCMechWarrior& pilot);

    void DrawWeapons() const;

    /// <summary>Draws the map page: the timer, the map, the fog of war, the camera views and the objects.</summary>
    void DrawMapPage();

    /// <summary>The background of the salvage page, owned in multiplayer.</summary>
    std::unique_ptr<MCGuiPort> _OwnedSalvageBackground;

    /// <summary>
    /// Port fix: where the MFD rests out, on its parent: where its slide back out ends (HideMe). Its own, as the original
    /// used the object's home, which MCGuiObject sets to wherever the MFD lies as it's put on the screen or its depth
    /// changes: a map made again away (a save's load, the style's switch) took the place away for its home, and never
    /// came back out.
    /// </summary>
    int32_t _OutX = 0;
    int32_t _OutY = 0;
};

/// <summary>Shows or hides the command palette.</summary>
void TogglePalette();
