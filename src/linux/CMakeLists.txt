# The Linux build of MechCommander Redux HD (Windows builds with src/MCRedux.slnx, the Mac with src/mac): SDL3 and
# mimalloc from src/lib, MCCore as a static library, the game (MCRedux), the map editor's program beside it (MCEditor)
# and the test suite (mc_tests), with the sources the Visual Studio projects list. The GPU renderer runs on SDL GPU's
# Vulkan driver, with the HLSL shaders compiled to SPIR-V, as on Windows. What isn't Linux's own is in src/cmake: the
# source lists, the libraries, the map editor's core and the version.
#
# Needs CMake, Ninja, GCC 14 or later, glslang, NASM, and the development packages of the window and sound systems SDL
# should have (Wayland, X11, PipeWire, PulseAudio, ALSA; .github/workflows/linux.yml has Ubuntu's names). SDL loads
# their libraries when the game runs.
#
#   cmake -S src/linux -B src/linux/build -G Ninja && cmake --build src/linux/build
#
# From Lukas-tek-no-logic's Linux build, pull request 7: the compiler's check, the paths, the shaders and what usrsctp
# finds on Linux.
cmake_minimum_required(VERSION 3.24)

project(MCReduxLinux LANGUAGES C CXX ASM_NASM)

# The port uses C++23 throughout; libstdc++ has what it needs (<print> among it) from GCC 14.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 14)
  message(FATAL_ERROR "The Linux build needs GCC 14 or later; this is GCC ${CMAKE_CXX_COMPILER_VERSION}.")
endif()

set(MC_SRC ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Source paths the program holds (asserts' std::source_location, __FILE__) start at the checkout, not the folder it was
# built in, so a release names no one's computer or account. The headers are reached through src/linux/.., so that has a
# map of its own (the last one that fits is used). Not NASM's: its -f is the object's format.
get_filename_component(MC_CHECKOUT ${MC_SRC}/.. ABSOLUTE)
add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-ffile-prefix-map=${MC_CHECKOUT}/=>"
                    "$<$<COMPILE_LANGUAGE:C,CXX>:-ffile-prefix-map=${MC_SRC}/=src/>")
# GCC's C++ library is linked in: a player's system may have an older one.
add_link_options(-static-libgcc -static-libstdc++)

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

include(${MC_SRC}/cmake/sources.cmake)
set(MC_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)

# MCVersion.h, from version.json and the commit count on every build as on Windows (version.cmake).
add_custom_target(mc_version
  COMMAND ${CMAKE_COMMAND} -DREPO_DIR=${MC_SRC}/.. -DOUTPUT=${MC_GENERATED_DIR}/MCVersion.h
          -P ${MC_SRC}/cmake/version.cmake
  BYPRODUCTS ${MC_GENERATED_DIR}/MCVersion.h
  COMMENT "Getting the version from version.json and git"
  VERBATIM)

# The GPU renderer's shaders: the HLSL MCCore.vcxproj compiles with dxc on Windows, compiled here with glslang (which
# distributions package) into the same headers, shaders/<name>.spv.h.
find_program(MC_GLSLANG glslangValidator REQUIRED)
set(MC_SHADER_HEADERS)

foreach(shader IN LISTS MCCORE_SHADERS)
  get_filename_component(name ${shader} NAME_WE)

  if(shader MATCHES "\\.pshader$")
    set(stage frag)
  else()
    set(stage vert)
  endif()

  set(spirv ${MC_GENERATED_DIR}/shaders/${name}.spv)
  set(header ${MC_GENERATED_DIR}/shaders/${name}.spv.h)
  add_custom_command(
    OUTPUT ${header}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${MC_GENERATED_DIR}/shaders
    COMMAND ${MC_GLSLANG} -D -V -e main -S ${stage} --target-env vulkan1.0 --quiet -o ${spirv} ${shader}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${spirv} -DOUTPUT=${header} -DNAME=MC_${name}_spirv
            -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_spirv.cmake
    # A shader may include another (draw_basic.pshader includes draw.pshader, the draw shaders pixels.hlsli): each is
    # made again when any changes.
    DEPENDS ${MCCORE_SHADERS} ${MCCORE_SHADER_INCLUDES} ${CMAKE_CURRENT_SOURCE_DIR}/embed_spirv.cmake
    COMMENT "Compiling HLSL shader ${name} to SPIR-V"
    VERBATIM)
  list(APPEND MC_SHADER_HEADERS ${header})
endforeach()

add_custom_target(mc_shaders DEPENDS ${MC_SHADER_HEADERS})

# The libraries and the map editor's core, which src/cmake holds, with what is Linux's own in them.
# What usrsctp's checks find on Linux.
set(MC_USRSCTP_DEFINITIONS _GNU_SOURCE HAVE_SYS_QUEUE_H HAVE_LINUX_IF_ADDR_H HAVE_LINUX_RTNETLINK_H
                           HAVE_NETINET_IP_ICMP_H HAVE_NET_ROUTE_H HAVE_STDATOMIC_H)
# dav1d's x86-64 assembly, the files Windows assembles (MCCore.vcxproj's MCDav1dAsm), which decode the movies two to
# three times as fast, and cpu.c, which chooses among them (MC_DAV1D_X86_ASM turns it on in config.h). They include from
# dav1d's folder and its src.
set(MC_DAV1D_DEFINITIONS _GNU_SOURCE MC_DAV1D_X86_ASM)
mc_vcxproj_items(MC_DAV1D_ASM_SOURCES ${MC_SRC}/lib/MCCore/MCCore.vcxproj "" MCDav1dAsm
                 "\\$\\(MCLibDir\\)dav1d-1\\.5\\.5[^\"]+\\.asm")
list(TRANSFORM MC_DAV1D_ASM_SOURCES REPLACE "^/\\$\\(MCLibDir\\)" "${MC_SRC}/lib/")
set_source_files_properties(${MC_DAV1D_ASM_SOURCES} PROPERTIES INCLUDE_DIRECTORIES ${MC_SRC}/lib/dav1d-1.5.5/src)
list(APPEND MC_DAV1D_ASM_SOURCES ${MC_SRC}/lib/dav1d-1.5.5/src/x86/cpu.c)
include(${MC_SRC}/cmake/libraries.cmake)
include(${MC_SRC}/cmake/curl.cmake)
include(${MC_SRC}/cmake/editor.cmake)
# bc7enc_rdo's ert.h leaves <cstdint> to the headers before it, which libstdc++'s don't bring in.
set_source_files_properties(${MC_SRC}/lib/bc7enc_rdo/ert.cpp PROPERTIES COMPILE_OPTIONS "-w;-include;cstdint")

include(${MC_SRC}/cmake/game.cmake)

# What Linux does for the game where Windows has its *Win.cpp files and the Mac its *Mac.mm: the downloads, the internet
# games and the relay's trust (MC_CURL_SOURCES), the AppImage's updates, the search of the home folder for a copy of the
# game, the memory, the reports and the crashes' trace.
set(MC_LINUX_OWN ${MC_SRC}/apps/MCRedux/MCMemorySystemLinux.cpp ${MC_SRC}/apps/MCRedux/MCTelemetryLinux.cpp
                 ${MC_SRC}/apps/MCRedux/MCCrashTraceLinux.cpp)
set_source_files_properties(${MC_LINUX_OWN} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# Vulkan's types, for the cards' memory: from SDL's copy of Khronos' headers, for that file alone.
set_source_files_properties(${MC_SRC}/apps/MCRedux/MCMemorySystemLinux.cpp PROPERTIES
                            INCLUDE_DIRECTORIES ${MC_SRC}/lib/SDL-release-3.4.22/src/video/khronos)
set(MC_LINUX_BACKEND ${MC_CURL_SOURCES} ${MC_APPIMAGE_SOURCES} ${MC_HOME_SEARCH_SOURCES} ${MC_LINUX_OWN})

add_executable(MCRedux ${MCREDUX_SOURCES} ${MC_LINUX_BACKEND})
target_include_directories(MCRedux PRIVATE ${MC_SRC}/apps/MCRedux)
target_precompile_headers(MCRedux PRIVATE ${MC_SRC}/apps/MCRedux/stdafx.h)
target_link_libraries(MCRedux PRIVATE MCCore CURL::libcurl)

# Port-only: the map editor's program beside the game's, as MCEditor.exe is on Windows: its core, and so the map command
# (--map, apps/MCEditor/MapCommand.h), without its windows.
add_executable(MCEditor ${MC_EDITOR_DIR}/portable/PortableMain.cpp ${MC_SRC}/apps/MCRedux/MCGameFolder.cpp
                        ${MC_SRC}/apps/MCRedux/MCRestart.cpp ${MC_SRC}/apps/MCRedux/MCAppImage.cpp
                        ${MC_SRC}/apps/MCRedux/MCSteamVariables.cpp ${MC_HOME_SEARCH_SOURCES})
target_link_libraries(MCEditor PRIVATE mc_editor MCCore)

# A crash's places have their lines, as Windows' .pdb files give them, in the programs as built, which the run keeps.
# The AppImage's are stripped of them (appimage.sh).
foreach(program_part IN ITEMS MCCore mc_editor MCRedux MCEditor)
  target_compile_options(${program_part} PRIVATE -g1)
endforeach()

add_executable(mc_tests ${MCTESTS_SOURCES} ${MC_LINUX_BACKEND})
target_include_directories(mc_tests PRIVATE ${MC_SRC}/apps/MCRedux)
# xxHash, as every Windows project has it (MechCommander.props): the tests' version 2 archives' table hashes.
target_include_directories(mc_tests PRIVATE ${MC_SRC}/lib/xxHash-0.8.4)
target_precompile_headers(mc_tests PRIVATE ${MC_SRC}/apps/MCRedux/stdafx.h)
# The map editor's core's tests see its headers as the library builds them. The Mac's list again (src/mac/CMakeLists.txt),
# which the Mac editor's window is adding to on a branch of its own: once that's in, the two become one in src/cmake.
set_source_files_properties(${MC_SRC}/apps/MCRedux/tests/CampaignEventTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/CampaignPlayTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorMapTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorEventTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorObjectiveTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorPlayTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EditorWriterTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/EventsEditTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/FinishedMapTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/MapCommandTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/MissionFileTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/MissionForceTests.cpp
                            ${MC_SRC}/apps/MCRedux/tests/MissionReadBackTests.cpp PROPERTIES
                            SKIP_PRECOMPILE_HEADERS ON COMPILE_DEFINITIONS MC_EDITOR_PORTABLE)
target_link_libraries(mc_tests PRIVATE mc_editor MCCore CURL::libcurl)

# The remade menus' files in a ui folder beside the programs, copied again whenever one changes.
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/mc_ui.stamp
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${MC_SRC}/res/ui ${CMAKE_CURRENT_BINARY_DIR}/ui
  COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_CURRENT_BINARY_DIR}/mc_ui.stamp
  DEPENDS ${MC_UI_FILES}
  COMMENT "Copying the menus' files beside the programs"
  VERBATIM)
add_custom_target(mc_ui DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/mc_ui.stamp)
add_dependencies(MCRedux mc_ui)
add_dependencies(mc_tests mc_ui)
