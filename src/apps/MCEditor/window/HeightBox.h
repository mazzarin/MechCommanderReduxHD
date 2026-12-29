#pragma once

#include "HeightEdit.h"
#include "window/FormBox.h"

// Port-only (Redux HD): Edit's Set Height on the systems without MFC, over HeightEdit as SetHeightDialog is Windows'.

class HeightBox final : public FormBox
{
public:
    /// <summary>
    /// The box for <paramref name="map"/>'s selected vertices, at least one; <paramref name="redraw"/> has the map drawn
    /// again.
    /// </summary>
    HeightBox(EditorMap& map, std::function<void()> redraw) : _edit(map), _redraw(std::move(redraw)) {}

    const char* file() const override { return "set-height.rml"; }
    void act(const UiAct& act) override;
    void accept() override;
    void cancel() override;

private:
    void fill() override;
    /// <summary>Sets the selected vertices to the height typed, or says why it can't be.</summary>
    /// <returns>Whether they were set.</returns>
    bool apply();

    HeightEdit _edit;
    std::function<void()> _redraw;
};
