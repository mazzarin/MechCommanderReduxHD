#pragma once

#include "MissionSettingsEdit.h"
#include "window/FormBox.h"

class MapDocument;

// Port-only (Redux HD): the boxes of a mission's settings on the systems without MFC, over MissionSettingsEdit as
// SettingsPlayerDialog, PlayerBriefingDialog, MissionDescriptionDialog and MatchMapDialogs are Windows'.

/// <summary>Whether <paramref name="command"/> opens one of a mission's boxes: these and window/ForceBoxes'.</summary>
bool isMissionBox(uint32_t command);
/// <summary>
/// Opens the box of <paramref name="command"/> for the map <paramref name="document"/> has, and puts on the map what was
/// changed once it's accepted.
/// </summary>
void openMissionBox(uint32_t command, MapDocument& document, const BoxRunner& run);

/// <summary>Mission > Settings: a side's fire support, resource points, drop weight, time limit and technology base.</summary>
class SettingsBox final : public FormBox
{
public:
    /// <summary>
    /// The settings of <paramref name="map"/>'s player, or of a match map's team 1, or its team 2 when
    /// <paramref name="isTeam2"/>; its briefing's box is shown by <paramref name="run"/>.
    /// </summary>
    SettingsBox(EditorMap& map, bool isTeam2, BoxRunner run);

    const char* file() const override { return "settings.rml"; }
    void act(const UiAct& act) override;
    void accept() override;

    const MissionSettings& settings() const { return _edit.settings(); }
    /// <summary>Whether the briefing was changed: its own OK keeps it, also when this box is cancelled.</summary>
    bool isBriefingChanged() const { return _isBriefingChanged; }

private:
    void fill() override;
    void editBriefing();

    EditorMap& _map;
    bool _isTeam2;
    BoxRunner _run;
    SettingsEdit _edit;
    bool _isBriefingChanged = false;
};

/// <summary>The briefing of a side: its title and four texts.</summary>
class BriefingBox final : public FormBox
{
public:
    explicit BriefingBox(BriefingTexts texts) : _texts(std::move(texts)) {}

    const char* file() const override { return "briefing.rml"; }
    void act([[maybe_unused]] const UiAct& act) override {}
    void accept() override;

    /// <summary>The texts, once accepted.</summary>
    const BriefingTexts& texts() const { return _texts; }

private:
    void fill() override;

    BriefingTexts _texts;
};

/// <summary>
/// Mission > Description: a match map's text for its room. Its lines are kept as the box breaks them, as Windows' does:
/// the room of 1998 shows a line as it's written, cut at its own box's edge.
/// </summary>
class DescriptionBox final : public FormBox
{
public:
    explicit DescriptionBox(CString description) : _description(std::move(description)) {}

    const char* file() const override { return "description.rml"; }
    void act([[maybe_unused]] const UiAct& act) override {}
    void accept() override;

    /// <summary>The description, once accepted.</summary>
    const CString& description() const { return _description; }

private:
    void fill() override;
    /// <summary>A line as the box shows it, and whether the next goes on with it.</summary>
    struct Line
    {
        std::string text;
        bool goesOn = false;
    };

    std::vector<Line> lines() const;

    CString _description;
};

/// <summary>Mission > Third Side: its name and whom it fights.</summary>
class ThirdSideBox final : public FormBox
{
public:
    explicit ThirdSideBox(MCThirdSide side) : _side(std::move(side)), _fights(thirdSideFights(_side)) {}

    const char* file() const override { return "third-side.rml"; }
    void act(const UiAct& act) override;
    void accept() override;

    /// <summary>The side, once accepted.</summary>
    const MCThirdSide& side() const { return _side; }

private:
    void fill() override;

    MCThirdSide _side;
    int32_t _fights;
};

/// <summary>Mission > Time Limit: the match's, in minutes.</summary>
class TimeLimitBox final : public FormBox
{
public:
    explicit TimeLimitBox(long seconds) : _seconds(seconds) {}

    const char* file() const override { return "time-limit.rml"; }
    void act(const UiAct& act) override;
    void accept() override;

    /// <summary>The time limit, once accepted.</summary>
    long seconds() const { return _seconds; }

private:
    void fill() override;

    long _seconds;
};

/// <summary>Mission > Match Options: the rows of the room's MATCH OPTIONS a map can start at a value of its own.</summary>
class MatchOptionsBox final : public FormBox
{
public:
    explicit MatchOptionsBox(std::vector<MCMapOptionValue> options) : _options(std::move(options)) {}

    const char* file() const override { return "match-options.rml"; }
    void act([[maybe_unused]] const UiAct& act) override {}
    void accept() override;

    /// <summary>What the map sets, once accepted.</summary>
    const std::vector<MCMapOptionValue>& options() const { return _options; }

private:
    void fill() override;

    std::vector<MCMapOptionValue> _options;
};
