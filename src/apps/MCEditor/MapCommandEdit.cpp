#include "stdafx.h"
#include "EditorMap.h"
#include "MapCommandParts.h"
#include "MapEditor.h"

#include <format>
#include <fstream>
#include <iostream>

// The map command's edit: a list of changes, all of them made or none.

namespace
{
    /// <summary>What <paramref name="in"/> holds, up to a byte more than a list may be: enough to refuse it.</summary>
    std::string readList(std::istream& in)
    {
        std::string text(EDIT_LIST_MOST + 1, '\0');
        in.read(text.data(), static_cast<std::streamsize>(text.size()));
        text.resize(static_cast<size_t>(in.gcount()));
        return text;
    }

    /// <summary>The list's text, from its file or the standard input.</summary>
    CommandResult<std::string> listText(const CommandOptions& options)
    {
        if (options.list == "-")
        {
            return readList(std::cin);
        }

        const std::filesystem::path path =
            options.startFolder / std::filesystem::path(std::u8string(options.list.begin(), options.list.end()));
        std::ifstream file(path, std::ios::binary);
        std::string text = readList(file);

        if (!file.is_open() || file.bad())
        {
            return std::unexpected(std::format("{} couldn't be read.", options.list));
        }

        return text;
    }

    CommandReport mistakesIn(const std::string& list, const std::vector<MCTextMistake>& mistakes)
    {
        const std::string name = list == "-" ? "The list" : list;
        CommandReport report = CommandReport::notRun(
            std::format("{} has {}. Nothing was changed.", name, counted(mistakes.size(), "mistake", "mistakes")));

        for (const MCTextMistake& mistake : mistakes)
        {
            report.text += std::format("  line {}: {}\n", mistake.At.Line, mistake.What);
            report.json["mistakes"].push_back(
                {{"line", mistake.At.Line}, {"column", mistake.At.Column}, {"what", mistake.What}});
        }

        return report;
    }
}

CommandReport editCommand(const CommandOptions& options)
{
    const CommandResult<std::string> text = listText(options);

    if (!text)
    {
        return CommandReport::notRun(text.error());
    }

    const CommandResult<std::unique_ptr<CommandMap>> opened =
        openCommandMap(options.name, /*solo=*/false, /*toWrite=*/true);

    if (!opened)
    {
        return CommandReport::notRun(opened.error());
    }

    CommandMap& open = **opened;

    if (!open.own)
    {
        return CommandReport::notRun(whyMapStays(open));
    }

    if (const std::optional<std::string> why = whyObjectsLost(open); why.has_value())
    {
        return CommandReport::notRun(*why);
    }

    const EditPalette palette;
    const MapEditList list = readEditList(*text, palette.words(), open.map().maxRow * MAP_CELLS_PER_TILE);

    if (!list.mistakes.empty())
    {
        return mistakesIn(options.list, list.mistakes);
    }

    if (list.edits.empty())
    {
        return CommandReport::notRun("The list has no changes in it.");
    }

    MapEditor editor(open, palette);
    CommandReport report;
    // What opening it said: each change's tool then starts with nothing said.
    const std::vector<SaidMessage> opening = takeSaid();
    addSaid(report, opening);
    report.json["map"] = open.name;

    for (size_t i = 0; i < list.edits.size(); i++)
    {
        const MapEdit& edit = list.edits[i];
        const CommandResult<std::string> done = editor.make(edit);

        if (!done)
        {
            static_cast<void>(takeSaid());
            CommandReport refused = CommandReport::notRun(
                std::format("Change {} (line {}, {}{}): {} Nothing was changed.", i + 1, edit.place.Line,
                            editWord(edit.kind), edit.what.empty() ? "" : " " + edit.what, done.error()));
            refused.json["change"] = i + 1;
            refused.json["line"] = edit.place.Line;
            addSaid(refused, opening);
            return refused;
        }

        report.json["changes"].push_back({{"line", edit.place.Line}, {"did", *done}});
        report.text += std::format("{}. {}: {}\n", i + 1, editWord(edit.kind), *done);
        addSaid(report, takeSaid());
    }

    report.text += "\n";
    // An unfinished mission, or one whose text has mistakes, stays as it is while its map changes under it.
    const bool unfinished = addProblems(report, open);
    const std::optional<std::string> stays = open.whyMissionStays();
    const bool withMission = open.hasMission() && !unfinished && !stays.has_value();
    const CommandResult<SavedFiles> written = saveCommandMap(open, withMission);

    if (!written)
    {
        return CommandReport::notRun(written.error());
    }

    addWritten(report, *written);

    if (stays.has_value())
    {
        report.json["notes"].push_back(*stays);
        report.text += *stays + " The mission stays as it was.\n";
    }
    else if (open.hasMission() && unfinished)
    {
        report.text += "The mission's own files wait for it to be finished: build writes them.\n";
    }

    return report;
}
