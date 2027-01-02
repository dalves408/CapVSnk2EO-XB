# Capcom vs. SNK 2 EO for Linux and Android. (Windows: ../CMakeLists.txt.)
#   cmake -S port -B build_linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DXBOXRECOMP_DIR=<toolkit>
#   cmake --build build_linux
cmake_minimum_required(VERSION 3.20)
project(cvs2_recomp C CXX)
if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "Use clang: -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++")
endif()
get_filename_component(CVS2_ROOT ${CMAKE_CURRENT_SOURCE_DIR} DIRECTORY)
set(XBOXRECOMP_DIR ${CVS2_ROOT}/toolkit/xboxrecomp CACHE PATH "The xboxrecomp toolkit")
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(XBOX_POSIX_SDL3 ON CACHE BOOL "" FORCE)
# No fused multiply-adds anywhere: they round differently, and two games must compute the same.
add_compile_options(-ffp-contract=off -fno-strict-aliasing -fno-omit-frame-pointer -fsigned-char)
add_compile_definitions(_GNU_SOURCE XBOX_POSIX_SDL3=1)
# Which paths of the code are busy, counted in real matches, so that the compiler lays it out for them (it changes no result).
# CVS2_PROFILE=gen: a build that counts (scripts/pgo.sh); none: without; else the file with the counts, made by the same clang.
set(CVS2_PROFILE "" CACHE STRING "gen, none or a .profdata file")
if(ANDROID AND NOT CVS2_PROFILE AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/android/cvs2.profdata)
    set(CVS2_PROFILE ${CMAKE_CURRENT_SOURCE_DIR}/android/cvs2.profdata)
endif()
if(CVS2_PROFILE STREQUAL "gen")
    add_compile_options(-fprofile-generate)
    add_link_options(-fprofile-generate)
    add_compile_definitions(CVS2_PROFILE_GEN=1)
elseif(CVS2_PROFILE AND NOT CVS2_PROFILE STREQUAL "none")
    file(SHA256 ${CVS2_PROFILE} PROFILE_ID)              # in the options, so that new counts build everything again
    add_compile_definitions(CVS2_PROFILE_ID="${PROFILE_ID}")
    add_compile_options(-fprofile-use=${CVS2_PROFILE} -Wno-profile-instr-out-of-date -Wno-profile-instr-unprofiled -Wno-backend-plugin)
endif()
if(ANDROID)      # where the game's registers are kept
    add_compile_options(-include ${CMAKE_CURRENT_SOURCE_DIR}/include/recomp_regs.h)
endif()

option(CVS2_RELEASE "Player release build" OFF)
set(CVS2_VERSION "dev" CACHE STRING "The version the log names")
add_compile_definitions(CVS2_VERSION="${CVS2_VERSION}")
if(CVS2_RELEASE)
    add_compile_definitions(CVS2_RELEASE=1)
endif()

add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

include(${CVS2_ROOT}/cmake/sync_sources.cmake)
file(GLOB GEN CONFIGURE_DEPENDS ${CVS2_ROOT}/src/gen/usa/*.c)
set(SRC ${CVS2_ROOT}/src)
set(CM ${CVS2_ROOT}/third_party/core_math)

add_library(core_math STATIC ${CM}/sin.c ${CM}/cos.c ${CM}/tan.c ${CM}/atan2.c ${CM}/log2.c)
target_compile_options(core_math PRIVATE -O2 -w)

add_library(game_code STATIC ${GEN} ${SRC}/recomp_manual.c)
target_compile_options(game_code PRIVATE -O2 -w -fms-extensions "SHELL:-include ${SRC}/cvs2_math.h")
target_include_directories(game_code PRIVATE include ${SRC} ${CVS2_ROOT}/src/gen/usa ${XBOXRECOMP_DIR}/include ${XBOXRECOMP_DIR}/src)

set(CVS2_SOURCES
    ${SRC}/cvs2_host.c ${SRC}/cvs2_bot.c ${SRC}/cvs2_bot_moves.c ${SRC}/cvs2_pictures.c ${SRC}/cvs2_frame.c ${SRC}/cvs2_netplay.c
    ${SRC}/cvs2_replay.c ${SRC}/cvs2_rules.c ${SRC}/cvs2_live.c ${SRC}/cvs2_account.c ${SRC}/cvs2_unlock.c ${SRC}/cvs2_settings.c ${SRC}/cvs2_overlay.c ${SRC}/cvs2_ui.c ${SRC}/cvs2_icons.c ${SRC}/cvs2_prompt.c
    ${SRC}/cvs2_borders.c ${SRC}/cvs2_room.c ${SRC}/cvs2_panel.c ${SRC}/cvs2_find.c ${SRC}/cvs2_phone.c ${SRC}/cvs2_art.c ${SRC}/cvs2_report.c ${SRC}/cvs2_file_lock.c
    src/main_posix.c src/win_extra.c src/render_null.c src/render_gpu.c src/sprite_filter_gpu.c src/pack.c src/window.c src/stubs.c
    src/gdi.c src/user.c src/wide.c src/proc.c src/share.c src/picture.c src/firstrun_posix.c src/storage.c src/texture_job_posix.c src/diag_posix.c src/touch.c)
option(CVS2_BOT_ONLY "A room's bot: no window, sound or pads, and no SDL library" OFF)
if(CVS2_BOT_ONLY)
    list(APPEND CVS2_SOURCES src/sdl_none.c)
    add_compile_definitions(CVS2_BOT_ONLY=1)
    set_source_files_properties(${XBOXRECOMP_DIR}/src/kernel/nv2a_pb_exec.c TARGET_DIRECTORY xbox_kernel PROPERTIES
        COMPILE_DEFINITIONS xbox_nv2a_skip_draws=port_bot_skip_draws)
    set_source_files_properties(${XBOXRECOMP_DIR}/src/kernel/xbox_memory_layout.c TARGET_DIRECTORY xbox_kernel PROPERTIES
        COMPILE_DEFINITIONS Sleep=port_bot_sleep)
endif()
if(ANDROID)
    list(APPEND CVS2_SOURCES src/android.c src/layer_android.c src/regs_android.c)
    set_source_files_properties(${GEN} PROPERTIES COMPILE_DEFINITIONS RECOMP_REGS_READY)
endif()
# The music library's lock is, here, the processor itself (win32_compat.c, s_high): two locks for the one thing let each other down.
set_property(SOURCE ${GEN} APPEND PROPERTY COMPILE_DEFINITIONS cvs2_adx_lock=xbox_HighEnter cvs2_adx_unlock=xbox_HighLeave)
# The library's file calls, each with the processor to itself (src/cvs2_file_lock.c).
set_property(SOURCE ${CVS2_ROOT}/src/gen/usa/recomp_0058.c APPEND PROPERTY COMPILE_DEFINITIONS
    sub_002140E0=sub_002140E0_body sub_00213720=sub_00213720_body sub_00214160=sub_00214160_body sub_00213860=sub_00213860_body
    sub_00213920=sub_00213920_body sub_00213DF0=sub_00213DF0_body sub_00213BC0=sub_00213BC0_body)

include(${CVS2_ROOT}/cmake/texture_payload.cmake)
# The 7z reader for the hi-res texture pack (public domain).
set(LZ ${CVS2_ROOT}/third_party/lzma)
add_library(lzma STATIC ${LZ}/7zArcIn.c ${LZ}/7zBuf.c ${LZ}/7zCrc.c ${LZ}/7zCrcOpt.c ${LZ}/7zStream.c ${LZ}/7zAlloc.c ${LZ}/7zFile.c ${LZ}/LzmaDec.c ${LZ}/Lzma2Dec.c
    ${LZ}/7zDec.c ${LZ}/Bcj2.c ${LZ}/Bra.c ${LZ}/Bra86.c ${LZ}/BraIA64.c ${LZ}/Delta.c ${LZ}/CpuArch.c)
target_compile_options(lzma PRIVATE -O2 -w)
target_compile_definitions(lzma PRIVATE Z7_NO_METHODS_FILTERS)
include(${CVS2_ROOT}/cmake/pubsrv.cmake)
set(PHONE_CHAT_H ${CMAKE_CURRENT_BINARY_DIR}/generated/phone_chat_html.h)
add_custom_command(OUTPUT ${PHONE_CHAT_H}
    COMMAND ${CMAKE_COMMAND} -DIN=${CVS2_ROOT}/resources/phone_chat.html -DOUT=${PHONE_CHAT_H} -DNAME=PHONE_HTML -P ${CVS2_ROOT}/lobby/embed.cmake
    DEPENDS ${CVS2_ROOT}/resources/phone_chat.html ${CVS2_ROOT}/lobby/embed.cmake)
list(APPEND CVS2_SOURCES ${PHONE_CHAT_H})
if(ANDROID)
    add_library(cvs2_recomp SHARED ${CVS2_SOURCES} ${CVS2_SYNC_H})
    set_target_properties(cvs2_recomp PROPERTIES OUTPUT_NAME main)
    target_link_libraries(cvs2_recomp PRIVATE log android)
    target_link_options(cvs2_recomp PRIVATE -Wl,-z,max-page-size=16384 -Wl,-Bsymbolic -Wl,--no-dependent-libraries)
else()
    add_executable(cvs2_recomp ${CVS2_SOURCES} ${CVS2_SYNC_H})
endif()
target_compile_options(cvs2_recomp PRIVATE -O2 -fms-extensions -fshort-wchar -Wno-everything -ferror-limit=0
    -Werror=implicit-function-declaration -Werror=int-conversion -Werror=incompatible-function-pointer-types)
set_source_files_properties(${SRC}/cvs2_netplay.c PROPERTIES COMPILE_OPTIONS "-include;${CVS2_SYNC_H}" OBJECT_DEPENDS ${CVS2_SYNC_H})
target_include_directories(cvs2_recomp PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated ${CVS2_ROOT}/installer ${LZ} include ${SRC} ${CVS2_ROOT}/src/gen/usa ${XBOXRECOMP_DIR}/include ${XBOXRECOMP_DIR}/src)
target_link_libraries(cvs2_recomp PRIVATE lzma -Wl,--start-group game_code core_math xboxrecomp -Wl,--end-group m)
