#pragma once

#include "QuietSave.h"

#include <array>
#include <vector>

// Port-only (Redux HD): the copy the editor keeps of a mission with changes not saved, to open after a crash. A copy is
// a small game folder of its own (Teditor\Recovery\1 or 2): the map's files, the mission's rows in a copy of the
// database and the files a save reads, so a save and a load work in it as they do in the game's. The two take turns,
// so a crash while one is written leaves the other. The 1998 editor's autosave, which nothing started, wrote the map's
// terrain alone.

/// <summary>
/// How often the editor keeps a copy while the mission changes, and how soon it tries again when the map maker is in the
/// middle of something, in milliseconds.
/// </summary>
inline constexpr uint32_t RECOVERY_INTERVAL = 2 * 60 * 1000;
inline constexpr uint32_t RECOVERY_RETRY = 5 * 1000;

/// <summary>A mission kept in a recovery folder.</summary>
struct RecoveryCopy
{
    /// <summary>The recovery folder it's in, from 0.</summary>
    int32_t slot = 0;
    /// <summary>The name its files and rows have.</summary>
    CString name;
    /// <summary>The path of the map it's a copy of; empty for one never saved.</summary>
    CString path;
    /// <summary>Whether it's a match map.</summary>
    bool multiplayer = false;
    /// <summary>When it was written.</summary>
    FILETIME written = {};
    /// <summary>What a save of it changes, for a finished map read back (MapDocument::readBackNotes).</summary>
    std::vector<std::string> notes;
    /// <summary>And whether it loses something the map's script does (MapDocument::isScriptLost).</summary>
    bool isScriptLost = false;
};

/// <summary>The copies kept whole, the newest first.</summary>
std::vector<RecoveryCopy> RecoveryCopies();
/// <summary>The folder the next copy goes to: not the last one's.</summary>
int32_t NextRecoverySlot();
/// <summary>Forgets the copies: the mission was saved, or closed without saving.</summary>
void ForgetRecoveryCopies();
/// <summary>Forgets the copy of one folder.</summary>
void ForgetRecoveryCopy(int32_t slot);
/// <summary>When <paramref name="copy"/> was written, as this computer shows a date and time.</summary>
CString RecoveryTime(const RecoveryCopy& copy);

/// <summary>While it lives, the editor works in a recovery folder (<see cref="EditorDataPath"/>, the current folder).</summary>
class RecoveryFolder
{
public:
    /// <summary>Goes to folder <paramref name="slot"/>, making it.</summary>
    explicit RecoveryFolder(int32_t slot);
    /// <summary>Goes back to the game's folder.</summary>
    ~RecoveryFolder();
    RecoveryFolder(const RecoveryFolder&) = delete;
    RecoveryFolder& operator=(const RecoveryFolder&) = delete;

    /// <summary>
    /// Gets the folder ready for a copy: the last one there no longer counts, and the files a save reads are there, the
    /// database copied the first time in a session.
    /// </summary>
    /// <returns>Whether it is ready.</returns>
    bool prepare();
    /// <summary>Says <paramref name="copy"/> is whole, so it can be opened.</summary>
    /// <returns>Whether that was written.</returns>
    bool complete(const RecoveryCopy& copy);

private:
    /// <summary>The folder's number, from 0.</summary>
    int32_t _slot;
    /// <summary>The game folder, and the current folder before.</summary>
    CString _gameFolder;
    std::array<char, MAX_PATH> _currentFolder = {};
};
