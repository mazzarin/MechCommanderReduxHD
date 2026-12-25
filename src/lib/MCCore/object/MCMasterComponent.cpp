#include "stdafx.h"
#include "object/MCMasterComponent.h"
#include "lib/MCFatal.h"
#include "lib/MCFile.h"

std::vector<MCMasterComponent> MasterComponentList;
int32_t MasterComponentRows = 0;
int32_t MasterArmActuatorID = -1;
int32_t MasterLegActuatorID = -1;
int32_t MasterClanAntiMissileSystemID = -1;
int32_t MasterInnerSphereAntiMissileSystemID = -1;

auto InitMasterComponentListExcel(std::string_view fileName, int32_t numComponents, float weaponRangeFactor,
                                  float sensorRangeFactor) -> int32_t
{
    // Every id a byte can hold has a row (issue #25: the data's ids are bytes, and an id of 255, past the 255 rows,
    // was read past the table); the rows past numComponents stay empty.
    MasterComponentRows = std::clamp(numComponents, 0, MaxMasterComponentRows);
    MasterComponentList.assign(static_cast<size_t>(MaxMasterComponentRows), MCMasterComponent{});
    MasterArmActuatorID = -1;
    MasterLegActuatorID = -1;
    MasterClanAntiMissileSystemID = -1;
    MasterInnerSphereAntiMissileSystemID = -1;

    MCFile componentFile;
    int32_t result = componentFile.Open(fileName);

    if (result != 0)
    {
        return result;
    }

    std::array<uint8_t, 512> dataLine{};
    const auto lineText = [&dataLine] { return reinterpret_cast<const char*>(dataLine.data()); };
    const auto line = [&lineText] { return std::string_view(lineText()); };
    const auto readHeaderLine = [&]
    {
        if (componentFile.ReadLine(dataLine, 0x1ff) == 0)
        {
            Fatal(0, "Bad MasterComponent File");
        }
    };

    // A header line, the four special ids, a line skipped, and the column titles.
    readHeaderLine();
    readHeaderLine();
    std::sscanf(lineText(), "MasterArmActuatorID = %d", &MasterArmActuatorID);
    readHeaderLine();
    std::sscanf(lineText(), "MasterLegActuatorID = %d", &MasterLegActuatorID);
    readHeaderLine();
    std::sscanf(lineText(), "MasterClanAntiMissileSystemID = %d", &MasterClanAntiMissileSystemID);
    readHeaderLine();
    std::sscanf(lineText(), "MasterInnerSphereAntiMissileSystemID = %d", &MasterInnerSphereAntiMissileSystemID);
    componentFile.ReadLine(dataLine, 0x1ff);
    readHeaderLine();

    for (MCMasterComponent& component : std::span(MasterComponentList).first(static_cast<size_t>(MasterComponentRows)))
    {
        if (componentFile.ReadLine(dataLine, 0x1ff) == 0)
        {
            return -1;
        }

        component.InitExcel(line(), weaponRangeFactor, sensorRangeFactor);
    }

    componentFile.Close();
    return 0;
}
