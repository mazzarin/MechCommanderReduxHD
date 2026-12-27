#pragma once

#include <cstdint>
#include <vector>

class EditorMap;
class EditorObject;

/// <summary>
/// Port-only (Redux HD): what a building shows from the start of the battle (BuildingLooks.h), as its settings box has it:
/// the name that a player reads, and the animation. The boxes on Windows (BuildingSettingsDialog.h) and in the window of
/// the other systems (window/BuildingBoxes.h) are each this edit's.
/// </summary>
class BuildingSettingsEdit
{
public:
    /// <summary>
    /// Whether <paramref name="object"/> has any of these settings: a building that the game shows the name of, or one
    /// that has animations.
    /// </summary>
    static bool isFor(const EditorObject& object);

    BuildingSettingsEdit(EditorMap& map, EditorObject& building);

    CString title() const;

    /// <summary>The most letters of a name.</summary>
    static const int32_t LONGEST_NAME;
    /// <summary>Whether the game shows its name.</summary>
    bool hasName() const { return _hasName; }
    /// <summary>The name that a player reads, as typed; empty for its type's.</summary>
    CString name;

    /// <summary>
    /// The names for buildings that the game has itself, in the alphabet's order; none for a gate, which it gives none.
    /// </summary>
    const std::vector<CString>& gameNames() const { return _gameNames; }
    /// <summary>Which of them the name is now, whatever its capitals: the game shows its own then; -1 for none.</summary>
    int32_t gameName() const;
    /// <summary>Whether there are any to choose from.</summary>
    bool hasGameNames() const { return _hasName && !_gameNames.empty(); }
    /// <summary>Makes the name the one in <paramref name="place"/> of them.</summary>
    void chooseGameName(int32_t place);

    bool hasAnimations() const { return _animations.size() > 1; }
    /// <summary>The animations to choose from, after none.</summary>
    const std::vector<CString>& animations() const { return _animations; }
    /// <summary>The one it starts with, its place among them: 0 for none.</summary>
    int32_t animation;

    /// <summary>Gives the building its settings: one step to undo, or none when they are as they were.</summary>
    /// <returns>What's wrong with the name, and nothing is changed then; empty when they're taken.</returns>
    CString accept();

private:
    EditorMap& _map;
    EditorObject& _building;
    bool _hasName;
    /// <summary>The name as the box opened with it.</summary>
    CString _nameBefore;
    std::vector<CString> _gameNames;
    std::vector<CString> _animations;
};
