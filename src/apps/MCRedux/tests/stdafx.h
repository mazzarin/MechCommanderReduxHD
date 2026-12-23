#pragma once

#include "../stdafx.h"

// Port-only: Windows' quick build reads the tests' own headers once, in their precompiled header (mc_tests.vcxproj's
// MCTestsQuick): each test file read them again, most of its compiling. The other builds go without them, so a test file
// missing an include of its own still shows there.
#ifdef MC_TESTS_PRECOMPILED
#include "MCMenusPictures.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "MCTestMenus.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "mission/MCScenario.h"
#include "object/MCBattleMech.h"
#endif
