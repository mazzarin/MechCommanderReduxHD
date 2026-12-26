# Port-only (Redux HD): the map editor's program on the systems without MFC: its window (src/apps/MCEditor/window, over
# SDL and RmlUi), the program itself and the window's tests. CMakeLists.txt includes this last, after the editor's core
# (mc_editor), the game (MCReduxApp) and the tests (mc_tests).

set(MC_EDITOR_WINDOW_DIR ${MC_EDITOR_DIR}/window)
set(MC_EDITOR_WINDOW_SOURCES)

foreach(name BoxFields EditorSettings EventBoxes FileBoxes FindPanel ForceBoxes FormBox HeightBox IconPicture LibraryPanel MainWindow MainWindowParts MapBoxes MapPanel MenuModel
             MissionBoxes NumberField ObjectiveBoxes PaneFrame PaneLayout PickList ProblemsPanel ScrollArea StartBoxes TacticalPanel UnitBoxes
             WindowBox WindowDocument WindowProgram WindowScript WindowUi)
  list(APPEND MC_EDITOR_WINDOW_SOURCES ${MC_EDITOR_WINDOW_DIR}/${name}.cpp)
endforeach()

if(APPLE)
  # The Mac's own menu bar.
  set(MC_EDITOR_MENU_BAR ${MC_EDITOR_WINDOW_DIR}/MenuBarMac.mm)
  set_source_files_properties(${MC_EDITOR_MENU_BAR} PROPERTIES SKIP_PRECOMPILE_HEADERS ON COMPILE_OPTIONS -fobjc-arc)
endif()

# Built as the core is, with the same stand-ins for Windows' types.
add_library(mc_editor_window STATIC ${MC_EDITOR_WINDOW_SOURCES} ${MC_EDITOR_MENU_BAR})
target_compile_definitions(mc_editor_window PRIVATE MC_EDITOR_PORTABLE)
target_compile_options(mc_editor_window PRIVATE ${MC_EDITOR_OPTIONS})
target_include_directories(mc_editor_window PRIVATE ${MC_EDITOR_DIR} ${MC_GENERATED_DIR}/editor)
target_precompile_headers(mc_editor_window PRIVATE ${MC_EDITOR_DIR}/stdafx.h)
target_link_libraries(mc_editor_window PUBLIC mc_editor MCCore)
# The resource script's strings and menus are made for the core first.
add_dependencies(mc_editor_window mc_editor)

# The window's documents and sheets: in the app's resources, and beside the programs of the build folder, copied again
# whenever one changes.
file(GLOB MC_EDITOR_UI_FILES CONFIGURE_DEPENDS ${MC_SRC}/res/editor/*.rml ${MC_SRC}/res/editor/*.rcss)
# The first box's picture is a bitmap of the resource script.
set(MC_EDITOR_BANNER ${MC_EDITOR_DIR}/res/choose_editor.bmp)
list(APPEND MC_EDITOR_UI_FILES ${MC_EDITOR_BANNER})
set_source_files_properties(${MC_EDITOR_UI_FILES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/editor)
target_sources(MCReduxApp PRIVATE ${MC_EDITOR_UI_FILES})
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/mc_editor_ui.stamp
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${MC_SRC}/res/editor ${CMAKE_CURRENT_BINARY_DIR}/editor
  COMMAND ${CMAKE_COMMAND} -E copy ${MC_EDITOR_BANNER} ${CMAKE_CURRENT_BINARY_DIR}/editor
  COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_CURRENT_BINARY_DIR}/mc_editor_ui.stamp
  DEPENDS ${MC_EDITOR_UI_FILES}
  COMMENT "Copying the map editor's documents beside its program"
  VERBATIM)
add_custom_target(mc_editor_ui DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/mc_editor_ui.stamp)

# The program beside the game's in the app, as MCEditor.exe is on Windows: its window, and the map command (--map,
# apps/MCEditor/MapCommand.h). MCRedux copies it into the app and signs it.
add_executable(MCEditor ${MC_EDITOR_DIR}/portable/PortableMain.cpp ${MC_SRC}/apps/MCRedux/MCGameFolder.cpp
                        ${MC_SRC}/apps/MCRedux/MCRestart.cpp)
target_link_libraries(MCEditor PRIVATE mc_editor_window mc_editor MCCore "-framework CoreGraphics" "-framework Foundation"
                      "-framework IOKit" "-framework Metal" "-framework Security")
add_dependencies(MCEditor mc_editor_ui)

# The window's tests run it unseen, by a script.
set_source_files_properties(${MC_SRC}/apps/MCRedux/tests/EditorEventBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorFieldTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorObjectiveBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorUnitBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWindowFileTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWindowInputTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWindowPaneTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWindowTests.cpp PROPERTIES
                            SKIP_PRECOMPILE_HEADERS ON COMPILE_DEFINITIONS MC_EDITOR_PORTABLE)
# Its boxes' headers include each other from the editor's folder.
set_source_files_properties(${MC_SRC}/apps/MCRedux/tests/EditorEventBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorFieldTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorObjectiveBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorUnitBoxTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWindowInputTests.cpp PROPERTIES
                            INCLUDE_DIRECTORIES ${MC_EDITOR_DIR})
target_link_libraries(mc_tests PRIVATE mc_editor_window)
add_dependencies(mc_tests mc_editor_ui)
