#include "stdafx.h"
#include "DreditorApp.h"
#include "AboutDialog.h"
#include "ChooseEditorDialog.h"
#include "DialogTheme.h"
#include "DreditorDoc.h"
#include "DreditorView.h"
#include "EditorFiles.h"
#include "EditorHdArt.h"
#include "EditorSetupDialog.h"
#include "EditorTheme.h"
#include "MainFrame.h"
#include "MultiView.h"
#include "SingleView.h"
#include "SplashDialog.h"
#include "resource.h"
#include "../MCRedux/MCCrashTrace.h"
#include "update/MCContentSwap.h"
#include "update/MCUpdateLock.h"

#include <filesystem>
#include <system_error>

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
END_MESSAGE_MAP()


// PROBE (never merged): with MC_GOLDEN=<folder holding a FitAbl database>|<output folder>, dumps every table's rows and
// writes every mission's .FIT and scripts there, then quits.
#include "FitAbl.h"
#include "sqlite3.h"
#include <fstream>
namespace
{
    std::string escaped(const unsigned char* text)
    {
        std::string out;

        for (; *text != 0; ++text)
        {
            switch (*text)
            {
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default: out += static_cast<char>(*text);
            }
        }

        return out;
    }

    void dumpRows(DaoDatabase& database, const std::string& path)
    {
        std::ofstream file(path, std::ios::binary);
        std::vector<std::string> tables;
        sqlite3_stmt* names = nullptr;
        sqlite3_prepare_v2(database.GetHandle(), "SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' ORDER BY name", -1, &names, nullptr);

        while (sqlite3_step(names) == SQLITE_ROW)
        {
            tables.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(names, 0)));
        }

        sqlite3_finalize(names);

        for (const std::string& table : tables)
        {
            sqlite3_stmt* rows = nullptr;
            sqlite3_prepare_v2(database.GetHandle(), ("SELECT * FROM [" + table + "] ORDER BY rowid").c_str(), -1, &rows, nullptr);
            const int columns = sqlite3_column_count(rows);
            file << "T\t" << table << "\n" << "C";

            for (int i = 0; i < columns; ++i)
            {
                file << "\t" << sqlite3_column_name(rows, i);
            }

            file << "\n";

            while (sqlite3_step(rows) == SQLITE_ROW)
            {
                file << "R";

                for (int i = 0; i < columns; ++i)
                {
                    char number[64];

                    switch (sqlite3_column_type(rows, i))
                    {
                        case SQLITE_NULL: file << "\tn"; break;
                        case SQLITE_INTEGER: file << "\ti" << sqlite3_column_int64(rows, i); break;
                        case SQLITE_FLOAT: sprintf_s(number, "%.17g", sqlite3_column_double(rows, i)); file << "\tr" << number; break;
                        default: file << "\tt" << escaped(sqlite3_column_text(rows, i));
                    }
                }

                file << "\n";
            }

            sqlite3_finalize(rows);
        }
    }

    bool writeGolden()
    {
        char* setting = nullptr;
        size_t length = 0;

        if (_dupenv_s(&setting, &length, "MC_GOLDEN") != 0 || setting == nullptr)
        {
            return false;
        }

        const std::string both(setting);
        const std::string from = both.substr(0, both.find('|'));
        const std::string to = both.substr(both.find('|') + 1);
        std::ofstream log(to + "\\log.txt", std::ios::binary);

        try
        {
            DaoDatabase database;
            database.Open((from + "\\FitAbl.mdb").c_str());
            dumpRows(database, to + "\\rows.txt");
            std::vector<short> missions;
            sqlite3_stmt* rows = nullptr;
            sqlite3_prepare_v2(database.GetHandle(), "SELECT [MissionID] FROM [NewMissions] ORDER BY 1", -1, &rows, nullptr);

            while (sqlite3_step(rows) == SQLITE_ROW)
            {
                missions.push_back(static_cast<short>(sqlite3_column_int(rows, 0)));
            }

            sqlite3_finalize(rows);
            database.Close();
            Vb::SetToday(COleDateTime(2026, 12, 25, 0, 0, 0).m_dt);

            for (const short id : missions)
            {
                const std::string folder = to + "\\" + std::to_string(id);
                CreateDirectoryA(folder.c_str(), nullptr);
                std::vector<CString> said;
                Vb::SetMessageLog(&said);
                FitAbl writer;
                const bool fit = writer.WriteMissionFITFile(folder.c_str(), from.c_str(), "FitAbl.mdb", id);
                const bool script = writer.WriteMissionScript(folder.c_str(), from.c_str(), "FitAbl.mdb", id);
                log << id << "\t" << fit << "\t" << script;

                for (const CString& line : said)
                {
                    log << "\t" << escaped(reinterpret_cast<const unsigned char*>(static_cast<LPCTSTR>(line)));
                }

                log << "\n" << std::flush;
            }

            Vb::SetMessageLog(nullptr);
            log << "done\n";
        }
        catch (CException* exception)
        {
            char message[512];
            exception->GetErrorMessage(message, sizeof message);
            log << "failed: " << message << "\n";
            exception->Delete();
        }

        return true;
    }
}

BOOL DreditorApp::InitInstance()
{
    if (writeGolden())
    {
        return FALSE;
    }

    // The port's: a crash writes a stack and MCEditor.dmp beside the exe instead of a dialog.
    MCCrashTrace::Install();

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
    return CWinAppEx::ExitInstance();
}

BOOL DreditorApp::HoldGameLock(const CString& dataPath)
{
    // The editor is multibyte: the path is in the system's code page, as std::filesystem reads a char string.
    const std::filesystem::path folder(static_cast<LPCTSTR>(dataPath));
    std::error_code error;

    if (!std::filesystem::is_directory(folder / MCContentSwap::UpdateFolder, error))
    {
        return TRUE;
    }

    // Held shared, it waits out a game putting an update in place right now, for as long as a game's start waits for
    // one; a journal left after that is an update stopped midway, which the game's next start finishes, and a repair's
    // file one the game is repairing.
    _gameLock = MCUpdateLock::Open(folder, MCUpdateLock::GameLock);

    if (_gameLock == nullptr)
    {
        return TRUE;
    }

    if (!_gameLock->SharedBy(std::chrono::steady_clock::now() + MCContentSwap::MidwayWait))
    {
        _gameLock.reset();
        AfxMessageBox("The game is putting an update in place. Open the editor again once the game has started.",
                      MB_OK | MB_ICONEXCLAMATION);
        return FALSE;
    }

    if (std::filesystem::exists(folder / MCContentSwap::JournalFile, error) ||
        std::filesystem::exists(folder / MCContentSwap::RepairFile, error))
    {
        _gameLock.reset();
        AfxMessageBox(
            "The game's last update stopped partway. Start the game to finish it, then open the editor again.",
            MB_OK | MB_ICONEXCLAMATION);
        return FALSE;
    }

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
        frame->ActivateFrame(-1);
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
    const int index = static_cast<int>(nID - ID_FILE_MRU_FIRST);
    CString name(m_pRecentFileList->m_arrNames[index]);
    name = name.Right(name.GetLength() - name.ReverseFind('\\') - 1);
    name = name.Left(name.ReverseFind('.'));
    DreditorDoc& document = *static_cast<DreditorDoc*>(static_cast<CFrameWnd*>(m_pMainWnd)->GetActiveDocument());

    // EB-139 fixed: the original opens it over unsaved changes without asking.
    if (!document.SaveModified())
    {
        return;
    }

    // Original behaviour (EB-133): the entry is always opened as a mission, map-only ones too.
    if (!document.loadMission(name))
    {
        m_pRecentFileList->Remove(index);
        return;
    }

    document.tellOfHiddenObjects();
}
