# The macOS build of MechCommander Redux (Windows builds with src/MCRedux.slnx): SDL3 and mimalloc from src/lib,
# MCCore as a static library, the game (MechCommander Redux.app) and the test suite (mc_tests), with the sources the
# Visual Studio projects list. The GPU renderer runs on SDL GPU's Metal driver, with the HLSL shaders compiled to MSL.
# What isn't the Mac's own is in src/cmake: the source lists, the libraries, the map editor's core and the version.
#
#   brew install cmake glslang spirv-cross
#   cmake -S src/mac -B src/mac/build && cmake --build src/mac/build --parallel "$(sysctl -n hw.ncpu)"
cmake_minimum_required(VERSION 3.24)

set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "The oldest macOS the build runs on")
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "The architectures to build (Apple Silicon)")
project(MCReduxMac LANGUAGES C CXX OBJC OBJCXX ASM)

# The port uses C++23 throughout. Apple's libc++ has what it needs from Xcode 16.3 (AppleClang 17), with std::jthread
# and std::stop_token behind -fexperimental-library before Xcode 26.
if(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 17)
  message(FATAL_ERROR "The Mac build needs Xcode 16.3 or later (AppleClang 17); this is AppleClang "
                      "${CMAKE_CXX_COMPILER_VERSION}.")
endif()

set(MC_SRC ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Source paths the program holds (asserts' std::source_location, __FILE__) start at the checkout, not the folder it
# was built in, so a release names no one's Mac or account.
get_filename_component(MC_CHECKOUT ${MC_SRC}/.. ABSOLUTE)
add_compile_options(-ffile-prefix-map=${MC_CHECKOUT}/=)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
add_subdirectory(${MC_SRC}/lib/SDL-release-3.4.22 sdl EXCLUDE_FROM_ALL)

set(MI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(MI_BUILD_OBJECT OFF CACHE BOOL "" FORCE)
set(MI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
# new and delete come from mimalloc-new-delete.h in MCAllocator.cpp, as on Windows.
set(MI_OVERRIDE OFF CACHE BOOL "" FORCE)
add_subdirectory(${MC_SRC}/lib/mimalloc-3.3.1 mimalloc EXCLUDE_FROM_ALL)
# macOS's libSystem holds pthread, which SDL already links (-lpthread); mimalloc's own -lpthread after it only makes
# Apple's linker warn of a duplicate library.
get_target_property(MC_MIMALLOC_LINKS mimalloc-static INTERFACE_LINK_LIBRARIES)
list(FILTER MC_MIMALLOC_LINKS EXCLUDE REGEX "pthread")
set_target_properties(mimalloc-static PROPERTIES INTERFACE_LINK_LIBRARIES "${MC_MIMALLOC_LINKS}")

include(${MC_SRC}/cmake/sources.cmake)
set(MC_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)

include(CheckCXXSourceCompiles)
set(MC_JTHREAD_TEST "#include <thread>\nint main() { std::jthread t([](std::stop_token) {}); t.request_stop(); }")
check_cxx_source_compiles("${MC_JTHREAD_TEST}" MC_HAS_JTHREAD)
set(MC_EXPERIMENTAL_LIBRARY "")

if(NOT MC_HAS_JTHREAD)
  set(MC_EXPERIMENTAL_LIBRARY -fexperimental-library)
endif()

# Personal build: the reports' server (main/MCTelemetry.h), an https address the Info.plist names: the project's
# reports Worker (tools/cloudflare/reports in the workspace); empty, the app sends no reports.
set(MC_REPORTS_URL "https://mechcommander-redux-reports.mazzarin.workers.dev" CACHE STRING "The reports' server (https), or empty for none")

# MCVersion.h and the apps' Info.plists (the game's and the map editor's), from version.json and the commit count on every
# build as on Windows (version.cmake).
add_custom_target(mc_version
  COMMAND ${CMAKE_COMMAND} -DREPO_DIR=${MC_SRC}/.. -DOUTPUT=${MC_GENERATED_DIR}/MCVersion.h
          -DPLIST_TEMPLATE=${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in -DPLIST=${MC_GENERATED_DIR}/Info.plist
          -DEDITOR_PLIST_TEMPLATE=${CMAKE_CURRENT_SOURCE_DIR}/EditorInfo.plist.in
          -DEDITOR_PLIST=${MC_GENERATED_DIR}/EditorInfo.plist
          -DMIN_MACOS=${CMAKE_OSX_DEPLOYMENT_TARGET} -DMC_REPORTS_URL=${MC_REPORTS_URL}
          -P ${MC_SRC}/cmake/version.cmake
  BYPRODUCTS ${MC_GENERATED_DIR}/MCVersion.h ${MC_GENERATED_DIR}/Info.plist ${MC_GENERATED_DIR}/EditorInfo.plist
  COMMENT "Getting the version from version.json and git"
  VERBATIM)

# The GPU renderer's shaders: the HLSL MCCore.vcxproj compiles with dxc on Windows, compiled here with glslang (dxc
# has no macOS build), then turned into MSL with SDL GPU's Metal bindings by mc_msl.
find_program(MC_GLSLANG glslangValidator REQUIRED)
find_path(MC_SPIRV_CROSS_INCLUDE spirv_cross/spirv_msl.hpp REQUIRED)
find_library(MC_SPIRV_CROSS_MSL spirv-cross-msl REQUIRED)
find_library(MC_SPIRV_CROSS_GLSL spirv-cross-glsl REQUIRED)
find_library(MC_SPIRV_CROSS_CORE spirv-cross-core REQUIRED)

add_executable(mc_msl tools/mc_msl.cpp)
target_include_directories(mc_msl PRIVATE ${MC_SPIRV_CROSS_INCLUDE})
target_link_libraries(mc_msl PRIVATE ${MC_SPIRV_CROSS_MSL} ${MC_SPIRV_CROSS_GLSL} ${MC_SPIRV_CROSS_CORE})
# mc_msl runs only here, while building, so it is built for this Mac's macOS rather than the app's oldest: Homebrew
# builds spirv-cross for the macOS it runs on, and linking it for an older one warns. (The last version flag wins.)
execute_process(COMMAND sw_vers -productVersion OUTPUT_VARIABLE MC_HOST_MACOS OUTPUT_STRIP_TRAILING_WHITESPACE
                COMMAND_ERROR_IS_FATAL ANY)
target_compile_options(mc_msl PRIVATE -mmacosx-version-min=${MC_HOST_MACOS})
target_link_options(mc_msl PRIVATE -mmacosx-version-min=${MC_HOST_MACOS})

set(MC_SHADER_HEADERS)

foreach(shader IN LISTS MCCORE_SHADERS)
  get_filename_component(name ${shader} NAME_WE)

  if(shader MATCHES "\\.pshader$")
    set(stage frag)
  else()
    set(stage vert)
  endif()

  set(spirv ${MC_GENERATED_DIR}/shaders/${name}.spv)
  set(header ${MC_GENERATED_DIR}/shaders/${name}.msl.h)
  add_custom_command(
    OUTPUT ${header}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${MC_GENERATED_DIR}/shaders
    COMMAND ${MC_GLSLANG} -D -V -e main -S ${stage} --target-env vulkan1.0 --quiet -o ${spirv} ${shader}
    COMMAND mc_msl ${spirv} ${header} MC_${name}_msl
    # A shader may include another (draw_basic.pshader includes draw.pshader, the draw shaders pixels.hlsli): each is
    # made again when any changes.
    DEPENDS ${MCCORE_SHADERS} ${MCCORE_SHADER_INCLUDES} mc_msl
    COMMENT "Compiling HLSL shader ${name} to MSL"
    VERBATIM)
  list(APPEND MC_SHADER_HEADERS ${header})
endforeach()

add_custom_target(mc_shaders DEPENDS ${MC_SHADER_HEADERS})

# The libraries and the map editor's core, which src/cmake holds, with what is the Mac's own in them.
# What usrsctp's checks find on macOS.
set(MC_USRSCTP_DEFINITIONS __APPLE_USE_RFC_2292 HAVE_SYS_QUEUE_H HAVE_NET_ROUTE_H HAVE_NETINET_IP_ICMP_H HAVE_STDATOMIC_H
                           HAVE_SA_LEN HAVE_SIN_LEN HAVE_SIN6_LEN HAVE_SCONN_LEN)
# dav1d's arm64 assembly, the 8-bit files meson builds, which decode the movies about three times as fast (MC_DAV1D_ASM
# turns it on in config.h).
set(MC_DAV1D_DEFINITIONS MC_DAV1D_ASM)
set(MC_DAV1D_ASM_SOURCES ${MC_SRC}/lib/dav1d-1.5.5/src/arm/cpu.c)

foreach(name cdef filmgrain ipred itx lf_mask loopfilter looprestoration looprestoration_common mc mc_dotprod msac
             refmvs)
  list(APPEND MC_DAV1D_ASM_SOURCES ${MC_SRC}/lib/dav1d-1.5.5/src/arm/64/${name}.S)
endforeach()

# Windows links a class declared as a struct as another type.
set(MC_EDITOR_OPTIONS -Werror=mismatched-tags)
include(${MC_SRC}/cmake/libraries.cmake)
include(${MC_SRC}/cmake/editor.cmake)

# The files Visual Studio builds without the precompiled header, because Windows.h (or here CoreGraphics) and MCCore's
# Win32 stand-ins can't meet.
set(MC_APP_NO_PCH ${MC_SRC}/apps/MCRedux/MCConsole.cpp ${MC_SRC}/apps/MCRedux/MCCrashTrace.cpp
                  ${MC_SRC}/apps/MCRedux/MCEditorApp.cpp
                  ${MC_SRC}/apps/MCRedux/MCGameFolder.cpp ${MC_SRC}/apps/MCRedux/MCTelemetryWin.cpp
                  ${MC_SRC}/apps/MCRedux/MCHttpGetWin.cpp ${MC_SRC}/apps/MCRedux/MCRestart.cpp
                  ${MC_SRC}/apps/MCRedux/MCSetupRunWin.cpp ${MC_SRC}/apps/MCRedux/MCWebSocketWin.cpp
                  ${MC_SRC}/apps/MCRedux/MCMemorySystemWin.cpp ${MC_SRC}/apps/MCRedux/MCSystemTrustWin.cpp
                  ${MC_SRC}/apps/MCRedux/MCTouchpadWatchWin.cpp ${MC_SRC}/apps/MCRedux/MCDisplayDriverWin.cpp
                  ${MC_SRC}/apps/MCRedux/tests/IceChannelTests.cpp)
set_source_files_properties(${MC_APP_NO_PCH} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

# The game, as "MechCommander Redux.app": upstream's icon at the Mac's sizes (src/res/MCRedux.icns), and the
# Info.plist version.cmake writes, put in once the app is built and sealed with an ad-hoc signature, which Apple silicon
# needs to run it at all.
set(MC_ICON ${MC_SRC}/res/MCRedux.icns)
set_source_files_properties(${MC_ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
# Port-only (SPEC-menus.md): the remade menus' documents and style sheets (src/res/ui), in the app's resources' ui
# folder, where SDL's base path finds them (ui/MCRmlSystem.h); the tests' beside mc_tests.
# The face's files and their licence in its fonts folder, the new art in its art folder (each kept in its own folder),
# and the menus' data (missions.json: the missions' names).
file(GLOB_RECURSE MC_UI_FILES CONFIGURE_DEPENDS ${MC_SRC}/res/ui/*.rml ${MC_SRC}/res/ui/*.rcss ${MC_SRC}/res/ui/*.ttf
     ${MC_SRC}/res/ui/*.txt ${MC_SRC}/res/ui/*.png ${MC_SRC}/res/ui/*.json)
foreach(ui_file ${MC_UI_FILES})
  file(RELATIVE_PATH ui_relative ${MC_SRC}/res/ui ${ui_file})
  get_filename_component(ui_folder "${ui_relative}" DIRECTORY)
  set_source_files_properties(${ui_file} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/ui/${ui_folder})
endforeach()
#
# Personal build: the app updates itself through Sparkle (src/lib/Sparkle-2.10.1, its framework as released), which the
# Mac-only MCSparkleUpdater.mm drives; the framework is copied into Contents/Frameworks before the app is signed.
set(MC_SPARKLE ${MC_SRC}/lib/Sparkle-2.10.1)
set(MC_SPARKLE_UPDATER ${MC_SRC}/apps/MCRedux/MCSparkleUpdater.mm)
set_source_files_properties(${MC_SPARKLE_UPDATER} PROPERTIES SKIP_PRECOMPILE_HEADERS ON
                            COMPILE_OPTIONS "-fobjc-arc;-F${MC_SPARKLE}")
# Personal build: the reports' backend on the Mac (MCTelemetryMac.mm: IOKit for the machine and its power), the
# updates' downloads (MCHttpGetMac.mm: NSURLSession), the internet games' service (MCWebSocketMac.mm: NSURLSession) and
# the HD caches' room (MCMemorySystemMac.mm: the memory pressure and Metal's working set) and the trust in
# MechCommander Online's relay (MCSystemTrustMac.mm: Security).
set(MC_TELEMETRY_BACKEND ${MC_SRC}/apps/MCRedux/MCTelemetryMac.mm ${MC_SRC}/apps/MCRedux/MCHttpGetMac.mm
                         ${MC_SRC}/apps/MCRedux/MCWebSocketMac.mm ${MC_SRC}/apps/MCRedux/MCMemorySystemMac.mm
                         ${MC_SRC}/apps/MCRedux/MCSystemTrustMac.mm)
set_source_files_properties(${MC_TELEMETRY_BACKEND} PROPERTIES SKIP_PRECOMPILE_HEADERS ON COMPILE_OPTIONS -fobjc-arc)
# Built as MCReduxApp; MCRedux finishes it on every build, once all of it is in (a link's POST_BUILD runs before the
# resources' copies, or not at all when only they change): the Info.plist version.cmake wrote (configuring puts CMake's
# own in, without the version, the identifier or Sparkle's key, and changes nothing that would relink), Sparkle, the map
# editor's app (editor.cmake), signed already, in Contents/Helpers, where the game's MCEditorApp.h looks for it (an older
# build had its program beside the game's), then the signature.
set(MC_EDITOR_APP "MechCommander Mission Editor")
add_executable(MCReduxApp MACOSX_BUNDLE ${MCREDUX_SOURCES} ${MC_SPARKLE_UPDATER} ${MC_TELEMETRY_BACKEND} ${MC_ICON}
                          ${MC_UI_FILES})
set_target_properties(MCReduxApp PROPERTIES OUTPUT_NAME "MechCommander Redux")
target_include_directories(MCReduxApp PRIVATE ${MC_SRC}/apps/MCRedux)
target_precompile_headers(MCReduxApp PRIVATE ${MC_SRC}/apps/MCRedux/stdafx.h)
target_link_options(MCReduxApp PRIVATE -F${MC_SPARKLE} "-Wl,-rpath,@executable_path/../Frameworks")
target_link_libraries(MCReduxApp PRIVATE MCCore "-framework CoreGraphics" "-framework Foundation" "-framework IOKit"
                      "-framework Metal" "-framework Security" "-framework Sparkle")
add_custom_target(MCRedux ALL
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MC_GENERATED_DIR}/Info.plist
          $<TARGET_BUNDLE_CONTENT_DIR:MCReduxApp>/Info.plist
  COMMAND ${CMAKE_COMMAND} -E rm -rf $<TARGET_BUNDLE_CONTENT_DIR:MCReduxApp>/Frameworks/Sparkle.framework
  COMMAND ditto ${MC_SPARKLE}/Sparkle.framework $<TARGET_BUNDLE_CONTENT_DIR:MCReduxApp>/Frameworks/Sparkle.framework
  COMMAND ${CMAKE_COMMAND} -E rm -rf $<TARGET_BUNDLE_CONTENT_DIR:MCReduxApp>/Helpers
          $<TARGET_BUNDLE_CONTENT_DIR:MCReduxApp>/MacOS/MCEditor
  COMMAND ditto $<TARGET_BUNDLE_DIR:MCEditorApp> $<TARGET_BUNDLE_CONTENT_DIR:MCReduxApp>/Helpers/${MC_EDITOR_APP}.app
  COMMAND codesign --force --sign - $<TARGET_BUNDLE_DIR:MCReduxApp>
  COMMENT "Signing MechCommander Redux.app (ad hoc), Sparkle and the map editor inside"
  VERBATIM)
add_dependencies(MCRedux MCReduxApp MCEditor MCEditorMac mc_version)

# Port-only: the Mac's shared installer, "Install MechCommander Redux HD.app" (SPEC-install-and-updates.md's The shared
# installer): the files of MCCore's that MCInstaller.vcxproj lists (the signed files and the key list, nothing of the
# content's, under the installer's own stdafx.h, found first), libsodium, the game's Mac transfer and its own window and
# download. Windows' painting and the menus' faces in its resources; the Info.plist fixed, as it's built once and kept.
# The faces are copies of its own: a source file's place in a bundle is the same for every target, and the game's are
# in its ui folder. Built as MCInstallerMacApp; MCInstallerMac signs it once all of it is in, on every build.
mc_vcxproj_items(MC_INSTALLER_SHARED ${MC_SRC}/apps/MCInstaller/MCInstaller.vcxproj "" ClCompile
                 "\\$\\(MCLibDir\\)MCCore[^\"]+\\.cpp")
list(TRANSFORM MC_INSTALLER_SHARED REPLACE "^/\\$\\(MCLibDir\\)" "${MC_SRC}/lib/")
set(MC_INSTALLER_MAC ${MC_SRC}/apps/MCInstaller/MCInstallerMac.mm ${MC_SRC}/apps/MCInstaller/MCSetupPlaceMac.mm
                     ${MC_SRC}/apps/MCRedux/MCHttpGetMac.mm)
set(MC_INSTALLER_RESOURCES ${MC_SRC}/apps/MCInstaller/painting.jpg)
foreach(face SairaSemiCondensed-Medium.ttf SairaSemiCondensed-SemiBold.ttf)
  configure_file(${MC_SRC}/res/ui/fonts/${face} ${CMAKE_CURRENT_BINARY_DIR}/installer-resources/${face} COPYONLY)
  list(APPEND MC_INSTALLER_RESOURCES ${CMAKE_CURRENT_BINARY_DIR}/installer-resources/${face})
endforeach()
set_source_files_properties(${MC_INSTALLER_RESOURCES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
add_executable(MCInstallerMacApp MACOSX_BUNDLE ${MC_INSTALLER_SHARED} ${MC_INSTALLER_MAC} ${MC_INSTALLER_RESOURCES}
                                 ${MC_ICON})
set_target_properties(MCInstallerMacApp PROPERTIES OUTPUT_NAME "Install MechCommander Redux HD"
                      MACOSX_BUNDLE_INFO_PLIST ${MC_SRC}/apps/MCInstaller/Info.plist)
set_source_files_properties(${MC_INSTALLER_MAC} PROPERTIES COMPILE_OPTIONS -fobjc-arc)
target_include_directories(MCInstallerMacApp PRIVATE ${MC_SRC}/apps/MCInstaller ${MC_SRC}/lib/MCCore
                           ${MC_SRC}/lib/nlohmann-json-3.12.0/single_include)
target_compile_definitions(MCInstallerMacApp PRIVATE SODIUM_STATIC)
target_link_libraries(MCInstallerMacApp PRIVATE mc_sodium "-framework AppKit" "-framework CoreText"
                      "-framework Foundation")
add_custom_target(MCInstallerMac ALL
  COMMAND codesign --force --sign - $<TARGET_BUNDLE_DIR:MCInstallerMacApp>
  COMMENT "Signing Install MechCommander Redux HD.app (ad hoc)"
  VERBATIM)
add_dependencies(MCInstallerMac MCInstallerMacApp)

# The tests run the Mac's real reports backend too (TelemetryBackendTests.cpp).
# The Mac's shared installer's download too (InstallerTests.cpp), POSIX alone, without the precompiled header.
set_source_files_properties(${MC_SRC}/apps/MCInstaller/MCSetupPlaceMac.mm PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
add_executable(mc_tests ${MCTESTS_SOURCES} ${MC_TELEMETRY_BACKEND} ${MC_SRC}/apps/MCInstaller/MCSetupPlaceMac.mm)
target_include_directories(mc_tests PRIVATE ${MC_SRC}/apps/MCRedux)
# xxHash, as every Windows project has it (MechCommander.props): the tests' version 2 archives' table hashes.
target_include_directories(mc_tests PRIVATE ${MC_SRC}/lib/xxHash-0.8.4)
target_precompile_headers(mc_tests PRIVATE ${MC_SRC}/apps/MCRedux/stdafx.h)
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
                            ${MC_SRC}/apps/MCRedux/tests/MapCommandTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/MissionFileTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/MissionForceTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/MissionReadBackTests.cpp PROPERTIES
                            SKIP_PRECOMPILE_HEADERS ON COMPILE_DEFINITIONS MC_EDITOR_PORTABLE)
target_link_libraries(mc_tests PRIVATE mc_editor MCCore "-framework CoreGraphics" "-framework Foundation" "-framework IOKit"
                      "-framework Metal" "-framework Security")
# The menus' documents beside mc_tests, copied again whenever one changes (not only when mc_tests is linked).
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/mc_tests_ui.stamp
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${MC_SRC}/res/ui ${CMAKE_CURRENT_BINARY_DIR}/ui
  COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_CURRENT_BINARY_DIR}/mc_tests_ui.stamp
  DEPENDS ${MC_UI_FILES}
  COMMENT "Copying the menus' documents beside mc_tests"
  VERBATIM)
add_custom_target(mc_tests_ui DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/mc_tests_ui.stamp)
add_dependencies(mc_tests mc_tests_ui)

# The map editor's window and its program.
include(${CMAKE_CURRENT_SOURCE_DIR}/editor.cmake)
