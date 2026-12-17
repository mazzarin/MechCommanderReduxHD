#include "stdafx.h"
#include "save/MCPlayedSettings.h"
#include "main/MCHdSettings.h"
#include "main/MCPrefs.h"

namespace
{
    constexpr std::string_view DifficultyKey = "Difficulty";

    /// <summary>A saved mission's setting, and the player's own as it was put: one changed since is the player's.</summary>
    struct MCPut
    {
        const int32_t* Setting = nullptr;
        int32_t Saved = 0;
        int32_t Own = 0;
    };

    std::vector<MCPut>& Puts()
    {
        static std::vector<MCPut> puts;
        return puts;
    }

    struct MCNamed
    {
        std::string_view Name;
        std::reference_wrapper<const int32_t> Value;
    };

    std::vector<MCNamed> Settings()
    {
        std::vector<MCNamed> settings{{.Name = DifficultyKey, .Value = GameDifficulty}};

        for (const MCHdSettings::MCSetting& setting : MCHdSettings::All())
        {
            if (setting.Gameplay)
            {
                settings.push_back({.Name = setting.Key, .Value = setting.Value});
            }
        }

        return settings;
    }
}

auto MCPlayedSettings::Of(const int32_t& setting) -> int32_t
{
    const auto put = std::ranges::find(Puts(), &setting, &MCPut::Setting);
    return put != Puts().end() && put->Own == setting ? put->Saved : setting;
}

auto MCPlayedSettings::All() -> std::vector<MCValue>
{
    std::vector<MCValue> values;
    std::ranges::transform(Settings(), std::back_inserter(values),
                           [](const MCNamed& setting) { return MCValue(setting.Name, Of(setting.Value)); });
    return values;
}

auto MCPlayedSettings::Put(std::span<const MCValue> saved) -> void
{
    Clear();

    for (const MCNamed& setting : Settings())
    {
        if (const auto value = std::ranges::find(saved, setting.Name, &MCValue::first); value != saved.end())
        {
            Puts().push_back({.Setting = &setting.Value.get(), .Saved = value->second, .Own = setting.Value});
        }
    }
}

auto MCPlayedSettings::Clear() -> void
{
    Puts().clear();
}
