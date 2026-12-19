/* Mods as drop-in packages, and the list of installed mods (hitz_mods.c).
 *
 * A mod is a folder in %LOCALAPPDATA%\NHLHitz2003\mods\<id>\ (mod.ini, FE\, textures\, studio\ ...).
 * A package (<anything>.hitzmod) is that folder as a zip; dropped into mods\, the game unpacks it into
 * mods\<id>\ at start-up (id from its mod.ini [mod] id=, else the file's name), and again whenever the
 * package changes. mods\<id>\.package records which package it came from; a folder without one (made
 * in the Mod Studio) is never overwritten by a package. */
#ifndef HITZ_MODS_H
#define HITZ_MODS_H

#if defined(_WIN32) || defined(HITZ_LINUX)   /* HITZ_LINUX: the DXVK-native build */
#include <wchar.h>

/* unpack the new or changed packages in mods_dir; returns how many were unpacked */
int hitz_mods_unpack(const wchar_t *mods_dir);

typedef struct { wchar_t id[64]; char title[64]; } HitzMod;
/* the installed mods (folders with a mod.ini or FE\ or textures\), by title; returns the count */
int hitz_mods_list(const wchar_t *mods_dir, HitzMod *out, int max);

/* a mod folder's [mod] key from its mod.ini (UTF-8; empty when missing) */
void hitz_mod_info(const wchar_t *mod_dir, const char *key, char *out, size_t n);

/* The parts of a mod the player can switch off (RINKMASTERED OPTIONS > MODS... > the mod in play).
 * Kept per mod in settings.ini: [mods_off] <id>=title,menus,movie (the parts that are OFF). Only the
 * dressing: teams, players and what belongs to them (rosters, logos, uniforms, faces, announcer calls) are the mod
 * itself and have no switch. A new part: a bit here, a name and a test in hitz_mods.c, a row in
 * backend_d3d11.c (PARTS), and hitz_mod_off() where the part is loaded. */
#define HITZ_PART_TITLE 1   /* the title screen: its line, pictures and what shows (mod.ini title_*, subtitle*) */
#define HITZ_PART_MENUS 2   /* menu pictures and fonts: textures\menus, textures\menufonts, FE\fonts.cmn, menu_movie */
#define HITZ_PART_MOVIE 4   /* the intro movie: movies\intro.mpg (hitz_movie.c) */
#define HITZ_PARTS 3
unsigned hitz_mod_parts(const wchar_t *mod_dir);                      /* the parts this mod has */
unsigned hitz_mod_off_load(const wchar_t *ini, const wchar_t *id);    /* the parts switched off in settings.ini */
void hitz_mod_off_save(const wchar_t *ini, const wchar_t *id, unsigned off);
unsigned hitz_mod_off(void);                                          /* the parts off in this run (kernel_path.c) */
#endif

#endif
