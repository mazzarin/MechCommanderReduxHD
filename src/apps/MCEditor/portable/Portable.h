#pragma once

// The port's own: what the map editor's window-free core uses of MFC and Windows, on the standard library, so the same
// source files build without MFC (the mc_editor library, MC_EDITOR_PORTABLE). stdafx.h includes this in place of the
// afx headers. Only what the core uses, each doing what its original does; this isn't a general MFC.

#include "PortableTypes.h"

#include "PortableHandle.h"

#include "PortableFormat.h"

#include "PortableString.h"

#include "PortableObject.h"

#include "PortableApp.h"

#include "PortableIntrinsics.h"

#include "PortableResource.h"

#include "PortableFile.h"

#include "PortableBitmap.h"

#include "PortableDraw.h"

#include "PortableVariant.h"

#include "PortableMessage.h"

#include "PortableNames.h"
