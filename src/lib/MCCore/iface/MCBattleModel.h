#pragma once

#include <functional>
#include <memory>
#include <vector>

class MCGameObject;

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
    /// <summary>Empties every field (a scenario's start and end).</summary>
    void Clear();

    /// <summary>
    /// What is salvaged, in the order listed: the SALVAGE page shows it, and in single player the results and the
    /// campaign take it as it is left.
    /// </summary>
    MCSalvageList Salvage;
};
