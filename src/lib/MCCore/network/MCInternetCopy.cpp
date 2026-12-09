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
    /// <summary>
    /// Port-only (Redux HD): a random ID kept in a file in the user folder's root (its block and entry), as the log names
    /// it; and a run's own while it can't keep one: the same at every ask, so a copy that can't keep its ID isn't another
    /// copy each time (a removed player's cooldown went by the ID), until the file is read back holding it.
    /// </summary>
    struct MCKeptId
    {
        std::string_view File;
        std::string_view Block;
        std::string_view Entry;
        std::string_view Log;
        std::optional<std::string> RunsOwn;
        /// <summary>The log has said this run's ID isn't kept (once a run).</summary>
        bool UnkeptSaid = false;
    };

    /// <summary>The copy's ID (internet.cfg's) and its co-op seats' secret (coop.cfg's).</summary>
    MCKeptId CopyId{
        .File = "internet.cfg", .Block = "Internet", .Entry = "Id", .Log = "Internet games: this copy's ID"};
    MCKeptId SeatSecret{
        .File = "coop.cfg", .Block = "Coop", .Entry = "Secret", .Log = "Co-op: this copy's seat secret"};

    /// <summary>
    /// Port-only (Redux HD): <paramref name="kept"/>'s file in the user folder, by its full path. Never the install's: a
    /// copy whose user folder held none yet read the install's (the user folder's fallback for any file), which every
    /// copy sharing the install read too, and lost it when it went (8 Dec: test runs made and removed an internet.cfg in
    /// the shared test install, and the co-op games beside them changed their seat keys mid-campaign).
    /// </summary>
    std::string PathOf(const MCKeptId& kept)
    {
        return MCFileSystem::ToUtf8(MCFileSystem::UserRoot() / MCFileSystem::FromUtf8(kept.File));
    }

    /// <summary>The ID <paramref name="path"/> holds as <paramref name="kept"/>'s, if it can be read and holds one.</summary>
    std::optional<std::string> KeptIn(const MCKeptId& kept, const std::string& path)
    {
        if (MCFitIniFile file; file.Open(path) == 0 && file.SeekBlock(kept.Block) == 0)
        {
            if (MCFitResult<std::string> id = file.Read<std::string>(kept.Entry); id.has_value() && MCIsRandomId(*id))
            {
                return std::move(*id);
            }
        }

        return std::nullopt;
    }

    /// <summary>Writes <paramref name="id"/> in <paramref name="path"/> as <paramref name="kept"/>'s: 0, or why it couldn't be made.</summary>
    int32_t WriteIn(const MCKeptId& kept, const std::string& path, std::string_view id)
    {
        MCFitIniFile file;

        if (const int32_t result = file.Create(path); result != 0)
        {
            return result;
        }

        file.WriteBlock(kept.Block);
        file.WriteIdString(kept.Entry, id);
        file.Close();
        return 0;
    }

    /// <summary><paramref name="kept"/>'s ID, made and kept if its file holds none.</summary>
    std::string KeptOrMade(MCKeptId& kept)
    {
        const std::string path = PathOf(kept);

        if (std::optional<std::string> id = KeptIn(kept, path); id.has_value())
        {
            kept.RunsOwn.reset();
            return std::move(*id);
        }

        // Kept by the run until the file is read back holding it: a file made but not written (a full disk, a quota)
        // holds none.
        std::string id = kept.RunsOwn.value_or(MCRandomId());
        kept.RunsOwn = id;
        const int32_t written = WriteIn(kept, path, id);

        if (KeptIn(kept, path) == id)
        {
            kept.RunsOwn.reset();
            return id;
        }

        if (!kept.UnkeptSaid)
        {
            kept.UnkeptSaid = true;
            const std::string why = written != 0 ? std::format("not made: {:#x}", static_cast<uint32_t>(written))
                                                 : std::string("written, but not read back");
            SDL_Log("%.*s can't be kept in %.*s (%s); it lasts this run only", static_cast<int>(kept.Log.size()),
                    kept.Log.data(), static_cast<int>(kept.File.size()), kept.File.data(), why.c_str());
        }

        return id;
    }
}

std::string MCInternetCopyId()
{
    return KeptOrMade(CopyId);
}

std::string MCCoopSeatSecret()
{
    return KeptOrMade(SeatSecret);
}
