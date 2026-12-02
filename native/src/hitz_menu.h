/* The recomp's settings screen in NHL Hitz 2003's own menu style (hitz_menu.c). */
#ifndef HITZ_MENU_H
#define HITZ_MENU_H
#include <stdint.h>

typedef struct {
    const char *label;      /* "WIDESCREEN:" */
    const char *value;      /* "16:9" */
    int arrows;             /* left/right changes it */
    int disabled;           /* shown dimmed, skipped */
} HmRow;

typedef struct {
    const char *title;      /* the options screen's name (hitz_brand.h): header, left (the game's title font) */
    const char *tag;        /* header, right (where the pause menu shows the period); may be NULL */
    const HmRow *rows;
    int count, sel;
    const char *help;       /* one line about the highlighted row */
    const char *accept_text;
} HmScreen;

/* The controls screen (proof of concept): one row per button, its two actions and its glyph */
typedef struct {
    const char *with_puck[8], *without_puck[8];
    int glyph[8];           /* HG_* (hitz_glyphs.h) */
    int rows, sel;          /* sel: the highlighted row */
    const char *pad, *device;
    int vibration;
} HmControls;

int hm_ready(void);         /* the game's fonts and frame art loaded (once) */
/* One side of the controls screen (0: the button list, 1: the pad box) drawn into px (pw x ph,
 * premultiplied BGRA, transparent around the boxes) at s pixels per design unit, the buffer's top-left
 * at (x0, y0) in the 640x480 design space. The renderer slides these into the frame. */
void hm_controls_region(uint32_t *px, int pw, int ph, float s, float x0, float y0, int side, const HmControls *c);
/* premultiplied BGRA, cw x ch, fully drawn (dimmed backdrop included) */
void hm_draw(uint32_t *px, int cw, int ch, const HmScreen *sc);
/* a small framed question ("exit game?") with choices; sel highlighted */
void hm_draw_confirm(uint32_t *px, int cw, int ch, const char *title, const char *const *choices, int n, int sel);

#endif
