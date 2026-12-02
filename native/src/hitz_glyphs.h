/* Modern button glyphs (hitz_glyphs.c): the game's Xbox (Duke) button art replaced by Xbox One layout
 * glyphs in its own glossy style. */
#ifndef HITZ_GLYPHS_H
#define HITZ_GLYPHS_H
#include <stdint.h>

enum { HG_A, HG_B, HG_X, HG_Y, HG_LB, HG_RB, HG_LT, HG_RT, HG_LTRT, HG_VIEW, HG_COUNT };

/* 0 when RECOMP_ORIGINAL_GLYPHS=1 (a debug switch to compare against the 2002 art), else 1 */
int hitz_glyphs_on(void);
/* a glyph's picture: straight-alpha BGRA (0xAARRGGBB), w x h; NULL if it could not be decoded */
const uint32_t *hitz_glyph_px(int id, int *w, int *h);
/* The replacement for a decoded game texture with this content hash (texture_content_hash.h), or NULL:
 * a malloc'd straight-alpha BGRA picture (*ow x *oh, any size; the caller frees it). src is the game's
 * own decoded texture (w x h); font sheets are rebuilt from it with the button cells redrawn. */
/* 1 for textures the recomp shows as plain black (the pre-match controls card) */
int hitz_glyphs_is_blank(uint64_t hash);
uint32_t *hitz_glyphs_replace(uint64_t hash, uint32_t w, uint32_t h, const uint32_t *src, uint32_t *ow, uint32_t *oh);

#endif
