#pragma once

#include "DreditorDoc.h"
#include "EditorStatusBar.h"
#include "EditorToolbar.h"
#include "FindBar.h"
#include "MapFeaturesPane.h"
#include "ProblemsPane.h"
#include "TacticalMapPane.h"

#include <optional>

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
/// palette docked at its right, and the Problems pane, closed at first, under the map. Each can be moved, floated or
/// closed, and is where it was the next time.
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
    /// Handles ON_COMMAND_EX() of the View menu's tool bars and panes: shows or closes the one of command
    /// <paramref name="nID"/>.
    /// </summary>
    afx_msg BOOL OnTogglePane(UINT nID);
    /// <summary>Handles their ON_UPDATE_COMMAND_UI().</summary>
    afx_msg void OnUpdateTogglePane(CCmdUI* pCmdUI);

    /// <summary>Handles ON_COMMAND(ID_EDIT_FIND): opens the Find bar over the map.</summary>
    afx_msg void OnEditFind();
    /// <summary>Handles ON_COMMAND(ID_EDIT_SEARCH_FEATURES): gives the palette's search box the keys.</summary>
    afx_msg void OnEditSearchFeatures();
    /// <summary>Handles ON_COMMAND(ID_INDICATOR_PROBLEMS), a click on their count: shows the Problems pane.</summary>
    afx_msg void OnShowProblems();

    /// <summary>Handles ON_COMMAND(ID_VIEW_DARK_THEME): dark or light windows.</summary>
    afx_msg void OnViewDarkTheme();
    /// <summary>Handles ON_UPDATE_COMMAND_UI(ID_VIEW_DARK_THEME).</summary>
    afx_msg void OnUpdateViewDarkTheme(CCmdUI* pCmdUI);

    /// <summary>Handles ON_WM_QUERYNEWPALETTE(): passes it to every child window first.</summary>
    afx_msg BOOL OnQueryNewPalette();
    /// <summary>
    /// Handles ON_WM_HELPINFO(): Windows' own message for F1, from any window of the editor's: shows the guide. It comes
    /// for Shift+F1 too, which is a shortcut (ID_CONTEXT_HELP). F1 can't be one as well: the guide would open twice.
    /// </summary>
    afx_msg BOOL OnHelpInfo(HELPINFO* pHelpInfo);

    /// <summary>Handles ON_COMMAND(ID_FILE_OPEN).</summary>
    afx_msg void OnFileOpen();

    /// <summary>Handles ON_WM_SETTINGCHANGE(): Windows' high contrast, or its apps' dark or light, may have changed.</summary>
    afx_msg void OnSettingChange(UINT uFlags, LPCTSTR lpszSection);

    /// <summary>Handles ON_MESSAGE(WM_EDITOR_SELECT_OBJECT): passes it to the view, lays the bars out and activates the frame.</summary>
    afx_msg LRESULT OnSelectObject(WPARAM wParam, LPARAM lParam);

    /// <summary>
    /// Handles ON_WM_TIMER(). Port-only (Redux HD): keeps a recovery copy of a mission with new changes
    /// (DreditorDoc::keepRecoveryCopy) and lists its problems, not while a dialog is open or a tool is dragged; writes the
    /// saved maps' own HD pictures.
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
    /// <summary>Shows <paramref name="pane"/>, with the keys if it <paramref name="takesKeys"/>, or closes it.</summary>
    void showPane(CBasePane& pane, bool show, bool takesKeys);
    /// <summary>The view, unless the map maker is in the middle of something: a drag or a dialog; null then.</summary>
    DreditorView* idleView() const;
    /// <summary>Keeps a recovery copy if the mission changed since the last.</summary>
    void keepRecoveryCopy();
    /// <summary>
    /// Writes the saved maps' own HD pictures once they're drawn, and says what went wrong when the map maker isn't in the
    /// middle of something.
    /// </summary>
    void checkPictures();
    /// <summary>
    /// Opens the map again when another program wrote its files or its mission's text, after asking when it has changes
    /// of its own.
    /// </summary>
    void checkFiles();
    /// <summary>
    /// Lists the map's problems again once it has stayed as it is for one turn of the timer, if it changed since they were
    /// listed.
    /// </summary>
    void checkProblems();

    /// <summary>The frame's menus, which the menu bar is made from.</summary>
    CMenu _menu;
    EditorMenuBar _menuBar;
    /// <summary>The standard tool bar: the file commands, undo, redo, set height and the gridlines.</summary>
    EditorToolbar _standardBar;
    /// <summary>The main tool bar: the tools.</summary>
    EditorToolbar _mainBar;
    /// <summary>The status bar: menu prompts, the cursor's place on the map and the mission's settings.</summary>
    EditorStatusBar _statusBar;
    TacticalMapPane _tacticalMap;
    MapFeaturesPane _mapFeatures;
    ProblemsPane _problems;
    /// <summary>Find on the map, over the view shown.</summary>
    FindBar _findBar;
    /// <summary>The map as the problems were last listed, and as the timer last saw it.</summary>
    std::optional<ProblemsState> _problemsState;
    std::optional<ProblemsState> _lastState;
    /// <summary>The multiplayer view is shown.</summary>
    bool _multiplayer = true;
};
