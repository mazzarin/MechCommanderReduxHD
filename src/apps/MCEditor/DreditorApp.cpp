#include "stdafx.h"
#include "DreditorApp.h"
#include "AboutDialog.h"
#include "ChooseEditorDialog.h"
#include "DialogTheme.h"
#include "DreditorDoc.h"
#include "DreditorView.h"
#include "EditorFiles.h"
#include "EditorHdArt.h"
#include "EditorMap.h"
#include "EditorMessage.h"
#include "EditorPath.h"
#include "EditorSetupDialog.h"
#include "EditorTheme.h"
#include "GameUpdate.h"
#include "MainFrame.h"
#include "MapCommand.h"
#include "MultiView.h"
#include "SingleView.h"
#include "SplashDialog.h"
#include "resource.h"
#include "../MCRedux/MCCrashTrace.h"
#include "update/MCUpdateLock.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <memory>
#include <shellapi.h>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace
{
    /// <summary>The window class MainFrame registers; finding it means an editor is already running.</summary>
    constexpr char MAIN_WINDOW_CLASS[] = "MCEDITORWND";

    /// <summary>The registry key the settings live under: HKCU\Software\FIT\Dreditor.</summary>
    constexpr char REGISTRY_COMPANY[] = "FIT";
    constexpr char REGISTRY_PROFILE[] = "Dreditor";

    /// <summary>How many files the File menu's recent list keeps.</summary>
    constexpr UINT RECENT_FILE_COUNT = 4;

    /// <summary>
    /// The key under it that the windows' layout is kept in. A layout MFC can't read any more takes another name here.
    /// </summary>
    constexpr char LAYOUT_KEY[] = "Layout";
    /// <summary>The standard display scale, in percent.</summary>
    constexpr int STANDARD_SCALE = 100;
    /// <summary>The application's name.</summary>
    constexpr char APPLICATION_NAME[] = "MCEditor";

    /// <summary>
    /// The key of the layout at the screen's display scale. Its sizes are in pixels, so each scale has a layout of its
    /// own: one from 100% would cut the panes' text off at 150%.
    /// </summary>
    CString layoutKey()
    {
        CString key = LAYOUT_KEY;

        if (const int scale = EditorTheme::get().scaled(STANDARD_SCALE); scale != STANDARD_SCALE)
        {
            key.AppendFormat(" %d", scale);
        }

        return key;
    }

    /// <summary>The file at the root of every game folder.</summary>
    constexpr char SYSTEM_CONFIG[] = "SYSTEM.CFG";

    /// <summary>The command line's words after the program, in UTF-8.</summary>
    std::vector<std::string> commandLineWords()
    {
        int count = 0;
        const std::unique_ptr<LPWSTR, decltype(&LocalFree)> given(CommandLineToArgvW(GetCommandLineW(), &count),
                                                                  &LocalFree);
        std::vector<std::string> words;

        for (int i = 1; given != nullptr && i < count; i++)
        {
            const std::u8string word = std::filesystem::path(given.get()[i]).u8string();
            words.emplace_back(word.begin(), word.end());
        }

        return words;
    }

    /// <summary>Has standard output go to the console the editor was started from, unless it goes somewhere already.</summary>
    void attachOutput()
    {
        const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);

        if (output != nullptr && output != INVALID_HANDLE_VALUE && GetFileType(output) != FILE_TYPE_UNKNOWN)
        {
            return;
        }

        FILE* stream = nullptr;

        if (AttachConsole(ATTACH_PARENT_PROCESS) != FALSE && freopen_s(&stream, "CONOUT$", "w", stdout) == 0)
        {
            std::cout.clear();
        }
    }

    /// <summary>The port's: MFC's command line, plus -d/--data &lt;folder&gt;, the game folder to work in.</summary>
    class EditorCommandLineInfo : public CCommandLineInfo
    {
    public:
        /// <summary>Takes the folder after -d/--data; passes everything else to MFC.</summary>
        void ParseParam(const char* pszParam, BOOL bFlag, BOOL bLast) override
        {
            if (_folderNext)
            {
                _folderNext = false;
                DataFolder = pszParam;
                ParseLast(bLast);
                return;
            }

            // MFC drops the first '-' or '/', so --data arrives as "-data".
            if (bFlag &&
                (_stricmp(pszParam, "d") == 0 || _stricmp(pszParam, "data") == 0 || _stricmp(pszParam, "-data") == 0))
            {
                _folderNext = true;
                ParseLast(bLast);
                return;
            }

            CCommandLineInfo::ParseParam(pszParam, bFlag, bLast);
        }

        /// <summary>The folder -d/--data named, or empty.</summary>
        CString DataFolder;

    private:
        /// <summary>Whether the next argument is the folder.</summary>
        bool _folderNext = false;
    };
}

HCURSOR g_hMechCursor = nullptr;

DreditorApp theApp;

DreditorApp::DreditorApp()
{
    // CWinAppEx takes no name; MFC frees this one.
    m_pszAppName = _strdup(APPLICATION_NAME);
}

DreditorApp::~DreditorApp()
{
    DestroyMenu(_missionMenus[MULTIPLAYER_VIEW]);
    DestroyMenu(_missionMenus[SOLO_VIEW]);
}

BEGIN_MESSAGE_MAP(DreditorApp, CWinAppEx)
ON_COMMAND(ID_APP_ABOUT, &DreditorApp::OnAppAbout)
ON_COMMAND(ID_FILE_NEW, &CWinApp::OnFileNew)
ON_COMMAND(ID_FILE_OPEN, &CWinApp::OnFileOpen)
ON_COMMAND(ID_FILE_PRINT_SETUP, &CWinApp::OnFilePrintSetup)
ON_COMMAND_RANGE(ID_FILE_MRU_FIRST, ID_FILE_MRU_FILE16, &DreditorApp::OnFileMruFirstRange)
ON_UPDATE_COMMAND_UI_RANGE(ID_FILE_MRU_FIRST, ID_FILE_MRU_FILE16, &DreditorApp::OnUpdateRecentMaps)
END_MESSAGE_MAP()

BOOL DreditorApp::InitInstance()
{
    // The port's: a crash writes a stack and MCEditor.dmp beside the exe instead of a dialog.
    MCCrashTrace::Install();

    // With an editor open too: the map open there is asked about when its files change.
    if (_commandEnd = runCommandLine(); _commandEnd.has_value())
    {
        return FALSE;
    }

    CWnd* running = CWnd::FromHandle(FindWindow(MAIN_WINDOW_CLASS, nullptr));

    if (running != nullptr)
    {
        SetForegroundWindow(running->m_hWnd);
        return FALSE;
    }

    return StartEditor();
}

int DreditorApp::ExitInstance()
{
    EditorTheme::get().stop();
    const int end = CWinAppEx::ExitInstance();
    return _commandEnd.value_or(end);
}

int DreditorApp::DoMessageBox(LPCTSTR text, UINT style, UINT help)
{
    return areEditorMessagesCollected() ? collectEditorMessage(text, m_pszAppName, style)
                                        : CWinAppEx::DoMessageBox(text, style, help);
}

std::optional<int> DreditorApp::runCommandLine()
{
    const std::vector<std::string> words = commandLineWords();

    if (!std::ranges::contains(words, MAP_COMMAND_OPTION))
    {
        return std::nullopt;
    }

    attachOutput();
    collectEditorMessages();
    const std::vector<std::string_view> views(words.begin(), words.end());

    try
    {
        const MapCommandLine line = mapCommandLineOf(views);
        const std::filesystem::path current = std::filesystem::current_path();
        const bool isInGame = std::filesystem::exists(current / SYSTEM_CONFIG);

        // Without a folder named or the game's to stand in, the editor's own.
        if (!line.folder.empty() || isInGame)
        {
            setMapCommandFolder(line.folder.empty() ? current : line.folder);
        }

        setMapCommandGame(static_cast<LPCTSTR>(GameProgram()));
        setMapCommandPlayer(EditorHdArt::playerFolder());

        if (HoldGameLock(EditorDataPath()))
        {
            return runMapCommand(line.arguments, std::cout);
        }

        for (const EditorMessage& message : takeEditorMessages())
        {
            std::cout << static_cast<LPCTSTR>(message.text) << '\n';
        }
    }
    catch (const std::system_error& error)
    {
        // A folder whose name isn't in the system's code page, which the editor's files are opened by.
        std::cout << "The map command couldn't start: " << error.what() << '\n';
    }

    std::cout.flush();
    return MAP_COMMAND_NOT_RUN;
}

BOOL DreditorApp::HoldGameLock(const CString& dataPath)
{
    // The editor is multibyte: the path is in the system's code page, as std::filesystem reads a char string.
    auto held = holdGameUpdates(std::filesystem::path(static_cast<LPCTSTR>(dataPath)));

    if (!held)
    {
        AfxMessageBox(held.error(), MB_OK | MB_ICONEXCLAMATION);
        return FALSE;
    }

    _gameLock = std::move(*held);
    return TRUE;
}

BOOL DreditorApp::StartEditor()
{
    // The settings key is HKCU\Software\FIT\Dreditor: SetRegistryKey names the profile after m_pszAppName.
    LPCTSTR appName = m_pszAppName;
    m_pszAppName = REGISTRY_PROFILE;
    SetRegistryKey(REGISTRY_COMPANY);
    m_pszAppName = appName;
    // Every window after this, the splash screen's and a question's too, has the theme.
    EditorTheme::get().start();
    SetRegistryBase(layoutKey());

    {
        EditorCommandLineInfo cmdInfo;
        ParseCommandLine(cmdInfo);
        SplashDialog::EnableSplashScreen(cmdInfo.m_bShowSplash);

        if (!cmdInfo.DataFolder.IsEmpty())
        {
            SetEditorDataPath(cmdInfo.DataFolder);
        }
    }

    if (!AfxOleInit())
    {
        AfxMessageBox(IDS_OLE_INITIALIZATION_FAILED_MAKE);
        return FALSE;
    }

    AfxEnableControlContainer();

    // The port's: the editor works in the game folder it's in (or -d/--data names), where the original read the folder
    // from the registry, and installs its Teditor files there when they're missing (the original's setup did).
    const CString dataPath = EditorDataPath();

    if (!IsGameFolder(dataPath))
    {
        CString message;
        message.Format("%s isn't a MechCommander Gold folder: it has no SYSTEM.CFG.\n\n"
                       "Put MCEditor.exe in your MechCommander Gold folder, or start it with -d <folder>.",
                       static_cast<LPCTSTR>(dataPath));
        AfxMessageBox(message, MB_OK | MB_ICONEXCLAMATION);
        return FALSE;
    }

    if (!HoldGameLock(dataPath))
    {
        return FALSE;
    }

    if (!MissingEditorFiles(dataPath).empty())
    {
        EditorSetupDialog setup(dataPath);

        if (setup.DoModal() != IDOK)
        {
            return FALSE;
        }
    }

    EditorHdArt::get().open(dataPath);
    // The Campaign box has its missions built by this program again.
    setMapCommandProgram(filePath(EditorProgram()));
    m_nCmdShow = SW_SHOWMAXIMIZED;

    // The original called Enable3dControls() here; Windows has drawn 3D controls itself since 95, and MFC dropped it.

    LoadStdProfileSettings(RECENT_FILE_COUNT);

    CString cursorPath = EditorDataPath();
    cursorPath += "\\Teditor\\bMech.ani";
    g_hMechCursor = LoadCursorFromFile(cursorPath);

    auto pDocTemplate = new CSingleDocTemplate(IDR_MAINFRAME, RUNTIME_CLASS(DreditorDoc), RUNTIME_CLASS(MainFrame),
                                               RUNTIME_CLASS(MultiView));
    AddDocTemplate(pDocTemplate);
    _missionMenus[MULTIPLAYER_VIEW] = LoadMenu(m_hInstance, MAKEINTRESOURCE(IDR_MULTIPLAYER_MISSION_MENU));
    _missionMenus[SOLO_VIEW] = LoadMenu(m_hInstance, MAKEINTRESOURCE(IDR_SOLO_MISSION_MENU));

    // Dropped (EB-002): the original connected the template to a COleTemplateServer as the automation server
    // Dreditor.Document and rewrote its COM registration on every start; its dispatch map was empty.

    EditorCommandLineInfo cmdInfo;
    ParseCommandLine(cmdInfo);

    if (!ProcessShellCommand(cmdInfo))
    {
        return FALSE;
    }

    auto frame = static_cast<CFrameWnd*>(m_pMainWnd);
    _views[MULTIPLAYER_VIEW] = frame->GetActiveView();

    // The solo view is created hidden beside the template's view; SwitchView swaps them.
    _views[SOLO_VIEW] = new SingleView;
    CCreateContext context;
    context.m_pCurrentDoc = frame->GetActiveDocument();
    _views[SOLO_VIEW]->Create(nullptr, nullptr, WS_CHILD, CFrameWnd::rectDefault, frame, AFX_IDW_PANE_FIRST + 1,
                              &context);
    _views[SOLO_VIEW]->OnInitialUpdate();

    if (_startView != MULTIPLAYER_VIEW)
    {
        SwitchView(_startView);
    }

    m_pMainWnd->ShowWindow(SW_SHOWMAXIMIZED);
    m_pMainWnd->UpdateWindow();
    return TRUE;
}

BOOL DreditorApp::PreTranslateMessage(MSG* pMsg)
{
    if (SplashDialog::PreTranslateAppMessage(pMsg))
    {
        return TRUE;
    }

    if (m_pMainWnd != nullptr && isKeyForOpenDropDown(*pMsg, m_pMainWnd->GetSafeHwnd()))
    {
        return FALSE;
    }

    return CWinAppEx::PreTranslateMessage(pMsg);
}

CView* DreditorApp::SwitchView(int viewType)
{
    const int index = viewType == ChooseEditorDialog::EDITOR_MULTIPLAYER ? MULTIPLAYER_VIEW : SOLO_VIEW;
    CView* view = _views[index];

    if (m_pMainWnd == nullptr)
    {
        _startView = index;
        return nullptr;
    }

    auto frame = static_cast<MainFrame*>(m_pMainWnd);
    CView* active = frame->GetActiveView();

    if (active == nullptr)
    {
        return nullptr;
    }

    if (view == active)
    {
        // Port-only (Redux HD): not over the program the map maker is in, when a map is opened again for what that wrote.
        if (frame->IsTopParentActive())
        {
            frame->ActivateFrame(-1);
        }

        view->OnInitialUpdate();
        return active;
    }

    _startView = index;

    if (!frame->setMissionMenu(_missionMenus[index]))
    {
        CString message;
        message.Format("Couldn't modify menu item because %ld", GetLastError());
        AfxMessageBox(message, 0, 0);
    }

    // The menu bar owns the Mission menu now: load a copy for the next switch.
    _missionMenus[index] = LoadMenu(m_hInstance, MAKEINTRESOURCE(viewType == ChooseEditorDialog::EDITOR_MULTIPLAYER
                                                                     ? IDR_MULTIPLAYER_MISSION_MENU
                                                                     : IDR_SOLO_MISSION_MENU));

    // The views trade their child window ids, so the shown one is the frame's pane.
    const LONG activeId = GetWindowLong(active->m_hWnd, GWL_ID);
    const LONG viewId = GetWindowLong(view->m_hWnd, GWL_ID);
    SetWindowLong(active->m_hWnd, GWL_ID, viewId);
    SetWindowLong(view->m_hWnd, GWL_ID, activeId);
    active->ShowWindow(SW_HIDE);
    view->ShowWindow(SW_SHOW);
    frame->attachView(static_cast<DreditorView*>(view), viewType == ChooseEditorDialog::EDITOR_MULTIPLAYER);
    frame->SetActiveView(view, TRUE);
    frame->RecalcLayout(TRUE);
    // Port-only (Redux HD): a hidden view leaves the tactical map's outline to the shown one (showOnTactical), so the outline
    // was still where the other view had it.
    auto& shown = *static_cast<DreditorView*>(view);
    shown.scrollTo(shown.scrollPosition());
    ::InvalidateRect(view->m_hWnd, nullptr, TRUE);
    frame->ActivateFrame(-1);
    return active;
}

void DreditorApp::OnAppAbout()
{
    AboutDialog aboutDialog;
    aboutDialog.DoModal();
}

void DreditorApp::OnFileMruFirstRange(UINT nID)
{
    // The list holds the documents' paths (Data\Terrain\<name>.fit); the file's title is the mission's name.
    const CString path((*m_pRecentFileList)[static_cast<int>(nID - ID_FILE_MRU_FIRST)]);

    // Port-only (Redux HD): another copy of the game's, off in the menu: the map of its name here would open.
    if (!IsMapOfThisGame(filePath(path)))
    {
        return;
    }

    CString name(path);
    name = name.Right(name.GetLength() - name.ReverseFind('\\') - 1);
    name = name.Left(name.ReverseFind('.'));
    DreditorDoc& document = *static_cast<DreditorDoc*>(static_cast<CFrameWnd*>(m_pMainWnd)->GetActiveDocument());

    // EB-139 fixed: the original opens it over unsaved changes without asking.
    if (!document.SaveModified())
    {
        return;
    }

    const CWaitCursor wait;

    // EB-133 fixed: the original opens the entry as a mission of the database's, so not a map saved without one.
    if (!document.openMission(name, document.map != nullptr && document.map->isMatchMap()))
    {
        // Port: the original takes out the place it was at, another map's once a save above put one before it.
        for (int index = m_pRecentFileList->GetSize() - 1; index >= 0; index--)
        {
            if ((*m_pRecentFileList)[index].CompareNoCase(path) == 0)
            {
                m_pRecentFileList->Remove(index);
            }
        }

        return;
    }

    document.tellOfHiddenObjects();
}

bool DreditorApp::canOpenRecentMap(int index) const
{
    if (index >= m_pRecentFileList->GetSize() || (*m_pRecentFileList)[index].IsEmpty())
    {
        return false;
    }

    // All of them wait for a pick on the map, as the other commands do (MapView::waitsForPick).
    const auto* view = dynamic_cast<const DreditorView*>(static_cast<CFrameWnd*>(m_pMainWnd)->GetActiveView());
    return (view == nullptr || !view->isPicking()) && IsMapOfThisGame(filePath((*m_pRecentFileList)[index]));
}

void DreditorApp::OnUpdateRecentMaps(CCmdUI* pCmdUI)
{
    // As the File menu opens, MFC asks about the menu in it by that one's first item (m_pSubMenu), and its list would then
    // put the maps in the File menu itself.
    if (pCmdUI->m_pSubMenu != nullptr)
    {
        return;
    }

    // MFC's drawn menu asks about each of its lines as it shows, and turns one on that has a command and no answer.
    if (pCmdUI->m_pMenu == nullptr || pCmdUI->m_nID != ID_FILE_MRU_FIRST)
    {
        pCmdUI->Enable(canOpenRecentMap(static_cast<int>(pCmdUI->m_nID - ID_FILE_MRU_FIRST)));
        return;
    }

    // Puts all of them in the menu, on.
    OnUpdateRecentFileMenu(pCmdUI);

    // Port-only (Redux HD): every copy of the game has the one list; the maps of the others, shown with their folder, are off.
    for (int index = 0; index < m_pRecentFileList->GetSize(); index++)
    {
        if (!(*m_pRecentFileList)[index].IsEmpty() && !canOpenRecentMap(index))
        {
            pCmdUI->m_pMenu->EnableMenuItem(ID_FILE_MRU_FIRST + index, MF_BYCOMMAND | MF_GRAYED);
        }
    }
}
