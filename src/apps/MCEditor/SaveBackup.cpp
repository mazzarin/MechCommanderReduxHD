#include "stdafx.h"
#include "SaveBackup.h"
#include "EditorFiles.h"
#include "EditorPath.h"
#include "MissionTextFile.h"
#include "QuietSave.h"
#include "logistics/MCMapPackage.h"
#include "update/MCUpdateLock.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <format>
#include <map>
#include <sstream>
#include <system_error>

namespace
{
    namespace fs = std::filesystem;

    /// <summary>The editor's folder, which has the maps' locks, a file a map, and the folder with their backups.</summary>
    constexpr const char* EDITOR_FOLDER = "\\Teditor";
    constexpr const char* BACKUPS_FOLDER = "\\Teditor\\Saving";
    constexpr const char* LOCK_EXTENSION = ".lock";
    /// <summary>
    /// The list of a backup, written once every copy is made: the map's name, then a line for each file with its copy's
    /// number, or NO_COPY for one that wasn't there, a space, and its path in the game's folder.
    /// </summary>
    constexpr const char* LIST_FILE = "\\files.txt";
    constexpr std::string_view NO_COPY = "-";
    /// <summary>The mission's text that the save writes.</summary>
    constexpr const char* NOTED_TEXT_FILE = "\\text";

    constexpr const char* PUT_BACK = "The editor stopped before it had written all of %s. Its files are as they were "
                                     "before that.";
    constexpr const char* NOT_PUT_BACK =
        "Couldn't put %s back as it was. The editor tries again when it next starts or "
        "opens a map.";

    /// <summary>What the lock and the backup of the map <paramref name="name"/> are called.</summary>
    std::string fileNameOf(const CString& name)
    {
        // Nobody has checked a new map's name yet: it may have anything in it.
        std::string file = MCMapPackage::Lowered(static_cast<LPCTSTR>(name));
        std::ranges::replace_if(file, [](unsigned char c) { return std::isalnum(c) == 0 && c != '_'; }, '-');
        // Never the folder itself, which would go with the backup.
        return file.empty() ? "-" : file;
    }

    /// <summary>The path of <paramref name="file"/> in the game's folder; empty for one that isn't in it.</summary>
    std::string placeOf(const CString& file)
    {
        // With its separator at the end.
        const std::string folder = (filePath(EditorDataPath()) / "").lexically_normal().string();
        const std::string path = filePath(file).lexically_normal().string();
        const bool isInFolder = MCMapPackage::Lowered(path.substr(0, folder.size())) == MCMapPackage::Lowered(folder);
        return isInFolder ? path.substr(folder.size()) : std::string();
    }

    /// <summary>
    /// Whether a list's copy called <paramref name="number"/> is one a backup makes: a list can come with a copied folder.
    /// </summary>
    bool isCopy(const std::string& number)
    {
        return number == NO_COPY || std::ranges::all_of(number, [](unsigned char c) { return std::isdigit(c) != 0; });
    }

    bool isMissionText(const CString& file)
    {
        const CString suffix(MISSION_TEXT_SUFFIX);
        return file.Right(suffix.GetLength()).CompareNoCase(suffix) == 0;
    }

    void say(const char* format, const CString& name)
    {
        CString message;
        message.Format(format, static_cast<LPCTSTR>(name));
        SayOfSave(message);
    }
}

std::optional<MapTurn> takeMapTurn(const CString& name, std::chrono::milliseconds wait)
{
    // Two locks on one file keep each other out in one program too.
    static std::map<std::string, std::weak_ptr<MCUpdateLock>> taken;
    const CString folder = EditorDataPath() + EDITOR_FOLDER;
    const std::string file = fileNameOf(name) + LOCK_EXTENSION;
    std::weak_ptr<MCUpdateLock>& ours = taken[static_cast<LPCTSTR>(folder) + ("\\" + file)];

    if (MapTurn turn = ours.lock(); turn != nullptr)
    {
        return turn;
    }

    MapTurn turn = MCUpdateLock::Open(filePath(folder), file);

    if (turn != nullptr && !turn->ExclusiveBy(std::chrono::steady_clock::now() + wait))
    {
        return std::nullopt;
    }

    ours = turn;
    return turn;
}

SaveBackup::SaveBackup(const CString& name)
    : _name(static_cast<LPCTSTR>(name)), _folder(EditorDataPath() + BACKUPS_FOLDER + "\\" + fileNameOf(name).c_str())
{
}

std::optional<CString> SaveBackup::take(const std::vector<CString>& files)
{
    std::error_code error;
    fs::create_directories(filePath(_folder), error);

    for (const CString& file : files)
    {
        const auto isSame = [&file](const Kept& kept) { return kept.file.CompareNoCase(file) == 0; };

        if (std::ranges::any_of(_files, isSame))
        {
            continue;
        }

        Kept kept{.file = file, .copy = {}};

        if (const FileStamp stamp = FileStamp::of(file); stamp != FileStamp{})
        {
            kept.copy = _folder + "\\" + std::to_string(_files.size()).c_str();
            fs::copy_file(filePath(file), filePath(kept.copy), fs::copy_options::overwrite_existing, error);

            if (!error)
            {
                fs::last_write_time(filePath(kept.copy), stamp.written, error);
            }

            if (error)
            {
                drop();
                return file;
            }
        }

        _files.push_back(std::move(kept));
    }

    if (!writeList())
    {
        drop();
        return _folder + LIST_FILE;
    }

    return std::nullopt;
}

bool SaveBackup::writeList() const
{
    std::string list = _name + "\n";

    for (const Kept& kept : _files)
    {
        if (const std::string place = placeOf(kept.file); !place.empty())
        {
            const std::string number(static_cast<LPCTSTR>(kept.copy.Mid(kept.copy.ReverseFind('\\') + 1)));
            list += std::format("{} {}\n", kept.copy.IsEmpty() ? NO_COPY : number, place);
        }
    }

    return ReplaceFileBytes(_folder + LIST_FILE, {reinterpret_cast<const uint8_t*>(list.data()), list.size()});
}

bool SaveBackup::noteText(const std::string& text)
{
    return WriteFileBytes(_folder + NOTED_TEXT_FILE, {reinterpret_cast<const uint8_t*>(text.data()), text.size()});
}

bool SaveBackup::putBack(const Kept& kept) const
{
    const FileStamp now = FileStamp::of(kept.file);
    const FileStamp before = kept.copy.IsEmpty() ? FileStamp{} : FileStamp::of(kept.copy);

    // Not written yet, or put back already, whose copy is the file now.
    if (now == before || (!kept.copy.IsEmpty() && before == FileStamp{}))
    {
        return true;
    }

    if (isMissionText(kept.file) && now != FileStamp{})
    {
        const CString noted = _folder + NOTED_TEXT_FILE;

        // Nobody knows whose it is.
        if (isFileUnread(kept.file) || isFileUnread(noted))
        {
            return false;
        }

        // Written by another program since, or before this save came to it.
        if (FileBytes(kept.file) != FileBytes(noted))
        {
            return true;
        }
    }

    std::error_code error;

    // A moved copy needs no room of its own on a full disk.
    if (!kept.copy.IsEmpty())
    {
        fs::rename(filePath(kept.copy), filePath(kept.file), error);
    }
    else
    {
        fs::remove(filePath(kept.file), error);
    }

    return !error;
}

bool SaveBackup::putBack()
{
    std::erase_if(_files, [this](const Kept& kept) { return putBack(kept); });

    if (_files.empty() && drop())
    {
        return true;
    }

    // Only what is left is tried again: a file that came to a place put back since is somebody's. Where that can't be
    // written, the list there has all of them.
    if (!_files.empty())
    {
        static_cast<void>(writeList());
    }

    say(NOT_PUT_BACK, _files.empty() ? CString(_name.c_str()) : _files.front().file);
    return false;
}

std::optional<CString> SaveBackup::settle()
{
    const CString list = _folder + LIST_FILE;
    std::error_code error;
    fs::remove(filePath(list), error);
    // One that another program is reading can be emptied where it can't be deleted.
    return !error || WriteFileBytes(list, {}) ? std::nullopt : std::optional(list);
}

bool SaveBackup::drop()
{
    _files.clear();

    if (settle().has_value())
    {
        return false;
    }

    std::error_code error;
    fs::remove_all(filePath(_folder), error);
    return true;
}

bool SaveBackup::isListUnread() const
{
    return isFileUnread(_folder + LIST_FILE);
}

std::optional<std::string> SaveBackup::takeUp()
{
    const std::vector<uint8_t> bytes = FileBytes(_folder + LIST_FILE).value_or(std::vector<uint8_t>());
    std::istringstream list(std::string(bytes.begin(), bytes.end()));

    if (!std::getline(list, _name))
    {
        return std::nullopt;
    }

    for (std::string number, place; list >> number && std::getline(list >> std::ws, place);)
    {
        // One that isn't in the game's folder, as the system reads it, isn't a save's.
        if (const CString file = EditorDataPath() + "\\" + place.c_str(); isCopy(number) && !placeOf(file).empty())
        {
            _files.push_back({.file = file, .copy = number == NO_COPY ? CString() : _folder + "\\" + number.c_str()});
        }
    }

    return _name;
}

bool putBackCutShort(const CString& name)
{
    SaveBackup backup(name);

    // The copies are all there is of what it had.
    if (backup.isListUnread())
    {
        say(NOT_PUT_BACK, name);
        return false;
    }

    const std::optional<std::string> map = backup.takeUp();

    if (!map.has_value())
    {
        backup.drop();
        return true;
    }

    if (!backup.putBack())
    {
        return false;
    }

    say(PUT_BACK, map->c_str());
    return true;
}

void putBackAllCutShort()
{
    std::error_code error;
    std::vector<std::string> names;

    for (const fs::directory_entry& backup : fs::directory_iterator(filePath(EditorDataPath() + BACKUPS_FOLDER), error))
    {
        names.push_back(backup.path().filename().string());
    }

    for (const std::string& name : names)
    {
        if (const std::optional<MapTurn> turn = takeMapTurn(name.c_str(), std::chrono::milliseconds::zero());
            turn.has_value() && *turn != nullptr)
        {
            putBackCutShort(name.c_str());
        }
    }
}
