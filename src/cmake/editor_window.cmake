# Port-only (Redux HD): the map editor's window on the systems without MFC (src/apps/MCEditor/window, over SDL and RmlUi),
# and what its tests and the core's need. What the builds made with CMake share: after the editor's core (editor.cmake) and
# the tests' program (mc_tests). MC_EDITOR_MENU_BAR, set by the system's CMakeLists.txt, is its own menu bar's file, where
# it has one.

set(MC_EDITOR_WINDOW_DIR ${MC_EDITOR_DIR}/window)
set(MC_EDITOR_WINDOW_SOURCES)

foreach(name BoxFields BuildingBoxes CampaignBox DropZoneBoxes EditorSettings EventBoxes FileBoxes FindPanel ForceBoxes FormBox HeightBox IconPicture LibraryPanel MainWindow MainWindowParts MapBoxes MapPanel MenuModel
             MissionBoxes NumberField ObjectiveBoxes PaneFrame PaneLayout PickList ProblemsPanel ScrollArea StartBoxes TacticalPanel UnitBoxes
             WindowBox WindowDocument WindowProgram WindowScript WindowUi)
  list(APPEND MC_EDITOR_WINDOW_SOURCES ${MC_EDITOR_WINDOW_DIR}/${name}.cpp)
endforeach()

# Built as the core is, with the same stand-ins for Windows' types.
add_library(mc_editor_window STATIC ${MC_EDITOR_WINDOW_SOURCES} ${MC_EDITOR_MENU_BAR})
target_compile_definitions(mc_editor_window PRIVATE MC_EDITOR_PORTABLE)
target_compile_options(mc_editor_window PRIVATE ${MC_EDITOR_OPTIONS})
target_include_directories(mc_editor_window PRIVATE ${MC_EDITOR_DIR} ${MC_GENERATED_DIR}/editor ${MC_GENERATED_DIR})
target_precompile_headers(mc_editor_window PRIVATE ${MC_EDITOR_DIR}/stdafx.h)
target_link_libraries(mc_editor_window PUBLIC mc_editor MCCore)
# The resource script's strings and menus are made for the core first; About shows the version.
add_dependencies(mc_editor_window mc_editor mc_version)

# The window's documents and sheets: in its app's resources, and beside the programs of the build folder, copied again
# whenever one changes.
file(GLOB MC_EDITOR_UI_FILES CONFIGURE_DEPENDS ${MC_SRC}/res/editor/*.rml ${MC_SRC}/res/editor/*.rcss)
# The first box's picture is a bitmap of the resource script.
set(MC_EDITOR_BANNER ${MC_EDITOR_DIR}/res/choose_editor.bmp)
# The game's names of its maps and missions, which are in its app and not in its folder: a copy, as the game's app has the
# file in a place of its own.
set(MC_EDITOR_NAMES ${CMAKE_CURRENT_BINARY_DIR}/editor-names/missions.json)
configure_file(${MC_SRC}/res/ui/missions.json ${MC_EDITOR_NAMES} COPYONLY)
list(APPEND MC_EDITOR_UI_FILES ${MC_EDITOR_BANNER} ${MC_EDITOR_NAMES})
set_source_files_properties(${MC_EDITOR_UI_FILES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/editor)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/mc_editor_ui.stamp
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${MC_SRC}/res/editor ${CMAKE_CURRENT_BINARY_DIR}/editor
  COMMAND ${CMAKE_COMMAND} -E copy ${MC_EDITOR_BANNER} ${MC_EDITOR_NAMES} ${CMAKE_CURRENT_BINARY_DIR}/editor
  COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_CURRENT_BINARY_DIR}/mc_editor_ui.stamp
  DEPENDS ${MC_EDITOR_UI_FILES}
  COMMENT "Copying the map editor's documents beside its program"
  VERBATIM)
add_custom_target(mc_editor_ui DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/mc_editor_ui.stamp)

# The map editor's core's tests see its headers as the library builds them.
set_source_files_properties(${MC_SRC}/apps/MCRedux/tests/CampaignBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/CampaignEventTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/CampaignPlayTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorDrawnMapTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorMapTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorEventTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorObjectiveTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorPacketTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorPlayTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWriterTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EventsEditTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/FinishedMapTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/SoloReadBackTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/ScriptEventTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/MapCommandTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/MissionFileTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/MissionForceTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/MissionReadBackTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/ModCommandTests.cpp PROPERTIES
                            SKIP_PRECOMPILE_HEADERS ON COMPILE_DEFINITIONS MC_EDITOR_PORTABLE)
# The window's tests run it unseen, by a script.
set_source_files_properties(${MC_SRC}/apps/MCRedux/tests/EditorBuildingBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorDropZoneBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorCampaignBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorEventBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorFieldTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorObjectiveBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorUnitBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWindowFileTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWindowInputTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWindowPaneTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWindowTests.cpp PROPERTIES
                            SKIP_PRECOMPILE_HEADERS ON COMPILE_DEFINITIONS MC_EDITOR_PORTABLE)
# Its headers include each other from the editor's folder.
set_source_files_properties(${MC_SRC}/apps/MCRedux/tests/CampaignPlayTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorBuildingBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorDropZoneBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorCampaignBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorEventBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorFieldTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorObjectiveBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorUnitBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWindowFileTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWindowInputTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWindowPaneTests.cpp PROPERTIES
                            INCLUDE_DIRECTORIES ${MC_EDITOR_DIR})
target_link_libraries(mc_tests PRIVATE mc_editor_window)
add_dependencies(mc_tests mc_editor_ui)
