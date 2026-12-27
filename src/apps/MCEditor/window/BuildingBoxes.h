#pragma once

#include "BuildingSettingsEdit.h"
#include "window/BoxFields.h"

// Port-only (Redux HD): a building's settings on the systems without MFC, as BuildingSettingsDialog is Windows'.

/// <summary>The name that a player reads for a building, and the animation it starts with.</summary>
class BuildingSettingsBox final : public FieldsBox
{
public:
    /// <summary>The settings of <paramref name="building"/> on <paramref name="map"/>, which OK changes.</summary>
    BuildingSettingsBox(EditorMap& map, EditorObject& building);

    void accept() override;

protected:
    std::vector<BoxField> fields() const override;
    void change(const BoxFieldChange& change) override;

private:
    BuildingSettingsEdit _edit;
};
