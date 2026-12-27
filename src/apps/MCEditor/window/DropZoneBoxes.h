#pragma once

#include "DropZoneSettingsEdit.h"
#include "window/BoxFields.h"

// Port-only (Redux HD): the settings of drop zones on the systems without MFC, as DropZoneSettingsDialog is Windows'.

/// <summary>The ways the units of the drop zones selected face, and their squares go.</summary>
class DropZoneSettingsBox final : public FieldsBox
{
public:
    /// <summary>The settings of the drop zones selected on <paramref name="map"/>, which OK changes.</summary>
    explicit DropZoneSettingsBox(EditorMap& map);

    void accept() override;

protected:
    std::vector<BoxField> fields() const override;
    void change(const BoxFieldChange& change) override;
    CString help() const override { return DropZoneSettingsEdit::help(); }

private:
    DropZoneSettingsEdit _edit;
};
