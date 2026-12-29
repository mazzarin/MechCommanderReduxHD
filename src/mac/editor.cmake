# Port-only (Redux HD): the Mac's map editor: its window (../cmake/editor_window.cmake) with the Mac's own menu bar, and the
# program itself. CMakeLists.txt includes this last, after the editor's core (mc_editor), the game (MCReduxApp) and the
# tests (mc_tests).

set(MC_EDITOR_MENU_BAR ${MC_EDITOR_DIR}/window/MenuBarMac.mm)
set_source_files_properties(${MC_EDITOR_MENU_BAR} PROPERTIES SKIP_PRECOMPILE_HEADERS ON COMPILE_OPTIONS -fobjc-arc)
include(${MC_SRC}/cmake/editor_window.cmake)

# The program, as MCEditor.exe is on Windows: its window, and the map command (--map, apps/MCEditor/MapCommand.h). MCEditor
# is a developer's, in no app, beside the game's app in the build folder.
set(MC_EDITOR_PROGRAM_SOURCES ${MC_EDITOR_DIR}/portable/PortableMain.cpp ${MC_SRC}/apps/MCRedux/MCEditorApp.cpp
                              ${MC_SRC}/apps/MCRedux/MCGameFolder.cpp ${MC_SRC}/apps/MCRedux/MCRestart.cpp)
set(MC_EDITOR_PROGRAM_LIBRARIES mc_editor_window mc_editor MCCore "-framework CoreGraphics" "-framework Foundation"
                                "-framework IOKit" "-framework Metal" "-framework Security")
add_executable(MCEditor ${MC_EDITOR_PROGRAM_SOURCES})
target_link_libraries(MCEditor PRIVATE ${MC_EDITOR_PROGRAM_LIBRARIES})
add_dependencies(MCEditor mc_editor_ui)

# The players' is an app, "MechCommander Mission Editor.app": the window's documents and the editor's icon
# (src/res/MCEditor.icns, which tools/editor_icon.sh makes with Windows' mainframe.ico) in its resources. Built as
# MCEditorApp; MCEditorMac finishes it on every build, as MCRedux does the game's: the Info.plist version.cmake wrote,
# then the ad-hoc signature. MCRedux then puts it in the game's app, whose start links it beside that one
# (apps/MCRedux/MCEditorApp.h): so not made there, where the link goes.
set(MC_EDITOR_ICON ${MC_SRC}/res/MCEditor.icns)
set_source_files_properties(${MC_EDITOR_ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
add_executable(MCEditorApp MACOSX_BUNDLE ${MC_EDITOR_PROGRAM_SOURCES} ${MC_EDITOR_UI_FILES} ${MC_EDITOR_ICON})
set_target_properties(MCEditorApp PROPERTIES OUTPUT_NAME ${MC_EDITOR_APP}
                      RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/helpers)
target_link_libraries(MCEditorApp PRIVATE ${MC_EDITOR_PROGRAM_LIBRARIES})
add_custom_target(MCEditorMac ALL
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MC_GENERATED_DIR}/EditorInfo.plist
          $<TARGET_BUNDLE_CONTENT_DIR:MCEditorApp>/Info.plist
  COMMAND codesign --force --sign - $<TARGET_BUNDLE_DIR:MCEditorApp>
  COMMENT "Signing MechCommander Mission Editor.app (ad hoc)"
  VERBATIM)
add_dependencies(MCEditorMac MCEditorApp mc_version)
