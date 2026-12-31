# The map editor's core without its windows (src/apps/MCEditor, an MFC program on Windows): the same source files, built
# with portable/'s stand-ins for the few MFC and Windows types they use (MC_EDITOR_PORTABLE, see its stdafx.h), so a
# command or a test opens, changes, checks and saves a map or a mission as the editor does. A file with one of MFC's
# windows in it stays out; the window of the systems without MFC is another library (editor_window.cmake).
#
# What the builds made with CMake share, as libraries.cmake, which comes first. MC_EDITOR_OPTIONS, set by the system's
# CMakeLists.txt, are the compiler's options for it.
set(MC_EDITOR_DIR ${MC_SRC}/apps/MCEditor)
set(MC_EDITOR_PORTABLE_SOURCES)

foreach(name PortableApp PortableBitmap PortableDraw PortableFile PortableFormat PortableHandle PortableObject PortableString
             PortableText PortableTypes PortableVariant)
  list(APPEND MC_EDITOR_PORTABLE_SOURCES ${MC_EDITOR_DIR}/portable/${name}.cpp)
endforeach()

set(MC_EDITOR_SOURCES)

foreach(name BrushTool BuildingLooks BuildingSettingsEdit CampaignCheck CampaignDocument CampaignEdit CampaignFile CampaignWrite ControlLink DamageTool DaoDatabase DaoRecordset DistributionFile DistributionWrite DrawnState DropZoneEdit DropZoneRecord DropZoneSettingsEdit EditorAction EditorFiles EditorGuide
             EditorHdArt EditorMessage EditorHdPictures EditorMap EditorMapDraw EditorMapEdit EditorMapSave EditorObject EditorPalette EditorTacticalImages EditorTacticalMap
             EditorTile EditorTool EditorUtil EventFindings EventPartEdit EventSettingsLayout EventsBoxEdit FileNumbers FindModel FinishedMaps FitAbl FitAblFit FitAblObjectives FitAblSchema
             FitAblScript FitAblStructures FitAblUnits GameFiles GameUpdate GroundTools GroupAction HdMapDrawer HdTacticalMap HeightEdit HillTool IconPaths JetDatabase KeptMovement
             LibraryThumbnails LinkTool LookOutPtRecord
             MapCommand MapCommandCampaign MapCommandEdit MapCommandFiles MapCommandPack MapCommandPicture MapCommandPlay
             MapCommandShow MapDelete MapDocument
             MapDocumentMission MapDocumentRecovery MapDocumentSave MapEditList MapEditor MapEditorGround MapFeaturesModel MapFind MapFindDraw MapListText MapName MapOverlay
             MapPack MapPickFilter MapPickTool MapPicture MapPictureGround MapProblems MapThumbnail MapView MarkedMatch MechRecord MissionEvents MissionEventsEdit MissionFile MissionForce
             MissionForceAction
             OwnScript MissionForceEdit MissionForceText MissionKind MissionReadBack MissionReader MissionReaderBuildings MissionReaderCompare MissionReaderObjectives MissionRecordSet MissionRecovery MissionSave MissionScriptMeaning MissionScriptText MissionSettingsEdit
             MissionStock MissionText MissionTextFile MissionWriteBack ModCommand ModCommandFolder
             MoverObject MultiMap NewMapModel ObjectCopy ObjectLibrary ObjectSettingsAction Objective
             ObjectiveEdit ObjectiveMainRecord ObjectiveMarks ObjectiveRecord ObjectiveSettings OrderEdit OverlayTools Parameter ParameterEdit ParameterWrite PasteTool PictureCanvas PictureFont
             PieceCatalog PieceCatalogPictures PilotRecord PlaceMoverTool PlaceObjectTool QuietSave RotateTool SalvageRecord SaveBackup SaveName ScriptCarry ScriptConditions ScriptMistake ScriptOutline ScriptRules ScriptTranslator ScriptTree SelectTool SoloReadBack SoloScriptEvents SprayTreesTool StaticObject StructureLink StructureRecord TacticalMapShape TakenReferences Thumbnail TileLibrary
             TilePaste ToolFactory TypedNumber UndoList UnitBrain UnitBrainWrite UnitRecord UnitSettingsAction UnitSettingsEdit VbRuntime VertexTool ViewTools WaysOut X87Extended ai/move lib/aerror
             lib/fastfile lib/ffile lib/file lib/lzcomp lib/packet portable/PortableWindow
             vfx/alphapalette vfx/vfxa_shape vfx/vfxnshape vfx/vfxtile)
  list(APPEND MC_EDITOR_SOURCES ${MC_EDITOR_DIR}/${name}.cpp)
endforeach()

# Its string table, menus and bitmaps, from its resource script.
set(MC_EDITOR_RESOURCES ${MC_GENERATED_DIR}/editor/EditorStrings.inc ${MC_GENERATED_DIR}/editor/EditorBitmaps.inc
                        ${MC_GENERATED_DIR}/editor/EditorMenus.inc)
file(GLOB MC_EDITOR_BITMAPS ${MC_EDITOR_DIR}/res/bitmap_*.bmp)
add_custom_command(OUTPUT ${MC_EDITOR_RESOURCES}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${MC_GENERATED_DIR}/editor
  COMMAND ${CMAKE_COMMAND} -DRC=${MC_EDITOR_DIR}/MCEditor.rc -DSTRINGS=${MC_GENERATED_DIR}/editor/EditorStrings.inc
          -DBITMAPS=${MC_GENERATED_DIR}/editor/EditorBitmaps.inc
          -DMENUS=${MC_GENERATED_DIR}/editor/EditorMenus.inc -P ${CMAKE_CURRENT_LIST_DIR}/editor_resources.cmake
  DEPENDS ${MC_EDITOR_DIR}/MCEditor.rc ${MC_EDITOR_BITMAPS} ${CMAKE_CURRENT_LIST_DIR}/editor_resources.cmake
  COMMENT "Getting the map editor's strings, menus and bitmaps from MCEditor.rc"
  VERBATIM)
set_source_files_properties(${MC_EDITOR_PORTABLE_SOURCES} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# SQLite, the mission database's engine, as MCEditor.vcxproj builds it.
add_library(mc_sqlite STATIC ${MC_SRC}/lib/sqlite-3.50.4/sqlite3.c)
target_compile_definitions(mc_sqlite PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION)
target_compile_options(mc_sqlite PRIVATE -w)
target_include_directories(mc_sqlite PUBLIC ${MC_SRC}/lib/sqlite-3.50.4)
add_library(mc_editor STATIC ${MC_EDITOR_SOURCES} ${MC_EDITOR_PORTABLE_SOURCES} ${MC_EDITOR_RESOURCES})
target_compile_definitions(mc_editor PRIVATE MC_EDITOR_PORTABLE)
target_compile_options(mc_editor PRIVATE ${MC_EDITOR_OPTIONS})
target_include_directories(mc_editor PRIVATE ${MC_EDITOR_DIR} ${MC_GENERATED_DIR}/editor)
target_precompile_headers(mc_editor PRIVATE ${MC_EDITOR_DIR}/stdafx.h)
target_link_libraries(mc_editor PUBLIC MCCore mc_sqlite)
