#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "MissionScriptText.h"
#include "lib/MCOptionalRef.h"

// Port-only (Redux HD): a mission's script, statement by statement: what it declares, and what it does as the mission
// starts and in each pass. A single-player mission's script has parts its map maker wrote by hand, which go word for word
// into the own part (OwnScript.h) of a copy (SoloReadBack.cpp).

/// <summary>A statement with all that is in it: "if ... endif;" is one. Its first line and its last, in the script's.</summary>
struct ScriptStatement
{
    size_t first = 0;
    size_t last = 0;

    bool has(size_t line) const { return line >= first && line <= last; }
};

/// <summary>A name the script declares.</summary>
struct ScriptName
{
    /// <summary>In small letters.</summary>
    std::string name;
    /// <summary>What declares it alone: "static integer[12] TeamList", "RAVEN = 3".</summary>
    std::string said;
    /// <summary>
    /// The same in small letters, without its name and how it is kept: "integer[12]", and "=3" of a constant.
    /// </summary>
    std::string kind;
    bool isConstant = false;
    /// <summary>Whether it keeps its value from one pass to the next ("static"), and for all of the mission's scripts ("eternal").</summary>
    bool isKept = false;
    /// <summary>Whether it is "eternal": the units' scripts have it too.</summary>
    bool isEveryones = false;
};

class ScriptOutline
{
public:
    explicit ScriptOutline(const MissionScript& script);

    const MissionScript& script() const { return _script; }
    /// <summary>In the script's order.</summary>
    const std::vector<ScriptName>& names() const { return _names; }
    /// <summary>Whether the script declares <paramref name="name"/>, in small letters.</summary>
    bool declares(std::string_view name) const { return _declared.contains(name); }
    /// <summary>What it declares by <paramref name="name"/>, in small letters.</summary>
    MCOptionalRef<const ScriptName> nameOf(std::string_view name) const;
    /// <summary>
    /// Whether the script has a name for the same thing as <paramref name="name"/>, another's: of the same type, and kept as
    /// that is, or not.
    /// </summary>
    bool declaresSame(const ScriptName& name) const;
    /// <summary>
    /// Whether the script has a name as <paramref name="name"/>, another's for all, and keeps it to itself: the units'
    /// scripts don't have it, and no line of this one can reach theirs.
    /// </summary>
    bool hides(const ScriptName& name) const;
    /// <summary>The places in <see cref="names"/> of those of <paramref name="names"/> it declares, in the script's order.</summary>
    std::set<size_t> placesOf(const std::set<std::string>& names) const;
    /// <summary>Whether <paramref name="name"/> is a variable that has no value until the pass gives it one.</summary>
    bool isScratch(std::string_view name) const;
    /// <summary>What "function init" does, once.</summary>
    const std::vector<ScriptStatement>& start() const { return _start; }
    /// <summary>What the main code does in each pass.</summary>
    const std::vector<ScriptStatement>& passes() const { return _passes; }
    /// <summary>The functions besides that one, whole.</summary>
    const std::vector<ScriptStatement>& functions() const { return _functions; }

    /// <summary>The one of <paramref name="part"/>, which are in the script's order, that has <paramref name="line"/>.</summary>
    static MCOptionalRef<const ScriptStatement> statementWith(const std::vector<ScriptStatement>& part, size_t line);

    /// <summary>The statements in <paramref name="statement"/>, a check, up to its "else" or its end.</summary>
    std::vector<ScriptStatement> statementsIn(const ScriptStatement& statement) const;

    /// <summary>The words of <paramref name="statement"/> that can be names, in small letters.</summary>
    std::set<std::string> wordsOf(const ScriptStatement& statement) const;
    /// <summary>
    /// Whether <paramref name="statement"/> gives a value to <paramref name="name"/>, in a line of it: "x=5", "list[0]=1".
    /// </summary>
    bool sets(const ScriptStatement& statement, std::string_view name) const;
    /// <summary>The line of <paramref name="statement"/> that ends the pass, "return (x);"; none when it goes on.</summary>
    std::optional<size_t> returnIn(const ScriptStatement& statement) const;
    /// <summary>
    /// Whether <paramref name="call"/>, the only one of its function in <see cref="MissionScript::ownCalls"/>, stands where a
    /// save writes it: OwnStart once, alone in its check, then OwnPass in each pass, both before the script's own checks;
    /// OwnLast after them all.
    /// </summary>
    bool isSavesCall(const OwnCall& call) const;

private:
    void addNames(size_t line, bool isConstant);
    std::vector<ScriptStatement> statementsOf(size_t first, size_t end) const;

    const MissionScript& _script;
    std::vector<ScriptName> _names;
    /// <summary>The place in it of each name.</summary>
    std::map<std::string, size_t, std::less<>> _declared;
    std::vector<ScriptStatement> _start;
    std::vector<ScriptStatement> _passes;
    std::vector<ScriptStatement> _functions;
};
