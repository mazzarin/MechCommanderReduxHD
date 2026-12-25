#include "stdafx.h"
#include "DreditorDoc.h"
#include "DialogTheme.h"
#include "ChooseEditorDialog.h"
#include "DreditorApp.h"
#include "DreditorView.h"
#include "EditorMap.h"
#include "MissionEditorDialog.h"
#include "MissionRecordSet.h"
#include "MissionRecovery.h"
#include "NewMapDialog.h"
#include "OpenDialog.h"
#include "SelectMissionDialog.h"
#include "SplashDialog.h"
#include "TacticalMapPane.h"
#include "resource.h"
#include "EditorFiles.h"

#include <mmsystem.h>

#include <optional>

namespace
{
    /// <summary>The time the splash screen shows when the editor starts, in milliseconds.</summary>
    inline constexpr DWORD STARTUP_SPLASH_TIME = 3000;

    /// <summary>
    /// Plays the data path's Data\Sound\steam.wav (<see cref="EditorDataPath"/>, as the original reads it), the sound of a
    /// map being made or opened.
    /// </summary>
    void playSteamSound()
    {
        CString path = EditorDataPath();
        path += "\\Data\\Sound\\steam.wav";
        PlaySoundA(path, nullptr, SND_FILENAME | SND_ASYNC);
    }

    /// <summary>
    /// The editor's main window, or null before the application has it: at the start, MFC's GetMainWnd gives whatever
    /// window is active in its place.
    /// </summary>
    CWnd* editorWindow()
    {
        const CWinApp* app = AfxGetApp();
        return app != nullptr ? app->m_pMainWnd : nullptr;
    }

    /// <summary>Whether the editor's main window exists yet.</summary>
    bool hasMainWindow()
    {
        return editorWindow() != nullptr;
    }

    /// <summary>The view type <c>DreditorApp::SwitchView</c> takes for the solo or the multiplayer editor.</summary>
    int editorView(bool multiplayer)
    {
        return multiplayer ? ChooseEditorDialog::EDITOR_MULTIPLAYER : ChooseEditorDialog::EDITOR_SOLO;
    }

}

IMPLEMENT_DYNCREATE(DreditorDoc, CDocument)

DreditorDoc::DreditorDoc()
{
    // Dropped (EB-002): EnableAutomation and AfxOleLockApp.
}

void DreditorDoc::letGoOfMap()
{
    MapDocument::letGoOfMap();

    if (tacticalMap != nullptr)
    {
        tacticalMap->dropMap();
    }

    for (POSITION place = GetFirstViewPosition(); place != nullptr;)
    {
        static_cast<DreditorView*>(GetNextView(place))->closeMapDialogs();
    }
}

DreditorDoc::~DreditorDoc()
{
    if (_copyKept)
    {
        ForgetRecoveryCopies();
    }
}

BEGIN_MESSAGE_MAP(DreditorDoc, CDocument)
ON_COMMAND(ID_QUICK_SAVE, &DreditorDoc::OnQuickSave)
ON_COMMAND(ID_FILE_SAVE, &DreditorDoc::OnFileSave)
ON_COMMAND(ID_FILE_SAVE_AS, &DreditorDoc::OnFileSaveAs)
ON_COMMAND(ID_FILE_SAVE_MAP_ONLY, &DreditorDoc::OnFileSaveMapOnly)
END_MESSAGE_MAP()

BOOL DreditorDoc::OnNewDocument()
{
    // The title and path to put back if no mission is chosen: the file name without ".fit".
    const int slash = m_strPathName.ReverseFind('\\');
    CString previousTitle;
    const CString previousPath = m_strPathName;

    if (slash != -1)
    {
        previousTitle = m_strPathName.Right(m_strPathName.GetLength() - slash - 1);
    }

    previousTitle.Replace(".fit", "");
    const CWnd* mainWindow = editorWindow();

    if (mainWindow != nullptr)
    {
        ::SendMessage(mainWindow->m_hWnd, WM_COMMAND, ID_TOOLS_SELECT, 0);
    }
    else
    {
        SplashDialog::ShowSplashScreen(nullptr);
        Sleep(STARTUP_SPLASH_TIME);
        SplashDialog::HideSplashScreen();
    }

    bool result = true;
    undoActions.reset();

    if (!CDocument::OnNewDocument())
    {
        return FALSE;
    }

    BeginWaitCursor();
    std::unique_ptr<MissionRecordSet> missions = openMissions();

    if (missions == nullptr)
    {
        // Original behaviour: the wait cursor is left as it is.
        return FALSE;
    }

    // Port-only (Redux HD): at the start, a mission the editor closed on before it was saved comes first.
    if (mainWindow == nullptr && offerRecoveryCopy())
    {
        missions->Close();
        missions.reset();
        static_cast<DreditorApp*>(AfxGetApp())->SwitchView(editorView(map->isMatchMap()));
        EndWaitCursor();
        tellOfHiddenObjects();
        return TRUE;
    }

    ChooseEditorDialog chooser(missions.get());

    for (;;)
    {
        const INT_PTR choice = chooser.DoModal();
        RestoreWaitCursor();

        if (choice == IDCANCEL)
        {
            result = false;
            break;
        }

        if (choice == ChooseEditorDialog::EDITOR_MULTIPLAYER && newOrOpen(true, mainWindow == nullptr))
        {
            result = true;
            break;
        }

        if (choice == ChooseEditorDialog::EDITOR_SOLO && newOrOpen(false, mainWindow == nullptr))
        {
            result = true;
            break;
        }
    }

    missions->Close();
    missions.reset();

    EndWaitCursor();

    if (!result && previousTitle.GetLength() != 0)
    {
        SetTitle(previousTitle);
        m_strPathName = previousPath;
    }

    return result;
}

bool DreditorDoc::newOrOpen(bool multiplayer, bool startup)
{
    MissionEditorDialog chooser(multiplayer ? IDD_MULTIPLAYER_MISSION_EDITOR_DIALOG : IDD_SOLO_MISSION_EDITOR_DIALOG);
    bool done = false;
    bool result = true;

    for (;;)
    {
        INT_PTR choice = IDC_NEW_MISSION;

        if (startup)
        {
            choice = chooser.DoModal();
        }

        if (choice == IDC_NEW_MISSION)
        {
            NewMapDialog newMap;

            if (newMap.DoModal() == IDOK)
            {
                if (!hasMainWindow())
                {
                    SplashDialog::ShowSplashScreen(nullptr);
                }

                BeginWaitCursor();
                playSteamSound();
                const NewMapSettings settings{.size = newMap.mapSize,
                                              .texture = newMap.terrain == 0,
                                              .water = newMap.waterCoverage,
                                              .forest = newMap.forestCoverage,
                                              .hill = newMap.hillCoverage};

                if (const std::optional<bool> made = makeMap(multiplayer, settings); made.has_value())
                {
                    result = *made;
                    done = true;
                    EndWaitCursor();
                }

                SplashDialog::HideSplashScreen();
            }
            else if (!startup)
            {
                return false;
            }
        }
        else if (choice == IDC_EDIT_MISSION)
        {
            if (openMission(multiplayer, true))
            {
                result = true;
                done = true;
            }
        }
        else if (choice == IDCANCEL)
        {
            return false;
        }

        if (done)
        {
            break;
        }
    }

    static_cast<DreditorApp*>(AfxGetApp())->SwitchView(editorView(multiplayer));
    return result;
}

bool DreditorDoc::openMission(bool multiplayer, bool retry)
{
    CString path;
    SelectMissionDialog missionChooser(&database, multiplayer ? SelectMissionDialog::MULTIPLAYER_MISSIONS
                                                              : SelectMissionDialog::SOLO_MISSIONS);
    SelectMissionDialog mapChooser(&database, SelectMissionDialog::MAPS);
    bool opened = false;
    bool mapOpened = false;

    do
    {
        OpenDialog openDialog;
        const INT_PTR choice = openDialog.DoModal();

        if (choice == IDC_LOAD_MAP_WITH_MISSION_DATA)
        {
            if (missionChooser.DoModal() == IDOK && SaveModified())
            {
                BeginWaitCursor();
                playSteamSound();

                if (!hasMainWindow())
                {
                    SplashDialog::ShowSplashScreen(nullptr);
                }

                opened = loadMission(missionChooser.selectedName);
                SplashDialog::HideSplashScreen();
                EndWaitCursor();
            }
        }
        else if (choice == IDC_LOAD_MAP_ONLY)
        {
            if (mapChooser.DoModal() == IDOK && SaveModified())
            {
                BeginWaitCursor();
                playSteamSound();

                if (!hasMainWindow())
                {
                    SplashDialog::ShowSplashScreen(nullptr);
                }

                path = EditorDataPath();
                path += "\\Data\\Terrain\\" + mapChooser.selectedName + ".fit";
                opened = openMap(path, multiplayer);

                if (opened)
                {
                    ForgetRecoveryCopies();
                    // As for a mission: the lists show the terrain set of the map that opened.
                    static_cast<DreditorApp*>(AfxGetApp())->SwitchView(editorView(multiplayer));
                }

                // A map that didn't open leaves the one before, which keeps its name.
                if (m_strPathName.IsEmpty())
                {
                    CString title;
                    title.LoadString(AFX_IDS_UNTITLED);
                    SetTitle(title);
                }

                SplashDialog::HideSplashScreen();
                EndWaitCursor();
            }
        }
        else if (choice == IDCANCEL)
        {
            return false;
        }

        mapOpened = opened;

        if (!retry)
        {
            opened = true;
        }
    } while (!opened);

    if (mapOpened)
    {
        tellOfHiddenObjects();
    }

    return true;
}

void DreditorDoc::forgetRecoveryCopies()
{
    ForgetRecoveryCopies();
}

void DreditorDoc::showEditor(bool multiplayer)
{
    static_cast<DreditorApp*>(AfxGetApp())->SwitchView(editorView(multiplayer));
}

bool DreditorDoc::loadMission(const CString& name)
{
    BeginWaitCursor();
    return MapDocument::loadMission(name);
}

bool DreditorDoc::openMap(const char* path, bool multiplayer)
{
    if (CWinThread* thread = AfxGetThread(); thread != nullptr)
    {
        if (CWnd* mainWnd = thread->GetMainWnd(); mainWnd != nullptr)
        {
            ::SendMessage(mainWnd->m_hWnd, WM_COMMAND, ID_TOOLS_SELECT, 0);
        }
    }

    return MapDocument::openMap(path, multiplayer);
}

void DreditorDoc::openMissionByMap()
{
    MissionRecordSet missions(&database);
    missions.Open(dbOpenDynaset, nullptr, 0);
    SelectMissionDialog mapChooser(&database, SelectMissionDialog::MAPS);

    if (mapChooser.DoModal() != IDOK || !SaveModified())
    {
        return;
    }

    CString filter;
    filter.Format("[MissionName] = '%s'", static_cast<const char*>(mapChooser.selectedName));

    if (missions.FindFirst(filter))
    {
        if (loadMissionRecord(missions.m_MissionID, missions))
        {
            tellOfHiddenObjects();
        }
    }
}
