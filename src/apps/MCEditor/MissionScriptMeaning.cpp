#include "stdafx.h"
#include "MissionScriptMeaning.h"
#include "BuildingLooks.h"

#include <format>
#include <set>
#include <span>
#include <unordered_map>

#include "network/MCMapUnits.h"
#include "network/MCScriptEvents.h"

namespace
{
    /// <summary>The most lines a script's checks and messages come to when each is said in its place.</summary>
    constexpr size_t MOST_DEEDS = 500'000;
    /// <summary>The most letters they are said in, and the most of what a variable or a message carries.</summary>
    constexpr size_t MOST_SAID = 64'000'000;
    constexpr size_t MOST_CARRIED = 1000;
    /// <summary>The deepest a check is in another, or in a message that another sends.</summary>
    constexpr int32_t MOST_DEPTH = 64;
    /// <summary>A check of more words isn't taken apart.</summary>
    constexpr size_t MOST_WORDS = 2000;

    constexpr std::string_view START = "function init";
    constexpr std::string_view MESSAGES = "function handlemessage";
    constexpr std::string_view FUNCTION = "function ";
    constexpr std::string_view FUNCTION_END = "endfunction";
    constexpr std::string_view CODE = "code";
    constexpr std::string_view CONSTANTS = "const";
    constexpr std::string_view SCRIPT_END = "endmodule.";
    constexpr std::string_view CHECK = "if(";
    constexpr std::string_view CHECK_END = "endif";
    constexpr std::string_view SWITCH = "switch(";
    constexpr std::string_view SWITCH_END = "endswitch";
    constexpr std::string_view CASE = "case ";
    constexpr std::string_view CASE_END = "endcase";
    constexpr std::string_view LOOP = "for ";
    constexpr std::string_view SEND = "sendmessage";
    constexpr std::string_view HANDLED = "handlemessage";
    constexpr std::string_view POINT_WORD = "apoint";
    constexpr std::string_view BUILDING_AT = "getterrainobjectpartid";
    /// <summary>A lookout point's flag as every script has it, and the one that stands for all in the script's start.</summary>
    constexpr std::string_view LOOKOUT = "lop";
    constexpr std::string_view EVERY_LOOKOUT = "*";
    /// <summary>Around the value a message carries, which was asked for when it was sent.</summary>
    constexpr char SENT_START = '{';
    constexpr char SENT_END = '}';
    /// <summary>What a count of primary objectives is when it is all a team has.</summary>
    constexpr std::string_view ALL = "all";
    /// <summary>The words between a script's parts, which do nothing.</summary>
    constexpr std::array<std::string_view, 4> HEADS = {CODE, CONSTANTS, "type", "var"};
    /// <summary>A team's count of the primary objectives it did: team 1's, team 2's.</summary>
    constexpr std::array<std::string_view, 2> COUNTS = {"victorylevel", "clanvictorylevel"};
    /// <summary>How the case of a code that events share starts (MCScriptEventCases).</summary>
    constexpr std::array<std::string_view, 4> SHARED = {"msgparams=msgparams+32000", "msgcode=msgparams/256",
                                                        "msgparams=(msgparams mod 256)-128", "switch(msgcode)"};
    /// <summary>What a shared code's name ends in, and the event's place after it.</summary>
    constexpr std::string_view SHARED_MARK = "/";

    static_assert(MCScriptEvents::ParamLimit == 32000 && MCScriptEvents::ParamValues == 256 &&
                  MCScriptEvents::ParamOffset == 128);

    bool isNumber(std::string_view word)
    {
        return !word.empty() && word.front() >= '0' && word.front() <= '9';
    }

    bool isName(std::string_view word)
    {
        return !word.empty() && (word.front() == '_' || (word.front() >= 'a' && word.front() <= 'z'));
    }

    /// <summary>"5013.0" as "5013".</summary>
    std::string plainNumber(const std::string& number)
    {
        const size_t point = number.find('.');
        return point != std::string::npos && number.find_first_not_of('0', point + 1) == std::string::npos
                   ? number.substr(0, point)
                   : number;
    }

    /// <summary>The number at <paramref name="at"/>, "-", "406" or "406.0", moving past it; none for anything else.</summary>
    std::optional<int32_t> numberAt(std::span<const std::string> words, size_t& at)
    {
        const bool isBelow = at < words.size() && words[at] == "-";
        const size_t digits = at + (isBelow ? 1 : 0);
        const std::optional<int32_t> number =
            digits < words.size() && isNumber(words[digits]) ? wholeNumberOf(words[digits]) : std::nullopt;

        if (!number.has_value())
        {
            return std::nullopt;
        }

        at = digits + 1;
        return isBelow ? -*number : *number;
    }

    /// <summary>
    /// The conditions of <paramref name="words"/> that must all hold, "(a)and(b)", without the parentheses around them.
    /// </summary>
    void splitConditions(std::span<const std::string> words, std::vector<std::vector<std::string>>& conditions)
    {
        constexpr std::string_view And = "and";
        constexpr std::string_view Or = "or";

        while (words.size() > 1 && words.front() == "(")
        {
            int32_t open = 0;
            size_t at = 0;

            do
            {
                open += words[at] == "(" ? 1 : words[at] == ")" ? -1 : 0;
                at++;
            } while (at < words.size() && open > 0);

            if (at != words.size() || open != 0)
            {
                break;
            }

            words = words.subspan(1, words.size() - 2);
        }

        std::vector<size_t> joints;
        int32_t open = 0;

        for (size_t at = 0; at < words.size(); at++)
        {
            open += words[at] == "(" ? 1 : words[at] == ")" ? -1 : 0;

            if (open == 0 && words[at] == Or)
            {
                joints.clear();
                break;
            }

            if (open == 0 && words[at] == And)
            {
                joints.push_back(at);
            }
        }

        if (joints.empty())
        {
            conditions.emplace_back(words.begin(), words.end());
            return;
        }

        size_t start = 0;
        joints.push_back(words.size());

        for (const size_t joint : joints)
        {
            splitConditions(words.subspan(start, joint - start), conditions);
            start = joint + 1;
        }
    }

    uint64_t joined(uint64_t key, uint64_t next)
    {
        // boost::hash_combine's, in 64 bits.
        constexpr uint64_t Golden = 0x9e3779b97f4a7c15u;
        return key ^ (next + Golden + (key << 12) + (key >> 4));
    }

    /// <summary>Sets the keys of <paramref name="deed"/>, whose own have theirs.</summary>
    void setKeys(ScriptDeed& deed)
    {
        const uint64_t text = std::hash<std::string>()(deed.text);
        deed.insideKey = 0;
        deed.orderKey = text;

        for (const std::vector<ScriptDeed>* const inside : {&deed.then, &deed.otherwise})
        {
            std::vector<uint64_t> keys;
            std::ranges::transform(*inside, std::back_inserter(keys), &ScriptDeed::key);
            std::ranges::sort(keys);
            deed.insideKey = joined(deed.insideKey, keys.size());
            deed.orderKey = joined(deed.orderKey, keys.size());

            for (const uint64_t key : keys)
            {
                deed.insideKey = joined(deed.insideKey, key);
            }

            for (const ScriptDeed& one : *inside)
            {
                deed.orderKey = joined(deed.orderKey, one.orderKey);
            }
        }

        deed.key = joined(text, deed.insideKey);
    }

    /// <summary>How a line starts that puts a building or a unit on a side.</summary>
    constexpr std::string_view SIDE_CHANGE = "objectchangesides(";

    /// <summary>What <paramref name="line"/> sets, "#44680.alignment" or "objectchangesides(#44680"; empty for none.</summary>
    std::string_view setBy(std::string_view line)
    {
        const size_t end = line.starts_with(SIDE_CHANGE) ? line.find(',') : line.find_first_of("=([ ");
        const bool isSet = end != std::string_view::npos && (line[end] == '=' || line[end] == ',');
        return isSet ? line.substr(0, end) : std::string_view();
    }

    /// <summary>
    /// The computer's mechs' places for repairs, which only a unit's orders that let it go for them look at (Orders.abx's
    /// GetRepaired, memory 29): none of the map editor's do, nor any of the maps' this was tried on.
    /// </summary>
    bool isForRepairs(std::string_view line)
    {
        return line.starts_with("mechbays[") || line.starts_with("totalmechbays=");
    }

    /// <summary>
    /// The variables, buildings, units and objectives a deed's text speaks of, with the functions it calls: "#44680",
    /// "#44680.alignment", "1.2", and "676" of "isdead(676)". Not what a message carries, nor the lookout points' flags,
    /// which all have one name.
    /// </summary>
    std::vector<std::string_view> thingsIn(std::string_view text)
    {
        constexpr std::string_view InThings = "abcdefghijklmnopqrstuvwxyz0123456789_.#";
        std::vector<std::string_view> things;
        int32_t sent = 0;
        size_t before = 0;

        for (size_t at = text.find_first_of(InThings); at != std::string_view::npos;)
        {
            const size_t end = (std::min)(text.find_first_not_of(InThings, at), text.size());
            const std::string_view thing = text.substr(at, end - at);
            const bool isValue = isNumber(thing) && (at == 0 || text[at - 1] != '(');

            for (; before < at; before++)
            {
                sent += text[before] == SENT_START ? 1 : text[before] == SENT_END ? -1 : 0;
            }

            if (!isValue && sent == 0 && thing != LOOKOUT)
            {
                things.push_back(thing);
            }

            at = text.find_first_of(InThings, end);
        }

        return things;
    }

    /// <summary>
    /// How a deed touches a thing: asks something of it, sets one thing of it that no other call does (SETTERS), or changes
    /// it. The order of two that touch the same thing counts, but for two that ask and two that set.
    /// </summary>
    enum class Touch : uint8_t
    {
        Asks,
        Sets,
        Changes
    };

    constexpr size_t TOUCHES = 3;
    /// <summary>The calls that set a building's or a unit's side, whether it is captured, how it shows and whether it is on.</summary>
    constexpr std::array<std::string_view, 4> SETTERS = {"objectchangesides", "setcaptureable", "setpotentialcontact",
                                                         "setobjectactive"};

    bool isOrdered(Touch one, Touch other)
    {
        return one == Touch::Changes || other == Touch::Changes || one != other;
    }

    using Touched = std::set<std::pair<std::string_view, Touch>>;

    /// <summary>Adds what a deed, and those in it, touch.</summary>
    void addTouched(const ScriptDeed& deed, Touched& touched)
    {
        const std::string_view text = deed.text;
        const size_t first = text.find_first_of("=([");
        // "a=b" changes a, "f(a,b)" what a is.
        const size_t changed = first != std::string_view::npos && text[first] == '(' ? first + 1 : 0;
        const bool isSetter = std::ranges::contains(SETTERS, text.substr(0, first));
        const bool isLine = deed.then.empty() && deed.otherwise.empty();

        for (const std::string_view thing : thingsIn(text))
        {
            const bool isAsked = !isLine || thing.data() != text.data() + changed;
            touched.emplace(thing, isAsked ? Touch::Asks : isSetter ? Touch::Sets : Touch::Changes);
        }

        if (isLine && isSetter)
        {
            touched.emplace(text.substr(0, text.find(',')), Touch::Changes);
        }

        for (const std::vector<ScriptDeed>* const inside : {&deed.then, &deed.otherwise})
        {
            for (const ScriptDeed& one : *inside)
            {
                addTouched(one, touched);
            }
        }
    }

    /// <summary>The calls besides those that leave one thing as the last of them says.</summary>
    constexpr std::array<std::string_view, 5> LAST_ONE_COUNTS = {"setobjectivestatus", "setobjectivetype", "settimer",
                                                                 "setobjectivetimer", "setbuildingname"};
    /// <summary>What ends the mission as the pass does: nothing sees it in the next.</summary>
    constexpr std::string_view RESULT = "scenarioresult";
    /// <summary>The last line of the frame round a save's script that stands before the own part.</summary>
    constexpr std::string_view FRAME_END = "perimeterbreach=false";

    /// <summary>What a line leaves a thing as: "exittimerset", "true", or "settimer(exit_timer", "2)".</summary>
    struct Setting
    {
        std::string_view what;
        std::string_view value;
    };

    /// <summary>
    /// The place of the comma after the first of what the call <paramref name="line"/> gives, past those of a call in it:
    /// "setcaptureable(getvehicleid(clan_force,1,0),true)".
    /// </summary>
    size_t commaAfterFirst(std::string_view line)
    {
        int32_t depth = 0;

        for (size_t at = 0; at < line.size(); at++)
        {
            depth += line[at] == '(' ? 1 : line[at] == ')' ? -1 : 0;

            if (line[at] == ',' && depth == 1)
            {
                return at;
            }
        }

        return std::string_view::npos;
    }

    std::optional<Setting> settingOf(std::string_view line)
    {
        const size_t first = line.find_first_of("=([ ");
        const size_t sign = first != std::string_view::npos && line[first] == '[' ? line.find("]=", first) : first;

        if (sign == std::string_view::npos || line[first] == ' ')
        {
            return std::nullopt;
        }

        if (line[first] == '(')
        {
            const std::string_view call = line.substr(0, first);
            const size_t comma = commaAfterFirst(line);
            const bool isLast = std::ranges::contains(SETTERS, call) || std::ranges::contains(LAST_ONE_COUNTS, call);
            return isLast && comma != std::string_view::npos
                       ? std::optional(Setting{.what = line.substr(0, comma), .value = line.substr(comma + 1)})
                       : std::nullopt;
        }

        const size_t end = line[first] == '[' ? sign + 1 : sign;
        const Setting setting{.what = line.substr(0, end), .value = line.substr(end + 1)};
        // "VictoryLevel = VictoryLevel + 1" adds to what it is.
        return std::ranges::contains(thingsIn(setting.value), setting.what) ? std::nullopt : std::optional(setting);
    }

    using Settings = std::map<std::string_view, std::set<std::string_view>>;

    /// <summary>What a deed does and asks, with all that is in it.</summary>
    struct Effects
    {
        Settings sets;
        /// <summary>Those of them that it sets again in each pass, as long as its checks hold: it changes none of what they ask.</summary>
        Settings lasting;
        std::set<std::string_view> asks;
    };

    void addEffects(const ScriptDeed& deed, bool isOnce, Effects& effects)
    {
        const std::vector<std::string_view> things = thingsIn(deed.text);

        if (deed.then.empty() && deed.otherwise.empty())
        {
            const std::optional<Setting> setting = settingOf(deed.text);

            for (const std::string_view thing : things)
            {
                if (!setting.has_value() || thing.data() >= setting->value.data())
                {
                    effects.asks.insert(thing);
                }
            }

            if (setting.has_value())
            {
                effects.sets[setting->what].insert(setting->value);

                if (!isOnce)
                {
                    effects.lasting[setting->what].insert(setting->value);
                }
            }

            return;
        }

        effects.asks.insert(things.begin(), things.end());
        Touched touched;

        for (const std::vector<ScriptDeed>* const inside : {&deed.then, &deed.otherwise})
        {
            std::ranges::for_each(*inside, [&touched](const ScriptDeed& one) { addTouched(one, touched); });
        }

        const bool changesWhatItAsks = std::ranges::any_of(
            things, [&touched](std::string_view thing)
            { return touched.contains({thing, Touch::Changes}) || touched.contains({thing, Touch::Sets}); });

        for (const std::vector<ScriptDeed>* const inside : {&deed.then, &deed.otherwise})
        {
            for (const ScriptDeed& one : *inside)
            {
                addEffects(one, isOnce || changesWhatItAsks, effects);
            }
        }
    }

    Effects effectsOf(const ScriptDeed& deed)
    {
        Effects effects;
        addEffects(deed, false, effects);
        return effects;
    }

    void addSettings(const Settings& settings, Settings& to)
    {
        for (const auto& [what, values] : settings)
        {
            to[what].insert(values.begin(), values.end());
        }
    }

    /// <summary>Whether both have one thing with two values.</summary>
    bool haveTwoValues(const Settings& one, const Settings& other)
    {
        return std::ranges::any_of(one,
                                   [&other](const auto& setting)
                                   {
                                       const auto& [what, values] = setting;
                                       const auto found = other.find(what);
                                       return found != other.end() && (values.size() > 1 || values != found->second);
                                   });
    }

    bool hasLineOf(const ScriptDeed& deed, const std::set<size_t>& lines)
    {
        const auto isIt = [&lines](const ScriptDeed& one) { return hasLineOf(one, lines); };
        return lines.contains(deed.line) || std::ranges::any_of(deed.then, isIt) ||
               std::ranges::any_of(deed.otherwise, isIt);
    }

    /// <summary>The deeds of a script's pass; none without one.</summary>
    std::span<const ScriptDeed> passOf(const std::vector<ScriptDeed>& parts)
    {
        const auto code = std::ranges::find(parts, CODE, &ScriptDeed::text);
        return code != parts.end() ? std::span<const ScriptDeed>(code->then) : std::span<const ScriptDeed>();
    }

    /// <summary>A deed that both scripts have in one place, and where in it the second has it.</summary>
    struct SamePlace
    {
        const ScriptDeed* deed = nullptr;
        size_t second = 0;
    };

    /// <summary>
    /// Adds to <paramref name="differences"/> each of <paramref name="same"/>, in the first script's order, that the second
    /// has on the other side of one whose order with it counts.
    /// </summary>
    void compareOrder(const std::vector<SamePlace>& same, ScriptDifferences& differences)
    {
        if (std::ranges::is_sorted(same, {}, &SamePlace::second))
        {
            return;
        }

        // By thing and touch, the one so far that the second has last.
        std::map<std::string_view, std::array<std::optional<SamePlace>, TOUCHES>> last;

        for (const SamePlace& one : same)
        {
            Touched touched;
            addTouched(*one.deed, touched);
            const ScriptDeed* moved = nullptr;

            for (const auto& [thing, touch] : touched)
            {
                for (size_t other = 0; other < TOUCHES; other++)
                {
                    const std::optional<SamePlace>& before = last[thing][other];
                    const bool isMoved = isOrdered(touch, static_cast<Touch>(other)) && before.has_value() &&
                                         before->second > one.second;
                    moved = isMoved ? before->deed : moved;
                }
            }

            for (const auto& [thing, touch] : touched)
            {
                std::optional<SamePlace>& before = last[thing][static_cast<size_t>(touch)];
                before = before.has_value() && before->second > one.second ? before : one;
            }

            if (moved != nullptr)
            {
                differences.moved.push_back({.deed = one.deed, .in = moved});
            }
        }
    }

    /// <summary>
    /// Leaves out of <paramref name="deeds"/>, a script's first time through, each value that a later line sets again.
    /// <paramref name="isContact"/> says which buildings are a contact before the script does (ScriptNumbers).
    /// </summary>
    void keepLastValues(std::vector<ScriptDeed>& deeds, const std::function<bool(int32_t)>& isContact)
    {
        // Most buildings are no contact of the sensors as the mission starts, so one made none stays what it is.
        constexpr std::string_view MadeContact = "setpotentialcontact(#";
        constexpr std::string_view MadeNone = ",0)";
        std::set<std::string> contacts;

        for (const ScriptDeed& deed : deeds)
        {
            if (deed.text.starts_with(MadeContact) && !deed.text.ends_with(MadeNone))
            {
                contacts.insert(deed.text.substr(0, deed.text.find(',')));
            }
        }

        std::erase_if(deeds,
                      [&](const ScriptDeed& deed)
                      {
                          if (!deed.text.starts_with(MadeContact) || !deed.text.ends_with(MadeNone) ||
                              contacts.contains(deed.text.substr(0, deed.text.find(','))))
                          {
                              return false;
                          }

                          const std::string_view number = std::string_view(deed.text).substr(MadeContact.size());
                          return isContact == nullptr ||
                                 !isContact(wholeNumberOf(number.substr(0, number.find(','))).value_or(0));
                      });

        std::set<std::string, std::less<>> set;
        std::vector<ScriptDeed> kept;

        for (ScriptDeed& deed : std::views::reverse(deeds))
        {
            const std::string_view what = setBy(deed.text);

            // One that a line between them asks for counts, and each lookout point's flag, which all have one name.
            Touched touched;
            addTouched(deed, touched);

            for (const auto& [thing, touch] : touched)
            {
                if (touch == Touch::Asks)
                {
                    set.erase(std::string(thing));
                }
            }

            if (what.empty() || what == LOOKOUT || set.emplace(what).second)
            {
                kept.push_back(std::move(deed));
            }
        }

        std::ranges::reverse(kept);
        deeds = std::move(kept);
    }

    bool hasInside(const ScriptDeed& deed)
    {
        return !deed.then.empty() || !deed.otherwise.empty();
    }

    /// <summary>
    /// Takes out of <paramref name="first"/> and <paramref name="second"/> each two whose <paramref name="keyOf"/> is the
    /// same, but for 0, and gives them to <paramref name="use"/>.
    /// </summary>
    template <typename KeyOf, typename Use>
    void pairUp(std::vector<const ScriptDeed*>& first, std::vector<const ScriptDeed*>& second, KeyOf&& keyOf, Use&& use)
    {
        std::unordered_multimap<uint64_t, const ScriptDeed*> others;
        std::set<const ScriptDeed*> paired;

        for (const ScriptDeed* const deed : second)
        {
            others.emplace(keyOf(*deed), deed);
        }

        for (const ScriptDeed* const deed : first)
        {
            const uint64_t key = keyOf(*deed);
            const auto other = key != 0 ? others.find(key) : others.end();

            if (other != others.end())
            {
                paired.insert({deed, other->second});
                use(*deed, *other->second);
                others.erase(other);
            }
        }

        const auto isPaired = [&paired](const ScriptDeed* deed) { return paired.contains(deed); };
        std::erase_if(first, isPaired);
        std::erase_if(second, isPaired);
    }

    void compare(const std::vector<ScriptDeed>& first, const std::vector<ScriptDeed>& second, const ScriptDeed* inFirst,
                 const ScriptDeed* inSecond, ScriptDifferences& differences)
    {
        // By key, the places in the second of the deeds that aren't matched yet, the first of them last.
        std::unordered_map<uint64_t, std::vector<size_t>> unmatched;
        std::vector<const ScriptDeed*> onlyFirst;
        std::vector<SamePlace> same;

        for (size_t at = second.size(); at-- > 0;)
        {
            unmatched[second[at].key].push_back(at);
        }

        for (const ScriptDeed& deed : first)
        {
            if (const auto places = unmatched.find(deed.key); places != unmatched.end() && !places->second.empty())
            {
                const ScriptDeed& other = second[places->second.back()];
                same.push_back({.deed = &deed, .second = places->second.back()});
                places->second.pop_back();

                if (deed.orderKey != other.orderKey)
                {
                    compare(deed.then, other.then, &deed, &other, differences);
                    compare(deed.otherwise, other.otherwise, &deed, &other, differences);
                }
            }
            else
            {
                onlyFirst.push_back(&deed);
            }
        }

        // The scripts' own parts aren't done one after the other.
        if (inFirst != nullptr)
        {
            compareOrder(same, differences);
        }

        std::vector<const ScriptDeed*> onlySecond;

        for (size_t at = 0; at < second.size(); at++)
        {
            if (std::ranges::contains(unmatched[second[at].key], at))
            {
                onlySecond.push_back(&second[at]);
            }
        }

        // Of those left, two of the same check differ in what is in them, and two with the same in them in the check.
        pairUp(
            onlyFirst, onlySecond, [](const ScriptDeed& deed) { return std::hash<std::string>()(deed.text); },
            [&differences](const ScriptDeed& one, const ScriptDeed& other)
            {
                compare(one.then, other.then, &one, &other, differences);
                compare(one.otherwise, other.otherwise, &one, &other, differences);
            });
        pairUp(
            onlyFirst, onlySecond, [](const ScriptDeed& deed) { return hasInside(deed) ? deed.insideKey : 0; },
            [&differences](const ScriptDeed& one, const ScriptDeed& other)
            { differences.changed.push_back({.first = &one, .second = &other}); });

        for (const ScriptDeed* const deed : onlyFirst)
        {
            differences.onlyFirst.push_back({.deed = deed, .in = inFirst});
        }

        for (const ScriptDeed* const deed : onlySecond)
        {
            differences.onlySecond.push_back({.deed = deed, .in = inSecond});
        }
    }
}

ScriptMeaning::ScriptMeaning(const MissionScript& script, ScriptNumbers numbers)
    : _script(script), _numbers(std::move(numbers)), _checks(script.checks())
{
    readNames();
    readSections();

    if (!_isWhole)
    {
        _parts.clear();
    }
}

void ScriptMeaning::readNames()
{
    constexpr std::string_view Action = "obj_?_action_?_success";
    std::map<std::string, std::set<int32_t>, std::less<>> actions;
    std::set<std::string, std::less<>> cleared;
    std::set<std::string, std::less<>> changed;
    bool isStart = false;
    int32_t inChecks = 0;

    for (const ScriptLine& line : _script.lines)
    {
        isStart = line.text == START || (isStart && line.text != FUNCTION_END);
        inChecks += line.text.starts_with(CHECK) ? 1 : line.text == CHECK_END ? -1 : 0;
        // What every match does once, before anything else.
        const bool isSetup = isStart && inChecks == 0;
        const Words words = scriptWords(line.text);

        for (const std::string& word : words)
        {
            if (const auto action = partsOf(word, Action); action.has_value())
            {
                actions[action->front()].insert(wholeNumberOf(action->back()).value_or(0));
            }
        }

        if (words.size() < 3 || !isName(words[0]) || words[1] != "=")
        {
            continue;
        }

        const std::string& name = words[0];

        if (partsOf(name, Action).has_value())
        {
            const bool isSet = words[2] == "true";

            if (isSetup)
            {
                _always[name] = isSet;
            }
            else if (!isSet)
            {
                cleared.insert(name);
            }

            continue;
        }

        const bool isBuilding =
            words[2] == BUILDING_AT ||
            (words.size() == 3 && isNumber(words[2]) && wholeNumberOf(words[2]).value_or(0) >= MCFirstStructurePartId);

        if (!isSetup || !isBuilding || _names.contains(name))
        {
            changed.insert(name);
        }
        else if (name != "x" && name != "y")
        {
            bool isLeftOut = false;
            // "getterrainobjectpartid(1,2)" says the number itself.
            const std::string said =
                words.size() == 3 ? words[2] : meaningOf(Words(words.begin() + 2, words.end()), {}, isLeftOut);
            const std::optional<int32_t> number = wholeNumberOf(said.starts_with('#') ? said.substr(1) : said);

            if (number.has_value())
            {
                _names[name] = said.starts_with('#') ? *number : _numbers.building(*number);
            }
        }
    }

    std::erase_if(_always, [&](const auto& flag) { return !flag.second || cleared.contains(flag.first); });
    std::erase_if(_names, [&](const auto& building) { return changed.contains(building.first); });

    for (const auto& [objective, numbers] : actions)
    {
        std::map<int32_t, size_t>& places = _actions[objective];

        for (const int32_t number : numbers)
        {
            if (!isAlways(std::format("obj_{}_action_{}_success", objective, number)))
            {
                places.emplace(number, places.size() + 1);
            }
        }
    }
}

void ScriptMeaning::readSections()
{
    const auto textOf = [this](size_t at) -> const std::string& { return _script.lines[_checks[at].line].text; };
    const auto functionAt = [&](size_t at)
    {
        Lines lines{.list = &_checks, .first = at + 1, .last = at + 1};

        while (lines.last < _checks.size() && textOf(lines.last) != FUNCTION_END)
        {
            lines.last++;
        }

        return lines;
    };

    for (size_t at = 0; at < _checks.size(); at++)
    {
        if (textOf(at) == MESSAGES)
        {
            readMessages(functionAt(at));
            break;
        }
    }

    ScriptDeed constants{.text = std::string(CONSTANTS), .line = 0, .then = {}, .otherwise = {}};
    size_t at = 0;

    while (_isWhole && at < _checks.size() && textOf(at) != CODE)
    {
        const size_t line = _checks[at].line;

        if (!textOf(at).starts_with(FUNCTION))
        {
            // What only names a variable changes nothing.
            if (textOf(at).contains('='))
            {
                Values none;
                addDeed(constants.then, {.list = &_checks, .first = at, .last = at + 1}, at, none, 0);
            }
            else
            {
                at++;
            }

            continue;
        }

        const Lines lines = functionAt(at);
        ScriptDeed function{.text = textOf(at), .line = line, .then = {}, .otherwise = {}};
        Values values;

        if (function.text == START)
        {
            values.lookout = EVERY_LOOKOUT;
            function.then = deedsOf(lines, values, 0);
            keepLastValues(function.then, _numbers.isContact);
        }
        else if (function.text != MESSAGES)
        {
            function.then = deedsOf(lines, values, 0);
        }
        else
        {
            // What each message does is said where it is sent.
            for (const Lines& every : _everyMessage)
            {
                std::ranges::move(deedsOf(every, values, 0), std::back_inserter(function.then));
            }
        }

        addWhole(_parts, std::move(function));
        at = lines.last + 1;
    }

    addWhole(_parts, std::move(constants));

    if (at < _checks.size())
    {
        ScriptDeed code{.text = std::string(CODE), .line = _checks[at].line, .then = {}, .otherwise = {}};
        Values values;
        code.then = deedsOf({.list = &_checks, .first = at + 1, .last = _checks.size()}, values, 0);
        addWhole(_parts, std::move(code));
    }
}

void ScriptMeaning::readMessages(const Lines& lines)
{
    size_t at = lines.first;
    const auto textAt = [&]() -> const std::string& { return _script.lines[(*lines.list)[at].line].text; };

    while (at < lines.last && !textAt().starts_with(SWITCH))
    {
        at++;
    }

    _everyMessage.push_back({.list = lines.list, .first = lines.first, .last = at});
    at = readCases(lines, at + 1, {});
    _everyMessage.push_back({.list = lines.list, .first = (std::min)(at + 1, lines.last), .last = lines.last});
}

/// <summary>
/// Reads the cases from <paramref name="at"/> to the end of their switch, which is returned: each one's lines, and what is
/// outside them.
/// </summary>
size_t ScriptMeaning::readCases(const Lines& lines, size_t at, const std::string& before)
{
    const auto textAt = [&]() -> const std::string& { return _script.lines[(*lines.list)[at].line].text; };

    while (at < lines.last && textAt() != SWITCH_END)
    {
        if (textAt().starts_with(CASE))
        {
            at = readCase(lines, at, before);
        }
        else
        {
            _everyMessage.push_back({.list = lines.list, .first = at, .last = at + 1});
            at++;
        }
    }

    return at;
}

/// <summary>Reads the case at <paramref name="at"/>; returns the line after it.</summary>
size_t ScriptMeaning::readCase(const Lines& lines, size_t at, const std::string& before)
{
    const auto textOf = [&](size_t index) -> const std::string&
    { return _script.lines[(*lines.list)[index].line].text; };
    const std::string& label = textOf(at);
    const std::string code = before + label.substr(CASE.size(), label.size() - CASE.size() - 1);
    Lines body{.list = lines.list, .first = at + 1, .last = at + 1};
    int32_t inside = 0;

    for (; body.last < lines.last; body.last++)
    {
        const std::string& text = textOf(body.last);
        const bool isEnd = text == CASE_END || text == SWITCH_END || text.starts_with(CASE);

        if (inside == 0 && isEnd)
        {
            break;
        }

        inside += text.starts_with(SWITCH) ? 1 : text == SWITCH_END ? -1 : 0;
    }

    const size_t next = body.last + (body.last < lines.last && textOf(body.last) == CASE_END ? 1 : 0);
    bool isShared = before.empty() && body.last - body.first > SHARED.size();

    for (size_t i = 0; isShared && i < SHARED.size(); i++)
    {
        isShared = textOf(body.first + i) == SHARED[i];
    }

    if (!isShared)
    {
        // A second one of the same message.
        if (!_messages.emplace(code, body).second)
        {
            _everyMessage.push_back(body);
        }

        return next;
    }

    const std::string places = code + std::string(SHARED_MARK);
    _messages.emplace(places, Lines());
    const size_t end = readCases(body, body.first + SHARED.size(), places);
    _everyMessage.push_back({.list = lines.list, .first = (std::min)(end + 1, body.last), .last = body.last});
    return next;
}

/// <summary>
/// What the message <paramref name="code"/> does when it is sent with <paramref name="parameter"/>, which is made the
/// event's own where events share the code; no lines when no case runs it.
/// </summary>
ScriptMeaning::Lines ScriptMeaning::messageOf(const std::string& code, std::string& parameter) const
{
    std::string name = code;

    if (_messages.contains(code + std::string(SHARED_MARK)))
    {
        // "(0)-31872": the event's own value, and its place in the code (MCScriptEventSend).
        const size_t close = parameter.rfind(')');
        const std::optional<int32_t> packed =
            close != std::string::npos && parameter.starts_with('(') && close + 1 < parameter.size()
                ? wholeNumberOf(parameter.substr(close + (parameter[close + 1] == '+' ? 2 : 1)))
                : std::nullopt;

        if (!packed.has_value())
        {
            return {};
        }

        const int64_t place =
            (int64_t{*packed} + MCScriptEvents::ParamLimit - MCScriptEvents::ParamOffset) / MCScriptEvents::ParamValues;
        name += std::string(SHARED_MARK) + std::to_string(place);
        parameter = parameter.substr(1, close - 1);
    }

    const auto found = _messages.find(name);
    return found != _messages.end() ? found->second : Lines();
}

void ScriptMeaning::addWhole(std::vector<ScriptDeed>& deeds, ScriptDeed deed)
{
    _said += deed.text.size();
    _isWhole = _isWhole && _said <= MOST_SAID;
    setKeys(deed);
    deeds.push_back(std::move(deed));
}

std::vector<ScriptDeed> ScriptMeaning::deedsOf(const Lines& lines, Values& values, int32_t depth)
{
    std::vector<ScriptDeed> deeds;

    for (size_t at = lines.first; _isWhole && at < lines.last;)
    {
        addDeed(deeds, lines, at, values, depth);
    }

    return deeds;
}

/// <summary>Adds what the line at <paramref name="at"/> does, and moves past it.</summary>
void ScriptMeaning::addDeed(std::vector<ScriptDeed>& deeds, const Lines& lines, size_t& at, Values& values,
                            int32_t depth)
{
    const ScriptCheck& check = (*lines.list)[at];
    const std::string& text = _script.lines[check.line].text;

    if (++_count > MOST_DEEDS || depth > MOST_DEPTH)
    {
        _isWhole = false;
        return;
    }

    if (text.starts_with(SWITCH))
    {
        addSwitch(deeds, lines, at, values, depth);
        return;
    }

    if (addMessage(deeds, lines, at, values, depth))
    {
        return;
    }

    at++;

    if (text.starts_with(CHECK))
    {
        addCheck(deeds, check, values, depth);
        return;
    }

    if (std::ranges::contains(HEADS, text) || text == SCRIPT_END || isForRepairs(text) || isNaming(text) ||
        setValue(text, values))
    {
        return;
    }

    if (text.starts_with(LOOP))
    {
        values.x.reset();
    }

    const Words words = scriptWords(text);
    bool isLeftOut = false;
    std::string said = meaningOf(words, values, isLeftOut);

    const size_t call = said.find('(');
    const bool isOfNothing = isOfGone(said) || (call != std::string::npos && !said.substr(0, call).contains('=') &&
                                                isOfGone(std::string_view(said).substr(call + 1)));

    if (!isLeftOut && !isOfNothing && !(words.size() > 1 && words[1] == "=" && isAlways(words[0])))
    {
        addWhole(deeds, {.text = std::move(said), .line = check.line, .then = {}, .otherwise = {}});
    }
}

/// <summary>
/// "sendMessage(12,0); handleMessage;" does what case 12 has, and is said so. False for a line that is no such message.
/// </summary>
bool ScriptMeaning::addMessage(std::vector<ScriptDeed>& deeds, const Lines& lines, size_t& at, Values& values,
                               int32_t depth)
{
    const Words words = scriptWords(_script.lines[(*lines.list)[at].line].text);
    constexpr size_t ParameterAt = 4;

    if (words.size() <= ParameterAt || words[0] != SEND || words[3] != "," || at + 1 >= lines.last ||
        _script.lines[(*lines.list)[at + 1].line].text != HANDLED)
    {
        return false;
    }

    bool isLeftOut = false;
    std::string parameter = meaningOf(Words(words.begin() + ParameterAt, words.end() - 1), values, isLeftOut);
    const Lines message = messageOf(words[2], parameter);

    if (message.list == nullptr)
    {
        return false;
    }

    at += 2;
    _isWhole = _isWhole && parameter.size() <= MOST_CARRIED;
    Values inside = values;
    inside.parameter = std::move(parameter);
    std::ranges::move(deedsOf(message, inside, depth + 1), std::back_inserter(deeds));
    values.x = inside.x;
    values.point = inside.point;
    return true;
}

bool ScriptMeaning::isOfGone(std::string_view said) const
{
    constexpr std::string_view Digits = "0123456789";

    if (_numbers.isGone == nullptr || !said.starts_with('#'))
    {
        return false;
    }

    // "#4200+8" is another.
    const size_t end = (std::min)(said.find_first_not_of(Digits, 1), said.size());
    const bool isAlone = end == said.size() || said[end] == ')' || said[end] == ',';
    const std::optional<int32_t> number = isAlone ? wholeNumberOf(said.substr(1, end - 1)) : std::nullopt;
    return number.has_value() && _numbers.isGone(*number);
}

bool ScriptMeaning::leaveOutGone(std::vector<std::string>& conditions) const
{
    constexpr std::string_view Dead = "isdead(";
    constexpr std::array<std::string_view, 3> Never = {"isalive(", "iscaptured(", "not isdead("};
    // Alone: of "isalive(#896)or..." the rest may be true.
    const auto asks = [this](std::string_view condition, std::string_view what)
    {
        constexpr std::array<std::string_view, 3> Ends = {")", ")==1", ")==true"};
        return condition.starts_with(what) && isOfGone(condition.substr(what.size())) &&
               std::ranges::contains(Ends, condition.substr((std::min)(condition.find(')'), condition.size())));
    };

    if (std::ranges::any_of(
            conditions, [&](const std::string& condition)
            { return std::ranges::any_of(Never, [&](std::string_view what) { return asks(condition, what); }); }))
    {
        return false;
    }

    std::erase_if(conditions, [&](const std::string& condition) { return asks(condition, Dead); });
    return true;
}

/// <summary>
/// Leaves out that a control isn't destroyed yet: "if ((IsCaptured(x) == 1) AND (objectSide(x) <> xAlignment) AND
/// (xAlignment <> -2)) then", as a save and 1998's later maps have it, and its earlier ones without the last. The turrets of
/// one destroyed since are off already, and without it they only change sides again, unless <paramref name="does"/> turns
/// them on.
/// </summary>
void ScriptMeaning::leaveOutControlLeft(std::vector<std::string>& conditions, const std::vector<ScriptDeed>& does)
{
    constexpr std::string_view SideOf = "objectside(";
    constexpr std::string_view IsNot = ")<>";
    const auto turnsOn = [](const ScriptDeed& deed)
    { return deed.text.starts_with("setobjectactive(") && deed.text.ends_with(",true)"); };

    if (std::ranges::any_of(does, turnsOn))
    {
        return;
    }

    for (const std::string& condition : std::vector(conditions))
    {
        const size_t at = condition.find(IsNot);

        if (!condition.starts_with(SideOf) || at == std::string::npos)
        {
            continue;
        }

        if (std::ranges::contains(
                conditions, std::format("iscaptured({})==1", condition.substr(SideOf.size(), at - SideOf.size()))))
        {
            std::erase(conditions, condition.substr(at + IsNot.size()) + "<>-2");
        }
    }
}

void ScriptMeaning::addCheck(std::vector<ScriptDeed>& deeds, const ScriptCheck& check, Values& values, int32_t depth)
{
    if (_numbers.leftOut.contains(check.line))
    {
        return;
    }

    bool isPartial = false;
    std::vector<std::string> conditions = conditionsOf(_script.lines[check.line].text, values, isPartial);
    Values holds = values;

    if (!leaveOutGone(conditions))
    {
        std::ranges::move(
            deedsOf({.list = &check.otherwise, .first = 0, .last = check.otherwise.size()}, holds, depth + 1),
            std::back_inserter(deeds));
        values.x = holds.x;
        values.point = holds.point;
        return;
    }

    if (conditions.size() == 1 && partsOf(conditions.front(), "lop?").has_value())
    {
        holds.lookout = conditions.front();
        conditions.front() = LOOKOUT;
    }

    Values fails = holds;
    ScriptDeed deed{.text = {}, .line = check.line, .then = {}, .otherwise = {}, .isPartial = isPartial};
    deed.then = deedsOf({.list = &check.then, .first = 0, .last = check.then.size()}, holds, depth + 1);
    leaveOutControlLeft(conditions, deed.then);

    // One that always holds.
    if (conditions.empty())
    {
        std::ranges::move(deed.then, std::back_inserter(deeds));
        values.x = holds.x;
        values.point = holds.point;
        return;
    }

    deed.otherwise = deedsOf({.list = &check.otherwise, .first = 0, .last = check.otherwise.size()}, fails, depth + 1);

    if (holds.x != values.x || fails.x != values.x)
    {
        values.x.reset();
    }

    if (holds.point != values.point || fails.point != values.point)
    {
        values.point = {};
    }

    if (deed.then.empty() && deed.otherwise.empty())
    {
        return;
    }

    std::ranges::sort(conditions);

    for (const std::string& condition : conditions)
    {
        deed.text += (deed.text.empty() ? "if " : " & ") + condition;
    }

    addWhole(deeds, std::move(deed));
}

void ScriptMeaning::addSwitch(std::vector<ScriptDeed>& deeds, const Lines& lines, size_t& at, Values& values,
                              int32_t depth)
{
    const auto textOf = [&](size_t index) -> const std::string&
    { return _script.lines[(*lines.list)[index].line].text; };
    bool isLeftOut = false;
    ScriptDeed deed{.text = meaningOf(scriptWords(textOf(at)), values, isLeftOut),
                    .line = (*lines.list)[at].line,
                    .then = {},
                    .otherwise = {}};
    at++;

    while (_isWhole && at < lines.last && textOf(at) != SWITCH_END)
    {
        if (!textOf(at).starts_with(CASE))
        {
            addDeed(deed.then, lines, at, values, depth + 1);
            continue;
        }

        ScriptDeed one{.text = textOf(at), .line = (*lines.list)[at].line, .then = {}, .otherwise = {}};
        at++;

        while (_isWhole && at < lines.last && textOf(at) != CASE_END && textOf(at) != SWITCH_END &&
               !textOf(at).starts_with(CASE))
        {
            addDeed(one.then, lines, at, values, depth + 1);
        }

        at += at < lines.last && textOf(at) == CASE_END ? 1 : 0;
        addWhole(deed.then, std::move(one));
    }

    at += at < lines.last ? 1 : 0;
    addWhole(deeds, std::move(deed));
}

/// <summary>Whether a line only names a building, "Turret_Control_012273000 = 44680;": the others are said by its number.</summary>
bool ScriptMeaning::isNaming(const std::string& text) const
{
    const size_t equals = text.find('=');
    return equals != std::string::npos && text.find('=', equals + 1) == std::string::npos &&
           _names.contains(std::string_view(text).substr(0, equals));
}

/// <summary>
/// Takes "x = 44680;", "aPoint[0] = 128;" or "getObjectPosition(x,aPoint);" for the lines after it, which are said with it.
/// </summary>
bool ScriptMeaning::setValue(const std::string& text, Values& values)
{
    const Words words = scriptWords(text);
    bool isLeftOut = false;

    if (words.size() > 2 && words[0] == "x" && words[1] == "=")
    {
        const std::optional<int32_t> number =
            words.size() == 3 && isNumber(words[2]) ? wholeNumberOf(words[2]) : std::nullopt;
        values.x = number.value_or(0) >= MCFirstStructurePartId
                       ? buildingOf(*number)
                       : meaningOf(Words(words.begin() + 2, words.end()), values, isLeftOut);
        _isWhole = _isWhole && values.x->size() <= MOST_CARRIED;
        // "x = objectCreate(676);" does something too.
        return words[2] == BUILDING_AT || !std::ranges::contains(words, "(");
    }

    constexpr size_t PointValueAt = 5;

    if (words.size() > PointValueAt && words[0] == POINT_WORD && words[1] == "[" && words[3] == "]" && words[4] == "=")
    {
        const std::optional<int32_t> index = wholeNumberOf(words[2]);

        if (index.has_value() && *index >= 0 && static_cast<size_t>(*index) < values.point.size())
        {
            std::string value = meaningOf(Words(words.begin() + PointValueAt, words.end()), values, isLeftOut);
            _isWhole = _isWhole && value.size() <= MOST_CARRIED;
            values.point[static_cast<size_t>(*index)] = std::move(value);
            return !std::ranges::contains(words, "(");
        }
    }

    constexpr size_t PlaceOfLeast = 6;

    if (words.size() >= PlaceOfLeast && words[0] == "getobjectposition" && words[words.size() - 2] == POINT_WORD &&
        words[words.size() - 3] == ",")
    {
        const std::string place =
            std::format("place({})", meaningOf(Words(words.begin() + 2, words.end() - 3), values, isLeftOut));
        _isWhole = _isWhole && place.size() <= MOST_CARRIED;
        values.point = {place, place, place};
        return true;
    }

    return false;
}

/// <summary>
/// What <paramref name="condition"/> asks of a lance of the enemy's in the words that a save has for it: that all of it is
/// dead as so many of it, and that one is captured, dead or gone.
/// </summary>
std::string ScriptMeaning::groupAsked(std::string condition) const
{
    if (const auto dead = partsOf(condition, "isdead(clanstar(?))"); dead.has_value())
    {
        const auto size = _numbers.groups.find(wholeNumberOf(dead->front()).value_or(-1));
        return size != _numbers.groups.end() ? std::format("numdead(clanstar({}))>={}", dead->front(), size->second)
                                             : condition;
    }

    // "3 - NumCaptureDeadorFled(ClanStar(2)) < 3".
    const auto gone = partsOf(condition, "?-numcapturedeadorfled(clanstar(?))<?");
    return gone.has_value() && gone->front() == gone->back()
               ? std::format("numcapturedeadorfled(clanstar({}))>0", (*gone)[1])
               : condition;
}

/// <summary>
/// The conditions of a check that must all hold, without those that always do. The match's end asks for each objective of a
/// team, and is said without those that aren't read.
/// </summary>
std::vector<std::string> ScriptMeaning::conditionsOf(const std::string& text, const Values& values, bool& isPartial)
{
    const Words words = scriptWords(text);
    std::vector<Words> parts;
    std::vector<std::string> conditions;

    // Between "if" and "then".
    if (words.size() < 3 || words.size() > MOST_WORDS)
    {
        parts.push_back(words);
    }
    else
    {
        splitConditions(std::span(words).subspan(1, words.size() - 2), parts);
    }

    // "if ((ClanVictoryLevel >= 1) AND (VictoryLevel < 3)) then", each team asked for the other's number.
    const auto countOf = [](const Words& part, size_t team)
    {
        const bool isCount = part.size() >= 3 && part[0] == COUNTS[team] && isNumber(part.back());
        return isCount ? wholeNumberOf(part.back()).value_or(-1) : -1;
    };

    if (const auto [team1, team2] = _numbers.primaries;
        parts.size() == 2 && team1 != team2 && countOf(parts[0], 1) == team1 && countOf(parts[1], 0) == team2)
    {
        parts[0].back() = std::to_string(team2);
        parts[1].back() = std::to_string(team1);
        _hasOldCounts = true;
    }

    // "if ((NOT ExitTimerSet) AND (Objective_0_Decided) AND (Objective_1_Decided)) then".
    const bool isEnd = std::ranges::contains(parts, Words{"not", "exittimerset"});

    for (const Words& part : parts)
    {
        if (part.size() == 1 && isAlways(part.front()))
        {
            continue;
        }

        bool isLeftOut = false;
        std::string said = meaningOf(part, values, isLeftOut);

        if (isLeftOut && part.size() == 1 && isEnd)
        {
            isPartial = true;
            continue;
        }

        conditions.push_back(groupAsked(std::move(said)));
    }

    // "if ((IsCaptured(x) == 1) AND (objectSide(x) == INNER_SPHERE)) then".
    if (_numbers.isPlayerAlone)
    {
        for (const std::string& condition : std::vector(conditions))
        {
            constexpr std::string_view Captured = "iscaptured(";
            constexpr std::string_view Is = ")==1";

            if (condition.starts_with(Captured) && condition.ends_with(Is))
            {
                const std::string building =
                    condition.substr(Captured.size(), condition.size() - Captured.size() - Is.size());
                std::erase(conditions, std::format("objectside({})==inner_sphere", building));
            }
        }
    }

    return conditions;
}

std::string ScriptMeaning::meaningOf(const Words& words, const Values& values, bool& isLeftOut)
{
    std::string said;

    for (size_t at = 0; at < words.size();)
    {
        at = addWord(said, words, at, values, isLeftOut);

        if (_said + said.size() > MOST_SAID)
        {
            _isWhole = false;
            break;
        }
    }

    // A save gives the side of a building without a row by its number (sidesOfTaken), and the maps' scripts by its name.
    constexpr std::array<std::pair<std::string_view, std::string_view>, 3> Sides = {
        {{",-1)", ",clan)"}, {",0)", ",neutral)"}, {",1)", ",inner_sphere)"}}};

    for (const auto& [number, name] : Sides)
    {
        if (said.starts_with(SIDE_CHANGE) && said.ends_with(number))
        {
            said.replace(said.size() - number.size(), number.size(), name);
        }
    }

    _said += said.size();
    return said;
}

/// <summary>Adds to <paramref name="said"/> what the word at <paramref name="at"/> stands for; returns the next one.</summary>
size_t ScriptMeaning::addWord(std::string& said, const Words& words, size_t at, const Values& values, bool& isLeftOut)
{
    const std::string& word = words[at];
    const auto wordAt = [&words](size_t index) -> std::string_view
    { return index < words.size() ? std::string_view(words[index]) : std::string_view(); };
    const auto isWord = [](char letter) { return isName({&letter, 1}) || isNumber({&letter, 1}); };
    const auto add = [&](const std::string& text)
    { said += (!said.empty() && !text.empty() && isWord(said.back()) && isWord(text.front()) ? " " : "") + text; };

    if (isNumber(word))
    {
        const std::optional<int32_t> number = wholeNumberOf(word);
        const bool isBuilding = at > 0 && words[at - 1] == "(" && number.value_or(0) >= MCFirstStructurePartId;
        add(isBuilding ? buildingOf(*number) : plainNumber(word));
        return at + 1;
    }

    if (!isName(word))
    {
        add(word);
        return at + 1;
    }

    if (const std::optional<std::string> flag = flagOf(word, isLeftOut); flag.has_value())
    {
        add(*flag);
        return at + 1;
    }

    if (word == "x" && values.x.has_value())
    {
        add(*values.x);
        return at + 1;
    }

    if (word == "msgparams" && values.parameter.has_value())
    {
        add(std::format("{}{}{}", SENT_START, *values.parameter, SENT_END));
        return at + 1;
    }

    if (partsOf(word, "lop?").has_value() && (values.lookout == word || values.lookout == EVERY_LOOKOUT))
    {
        add(std::string(LOOKOUT));
        return at + 1;
    }

    if (word == POINT_WORD)
    {
        const std::string point = pointOf(values);

        if (point.empty())
        {
            add(word);
            return at + 1;
        }

        const bool isPart = wordAt(at + 1) == "[" && wordAt(at + 3) == "]";
        add(isPart ? std::format("{}.{}", point, wordAt(at + 2)) : point);
        return at + (isPart ? 4 : 1);
    }

    if (wordAt(at + 1) == "[" && wordAt(at + 3) == "]" && (word == "mechbays" || word == "vehiclebays"))
    {
        add(word + "[]");
        return at + 4;
    }

    if (wordAt(at + 1) == "(")
    {
        size_t next = at + 2;

        if (word == "checkobjectivestatus" || word == "setobjectivestatus")
        {
            add(std::format("{}({}", word, objectiveOf(std::string(wordAt(next)), isLeftOut)));
            return next + 1;
        }

        // Where a marker is has a note of its own (MissionReadBack.cpp): a save puts it on the target.
        if (word == "setobjectivepos")
        {
            add(std::format("{}({})", word, objectiveOf(std::string(wordAt(next)), isLeftOut)));
            return words.size();
        }

        if (word == BUILDING_AT)
        {
            std::array<int32_t, 3> place = {};

            for (int32_t& part : place)
            {
                part = numberAt(words, next).value_or(0);
                next += wordAt(next) == "," ? 1 : 0;
            }

            // Past any map's: the largest has 144.
            constexpr int32_t MostBlocks = 1000;
            const bool isPlace = place[0] >= 0 && place[0] < MostBlocks && place[1] >= 0 &&
                                 place[1] < MCMapBlockTiles && place[2] >= 0 && place[2] < MCStructurePartIdsPerTile;
            add(isPlace && wordAt(next) == ")" ? buildingOf(MCStructurePartId(place[0], place[1], place[2])) : word);
            return isPlace && wordAt(next) == ")" ? next + 1 : at + 1;
        }

        // "inHotSpot(CLAN_FORCE,5013,-1301,200)".
        if (word == "inhotspot" && wordAt(at + 3) == ",")
        {
            next = at + 4;
            const std::optional<int32_t> x = numberAt(words, next);
            next += wordAt(next) == "," ? 1 : 0;
            const std::optional<int32_t> y = x.has_value() ? numberAt(words, next) : std::nullopt;

            if (y.has_value())
            {
                add(std::format("{}({},at[{}]", word, words[at + 2], _numbers.place(*x, *y)));
                return next;
            }
        }
    }

    if (const auto count = std::ranges::find(COUNTS, word); count != COUNTS.end())
    {
        // "VictoryLevel >= 3", the number of all there are.
        const size_t sign = wordAt(at + 2) == "=" ? 2 : 1;
        const bool isAsked = wordAt(at + 1) == ">" || wordAt(at + 1) == "<";
        const int32_t all = _numbers.primaries[static_cast<size_t>(count - COUNTS.begin())];

        if (isAsked && wholeNumberOf(wordAt(at + 1 + sign)) == std::optional(all))
        {
            add(std::format("{}{}{}{}", word, wordAt(at + 1), sign == 2 ? "=" : "", ALL));
            return at + 2 + sign;
        }
    }

    // A building's name, or what the script keeps of it: "Turret_Control_012273000Alignment".
    for (const std::string_view ending : {"", "alignment", "triptime"})
    {
        if (word.size() > ending.size() && word.ends_with(ending))
        {
            const auto name = _names.find(std::string_view(word).substr(0, word.size() - ending.size()));

            if (name != _names.end())
            {
                add(std::format("#{}{}{}", name->second, ending.empty() ? "" : ".", ending));
                return at + 1;
            }
        }
    }

    // A text of the game's that names a building: "LOCAL_TURRET_POWER" is 857.
    if (const std::optional<int32_t> text = gameTextOf(buildingLabelOf(word).value_or(std::string())); text.has_value())
    {
        add(std::to_string(*text));
        return at + 1;
    }

    add(word);
    return at + 1;
}

std::string ScriptMeaning::buildingOf(int32_t number) const
{
    return std::format("#{}", _numbers.building(number));
}

std::string ScriptMeaning::objectiveOf(const std::string& number, bool& isLeftOut) const
{
    const std::optional<int32_t> index = isNumber(number) ? wholeNumberOf(number) : std::nullopt;

    if (!index.has_value() || static_cast<size_t>(*index) >= _numbers.objectives.size())
    {
        return number;
    }

    const std::string& name = _numbers.objectives[static_cast<size_t>(*index)];
    isLeftOut = isLeftOut || name.empty();
    return name;
}

/// <summary>The place the point's values are, "at[120,64]"; empty when they aren't known.</summary>
std::string ScriptMeaning::pointOf(const Values& values) const
{
    const auto& [x, y, height] = values.point;

    if (!x.has_value() || !y.has_value())
    {
        return {};
    }

    if (x->starts_with("place(") && x == y && x == height)
    {
        return *x;
    }

    const std::string above = height == std::optional<std::string>("0") ? "" : "," + height.value_or("?");
    const std::optional<int32_t> column = wholeNumberOf(*x);
    const std::optional<int32_t> row = wholeNumberOf(*y);

    return column.has_value() && row.has_value() ? std::format("at[{}{}]", _numbers.place(*column, *row), above)
                                                 : std::format("at({},{}{})", *x, *y, above);
}

/// <summary>A flag of an objective, or of an action of one, as both scripts have it; none for another word.</summary>
std::optional<std::string> ScriptMeaning::flagOf(const std::string& word, bool& isLeftOut) const
{
    if (!word.starts_with("obj"))
    {
        return std::nullopt;
    }

    if (const auto decided = partsOf(word, "objective_?_decided"); decided.has_value())
    {
        return std::format("objective_{}_decided", objectiveOf(decided->front(), isLeftOut));
    }

    const auto action = partsOf(word, "obj_?_action_?_success");

    if (!action.has_value())
    {
        return std::nullopt;
    }

    const auto actions = _actions.find(action->front());
    const auto place = actions != _actions.end() ? actions->second.find(wholeNumberOf(action->back()).value_or(0))
                                                 : decltype(actions->second.cend())();
    const bool isThere = actions != _actions.end() && place != actions->second.end();
    return std::format("obj_{}_action_{}_success", objectiveOf(action->front(), isLeftOut),
                       isThere ? place->second : 0);
}

ScriptDifferences scriptDifferences(const std::vector<ScriptDeed>& first, const std::vector<ScriptDeed>& second)
{
    ScriptDifferences differences;
    compare(first, second, nullptr, nullptr, differences);
    return differences;
}

bool isSetAgain(const ScriptDeed& deed, const ScriptDeed& part)
{
    const auto isLine = [](const ScriptDeed& one) { return one.then.empty() && one.otherwise.empty(); };
    const std::string_view text = deed.text;
    const std::optional<Setting> setting = settingOf(text);

    if (part.text != START || !isLine(deed) || !setting.has_value() ||
        !std::ranges::contains(SETTERS, text.substr(0, text.find('('))))
    {
        return false;
    }

    return std::ranges::any_of(part.then,
                               [&](const ScriptDeed& other)
                               {
                                   const std::optional<Setting> later = settingOf(other.text);
                                   return isLine(other) && other.line > deed.line && later.has_value() &&
                                          later->what == setting->what;
                               });
}

bool undoEachOther(const ScriptDeed& one, const ScriptDeed& other)
{
    const Effects first = effectsOf(one);
    const Effects second = effectsOf(other);
    return std::ranges::any_of(
        first.sets,
        [&](const auto& setting)
        {
            const auto& [what, values] = setting;
            const auto found = second.sets.find(what);
            return found != second.sets.end() &&
                   (values != found->second ||
                    (values.size() > 1 && (first.lasting.contains(what) || second.lasting.contains(what))));
        });
}

ScriptOrder orderOfCarried(const std::vector<ScriptDeed>& first, const std::vector<ScriptDeed>& second,
                           const std::set<size_t>& carried, const std::function<bool(std::string_view)>& isScratch)
{
    const std::span<const ScriptDeed> own = passOf(first);
    const std::span<const ScriptDeed> saved = passOf(second);
    const auto end = std::ranges::find(saved.rbegin(), saved.rend(), FRAME_END, &ScriptDeed::text);
    const auto frame = static_cast<size_t>(saved.rend() - end);
    // By key, the places of the second's own checks, the first of them last.
    std::unordered_map<uint64_t, std::vector<size_t>> places;

    for (size_t at = saved.size(); at-- > frame;)
    {
        places[saved[at].key].push_back(at);
    }

    ScriptOrder order;
    // By name, what each function of the script's does, with those before it that it calls.
    std::map<std::string_view, Effects> functions;
    size_t looked = 0;
    const auto wholeEffectsOf = [&](const ScriptDeed& deed)
    {
        Effects effects = effectsOf(deed);

        for (const std::string_view word : std::set(effects.asks))
        {
            const auto function = functions.find(word);

            if (function == functions.end())
            {
                continue;
            }

            const Effects& inside = function->second;
            looked += inside.sets.size() + inside.asks.size();
            order.isWhole = order.isWhole && looked <= MOST_DEEDS;

            if (order.isWhole)
            {
                addSettings(inside.sets, effects.sets);
                effects.asks.insert(inside.asks.begin(), inside.asks.end());
            }
        }

        std::erase_if(effects.sets, [&isScratch](const auto& setting) { return isScratch(setting.first); });
        return effects;
    };

    for (const ScriptDeed& part : first)
    {
        if (part.text.starts_with(FUNCTION))
        {
            // "finish" of "function finish(integer outcome)": what a line calls it by.
            const std::string_view head = std::string_view(part.text).substr(FUNCTION.size());
            functions.emplace(head.substr(0, head.find_first_of("(: ")), wholeEffectsOf(part));
        }
    }

    std::vector<std::optional<size_t>> placeOf(own.size());
    std::vector<bool> isPaired(saved.size());

    for (size_t at = 0; at < own.size(); at++)
    {
        const auto found = hasLineOf(own[at], carried) ? places.end() : places.find(own[at].key);

        if (found != places.end() && !found->second.empty())
        {
            placeOf[at] = found->second.back();
            isPaired[found->second.back()] = true;
            found->second.pop_back();
        }
    }

    // What a save's checks do that came before the deed looked at, or that the script doesn't have.
    Settings undoing;
    std::set<std::string_view> changed;
    const auto addBefore = [&](const ScriptDeed& deed)
    {
        const Effects effects = effectsOf(deed);
        addSettings(effects.lasting, undoing);
        std::ranges::copy(effects.sets | std::views::keys, std::inserter(changed, changed.end()));
    };

    std::set<std::string_view> setEachPass = {RESULT};

    for (size_t at = 0; at < saved.size(); at++)
    {
        if (at < frame)
        {
            std::ranges::copy(effectsOf(saved[at]).sets | std::views::keys,
                              std::inserter(setEachPass, setEachPass.end()));
        }
        else if (!isPaired[at])
        {
            addBefore(saved[at]);
        }
    }

    std::vector<size_t> last;
    Settings setLast;

    for (size_t at = 0; at < own.size(); at++)
    {
        if (placeOf[at].has_value())
        {
            addBefore(saved[*placeOf[at]]);
        }
        else if (hasLineOf(own[at], carried))
        {
            const Effects effects = wholeEffectsOf(own[at]);
            const auto isForPass = [&](std::string_view thing)
            { return setEachPass.contains(thing) && changed.contains(thing); };

            if (haveTwoValues(effects.sets, undoing) || haveTwoValues(effects.sets, setLast) ||
                std::ranges::any_of(effects.asks, isForPass))
            {
                addSettings(effects.sets, setLast);
                last.push_back(at);
                order.last.push_back(&own[at]);
            }
        }
    }

    Settings after;

    for (size_t at = own.size(); at-- > 0;)
    {
        if (placeOf[at].has_value())
        {
            addSettings(effectsOf(own[at]).lasting, after);
        }
        else if (!last.empty() && last.back() == at)
        {
            last.pop_back();

            if (haveTwoValues(wholeEffectsOf(own[at]).sets, after))
            {
                order.misplaced.push_back(&own[at]);
            }
        }
    }

    std::ranges::reverse(order.misplaced);
    return order;
}
