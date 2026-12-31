#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "MissionScriptText.h"

// Port-only (Redux HD): a script's statements taken apart, as the game's compiler reads them (abl/MCAblExecExpressions.cpp):
// what a map maker's own part does by hand is made into events from them (ScriptTranslator.h).

/// <summary>A value of a script: "x", "5", "isDead(HQ)", "(a > 3) AND NOT b".</summary>
struct ScriptValue
{
    enum class Kind : int32_t
    {
        Number,
        Text,
        /// <summary>A name alone, in small letters.</summary>
        Name,
        /// <summary>"list[3]": the name, and in <see cref="of"/> its places.</summary>
        Place,
        /// <summary>"isDead(HQ)": the name, and in <see cref="of"/> what it is given.</summary>
        Call,
        Not,
        Minus,
        /// <summary>Two with a sign between them, <see cref="word"/>: "+", "and", "&lt;&gt;".</summary>
        Two,
    };

    Kind kind = Kind::Number;
    std::string word;
    double number = 0.0;
    std::vector<ScriptValue> of;
    /// <summary>Whether a number has a point in the script, "30.0": without one, the game divides it whole, and a timer of it
    /// is over at once.</summary>
    bool isReal = false;

    bool operator==(const ScriptValue&) const = default;

    static ScriptValue ofNumber(double number, bool isReal = false)
    {
        return {.kind = Kind::Number, .word = {}, .number = number, .of = {}, .isReal = isReal};
    }

    bool isName(std::string_view name) const { return kind == Kind::Name && word == name; }
    bool isCall(std::string_view name) const { return kind == Kind::Call && word == name; }
    bool isTwo(std::string_view sign) const { return kind == Kind::Two && word == sign; }
};

/// <summary><paramref name="value"/> in one line, for a note and for what is compared by its text.</summary>
std::string textOf(const ScriptValue& value);

/// <summary>How many values <paramref name="value"/> is made of, itself among them.</summary>
size_t sizeOf(const ScriptValue& value);

/// <summary>A statement of a script, with those in it.</summary>
struct ScriptStep
{
    enum class Kind : int32_t
    {
        /// <summary>"if": what it asks is <see cref="value"/>.</summary>
        Check,
        /// <summary>"x = 5".</summary>
        Set,
        Call,
        /// <summary>"for x = 0 to 5 do": from <see cref="value"/> to <see cref="last"/>.</summary>
        Count,
        /// <summary>"while" and "repeat": what it asks is <see cref="value"/>.</summary>
        Repeat,
        /// <summary>"return", with or without a value.</summary>
        Return,
    };

    Kind kind = Kind::Call;
    ScriptValue target;
    ScriptValue value;
    ScriptValue last;
    std::vector<ScriptStep> then;
    std::vector<ScriptStep> otherwise;
    /// <summary>Its line in the script (MissionScript::lines).</summary>
    size_t line = 0;
};

/// <summary>A name that a script's function declares.</summary>
struct ScriptVariable
{
    /// <summary>As the script writes it.</summary>
    std::string said;
    /// <summary>"boolean", "integer", "real".</summary>
    std::string type;
    bool isKept = false;
    bool isEveryones = false;
    bool isList = false;
};

/// <summary>A function of a script, taken apart.</summary>
struct ScriptFunction
{
    /// <summary>In small letters.</summary>
    std::string name;
    std::vector<ScriptVariable> variables;
    std::vector<ScriptStep> steps;
};

/// <summary>
/// The functions of the script whose lines are <paramref name="lines"/>, or what this can't read of it. A switch's cases are
/// checks, one in another's "else".
/// </summary>
std::expected<std::vector<ScriptFunction>, std::string> scriptFunctionsOf(std::span<const ScriptLine> lines);
