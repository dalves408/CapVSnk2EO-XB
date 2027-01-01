# cmake -DLIST=<file: one source path a line> -DOUT=<header> -P sync_id.cmake
# The number two games compare before they play each other (cvs2_net_build_id): made from the text of everything that
# decides what a frame computes, so the Windows, Linux and Android builds of one version have the same one. Line endings
# don't count, and neither does the order or place of the files.
file(STRINGS ${LIST} _files)
set(_all "")
# Each file's hash is kept beside the header with its size and time: reading every byte of 40 MB this way takes minutes.
set(_keep "${OUT}.files")
set(_new "")
if(EXISTS ${_keep})
    file(STRINGS ${_keep} _old)
    foreach(_l IN LISTS _old)
        if(_l MATCHES "^([^|]*[|][^|]*[|][^|]*)[|]([0-9a-f]+)$")
            string(MD5 _k "${CMAKE_MATCH_1}")
            set(_h_${_k} ${CMAKE_MATCH_2})
        endif()
    endforeach()
endif()
foreach(_f IN LISTS _files)
    file(SIZE "${_f}" _s)
    file(TIMESTAMP "${_f}" _m "%Y%m%d%H%M%S" UTC)
    set(_w "${_f}|${_s}|${_m}")
    string(MD5 _k "${_w}")
    if(DEFINED _h_${_k})
        set(_h ${_h_${_k}})
    else()
        file(READ "${_f}" _t HEX)
        string(REGEX REPLACE "(..)" "\\1 " _t "${_t}")
        string(REPLACE "0d " "" _t "${_t}")
        string(SHA256 _h "${_t}")
    endif()
    string(APPEND _new "${_w}|${_h}\n")
    get_filename_component(_n "${_f}" NAME)
    list(APPEND _all "${_n}:${_h}")
endforeach()
file(WRITE ${_keep} "${_new}")
list(SORT _all)
string(SHA256 _h "${_all}")
string(SUBSTRING ${_h} 0 8 _id)
# The tag is for scripts/build_id.py, which reads the ID from a finished game; nothing in the game uses it, so the
# compilers and linkers are told to keep it. Only cvs2_netplay.c includes this header.
file(WRITE ${OUT} "#define CVS2_SYNC_ID 0x${_id}u
#if defined(_MSC_VER)
extern const char cvs2_sync_tag[];
#pragma comment(linker, \"/include:cvs2_sync_tag\")
#else
#if defined(__has_attribute)
#if __has_attribute(retain)
__attribute__((retain))
#endif
#endif
__attribute__((used, visibility(\"default\")))
#endif
const char cvs2_sync_tag[] = \"CVS2-SYNC-ID:${_id}\";
")
message(STATUS "Sync ID ${_id}")
