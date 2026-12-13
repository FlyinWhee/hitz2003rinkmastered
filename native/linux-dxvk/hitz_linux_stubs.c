/* Linux (DXVK-native): the Windows-only pieces the game links to but does not need there.
 *
 * - The framebuffer window (toolkit video/fb_present.c, Windows only; POSIX has an SDL2 one we do not
 *   build): a debug viewer of guest memory, opened only with RECOMP_FB_WINDOW. The renderer
 *   (backend_d3d11.c) is the game's window on Linux as on Windows.
 * - Raw mouse / keyboard as a pad (toolkit input/mkb_input.c, Win32 raw input): off. The keyboard reaches
 *   the game through the window's key messages (hitz_linux_win.c) and keyboard.c, as on Windows. */
#include <stdint.h>

void xbox_FramebufferWindowSet(uint32_t fb_va, uint32_t pitch) { (void)fb_va; (void)pitch; }
void xbox_FramebufferWindowSetAA(uint32_t sy) { (void)sy; }
void xbox_FramebufferWindowPresent(uint32_t fb_va, uint32_t pitch) { (void)fb_va; (void)pitch; }
void xbox_FramebufferWindowSetTitle(const uint16_t *name, int max_chars) { (void)name; (void)max_chars; }
void xbox_FramebufferWindowFrameStats(uint32_t draws) { (void)draws; }
void xbox_FramebufferWindowStart(void) { }

int mkb_enabled(void) { return 0; }
int mkb_merge(DWORD dwPort, void *pState) { (void)dwPort; (void)pState; return 0; }
