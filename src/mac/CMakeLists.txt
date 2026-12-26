# The macOS build of MechCommander Redux (Windows builds with src/MCRedux.slnx): SDL3 and mimalloc from src/lib,
# MCCore as a static library, the game (MechCommander Redux.app) and the test suite (mc_tests), with the sources the
# Visual Studio projects list. The GPU renderer runs on SDL GPU's Metal driver, with the HLSL shaders compiled to MSL.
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

include(${CMAKE_CURRENT_SOURCE_DIR}/sources.cmake)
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

# MCVersion.h and the app's Info.plist, from version.json and the commit count on every build as on Windows
# (version.cmake).
add_custom_target(mc_version
  COMMAND ${CMAKE_COMMAND} -DREPO_DIR=${MC_SRC}/.. -DOUTPUT=${MC_GENERATED_DIR}/MCVersion.h
          -DPLIST_TEMPLATE=${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in -DPLIST=${MC_GENERATED_DIR}/Info.plist
          -DMIN_MACOS=${CMAKE_OSX_DEPLOYMENT_TARGET} -DMC_REPORTS_URL=${MC_REPORTS_URL}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/version.cmake
  BYPRODUCTS ${MC_GENERATED_DIR}/MCVersion.h ${MC_GENERATED_DIR}/Info.plist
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

add_library(MCCore STATIC ${MCCORE_SOURCES})
add_dependencies(MCCore mc_shaders mc_version)
target_include_directories(MCCore PUBLIC ${MC_SRC}/lib/MCCore ${MC_SRC}/lib/mimalloc-3.3.1/include ${MC_GENERATED_DIR})
# bc7enc_rdo (the HD art pack's BC7 codec, sprite/MCBc7 wraps it): outside MCCore's project, as on Windows, and built
# without MCCore's precompiled header.
set(MC_BC7ENC_SOURCES ${MC_SRC}/lib/bc7enc_rdo/bc7enc.cpp ${MC_SRC}/lib/bc7enc_rdo/bc7decomp.cpp
                      ${MC_SRC}/lib/bc7enc_rdo/ert.cpp)
target_sources(MCCore PRIVATE ${MC_BC7ENC_SOURCES})
set_source_files_properties(${MC_BC7ENC_SOURCES} PROPERTIES SKIP_PRECOMPILE_HEADERS ON COMPILE_OPTIONS -w)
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
                            PROPERTIES INCLUDE_DIRECTORIES ${MC_SRC}/lib/SDL-release-3.4.22/src/video/khronos)
# libdeflate's decompressor (lib/MCInflate's DEFLATE), in C as on Windows, so a library of its own outside MCCore's C++
# options; the x86 file builds to nothing here.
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
# libsodium's portable C (its README.md), a library of its own outside MCCore's C++ options.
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
# (tools/vendor/ice_itemgroups.py writes them), with the settings its own CMake gives it on the Mac under
# libdatachannel's (their README.md files).
function(mc_vendored_items out folder extension)
  string(REPLACE "." "\\." pattern "${folder}")
  mc_vcxproj_items(items ${MC_SRC}/lib/MCCore/MCCore.vcxproj "" ClCompile
                   "\\$\\(MCLibDir\\)${pattern}[^\"]+\\.${extension}")
  list(TRANSFORM items REPLACE "^/\\$\\(MCLibDir\\)" "${MC_SRC}/lib/")
  set(${out} ${items} PARENT_SCOPE)
endfunction()

set(MC_MBEDTLS_DIR ${MC_SRC}/lib/mbedtls-3.6.8)
mc_vendored_items(MC_MBEDTLS_ITEMS mbedtls-3.6.8 c)
add_library(mc_mbedtls STATIC ${MC_MBEDTLS_ITEMS})
# The game's additions to its configuration (mc/mc_mbedtls_config.h: its locks), for everything that includes it.
target_compile_definitions(mc_mbedtls PUBLIC "MBEDTLS_USER_CONFIG_FILE=<mc_mbedtls_config.h>")
target_compile_options(mc_mbedtls PRIVATE -w)
target_include_directories(mc_mbedtls PRIVATE ${MC_MBEDTLS_DIR}/library PUBLIC ${MC_MBEDTLS_DIR}/include
                                                                              ${MC_MBEDTLS_DIR}/mc)

set(MC_USRSCTP_DIR ${MC_SRC}/lib/usrsctp-fec583d5/usrsctplib)
mc_vendored_items(MC_USRSCTP_ITEMS usrsctp-fec583d5 c)
add_library(mc_usrsctp STATIC ${MC_USRSCTP_ITEMS})
# Its CMake's settings, and what its checks find on macOS.
target_compile_definitions(mc_usrsctp PRIVATE __Userspace__ SCTP_SIMPLE_ALLOCATOR SCTP_PROCESS_LEVEL_LOCKS
                                              __APPLE_USE_RFC_2292 HAVE_SYS_QUEUE_H HAVE_NET_ROUTE_H
                                              HAVE_NETINET_IP_ICMP_H HAVE_STDATOMIC_H HAVE_SA_LEN HAVE_SIN_LEN
                                              HAVE_SIN6_LEN HAVE_SCONN_LEN)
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
# (src/lib/dav1d-1.5.5/README.md). Here its arm64 assembly too, the 8-bit files meson builds, which decode the movies
# about three times as fast (MC_DAV1D_ASM turns it on in config.h).
set(MC_DAV1D_DIR ${MC_SRC}/lib/dav1d-1.5.5)
mc_vcxproj_items(MC_DAV1D_ITEMS ${MC_SRC}/lib/MCCore/MCCore.vcxproj "" ClCompile
                 "\\$\\(MCLibDir\\)dav1d-1\\.5\\.5[^\"]+\\.c")
list(TRANSFORM MC_DAV1D_ITEMS REPLACE "^/\\$\\(MCLibDir\\)" "${MC_SRC}/lib/")
list(FILTER MC_DAV1D_ITEMS EXCLUDE REGEX "/src/x86/")
set(MC_DAV1D_ARM ${MC_DAV1D_DIR}/src/arm/cpu.c)

foreach(name cdef filmgrain ipred itx lf_mask loopfilter looprestoration looprestoration_common mc mc_dotprod msac
             refmvs)
  list(APPEND MC_DAV1D_ARM ${MC_DAV1D_DIR}/src/arm/64/${name}.S)
endforeach()

add_library(mc_dav1d STATIC ${MC_DAV1D_ITEMS} ${MC_DAV1D_ARM})
target_compile_definitions(mc_dav1d PRIVATE MC_DAV1D_ASM)
list(FILTER MC_DAV1D_ITEMS INCLUDE REGEX "_tmpl\\.c$")
set_source_files_properties(${MC_DAV1D_ITEMS} PROPERTIES COMPILE_DEFINITIONS BITDEPTH=8)
set_target_properties(mc_dav1d PROPERTIES C_STANDARD 11)
target_compile_options(mc_dav1d PRIVATE -w)
target_include_directories(mc_dav1d PRIVATE ${MC_DAV1D_DIR} PUBLIC ${MC_DAV1D_DIR}/include)
target_link_libraries(MCCore PUBLIC mc_dav1d)
target_precompile_headers(MCCore PRIVATE ${MC_SRC}/lib/MCCore/stdafx.h)
# The map editor's shared parts: a match map's needs, room packet, feature words and script events' codes
# (network/MCMapNeeds.h, MCMapPacket.h, MCMatchFeatures.h, MCScriptEvents.h), a map's units (MCMapUnits.h), its
# problems (MCMapProblems.h), its walls (MCTileRuns.h), the search over names (MCNameSearch.h), pasted ground
# (terrain/MCGroundStamp.h), the steps between a map's areas (ai/MCAreaSteps.h), the map pictures' drawing
# (terrain/MCMapPictures.h) and the BC7 wrapper it packs with, what a script includes (abl/MCAblIncludes.h), a mission's text (lib/MCJsonText.h,
# mission/MCMissionSource.h, MCMissionEvents.h, MCEventSentence.h), its units' script and its events' (mission/MCOrdersScript.h, MCEventsScript.h,
# MCScriptPlace.h), 1998's letters (platform/MCWindows1252.h), a
# FIT file's text (lib/MCFitText.h), the
# refit's rules with the parts they're about (logistics/MCRefitRules.h, object/MCMasterComponent.h) and what a mission's
# player starts with and its units carry (mission/MCMissionForce.h, mission/MCUnitEquipment.h): plain C++ the map editor
# builds too, so without the precompiled header, as on Windows, and a missing include shows here.
set(MC_CORE_NO_PCH ${MC_SRC}/lib/MCCore/abl/MCAblIncludes.cpp ${MC_SRC}/lib/MCCore/ai/MCAreaSteps.cpp
                   ${MC_SRC}/lib/MCCore/lib/MCFitText.cpp ${MC_SRC}/lib/MCCore/lib/MCJsonText.cpp
                   ${MC_SRC}/lib/MCCore/logistics/MCAddedMaps.cpp ${MC_SRC}/lib/MCCore/logistics/MCCampaignFiles.cpp
                   ${MC_SRC}/lib/MCCore/logistics/MCMapPackage.cpp ${MC_SRC}/lib/MCCore/mission/MCCampaignSource.cpp
                   ${MC_SRC}/lib/MCCore/logistics/MCRefitRules.cpp ${MC_SRC}/lib/MCCore/mission/MCMissionForce.cpp
                   ${MC_SRC}/lib/MCCore/mission/MCMissionSource.cpp ${MC_SRC}/lib/MCCore/mission/MCUnitEquipment.cpp
                   ${MC_SRC}/lib/MCCore/mission/MCMissionEvents.cpp ${MC_SRC}/lib/MCCore/mission/MCEventSentence.cpp
                   ${MC_SRC}/lib/MCCore/mission/MCEventsScript.cpp ${MC_SRC}/lib/MCCore/mission/MCScriptPlace.cpp
                   ${MC_SRC}/lib/MCCore/mission/MCOrdersScript.cpp ${MC_SRC}/lib/MCCore/object/MCMasterComponentRow.cpp
                   ${MC_SRC}/lib/MCCore/main/MCTrialReport.cpp ${MC_SRC}/lib/MCCore/platform/MCGameCopy.cpp
                   ${MC_SRC}/lib/MCCore/platform/MCSafePath.cpp ${MC_SRC}/lib/MCCore/platform/MCWindows1252.cpp
                   ${MC_SRC}/lib/MCCore/network/MCMapNeeds.cpp ${MC_SRC}/lib/MCCore/network/MCMapPacket.cpp
                   ${MC_SRC}/lib/MCCore/network/MCMapUnits.cpp ${MC_SRC}/lib/MCCore/network/MCMatchFeatures.cpp
                   ${MC_SRC}/lib/MCCore/network/MCScriptEvents.cpp ${MC_SRC}/lib/MCCore/network/MCMapProblems.cpp
                   ${MC_SRC}/lib/MCCore/network/MCNameSearch.cpp ${MC_SRC}/lib/MCCore/network/MCTileRuns.cpp
                   ${MC_SRC}/lib/MCCore/sprite/MCBc7.cpp ${MC_SRC}/lib/MCCore/terrain/MCGroundStamp.cpp
                   ${MC_SRC}/lib/MCCore/terrain/MCMapPictureData.cpp
                   ${MC_SRC}/lib/MCCore/terrain/MCMapPictureFiles.cpp
                   ${MC_SRC}/lib/MCCore/terrain/MCMapPictureLand.cpp ${MC_SRC}/lib/MCCore/terrain/MCMapPictureMarks.cpp
                   ${MC_SRC}/lib/MCCore/terrain/MCMapPictureRaster.cpp ${MC_SRC}/lib/MCCore/terrain/MCMapPictures.cpp)
set_source_files_properties(${MC_CORE_NO_PCH} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_link_libraries(MCCore PUBLIC SDL3::SDL3-static mimalloc-static)
# Apple's clang fuses a*b+c into one rounding where MSVC rounds twice; off, the game computes what it does on Windows
# (the tests' recorded runs, and multiplayer with Windows players).
target_compile_options(MCCore PUBLIC -ffp-contract=off ${MC_EXPERIMENTAL_LIBRARY})
target_link_options(MCCore PUBLIC ${MC_EXPERIMENTAL_LIBRARY})

# The map editor's core without its windows (src/apps/MCEditor, an MFC program on Windows): the same source files, built
# with portable/'s stand-ins for the few MFC and Windows types they use (MC_EDITOR_PORTABLE, see its stdafx.h), so a
# command or a test opens, changes, checks and saves a map or a mission as the editor does. A file with drawing or a
# window in it stays out.
set(MC_EDITOR_DIR ${MC_SRC}/apps/MCEditor)
set(MC_EDITOR_PORTABLE_SOURCES)

foreach(name PortableApp PortableBitmap PortableDraw PortableFile PortableFormat PortableHandle PortableObject PortableString
             PortableText PortableTypes PortableVariant)
  list(APPEND MC_EDITOR_PORTABLE_SOURCES ${MC_EDITOR_DIR}/portable/${name}.cpp)
endforeach()

set(MC_EDITOR_SOURCES)

foreach(name BrushTool ControlLink DamageTool DaoDatabase DaoRecordset DistributionFile DropZoneRecord EditorAction EditorFiles EditorGuide
             EditorHdArt EditorMessage EditorHdPictures EditorMap EditorMapDraw EditorMapEdit EditorMapSave EditorObject EditorPalette EditorTacticalImages EditorTacticalMap
             EditorTile EditorTool EditorUtil EventFindings EventPartEdit FinishedMaps FitAbl FitAblFit FitAblObjectives FitAblSchema
             FitAblScript FitAblStructures FitAblUnits GameFiles GameUpdate GroundTools GroupAction HillTool IconPaths JetDatabase KeptMovement LibraryThumbnails LinkTool LookOutPtRecord
             MapCommand MapCommandCampaign MapCommandEdit MapCommandFiles MapCommandPack MapCommandPicture MapCommandPlay
             MapCommandShow MapDelete MapDocument
             MapDocumentMission MapDocumentSave MapEditList MapEditor MapEditorGround MapFeaturesModel MapFind MapFindDraw MapListText MapName MapOverlay
             MapPack MapPickFilter MapPicture MapPictureGround MapProblems MapThumbnail MapView MechRecord MissionEvents MissionEventsEdit MissionFile MissionForce
             MissionForceAction
             OwnScript MissionForceEdit MissionKind MissionReadBack MissionRecordSet MissionSave MissionScriptMeaning MissionScriptText
             MissionStock MissionText MissionTextFile MissionWriteBack
             MoverObject MultiMap ObjectCopy ObjectLibrary Objective
             ObjectiveMainRecord ObjectiveMarks ObjectiveRecord ObjectiveSettings OverlayTools Parameter ParameterWrite PasteTool PictureCanvas PictureFont
             PieceCatalog PieceCatalogPictures PilotRecord PlaceMoverTool PlaceObjectTool QuietSave RotateTool SalvageRecord SaveName SelectTool SprayTreesTool StaticObject StructureLink StructureRecord TacticalMapShape Thumbnail TileLibrary
             TilePaste ToolFactory UndoList UnitBrain UnitBrainWrite UnitRecord VbRuntime VertexTool ViewTools WaysOut X87Extended ai/move lib/aerror
             lib/fastfile lib/ffile lib/file lib/lzcomp lib/lzdecomp lib/packet lib/pqueue portable/PortableWindow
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
          -DMENUS=${MC_GENERATED_DIR}/editor/EditorMenus.inc -P ${CMAKE_CURRENT_SOURCE_DIR}/editor_resources.cmake
  DEPENDS ${MC_EDITOR_DIR}/MCEditor.rc ${MC_EDITOR_BITMAPS} ${CMAKE_CURRENT_SOURCE_DIR}/editor_resources.cmake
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
# Windows links a class declared as a struct as another type.
target_compile_options(mc_editor PRIVATE -Werror=mismatched-tags)
target_include_directories(mc_editor PRIVATE ${MC_EDITOR_DIR} ${MC_GENERATED_DIR}/editor)
target_precompile_headers(mc_editor PRIVATE ${MC_EDITOR_DIR}/stdafx.h)
target_link_libraries(mc_editor PUBLIC MCCore mc_sqlite)

# The files Visual Studio builds without the precompiled header, because Windows.h (or here CoreGraphics) and MCCore's
# Win32 stand-ins can't meet.
set(MC_APP_NO_PCH ${MC_SRC}/apps/MCRedux/MCConsole.cpp ${MC_SRC}/apps/MCRedux/MCCrashTrace.cpp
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
# own in, without the version, the identifier or Sparkle's key, and changes nothing that would relink), Sparkle, then
# the signature.
add_executable(MCReduxApp MACOSX_BUNDLE ${MCREDUX_SOURCES} ${MC_SPARKLE_UPDATER} ${MC_TELEMETRY_BACKEND} ${MC_ICON}
                          ${MC_UI_FILES})
set_target_properties(MCReduxApp PROPERTIES OUTPUT_NAME "MechCommander Redux")
target_include_directories(MCReduxApp PRIVATE ${MC_SRC}/apps/MCRedux)
target_precompile_headers(MCReduxApp PRIVATE ${MC_SRC}/apps/MCRedux/stdafx.h)
target_link_options(MCReduxApp PRIVATE -F${MC_SPARKLE} "-Wl,-rpath,@executable_path/../Frameworks")
target_link_libraries(MCReduxApp PRIVATE MCCore "-framework CoreGraphics" "-framework Foundation" "-framework IOKit"
                      "-framework Metal" "-framework Security" "-framework Sparkle")
# Port-only: the map editor's program beside the game's in the app, as MCEditor.exe is on Windows: its core, and so the
# map command (--map, apps/MCEditor/MapCommand.h), without its windows.
add_executable(MCEditor ${MC_EDITOR_DIR}/portable/PortableMain.cpp ${MC_SRC}/apps/MCRedux/MCGameFolder.cpp
                        ${MC_SRC}/apps/MCRedux/MCRestart.cpp)
target_link_libraries(MCEditor PRIVATE mc_editor MCCore "-framework CoreGraphics" "-framework Foundation" "-framework IOKit"
                      "-framework Metal" "-framework Security")
add_custom_target(MCRedux ALL
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MC_GENERATED_DIR}/Info.plist
          $<TARGET_BUNDLE_CONTENT_DIR:MCReduxApp>/Info.plist
  COMMAND ${CMAKE_COMMAND} -E rm -rf $<TARGET_BUNDLE_CONTENT_DIR:MCReduxApp>/Frameworks/Sparkle.framework
  COMMAND ditto ${MC_SPARKLE}/Sparkle.framework $<TARGET_BUNDLE_CONTENT_DIR:MCReduxApp>/Frameworks/Sparkle.framework
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:MCEditor> $<TARGET_BUNDLE_CONTENT_DIR:MCReduxApp>/MacOS/MCEditor
  COMMAND codesign --force --sign - $<TARGET_BUNDLE_CONTENT_DIR:MCReduxApp>/MacOS/MCEditor
  COMMAND codesign --force --sign - $<TARGET_BUNDLE_DIR:MCReduxApp>
  COMMENT "Signing MechCommander Redux.app (ad hoc), Sparkle inside"
  VERBATIM)
add_dependencies(MCRedux MCReduxApp MCEditor mc_version)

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
