#pragma once

#include "update/MCCurrentSetup.h"

#include <chrono>
#include <filesystem>

/// <summary>
/// The Mac: where the shared installer downloads the package (SPEC-install-and-updates.md's The shared installer, the
/// Mac's): a new folder in the player's own temp folder, which only they may open. Held, the package is read-only, any
/// mark macOS put on it as a download is off (Installer would ask for Open Anyway again), and its size and hash are read
/// back from the disk. The player's own programs could still change it before Installer reads it; they could change the
/// game once it's installed as well, so nothing more holds it. The folder goes with this.
/// </summary>
class MCSetupPlaceMac final : public MCCurrentSetup::MCPlace
{
public:
    /// <param name="temp">The folder it makes its own in: the player's temp folder (<see cref="Temp"/>), a test's.</param>
    explicit MCSetupPlaceMac(std::filesystem::path temp = Temp());
    ~MCSetupPlaceMac() override;
    MCSetupPlaceMac(const MCSetupPlaceMac&) = delete;
    MCSetupPlaceMac& operator=(const MCSetupPlaceMac&) = delete;

    std::expected<void, MCCurrentSetup::MCFailure> Start() override;
    std::expected<void, MCCurrentSetup::MCFailure> Write(std::span<const char> bytes) override;
    std::expected<MCCurrentSetup::MCHeld, MCCurrentSetup::MCFailure> Hold() override;

    /// <summary>The package held, which <paramref name="checked"/> says is the release's: the file Installer opens.</summary>
    /// <returns>The file, or that it isn't one this place holds checked (nothing is opened).</returns>
    std::expected<std::filesystem::path, MCCurrentSetup::MCFailure> Ready(
        const MCCurrentSetup::MCChecked& checked) const;

    /// <summary>The package's file (empty before the first download), for the tests.</summary>
    const std::filesystem::path& File() const { return _File; }

    /// <summary>Deletes the package and its folder.</summary>
    void Clear();

    /// <summary>
    /// Marks its folder as in use now, so another run's <see cref="ClearOld"/> leaves it while Installer still has the
    /// package, however long that is.
    /// </summary>
    void KeepFresh() const;

    /// <summary>
    /// Deletes the folders in <paramref name="temp"/> that earlier runs left (killed, or Installer still open when the
    /// Mac was turned off), <paramref name="age"/> old or more: each named as it names them, the player's, holding the
    /// package at most. Nothing else, whatever its name.
    /// </summary>
    static void ClearOld(const std::filesystem::path& temp = Temp(), std::chrono::hours age = std::chrono::hours(24));

    /// <summary>The player's own temp folder, which macOS keeps for them alone; none (empty) if macOS gives none.</summary>
    static std::filesystem::path Temp();

    /// <summary>The start of the name of each folder it makes, for the tests.</summary>
    static constexpr std::string_view FolderPrefix = "MechCommander Redux HD installer.";

private:
    std::filesystem::path _Temp;
    std::filesystem::path _Folder;
    std::filesystem::path _File;
    /// <summary>The file while it's written.</summary>
    int _Descriptor = -1;
    bool _Held = false;
};
