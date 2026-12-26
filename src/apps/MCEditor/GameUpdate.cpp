#include "stdafx.h"
#include "GameUpdate.h"
#include "update/MCContentSwap.h"
#include "update/MCUpdateLock.h"

std::expected<std::unique_ptr<MCUpdateLock>, const char*> holdGameUpdates(const std::filesystem::path& folder)
{
    std::error_code error;

    if (!std::filesystem::is_directory(folder / MCContentSwap::UpdateFolder, error))
    {
        return nullptr;
    }

    // Held shared, it waits out a game putting an update in place right now, for as long as a game's start waits for
    // one; a journal left after that is an update stopped midway, which the game's next start finishes, and a repair's
    // file one the game is repairing.
    std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(folder, MCUpdateLock::GameLock);

    if (lock == nullptr)
    {
        return nullptr;
    }

    if (!lock->SharedBy(std::chrono::steady_clock::now() + MCContentSwap::MidwayWait))
    {
        return std::unexpected(
            "The game is putting an update in place. Open the editor again once the game has started.");
    }

    if (std::filesystem::exists(folder / MCContentSwap::JournalFile, error) ||
        std::filesystem::exists(folder / MCContentSwap::RepairFile, error))
    {
        return std::unexpected(
            "The game's last update stopped partway. Start the game to finish it, then open the editor again.");
    }

    return lock;
}
