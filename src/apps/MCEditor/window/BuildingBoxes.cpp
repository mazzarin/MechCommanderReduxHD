#include "stdafx.h"
#include "window/BuildingBoxes.h"
#include "EditorText.h"
#include "resource.h"

namespace
{
    constexpr char NAME[] = "building-name";
    constexpr char GAME_NAME[] = "game-name";
    constexpr char ANIMATION[] = "animation";
}

BuildingSettingsBox::BuildingSettingsBox(EditorMap& map, EditorObject& building)
    : FieldsBox(BuildingSettingsEdit(map, building).title()), _edit(map, building)
{
}

std::vector<BoxField> BuildingSettingsBox::fields() const
{
    return {{.id = NAME,
             .name = "Name for the Player",
             .text = _edit.name,
             .longest = BuildingSettingsEdit::LONGEST_NAME,
             .isEnabled = _edit.hasName()},
            {.id = GAME_NAME,
             .kind = BoxField::Kind::Choice,
             .name = "Names in the Game",
             .choices = _edit.gameNames(),
             .chosen = _edit.gameName(),
             .isEnabled = _edit.hasGameNames()},
            {.id = ANIMATION,
             .kind = BoxField::Kind::Choice,
             .name = "Animation at Start",
             .choices = _edit.animations(),
             .chosen = _edit.animation,
             .isEnabled = _edit.hasAnimations()}};
}

void BuildingSettingsBox::change(const BoxFieldChange& change)
{
    if (change.id == NAME)
    {
        _edit.name = change.text;
    }
    else if (change.id == GAME_NAME)
    {
        _edit.chooseGameName(change.chosen);
    }
    else
    {
        _edit.animation = change.chosen;
    }
}

void BuildingSettingsBox::accept()
{
    if (const CString wrong = _edit.accept(); !wrong.IsEmpty())
    {
        showMessageBox(wrong, resourceText(IDS_MCEDITOR), MB_OK);
        _fields.focus(NAME);
        return;
    }

    end(true);
}
