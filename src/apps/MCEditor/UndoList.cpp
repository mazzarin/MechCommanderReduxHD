#include "stdafx.h"
#include "UndoList.h"
#include "EditorAction.h"

UndoList* undoList = nullptr;

UndoList::UndoList(CDocument* document) : document(document)
{
    undoList = this;
}

UndoList::~UndoList()
{
    for (EditorAction* action : actions)
    {
        delete action;
    }

    actions.clear();
    current = -1;
    document->SetModifiedFlag(FALSE);
    undoList = nullptr;
}

void UndoList::push(EditorAction* action)
{
    // The actions undone after the current one go.
    for (auto index = static_cast<int32_t>(actions.size()) - 1; index > current; index--)
    {
        delete actions[static_cast<size_t>(index)];
        actions.pop_back();
    }

    actions.push_back(action);
    current = static_cast<int32_t>(actions.size()) - 1;
    document->SetModifiedFlag(TRUE);
}

void UndoList::clear()
{
    for (EditorAction* action : actions)
    {
        delete action;
    }

    actions.clear();
    current = -1;
}

void UndoList::reset()
{
    clear();
    document->SetModifiedFlag(FALSE);
}

const std::string* UndoList::undoName() const
{
    if (current < 0)
    {
        return nullptr;
    }

    return &actions[static_cast<size_t>(current)]->name;
}

const std::string* UndoList::redoName() const
{
    const int32_t next = current + 1;

    if (next == static_cast<int32_t>(actions.size()))
    {
        return nullptr;
    }

    return &actions[static_cast<size_t>(next)]->name;
}

bool UndoList::canUndo() const
{
    return current >= 0;
}

bool UndoList::canRedo() const
{
    return current + 1 != static_cast<int32_t>(actions.size());
}

bool UndoList::undo()
{
    // EB-157 fixed: a step that wasn't undone, as after a No to its question, stays the one to undo. The original goes past
    // it, so it couldn't be undone any more.
    // The list goes on through a save (EB-165), so a step undone after one is a change to save, even one undone in part.
    document->SetModifiedFlag(TRUE);

    if (!actions[static_cast<size_t>(current)]->undo())
    {
        return false;
    }

    current--;
    return true;
}

bool UndoList::redo()
{
    // EB-157 fixed: as for undo.
    document->SetModifiedFlag(TRUE);

    if (!actions[static_cast<size_t>(current + 1)]->redo())
    {
        return false;
    }

    current++;
    return true;
}
