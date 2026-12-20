/* The recomp's changes to the game's own menus (FE/packages.cmn), built by the game itself at
 * start-up: see hitz_fe_patch.c. The event names below are what the patched packages send and what
 * the hooks in recomp_manual.c listen for; both sides use this header. */
#ifndef HITZ_FE_PATCH_H
#define HITZ_FE_PATCH_H

#include <stdint.h>
#include <stddef.h>

#define HITZ_FE_EVT_SETTINGS "RECOMP SELECTED"   /* pause > options > RECOMP SETTINGS */
#define HITZ_FE_EVT_EXIT     "RECOMP EXIT"       /* B on the main menu */
#define HITZ_FE_EVT_RESET    "RECOMP RESET"      /* Options > RESET PROGRESS (was SAVE OPTIONS) */

/* FEHash (the game's sub_00172650): h = -1; h = h * 33 + upper(c) */
uint32_t hitz_fehash(const char *s);

/* Patch a whole packages.cmn bundle in memory. Returns a malloc'd bundle (*out_n bytes), or NULL
 * when the bundle is not the one the patches expect (the original then stays in use). */
uint8_t *hitz_fe_patch_bundle(const uint8_t *src, size_t n, size_t *out_n);

/* The active mod's subtitle for the title screen (mod.ini [mod] subtitle=), set before the bundle is
 * patched; kept in capitals, in the font's characters. Empty: the title screen as it was. */
void hitz_fe_patch_set_subtitle(const char *s);
const char *hitz_fe_patch_subtitle(void);
/* ... or a picture (mod.ini subtitle_image=, its size in pixels; 0 = none): drawn in the line's place */
void hitz_fe_patch_set_subtitle_image(int w, int h);
/* Player portraits at their true shape (settings.ini [display] portraits; 0: the game's squeezed boxes) */
void hitz_fe_patch_set_portraits(int on);

#ifdef _WIN32
#include <wchar.h>
/* Make sure <patch_dir>\FE\packages.cmn is the current patch of the menus in use (the active mod's
 * FE\packages.cmn when it has one, else the disc's): rebuilt when the patch version or the source
 * file changes. Returns 1 when the patched file is ready, 0 when the original menus will be used. */
int hitz_fe_patch_ensure(const wchar_t *patch_dir, const wchar_t *game_dir, const wchar_t *mod_dir);
#endif

#endif
