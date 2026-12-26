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
#include <optional>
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

    /// <summary>The missions and operations of a campaign's text, read into a reading.</summary>
    class MCOperationsReader
    {
    public:
        MCOperationsReader(const MCFieldReader& reader, MCCampaignReading& reading, std::string_view text)
            : _reader(reader), _reading(reading), _text(text)
        {
        }

        void Missions(const MCJsonNode& list)
        {
            if (!list.Value.is_array() || list.Items.empty())
            {
                _reader.Mistake(list.Start, std::format("{} {}: write {}", Quoted(MissionsKey),
                                                        list.Value.is_array() ? "is empty" : "must be a list in [ ]",
                                                        MissionsExample));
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
                    _reader.Mistake(item.Start, "an operation, a list in [ ], has no missions");
                }

                std::ranges::for_each(item.Items, [this](const MCJsonNode& mission) { Mission(mission); });
            }
        }

        void Names(const MCJsonNode& list)
        {
            if (!list.Value.is_array())
            {
                _reader.Mistake(list.Start, std::format("{} must be a list of names in [ ]", Quoted(OperationsKey)));
                return;
            }

            for (size_t i = 0; i < list.Items.size(); i++)
            {
                const MCJsonNode& item = list.Items[i];

                if (!item.Value.is_string())
                {
                    _reader.Mistake(item.Start, std::format("{} must hold names in \"", Quoted(OperationsKey)));
                    continue;
                }

                const auto name = item.Value.get<std::string>();

                if (const std::string mistake = MCCampaignLineMistake(name, MCCampaignLimit::Name); !mistake.empty())
                {
                    _reader.Mistake(item.Start, std::format("the name of operation {} {}", i + 1, mistake));
                }

                if (i < Operations().size())
                {
                    Operations()[i].Name = name;
                }
            }

            if (const size_t there = Operations().size(); there > 0 && list.Items.size() > there)
            {
                _reader.Mistake(
                    list.Items[there].Start,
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
                _reader.Mistake(item.Start,
                                std::format("{} must hold the names of missions in \"", Quoted(MissionsKey)));
                return;
            }

            const std::vector<std::string> before = MCCampaignMissions(Operations());

            if (const auto same = std::ranges::find(before, name); same != before.end())
            {
                const auto place = static_cast<size_t>(same - before.begin());
                _reader.Mistake(item.Start, std::format("{} is in the campaign twice: it's in line {} too",
                                                        Quoted(name), _reading.MissionPlaces[place].Line));
                return;
            }

            if (before.size() == MCCampaignLimit::Missions)
            {
                _reader.Mistake(item.Start, std::format("a campaign may have {} missions", MCCampaignLimit::Missions));
            }

            Operations().back().Missions.push_back(name);
            _reading.MissionPlaces.push_back(MCJsonText::PlaceOf(_text, item.Start));
        }

        const MCFieldReader& _reader;
        MCCampaignReading& _reading;
        std::string_view _text;
    };

    void ReadMembers(MCFieldReader& reader, MCCampaignReading& reading, std::string_view text)
    {
        const auto line = [&reader](std::string_view key, std::string& value, size_t most)
        {
            reader.Own(key, MCNeed::May,
                       [&](const MCJsonNode& node)
                       {
                           if (!node.Value.is_string())
                           {
                               reader.Mistake(node.Start, std::format("{} must be a text in \"", Quoted(key)));
                               return;
                           }

                           value = node.Value.get<std::string>();

                           if (const std::string mistake = MCCampaignLineMistake(value, most); !mistake.empty())
                           {
                               reader.Mistake(node.Start, std::format("{} {}", Quoted(key), mistake));
                           }
                       });
        };

        line(NameKey, reading.Campaign.Name, MCCampaignLimit::Name);
        line(SummaryKey, reading.Campaign.Summary, MCCampaignLimit::Summary);
        MCOperationsReader operations(reader, reading, text);
        reader.Own(MissionsKey, MCNeed::May, [&operations](const MCJsonNode& list) { operations.Missions(list); });
        reader.Own(OperationsKey, MCNeed::May, [&operations](const MCJsonNode& list) { operations.Names(list); });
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

    ReadMembers(reader, reading, text);
    reader.Done();
    const std::array<std::pair<std::string_view, std::string>, 3> needed = {
        {{FormatKey, std::format("{}: {}", Quoted(FormatKey), MCCampaignFormat)},
         {NameKey, std::format("{}: \"what CAMPAIGNS calls it\"", Quoted(NameKey))},
         {MissionsKey, std::string(MissionsExample)}}};

    for (const auto& [key, example] : needed)
    {
        if (!read->Find(key).has_value())
        {
            reader.Mistake(read->Start, std::format("{} is missing: write {}", Quoted(key), example));
        }
    }

    if (const auto name = read->Find(NameKey); name.has_value())
    {
        reading.NamePlace = MCJsonText::PlaceOf(text, name->get().Start);

        if (name->get().Value.is_string() && reading.Campaign.Name.empty())
        {
            reader.Mistake(name->get().Start, std::format("{} is empty", Quoted(NameKey)));
        }
    }

    std::ranges::stable_sort(noted.Mistakes, {}, [](const MCTextMistake& mistake)
                             { return std::pair(mistake.At.Line, mistake.At.Column); });
    reading.Mistakes = std::move(noted.Mistakes);
    return reading;
}
