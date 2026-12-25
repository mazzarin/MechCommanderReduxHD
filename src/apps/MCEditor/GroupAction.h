#pragma once

#include <memory>
#include <vector>

#include "ControlLink.h"
#include "PlaceObjectTool.h"

class MoverObject;
class Objective;
class UnitBrain;
struct CopiedGroup;

/// <summary>
/// Port-only (Redux HD): a group of objects cut from the map or pasted on it, with the control structures' links, and
/// what referred to them. One step to undo: the group goes and comes back whole.
/// </summary>
class GroupAction : public ObjectsAction
{
public:
    /// <summary>
    /// An action named <paramref name="name"/> on <paramref name="map"/> with no objects yet: a cut with
    /// <paramref name="erase"/>, else a paste.
    /// </summary>
    GroupAction(const std::string& name, EditorMap* map, bool erase);
    ~GroupAction() override;

    /// <summary>Cuts or pastes the group again.</summary>
    bool redo() override;
    /// <summary>Puts the cut group back, or takes the pasted one off.</summary>
    bool undo() override;

    /// <summary>
    /// Takes the recorded objects off the map (each like it there), after asking about each objective and each other
    /// unit's orders that refer to one.
    /// </summary>
    /// <returns>Whether they all are off the map; when an answer is No, nothing is changed.</returns>
    bool takeOff();
    /// <summary>Puts <paramref name="group"/> on the map, the only thing selected, and records it.</summary>
    /// <returns>Whether it is on the map; when a cell is taken, nothing is changed.</returns>
    bool putDown(const CopiedGroup& group);

private:
    /// <summary>An objective that went with the group, and its place among the map's.</summary>
    struct TakenObjective
    {
        size_t place;
        std::unique_ptr<Objective> objective;
    };

    /// <summary>The orders of a unit that aimed at one of the group.</summary>
    struct TakenOrders
    {
        uint32_t id;
        POINT cell;
        std::unique_ptr<UnitBrain> orders;
    };

    /// <summary>
    /// Puts the recorded objects on the map, the only things selected, with their links, and what referred to them.
    /// </summary>
    /// <returns>Whether they are on the map; when a cell is taken, nothing is changed.</returns>
    bool putBack();
    /// <summary>The map's objects the recorded ones are of.</summary>
    std::vector<EditorObject*> findOnMap() const;
    /// <summary>Takes the links of <paramref name="group"/>'s objects off the map and records them.</summary>
    void takeLinks(const std::vector<EditorObject*>& group);
    /// <summary>Puts the recorded links back.</summary>
    void restoreLinks();
    /// <summary>Gives the units whose orders aimed at the group those again, unless they have got others since.</summary>
    void restoreOrders();

    /// <summary>Whether the group is on the map.</summary>
    bool _onMap;
    /// <summary>The links of the group's control structures.</summary>
    std::list<ControlLink> _links;
    /// <summary>The links of other control structures to objects of the group, those objects only.</summary>
    std::list<ControlLink> _linksFromOthers;
    std::vector<TakenObjective> _objectives;
    std::vector<TakenOrders> _orders;
};
