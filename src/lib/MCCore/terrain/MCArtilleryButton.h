#pragma once

#include "gui/MCGuiButton.h"

class MCGuiEvent;

/// <summary>
/// One of the four support (artillery/airstrike) buttons of the tactical map: shows how many strikes of its kind the
/// home commander has left, and hands its clicks to the controller, which arms its support and takes its target
/// (MCTacticalInterface::SupportEvent; 1998's button did both).
/// </summary>
class MCArtilleryButton : public MCGuiButton
{
public:
    ~MCArtilleryButton() override = default;

    /// <summary>aButton::init.</summary>
    int32_t Init(int32_t xPos, int32_t yPos, int32_t w, int32_t h, std::string_view fileName) override;

    /// <summary>Grays out when none are left, then draws the count (white while its support holds the mouse).</summary>
    void Draw() override;

    /// <summary>Held while its support holds the mouse, pressed or armed (MCTacticalInterface::HoldsSupport).</summary>
    bool IsHeld() const override;

    /// <summary>Its support's event (MCTacticalInterface::SupportEvent).</summary>
    void HandleEvent(MCGuiEvent& event) override;

    void Enter() override;

    void Leave() override;

    /// <summary>The support's command id (one of MCBattleModel::SupportCommands).</summary>
    int32_t CommandId = 0;
    /// <summary>Help text shown in the status line (string table 0x93..0x96).</summary>
    std::string HelpText;
};
