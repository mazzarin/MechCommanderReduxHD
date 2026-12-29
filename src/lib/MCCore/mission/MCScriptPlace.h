#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// Port-only (Redux HD): what the scripts the map editor writes share (mission/MCOrdersScript.h, MCEventsScript.h).

/// <summary>A place on the map, in the game's units.</summary>
struct MCScriptPlace
{
    int32_t X = 0;
    int32_t Y = 0;

    bool operator==(const MCScriptPlace&) const = default;
};

/// <summary>The scripts' names for the forces (UnitConst.abi, MisConst.abi).</summary>
namespace MCScriptForces
{
    inline constexpr std::string_view Player = "PLAYER_FORCE";
    inline constexpr std::string_view Allied = "ALLIED_FORCE";
    inline constexpr std::string_view Clan = "CLAN_FORCE";
}

/// <summary>A script's text, a line at a time, at four spaces a level.</summary>
class MCScriptText
{
public:
    void Line(int32_t level, std::string_view text);
    void Line() { Line(0, ""); }

    std::string Text() && { return std::move(_text); }

private:
    std::string _text;
};

/// <summary><paramref name="name"/> as a script's comment holds it: on one line.</summary>
std::string MCInScriptComment(std::string name);
