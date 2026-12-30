#include "stdafx.h"
#include "MapView.h"
#include "BrushTool.h"
#include "BuildingSettingsEdit.h"
#include "ControlLink.h"
#include "DamageTool.h"
#include "DropZoneEdit.h"
#include "EditorObject.h"
#include "EditorTile.h"
#include "GroupAction.h"
#include "HillTool.h"
#include "LinkTool.h"
#include "MapDocument.h"
#include "MapOverlay.h"
#include "MapPickTool.h"
#include "MapProblems.h"
#include "MoverObject.h"
#include "ObjectCopy.h"
#include "ObjectLibrary.h"
#include "ObjectSettingsAction.h"
#include "OverlayTools.h"
#include "PasteTool.h"
#include "PlaceMoverTool.h"
#include "RotateTool.h"
#include "SelectTool.h"
#include "SprayTreesTool.h"
#include "TileLibrary.h"
#include "ToolFactory.h"
#include "UndoList.h"
#include "VertexTool.h"
#include "ViewTools.h"
#include "X87Extended.h"
#include "resource.h"

#include <array>
#include <bit>
#include <memory>
#include <optional>
#include <utility>

float viewZoom = 0.5f;

namespace
{
    /// <summary>How near an edge the cursor scrolls the view during a drag, and how far a scroll step goes.</summary>
    inline constexpr int32_t SCROLL_STEP = 0x18;
    /// <summary>Added to the map's extent for the scroll ranges.</summary>
    inline constexpr int32_t SCROLL_MARGIN = 0x14;
    /// <summary>The zooms above which the full-size and the middle tiles are drawn.</summary>
    inline constexpr double FULL_ZOOM = 0.99;
    inline constexpr double MIDDLE_ZOOM = 0.49;
    /// <summary>The colour the bitmap is cleared to before drawing.</summary>
    inline constexpr int BACKGROUND_COLOR = 0x10;
    /// <summary>The tactical map's scale and the rotation of the view into it (0x004fc128, 0x004fc130, 0x004fc138).</summary>
    const double TACTICAL_SCALE = std::bit_cast<double>(0x4000f876ccdf6b99ull);
    const double MINUS_HALF_SQRT2 = std::bit_cast<double>(0xbfe6a09e667f3a21ull);
    const double HALF_SQRT2 = std::bit_cast<double>(0x3fe6a09e667f3a21ull);
    /// <summary>The tactical map's pixels back to map units across and down (0x004fc178, 0x004fc170).</summary>
    const double TACTICAL_X_SCALE = std::bit_cast<double>(0x3fde2b7dddfefca0ull);
    const double TACTICAL_Y_SCALE = std::bit_cast<double>(0x3fd5555555555555ull);

    /// <summary>The select cursor's hot spot (the default cursor's).</summary>
    inline constexpr int32_t SELECT_CURSOR_HOT_X = 10;
    inline constexpr int32_t SELECT_CURSOR_HOT_Y = 4;
    /// <summary>The cursor moves at least this far (in either direction) for a mouse message to count.</summary>
    inline constexpr int32_t MOUSE_SLOP = 2;
    /// <summary>The game's map units per editor tile (a tile is <c>tileWorldWidth</c> wide in the editor).</summary>
    inline constexpr int32_t GAME_TILE_SIZE = 0x9e;
    /// <summary>The game's elevation units per editor elevation step, as a factor of <c>elevationScale</c> (0x004fc158).</summary>
    inline constexpr double GAME_ELEVATION_SCALE = 28.0;
    /// <summary>Metres per game tile in the X and Y panes (0x004fc150), and per game elevation unit (0x004fc148).</summary>
    inline constexpr double METRES_PER_TILE = 3.5;
    const double METRES_PER_ELEVATION = std::bit_cast<double>(0x3fe9249249249249ull);
    /// <summary>The click's map position's scale to the game's units (0x004fc140).</summary>
    const double MEASURE_SCALE = std::bit_cast<double>(0x3fe9ec8e951033d9ull);
    /// <summary>The messages when a step can't be undone or redone.</summary>
    inline constexpr UINT UNDO_FAILED = 0xe003;
    inline constexpr UINT REDO_FAILED = 0xe004;
    /// <summary>The message when a palette button couldn't paint all of the selection.</summary>
    inline constexpr UINT PAINT_FAILED = 0xe005;
    /// <summary>The zooms below which Zoom Out and from which Zoom In are off (0x004fc160, 0x004fc168).</summary>
    inline constexpr double SMALLEST_ZOOM = 0.26;
    inline constexpr double LARGEST_ZOOM = 1.0;
    /// <summary>The sides an object can be on.</summary>
    inline constexpr int32_t NEUTRAL_SIDE = 0;
    inline constexpr int32_t ENEMY_SIDE = 1;
    inline constexpr int32_t PLAYER_SIDE = 2;
    /// <summary>Port-only (Redux HD): a match map's third side (MCMapSide::Third).</summary>
    inline constexpr int32_t THIRD_SIDE = 3;
    /// <summary>A side's drop zones beyond which its Drop Zones is off.</summary>
    inline constexpr int32_t MAX_DROP_ZONES = 2;
    /// <summary>The longest status text the views load (a 32-byte buffer).</summary>
    inline constexpr int STATUS_FORMAT_SIZE = 0x20;
    /// <summary>The Raise and Lower tools' steps (0x004faed4, 0x004faed8).</summary>
    inline constexpr int32_t RAISE_STEP = 1;
    inline constexpr int32_t LOWER_STEP = -1;
    /// <summary>The Erase tool's cursor hot spot.</summary>
    inline constexpr int32_t ERASE_HOT_X = 4;
    inline constexpr int32_t ERASE_HOT_Y = 0x1a;
    /// <summary>The Erase tool erases whatever overlay it finds.</summary>
    inline constexpr int32_t ANY_OVERLAY = -1;
    /// <summary>The Rotate tool turns by one frame (0x004fac9c).</summary>
    inline constexpr int32_t ROTATE_STEP = 1;
    /// <summary>The last object and mover commands the Left and Right keys step through.</summary>
    inline constexpr int32_t LAST_OBJECT_COMMAND_LEFT = 0x98;
    inline constexpr int32_t LAST_OBJECT_COMMAND_RIGHT = 0x97;
    inline constexpr int32_t LAST_MOVER_COMMAND = 0xfa;
    /// <summary>The Left and Right keys step a place tool's object by one frame.</summary>
    inline constexpr int32_t FRAME_STEP = 1;
    /// <summary>"None" in the palette's messages.</summary>
    inline constexpr int32_t NO_PICK = -1;
    /// <summary>
    /// The object ids of the player's drop zone (frame 0) and of a match's team 2's (its frame in the high word).
    /// </summary>
    inline constexpr uint32_t DROP_ZONE_ID = 2;
    inline constexpr uint32_t TEAM_2_DROP_ZONE_ID = 1 << 16 | 2;
    /// <summary>The command of no tool (32834).</summary>
    inline constexpr int32_t NO_TOOL_COMMAND = -1;

    /// <summary>A status format string (at most 31 characters, as the original's buffer holds).</summary>
    CString statusFormat(UINT id)
    {
        CString format;
        format.LoadString(id);
        return format.Left(STATUS_FORMAT_SIZE - 1);
    }

    // Port-only: Mission > Time of Day's commands follow MissionTimeOfDay's order.
    static_assert(ID_MISSION_TIME_OF_DAY_DUSK - ID_MISSION_TIME_OF_DAY_DAY ==
                      static_cast<int32_t>(MissionTimeOfDay::Dusk) &&
                  ID_MISSION_TIME_OF_DAY_NIGHT - ID_MISSION_TIME_OF_DAY_DAY ==
                      static_cast<int32_t>(MissionTimeOfDay::Night));

    /// <summary>Port-only: the time of day a Mission > Time of Day command, <paramref name="id"/>, sets.</summary>
    MissionTimeOfDay timeOfDayCommanded(UINT id)
    {
        return MissionTimeOfDayOf(static_cast<int32_t>(id - ID_MISSION_TIME_OF_DAY_DAY));
    }

    /// <summary>Port-only: the weather a Mission > Weather command, <paramref name="id"/>, sets: clear for another.</summary>
    const MissionWeather& weatherCommanded(UINT id)
    {
        const auto found = std::ranges::find(MISSION_WEATHERS, id, &MissionWeather::command);
        return found != MISSION_WEATHERS.end() ? *found : MISSION_WEATHERS.front();
    }

    /// <summary>
    /// Port-only: sets a mission's setting from the Mission menu (its time of day, its weather) to
    /// <paramref name="value"/>, and marks <paramref name="document"/> changed if it was another.
    /// </summary>
    template <typename Setting> void setMissionSetting(Setting& setting, Setting value, MapDocument& document)
    {
        if (setting != value)
        {
            setting = value;
            document.SetModifiedFlag(TRUE);
        }
    }

    /// <summary>A step's item, "Undo Placement"; empty, and off, when <paramref name="can"/>'t.</summary>
    CommandState stepState(bool can, const std::string* name, UINT format)
    {
        CommandState state{.isEnabled = can};

        if (can && name != nullptr)
        {
            state.text.Format(format, name->c_str());
        }

        return state;
    }
}

CString commandName(UINT id)
{
    CString prompt;
    prompt.LoadString(id);
    return prompt.Mid(prompt.Find('\n') + 1);
}

MapView::MapView() : defaultCursor(IDB_SELECT_CURSOR, SELECT_CURSOR_HOT_X, SELECT_CURSOR_HOT_Y)
{
    tool = new SelectTool(false);
}

void MapView::mapExtent(int32_t* left, int32_t* right, int32_t* top, int32_t* bottom)
{
    EditorMap* map = mapDocument().map;
    const int32_t across = map->maxRow;
    const int32_t down = map->maxCol;
    *left = 0x7fffffff;
    *right = -0x7fffffff;
    *top = 0x7fffffff;
    *bottom = -0x7fffffff;
    // Original behaviour: a vertex outside the map keeps the position of the one before.
    int32_t x = 0;
    int32_t y = 0;

    for (int32_t col = 0, row = down >> 1; col < across >> 1; col++, row--)
    {
        map->getVertexView(col, row, &x, &y);
        *top = (std::min)(*top, y);
    }

    for (int32_t col = across >> 1, row = down; col < across; col++, row--)
    {
        map->getVertexView(col, row, &x, &y);
        *bottom = (std::max)(*bottom, y);
    }

    for (int32_t col = 0, row = down >> 1; col < across >> 1; col++, row--)
    {
        map->getVertexView(col, row, &x, &y);
        *left = (std::min)(*left, x);
    }

    for (int32_t col = across >> 1, row = 0; col < across; col++, row++)
    {
        map->getVertexView(col, row, &x, &y);
        *right = (std::max)(*right, x);
    }
}

void MapView::scrollTo(const POINT& position)
{
    redraw();
    EditorMap* map = mapDocument().map;

    if (map == nullptr)
    {
        return;
    }

    const int32_t across = map->maxRow;
    const int32_t down = map->maxCol;
    // The corners' view positions give the scroll bars' pages.
    int32_t topLeftX = 0;
    int32_t topLeftY = 0;
    int32_t topRightX = 0;
    int32_t topRightY = 0;
    int32_t bottomRightX = 0;
    int32_t bottomRightY = 0;
    int32_t bottomLeftX = 0;
    int32_t bottomLeftY = 0;
    map->getVertexView(0, 0, &topLeftX, &topLeftY);
    map->getVertexView(across, 0, &topRightX, &topRightY);
    map->getVertexView(across, down, &bottomRightX, &bottomRightY);
    map->getVertexView(0, down, &bottomLeftX, &bottomLeftY);
    int32_t left;
    int32_t right;
    int32_t top;
    int32_t bottom;
    mapExtent(&left, &right, &top, &bottom);
    const CSize client = mapArea();
    const int32_t originX = left - tileWorldWidth * 2;
    const int32_t originY = top - tileWorldHeight * 2;
    const int32_t rangeX = right + (tileWorldWidth * 2 - client.cx) - originX + SCROLL_MARGIN;
    const int32_t rangeY = bottom + (tileWorldHeight * 2 - client.cy) - originY;
    const auto clamp = [](int32_t value, int32_t limit) { return value > limit ? limit : (value < 0 ? 0 : value); };
    const int32_t positionX = clamp(position.x, rangeX);
    const int32_t positionY = clamp(position.y, rangeY + SCROLL_MARGIN);
    origin = {positionX + originX, positionY + originY};

    // The view's rectangle on the tactical map: its corners on the map, turned 45 degrees and scaled.
    using X = X87Extended;
    const int32_t halfHeight = ((down + 1) >> 1) * tileWorldHeight;
    int32_t mapX;
    int32_t mapY;
    int32_t mapZ;
    map->viewToMap(origin.x, origin.y, &mapX, &mapY, &mapZ);
    RECT rect;
    const float fromTop = (X(halfHeight) + X(-mapY)).toFloat();
    const X turned = X(mapX) * X(HALF_SQRT2);
    rect.left = static_cast<int32_t>(
        ((turned - X(fromTop) * X(MINUS_HALF_SQRT2)) * (X(TACTICAL_SCALE) / X(tileWorldWidth))).truncate());
    rect.top = static_cast<int32_t>(
        ((turned - X(fromTop) * X(HALF_SQRT2)) * (X(TACTICAL_SCALE) / X(tileWorldHeight))).truncate());
    map->viewToMap(origin.x + client.cx, origin.y + client.cy, &mapX, &mapY, &mapZ);
    const X scaledX = X(mapX) * (X(TACTICAL_SCALE) / X(tileWorldWidth));
    const float scaledFromTop = ((X(halfHeight) + X(-mapY)) * (X(TACTICAL_SCALE) / X(tileWorldHeight))).toFloat();
    const X turnedEnd = scaledX * X(HALF_SQRT2);
    rect.right = static_cast<int32_t>((turnedEnd - X(scaledFromTop) * X(MINUS_HALF_SQRT2)).truncate());
    rect.bottom = static_cast<int32_t>((turnedEnd - X(scaledFromTop) * X(HALF_SQRT2)).truncate());

    showOnTactical(rect);
    showScroll({.range = {rangeX, rangeY},
                .page = {(topRightX - bottomLeftX) / (across >> 1), (bottomRightY - topLeftY) / (down >> 1)},
                .position = {positionX, positionY}});
}

EditorMap* MapView::map() const
{
    return mapDocument().map;
}

bool MapView::anythingSelected() const
{
    return map()->tilesSelected || anyObjectSelected();
}

bool MapView::anyObjectSelected() const
{
    const EditorMap& editorMap = *map();
    const auto selected = [](const std::list<EditorObject*>& list)
    { return std::any_of(list.begin(), list.end(), [](const EditorObject* object) { return object->selected; }); };
    return selected(editorMap.objects) || selected(editorMap.movers) || selected(editorMap.dropZones);
}

bool MapView::editsSelection() const
{
    // EB-212 fixed: in the original these commands take their tools, and let what is selected go, with the Select tool a
    // map starts with, till another tool was used. The object clicked there is what they are for.
    return selectMode ? anythingSelected() : toolCommand == ID_TOOLS_SELECT && anyObjectSelected();
}

bool MapView::canEditObjects() const
{
    return map() != nullptr && !dragging && !toolsPaused() && !isSettingObjectives() &&
           toolCommand != ORDERS_PATH_COMMAND;
}

bool MapView::mayEditSelection()
{
    if (canEditObjects())
    {
        return true;
    }

    playWrongSound();
    return false;
}

bool MapView::canCopyObjects() const
{
    return canEditObjects() && ObjectCopy::anySelectedOn(*map());
}

bool MapView::canPasteObjects() const
{
    return canEditObjects() && mapDocument().copiedObjects != nullptr;
}

bool MapView::canPasteWithoutGround() const
{
    if (!canPasteObjects())
    {
        return false;
    }

    const ObjectCopy& copy = *mapDocument().copiedObjects;
    return !copy.tiles().empty() && copy.hasMoreThanGround();
}

void MapView::startPaste(std::shared_ptr<const ObjectCopy> copy, UINT command)
{
    playClickSound();
    delete tool;
    tool = new PasteTool(*map(), std::move(copy), commandName(command), command != ID_EDIT_PASTE_NO_GROUND);
    selectMode = false;
    toolCommand = ID_EDIT_PASTE;
    refreshEnabling = true;
    redraw();
}

void MapView::finishPaste(const CString& message)
{
    delete tool;
    tool = new SelectTool(false);
    selectMode = true;
    toolCommand = ID_TOOLS_SELECT;
    refreshEnabling = true;

    if (!message.IsEmpty())
    {
        tell(message);
    }
}

void MapView::useTool(EditorMap& editorMap, int32_t x, int32_t y, ToolKeys keys)
{
    _usingTool = true;
    canApply = tool->canApply(editorMap, x, y, keys);

    if (canApply)
    {
        tool->apply(editorMap, x, y, keys);

        // At the last zoom its pointer says so at once, not as it next moves.
        if (toolCommand == ID_TOOLS_ZOOM_IN || toolCommand == ID_TOOLS_ZOOM_OUT)
        {
            canApply = tool->canApply(editorMap, x, y, keys);
        }
    }

    _usingTool = false;

    if (std::exchange(_endAfterUse, false) && dragging)
    {
        endDrag();
    }
}

void MapView::finishStroke()
{
    if (dragging)
    {
        endDrag();
    }
}

void MapView::endDrag()
{
    if (_usingTool)
    {
        holdMouse(false);
        _endAfterUse = true;
        return;
    }

    EditorAction* action = tool->end();

    if (action != nullptr)
    {
        undoList->push(action);
    }

    dragging = false;
    holdMouse(false);
    mapChanged();
    redraw();

    if (const auto* paste = dynamic_cast<const PasteTool*>(tool); paste != nullptr && action != nullptr)
    {
        finishPaste(paste->clearedOrdersText());
    }
}

void MapView::vertexCommand(int32_t command, int32_t step)
{
    playClickSound();

    if (toolCommand == command)
    {
        selectTool(false, ID_TOOLS_SELECT);
        return;
    }

    if (!selectMode || map()->selectedVertices.empty())
    {
        delete tool;
        tool = new VertexTool(step, TEXTURE_NONE, true, 0);
        toolCommand = command;
        selectMode = false;
    }
    else
    {
        moveSelectedVertices(step);
    }

    redraw();
}

void MapView::moveSelectedVertices(int32_t step)
{
    if (!mayEditSelection())
    {
        return;
    }

    // Original behaviour: the tool's own step is always the raise step; the step given is the one used.
    VertexTool mover(RAISE_STEP, TEXTURE_NONE, true, 0);
    CWaitCursor wait;
    EditorMap& editorMap = *map();
    mover.begin(editorMap);
    mover.applyToSelection(editorMap, step);

    if (EditorAction* action = mover.end(); action != nullptr)
    {
        undoList->push(action);
        redraw();
        mapChanged();
    }
}

void MapView::raiseOrLower(int32_t step)
{
    // Port: during a pick on the map the selection stays as it is, and the command makes its tool the tool, as the others
    // do.
    if (map()->selectedVertices.empty() || isPicking())
    {
        vertexCommand(step == RAISE_STEP ? ID_TOOLS_RAISE_VERTEX : ID_TOOLS_LOWER_VERTEX, step);
    }
    else if (mayEditSelection())
    {
        VertexTool mover(RAISE_STEP, TEXTURE_NONE, true, 0);
        CWaitCursor wait;
        EditorMap& editorMap = *map();
        mover.begin(editorMap);
        mover.applyToSelection(editorMap, step);

        if (EditorAction* action = mover.end(); action != nullptr)
        {
            undoList->push(action);
        }

        mapChanged();
    }

    redraw();
}

void MapView::zoomCommand(bool zoomIn)
{
    playClickSound();
    const CSize client = mapArea();
    ZoomTool own(true, viewZoom);
    // The view's Zoom In tool zooms when it is the tool, so that it keeps count.
    EditorTool& zoomer = toolCommand == ID_TOOLS_ZOOM_IN ? *tool : own;
    EditorMap& editorMap = *map();
    zoomer.begin(editorMap);
    const int32_t x = (client.cx >> 1) + origin.x;
    const int32_t y = (client.cy >> 1) + origin.y;

    if (zoomIn)
    {
        zoomer.apply(editorMap, x, y, 0);
    }
    else
    {
        zoomer.applyAgain(editorMap, x, y, 0);
    }

    zoomer.end();

    // EB-207 fixed: in the original the Zoom Out tool doesn't hear of a zoom made another way: its next click takes the
    // tiles' size from its own, which is then not the view's.
    if (toolCommand == ID_TOOLS_ZOOM_IN || toolCommand == ID_TOOLS_ZOOM_OUT)
    {
        static_cast<ZoomTool*>(tool)->follow(viewZoom);
        canApply = tool->canApply(editorMap, x, y, 0);
    }
}

void MapView::viewToolCommand(int32_t command, EditorTool* (*make)())
{
    playClickSound();

    if (toolCommand == command)
    {
        selectTool(false, ID_TOOLS_SELECT);
        return;
    }

    // EB-085: the original deletes the tool during a drag too, and makes none.
    if (!dragging)
    {
        delete tool;
        tool = make();
        toolCommand = command;
    }

    redraw();
}

bool MapView::drawToolCursor()
{
    EditorTool* cursorTool = tool != nullptr ? tool : &defaultCursor;
    POINT cursor;

    if (!cursorOnMap(cursor))
    {
        return false;
    }

    const int32_t zoom = zoomLevel();

    const POINT position = {origin.x + cursor.x, origin.y + cursor.y};

    if (const std::optional<bool> shows =
            cursorTool->drawOnMap(*map(), position, {bits, bitsWidth, bitsHeight, origin, zoom});
        shows.has_value())
    {
        return *shows;
    }

    POINT topLeft = {};
    SIZE size = {};
    const uint8_t* image = !canApply && cursorTool != &defaultCursor
                               ? cursorTool->notAllowedImage(*map(), position, &topLeft, &size, zoom)
                               : cursorTool->cursorImage(*map(), position, &topLeft, &size, zoom);
    // The image is centred on its returned position.
    const int32_t centreX = topLeft.x - origin.x;
    const int32_t centreY = topLeft.y - origin.y;

    if (image == nullptr || centreX <= 0 || centreX >= bitsWidth || centreY <= 0 || centreY >= bitsHeight)
    {
        return false;
    }

    int32_t left = centreX - (size.cx >> 1);
    int32_t right = centreX + (size.cx >> 1);
    int32_t top = centreY - (size.cy >> 1);
    int32_t bottom = centreY + (size.cy >> 1);
    uint8_t* destination = bits + (std::max)(top, 0) * bitsWidth + (std::max)(left, 0);

    if (top < 0)
    {
        image -= top * size.cx;
        top = 0;
    }

    bottom = (std::min)(bottom, bitsHeight);

    if (left < 0)
    {
        image -= left;
        left = 0;
    }

    right = (std::min)(right, bitsWidth);

    for (int32_t y = top; y < bottom; y++)
    {
        for (int32_t x = 0; x < right - left; x++)
        {
            if (image[x] != 0xff)
            {
                destination[x] = image[x];
            }
        }

        destination += bitsWidth;
        image += size.cx;
    }

    return true;
}

void MapView::selectTool(bool area, int32_t command)
{
    playClickSound();
    selectMode = false;
    delete tool;
    map()->deselectAll();
    tool = new SelectTool(area);
    selectMode = true;
    toolCommand = command;
    redraw();
    refreshEnabling = true;
}

void MapView::showStepFailed(int32_t step, UINT failed)
{
    CString message = undoList->actions[static_cast<size_t>(step)]->refusal;

    if (message.IsEmpty())
    {
        message.LoadString(failed);
    }

    tell(message);
}

void MapView::hillCommand(int32_t command, bool flatten)
{
    playClickSound();

    if (toolCommand == command)
    {
        selectTool(false, ID_TOOLS_SELECT);
        return;
    }

    if (!selectMode || !map()->tilesSelected)
    {
        if (!dragging)
        {
            delete tool;
            tool = new HillTool(flatten);
            toolCommand = command;
            selectMode = false;
        }
    }
    else if (mayEditSelection())
    {
        VertexTool mover(RAISE_STEP, TEXTURE_NONE, true, 0);
        CWaitCursor wait;
        EditorMap& editorMap = *map();
        mover.begin(editorMap);
        bool changed = true;

        if (flatten)
        {
            // The selected vertices go to their average elevation.
            int32_t sum = 0;
            int32_t count = 0;

            for (const POINT& vertex : editorMap.selectedVertices)
            {
                sum += editorMap.vertexElevation(vertex.x, vertex.y);
                count++;
            }

            changed = count != 0;

            if (changed)
            {
                mover.setSelectedElevation(editorMap, sum / count);
            }
        }
        else
        {
            mover.makeHilly(editorMap);
        }

        if (changed)
        {
            if (EditorAction* action = mover.end(); action != nullptr)
            {
                undoList->push(action);
            }

            redraw();
            mapChanged();
        }
    }

    redraw();
}

void MapView::frameCommand(int32_t delta, int32_t lastObjectCommand)
{
    const bool objectTool = toolCommand >= OBJECT_COMMANDS && toolCommand <= lastObjectCommand;
    const bool moverTool = toolCommand >= MOVER_COMMANDS && toolCommand <= LAST_MOVER_COMMAND;

    // Original behaviour: Right leaves out the last building command that Left takes.
    if ((!objectTool && !moverTool) || tool == nullptr || !static_cast<PlaceObjectTool*>(tool)->stepFrame(delta) ||
        toolsPaused())
    {
        playWrongSound();
    }

    redraw();
}

void MapView::linkCommand(int32_t command, bool link)
{
    playClickSound();

    if (toolCommand == command)
    {
        selectTool(false, ID_TOOLS_SELECT);
        return;
    }

    // EB-085: the original deletes the tool during a drag too, and makes none.
    if (!dragging)
    {
        delete tool;
        tool = new LinkTool(mapDocument(), link);
        toolCommand = command;
    }

    redraw();
}

void MapView::linkClicked(UINT id)
{
    if (clickedObject == nullptr || !mayEditSelection())
    {
        return;
    }

    playClickSound();

    if (id == ID_REMOVE_LINKS)
    {
        LinkTool unlink(mapDocument(), false);
        unlink.begin(*map());
        unlink.removeLinks(*map(), *clickedObject);

        if (EditorAction* const action = unlink.end(); action != nullptr)
        {
            undoList->push(action);
            mapChanged();
        }

        refreshEnabling = true;
    }
    else
    {
        delete tool;
        auto* const linker = new LinkTool(mapDocument(), true);
        tool = linker;
        toolCommand = ID_TOOLS_LINK_BUILDINGS;
        linker->take(*map(), *clickedObject, id == ID_LINK_BUILDINGS_TO_THIS);
    }

    redraw();
}

int32_t MapView::zoomLevel()
{
    if (static_cast<double>(viewZoom) > FULL_ZOOM)
    {
        return 0;
    }

    return MIDDLE_ZOOM < static_cast<double>(viewZoom) ? 1 : 2;
}

void MapView::applyToSelection(BrushTool& painter)
{
    if (!mayEditSelection())
    {
        return;
    }

    EditorMap* editorMap = map();
    painter.begin(*editorMap);

    if (!painter.applyToSelection(*editorMap, 0))
    {
        CString message;
        message.LoadString(PAINT_FAILED);
        tell(message);
    }

    if (EditorAction* action = painter.end(); action != nullptr)
    {
        undoList->push(action);
    }

    redraw();
    mapChanged();
    refreshEnabling = true;
}

void MapView::damageCommand(int32_t command, bool damage)
{
    playClickSound();

    if (toolCommand == command)
    {
        selectTool(false, ID_TOOLS_SELECT);
        return;
    }

    if (editsSelection())
    {
        DamageTool damager(damage);
        applyToSelection(damager);
    }
    else if (!dragging)
    {
        delete tool;
        tool = new DamageTool(damage);
        toolCommand = command;

        // Original behaviour: Repair stays in select mode, so the palette's buttons go on painting the selection.
        if (damage)
        {
            selectMode = false;
        }
    }

    redraw();
}

void MapView::setClickedSide(int32_t side)
{
    if (clickedObject == nullptr)
    {
        return;
    }

    playClickSound();

    // EB-136 fixed: the original doesn't mark the mission changed, so a session of only side changes was lost without
    // the question to save it on closing. Port: it's a step to undo, which marks it.
    if (std::unique_ptr<SideAction> action = giveSide(*map(), *clickedObject, side); action != nullptr)
    {
        undoList->push(action.release());
    }
}

bool MapView::isPicking() const
{
    return toolCommand == ORDERS_PATH_COMMAND;
}

ViewPlace MapView::viewPlace() const
{
    const CSize client = mapArea();
    return {.middle = {origin.x + client.cx / 2, origin.y + client.cy / 2}, .zoom = zoomLevel()};
}

void MapView::centreOn(POINT position)
{
    const CSize client = mapArea();
    scrollBy({-((client.cx >> 1) - (position.x - origin.x)), -((client.cy >> 1) - (position.y - origin.y))});
}

void MapView::showPiece(const MCMapPiece& piece)
{
    // A map that failed to open leaves none, and the last one's problems listed.
    EditorObject* object = map() != nullptr ? pieceAt(*map(), piece) : nullptr;

    if (object == nullptr || dragging)
    {
        return;
    }

    if (!toolsPaused() && !isPicking())
    {
        selectTool(false, ID_TOOLS_SELECT);
        object->selected = true;
    }

    if (const std::optional<POINT> middle = MapFind::middleOf(*map(), {.piece = piece}, zoomLevel());
        middle.has_value())
    {
        centreOn(*middle);
    }
}

void MapView::undoCommand()
{
    if (undoList->canUndo() && canEditObjects())
    {
        playClickSound();
        // Port: the object last right-clicked may go.
        clickedObject = nullptr;

        if (!undoList->undo())
        {
            showStepFailed(undoList->current, UNDO_FAILED);
        }
    }

    redrawNow();
    mapChanged();
}

void MapView::redoCommand()
{
    if (undoList->canRedo() && canEditObjects())
    {
        playClickSound();
        clickedObject = nullptr;

        if (!undoList->redo())
        {
            showStepFailed(undoList->current + 1, REDO_FAILED);
        }
    }

    redrawNow();
    mapChanged();
}

void MapView::gridlinesCommand()
{
    gridlines = !gridlines;
    playClickSound();
    redrawNow();
}

void MapView::selectCommand(bool area)
{
    const int32_t command = area ? ID_TOOLS_SELECT_AREA : ID_TOOLS_SELECT;
    playClickSound();

    if (toolCommand == command || dragging)
    {
        // A second press goes back to the plain select tool.
        selectTool(false, ID_TOOLS_SELECT);
    }
    else
    {
        delete tool;
        tool = new SelectTool(area);
        selectMode = true;
        toolCommand = command;
    }

    redraw();
}

void MapView::eraseCommand()
{
    playClickSound();

    if (toolCommand == ID_TOOLS_ERASE)
    {
        selectTool(false, ID_TOOLS_SELECT);
        return;
    }

    if (editsSelection() && !toolsPaused())
    {
        EraseTool eraser(IDB_ERASE_CURSOR, ERASE_HOT_X, ERASE_HOT_Y, ANY_OVERLAY);
        applyToSelection(eraser);
        clickedObject = nullptr;
        redraw();
    }
    else if (const MCOptionalRef<MapPickTool> pick = pickTool(); pick.has_value())
    {
        pick->get().removeLastPoint(*map());
    }
    else if (!dragging)
    {
        delete tool;
        tool = new EraseTool(IDB_ERASE_CURSOR, ERASE_HOT_X, ERASE_HOT_Y, ANY_OVERLAY);
        toolCommand = ID_TOOLS_ERASE;
    }

    redraw();
}

void MapView::zoomed(bool in)
{
    const CSize client = mapArea();

    if (in && viewZoom < static_cast<float>(FULL_ZOOM))
    {
        viewZoom = viewZoom + viewZoom;
        const POINT position = scrollPosition();
        scrollTo({position.x * 2 + (client.cx >> 1), position.y * 2 + (client.cy >> 1)});
        centreCursor();
    }
    else if (!in && static_cast<float>(SMALLEST_ZOOM) < viewZoom)
    {
        const POINT position = scrollPosition();
        scrollTo({(position.x >> 1) - (client.cx >> 2), (position.y >> 1) - (client.cy >> 2)});
        centreCursor();
        viewZoom = viewZoom * 0.5f;
    }
}

void MapView::selectAllCommand()
{
    if (!canEditObjects())
    {
        return;
    }

    // EB-158 fixed: the original takes whichever tool is in use as a select tool in select mode, which a pick on the map and
    // the drop zone tool are in too.
    const bool arrow = toolCommand == ID_TOOLS_SELECT;
    selectTool(!arrow, arrow ? ID_TOOLS_SELECT : ID_TOOLS_SELECT_AREA);
    auto* select = static_cast<SelectTool*>(tool);
    select->begin(*map());
    select->selectAll();
    select->end();
}

void MapView::cutCommand()
{
    playClickSound();
    EditorMap& editorMap = *map();
    const std::vector<EditorObject*> chosen = ObjectCopy::selectedOn(editorMap);
    auto copy = std::make_shared<const ObjectCopy>(editorMap, chosen);
    auto cut = std::make_unique<GroupAction>(static_cast<LPCTSTR>(commandName(ID_EDIT_CUT)), &editorMap, true);

    for (EditorObject* object : chosen)
    {
        cut->recordObject(*object);
    }

    // What is painted on the tiles goes too; their ground stays.
    std::vector<TileAction::TileRecord> bare;
    std::vector<POINT> tiles;

    for (const CopiedTile& copied : copy->tiles())
    {
        tiles.push_back(copied.at);

        if (copied.hasOverlay())
        {
            EditorTile& tile =
                bare.emplace_back(copied.at.x, copied.at.y, *editorMap.getTile(copied.at.x, copied.at.y)).tile;
            delete tile.overlay;
            tile.overlay = nullptr;
        }
    }

    cut->setTiles(bare, std::move(tiles));

    if (cut->takeOff())
    {
        mapDocument().copiedObjects = std::move(copy);
        undoList->push(cut.release());
        clickedObject = nullptr;
        refreshEnabling = true;
        mapChanged();
    }

    redraw();
}

void MapView::copyCommand()
{
    playClickSound();
    EditorMap& editorMap = *map();
    mapDocument().copiedObjects = std::make_shared<const ObjectCopy>(editorMap, ObjectCopy::selectedOn(editorMap));
}

void MapView::noToolCommand()
{
    delete tool;
    tool = nullptr;
    selectMode = false;
    toolCommand = NO_TOOL_COMMAND;
    redraw();
}

void MapView::dropZoneCommand(bool team2)
{
    // Original behaviour: team 2's command makes no sound and draws nothing.
    if (!team2)
    {
        playClickSound();
    }

    // EB-085: the original deletes the tool during a drag too, and makes none.
    if (!dragging || team2)
    {
        delete tool;
        tool = team2 ? new PlaceObjectTool(TEAM_2_DROP_ZONE_ID, ENEMY_SIDE, false)
                     : new PlaceObjectTool(DROP_ZONE_ID, PLAYER_SIDE, false);
        toolCommand = team2 ? ID_MISSION_DROP_ZONES_TEAM_2 : ID_MISSION_DROP_ZONES_TEAM_1;
    }

    if (!team2)
    {
        redraw();
    }
}

void MapView::terrainCommand(UINT id)
{
    playClickSound();

    if (toolCommand == static_cast<int32_t>(id))
    {
        // A second press goes back to the select tool.
        stopTool();
        return;
    }

    int32_t variant = pickedLook();

    if (variant == -1)
    {
        variant = 1;
    }

    if (!selectMode || !map()->tilesSelected)
    {
        delete tool;
        toolCommand = static_cast<int32_t>(id);
        tool = makePaletteTool(id, variant);
        selectMode = false;
    }
    else
    {
        const CWaitCursor wait;

        if (const std::unique_ptr<BrushTool> painter(makePaletteTool(id, variant)); painter != nullptr)
        {
            applyToSelection(*painter);
        }
    }

    redraw();
}

void MapView::overlayCommand(UINT id)
{
    playClickSound();

    if (toolCommand == static_cast<int32_t>(id))
    {
        stopTool();
        return;
    }

    if (!selectMode || !map()->tilesSelected)
    {
        delete tool;
        toolCommand = static_cast<int32_t>(id);
        tool = makePaletteTool(id, 0);
        selectMode = false;
    }
    else
    {
        const CWaitCursor wait;

        if (const std::unique_ptr<BrushTool> painter(makePaletteTool(id, 0)); painter != nullptr)
        {
            applyToSelection(*painter);
        }

        redraw();
    }

    redraw();
}

void MapView::pickObject(int32_t id, int32_t side)
{
    // EB-085: the original deletes the tool during a drag too (Ctrl+Tab turns the palette's page), and the drag's end
    // then asks it for its action. A page turned during a pick on the map leaves the pick on.
    if (dragging || (isPicking() && id == NO_PICK))
    {
        return;
    }

    // The command of the object's type.
    const int32_t command = static_cast<int32_t>(objectIdType(static_cast<uint32_t>(id))) + OBJECT_COMMANDS;

    if (toolCommand == command)
    {
        // A second press goes back to the select tool.
        selectTool(false, ID_TOOLS_SELECT);
        return;
    }

    if (tool != nullptr && (!selectMode || id != NO_PICK))
    {
        delete tool;
        tool = nullptr;
    }

    if (tool == nullptr && id != NO_PICK && side != NO_PICK)
    {
        tool = new PlaceObjectTool(static_cast<uint32_t>(id), side, false);
        playClickSound();
        selectMode = false;
        toolCommand = command;
        redraw();
        return;
    }

    if (!selectMode)
    {
        // Original behaviour: back to the select tool, but out of select mode.
        selectTool(false, ID_TOOLS_SELECT);
        selectMode = false;
        return;
    }

    playClickSound();
    redraw();
}

void MapView::pickMover(int32_t id, int32_t sideAndVariant)
{
    // EB-085: as for a building.
    if (dragging || (isPicking() && id == NO_PICK))
    {
        return;
    }

    playClickSound();
    // The command of the mover's group.
    const int32_t command = static_cast<int32_t>(objectIdType(static_cast<uint32_t>(id))) + MOVER_COMMANDS;

    if (toolCommand == command)
    {
        selectTool(false, ID_TOOLS_SELECT);
        return;
    }

    if (tool != nullptr && (!selectMode || id != NO_PICK))
    {
        delete tool;
        tool = nullptr;
    }

    if (id == NO_PICK || sideAndVariant == NO_PICK)
    {
        if (!selectMode)
        {
            selectTool(false, ID_TOOLS_SELECT);
            return;
        }
    }
    else
    {
        tool = new PlaceMoverTool(static_cast<uint32_t>(id), sideAndVariant & 0xffff, sideAndVariant >> 16);
        toolCommand = command;
        selectMode = false;
    }

    redraw();
}

void MapView::centreOnTactical(const POINT& point)
{
    using X = X87Extended;
    int32_t left;
    int32_t right;
    int32_t top;
    int32_t bottom;
    mapExtent(&left, &right, &top, &bottom);
    // The tactical map point (no negatives), turned back 45 degrees and scaled to the map, then into the view.
    const int32_t pointX = (std::max)(static_cast<int32_t>(point.x), 0);
    const int32_t pointY = (std::max)(static_cast<int32_t>(point.y), 0);
    EditorMap& editorMap = *map();
    const float scaledX = (X(tileWorldWidth) * X(pointX) * X(TACTICAL_X_SCALE)).toFloat();
    const X scaledY = X(tileWorldWidth) * X(-pointY) * X(TACTICAL_Y_SCALE);
    const X turnedX = X(scaledX) * X(HALF_SQRT2);
    const float mapXFloat = (turnedX - scaledY).toFloat();
    const int32_t halfHeight = ((editorMap.maxCol + 1) >> 1) * tileWorldWidth;
    const X mapYValue = X(halfHeight) - (scaledY + turnedX);
    const auto mapX = static_cast<int32_t>(X(mapXFloat).truncate());
    const auto mapY = static_cast<int32_t>(mapYValue.truncate());
    int32_t viewX = 0;
    int32_t viewY = 0;
    editorMap.mapToView(mapX, mapY, editorMap.terrainHeight(mapX, mapY), &viewX, &viewY);
    scrollTo({viewX - left, viewY - top});
}

void MapView::scrollBy(const POINT& delta)
{
    const POINT position = scrollPosition();
    scrollTo({position.x + delta.x, position.y + delta.y});
}

void MapView::overlayLayoutCommand(UINT id)
{
    playClickSound();

    if (toolCommand == static_cast<int32_t>(id))
    {
        selectTool(false, ID_TOOLS_SELECT);
        return;
    }

    // The button's data is the overlay kind; its offset in the range is the layout.
    const int32_t kind = overlayOf(id);
    const auto layout = static_cast<int32_t>(id - OVERLAY_LAYOUT_COMMANDS);

    if (!selectMode || !map()->tilesSelected)
    {
        if (!dragging)
        {
            delete tool;
            tool = new OverlayLayoutTool(kind, layout);
            selectMode = false;
            toolCommand = static_cast<int32_t>(id);
        }
    }
    else
    {
        OverlayLayoutTool layer(kind, layout);
        applyToSelection(layer);
        redraw();
    }

    redraw();
}

void MapView::sprayTreesCommand()
{
    playClickSound();

    if (toolCommand == ID_TOOLS_SPRAY_TREES)
    {
        selectTool(false, ID_TOOLS_SELECT);
        return;
    }

    if (selectMode && map()->tilesSelected)
    {
        if (!mayEditSelection())
        {
            return;
        }

        // The original makes the tool (0x260c4 bytes) on the stack.
        auto sprayer = std::make_unique<SprayTreesTool>();
        EditorMap& editorMap = *map();
        {
            CWaitCursor wait;
            sprayer->begin(editorMap);

            if (!sprayer->spraySelection(editorMap))
            {
                CString message;
                message.LoadString(PAINT_FAILED);
                tell(message);
            }
        }

        if (EditorAction* action = sprayer->end(); action != nullptr)
        {
            undoList->push(action);
        }

        redraw();
        mapChanged();
    }
    else if (!dragging)
    {
        // EB-085: the original changes the tool during a drag too.
        delete tool;
        tool = new SprayTreesTool();
        toolCommand = ID_TOOLS_SPRAY_TREES;
        selectMode = false;
    }

    redraw();
}

void MapView::rotateCommand()
{
    playClickSound();

    if (toolCommand == ID_TOOLS_ROTATE)
    {
        selectTool(false, ID_TOOLS_SELECT);
        return;
    }

    if (editsSelection())
    {
        if (!dragging && !toolsPaused())
        {
            RotateTool rotator(ROTATE_STEP);

            if (rotator.hasTarget(*map()))
            {
                applyToSelection(rotator);
            }
        }
    }
    else if (!dragging)
    {
        // EB-085: the original changes the tool during a drag too.
        delete tool;
        tool = new RotateTool(ROTATE_STEP);
        toolCommand = ID_TOOLS_ROTATE;
        selectMode = false;
    }

    redraw();
}

void MapView::rotateClicked()
{
    playClickSound();

    if (clickedObject == nullptr)
    {
        return;
    }

    RotateTool rotator(ROTATE_STEP);
    EditorMap& editorMap = *map();
    rotator.begin(editorMap);
    rotator.rotateObject(editorMap, *clickedObject);

    if (EditorAction* action = rotator.end(); action != nullptr)
    {
        undoList->push(action);
    }

    // Original behaviour: the view isn't redrawn.
    clickedObject = nullptr;
}

void MapView::scrollToMiddle()
{
    int32_t left;
    int32_t right;
    int32_t top;
    int32_t bottom;
    mapExtent(&left, &right, &top, &bottom);
    const CSize client = mapArea();
    scrollTo({(right - left + SCROLL_MARGIN - client.cx) / 2, (bottom - top + SCROLL_MARGIN - client.cy) / 2});
}

void MapView::drawMap(HDC dc)
{
    const bool links = toolCommand == ID_TOOLS_LINK_BUILDINGS || toolCommand == ID_TOOLS_UNLINK_BUILDINGS;
    const size_t size = static_cast<size_t>(bitsHeight) * bitsWidth;
    _now.clear();
    _now.add(origin.x, origin.y, bitsWidth, bitsHeight, zoomLevel(), gridlines, showCells, links);
    _now.addMap(*map(), links, gridlines && showCells);
    addMoreMarks(_now);

    if (_now == _drawn)
    {
        std::copy(_picture.begin(), _picture.end(), bits);
    }
    else
    {
        drawPicture(dc, links);
        // Windows may draw the lines later than this.
        GdiFlush();
        _picture.assign(bits, bits + size);
        std::swap(_drawn, _now);
    }

    cursorShows = drawsCursor() && drawToolCursor();
}

void MapView::drawPicture(HDC dc, bool links)
{
    const int32_t zoom = zoomLevel();
    std::memset(bits, BACKGROUND_COLOR, static_cast<size_t>(bitsHeight) * bitsWidth);
    map()->drawTerrain(origin, bits, bitsWidth, bitsHeight, gridlines, zoom);
    map()->drawMarks(origin, dc, bitsWidth, bitsHeight, zoom, links);
    drawMoreMarks(origin, dc, {bitsWidth, bitsHeight}, zoom);

    if (gridlines)
    {
        map()->drawFootprints(origin, dc, bitsWidth, bitsHeight, showCells, zoom);
    }
}

bool MapView::scrollAtEdge(const POINT& cursor)
{
    const CSize client = mapArea();
    POINT step = {0, 0};

    if (cursor.x < SCROLL_STEP)
    {
        step.x = -SCROLL_STEP;
    }
    else if (client.cx - SCROLL_STEP < cursor.x)
    {
        step.x = SCROLL_STEP;
    }

    if (cursor.y < SCROLL_STEP)
    {
        step.y = -SCROLL_STEP;
    }
    else if (client.cy - SCROLL_STEP < cursor.y)
    {
        step.y = SCROLL_STEP;
    }

    // One way after the other, as the original does: the scroll bars may stop the first.
    if (step.x != 0)
    {
        scrollBy({step.x, 0});
    }

    if (step.y != 0)
    {
        scrollBy({0, step.y});
    }

    return step.x != 0 || step.y != 0;
}

CString MapView::press(const POINT& point, ToolKeys keys)
{
    EditorMap* editorMap = map();
    const int32_t viewX = point.x + origin.x;
    const int32_t viewY = point.y + origin.y;
    int32_t mapX = 0;
    int32_t mapY = 0;
    int32_t mapZ = 0;
    editorMap->viewToMap(viewX, viewY, &mapX, &mapY, &mapZ);
    // The click's map position in the game's units, from which the Delta pane measures.
    const X87Extended scale = X87Extended(GAME_TILE_SIZE) * X87Extended(MEASURE_SCALE) / X87Extended(tileWorldWidth);
    const auto gameX = static_cast<int32_t>((X87Extended(mapX) * scale).truncate());
    const auto gameY = static_cast<int32_t>((X87Extended(mapY) * scale).truncate());
    const auto deltaX = static_cast<float>(gameX - measurePoint.x);
    const auto deltaY = static_cast<float>(gameY - measurePoint.y);
    const X87Extended squares = X87Extended(deltaX) * X87Extended(deltaX) + X87Extended(deltaY) * X87Extended(deltaY);
    CString delta;
    delta.Format(statusFormat(IDS_INDICATOR_DELTA_FORMAT), std::sqrt(squares.toDouble()));
    measurePoint = {gameX, gameY};

    if (tool != nullptr && !toolsPaused())
    {
        holdMouse(true);
        tool->begin(*editorMap);
        dragging = true;
        useTool(*editorMap, viewX, viewY, keys);
        redraw();
    }

    lastMouse = point;
    refreshEnabling = true;
    return delta;
}

bool MapView::hasMoved(const POINT& point) const
{
    return std::abs(point.x - lastMouse.x) >= MOUSE_SLOP || std::abs(point.y - lastMouse.y) >= MOUSE_SLOP;
}

PlaceTexts MapView::placeTexts(const POINT& point)
{
    using X = X87Extended;
    EditorMap* editorMap = map();
    PlaceTexts texts;
    int32_t mapX = 0;
    int32_t mapY = 0;
    int32_t mapZ = 0;
    editorMap->viewToMap(point.x + origin.x, point.y + origin.y, &mapX, &mapY, &mapZ);
    const X cellSize = X(tileWorldWidth) / X(MAP_CELLS_PER_TILE);
    const auto cellCol = static_cast<int32_t>((X(mapX) / cellSize).truncate());
    const auto cellRow = static_cast<int32_t>((X(mapY) / cellSize).truncate());
    // Port-only (Redux HD): as a mission's text says a place (SPEC-mission-files.md).
    texts.cell.Format(statusFormat(IDS_INDICATOR_CELL_FORMAT), cellCol, cellRow);
    // The position in the game's units: x and y at its tile size, z at its elevation scale.
    const auto gameX =
        static_cast<int32_t>((X(GAME_TILE_SIZE) / X(tileWorldWidth) * X(static_cast<float>(mapX))).truncate());
    const auto gameY = static_cast<int32_t>(
        (X(static_cast<float>(GAME_TILE_SIZE)) / X(tileWorldHeight) * X(static_cast<float>(mapY))).truncate());
    const auto gameZ = static_cast<int32_t>((X(GAME_ELEVATION_SCALE) / X(elevationScale) * X(mapZ)).truncate());
    // In metres from the map's centre (y up).
    const int32_t halfAcross = (editorMap->maxRow + 1) >> 1;
    texts.x.Format(statusFormat(IDS_INDICATOR_X_FORMAT),
                   (X(gameX) * X(METRES_PER_TILE) / X(GAME_TILE_SIZE) - X(halfAcross) * X(METRES_PER_TILE)).toDouble());
    const int32_t halfDown = (editorMap->maxCol + 1) >> 1;
    texts.y.Format(statusFormat(IDS_INDICATOR_Y_FORMAT),
                   -(X(gameY) * X(METRES_PER_TILE) / X(GAME_TILE_SIZE) - X(halfDown) * X(METRES_PER_TILE)).toDouble());
    texts.z.Format(statusFormat(IDS_INDICATOR_Z_FORMAT), (X(gameZ) * X(METRES_PER_ELEVATION)).toDouble());
    texts.area.Format("Area = %d", editorMap->areaAt(cellCol, cellRow));

    if (const EditorObject* object = editorMap->objectCoveringCell(cellCol, cellRow); object != nullptr)
    {
        const int32_t blocksPerRow = (editorMap->maxRow + 1) / MAP_BLOCK_TILES;
        const int32_t tileCol = object->cellCol / MAP_CELLS_PER_TILE;
        const int32_t tileRow = object->cellRow / MAP_CELLS_PER_TILE;
        const int32_t blockCol = tileCol / MAP_BLOCK_TILES;
        const int32_t blockRow = tileRow / MAP_BLOCK_TILES;
        texts.block.Format(statusFormat(IDS_INDICATOR_BLOCK_FORMAT), blockRow * blocksPerRow + blockCol);
        texts.vertex.Format(statusFormat(IDS_INDICATOR_VERTEX_FORMAT),
                            MAP_BLOCK_TILES * (tileRow - MAP_BLOCK_TILES * blockRow) +
                                (tileCol - MAP_BLOCK_TILES * blockCol));
    }

    // Port-only: the sight in the mission's time of day (the original's is the day's).
    texts.range.Format(statusFormat(IDS_INDICATOR_RANGE_FORMAT),
                       MissionVisualRange(gameZ / elevationScale, editorMap->timeOfDay));
    return texts;
}

void MapView::moveTo(const POINT& point, ToolKeys keys)
{
    EditorMap* editorMap = map();
    const int32_t viewX = point.x + origin.x;
    const int32_t viewY = point.y + origin.y;

    if (!dragging)
    {
        if (tool != nullptr)
        {
            canApply = tool->canApply(*editorMap, viewX, viewY, keys);
        }

        redrawNow();
    }
    else if (!isSelecting())
    {
        // EB-213 fixed: the original goes by its select mode, which Erase and Repair leave on where Select was used before
        // them: their fast strokes then missed what the cursor went over.
        if (tool != nullptr)
        {
            useTool(*editorMap, viewX, viewY, keys);
        }

        redrawNow();
    }
    else
    {
        // The select tool applies only when no later movement is waiting.
        POINT cursor;

        if (cursorOnMap(cursor))
        {
            if (cursor.x == point.x && cursor.y == point.y)
            {
                if (tool != nullptr)
                {
                    useTool(*editorMap, viewX, viewY, keys);
                }

                redrawNow();
            }

            refreshEnabling = true;
        }
    }

    lastMouse = point;
}

bool MapView::clickForMenu(const POINT& point)
{
    int32_t col = 0;
    int32_t row = 0;

    if (!map()->viewToCell(origin.x + point.x, origin.y + point.y, &col, &row))
    {
        return false;
    }

    clickedObject = map()->objectAt(col, row);

    if (clickedObject != nullptr && !clickedObject->selected && canEditObjects())
    {
        map()->deselectAll();
        clickedObject->selected = true;
        refreshEnabling = true;
        redrawNow();
    }

    return true;
}

PopupMenu MapView::popupOf(EditorObject* object, UINT missionMenu, UINT buildingMenu) const
{
    if (object == nullptr)
    {
        return {.menu = missionMenu};
    }

    if (isMoverClass(objectIdClass(object->id)))
    {
        return {.menu = IDR_UNIT_POPUP};
    }

    // Port-only (Redux HD): a drop zone's own; it had the buildings', with no sides and no Rotate.
    if (objectIdClass(object->id) == OBJECT_CLASS_DROPZONE)
    {
        return {.menu = IDR_DROP_ZONE_POPUP};
    }

    PopupMenu popup{.menu = buildingMenu};

    switch (object->side)
    {
        case NEUTRAL_SIDE:
        {
            popup.checked = ID_NEUTRAL;
            break;
        }

        case ENEMY_SIDE:
        {
            popup.checked = ID_ENEMY;
            break;
        }

        case PLAYER_SIDE:
        {
            popup.checked = ID_ALLIED;
            break;
        }

        case THIRD_SIDE:
        {
            popup.checked = ID_THIRD_SIDE;
            break;
        }

        default:
        {
            break;
        }
    }

    const bool turns = object->hasOtherFrame();

    if (!turns)
    {
        popup.removed.push_back(ID_ROTATE_BUILDING);
    }

    const bool hasSettings = BuildingSettingsEdit::isFor(*map(), *object);

    if (!hasSettings)
    {
        popup.removed.push_back(ID_BUILDING_SETTINGS);
    }

    EditorMap& editorMap = *map();
    const int32_t linkClass = objectLibrary->linkClass(object->id);
    const auto isLinkOf = [object](const ControlLink* link)
    { return link->isLinked(*object) || (link->isFor(*object) && !link->linked.empty()); };
    const std::array<std::pair<UINT, bool>, 3> links = {
        {{ID_LINK_BUILDINGS_TO_THIS, ControlLink::isControllerClass(linkClass)},
         {ID_LINK_TO_CONTROL, ControlLink::canBeControlled(linkClass)},
         {ID_REMOVE_LINKS, std::ranges::any_of(editorMap.controlLinks, isLinkOf)}}};
    bool hasLinks = false;

    for (const auto& [command, isShown] : links)
    {
        hasLinks = hasLinks || isShown;

        if (!isShown)
        {
            popup.removed.push_back(command);
        }
    }

    // The side can't change for an object an objective refers to, one whose class takes no links (but for a vehicle bay
    // and a plant in use, which 1998's list lacks), or a structure linked to a control structure: what a power station
    // feeds has its own.
    if (editorMap.objectiveFor(*object) == nullptr &&
        (objectLibrary->canHaveSide(object->id) || editorMap.isPlantInUse(*object)))
    {
        const auto givesItsSide = [object](const ControlLink* link)
        { return !link->isPower() && link->isLinked(*object); };

        if (std::ranges::none_of(editorMap.controlLinks, givesItsSide) || editorMap.controlLinkFor(*object) != nullptr)
        {
            return popup;
        }
    }

    // The sides, and the separator below them when Rotate and Building Settings are gone. Port-only (Redux HD): by
    // command, as a match map's menu has a third side's too; the separator is then the first item.
    popup.removed.insert(popup.removed.end(), {ID_ALLIED, ID_ENEMY, ID_THIRD_SIDE, ID_NEUTRAL});
    popup.startsWithSeparator = !turns && !hasSettings && !hasLinks;
    return popup;
}

bool MapView::popupEnables(UINT command) const
{
    if (command == ID_EDIT_PASTE)
    {
        return canPasteObjects();
    }

    if (command == ID_ROTATE_BUILDING || command == ID_BUILDING_SETTINGS || command == ID_DROP_ZONE_SETTINGS ||
        command == ID_LINK_BUILDINGS_TO_THIS || command == ID_LINK_TO_CONTROL || command == ID_REMOVE_LINKS)
    {
        return canEditObjects();
    }

    // An area's flag stays with its objective.
    return canCopyObjects() && clickedObject != nullptr && !isAreaFlag(clickedObject->id);
}

bool MapView::isTakenInUse(UINT id)
{
    constexpr UINT COMMANDS_IN_USE[] = {ID_PAINT,        ID_ZOOM_IN,        ID_ZOOM_OUT,
                                        ID_VIEW_ZOOM_IN, ID_VIEW_ZOOM_OUT,  ID_VIEW_GRIDLINES,
                                        ID_TOGGLE_CELLS, ID_PREVIOUS_FRAME, ID_NEXT_FRAME};
    return std::ranges::contains(COMMANDS_IN_USE, id);
}

bool MapView::waitsForPick(UINT id)
{
    constexpr UINT WAITING_COMMANDS[] = {ID_FILE_NEW,
                                         ID_FILE_OPEN,
                                         ID_FILE_SAVE,
                                         ID_FILE_SAVE_AS,
                                         ID_FILE_SAVE_MAP_ONLY,
                                         ID_FILE_WRITE_DISTRIBUTION_FILE_DPK,
                                         ID_FILE_CAMPAIGN,
                                         ID_APP_EXIT,
                                         ID_APP_ABOUT,
                                         ID_EDIT_FIND,
                                         IDS_ASSIGN_A_SPECIFIC_HEIGHT,
                                         ID_UNIT_SETTINGS,
                                         ID_BUILDING_SETTINGS,
                                         ID_DROP_ZONE_SETTINGS,
                                         ID_MISSION_OBJECTIVES_TEAM_1,
                                         ID_MISSION_OBJECTIVES_TEAM_2,
                                         ID_MISSION_SETTINGS_TEAM_1,
                                         ID_MISSION_SETTINGS_TEAM_2,
                                         ID_MISSION_DESCRIPTION,
                                         ID_MISSION_EVENTS,
                                         ID_MISSION_STARTING_FORCE,
                                         ID_MISSION_SHOP,
                                         ID_MISSION_THIRD_SIDE,
                                         ID_MISSION_TIME_LIMIT,
                                         ID_MISSION_MATCH_OPTIONS,
                                         ID_MISSION_PREVIEW};
    return std::ranges::contains(WAITING_COMMANDS, id) || (id >= ID_FILE_MRU_FIRST && id <= ID_FILE_MRU_FILE16);
}

UINT MapView::settingsAt(const POINT& point)
{
    int32_t col = 0;
    int32_t row = 0;

    // Another tool's second click is its own: two on a control with the Link tool take it and let it go.
    if (toolCommand != ID_TOOLS_SELECT || !canEditObjects() ||
        !map()->viewToCell(origin.x + point.x, origin.y + point.y, &col, &row))
    {
        return 0;
    }

    const EditorObject* const object = map()->objectAt(col, row);

    if (object == nullptr)
    {
        return 0;
    }

    const bool isDropZone = objectIdClass(object->id) == OBJECT_CLASS_DROPZONE;

    // Only then, as it selects what's there: a unit's double click leaves the selection as it is.
    if ((!isDropZone && !BuildingSettingsEdit::isFor(*map(), *object)) || !clickForMenu(point))
    {
        return 0;
    }

    return isDropZone ? ID_DROP_ZONE_SETTINGS : ID_BUILDING_SETTINGS;
}

EditorObject* MapView::unitNear(const POINT& point) const
{
    EditorMap& editorMap = *map();
    int32_t col = 0;
    int32_t row = 0;

    if (!editorMap.viewToCell(origin.x + point.x, origin.y + point.y, &col, &row))
    {
        return nullptr;
    }

    EditorObject* mover = editorMap.moverAt(col, row);

    if (mover != nullptr)
    {
        return mover;
    }

    // EB-095: the search of the cells around goes on after a find, so only the right-hand column counts.
    for (int32_t dx = -1; dx < 2; dx++)
    {
        for (int32_t dy = -1; dy < 2; dy++)
        {
            mover = editorMap.moverAt(col + dx, row + dy);

            if (mover != nullptr)
            {
                break;
            }
        }
    }

    return mover;
}

void MapView::putAwayTool()
{
    delete tool;
    tool = nullptr;
}

void MapView::stopTool()
{
    // Port: a path's last point ends its pick with the button still down, so the use is over.
    if (dragging)
    {
        dragging = false;
        holdMouse(false);
    }

    selectTool(false, ID_TOOLS_SELECT);
}

MCOptionalRef<MapPickTool> MapView::pickTool() const
{
    return isPicking() && tool != nullptr ? MCOptionalRef<MapPickTool>(static_cast<MapPickTool&>(*tool)) : std::nullopt;
}

bool MapView::startPick(int32_t mode, std::unique_ptr<MapPickAsker> asker)
{
    // EB-085: the original deletes the tool during a drag too, and makes none.
    if (dragging)
    {
        return false;
    }

    _selectedBeforePick = map()->selection();
    delete tool;
    tool = new MapPickTool(mode, std::move(asker));
    toolCommand = ORDERS_PATH_COMMAND;
    // Port: the original stays in select mode, and a command (Backspace for a path's last point) then works on the
    // selection: it erased the unit whose settings wait for the pick.
    selectMode = false;
    return true;
}

void MapView::doneCommand()
{
    const bool wasPicking = isPicking();
    stopTool();

    if (wasPicking)
    {
        // Port: the original leaves nothing selected. The tool gets the map, as it lets go of the selection when it goes.
        map()->select(_selectedBeforePick);
        tool->begin(*map());
    }
}

void MapView::pasteCommand(bool withGround)
{
    startPaste(mapDocument().copiedObjects, withGround ? ID_EDIT_PASTE : ID_EDIT_PASTE_NO_GROUND);
}

void MapView::duplicateCommand()
{
    EditorMap& editorMap = *map();
    startPaste(std::make_shared<const ObjectCopy>(editorMap, ObjectCopy::selectedOn(editorMap)), ID_EDIT_DUPLICATE);
}

void MapView::timeOfDayCommand(UINT id)
{
    setMissionSetting(map()->timeOfDay, timeOfDayCommanded(id), mapDocument());
}

void MapView::weatherCommand(UINT id)
{
    setMissionSetting(map()->weather, weatherCommanded(id).value, mapDocument());
}

CString MapView::missionSetting() const
{
    const EditorMap& editorMap = *map();
    const auto weather = std::ranges::find(MISSION_WEATHERS, editorMap.weather, &MissionWeather::value);
    const UINT weatherCommand = weather != MISSION_WEATHERS.end() ? weather->command : MISSION_WEATHER_FIRST_COMMAND;
    CString setting = commandName(ID_MISSION_TIME_OF_DAY_DAY + static_cast<UINT>(editorMap.timeOfDay)) + ", " +
                      commandName(weatherCommand);
    return setting.MakeUpper();
}

int32_t MapView::dropZonesOf(int32_t side) const
{
    return static_cast<int32_t>(std::ranges::count(map()->dropZones, side, &EditorObject::side));
}

CommandState MapView::paletteState(UINT id) const
{
    if (!selectMode)
    {
        return {.isChecked = toolCommand == static_cast<int32_t>(id)};
    }

    if (!map()->tilesSelected)
    {
        return {};
    }

    // The button is on when its tool has something to work on in the selection; the original makes the tool (cursor
    // bitmaps and all) at every update to ask.
    const std::unique_ptr<BrushTool> painter(makePaletteTool(id, 0));
    return {.isEnabled = painter != nullptr && painter->hasTarget(*map())};
}

CommandState MapView::damageState(UINT id)
{
    const bool damage = id == ID_TOOLS_DAMAGE;
    CommandState state;

    if (!selectMode)
    {
        state.isChecked = toolCommand == static_cast<int32_t>(id);
    }
    else
    {
        if (refreshEnabling)
        {
            DamageTool damager(damage);
            (damage ? damageEnabled : repairEnabled) = damager.hasTarget(*map());
        }

        state.isEnabled = damage ? damageEnabled : repairEnabled;
    }

    // Repair is updated after Damage: the enablings are worked out once per round.
    if (id == ID_TOOLS_REPAIR)
    {
        refreshEnabling = false;
    }

    return state;
}

CommandState MapView::rotateState()
{
    CommandState state{.isChecked = toolCommand == ID_TOOLS_ROTATE};

    if ((selectMode && anyObjectSelected()) || map()->tilesSelected)
    {
        if (refreshEnabling)
        {
            RotateTool rotator(ROTATE_STEP);
            rotateEnabled = rotator.hasTarget(*map());
        }

        state.isEnabled = rotateEnabled;
    }

    return state;
}

CommandState MapView::stateOf(UINT id)
{
    if (id >= TERRAIN_COMMANDS && id <= TERRAIN_COMMANDS_END)
    {
        return paletteState(id);
    }

    if (id >= OVERLAY_COMMANDS && id <= OVERLAY_COMMANDS_LAST)
    {
        return paletteState(id);
    }

    const bool isTool = toolCommand == static_cast<int32_t>(id);

    switch (id)
    {
        // Port: the original waits for a unit's settings only. The objectives, and a pick for either, hold on to the
        // map's objects too.
        case ID_UNDO:
            return stepState(undoList->canUndo() && canEditObjects(), undoList->undoName(), ID_UNDO_S);
        // EB-152 fixed: Redo waits for the dialog as Undo does. In the original it stays on, and redoing a unit's removal
        // with its settings open leaves them writing to a unit that is gone.
        case ID_REDO:
            return stepState(undoList->canRedo() && canEditObjects(), undoList->redoName(), ID_REDO_S);
        case ID_EDIT_CUT:
            return {.isEnabled = canEditObjects() && ObjectCopy::anyToCutOn(*map())};
        case ID_EDIT_COPY:
        case ID_EDIT_DUPLICATE:
            return {.isEnabled = canCopyObjects()};
        case ID_EDIT_PASTE:
            return {.isEnabled = canPasteObjects()};
        case ID_EDIT_PASTE_NO_GROUND:
            return {.isEnabled = canPasteWithoutGround()};
        case ID_SELECT_ALL:
            return {.isEnabled = canEditObjects()};
        case ID_VIEW_GRIDLINES:
            return {.isChecked = gridlines};
        case ID_TOGGLE_CELLS:
            return {.isChecked = showCells};
        case ID_VIEW_ZOOM_IN:
        case ID_ZOOM_IN:
            return {.isEnabled = viewZoom < static_cast<float>(LARGEST_ZOOM)};
        case ID_VIEW_ZOOM_OUT:
        case ID_ZOOM_OUT:
            return {.isEnabled = viewZoom >= static_cast<float>(SMALLEST_ZOOM)};
        case IDS_ASSIGN_A_SPECIFIC_HEIGHT:
            return {.isEnabled = selectMode && !map()->selectedVertices.empty() && canEditObjects()};
        case ID_TOOLS_DAMAGE:
        case ID_TOOLS_REPAIR:
            return damageState(id);
        case ID_TOOLS_ROTATE:
            return rotateState();
        case ID_ROTATE_BUILDING:
            // Port: the object turned is a new one, so not while its settings or an objective about it are open.
            return {.isEnabled = canEditObjects() && clickedObject != nullptr && clickedObject->hasOtherFrame()};
        case ID_BUILDING_SETTINGS:
            return {.isEnabled = canEditObjects() && clickedObject != nullptr &&
                                 BuildingSettingsEdit::isFor(*map(), *clickedObject)};
        case ID_DROP_ZONE_SETTINGS:
            return {.isEnabled = canEditObjects() && !selectedDropZones(*map()).empty()};
        case ID_LINK_BUILDINGS_TO_THIS:
        case ID_LINK_TO_CONTROL:
        case ID_REMOVE_LINKS:
            return {.isEnabled = canEditObjects() && clickedObject != nullptr};
        case ID_MISSION_DROP_ZONES_TEAM_1:
            return {.isEnabled = dropZonesOf(PLAYER_SIDE) <= MAX_DROP_ZONES, .isChecked = isTool};
        case ID_MISSION_DROP_ZONES_TEAM_2:
            return {.isEnabled = dropZonesOf(ENEMY_SIDE) <= MAX_DROP_ZONES, .isChecked = isTool};
        case ID_ALLIED:
            return {.isChecked = clickedObject != nullptr && clickedObject->side == PLAYER_SIDE};
        case ID_ENEMY:
            return {.isChecked = clickedObject != nullptr && clickedObject->side == ENEMY_SIDE};
        case ID_NEUTRAL:
            return {.isChecked = clickedObject != nullptr && clickedObject->side == NEUTRAL_SIDE};
        case ID_THIRD_SIDE:
            return {.isChecked = clickedObject != nullptr && clickedObject->side == THIRD_SIDE};
        default:
            break;
    }

    if (id >= ID_MISSION_TIME_OF_DAY_DAY && id <= ID_MISSION_TIME_OF_DAY_NIGHT)
    {
        return {.isChecked = map()->timeOfDay == timeOfDayCommanded(id)};
    }

    if (id >= MISSION_WEATHER_FIRST_COMMAND && id <= MISSION_WEATHER_LAST_COMMAND)
    {
        return {.isChecked = map()->weather == weatherCommanded(id).value};
    }

    return {.isChecked = isTool};
}

bool MapView::rangeCommand(UINT id)
{
    if (id >= TERRAIN_COMMANDS && id <= TERRAIN_COMMANDS_END)
    {
        terrainCommand(id);
    }
    else if (id >= OVERLAY_COMMANDS && id <= OVERLAY_COMMANDS_LAST)
    {
        overlayCommand(id);
    }
    else if (id >= OVERLAY_LAYOUT_COMMANDS && id <= OVERLAY_LAYOUT_COMMANDS_LAST)
    {
        overlayLayoutCommand(id);
    }
    else if (id >= ID_MISSION_TIME_OF_DAY_DAY && id <= ID_MISSION_TIME_OF_DAY_NIGHT)
    {
        timeOfDayCommand(id);
    }
    else if (id >= MISSION_WEATHER_FIRST_COMMAND && id <= MISSION_WEATHER_LAST_COMMAND)
    {
        weatherCommand(id);
    }
    else
    {
        return false;
    }

    return true;
}

void MapView::cellsCommand()
{
    playClickSound();

    // Turning the cells on saves the map to the working files and builds the pathfinding maps the display reads.
    if (!showCells)
    {
        const CWaitCursor wait;
        mapDocument().buildPathMaps();
    }

    showCells = !showCells;
    redraw();
}

void MapView::countBuildingsCommand()
{
    playClickSound();
    CString message;
    message.Format(IDS_YOU_HAVE_LD_BUILDINGS, static_cast<long>(map()->objects.size()));
    tell(message);
}

void MapView::escapeCommand()
{
    playClickSound();

    if (const MCOptionalRef<MapPickTool> pick = pickTool(); pick.has_value())
    {
        // Its end leads to doneCommand, as a pick's does.
        pick->get().giveUp(*map());
    }
    else if (!dragging)
    {
        doneCommand();
    }

    redraw();
}

void MapView::enterCommand()
{
    playClickSound();

    if (const MCOptionalRef<MapPickTool> pick = pickTool(); pick.has_value())
    {
        pick->get().finish(*map());
    }
}

bool MapView::command(UINT id)
{
    switch (id)
    {
        case ID_UNDO:
            undoCommand();
            break;
        case ID_REDO:
            redoCommand();
            break;
        case ID_EDIT_CUT:
            cutCommand();
            break;
        case ID_EDIT_COPY:
            copyCommand();
            break;
        case ID_EDIT_PASTE:
        case ID_EDIT_PASTE_NO_GROUND:
            pasteCommand(id == ID_EDIT_PASTE);
            break;
        case ID_EDIT_DUPLICATE:
            duplicateCommand();
            break;
        case ID_SELECT_ALL:
            selectAllCommand();
            break;
        case ID_VIEW_GRIDLINES:
            gridlinesCommand();
            break;
        case ID_TOGGLE_CELLS:
            cellsCommand();
            break;
        case ID_VIEW_ZOOM_IN:
        case ID_VIEW_ZOOM_OUT:
            zoomCommand(id == ID_VIEW_ZOOM_IN);
            break;
        case ID_TOOLS_SELECT:
        case ID_TOOLS_SELECT_AREA:
            selectCommand(id == ID_TOOLS_SELECT_AREA);
            break;
        case ID_TOOLS_DRAG_VIEW:
            viewToolCommand(ID_TOOLS_DRAG_VIEW, [] -> EditorTool* { return new DragViewTool(); });
            break;
        case ID_TOOLS_ZOOM_IN:
            viewToolCommand(ID_TOOLS_ZOOM_IN, [] -> EditorTool* { return new ZoomTool(true, viewZoom); });
            break;
        case ID_TOOLS_ZOOM_OUT:
            viewToolCommand(ID_TOOLS_ZOOM_OUT, [] -> EditorTool* { return new ZoomTool(false, viewZoom); });
            break;
        case ID_TOOLS_SPRAY_TREES:
            sprayTreesCommand();
            break;
        case ID_TOOLS_ERASE:
            eraseCommand();
            break;
        case ID_TOOLS_ROTATE:
            rotateCommand();
            break;
        case ID_TOOLS_RAISE_VERTEX:
            vertexCommand(ID_TOOLS_RAISE_VERTEX, RAISE_STEP);
            break;
        case ID_TOOLS_LOWER_VERTEX:
            vertexCommand(ID_TOOLS_LOWER_VERTEX, LOWER_STEP);
            break;
        case ID_RAISE:
            raiseOrLower(RAISE_STEP);
            break;
        case ID_LOWER:
            raiseOrLower(LOWER_STEP);
            break;
        case ID_TOOLS_MAKE_HILLY:
        case ID_TOOLS_FLATTEN:
            hillCommand(static_cast<int32_t>(id), id == ID_TOOLS_FLATTEN);
            break;
        case ID_TOOLS_LINK_BUILDINGS:
        case ID_TOOLS_UNLINK_BUILDINGS:
            linkCommand(static_cast<int32_t>(id), id == ID_TOOLS_LINK_BUILDINGS);
            break;
        case ID_TOOLS_DAMAGE:
        case ID_TOOLS_REPAIR:
            damageCommand(static_cast<int32_t>(id), id == ID_TOOLS_DAMAGE);
            break;
        case ID_PREVIOUS_FRAME:
            frameCommand(-FRAME_STEP, LAST_OBJECT_COMMAND_LEFT);
            break;
        case ID_NEXT_FRAME:
            frameCommand(FRAME_STEP, LAST_OBJECT_COMMAND_RIGHT);
            break;
        case ID_MISSION_DROP_ZONES_TEAM_1:
        case ID_MISSION_DROP_ZONES_TEAM_2:
            dropZoneCommand(id == ID_MISSION_DROP_ZONES_TEAM_2);
            break;
        case ID_ALLIED:
            setClickedSide(PLAYER_SIDE);
            break;
        case ID_ENEMY:
            setClickedSide(ENEMY_SIDE);
            break;
        case ID_NEUTRAL:
            setClickedSide(NEUTRAL_SIDE);
            break;
        case ID_THIRD_SIDE:
            setClickedSide(THIRD_SIDE);
            break;
        case ID_ROTATE_BUILDING:
            rotateClicked();
            break;
        case ID_LINK_BUILDINGS_TO_THIS:
        case ID_LINK_TO_CONTROL:
        case ID_REMOVE_LINKS:
            linkClicked(id);
            break;
        case ID_COUNT_BUILDINGS:
            countBuildingsCommand();
            break;
        case ID_KEY_ESCAPE:
            escapeCommand();
            break;
        case ID_KEY_ENTER:
            enterCommand();
            break;
        case ID_PAINT:
            doneCommand();
            break;
        case ID_NO_TOOL:
            noToolCommand();
            break;
        default:
            return rangeCommand(id);
    }

    return true;
}
