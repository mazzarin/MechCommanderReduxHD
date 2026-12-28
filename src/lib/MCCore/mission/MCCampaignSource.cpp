// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "mission/MCCampaignSource.h"

#include "mission/MCMissionFields.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <expected>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <utility>

using namespace MCMissionFields;

namespace
{
    constexpr std::string_view FormatKey = "format";
    constexpr std::string_view NameKey = "name";
    constexpr std::string_view SummaryKey = "summary";
    constexpr std::string_view MissionsKey = "missions";
    constexpr std::string_view OperationsKey = "operations";
    /// <summary>What a list of missions looks like, for one who has written something else.</summary>
    constexpr std::string_view MissionsExample = R"("missions": ["the first mission", "the next mission"])";

    /// <summary>The mistakes of a text, and how many of them are about something the campaign read has all the same.</summary>
    class MCCampaignMistakes
    {
    public:
        explicit MCCampaignMistakes(const MCFieldReader& reader) : _reader(reader) {}

        /// <summary>What the text says at <paramref name="start"/> isn't in the campaign as it is there.</summary>
        void Lost(size_t start, const std::string& what) const { _reader.Mistake(start, what); }

        /// <summary>What's wrong there is in the campaign too, for whoever has it to put right.</summary>
        void Kept(size_t start, const std::string& what)
        {
            _reader.Mistake(start, what);
            _kept++;
        }

        size_t KeptCount() const { return _kept; }

    private:
        const MCFieldReader& _reader;
        size_t _kept = 0;
    };

    /// <summary>The missions and operations of a campaign's text, read into a reading.</summary>
    class MCOperationsReader
    {
    public:
        MCOperationsReader(MCCampaignMistakes& mistakes, MCCampaignReading& reading, std::string_view text)
            : _mistakes(mistakes), _reading(reading), _text(text)
        {
        }

        void Missions(const MCJsonNode& list)
        {
            if (!list.Value.is_array())
            {
                _mistakes.Lost(list.Start,
                               std::format("{} must be a list in [ ]: write {}", Quoted(MissionsKey), MissionsExample));
                return;
            }

            if (list.Items.empty())
            {
                _mistakes.Kept(list.Start, std::format("{} is empty: write {}", Quoted(MissionsKey), MissionsExample));
                return;
            }

            // Names one after another are an operation, and a list among them is one of its own.
            bool isInRun = false;

            for (const MCJsonNode& item : list.Items)
            {
                if (!item.Value.is_array())
                {
                    if (!isInRun)
                    {
                        Operations().emplace_back();
                    }

                    isInRun = true;
                    Mission(item);
                    continue;
                }

                isInRun = false;
                Operations().emplace_back();

                if (item.Items.empty())
                {
                    _mistakes.Kept(item.Start, "an operation, a list in [ ], has no missions");
                }

                std::ranges::for_each(item.Items, [this](const MCJsonNode& mission) { Mission(mission); });
            }
        }

        void Names(const MCJsonNode& list)
        {
            if (!list.Value.is_array())
            {
                _mistakes.Lost(list.Start, std::format("{} must be a list of names in [ ]", Quoted(OperationsKey)));
                return;
            }

            for (size_t i = 0; i < list.Items.size(); i++)
            {
                const MCJsonNode& item = list.Items[i];

                if (!item.Value.is_string())
                {
                    _mistakes.Lost(item.Start, std::format("{} must hold names in \"", Quoted(OperationsKey)));
                    continue;
                }

                const auto name = item.Value.get<std::string>();

                if (const std::string mistake = MCCampaignLineMistake(name, MCCampaignLimit::Name); !mistake.empty())
                {
                    _mistakes.Kept(item.Start, std::format("the name of operation {} {}", i + 1, mistake));
                }

                if (i < Operations().size())
                {
                    Operations()[i].Name = name;
                }
            }

            if (const size_t there = Operations().size(); list.Items.size() > there)
            {
                _mistakes.Lost(list.Items[there].Start,
                               std::format("{} has {} names, and {} has {} {}: put the missions of an operation in [ ]",
                                           Quoted(OperationsKey), list.Items.size(), Quoted(MissionsKey), there,
                                           there == 1 ? "operation" : "operations"));
            }
        }

    private:
        std::vector<MCCampaignOperation>& Operations() { return _reading.Campaign.Operations; }

        void Mission(const MCJsonNode& item)
        {
            const std::string name = item.Value.is_string() ? Lower(item.Value.get<std::string>()) : std::string();

            if (name.empty())
            {
                _mistakes.Lost(item.Start,
                               std::format("{} must hold the names of missions in \"", Quoted(MissionsKey)));
                return;
            }

            const std::vector<std::string> before = MCCampaignMissions(Operations());

            if (const auto same = std::ranges::find(before, name); same != before.end())
            {
                const auto place = static_cast<size_t>(same - before.begin());
                _mistakes.Lost(item.Start, std::format("{} is in the campaign twice: it's in line {} too", Quoted(name),
                                                       _reading.MissionPlaces[place].Line));
                return;
            }

            if (before.size() == MCCampaignLimit::Missions)
            {
                _mistakes.Kept(item.Start, std::format("a campaign may have {} missions", MCCampaignLimit::Missions));
            }

            Operations().back().Missions.push_back(name);
            _reading.MissionPlaces.push_back(MCJsonText::PlaceOf(_text, item.Start));
        }

        MCCampaignMistakes& _mistakes;
        MCCampaignReading& _reading;
        std::string_view _text;
    };

    void ReadMembers(MCFieldReader& reader, MCCampaignMistakes& mistakes, MCCampaignReading& reading,
                     std::string_view text)
    {
        const auto line = [&reader, &mistakes](std::string_view key, std::string& value, size_t most)
        {
            reader.Own(key, MCNeed::May,
                       [&](const MCJsonNode& node)
                       {
                           if (!node.Value.is_string())
                           {
                               mistakes.Lost(node.Start, std::format("{} must be a text in \"", Quoted(key)));
                               return;
                           }

                           value = node.Value.get<std::string>();

                           if (const std::string mistake = MCCampaignLineMistake(value, most); !mistake.empty())
                           {
                               mistakes.Kept(node.Start, std::format("{} {}", Quoted(key), mistake));
                           }
                       });
        };

        line(NameKey, reading.Campaign.Name, MCCampaignLimit::Name);
        line(SummaryKey, reading.Campaign.Summary, MCCampaignLimit::Summary);
        MCOperationsReader operations(mistakes, reading, text);
        reader.Own(MissionsKey, MCNeed::May, [&operations](const MCJsonNode& list) { operations.Missions(list); });
        reader.Own(OperationsKey, MCNeed::May, [&operations](const MCJsonNode& list) { operations.Names(list); });
    }

    /// <summary>How an old text writes what its campaign still has; empty without one.</summary>
    class MCOldWords
    {
    public:
        MCOldWords() = default;

        explicit MCOldWords(const MCOrderedJson& text)
        {
            if (!text.contains(MissionsKey))
            {
                return;
            }

            for (const MCOrderedJson& item : text[MissionsKey])
            {
                if (item.is_string())
                {
                    _spelled.emplace(Lower(item.get<std::string>()), item);
                    _inRuns.insert(Lower(item.get<std::string>()));
                    continue;
                }

                for (const MCOrderedJson& mission : item)
                {
                    _spelled.emplace(Lower(mission.get<std::string>()), mission);
                }
            }
        }

        /// <summary>A mission's name, in the text's own letters.</summary>
        MCOrderedJson Spelled(const std::string& mission) const
        {
            const auto known = _spelled.find(mission);
            return known != _spelled.end() ? known->second : MCOrderedJson(mission);
        }

        /// <summary>Whether <paramref name="operation"/> was names one after another, not a list of its own.</summary>
        bool IsRun(const MCCampaignOperation& operation) const
        {
            const auto known = std::ranges::find_if(operation.Missions, [this](const std::string& mission)
                                                    { return _spelled.contains(mission); });
            return known != operation.Missions.end() && _inRuns.contains(*known);
        }

    private:
        std::map<std::string, MCOrderedJson> _spelled;
        std::set<std::string> _inRuns;
    };

    /// <summary>The missions of <paramref name="campaign"/> as a text has them, an operation in [ ] or not.</summary>
    MCOrderedJson MissionsJson(const MCCampaignSource& campaign, const MCOldWords& old)
    {
        MCOrderedJson missions = MCOrderedJson::array();
        const std::vector<MCCampaignOperation>& operations = campaign.Operations;
        // Two runs, one after the other, would read as one operation.
        bool isAfterRun = false;

        for (const MCCampaignOperation& operation : operations)
        {
            const bool isOnly = operations.size() == 1 && (!operation.Missions.empty() || operation.Name.empty());
            const bool isRun = isOnly || (!isAfterRun && old.IsRun(operation));
            MCOrderedJson names = MCOrderedJson::array();
            std::ranges::transform(operation.Missions, std::back_inserter(names),
                                   [&old](const std::string& mission) { return old.Spelled(mission); });

            if (isRun)
            {
                std::ranges::copy(names, std::back_inserter(missions));
            }
            else
            {
                missions.push_back(std::move(names));
            }

            isAfterRun = isRun;
        }

        return missions;
    }

    /// <summary>The names of its operations: none after the last that has one.</summary>
    MCOrderedJson NamesJson(const std::vector<MCCampaignOperation>& operations)
    {
        MCOrderedJson names = MCOrderedJson::array();
        const auto last = std::ranges::find_if(operations.rbegin(), operations.rend(),
                                               [](const MCCampaignOperation& one) { return !one.Name.empty(); });
        std::ranges::transform(operations.begin(), last.base(), std::back_inserter(names), &MCCampaignOperation::Name);
        return names;
    }

    /// <summary>
    /// What <paramref name="campaign"/>'s text says; what it says as <paramref name="before"/> did, it says in the words of
    /// that one's text, <paramref name="old"/>.
    /// </summary>
    MCOrderedJson JsonOf(const MCCampaignSource& campaign, const MCCampaignSource& before, const MCOrderedJson& old)
    {
        MCOrderedJson json = MCOrderedJson::object();
        // A member the old text has stays in it while it says the same, and one that says nothing is left out.
        const auto put = [&json, &old](std::string_view key, bool isSame, bool isNeeded, const auto& value)
        {
            if (isSame && old.contains(key))
            {
                json[key] = old[key];
            }
            else if (isNeeded)
            {
                json[key] = value();
            }
        };

        const auto missionsOf = [](const MCCampaignSource& source)
        {
            std::vector<std::vector<std::string>> missions;
            std::ranges::transform(source.Operations, std::back_inserter(missions), &MCCampaignOperation::Missions);
            return missions;
        };

        const MCOrderedJson names = NamesJson(campaign.Operations);
        put(FormatKey, true, true, [] { return MCOrderedJson(MCCampaignFormat); });
        put(NameKey, campaign.Name == before.Name, true, [&] { return MCOrderedJson(campaign.Name); });
        put(SummaryKey, campaign.Summary == before.Summary, !campaign.Summary.empty(),
            [&] { return MCOrderedJson(campaign.Summary); });
        put(MissionsKey, missionsOf(campaign) == missionsOf(before), true,
            [&] { return MissionsJson(campaign, MCOldWords(old)); });
        // Names the text has for no operation, all of them empty, would be a mistake once there are fewer.
        const bool fits = !old.contains(OperationsKey) || old[OperationsKey].size() <= campaign.Operations.size();
        put(OperationsKey, fits && names == NamesJson(before.Operations), !names.empty(), [&] { return names; });
        return json;
    }
}

std::vector<std::string> MCCampaignMissions(const std::vector<MCCampaignOperation>& operations)
{
    std::vector<std::string> missions;

    for (const MCCampaignOperation& operation : operations)
    {
        std::ranges::copy(operation.Missions, std::back_inserter(missions));
    }

    return missions;
}

std::string MCCampaignLineMistake(std::string_view text, size_t most)
{
    constexpr unsigned char Delete = 0x7f;
    const std::optional<std::string> letters = MCWindows1252::BytesOf(text);

    if (!letters.has_value())
    {
        return "has a letter the game can't show";
    }

    if (letters->size() > most)
    {
        return std::format("has {} characters, and may have {}", letters->size(), most);
    }

    if (std::ranges::any_of(*letters, [](char c)
                            { return static_cast<unsigned char>(c) < ' ' || static_cast<unsigned char>(c) == Delete; }))
    {
        return "must be on one line";
    }

    if (letters->starts_with(' ') || letters->ends_with(' '))
    {
        return "starts or ends with a space";
    }

    // The game's own files give a text in quotes, and have no way to write one inside.
    return letters->contains('"') ? "can't have a \" in it" : "";
}

MCCampaignReading MCReadCampaign(std::string_view text)
{
    MCCampaignReading reading;
    const std::expected<MCJsonNode, MCTextMistake> read = MCJsonText::Read(text);

    if (!read.has_value())
    {
        reading.Mistakes.push_back(read.error());
        return reading;
    }

    // The mission's reader, which notes its mistakes in a mission's reading.
    MCMissionReading noted;
    const MCTextPlaces places(text);
    MCFieldReader reader(places, *read, "", noted);

    if (!read->Value.is_object())
    {
        reader.Mistake(read->Start, "a campaign must be { ... }");
        reading.Mistakes = std::move(noted.Mistakes);
        return reading;
    }

    int32_t format = 0;
    reader.Number(FormatKey, format, 1, INT32_MAX);

    if (format > MCCampaignFormat)
    {
        reader.Mistake(read->Find(FormatKey)->get().Start, "this campaign is from a later Redux HD: update to open it");
        reading.Mistakes = std::move(noted.Mistakes);
        return reading;
    }

    MCCampaignMistakes mistakes(reader);
    ReadMembers(reader, mistakes, reading, text);
    reader.Done();
    const std::array<std::pair<std::string_view, std::string>, 3> needed = {
        {{FormatKey, std::format("{}: {}", Quoted(FormatKey), MCCampaignFormat)},
         {NameKey, std::format("{}: \"what CAMPAIGNS calls it\"", Quoted(NameKey))},
         {MissionsKey, std::string(MissionsExample)}}};

    for (const auto& [key, example] : needed)
    {
        if (!read->Find(key).has_value())
        {
            mistakes.Kept(read->Start, std::format("{} is missing: write {}", Quoted(key), example));
        }
    }

    if (const auto name = read->Find(NameKey); name.has_value())
    {
        reading.NamePlace = MCJsonText::PlaceOf(text, name->get().Start);

        if (name->get().Value.is_string() && reading.Campaign.Name.empty())
        {
            mistakes.Kept(name->get().Start, std::format("{} is empty", Quoted(NameKey)));
        }
    }

    std::ranges::stable_sort(noted.Mistakes, {}, [](const MCTextMistake& mistake)
                             { return std::pair(mistake.At.Line, mistake.At.Column); });
    reading.Mistakes = std::move(noted.Mistakes);
    reading.IsWhole = reading.Mistakes.size() == mistakes.KeptCount();
    return reading;
}

std::string MCCampaignText(const MCCampaignSource& campaign, std::string_view old)
{
    MCCampaignSource said = campaign;

    // One operation with nothing in it and no name is a campaign without missions yet.
    if (said.Operations.size() == 1 && said.Operations.front() == MCCampaignOperation())
    {
        said.Operations.clear();
    }

    const std::expected<MCJsonNode, MCTextMistake> text = MCJsonText::Read(old);

    if (const MCCampaignReading before = MCReadCampaign(old); text.has_value() && before.IsWhole)
    {
        const MCOrderedJson now = JsonOf(said, before.Campaign, text->Value);

        std::string changed = MCJsonText::Changed(old, text->Value, now);

        if (const MCCampaignReading read = MCReadCampaign(changed); read.IsWhole && read.Campaign == said)
        {
            return changed;
        }
    }

    return MCJsonText::Written(JsonOf(said, {}, MCOrderedJson::object()));
}
