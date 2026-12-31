#pragma once

// Port-only (Redux HD): a file or folder put where this system keeps what its user threw away, to be taken back from
// there: the Mac's Trash, Windows' Recycle Bin, or the Trash of a Linux desktop (the freedesktop.org specification).

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace MCTrash
{
    /// <summary>What the system calls it.</summary>
#if defined(_WIN32)
    inline constexpr std::string_view Name = "Recycle Bin";
#else
    inline constexpr std::string_view Name = "Trash";
#endif

    /// <summary>Puts <paramref name="path"/> there; or why it's still where it was. Never deletes it for good.</summary>
    std::expected<void, std::string> Put(const std::filesystem::path& path);

    /// <summary>
    /// The same into a freedesktop.org Trash, whose home is <paramref name="home"/> and disk's own
    /// <paramref name="onItsDisk"/>, used when it can't be moved to the first. (Linux's; the tests' on every system.)
    /// </summary>
    std::expected<void, std::string> PutInto(const std::filesystem::path& path, const std::filesystem::path& home,
                                             const std::filesystem::path& onItsDisk);

    /// <summary>Has <see cref="Put"/> use such a Trash in <paramref name="home"/>, a test's own; the system's again with none.</summary>
    void SetForTests(const std::filesystem::path& home);
}
