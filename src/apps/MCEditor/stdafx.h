#pragma once

// The Mission Editor's precompiled header, as AppWizard laid it out: MFC core and extensions, common controls, OLE
// automation (the original was an automation server), afxpriv.h for WM_IDLEUPDATECMDUI, and the Feature Pack's bars,
// menus and docked panes.
//
// With MC_EDITOR_PORTABLE (the mc_editor library: the editor's core without its windows, on any system) portable/'s
// stand-ins for the few MFC and Windows types the core uses take their place.
#ifdef MC_EDITOR_PORTABLE

#include "portable/Portable.h"

#else

#ifndef VC_EXTRALEAN
#define VC_EXTRALEAN
#endif

#include <SDKDDKVer.h>

#include <afxwin.h>
#include <afxext.h>
#include <afxdisp.h>
#include <afxcmn.h>
#include <afxpriv.h>
#include <afxcontrolbars.h>

#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "resource.h"
