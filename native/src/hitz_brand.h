/* The recomp edition's name, in one place. Rename the edition here and everything the player sees
 * follows: the options screen, the menu prompts, the pause button, help text, the window title.
 * (The patched menus rebuild on their own: hitz_fe_patch.c stamps these names into its cache key.)
 *
 *   HITZ_EDITION       the edition's own name ("REIGNITED" in prompts and watermarks)
 *   HITZ_EDITION_FULL  the edition as a title ("Reignited Edition")
 *   HITZ_FULL_NAME     the whole game's name ("NHL Hitz 2003 Reignited Edition")
 *   HITZ_OPTIONS_NAME  the options screen ("Reignited Options")
 *
 * Written in mixed case; menus in the game's fonts take hitz_caps(...) of them. */
#ifndef HITZ_BRAND_H
#define HITZ_BRAND_H

#define HITZ_GAME_NAME     "NHL Hitz 2003"
#define HITZ_EDITION       "Reignited"
#define HITZ_EDITION_WORD  "Edition"

#define HITZ_EDITION_FULL  HITZ_EDITION " " HITZ_EDITION_WORD
#define HITZ_FULL_NAME     HITZ_GAME_NAME " " HITZ_EDITION_FULL
#define HITZ_OPTIONS_NAME  HITZ_EDITION " Options"

#include <ctype.h>
#include <string.h>

/* s in capitals, as the game's menus write everything (a copy kept for the run, one per string) */
static const char *hitz_caps(const char *s)
{
    static char src[32][160], dst[32][160];
    static int n;
    int i, k;
    for (i = 0; i < n; i++)
        if (!strcmp(src[i], s)) return dst[i];
    if (n == 32 || strlen(s) >= 160) return s;   /* never expected: then as written */
    for (k = 0; s[k]; k++) dst[n][k] = (char)toupper((unsigned char)s[k]);
    dst[n][k] = 0;
    strcpy(src[n], s);
    return dst[n++];
}

#endif
