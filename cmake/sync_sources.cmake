# What decides the game's state, for cmake/sync_id.cmake. CVS2_ROOT and XBOXRECOMP_DIR are set by the including file.
# Used by the Windows build (CMakeLists.txt) and the Linux and Android one (port/CMakeLists.txt). Online play is the USA
# version's, so its generated code counts.
file(GLOB CVS2_SYNC_SOURCES CONFIGURE_DEPENDS
    ${CVS2_ROOT}/src/gen/usa/*.c ${CVS2_ROOT}/src/gen/usa/*.h
    ${CVS2_ROOT}/src/recomp_manual.c ${CVS2_ROOT}/src/cvs2_math.h ${CVS2_ROOT}/src/cvs2_netplay.c
    ${CVS2_ROOT}/src/cvs2_unlock.c ${CVS2_ROOT}/src/cvs2_frame.c ${CVS2_ROOT}/src/cvs2_rules.c
    ${CVS2_ROOT}/third_party/core_math/*.c ${CVS2_ROOT}/third_party/core_math/*.h
    ${XBOXRECOMP_DIR}/src/kernel/*.c ${XBOXRECOMP_DIR}/src/kernel/*.h
    ${XBOXRECOMP_DIR}/src/usb/*.c ${XBOXRECOMP_DIR}/src/usb/*.h)
set(CVS2_SYNC_H ${CMAKE_CURRENT_BINARY_DIR}/generated/cvs2_sync_id.h)
set(_l ${CMAKE_CURRENT_BINARY_DIR}/generated/sync_sources.txt)
list(JOIN CVS2_SYNC_SOURCES "\n" _t)
file(CONFIGURE OUTPUT ${_l} CONTENT "${_t}\n" @ONLY)
add_custom_command(OUTPUT ${CVS2_SYNC_H}
    COMMAND ${CMAKE_COMMAND} -DLIST=${_l} -DOUT=${CVS2_SYNC_H} -P ${CVS2_ROOT}/cmake/sync_id.cmake
    DEPENDS ${CVS2_SYNC_SOURCES} ${CVS2_ROOT}/cmake/sync_id.cmake
    COMMENT "Sync ID" VERBATIM)
