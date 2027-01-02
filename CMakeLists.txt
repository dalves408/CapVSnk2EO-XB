cmake_minimum_required(VERSION 3.20)
# Capcom vs. SNK 2 EO (Original Xbox) - static recompilation, Windows x64.
# One exe per region from one source tree: the four discs hold the same data and differ only in default.xbe.
#   cmake -S . -B build -G "Visual Studio 17 2022" -A x64 [-DCVS2_REGIONS="usa;japan;europe;korea"]
#   cmake --build build --config Release
project(cvs2_recomp C)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")       # nothing of Microsoft's has to be installed for the game
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX)

set(CVS2_REGIONS "usa" CACHE STRING "Regions to build: usa japan europe korea")
set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/toolkit/xboxrecomp" CACHE PATH "xboxrecomp toolkit")
set(XBOX_INPUT_SDL3 ON CACHE BOOL "Read controllers through SDL3" FORCE)
set(SDL3_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../tools/SDL3-3.4.20/cmake" CACHE PATH "SDL3-devel-*-VC package's cmake folder")

# A .pdb for every build: crash reports name guest functions through it.
if(MSVC)
    string(APPEND CMAKE_C_FLAGS_RELEASE " /Zi /FS")
    string(APPEND CMAKE_EXE_LINKER_FLAGS_RELEASE " /DEBUG /OPT:REF /OPT:ICF")
endif()

add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)
find_package(SDL3 REQUIRED CONFIG COMPONENTS SDL3-shared)

# Correctly rounded maths for the game code (CORE-MATH, MIT). Needs 128-bit integers, so clang-cl compiles it.
set(CORE_MATH_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/core_math)
get_filename_component(_vctools "${CMAKE_C_COMPILER}" DIRECTORY)
find_program(CLANG_CL clang-cl HINTS "${_vctools}/../../../../../Llvm/x64/bin" "${_vctools}/../../../../../Llvm/bin")
if(NOT CLANG_CL)
    message(FATAL_ERROR "clang-cl is needed: add \"C++ Clang tools for Windows\" in the Visual Studio Installer")
endif()
foreach(_f sin cos tan atan2 log2)
    set(_o ${CMAKE_CURRENT_BINARY_DIR}/core_math/cr_${_f}.obj)
    add_custom_command(OUTPUT ${_o}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/core_math
        COMMAND ${CLANG_CL} /nologo /c /O2 /MT /Zl -m64 -march=x86-64 -ffp-contract=off -w ${CORE_MATH_DIR}/${_f}.c /Fo${_o}
        DEPENDS ${CORE_MATH_DIR}/${_f}.c ${CORE_MATH_DIR}/tint.h COMMENT "CORE-MATH ${_f}" VERBATIM)
    list(APPEND CORE_MATH_OBJS ${_o})
endforeach()
add_custom_target(core_math_objs DEPENDS ${CORE_MATH_OBJS})

include(cmake/texture_payload.cmake)   # the hi-res texture pack this build downloads (scripts/build_texture_pack.py)
include(cmake/pubsrv.cmake)       # the public room server, if there is one (src/cvs2_find.c)
# the phone chat page a room's window serves to phones on this PC's network (src/cvs2_phone.c)
set(PHONE_CHAT_H ${CMAKE_CURRENT_BINARY_DIR}/generated/phone_chat_html.h)
add_custom_command(OUTPUT ${PHONE_CHAT_H}
    COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/resources/phone_chat.html -DOUT=${PHONE_CHAT_H} -DNAME=PHONE_HTML -P ${CMAKE_CURRENT_SOURCE_DIR}/lobby/embed.cmake
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/resources/phone_chat.html ${CMAKE_CURRENT_SOURCE_DIR}/lobby/embed.cmake)
add_custom_target(cvs2_phone_page DEPENDS ${PHONE_CHAT_H})

set(CVS2_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
include(cmake/sync_sources.cmake)   # the number two games compare before they play each other, the same on every system
add_custom_target(cvs2_sync DEPENDS ${CVS2_SYNC_H})
set_property(SOURCE src/cvs2_netplay.c APPEND PROPERTY COMPILE_OPTIONS /FI${CVS2_SYNC_H})
set_property(SOURCE src/cvs2_netplay.c APPEND PROPERTY OBJECT_DEPENDS ${CVS2_SYNC_H})

# the version, the same as the server's and the packages'
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/lobby/lobby_version.h)
file(STRINGS lobby/lobby_version.h CVS2_VERSION REGEX "LOBBY_VERSION")
string(REGEX REPLACE ".*\"([0-9.]+)\".*" "\\1" CVS2_VERSION "${CVS2_VERSION}")
string(REPLACE "." "," CVS2_VER_N "${CVS2_VERSION},0")
set_property(SOURCE src/cvs2.rc APPEND PROPERTY COMPILE_DEFINITIONS "CVS2_VER_N=${CVS2_VER_N}" "CVS2_VER_S=\"${CVS2_VERSION}\"")

foreach(R ${CVS2_REGIONS})
    set(GEN ${CMAKE_CURRENT_SOURCE_DIR}/src/gen/${R})
    if(NOT EXISTS ${GEN}/cvs2_region.h)
        message(FATAL_ERROR "No generated code for ${R}: run scripts/regen.sh ${R}")
    endif()
    file(GLOB GEN_SRC CONFIGURE_DEPENDS "${GEN}/*.c")
    set(T cvs2_${R})
    add_executable(${T} WIN32 src/cvs2.rc src/main.c src/recomp_manual.c src/gpu_backend.c src/sprite_filter.c src/cvs2_diag.c src/cvs2_report.c src/cvs2_probe.c
        src/cvs2_host.c src/cvs2_firstrun.c src/cvs2_bot.c src/cvs2_bot_moves.c src/cvs2_pictures.c src/cvs2_frame.c src/cvs2_netplay.c src/cvs2_replay.c src/cvs2_rules.c src/cvs2_unlock.c src/cvs2_live.c src/cvs2_account.c
        src/cvs2_settings.c src/cvs2_overlay.c src/cvs2_ui.c src/cvs2_icons.c src/cvs2_prompt.c src/cvs2_borders.c src/cvs2_room.c src/cvs2_panel.c src/cvs2_find.c src/cvs2_phone.c src/cvs2_firewall.c src/cvs2_art.c installer/texture_job.c ${PHONE_CHAT_H} ${GEN_SRC})
    add_dependencies(${T} core_math_objs cvs2_phone_page cvs2_sync)
    target_include_directories(${T} PRIVATE src installer ${CMAKE_CURRENT_BINARY_DIR}/generated ${GEN} ${XBOXRECOMP_DIR}/templates/runtime ${XBOXRECOMP_DIR}/include ${XBOXRECOMP_DIR}/src)
    set_property(SOURCE ${GEN_SRC} APPEND PROPERTY COMPILE_OPTIONS /FI${CMAKE_CURRENT_SOURCE_DIR}/src/cvs2_math.h)
    if(R STREQUAL "usa")                          # the music library's file calls hold its lock (src/cvs2_file_lock.c); the addresses are this region's
        target_sources(${T} PRIVATE src/cvs2_file_lock.c)
        set_property(SOURCE src/cvs2_file_lock.c APPEND PROPERTY COMPILE_DEFINITIONS xbox_HighEnter=cvs2_adx_lock xbox_HighLeave=cvs2_adx_unlock)
        set_property(SOURCE ${GEN}/recomp_0058.c APPEND PROPERTY COMPILE_DEFINITIONS
            sub_002140E0=sub_002140E0_body sub_00213720=sub_00213720_body sub_00214160=sub_00214160_body sub_00213860=sub_00213860_body sub_00213920=sub_00213920_body sub_00213DF0=sub_00213DF0_body sub_00213BC0=sub_00213BC0_body)
    endif()
    target_compile_options(${T} PRIVATE /bigobj /MP)
    target_link_options(${T} PRIVATE /LARGEADDRESSAWARE /PDBALTPATH:%_PDB%)      # no folder of the build PC in the program
    target_link_libraries(${T} PRIVATE xboxrecomp ${CORE_MATH_OBJS} d3d11 d3dcompiler windowscodecs ole32 uuid shell32
        dxgi dxguid winmm dbghelp gdi32 msimg32 ws2_32 iphlpapi bcrypt advapi32)
    add_custom_command(TARGET ${T} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:SDL3::SDL3-shared> $<TARGET_FILE_DIR:${T}>)
    add_custom_command(TARGET ${T} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/borders $<TARGET_FILE_DIR:${T}>/borders)
endforeach()

# copies the game files out of the player's disc image (the first start, src/cvs2_firstrun.c)
add_executable(cvs2_import installer/cvs2_import.c)
target_link_libraries(cvs2_import PRIVATE bcrypt shell32)

# the hi-res texture pack's helper: Setup runs it to download the pack, and it is beside the game for the F1 menu, which has it unpack it too
# (installer/texture_unpack.c; the LZMA SDK's decoder, third_party/lzma, public domain)
set(LZ ${CMAKE_CURRENT_SOURCE_DIR}/third_party/lzma)
add_executable(cvs2_texture_download installer/texture_download.c installer/texture_unpack.c
    ${LZ}/7zArcIn.c ${LZ}/7zBuf.c ${LZ}/7zCrc.c ${LZ}/7zCrcOpt.c ${LZ}/7zDec.c ${LZ}/7zStream.c ${LZ}/7zAlloc.c ${LZ}/7zFile.c ${LZ}/LzmaDec.c ${LZ}/Lzma2Dec.c
    ${LZ}/CpuArch.c ${LZ}/Bcj2.c ${LZ}/Bra.c ${LZ}/Bra86.c ${LZ}/BraIA64.c ${LZ}/Delta.c)
target_include_directories(cvs2_texture_download PRIVATE ${LZ} ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_compile_definitions(cvs2_texture_download PRIVATE Z7_NO_METHODS_FILTERS)
target_link_libraries(cvs2_texture_download PRIVATE winhttp bcrypt shell32)

# Setup Insignia.exe: the player's console identity and Xbox Live account (docs/INSIGNIA.md)
add_executable(setup_insignia WIN32 tools/insignia_setup/insignia_setup.c src/cvs2_ui.c tools/insignia_setup/setup.rc)
target_include_directories(setup_insignia PRIVATE src src/gen/usa)
target_compile_definitions(setup_insignia PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(setup_insignia PRIVATE gdi32 msimg32 user32 comdlg32 comctl32 bcrypt shell32 ole32 advapi32)
