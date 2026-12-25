#pragma once

#include "EditorText.h"
#include "MissionForceEdit.h"
#include "resource.h"

/// <summary>What the lists of the Starting Force and Shop boxes call a kind of thing: "'Mech", "Pilot".</summary>
inline CString forceKindText(ForceKind kind)
{
    switch (kind)
    {
        case ForceKind::Mech:
            return resourceText(IDS_KIND_MECH);
        case ForceKind::Vehicle:
            return resourceText(IDS_KIND_VEHICLE);
        case ForceKind::Pilot:
            return resourceText(IDS_KIND_PILOT);
        default:
            return resourceText(IDS_KIND_PART);
    }
}
