#include "stdafx.h"
#include "MissionReader.h"

#include <algorithm>
#include <functional>
#include <numeric>
#include <span>

#include "MoverObject.h"
#include "OwnScript.h"
#include "ScriptOutline.h"
#include "UnitBrain.h"

std::map<std::string, long> MissionReader::escortDirections() const
{
    std::map<std::string, long> directions;

    for (const EditorObject* const unit : _map.movers)
    {
        if (const auto* const escort = escortOf(*unit); escort != nullptr)
        {
            directions[unit->name] = escort->direction.value;
        }
    }

    return directions;
}

void MissionReader::keepDirections(const std::map<std::string, long>& directions)
{
    for (const EditorObject* const unit : _map.movers)
    {
        const auto kept = directions.find(unit->name);
        EscortBrain* const escort = kept != directions.end() ? escortOf(*unit) : nullptr;

        if (escort != nullptr && MCEscortDirection::Of(static_cast<int32_t>(kept->second)) ==
                                     MCEscortDirection::Of(static_cast<int32_t>(escort->direction.value)))
        {
            escort->direction.value = kept->second;
        }
    }
}

EscortBrain* MissionReader::escortOf(const EditorObject& unit)
{
    UnitBrain* const brain = static_cast<const MoverObject&>(unit).brain;
    return brain != nullptr && brain->type == BRAIN_ESCORT ? static_cast<EscortBrain*>(brain) : nullptr;
}

std::string MissionReader::explained(const std::string& deed) const
{
    struct Meaning
    {
        std::string_view form;
        std::string_view says;
        std::string_view saysAlone;
    };

    static constexpr auto Meanings = std::to_array<Meaning>(
        {{"setobjectivestatus(?,success)", ", which meets team {}'s objective {}", ", which meets objective {1}"},
         {"setobjectivestatus(?,failed)", ", which fails team {}'s objective {}", ", which fails objective {1}"},
         {"objectcreate(?)", ", which brings a unit in", ", which brings a unit in"}});

    for (const auto& [form, saysOfTeam, saysAlone] : Meanings)
    {
        if (const auto parts = partsOf(deed, form); parts.has_value())
        {
            const std::string& number = parts->front();
            const size_t point = number.find('.');
            const std::string team = number.substr(0, point);
            const std::string place = point != std::string::npos ? number.substr(point + 1) : std::string();
            return std::vformat(_result.Mission.Kind == MCMissionKind::Solo ? saysAlone : saysOfTeam,
                                std::make_format_args(team, place));
        }
    }

    return {};
}

std::string MissionReader::whereOf(const ScriptDifference& difference, const MissionScript& script)
{
    return difference.in != nullptr && difference.in->text.starts_with("if ") && difference.in->text != "if isserver"
               ? std::format(", under {}", inQuotes(script.lines[difference.in->line].said))
               : std::string();
}

void MissionReader::addLines(const ScriptDeed& deed, const ScriptDifference& difference,
                             std::map<size_t, std::pair<const ScriptDeed*, const ScriptDifference*>>& lines)
{
    lines.try_emplace(deed.line, &deed, &difference);

    for (const std::vector<ScriptDeed>* const inside : {&deed.then, &deed.otherwise})
    {
        for (const ScriptDeed& one : *inside)
        {
            addLines(one, difference, lines);
        }
    }
}

void MissionReader::noteOwnLines(const std::vector<ScriptDifference>& differences)
{
    std::map<size_t, std::pair<const ScriptDeed*, const ScriptDifference*>> own;

    for (const ScriptDifference& difference : differences)
    {
        addLines(*difference.deed, difference, own);
    }

    std::erase_if(own,
                  [this](const auto& line)
                  {
                      const auto& [deed, difference] = line.second;
                      return isOfGone(deed->text) || (deed == difference->deed && isNoted(*difference));
                  });
    _result.IsScriptLost = _result.IsScriptLost || !own.empty();

    if (own.size() > LINES_QUOTED)
    {
        const ScriptLine& first = _script.lines[own.begin()->first];
        note("The editor cannot read {} of the {} lines in the script. Your copy will not have them. The first "
             "is {}: {}.",
             own.size(), _script.lines.size(), _script.placeOf(first), inQuotes(first.said));
        return;
    }

    for (const auto& [index, found] : own)
    {
        const auto& [deed, difference] = found;
        const ScriptLine& line = _script.lines[index];
        note("The editor cannot read {}: {}{}{}. Your copy will not have it.", _script.placeOf(line),
             inQuotes(line.said), explained(deed->text),
             deed == difference->deed ? whereOf(*difference, _script) : std::string());
    }
}

bool MissionReader::isOfGone(const std::string& deed) const
{
    return !_gone.empty() &&
           std::ranges::any_of(scriptWords(deed), [this](const std::string& word) { return _gone.contains(word); });
}

void MissionReader::noteChanged(const std::vector<ScriptChange>& changed, const MissionScript& written)
{
    const size_t shown = changed.size() <= LINES_QUOTED ? changed.size() : 1;
    _result.IsScriptLost = _result.IsScriptLost || !changed.empty();

    for (const ScriptChange& change : std::span(changed).first(shown))
    {
        const ScriptLine& line = _script.lines[change.first->line];
        const std::string own = inQuotes(line.said);
        const std::string saved = inQuotes(written.lines[change.second->line].said);
        note("At {}, the script says {}. Your copy says {}.", _script.placeOf(line), own,
             own != saved ? saved : "the same about another place or number");
    }

    if (shown < changed.size())
    {
        note("{} more checks in the script are different in your copy.", changed.size() - shown);
    }
}

void MissionReader::noteMoved(const std::vector<ScriptDifference>& moved)
{
    const size_t shown = moved.size() <= LINES_QUOTED ? moved.size() : 1;
    _result.IsScriptLost = _result.IsScriptLost || !moved.empty();

    for (const ScriptDifference& difference : std::span(moved).first(shown))
    {
        const ScriptLine& line = _script.lines[difference.deed->line];
        const ScriptLine& before = _script.lines[difference.in->line];
        note("At {}, {} comes after {}, {}. Your copy has them in the opposite order.", _script.placeOf(line),
             inQuotes(line.said), _script.placeOf(before), inQuotes(before.said));
    }

    if (shown < moved.size())
    {
        note("{} more lines of the script are in a different order in your copy.", moved.size() - shown);
    }
}

void MissionReader::noteOwnCalls()
{
    if (_script.ownPart.empty())
    {
        return;
    }

    struct Function
    {
        std::string_view name;
        bool isThere = false;
        std::string_view when;
    };

    const OwnScript part =
        ownScriptOfText(gameTextOf(_read, MISSIONS_FOLDER, _script.ownPart, {}).value_or(std::string()));
    const std::array<Function, 3> functions = {
        {{.name = OWN_START_FUNCTION, .isThere = part.starts, .when = "once, as the mission starts"},
         {.name = OWN_PASS_FUNCTION,
          .isThere = part.passes,
          .when = part.starts ? "once in each pass, after OwnStart" : "once in each pass"},
         {.name = OWN_LAST_FUNCTION, .isThere = part.endsPasses, .when = "once, at the end of each pass"}}};
    const ScriptOutline outline(_script);

    for (const auto& [name, isThere, when] : functions)
    {
        std::vector<const OwnCall*> calls;
        std::ranges::for_each(_script.ownCalls,
                              [&, called = lowerOf(name)](const OwnCall& call)
                              {
                                  if (call.line.text == called)
                                  {
                                      calls.push_back(&call);
                                  }
                              });

        if (!isThere || (calls.size() == 1 && outline.isSavesCall(*calls.front())))
        {
            continue;
        }

        _result.IsScriptLost = true;

        if (calls.empty())
        {
            note("To have {} as in the original, remove that function from the file {}. The original does not call it. "
                 "Your copy calls it {}.",
                 name, _script.ownPart, when);
            continue;
        }

        note("To have {} as in the original, write in that function, in the file {}, when it is to do its work. The "
             "original calls it in its own way, at {}. Your copy calls it {}.",
             name, _script.ownPart, _script.placeOf(calls.back()->line), when);
    }
}

bool MissionReader::isNoted(const ScriptDifference& difference) const
{
    const std::string& deed = difference.deed->text;
    const std::string in = difference.in != nullptr ? difference.in->text : std::string();
    return _noted.contains({in, deed}) || _noted.contains({in, deed.substr(0, deed.find('='))});
}

void MissionReader::addInside(const ScriptDeed& deed, std::vector<ScriptDifference>& deciding, size_t& plain) const
{
    for (const std::vector<ScriptDeed>* const inside : {&deed.then, &deed.otherwise})
    {
        for (const ScriptDeed& one : *inside)
        {
            if (explained(one.text).empty())
            {
                plain++;
            }
            else
            {
                deciding.push_back({.deed = &one, .in = &deed});
            }

            addInside(one, deciding, plain);
        }
    }
}

void MissionReader::noteAdded(std::vector<ScriptDifference> differences, const MissionScript& written)
{
    // A partial one goes with the objective a team has only while it is written.
    std::erase_if(differences,
                  [this](const ScriptDifference& difference)
                  {
                      const ScriptDeed& deed = *difference.deed;
                      return deed.isPartial || isNoted(difference) || isOfUnnamed(deed);
                  });
    // A check only the save's has is one difference, whatever is in it.
    const bool isQuotedWhole = differences.size() <= LINES_QUOTED;
    std::vector<ScriptDifference> deciding;
    size_t plainInside = 0;

    for (const ScriptDifference& difference : differences)
    {
        addInside(*difference.deed, deciding, plainInside);
    }

    differences.insert(differences.end(), deciding.begin(), deciding.end());
    _result.IsScriptLost =
        _result.IsScriptLost || std::ranges::any_of(differences, [this](const ScriptDifference& difference)
                                                    { return !explained(difference.deed->text).empty(); });
    // The same line for several buildings is said for the first.
    struct Added
    {
        const ScriptDifference* first = nullptr;
        size_t count = 0;
    };

    std::vector<Added> added;
    std::map<std::string, size_t> places;

    for (const ScriptDifference& difference : differences)
    {
        const std::string alike = withoutBuildings(difference.deed->text) + '\n' +
                                  (difference.in != nullptr ? withoutBuildings(difference.in->text) : "");
        const auto [place, isNew] = places.try_emplace(alike, added.size());

        if (isNew)
        {
            added.push_back({.first = &difference, .count = 0});
        }

        added[place->second].count++;
    }

    const auto quoted = [this, &written](const ScriptDifference& difference)
    {
        return std::format("{}{}{}", inQuotes(written.lines[difference.deed->line].said),
                           explained(difference.deed->text), whereOf(difference, written));
    };

    // Of many, those that meet or fail an objective or bring a unit in are each said, and the rest together.
    if (!isQuotedWhole)
    {
        const auto isPlain = [this](const Added& one) { return explained(one.first->deed->text).empty(); };
        const auto plain = std::ranges::stable_partition(added, std::not_fn(isPlain));

        if (plain.size() > 1)
        {
            const size_t lines = std::transform_reduce(plain.begin(), plain.end(), plainInside, std::plus{},
                                                       [](const Added& one) { return one.count; });
            note("Your copy adds {} lines to the script. The first is {}.", lines, quoted(*plain.front().first));
            added.erase(plain.begin(), plain.end());
        }
    }

    for (const auto& [first, count] : added)
    {
        note("Your copy adds {} to the script{}.", quoted(*first),
             count > 1 ? std::format(", and {} like it for other buildings", count - 1) : std::string());
    }
}

std::string MissionReader::withoutBuildings(const std::string& deed)
{
    constexpr std::string_view Digits = "0123456789";
    std::string text;

    for (size_t at = 0; at < deed.size();)
    {
        text += deed[at];
        at = deed[at] == '#' ? (std::min)(deed.find_first_not_of(Digits, at + 1), deed.size()) : at + 1;
    }

    return text;
}

bool MissionReader::isOfUnnamed(const ScriptDeed& deed) const
{
    const std::vector<std::string> words = scriptWords(deed.text);

    for (size_t word = 1; word < words.size(); word++)
    {
        if (words[word - 1] == "#" && _unnamed.contains(wholeNumberOf(words[word]).value_or(0)))
        {
            return true;
        }
    }

    const auto isIt = [this](const ScriptDeed& one) { return isOfUnnamed(one); };
    return std::ranges::any_of(deed.then, isIt) || std::ranges::any_of(deed.otherwise, isIt);
}
