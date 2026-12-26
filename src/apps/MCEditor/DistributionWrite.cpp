#include "stdafx.h"
#include "DistributionWrite.h"
#include "DistributionFile.h"
#include "EditorPath.h"
#include "EditorText.h"
#include "MapDocument.h"
#include "MissionForce.h"
#include "MissionRecordSet.h"
#include "MultiMap.h"
#include "OwnScript.h"
#include "resource.h"
#include "platform/MCWindows1252.h"

#include <array>
#include <format>
#include <random>
#include <vector>

namespace
{
    /// <summary>The folders the mission's files are in, from the editor's current folder.</summary>
    constexpr char MISSIONS_FOLDER[] = "data\\missions\\";
    constexpr char TERRAIN_FOLDER[] = "data\\terrain\\";
    constexpr char WARRIORS_FOLDER[] = "data\\missions\\warriors\\";
    constexpr char SAVES_FOLDER[] = "data\\savegame\\";
    /// <summary>
    /// A mission's orders file, which its units' [Warriors] block names (BrainParameterFile), after the mission's name, as
    /// the save writes it (MissionSave.cpp).
    /// </summary>
    constexpr char ORDERS_SUFFIX[] = "Params";
    constexpr char ORDERS_FILE[] = "Params.fit";
    /// <summary>The teams' dispatches: the Clans' (team 2) and the Inner Sphere's (team 1), before the mission's name.</summary>
    constexpr char CLAN_TEXT_PREFIX[] = "data\\missions\\C";
    constexpr char IS_TEXT_PREFIX[] = "data\\missions\\IS";
    constexpr char TEXT_EXTENSION[] = ".TXT";
    /// <summary>A campaign file's name before the mission's.</summary>
    constexpr char CAMPAIGN_PREFIX[] = "data\\missions\\campaign";
    constexpr char CAMPAIGN_EXTENSION[] = ".FIT";
    constexpr char MATCH_SAVE_EXTENSION[] = ".MPK";
    constexpr char SOLO_SAVE_EXTENSION[] = ".sol";
    constexpr char ARCHIVE_EXTENSION[] = ".FST";
    /// <summary>The list of files for the FastFile packer.</summary>
    constexpr char RESPONSE_FILE[] = "work.rsp";
    /// <summary>The mission's script files, copied as they are, and those rewritten to name the copies.</summary>
    constexpr const char* SCRIPT_EXTENSIONS[] = {"_VAR.ABI", "_STR.ABI", "_MP.ABI", "_INIT.ABI", "_LOP.ABI"};
    constexpr char SCRIPT_EXTENSION[] = ".ABL";
    constexpr char MISSION_EXTENSION[] = ".FIT";
    constexpr const char* TERRAIN_EXTENSIONS[] = {".BDG", ".DAT", ".ELV", ".FIT",    ".GMM",
                                                  ".OBJ", ".PRE", ".TGA", ".LOG.TGA"};
    constexpr int EXTENSION_LENGTH = 4;

    /// <summary>A name no file has: the form of a GUID, whose groups' lengths these are, with underscores.</summary>
    CString unusedName()
    {
        constexpr std::array<int, 5> GROUPS = {8, 4, 4, 4, 12};
        constexpr int HEX_DIGITS = 16;
        std::random_device random;
        std::uniform_int_distribution<int> digit(0, HEX_DIGITS - 1);
        std::string name;

        for (const int length : GROUPS)
        {
            name += name.empty() ? "" : "_";

            for (int i = 0; i < length; i++)
            {
                name += std::format("{:x}", digit(random));
            }
        }

        return name.c_str();
    }

    /// <summary>
    /// The copies of the mission's files under a name of their own, so the mission's own stay as they are; they're gone
    /// with this, whatever happens.
    /// </summary>
    class MissionCopies
    {
    public:
        MissionCopies() : name(unusedName()) {}

        ~MissionCopies()
        {
            removePacked();
            removeFrom({SAVES_FOLDER, "."});
            DeleteFileA(RESPONSE_FILE);
        }

        MissionCopies(const MissionCopies&) = delete;
        MissionCopies& operator=(const MissionCopies&) = delete;

        /// <summary>
        /// Removes those the archive has, or had no room for: the file it goes in next takes as much room again.
        /// </summary>
        void removePacked() const { removeFrom({MISSIONS_FOLDER, WARRIORS_FOLDER, TERRAIN_FOLDER}); }

        const CString name;

    private:
        void removeFrom(std::initializer_list<const char*> folders) const
        {
            const std::string text = static_cast<LPCTSTR>(name);

            for (const char* folder : folders)
            {
                std::error_code error;
                std::vector<std::filesystem::path> copies;

                for (std::filesystem::directory_iterator file(filePath(folder), error), end; !error && file != end;
                     file.increment(error))
                {
                    if (file->path().filename().u8string().contains(std::u8string(text.begin(), text.end())))
                    {
                        copies.push_back(file->path());
                    }
                }

                for (const std::filesystem::path& copy : copies)
                {
                    std::filesystem::remove(copy, error);
                }
            }
        }
    };

    /// <summary>The list's lines for the copies of <paramref name="extensions"/> in <paramref name="folder"/>.</summary>
    CString linesOf(const char* folder, const CString& copy, std::initializer_list<const char*> extensions)
    {
        CString lines;

        for (const char* extension : extensions)
        {
            lines += CString(folder) + copy + extension + "\n";
        }

        return lines;
    }

    /// <summary>The list's lines for the copies of the ground's files.</summary>
    CString terrainLines(const CString& copy)
    {
        CString lines;

        for (const char* extension : TERRAIN_EXTENSIONS)
        {
            lines += linesOf(TERRAIN_FOLDER, copy, {extension});
        }

        return lines;
    }

    void copyGround(const CString& name, const CString& copy)
    {
        for (const char* extension : TERRAIN_EXTENSIONS)
        {
            copyMissionFile(name, copy, TERRAIN_FOLDER, extension);
        }
    }

    /// <summary>
    /// Copies the files of match map <paramref name="name"/>, which gets lower case with the first file rewritten, under
    /// <paramref name="copy"/>.
    /// </summary>
    /// <returns>The list's lines for them.</returns>
    CString copyMatchFiles(MultiMap& map, CString& name, const CString& copy)
    {
        for (const char* extension : SCRIPT_EXTENSIONS)
        {
            copyMissionFile(name, copy, MISSIONS_FOLDER, extension);
        }

        copyMissionFile(name, copy, CLAN_TEXT_PREFIX, TEXT_EXTENSION);
        copyMissionFile(name, copy, IS_TEXT_PREFIX, TEXT_EXTENSION);
        copyGround(name, copy);
        // The map's own pictures, packed with its terrain files; and its units' orders, which a map with units has (every
        // game of its match reads them: the match stops on a mission naming a file it lacks).
        const CString hdPictures = copyHdPictures(name, copy, TERRAIN_FOLDER);
        // The FIT of a map with units names it: one that can't be copied is listed all the same, and no file is made.
        const bool hasOrders = copyMissionFile(name, copy, WARRIORS_FOLDER, ORDERS_FILE) || !map.movers.empty();

        // The copies' script and FIT file name the copies. The first rewrite lower-cases the name.
        CStringArray lines;
        lines.Add("#include_ \"" + name + "_VAR.ABI\"");
        lines.Add("#include_ \"" + name + "_INIT.ABI\"");
        const CString ownScript = copyOwnScriptToPack(name, copy, MISSIONS_FOLDER, lines);
        lines.Add("#include_ \"" + name + "_MP.ABI\"");
        lines.Add("#include_ \"" + name + "_STR.ABI\"");
        lines.Add("#include_ \"" + name + "_LOP.ABI\"");
        rewriteMissionFile(name, copy, MISSIONS_FOLDER, SCRIPT_EXTENSION, lines);
        lines.RemoveAll();
        lines.Add("st TerrainFileName = \"" + name + "\"");
        lines.Add("st TacMapGifName = \"" + name + "\"");
        lines.Add("st ScenarioScript = \"" + name + "\"");
        lines.Add("st ISBriefingFile = \"IS" + name + ".TXT\"");
        lines.Add("st ClanBriefingFile = \"C" + name + ".TXT\"");
        lines.Add("st MapFile = \"" + name + "\"");

        if (hasOrders)
        {
            lines.Add("st BrainParameterFile = \"" + name + ORDERS_SUFFIX);
        }

        const CString ordersScript = copyOrdersScript(name, copy, WARRIORS_FOLDER, map.movers.size(), lines);
        rewriteMissionFile(name, copy, MISSIONS_FOLDER, MISSION_EXTENSION, lines);

        CString list = linesOf(MISSIONS_FOLDER, copy, {"_VAR.ABI", "_STR.ABI"});
        list += linesOf(CLAN_TEXT_PREFIX, copy, {TEXT_EXTENSION});
        list += linesOf(IS_TEXT_PREFIX, copy, {TEXT_EXTENSION});
        list +=
            linesOf(MISSIONS_FOLDER, copy, {"_MP.ABI", "_INIT.ABI", "_LOP.ABI", SCRIPT_EXTENSION, MISSION_EXTENSION});
        list += terrainLines(copy);
        list += hdPictures;
        list += ownProfilesToPack(map, name);
        // Asked before the file was: they can go along.
        list += unitScriptsToPack(map, name).value_or(CString());

        if (hasOrders)
        {
            list += linesOf(WARRIORS_FOLDER, copy, {ORDERS_FILE});
        }

        return list + ordersScript + ownScript;
    }

    /// <summary>
    /// Does the same for the solo mission <paramref name="name"/>. The copy of its campaign file is listed under the
    /// mission's, by which the game finds it (the original gave it the .dpk's, so a mission sent under another name
    /// couldn't be played): <paramref name="elsewhere"/> gets it.
    /// </summary>
    CString copySoloFiles(const EditorMap& map, CString& name, const CString& copy,
                          std::vector<ListedElsewhere>& elsewhere)
    {
        for (const char* extension : SCRIPT_EXTENSIONS)
        {
            copyMissionFile(name, copy, MISSIONS_FOLDER, extension);
        }

        copyMissionFile(name, copy, MISSIONS_FOLDER, TEXT_EXTENSION);
        copyGround(name, copy);
        // The map's own pictures, packed with its terrain files.
        const CString hdPictures = copyHdPictures(name, copy, TERRAIN_FOLDER);
        copyMissionFile(name, copy, WARRIORS_FOLDER, ORDERS_FILE);

        // The copies' scripts and FIT files name the copies. The first rewrite lower-cases the name.
        CStringArray lines;
        lines.Add("#include_ \"" + name + "_VAR.ABI\"");
        lines.Add("#include_ \"" + name + "_INIT.ABI\"");
        const CString ownScript = copyOwnScriptToPack(name, copy, MISSIONS_FOLDER, lines);
        lines.Add("#include_ \"" + name + "_STR.ABI\"");
        lines.Add("#include_ \"" + name + "_LOP.ABI\"");
        rewriteMissionFile(name, copy, MISSIONS_FOLDER, SCRIPT_EXTENSION, lines);
        lines.RemoveAll();
        lines.Add("st TerrainFileName = \"" + name + "\"");
        lines.Add("st TacMapGifName = \"" + name + "\"");
        lines.Add("st ScenarioScript = \"" + name + "\"");
        lines.Add("st BriefingFile = \"" + name);
        lines.Add("st MapFile = \"" + name + "\"");
        lines.Add("st BrainParameterFile = \"" + name + ORDERS_SUFFIX);
        const CString ordersScript = copyOrdersScript(name, copy, WARRIORS_FOLDER, map.movers.size(), lines);
        rewriteMissionFile(name, copy, MISSIONS_FOLDER, MISSION_EXTENSION, lines);
        lines.RemoveAll();
        lines.Add("st Scenario0 = \"" + name + "\"");
        rewriteMissionFile(name, copy, CAMPAIGN_PREFIX, CAMPAIGN_EXTENSION, lines);
        elsewhere.push_back(
            {.name = CAMPAIGN_PREFIX + name + CAMPAIGN_EXTENSION, .path = CAMPAIGN_PREFIX + copy + CAMPAIGN_EXTENSION});

        CString list = linesOf(MISSIONS_FOLDER, copy,
                               {"_VAR.ABI", "_STR.ABI", "_LOP.ABI", TEXT_EXTENSION, "_MP.ABI", "_INIT.ABI",
                                SCRIPT_EXTENSION, MISSION_EXTENSION});
        list += elsewhere.back().name + "\n";
        list += terrainLines(copy);
        list += hdPictures;
        list += ordersScript;
        list += ownScript;
        list += ownProfilesToPack(map, name);
        // Asked before the file was: they can go along.
        list += unitScriptsToPack(map, name).value_or(CString());
        return list + linesOf(WARRIORS_FOLDER, copy, {ORDERS_FILE});
    }

    /// <summary>Packs the files of <paramref name="list"/>, a line each, into <paramref name="path"/>.</summary>
    bool pack(const CString& list, const CString& path, const std::vector<ListedElsewhere>& elsewhere)
    {
        CStdioFile response;

        if (!response.Open(RESPONSE_FILE, CFile::modeCreate | CFile::modeWrite))
        {
            return false;
        }

        // The list ends with an empty line.
        response.WriteString(list + "\n");
        response.Close();
        return buildFastFile(RESPONSE_FILE, path, elsewhere);
    }
}

CString distributionNameOf(const MapDocument& document)
{
    CString name = document.GetTitle();

    if (const int slash = name.ReverseFind('\\'); slash != -1)
    {
        name = name.Right(name.GetLength() - slash - 1);
    }

    if (name.GetLength() >= EXTENSION_LENGTH && name[name.GetLength() - EXTENSION_LENGTH] == '.')
    {
        name = name.Left(name.GetLength() - EXTENSION_LENGTH);
    }

    return name;
}

bool isDpkPath(const CString& path)
{
    return path.Right(EXTENSION_LENGTH).CompareNoCase(DPK_EXTENSION) == 0;
}

std::optional<CString> whyNotDpk(MapDocument& document, const CString& name, const CString& path)
{
    if (const auto scripts = unitScriptsToPack(*document.map, name); !scripts.has_value())
    {
        return CString(MCWindows1252::BytesOf(scripts.error()).value_or(scripts.error()).c_str());
    }

    if (!document.map->isMatchMap())
    {
        MissionRecordSet missions(&document.database);
        missions.Open(dbOpenDynaset, nullptr, 0);

        if (!missions.FindFirst("[MissionName] = '" + name + "'"))
        {
            return resourceText(IDS_COULDNT_FIND_THE_PROFILE);
        }
    }

    const bool isNew = GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES;
    CFile test;

    if (!test.Open(path, CFile::modeCreate | CFile::modeNoTruncate | CFile::modeWrite))
    {
        return path + " can't be written.";
    }

    test.Close();

    if (isNew)
    {
        DeleteFileA(path);
    }

    return std::nullopt;
}

bool writeDpk(MapDocument& document, CString name, const CString& path)
{
    EditorMap& map = *document.map;
    const MissionCopies copies;
    std::vector<ListedElsewhere> elsewhere;
    const CString files = map.isMatchMap() ? copyMatchFiles(static_cast<MultiMap&>(map), name, copies.name)
                                           : copySoloFiles(map, name, copies.name, elsewhere);
    // Under the copies' name: NAME.FST can be the game's own, or one MCXTRACT.EXE put there.
    const CString archive = copies.name + ARCHIVE_EXTENSION;

    if (!pack(files, archive, elsewhere))
    {
        return false;
    }

    copies.removePacked();
    // The .dpk: the mission's save and the FastFile of its files. A match map's save is made of the mission as it is now,
    // and listed under its own name.
    const CString archiveName = distributionArchiveName(name);
    const CString save = SAVES_FOLDER + name + (map.isMatchMap() ? MATCH_SAVE_EXTENSION : SOLO_SAVE_EXTENSION);
    elsewhere = {{.name = archiveName, .path = archive}};

    if (map.isMatchMap())
    {
        static_cast<MultiMap&>(map).writeSave(name, copies.name);
        elsewhere.push_back({.name = save, .path = SAVES_FOLDER + copies.name + MATCH_SAVE_EXTENSION});
    }

    return pack(save + "\n" + archiveName + "\n", path, elsewhere);
}

CString distributionNotWritten(const CString& path)
{
    return "Couldn't write " + path + ".";
}
