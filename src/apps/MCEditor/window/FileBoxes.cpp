#include "stdafx.h"
#include "window/FileBoxes.h"
#include "DistributionWrite.h"
#include "platform/MCWindows1252.h"

#include <RmlUi/Core/Elements/ElementFormControl.h>

#include <mutex>

namespace
{
    // The document's elements, whose acts have their names, and its list's values.
    constexpr char AUTHOR[] = "distribution-author";
    constexpr char VERSION[] = "distribution-version";
    constexpr char KIND[] = "distribution-kind";
    constexpr char KIND_FIELD[] = "distribution-kind-field";
    constexpr char DPK[] = "dpk";

    std::string utf8Of(const std::filesystem::path& path)
    {
        const std::u8string text = path.u8string();
        return {text.begin(), text.end()};
    }

    std::filesystem::path pathOf(const std::string& utf8)
    {
        return std::u8string(utf8.begin(), utf8.end());
    }

    CString editorText(const std::string& utf8)
    {
        return MCWindows1252::BytesOf(utf8).value_or(utf8).c_str();
    }
}

/// <summary>What the system's box is asked with, which it reads until it answers, and its answer.</summary>
struct SavePanel::Answer
{
    explicit Answer(SaveAsked asked)
        : asked(std::move(asked)), filter{.name = this->asked.kind.c_str(), .pattern = this->asked.extension.c_str()}
    {
    }

    const SaveAsked asked;
    const SDL_DialogFileFilter filter;

    // The answer may come on another thread.
    std::mutex mutex;
    bool isGiven = false;
    /// <summary>Empty when nothing was chosen; then the error says why, if it's not that it was cancelled.</summary>
    std::filesystem::path file;
    std::string error;
};

SavePanel::SavePanel(SDL_Window& window, SaveAsked asked)
    : _window(window), _answer(std::make_shared<Answer>(std::move(asked)))
{
}

void SavePanel::opened([[maybe_unused]] Rml::ElementDocument& document)
{
    auto shared = std::make_unique<std::shared_ptr<Answer>>(_answer);
    // Let go in answered().
    SDL_ShowSaveFileDialog(&SavePanel::answered, shared.release(), &_window, &_answer->filter, 1,
                           utf8Of(_answer->asked.file).c_str());
}

void SDLCALL SavePanel::answered(void* answer, const char* const* files, [[maybe_unused]] int filter)
{
    const std::unique_ptr<std::shared_ptr<Answer>> shared(static_cast<std::shared_ptr<Answer>*>(answer));
    {
        Answer& given = **shared;
        const std::scoped_lock lock(given.mutex);
        given.isGiven = true;
        given.error = files == nullptr ? SDL_GetError() : "";
        given.file = files != nullptr && *files != nullptr ? pathOf(*files) : std::filesystem::path();
    }

    // The window may be waiting for something to happen.
    SDL_Event event{};
    event.type = SDL_EVENT_USER;
    SDL_PushEvent(&event);
}

void SavePanel::update()
{
    const std::scoped_lock lock(_answer->mutex);

    if (!_answer->isGiven || isDone())
    {
        return;
    }

    if (!_answer->error.empty())
    {
        SDL_Log("The system's box to save a file didn't open: %s", _answer->error.c_str());
    }

    _chosen = _answer->file;
    end(!_chosen.empty());
}

DistributionBox::DistributionBox(CString name, std::filesystem::path folder, AskFile askFile, Write write,
                                 bool canBeDpk)
    : _name(std::move(name))
    , _folder(std::move(folder))
    , _askFile(std::move(askFile))
    , _write(std::move(write))
    , _canBeDpk(canBeDpk)
    , _asked(nextMapPack(_name))
{
}

void DistributionBox::opened(Rml::ElementDocument& document)
{
    document.GetElementById(AUTHOR)->SetAttribute("value", _asked.author);
    document.GetElementById(VERSION)->SetAttribute("value", _asked.version);
    document.GetElementById(KIND_FIELD)->SetClass("hidden", !_canBeDpk);
    giveKeysTo(*document.GetElementById(AUTHOR));
}

void DistributionBox::act(const UiAct& act)
{
    if (act.kind != Rml::EventId::Change)
    {
        return;
    }

    if (act.name == AUTHOR)
    {
        _asked.author = act.typed;
    }
    else if (act.name == VERSION)
    {
        _asked.version = act.typed;
    }
    else if (act.name == KIND)
    {
        _isDpk = act.typed == DPK;
    }
}

void DistributionBox::accept()
{
    const std::string extension = _isDpk ? DPK_EXTENSION : PACKAGE_EXTENSION;
    const std::optional<std::filesystem::path> file =
        _askFile({.file = _folder / pathOf(MCWindows1252::Utf8Of(static_cast<LPCTSTR>(_name)) + extension),
                  .kind = _isDpk ? DPK_KIND : PACKAGE_KIND,
                  .extension = extension.substr(1)});

    if (!file.has_value())
    {
        return;
    }

    if (const auto done = _write(*file, _asked); !done)
    {
        _folder = file->parent_path();

        if (!done.error().IsEmpty())
        {
            AfxMessageBox(done.error(), MB_OK | MB_ICONERROR);
        }

        return;
    }

    _written = *file;
    end(true);
}

std::expected<void, CString> writeMapDistribution(WindowDocument& document, const CString& name,
                                                  const std::filesystem::path& file, const MapPackAsked& asked)
{
    const CString path = utf8Of(file).c_str();
    // The save's pictures may still be being drawn.
    document.finishPictures();

    if (!isDpkPath(path))
    {
        const auto packed = packMap(*document.map, name, asked, file);
        return packed.has_value() ? std::expected<void, CString>() : std::unexpected(editorText(packed.error()));
    }

    if (const std::optional<CString> why = whyNotDpk(document, name, path); why.has_value())
    {
        return std::unexpected(*why);
    }

    return writeDpk(document, name, path) ? std::expected<void, CString>()
                                          : std::unexpected(distributionNotWritten(path));
}
