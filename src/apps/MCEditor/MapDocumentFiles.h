#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

// The names and the bytes of the files a save writes, for the two halves of the saves (MapDocumentSave.cpp,
// DreditorDocSave.cpp).

/// <summary>The caption of the editor's message boxes ("MCEditor").</summary>
inline constexpr UINT MESSAGE_CAPTION = 2;
/// <summary>The extension of the map's settings, the file a map is opened by.</summary>
inline constexpr const char* FIT_EXTENSION = ".fit";
/// <summary>The extension of the map's movement map.</summary>
inline constexpr const char* DAT_EXTENSION = ".dat";
inline constexpr const char* GMM_EXTENSION = ".gmm";
/// <summary>
/// Port-only (Redux HD): the line of a map's settings that says its movement map has tiles the editor would make otherwise
/// (KeptMovement). The game doesn't read it.
/// </summary>
inline constexpr const char* KEPT_MOVEMENT_LINE = "b KeptMovement=1";
/// <summary>What such a map says too when its routes (.gmm) are of the movement map it has (MapDocument::takeRoutes).</summary>
inline constexpr const char* KEPT_ROUTES_LINE = "b KeptRoutes=1";
/// <summary>The editor's folder under the game folder, and FitAbl's database in it.</summary>
inline constexpr const char* TEDITOR_FOLDER = "Teditor";
inline constexpr const char* FITABL_DATABASE = "FitAbl.mdb";
/// <summary>The port's file of that database, beside where the original's is.</summary>
inline constexpr const char* FITABL_FILE = "FitAbl.db";
/// <summary>A path's extension with its dot, as the save drops it.</summary>
inline constexpr int EXTENSION_LENGTH = 4;
/// <summary>The tile set string offset of the GTiles set.</summary>
inline constexpr int32_t GTILES_OFFSET = 0x32;
/// <summary>
/// Whether a map with the settings <paramref name="fit"/> (its .fit) is on the GTiles set, by their TerrainTileFile line;
/// none when they name no set.
/// </summary>
inline std::optional<bool> isOnGTiles(std::string_view fit)
{
    constexpr std::string_view SET_LINE = "TerrainTileFile";
    const size_t line = fit.find(SET_LINE);
    return line == std::string_view::npos
               ? std::nullopt
               : std::optional(fit.substr(line, fit.find('\n', line) - line).contains("GTiles"));
}

/// <summary>The archive buffer the save uses.</summary>
inline constexpr int ARCHIVE_BUFFER = 0x1000;
/// <summary>Port-only (Redux HD): how much a map file kept in memory grows by.</summary>
inline constexpr UINT MEMORY_FILE_GROWTH = 0x40000;

/// <summary><paramref name="path"/> without a 3-letter extension.</summary>
inline CString withoutExtension(const CString& path)
{
    const int length = path.GetLength();
    return length >= EXTENSION_LENGTH && path[length - EXTENSION_LENGTH] == '.' ? path.Left(length - EXTENSION_LENGTH)
                                                                                : path;
}

/// <summary>Where the last separator of <paramref name="path"/> is; without Windows' (mc_editor) it may be a slash.</summary>
inline int lastSeparator(const CString& path)
{
#ifdef MC_EDITOR_PORTABLE
    return (std::max)(path.ReverseFind('\\'), path.ReverseFind('/'));
#else
    return path.ReverseFind('\\');
#endif
}

/// <summary>The map's name: <paramref name="base"/> (its path without an extension) without its folder.</summary>
inline CString mapNameOf(const CString& base)
{
    return base.Right(base.GetLength() - lastSeparator(base) - 1);
}

/// <summary>What <paramref name="file"/> holds.</summary>
inline std::vector<uint8_t> bytesOf(CMemFile& file)
{
    std::vector<uint8_t> bytes(static_cast<size_t>(file.GetLength()));
    file.SeekToBegin();
    bytes.resize(file.Read(bytes.data(), static_cast<UINT>(bytes.size())));
    return bytes;
}

/// <summary>What <paramref name="write"/>, one of the map's writers, puts in its file.</summary>
template <typename Write> std::vector<uint8_t> bytesWritten(const Write& write)
{
    CMemFile file(MEMORY_FILE_GROWTH);
    // With no buffer of its own the archive would write straight into the file's memory, and go on at its end after
    // the writer has moved back to the file's table.
    std::vector<uint8_t> buffer(ARCHIVE_BUFFER);
    CArchive archive(&file, CArchive::store, ARCHIVE_BUFFER, buffer.data());
    write(archive, file);
    archive.Close();
    return bytesOf(file);
}
