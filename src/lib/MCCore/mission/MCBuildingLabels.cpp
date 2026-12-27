#include "stdafx.h"
#include "mission/MCBuildingLabels.h"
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

void MCBuildingLabels::Put(MCFitIniFile& mission)
{
    if (mission.SeekBlock(Block) != 0)
    {
        return;
    }

    for (size_t label = 0;; label++)
    {
        const MCFitResult<int32_t> part = mission.Read<int32_t>(PartKey(label));
        const MCFitResult<std::string> text = mission.Read<std::string>(TextKey(label));

        if (!part || !text)
        {
            return;
        }

        const std::shared_ptr<MCBaseObject> object = ScriptObject(*part);

        if (object == nullptr)
        {
            SDL_Log("MCBuildingLabels: no building %d for the label \"%s\"", *part, text->c_str());
            continue;
        }

        if (object->ObjectClass == MCObjectClass::Gate)
        {
            static_cast<MCGate&>(*object).Name = *text;
        }
        else
        {
            MCNameBuilding(static_cast<MCGameObject&>(*object), *text);
        }
    }
}
