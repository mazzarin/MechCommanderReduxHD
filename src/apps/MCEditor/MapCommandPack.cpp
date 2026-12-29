#include "stdafx.h"
#include "MapCommandParts.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "MapPack.h"
#include "platform/MCUtf8Path.h"

#include <format>

// The map command's packages (logistics/MCMapPackage.h, logistics/MCAddedMaps.h): one written of a map, and those of the
// game's Maps folder added, listed and removed, which needs none of the editor's own files.

namespace
{
    using MCAddedMaps::MCMap;
    using MCMapPackage::MCKind;
    using MCMapPackage::MCList;

    constexpr uint64_t KILOBYTE = 1024;

    std::filesystem::path& playerFolder()
    {
        static std::filesystem::path folder;
        return folder;
    }

    MCAddedMaps::MCPlaces gamePlaces()
    {
        MCAddedMaps::MCPlaces places = editorPlaces();
        places.User = playerFolder();
        return places;
    }

    std::filesystem::path pathFrom(const CommandOptions& options, const std::string& file)
    {
        return (options.startFolder / std::filesystem::path(std::u8string(file.begin(), file.end())))
            .lexically_normal();
    }

    std::string pathText(const std::filesystem::path& path)
    {
        const std::u8string text = path.generic_u8string();
        return {text.begin(), text.end()};
    }

    std::string_view kindOf(const MCList& list)
    {
        return list.Facts.Kind == MCKind::Campaign ? "campaign"
               : list.Facts.Kind == MCKind::Match  ? "match map"
                                                   : "single-player mission";
    }

    /// <summary>A package's facts in the reports: what its map.json calls them.</summary>
    MCOrderedJson factsJson(const MCList& list)
    {
        const MCMapPackage::MCFacts& facts = list.Facts;
        MCOrderedJson json = {{"map", facts.File},        {"id", facts.Id},           {"name", facts.Name},
                              {"version", facts.Version}, {"authors", facts.Authors}, {"made", facts.Made},
                              {"kind", kindOf(list)},     {"needs", facts.Needs},     {"files", list.Files.size()}};

        if (facts.Kind == MCKind::Campaign)
        {
            json["missions"] = MCCampaignMissions(facts.Campaign.Operations);
        }

        return json;
    }

    /// <summary>"starfall 1.2, Night over Starfall by Wren, a match map".</summary>
    std::string factsText(const MCList& list)
    {
        const MCMapPackage::MCFacts& facts = list.Facts;
        const std::string authors = MCMapPackage::AuthorsOf(facts);
        std::string text = facts.File;

        if (!facts.Version.empty())
        {
            text += " " + facts.Version;
        }

        if (!isSameName(facts.Name, facts.File))
        {
            text += ", " + facts.Name;
        }

        return std::format("{}{}{}, a {}", text, authors.empty() ? "" : " by ", authors, kindOf(list));
    }

    /// <summary>The menu an added package is in.</summary>
    std::string_view menuOf(const MCList& list)
    {
        return list.Facts.Kind == MCKind::Campaign ? "CAMPAIGNS"
               : list.Facts.Kind == MCKind::Match  ? "CHOOSE MAP"
                                                   : "SOLO MISSIONS";
    }

    /// <summary>What a package is to say, and the file it goes to.</summary>
    struct PackTo
    {
        MapPackAsked asked;
        std::filesystem::path path;
    };

    /// <summary>
    /// What <paramref name="options"/> ask of the package of <paramref name="name"/>, with what its last one said for the
    /// rest; <paramref name="what"/> is a map or a campaign.
    /// </summary>
    CommandResult<PackTo> packToOf(const CommandOptions& options, const std::string& name, std::string_view what)
    {
        MapPackAsked asked = nextMapPack(name.c_str());
        asked.version = options.version.empty() ? asked.version : options.version;
        asked.author = options.author.empty() ? asked.author : options.author;

        if (asked.author.empty())
        {
            return std::unexpected(
                std::format("Say who made the {}: --author \"a name\". It's kept for its next packages.", what));
        }

        const std::filesystem::path path =
            pathFrom(options, options.out.empty() ? name + std::string(MCMapPackage::Extension) : options.out);

        if (!isSameName(pathText(path.extension()), MCMapPackage::Extension))
        {
            return std::unexpected(
                std::format("--out must be a {} file, not {}.", MCMapPackage::Extension, options.out));
        }

        return PackTo{.asked = std::move(asked), .path = path};
    }

    void addPacked(CommandReport& report, const MCList& packed, const std::filesystem::path& path)
    {
        std::error_code error;
        const uintmax_t bytes = std::filesystem::file_size(path, error);
        report.json = factsJson(packed);
        report.json["file"] = pathText(path);
        report.json["bytes"] = error ? 0 : bytes;
        report.text +=
            std::format("{}\n  {}, {}, {} KB\n  Whoever gets it puts it in the {} folder of the game's folder.\n",
                        pathText(path), factsText(packed), counted(packed.Files.size(), "file", "files"),
                        error ? 0 : (bytes + KILOBYTE - 1) / KILOBYTE, MCAddedMaps::Folder);
    }

    CommandReport packCampaignCommand(const CommandOptions& options)
    {
        CommandResult<CommandCampaign> campaign = readCommandCampaign(options.name);

        if (!campaign)
        {
            return CommandReport::notRun(campaign.error());
        }

        const CommandResult<PackTo> to = packToOf(options, campaign->name, "campaign");

        if (!to)
        {
            return CommandReport::notRun(to.error());
        }

        CampaignPack pack;
        openCampaignMissions(*campaign, false, [&pack](const CommandMap& mission, bool isFirst)
                             { return pack.add(mission.map(), mission.name.c_str(), isFirst); });

        if (!campaign->mistakes.empty())
        {
            CommandReport report = campaignReport(*campaign);
            report.text += "Nothing was written.\n";
            return report;
        }

        const std::expected<MCList, std::string> packed =
            pack.write(campaign->source, campaign->expansion, campaign->name.c_str(), to->asked, to->path);

        if (!packed)
        {
            return CommandReport::notRun(packed.error());
        }

        CommandReport report;
        addPacked(report, *packed, to->path);

        for (const std::string& note : campaign->notes)
        {
            report.json["notes"].push_back(note);
            report.text += std::format("  {}\n", note);
        }

        return report;
    }
}

CommandReport packCommand(const CommandOptions& options)
{
    if (isCommandCampaign(options.name))
    {
        return packCampaignCommand(options);
    }

    // Its turn is taken, as to write it: a package has the version and the id kept with the map, which another command
    // packing it would read before this one writes them.
    const CommandResult<std::unique_ptr<CommandMap>> open = openCommandMap(options.name, options.solo, true);

    if (!open)
    {
        return CommandReport::notRun(open.error());
    }

    const CString name = (*open)->name.c_str();

    if (!(*open)->own)
    {
        return CommandReport::notRun(std::format("{} isn't a map of your own, so it can't be packed.", (*open)->name));
    }

    if (const std::optional<std::string> why = whyObjectsLost(**open); why.has_value())
    {
        return CommandReport::notRun(*why);
    }

    if (const std::optional<std::string> why = whyMapNotBuilt((*open)->document.database, name); why.has_value())
    {
        return CommandReport::notRun(*why);
    }

    const CommandResult<PackTo> to = packToOf(options, (*open)->name, "map");

    if (!to)
    {
        return CommandReport::notRun(to.error());
    }

    const std::expected<MCList, std::string> packed = packMap((*open)->map(), name, to->asked, to->path);

    if (!packed)
    {
        return CommandReport::notRun(packed.error());
    }

    CommandReport report;
    addPacked(report, *packed, to->path);
    return report;
}

CommandReport addCommand(const CommandOptions& options)
{
    if (const std::optional<std::string> why = whyNotGameFolder(); why.has_value())
    {
        return CommandReport::notRun(*why);
    }

    const std::filesystem::path from = pathFrom(options, options.name);
    const MCMapPackage::MCResult<MCAddedMaps::MCAdded> added = MCAddedMaps::Add(gamePlaces(), from);

    if (!added)
    {
        return CommandReport::notRun(std::format("{} wasn't added. {}", pathText(from.filename()), added.error()));
    }

    CommandReport report;
    report.json = factsJson(added->List);
    report.json["file"] = pathText(added->At);
    report.json["was there"] = added->WasThere;
    report.text = std::format("{}{}", added->WasThere ? "It was there already: " : "Added ", factsText(added->List));

    if (added->Replaced.has_value())
    {
        report.json["replaced"] = *added->Replaced;
        report.text += std::format(", in place of version {}", *added->Replaced);
    }

    report.text += std::format("\n  {}\n", pathText(added->At));

    for (const std::filesystem::path& stayed : added->Stayed)
    {
        report.json["not removed"].push_back(pathText(stayed));
        report.text += std::format("  The other package can't be removed: {}\n", pathText(stayed));
    }

    if (!added->WasThere)
    {
        report.text += std::format("  It's in {} from the game's next start.\n", menuOf(added->List));
    }

    return report;
}

CommandReport removeCommand(const CommandOptions& options)
{
    if (const std::optional<std::string> why = whyNotGameFolder(); why.has_value())
    {
        return CommandReport::notRun(*why);
    }

    const MCMapPackage::MCResult<MCMap> removed = MCAddedMaps::Remove(editorPlaces(), options.name);

    if (!removed)
    {
        return CommandReport::notRun(removed.error());
    }

    CommandReport report;
    report.json = factsJson(removed->List);
    report.json["file"] = pathText(removed->From);
    report.text =
        std::format("Removed {}\n", removed->List.Facts.File.empty() ? removed->FileName() : factsText(removed->List));
    return report;
}

void setMapCommandPlayer(const std::filesystem::path& folder)
{
    playerFolder() = folder;
}

CommandReport listCommand(const CommandOptions&)
{
    if (const std::optional<std::string> why = whyNotGameFolder(); why.has_value())
    {
        return CommandReport::notRun(*why);
    }

    const std::vector<MCMap> maps = MCAddedMaps::In(gamePlaces());
    CommandReport report;
    report.json["folder"] = pathText(editorPlaces().Game / MCAddedMaps::Folder);
    report.json["maps"] = MCOrderedJson::array();
    report.text = maps.empty() ? std::format("No maps are added: {} has none.\n", MCAddedMaps::Folder)
                               : std::format("{} added:\n", counted(maps.size(), "map", "maps"));

    for (const MCMap& map : maps)
    {
        const bool isRead = !map.List.Facts.File.empty();
        MCOrderedJson json = isRead ? factsJson(map.List) : MCOrderedJson::object();
        json["file"] = map.FileName();
        json["in the game"] = map.Why.empty();
        report.text += std::format("  {}{}\n", isRead ? factsText(map.List) + ": " : "", map.FileName());

        if (!map.Why.empty())
        {
            json["why"] = map.Why;
            report.text += std::format("    Left out. {}\n", map.Why);
        }

        report.json["maps"].push_back(std::move(json));
    }

    return report;
}
