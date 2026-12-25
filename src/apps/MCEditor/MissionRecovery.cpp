#include "stdafx.h"
#include "MissionRecovery.h"
#include "DialogTheme.h"
#include "EditorFiles.h"
#include "resource.h"

#include <algorithm>
#include <direct.h>
#include <fstream>
#include <optional>
#include <string>

namespace
{
    /// <summary>The recovery folders, in the game folder; each is numbered from 1.</summary>
    const char* const RECOVERY_FOLDER = "\\Teditor\\Recovery";
    inline constexpr int32_t RECOVERY_SLOTS = 2;
    /// <summary>The file written last, which says a copy is whole and what it's of.</summary>
    const char* const COPY_FILE = "\\copy.txt";
    /// <summary>What the copy file calls a match map and a single-player one.</summary>
    const char* const MATCH_MAP = "match";
    const char* const SOLO_MAP = "solo";
    /// <summary>The mission database.</summary>
    const char* const DATABASE_FILE = "\\Teditor\\FitAbl.db";
    /// <summary>What SQLite adds to a database's name for the file it undoes an unfinished change from.</summary>
    const char* const JOURNAL_SUFFIX = "-journal";
    /// <summary>The folders a save writes to and reads from.</summary>
    const char* const SAVE_FOLDERS[] = {
        "\\Data", "\\Data\\Terrain", "\\Data\\Missions", "\\Data\\Missions\\Warriors", "\\Data\\Savegame", "\\Teditor"};
    /// <summary>The files a save reads.</summary>
    const char* const SAVE_TEMPLATES[] = {"\\Teditor\\sol.txt", "\\Teditor\\MPK.txt", "\\Teditor\\campaign.txt",
                                          "\\Teditor\\issolo.pur", "\\Teditor\\clansolo.pur"};

    /// <summary>The saves that say nothing alive.</summary>
    int32_t quietSaves = 0;
    /// <summary>Whether each folder's database was copied this session.</summary>
    std::array<bool, RECOVERY_SLOTS> databaseCopied = {};

    /// <summary>Recovery folder <paramref name="slot"/> of the game folder <paramref name="gameFolder"/>.</summary>
    CString slotFolder(const CString& gameFolder, int32_t slot)
    {
        CString folder;
        folder.Format("%s%s\\%d", static_cast<LPCTSTR>(gameFolder), RECOVERY_FOLDER, slot + 1);
        return folder;
    }

    /// <summary>The copy in folder <paramref name="slot"/>, none when it isn't whole.</summary>
    std::optional<RecoveryCopy> readCopy(int32_t slot)
    {
        const CString path = slotFolder(EditorDataPath(), slot) + COPY_FILE;
        WIN32_FILE_ATTRIBUTE_DATA attributes = {};
        std::ifstream file(static_cast<LPCTSTR>(path));
        std::string name;
        std::string map;
        std::string kind;

        if (GetFileAttributesExA(path, GetFileExInfoStandard, &attributes) == FALSE || !std::getline(file, name) ||
            !std::getline(file, map) || !std::getline(file, kind) || name.empty() ||
            (kind != MATCH_MAP && kind != SOLO_MAP))
        {
            return std::nullopt;
        }

        return RecoveryCopy{.slot = slot,
                            .name = name.c_str(),
                            .path = map.c_str(),
                            .multiplayer = kind == MATCH_MAP,
                            .written = attributes.ftLastWriteTime};
    }

    /// <summary>Deletes the file that says the copy in the folder <paramref name="folder"/> is whole.</summary>
    /// <returns>Whether it's gone.</returns>
    bool forgetCopy(const CString& folder)
    {
        return DeleteFileA(folder + COPY_FILE) != FALSE ||
               GetFileAttributesA(folder + COPY_FILE) == INVALID_FILE_ATTRIBUTES;
    }
}

std::vector<RecoveryCopy> RecoveryCopies()
{
    std::vector<RecoveryCopy> copies;

    for (int32_t slot = 0; slot < RECOVERY_SLOTS; slot++)
    {
        if (const std::optional<RecoveryCopy> copy = readCopy(slot); copy.has_value())
        {
            copies.push_back(*copy);
        }
    }

    std::ranges::sort(copies, [](const RecoveryCopy& left, const RecoveryCopy& right)
                      { return CompareFileTime(&left.written, &right.written) > 0; });
    return copies;
}

int32_t NextRecoverySlot()
{
    const std::vector<RecoveryCopy> copies = RecoveryCopies();
    return copies.empty() ? 0 : (copies.front().slot + 1) % RECOVERY_SLOTS;
}

void ForgetRecoveryCopies()
{
    for (int32_t slot = 0; slot < RECOVERY_SLOTS; slot++)
    {
        ForgetRecoveryCopy(slot);
    }
}

void ForgetRecoveryCopy(int32_t slot)
{
    // One that can't be deleted is offered at the next start, where the map maker can say no.
    forgetCopy(slotFolder(EditorDataPath(), slot));
}

CString RecoveryTime(const RecoveryCopy& copy)
{
    return COleDateTime(copy.written).Format(0, LANG_USER_DEFAULT);
}

RecoveryFolder::RecoveryFolder(int32_t slot) : _slot(slot), _gameFolder(EditorDataPath())
{
    if (_getcwd(_currentFolder.data(), static_cast<int>(_currentFolder.size())) == nullptr)
    {
        _currentFolder[0] = '\0';
    }

    const CString folder = slotFolder(_gameFolder, slot);
    CreateDirectoryA(_gameFolder + RECOVERY_FOLDER, nullptr);
    CreateDirectoryA(folder, nullptr);
    SetEditorDataPath(folder);
    // A save's working files and a solo mission's campaign file go to the current folder.
    _chdir(folder);
}

RecoveryFolder::~RecoveryFolder()
{
    SetEditorDataPath(_gameFolder);
    _chdir(_currentFolder[0] != '\0' ? _currentFolder.data() : static_cast<LPCTSTR>(_gameFolder));
}

bool RecoveryFolder::prepare()
{
    const CString folder = EditorDataPath();

    if (!forgetCopy(folder))
    {
        return false;
    }

    for (const char* name : SAVE_FOLDERS)
    {
        if (CreateDirectoryA(folder + name, nullptr) == FALSE && GetLastError() != ERROR_ALREADY_EXISTS)
        {
            return false;
        }
    }

    bool& copied = databaseCopied[static_cast<size_t>(_slot)];

    if (copied)
    {
        return true;
    }

    for (const char* name : SAVE_TEMPLATES)
    {
        if (CopyFileA(_gameFolder + name, folder + name, FALSE) == FALSE)
        {
            return false;
        }
    }

    // What a crash during the last session's copy left unfinished would be undone in the new file.
    const CString journal = folder + DATABASE_FILE + JOURNAL_SUFFIX;

    if (DeleteFileA(journal) == FALSE && GetFileAttributesA(journal) != INVALID_FILE_ATTRIBUTES)
    {
        return false;
    }

    copied = CopyFileA(_gameFolder + DATABASE_FILE, folder + DATABASE_FILE, FALSE) != FALSE;
    return copied;
}

bool RecoveryFolder::complete(const RecoveryCopy& copy)
{
    const CString path = EditorDataPath() + COPY_FILE;
    std::ofstream file(static_cast<LPCTSTR>(path));
    file << static_cast<LPCTSTR>(copy.name) << '\n'
         << static_cast<LPCTSTR>(copy.path) << '\n'
         << (copy.multiplayer ? MATCH_MAP : SOLO_MAP) << '\n';
    file.close();

    if (!file)
    {
        forgetCopy(EditorDataPath());
        return false;
    }

    return true;
}

void SayOfSave(const CString& text)
{
    if (quietSaves > 0)
    {
        return;
    }

    CString caption;
    caption.LoadString(IDS_MCEDITOR);
    showMessageBox(text, caption, MB_OK);
}

QuietSave::QuietSave()
{
    quietSaves++;
}

QuietSave::~QuietSave()
{
    quietSaves--;
}
