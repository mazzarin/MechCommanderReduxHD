#include "stdafx.h"
#include "terrain/MCArtilleryButton.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCBattleModel.h"
#include "iface/MCTacticalInterface.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"

namespace
{
    /// <summary>Where a support's button writes how many are left, in its corner.</summary>
    constexpr int32_t CountX = 0x13;
    constexpr int32_t CountY = 9;
}

auto MCArtilleryButton::Init(int32_t xPos, int32_t yPos, int32_t w, int32_t h, std::string_view fileName) -> int32_t
{
    const int32_t result = MCGuiButton::Init(xPos, yPos, w, h, fileName);
    Disabled = false;
    return result;
}

auto MCArtilleryButton::Draw() -> void
{
    if (const std::optional<int32_t> before = MCBattleModel::StrikesLeft(CommandId); before.has_value())
    {
        Disabled = *before < 1 ? -1 : false;
    }

    MCGuiButton::Draw();

    // The count, in the button's corner.
    std::string count;

    if (const std::optional<int32_t> left = MCBattleModel::StrikesLeft(CommandId); left.has_value())
    {
        count = std::format("{:02}", *left);
    }

    std::shared_ptr<MCGuiFont> font = BlueFont;

    if (Disabled != 0)
    {
        font = GreyFont;
    }
    else if (IsHeld() && GuiSystem().CurrentObject().get() == this)
    {
        font = WhiteFont;
    }

    // Port-only (the user's, 12 Dec: "seems offcenter"): the small strike's picture has its bars a pixel further left
    // than the others', so its count goes between them there (the original's sat a pixel right of them).
    const int32_t left = CommandId == MCBattleModel::SupportCommands.front() ? CountX - 1 : CountX;
    font->WriteString(DisplayPort->Frame(), left, CountY, count.data(), -1);
}

auto MCArtilleryButton::IsHeld() const -> bool
{
    return TacticalInterface()->HoldsSupport(CommandId);
}

auto MCArtilleryButton::HandleEvent(MCGuiEvent& event) -> void
{
    TacticalInterface()->SupportEvent(CommandId, event, *this);
}

auto MCArtilleryButton::Enter() -> void
{
    TacticalMap()->ShowStatus(HelpText);
}

auto MCArtilleryButton::Leave() -> void
{
    TacticalMap()->ShowStatus(std::nullopt);
}
