#include "stdafx.h"
#include "MapCommand.h"
#include "MapCommandParts.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorMessage.h"
#include "EditorObject.h"
#include "ObjectLibrary.h"
#include "main/MCTrialReport.h"
#include "platform/MCWindows1252.h"

#include <charconv>
#include <format>
#include <ostream>

namespace
{
    constexpr std::string_view USAGE =
        "--map <what> <NAME> [options] [--data <game folder>] [--json]\n"
        "\n"
        "  check NAME       what's wrong with the map and its mission's text, by its lines\n"
        "  build NAME       check, then write every file the game needs, as the editor's save\n"
        "  show NAME        what's on it; [--at c,r --size n] an area, with its ground;\n"
        "                   [--types] what can be painted, laid and placed on it\n"
        "  picture NAME     a picture from straight above; [--at c,r --size n] an area;\n"
        "                   [--out file.png], or NAME.png in this folder\n"
        "  play NAME        the game plays the built map by itself, with no window, and what\n"
        "                   happened is told; [--minutes n] of play, 5 without it\n"
        "                   [--attack] a single-player mission's force goes for the enemy\n"
        "  new NAME         a new map, with an empty mission's text: --size 120, 180 or 240\n"
        "                   --ground grass, dirt, sand or ash (sand and ash are Cermak's)\n"
        "                   --water n --forest n --hills n (percent of the map) --seed n\n"
        "                   [--solo] a single-player mission's\n"
        "                   --from MAP: a copy of that map and its mission instead\n"
        "  read NAME        the mission's text of a finished map of your own that has none\n"
        "  edit NAME <file> changes from a list, or - for the standard input: all or none\n"
        "  campaign NAME    checks NAME.campaign.json, which puts your single-player missions\n"
        "                   in order: --check, or --build to build those that need it first\n"
        "  pack NAME        the built map or the campaign as one file to send, NAME.mcgmap in\n"
        "                   this folder:\n"
        "                   --author \"a name\" the first time; [--version 1.2] or the next one;\n"
        "                   [--out file.mcgmap]\n"
        "  add <file>       puts a map someone sent (.mcgmap, .dpk, or its unpacked folder) in\n"
        "                   the game's Maps folder, where the game finds it at its next start\n"
        "  remove NAME      takes an added map out again, whole\n"
        "  list             the added maps, and why the game leaves one out\n"
        "\n"
        "NAME is a map's files' name; one of the game's goes by what CHOOSE MAP calls it too.\n"
        "Places are map cells, column then row, 3 to a tile. --at is the middle of an area,\n"
        "--size its side in cells.\n"
        "The exit code is 0 when it's done, 1 when the map has mistakes that stop a save, and\n"
        "2 when it couldn't run.\n";

    /// <summary>The size of the area --at shows without --size, and the smallest there is.</summary>
    constexpr int32_t AREA_SIZE = 60;
    constexpr int32_t SMALLEST_AREA = 3;
    constexpr int32_t SEED_MOST = 1'000'000;
    constexpr int32_t SECONDS_PER_MINUTE = 60;
    constexpr size_t DROPPED_LINE_ENDS = 1;
    /// <summary>What names the game's folder, before a verb is looked for.</summary>
    constexpr std::array<std::string_view, 2> FOLDER_OPTIONS = {"--data", "-d"};
    constexpr std::string_view OPTION_START = "--";

    const CommandSet& mapCommands()
    {
        static const CommandSet ALL = {
            .option = MAP_COMMAND_OPTION,
            .thing = "map",
            .usage = USAGE,
            .verbs = {
                {.name = "check", .run = checkCommand, .options = {}},
                {.name = "build", .run = buildCommand, .options = {}},
                {.name = "show", .run = showCommand, .options = {"--at", "--size", "--types"}},
                {.name = "picture", .run = pictureCommand, .options = {"--at", "--size", "--out"}},
                {.name = "new",
                 .run = newCommand,
                 .options = {"--size", "--ground", "--water", "--forest", "--hills", "--seed", "--solo", "--from"}},
                {.name = "read", .run = readCommand, .options = {}},
                {.name = "play", .run = playCommand, .options = {"--minutes", "--attack", "--solo"}},
                {.name = "edit", .run = editCommand, .options = {}, .takesList = true},
                {.name = "campaign",
                 .run = campaignCommand,
                 .options = {"--check", "--build"},
                 .takes = "the name of a campaign's text, without .campaign.json"},
                {.name = "pack", .run = packCommand, .options = {"--author", "--version", "--out"}},
                {.name = "add", .run = addCommand, .options = {}, .takes = "a map's package: a .mcgmap or .dpk file"},
                {.name = "remove", .run = removeCommand, .options = {}},
                {.name = "list", .run = listCommand, .options = {}, .takes = ""}}};
        return ALL;
    }

#ifdef MC_EDITOR_PORTABLE
    /// <summary>Whether <paramref name="text"/> is UTF-8 throughout.</summary>
    bool isUtf8(std::string_view text)
    {
        constexpr uint8_t FIRST_FOLLOWING = 0x80;
        constexpr uint8_t FOLLOWING_MASK = 0xc0;
        // What a letter's first byte may be, for 2, 3 and 4 bytes.
        constexpr std::array<std::pair<uint8_t, uint8_t>, 3> FIRSTS = {{{0xc2, 0xdf}, {0xe0, 0xef}, {0xf0, 0xf4}}};
        const auto byteAt = [text](size_t place) { return static_cast<uint8_t>(text[place]); };

        for (size_t i = 0; i < text.size(); i++)
        {
            if (byteAt(i) < FIRST_FOLLOWING)
            {
                continue;
            }

            const auto first = std::ranges::find_if(FIRSTS, [&](const std::pair<uint8_t, uint8_t>& range)
                                                    { return byteAt(i) >= range.first && byteAt(i) <= range.second; });

            if (first == FIRSTS.end())
            {
                return false;
            }

            for (auto following = first - FIRSTS.begin() + 1; following > 0; following--)
            {
                if (++i == text.size() || (byteAt(i) & FOLLOWING_MASK) != FIRST_FOLLOWING)
                {
                    return false;
                }
            }
        }

        return true;
    }
#endif

    std::filesystem::path& playerFolder()
    {
        static std::filesystem::path folder;
        return folder;
    }

    /// <summary>Whether the option at <paramref name="place"/> has a value after it, which another option isn't.</summary>
    template <typename Word> bool hasValue(std::span<const Word> words, size_t place)
    {
        return place + 1 < words.size() && !words[place + 1].starts_with(OPTION_START);
    }

    CommandResult<int32_t> numberOf(std::string_view text, std::string_view option, int32_t least, int32_t most)
    {
        int32_t number = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);

        if (error != std::errc() || end != text.data() + text.size() || number < least || number > most)
        {
            return std::unexpected(
                std::format("{} must be a whole number from {} to {}, not \"{}\".", option, least, most, text));
        }

        return number;
    }

    CommandResult<MCMapCell> cellOf(std::string_view text)
    {
        const size_t comma = text.find(',');
        const int32_t most = MCMissionLimit::Cells - 1;

        if (comma == std::string_view::npos)
        {
            return std::unexpected(
                std::format("--at must be a column and a row with a comma between, as 120,88, not \"{}\".", text));
        }

        const CommandResult<int32_t> col = numberOf(text.substr(0, comma), "--at's column", 0, most);
        const CommandResult<int32_t> row = numberOf(text.substr(comma + 1), "--at's row", 0, most);

        if (!col || !row)
        {
            return std::unexpected(col ? row.error() : col.error());
        }

        return MCMapCell{.Col = *col, .Row = *row};
    }

    /// <summary>An option with a value put in its place among <paramref name="options"/>.</summary>
    CommandResult<void> setOption(CommandOptions& options, const std::string& option, const std::string& value)
    {
        const auto setNumber = [&](int32_t& number, int32_t least, int32_t most) -> CommandResult<void>
        {
            const CommandResult<int32_t> read = numberOf(value, option, least, most);
            number = read.value_or(number);
            return read ? CommandResult<void>() : std::unexpected(read.error());
        };

        if (option == "--at")
        {
            const CommandResult<MCMapCell> at = cellOf(value);

            if (!at)
            {
                return std::unexpected(at.error());
            }

            options.at = *at;
            return {};
        }

        if (option == "--size")
        {
            return setNumber(options.size.emplace(), SMALLEST_AREA, MCMissionLimit::Cells);
        }

        if (option == "--water")
        {
            return setNumber(options.water, 0, PERCENT_MOST);
        }

        if (option == "--forest")
        {
            return setNumber(options.forest, 0, PERCENT_MOST);
        }

        if (option == "--hills")
        {
            return setNumber(options.hills, 0, PERCENT_MOST);
        }

        if (option == "--minutes")
        {
            return setNumber(options.minutes, 1, MCTrialAsked::MostSeconds / SECONDS_PER_MINUTE);
        }

        if (option == "--seed")
        {
            return setNumber(options.seed, 1, SEED_MOST);
        }

        static const std::map<std::string_view, std::string CommandOptions::*> TEXTS = {
            {"--out", &CommandOptions::out},
            {"--from", &CommandOptions::from},
            {"--ground", &CommandOptions::ground},
            {"--author", &CommandOptions::author},
            {"--version", &CommandOptions::version}};
        options.*TEXTS.at(option) = value;
        return {};
    }

    /// <summary>The command line's words read, or what's wrong with them.</summary>
    CommandResult<CommandOptions> readArguments(std::span<const std::string> arguments, const CommandVerb& verb)
    {
        CommandOptions options{.verb = std::string(verb.name)};
        std::vector<std::string> words;

        for (size_t i = 1; i < arguments.size(); i++)
        {
            const std::string& word = arguments[i];

            // One with a folder after it has been taken (mapCommandLineOf).
            if (std::ranges::contains(FOLDER_OPTIONS, word))
            {
                return std::unexpected(std::format("{} needs a value after it.", word));
            }

            if (!word.starts_with(OPTION_START))
            {
                words.push_back(word);
            }
            else if (word == "--json")
            {
                options.json = true;
            }
            else if (!std::ranges::contains(verb.options, word))
            {
                return std::unexpected(
                    std::format("{} has no option {}{}", verb.name, word,
                                didYouMean(word, std::vector<std::string>(verb.options.begin(), verb.options.end()))));
            }
            else if (word == "--solo")
            {
                options.solo = true;
            }
            else if (word == "--types")
            {
                options.types = true;
            }
            else if (word == "--attack")
            {
                options.attack = true;
            }
            else if (word == "--build")
            {
                options.build = true;
            }
            else if (word == "--check")
            {
                // What campaign does in any case.
                continue;
            }
            else if (!hasValue(arguments, i))
            {
                return std::unexpected(std::format("{} needs a value after it.", word));
            }
            else if (const CommandResult<void> set = setOption(options, word, arguments[++i]); !set)
            {
                return std::unexpected(set.error());
            }
        }

        const size_t wanted = verb.words();

        if (words.size() < wanted)
        {
            return std::unexpected(words.empty() ? std::format("{} needs {}.", verb.name, verb.takes)
                                                 : std::format("{} needs a list of changes: a file, or - for the "
                                                               "standard input.",
                                                               verb.name));
        }

        if (words.size() - wanted > verb.mayTake)
        {
            return std::unexpected(std::format("{} doesn't take \"{}\"{}", verb.name, words[wanted + verb.mayTake],
                                               wanted == 0 ? "." : " as well. A name with a space goes in quotes."));
        }

        options.name = verb.takes.empty() ? "" : words[0];
        options.list = verb.takesList ? words[1] : "";
        options.more.assign(words.begin() + static_cast<std::ptrdiff_t>(wanted), words.end());
        return options;
    }
}

CommandReport runCommandSet(const CommandSet& commands, std::span<const std::string> arguments)
{
    const std::string first = arguments.empty() ? "" : arguments[0];
    const auto verb = std::ranges::find(commands.verbs, first, &CommandVerb::name);

    if (verb == commands.verbs.end())
    {
        std::vector<std::string> names;
        std::ranges::transform(commands.verbs, std::back_inserter(names),
                               [](const CommandVerb& known) { return std::string(known.name); });
        CommandReport report = CommandReport::notRun(
            first.empty() || first.starts_with(OPTION_START)
                ? std::format("Say what to do with the {}.", commands.thing)
                : std::format("\"{}\" isn't something {} does{}", first, commands.option, didYouMean(first, names)));
        report.text += "\n";
        report.text += commands.usage;
        return report;
    }

    std::error_code error;
    const std::filesystem::path startFolder = std::filesystem::current_path(error);
    CommandResult<CommandOptions> options = readArguments(arguments, *verb);

    if (!options)
    {
        return CommandReport::notRun(options.error());
    }

    options->startFolder = startFolder;
    static_cast<void>(takeSaid());

    try
    {
        CommandReport report = verb->run(*options);
        // What the verb hasn't passed on itself.
        addSaid(report, takeSaid());
        return report;
    }
    catch (CException* exception)
    {
        constexpr UINT MESSAGE_SIZE = 0x200;
        char message[MESSAGE_SIZE] = {};
        exception->GetErrorMessage(message, MESSAGE_SIZE);
        exception->Delete();
        return CommandReport::notRun(std::format("The editor stopped: {}", utf8(message)));
    }
    catch (const std::exception& exception)
    {
        return CommandReport::notRun(std::format("The editor stopped: {}", exception.what()));
    }
}

CommandReport CommandReport::notRun(const std::string& why)
{
    CommandReport report{.end = CommandEnd::NotRun, .text = why + "\n"};
    report.json["error"] = why;
    return report;
}

std::string_view mapCommandUsage()
{
    return USAGE;
}

bool isEditorCommand(std::span<const std::string_view> words)
{
    return std::ranges::contains(words, MAP_COMMAND_OPTION) || std::ranges::contains(words, MOD_COMMAND_OPTION);
}

MapCommandLine mapCommandLineOf(std::span<const std::string_view> words)
{
    MapCommandLine line;
    const bool isMod = std::ranges::contains(words, MOD_COMMAND_OPTION);

    for (size_t i = 0; i < words.size(); i++)
    {
        if (std::ranges::contains(FOLDER_OPTIONS, words[i]) && hasValue(words, i))
        {
            const std::string_view folder = words[++i];
            line.folder = std::u8string(folder.begin(), folder.end());
        }
        else if (words[i] != MAP_COMMAND_OPTION || isMod)
        {
            // --mod stays: it tells the commands apart. With both, --map is an option neither knows.
            line.arguments.emplace_back(words[i]);
        }
    }

    return line;
}

void setMapCommandFolder(const std::filesystem::path& folder)
{
    // The editor makes the game's folder the current one: a folder named from here is the same one then.
    std::error_code error;
    const std::filesystem::path whole = std::filesystem::absolute(folder, error);
    SetEditorDataPath((error ? folder : whole).string().c_str());
}

void setMapCommandPlayer(const std::filesystem::path& folder)
{
    playerFolder() = folder;
}

const std::filesystem::path& commandPlayerFolder()
{
    return playerFolder();
}

int runMapCommand(std::span<const std::string> arguments, std::ostream& out)
{
    const bool json = std::ranges::contains(arguments, "--json");
    std::vector<std::string> words(arguments.begin(), arguments.end());
    const bool isMod = std::erase(words, MOD_COMMAND_OPTION) != 0;
    const CommandReport report = runCommandSet(isMod ? modCommands() : mapCommands(), words);

    if (json)
    {
        constexpr int INDENT = 1;
        // A name or a message that isn't UTF-8 after all is shown with its odd bytes marked, not thrown over.
        out << report.json.dump(INDENT, ' ', false, MCOrderedJson::error_handler_t::replace) << '\n';
    }
    else
    {
        out << report.text;
    }

    out.flush();
    return static_cast<int>(report.end);
}

std::vector<SaidMessage> takeSaid()
{
    std::vector<SaidMessage> said;

    for (const EditorMessage& message : takeEditorMessages())
    {
        const UINT buttons = message.style & MB_TYPEMASK;
        const bool asks = buttons == MB_YESNO || buttons == MB_YESNOCANCEL;
        std::string text = utf8(message.text);
        std::erase(text, '\r');

        while (text.ends_with('\n'))
        {
            text.resize(text.size() - DROPPED_LINE_ENDS);
        }

        said.push_back({.text = std::move(text), .answer = asks ? "Yes" : ""});
    }

    return said;
}

void addSaid(CommandReport& report, const std::vector<SaidMessage>& said)
{
    for (const SaidMessage& message : said)
    {
        MCOrderedJson json = {{"text", message.text}};
        report.text += std::format("The editor said: {}\n", message.text);

        if (!message.answer.empty())
        {
            json["answered"] = message.answer;
            report.text += std::format("  (answered {})\n", message.answer);
        }

        report.json["messages"].push_back(std::move(json));
    }
}

CommandResult<CellArea> areaOf(const EditorMap& map, const CommandOptions& options)
{
    const int32_t cols = map.maxRow * MAP_CELLS_PER_TILE;
    const int32_t rows = map.maxCol * MAP_CELLS_PER_TILE;

    if (!options.at.has_value())
    {
        return options.size.has_value() ? CommandResult<CellArea>(std::unexpected("--size needs --at with it."))
                                        : CellArea{.right = cols - 1, .bottom = rows - 1};
    }

    const auto [col, row] = *options.at;

    if (!map.isCellInGrid(col, row))
    {
        return std::unexpected(
            std::format("{} isn't on the map: it goes to {}.", cellText(col, row), cellText(cols - 1, rows - 1)));
    }

    const int32_t size = options.size.value_or(AREA_SIZE);
    const int32_t left = (std::max)(0, col - size / 2);
    const int32_t top = (std::max)(0, row - size / 2);
    return CellArea{.left = left,
                    .top = top,
                    .right = (std::min)(cols - 1, col - size / 2 + size - 1),
                    .bottom = (std::min)(rows - 1, row - size / 2 + size - 1)};
}

std::string utf8(const char* text)
{
#ifdef MC_EDITOR_PORTABLE

    // A message may name a file, and here a folder's name is UTF-8 as it is.
    if (isUtf8(text))
    {
        return text;
    }
#endif
    return MCWindows1252::Utf8Of(text);
}

std::filesystem::path pathFrom(const CommandOptions& options, const std::string& file)
{
    return (options.startFolder / std::filesystem::path(std::u8string(file.begin(), file.end()))).lexically_normal();
}

std::string pathText(const std::filesystem::path& path)
{
    const std::u8string text = path.generic_u8string();
    return {text.begin(), text.end()};
}

std::string sizeText(uintmax_t bytes)
{
    constexpr uintmax_t KILOBYTE = 1024;
    return std::format("{} KB", (bytes + KILOBYTE - 1) / KILOBYTE);
}

std::string cellText(int32_t col, int32_t row)
{
    return std::format("[{}, {}]", col, row);
}

MCOrderedJson cellJson(int32_t col, int32_t row)
{
    return MCOrderedJson::array({col, row});
}

std::string counted(size_t count, std::string_view one, std::string_view many)
{
    return std::format("{} {}", count, count == 1 ? one : many);
}

std::string_view sideName(const EditorMap& map, int32_t side)
{
    const auto place = static_cast<size_t>(side);

    if (map.isMatchMap())
    {
        return place < MCMissionWords::MatchSides.size() ? MCMissionWords::MatchSides[place] : "neutral";
    }

    return place < MCMissionWords::SoloSides.size() ? MCMissionWords::SoloSides[place] : "neutral";
}

std::string teamName(const EditorMap& map, size_t team)
{
    return map.isMatchMap() ? std::string(MCMissionWords::Teams[team]) : std::string("player");
}

std::string didYouMean(std::string_view typed, const std::vector<std::string>& words)
{
    const std::optional<std::string_view> nearest =
        MCNearestWord(typed, std::vector<std::string_view>(words.begin(), words.end()));
    return nearest.has_value() ? std::format("; did you mean {}?", *nearest) : ".";
}

bool isSameName(std::string_view a, std::string_view b)
{
    const auto lower = [](char letter) { return std::tolower(static_cast<unsigned char>(letter)); };
    return std::ranges::equal(a, b, {}, lower, lower);
}

std::string trimmedName(const char* name)
{
    std::string text = utf8(name);
    text.erase(text.find_last_not_of(' ') + 1);
    return text;
}

std::string typeName(uint32_t id)
{
    return trimmedName(objectTypeName(id));
}

bool isSingleTree(const EditorObject& object)
{
    return objectIdClass(object.id) == OBJECT_CLASS_SPRAY_CAN;
}
