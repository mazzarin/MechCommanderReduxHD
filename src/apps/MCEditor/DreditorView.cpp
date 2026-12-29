#include "stdafx.h"
#include "DreditorView.h"
#include "DreditorDoc.h"
#include "EditorMap.h"
#include "EditorPalette.h"
#include "EditorStatusBar.h"
#include "EditorTheme.h"
#include "EditorObject.h"
#include "EditorTile.h"
#include "BrushTool.h"
#include "BuildingSettingsDialog.h"
#include "ControlLink.h"
#include "DamageTool.h"
#include "DropZoneSettingsDialog.h"
#include "EventsDialog.h"
#include "GroupAction.h"
#include "FindBar.h"
#include "HillTool.h"
#include "LinkTool.h"
#include "MapFeaturesPane.h"
#include "MapPickTool.h"
#include "MapProblems.h"
#include "MoverObject.h"
#include "ObjectCopy.h"
#include "ObjectivesTeamDialog.h"
#include "UnitSettingsDialog.h"
#include "ObjectLibrary.h"
#include "OverlayTools.h"
#include "PasteTool.h"
#include "PlaceMoverTool.h"
#include "RotateTool.h"
#include "SelectTool.h"
#include "SetHeightDialog.h"
#include "SettingsPlayerDialog.h"
#include "SprayTreesTool.h"
#include "TacticalMapPane.h"
#include "TileLibrary.h"
#include "ToolFactory.h"
#include "UndoList.h"
#include "ViewTools.h"
#include "X87Extended.h"
#include "resource.h"
#include "EditorFiles.h"
#include "EditorGuide.h"

#include <bit>
#include <mmsystem.h>
#include <optional>
#include <utility>

namespace
{
    /// <summary>How near an edge the cursor scrolls the view during a drag, and how far a scroll step goes.</summary>
    inline constexpr int32_t SCROLL_STEP = 0x18;
    /// <summary>Added to the map's extent for the scroll ranges.</summary>
    inline constexpr int32_t SCROLL_MARGIN = 0x14;
    /// <summary>RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW.</summary>
    inline constexpr UINT REDRAW_NOW = 0x121;
    /// <summary>The gammas of the gamma menu (0x004fb568).</summary>
    inline constexpr float GAMMAS[] = {0.4f, 0.55f, 0.7f, 0.8f, 1.0f, 1.3f, 1.6f, 2.0f};

    /// <summary>RDW_INVALIDATE | RDW_ERASE | RDW_FRAME, the redraw when the cursor leaves.</summary>
    inline constexpr UINT REDRAW_FRAME = 0x105;
    /// <summary>The status bar's panes.</summary>
    inline constexpr int PANE_CELL = 2;
    inline constexpr int PANE_X = 3;
    inline constexpr int PANE_Y = 4;
    inline constexpr int PANE_Z = 5;
    inline constexpr int PANE_BLOCK = 6;
    inline constexpr int PANE_VERTEX = 7;
    inline constexpr int PANE_DELTA = 8;
    inline constexpr int PANE_RANGE = 9;
    inline constexpr int PANE_AREA = 10;
    /// <summary>Colours of the map's picture.</summary>
    inline constexpr UINT PALETTE_ENTRIES = 0x100;
    /// <summary>The messages whose handlers work on the map, and the cursor's, which the map's drawing puts there.</summary>
    inline constexpr UINT MAP_MESSAGES[] = {
        WM_LBUTTONDOWN, WM_LBUTTONDBLCLK,        WM_RBUTTONUP,           WM_MOUSEMOVE,
        WM_SETCURSOR,   WM_EDITOR_SELECT_OBJECT, WM_EDITOR_SELECT_MOVER, WM_EDITOR_CENTRE_ON_TACTICAL};
    /// <summary>The caption of the views' message boxes ("MCEditor").</summary>
    inline constexpr UINT MESSAGE_CAPTION = 2;
    /// <summary>The last commands the building and unit buttons' update ranges cover.</summary>
    inline constexpr int32_t OBJECT_COMMANDS_LAST = 202;
    inline constexpr int32_t MOVER_COMMANDS_LAST = 300;
    /// <summary>
    /// The gamma steps the F7 and F8 keys cycle through: the table's 8 and one past it, where the original reads the
    /// pointer that follows the table (0x004fb588) as the gamma.
    /// </summary>
    inline constexpr int32_t GAMMA_STEPS = 9;
    const float GAMMA_PAST_TABLE = std::bit_cast<float>(0x005274fcu);
    /// <summary>The ends of the command ranges the context help tells apart.</summary>
    inline constexpr int32_t TEXTURE_COMMANDS = 6000;
    inline constexpr int32_t LAST_TEXTURE_COMMAND = 0x17d3;
    inline constexpr int32_t OVERLAY_COMMANDS_END = 0x13ec;
    inline constexpr int32_t OVERLAY_LAYOUT_COMMANDS_END = 0x2774;
    inline constexpr int32_t OBJECT_COMMANDS_END = 0x98;
    inline constexpr int32_t LAST_MOVER_HELP_COMMAND = 0xf9;

    /// <summary>
    /// Port-only (Redux HD): shows the guide's page of <paramref name="topic"/> in the browser, for a window of the
    /// editor's; without one that opens it, its address.
    /// </summary>
    void openGuide(HWND window, GuideTopic topic)
    {
        // What ShellExecute answers up to this is an error.
        constexpr INT_PTR LAST_SHELL_ERROR = 32;
        const std::string address = guideAddress(topic);

        if (const HINSTANCE opened = ShellExecute(window, _T("open"), address.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            reinterpret_cast<INT_PTR>(opened) <= LAST_SHELL_ERROR)
        {
            AfxMessageBox(guideNotOpenedText(topic).c_str(), MB_OK | MB_ICONINFORMATION);
        }
    }

    /// <summary>Plays the data path's Data\\Sound\\<paramref name="file"/>.</summary>
    void playEditorSound(const char* file)
    {
        CString path = EditorDataPath();
        path += "\\Data\\Sound\\";
        path += file;
        PlaySoundA(path, nullptr, SND_FILENAME | SND_ASYNC);
    }

    /// <summary>
    /// The window a pick on the map is for: a field of a dialog box, or a box, told by messages
    /// (<see cref="WM_EDITOR_PICKED"/>).
    /// </summary>
    class WindowAsker final : public MapPickAsker
    {
    public:
        explicit WindowAsker(const CWnd& window) : _window(window.m_hWnd) {}

        void showPrompt(const char* prompt) override { *prompt != '\0' ? showStatus(prompt) : showIdleStatus(); }

        void picked(const MapPick& pick) override
        {
            const void* const points = pick.isPath ? pick.path.data() : &pick.point;
            const size_t what = pick.isPath ? pick.path.size() : pick.objectId;
            ::SendMessageA(_window, WM_EDITOR_PICKED, what, reinterpret_cast<LPARAM>(points));

            // The original asks the thread for its main window and drops the answer.
            if (const CWnd* active = CWnd::FromHandle(::GetActiveWindow()); active != nullptr)
            {
                ::PostMessageA(active->m_hWnd, WM_COMMAND, ID_PAINT, 0);
            }
        }

        void left() override
        {
            // EB-204 fixed: posted, for the box to come back once the view has its new tool. The box itself may be closing.
            if (::IsWindow(_window))
            {
                ::PostMessageA(_window, WM_EDITOR_PICK_LEFT, 0, 0);
            }
        }

    private:
        HWND _window;
    };

    /// <summary>Port-only (Redux HD): the text box with the keyboard, or null.</summary>
    CWnd* focusedTextBox()
    {
        constexpr int CLASS_NAME_SIZE = 16;
        CWnd* focus = CWnd::GetFocus();
        char className[CLASS_NAME_SIZE] = {};

        if (focus == nullptr || GetClassNameA(focus->m_hWnd, className, CLASS_NAME_SIZE) == 0)
        {
            return nullptr;
        }

        return _stricmp(className, WC_EDITA) == 0 ? focus : nullptr;
    }

    /// <summary>
    /// Port-only (Redux HD): sends <paramref name="message"/> (WM_CUT, WM_COPY or WM_PASTE) to the text box with the
    /// keyboard: the main window's shortcuts take its keys.
    /// </summary>
    /// <returns>Whether there is one.</returns>
    bool sendToTextBox(UINT message)
    {
        CWnd* textBox = focusedTextBox();

        if (textBox != nullptr)
        {
            textBox->SendMessage(message);
        }

        return textBox != nullptr;
    }

    /// <summary>A scroll bar's settings.</summary>
    SCROLLINFO getScrollInfo(CWnd& window, int bar)
    {
        SCROLLINFO info = {sizeof(SCROLLINFO)};
        window.GetScrollInfo(bar, &info, SIF_ALL);
        return info;
    }
}

IMPLEMENT_DYNCREATE(DreditorView, CView)

DreditorView::DreditorView()
{
    const CString lastGamma = AfxGetApp()->GetProfileString("Gamma", "LastGamma", "1.0");
    const double gamma = atof(lastGamma);

    for (int32_t i = 0; i < static_cast<int32_t>(std::size(GAMMAS)); i++)
    {
        if (gamma == static_cast<double>(GAMMAS[i]))
        {
            gammaIndex = i;
        }
    }
}

DreditorView::~DreditorView()
{
    if (dib != nullptr)
    {
        DeleteObject(dib);
    }

    delete memoryDC;
    // The original leaves the objectives dialog to the end of the process.
    delete objectivesDialog;
}

BOOL DreditorView::PreCreateWindow(CREATESTRUCT& cs)
{
    if (!CView::PreCreateWindow(cs))
    {
        return FALSE;
    }

    cs.style &= ~WS_BORDER;
    cs.dwExStyle &= ~WS_EX_CLIENTEDGE;
    return TRUE;
}

void DreditorView::OnDraw(CDC* pDC)
{
    EditorMap* map = static_cast<DreditorDoc*>(m_pDocument)->map;

    // Port: behind the start box there is no map yet. The original draws it without testing for one.
    if (map == nullptr)
    {
        CRect client;
        GetClientRect(&client);
        fillRect(pDC->m_hDC, client, EditorTheme::get().colors().pane);
        return;
    }

    POINT cursor = {};
    cursorOnMap(cursor);
    const bool moved = dragging && scrollAtEdge(cursor);
    scrolled = moved;

    pDC->SelectPalette(&palette, FALSE);
    ::RealizePalette(pDC->m_hDC);
    BITMAPINFO* info = editorPalette->bitmapInfo;
    info->bmiHeader.biWidth = bitsWidth;
    info->bmiHeader.biHeight = -bitsHeight;
    // Original behaviour: the size is given in bits.
    info->bmiHeader.biSizeImage = bitsHeight * bitsWidth * 8;

    if (memoryDC == nullptr)
    {
        memoryDC = new CDC;
        memoryDC->Attach(CreateCompatibleDC(pDC->m_hDC));
    }

    if (dib == nullptr)
    {
        dib = CreateDIBSection(pDC->m_hDC, info, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    }

    HGDIOBJ oldBitmap = SelectObject(memoryDC->m_hDC, dib);

    // EB-205 (fixed): the bitmap keeps the colours it was made with. The match and solo editors have a view each, so one
    // shown again after a map with the other set of tiles drew its map in that one's colours.
    SetDIBColorTable(memoryDC->m_hDC, 0, PALETTE_ENTRIES, info->bmiColors);
    drawMap(memoryDC->m_hDC);
    const int scale = EditorTheme::get().mapScale();
    pDC->SetStretchBltMode(COLORONCOLOR);
    StretchBlt(pDC->m_hDC, 0, 0, bitsWidth * scale, bitsHeight * scale, memoryDC->m_hDC, 0, 0, bitsWidth, bitsHeight,
               SRCCOPY);
    SelectObject(memoryDC->m_hDC, oldBitmap);

    if (moved)
    {
        OnMouseMove(0, CPoint(cursor.x * scale, cursor.y * scale));
    }
}

void DreditorView::drawMoreMarks(const POINT& viewOrigin, HDC dc, const SIZE& size, int32_t zoom)
{
    if (findBar != nullptr)
    {
        findBar->drawMarks(viewOrigin, dc, size, zoom);
    }
}

void DreditorView::addMoreMarks(DrawnState& state)
{
    if (findBar != nullptr)
    {
        findBar->addMarks(state);
    }
}

MapDocument& DreditorView::mapDocument() const
{
    return static_cast<DreditorDoc&>(*m_pDocument);
}

CSize DreditorView::mapArea() const
{
    return mapClient().Size();
}

void DreditorView::redraw()
{
    InvalidateRect(nullptr, TRUE);
}

void DreditorView::redrawNow()
{
    RedrawWindow(nullptr, nullptr, REDRAW_NOW);
}

void DreditorView::holdMouse(bool hold)
{
    if (hold)
    {
        SetCapture();
    }
    else
    {
        ReleaseCapture();
    }
}

void DreditorView::showScroll(const ViewScroll& scroll)
{
    SCROLLINFO info = {sizeof(SCROLLINFO), SIF_RANGE | SIF_PAGE | SIF_POS};
    info.nMax = scroll.range.cx;
    info.nPage = static_cast<UINT>(scroll.page.cx);
    info.nPos = scroll.position.x;
    SetScrollInfo(SB_HORZ, &info, TRUE);
    info.nMax = scroll.range.cy;
    info.nPage = static_cast<UINT>(scroll.page.cy);
    info.nPos = scroll.position.y;
    SetScrollInfo(SB_VERT, &info, TRUE);
}

void DreditorView::showOnTactical(const RECT& rect)
{
    // Of the match and solo missions' views the hidden one leaves the outline to the other (DreditorApp::SwitchView).
    if ((GetStyle() & WS_VISIBLE) != 0)
    {
        tacticalMap->setViewRect(rect);
    }
}

void DreditorView::mapChanged()
{
    tacticalMap->refresh();
}

void DreditorView::playClickSound()
{
    playEditorSound("button7.wav");
}

void DreditorView::playWrongSound()
{
    playEditorSound("wrongbt.WAV");
}

void DreditorView::tell(const CString& message)
{
    CString caption;
    caption.LoadString(MESSAGE_CAPTION);
    MessageBox(message, caption, MB_OK);
}

int32_t DreditorView::pickedLook() const
{
    return mapFeatures->checkedButtonData();
}

int32_t DreditorView::overlayOf(UINT layoutCommand) const
{
    return mapFeatures->buttonData(layoutCommand);
}

bool DreditorView::isSettingObjectives() const
{
    return objectivesDialog != nullptr && ::IsWindowVisible(objectivesDialog->m_hWnd);
}

void DreditorView::OnInitialUpdate()
{
    CView::OnInitialUpdate();
    ModifyStyle(0, WS_HSCROLL | WS_VSCROLL, SWP_FRAMECHANGED);
    EditorTheme::get().themeScrollBars(m_hWnd);
    trackMouse.cbSize = sizeof(TRACKMOUSEEVENT);
    trackMouse.dwFlags = TME_LEAVE;
    trackMouse.hwndTrack = m_hWnd;
    EditorMap* map = static_cast<DreditorDoc*>(m_pDocument)->map;

    // The original reads the map without testing for one.
    if (map != nullptr)
    {
        int32_t left;
        int32_t right;
        int32_t top;
        int32_t bottom;
        mapExtent(&left, &right, &top, &bottom);
        SCROLLINFO info = {sizeof(SCROLLINFO), SIF_RANGE};
        info.nMax = right - left + SCROLL_MARGIN;
        SetScrollInfo(SB_HORZ, &info, TRUE);
        info.nMax = bottom - top + SCROLL_MARGIN;
        SetScrollInfo(SB_VERT, &info, TRUE);
        scrollToMiddle();
    }

    tacticalMap->setDocument(static_cast<DreditorDoc*>(m_pDocument));

    if (palette.m_hObject == nullptr)
    {
        palette.Attach(CreatePalette(editorPalette->gammaPalette));
    }

    showCells = false;
    SetFocus();
    resize(CSize(bitsWidth, bitsHeight), viewZoom);
}

BOOL DreditorView::OnScroll(UINT nScrollCode, UINT nPos, BOOL bDoScroll)
{
    ::InvalidateRgn(m_hWnd, nullptr, TRUE);
    return CView::OnScroll(nScrollCode, nPos, bDoScroll);
}

POINT DreditorView::scrollPosition()
{
    return {getScrollInfo(*this, SB_HORZ).nPos, getScrollInfo(*this, SB_VERT).nPos};
}

void DreditorView::resize(const CSize& size, [[maybe_unused]] float zoom)
{
    const auto roundUp = [](int32_t value) { return value % 4 != 0 ? value / 4 * 4 + 4 : value; };
    bitsWidth = roundUp(size.cx);
    bitsHeight = roundUp(size.cy);
    // The original works out the view's centre from the scroll position and back again, which changes nothing.
    const POINT position = scrollPosition();

    if (dib != nullptr)
    {
        DeleteObject(dib);
        dib = nullptr;
        bits = nullptr;
    }

    scrollTo(position);
    redraw();
}

CRect DreditorView::mapClient() const
{
    const int scale = EditorTheme::get().mapScale();
    CRect client;
    GetClientRect(&client);
    // A part of a map's pixel at the edge counts as one.
    return CRect(0, 0, (client.Width() + scale - 1) / scale, (client.Height() + scale - 1) / scale);
}

CPoint DreditorView::toMapPixels(CPoint point)
{
    const int scale = EditorTheme::get().mapScale();
    return CPoint(point.x / scale, point.y / scale);
}

bool DreditorView::cursorOnMap(POINT& cursor) const
{
    POINT position;

    if (!GetCursorPos(&position))
    {
        return false;
    }

    ::ScreenToClient(m_hWnd, &position);
    cursor = toMapPixels(position);
    return true;
}

void DreditorView::centreCursor()
{
    CRect client;
    GetClientRect(&client);
    CPoint centre = client.CenterPoint();
    ClientToScreen(&centre);
    SetCursorPos(centre.x, centre.y);
}

bool DreditorView::toolsPaused() const
{
    return pausingDialog != nullptr && ::IsWindowVisible(pausingDialog->m_hWnd);
}

BOOL DreditorView::OnCmdMsg(UINT nID, int nCode, void* pExtra, AFX_CMDHANDLERINFO* pHandlerInfo)
{
    // Port: a map whose tiles or objects can't be loaded has already taken the place of the one before, and the original's
    // commands go on without one. The view's and the document's are off until another map opens; New and Open are the
    // program's and the window's.
    if (map() == nullptr)
    {
        return FALSE;
    }

    // EB-085: the original changes the tool in the middle of its use too, and the button's release then ends one that never
    // began.
    if (dragging && nCode == CN_COMMAND && !isTakenInUse(nID))
    {
        return TRUE;
    }

    // Port: the original leaves these on during a pick on the map. A map opened, or the objectives, then took the place of
    // the box that waits for the pick, whose changes were lost, and a save went without them. The view is asked before the
    // document, the window and the program, and a command that's off isn't done (CWnd::OnCommand).
    if (static_cast<UINT>(nCode) == CN_UPDATE_COMMAND_UI && isPicking() && waitsForPick(nID))
    {
        auto& command = *static_cast<CCmdUI*>(pExtra);

        // The program puts the recent maps in their menu as it's asked about the first, and turns them off there
        // (DreditorApp::OnUpdateRecentMaps).
        if (nID != ID_FILE_MRU_FILE1 || command.m_pMenu == nullptr)
        {
            command.Enable(FALSE);
            return TRUE;
        }
    }

    return CView::OnCmdMsg(nID, nCode, pExtra, pHandlerInfo);
}

LRESULT DreditorView::WindowProc(UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_MOUSELEAVE)
    {
        cursorInView = false;
        RedrawWindow(nullptr, nullptr, REDRAW_FRAME);

        if (dragging)
        {
            endDrag();
            Default();
        }
    }

    // Port: as the commands (OnCmdMsg).
    if (std::ranges::contains(MAP_MESSAGES, message) && map() == nullptr)
    {
        return DefWindowProc(message, wParam, lParam);
    }

    return CView::WindowProc(message, wParam, lParam);
}

BEGIN_MESSAGE_MAP(DreditorView, CView)
ON_WM_LBUTTONDOWN()
ON_WM_LBUTTONUP()
ON_WM_MOUSEMOVE()
ON_WM_WINDOWPOSCHANGED()
ON_COMMAND(ID_UNDO, &DreditorView::OnUndo)
ON_UPDATE_COMMAND_UI(ID_UNDO, &DreditorView::OnUpdateUndo)
ON_COMMAND(ID_REDO, &DreditorView::OnRedo)
ON_UPDATE_COMMAND_UI(ID_REDO, &DreditorView::OnUpdateRedo)
ON_COMMAND(ID_VIEW_GRIDLINES, &DreditorView::OnViewGridlines)
ON_UPDATE_COMMAND_UI(ID_VIEW_GRIDLINES, &DreditorView::OnUpdateViewGridlines)
ON_COMMAND(ID_TOOLS_SELECT_AREA, &DreditorView::OnToolsSelectArea)
ON_COMMAND(ID_TOOLS_SELECT, &DreditorView::OnToolsSelect)
ON_COMMAND(ID_PAINT, &DreditorView::OnPaint)
ON_UPDATE_COMMAND_UI(ID_PAINT, &DreditorView::OnUpdatePaint)
ON_UPDATE_COMMAND_UI(ID_TOOLS_SELECT, &DreditorView::OnUpdateToolsSelect)
ON_UPDATE_COMMAND_UI(ID_TOOLS_SELECT_AREA, &DreditorView::OnUpdateToolsSelectArea)
ON_WM_ERASEBKGND()
ON_COMMAND(ID_TOOLS_RAISE_VERTEX, &DreditorView::OnToolsRaiseVertex)
ON_COMMAND(ID_TOOLS_LOWER_VERTEX, &DreditorView::OnToolsLowerVertex)
ON_UPDATE_COMMAND_UI(ID_TOOLS_LOWER_VERTEX, &DreditorView::OnUpdateToolsLowerVertex)
ON_UPDATE_COMMAND_UI(ID_TOOLS_RAISE_VERTEX, &DreditorView::OnUpdateToolsRaiseVertex)
ON_COMMAND(ID_LOWER, &DreditorView::OnLower)
ON_UPDATE_COMMAND_UI(ID_LOWER, &DreditorView::OnUpdateLower)
ON_COMMAND(ID_RAISE, &DreditorView::OnRaise)
ON_UPDATE_COMMAND_UI(ID_RAISE, &DreditorView::OnUpdateRaise)
ON_COMMAND(ID_TOOLS_ERASE, &DreditorView::OnToolsErase)
ON_UPDATE_COMMAND_UI(ID_TOOLS_ERASE, &DreditorView::OnUpdateToolsErase)
ON_COMMAND(ID_ZOOM_OUT, &DreditorView::OnZoomOut)
ON_UPDATE_COMMAND_UI(ID_ZOOM_OUT, &DreditorView::OnUpdateZoomOut)
ON_COMMAND(ID_ZOOM_IN, &DreditorView::OnZoomIn)
ON_UPDATE_COMMAND_UI(ID_ZOOM_IN, &DreditorView::OnUpdateZoomIn)
ON_WM_DESTROY()
ON_COMMAND(ID_SELECT_ALL, &DreditorView::OnSelectAll)
ON_UPDATE_COMMAND_UI(ID_SELECT_ALL, &DreditorView::OnUpdateSelectAll)
ON_COMMAND(ID_EDIT_CUT, &DreditorView::OnEditCut)
ON_UPDATE_COMMAND_UI(ID_EDIT_CUT, &DreditorView::OnUpdateEditCut)
ON_COMMAND(ID_EDIT_COPY, &DreditorView::OnEditCopy)
ON_UPDATE_COMMAND_UI(ID_EDIT_COPY, &DreditorView::OnUpdateEditCopy)
ON_COMMAND(ID_EDIT_PASTE, &DreditorView::OnEditPaste)
ON_UPDATE_COMMAND_UI(ID_EDIT_PASTE, &DreditorView::OnUpdateEditPaste)
ON_COMMAND(ID_EDIT_PASTE_NO_GROUND, &DreditorView::OnEditPasteWithoutGround)
ON_UPDATE_COMMAND_UI(ID_EDIT_PASTE_NO_GROUND, &DreditorView::OnUpdateEditPasteWithoutGround)
ON_COMMAND(ID_EDIT_DUPLICATE, &DreditorView::OnEditDuplicate)
ON_UPDATE_COMMAND_UI(ID_EDIT_DUPLICATE, &DreditorView::OnUpdateEditDuplicate)
ON_WM_RBUTTONUP()
ON_COMMAND(ID_TOOLS_MAKE_HILLY, &DreditorView::OnToolsMakeHilly)
ON_UPDATE_COMMAND_UI(ID_TOOLS_MAKE_HILLY, &DreditorView::OnUpdateToolsMakeHilly)
ON_COMMAND(ID_PREVIOUS_FRAME, &DreditorView::OnPreviousFrame)
ON_COMMAND(ID_NEXT_FRAME, &DreditorView::OnNextFrame)
ON_COMMAND(ID_TOOLS_FLATTEN, &DreditorView::OnToolsFlatten)
ON_COMMAND(ID_KEY_ESCAPE, &DreditorView::OnKeyEscape)
ON_WM_HSCROLL()
ON_WM_VSCROLL()
ON_COMMAND(ID_TOGGLE_CELLS, &DreditorView::OnToggleCells)
ON_UPDATE_COMMAND_UI(ID_TOGGLE_CELLS, &DreditorView::OnUpdateToggleCells)
ON_COMMAND(ID_VIEW_ZOOM_IN, &DreditorView::OnViewZoomIn)
ON_COMMAND(ID_VIEW_ZOOM_OUT, &DreditorView::OnViewZoomOut)
ON_COMMAND(ID_NO_TOOL, &DreditorView::OnNoTool)
ON_COMMAND(ID_MISSION_DROP_ZONES_TEAM_1, &DreditorView::OnMissionDropZonesTeam1)
ON_UPDATE_COMMAND_UI(ID_MISSION_DROP_ZONES_TEAM_1, &DreditorView::OnUpdateMissionDropZonesTeam1)
ON_WM_KEYDOWN()
ON_COMMAND(ID_KEY_F10, &DreditorView::OnKeyF10)
ON_COMMAND(ID_TOOLS_LINK_BUILDINGS, &DreditorView::OnToolsLinkBuildings)
ON_COMMAND(ID_TOOLS_UNLINK_BUILDINGS, &DreditorView::OnToolsUnlinkBuildings)
ON_UPDATE_COMMAND_UI(ID_TOOLS_LINK_BUILDINGS, &DreditorView::OnUpdateToolsLinkBuildings)
ON_WM_LBUTTONDBLCLK()
ON_COMMAND(ID_KEY_ENTER, &DreditorView::OnKeyEnter)
ON_COMMAND(ID_COUNT_BUILDINGS, &DreditorView::OnCountBuildings)
ON_COMMAND(ID_SAVE_MAP_IMAGE, &DreditorView::OnSaveMapImage)
ON_COMMAND(ID_ALLIED, &DreditorView::OnAllied)
ON_UPDATE_COMMAND_UI(ID_ALLIED, &DreditorView::OnUpdateSide)
ON_COMMAND(ID_ENEMY, &DreditorView::OnEnemy)
ON_UPDATE_COMMAND_UI(ID_ENEMY, &DreditorView::OnUpdateSide)
ON_COMMAND(ID_NEUTRAL, &DreditorView::OnNeutral)
ON_UPDATE_COMMAND_UI(ID_NEUTRAL, &DreditorView::OnUpdateSide)
ON_COMMAND(ID_THIRD_SIDE, &DreditorView::OnThirdSide)
ON_UPDATE_COMMAND_UI(ID_THIRD_SIDE, &DreditorView::OnUpdateSide)
ON_COMMAND(ID_UNIT_SETTINGS, &DreditorView::OnUnitSettings)
ON_COMMAND(ID_MISSION_EVENTS, &DreditorView::OnMissionEvents)
ON_UPDATE_COMMAND_UI(ID_MISSION_EVENTS, &DreditorView::OnUpdateMissionEvents)
ON_COMMAND(ID_CONTEXT_HELP, &DreditorView::OnContextHelp)
ON_COMMAND(ID_HELP, &DreditorView::OnHelp)
ON_WM_SETCURSOR()
ON_UPDATE_COMMAND_UI(ID_TOOLS_UNLINK_BUILDINGS, &DreditorView::OnUpdateToolsLinkBuildings)
ON_UPDATE_COMMAND_UI(ID_TOOLS_FLATTEN, &DreditorView::OnUpdateToolsFlatten)
ON_UPDATE_COMMAND_UI(ID_VIEW_ZOOM_IN, &DreditorView::OnUpdateZoomIn)
ON_UPDATE_COMMAND_UI(ID_VIEW_ZOOM_OUT, &DreditorView::OnUpdateZoomOut)
ON_COMMAND(ID_FILE_PRINT, &CView::OnFilePrint)
ON_COMMAND(ID_FILE_PRINT_DIRECT, &CView::OnFilePrint)
ON_COMMAND(ID_FILE_PRINT_PREVIEW, &CView::OnFilePrintPreview)
ON_COMMAND_RANGE(TERRAIN_COMMANDS, TERRAIN_COMMANDS_END, &DreditorView::OnTerrainCommand)
ON_UPDATE_COMMAND_UI_RANGE(OBJECT_COMMANDS, OBJECT_COMMANDS_LAST, &DreditorView::OnUpdateFeatureButton)
ON_UPDATE_COMMAND_UI_RANGE(TERRAIN_COMMANDS, TERRAIN_COMMANDS_END, &DreditorView::OnUpdatePaletteCommand)
ON_UPDATE_COMMAND_UI_RANGE(MOVER_COMMANDS, MOVER_COMMANDS_LAST, &DreditorView::OnUpdateFeatureButton)
ON_COMMAND_RANGE(OVERLAY_COMMANDS, OVERLAY_COMMANDS_LAST, &DreditorView::OnOverlayCommand)
ON_UPDATE_COMMAND_UI_RANGE(OVERLAY_COMMANDS, OVERLAY_COMMANDS_LAST, &DreditorView::OnUpdatePaletteCommand)
ON_MESSAGE(WM_EDITOR_SELECT_OBJECT, &DreditorView::OnSelectObject)
ON_MESSAGE(WM_EDITOR_SELECT_MOVER, &DreditorView::OnSelectMover)
ON_MESSAGE(WM_EDITOR_CENTRE_ON_TACTICAL, &DreditorView::OnCentreOnTacticalPoint)
ON_MESSAGE(WM_EDITOR_SCROLL_VIEW, &DreditorView::OnScrollView)
ON_COMMAND(ID_TOOLS_DAMAGE, &DreditorView::OnToolsDamage)
ON_UPDATE_COMMAND_UI(ID_TOOLS_DAMAGE, &DreditorView::OnUpdateToolsDamage)
ON_COMMAND(ID_TOOLS_REPAIR, &DreditorView::OnToolsRepair)
ON_UPDATE_COMMAND_UI(ID_TOOLS_REPAIR, &DreditorView::OnUpdateToolsDamage)
ON_COMMAND_RANGE(OVERLAY_LAYOUT_COMMANDS, OVERLAY_LAYOUT_COMMANDS_LAST, &DreditorView::OnOverlayLayoutCommand)
ON_UPDATE_COMMAND_UI_RANGE(OVERLAY_LAYOUT_COMMANDS, OVERLAY_LAYOUT_COMMANDS_LAST,
                           &DreditorView::OnUpdateOverlayLayoutCommand)
ON_COMMAND(ID_TOOLS_DRAG_VIEW, &DreditorView::OnToolsDragView)
ON_UPDATE_COMMAND_UI(ID_TOOLS_DRAG_VIEW, &DreditorView::OnUpdateToolsFlatten)
ON_COMMAND(ID_TOOLS_ZOOM_IN, &DreditorView::OnToolsZoomIn)
ON_UPDATE_COMMAND_UI(ID_TOOLS_ZOOM_IN, &DreditorView::OnUpdateToolsFlatten)
ON_COMMAND(ID_TOOLS_ZOOM_OUT, &DreditorView::OnToolsZoomOut)
ON_UPDATE_COMMAND_UI(ID_TOOLS_ZOOM_OUT, &DreditorView::OnUpdateToolsFlatten)
ON_COMMAND(ID_TOOLS_SPRAY_TREES, &DreditorView::OnToolsSprayTrees)
ON_UPDATE_COMMAND_UI(ID_TOOLS_SPRAY_TREES, &DreditorView::OnUpdateToolsFlatten)
ON_COMMAND(IDS_ASSIGN_A_SPECIFIC_HEIGHT, &DreditorView::OnIdsAssignASpecificHeight)
ON_UPDATE_COMMAND_UI(IDS_ASSIGN_A_SPECIFIC_HEIGHT, &DreditorView::OnUpdateIdsAssignASpecificHeight)
ON_COMMAND(ID_TOOLS_ROTATE, &DreditorView::OnToolsRotate)
ON_UPDATE_COMMAND_UI(ID_TOOLS_ROTATE, &DreditorView::OnUpdateToolsRotate)
ON_MESSAGE(WM_EDITOR_PICK, &DreditorView::OnPickOnMap)
ON_COMMAND(ID_ROTATE_BUILDING, &DreditorView::OnRotateBuilding)
ON_UPDATE_COMMAND_UI(ID_ROTATE_BUILDING, &DreditorView::OnUpdateRotateBuilding)
ON_COMMAND_RANGE(ID_LINK_BUILDINGS_TO_THIS, ID_REMOVE_LINKS, &DreditorView::OnLinkClicked)
ON_UPDATE_COMMAND_UI_RANGE(ID_LINK_BUILDINGS_TO_THIS, ID_REMOVE_LINKS, &DreditorView::OnUpdateObjectSettings)
ON_COMMAND(ID_BUILDING_SETTINGS, &DreditorView::OnBuildingSettings)
ON_UPDATE_COMMAND_UI(ID_BUILDING_SETTINGS, &DreditorView::OnUpdateObjectSettings)
ON_COMMAND(ID_DROP_ZONE_SETTINGS, &DreditorView::OnDropZoneSettings)
ON_UPDATE_COMMAND_UI(ID_DROP_ZONE_SETTINGS, &DreditorView::OnUpdateObjectSettings)
ON_COMMAND_RANGE(ID_MISSION_TIME_OF_DAY_DAY, ID_MISSION_TIME_OF_DAY_NIGHT, &DreditorView::OnMissionTimeOfDay)
ON_UPDATE_COMMAND_UI_RANGE(ID_MISSION_TIME_OF_DAY_DAY, ID_MISSION_TIME_OF_DAY_NIGHT,
                           &DreditorView::OnUpdateMissionTimeOfDay)
ON_COMMAND_RANGE(MISSION_WEATHER_FIRST_COMMAND, MISSION_WEATHER_LAST_COMMAND, &DreditorView::OnMissionWeather)
ON_UPDATE_COMMAND_UI_RANGE(MISSION_WEATHER_FIRST_COMMAND, MISSION_WEATHER_LAST_COMMAND,
                           &DreditorView::OnUpdateMissionWeather)
ON_UPDATE_COMMAND_UI(ID_INDICATOR_SETTING, &DreditorView::OnUpdateIndicatorSetting)
ON_UPDATE_COMMAND_UI_RANGE(ID_INDICATOR_UNITS, ID_INDICATOR_NEEDS, &DreditorView::OnUpdateIndicatorMatchOnly)
END_MESSAGE_MAP()

void DreditorView::OnLButtonDown(UINT nFlags, CPoint point)
{
    // Port-only (Redux HD): the Find bar lies on the view, so MFC leaves the keys with it.
    SetFocus();
    const CString delta = press(toMapPixels(point), nFlags);

    if (statusBar != nullptr)
    {
        statusBar->showText(PANE_DELTA, delta);
    }

    Default();
}

void DreditorView::OnLButtonUp([[maybe_unused]] UINT nFlags, [[maybe_unused]] CPoint point)
{
    if (dragging)
    {
        endDrag();
    }

    Default();
}

void DreditorView::OnMouseMove(UINT nFlags, CPoint point)
{
    point = toMapPixels(point);
    _TrackMouseEvent(&trackMouse);
    cursorInView = true;

    if (!hasMoved(point))
    {
        Default();
        return;
    }

    if (statusBar != nullptr)
    {
        const PlaceTexts texts = placeTexts(point);
        statusBar->showText(PANE_CELL, texts.cell);
        statusBar->showText(PANE_X, texts.x);
        statusBar->showText(PANE_Y, texts.y);
        statusBar->showText(PANE_Z, texts.z);
        statusBar->showText(PANE_AREA, texts.area);
        statusBar->showText(PANE_BLOCK, texts.block);
        statusBar->showText(PANE_VERTEX, texts.vertex);
        statusBar->showText(PANE_RANGE, texts.range);
    }

    moveTo(point, nFlags);
    Default();
}

void DreditorView::OnWindowPosChanged(WINDOWPOS* lpwndpos)
{
    if ((lpwndpos->flags & SWP_NOSIZE) == 0)
    {
        const int scale = EditorTheme::get().mapScale();
        resize(CSize((lpwndpos->cx + scale - 1) / scale, (lpwndpos->cy + scale - 1) / scale), viewZoom);
    }

    CView::OnWindowPosChanged(lpwndpos);

    if (findBar != nullptr)
    {
        findBar->place();
    }
}

void DreditorView::OnUpdateUndo(CCmdUI* pCmdUI)
{
    showStep(pCmdUI);
}

void DreditorView::OnUpdateRedo(CCmdUI* pCmdUI)
{
    showStep(pCmdUI);
}

void DreditorView::showStep(CCmdUI* pCmdUI)
{
    const CommandState state = stateOf(pCmdUI->m_nID);

    if (!state.text.IsEmpty())
    {
        pCmdUI->SetText(state.text);
    }

    pCmdUI->Enable(state.isEnabled);
}

void DreditorView::OnUpdateViewGridlines(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(gridlines);
}

void DreditorView::OnPaint()
{
    command(ID_PAINT);
}

void DreditorView::OnUpdatePaint(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(!selectMode);
}

void DreditorView::OnUpdateToolsSelect(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(toolCommand == ID_TOOLS_SELECT ? 1 : 0);
}

void DreditorView::OnUpdateToolsSelectArea(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(toolCommand == ID_TOOLS_SELECT_AREA ? 1 : 0);
}

BOOL DreditorView::OnEraseBkgnd([[maybe_unused]] CDC* pDC)
{
    // The bitmap covers the window.
    return TRUE;
}

void DreditorView::OnToolsRaiseVertex()
{
    command(ID_TOOLS_RAISE_VERTEX);
}

void DreditorView::OnToolsLowerVertex()
{
    command(ID_TOOLS_LOWER_VERTEX);
}

void DreditorView::OnUpdateToolsLowerVertex(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(toolCommand == ID_TOOLS_LOWER_VERTEX ? 1 : 0);
}

void DreditorView::OnUpdateToolsRaiseVertex(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(toolCommand == ID_TOOLS_RAISE_VERTEX ? 1 : 0);
}

void DreditorView::OnLower()
{
    command(ID_LOWER);
}

void DreditorView::OnUpdateLower(CCmdUI* pCmdUI)
{
    // The original asks a vertex tool whether the selection can be lowered (0x004158c0), which always says yes; with
    // no vertex selected the item is left as it is.
    if (!map()->selectedVertices.empty())
    {
        pCmdUI->Enable(TRUE);
    }
}

void DreditorView::OnRaise()
{
    command(ID_RAISE);
}

void DreditorView::OnUpdateRaise(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(TRUE);
}

void DreditorView::OnUpdateToolsErase(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(TRUE);
    pCmdUI->SetCheck(toolCommand == ID_TOOLS_ERASE);
}

void DreditorView::OnUpdateZoomOut(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(stateOf(pCmdUI->m_nID).isEnabled);
}

void DreditorView::OnUpdateZoomIn(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(stateOf(pCmdUI->m_nID).isEnabled);
    redraw();
}

void DreditorView::OnDestroy()
{
    putAwayTool();
    CView::OnDestroy();
}

void DreditorView::OnUpdateSelectAll(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(stateOf(pCmdUI->m_nID).isEnabled);
}

void DreditorView::OnUpdateEditCut(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(focusedTextBox() != nullptr || stateOf(ID_EDIT_CUT).isEnabled);
}

void DreditorView::OnUpdateEditCopy(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(focusedTextBox() != nullptr || canCopyObjects());
}

void DreditorView::OnEditPaste()
{
    if (!sendToTextBox(WM_PASTE))
    {
        pasteCommand(true);
    }
}

void DreditorView::OnUpdateEditPaste(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(focusedTextBox() != nullptr || canPasteObjects());
}

void DreditorView::OnEditPasteWithoutGround()
{
    // The accelerator comes here whatever the menu shows.
    if (focusedTextBox() == nullptr && canPasteWithoutGround())
    {
        pasteCommand(false);
    }
}

void DreditorView::OnUpdateEditPasteWithoutGround(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(focusedTextBox() == nullptr && canPasteWithoutGround());
}

void DreditorView::OnEditDuplicate()
{
    duplicateCommand();
}

void DreditorView::OnUpdateEditDuplicate(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(focusedTextBox() == nullptr && canCopyObjects());
}

void DreditorView::OnRButtonUp([[maybe_unused]] UINT nFlags, CPoint point)
{
    // Port: the menu's commands aren't taken while a tool is in use (OnCmdMsg). During a pick on the map they would change
    // what the box that waits for it is about, or put another box in its place.
    if (dragging || isPicking())
    {
        Default();
        return;
    }

    // Port-only (Redux HD): as OnLButtonDown, or the menu's Cut, Copy and Paste would go to the Find bar's text.
    SetFocus();

    if (clickForMenu(toMapPixels(point)))
    {
        clickedTopic = clickedObject == nullptr                                    ? GuideTopic::Select
                       : isMoverClass(objectIdClass(clickedObject->id))            ? GuideTopic::Units
                       : objectIdClass(clickedObject->id) == OBJECT_CLASS_DROPZONE ? GuideTopic::DropZones
                                                                                   : GuideTopic::Buildings;
        CMenu menu;

        // EB-089 fixed: the original shows the menu at the click's window position taken as a screen position.
        if (CMenu* popup = popupMenu(clickedObject, menu); popup != nullptr)
        {
            ClientToScreen(&point);
            popup->TrackPopupMenu(TPM_LEFTALIGN | TPM_RIGHTBUTTON, point.x, point.y, this, nullptr);
        }
    }

    Default();
}

CMenu* DreditorView::popupMenu([[maybe_unused]] EditorObject* object, [[maybe_unused]] CMenu& menu)
{
    return nullptr;
}

CMenu* DreditorView::loadPopupMenu(EditorObject* object, CMenu& menu, UINT missionMenu, UINT buildingMenu)
{
    const PopupMenu contents = popupOf(object, missionMenu, buildingMenu);
    menu.Attach(LoadMenuA(AfxGetResourceHandle(), MAKEINTRESOURCEA(contents.menu)));
    CMenu* popup = CMenu::FromHandle(::GetSubMenu(menu.m_hMenu, 0));

    if (contents.checked != 0)
    {
        CheckMenuItem(popup->m_hMenu, contents.checked, MF_CHECKED);
    }

    for (const UINT command : contents.removed)
    {
        RemoveMenu(popup->m_hMenu, command, MF_BYCOMMAND);
    }

    if (contents.startsWithSeparator)
    {
        RemoveMenu(popup->m_hMenu, 0, MF_BYPOSITION);
    }

    for (const UINT command : POPUP_EDIT_COMMANDS)
    {
        EnableMenuItem(popup->m_hMenu, command, MF_BYCOMMAND | (popupEnables(command) ? MF_ENABLED : MF_GRAYED));
    }

    return popup;
}

void DreditorView::openSettings(bool isTeam2)
{
    SettingsPlayerDialog dialog(*map(), isTeam2, this);

    if (dialog.DoModal() == IDOK || dialog.isBriefingChanged())
    {
        m_pDocument->SetModifiedFlag(TRUE);
    }
}

void DreditorView::OnToolsMakeHilly()
{
    command(ID_TOOLS_MAKE_HILLY);
}

void DreditorView::OnUpdateToolsMakeHilly(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(toolCommand == static_cast<int32_t>(pCmdUI->m_nID) ? 1 : 0);
    pCmdUI->Enable(TRUE);
}

void DreditorView::OnPreviousFrame()
{
    command(ID_PREVIOUS_FRAME);
}

void DreditorView::OnNextFrame()
{
    command(ID_NEXT_FRAME);
}

void DreditorView::OnToolsFlatten()
{
    command(ID_TOOLS_FLATTEN);
}

void DreditorView::OnKeyEscape()
{
    command(ID_KEY_ESCAPE);
}

void DreditorView::OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
{
    POINT delta = {0, 0};
    bool step = true;

    switch (nSBCode)
    {
        case SB_LINELEFT:
        {
            delta.x = -SCROLL_STEP;
            break;
        }

        case SB_LINERIGHT:
        {
            delta.x = SCROLL_STEP;
            break;
        }

        case SB_PAGELEFT:
        {
            delta.x = -static_cast<int32_t>(getScrollInfo(*this, SB_HORZ).nPage);
            break;
        }

        case SB_PAGERIGHT:
        {
            delta.x = static_cast<int32_t>(getScrollInfo(*this, SB_HORZ).nPage);
            break;
        }

        case SB_THUMBPOSITION:
        case SB_THUMBTRACK:
        {
            scrollTo({static_cast<int32_t>(nPos), getScrollInfo(*this, SB_VERT).nPos});
            step = false;
            break;
        }

        default:
        {
            step = false;
            break;
        }
    }

    if (step)
    {
        scrollBy(delta);
    }

    CView::OnHScroll(nSBCode, nPos, pScrollBar);
}

void DreditorView::OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
{
    POINT delta = {0, 0};
    bool step = true;

    switch (nSBCode)
    {
        case SB_LINEUP:
        {
            delta.y = -SCROLL_STEP;
            break;
        }

        case SB_LINEDOWN:
        {
            delta.y = SCROLL_STEP;
            break;
        }

        case SB_PAGEUP:
        {
            delta.y = -static_cast<int32_t>(getScrollInfo(*this, SB_VERT).nPage);
            break;
        }

        case SB_PAGEDOWN:
        {
            delta.y = static_cast<int32_t>(getScrollInfo(*this, SB_VERT).nPage);
            break;
        }

        case SB_THUMBPOSITION:
        case SB_THUMBTRACK:
        {
            scrollTo({getScrollInfo(*this, SB_HORZ).nPos, static_cast<int32_t>(nPos)});
            step = false;
            break;
        }

        default:
        {
            step = false;
            break;
        }
    }

    if (step)
    {
        scrollBy(delta);
    }

    CView::OnVScroll(nSBCode, nPos, pScrollBar);
}

void DreditorView::OnToggleCells()
{
    cellsCommand();
}

void DreditorView::OnUpdateToggleCells(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(showCells);
}

void DreditorView::OnViewZoomIn()
{
    zoomCommand(true);
}

void DreditorView::OnViewZoomOut()
{
    zoomCommand(false);
}

void DreditorView::OnUpdateMissionDropZonesTeam1(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(stateOf(pCmdUI->m_nID).isEnabled);
}

void DreditorView::OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags)
{
    // Original behaviour: Shift alone isn't passed on.
    if (nChar == VK_SHIFT)
    {
        return;
    }

    if (nChar == VK_TAB)
    {
        // Ctrl+Tab turns the Map Features palette's page. EB-091: the original's test for Shift (the page before) is
        // always false, so Ctrl+Shift+Tab turns forward too.
        if (GetKeyState(VK_CONTROL) < 0 && mapFeatures != nullptr)
        {
            mapFeatures->cyclePage(1);
            Default();
            return;
        }
    }
    else if ((nChar == VK_F7 || nChar == VK_F8) && mapFeatures != nullptr)
    {
        gammaIndex += nChar == VK_F7 ? -1 : 1;

        if (gammaIndex < 0)
        {
            gammaIndex = GAMMA_STEPS - 1;
        }

        if (gammaIndex > GAMMA_STEPS - 1)
        {
            gammaIndex = 0;
        }

        editorPalette->setGamma(gammaIndex < static_cast<int32_t>(std::size(GAMMAS)) ? GAMMAS[gammaIndex]
                                                                                     : GAMMA_PAST_TABLE);
        resize(mapClient().Size(), 1.0f);

        if (mapFeatures != nullptr)
        {
            mapFeatures->cyclePage(0);
        }

        RedrawWindow(nullptr, nullptr, REDRAW_NOW);
    }

    CView::OnKeyDown(nChar, nRepCnt, nFlags);
}

void DreditorView::OnKeyF10()
{
    playClickSound();
    OnKeyDown(VK_F10, 1, 0);
}

void DreditorView::OnToolsLinkBuildings()
{
    command(ID_TOOLS_LINK_BUILDINGS);
}

void DreditorView::OnToolsUnlinkBuildings()
{
    command(ID_TOOLS_UNLINK_BUILDINGS);
}

void DreditorView::OnUpdateToolsLinkBuildings(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(toolCommand == static_cast<int32_t>(pCmdUI->m_nID) ? 1 : 0);
}

void DreditorView::OnLButtonDblClk(UINT nFlags, CPoint point)
{
    // EB-159 fixed: the original opens a unit's settings during a pick on the map too, and deletes the dialog that waits for
    // it.
    if (toolCommand == ORDERS_PATH_COMMAND)
    {
        Default();
        return;
    }

    // Port-only (Redux HD): the building under the pointer, or the unit there or beside it. The box opens after this message,
    // which the button's release follows.
    if (const UINT settings = settingsAt(toMapPixels(point)); settings != 0)
    {
        PostMessageA(WM_COMMAND, settings);
        Default();
        return;
    }

    if (EditorObject* const mover = unitNear(toMapPixels(point)); mover != nullptr)
    {
        openUnitSettings(static_cast<MoverObject&>(*mover));
        Default();
        return;
    }

    // Port: the original loses a quick second click with these, so two on a control left it taken.
    if (toolCommand == ID_TOOLS_LINK_BUILDINGS || toolCommand == ID_TOOLS_UNLINK_BUILDINGS)
    {
        OnLButtonDown(nFlags, point);
        return;
    }

    Default();
}

void DreditorView::closeMapDialogs()
{
    // Port: the original keeps the object last right-clicked, which goes with its map.
    clickedObject = nullptr;
    clickedTopic = GuideTopic::Select;

    if (objectivesDialog == nullptr && pausingDialog == nullptr)
    {
        return;
    }

    delete objectivesDialog;
    objectivesDialog = nullptr;

    if (pausingDialog != nullptr)
    {
        pausingDialog->DestroyWindow();
        delete pausingDialog;
        pausingDialog = nullptr;
    }

    selectTool(false, ID_TOOLS_SELECT);
}

void DreditorView::openUnitSettings(MoverObject& mover)
{
    openPausing(std::make_unique<UnitSettingsDialog>(*map(), mover, this), UnitSettingsDialog::IDD);
}

bool DreditorView::hasEventsOpen() const
{
    const auto* const events = dynamic_cast<const EventsDialog*>(pausingDialog);
    return events != nullptr && !events->isClosed();
}

bool DreditorView::returnToEvents()
{
    if (!hasEventsOpen())
    {
        return false;
    }

    auto* const events = static_cast<EventsDialog*>(pausingDialog);

    if (!events->IsWindowVisible())
    {
        selectTool(false, ID_TOOLS_SELECT);
        events->comeBack();
    }

    return true;
}

bool DreditorView::returnToBox()
{
    if (returnToEvents())
    {
        return true;
    }

    if (!isPicking())
    {
        return false;
    }

    // The box hears that its pick was left (WindowAsker::left).
    doneCommand();
    return true;
}

void DreditorView::openPausing(std::unique_ptr<CDialog> dialog, UINT id)
{
    if (returnToEvents())
    {
        return;
    }

    if (pausingDialog != nullptr)
    {
        pausingDialog->DestroyWindow();
        delete pausingDialog;
    }

    CDialog* const shown = dialog.release();
    pausingDialog = shown;
    shown->Create(id, this);
    shown->CenterWindow();
    shown->ShowWindow(SW_SHOW);
    pickingForUnit = true;
}

void DreditorView::OnMissionEvents()
{
    openPausing(std::make_unique<EventsDialog>(*map(), this), EventsDialog::IDD);
}

void DreditorView::OnUpdateMissionEvents(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(canEditObjects() ? TRUE : FALSE);
}

void DreditorView::OnKeyEnter()
{
    command(ID_KEY_ENTER);
}

void DreditorView::OnCountBuildings()
{
    countBuildingsCommand();
}

void DreditorView::OnSaveMapImage()
{
    playClickSound();
    // The whole map at the current zoom, as a Targa.
    CFileDialog dialog(FALSE, nullptr, nullptr, OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT, nullptr, nullptr);
    dialog.GetOFN().lpstrDefExt = "tga";

    if (dialog.DoModal() != IDOK)
    {
        return;
    }

    CWaitCursor wait;
    int32_t left;
    int32_t right;
    int32_t top;
    int32_t bottom;
    mapExtent(&left, &right, &top, &bottom);
    const int32_t height = bottom - top;
    const int32_t width = right - left;
    std::vector<uint8_t> buffer;

    try
    {
        buffer.resize(static_cast<size_t>(height) * width);
    }
    catch (const std::bad_alloc&)
    {
        CString message;
        message.LoadString(IDS_NOT_ENOUGH_MEMORY_TRY);
        tell(message);
        return;
    }

    map()->saveImage(dialog.GetPathName(), {left, top}, buffer.data(), width, height, zoomLevel());
}

void DreditorView::OnAllied()
{
    command(ID_ALLIED);
}

void DreditorView::OnEnemy()
{
    command(ID_ENEMY);
}

void DreditorView::OnNeutral()
{
    command(ID_NEUTRAL);
}

void DreditorView::OnThirdSide()
{
    command(ID_THIRD_SIDE);
}

void DreditorView::OnUpdateSide(CCmdUI* pCmdUI)
{
    if (stateOf(pCmdUI->m_nID).isChecked)
    {
        pCmdUI->SetCheck(1);
    }
}

void DreditorView::OnUnitSettings()
{
    if (clickedObject == nullptr)
    {
        return;
    }

    if (returnToEvents())
    {
        return;
    }

    playClickSound();

    if (pausingDialog != nullptr)
    {
        // An open dialog goes, and the view goes back to the select tool.
        pausingDialog->DestroyWindow();
        delete pausingDialog;
        pausingDialog = nullptr;
        // Port-only (Redux HD): the units selected stay so, as the box gives their equipment to all of them.
        std::vector<EditorObject*> units;
        std::ranges::copy_if(map()->movers, std::back_inserter(units), &EditorObject::selected);
        selectTool(false, ID_TOOLS_SELECT);
        std::ranges::for_each(units, [](EditorObject* unit) { unit->selected = true; });
    }

    openUnitSettings(static_cast<MoverObject&>(*clickedObject));
}

void DreditorView::OnContextHelp()
{
    // The help of the current tool's kind.
    const int32_t command = toolCommand;
    GuideTopic topic = GuideTopic::Units;

    if (command >= TEXTURE_COMMANDS && command <= LAST_TEXTURE_COMMAND)
    {
        topic = GuideTopic::Terrain;
    }
    else if ((command >= static_cast<int32_t>(OVERLAY_COMMANDS) && command < OVERLAY_COMMANDS_END) ||
             (command >= static_cast<int32_t>(OVERLAY_LAYOUT_COMMANDS) && command < OVERLAY_LAYOUT_COMMANDS_END))
    {
        topic = GuideTopic::Roads;
    }
    else if (command >= OBJECT_COMMANDS && command < OBJECT_COMMANDS_END)
    {
        topic = GuideTopic::Buildings;
    }
    else if (command < MOVER_COMMANDS || command > LAST_MOVER_HELP_COMMAND)
    {
        // The select tools tell by what was right-clicked last. Port: kept then, as the object may be gone.
        if (command != ID_TOOLS_SELECT_AREA && command != ID_TOOLS_SELECT)
        {
            topic = GuideTopic::Ground;
        }
        else
        {
            topic = clickedTopic;
        }
    }

    openGuide(GetSafeHwnd(), topic);
}

void DreditorView::OnHelp()
{
    openGuide(GetSafeHwnd(), GuideTopic::All);
}

BOOL DreditorView::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
    // The tool's cursor is drawn into the map; the system's is hidden over it.
    if (nHitTest == HTCLIENT)
    {
        SetCursor(nullptr);
        return TRUE;
    }

    return static_cast<BOOL>(Default());
}

void DreditorView::OnUpdateToolsFlatten(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(toolCommand == static_cast<int32_t>(pCmdUI->m_nID) ? 1 : 0);
    pCmdUI->Enable(TRUE);
}

void DreditorView::OnUpdateFeatureButton(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(TRUE);
    pCmdUI->SetCheck(toolCommand == static_cast<int32_t>(pCmdUI->m_nID) ? 1 : 0);
}

void DreditorView::OnUpdatePaletteCommand(CCmdUI* pCmdUI)
{
    const CommandState state = stateOf(pCmdUI->m_nID);
    pCmdUI->SetCheck(state.isChecked);

    if (selectMode)
    {
        pCmdUI->Enable(state.isEnabled);
    }
}

void DreditorView::OnToolsDamage()
{
    command(ID_TOOLS_DAMAGE);
}

void DreditorView::OnUpdateToolsDamage(CCmdUI* pCmdUI)
{
    const CommandState state = stateOf(pCmdUI->m_nID);
    pCmdUI->Enable(state.isEnabled);
    pCmdUI->SetCheck(state.isChecked);
}

void DreditorView::OnToolsRepair()
{
    command(ID_TOOLS_REPAIR);
}

void DreditorView::OnUpdateOverlayLayoutCommand(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(toolCommand == static_cast<int32_t>(pCmdUI->m_nID) ? 1 : 0);
}

void DreditorView::OnToolsDragView()
{
    command(ID_TOOLS_DRAG_VIEW);
}

void DreditorView::OnToolsZoomIn()
{
    command(ID_TOOLS_ZOOM_IN);
}

void DreditorView::OnToolsZoomOut()
{
    command(ID_TOOLS_ZOOM_OUT);
}

void DreditorView::OnIdsAssignASpecificHeight()
{
    if (!stateOf(IDS_ASSIGN_A_SPECIFIC_HEIGHT).isEnabled)
    {
        return;
    }

    playClickSound();
    SetHeightDialog dialog(*map(), this);
    dialog.DoModal();
    mapChanged();
}

void DreditorView::OnUpdateIdsAssignASpecificHeight(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(stateOf(pCmdUI->m_nID).isEnabled);
}

void DreditorView::OnUpdateToolsRotate(CCmdUI* pCmdUI)
{
    const CommandState state = stateOf(pCmdUI->m_nID);
    pCmdUI->Enable(state.isEnabled);
    pCmdUI->SetCheck(state.isChecked);
}

LRESULT DreditorView::OnPickOnMap(WPARAM wParam, LPARAM lParam)
{
    if (!startPick(static_cast<int32_t>(wParam), std::make_unique<WindowAsker>(*reinterpret_cast<const CWnd*>(lParam))))
    {
        return 0;
    }

    // The dialog that asked is hidden while the pick goes on; the flag tells which.
    if (objectivesDialog != nullptr && ::IsWindowVisible(objectivesDialog->m_hWnd))
    {
        objectivesDialog->ShowWindow(SW_HIDE);
        pickingForUnit = false;
    }

    if (pausingDialog != nullptr && ::IsWindowVisible(pausingDialog->m_hWnd))
    {
        pausingDialog->ShowWindow(SW_HIDE);
        pickingForUnit = true;
    }

    redraw();
    return 0;
}

void DreditorView::OnUpdateRotateBuilding(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(stateOf(pCmdUI->m_nID).isEnabled);
}

void DreditorView::OnLinkClicked(UINT nID)
{
    command(nID);
}

void DreditorView::OnBuildingSettings()
{
    if (clickedObject == nullptr)
    {
        return;
    }

    playClickSound();
    BuildingSettingsDialog(*map(), *clickedObject, this).DoModal();
}

void DreditorView::OnDropZoneSettings()
{
    playClickSound();

    if (DropZoneSettingsDialog(*map(), this).DoModal() == IDOK)
    {
        redrawNow();
        mapChanged();
    }
}

void DreditorView::OnUpdateObjectSettings(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(stateOf(pCmdUI->m_nID).isEnabled);
}

void DreditorView::OnMissionTimeOfDay(UINT nID)
{
    timeOfDayCommand(nID);
}

void DreditorView::OnUpdateMissionTimeOfDay(CCmdUI* pCmdUI)
{
    pCmdUI->SetRadio(stateOf(pCmdUI->m_nID).isChecked);
}

void DreditorView::OnMissionWeather(UINT nID)
{
    weatherCommand(nID);
}

void DreditorView::OnUpdateMissionWeather(CCmdUI* pCmdUI)
{
    pCmdUI->SetRadio(stateOf(pCmdUI->m_nID).isChecked);
}

void DreditorView::OnUpdateIndicatorSetting(CCmdUI* pCmdUI)
{
    showInPane(pCmdUI, missionSetting());
}

void DreditorView::OnUpdateIndicatorMatchOnly(CCmdUI* pCmdUI)
{
    pCmdUI->SetText("");
}

void DreditorView::showInPane(CCmdUI* pCmdUI, const CString& text)
{
    pCmdUI->Enable(TRUE);

    if (statusBar != nullptr && statusBar->m_hWnd != nullptr)
    {
        statusBar->showText(statusBar->CommandToIndex(pCmdUI->m_nID), text);
    }
}

void DreditorView::OnUndo()
{
    undoCommand();
}

void DreditorView::OnRedo()
{
    redoCommand();
}

void DreditorView::OnViewGridlines()
{
    gridlinesCommand();
}

void DreditorView::OnToolsSelectArea()
{
    selectCommand(true);
}

void DreditorView::OnToolsSelect()
{
    selectCommand(false);
}

void DreditorView::OnToolsErase()
{
    eraseCommand();
}

void DreditorView::OnZoomOut()
{
    zoomed(false);
}

void DreditorView::OnZoomIn()
{
    zoomed(true);
}

void DreditorView::OnSelectAll()
{
    selectAllCommand();
}

void DreditorView::OnEditCut()
{
    if (!sendToTextBox(WM_CUT))
    {
        cutCommand();
    }
}

void DreditorView::OnEditCopy()
{
    if (!sendToTextBox(WM_COPY))
    {
        copyCommand();
    }
}

void DreditorView::OnNoTool()
{
    noToolCommand();
}

void DreditorView::OnMissionDropZonesTeam1()
{
    dropZoneCommand(false);
}

void DreditorView::OnTerrainCommand(UINT nID)
{
    terrainCommand(nID);
}

void DreditorView::OnOverlayCommand(UINT nID)
{
    // The one in use is put away, which changes nothing in the frame.
    const bool isPutAway = toolCommand == static_cast<int32_t>(nID);
    overlayCommand(nID);

    if (auto* frame = static_cast<CFrameWnd*>(AfxGetApp()->GetMainWnd()); frame != nullptr && !isPutAway)
    {
        frame->RecalcLayout(TRUE);
    }
}

LRESULT DreditorView::OnSelectObject(WPARAM wParam, LPARAM lParam)
{
    pickObject(static_cast<int32_t>(wParam), static_cast<int32_t>(lParam));
    return 0;
}

LRESULT DreditorView::OnSelectMover(WPARAM wParam, LPARAM lParam)
{
    pickMover(static_cast<int32_t>(wParam), static_cast<int32_t>(lParam));
    return 0;
}

LRESULT DreditorView::OnCentreOnTacticalPoint([[maybe_unused]] WPARAM wParam, LPARAM lParam)
{
    centreOnTactical(*reinterpret_cast<const POINT*>(lParam));
    return 0;
}

LRESULT DreditorView::OnScrollView(WPARAM wParam, LPARAM lParam)
{
    const POINT& point = *reinterpret_cast<const POINT*>(lParam);

    // A scroll step (wParam 0), or the view position to have in the middle.
    if (wParam != 0)
    {
        centreOn(point);
    }
    else
    {
        scrollBy(point);
    }

    return 0;
}

void DreditorView::OnOverlayLayoutCommand(UINT nID)
{
    overlayLayoutCommand(nID);
}

void DreditorView::OnToolsSprayTrees()
{
    sprayTreesCommand();
}

void DreditorView::OnToolsRotate()
{
    rotateCommand();
}

void DreditorView::OnRotateBuilding()
{
    rotateClicked();
}
