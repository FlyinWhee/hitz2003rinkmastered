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

int hm_ready(void);         /* the game's fonts and frame art loaded (once) */
/* premultiplied BGRA, cw x ch, fully drawn (dimmed backdrop included) */
void hm_draw(uint32_t *px, int cw, int ch, const HmScreen *sc);
/* a small framed question ("exit game?") with choices; sel highlighted */
void hm_draw_confirm(uint32_t *px, int cw, int ch, const char *title, const char *const *choices, int n, int sel);

#endif
