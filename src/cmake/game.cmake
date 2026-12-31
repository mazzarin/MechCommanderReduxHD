# What the game's program and tests share in the builds made with CMake, after sources.cmake: the files built without the
# precompiled header, and the remade menus' files. Each system's CMakeLists.txt makes the programs itself.

# The files Visual Studio builds without the precompiled header, because Windows.h (or a Mac's CoreGraphics) and MCCore's
# Win32 stand-ins can't meet.
set(MC_APP_NO_PCH ${MC_SRC}/apps/MCRedux/MCConsole.cpp ${MC_SRC}/apps/MCRedux/MCCrashTrace.cpp
                  ${MC_SRC}/apps/MCRedux/MCEditorApp.cpp
                  ${MC_SRC}/apps/MCRedux/MCGameFolder.cpp ${MC_SRC}/apps/MCRedux/MCTelemetryWin.cpp
                  ${MC_SRC}/apps/MCRedux/MCHttpGetWin.cpp ${MC_SRC}/apps/MCRedux/MCRestart.cpp
                  ${MC_SRC}/apps/MCRedux/MCSetupRunWin.cpp ${MC_SRC}/apps/MCRedux/MCWebSocketWin.cpp
                  ${MC_SRC}/apps/MCRedux/MCMemorySystemWin.cpp ${MC_SRC}/apps/MCRedux/MCSystemTrustWin.cpp
                  ${MC_SRC}/apps/MCRedux/MCTouchpadWatchWin.cpp ${MC_SRC}/apps/MCRedux/MCDisplayDriverWin.cpp
                  ${MC_SRC}/apps/MCRedux/MCSystemKeys.cpp
                  ${MC_SRC}/apps/MCRedux/tests/IceChannelTests.cpp)
set_source_files_properties(${MC_APP_NO_PCH} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

# Port-only (SPEC-menus.md): the remade menus' documents and style sheets (src/res/ui), which each build puts where
# SDL's base path finds them (ui/MCRmlSystem.h). The face's files and their licence in its fonts folder, the new art in
# its art folder (each kept in its own folder), and the menus' data (missions.json: the missions' names).
file(GLOB_RECURSE MC_UI_FILES CONFIGURE_DEPENDS ${MC_SRC}/res/ui/*.rml ${MC_SRC}/res/ui/*.rcss ${MC_SRC}/res/ui/*.ttf
     ${MC_SRC}/res/ui/*.txt ${MC_SRC}/res/ui/*.png ${MC_SRC}/res/ui/*.json)
