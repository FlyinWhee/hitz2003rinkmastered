/* The recomp's settings screen in NHL Hitz 2003's own menu style (hitz_menu.c). */
#ifndef HITZ_MENU_H
#define HITZ_MENU_H
#include <stdint.h>

typedef struct {
    const char *label;      /* "WIDESCREEN:" */
    const char *value;      /* "16:9" */
    int arrows;             /* left/right changes it */
    int disabled;           /* shown dimmed, skipped */
    int header;             /* a section's title: small, pale, never highlighted */
} HmRow;

typedef struct {
    const char *title;      /* the options screen's name (hitz_brand.h): header, left (the game's title font) */
    const char *tag;        /* header, right (where the pause menu shows the period); may be NULL */
    const HmRow *rows;
    int count, sel;
    const char *help;       /* one line about the highlighted row */
    const char *accept_text;
} HmScreen;

/* The controls screen: one row per action pair (with / without the puck) and the glyph of the button
 * that does it; a side panel for the pad (vibration, apply to all, reset) */
typedef struct {
    const char *with_puck[8], *without_puck[8];
    int glyph[8];           /* HG_* (hitz_glyphs.h) */
    int rows, sel;          /* sel: the highlighted row */
    int focus;              /* 0 the list, 1 the side panel */
    int side_sel;           /* side panel: 0 vibration, 1 apply to all pads, 2 reset to defaults */
    int waiting;            /* the row waiting for its new button, -1 none */
    int pulse;              /* 0..255, the waiting row's pulse */
    int help;               /* the help panel over the list */
    int custom;             /* the layout differs from the default */
    const char *pad, *device;
    int vibration;
    const char *note;       /* a short confirmation in the side panel ("APPLIED TO ALL PADS"), or NULL */
} HmControls;

int hm_ready(void);         /* the game's fonts and frame art loaded (once) */
/* One side of the controls screen (0: the button list, 1: the pad box) drawn into px (pw x ph,
 * premultiplied BGRA, transparent around the boxes) at s pixels per design unit, the buffer's top-left
 * at (x0, y0) in the 640x480 design space. The renderer slides these into the frame. */
void hm_controls_region(uint32_t *px, int pw, int ph, float s, float x0, float y0, int side, const HmControls *c);
/* the controls screen as a whole page over the dimmed game (Rinkmastered Options > CONTROLLERS...) */
void hm_draw_controls(uint32_t *px, int cw, int ch, const HmControls *c);
/* premultiplied BGRA, cw x ch, fully drawn (dimmed backdrop included) */
void hm_draw(uint32_t *px, int cw, int ch, const HmScreen *sc);
/* a small framed question ("exit game?") with choices; sel highlighted */
void hm_draw_confirm(uint32_t *px, int cw, int ch, const char *title, const char *const *choices, int n, int sel);

#endif
