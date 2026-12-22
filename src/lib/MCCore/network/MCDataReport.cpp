#include "stdafx.h"
#include "network/MCDataReport.h"

namespace
{
    /// <summary>An answer's first byte, then its layout's version: a later layout is read as none.</summary>
    constexpr uint8_t AnswerMark = 0xda;
    constexpr uint8_t AnswerLayout = 1;
    /// <summary>The answer's flags.</summary>
    constexpr uint8_t CopyFlag = 1;
    constexpr uint8_t MayReportFlag = 2;
    /// <summary>The longest path said.</summary>
    constexpr size_t LongestPath = 96;
    /// <summary>An answer's bytes before its files, and a file's before its path.</summary>
    constexpr size_t HeadBytes = 28;
    constexpr size_t FileBytes = 10;
    /// <summary>The folder every file of the hash is in.</summary>
    constexpr std::string_view DataFolder = "data\\";
    /// <summary>What a sayable path has besides ASCII letters and digits.</summary>
    constexpr std::string_view PathMarks = "\\ _.-()";
    /// <summary>A folder's parent, in a path.</summary>
    constexpr std::string_view ParentFolder = "..";
    /// <summary>What stands for a name a report doesn't give, and a map's own file, which the release has with the map.</summary>
    constexpr std::string_view AnyName = "*";
    constexpr std::string_view MapFileKind = ".fit";

    /// <summary>Whether <paramref name="file"/> isn't the release's own, as the game reading its copy or not tells.</summary>
    bool IsOther(const MCDataFileSaid& file, bool copy)
    {
        return file.From != MCDataFrom::Release && (copy || file.From != MCDataFrom::Stock);
    }

    template <typename Value> void Put(std::vector<uint8_t>& bytes, Value value)
    {
        for (size_t i = 0; i < sizeof(Value); i++)
        {
            bytes.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (CHAR_BIT * i)));
        }
    }

    /// <summary>Reads a message's bytes in order; once one is missing, nothing more.</summary>
    class MCAnswerReader
    {
    public:
        explicit MCAnswerReader(std::span<const uint8_t> bytes) : _Left(bytes) {}

        template <typename Value> Value Take()
        {
            uint64_t value = 0;
            const std::span<const uint8_t> bytes = TakeBytes(sizeof(Value));

            for (size_t i = 0; i < bytes.size(); i++)
            {
                value |= static_cast<uint64_t>(bytes[i]) << (CHAR_BIT * i);
            }

            return static_cast<Value>(value);
        }

        std::span<const uint8_t> TakeBytes(size_t count)
        {
            if (count > _Left.size())
            {
                _Whole = false;
                _Left = {};
                return {};
            }

            const std::span<const uint8_t> taken = _Left.first(count);
            _Left = _Left.subspan(count);
            return taken;
        }

        [[nodiscard]] bool Whole() const { return _Whole; }

    private:
        std::span<const uint8_t> _Left;
        bool _Whole = true;
    };

    /// <summary>The file at <paramref name="path"/> in <paramref name="files"/>, its case ignored.</summary>
    std::optional<MCDataFileSaid> FileAt(std::span<const MCDataFileSaid> files, std::string_view path)
    {
        const auto found =
            std::ranges::find_if(files, [path](const MCDataFileSaid& file) { return MCIEquals(file.Path, path); });
        return found != files.end() ? std::optional(*found) : std::nullopt;
    }
}

bool MCDataPathSayable(std::string_view path)
{
    const auto sayable = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               PathMarks.find(c) != std::string_view::npos;
    };

    return path.size() > DataFolder.size() && path.size() <= LongestPath &&
           MCIEquals(path.substr(0, DataFolder.size()), DataFolder) && std::ranges::all_of(path, sayable) &&
           !path.contains(ParentFolder);
}

std::string MCDataPathReported(std::string_view path, const std::function<bool(const std::string&)>& released)
{
    const size_t name = path.rfind('\\') + 1;
    const std::string_view folder = path.substr(0, name);
    const size_t kind = path.rfind('.');
    // Named after the map alone: a longer name ("m0101.mine.fit") has a player's own words in it.
    const bool mapsOwn = kind != std::string_view::npos && kind == path.find('.', name) &&
                         released(std::format("{}{}", path.substr(0, kind), MapFileKind));

    if (mapsOwn || released(std::string(path)))
    {
        return std::string(path);
    }

    return std::format("{}{}{}", folder, AnyName,
                       kind != std::string_view::npos && kind >= name ? path.substr(kind) : std::string_view());
}

MCDataAnswer MCDataAnswerOf(const MCDataSaid& data, bool mayReport)
{
    MCDataAnswer answer{.Release = data.Release,
                        .Copy = data.Copy,
                        .MayReport = mayReport,
                        .Shared = data.Shared,
                        .Mission = data.Mission};
    size_t bytes = HeadBytes;

    // The missing last: most are names in the scripts that no game has a file for.
    for (const bool missing : {false, true})
    {
        for (const MCDataFileSaid& file : data.Files)
        {
            if (!IsOther(file, data.Copy) || (file.From == MCDataFrom::Missing) != missing)
            {
                continue;
            }

            answer.Others++;

            if (MCDataPathSayable(file.Path) && bytes + FileBytes + file.Path.size() <= MCDataAnswerMostBytes)
            {
                bytes += FileBytes + file.Path.size();
                answer.Files.push_back(file);
            }
        }
    }

    return answer;
}

std::vector<uint8_t> MCDataAnswerBytes(const MCDataAnswer& answer)
{
    std::vector<uint8_t> bytes = {
        AnswerMark, AnswerLayout,
        static_cast<uint8_t>((answer.Copy ? CopyFlag : 0) | (answer.MayReport ? MayReportFlag : 0))};
    Put(bytes, answer.Release);
    Put(bytes, answer.Shared);
    Put(bytes, answer.Mission);
    Put(bytes, answer.Others);
    Put(bytes, static_cast<uint8_t>(answer.Files.size()));

    for (const MCDataFileSaid& file : answer.Files)
    {
        Put(bytes, static_cast<uint8_t>(file.From));
        Put(bytes, file.Length);
        Put(bytes, file.Hash);
        Put(bytes, static_cast<uint8_t>(file.Path.size()));
        bytes.insert(bytes.end(), file.Path.begin(), file.Path.end());
    }

    return bytes;
}

std::optional<MCDataAnswer> MCReadDataAnswer(std::span<const uint8_t> bytes)
{
    MCAnswerReader reader(bytes);

    if (reader.Take<uint8_t>() != AnswerMark || reader.Take<uint8_t>() != AnswerLayout)
    {
        return std::nullopt;
    }

    const auto flags = reader.Take<uint8_t>();
    MCDataAnswer answer{.Release = reader.Take<uint32_t>(),
                        .Copy = (flags & CopyFlag) != 0,
                        .MayReport = (flags & MayReportFlag) != 0,
                        .Shared = reader.Take<uint64_t>(),
                        .Mission = reader.Take<uint64_t>(),
                        .Others = reader.Take<uint32_t>()};
    const auto files = reader.Take<uint8_t>();

    if (files > answer.Others)
    {
        return std::nullopt;
    }

    for (uint8_t i = 0; i < files; i++)
    {
        const auto from = reader.Take<uint8_t>();
        MCDataFileSaid file{
            .From = static_cast<MCDataFrom>(from), .Length = reader.Take<uint32_t>(), .Hash = reader.Take<uint32_t>()};
        const std::span<const uint8_t> path = reader.TakeBytes(reader.Take<uint8_t>());
        file.Path.assign(path.begin(), path.end());

        if (!reader.Whole() || from > static_cast<uint8_t>(MCDataFrom::Missing))
        {
            return std::nullopt;
        }

        if (MCDataPathSayable(file.Path))
        {
            answer.Files.push_back(std::move(file));
        }
    }

    return reader.Whole() ? std::optional(std::move(answer)) : std::nullopt;
}

std::vector<MCDataDifference> MCDataDifferences(const MCDataSaid& ours, const MCDataAnswer& theirs)
{
    std::vector<MCDataDifference> differences;

    for (const MCDataFileSaid& file : theirs.Files)
    {
        std::optional<MCDataFileSaid> own = FileAt(ours.Files, file.Path);

        // (Missing there and not counted here: neither has it.)
        if (own.has_value() ? !own->SameContents(file) : file.From != MCDataFrom::Missing)
        {
            differences.push_back({.Path = file.Path, .Ours = std::move(own), .Theirs = file});
        }
    }

    // What this game has beside its copy, which the player's game would have said if it had it. (Without the copy, a
    // loose file may be the release's own, which the player's game reads from its copy. One missing here is most often
    // missing there too, which a game with the whole release doesn't say.)
    if (theirs.SaysAll() && ours.Copy)
    {
        for (MCDataDifference& other : MCDataOthers(ours))
        {
            if (other.Ours->From != MCDataFrom::Missing && !FileAt(theirs.Files, other.Path).has_value())
            {
                differences.push_back(std::move(other));
            }
        }
    }

    return differences;
}

std::vector<MCDataDifference> MCDataOthers(const MCDataSaid& ours)
{
    std::vector<MCDataDifference> others;

    for (const MCDataFileSaid& file : ours.Files)
    {
        if (IsOther(file, ours.Copy))
        {
            others.push_back({.Path = file.Path, .Ours = file});
        }
    }

    return others;
}
