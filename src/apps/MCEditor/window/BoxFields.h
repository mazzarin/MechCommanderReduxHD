#pragma once

#include "ParameterEdit.h"
#include "window/WindowBox.h"

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Port-only (Redux HD): the fields of the boxes on the systems without MFC, told as data: a box says what each of its
// fields has now, and takes the changes. The objectives', the orders' and the events' values are such fields.

/// <summary>A field: a box to type or choose in, with its name over it.</summary>
struct BoxField
{
    enum class Kind : uint8_t
    {
        Text,
        /// <summary>Text of digits alone.</summary>
        Number,
        /// <summary>A square to tick, its name beside it.</summary>
        Check,
        /// <summary>A drop-down list.</summary>
        Choice,
        /// <summary>
        /// What was picked on the map, or set in a box of its own, and a button to pick it or to open the box.
        /// </summary>
        Pick,
    };

    /// <summary>The element it's made in, and its changes' name.</summary>
    std::string id;
    Kind kind = Kind::Text;
    /// <summary>Empty for one without a name.</summary>
    CString name;
    CString text;
    std::vector<CString> choices;
    /// <summary>The words of a pick's button; none for the "..." of one on the map.</summary>
    CString button;
    /// <summary>The choice's place in the list, -1 for none of it; or 1 for a box that's ticked.</summary>
    int32_t chosen = 0;
    /// <summary>The most letters it takes; 0 for any number.</summary>
    int32_t longest = 0;
    bool isEnabled = true;
    bool isShown = true;
};

/// <summary>What the map maker did in a field.</summary>
struct BoxFieldChange
{
    enum class Kind : uint8_t
    {
        /// <summary>Typed: <see cref="text"/> is what it has now.</summary>
        Typed,
        /// <summary>Chose <see cref="chosen"/>, or ticked the box (1) or not (0).</summary>
        Chosen,
        /// <summary>Clicked a pick's button.</summary>
        Pick,
        /// <summary>Clicked with the right button what was picked: it goes.</summary>
        Clear,
    };

    std::string id;
    Kind kind = Kind::Typed;
    CString text;
    int32_t chosen = 0;
};

class BoxFields
{
public:
    /// <summary>The fields of <paramref name="document"/> from now on.</summary>
    void attach(Rml::ElementDocument& document);
    /// <summary>
    /// Shows <paramref name="field"/> in the document's element of its id. It's made there the first time, and again when it's
    /// another kind or has another name or other choices; else only what is another is changed, so that typing in it goes on.
    /// </summary>
    void show(const BoxField& field);
    /// <summary>
    /// Shows <paramref name="fields"/> in the element <paramref name="parent"/>, one after the other, with an element of its
    /// own for each: made again when they are other fields than the last time.
    /// </summary>
    void showAll(const std::string& parent, const std::vector<BoxField>& fields);
    /// <summary>What <paramref name="act"/> changes in a field; none when it's not a field's, or changes nothing.</summary>
    std::optional<BoxFieldChange> take(const UiAct& act);
    /// <summary>What the field <paramref name="id"/>, one to type in, has in it now.</summary>
    const CString& text(const std::string& id) const { return _shown.at(id).text; }
    /// <summary>Gives the keys to the field <paramref name="id"/>.</summary>
    void focus(const std::string& id) const;
    /// <summary>Whether the field <paramref name="id"/> has the keys.</summary>
    bool hasKeys(const std::string& id) const;

private:
    Rml::Element& hostOf(const std::string& id) const;
    /// <summary>The part of the field's element that is typed in, chosen in or clicked.</summary>
    Rml::Element& controlOf(const std::string& id) const;
    void make(const BoxField& field, Rml::Element& host) const;
    void setText(const BoxField& field) const;

    Rml::ElementDocument* _document = nullptr;
    /// <summary>The fields as they show now, by their ids.</summary>
    std::map<std::string, BoxField> _shown;
};

/// <summary>
/// A box that has its fields one under the other, each with its name before it, and OK and Cancel: what it is about is all
/// that a kind of it adds.
/// </summary>
class FieldsBox : public WindowBox
{
public:
    explicit FieldsBox(CString caption) : _caption(std::move(caption)) {}

    const char* file() const override { return "fields.rml"; }
    void opened(Rml::ElementDocument& document) override;
    void act(const UiAct& act) override;

protected:
    /// <summary>The fields as they are now, in their order.</summary>
    virtual std::vector<BoxField> fields() const = 0;
    /// <summary>Takes what the map maker did in a field; the fields are shown again after it.</summary>
    virtual void change(const BoxFieldChange& change) = 0;
    /// <summary>A line below the fields that tells of them; empty for none.</summary>
    virtual CString help() const { return {}; }
    /// <summary>Whether the box is wider than the others, for a field that has much to show.</summary>
    virtual bool isWide() const { return false; }

    BoxFields _fields;

private:
    void show();

    CString _caption;
};

/// <summary>The field <paramref name="id"/> of an order's or objective's value.</summary>
BoxField boxFieldOf(const ParameterEdit& edit, std::string id);
/// <summary>
/// Does <paramref name="change"/> in <paramref name="edit"/>; one to pick has the map maker pick on the map of
/// <paramref name="host"/>, and waits for it.
/// </summary>
void changeValue(ParameterEdit& edit, const BoxFieldChange& change, WindowBoxHost& host);
