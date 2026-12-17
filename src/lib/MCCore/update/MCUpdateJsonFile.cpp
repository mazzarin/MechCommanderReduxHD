#include "stdafx.h"
#include "platform/MCUtf8Path.h"
#include "update/MCUpdateDisk.h"
#include "update/MCUpdateJson.h"

// Apart from MCUpdateJson.cpp, which the shared installer (apps/MCInstaller) builds without the updates' disk.

std::expected<std::optional<std::string>, std::string> MCUpdateJson::FileText(MCUpdateDisk& disk,
                                                                              const std::filesystem::path& path)
{
    // A file that can't be looked at is an error, never taken for one that isn't there.
    const auto there = IsThere(disk, path);

    if (!there)
    {
        return std::unexpected(std::format("{} can't be looked at ({})", MCFileSystem::ToUtf8(path), there.error()));
    }

    if (!*there)
    {
        return std::nullopt;
    }

    auto text = disk.ReadText(path);

    if (!text)
    {
        return std::unexpected(std::move(text.error()));
    }

    return std::move(*text);
}
