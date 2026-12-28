#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "mission/MCCampaignSource.h"

// Port-only (Redux HD): a campaign as the Campaign box edits it: its missions in order under their operations, one line of
// them picked, and what Add, Remove, Up, Down and New Operation do. No window and no files: CampaignDocument.h has the
// file and the checks, and CampaignDialog (Windows) and window/CampaignBox the windows.

class CampaignEdit
{
public:
    /// <summary>A line of the box's list: an operation, or a mission of it; both by their places.</summary>
    struct Line
    {
        size_t operation = 0;
        std::optional<size_t> mission;

        bool operator==(const Line&) const = default;
    };

    /// <summary>An empty campaign: there is always an operation to add a mission to.</summary>
    CampaignEdit() : CampaignEdit(MCCampaignSource()) {}
    /// <summary><paramref name="source"/>, its first line picked.</summary>
    explicit CampaignEdit(MCCampaignSource source);

    const MCCampaignSource& source() const { return _source; }
    /// <summary>Its name and summary, on a line each and without spaces around them; in UTF-8.</summary>
    void setName(const std::string& name) { _source.Name = lineOf(name); }
    void setSummary(const std::string& summary) { _source.Summary = lineOf(summary); }

    /// <summary>Whether it's one operation alone, with no name and no missions: a new campaign's.</summary>
    bool isBlank() const { return _source.Operations == std::vector<MCCampaignOperation>(1); }
    /// <summary>Each operation, and its missions after it; none while it's blank.</summary>
    std::vector<Line> lines() const;
    const Line& picked() const { return _picked; }
    /// <summary>The place of the picked line among <see cref="lines"/>.</summary>
    size_t pickedPlace() const;
    /// <summary>The place of the operation it's in, or is.</summary>
    size_t headingPlace() const { return pickedPlace() - (_picked.mission.has_value() ? *_picked.mission + 1 : 0); }
    void pick(size_t place);

    /// <summary>The name of a line's mission; none for an operation's.</summary>
    std::optional<std::string> missionAt(const Line& line) const;
    bool has(const std::string& mission) const;

    /// <summary>
    /// Adds <paramref name="missions"/>, without those it has, after the picked mission or at the end of the picked
    /// operation, and picks the last of them.
    /// </summary>
    void add(const std::vector<std::string>& missions);
    /// <summary>One operation stays.</summary>
    bool canRemove() const { return _picked.mission.has_value() || _source.Operations.size() > 1; }
    /// <summary>
    /// Takes the picked mission out, or the picked operation, whose missions then go to the one before it, or after the
    /// first.
    /// </summary>
    void remove();

    /// <summary>Which way a line moves.</summary>
    enum class Way
    {
        Up,
        Down
    };

    bool canMove(Way way) const;
    /// <summary>
    /// Moves the picked mission by one, into the next operation from an operation's end, or the picked operation with all
    /// its missions.
    /// </summary>
    void move(Way way);

    /// <summary>
    /// Has the missions after the picked one start an operation, or an empty one follow the picked operation, and picks it.
    /// </summary>
    void addOperation();
    /// <summary>The name of the operation picked, or of the one the picked mission is in; empty for its number alone.</summary>
    const std::string& operationName() const { return operation().Name; }
    void setOperationName(const std::string& name) { operation().Name = lineOf(name); }

private:
    /// <summary><paramref name="typed"/> on one line, without the spaces around it.</summary>
    static std::string lineOf(const std::string& typed);
    MCCampaignOperation& operation() { return _source.Operations[_picked.operation]; }
    const MCCampaignOperation& operation() const { return _source.Operations[_picked.operation]; }

    MCCampaignSource _source;
    Line _picked;
};
