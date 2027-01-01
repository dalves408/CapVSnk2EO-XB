/* XInput's structures and names for hosts without the Windows SDK: xinput_device.c and sdl3_pad.c use them as the
 * common form of a pad's state. Same layout and values as xinput.h. */
#ifndef XBOXRECOMP_XINPUT_TYPES_H
#define XBOXRECOMP_XINPUT_TYPES_H
#if defined(_WIN32)
#include <windows.h>
#include <xinput.h>
#else
#include "../platform/win32_compat.h"   /* XINPUT_STATE, XINPUT_GAMEPAD and its button bits */
typedef struct { WORD wLeftMotorSpeed, wRightMotorSpeed; } XINPUT_VIBRATION;
typedef struct { BYTE Type, SubType; WORD Flags; XINPUT_GAMEPAD Gamepad; XINPUT_VIBRATION Vibration; } XINPUT_CAPABILITIES;
#define XINPUT_DEVTYPE_GAMEPAD        1
#define XINPUT_DEVSUBTYPE_GAMEPAD     1
#ifndef ERROR_BAD_ARGUMENTS
#define ERROR_BAD_ARGUMENTS           160
#endif
#include <strings.h>
#ifndef _strnicmp
#define _strnicmp strncasecmp
#endif
#endif
#endif
