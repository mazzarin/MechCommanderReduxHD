#include "stdafx.h"
#include "window/DropZoneBoxes.h"

namespace
{
    constexpr char FACING[] = "facing";
    constexpr char SQUARE[] = "square";
}

DropZoneSettingsBox::DropZoneSettingsBox(EditorMap& map) : FieldsBox(DropZoneSettingsEdit(map).title()), _edit(map)
{
}

std::vector<BoxField> DropZoneSettingsBox::fields() const
{
    return {{.id = FACING,
             .kind = BoxField::Kind::Choice,
             .name = "Direction Units Face",
             .choices = DropZoneSettingsEdit::directions(),
             .chosen = _edit.facing},
            {.id = SQUARE,
             .kind = BoxField::Kind::Choice,
             .name = "Direction of the Square",
             .choices = DropZoneSettingsEdit::directions(),
             .chosen = _edit.square}};
}

void DropZoneSettingsBox::change(const BoxFieldChange& change)
{
    (change.id == FACING ? _edit.facing : _edit.square) = change.chosen;
}

void DropZoneSettingsBox::accept()
{
    _edit.accept();
    end(true);
}
