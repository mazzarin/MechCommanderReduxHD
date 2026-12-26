#include "stdafx.h"
#include "window/FormBox.h"
#include "EditorText.h"
#include "MissionSettingsEdit.h"
#include "resource.h"
#include "window/WindowNumbers.h"

#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/StringUtilities.h>

#include <format>

namespace
{
    constexpr char LONGEST[] = "maxlength";
    /// <summary>What stands for a letter the game hasn't.</summary>
    constexpr char NO_LETTER = '?';
}

CString windowsText(const std::string& text)
{
    CString letters;

    for (Rml::StringIteratorU8 letter(text); letter; ++letter)
    {
        const auto byte = MCWindows1252::ByteOf(static_cast<uint32_t>(*letter));
        letters += byte.has_value() ? static_cast<char>(*byte) : NO_LETTER;
    }

    return letters;
}

void FormBox::takeKeys(const char* id) const
{
    giveKeysTo(find(id));
}

void FormBox::put(const char* id, const CString& text, size_t most) const
{
    // Before the text: a longer one the map has already stays whole, as in Windows' fields.
    find(id).SetAttribute(LONGEST, static_cast<int>(most));
    put(id, text);
}

void FormBox::put(const char* id, const CString& text) const
{
    CString lines = text;
    lines.Remove('\r');
    rmlui_dynamic_cast<Rml::ElementFormControl*>(&find(id))->SetValue(MCWindows1252::Utf8Of(lines.GetString()));
}

void FormBox::allow(const char* id, bool isAllowed) const
{
    rmlui_dynamic_cast<Rml::ElementFormControl*>(&find(id))->SetDisabled(!isAllowed);
}

std::string FormBox::typed(const char* id) const
{
    return rmlui_dynamic_cast<const Rml::ElementFormControl*>(&find(id))->GetValue();
}

CString FormBox::text(const char* id) const
{
    CString text = windowsText(typed(id));
    text.Replace("\n", "\r\n");
    return text;
}

void FormBox::keepDigits(const char* id) const
{
    const std::string typed = this->typed(id);

    if (const std::string digits = digitsOf(typed); digits != typed)
    {
        rmlui_dynamic_cast<Rml::ElementFormControl*>(&find(id))->SetValue(digits);
    }
}

void FormBox::choose(const char* act, std::optional<int32_t> chosen) const
{
    Rml::ElementList radios;
    _shown->QuerySelectorAll(radios, std::format(".radio[act={}]", act));

    for (Rml::Element* radio : radios)
    {
        const auto value = wholeNumberOf(radio->GetAttribute<Rml::String>("value", ""));
        radio->SetClass("on", chosen.has_value() && value == chosen);
    }
}

void FormBox::refuse(const char* id, const CString& why) const
{
    showMessageBox(why, resourceText(IDS_MCEDITOR), refusalStyle(why));
    takeKeys(id);
}
