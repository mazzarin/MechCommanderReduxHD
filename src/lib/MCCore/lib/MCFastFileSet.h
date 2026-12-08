#pragma once

#include "lib/MCFastFile.h"

/// <summary>
/// The FastFiles the game has open, searched in their file names' order (MCFileSystem::NameLess: ART.FST before
/// MISC.FST), whatever order they were opened in. <c>MCFile::Open</c> reads a file from the first one that holds it
/// when the disk doesn't. The game's set lives in <c>MCGameContext</c>.
/// </summary>
/// <remarks>
/// Original source: <c>lib\fastfile.cpp</c> (<c>FastFileInit</c>, <c>FastFileFind</c>, <c>FastFileFini</c>), a table
/// sized from SYSTEM.CFG's NumFastFiles that refused archives past its size, searched in the order they were opened.
/// The port opens every <c>*.fst</c> in the game folder and keeps them in name order, which folder listings don't give
/// on every system (APFS's and NTFS's orders differ). Port-only: it keeps every archive's directory, and the files of
/// the archives last opened or read open, at most its most (<see cref="MostOpenByDefault"/> unless given): a fan
/// campaign has an archive a mission (Prometheus 256), and a Mac app the Finder starts may hold 256 files open.
/// </remarks>
class MCFastFileSet
{
public:
    /// <summary>
    /// What a set leaves of the files this process may hold open, past the HD art's (MCFastFile::HdArtMostOpen), for
    /// the game's others: sounds, sockets, logs, the GPU's, the readers' (58 at a fan campaign walk's peak, 8 Dec, 33 of
    /// them one picture file).
    /// </summary>
    static constexpr uint64_t OtherFiles = 64;

    /// <summary>
    /// The most archives' files a set keeps open between reads unless given: what the files this process may hold open
    /// (MCFileSystem::OpenFileLimit) leave past the HD art's and the game's others (OtherFiles), so that it closes any
    /// only when the limit is low (a raise at start refused: 64 of a Finder app's 256); with the limit raised (about
    /// 10,000 on the Mac) or none (Windows), it never does.
    /// </summary>
    static size_t MostOpenByDefault();

    /// <summary>A set keeping at most <paramref name="mostOpen"/> of its archives' files open between reads.</summary>
    explicit MCFastFileSet(size_t mostOpen = MostOpenByDefault()) : _MostOpen(mostOpen) {}

    /// <summary>
    /// Opens the archive at <paramref name="fileName"/> and adds it to the set, in its file name's place (after any
    /// open archive of an equal name).
    /// </summary>
    /// <returns>Nothing, or why it couldn't be opened (the set is then unchanged).</returns>
    std::expected<void, std::string> Open(std::string_view fileName);

    /// <summary>
    /// As <see cref="Open"/>, the archive at the file system's <paramref name="path"/> (not a game path).
    /// </summary>
    std::expected<void, std::string> OpenAt(const std::filesystem::path& path);

    /// <summary>Closes every archive.</summary>
    void Clear()
    {
        _Open.clear();
        _Files.clear();
        _Names.clear();
    }

    /// <summary>
    /// The data of <paramref name="gamePath"/> from the first archive that holds it, unpacked (a packed entry that
    /// doesn't unpack fully keeps the bytes it did unpack, the rest zero).
    /// </summary>
    std::optional<std::vector<uint8_t>> Read(std::string_view gamePath);

    /// <summary>
    /// Port-only: the unpacked size of <paramref name="gamePath"/> in the first archive that holds it (the bytes
    /// <see cref="Read"/> gives), found without reading it.
    /// </summary>
    std::optional<uint32_t> SizeOf(std::string_view gamePath) const;

    /// <summary>The open archives, in search order.</summary>
    const std::vector<std::unique_ptr<MCFastFile>>& Files() const { return _Files; }

private:
    /// <summary>Adds <paramref name="fastFile"/> as opened, named <paramref name="name"/> (no folders), in its place.</summary>
    std::expected<void, std::string> Add(std::expected<std::unique_ptr<MCFastFile>, std::string> fastFile,
                                         std::string_view name);

    /// <summary>
    /// Notes <paramref name="fastFile"/> as just opened or read, closing the files of the least recently read past
    /// _MostOpen (MCFastFile::Release: each opens again at its next read).
    /// </summary>
    void KeepOpen(MCFastFile& fastFile);

    /// <summary>The open archives, in search order.</summary>
    std::vector<std::unique_ptr<MCFastFile>> _Files;
    /// <summary>Their file names (without folders), in the same order.</summary>
    std::vector<std::string> _Names;
    /// <summary>The most archives' files kept open between reads.</summary>
    size_t _MostOpen = 0;
    /// <summary>The archives whose files may be open, the most recently read first (at most _MostOpen).</summary>
    std::vector<std::reference_wrapper<MCFastFile>> _Open;
};
