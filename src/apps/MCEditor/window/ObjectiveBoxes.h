#pragma once

#include "ObjectiveEdit.h"
#include "window/BoxFields.h"

// Port-only (Redux HD): Mission > Objectives on the systems without MFC, as ObjectivesTeamDialog, ObjectiveRowDialog and
// ObjectiveMoreDialog are Windows'.

/// <summary>A side's objectives, a row each.</summary>
class ObjectivesBox final : public WindowBox
{
public:
    /// <summary>
    /// The objectives of side <paramref name="side"/> on <paramref name="map"/>, a match map's or not, under
    /// <paramref name="caption"/>. Accepted, they are on the map.
    /// </summary>
    ObjectivesBox(WindowBoxHost& host, EditorMap& map, int32_t side, CString caption);

    const char* file() const override { return "objectives.rml"; }
    void opened(Rml::ElementDocument& document) override;
    void act(const UiAct& act) override;
    /// <summary>
    /// Takes the rows, all of them first, so that the map keeps the ones it has when one is refused: that one shows, and
    /// the box stays.
    /// </summary>
    void accept() override;

    /// <summary>Whether the map's objectives are others now.</summary>
    bool isChanged() const { return _isChanged; }

private:
    /// <summary>The row in the box's place <paramref name="place"/>, from the top.</summary>
    ObjectiveRowEdit& rowIn(size_t place) { return _side.row(_side.firstShown() + place); }
    void show();
    void showRow(size_t place);
    void showMore(size_t place);
    void change(size_t place, const std::string& part, const BoxFieldChange& change);

    WindowBoxHost& _host;
    EditorMap& _map;
    SideObjectivesEdit _side;
    CString _caption;
    bool _isChanged = false;
    BoxFields _fields;
    Rml::ElementDocument* _document = nullptr;
};

/// <summary>The settings behind a row's More.</summary>
class ObjectiveMoreBox final : public FieldsBox
{
public:
    /// <summary>The settings of <paramref name="objective"/>, which are changed once it's accepted.</summary>
    ObjectiveMoreBox(Objective& objective, bool isMatch);

    void accept() override;

protected:
    std::vector<BoxField> fields() const override;
    void change(const BoxFieldChange& change) override;

private:
    ObjectiveMoreEdit _edit;
};
