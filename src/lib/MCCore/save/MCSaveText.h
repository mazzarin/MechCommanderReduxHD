#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-save.md, "The file"): the text a battle is saved as. Sections by
// name, a line for each value, every value by name; numbers in full, reals as their 32 bits in hex, enums by name.

#include "lib/MCFrameOfRef.h"
#include "lib/MCVector2D.h"
#include "lib/MCVector3D.h"

/// <summary>
/// Port-only (Redux HD): what kept a battle's save from being read back, by kind. The reports say it by its name
/// (<see cref="MCSaveFaultName"/>), with where it was (<see cref="MCSaveFailure"/>), and never a value from the save.
/// </summary>
enum class MCSaveFault : uint8_t
{
    /// <summary>The mission's units, as its load makes them, aren't the ones the save has (MCBattleSave::Read).</summary>
    OtherUnits,
    /// <summary>An [objects] line doesn't read as an object's type, part and place.</summary>
    ObjectLine,
    /// <summary>No object of the type an [objects] line gives can be made.</summary>
    NoObject,
    /// <summary>A value's line doesn't read as the value it is.</summary>
    Unread,
    /// <summary>A value read outside what its battle allows, or a list of another length (MCSaveArchive::Expect).</summary>
    DoesntFit,
    /// <summary>
    /// Two parts of the battle, each read, that don't agree (MCSaveArchive::Agrees, MCSaveCheck): a contact on a list
    /// that isn't its, a sensor not at its number. Named by where the check looks, which may be either part.
    /// </summary>
    DoesntAgree,
    /// <summary>A count past its most, or past the records the rest of the save has room for (MCSaveArchive::Count).</summary>
    TooMany,
    /// <summary>A script's variable of another type than the script has now (MCSaveScripts).</summary>
    OtherType,
    /// <summary>A script's variable of another size than the script has now.</summary>
    OtherSize,
    /// <summary>A script's timer that can't be put back on its event.</summary>
    Timer,
};

/// <summary>What the reports call <paramref name="fault"/>.</summary>
std::string_view MCSaveFaultName(MCSaveFault fault);

/// <summary>
/// What kept a battle's save from being read back: its kind, and where, in the save format's own names, held to a form
/// the reports may carry (<see cref="MCSaveReportSection"/>, <see cref="MCSaveReportField"/>); and the log's words.
/// </summary>
struct MCSaveFailure
{
    MCSaveFault Fault = MCSaveFault::Unread;
    /// <summary>The section ("pilot 3", "objects", an object's key "part:2a4").</summary>
    std::string Section;
    /// <summary>The field, after the records it's inside ("Drop.2.Pilot"; a script's variable by its name).</summary>
    std::string Field;
    /// <summary>The same for the log, which may quote the save: never sent.</summary>
    std::string Why;
};

/// <summary>
/// <paramref name="fault"/> at <paramref name="field"/> of <paramref name="section"/>, both held to the reports' form;
/// <paramref name="why"/> for the log.
/// </summary>
MCSaveFailure MCSaveFailureAt(MCSaveFault fault, std::string_view section, std::string_view field, std::string why);

/// <summary>
/// A section's name as the reports carry it: one of the sections the game writes ("battle", "pilot 3", "group 2.1"; a
/// script library's without its file's name), or an object's key ("part:2a4", "part:2a4:2", "made:12"); else "other".
/// A file can say anything; a report says only these.
/// </summary>
std::string MCSaveReportSection(std::string_view section);

/// <summary>
/// A field's name as the reports carry it: an object's key (an [objects] line's), or its parts between dots, each a name
/// (letters, digits and _, not first a digit; a script's variable's may end ":type") or a number, any other part "?",
/// and no longer than the reports take.
/// </summary>
std::string MCSaveReportField(std::string_view field);

/// <summary>
/// The version a save's header says made it, as the reports carry it: as a build shows its version ("0.9.2 (2950)",
/// or a release alone), else "other"; empty if it says none.
/// </summary>
std::string MCSaveReportVersion(std::string_view version);

/// <summary>
/// The commit a save's header says made it, as the reports carry it: 7 to 40 hex digits, else "other"; empty if none.
/// </summary>
std::string MCSaveReportCommit(std::string_view commit);

/// <summary>The battle as text while it is written.</summary>
class MCSaveWriter
{
public:
    /// <summary>Begins a section; the lines after it are its.</summary>
    void Section(std::string_view name);
    /// <summary>Adds a line to the section.</summary>
    void Line(std::string_view name, std::string_view value);
    const std::string& Text() const { return _Text; }
    std::string Take() { return std::move(_Text); }

private:
    std::string _Text;
};

/// <summary>A saved battle's text as it is read: its sections in order, each with its lines.</summary>
class MCSaveReader
{
public:
    /// <param name="text">The text, which must outlive the reader.</param>
    explicit MCSaveReader(std::string_view text);

    /// <summary>How many characters the save has.</summary>
    size_t Length() const { return _Length; }

    /// <summary>Goes to a section; its lines are the ones Find looks in.</summary>
    /// <returns>Whether the save has it.</returns>
    bool Section(std::string_view name);
    /// <summary>A section's lines, in order; none for a section the save doesn't have.</summary>
    std::vector<std::pair<std::string_view, std::string_view>> Lines(std::string_view name);
    /// <summary>A line's value in the section, or nothing when the save doesn't have it.</summary>
    std::optional<std::string_view> Find(std::string_view name);
    /// <summary>The lines nothing has read so far, as "section: name": what this build no longer knows.</summary>
    std::vector<std::string> Unread() const;

private:
    struct MCLine
    {
        std::string_view Name;
        std::string_view Value;
        bool Read = false;
    };

    struct MCSection
    {
        std::string_view Name;
        size_t First = 0;
        size_t End = 0;
    };

    size_t _Length = 0;
    std::vector<MCLine> _Lines;
    std::vector<MCSection> _Sections;
    std::unordered_map<std::string_view, size_t> _ByName;
    size_t _First = 0;
    size_t _End = 0;
    /// <summary>Where the next line is looked for first: a save is read in the order it was written.</summary>
    size_t _Next = 0;
};

/// <summary>
/// The values' text. Each Put adds a value's words, a space between two; each Take reads one back off the front of
/// <paramref name="text"/>, false when it isn't there or isn't one.
/// </summary>
namespace MCSaveText
{
    /// <summary>The next word, its space taken with it.</summary>
    std::string_view Word(std::string_view& text);

    void PutWord(std::string& text, std::string_view word);

    void Put(std::string& text, int64_t value);
    bool Take(std::string_view& text, int64_t& value);
    void Put(std::string& text, uint64_t value);
    bool Take(std::string_view& text, uint64_t& value);
    void Put(std::string& text, float value);
    bool Take(std::string_view& text, float& value);
    void Put(std::string& text, const MCVector2D& value);
    bool Take(std::string_view& text, MCVector2D& value);
    void Put(std::string& text, const MCVector3D& value);
    bool Take(std::string_view& text, MCVector3D& value);
    void Put(std::string& text, const MCFrameOfRef& value);
    bool Take(std::string_view& text, MCFrameOfRef& value);

    /// <summary>A name or a sentence as one word: spaces, line ends and percent signs as %xx, nothing as %.</summary>
    void Put(std::string& text, const std::string& value);
    bool Take(std::string_view& text, std::string& value);

    /// <summary>Bytes as one word of hex.</summary>
    std::string Hex(std::span<const uint8_t> bytes);
    bool TakeHex(std::string_view& text, std::span<uint8_t> bytes);
}

/// <summary>
/// An enum's values by the names the code gives them, as the compiler spells them (clang's and GCC's
/// __PRETTY_FUNCTION__, Visual C++'s __FUNCSIG__): a save keeps its meaning when a later build numbers them anew.
/// </summary>
/// <remarks>
/// The functions whose spelling is read return auto: GCC says what a name in a function's signature stands for after
/// its template arguments ("[with T = MCMoveState; std::string_view = std::basic_string_view<char>]"), so with the type
/// written every name came out empty, and a save held bare numbers no other build's names could be read by.
/// </remarks>
namespace MCEnumNames
{
    /// <summary>The numbers looked at: -1 and on.</summary>
    inline constexpr int FirstValue = -1;
    inline constexpr size_t ValueCount = 130;

    template <typename T, T Value> consteval auto Spelled()
    {
#if defined(_MSC_VER) && !defined(__clang__)
        constexpr std::string_view Whole = __FUNCSIG__;
        constexpr std::string_view After = ">(void)";
#else
        constexpr std::string_view Whole = __PRETTY_FUNCTION__;
        constexpr std::string_view After = "]";
#endif
        const std::string_view upToEnd = Whole.substr(0, Whole.rfind(After));
        size_t start = upToEnd.size();

        while (start > 0 && ((upToEnd[start - 1] >= '0' && upToEnd[start - 1] <= '9') ||
                             (upToEnd[start - 1] >= 'A' && upToEnd[start - 1] <= 'Z') ||
                             (upToEnd[start - 1] >= 'a' && upToEnd[start - 1] <= 'z') || upToEnd[start - 1] == '_'))
        {
            start--;
        }

        const std::string_view name = upToEnd.substr(start);

        // A number without a name is spelled as a cast, "(MCMoveState)5" or "(enum MCMoveState)0x5".
        if (name.empty() || (name.front() >= '0' && name.front() <= '9') || start == 0 || upToEnd[start - 1] != ':')
        {
            return std::string_view{};
        }

        return name;
    }

    template <typename T> consteval auto Names()
    {
        return []<size_t... Index>(std::index_sequence<Index...>)
        {
            return std::array<std::string_view, sizeof...(Index)>{
                Spelled<T, static_cast<T>(static_cast<int>(Index) + FirstValue)>()...};
        }(std::make_index_sequence<ValueCount>{});
    }

    /// <summary>An enum's names in the order of their numbers from <see cref="FirstValue"/>, empty for a number without one.</summary>
    template <typename T> inline constexpr auto Table = Names<T>();

    /// <summary>The enum's own name, as the compiler spells it: "MCMoveState", "MCCameraDrone::MCState".</summary>
    template <typename T> consteval auto TypeName()
    {
#if defined(_MSC_VER) && !defined(__clang__)
        constexpr std::string_view Whole = __FUNCSIG__;
        constexpr std::string_view Before = "TypeName<enum ";
        constexpr std::string_view After = ">(void)";
#else
        constexpr std::string_view Whole = __PRETTY_FUNCTION__;
        constexpr std::string_view Before = "T = ";
        constexpr std::string_view After = "]";
#endif
        constexpr size_t From = Whole.find(Before) + Before.size();
        return Whole.substr(From, Whole.rfind(After) - From);
    }

    // A compiler that spells them another way stops here: its saves would hold numbers for names, and it would refuse
    // the other builds' saves.
    static_assert(Spelled<MCSaveFault, MCSaveFault::Unread>() == "Unread",
                  "an enum's value isn't spelled as read here");
    static_assert(Spelled<MCSaveFault, static_cast<MCSaveFault>(FirstValue)>().empty(),
                  "a number without a name isn't spelled as read here");
    static_assert(TypeName<MCSaveFault>() == "MCSaveFault", "an enum's own name isn't spelled as read here");

    template <typename T> std::string_view NameOf(T value)
    {
        const int64_t index = static_cast<int64_t>(std::to_underlying(value)) - FirstValue;
        return index >= 0 && index < static_cast<int64_t>(ValueCount) ? Table<T>[static_cast<size_t>(index)]
                                                                      : std::string_view{};
    }

    template <typename T> std::optional<T> ValueOf(std::string_view name)
    {
        const auto found = std::ranges::find(Table<T>, name);

        if (name.empty() || found == Table<T>.end())
        {
            return std::nullopt;
        }

        return static_cast<T>(static_cast<int>(found - Table<T>.begin()) + FirstValue);
    }
}
