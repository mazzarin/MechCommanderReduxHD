# MCCore, the game's library, and the libraries under it (src/lib): what the builds made with CMake share (src/mac, src/linux).
# Each system's CMakeLists.txt includes this once it has SDL, mimalloc, sources.cmake's lists and the targets mc_shaders
# and mc_version, which make the headers MCCore includes. What differs from one system to another is a variable it sets
# first, so nothing here asks which system it is:
#
#   MC_SRC                   the src folder
#   MC_GENERATED_DIR         where the headers made by the build are
#   MC_USRSCTP_DEFINITIONS   what usrsctp's own CMake finds on the system
#   MC_DAV1D_ASM_SOURCES     dav1d's assembly for the processor, with the C file that chooses among it (none: it decodes in C)
#   MC_DAV1D_DEFINITIONS     dav1d's settings for it
#   MC_EXPERIMENTAL_LIBRARY  the option std::jthread needs, where the C++ library still holds it back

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
# options; the x86 file builds to nothing on an arm64 Mac.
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
# (tools/vendor/ice_itemgroups.py writes them), with the settings its own CMake gives it under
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
# Its CMake's settings, and what its checks find on the system.
target_compile_definitions(mc_usrsctp PRIVATE __Userspace__ SCTP_SIMPLE_ALLOCATOR SCTP_PROCESS_LEVEL_LOCKS
                                              ${MC_USRSCTP_DEFINITIONS})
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
# src/x86/cpu.c, the x86-64 assembly's C half; the template files are built for 8 bits a sample
# (src/lib/dav1d-1.5.5/README.md). The system's assembly too.
set(MC_DAV1D_DIR ${MC_SRC}/lib/dav1d-1.5.5)
mc_vcxproj_items(MC_DAV1D_ITEMS ${MC_SRC}/lib/MCCore/MCCore.vcxproj "" ClCompile
                 "\\$\\(MCLibDir\\)dav1d-1\\.5\\.5[^\"]+\\.c")
list(TRANSFORM MC_DAV1D_ITEMS REPLACE "^/\\$\\(MCLibDir\\)" "${MC_SRC}/lib/")
list(FILTER MC_DAV1D_ITEMS EXCLUDE REGEX "/src/x86/")
add_library(mc_dav1d STATIC ${MC_DAV1D_ITEMS} ${MC_DAV1D_ASM_SOURCES})
target_compile_definitions(mc_dav1d PRIVATE ${MC_DAV1D_DEFINITIONS})
list(FILTER MC_DAV1D_ITEMS INCLUDE REGEX "_tmpl\\.c$")
set_source_files_properties(${MC_DAV1D_ITEMS} PROPERTIES COMPILE_DEFINITIONS BITDEPTH=8)
set_target_properties(mc_dav1d PROPERTIES C_STANDARD 11)
# (NASM's -w takes a warning's name.)
target_compile_options(mc_dav1d PRIVATE $<$<NOT:$<COMPILE_LANGUAGE:ASM_NASM>>:-w>)
target_include_directories(mc_dav1d PRIVATE ${MC_DAV1D_DIR} PUBLIC ${MC_DAV1D_DIR}/include)
target_link_libraries(MCCore PUBLIC mc_dav1d)
target_precompile_headers(MCCore PRIVATE ${MC_SRC}/lib/MCCore/stdafx.h)
# The map editor's shared parts: a match map's needs, room packet, feature words and script events' codes
# (network/MCMapNeeds.h, MCMapPacket.h, MCMatchFeatures.h, MCScriptEvents.h), a map's units (MCMapUnits.h), its
# problems (MCMapProblems.h), its walls (MCTileRuns.h), the search over names (MCNameSearch.h), pasted ground
# (terrain/MCGroundStamp.h), the steps between a map's areas (ai/MCAreaSteps.h), the map pictures' drawing
# (terrain/MCMapPictures.h) and the BC7 wrapper it packs with, what a script includes (abl/MCAblIncludes.h), the scripts' compiler
# and the check of a mission's with it (abl/MCAblModuleRegistry.h, mission/MCMissionScripts.h), a mission's text (lib/MCJsonText.h,
# mission/MCMissionSource.h, MCMissionEvents.h, MCEventSentence.h), its buildings' names (mission/MCBuildingLabels.h), its units' script and its events' (mission/MCOrdersScript.h, MCEventsScript.h,
# MCScriptPlace.h), 1998's letters (platform/MCWindows1252.h), a
# FIT file's text (lib/MCFitText.h), the
# refit's rules with the parts they're about (logistics/MCRefitRules.h, object/MCMasterComponent.h) and what a mission's
# player starts with and its units carry (mission/MCMissionForce.h, mission/MCUnitEquipment.h): plain C++ the map editor
# builds too, so without the precompiled header, as on Windows, and a missing include shows here.
set(MC_ABL_COMPILER)

foreach(name CallCompiler CodeWriter Compiler Declarations Errors Expressions ModuleRegistry Scanner Statements SymbolTable)
  list(APPEND MC_ABL_COMPILER ${MC_SRC}/lib/MCCore/abl/MCAbl${name}.cpp)
endforeach()

set(MC_CORE_NO_PCH ${MC_SRC}/lib/MCCore/abl/MCAblIncludes.cpp ${MC_SRC}/lib/MCCore/ai/MCAreaSteps.cpp
                   ${MC_ABL_COMPILER} ${MC_SRC}/lib/MCCore/mission/MCMissionScripts.cpp
                   ${MC_SRC}/lib/MCCore/lib/MCFitText.cpp ${MC_SRC}/lib/MCCore/lib/MCJsonText.cpp
                   ${MC_SRC}/lib/MCCore/logistics/MCAddedMaps.cpp ${MC_SRC}/lib/MCCore/logistics/MCCampaignFiles.cpp
                   ${MC_SRC}/lib/MCCore/logistics/MCMapPackage.cpp
                   ${MC_SRC}/lib/MCCore/logistics/MCModChanges.cpp ${MC_SRC}/lib/MCCore/logistics/MCModPackage.cpp
                   ${MC_SRC}/lib/MCCore/logistics/MCModsFolder.cpp ${MC_SRC}/lib/MCCore/logistics/MCModsSave.cpp
                   ${MC_SRC}/lib/MCCore/logistics/MCModsWords.cpp
                   ${MC_SRC}/lib/MCCore/logistics/MCPackedFiles.cpp ${MC_SRC}/lib/MCCore/mission/MCCampaignSource.cpp
                   ${MC_SRC}/lib/MCCore/mission/MCBuildingLabels.cpp
                   ${MC_SRC}/lib/MCCore/logistics/MCRefitRules.cpp ${MC_SRC}/lib/MCCore/mission/MCMissionForce.cpp
                   ${MC_SRC}/lib/MCCore/mission/MCMissionSource.cpp ${MC_SRC}/lib/MCCore/mission/MCUnitEquipment.cpp
                   ${MC_SRC}/lib/MCCore/mission/MCMissionEvents.cpp ${MC_SRC}/lib/MCCore/mission/MCEventSentence.cpp
                   ${MC_SRC}/lib/MCCore/mission/MCEventsScript.cpp ${MC_SRC}/lib/MCCore/mission/MCScriptPlace.cpp
                   ${MC_SRC}/lib/MCCore/mission/MCOrdersScript.cpp ${MC_SRC}/lib/MCCore/object/MCMasterComponentRow.cpp
                   ${MC_SRC}/lib/MCCore/main/MCTrialReport.cpp ${MC_SRC}/lib/MCCore/platform/MCGameCopy.cpp
                   ${MC_SRC}/lib/MCCore/platform/MCSafePath.cpp
                   ${MC_SRC}/lib/MCCore/platform/MCTrash.cpp ${MC_SRC}/lib/MCCore/platform/MCWindows1252.cpp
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
# Clang fuses a*b+c into one rounding where MSVC rounds twice, and so may GCC; off, the game computes what it does on
# Windows (the tests' recorded runs, and multiplayer with Windows players).
target_compile_options(MCCore PUBLIC -ffp-contract=off ${MC_EXPERIMENTAL_LIBRARY})
target_link_options(MCCore PUBLIC ${MC_EXPERIMENTAL_LIBRARY})
