# The Linux build of MechCommander Redux HD (Windows builds with src/MCRedux.slnx, macOS with src/mac): SDL3, mimalloc
# and the other libraries from src/lib, MCCore as a static library, the game (MCRedux) and the test suite (mc_tests),
# with the sources the Visual Studio projects list. The GPU renderer runs on SDL GPU's Vulkan driver, with the HLSL
# shaders compiled to SPIR-V, as on Windows. Without the Mission Editor and the installer, which are Windows' (the
# installer the Mac's too).
#
# Needs CMake, Ninja, glslang, GCC 14 or later and libcurl's headers, and the development packages of the window and
# sound systems SDL should support (Wayland, X11, PipeWire, PulseAudio, ALSA). SDL loads their libraries, and the game
# libcurl's (MCCurl.h), when the game runs.
#
#   cmake -S src/linux -B src/linux/build -G Ninja && cmake --build src/linux/build
cmake_minimum_required(VERSION 3.24)

project(MCReduxLinux LANGUAGES C CXX)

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

# Source paths the program holds (asserts' std::source_location, __FILE__) start at the checkout, not the folder it
# was built in, so a release names no one's computer or account. Every source is reached through src/linux/.., so that
# goes first (the last map that fits is the one used).
get_filename_component(MC_CHECKOUT ${MC_SRC}/.. ABSOLUTE)
add_compile_options(-ffile-prefix-map=${MC_CHECKOUT}/= -ffile-prefix-map=${MC_SRC}/=src/)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
add_subdirectory(${MC_SRC}/lib/SDL-release-3.4.12 sdl EXCLUDE_FROM_ALL)

set(MI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(MI_BUILD_OBJECT OFF CACHE BOOL "" FORCE)
set(MI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
# new and delete come from mimalloc-new-delete.h in MCAllocator.cpp, as on Windows.
set(MI_OVERRIDE OFF CACHE BOOL "" FORCE)
add_subdirectory(${MC_SRC}/lib/mimalloc-3.3.1 mimalloc EXCLUDE_FROM_ALL)

include(${CMAKE_CURRENT_SOURCE_DIR}/sources.cmake)
set(MC_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)

# The reports' server (main/MCTelemetry.h, MCTelemetryLinux.cpp). Empty, so a Linux build sends no reports and asks
# nothing of the player: the project's Worker (src/mac/CMakeLists.txt) knows the Windows and Mac builds its author
# releases, not this one. A build whose reports it should take names it here.
set(MC_REPORTS_URL "" CACHE STRING "The reports' server (https), or empty for none")

# MCVersion.h, from version.json and the commit count on every build as on Windows (version.cmake).
add_custom_target(mc_version
  COMMAND ${CMAKE_COMMAND} -DREPO_DIR=${MC_SRC}/.. -DOUTPUT=${MC_GENERATED_DIR}/MCVersion.h
          -P ${CMAKE_CURRENT_SOURCE_DIR}/version.cmake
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

add_library(MCCore STATIC ${MCCORE_SOURCES})
add_dependencies(MCCore mc_shaders mc_version)
target_include_directories(MCCore PUBLIC ${MC_SRC}/lib/MCCore ${MC_SRC}/lib/mimalloc-3.3.1/include ${MC_GENERATED_DIR})
# bc7enc_rdo (the HD art pack's BC7 codec, sprite/MCBc7 wraps it): outside MCCore's project, as on Windows, and built
# without MCCore's precompiled header.
set(MC_BC7ENC_SOURCES ${MC_SRC}/lib/bc7enc_rdo/bc7enc.cpp ${MC_SRC}/lib/bc7enc_rdo/bc7decomp.cpp
                      ${MC_SRC}/lib/bc7enc_rdo/ert.cpp)
target_sources(MCCore PRIVATE ${MC_BC7ENC_SOURCES})
set_source_files_properties(${MC_BC7ENC_SOURCES} PROPERTIES SKIP_PRECOMPILE_HEADERS ON COMPILE_OPTIONS -w)
# Its ert.h leaves <cstdint> to the headers before it, which libstdc++'s don't bring in.
set_source_files_properties(${MC_SRC}/lib/bc7enc_rdo/ert.cpp PROPERTIES COMPILE_OPTIONS "-w;-include;cstdint")
target_include_directories(MCCore PRIVATE ${MC_SRC}/lib/bc7enc_rdo)
# smol-atlas (platform/MCVulkanRenderer's shared pages' places): outside MCCore's project, as on Windows, and built
# without MCCore's precompiled header.
set(MC_SMOL_ATLAS_SOURCE ${MC_SRC}/lib/smol-atlas-77a4e174/smol-atlas.cpp)
target_sources(MCCore PRIVATE ${MC_SMOL_ATLAS_SOURCE})
set_source_files_properties(${MC_SMOL_ATLAS_SOURCE} PROPERTIES SKIP_PRECOMPILE_HEADERS ON COMPILE_OPTIONS -w)
target_include_directories(MCCore PRIVATE ${MC_SRC}/lib/smol-atlas-77a4e174)
# xxHash (sound/MCHdAudio's sound identities), header-only.
target_include_directories(MCCore PRIVATE ${MC_SRC}/lib/xxHash-0.8.4)
# Vulkan's types (platform/MCGpuLimits asks a Vulkan device its largest texture), from SDL's copy of Khronos' headers,
# for that file alone, as on Windows.
set_source_files_properties(${MC_SRC}/lib/MCCore/platform/MCGpuLimits.cpp
                            PROPERTIES INCLUDE_DIRECTORIES ${MC_SRC}/lib/SDL-release-3.4.12/src/video/khronos)
# libdeflate's decompressor (lib/MCInflate's DEFLATE), in C as on Windows, so a library of its own outside MCCore's C++
# options.
set(MC_LIBDEFLATE_DIR ${MC_SRC}/lib/libdeflate-1.26)
add_library(mc_libdeflate STATIC ${MC_LIBDEFLATE_DIR}/lib/deflate_decompress.c ${MC_LIBDEFLATE_DIR}/lib/utils.c
                                 ${MC_LIBDEFLATE_DIR}/lib/x86/cpu_features.c)
target_compile_options(mc_libdeflate PRIVATE -w)
target_include_directories(mc_libdeflate PUBLIC ${MC_LIBDEFLATE_DIR})
target_link_libraries(MCCore PUBLIC mc_libdeflate)
# Zstandard's decompressor (the version 2 HD art pack's streams): the C files MCCore.vcxproj lists, as on Windows, a
# library of its own outside MCCore's C++ options; without its x86-64 assembly (its README.md).
mc_vcxproj_items(MC_ZSTD_ITEMS ${MC_SRC}/lib/MCCore/MCCore.vcxproj "" ClCompile "\\$\\(MCLibDir\\)zstd-1\\.5\\.7[^\"]+\\.c")
list(TRANSFORM MC_ZSTD_ITEMS REPLACE "^/\\$\\(MCLibDir\\)" "${MC_SRC}/lib/")
add_library(mc_zstd STATIC ${MC_ZSTD_ITEMS})
target_compile_definitions(mc_zstd PRIVATE ZSTD_DISABLE_ASM)
target_compile_options(mc_zstd PRIVATE -w)
target_include_directories(mc_zstd PUBLIC ${MC_SRC}/lib/zstd-1.5.7/lib)
target_link_libraries(MCCore PUBLIC mc_zstd)
# HDiffPatch's patcher (lib/MCFilePatch applies updates' patches): one C file, single-threaded, as on Windows.
add_library(mc_hpatch STATIC ${MC_SRC}/lib/HDiffPatch-5.1.3/libHDiffPatch/HPatch/patch.c)
target_compile_definitions(mc_hpatch PRIVATE _IS_USED_MULTITHREAD=0)
target_compile_options(mc_hpatch PRIVATE -w)
target_include_directories(mc_hpatch PUBLIC ${MC_SRC}/lib/HDiffPatch-5.1.3)
target_link_libraries(MCCore PUBLIC mc_hpatch)
# miniz's zip reader (update/MCContentStage unpacks updates' zips; the tests write some), through the game's own
# file reads, as on Windows.
add_library(mc_miniz STATIC ${MC_SRC}/lib/miniz-3.0.2/miniz.c)
target_compile_definitions(mc_miniz PRIVATE MINIZ_NO_STDIO MINIZ_NO_TIME)
target_compile_options(mc_miniz PRIVATE -w)
target_include_directories(mc_miniz PUBLIC ${MC_SRC}/lib/miniz-3.0.2)
target_link_libraries(MCCore PUBLIC mc_miniz)
# libsodium (update/MCSignedFile and lib/MCSha256: updates' signatures and files): every C file MCCore.vcxproj lists,
# libsodium's portable C as on the Mac (its README.md), a library of its own outside MCCore's C++ options.
set(MC_SODIUM_DIR ${MC_SRC}/lib/libsodium-1.0.22/src/libsodium)
mc_vcxproj_items(MC_SODIUM_ITEMS ${MC_SRC}/lib/MCCore/MCCore.vcxproj "" ClCompile
                 "\\$\\(MCLibDir\\)libsodium-1\\.0\\.22[^\"]+\\.c")
list(TRANSFORM MC_SODIUM_ITEMS REPLACE "^/\\$\\(MCLibDir\\)" "${MC_SRC}/lib/")
add_library(mc_sodium STATIC ${MC_SODIUM_ITEMS})
target_compile_definitions(mc_sodium PRIVATE CONFIGURED=1 NATIVE_LITTLE_ENDIAN=1 SODIUM_STATIC)
target_compile_options(mc_sodium PRIVATE -w)
target_include_directories(mc_sodium PRIVATE ${MC_SODIUM_DIR}/include/sodium PUBLIC ${MC_SODIUM_DIR}/include)
target_link_libraries(MCCore PUBLIC mc_sodium)
# The internet games' networking (SPEC-in-game-lobby.md): libdatachannel's data channels over Mbed TLS, usrsctp and
# libjuice, with plog's header-only logging. Each a library of its own, of every file MCCore.vcxproj lists
# (tools/vendor/ice_itemgroups.py writes them), with the settings its own CMake gives it on Linux under
# libdatachannel's (their README.md files).
function(mc_vendored_items out folder extension)
  string(REPLACE "." "\\." pattern "${folder}")
  mc_vcxproj_items(items ${MC_SRC}/lib/MCCore/MCCore.vcxproj "" ClCompile
                   "\\$\\(MCLibDir\\)${pattern}[^\"]+\\.${extension}")
  list(TRANSFORM items REPLACE "^/\\$\\(MCLibDir\\)" "${MC_SRC}/lib/")
  set(${out} ${items} PARENT_SCOPE)
endfunction()

set(MC_MBEDTLS_DIR ${MC_SRC}/lib/mbedtls-3.6.7)
mc_vendored_items(MC_MBEDTLS_ITEMS mbedtls-3.6.7 c)
add_library(mc_mbedtls STATIC ${MC_MBEDTLS_ITEMS})
# The game's additions to its configuration (mc/mc_mbedtls_config.h: its locks), for everything that includes it.
target_compile_definitions(mc_mbedtls PUBLIC "MBEDTLS_USER_CONFIG_FILE=<mc_mbedtls_config.h>")
target_compile_options(mc_mbedtls PRIVATE -w)
target_include_directories(mc_mbedtls PRIVATE ${MC_MBEDTLS_DIR}/library PUBLIC ${MC_MBEDTLS_DIR}/include
                                                                              ${MC_MBEDTLS_DIR}/mc)

set(MC_USRSCTP_DIR ${MC_SRC}/lib/usrsctp-fec583d5/usrsctplib)
mc_vendored_items(MC_USRSCTP_ITEMS usrsctp-fec583d5 c)
add_library(mc_usrsctp STATIC ${MC_USRSCTP_ITEMS})
# Its CMake's settings, and what its checks find on Linux.
target_compile_definitions(mc_usrsctp PRIVATE __Userspace__ SCTP_SIMPLE_ALLOCATOR SCTP_PROCESS_LEVEL_LOCKS _GNU_SOURCE
                                              HAVE_SYS_QUEUE_H HAVE_LINUX_IF_ADDR_H HAVE_LINUX_RTNETLINK_H
                                              HAVE_NETINET_IP_ICMP_H HAVE_NET_ROUTE_H HAVE_STDATOMIC_H)
target_compile_options(mc_usrsctp PRIVATE -w)
target_include_directories(mc_usrsctp PUBLIC ${MC_USRSCTP_DIR})

set(MC_JUICE_DIR ${MC_SRC}/lib/libjuice-1.7.4)
mc_vendored_items(MC_JUICE_ITEMS libjuice-1.7.4 c)
add_library(mc_juice STATIC ${MC_JUICE_ITEMS})
target_compile_definitions(mc_juice PRIVATE JUICE_EXPORTS USE_NETTLE=0 NO_SERVER RELEASE=1 PUBLIC JUICE_STATIC)
target_compile_options(mc_juice PRIVATE -w)
target_include_directories(mc_juice PRIVATE ${MC_JUICE_DIR}/include/juice PUBLIC ${MC_JUICE_DIR}/include)

set(MC_DATACHANNEL_DIR ${MC_SRC}/lib/libdatachannel-0.24.6)
mc_vendored_items(MC_DATACHANNEL_ITEMS libdatachannel-0.24.6 cpp)
add_library(mc_datachannel STATIC ${MC_DATACHANNEL_ITEMS})
set_target_properties(mc_datachannel PROPERTIES CXX_STANDARD 17)
target_compile_definitions(mc_datachannel PRIVATE RTC_EXPORTS USE_MBEDTLS=1 USE_GNUTLS=0 USE_NICE=0 RTC_SYSTEM_JUICE=0
                                                  RTC_SYSTEM_SRTP=0
                                          PUBLIC RTC_STATIC RTC_ENABLE_MEDIA=0 RTC_ENABLE_WEBSOCKET=1)
target_compile_options(mc_datachannel PRIVATE -w)
target_include_directories(mc_datachannel PRIVATE ${MC_DATACHANNEL_DIR}/include/rtc ${MC_DATACHANNEL_DIR}/src
                                                  ${MC_SRC}/lib/plog-94899e0b/include
                                          PUBLIC ${MC_DATACHANNEL_DIR}/include)
target_link_libraries(mc_datachannel PUBLIC mc_mbedtls PRIVATE mc_usrsctp mc_juice)
target_link_libraries(MCCore PUBLIC mc_datachannel)
# JSON for Modern C++ (update/'s files), header-only; the tests write and read updates' files too.
target_include_directories(MCCore PUBLIC ${MC_SRC}/lib/nlohmann-json-3.12.0/single_include)
# FreeType (the letters under RmlUi's font engine): its base and TrueType modules, the files MCCore.vcxproj lists, with
# the game's modules and options (src/lib/freetype-2.15.0/README-MC.md), so a face draws the same letters on Windows.
set(MC_FREETYPE_DIR ${MC_SRC}/lib/freetype-2.15.0)
mc_vendored_items(MC_FREETYPE_ITEMS freetype-2.15.0 c)
add_library(mc_freetype STATIC ${MC_FREETYPE_ITEMS})
target_compile_definitions(mc_freetype PRIVATE FT2_BUILD_LIBRARY
                                       PUBLIC "FT_CONFIG_MODULES_H=<mc_ftmodule.h>" "FT_CONFIG_OPTIONS_H=<mc_ftoption.h>")
target_compile_options(mc_freetype PRIVATE -w -ffp-contract=off)
target_include_directories(mc_freetype PUBLIC ${MC_FREETYPE_DIR}/include ${MC_FREETYPE_DIR}/mc)
# RmlUi (the remade menus' layout, styling and input; MCCore's ui/ is ours over it): its core and its FreeType font
# engine, the files MCCore.vcxproj lists, built as its own CMake builds a static library with RMLUI_FONT_ENGINE
# freetype (src/lib/RmlUi-6.3/README-MC.md). Without fused multiply-adds, as MCCore, so its layout's sums are Windows'.
set(MC_RMLUI_DIR ${MC_SRC}/lib/RmlUi-6.3)
mc_vendored_items(MC_RMLUI_ITEMS RmlUi-6.3 cpp)
add_library(mc_rmlui STATIC ${MC_RMLUI_ITEMS})
set_target_properties(mc_rmlui PROPERTIES CXX_STANDARD 17)
target_compile_definitions(mc_rmlui PUBLIC RMLUI_STATIC_LIB)
# Its version for Core.cpp alone, as its CMake gives it (so without the precompiled header, made without it).
set_source_files_properties(${MC_RMLUI_DIR}/Source/Core/Core.cpp PROPERTIES COMPILE_DEFINITIONS "RMLUI_VERSION=\"6.3\";RMLUI_FONT_ENGINE_FREETYPE"
                                                                      SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(mc_rmlui PRIVATE -w -ffp-contract=off)
target_precompile_headers(mc_rmlui PRIVATE ${MC_RMLUI_DIR}/Source/Core/precompiled.h)
target_include_directories(mc_rmlui PUBLIC ${MC_RMLUI_DIR}/Include)
target_link_libraries(mc_rmlui PRIVATE mc_freetype)
target_link_libraries(MCCore PUBLIC mc_rmlui)
# dr_flac: one portable C decoder, outside MCCore's precompiled C++ header, as on Windows.
add_library(mc_flac STATIC ${MC_SRC}/lib/dr_flac/dr_flac.c)
target_compile_options(mc_flac PRIVATE -w)
target_include_directories(mc_flac PUBLIC ${MC_SRC}/lib/dr_flac)
target_link_libraries(MCCore PUBLIC mc_flac)
# dav1d (the HD art pack's movies' AV1 decoder): its C code, the files MCCore.vcxproj lists, as on Windows, but for
# src/x86/cpu.c, Windows' x86-64 assembly's C half; the template files are built for 8 bits a sample
# (src/lib/dav1d-1.5.5/README.md). Without its assembly, whose configuration is Windows'.
set(MC_DAV1D_DIR ${MC_SRC}/lib/dav1d-1.5.5)
mc_vcxproj_items(MC_DAV1D_ITEMS ${MC_SRC}/lib/MCCore/MCCore.vcxproj "" ClCompile
                 "\\$\\(MCLibDir\\)dav1d-1\\.5\\.5[^\"]+\\.c")
list(TRANSFORM MC_DAV1D_ITEMS REPLACE "^/\\$\\(MCLibDir\\)" "${MC_SRC}/lib/")
list(FILTER MC_DAV1D_ITEMS EXCLUDE REGEX "/src/x86/")
add_library(mc_dav1d STATIC ${MC_DAV1D_ITEMS})
target_compile_definitions(mc_dav1d PRIVATE _GNU_SOURCE)
list(FILTER MC_DAV1D_ITEMS INCLUDE REGEX "_tmpl\\.c$")
set_source_files_properties(${MC_DAV1D_ITEMS} PROPERTIES COMPILE_DEFINITIONS BITDEPTH=8)
set_target_properties(mc_dav1d PROPERTIES C_STANDARD 11)
target_compile_options(mc_dav1d PRIVATE -w)
target_include_directories(mc_dav1d PRIVATE ${MC_DAV1D_DIR} PUBLIC ${MC_DAV1D_DIR}/include)
target_link_libraries(MCCore PUBLIC mc_dav1d)
target_precompile_headers(MCCore PRIVATE ${MC_SRC}/lib/MCCore/stdafx.h)
# The map editor's shared parts: a match map's needs, room packet, feature words and script events' codes
# (network/MCMapNeeds.h, MCMapPacket.h, MCMatchFeatures.h, MCScriptEvents.h), a map's units (MCMapUnits.h), the map
# pictures' drawing (terrain/MCMapPictures.h) and the BC7 wrapper it packs with: plain C++ the map editor builds too,
# so without the precompiled header, as on Windows, and a missing include shows here.
set(MC_CORE_NO_PCH ${MC_SRC}/lib/MCCore/network/MCMapNeeds.cpp ${MC_SRC}/lib/MCCore/network/MCMapPacket.cpp
                   ${MC_SRC}/lib/MCCore/network/MCMapUnits.cpp ${MC_SRC}/lib/MCCore/network/MCMatchFeatures.cpp
                   ${MC_SRC}/lib/MCCore/network/MCScriptEvents.cpp
                   ${MC_SRC}/lib/MCCore/sprite/MCBc7.cpp ${MC_SRC}/lib/MCCore/terrain/MCMapPictureData.cpp
                   ${MC_SRC}/lib/MCCore/terrain/MCMapPictureFiles.cpp
                   ${MC_SRC}/lib/MCCore/terrain/MCMapPictureLand.cpp ${MC_SRC}/lib/MCCore/terrain/MCMapPictureMarks.cpp
                   ${MC_SRC}/lib/MCCore/terrain/MCMapPictureRaster.cpp ${MC_SRC}/lib/MCCore/terrain/MCMapPictures.cpp)
set_source_files_properties(${MC_CORE_NO_PCH} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_link_libraries(MCCore PUBLIC SDL3::SDL3-static mimalloc-static)
# GCC may fuse a*b+c into one rounding where MSVC rounds twice; off, the game computes what it does on Windows (the
# tests' recorded runs, and multiplayer with Windows players).
target_compile_options(MCCore PUBLIC -ffp-contract=off)

# What Linux does for the game where Windows has its *Win.cpp files and the Mac its *Mac.mm: the updates' downloads and
# the reports (libcurl, loaded as the game runs), the internet games' service, the computer's trust in a server's
# certificates and the HD caches' room.
find_path(MC_CURL_INCLUDE curl/curl.h REQUIRED)
set(MC_LINUX_BACKEND ${MC_SRC}/apps/MCRedux/MCCurl.cpp ${MC_SRC}/apps/MCRedux/MCHttpGetLinux.cpp
                     ${MC_SRC}/apps/MCRedux/MCMemorySystemLinux.cpp ${MC_SRC}/apps/MCRedux/MCSystemTrustLinux.cpp
                     ${MC_SRC}/apps/MCRedux/MCTelemetryLinux.cpp ${MC_SRC}/apps/MCRedux/MCWebSocketLinux.cpp)
set_source_files_properties(${MC_SRC}/apps/MCRedux/MCTelemetryLinux.cpp PROPERTIES COMPILE_DEFINITIONS
                            "MC_REPORTS_URL=\"${MC_REPORTS_URL}\"")
# Vulkan's types, from SDL's copy of Khronos' headers, for the card's memory alone, as on Windows.
set_source_files_properties(${MC_SRC}/apps/MCRedux/MCMemorySystemLinux.cpp
                            PROPERTIES INCLUDE_DIRECTORIES ${MC_SRC}/lib/SDL-release-3.4.12/src/video/khronos)

# The files Visual Studio builds without the precompiled header, because Windows.h and MCCore's Win32 stand-ins can't
# meet, and Linux's own.
set(MC_APP_NO_PCH ${MC_SRC}/apps/MCRedux/MCConsole.cpp ${MC_SRC}/apps/MCRedux/MCCrashTrace.cpp
                  ${MC_SRC}/apps/MCRedux/MCGameFolder.cpp ${MC_SRC}/apps/MCRedux/MCTelemetryWin.cpp
                  ${MC_SRC}/apps/MCRedux/MCHttpGetWin.cpp ${MC_SRC}/apps/MCRedux/MCRestart.cpp
                  ${MC_SRC}/apps/MCRedux/MCSetupRunWin.cpp ${MC_SRC}/apps/MCRedux/MCWebSocketWin.cpp
                  ${MC_SRC}/apps/MCRedux/MCMemorySystemWin.cpp ${MC_SRC}/apps/MCRedux/MCSystemTrustWin.cpp
                  ${MC_SRC}/apps/MCRedux/MCGameCopy.cpp ${MC_SRC}/apps/MCRedux/MCTouchpadWatchWin.cpp
                  ${MC_SRC}/apps/MCRedux/tests/IceChannelTests.cpp ${MC_LINUX_BACKEND})
set_source_files_properties(${MC_APP_NO_PCH} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

add_executable(MCRedux ${MCREDUX_SOURCES} ${MC_LINUX_BACKEND})
target_include_directories(MCRedux PRIVATE ${MC_SRC}/apps/MCRedux ${MC_CURL_INCLUDE})
target_precompile_headers(MCRedux PRIVATE ${MC_SRC}/apps/MCRedux/stdafx.h)
target_link_libraries(MCRedux PRIVATE MCCore)

add_executable(mc_tests ${MCTESTS_SOURCES} ${MC_LINUX_BACKEND})
target_include_directories(mc_tests PRIVATE ${MC_SRC}/apps/MCRedux ${MC_CURL_INCLUDE})
# xxHash, as every Windows project has it (MechCommander.props): the tests' version 2 archives' table hashes.
target_include_directories(mc_tests PRIVATE ${MC_SRC}/lib/xxHash-0.8.4)
target_precompile_headers(mc_tests PRIVATE ${MC_SRC}/apps/MCRedux/stdafx.h)
target_link_libraries(mc_tests PRIVATE MCCore)

# Port-only (SPEC-menus.md): the remade menus' documents, style sheets, faces, art and data (src/res/ui) in a ui folder
# beside the programs, where SDL's base path finds them (ui/MCRmlSystem.h), copied again whenever one changes.
file(GLOB_RECURSE MC_UI_FILES CONFIGURE_DEPENDS ${MC_SRC}/res/ui/*)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/mc_ui.stamp
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${MC_SRC}/res/ui ${CMAKE_CURRENT_BINARY_DIR}/ui
  COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_CURRENT_BINARY_DIR}/mc_ui.stamp
  DEPENDS ${MC_UI_FILES}
  COMMENT "Copying the menus' documents beside the programs"
  VERBATIM)
add_custom_target(mc_ui DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/mc_ui.stamp)
add_dependencies(MCRedux mc_ui)
add_dependencies(mc_tests mc_ui)
