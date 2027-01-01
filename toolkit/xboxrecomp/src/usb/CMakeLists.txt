# USB: MCPX OHCI host controllers, so a title's own XAPI can find a pad

add_library(xbox_usb STATIC
    ohci.c
    usb_gamepad.c
    usb_hub.c
    usb_xblc.c
)

target_include_directories(xbox_usb PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(xbox_usb PUBLIC platform xbox_input)
if(WIN32)
    target_link_libraries(xbox_usb PUBLIC winmm)
elseif(XBOX_POSIX_SDL3 AND NOT CVS2_BOT_ONLY)
    # the headset's microphone and earpiece (usb_xblc.c)
    find_package(SDL3 REQUIRED CONFIG)
    target_compile_definitions(xbox_usb PRIVATE XBOXRECOMP_SDL3=1)
    target_link_libraries(xbox_usb PUBLIC SDL3::SDL3)
endif()

if(MSVC)
    target_compile_options(xbox_usb PRIVATE /W4 /O2)
else()
    target_compile_options(xbox_usb PRIVATE -Wall -Wextra -O2)
endif()
