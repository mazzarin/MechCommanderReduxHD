#pragma once

#include "update/MCUpdateDisk.h"

#include <thread>

/// <summary>The machine stopping: thrown by the disk at the step a test picks.</summary>
struct MCPowerCut
{
};

/// <summary>
/// A disk in memory that keeps, like a real one, what was flushed and what's only in its cache: a file's bytes
/// are safe once it's flushed, a move, a new file or a deletion once every folder it changed is flushed after it.
/// <see cref="Cut"/> stops the machine: the safe changes stay, and of the others any subset the test picks (as a
/// system may write its cache in any order), each move whole or not at all.
/// </summary>
class MCCrashDisk final : public MCUpdateDisk
{
public:
    struct MCFile
    {
        std::string Bytes;
        int64_t Written = 0;
    };

    using MCFiles = std::map<std::string, MCFile>;

    explicit MCCrashDisk(MCFiles files) : _Safe(files), _Seen(std::move(files)) {}

    /// <summary>What a program sees now.</summary>
    const MCFiles& Files() const { return _Seen; }

    /// <summary>Stops the machine at the <paramref name="step"/>th change from now (none: never).</summary>
    void CutAt(std::optional<int> step) { _CutAt = step; }

    /// <summary>The changes since the disk was made or last cut.</summary>
    int Changes() const { return _Changes; }

    /// <summary>The file at <paramref name="path"/> is held open: moving or replacing it fails (empty: none).</summary>
    void HoldOpen(std::string path) { _Held = std::move(path); }

    /// <summary>No room for another byte: what's there still moves, but nothing is written.</summary>
    void Fill(bool full) { _Full = full; }

    /// <summary>
    /// The file at <paramref name="path"/> was written another way (a download) and never flushed: the machine stopping
    /// before it is leaves half of it, wherever it was moved.
    /// </summary>
    void Unflushed(const std::string& path) { _Loose = _Seen.at(path).Bytes; }

    /// <summary>The folder flush right after a file moves into <paramref name="path"/> fails, once.</summary>
    void FailFlushAfterMoveTo(std::string path) { _FailFlushAfter = std::move(path); }

    /// <summary>What's at <paramref name="path"/> can't be looked at (a drive failing; empty: none).</summary>
    void FailStat(std::string path) { _Unseen = std::move(path); }

    /// <summary>The folder at <paramref name="path"/> can't be listed (empty: none).</summary>
    void FailFiles(std::string path) { _Unlisted = std::move(path); }

    /// <summary>The folder at <paramref name="path"/> is a link (a program put one in its place; empty: none).</summary>
    void MakeLink(std::string path) { _Link = std::move(path); }

    /// <summary>How long each move of a file takes, by where from and to (a slow drive); none: at once.</summary>
    using MCMoveTime = std::function<std::chrono::milliseconds(const std::string& from, const std::string& to)>;
    void SlowMoves(MCMoveTime time) { _MoveTime = std::move(time); }

    /// <summary>The files hashed since the disk was made.</summary>
    int Hashes() const { return _Hashes; }

    /// <summary>
    /// The player puts <paramref name="bytes"/> at <paramref name="path"/> just as the next file is moved there (once).
    /// </summary>
    void AppearAt(std::string path, std::string bytes) { _Appearing = {std::move(path), std::move(bytes)}; }

    /// <summary>
    /// The machine stops and starts again: the safe changes stay, and each unsafe one stays when
    /// <paramref name="keep"/> says so (by its order), applied in order, skipping one whose file is gone.
    /// </summary>
    void Cut(const std::function<bool(size_t)>& keep)
    {
        MCFiles files = _Safe;

        for (size_t i = 0; i < _Pending.size(); ++i)
        {
            MCChange& change = _Pending[i];

            if (change.Safe() || keep(i))
            {
                Apply(files, change);
            }
        }

        for (auto& [path, file] : files)
        {
            if (_Loose && file.Bytes == *_Loose)
            {
                file.Bytes.resize(file.Bytes.size() / 2);
            }
        }

        _Safe = files;
        _Seen = std::move(files);
        _Pending.clear();
        _Loose.reset();
        _Changes = 0;
        _CutAt.reset();
    }

    MCStat Stat(const std::filesystem::path& path) override
    {
        const std::string key = Key(path);

        if (key == _Unseen)
        {
            return {.Error = key + " can't be looked at"};
        }

        if (const auto found = _Seen.find(key); found != _Seen.end())
        {
            return {
                .Exists = true, .Folder = false, .Size = found->second.Bytes.size(), .Written = found->second.Written};
        }

        const bool folder = std::ranges::any_of(_Seen, [&](const auto& entry) { return Inside(entry.first, key); });
        return {.Exists = folder, .Folder = folder};
    }

    std::expected<bool, std::string> IsLink(const std::filesystem::path& path) override
    {
        return !_Link.empty() && Key(path) == _Link;
    }

    std::expected<MCSha256::MCDigest, std::string> Hash(const std::filesystem::path& path) override
    {
        ++_Hashes;
        const auto found = _Seen.find(Key(path));

        if (found == _Seen.end())
        {
            return std::unexpected(Key(path) + " is missing");
        }

        return MCSha256::Of(found->second.Bytes);
    }

    std::expected<std::string, std::string> ReadText(const std::filesystem::path& path) override
    {
        const auto found = _Seen.find(Key(path));

        if (found == _Seen.end())
        {
            return std::unexpected(Key(path) + " is missing");
        }

        return found->second.Bytes;
    }

    std::expected<std::vector<std::string>, std::string> Files(const std::filesystem::path& folder) override
    {
        const std::string key = Key(folder);
        std::vector<std::string> files;

        if (key == _Unlisted)
        {
            return std::unexpected(key + " can't be listed");
        }

        for (const auto& [path, file] : _Seen)
        {
            if (Inside(path, key))
            {
                files.push_back(path.substr(key.size() + 1));
            }
        }

        return files;
    }

    bool MakeFolders(const std::filesystem::path&) override { return true; }

    bool Rename(const std::filesystem::path& from, const std::filesystem::path& to) override
    {
        Step();

        // A held file can't be moved or replaced; with nothing at its path, nothing holds it.
        if (!_Held.empty() && (Key(from) == _Held || (Key(to) == _Held && _Seen.contains(_Held))))
        {
            return false;
        }

        _LastMovedTo = Key(to);
        return Record({MCKind::Rename, Key(from), Key(to), {}, {Parent(from), Parent(to)}, true});
    }

    bool Move(const std::filesystem::path& from, const std::filesystem::path& to) override
    {
        if (_Appearing && _Appearing->first == Key(to))
        {
            const auto [path, bytes] = *std::exchange(_Appearing, std::nullopt);
            Record({MCKind::Write, path, {}, bytes, {Parent(to)}, true});
        }

        if (_MoveTime)
        {
            std::this_thread::sleep_for(_MoveTime(Key(from), Key(to)));
        }

        // Never over a file, nor a folder.
        if (Stat(to).Exists)
        {
            Step();
            return false;
        }

        return Rename(from, to);
    }

    bool Remove(const std::filesystem::path& path) override
    {
        Step();
        return Record({MCKind::Remove, Key(path), {}, {}, {Parent(path)}, true});
    }

    // Its folders are only its files' paths: one holding nothing is gone already.
    bool RemoveIfEmpty(const std::filesystem::path&) override { return true; }

    bool WriteFlushed(const std::filesystem::path& path, std::string_view bytes) override
    {
        Step();
        return !_Full && Record({MCKind::Write, Key(path), {}, std::string(bytes), {Parent(path)}, true});
    }

    bool FlushFile(const std::filesystem::path& path) override
    {
        Step();

        if (const auto found = _Seen.find(Key(path)); _Loose && found != _Seen.end() && found->second.Bytes == *_Loose)
        {
            _Loose.reset();
        }

        return true;
    }

    bool FlushFolder(const std::filesystem::path& path) override
    {
        Step();

        if (!_FailFlushAfter.empty() && _FailFlushAfter == _LastMovedTo)
        {
            _FailFlushAfter.clear();
            return false;
        }

        const std::string folder = Key(path);

        for (MCChange& change : _Pending)
        {
            change.Folders.erase(folder);
        }

        return true;
    }

    // The swap only moves files staging wrote: it never asks.
    std::expected<uint64_t, std::string> FreeBytes(const std::filesystem::path&) override
    {
        return std::numeric_limits<uint64_t>::max();
    }

private:
    enum class MCKind : uint8_t
    {
        Write,
        Rename,
        Remove,
    };

    struct MCChange
    {
        MCKind Kind;
        std::string Path;
        std::string To;
        std::string Bytes;
        /// <summary>The folders still to be flushed before it's safe.</summary>
        std::set<std::string> Folders;
        bool BytesFlushed = false;

        bool Safe() const { return Folders.empty() && BytesFlushed; }
    };

    static std::string Key(const std::filesystem::path& path) { return path.lexically_normal().generic_string(); }
    static std::string Parent(const std::filesystem::path& path) { return Key(path.parent_path()); }
    static bool Inside(const std::string& path, const std::string& folder)
    {
        return path.size() > folder.size() && path.starts_with(folder) && path[folder.size()] == '/';
    }

    /// <summary>Counts a change, and stops the machine at the step picked.</summary>
    void Step()
    {
        if (_CutAt && _Changes >= *_CutAt)
        {
            throw MCPowerCut{};
        }

        ++_Changes;
    }

    /// <summary>Applies a change to <paramref name="files"/>; false when it can't be (a move's file is gone).</summary>
    bool Apply(MCFiles& files, const MCChange& change)
    {
        switch (change.Kind)
        {
            case MCKind::Write:
            {
                files[change.Path] = {change.Bytes, ++_Clock};
                return true;
            }
            case MCKind::Rename:
            {
                const auto found = files.find(change.Path);

                if (found == files.end())
                {
                    return false;
                }

                MCFile file = std::move(found->second);
                files.erase(found);
                files[change.To] = std::move(file);
                return true;
            }
            case MCKind::Remove:
            {
                std::erase_if(files, [&](const auto& entry)
                              { return entry.first == change.Path || Inside(entry.first, change.Path); });
                return true;
            }
        }

        return false;
    }

    bool Record(MCChange change)
    {
        if (!Apply(_Seen, change))
        {
            return false;
        }

        _Pending.push_back(std::move(change));
        return true;
    }

    MCFiles _Safe;
    MCFiles _Seen;
    std::vector<MCChange> _Pending;
    std::optional<int> _CutAt;
    int _Changes = 0;
    int64_t _Clock = 1000;
    std::string _Held;
    bool _Full = false;
    /// <summary>The bytes of a file written and never flushed.</summary>
    std::optional<std::string> _Loose;
    std::string _FailFlushAfter;
    std::string _LastMovedTo;
    std::string _Unseen;
    std::string _Unlisted;
    std::string _Link;
    std::optional<std::pair<std::string, std::string>> _Appearing;
    MCMoveTime _MoveTime;
    int _Hashes = 0;
};
