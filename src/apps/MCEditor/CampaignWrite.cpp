#include "stdafx.h"
#include "CampaignWrite.h"
#include "EditorFiles.h"
#include "EditorPath.h"
#include "EditorText.h"
#include "MapCommand.h"
#include "lib/MCJsonText.h"
#include "platform/MCGameCopy.h"
#include "platform/MCUtf8Path.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <system_error>
#include <thread>
#include <utility>

namespace
{
    std::filesystem::path& commandProgram()
    {
        static std::filesystem::path program;
        return program;
    }

    /// <summary>The most characters shown of a report that isn't the command's own document.</summary>
    constexpr size_t REPORT_SHOWN = 600;
    /// <summary>Between two looks at a step that's waited for.</summary>
    constexpr std::chrono::milliseconds LOOK_INTERVAL{50};

    std::filesystem::path newReportPath()
    {
        std::random_device random;
        return std::filesystem::temp_directory_path() / std::format("mc-campaign-{:08x}{:08x}.txt", random(), random());
    }

    std::string readReport(const std::filesystem::path& report)
    {
        std::ifstream file(report, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    /// <summary>What a message shows of <paramref name="report"/> (UTF-8), its last letter whole.</summary>
    std::string startOf(const std::string& report)
    {
        size_t end = (std::min)(report.size(), REPORT_SHOWN);

        while (end > 0 && end < report.size() && (static_cast<unsigned char>(report[end]) & 0xc0) == 0x80)
        {
            end--;
        }

        return report.substr(0, end);
    }

    /// <summary>What the command said, its one JSON document: null when it stopped before it could.</summary>
    MCOrderedJson saidIn(const std::string& text)
    {
        // A program may say something of its own before it.
        const size_t start = text.starts_with('{') ? 0 : text.find("\n{");
        return start == std::string::npos ? MCOrderedJson() : MCOrderedJson::parse(text.substr(start), nullptr, false);
    }

    std::string textIn(const MCOrderedJson& json, const char* key)
    {
        return json.is_object() && json.contains(key) && json[key].is_string() ? json[key].get<std::string>()
                                                                               : std::string();
    }
}

void setMapCommandProgram(const std::filesystem::path& program)
{
    commandProgram() = program;
}

CString campaignWrittenText(const std::filesystem::path& file)
{
    return shownText(
        std::format("The editor wrote {}.\n\nTo play the campaign, put this file in the folder Maps of the "
                    "game. Then start the game and click CAMPAIGNS.",
                    MCFileSystem::ToUtf8(file.filename())));
}

CampaignWrite::CampaignWrite(std::string name, std::vector<std::string> toBuild, MapPackAsked asked,
                             std::filesystem::path to, std::chrono::milliseconds cancelWait)
    : _name(std::move(name))
    , _toBuild(std::move(toBuild))
    , _asked(std::move(asked))
    , _to(std::move(to))
    , _report(newReportPath())
    , _cancelWait(cancelWait)
{
    start();
}

CampaignWrite::~CampaignWrite()
{
    cancel();

    while (_command != nullptr && _command->Running() && std::chrono::steady_clock::now() < *_stopsAt)
    {
        std::this_thread::sleep_for(LOOK_INTERVAL);
    }

    // One that hangs is stopped as it goes.
    _command.reset();
    // One that can't go is the system's temporary files' to clear.
    std::error_code error;
    std::filesystem::remove(_report, error);
}

void CampaignWrite::start()
{
    std::vector<std::string> words = {std::string(MAP_COMMAND_OPTION)};

    if (isPacking())
    {
        words.insert(words.end(), {"pack", _name, "--author", _asked.author, "--version", _asked.version, "--out",
                                   MCFileSystem::ToUtf8(_to)});
    }
    else
    {
        words.insert(words.end(), {"build", _toBuild[_step]});
    }

    words.insert(words.end(), {"--json", "--data", MCFileSystem::ToUtf8(filePath(EditorDataPath()))});
    auto command = MCGameCopy::Start(commandProgram(), words, _report);

    if (!command.has_value())
    {
        end("The editor cannot start its map command. Install Redux HD again.");
        return;
    }

    _command = std::move(*command);
}

void CampaignWrite::cancel()
{
    _stopsAt = _stopsAt.value_or(std::chrono::steady_clock::now() + _cancelWait);
}

void CampaignWrite::update()
{
    if (_isDone || _command == nullptr)
    {
        return;
    }

    if (_command->Running())
    {
        if (isCancelled() && std::chrono::steady_clock::now() >= *_stopsAt)
        {
            _command.reset();
            end({});
        }

        return;
    }

    _command.reset();
    finishStep();

    if (_isDone)
    {
        return;
    }

    if (isCancelled())
    {
        end({});
        return;
    }

    start();
}

void CampaignWrite::finishStep()
{
    const std::string report = readReport(_report);
    const MCOrderedJson said = saidIn(report);

    if (!said.is_object())
    {
        // What it printed says why: another program has the game's files, say.
        const std::string printed = startOf(report);
        end(std::format("Try again. The editor's map command stopped before it could {}.{}{}",
                        isPacking() ? std::string("write the file") : std::format("build \"{}\"", _toBuild[_step]),
                        printed.empty() ? "" : "\n\n", printed));
        return;
    }

    if (isPacking())
    {
        _isWritten = !textIn(said, "file").empty();
        std::string why = textIn(said, "error");

        // What the box hadn't seen: a mission saved by another program since.
        if (said.contains("mistakes"))
        {
            for (const MCOrderedJson& mistake : said["mistakes"])
            {
                why += (why.empty() ? "" : "\n") + textIn(mistake, "what");
            }
        }

        end(_isWritten ? std::string() : why.empty() ? "The file was not written." : why);
        return;
    }

    if (said.contains("wrote") && !said["wrote"].empty())
    {
        _step++;
        return;
    }

    // What kept it from being built, when it isn't its mistakes, is in the command's own words.
    const std::string why = textIn(said, "error");
    end(why.empty()
            ? std::format("Open \"{}\" and correct the mistakes that the Problems list shows. The editor cannot "
                          "build it.",
                          _toBuild[_step])
            : why);
}

void CampaignWrite::end(const std::string& why)
{
    _why = shownText(why);
    _isDone = true;
}

CString CampaignWrite::stepText() const
{
    return isPacking() ? shownText(std::format("Writing {}", MCFileSystem::ToUtf8(_to.filename())))
                       : shownText(std::format("Building {}, {} of {}", _toBuild[_step], _step + 1, _toBuild.size()));
}

double CampaignWrite::part() const
{
    return static_cast<double>(_step) / static_cast<double>(_toBuild.size() + 1);
}
