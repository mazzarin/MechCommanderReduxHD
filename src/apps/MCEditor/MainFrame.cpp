#include "stdafx.h"
#include "MainFrame.h"
#include "DialogTheme.h"
#include "DreditorDoc.h"
#include "DreditorView.h"
#include "EditorMap.h"
#include "EditorTheme.h"
#include "EditorVisualManager.h"
#include "MissionRecovery.h"
#include "ViewTools.h"
#include "resource.h"

namespace
{
    /// <summary>The window class registered for the frame; DreditorApp looks for it to find a running editor.</summary>
    constexpr char WINDOW_CLASS[] = "MCEDITORWND";

    /// <summary>
    /// The status bar's panes: (Redux HD) the map's problems, the menu prompt, then the cursor's map coordinates and
    /// selection; then (port-only) the mission's time of day and weather, and (Redux HD) a match map's units, turrets and
    /// what it needs, blank on a single-player map.
    /// </summary>
    constexpr UINT INDICATORS[] = {
        ID_INDICATOR_PROBLEMS, ID_SEPARATOR,         ID_INDICATOR_CELL,   ID_INDICATOR_X,       ID_INDICATOR_Y,
        ID_INDICATOR_Z,        ID_INDICATOR_BLOCK,   ID_INDICATOR_VERTEX, ID_INDICATOR_DELTA,   ID_INDICATOR_RANGE,
        ID_INDICATOR_AREA,     ID_INDICATOR_SETTING, ID_INDICATOR_UNITS,  ID_INDICATOR_TURRETS, ID_INDICATOR_NEEDS,
    };

    /// <summary>The tool bars' control ids.</summary>
    constexpr UINT MAIN_BAR_ID = 0x80;
    constexpr UINT STANDARD_BAR_ID = 0x81;

    /// <summary>The tool bars' commands, 0 for a line between two groups.</summary>
    const std::vector<UINT> STANDARD_COMMANDS = {
        ID_FILE_NEW,       ID_FILE_OPEN, ID_FILE_SAVE, 0, ID_UNDO, ID_REDO, 0, IDS_ASSIGN_A_SPECIFIC_HEIGHT,
        ID_VIEW_GRIDLINES,
    };

    const std::vector<UINT> TOOL_COMMANDS = {
        ID_TOOLS_SELECT,
        ID_TOOLS_SELECT_AREA,
        ID_TOOLS_DRAG_VIEW,
        ID_TOOLS_ZOOM_IN,
        ID_TOOLS_ZOOM_OUT,
        0,
        ID_TOOLS_SPRAY_TREES,
        ID_TOOLS_ERASE,
        ID_TOOLS_ROTATE,
        0,
        ID_TOOLS_RAISE_VERTEX,
        ID_TOOLS_LOWER_VERTEX,
        ID_TOOLS_MAKE_HILLY,
        ID_TOOLS_FLATTEN,
        0,
        ID_TOOLS_LINK_BUILDINGS,
        ID_TOOLS_UNLINK_BUILDINGS,
        ID_TOOLS_DAMAGE,
        ID_TOOLS_REPAIR,
    };

    /// <summary>The panes' first sizes, in pixels at the standard scale.</summary>
    const CSize TACTICAL_MAP_SIZE(320, 250);
    const CSize MAP_FEATURES_SIZE(320, 560);
    const CSize PROBLEMS_SIZE(640, 138);

    /// <summary>The Mission menu's position in the menu bar.</summary>
    constexpr UINT MISSION_MENU_POSITION = 3;

    /// <summary>Port-only (Redux HD): the timer that keeps a recovery copy.</summary>
    constexpr UINT_PTR RECOVERY_TIMER = 1;
    /// <summary>
    /// Port-only (Redux HD): the timer that lists the map's problems once it has stopped changing, in milliseconds.
    /// </summary>
    constexpr UINT_PTR PROBLEMS_TIMER = 2;
    constexpr UINT PROBLEMS_INTERVAL = 600;
    /// <summary>Port-only (Redux HD): what the Problems pane says without a map: nothing.</summary>
    constexpr UINT NO_TEXT = 0;
    /// <summary>Port-only (Redux HD): the setting that the Problems pane has been in the layout, 1 once it has.</summary>
    constexpr char LAYOUT_SECTION[] = "Panes";
    constexpr char PROBLEMS_ENTRY[] = "Problems";
    /// <summary>The window title is string 0.</summary>
    constexpr UINT TITLE_STRING = 0;
}

BOOL EditorMenuBar::LoadState(LPCTSTR lpszProfileName, int nIndex, UINT uiID)
{
    return CMFCBaseToolBar::LoadState(lpszProfileName, nIndex, uiID);
}

BOOL EditorMenuBar::SaveState(LPCTSTR lpszProfileName, int nIndex, UINT uiID)
{
    return CMFCBaseToolBar::SaveState(lpszProfileName, nIndex, uiID);
}

IMPLEMENT_DYNCREATE(MainFrame, CFrameWndEx)

MainFrame::MainFrame()
{
    tacticalMap = &_tacticalMap;
}

MainFrame::~MainFrame()
{
    tacticalMap = nullptr;
}

BOOL MainFrame::PreCreateWindow(CREATESTRUCT& cs)
{
    // A copy of MFC's frame class under the editor's own name, so a second editor can find this one.
    if (cs.lpszClass != nullptr)
    {
        WNDCLASS windowClass;
        GetClassInfo(GetModuleHandle(nullptr), cs.lpszClass, &windowClass);
        windowClass.lpszClassName = WINDOW_CLASS;
        // Nothing white shows before the first paint.
        windowClass.hbrBackground = nullptr;
        RegisterClass(&windowClass);
        cs.lpszClass = windowClass.lpszClassName;
    }

    if (!CFrameWndEx::PreCreateWindow(cs))
    {
        return FALSE;
    }

    cs.style |= WS_MAXIMIZE;
    return TRUE;
}

void MainFrame::ActivateFrame(int nCmdShow)
{
    CFrameWndEx::ActivateFrame(nCmdShow);
    m_strTitle.LoadString(TITLE_STRING);
    auto* view = static_cast<DreditorView*>(GetActiveView());

    if (view != nullptr)
    {
        attachView(view, _multiplayer);
    }

    if ((nCmdShow & SW_SHOW) != 0)
    {
        _mapFeatures.setMultiplayer(_multiplayer);
    }

    // The Problems pane starts closed, also in a layout kept before there was one, which may show it.
    if (CWinApp* app = AfxGetApp(); app->GetProfileInt(LAYOUT_SECTION, PROBLEMS_ENTRY, 0) == 0)
    {
        ShowPane(&_problems, FALSE, FALSE, FALSE);
        app->WriteProfileInt(LAYOUT_SECTION, PROBLEMS_ENTRY, 1);
    }

    ::InvalidateRect(m_hWnd, nullptr, TRUE);
}

BEGIN_MESSAGE_MAP(MainFrame, CFrameWndEx)
ON_WM_CREATE()
ON_COMMAND_EX(ID_VIEW_TACTICAL_MAP, &MainFrame::OnTogglePane)
ON_COMMAND_EX(ID_VIEW_MAP_FEATURES_PALETTE, &MainFrame::OnTogglePane)
ON_COMMAND_EX(ID_VIEW_PROBLEMS, &MainFrame::OnTogglePane)
ON_COMMAND_EX(ID_VIEW_STANDARD_TOOLBAR, &MainFrame::OnTogglePane)
ON_COMMAND_EX(ID_VIEW_MAIN_TOOLBAR, &MainFrame::OnTogglePane)
ON_UPDATE_COMMAND_UI(ID_VIEW_TACTICAL_MAP, &MainFrame::OnUpdateTogglePane)
ON_UPDATE_COMMAND_UI(ID_VIEW_MAP_FEATURES_PALETTE, &MainFrame::OnUpdateTogglePane)
ON_UPDATE_COMMAND_UI(ID_VIEW_PROBLEMS, &MainFrame::OnUpdateTogglePane)
ON_UPDATE_COMMAND_UI(ID_VIEW_STANDARD_TOOLBAR, &MainFrame::OnUpdateTogglePane)
ON_UPDATE_COMMAND_UI(ID_VIEW_MAIN_TOOLBAR, &MainFrame::OnUpdateTogglePane)
ON_COMMAND(ID_EDIT_FIND, &MainFrame::OnEditFind)
ON_COMMAND(ID_EDIT_SEARCH_FEATURES, &MainFrame::OnEditSearchFeatures)
ON_COMMAND(ID_INDICATOR_PROBLEMS, &MainFrame::OnShowProblems)
ON_COMMAND(ID_VIEW_DARK_THEME, &MainFrame::OnViewDarkTheme)
ON_UPDATE_COMMAND_UI(ID_VIEW_DARK_THEME, &MainFrame::OnUpdateViewDarkTheme)
ON_WM_QUERYNEWPALETTE()
ON_WM_HELPINFO()
ON_COMMAND(ID_FILE_OPEN, &MainFrame::OnFileOpen)
ON_WM_SETTINGCHANGE()
ON_WM_TIMER()
ON_MESSAGE(WM_EDITOR_SELECT_OBJECT, &MainFrame::OnSelectObject)
ON_MESSAGE(WM_EDITOR_SCROLL_VIEW, &MainFrame::OnScrollView)
END_MESSAGE_MAP()

BOOL MainFrame::OnHelpInfo([[maybe_unused]] HELPINFO* pHelpInfo)
{
    if (::GetKeyState(VK_SHIFT) >= 0)
    {
        SendMessage(WM_COMMAND, ID_HELP);
    }

    return TRUE;
}

int MainFrame::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (CFrameWndEx::OnCreate(lpCreateStruct) == -1)
    {
        return -1;
    }

    CMFCVisualManager::SetDefaultManager(RUNTIME_CLASS(EditorVisualManager));
    CDockingManager::SetDockingMode(DT_SMART);
    CMFCMenuBar::SetRecentlyUsedMenus(FALSE);
    CMFCPopupMenu::SetForceMenuFocus(FALSE);

    // The menu bar takes the frame's own menu at first, which is the same resource.
    if (!_menu.LoadMenu(IDR_MAINFRAME) || !_menuBar.Create(this))
    {
        return -1;
    }

    _menuBar.SetPaneStyle((_menuBar.GetPaneStyle() | CBRS_SIZE_DYNAMIC) & ~CBRS_GRIPPER);

    if (!_standardBar.create(*this, STANDARD_BAR_ID, IDS_STANDARD, STANDARD_COMMANDS) ||
        !_mainBar.create(*this, MAIN_BAR_ID, IDS_MAIN, TOOL_COMMANDS) || !_statusBar.Create(this) ||
        !_statusBar.setPanes(INDICATORS) ||
        !_tacticalMap.create(*this, ID_VIEW_TACTICAL_MAP, IDS_TACTICAL_MAP, TACTICAL_MAP_SIZE) ||
        !_mapFeatures.create(*this, ID_VIEW_MAP_FEATURES_PALETTE, IDS_MAP_FEATURES, MAP_FEATURES_SIZE) ||
        !_problems.create(*this, ID_VIEW_PROBLEMS, IDS_PROBLEMS, PROBLEMS_SIZE, CBRS_BOTTOM))
    {
        return -1;
    }

    // The tool bars share a row; the tactical map lies over the palette at the right.
    // The menu bar has to allow docking too, or it lies on its own under the tool bars.
    EnableDocking(CBRS_ALIGN_ANY);
    _menuBar.EnableDocking(CBRS_ALIGN_TOP);
    DockPane(&_menuBar);
    DockPane(&_mainBar);
    DockPaneLeftOf(&_standardBar, &_mainBar);
    DockPane(&_tacticalMap);
    _mapFeatures.DockToWindow(&_tacticalMap, CBRS_ALIGN_BOTTOM);
    // Docked after them, it lies under the map only; closed until it's asked for, so that the map keeps its room.
    DockPane(&_problems, AFX_IDW_DOCKBAR_BOTTOM);
    _problems.ShowPane(FALSE, FALSE, FALSE);
    EnableAutoHidePanes(CBRS_ALIGN_ANY);
    applyTheme();

    // The start box shows before ActivateFrame takes the title.
    m_strTitle.LoadString(TITLE_STRING);
    SetWindowText(m_strTitle);
    SetTimer(RECOVERY_TIMER, RECOVERY_INTERVAL, nullptr);
    SetTimer(PROBLEMS_TIMER, PROBLEMS_INTERVAL, nullptr);
    return 0;
}

void MainFrame::OnTimer(UINT_PTR nIDEvent)
{
    switch (nIDEvent)
    {
        case RECOVERY_TIMER:
        {
            keepRecoveryCopy();
            break;
        }

        case PROBLEMS_TIMER:
        {
            checkPictures();
            checkFiles();
            checkProblems();
            break;
        }

        default:
        {
            CFrameWndEx::OnTimer(nIDEvent);
            break;
        }
    }
}

DreditorView* MainFrame::idleView() const
{
    auto* view = dynamic_cast<DreditorView*>(GetActiveView());
    // A save or an edit can be waiting on a message box; a dialog is only hidden while its target is picked on the map,
    // and a box over it then leaves this window enabled.
    const bool busy = view == nullptr || view->isDragging() || view->isPicking() || !IsWindowEnabled() ||
                      ::GetCapture() != nullptr || isDialogOpen();
    return busy ? nullptr : view;
}

void MainFrame::keepRecoveryCopy()
{
    const DreditorView* view = idleView();
    SetTimer(RECOVERY_TIMER, view == nullptr ? RECOVERY_RETRY : RECOVERY_INTERVAL, nullptr);

    if (view == nullptr)
    {
        return;
    }

    auto* document = static_cast<DreditorDoc*>(view->GetDocument());

    if (document->changedSinceRecoveryCopy() && !document->keepRecoveryCopy())
    {
        SetMessageText(IDS_RECOVERY_NOT_KEPT);
    }
}

void MainFrame::checkPictures()
{
    auto* document = dynamic_cast<DreditorDoc*>(GetActiveDocument());

    if (document == nullptr)
    {
        return;
    }

    document->writeHdPictures();

    if (idleView() != nullptr)
    {
        document->tellHdPictures();
    }
}

void MainFrame::checkFiles()
{
    DreditorView* view = idleView();

    // An Events box away for a pick would go with the map, and what was changed in it.
    if (view == nullptr || view->hasEventsOpen())
    {
        return;
    }

    auto* document = static_cast<DreditorDoc*>(view->GetDocument());

    if (!document->changedOnDisk())
    {
        return;
    }

    CString message;

    if (document->IsModified())
    {
        message.Format(IDS_FILES_CHANGED, static_cast<LPCTSTR>(document->missionName()));

        if (AfxMessageBox(message, MB_YESNO | MB_ICONQUESTION) != IDYES)
        {
            document->keepOverDisk();
            return;
        }
    }

    const CWaitCursor wait;
    const POINT place = view->scrollPosition();

    if (document->takeFromDisk())
    {
        // The view is another when the mission's kind changed.
        static_cast<DreditorView*>(GetActiveView())->scrollTo(place);
        message.Format(IDS_OPENED_AGAIN, static_cast<LPCTSTR>(document->missionName()));
        SetMessageText(message);
    }
}

void MainFrame::checkProblems()
{
    const DreditorView* view = idleView();

    if (view == nullptr)
    {
        return;
    }

    auto* document = static_cast<DreditorDoc*>(view->GetDocument());

    // One that couldn't be opened has taken the place of the map before (DreditorView::OnCmdMsg), whose problems go too.
    if (document->map == nullptr)
    {
        if (_problemsState.has_value())
        {
            _problemsState.reset();
            _statusBar.setProblemCount("");
            _problems.setProblems({}, NO_TEXT);
        }

        return;
    }

    const ProblemsState state = document->problemsState();

    if (_problemsState == state)
    {
        return;
    }

    // Not in the middle of a row of edits.
    if (_lastState != state)
    {
        _lastState = state;
        return;
    }

    _problemsState = state;
    MapProblems problems = document->findProblems();
    _statusBar.setProblemCount(MCProblemCount(problems.list.size()).c_str());
    _problems.setProblems(std::move(problems.list), problems.hasMission ? IDS_NO_PROBLEMS : IDS_NO_MISSION);
}

CBasePane& MainFrame::paneOf(UINT command)
{
    switch (command)
    {
        case ID_VIEW_TACTICAL_MAP:
            return _tacticalMap;
        case ID_VIEW_MAP_FEATURES_PALETTE:
            return _mapFeatures;
        case ID_VIEW_PROBLEMS:
            return _problems;
        case ID_VIEW_STANDARD_TOOLBAR:
            return _standardBar;
        default:
            return _mainBar;
    }
}

BOOL MainFrame::OnTogglePane(UINT nID)
{
    CBasePane& pane = paneOf(nID);
    showPane(pane, !pane.IsVisible(), nID == ID_VIEW_PROBLEMS);
    return TRUE;
}

void MainFrame::showPane(CBasePane& pane, bool show, bool takesKeys)
{
    // A layout kept before there was a Problems pane has no place for it.
    if (&pane == &_problems && show && !_problems.IsDocked() && !_problems.IsFloating() && !_problems.IsTabbed() &&
        !_problems.IsAutoHideMode())
    {
        DockPane(&_problems, AFX_IDW_DOCKBAR_BOTTOM);
    }

    ShowPane(&pane, show, FALSE, show && takesKeys);
    RecalcLayout(TRUE);

    if (show && takesKeys)
    {
        pane.SetFocus();
    }
}

void MainFrame::OnShowProblems()
{
    showPane(_problems, true, true);
}

void MainFrame::OnEditFind()
{
    auto* view = dynamic_cast<DreditorView*>(GetActiveView());

    if (view != nullptr && static_cast<DreditorDoc*>(view->GetDocument())->map != nullptr)
    {
        _findBar.open(*view);
    }
}

void MainFrame::OnEditSearchFeatures()
{
    if (!_mapFeatures.IsVisible())
    {
        showPane(_mapFeatures, true, true);
    }

    _mapFeatures.focusSearch();
}

void MainFrame::OnUpdateTogglePane(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(paneOf(pCmdUI->m_nID).IsVisible());
}

void MainFrame::OnViewDarkTheme()
{
    EditorTheme::get().setDark(!EditorTheme::get().isDark());
    applyTheme();
}

void MainFrame::OnUpdateViewDarkTheme(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(EditorTheme::get().isDark());
}

void MainFrame::applyTheme()
{
    constexpr UINT REDRAW_ALL = RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN;
    const EditorTheme& theme = EditorTheme::get();
    CMFCVisualManager::GetInstance()->OnUpdateSystemColors();
    theme.themeTitleBar(m_hWnd);

    if (const CView* view = GetActiveView(); view != nullptr)
    {
        theme.themeScrollBars(view->m_hWnd);
    }

    _mapFeatures.themeChanged();
    _problems.themeChanged();
    _findBar.themeChanged();
    refreshDialogTheme();
    CMFCVisualManager::RedrawAll();
    RedrawWindow(nullptr, nullptr, REDRAW_ALL);
}

BOOL MainFrame::OnQueryNewPalette()
{
    SendMessageToDescendants(WM_QUERYNEWPALETTE, 0, 0, TRUE, FALSE);
    return CFrameWndEx::OnQueryNewPalette();
}

void MainFrame::OnFileOpen()
{
    if (auto* document = dynamic_cast<DreditorDoc*>(GetActiveDocument()); document != nullptr)
    {
        document->chooseMap(document->map != nullptr && document->map->isMatchMap(), false);
    }
}

void MainFrame::attachView(DreditorView* view, bool multiplayer)
{
    view->statusBar = &_statusBar;
    view->mapFeatures = &_mapFeatures;
    // Port-only (Redux HD): Find starts again with another map.
    _findBar.close();
    view->findBar = &_findBar;
    _multiplayer = multiplayer;
    // applyTheme reaches the shown view alone.
    EditorTheme::get().themeScrollBars(view->m_hWnd);
}

bool MainFrame::setMissionMenu(HMENU mission)
{
    CString title;
    title.LoadString(IDS_MISSION);

    if (!_menu.ModifyMenu(MISSION_MENU_POSITION, MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(mission), title))
    {
        return false;
    }

    _menuBar.CreateFromMenu(_menu.m_hMenu, TRUE, TRUE);
    _menuBar.AdjustLayout();
    return true;
}

CString MainFrame::commandText(UINT command)
{
    CString text;

    if (auto* frame = dynamic_cast<MainFrame*>(AfxGetMainWnd()); frame != nullptr)
    {
        frame->_menu.GetMenuString(command, text, MF_BYCOMMAND);
    }

    return text;
}

void MainFrame::OnSettingChange(UINT uFlags, LPCTSTR lpszSection)
{
    CFrameWndEx::OnSettingChange(uFlags, lpszSection);
    EditorTheme::get().refresh();
    applyTheme();
}

LRESULT MainFrame::OnSelectObject(WPARAM wParam, LPARAM lParam)
{
    if (CView* view = GetActiveView(); view != nullptr)
    {
        ::SendMessage(view->m_hWnd, WM_EDITOR_SELECT_OBJECT, wParam, lParam);
    }

    RecalcLayout(TRUE);
    CWnd::FromHandle(::SetActiveWindow(m_hWnd));
    return 0;
}

LRESULT MainFrame::OnScrollView(WPARAM wParam, LPARAM lParam)
{
    if (CView* view = GetActiveView(); view != nullptr)
    {
        ::SendMessage(view->m_hWnd, WM_EDITOR_SCROLL_VIEW, wParam, lParam);
    }

    return 0;
}
