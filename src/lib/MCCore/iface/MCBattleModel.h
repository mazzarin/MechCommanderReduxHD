#pragma once

#include <functional>
#include <memory>
#include <string_view>
#include <vector>

class MCGameObject;
class MCGuiPort;

/// <summary>
/// The battle's salvage list: the salvageable objects, in the order they were added. It refers to them
/// (<c>weak_ptr</c>): one gone from the world reads as none (<see cref="LockObject"/>).
/// </summary>
class MCSalvageList
{
public:
    /// <summary>Adds <paramref name="obj"/> unless it is listed.</summary>
    /// <returns>Whether it was added.</returns>
    bool Add(std::shared_ptr<MCGameObject> obj);

    /// <summary>Removes <paramref name="obj"/>.</summary>
    /// <returns>Whether it was listed.</returns>
    bool Remove(const MCGameObject& obj);

    /// <summary>Whether <paramref name="obj"/> is listed.</summary>
    bool Contains(const MCGameObject& obj) const;

    /// <summary>Removes the objects <paramref name="drop"/> picks (it is given each one's pin, null when gone).</summary>
    void RemoveIf(const std::function<bool(const std::shared_ptr<MCGameObject>&)>& drop);

    /// <summary>Empties the list.</summary>
    void Clear() { _Objects.clear(); }

    size_t size() const { return _Objects.size(); }
    /// <summary>Object <paramref name="index"/> (null once it left the world).</summary>
    std::shared_ptr<MCGameObject> operator[](size_t index) const;
    /// <summary>The objects in order, each pinned (null for one gone from the world).</summary>
    std::vector<std::shared_ptr<MCGameObject>> Pins() const;

private:
    std::vector<std::weak_ptr<MCGameObject>> _Objects;
};

/// <summary>
/// Port-only (Redux HD): the battle's model, what the battle's interface keeps for the player whichever style draws
/// it (SPEC-menus.md, "The same play in both styles"). The controller owns it (<see cref="MCTacticalInterface::Battle"/>)
/// and clears it as each scenario starts and ends; the views read it.
/// </summary>
class MCBattleModel
{
public:
    MCBattleModel();
    /// <summary>Closes the fog (<see cref="CloseFog"/>).</summary>
    ~MCBattleModel();
    MCBattleModel(const MCBattleModel&) = delete;
    MCBattleModel& operator=(const MCBattleModel&) = delete;

    /// <summary>Empties the salvage (a scenario's start and end); the fog starts and ends with <see cref="OpenFog"/>.</summary>
    void Clear();

    /// <summary>
    /// Makes the fog port over the home side's visible bits (<paramref name="side"/> vertices square), a kept frame
    /// surface, and marks the objectives unrevealed. The tactical map opens it as it is made, and closes it as it goes.
    /// </summary>
    void OpenFog(int32_t side);
    /// <summary>Drops the fog port, the frame surface first (its pixels are the visible bits').</summary>
    void CloseFog();

    /// <summary>Draws <c>&lt;terrainPath&gt;&lt;name&gt;.gif</c>, the mission's pre-revealed parts, into the fog.</summary>
    void DrawRevealedPicture(std::string_view fileName) const;

    /// <summary>
    /// Once a pending objective with a position exists, marks every objective's area in the fog (byte 0x14, which no
    /// sight check counts as seen, over what it covers), as big as a map at <paramref name="metersPerPixel"/> draws
    /// it. Once a mission. The tactical map calls it as it updates its map page, where 1998 did it.
    /// </summary>
    void RevealObjectives(float metersPerPixel);

    /// <summary>
    /// What is salvaged, in the order listed: the SALVAGE page shows it, and in single player the results and the
    /// campaign take it as it is left.
    /// </summary>
    MCSalvageList Salvage;

    /// <summary>
    /// The home side's fog as a port: its pixels are the side's visible bits (MCTerrain::HomeVisibleBits), kept as a
    /// frame surface so that what draws into it draws on the GPU too, and the map page samples the GPU's copy.
    /// </summary>
    std::unique_ptr<MCGuiPort> FogPort;

    /// <summary>Set once the objectives' areas are marked in the fog (<see cref="RevealObjectives"/>).</summary>
    bool ObjectivesRevealed = false;
};
