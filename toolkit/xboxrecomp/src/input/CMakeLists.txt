# Xbox Input → XInput Compatibility Layer

add_library(xbox_input STATIC
    xinput_device.c
    keyboard.c          # the key table and the one key map (every host)
)

target_include_directories(xbox_input PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# The mapping rules (bindings, remapping, deadzones), also buildable alone;
# keyboard.c resolves its key map through them.
add_subdirectory(mapping)
target_link_libraries(xbox_input PUBLIC xbox_input_map)

if(WIN32)
    # Mouse+keyboard pad (RECOMP_MKB) reads Win32 raw input.
    target_sources(xbox_input PRIVATE mkb_input.c)
    # mingw-w64's libxinput.a imports XINPUT1_3.dll, the DirectX June 2010
    # redistributable: stock Windows 10/11 lacks it and the exe dies with
    # 0xC0000135 before main. Proton ships it, so only native Windows shows
    # this. XINPUT1_4.dll is part of Windows since 8. The Windows SDK's
    # xinput.lib already imports 1_4 and the SDK has no xinput1_4.lib, so
    # MSVC keeps the plain name. tests/input_xinput_imports checks the result.
    #
    # XBOX_INPUT_SDL3 reads the pads through SDL3 instead (sdl3_pad.c), so
    # PlayStation, Switch and other pads work as well as Xbox ones. It needs
    # SDL3 (find_package; point SDL3_DIR at the SDL3-devel-*-VC package's
    # cmake folder) and SDL3.dll beside the exe (the game copies it there).
    option(XBOX_INPUT_SDL3 "Windows: read controllers through SDL3, not XInput" OFF)
    if(XBOX_INPUT_SDL3)
        find_package(SDL3 REQUIRED CONFIG COMPONENTS SDL3-shared)
        target_sources(xbox_input PRIVATE sdl3_pad.c)
        target_compile_definitions(xbox_input PRIVATE XBOX_INPUT_SDL3=1)
        target_link_libraries(xbox_input PUBLIC platform SDL3::SDL3-shared)
    else()
        target_link_libraries(xbox_input PUBLIC platform
            $<IF:$<BOOL:${MINGW}>,xinput1_4,xinput>)
    endif()
elseif(XBOX_POSIX_SDL3)
    target_sources(xbox_input PRIVATE keyboard_sdl.c sdl3_pad.c)
    target_compile_definitions(xbox_input PRIVATE XBOX_INPUT_SDL3=1)
    target_link_libraries(xbox_input PUBLIC platform SDL3::SDL3 m)
else()
    find_package(SDL2 REQUIRED)
    # The SDL window's key and focus events into that table.
    target_sources(xbox_input PRIVATE keyboard_sdl.c)
    target_link_libraries(xbox_input PUBLIC platform SDL2::SDL2)
endif()

if(MSVC)
    target_compile_options(xbox_input PRIVATE /W4 /O2)
else()
    target_compile_options(xbox_input PRIVATE -Wall -Wextra -O2)
endif()
