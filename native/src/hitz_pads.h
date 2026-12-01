/* Native controllers: the game's XAPI gamepad calls answered from the host directly (hitz_pads.c),
 * instead of through the emulated USB controller. See docs/ENHANCEMENTS.md, "USB and input". */
#ifndef HITZ_PADS_H
#define HITZ_PADS_H

#include <stdint.h>

#define HITZ_PADS_MAX 8          /* slots this layer keeps; the game itself is widened separately */

/* 1 when the native path is on ([input] native_pads, default 1; RECOMP_NATIVE_PADS overrides).
 * Decided once, before the USB controller starts. */
int hitz_pads_native(void);

/* Answers for the XAPI entry points (wrappers in recomp_manual.c). Ports are 0-based. */
uint32_t hitz_pads_get_devices(void);                                /* XGetDevices */
void     hitz_pads_get_changes(uint32_t *insertions, uint32_t *removals);   /* XGetDeviceChanges */
uint32_t hitz_pads_open(uint32_t port);                              /* XInputOpen: handle or 0 */
int      hitz_pads_is_handle(uint32_t handle);
void     hitz_pads_close(uint32_t handle);
uint32_t hitz_pads_get_caps(uint32_t handle, uint32_t caps_va);       /* XInputGetCapabilities */
uint32_t hitz_pads_get_state(uint32_t handle, uint32_t state_va);     /* XInputGetState */
uint32_t hitz_pads_set_state(uint32_t handle, uint32_t feedback_va);  /* XInputSetState (rumble) */

#endif
