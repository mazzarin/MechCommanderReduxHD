#include "stdafx.h"
#include "DreditorDoc.h"
#include "DialogTheme.h"
#include "CampaignDialog.h"
#include "ChooseEditorDialog.h"
#include "DreditorApp.h"
#include "DreditorView.h"
#include "EditorMap.h"
#include "EditorStatusBar.h"
#include "MissionEditorDialog.h"
#include "MissionRecordSet.h"
#include "MissionRecovery.h"
#include "NewMapDialog.h"
#include "OpenMapDialog.h"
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

BOOL DreditorDoc::SaveModified()
{
    for (POSITION place = GetFirstViewPosition(); place != nullptr;)
    {
        DreditorView& view = *static_cast<DreditorView*>(GetNextView(place));

        if (view.returnToBox())
        {
            return FALSE;
        }

        // Port: the original's asks nothing of a stroke under way, whose changes went with the map.
        view.finishStroke();
    }

    return MapDocument::SaveModified();
}

void DreditorDoc::letGoOfMap()
{
    MapDocument::letGoOfMap();
    // What was said of the map before ("Saved ...") goes with it.
    _savedText.Empty();
    showIdleStatus();

    if (tacticalMap != nullptr)
    {
        tacticalMap->dropMap();
    }

    for (POSITION place = GetFirstViewPosition(); place != nullptr;)
    {
        static_cast<DreditorView*>(GetNextView(place))->closeMapDialogs();
    }
}

BEGIN_MESSAGE_MAP(DreditorDoc, CDocument)
ON_COMMAND(ID_QUICK_SAVE, &DreditorDoc::OnQuickSave)
ON_COMMAND(ID_FILE_SAVE, &DreditorDoc::OnFileSave)
ON_COMMAND(ID_FILE_SAVE_AS, &DreditorDoc::OnFileSaveAs)
ON_COMMAND(ID_FILE_CAMPAIGN, &DreditorDoc::OnFileCampaign)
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

        if (choice == ChooseEditorDialog::EDITOR_CAMPAIGN && showCampaign())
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

                if (const std::optional<bool> made = makeMap(multiplayer, newMap.model.accept()); made.has_value())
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
            if (chooseMap(multiplayer, true))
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

    // Port-only (Redux HD): the open map's own kind, as the Open box lists both.
    showEditor(map != nullptr ? map->isMatchMap() : multiplayer);
    return result;
}

bool DreditorDoc::showCampaign()
{
    CampaignDialog dialog(*this, _campaign, editorWindow());
    const bool opens = dialog.DoModal() == IDOK;
    _campaign = dialog.name();

    if (!opens || !dialog.toOpen().has_value())
    {
        return opens;
    }

    const CWaitCursor wait;

    if (const MapListing& mission = *dialog.toOpen();
        !openMission(mission.name, mission.match.value_or(false), mission.room))
    {
        return false;
    }

    tellOfHiddenObjects();
    return true;
}

void DreditorDoc::OnFileCampaign()
{
    showCampaign();
}

bool DreditorDoc::chooseMap(bool multiplayer, bool retry)
{
    do
    {
        OpenMapDialog dialog(*this);

        if (dialog.DoModal() != IDOK)
        {
            return false;
        }

        if (SaveModified() && openChosen(dialog.chosen, multiplayer, dialog.withMission))
        {
            return true;
        }
    } while (retry);

    return true;
}

bool DreditorDoc::openChosen(const MapListing& chosen, bool multiplayer, bool withMission)
{
    const CWaitCursor wait;
    playSteamSound();

    if (!hasMainWindow())
    {
        SplashDialog::ShowSplashScreen(nullptr);
    }

    const bool opened = withMission ? openMission(chosen.name, chosen.opensAsMatch(multiplayer), chosen.room)
                                    : openMapAlone(chosen.name, multiplayer);
    SplashDialog::HideSplashScreen();

    if (opened)
    {
        tellOfHiddenObjects();
    }

    return opened;
}

void DreditorDoc::forgetRecoveryCopies()
{
    ForgetRecoveryCopies();
}

void DreditorDoc::showEditor(bool multiplayer)
{
    static_cast<DreditorApp*>(AfxGetApp())->SwitchView(editorView(multiplayer));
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

    const bool opened = MapDocument::openMap(path, multiplayer);

    // Port: the one before is gone, and its picture with it.
    if (map == nullptr)
    {
        UpdateAllViews(nullptr);
    }

    return opened;
}
