#include "stdafx.h"
#include "window/ProblemsPanel.h"
#include "IconPaths.h"
#include "window/WindowBox.h"
#include "window/WindowNumbers.h"

#include <format>

namespace
{
    // The pane's elements; the list's act has its name.
    constexpr char PANE[] = "problems";
    constexpr char LIST[] = "problems-list";
    constexpr char EMPTY[] = "problems-empty";
    constexpr char HIDDEN[] = "hidden";
    constexpr float LINE_HEIGHT = 30.0f;
}

ProblemsPanel::ProblemsPanel(Rml::ElementDocument& document, Show show) : _document(document), _show(std::move(show))
{
    _list.attach(*_document.GetElementById(LIST), LIST, [this](size_t line) { return lineOf(line); });
}

ScrollThing ProblemsPanel::lineOf(size_t line) const
{
    const MCMapProblem& problem = _problems[line];
    const bool stops = MCStopsSave(problem.Kind);
    return {.classes = _picked == line ? "line on" : "line",
            .rml = std::format("<img class=\"{}\" src=\"sign:{}\"/><div>{}</div>", stops ? "stop" : "warning",
                               static_cast<int>(stops ? EditorIcon::Stop : EditorIcon::Warning),
                               uiText(CString(problem.Sentence.c_str())))};
}

void ProblemsPanel::setProblems(std::vector<MCMapProblem> problems, const CString& emptyText)
{
    Rml::Element& empty = *_document.GetElementById(EMPTY);
    empty.SetInnerRML(uiText(emptyText));
    empty.SetClass(HIDDEN, !problems.empty());

    if (problems == _problems)
    {
        return;
    }

    if (_picked.has_value())
    {
        const auto same = std::ranges::find(problems, _problems[*_picked]);
        _picked = same != problems.end() ? std::optional(static_cast<size_t>(same - problems.begin())) : std::nullopt;
    }

    _problems = std::move(problems);
    _list.setLines(_problems.size(), LINE_HEIGHT);

    if (_problems.empty() && isFocused())
    {
        leave();
    }
}

void ProblemsPanel::focus()
{
    if (!_problems.empty())
    {
        _document.GetElementById(LIST)->Focus();
    }
}

bool ProblemsPanel::isFocused() const
{
    const Rml::Element* focus = _document.GetContext()->GetFocusElement();
    return focus != nullptr && focus->Closest(std::format("#{}", PANE)) != nullptr;
}

void ProblemsPanel::leave() const
{
    _document.Focus();
}

bool ProblemsPanel::act(const UiAct& act)
{
    if (act.name != LIST)
    {
        return false;
    }

    if (act.kind == Rml::EventId::Mousedown || act.kind == Rml::EventId::Dblclick)
    {
        pick(wholeNumberOf<size_t>(act.value).value_or(0));
    }

    return true;
}

void ProblemsPanel::pick(size_t line)
{
    if (line < _problems.size())
    {
        _picked = line;
        _list.refresh();
        showPicked();
    }
}

void ProblemsPanel::showPicked() const
{
    if (_picked.has_value() && _problems[*_picked].Piece.has_value())
    {
        _show(*_problems[*_picked].Piece);
    }
}

bool ProblemsPanel::key(SDL_Keycode key)
{
    std::optional<size_t> line = pickedByKey(key, _picked, _problems.size());

    if (!_problems.empty() && (key == SDLK_HOME || key == SDLK_END))
    {
        line = key == SDLK_HOME ? 0 : _problems.size() - 1;
    }

    if (line.has_value())
    {
        pick(*line);
        _list.show(*line);
        return true;
    }

    if (key == SDLK_RETURN || key == SDLK_KP_ENTER)
    {
        showPicked();
        return true;
    }

    if (key == SDLK_ESCAPE)
    {
        leave();
        return true;
    }

    return false;
}
