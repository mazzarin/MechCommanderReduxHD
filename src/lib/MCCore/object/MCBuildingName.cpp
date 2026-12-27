#include "stdafx.h"
#include "object/MCBuildingName.h"
#include "abl/MCAblRoutineList.h"
#include "lib/MCFitIniFile.h"
#include "object/MCBuilding.h"
#include "object/MCGate.h"
#include "object/MCTreeBuilding.h"
#include "object/MCTurret.h"

void MCNameBuilding(MCGameObject& object, const std::string& name)
{
    if (object.ObjectClass == MCObjectClass::Building)
    {
        static_cast<MCBuilding&>(object).Name = name;
    }

    if (object.ObjectClass == MCObjectClass::TreeBuilding)
    {
        static_cast<MCTreeBuilding&>(object).Name = name;
    }

    if (object.ObjectClass == MCObjectClass::Turret)
    {
        static_cast<MCTurret&>(object).Name = name;
    }
}

std::vector<MCBuildingLabel> MCBuildingLabelsOf(MCFitIniFile& mission)
{
    if (mission.SeekBlock(MCBuildingLabels::Block) != 0)
    {
        return {};
    }

    std::string text(mission.GetLength(), '\0');
    mission.Seek(0, SEEK_SET);
    const int32_t read = mission.Read(std::span(reinterpret_cast<uint8_t*>(text.data()), text.size()));
    text.resize(static_cast<size_t>((std::max)(read, 0)));
    MCBuildingLabelsRead labels = MCBuildingLabels::In(text);

    if (!labels.IsWhole)
    {
        SDL_Log("MCBuildingLabels: the mission's names are damaged after the first %zu", labels.Labels.size());
    }

    return std::move(labels.Labels);
}

void MCNameBuildings(const std::vector<MCBuildingLabel>& labels)
{
    for (const MCBuildingLabel& label : labels)
    {
        const std::shared_ptr<MCBaseObject> object = ScriptObject(label.PartId);

        if (object == nullptr)
        {
            SDL_Log("MCBuildingLabels: no building %d for the label \"%s\"", label.PartId, label.Text.c_str());
        }
        else if (object->ObjectClass == MCObjectClass::Gate)
        {
            static_cast<MCGate&>(*object).Name = label.Text;
        }
        else
        {
            MCNameBuilding(static_cast<MCGameObject&>(*object), label.Text);
        }
    }
}
