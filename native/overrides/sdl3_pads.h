/* SDL3 gamepads on Windows: up to SDL3_PADS_MAX controllers of any kind (XInput, DualShock/DualSense,
 * Switch Pro, generic HID, Steam Input's virtual pads) in stable slots, each joining on its first button press. SDL3.dll is loaded at run time;
 * without it, or with [input] backend=xinput in settings.ini (RECOMP_INPUT_BACKEND=xinput), the
 * XInput backend runs as before. The state comes back XInput-shaped, so xinput_device.c converts it
 * the same way for both. */
#ifndef SDL3_PADS_H
#define SDL3_PADS_H

#if defined(_WIN32) || defined(HITZ_LINUX)
#include <windows.h>
#include <xinput.h>

#define SDL3_PADS_MAX 8

int   sdl3_pads_active(void);                            /* SDL3 loaded and running (starts it on first call) */
DWORD sdl3_pads_get(DWORD slot, XINPUT_STATE *out);      /* ERROR_SUCCESS or ERROR_DEVICE_NOT_CONNECTED */
DWORD sdl3_pads_rumble(DWORD slot, WORD low, WORD high);
unsigned sdl3_pads_mask(void);                           /* bit n: slot n has a controller */
int   sdl3_pads_note(void);                              /* next join for the on-screen note: slot | 0x100 if it came back; -1 none */

/* xinput_device.c (override): a host controller on this port, SDL3 or XInput (no keyboard, no scripts) */
BOOL xbox_InputHostPresent(DWORD port);
#endif

#endif
