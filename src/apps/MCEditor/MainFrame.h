#pragma once

#include "EditorToolbar.h"
#include "MapFeaturesPane.h"
#include "TacticalMapPane.h"

class DreditorView;

/// <summary>
/// The editor's menu bar. It takes its menus from the frame each time, so it remembers only where it is docked.
/// </summary>
class EditorMenuBar : public CMFCMenuBar
{
public:
    /// <summary>Restores and keeps where the bar is docked.</summary>
    BOOL LoadState(LPCTSTR lpszProfileName = nullptr, int nIndex = -1, UINT uiID = static_cast<UINT>(-1)) override;
    BOOL SaveState(LPCTSTR lpszProfileName = nullptr, int nIndex = -1, UINT uiID = static_cast<UINT>(-1)) override;
};

/// <summary>
/// The editor's main window: the menu bar, two tool bars and the status bar, with the tactical map and the Map Features
/// palette docked at its right. Each can be moved, floated or closed, and is where it was the next time.
/// </summary>
/// <remarks>Port-only (Redux HD): 1998's palette and tactical map were windows floating over the map.</remarks>
class MainFrame : public CFrameWndEx
{
protected:
    /// <summary>Creates the object from serialization or a document template; its windows are made by OnCreate.</summary>
    MainFrame();
    DECLARE_DYNCREATE(MainFrame)

public:
    /// <summary>Forgets the tactical map, which the views use.</summary>
    ~MainFrame() override;

    /// <summary>Registers the MCEDITORWND window class and opens maximized.</summary>
    BOOL PreCreateWindow(CREATESTRUCT& cs) override;

    /// <summary>
    /// Shows the frame, titled from string 0; the Map Features palette starts at its first page for the view's kind of
    /// map.
    /// </summary>
    /// <remarks>Virtual table slot 51 (0x00424230).</remarks>
    void ActivateFrame(int nCmdShow = -1) override;

    /// <summary>
    /// Makes <paramref name="view"/> the one the frame's bars work for, the multiplayer one or not: it gets the status
    /// bar and the Map Features palette.
    /// </summary>
    /// <remarks>0x00424500.</remarks>
    void attachView(DreditorView* view, bool multiplayer);
    /// <summary>
    /// Puts <paramref name="mission"/>, which it takes over, in the menu bar as the Mission menu; false (with
    /// GetLastError) when it can't.
    /// </summary>
    bool setMissionMenu(HMENU mission);
    /// <summary>The menu bar's text of command <paramref name="command"/>, empty when it isn't there.</summary>
    static CString commandText(UINT command);

protected:
    /// <summary>Handles ON_WM_CREATE(): the bars, the panes and their first places.</summary>
    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);

    /// <summary>
    /// Handles ON_COMMAND_EX() of the View menu's tool bars, palette and tactical map: shows or closes the one of
    /// command <paramref name="nID"/>.
    /// </summary>
    afx_msg BOOL OnTogglePane(UINT nID);
    /// <summary>Handles their ON_UPDATE_COMMAND_UI().</summary>
    afx_msg void OnUpdateTogglePane(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_VIEW_DARK_THEME): dark or light windows.</summary>
    afx_msg void OnViewDarkTheme();
    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_VIEW_DARK_THEME).</summary>
    afx_msg void OnUpdateViewDarkTheme(CCmdUI* pCmdUI);

    /// <summary>Handles ON_WM_QUERYNEWPALETTE(): passes it to every child window first.</summary>
    afx_msg BOOL OnQueryNewPalette();

    /// <summary>Handles ON_COMMAND(ID_FILE_OPEN).</summary>
    afx_msg void OnFileOpen();

    /// <summary>Handles ON_WM_SETTINGCHANGE(): Windows' high contrast, or its apps' dark or light, may have changed.</summary>
    afx_msg void OnSettingChange(UINT uFlags, LPCTSTR lpszSection);

    /// <summary>Handles ON_MESSAGE(WM_EDITOR_SELECT_OBJECT): passes it to the view, lays the bars out and activates the frame.</summary>
    afx_msg LRESULT OnSelectObject(WPARAM wParam, LPARAM lParam);

    /// <summary>
    /// Handles ON_WM_TIMER(). Port-only (Redux HD): keeps a recovery copy of a mission with new changes
    /// (DreditorDoc::keepRecoveryCopy), not while a dialog is open or a tool is dragged.
    /// </summary>
    afx_msg void OnTimer(UINT_PTR nIDEvent);

    /// <summary>Handles ON_MESSAGE(WM_EDITOR_SCROLL_VIEW): passes it to the view.</summary>
    afx_msg LRESULT OnScrollView(WPARAM wParam, LPARAM lParam);

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>The bar or pane the View menu's command <paramref name="command"/> shows.</summary>
    CBasePane& paneOf(UINT command);
    /// <summary>Gives every window the theme's colours.</summary>
    void applyTheme();

    /// <summary>The frame's menus, which the menu bar is made from.</summary>
    CMenu _menu;
    EditorMenuBar _menuBar;
    /// <summary>The standard tool bar: the file commands, undo, redo, set height and the gridlines.</summary>
    EditorToolbar _standardBar;
    /// <summary>The main tool bar: the tools.</summary>
    EditorToolbar _mainBar;
    /// <summary>The status bar: menu prompts, the cursor's place on the map and the mission's settings.</summary>
    CMFCStatusBar _statusBar;
    TacticalMapPane _tacticalMap;
    MapFeaturesPane _mapFeatures;
    /// <summary>The multiplayer view is shown.</summary>
    bool _multiplayer = true;
};
