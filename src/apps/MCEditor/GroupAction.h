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
/// Port-only (Redux HD): a group of objects taken off the map, as a cut's, or pasted on it, with the control structures'
/// links, and what referred to them. One step to undo: the group goes and comes back whole.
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
    /// <returns>Whether they are off the map; when an answer is No or one isn't there, nothing is changed.</returns>
    bool takeOff();
    /// <summary>Puts <paramref name="group"/> on the map, the only thing selected, and records it.</summary>
    /// <returns>Whether it is on the map; when a cell is taken, nothing is changed.</returns>
    bool putDown(const CopiedGroup& group);
    /// <summary>
    /// Puts the recorded objects on the map with their links and what referred to them: with <paramref name="select"/> the
    /// only things selected, else selected as they were.
    /// </summary>
    /// <returns>
    /// Whether they are on the map; when a cell is taken, or an objective has no room, nothing is changed.
    /// </returns>
    bool putBack(bool select);

private:
    /// <summary>An objective that went with the group, its place among the map's, and how many its side had.</summary>
    struct TakenObjective
    {
        size_t place;
        std::unique_ptr<Objective> objective;
        size_t ofSide;
    };

    /// <summary>The links of a control structure of the group, and their place among the map's.</summary>
    struct TakenLinks
    {
        size_t place;
        ControlLink links;
    };

    /// <summary>
    /// An object of the group linked to a control structure that isn't, whose links <see cref="controller"/> is like, and
    /// its place among those.
    /// </summary>
    struct TakenLinked
    {
        ControlLink controller;
        size_t place;
        LinkedStructure linked;
    };

    /// <summary>The orders of a unit that aimed at one of the group.</summary>
    struct TakenOrders
    {
        uint32_t id;
        POINT cell;
        std::unique_ptr<UnitBrain> orders;
    };

    /// <summary>Deletes the recorded objects.</summary>
    void forgetObjects();
    /// <summary>Whether each side has room for its objectives that went with the group; else the refusal says so.</summary>
    bool objectivesFit();
    /// <summary>The map's objects the recorded ones are of, in the map's order, and the place of each in its list.</summary>
    std::vector<EditorObject*> findOnMap(std::vector<size_t>& places) const;
    /// <summary>Takes the links of <paramref name="group"/>'s objects off the map and records them.</summary>
    void takeLinks(const std::vector<EditorObject*>& group);
    /// <summary>Puts the recorded links back in their places.</summary>
    void restoreLinks();
    /// <summary>Gives the units whose orders aimed at the group those again, unless they have got others since.</summary>
    void restoreOrders();

    /// <summary>
    /// The place of each recorded object in the map's list of its kind, where it goes back: the order gives the units'
    /// numbers. None before the group was taken off.
    /// </summary>
    std::vector<size_t> _places;
    std::vector<TakenLinks> _links;
    std::vector<TakenLinked> _linksFromOthers;
    std::vector<TakenObjective> _objectives;
    std::vector<TakenOrders> _orders;
};
