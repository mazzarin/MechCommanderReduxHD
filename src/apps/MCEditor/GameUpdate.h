#pragma once

#include <expected>
#include <filesystem>
#include <memory>

class MCUpdateLock;

// Port-only (Redux HD): the editor and the game's updates, which put new files in the game's folder: none while the
// editor has it open, and no editor in a folder with an update stopped partway.

/// <summary>
/// Holds the game's updates of <paramref name="folder"/> off for as long as the lock returned is kept: none where there is
/// nothing to hold.
/// </summary>
/// <returns>The lock, or what to tell the map maker when the editor can't open there now.</returns>
std::expected<std::unique_ptr<MCUpdateLock>, const char*> holdGameUpdates(const std::filesystem::path& folder);
