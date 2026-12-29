#pragma once

#include "window/WindowSdl.h"

#include "EditorWindow.h"
#include "MapPickTool.h"
#include "MapView.h"
#include "lib/MCOptionalRef.h"
#include "platform/MCSdlHandle.h"

// Port-only (Redux HD): the map in the editor's window on the systems without MFC: MapView drawn into a texture, a pixel
// of the map as many of the screen's as its scale is whole times.

/// <summary>What the map's panel asks of the window it's in.</summary>
class MapPanelOwner
{
public:
    virtual ~MapPanelOwner() = default;
    virtual MapDocument& document() = 0;
    /// <summary>The data of the terrain or overlay picked in Map Features, and of a layout's command.</summary>
    virtual int32_t pickedPiece() = 0;
    virtual int32_t pieceOf(UINT command) = 0;
    /// <summary>Where the pointer is, for the status bar; and how far it's gone since the last click.</summary>
    virtual void showPlace(const PlaceTexts& place) = 0;
    virtual void showDelta(const CString& delta) = 0;
    virtual void showViewOnTactical(const RECT& rect) = 0;
    virtual void mapWasChanged() = 0;
    virtual void tellOfMap(const CString& message) = 0;
    /// <summary>Draws Find's marks over the map's (MapView::drawMoreMarks).</summary>
    virtual void drawFindMarks(const POINT& viewOrigin, HDC dc, const SIZE& size, int32_t zoom) = 0;
    virtual void addFindMarks(DrawnState& state) = 0;
};

class MapPanel final
    : public MapView
    , private EditorWindowHost
{
public:
    MapPanel(SDL_Renderer& renderer, MapPanelOwner& owner);
    ~MapPanel() override;

    /// <summary>Where the panel is in the window's pixels, and how many of them a pixel of the map is, across and down.</summary>
    void setPlace(const SDL_Rect& place, int32_t pixelScale);
    const SDL_Rect& place() const { return _place; }
    bool contains(SDL_FPoint point) const;
    /// <summary>A map was opened: it's shown from its middle.</summary>
    void start();
    /// <summary>The map open goes: nothing of it is kept.</summary>
    void letGo();
    /// <summary>Draws the map in its place; nothing without one.</summary>
    std::expected<void, std::string> draw();
    /// <summary>
    /// Whether it's to be drawn again soon with nothing happening: a drag at its edge scrolls it for as long as it's
    /// held there.
    /// </summary>
    bool keepsMoving() const { return _isScrollingAtEdge; }
    /// <summary>What lies over the map changed: it's drawn again.</summary>
    void drawAgain() { _isStale = true; }

    // The mouse, in the window's pixels.

    /// <summary>
    /// Whether a tool is in use that works where the pointer goes, as the eraser: it needs every move, where a selection
    /// (as in <see cref="MapView::moveTo"/>) and the pointer alone need the last.
    /// </summary>
    bool needsEveryMove() const { return dragging && !isSelecting(); }
    void pointerMoved(SDL_FPoint point, SDL_Keymod held);
    void pointerLeft();
    void pressed(SDL_FPoint point, SDL_Keymod held);
    void released();
    /// <summary>A click for the menu there.</summary>
    /// <returns>The menu; none while a tool is in use.</returns>
    std::optional<PopupMenu> menuAt(SDL_FPoint point, bool isMatch);
    /// <summary>Scrolls by <paramref name="x"/> and <paramref name="y"/> of the window's pixels.</summary>
    void scrolled(float x, float y);
    /// <summary>
    /// Zooms with what is at <paramref name="point"/> staying there, where View > Zoom In and Out keep the middle.
    /// </summary>
    void zoomAt(SDL_FPoint point, bool zoomIn);
    /// <summary>
    /// Whether the map as it was last drawn has the tool's pointer, in the place of the system's: that one is hidden for as
    /// long.
    /// </summary>
    bool showsPointer() const { return map() != nullptr && cursorShows && drawsCursor(); }
    /// <summary>A scroll bar's thumb: where it starts and how long it is, as parts of its track.</summary>
    struct Bar
    {
        float start = 0.0f;
        float length = 1.0f;
    };

    Bar bar(bool isAcross) const;
    /// <summary>Scrolls so that the thumb starts at <paramref name="start"/> of its track.</summary>
    void moveBar(bool isAcross, float start);

    /// <summary>Whether <paramref name="id"/> can come now: in the middle of a stroke few do.</summary>
    bool canTake(UINT id) const { return !dragging || isTakenInUse(id); }
    /// <summary>Does the command; none of the view's says false.</summary>
    bool doCommand(UINT id);
    /// <summary>Whether <paramref name="id"/> is one of the view's.</summary>
    static bool hasCommand(UINT id);
    using MapView::canEditObjects;
    CommandState stateOfCommand(UINT id);
    void pickBuilding(int32_t id, int32_t side) { pickObject(id, side); }
    void pickUnit(int32_t id, int32_t sideAndVariant) { pickMover(id, sideAndVariant); }
    /// <summary>A box changed the map: it's drawn again.</summary>
    void showChanges() { redraw(); }
    void backToSelect() { selectTool(false, ID_TOOLS_SELECT); }
    /// <summary>
    /// A pick on the map for a box, and its end: what was selected before it is again.
    /// </summary>
    /// <returns>Whether it's on: not in the middle of a drag.</returns>
    bool startPicking(int32_t mode, std::unique_ptr<MapPickAsker> asker) { return startPick(mode, std::move(asker)); }
    void endPicking() { doneCommand(); }
    /// <summary>The command of the settings that a double click at <paramref name="point"/> opens (MapView::settingsAt).</summary>
    UINT settingsAt(SDL_FPoint point);
    /// <summary>The unit at <paramref name="point"/> of the window's pixels, and the one last clicked for its menu; null for none.</summary>
    MoverObject* unitAt(SDL_FPoint point) const;
    MoverObject* unitOfMenu() const;
    /// <summary>The building last clicked for its menu, if it has settings.</summary>
    MCOptionalRef<EditorObject> buildingOfMenu() const;
    bool popupHas(UINT id) const { return popupEnables(id); }
    CString settingText() const { return missionSetting(); }
    /// <summary>The middle of cell <paramref name="col"/>, <paramref name="row"/> in the window's pixels.</summary>
    SDL_FPoint pointOfCell(int32_t col, int32_t row) const;

    POINT scrollPosition() override { return _scroll.position; }

protected:
    MapDocument& mapDocument() const override { return _owner.document(); }
    CSize mapArea() const override;
    bool cursorOnMap(POINT& cursor) const override;
    bool drawsCursor() const override;
    void centreCursor() override {}
    void redraw() override { _isStale = true; }
    void redrawNow() override { _isStale = true; }
    void holdMouse(bool hold) override;
    void showScroll(const ViewScroll& scroll) override;
    void showOnTactical(const RECT& rect) override { _owner.showViewOnTactical(rect); }
    void mapChanged() override { _owner.mapWasChanged(); }
    void playClickSound() override {}
    void playWrongSound() override {}
    void tell(const CString& message) override { _owner.tellOfMap(message); }
    void drawMoreMarks(const POINT& viewOrigin, HDC dc, const SIZE& size, int32_t zoom) override
    {
        _owner.drawFindMarks(viewOrigin, dc, size, zoom);
    }

    void addMoreMarks(DrawnState& state) override { _owner.addFindMarks(state); }

    int32_t pickedLook() const override { return _owner.pickedPiece(); }
    int32_t overlayOf(UINT layoutCommand) const override { return _owner.pieceOf(layoutCommand); }

private:
    // EditorWindowHost: the tools' calls.
    void endDrag() override { MapView::endDrag(); }
    CPoint pointer() const override { return toMap(_pointer); }
    int32_t pixelScale() const override { return 1; }
    void scroll(const POINT& delta) override { scrollBy(delta); }
    void zoom(bool zoomIn, const POINT& centre) override;

    CPoint toMap(SDL_FPoint point) const;
    std::expected<void, std::string> paint();

    SDL_Renderer& _renderer;
    MapPanelOwner& _owner;
    SDL_Rect _place = {};
    int32_t _pixelScale = 1;
    ViewScroll _scroll;
    SDL_FPoint _pointer = {};
    SDL_Keymod _held = SDL_KMOD_NONE;
    std::vector<uint8_t> _pixels;
    MCSdlHandle<SDL_Texture> _texture;
    bool _isStale = true;
    bool _isScrollingAtEdge = false;
};
