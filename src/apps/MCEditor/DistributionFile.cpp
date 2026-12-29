#include "stdafx.h"
#include "DistributionFile.h"
#include "DialogTheme.h"
#include "EditorFiles.h"
#include "OwnScript.h"
#include "lib/file.h"
#include "lib/lzcomp.h"
#include "mission/MCOrdersScript.h"
#include "resource.h"

#include <algorithm>
#include <optional>
#include <vector>

namespace
{
    /// <summary>The caption of the editor's message boxes ("MCEditor").</summary>
    inline constexpr UINT MESSAGE_CAPTION = IDS_MCEDITOR;
    /// <summary>
    /// The message of a script that doesn't open (0xe006). EB-129: the string table has no such string, so the box is
    /// empty.
    /// </summary>
    inline constexpr UINT CANT_OPEN_MESSAGE = 0xe006;
    /// <summary>The longest line of a response file.</summary>
    inline constexpr int32_t RESPONSE_LINE_SIZE = 0xf9;
    /// <summary>A FastFile entry's name field.</summary>
    inline constexpr size_t ENTRY_NAME_SIZE = 250;

    /// <summary>The game's own archives, in its folder, and what a map called as one adds to its archive's name.</summary>
    constexpr const char* GAME_ARCHIVES[] = {"ART", "MISC", "MISSION", "SHAPES", "TERRAIN"};
    constexpr const char* MAP_ARCHIVE_SUFFIX = "_MAP";

#pragma pack(push, 1)
    /// <summary>A FastFile's directory entry.</summary>
    struct FastFileEntry
    {
        /// <summary>Where the data starts, from the start of the file.</summary>
        int32_t offset;
        /// <summary>The stored bytes.</summary>
        int32_t size;
        /// <summary>The unpacked bytes.</summary>
        int32_t realSize;
        /// <summary>The file's name as listed.</summary>
        char name[ENTRY_NAME_SIZE];
    };
#pragma pack(pop)

    static_assert(sizeof(FastFileEntry) == 0x106);

    /// <summary>The <paramref name="size"/> bytes of <paramref name="file"/>, or none when it's read short.</summary>
    std::optional<std::vector<uint8_t>> readAll(File& file, int32_t size)
    {
        std::vector<uint8_t> data(static_cast<size_t>(size));
        return file.read(data.data(), size) == size ? std::optional(std::move(data)) : std::nullopt;
    }

    /// <summary>
    /// Copies a file a mission needn't have, as <see cref="copyMissionFile"/> does. One that is there and couldn't be
    /// copied is listed all the same: the distribution file then isn't made, not made without it.
    /// </summary>
    /// <returns>Whether the mission has it.</returns>
    bool copyOptionalFile(const CString& name, const CString& copyName, const char* folder, const char* extension)
    {
        return copyMissionFile(name, copyName, folder, extension) ||
               GetFileAttributesA(CString(folder) + name + extension) != INVALID_FILE_ATTRIBUTES;
    }
}

bool copyMissionFile(const CString& name, const CString& copyName, const char* folder, const char* extension)
{
    const CString source = CString(folder) + name + extension;
    const CString copy = CString(folder) + copyName + extension;
    return CopyFileA(source, copy, FALSE) != FALSE;
}

CString copyHdPictures(const CString& name, const CString& copyName, const char* folder)
{
    // The briefing map's and the minimap's, as MCMapPictures::OwnPictureFile names them beside the 1998 pictures.
    CString lines;

    for (const char* extension : {".LOG.HD", ".TGA.HD"})
    {
        if (copyOptionalFile(name, copyName, folder, extension))
        {
            lines += CString(folder) + copyName + extension + "\n";
        }
    }

    return lines;
}

CString copyOwnScriptToPack(const CString& name, const CString& copyName, const char* folder, CStringArray& lines)
{
    if (!copyOptionalFile(name, copyName, folder, OWN_SCRIPT_SUFFIX))
    {
        return CString();
    }

    lines.Add("#include_ \"" + name + OWN_SCRIPT_SUFFIX + "\"");
    return CString(folder) + copyName + OWN_SCRIPT_SUFFIX + "\n";
}

CString copyOrdersScript(const CString& name, const CString& copyName, const char* folder, size_t units,
                         CStringArray& lines)
{
    const CString suffix(MCOrdersScriptSuffix.data());
    const CString file = suffix + ".abl";

    if (!copyOptionalFile(name, copyName, folder, file))
    {
        return CString();
    }

    for (size_t unit = 0; unit < units; unit++)
    {
        lines.Add("st Brain = \"" + name + suffix + "\"");
    }

    return CString(folder) + copyName + file + "\n";
}

bool rewriteMissionFile(CString& name, const CString& copyName, const char* folder, const char* extension,
                        CStringArray& lines)
{
    CStdioFile source;
    CStdioFile copy;
    const CString sourcePath = CString(folder) + name + extension;
    const CString copyPath = CString(folder) + copyName + extension;

    if (!source.Open(sourcePath, CFile::modeRead | CFile::shareDenyNone) ||
        !copy.Open(copyPath, CFile::modeCreate | CFile::modeWrite))
    {
        CString caption;
        caption.LoadString(MESSAGE_CAPTION);
        CString format;
        format.LoadString(CANT_OPEN_MESSAGE);
        CString message;
        message.Format(format, static_cast<LPCTSTR>(copyPath));
        showMessageBox(message, caption, MB_ICONERROR);
        return false;
    }

    for (INT_PTR i = 0; i < lines.GetSize(); i++)
    {
        lines[i].MakeLower();
    }

    name.MakeLower();
    CString line;
    CString lowerLine;
    INT_PTR next = 0;
    bool done = false;

    while (!done)
    {
        done = !source.ReadString(line);

        if (!done)
        {
            line += '\n';
            lowerLine = line;
            lowerLine.MakeLower();
        }

        // EB-137 fixed: the original replaces the name's first place in the line, which can be in its key (a map named
        // Brain rewrote BrainParameterFile's key, not its value); the port replaces it in the quoted value only.
        // The list moves on as the original's did, at the line it names that holds the name.
        const bool listed = next < lines.GetSize() && lowerLine.Find(lines[next]) != -1 && lowerLine.Find(name) != -1;
        const int at = listed ? lowerLine.Find(name, lowerLine.Find('"') + 1) : -1;

        if (listed)
        {
            next++;
        }

        if (at != -1)
        {
            CString rewritten = line.Left(at);
            rewritten += copyName;
            rewritten += line.Mid(at + name.GetLength());
            copy.WriteString(rewritten);
        }
        else
        {
            copy.WriteString(line);
        }
    }

    copy.Close();
    source.Close();
    return true;
}

CString distributionArchiveName(const CString& name)
{
    const bool isGames =
        std::ranges::any_of(GAME_ARCHIVES, [&name](const char* archive) { return name.CompareNoCase(archive) == 0; });
    return name + (isGames ? MAP_ARCHIVE_SUFFIX : "") + ".FST";
}

/// <summary>Writes the FastFile of <see cref="buildFastFile"/> over what is there; one it stops in is left unfinished.</summary>
static bool writeFastFile(const char* responseName, const char* fastFileName,
                          std::span<const ListedElsewhere> elsewhere)
{
    const auto pathOf = [elsewhere](const char* name) -> CString
    {
        const auto kept =
            std::ranges::find_if(elsewhere, [name](const ListedElsewhere& file) { return file.name == name; });
        return kept != elsewhere.end() ? kept->path : CString(name);
    };

    File response;

    if (response.open(responseName, READ, 50) != 0)
    {
        return false;
    }

    File fastFile;
    // The last line of the list is left out.
    const int32_t count = static_cast<int32_t>(response.getNumLines()) - 1;
    std::vector<FastFileEntry> entries(static_cast<size_t>((std::max)(count, 0)));
    int32_t offset = 4 + count * static_cast<int32_t>(sizeof(FastFileEntry));

    if (fastFile.create(fastFileName) != 0)
    {
        return false;
    }

    bool isWhole = fastFile.writeLong(count) == NO_ERR;
    const auto write = [&fastFile, &isWhole](const void* bytes, int32_t size)
    { isWhole = fastFile.write(static_cast<const uint8_t*>(bytes), size) == size && isWhole; };

    // The directory: each file's sizes, packed in trial.
    for (FastFileEntry& entry : entries)
    {
        char line[0x100] = {};
        response.readLine(reinterpret_cast<uint8_t*>(line), RESPONSE_LINE_SIZE);
        entry = {};
        strcpy_s(entry.name, line);
        File source;

        if (source.open(pathOf(line), READ, 50) != 0)
        {
            return false;
        }

        entry.offset = offset;
        entry.realSize = static_cast<int32_t>(source.fileSize());
        entry.size = static_cast<int32_t>(source.fileSize());

        if (entry.realSize != 0)
        {
            File data;

            if (data.open(pathOf(entry.name), READ, 50) != 0)
            {
                return false;
            }

            const std::optional<std::vector<uint8_t>> bytes = readAll(data, entry.size);

            if (!bytes.has_value())
            {
                return false;
            }

            std::vector<uint8_t> packed(LZCompressBound(entry.size));
            const int32_t packedSize = LZCompress(packed.data(), bytes->data(), entry.size);

            if (packedSize < entry.size)
            {
                entry.size = packedSize;
            }
        }

        offset += entry.size;
        write(&entry, static_cast<int32_t>(sizeof(entry)));
    }

    response.close();

    // The data, packed again where the directory says so.
    for (const FastFileEntry& entry : entries)
    {
        File source;

        if (source.open(pathOf(entry.name), READ, 50) != 0)
        {
            return false;
        }

        if (entry.realSize != 0)
        {
            const std::optional<std::vector<uint8_t>> bytes = readAll(source, entry.realSize);

            if (!bytes.has_value())
            {
                return false;
            }

            if (entry.realSize == entry.size)
            {
                write(bytes->data(), entry.realSize);
            }
            else
            {
                std::vector<uint8_t> packed(LZCompressBound(entry.realSize));
                const int32_t packedSize = LZCompress(packed.data(), bytes->data(), entry.realSize);
                write(packed.data(), packedSize);
            }
        }
    }

    fastFile.close();
    return isWhole;
}

bool buildFastFile(const char* responseName, const char* fastFileName, std::span<const ListedElsewhere> elsewhere)
{
    const CString beside = CString(fastFileName) + NEW_FILE_SUFFIX;

    if (writeFastFile(responseName, beside, elsewhere) &&
        MoveFileExA(beside, fastFileName, MOVEFILE_REPLACE_EXISTING) != FALSE)
    {
        return true;
    }

    DeleteFileA(beside);
    return false;
}
