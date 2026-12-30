#include "stdafx.h"
#include "sound/MCPilotVoices.h"
#include "MCPort.h"
// xxHash, header-only: its functions inline in this file alone (the voices' lines).
#define XXH_INLINE_ALL
#include "xxhash.h"

namespace
{
    /// <summary>A callsign as the MechWarriors' files write it, and the XXH3 of the two recordings that say it.</summary>
    struct MCNamedVoice
    {
        std::string_view Callsign;
        std::array<uint64_t, 2> Lines;
    };

    /// <summary>1998's voices, PILOTA to PILOTZ, then PILOTAA to PILOTAD.</summary>
    constexpr std::array NamedVoices{
        MCNamedVoice{"BEAST", {0xef9624feaa9b0b20, 0x495d645f41fd6ce4}},
        MCNamedVoice{"HAWK", {0xf635e65206297ff1, 0xab2d74acfbb571c5}},
        MCNamedVoice{"SIREN", {0x88bf4ced009a3f6d, 0x12279eb9b509c8ee}},
        MCNamedVoice{"ROOSTER", {0x5e43d7027b229302, 0xd62b9301773b8730}},
        MCNamedVoice{"ISIS", {0xd4621749236c38bf, 0x18f0a2cf0735b234}},
        MCNamedVoice{"GUNMAN", {0x0b1dd8f5147f2307, 0xe1799269dcb6f66b}},
        MCNamedVoice{"MYSTIQUE", {0x6b67161b335c868f, 0x7ccdb272dc1e41a7}},
        MCNamedVoice{"SKATER", {0x80b34c287628ec90, 0x58a35d76fd1635f1}},
        MCNamedVoice{"SPICE", {0x9796283013aaadd7, 0xb2123b5edef9f33f}},
        MCNamedVoice{"BARON", {0x227918f920c0e2c8, 0x405a93a8708126e2}},
        MCNamedVoice{"FIEND", {0x226df82db73036c3, 0xa72e020d514da7b6}},
        MCNamedVoice{"RONIN", {0x159b9a06c512520d, 0xf4e68dbcb02adabc}},
        MCNamedVoice{"GATOR", {0xe0389772d0ad6da6, 0xcf62f03133a8aef7}},
        MCNamedVoice{"REBEL", {0x857cf49801a63247, 0x1d9881d0e096f904}},
        MCNamedVoice{"HUNTER", {0x87a79fd0f9298086, 0xfcd94ed01a48cc00}},
        MCNamedVoice{"LYNX", {0xd826766fa12f3619, 0x206780d25dfcc01c}},
        MCNamedVoice{"HITMAN", {0xc81e44ad2ad3cc15, 0xc57c55d39cdf16a6}},
        MCNamedVoice{"COUNTESS", {0x92cf0df3334f6aad, 0x24728aca9276336e}},
        MCNamedVoice{"SCARAB", {0x6977100958d9220f, 0x30eca21536a2a45d}},
        MCNamedVoice{"OUTLAW", {0x17dab833777516c6, 0xc2eb9dbaabdef989}},
        MCNamedVoice{"FALCON", {0x3e7966d6138cbbe1, 0xa7fb4d40364e29c5}},
        MCNamedVoice{"BURNOUT", {0x57faf99601352565, 0x6bb9fcbdc584758a}},
        MCNamedVoice{"GOBLIN", {0x716fe4fe9c6bf539, 0x70b1c6c5264ce1b8}},
        MCNamedVoice{"MANTIS", {0xa0933882c56f5e23, 0x0ee33ddff4d780fd}},
        MCNamedVoice{"DRAGON", {0x9f0b5c83cb161dc4, 0xa5c445f8867e9906}},
        MCNamedVoice{"BLAZE", {0x2cdfcb62ef2deb98, 0x19e210adfb0bc14d}},
        MCNamedVoice{"THUNDER", {0x319016619592ce2a, 0xdc963c44c08fb896}},
        MCNamedVoice{"PAINGOD", {0xa4fe62470b64b5fb, 0x3551c2be2753a9c2}},
        MCNamedVoice{"FIRESTORM", {0x6e29c96485e43f12, 0x9246d6462210ed87}},
        MCNamedVoice{"VIXEN", {0x7e1b1c2adcf9214f, 0x9c289f4c5d4de4ea}},
    };
}

bool MCPilotVoices::SaysAnothersCallsign(std::span<const uint8_t> line, std::string_view callsign)
{
    const uint64_t hash = XXH3_64bits(line.data(), line.size());
    const auto said = std::ranges::find_if(NamedVoices, [hash](const MCNamedVoice& voice)
                                           { return std::ranges::contains(voice.Lines, hash); });
    return said != NamedVoices.end() && !MCIEquals(said->Callsign, callsign);
}
