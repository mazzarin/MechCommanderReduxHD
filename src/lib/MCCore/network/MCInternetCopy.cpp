#include "stdafx.h"
#include "network/MCInternetCopy.h"

#include "lib/MCFitIniFile.h"
#include "lib/MCRandomId.h"
#include "platform/MCFileSystem.h"
#include <filesystem>
#include <format>
#include <optional>
#include <string>

namespace
{
    constexpr std::string_view CopyFile = "internet.cfg";
    constexpr std::string_view CopyBlock = "Internet";
    constexpr std::string_view IdEntry = "Id";

    /// <summary>
    /// Port-only (Redux HD): the ID of a run that couldn't keep one in internet.cfg, the same for every game it joins or
    /// hosts (each asks again), until the file is read back holding it.
    /// </summary>
    std::optional<std::string> RunsOwn;
    /// <summary>The log has said this run's ID isn't kept (once a run).</summary>
    bool UnkeptSaid = false;

    /// <summary>
    /// Port-only (Redux HD): internet.cfg in the user folder, by its full path. Never the install's: a copy whose user
    /// folder held none yet read the install's (the user folder's fallback for any file), which every copy sharing the
    /// install read too, and lost it when it went (8 Dec: test runs made and removed one in the shared test install, and
    /// the co-op games beside them changed their seat keys mid-campaign).
    /// </summary>
    std::string CopyPath()
    {
        return MCFileSystem::ToUtf8(MCFileSystem::UserRoot() / MCFileSystem::FromUtf8(CopyFile));
    }

    /// <summary>The ID <paramref name="path"/> (internet.cfg) holds, if it can be read and holds one.</summary>
    std::optional<std::string> KeptId(const std::string& path)
    {
        if (MCFitIniFile file; file.Open(path) == 0 && file.SeekBlock(CopyBlock) == 0)
        {
            if (MCFitResult<std::string> id = file.Read<std::string>(IdEntry); id.has_value() && MCIsRandomId(*id))
            {
                return std::move(*id);
            }
        }

        return std::nullopt;
    }

    /// <summary>Writes <paramref name="id"/> in <paramref name="path"/> (internet.cfg): 0, or why it couldn't be made.</summary>
    int32_t WriteId(const std::string& path, std::string_view id)
    {
        MCFitIniFile file;

        if (const int32_t result = file.Create(path); result != 0)
        {
            return result;
        }

        file.WriteBlock(CopyBlock);
        file.WriteIdString(IdEntry, id);
        file.Close();
        return 0;
    }
}

std::string MCInternetCopyId()
{
    const std::string path = CopyPath();

    if (std::optional<std::string> kept = KeptId(path); kept.has_value())
    {
        RunsOwn.reset();
        return std::move(*kept);
    }

    // Port-only (Redux HD): a run's own ID once it has one, so a copy that can't keep its ID isn't another copy at each
    // join (a removed player's cooldown went by the ID). Kept by the run until the file is read back holding it: a file
    // made but not written (a full disk, a quota) holds none.
    std::string id = RunsOwn.value_or(MCRandomId());
    RunsOwn = id;
    const int32_t written = WriteId(path, id);

    if (KeptId(path) == id)
    {
        RunsOwn.reset();
        return id;
    }

    if (!UnkeptSaid)
    {
        UnkeptSaid = true;
        const std::string why = written != 0 ? std::format("not made: {:#x}", static_cast<uint32_t>(written))
                                             : std::string("written, but not read back");
        SDL_Log("Internet games: cannot keep this copy's ID in %s (%s); it lasts this run only", CopyFile.data(),
                why.c_str());
    }

    return id;
}
