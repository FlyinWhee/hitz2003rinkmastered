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
#endif

#endif
