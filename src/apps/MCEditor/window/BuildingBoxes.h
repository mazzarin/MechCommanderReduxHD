#pragma once

#include "BuildingSettingsEdit.h"
#include "window/BoxFields.h"
#include "window/FormBox.h"

// Port-only (Redux HD): a building's settings on the systems without MFC, as BuildingSettingsDialog is Windows'.

/// <summary>
/// The name that a player reads for a building, the animation it starts with, and the salvage it gives.
/// </summary>
class BuildingSettingsBox final : public FieldsBox
{
public:
    /// <summary>
    /// The settings of <paramref name="building"/> on <paramref name="map"/>, which OK changes; its salvage is shown by
    /// <paramref name="run"/>.
    /// </summary>
    BuildingSettingsBox(EditorMap& map, EditorObject& building, BoxRunner run);

    void accept() override;

protected:
    std::vector<BoxField> fields() const override;
    void change(const BoxFieldChange& change) override;
    bool isWide() const override { return true; }

private:
    void changeSalvage(const BoxFieldChange& change);

    BuildingSettingsEdit _edit;
    BoxRunner _run;
};
