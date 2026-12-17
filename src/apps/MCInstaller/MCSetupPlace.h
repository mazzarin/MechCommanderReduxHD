#pragma once

#include "update/MCCurrentSetup.h"

#include <chrono>
#include <filesystem>
#include <memory>

struct MCHandleCloser
{
    void operator()(void* handle) const;
};

/// <summary>A handle of Windows', closed as it goes.</summary>
using MCOwnedHandle = std::unique_ptr<void, MCHandleCloser>;

/// <summary>A process started, until it ends.</summary>
class MCSetupProcess
{
public:
    explicit MCSetupProcess(void* handle) : _Handle(handle) {}

    /// <summary>Waits for it to end.</summary>
    /// <returns>Its exit code, or none when Windows can't tell.</returns>
    std::optional<uint32_t> Wait() const;

    /// <summary>
    /// Waits until a window of it shows, its own or one of a program it started (Inno's setups unpack themselves and
    /// run what they unpacked), it ends, or <paramref name="most"/> is over (a silent setup has no window).
    /// </summary>
    void WaitForWindow(std::chrono::milliseconds most) const;

private:
    MCOwnedHandle _Handle;
};

/// <summary>
/// Windows: where the shared installer downloads the setup (SPEC-install-and-updates.md's The shared installer): a new
/// folder in the player's temp folder, which only the player (as an administrator: only administrators), Windows and
/// administrators may change. Held, the setup is open here for others to read alone, so no program can write, move,
/// replace or delete it between its check and its run, nor while it runs. The folder goes with this.
/// </summary>
class MCSetupPlace final : public MCCurrentSetup::MCPlace
{
public:
    MCSetupPlace() = default;
    ~MCSetupPlace() override;
    MCSetupPlace(const MCSetupPlace&) = delete;
    MCSetupPlace& operator=(const MCSetupPlace&) = delete;

    std::expected<void, MCCurrentSetup::MCFailure> Start() override;
    std::expected<void, MCCurrentSetup::MCFailure> Write(std::span<const char> bytes) override;
    std::expected<MCCurrentSetup::MCHeld, MCCurrentSetup::MCFailure> Hold() override;

    /// <summary>
    /// Deletes the folders of runs that never got to (killed, or the PC turned off), a day old or more: a run still
    /// going holds its setup, so it can't be deleted from under it.
    /// </summary>
    static void ClearOld();

    /// <summary>
    /// Runs the setup held, which <paramref name="checked"/> says is the one released, with <paramref name="arguments"/>
    /// after its name exactly as they are (MCCurrentSetup::Arguments), and in the installer's own working folder, which
    /// the files they name may be in (<c>/LOG=setup.log</c>). One that asks for an administrator is started
    /// through Windows' own question.
    /// </summary>
    std::expected<MCSetupProcess, MCCurrentSetup::MCFailure> Run(const MCCurrentSetup::MCChecked& checked,
                                                                 const std::wstring& arguments);

    /// <summary>
    /// Opens <paramref name="file"/> so others may read and run it, never write, move or delete it. One a scanner has to
    /// itself, as it may a moment after the file was written, is waited for.
    /// </summary>
    /// <returns>The file, or Windows' error.</returns>
    static std::expected<MCOwnedHandle, uint32_t> OpenHeld(const std::filesystem::path& file);

    /// <summary>The setup's file (empty before the first download), for the tests.</summary>
    const std::filesystem::path& File() const { return _File; }

    /// <summary>Closes the file, deletes it and its folder; what a scanner still holds is tried again a while.</summary>
    void Clear();

private:
    std::filesystem::path _Folder;
    std::filesystem::path _File;
    /// <summary>The file while it's written, then while it's held.</summary>
    MCOwnedHandle _Handle;
    bool _Held = false;
};
