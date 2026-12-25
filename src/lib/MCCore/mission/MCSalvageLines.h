#pragma once

// Port-only (the mission results in CLASSIC): what was salvaged, in 1998's words: each wreck by its name with what came
// off it under it. The battle's SALVAGE page and CLASSIC's results write these lines, so both say the same.

class MCGameObject;

namespace MCSalvageLines
{
    /// <summary>What a line is: a co-op player's name, a wreck's, a weapon aboard it, a part, an empty line.</summary>
    enum class MCKind : uint8_t
    {
        Player,
        Wreck,
        Weapon,
        Part,
        Blank
    };

    struct MCLine
    {
        MCKind Kind = MCKind::Blank;
        std::string Text;
    };

    /// <summary>
    /// The lines of <paramref name="object"/>, an empty one last: a 'Mech with its undamaged weapons, then its sensor if
    /// undamaged; a vehicle or a building; each with the parts it holds. None for anything else.
    /// </summary>
    std::vector<MCLine> Of(MCGameObject& object);

    /// <summary>The line of <paramref name="count"/> of component <paramref name="id"/>, under a name.</summary>
    MCLine Part(uint8_t id, int32_t count);
}
