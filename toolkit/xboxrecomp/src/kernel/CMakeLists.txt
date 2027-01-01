cmake_minimum_required(VERSION 3.20)

# Xbox Kernel Replacement Layer
# Replaces 147 Xbox kernel imports with Win32 equivalents.
# Memory layout, file I/O, threading, synchronization, crypto, HAL.

set(KERNEL_SOURCES
    kernel_path.c
    kernel_pool.c
    kernel_rtl.c
    kernel_memory.c
    kernel_file.c
    kernel_vdisk.c
    kernel_missing.c
    kernel_thread.c
    kernel_sync.c
    kernel_hal.c
    kernel_guest_cpu.c
    kernel_xbox.c
    kernel_ob.c
    kernel_io.c
    kernel_crypto.c
    kernel_thunks.c
    kernel_bridge.c
    xbox_memory_layout.c
    guest_vmem.c
    icall_feedback.c
    recomp_trace.c
    nv2a_pb_scan.c
    nv2a_pb_exec.c
    nv2a_flip_hold.c
    nv2a_vsh_interp.c
    nv2a_combiner.c
    nvnet.c
    nvnet_link.c
    console_id.c
    nvnet_nat.c
)

# The vertex program's fast path is written with GCC/Clang vector types; with MSVC alone only the slow interpreter is
# left (17 ms a frame on a laptop where a frame has 16.7). So clang-cl, which comes with Visual Studio, compiles that file.
if(MSVC AND NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
    get_filename_component(_vct "${CMAKE_C_COMPILER}" DIRECTORY)
    find_program(CLANG_CL clang-cl HINTS "${_vct}/../../../../../Llvm/x64/bin" "${_vct}/../../../../../Llvm/bin")
    if(CLANG_CL)
        set(_vo ${CMAKE_CURRENT_BINARY_DIR}/nv2a_vsh_interp.clang.obj)
        add_custom_command(OUTPUT ${_vo}
            COMMAND ${CLANG_CL} /nologo /c /O2 $<IF:$<STREQUAL:${CMAKE_MSVC_RUNTIME_LIBRARY},MultiThreaded>,/MT,/MD> /GS- -m64 -march=x86-64 -ffp-contract=off -w /D_CRT_SECURE_NO_WARNINGS
                /I${CMAKE_CURRENT_SOURCE_DIR} /I${CMAKE_CURRENT_SOURCE_DIR}/.. ${CMAKE_CURRENT_SOURCE_DIR}/nv2a_vsh_interp.c /Fo${_vo}
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/nv2a_vsh_interp.c ${CMAKE_CURRENT_SOURCE_DIR}/nv2a_vsh_interp.h
            COMMENT "vertex programs (clang-cl)" VERBATIM)
        list(REMOVE_ITEM KERNEL_SOURCES nv2a_vsh_interp.c)
        list(APPEND KERNEL_SOURCES ${_vo})
        set_source_files_properties(${_vo} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    else()
        message(WARNING "clang-cl not found: vertex programs run in the slow interpreter")
    endif()
endif()

add_library(xbox_kernel STATIC ${KERNEL_SOURCES})

# See src/platform/CMakeLists.txt: resolve src/ relative to this file, not via
# CMAKE_SOURCE_DIR, which is the consuming project's root under add_subdirectory().
get_filename_component(XBOXRECOMP_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

target_include_directories(xbox_kernel PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${XBOXRECOMP_SRC_DIR}
)

if(WIN32)
    # platform is an INTERFACE target on Windows: it contributes the src/
    # include path that "platform/xbox_winnt.h" resolves against.
    target_link_libraries(xbox_kernel PUBLIC platform kernel32 bcrypt ws2_32 iphlpapi)
else()
    # Linux: platform layer (POSIX host primitives) + OpenSSL for crypto.
    # (nothing here calls OpenSSL: a title with SDL3 only leaves it out)
    if(XBOX_POSIX_SDL3)
        target_link_libraries(xbox_kernel PUBLIC platform)
    else()
        find_package(OpenSSL REQUIRED)
        target_link_libraries(xbox_kernel PUBLIC platform OpenSSL::Crypto)
    endif()
endif()

if(MSVC)
    target_compile_options(xbox_kernel PRIVATE /W4 /WX- /O2 /GS- /Gy)
    target_compile_definitions(xbox_kernel PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(xbox_kernel PRIVATE -Wall -Wextra -Wno-unused-parameter -O2)
endif()

# The trapped-MMIO dispatch (xbox_VehMmioFault, xbox_PosixMmioFault) routes
# to the APU and the USB OHCI models. Link-only: both already call back into
# the kernel, and CMake repeats static libraries in such a cycle.
target_link_libraries(xbox_kernel PRIVATE xbox_apu xbox_usb)

target_compile_definitions(xbox_kernel PRIVATE $<$<CONFIG:Debug>:_DEBUG>)
