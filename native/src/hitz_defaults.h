/* The Enhanced presentation, once: what RINKMASTERED OPTIONS > PRESENTATION > Enhanced sets (PRESETS in
 * backend_d3d11.c) and what a setting missing from settings.ini reads as, so a first launch IS Enhanced.
 * Change a value here and both follow. Values as settings.ini stores them; *_I ones are menu steps. */
#ifndef HITZ_DEFAULTS_H
#define HITZ_DEFAULTS_H
#define ENH_SCALE        0      /* [display] resolution_scale: Auto */
#define ENH_WIDESCREEN   1      /* widescreen: Auto */
#define ENH_STRETCH      0
#define ENH_FPS_I        1      /* frame_rate: SET_FPS_HZ[1] = 60 */
#define ENH_MSAA_I       1      /* msaa: 1 << step = 2x */
#define ENH_ANISO_I      1      /* anisotropy: 1 << step = 2x */
#define ENH_HUD_EDGES    1
#define ENH_SLEEVES      1
#define ENH_PORTRAITS    1      /* player portraits at their true shape (menus; next launch) */
#define ENH_MODELS       1      /* model_detail: the full player and crowd models at any distance */
#define ENH_FXAA         1      /* [post] */
#define ENH_SHARPEN      1
#define ENH_COLOR        0
#define ENH_SSAO         1
#define ENH_BLOOM        0
#define ENH_HAZE         1
#define ENH_SHEEN        1
#define ENH_SCRATCHES    1
#define ENH_WEAR         1
#define ENH_REFLECTIONS  4      /* Modern (user, 2026-12-20; was 3, Realistic) */
#define ENH_ICE          0      /* [ice] mode */
#define ENH_HIRES        0      /* [textures] enabled */
#define ENH_FAST_INTRO   2      /* [startup] fast_intro: Skip */
#endif
