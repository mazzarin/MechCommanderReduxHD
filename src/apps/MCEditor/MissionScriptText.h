#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "MissionReadBack.h"

// Port-only (Redux HD): the text files a finished map's mission is in, as MissionReadBack.cpp reads them: a .fit's
// blocks, and a script's lines with the files it includes in their places. They are a stranger's: whatever is in them,
// reading them ends, with what could be read.

/// <summary><paramref name="text"/> in small letters.</summary>
std::string lowerOf(std::string_view text);
/// <summary><paramref name="text"/> without the spaces and line breaks around it.</summary>
std::string_view trimmed(std::string_view text);
/// <summary>
/// <paramref name="text"/>, a script's, with blanks for its comments: from "//" to the line's end, and "/* ... */", which
/// may go on over lines, or on to the end. In quotes too, as the game reads them (MCAblScanner::NextChar).
/// </summary>
std::string withoutComments(std::string text);

/// <summary>The missions' folder, as the game's paths have it.</summary>
inline constexpr std::string_view MISSIONS_FOLDER = "data\\missions\\";

/// <summary>
/// Whether <paramref name="name"/>, which a stranger's file gives, is a file's name and no more: not empty, "." or "..",
/// and without a \, a / or a :, so that nothing outside the folder it is looked for in is read.
/// </summary>
bool isFileName(std::string_view name);
/// <summary>
/// The game file <paramref name="name"/> with <paramref name="extension"/>, in <paramref name="folder"/>
/// ("data\missions\"), as text without carriage returns and zeros; none when it isn't there or is longer than a text
/// file of the game's could be, or when its name isn't one (isFileName): that is never asked for.
/// </summary>
std::optional<std::string> gameTextOf(const GameFileReader& read, std::string_view folder, std::string_view name,
                                      std::string_view extension);

/// <summary>The file of the map maker's own part (OwnScript.h) of a mission's script.</summary>
struct OwnPart
{
    /// <summary>Its name in the missions' folder; for one the script takes from elsewhere, its path there.</summary>
    std::string file;
    /// <summary>Whether the script includes it by that name: else it is only what a save would call it.</summary>
    bool isNamed = false;
};

/// <summary>
/// The own part of the script <paramref name="name"/>, as that includes it: a script renamed by hand may still include the
/// part by its old name.
/// </summary>
OwnPart ownPartOf(const GameFileReader& read, const std::string& name);

/// <summary>A .fit's blocks and their values, up to its FITend.</summary>
class FitText
{
public:
    explicit FitText(std::string_view text);

    /// <summary>The value of <paramref name="key"/> in [<paramref name="block"/>], without its quotes.</summary>
    std::optional<std::string> find(std::string_view block, std::string_view key) const;
    /// <summary>The same as a number; none when it isn't one.</summary>
    std::optional<double> number(std::string_view block, std::string_view key) const;
    /// <summary>The same in full; <paramref name="otherwise"/> when it isn't a number an int32_t holds.</summary>
    int32_t whole(std::string_view block, std::string_view key, int32_t otherwise = 0) const;
    /// <summary>Whether it is yes, as the game reads one: "True", "T" or a number past 0.</summary>
    bool isTrue(std::string_view block, std::string_view key) const;

private:
    struct Value
    {
        std::string key;
        std::string value;
    };

    std::unordered_map<std::string, std::vector<Value>> _blocks;
};

/// <summary>The number <paramref name="text"/> is, whole and within an int32_t; none for any other text.</summary>
std::optional<int32_t> wholeNumberOf(std::string_view text);

/// <summary>Whether <paramref name="letter"/> can be in a script's name.</summary>
bool isNameLetter(char letter);

/// <summary>
/// The script's own variable for the building the next lines are about: "x = 44680;" names none.
/// </summary>
inline constexpr std::string_view SCRIPT_TARGET = "x";

/// <summary>A line of a script, up to its semicolon, "then" or "else".</summary>
struct ScriptLine
{
    /// <summary>
    /// It the same way whoever wrote it: small letters, no comment, a space only between two words. "x = 5" is "x=5".
    /// </summary>
    std::string text;
    /// <summary>As its author wrote it, for a note.</summary>
    std::string said;
    /// <summary>Its file, in <see cref="MissionScript::files"/>, and its line there.</summary>
    size_t file = 0;
    int32_t line = 0;
    /// <summary>The line it ends on.</summary>
    int32_t lastLine = 0;
};

/// <summary>How a save's script keeps, in small letters, that it has called OwnStart, and that it hasn't yet.</summary>
inline constexpr std::string_view OWN_STARTED = "ownstarted=true";
inline constexpr std::string_view OWN_NOT_STARTED = "ownstarted=false";

/// <summary>
/// A line of a script that calls a function of the map maker's own part (OwnScript.h), or that keeps whether it has.
/// </summary>
struct OwnCall
{
    ScriptLine line;
    /// <summary>The place in <see cref="MissionScript::lines"/> of the line after it.</summary>
    size_t before = 0;
};

/// <summary>A line of a script with what an "if" does: its lines when it holds, and when it doesn't.</summary>
struct ScriptCheck
{
    /// <summary>Its line, in <see cref="MissionScript::lines"/>.</summary>
    size_t line = 0;
    std::vector<ScriptCheck> then;
    std::vector<ScriptCheck> otherwise;
};

/// <summary>
/// A mission's script with the files it includes, in their places: as many files, and as many lines, as no script has.
/// </summary>
class MissionScript
{
public:
    /// <summary>
    /// The script <paramref name="name"/> ("data\missions\NAME.abl"), without the map maker's own part of it
    /// (OwnScript.h), which every copy keeps as it is, and without the lines that call that (<see cref="ownCalls"/>).
    /// </summary>
    MissionScript(const GameFileReader& read, const std::string& name);

    /// <summary>Its lines as checks, one in another.</summary>
    std::vector<ScriptCheck> checks() const;
    /// <summary>"winter.abl, line 12".</summary>
    std::string placeOf(const ScriptLine& line) const;
    /// <summary>
    /// The lines from <paramref name="first"/> to <paramref name="last"/> as their file has them, with its blanks and
    /// comments; made again from what they say where a line of the file is only partly theirs.
    /// </summary>
    std::string textOf(size_t first, size_t last) const;

    std::vector<std::string> files;
    std::vector<ScriptLine> lines;
    /// <summary>The files it names that aren't there.</summary>
    std::vector<std::string> missing;
    /// <summary>The map maker's own part's file, which it includes and this leaves out; empty without one.</summary>
    std::string ownPart;
    /// <summary>
    /// The calls of that part's functions, and what keeps whether the first was called, in their order. A save writes its
    /// own of each function the part has, whatever these are (ScriptOutline::isSavesCall).
    /// </summary>
    std::vector<OwnCall> ownCalls;
    /// <summary>Whether it names more files, or has more lines, than are read.</summary>
    bool hasMoreFiles = false;
    bool hasMoreLines = false;

private:
    /// <summary>Adds the lines of the file <paramref name="name"/> of the missions' folder.</summary>
    void addFile(const std::string& name, std::string_view extension);
    void addText(const std::string& text, size_t file);
    /// <summary>Adds a line, or what it includes.</summary>
    void addLine(ScriptLine line);
    std::vector<ScriptCheck> checksFrom(size_t& at, int32_t depth) const;

    const GameFileReader& _read;
    /// <summary>The lines of each of <see cref="files"/>.</summary>
    std::vector<std::vector<std::string>> _texts;
    /// <summary>What the file of a map maker's own part would be called.</summary>
    std::string _ownPart;
    /// <summary>Whether the script has functions of its own by the names of that part's: it calls those.</summary>
    bool _hasOwnFunctions = false;
};

/// <summary>
/// The words of <paramref name="text"/>, a <see cref="ScriptLine::text"/>: its names, numbers, quoted texts and signs, one
/// each.
/// </summary>
std::vector<std::string> scriptWords(std::string_view text);

/// <summary>
/// <paramref name="text"/>, a script's, with <paramref name="before"/> in front of each of <paramref name="names"/>, in
/// small letters, wherever it stands; more than once where a name of the text's is that already.
/// </summary>
std::string withNamesAfter(const std::string& text, const std::set<std::string>& names, std::string_view before);

/// <summary>
/// What <paramref name="text"/> has where <paramref name="form"/> has a ?, any number, or an @, any name; none when it
/// isn't of that form (an empty form without either is a match without anything).
/// </summary>
std::optional<std::vector<std::string>> partsOf(std::string_view text, std::string_view form);
