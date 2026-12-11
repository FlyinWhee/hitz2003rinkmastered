/* Native controllers: the game's XAPI gamepad calls answered from the host directly (hitz_pads.c),
 * instead of through the emulated USB controller. See docs/ENHANCEMENTS.md, "USB and input". */
#ifndef HITZ_PADS_H
#define HITZ_PADS_H

#include <stdint.h>

#define HITZ_PADS_MAX 8          /* slots this layer keeps; the game itself is widened separately */

/* The game's hardware pad slots, moved here from 0x43FF30 (4 slots) by scripts/xbe_patches.py so
 * there is room for HITZ_PADS_MAX: free guest memory between the end of the image (0x4F53C0) and
 * the toolkit region (0x700000). Keep both files in step. */
#define HITZ_PAD_SLOTS_VA 0x00600000u
#define HITZ_PAD_SLOT_SIZE 0xB8u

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
/* the last XINPUT_STATE the game read from port p (22 bytes: packet, wButtons, 8 analog buttons, thumbs) */
int      hitz_pads_peek(int p, uint8_t out[22]);
/* port p read now in the same form, past the overlays' input block (0 when it is not connected) */
int      hitz_pads_raw(int p, uint8_t out[22]);

/* Remapped controls: per pad, map[physical] = the button the game sees, over the eight analog buttons
 * (0 A, 1 B, 2 X, 3 Y, 4 Black/LB, 5 White/RB, 6 LT, 7 RT). Applied during play only; saved in
 * settings.ini [controls] padN. set returns 0 for a map that is not a permutation. */
void     hitz_controls_get(int p, uint8_t map[8]);
int      hitz_controls_set(int p, const uint8_t map[8]);
/* per-pad vibration ([controls] vibrationN, default on): the rumble the game asks for is dropped when off */
int      hitz_controls_vibration(int p);
void     hitz_controls_set_vibration(int p, int on);
/* 1 when a pad is connected and counted as a player (port p) */
int      hitz_pads_present(int p);
/* The controls screen owns the pads while it is up: 0 the game reads them as usual, 1 it sees only B
 * (to go back with its own transition), 2 it sees nothing (waiting for a new button, the help panel). */
void     hitz_pads_screen_input(int mode);
/* 1 while the title screen (title.fng) is up: A/B/X/Y press Start there (recomp_manual.c fe_trace) */
void     hitz_pads_title(int on);

#endif
