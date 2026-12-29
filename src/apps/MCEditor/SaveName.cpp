#include "stdafx.h"
#include "SaveName.h"
#include "EditorFiles.h"
#include "EditorText.h"
#include "FinishedMaps.h"
#include "GameFiles.h"
#include "MapName.h"
#include "resource.h"

#include <cctype>

namespace
{
    /// <summary>A map file's extension and folder.</summary>
    constexpr char MAP_EXTENSION[] = ".fit";
    constexpr char MAP_FOLDER[] = "\\Data\\Terrain\\";
    /// <summary>Said of a name one of the map maker's campaigns has (isCampaignName).</summary>
    constexpr char CAMPAIGNS_NAME[] = "%s is a campaign's name too. Choose another name.";

    /// <summary>As MFC says it of what is typed in Windows' box.</summary>
    constexpr char NAME_TOO_LONG[] = "Enter no more than %d characters.";

    /// <summary>The character's class as the original's CRT tested it (a char above 127 is in no class).</summary>
    bool isClass(char c, int (*test)(int))
    {
        // EB-111 fixed (UB): the original passes a char above 127 as a negative index into the class table.
        return test(static_cast<unsigned char>(c)) != 0;
    }

    SaveName refused(const CString& why)
    {
        return {.refusal = why};
    }

    /// <summary>Refused with the text <paramref name="id"/>, which says <paramref name="about"/>.</summary>
    template <typename About> SaveName refused(UINT id, About about)
    {
        CString why;
        why.Format(id, about);
        return refused(why);
    }
}

SaveName saveNameOf(const CString& typed)
{
    if (typed.IsEmpty())
    {
        return refused(resourceText(IDS_PLEASE_ENTER_A_NAME));
    }

    // Port-only (Redux HD): nor one of the maps Redux HD brings, whose room files are loose.
    if (isGamesMap(GameFiles(EditorDataPath() + "\\"), typed.GetString()))
    {
        return refused(IDS_THE_S_FILE_IS, static_cast<const char*>(typed));
    }

    if (startsAsCampaignFile(typed))
    {
        return refused(CString(CAMPAIGN_FILE_NAME));
    }

    if (isCampaignName(typed))
    {
        CString why;
        why.Format(CAMPAIGNS_NAME, static_cast<const char*>(typed));
        return refused(why);
    }

    for (int i = 0; i < typed.GetLength(); i++)
    {
        const char c = typed[i];

        if (!isClass(c, isdigit) && !isClass(c, isalpha) && c != '_')
        {
            return isClass(c, isspace) ? refused(resourceText(IDS_SPACES_CANNOT_BE_USED))
                                       : refused(IDS_CS_CANNOT_BE_USED, c);
        }
    }

    if (!isClass(typed[0], isalpha))
    {
        return refused(resourceText(IDS_FILE_NAME_MUST_START_WITH_LETTER));
    }

    // Windows' box says it before this, as it takes what's typed; a listed file's name can be longer too.
    if (typed.GetLength() > MAP_NAME_LIMIT)
    {
        CString why;
        why.Format(NAME_TOO_LONG, MAP_NAME_LIMIT);
        return refused(why);
    }

    SaveName name{.path = EditorDataPath() + MAP_FOLDER + typed + MAP_EXTENSION};

    if (GetFileAttributesA(name.path) != INVALID_FILE_ATTRIBUTES)
    {
        name.question.Format(IDS_OVERWRITE_THE_S_FILE, static_cast<const char*>(typed));
    }

    return name;
}
