#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <vector>

#include "EditorMap.h"
#include "MissionText.h"
#include "network/MCMapNeeds.h"
#include "network/MCMapPacket.h"

class MultiMap;

// Port-only (Redux HD): what the boxes of the Mission menu show, check and write, without their windows
// (SettingsPlayerDialog, PlayerBriefingDialog, MissionDescriptionDialog and MatchMapDialogs on Windows, window/MissionBoxes
// elsewhere). The starting force and the shop are MissionForceEdit's.

/// <summary>A side's numbers in its Settings box, in the order OK checks them.</summary>
enum class SettingNumber : int32_t
{
    CameraDrones,
    DropWeight,
    LargeArtillery,
    ResourcePoints,
    SensorProbes,
    SmallArtillery,
    TimeLimit,
};

inline constexpr SettingNumber SETTING_NUMBERS[] = {
    SettingNumber::CameraDrones,   SettingNumber::DropWeight,   SettingNumber::LargeArtillery,
    SettingNumber::ResourcePoints, SettingNumber::SensorProbes, SettingNumber::SmallArtillery,
    SettingNumber::TimeLimit,
};

/// <summary>The time limit box's length.</summary>
inline constexpr UINT TIME_LIMIT_DIGITS = 3;

/// <summary>A side's settings as its box changes them: a solo mission's player's, or those of a match map's team.</summary>
class SettingsEdit
{
public:
    /// <summary>
    /// The settings <paramref name="settings"/>. A match map's team has no technology base, camera drones or time limit,
    /// which is the map's (Mission > Time Limit), and a smaller drop weight.
    /// </summary>
    SettingsEdit(const MissionSettings& settings, bool isMatch) : _settings(settings), _isMatch(isMatch) {}

    bool has(SettingNumber number) const;
    bool hasTechnologyBase() const { return !_isMatch; }
    /// <summary>The number as its box shows it; the time limit in minutes.</summary>
    CString text(SettingNumber number) const;
    /// <summary>The most digits its box takes.</summary>
    UINT digits(SettingNumber number) const;
    /// <summary>Takes what is typed in its box.</summary>
    /// <returns>What to say when it can't be; nothing when it's taken.</returns>
    std::optional<CString> take(SettingNumber number, const CString& typed);
    /// <summary>Whether the technology base is the Clans', which have an Uller to sell; else the Inner Sphere's.</summary>
    bool isClan() const { return !_settings.noUller; }
    void setClan(bool isClan) { _settings.noUller = !isClan; }

    const MissionSettings& settings() const { return _settings; }

private:
    MissionSettings _settings;
    bool _isMatch;
};

/// <summary>
/// The settings of <paramref name="map"/>'s player, or of a match map's team 1, or its team 2 when
/// <paramref name="isTeam2"/>; the same for their box; and other ones in their place.
/// </summary>
MissionSettings settingsOf(const EditorMap& map, bool isTeam2);
SettingsEdit settingsEditOf(const EditorMap& map, bool isTeam2);
void putSettings(EditorMap& map, bool isTeam2, const MissionSettings& settings);
/// <summary>The same side's briefing.</summary>
MissionText& briefingOf(EditorMap& map, bool isTeam2);
/// <summary>The text its Settings box is titled with.</summary>
UINT settingsTitleOf(const EditorMap& map, bool isTeam2);

/// <summary>The longest title of a briefing.</summary>
inline constexpr int MAX_BRIEFING_TITLE = 0x80;

/// <summary>A briefing's texts as their box names them, which isn't what the dispatch's sections are called.</summary>
struct BriefingTexts
{
    CString missionTitle;
    CString objectives;
    CString description;
    CString tacticalWarnings;
    CString tacticalNotices;
};

BriefingTexts briefingTextsOf(const MissionText& text);
void putBriefing(MissionText& text, const BriefingTexts& texts);

/// <summary>The longest description of a match map its box takes.</summary>
inline constexpr UINT MAX_DESCRIPTION_TYPED = 360;

/// <summary>A match map's time limit as its box shows it, in minutes, 0 for none.</summary>
CString timeLimitText(long seconds);
/// <summary>
/// The seconds of the minutes typed, or what to say when they can't be; <paramref name="before"/> when they're the
/// minutes it has already, as a limit can have seconds that the box doesn't show.
/// </summary>
std::expected<long, CString> timeLimitTyped(const CString& typed, long before);
/// <summary>
/// The look of the message box that says <paramref name="refusal"/>, why a number typed can't be: with a warning sign, but
/// for the original's own words on a time limit too short, which have none.
/// </summary>
UINT refusalStyle(const CString& refusal);
/// <returns>Whether that's another than it had.</returns>
bool putTimeLimit(MultiMap& map, long seconds);

/// <summary>The choices of whom a third side fights, in order: both teams, then alongside team 1 and alongside team 2.</summary>
int32_t thirdSideFights(const MCThirdSide& side);
/// <summary>The third side named <paramref name="name"/>, as its mission keeps a name (MCThirdSideNameOf).</summary>
MCThirdSide thirdSideOf(const CString& name, int32_t fights);
/// <returns>Whether that's another than it had.</returns>
bool putThirdSide(MultiMap& map, const MCThirdSide& side);

/// <summary>A row of the Match Options box: an option as the room names it, and its values after the host's choice.</summary>
struct MatchOptionRow
{
    CString name;
    std::vector<CString> choices;
    size_t picked = 0;
};

/// <summary>The first rows are the match's, the others the weapons'.</summary>
inline constexpr size_t MATCH_OPTION_ROWS = 5;

/// <summary>Every row, in MCMapOptionKeys' order, with what <paramref name="set"/> sets picked.</summary>
std::vector<MatchOptionRow> matchOptionRows(const std::vector<MCMapOptionValue>& set);
/// <summary>What the map sets where row by row <paramref name="picked"/> is picked, 0 being the host's choice.</summary>
std::vector<MCMapOptionValue> matchOptionsPicked(const std::vector<size_t>& picked);
/// <returns>Whether those are others than it had.</returns>
bool putMatchOptions(MultiMap& map, const std::vector<MCMapOptionValue>& options);
