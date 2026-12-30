#include "stdafx.h"
#include "window/BoxFields.h"
#include "EditorText.h"
#include "IconPaths.h"
#include "window/FormBox.h"
#include "window/WindowNumbers.h"

#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>

#include <format>
#include <utility>

namespace
{
    /// <summary>What a field's part that takes the clicks and keys is called, after the field's own id.</summary>
    constexpr std::string_view CONTROL = "-box";
    /// <summary>The value of a pick's button, which its text hasn't.</summary>
    constexpr char PICK_BUTTON[] = "pick";

    // fields.rml's elements.
    constexpr char BOX[] = "box";
    constexpr char CAPTION[] = "caption";
    constexpr char FIELDS[] = "fields";
    constexpr char HELP[] = "help";

    constexpr char HIDDEN_CLASS[] = "hidden";
    constexpr char OFF_CLASS[] = "off";
    constexpr char ON_CLASS[] = "on";
    constexpr char WIDE_CLASS[] = "wide";

    bool isTyped(BoxField::Kind kind)
    {
        return kind == BoxField::Kind::Text || kind == BoxField::Kind::Number;
    }

    std::string choicesRml(const BoxField& field)
    {
        std::string rml;

        for (size_t i = 0; i < field.choices.size(); i++)
        {
            rml += std::format("<option value=\"{}\"{}>{}</option>", i,
                               static_cast<int32_t>(i) == field.chosen ? " selected=\"selected\"" : "",
                               uiText(field.choices[i]));
        }

        // Without one chosen the list would choose its first line.
        return rml + (field.chosen < 0 ? "<option value=\"\" class=\"none\" selected=\"selected\"></option>" : "");
    }

    std::string controlRml(const BoxField& field)
    {
        const std::string known = std::format("id=\"{0}{1}\" act=\"{0}\"", field.id, CONTROL);

        switch (field.kind)
        {
            case BoxField::Kind::Check:
                return std::format("<button {} class=\"check\"><div class=\"square\"><img src=\"sign:{}\"/></div>"
                                   "<div>{}</div></button>",
                                   known, static_cast<int>(EditorIcon::Check), uiText(field.name));
            case BoxField::Kind::Choice:
                return std::format("<select {}>{}</select>", known, choicesRml(field));
            case BoxField::Kind::Pick:
                return std::format(
                    "<div class=\"pick\"><div class=\"picked\" act=\"{}\" {}=\"\"></div><button {} class=\"push{}\" "
                    "value=\"{}\">{}</button></div>",
                    field.id, SHOWN_WHOLE, known, field.button.IsEmpty() ? "" : " words", PICK_BUTTON,
                    field.button.IsEmpty() ? "..." : uiText(field.button));

            case BoxField::Kind::Number:
                // Its digits are counted as they're taken (BoxFields::take).
                return std::format("<input type=\"text\" {}/>", known);
            default:
                return std::format("<input type=\"text\" {}{}/>", known,
                                   field.longest > 0 ? std::format(" maxlength=\"{}\"", field.longest) : "");
        }
    }
}

void BoxFields::attach(Rml::ElementDocument& document)
{
    _document = &document;
    _shown.clear();
}

Rml::Element& BoxFields::hostOf(const std::string& id) const
{
    return *_document->GetElementById(id);
}

Rml::Element& BoxFields::controlOf(const std::string& id) const
{
    return *_document->GetElementById(id + std::string(CONTROL));
}

void BoxFields::focus(const std::string& id) const
{
    giveKeysTo(controlOf(id));
}

bool BoxFields::hasKeys(const std::string& id) const
{
    return hostOf(id).Contains(_document->GetContext()->GetFocusElement());
}

void BoxFields::make(const BoxField& field, Rml::Element& host) const
{
    const bool hasNameOver = field.kind != BoxField::Kind::Check && !field.name.IsEmpty();
    host.SetInnerRML((hasNameOver ? std::format("<div class=\"label\">{}</div>", uiText(field.name)) : "") +
                     controlRml(field));
}

void BoxFields::setText(const BoxField& field) const
{
    if (field.kind == BoxField::Kind::Pick)
    {
        hostOf(field.id).QuerySelector(".picked")->SetInnerRML(uiText(field.text));
    }
    else if (isTyped(field.kind))
    {
        controlOf(field.id).SetAttribute("value", MCWindows1252::Utf8Of(field.text.GetString()));
    }
}

void BoxFields::show(const BoxField& field)
{
    Rml::Element& host = hostOf(field.id);
    const auto last = _shown.find(field.id);
    // One whose element was made again with its box's part has nothing in it.
    const bool isMade = last != _shown.end() && host.HasChildNodes() && last->second.kind == field.kind &&
                        last->second.name == field.name && last->second.choices == field.choices;

    if (!isMade)
    {
        make(field, host);
    }

    // Kept first: what follows has the documents tell of changes, and those aren't the map maker's.
    const BoxField was = isMade ? std::exchange(last->second, field) : BoxField{};
    _shown.insert_or_assign(field.id, field);

    if (!isMade || was.text != field.text)
    {
        setText(field);
    }

    Rml::Element& control = controlOf(field.id);

    if (field.kind == BoxField::Kind::Check)
    {
        control.SetClass(ON_CLASS, field.chosen != 0);
    }
    else if (auto* const list = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(&control);
             list != nullptr && isMade && was.chosen != field.chosen)
    {
        list->SetSelection(field.chosen);
    }

    if (auto* const form = rmlui_dynamic_cast<Rml::ElementFormControl*>(&control); form != nullptr)
    {
        form->SetDisabled(!field.isEnabled);
    }

    control.SetClass(OFF_CLASS, !field.isEnabled);
    host.SetClass(OFF_CLASS, !field.isEnabled);
    host.SetClass(HIDDEN_CLASS, !field.isShown);
}

void BoxFields::showAll(const std::string& parent, const std::vector<BoxField>& fields)
{
    Rml::Element& form = hostOf(parent);
    const auto isPlaceOf = [&form](size_t i, const BoxField& field)
    { return form.GetChild(static_cast<int>(i))->GetId() == field.id; };
    bool isSame = form.GetNumChildren() == static_cast<int>(fields.size());

    for (size_t i = 0; i < fields.size() && isSame; i++)
    {
        isSame = isPlaceOf(i, fields[i]);
    }

    if (!isSame)
    {
        std::string rml;
        std::ranges::for_each(fields, [&rml](const BoxField& field)
                              { rml += std::format("<div id=\"{}\" class=\"field\"></div>", field.id); });
        form.SetInnerRML(rml);
    }

    std::ranges::for_each(fields, [this](const BoxField& field) { show(field); });
}

std::optional<BoxFieldChange> BoxFields::take(const UiAct& act)
{
    const auto shown = _shown.find(act.name);

    if (shown == _shown.end() || !shown->second.isEnabled)
    {
        return std::nullopt;
    }

    BoxField& field = shown->second;
    BoxFieldChange change{.id = field.id};

    if (isTyped(field.kind) && act.kind == Rml::EventId::Change)
    {
        const bool isNumber = field.kind == BoxField::Kind::Number;
        const std::string typed = isNumber ? digitsOf(act.typed) : act.typed;

        // One with too many digits is refused whole: cut, it would be another number.
        if (isNumber && field.longest > 0 && typed.size() > static_cast<size_t>(field.longest))
        {
            setText(field);
            return std::nullopt;
        }

        const CString text = windowsText(typed);
        const bool isOther = text != field.text;
        field.text = text;

        // What isn't a digit doesn't stay in a number's, nor a letter the game hasn't in any.
        if (MCWindows1252::Utf8Of(text.GetString()) != act.typed)
        {
            setText(field);
        }

        change.text = text;
        return isOther ? std::optional(std::move(change)) : std::nullopt;
    }

    if (field.kind == BoxField::Kind::Choice && act.kind == Rml::EventId::Change)
    {
        const std::optional<int32_t> chosen = wholeNumberOf(act.typed);

        if (!chosen.has_value() || *chosen == field.chosen)
        {
            return std::nullopt;
        }

        field.chosen = *chosen;
        change.kind = BoxFieldChange::Kind::Chosen;
        change.chosen = *chosen;
        return change;
    }

    if (field.kind == BoxField::Kind::Check && act.kind == Rml::EventId::Click)
    {
        field.chosen = field.chosen == 0 ? 1 : 0;
        controlOf(field.id).SetClass(ON_CLASS, field.chosen != 0);
        change.kind = BoxFieldChange::Kind::Chosen;
        change.chosen = field.chosen;
        return change;
    }

    if (field.kind == BoxField::Kind::Pick)
    {
        const bool isClear = act.kind == Rml::EventId::Mousedown && act.button == UiAct::RIGHT_BUTTON;
        change.kind = isClear ? BoxFieldChange::Kind::Clear : BoxFieldChange::Kind::Pick;
        return isClear || (act.kind == Rml::EventId::Click && act.value == PICK_BUTTON)
                   ? std::optional(std::move(change))
                   : std::nullopt;
    }

    return std::nullopt;
}

void FieldsBox::opened(Rml::ElementDocument& document)
{
    document.GetElementById(CAPTION)->SetInnerRML(uiText(_caption));
    document.GetElementById(BOX)->SetClass(WIDE_CLASS, isWide());
    Rml::Element& line = *document.GetElementById(HELP);
    line.SetInnerRML(uiText(help()));
    line.SetClass(HIDDEN_CLASS, help().IsEmpty());
    _fields.attach(document);
    show();
    const std::vector<BoxField> shown = fields();
    const auto first =
        std::ranges::find_if(shown, [](const BoxField& field) { return field.isEnabled && field.isShown; });

    if (first != shown.end())
    {
        _fields.focus(first->id);
    }
}

void FieldsBox::act(const UiAct& act)
{
    if (const std::optional<BoxFieldChange> changed = _fields.take(act); changed.has_value())
    {
        change(*changed);
        show();
    }
}

void FieldsBox::show()
{
    _fields.showAll(FIELDS, fields());
}

BoxField boxFieldOf(const ParameterEdit& edit, std::string id)
{
    constexpr BoxField::Kind KINDS[] = {BoxField::Kind::Pick, BoxField::Kind::Number, BoxField::Kind::Check,
                                        BoxField::Kind::Choice};
    return {.id = std::move(id),
            .kind = KINDS[std::to_underlying(edit.kind())],
            .name = edit.name(),
            .text = edit.text(),
            .choices = edit.choices(),
            .chosen = edit.chosen()};
}

void changeValue(ParameterEdit& edit, const BoxFieldChange& change, WindowBoxHost& host)
{
    switch (change.kind)
    {
        case BoxFieldChange::Kind::Typed:
            edit.setText(change.text);
            break;
        case BoxFieldChange::Kind::Chosen:
            edit.choose(change.chosen);
            break;
        case BoxFieldChange::Kind::Pick:
        {
            if (const std::optional<MapPick> pick = host.pickOnMap(edit.pickMode()); pick.has_value())
            {
                edit.setPicked(*pick);
            }

            break;
        }
        case BoxFieldChange::Kind::Clear:
            edit.clear();
            break;
    }
}
