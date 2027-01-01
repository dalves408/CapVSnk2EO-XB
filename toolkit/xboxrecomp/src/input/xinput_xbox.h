/**
 * Xbox Input Compatibility Layer - Type Definitions
 *
 * Defines the Xbox XPP (Xbox Peripheral Port) input types and
 * translates them to Windows XInput. The Xbox controller API
 * differs from XInput in structure layout and polling model.
 *
 * The game uses 9 XPP entry points with 12 total calls:
 * - Controller state polling
 * - Vibration/force feedback
 * - Device enumeration
 */

#ifndef BURNOUT3_XINPUT_XBOX_H
#define BURNOUT3_XINPUT_XBOX_H

#include <stdint.h>
#include "platform/xbox_winnt.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * Xbox input types
 * ================================================================ */

/* Xbox controller port count */
#define XBOX_MAX_CONTROLLERS 4

/* Xbox gamepad button flags */
#define XBOX_GAMEPAD_DPAD_UP        0x0001
#define XBOX_GAMEPAD_DPAD_DOWN      0x0002
#define XBOX_GAMEPAD_DPAD_LEFT      0x0004
#define XBOX_GAMEPAD_DPAD_RIGHT     0x0008
#define XBOX_GAMEPAD_START          0x0010
#define XBOX_GAMEPAD_BACK           0x0020
#define XBOX_GAMEPAD_LEFT_THUMB     0x0040
#define XBOX_GAMEPAD_RIGHT_THUMB    0x0080

/* Xbox analog button thresholds */
#define XBOX_ANALOG_BUTTON_THRESHOLD 30

typedef struct XBOX_GAMEPAD {
    WORD  wButtons;             /* Digital button bitmask */
    BYTE  bAnalogButtons[8];    /* A, B, X, Y, Black, White, LTrig, RTrig (0-255) */
    SHORT sThumbLX;             /* Left stick X (-32768 to 32767) */
    SHORT sThumbLY;             /* Left stick Y */
    SHORT sThumbRX;             /* Right stick X */
    SHORT sThumbRY;             /* Right stick Y */
} XBOX_GAMEPAD;

typedef struct XBOX_INPUT_STATE {
    DWORD dwPacketNumber;
    XBOX_GAMEPAD Gamepad;
} XBOX_INPUT_STATE;

typedef struct XBOX_VIBRATION {
    WORD wLeftMotorSpeed;       /* Low-frequency rumble (0-65535) */
    WORD wRightMotorSpeed;      /* High-frequency rumble (0-65535) */
} XBOX_VIBRATION;

typedef struct XBOX_INPUT_CAPABILITIES {
    BYTE Type;
    BYTE SubType;
    WORD Flags;
    XBOX_GAMEPAD Gamepad;
    XBOX_VIBRATION Vibration;
} XBOX_INPUT_CAPABILITIES;

/* Analog button indices */
#define XBOX_BUTTON_A           0
#define XBOX_BUTTON_B           1
#define XBOX_BUTTON_X           2
#define XBOX_BUTTON_Y           3
#define XBOX_BUTTON_BLACK       4
#define XBOX_BUTTON_WHITE       5
#define XBOX_BUTTON_LTRIGGER    6
#define XBOX_BUTTON_RTRIGGER    7

/* ================================================================
 * Public API
 * ================================================================ */

/**
 * Initialize the input system.
 * Maps Xbox controller ports to XInput slots.
 */
void xbox_InputInit(void);

/**
 * Get the state of a controller.
 * Port: 0-3 (Xbox controller ports)
 */
DWORD xbox_InputGetState(DWORD dwPort, XBOX_INPUT_STATE *pState);

/**
 * Set controller vibration.
 */
DWORD xbox_InputSetState(DWORD dwPort, const XBOX_VIBRATION *pVibration);
/* Both motors at the stronger level (xinput_device.c). */
void xbox_InputSetRumbleStrong(int on);
/* Shortest rumble pulse in ms, 0 = as the title sends it (SDL3 builds). */
void xbox_InputSetRumbleMinMs(int ms);

/**
 * Check if a controller is connected.
 */
BOOL xbox_InputIsConnected(DWORD dwPort);

/**
 * Is a host controller present for this port (not counting the keyboard)?
 * Absent slots are probed at most once a second, so this is cheap to poll.
 */
BOOL xbox_InputPadPresent(DWORD dwPort);

/**
 * The host pad's raw state (an XINPUT_STATE, XInput button bits), before the
 * mapping, deadzones or keyboard: for menus drawn over the game. Windows
 * only; reads SDL3 pads under XBOX_INPUT_SDL3. Safe from any thread.
 */
DWORD xbox_InputHostState(DWORD dwPort, void *pState);
/* The kind of host pad on a port, for button prompts (SDL3 tells them apart; XInput pads are all Xbox). */
enum { XBOX_PAD_NONE, XBOX_PAD_XBOX, XBOX_PAD_PS4, XBOX_PAD_PS5, XBOX_PAD_NINTENDO };
int xbox_InputHostType(DWORD dwPort);
/* 1: an Xbox 360 pad (of XBOX_PAD_XBOX), or Joy-Cons (of XBOX_PAD_NINTENDO): only for how it is drawn. */
int xbox_InputHostModel(DWORD dwPort);
/* 1: the player uses the controls drawn on a touch screen, which are part of this pad. */
int xbox_InputHostTouch(DWORD dwPort);
/* Face buttons swapped on every host pad: bit 0 A and B, bit 1 X and Y (SDL3 builds). */
void xbox_InputSetFaceSwap(int bits);

/** Run the mapper on synthetic states and log PASS/FAIL ([PADTEST]). Returns failures. */
int xbox_InputSelfTest(void);

/**
 * Get controller capabilities.
 */
DWORD xbox_InputGetCapabilities(DWORD dwPort, DWORD dwFlags, XBOX_INPUT_CAPABILITIES *pCaps);

#ifdef __cplusplus
}
#endif

#endif /* BURNOUT3_XINPUT_XBOX_H */
