#pragma once

#include "MapPack.h"
#include "window/WindowBox.h"
#include "window/WindowDocument.h"

#include <functional>
#include <memory>

// Port-only (Redux HD): Write Distribution File's boxes on the systems without MFC, for a map and for a campaign: who made
// it, its version and the kind of file (DistributionBox), then the system's own box for where it goes (SavePanel). Windows'
// one box has both.

/// <summary>What the system's box to save a file is asked with.</summary>
struct SaveAsked
{
    /// <summary>The name proposed, in a folder or without.</summary>
    std::filesystem::path file;
    /// <summary>What the kind of file is called, and the end of its name after the dot.</summary>
    std::string kind;
    std::string extension;
};

/// <summary>The system's box to save a file, over the window, which takes nothing else until it's answered.</summary>
class SavePanel final : public WindowBox
{
public:
    /// <summary>One over <paramref name="window"/>, which outlives it.</summary>
    SavePanel(SDL_Window& window, SaveAsked asked);

    const char* file() const override { return "wait.rml"; }
    void opened(Rml::ElementDocument& document) override;
    void act([[maybe_unused]] const UiAct& act) override {}
    /// <summary>The keys are the system's box's.</summary>
    void accept() override {}
    void update() override;
    /// <summary>The file chosen, once accepted.</summary>
    const std::filesystem::path& chosen() const { return _chosen; }

private:
    struct Answer;

    static void SDLCALL answered(void* answer, const char* const* files, int filter);

    SDL_Window& _window;
    /// <summary>Shared with the system's box, which may answer after this is gone.</summary>
    std::shared_ptr<Answer> _answer;
    std::filesystem::path _chosen;
};

/// <summary>What a distribution file says, and its kind; it's written before the box closes.</summary>
class DistributionBox final : public WindowBox
{
public:
    /// <summary>Asks for a file in the system's box; none when that's cancelled.</summary>
    using AskFile = std::function<std::optional<std::filesystem::path>(const SaveAsked& asked)>;
    /// <summary>Writes the file, or gives why it couldn't be: empty when the map maker gave it up.</summary>
    using Write =
        std::function<std::expected<void, CString>(const std::filesystem::path& file, const MapPackAsked& asked)>;

    /// <summary>
    /// One for the map or the campaign with the files' name <paramref name="name"/>, written by <paramref name="write"/>,
    /// that proposes <paramref name="folder"/>; empty for the system's own. Only a map
    /// <paramref name="canBeDpk"/>.
    /// </summary>
    DistributionBox(CString name, std::filesystem::path folder, AskFile askFile, Write write, bool canBeDpk);

    const char* file() const override { return "distribution.rml"; }
    void opened(Rml::ElementDocument& document) override;
    void act(const UiAct& act) override;
    /// <summary>Asks where the file goes and writes it. When it can't be, the box is there again.</summary>
    void accept() override;
    /// <summary>The file written, once accepted.</summary>
    const std::filesystem::path& written() const { return _written; }

private:
    CString _name;
    std::filesystem::path _folder;
    AskFile _askFile;
    Write _write;
    bool _canBeDpk;
    MapPackAsked _asked;
    bool _isDpk = false;
    std::filesystem::path _written;
};

/// <summary>
/// Writes mission <paramref name="name"/> of <paramref name="document"/>, which a save wrote, to the distribution file
/// <paramref name="file"/>: Redux HD's own, or the original's by its name.
/// </summary>
/// <returns>Why it couldn't be written.</returns>
std::expected<void, CString> writeMapDistribution(WindowDocument& document, const CString& name,
                                                  const std::filesystem::path& file, const MapPackAsked& asked);
