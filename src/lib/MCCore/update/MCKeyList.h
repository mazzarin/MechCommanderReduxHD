#pragma once

// Standard headers and update/MCSignedFile.h only: the shared installer (apps/MCInstaller) reads the key list too, and
// is built with none of the content's code.
#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "update/MCSignedFile.h"

/// <summary>
/// Port-only: the key list (SPEC-install-and-updates.md's Signing keys), signed by the root key, whose public half every
/// build carries: what the game (update/MCReleaseFile) and the shared installer (update/MCCurrentSetup) both read to know
/// whose signature to take.
/// </summary>
namespace MCReleaseFile
{
    /// <summary>The most release keys a list may name, and so the most signatures a Mac's archive may carry.</summary>
    constexpr size_t MaxReleaseKeys = 8;

    /// <summary>The key list.</summary>
    struct MCKeyList
    {
        uint64_t Format = 0;
        uint64_t Issue = 0;
        /// <summary>The release keys in force: <c>release.json</c> must be signed by one.</summary>
        std::vector<MCSignedFile::MCPublicKey> ReleaseKeys;
        /// <summary>The lowest release number taken, whatever <c>release.json</c> says.</summary>
        uint64_t LowestRelease = 0;
        /// <summary>
        /// Its epoch (0 without one), which only rises: a list of a later epoch than the copy read before starts
        /// <c>release.json</c>'s issues again, and its releases come after any of an earlier epoch, whatever their
        /// numbers (<see cref="MCOrder"/>).
        /// </summary>
        uint64_t Epoch = 0;
    };

    /// <summary>The key list's payload.</summary>
    std::expected<MCKeyList, std::string> ReadKeyList(std::string_view payload);

    /// <summary>The payload as the release script writes it (the tests make files with it).</summary>
    std::string KeyListPayload(const MCKeyList& keys);
}
