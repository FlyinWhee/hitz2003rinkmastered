/*
 * kernel_path.c - Xbox device-path translation
 *
 * Translates Xbox device-style paths to host filesystem paths:
 *   \Device\CdRom0\  -> <game_dir>/
 *   D:\               -> <game_dir>/
 *   T:\               -> <save_dir>/TitleData/
 *   U:\               -> <save_dir>/UserData/
 *   Z:\               -> <save_dir>/Cache/
 *
 * The Win32 build emits UTF-16 paths (for CreateFileW); the Linux build
 * emits UTF-8 paths with '/' separators (for open()).
 */

#include "kernel.h"
#include "../src/hitz_home.h"   /* the data folder: %LOCALAPPDATA% or a portable install */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>

/* A project may set this to watch every guest path the kernel translates (for
 * example to print who opened a file). NULL by default. */
void (*g_xbox_path_hook)(const char *xbox_path) = NULL;

/*
 * Helper: check if an ANSI string starts with a prefix (case-insensitive).
 * Returns the number of chars consumed from the prefix, or 0 if no match.
 * Platform-independent.
 */
static int match_prefix(const char* path, const char* prefix)
{
    int i = 0;
    while (prefix[i]) {
        if (tolower((unsigned char)path[i]) != tolower((unsigned char)prefix[i]))
            return 0;
        i++;
    }
    return i;
}

/* A device-path translation rule, shared by both backends. */
typedef struct {
    const char* prefix;     /* Xbox path prefix (backslash form)         */
    int         to_save;    /* 1 = under save_dir, 0 = under game_dir,
                               2 = under the user-data root (save_dir, or
                               RECOMP_SAVE_DIR when set)                  */
    const char* sub_win;    /* sub-directory, Win32 backslash form       */
    const char* sub_posix;  /* sub-directory, POSIX slash form           */
} path_rule;

static const path_rule s_rules[] = {
    { "\\Device\\CdRom0\\",                   0, NULL,         NULL          },
    /* Saves. Titles map U: and T: themselves (XapiMapLetterToDirectory) to
     * E:\UDATA\<title id> and E:\TDATA\<title id>, which are under
     * Partition1. Without these two rules the Partition1 rule below put every
     * save in the game dir, shared by all runs and all save dirs: a fresh
     * XDG_DATA_HOME still saw the last run's save game. Listed first so they
     * win over Partition1; no trailing separator, the title opens the bare
     * directories too. RECOMP_SAVE_DIR moves just these (to_save 2), so a
     * scripted run can start from an empty save without touching the rest of
     * the save dir (partition images, caches). */
    { "\\Device\\Harddisk0\\Partition1\\UDATA", 2, "\\UDATA",  "/UDATA"      },
    { "\\Device\\Harddisk0\\Partition1\\TDATA", 2, "\\TDATA",  "/TDATA"      },
    /* E:\CACHE is the title's own scratch on the console's hard disk, and it
     * writes there: Burnout 3 opens CACHE\LocalCache00.bin and
     * LocalCache08.bin with FILE_OPEN_IF. Under the Partition1 rule below
     * those landed in the game dir, so every run wrote into the extracted
     * game files and all save dirs shared one cache. It goes with the saves,
     * for the same reasons they do.
     *
     * Its folder is TitleCache, not CACHE: Z: and Partition3-5 (the cache
     * partitions behind X:, Y: and Z:) already go to <save>/Cache, and on a
     * case-insensitive host (Windows, Proton, macOS) CACHE and Cache are one
     * folder, so the title's files would mix with the utility-drive caches
     * and could collide by name.
     *
     * Partition1 as a whole cannot follow it: a title may read its own assets
     * through Partition1 (Wreckless links \??\Z: to Partition1\ and loads
     * everything through z:\, see resolve_symlink), and those live in the
     * game dir. So only the directories a title writes move, one rule each. */
    { "\\Device\\Harddisk0\\Partition1\\CACHE", 2, "\\TitleCache","/TitleCache" },
    { "\\Device\\Harddisk0\\Partition1\\",    0, NULL,         NULL          },
    /* The rest of the disk. Partition 0 is the whole raw device, 2 holds
     * system data, and 3-5 are the per-title caches behind X:, Y: and Z:.
     * Without these the path layer reported "Unrecognized Xbox path" and
     * NtOpenFile returned STATUS_OBJECT_PATH_NOT_FOUND; DSTEAL_JP probes
     * partition0 at startup and treats the failure as fatal.
     *
     * No trailing separator: the probe opens the device itself, with nothing
     * after it. Listed after Partition1 so that keeps its own mapping. */
    /* Partition2 is C:, the system partition. On a console that is where the
     * dashboard and its own assets live, and the dashboard opens them by
     * device path as well as through Y:, so a path *under* partition2 is an
     * ordinary asset read and belongs in the game dir -- the same place Y:
     * already goes. Only the bare device keeps the system-data image, which
     * is why this rule carries the trailing separator and is listed first. */
    { "\\Device\\Harddisk0\\Partition2\\",    0, NULL,         NULL          },
    { "C:\\",                                 0, NULL,         NULL          },
    { "\\??\\C:\\",                           0, NULL,         NULL          },
    { "\\Device\\Harddisk0\\Partition2",     1, "\\SystemData", "/SystemData" },
    { "\\Device\\Harddisk0\\Partition3",     1, "\\Cache",   "/Cache"      },
    { "\\Device\\Harddisk0\\Partition4",     1, "\\Cache",   "/Cache"      },
    { "\\Device\\Harddisk0\\Partition5",     1, "\\Cache",   "/Cache"      },
    { "D:\\",                                 0, NULL,         NULL          },
    { "d:\\",                                 0, NULL,         NULL          },
    /* Y: is the Xbox dashboard partition; the dashboard opens its assets
     * (e.g. "Y:\default.xip") from there. Map it to the game dir. */
    { "Y:\\",                                 0, NULL,         NULL          },
    { "y:\\",                                 0, NULL,         NULL          },
    { "T:\\",                                 1, "\\TitleData","/TitleData"  },
    { "U:\\",                                 1, "\\UserData", "/UserData"   },
    { "Z:\\",                                 1, "\\Cache",    "/Cache"      },
    { "\\??\\D:\\",                           0, NULL,         NULL          },
    { "\\??\\Y:\\",                           0, NULL,         NULL          },
    { "\\??\\y:\\",                           0, NULL,         NULL          },
    { "\\??\\T:\\",                           1, "\\TitleData","/TitleData"  },
};
#define PATH_RULE_COUNT ((int)(sizeof(s_rules) / sizeof(s_rules[0])))

/* Match a rule. The UDATA, TDATA and CACHE rules carry no trailing
 * separator, since a title opens the bare directories too, so they stop at
 * one: otherwise Partition1\UDATAx would be taken for Partition1\UDATA\x,
 * and an asset such as Partition1\cached.dat would move to the cache. */
static int rule_match(const char* path, const path_rule* r)
{
    int skip = match_prefix(path, r->prefix);
    if (skip && r->to_save == 2 && path[skip] && path[skip] != '\\')
        return 0;
    return skip;
}

/* Saves left in the game dir. Builds before the UDATA/TDATA rules sent all
 * of Partition1 there, so a player's saves may be in <game_dir>/UDATA. With
 * RECOMP_SAVE_DIR unset, no UDATA in the save dir and one in the game dir,
 * xbox_path_init keeps using that one (and says so); the same for TDATA.
 * Indexed 0 for UDATA, 1 for TDATA. CACHE never stays: a cache left in the
 * game dir is scratch the title rebuilds, and keeping it there is the write
 * into the game files that its rule exists to stop. */
static int s_user_in_game[2];

/* The root a to_save 2 rule maps under. By the whole name: TitleCache
 * starts with the same letter as TDATA and must not follow its saves. */
#define USER_RULE_DIR(r)                                                    \
    ((strcmp((r)->sub_posix, "/UDATA") == 0 && s_user_in_game[0]) ||        \
     (strcmp((r)->sub_posix, "/TDATA") == 0 && s_user_in_game[1])           \
         ? s_game_dir : s_user_dir)

/*
 * Rewrite a path through a drive letter the title mapped for itself.
 *
 * Titles do their own mounting. Wreckless calls IoCreateSymbolicLink at guest
 * 0x000E9B1D to link "\??\Z:" to "\Device\Harddisk0\Partition1\", then loads
 * every asset through z:\. kernel_io.c has recorded that link since it was
 * written, but nothing ever read the table back, so the static rule below --
 * Z: is the cache partition, which is true of the console in general and wrong
 * for this title -- sent every asset open to the save directory and it failed
 * with ERROR_FILE_NOT_FOUND.
 *
 * Accepts "Z:\rest" and "\??\Z:\rest"; the table is keyed on the "\??\Z:" form
 * the kernel actually registers.
 *
 * Deliberately conservative: the rewritten path is returned only when it
 * matches a static rule. A link whose target this layer has no rule for would
 * otherwise turn a path that translated adequately into one that does not
 * translate at all.
 *
 * Returns 1 and fills `out` on success, 0 to leave the path alone.
 */
static int resolve_symlink(const char* xbox_path, char* out, size_t out_size)
{
    char        link[8];
    const char* rest;
    const char* target;
    size_t      tlen, rlen;
    int         i;

    if (!xbox_path || !out || out_size == 0)
        return 0;

    if (match_prefix(xbox_path, "\\??\\") && xbox_path[4] && xbox_path[5] == ':')
        xbox_path += 4;
    if (!xbox_path[0] || xbox_path[1] != ':')
        return 0;
    rest = xbox_path + 2;

    link[0] = '\\';
    link[1] = '?';
    link[2] = '?';
    link[3] = '\\';
    link[4] = (char)toupper((unsigned char)xbox_path[0]);
    link[5] = ':';
    link[6] = '\0';

    target = xbox_LookupSymbolicLink(link);
    if (!target || !target[0])
        return 0;

    while (*rest == '\\' || *rest == '/')
        rest++;

    tlen = strlen(target);
    rlen = strlen(rest);
    if (tlen + rlen + 2 > out_size)
        return 0;

    memcpy(out, target, tlen);
    if (tlen && target[tlen - 1] != '\\' && target[tlen - 1] != '/')
        out[tlen++] = '\\';
    memcpy(out + tlen, rest, rlen);
    out[tlen + rlen] = '\0';

    for (i = 0; i < PATH_RULE_COUNT; i++) {
        if (rule_match(out, &s_rules[i]))
            return 1;           /* the target is somewhere we can place */
    }
    return 0;
}

/* ======================================================================== */
/* Shared by both backends, for the same reason as xbox_LastFileError: the
 * bridge calls it unconditionally, and a _WIN32-only definition breaks every
 * POSIX link. Both backends fill it at the end of a rule translation. */
static XBOX_THREAD_LOCAL wchar_t s_last_host_path_shared[MAX_PATH];

const wchar_t *xbox_LastHostPath(void)
{
    return s_last_host_path_shared;
}

/*
 * The raw disk device, \Device\Harddisk0\Partition0, and the partition
 * devices after it. Both backends back them with image files in the save dir.
 *
 * A title opens it to read the Xbox partition table at sector 4 (offset 0x800)
 * and find the cache partitions behind X:, Y: and Z: -- XAPI's utility-drive
 * mount does exactly that, and DSTEAL_JP calls HalReturnToFirmware when the
 * read fails. A directory cannot answer a 512-byte read at a file offset, so
 * the device is backed by an image file instead.
 *
 * The table is the standard retail geometry. This is emulating a device that
 * has to be there, not fabricating anything the title owns.
 */
#define XBOX_PART_TABLE_OFFSET 0x800
#define XBOX_PART_IN_USE       0x80000000u

/* Each partition device's size in 512-byte sectors, matching the table, so a
 * title that asks the device how big it is gets an answer consistent with
 * the table it just read. Partition0 is the whole disk and is not sized. */
static const uint64_t s_part_sectors[6] = {
    0,             /* 0: whole disk                   */
    0x00465400ull, /* 1: E: game and saves            */
    0x000FA000ull, /* 2: C: system                    */
    0x00177000ull, /* 3: X: cache                     */
    0x00177000ull, /* 4: Y: cache                     */
    0x00177000ull, /* 5: Z: cache                     */
};

static void put_le32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v;         p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

/* The 512-byte sector Partition0 carries at XBOX_PART_TABLE_OFFSET. */
void xbox_build_partition_table(unsigned char sector[512])
{
    /* name[16], flags, lba_start, lba_size, reserved -- 32 bytes each */
    static const struct { const char *name; uint32_t start, size; } parts[] = {
        { "XBOX_PART_X",  0x00000400, 0x00177000 },  /* X: cache      */
        { "XBOX_PART_Y",  0x00177400, 0x00177000 },  /* Y: cache      */
        { "XBOX_PART_Z",  0x002EE400, 0x00177000 },  /* Z: cache      */
        { "XBOX_PART_C",  0x00465400, 0x000FA000 },  /* C: system     */
        { "XBOX_PART_E",  0x0055F400, 0x00465400 },  /* E: game/save  */
    };
    size_t i;

    memset(sector, 0, 512);
    memcpy(sector, "****PARTINFO****", 16);
    for (i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
        unsigned char *e = sector + 48 + i * 32;   /* 16 magic + 32 reserved */
        size_t n = strlen(parts[i].name);
        memset(e, ' ', 16);
        memcpy(e, parts[i].name, n < 16 ? n : 16);
        put_le32(e + 16, XBOX_PART_IN_USE);
        put_le32(e + 20, parts[i].start);
        put_le32(e + 24, parts[i].size);
        put_le32(e + 28, 0);
    }
}

/*
 * A partition device, as opposed to a path on one.
 *
 * Matches "\Device\Harddisk0\PartitionN" with nothing below it, which is how
 * a device is opened, and returns the digit N ('0'-'9'); 0 otherwise. Anything
 * with a path under it -- Partition1\TDATA and the like -- is an ordinary
 * filesystem access and falls through to the rules table, which puts it in a
 * directory.
 *
 * Partition0 is the whole disk and carries the partition table. The rest
 * start empty, which is what an unformatted partition looks like, so a title
 * that wants a filesystem there formats one.
 */
static int xbox_partition_device_digit(const char *xbox_path)
{
    static const char *prefix = "\\Device\\Harddisk0\\Partition";
    int len = match_prefix(xbox_path, prefix);
    int digit;
    const char *rest;

    if (!len)
        return 0;
    digit = xbox_path[len];
    if (digit < '0' || digit > '9')
        return 0;

    rest = xbox_path + len + 1;
    /* Nothing below it, allowing for a single trailing separator. */
    if (*rest == '\\' || *rest == '/')
        rest++;
    return *rest == '\0' ? digit : 0;
}

/*
 * The tree a guest path lands in, for the missing-file report.
 *
 * It walks the same links and the same rules, in the same order, as
 * xbox_translate_path, so the two cannot disagree about where a path goes --
 * but it prints no [PATH] line and creates no directory, which translating a
 * second time would (both backends make the save and cache directories on
 * every call). Shared by both backends: the table, resolve_symlink and the
 * partition-device test are.
 */
int xbox_path_tree(const char *xbox_path)
{
    char linked[2][512];
    const char *p = xbox_path;
    int i, hop;

    if (!p || !p[0])
        return XBOX_TREE_UNKNOWN;
    /* Relative to a RootDirectory handle (XDeleteSaveGame opens each child
     * of a save directory that way): no rule ever sees it. */
    if (p[0] != '\\' && !(isalpha((unsigned char)p[0]) && p[1] == ':'))
        return XBOX_TREE_UNKNOWN;

    /* xbox_translate_path recurses once per link; a title can chain them. */
    for (hop = 0; hop < 8; hop++) {
        if (!resolve_symlink(p, linked[hop & 1], sizeof linked[0]))
            break;
        p = linked[hop & 1];
    }

    if (xbox_partition_device_digit(p))
        return XBOX_TREE_DEVICE;
    {
        const char *d = p;
        int n;
        if (match_prefix(d, "\\??\\"))
            d += 4;
        n = match_prefix(d, "\\Device\\CdRom0");
        if (n && d[n] == '\\' && d[n + 1] == '\0')
            n++;
        if (n && d[n] == '\0')
            return XBOX_TREE_DEVICE;
    }

    for (i = 0; i < PATH_RULE_COUNT; i++) {
        if (rule_match(p, &s_rules[i]))
            return s_rules[i].to_save == 2 ? XBOX_TREE_USER
                 : s_rules[i].to_save     ? XBOX_TREE_HDD : XBOX_TREE_GAME;
    }
    return XBOX_TREE_UNKNOWN;
}

#if defined(_WIN32) || defined(HITZ_LINUX)   /* HITZ_LINUX: the DXVK-native build */
/* ======================================================================== */

#include <shlobj.h>
#include <winioctl.h>
#include <shellapi.h>

static WCHAR s_game_dir[MAX_PATH];
static WCHAR s_save_dir[MAX_PATH];
static WCHAR s_user_dir[MAX_PATH];   /* UDATA/TDATA/TitleCache root: s_save_dir or RECOMP_SAVE_DIR */
static BOOL  s_initialized = FALSE;
/* PROJECT OVERRIDE (NHL Hitz 2003): mods. %LOCALAPPDATA%\NHLHitz2003\mods\<name>\ holds files laid
 * out like the disc; while a mod is active (settings.ini [mods] active=<name>, or RECOMP_MOD) a
 * disc file that exists there is opened from the mod instead. Each mod keeps its own save data
 * (rosters live in the save), under <save dir>\mods\<name>. */
static WCHAR s_mod_dir[MAX_PATH];
static WCHAR s_mod_name[64];
/* The recomp's own changes to disc files: the front-end packages with the RECOMP SETTINGS entries.
 * The game builds them itself at start-up (hitz_fe_patch.c) into %LOCALAPPDATA%\NHLHitz2003\patches\,
 * which mirrors the disc like a mod folder. They are built from the active mod's copy of a file when
 * it has one, so the patches layer comes first. RECOMP_NO_PATCHES=1 turns the layer off. */
static WCHAR s_patch_dir[MAX_PATH];
extern int hitz_fe_patch_ensure(const WCHAR *patch_dir, const WCHAR *game_dir, const WCHAR *mod_dir);
extern void hitz_fe_patch_set_subtitle(const char *s);                  /* hitz_fe_patch.c */
extern void hitz_fe_patch_set_subtitle_image(int w, int h);
extern void hitz_fe_patch_set_title(int full, int fire, int logo, int puck);
extern void hitz_fe_patch_set_title_layout(float lx, float ly, float ls, float sx, float sy);
extern void hitz_fe_patch_set_title_tab(int on);   /* the edition's tab under the game's own logo */
extern void hitz_fe_patch_set_case(const char *spec, const char *keep);   /* menu_case, menu_case_keep: the words' case by font */
extern void hitz_fe_patch_set_subtitle_off(int off);   /* subtitle_show=0: nothing under the logo */
extern void hitz_fe_patch_set_portraits(int on);       /* [display] portraits: the portraits' true shape */
#include "../src/hitz_defaults.h"
extern int hitz_mods_unpack(const WCHAR *mods_dir);                      /* hitz_mods.c */
#include "../src/hitz_mods.h"
extern void hitz_movie_init(const wchar_t *mod_dir, unsigned off);   /* hitz_movie.c: a mod's intro movie */
extern int hitz_movie_long(void);   /* ... longer than the game's */
extern void hitz_movie_set_skip(int on);   /* SKIP INTRO MOVIE: no intro movie at all */
/* the parts of the mod in play that the player switched off (hitz_mods.h); fixed for the whole run */
static unsigned s_mod_off;
unsigned hitz_mod_off(void) { return s_mod_off; }
extern int hitz_rings_ensure(const WCHAR *patch_dir, const WCHAR *game_dir, const WCHAR *mod_dir);
extern int hitz_pad_icons_ensure(const WCHAR *patch_dir, const WCHAR *game_dir, const WCHAR *mod_dir);
extern int hitz_jerseys_ensure(const WCHAR *patch_dir, const WCHAR *game_dir, const WCHAR *mod_dir);
extern int hitz_speech_ensure(const WCHAR *patch_dir, const WCHAR *game_dir, const WCHAR *mod_dir);
const WCHAR *hitz_active_mod(void) { return s_mod_name[0] ? s_mod_name : NULL; }
const WCHAR *hitz_mod_dir(void) { return s_mod_dir[0] ? s_mod_dir : NULL; }   /* the active mod's folder */

static void mod_pick(const WCHAR *base);
static void mod_init(void)
{
    WCHAR base[MAX_PATH];
    {   /* a restart from the menu (backend_d3d11.c restart_game): the old run still holds the patch
         * files this one rebuilds or deletes (a mod's jersey bundle stayed in use with no mod); wait
         * for it to be gone */
        char *rp = getenv("RECOMP_RESTART_OF");
        if (rp && *rp) {
            HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)strtoul(rp, NULL, 10));
            if (h) {
                DWORD r = WaitForSingleObject(h, 10000);
                fprintf(stderr, "[MOD] restart: the previous run %s\n", r == WAIT_OBJECT_0 ? "has exited" : "is still running");
                CloseHandle(h);
            }
            SetEnvironmentVariableA("RECOMP_RESTART_OF", NULL);
        }
    }
    if (!hitz_base_w(base, MAX_PATH)) return;
    {   /* packages dropped into mods\ (.hitzmod) are unpacked first, so the active one can be picked */
        WCHAR mods[MAX_PATH];
        swprintf_s(mods, MAX_PATH, L"%s\\NHLHitz2003\\mods", base);
        hitz_mods_unpack(mods);
    }
    {   /* Rinkmastered Options > SKIP INTRO MOVIE: before mod_pick, which prepares a mod's own movie */
        WCHAR ini[MAX_PATH];
        swprintf_s(ini, MAX_PATH, L"%s\\NHLHitz2003\\settings.ini", base);
        hitz_movie_set_skip((int)GetPrivateProfileIntW(L"startup", L"skip_intro_movie", 0, ini));
    }
    mod_pick(base);
    {   /* Rinkmastered Options > PLAYER PORTRAITS (the menus are patched once, here: a change shows at the next launch) */
        WCHAR ini[MAX_PATH];
        swprintf_s(ini, MAX_PATH, L"%s\\NHLHitz2003\\settings.ini", base);
        hitz_fe_patch_set_portraits((int)GetPrivateProfileIntW(L"display", L"portraits", ENH_PORTRAITS, ini));
    }
    hitz_fe_patch_set_case(NULL, NULL);
    if (s_mod_dir[0] && !(s_mod_off & HITZ_PART_MENUS)) {   /* the menus' words in UPPER / lower / Title / Sentence case, by font */
        char spec[256], keep[512];
        hitz_mod_info(s_mod_dir, "menu_case", spec, sizeof spec);
        hitz_mod_info(s_mod_dir, "menu_case_keep", keep, sizeof keep);
        hitz_fe_patch_set_case(spec, keep);
        if (spec[0]) fprintf(stderr, "[MOD] menu_case: %s%s%s%s\n", spec, keep[0] ? " (kept: " : "", keep, keep[0] ? ")" : "");
    }
    if (s_mod_dir[0] && !(s_mod_off & HITZ_PART_TITLE)) {   /* the mod's subtitle under the title screen's logo (hitz_fe_patch.c) */
        char sub[96];
        hitz_mod_info(s_mod_dir, "subtitle", sub, sizeof sub);
        hitz_fe_patch_set_subtitle(sub);
        if (sub[0]) fprintf(stderr, "[MOD] subtitle: %s\n", sub);
        hitz_mod_info(s_mod_dir, "subtitle_show", sub, sizeof sub);
        hitz_fe_patch_set_subtitle_off(sub[0] == '0');
        if (sub[0] == '0') fprintf(stderr, "[MOD] subtitle_show=0: nothing under the logo\n");
        hitz_mod_info(s_mod_dir, "subtitle_image", sub, sizeof sub);
        if (sub[0] && !strstr(sub, "..") && !strchr(sub, ':')) {   /* its size, from the PNG's header */
            WCHAR png[MAX_PATH], rel[96];
            unsigned char hd[24];
            FILE *f;
            MultiByteToWideChar(CP_UTF8, 0, sub, -1, rel, 96);
            swprintf_s(png, MAX_PATH, L"%s\\%s", s_mod_dir, rel);
            if (!_wfopen_s(&f, png, L"rb") && f) {
                if (fread(hd, 1, 24, f) == 24 && !memcmp(hd + 1, "PNG", 3) && !memcmp(hd + 12, "IHDR", 4)) {
                    int w = hd[16] << 24 | hd[17] << 16 | hd[18] << 8 | hd[19], h = hd[20] << 24 | hd[21] << 16 | hd[22] << 8 | hd[23];
                    hitz_fe_patch_set_subtitle_image(w, h);
                    fprintf(stderr, "[MOD] subtitle picture: %s (%dx%d)\n", sub, w, h);
                }
                fclose(f);
            }
        }
    }
    if (s_mod_dir[0] && !(s_mod_off & HITZ_PART_TITLE)) {   /* the title screen: a whole picture, the fire and the logo (hitz_fe_patch.c patch_title) */
        char ti[96], fi[8], lo[8], pu[8];
        hitz_mod_info(s_mod_dir, "title_image", ti, sizeof ti);
        hitz_mod_info(s_mod_dir, "title_fire", fi, sizeof fi);
        hitz_mod_info(s_mod_dir, "title_logo", lo, sizeof lo);
        hitz_mod_info(s_mod_dir, "title_puck", pu, sizeof pu);
        hitz_fe_patch_set_title(ti[0] != 0, fi[0] != '0', lo[0] != '0', pu[0] != '0');
        {   /* a logo picture of the mod's own: no edition tab under it (the line stays) */
            char li[96];
            hitz_mod_info(s_mod_dir, "title_logo_image", li, sizeof li);
            hitz_fe_patch_set_title_tab(li[0] == 0);
        }
        {   /* where the logo (with its fire) and the line go: screen units from the centre, + right / down */
            static const char *const key[5] = { "title_logo_x", "title_logo_y", "title_logo_scale", "subtitle_x", "subtitle_y" };
            float v[5] = { 0.0f, 0.0f, 1.0f, 0.0f, 112.0f };
            char t[32];
            int k;
            for (k = 0; k < 5; k++) { hitz_mod_info(s_mod_dir, key[k], t, sizeof t); if (t[0]) v[k] = (float)atof(t); }
            hitz_fe_patch_set_title_layout(v[0], v[1], v[2], v[3], v[4]);
            if (v[0] != 0.0f || v[1] != 0.0f || v[2] != 1.0f || v[3] != 0.0f || v[4] != 112.0f)
                fprintf(stderr, "[MOD] title layout: logo %+.0f %+.0f x%.2f, line at %.0f %.0f\n", v[0], v[1], v[2], v[3], v[4]);
        }
        if (ti[0] || fi[0] == '0' || lo[0] == '0' || pu[0] == '0')
            fprintf(stderr, "[MOD] title screen: picture %s, fire %s, logo %s, puck %s\n", ti[0] ? ti : "-",
                    fi[0] == '0' ? "off" : "on", lo[0] == '0' ? "off" : "on", pu[0] == '0' ? "off" : "on");
    }
    if (!getenv("RECOMP_NO_PATCHES")) {
        swprintf_s(s_patch_dir, MAX_PATH, L"%s\\NHLHitz2003", base);
        CreateDirectoryW(s_patch_dir, NULL);
        swprintf_s(s_patch_dir, MAX_PATH, L"%s\\NHLHitz2003\\patches", base);
        /* (re)builds patches\FE\packages.cmn when the patch or the menus in use changed; on a failure
         * the file is gone and the original menus are used */
        hitz_fe_patch_ensure(s_patch_dir, s_game_dir, s_mod_dir);
        hitz_rings_ensure(s_patch_dir, s_game_dir, s_mod_dir);   /* on-ice rings for pads 5-8 */
        hitz_pad_icons_ensure(s_patch_dir, s_game_dir, s_mod_dir);   /* choose-teams controller icons 5-8 */
        hitz_jerseys_ensure(s_patch_dir, s_game_dir, s_mod_dir);     /* the mod's uniform backs, digits, letters */
        hitz_speech_ensure(s_patch_dir, s_game_dir, s_mod_dir);      /* the mod's announcer name calls (hitz_speech_patch.c) */
        fprintf(stderr, "[PATCH] recomp patches: %S\n", s_patch_dir);
    }
}

static void mod_pick(const WCHAR *base)
{
    WCHAR ini[MAX_PATH], name[64];
    const char *e = getenv("RECOMP_MOD");
    DWORD fa;
    name[0] = 0;
    if (e) MultiByteToWideChar(CP_UTF8, 0, e, -1, name, 64);
    else {
        swprintf_s(ini, MAX_PATH, L"%s\\NHLHitz2003\\settings.ini", base);
        GetPrivateProfileStringW(L"mods", L"active", L"", name, 64, ini);
    }
    if (!name[0] || wcschr(name, L'\\') || wcschr(name, L'/') || wcsstr(name, L"..")) return;
    swprintf_s(s_mod_dir, MAX_PATH, L"%s\\NHLHitz2003\\mods\\%s", base, name);
    fa = GetFileAttributesW(s_mod_dir);
    if (fa == INVALID_FILE_ATTRIBUTES || !(fa & FILE_ATTRIBUTE_DIRECTORY)) {
        xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH, "mod %S: folder %S not found; playing unmodded", name, s_mod_dir);
        s_mod_dir[0] = 0;
        return;
    }
    wcscpy_s(s_mod_name, 64, name);
    fprintf(stderr, "[MOD] active: %S (%S)\n", s_mod_name, s_mod_dir);
    swprintf_s(ini, MAX_PATH, L"%s\\NHLHitz2003\\settings.ini", base);
    s_mod_off = hitz_mod_off_load(ini, s_mod_name);
    hitz_movie_init(s_mod_dir, s_mod_off);   /* hitz_movie.c: the mod's intro movie */
    if (s_mod_off) fprintf(stderr, "[MOD] switched off by the player:%s%s%s\n", s_mod_off & HITZ_PART_MOVIE ? " intro movie" : "", s_mod_off & HITZ_PART_TITLE ? " title screen" : "",
                           s_mod_off & HITZ_PART_MENUS ? " menu pictures and fonts" : "");
}

/* "Clear progress" (the recomp's settings screen): every save of the active profile -- the folders and
 * files under UDATA\<title>\ and TDATA\<title>\ in the save root in use (the active mod's own when one
 * is active) -- except the title's TitleMeta/TitleImage. Returns how many entries were removed. */
static int clear_tree(const WCHAR *dir, int keep_title_files)
{
    WCHAR pat[MAX_PATH], full[MAX_PATH + 2];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int n = 0;
    swprintf_s(pat, MAX_PATH, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (keep_title_files && !_wcsnicmp(fd.cFileName, L"Title", 5)) continue;
        memset(full, 0, sizeof full);
        swprintf_s(full, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            SHFILEOPSTRUCTW op;
            memset(&op, 0, sizeof op);
            op.wFunc = FO_DELETE;
            op.pFrom = full;                       /* double-NUL terminated (the memset) */
            op.fFlags = FOF_NO_UI;
            if (SHFileOperationW(&op) == 0) n++;
        } else if (DeleteFileW(full)) n++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

int hitz_clear_progress(void)
{
    static const WCHAR *roots[2] = { L"UDATA", L"TDATA" };
    WCHAR top[MAX_PATH], pat[MAX_PATH], sub[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int n = 0;
    if (!s_initialized) return 0;
    for (int k = 0; k < 2; k++) {
        swprintf_s(top, MAX_PATH, L"%s\\%s", s_user_dir, roots[k]);
        swprintf_s(pat, MAX_PATH, L"%s\\*", top);
        h = FindFirstFileW(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {                                       /* one folder per title id */
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
            swprintf_s(sub, MAX_PATH, L"%s\\%s", top, fd.cFileName);
            n += clear_tree(sub, k == 0);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    fprintf(stderr, "[SAVE] progress cleared: %d entr%s removed under %S\n", n, n == 1 ? "y" : "ies", s_user_dir);
    fflush(stderr);
    return n;
}

/* Autosave (native/src/hitz_autosave.c): which numbered slots of a save container are taken. A
 * container is a folder UDATA\<title>\<id>\ whose SaveMeta.xbx (UTF-16) reads Name=<container>; the
 * season / tourney slot screen names its files "<name>.<slot>" (slot 1..3). Bit n-1 set: slot n used;
 * 0x100 set: the container exists. */
int hitz_save_slots_used(const char *container)
{
    WCHAR top[MAX_PATH], pat[MAX_PATH], sub[MAX_PATH], want[64], meta[256];
    WIN32_FIND_DATAW fd, fe;
    HANDLE h, he, hm;
    DWORD got;
    int used = 0;
    if (!s_initialized) return -1;
    swprintf_s(want, 64, L"Name=%S", container);
    swprintf_s(top, MAX_PATH, L"%s\\UDATA", s_user_dir);
    swprintf_s(pat, MAX_PATH, L"%s\\*", top);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {                                           /* one folder per title id */
        WCHAR title[MAX_PATH];
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        swprintf_s(title, MAX_PATH, L"%s\\%s", top, fd.cFileName);
        swprintf_s(pat, MAX_PATH, L"%s\\*", title);
        he = FindFirstFileW(pat, &fe);
        if (he == INVALID_HANDLE_VALUE) continue;
        do {                                       /* one folder per save container */
            if (!(fe.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fe.cFileName[0] == L'.') continue;
            swprintf_s(sub, MAX_PATH, L"%s\\%s\\SaveMeta.xbx", title, fe.cFileName);
            hm = CreateFileW(sub, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (hm == INVALID_HANDLE_VALUE) continue;
            got = 0;
            memset(meta, 0, sizeof meta);
            ReadFile(hm, meta, sizeof meta - sizeof(WCHAR), &got, NULL);
            CloseHandle(hm);
            {
                const WCHAR *m = meta[0] == 0xFEFF ? meta + 1 : meta;
                size_t wl = wcslen(want);
                WIN32_FIND_DATAW ff;
                HANDLE hf;
                if (wcsncmp(m, want, wl) || (m[wl] && m[wl] != L'\r' && m[wl] != L'\n')) continue;
                used |= 0x100;
                swprintf_s(pat, MAX_PATH, L"%s\\%s\\*", title, fe.cFileName);
                hf = FindFirstFileW(pat, &ff);
                if (hf == INVALID_HANDLE_VALUE) continue;
                do {
                    const WCHAR *dot = wcsrchr(ff.cFileName, L'.');
                    if (ff.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                    if (dot && dot[1] >= L'1' && dot[1] <= L'9' && !dot[2]) used |= 1 << (dot[1] - L'1');
                } while (FindNextFileW(hf, &ff));
                FindClose(hf);
            }
        } while (FindNextFileW(he, &fe));
        FindClose(he);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return used;
}

/* Autosave: read a file of a save container (found as above, by its SaveMeta name) straight from disk.
 * Returns the bytes read, -1 when the container or the file is not there. */
int hitz_save_read(const char *container, const char *file, void *buf, int cap)
{
    WCHAR top[MAX_PATH], pat[MAX_PATH], sub[MAX_PATH], want[64], meta[256];
    WIN32_FIND_DATAW fd, fe;
    HANDLE h, he, hm;
    DWORD got;
    int result = -1;
    if (!s_initialized) return -1;
    swprintf_s(want, 64, L"Name=%S", container);
    swprintf_s(top, MAX_PATH, L"%s\\UDATA", s_user_dir);
    swprintf_s(pat, MAX_PATH, L"%s\\*", top);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return -1;
    do {
        WCHAR title[MAX_PATH];
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        swprintf_s(title, MAX_PATH, L"%s\\%s", top, fd.cFileName);
        swprintf_s(pat, MAX_PATH, L"%s\\*", title);
        he = FindFirstFileW(pat, &fe);
        if (he == INVALID_HANDLE_VALUE) continue;
        do {
            const WCHAR *m;
            size_t wl;
            if (!(fe.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fe.cFileName[0] == L'.') continue;
            swprintf_s(sub, MAX_PATH, L"%s\\%s\\SaveMeta.xbx", title, fe.cFileName);
            hm = CreateFileW(sub, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (hm == INVALID_HANDLE_VALUE) continue;
            got = 0;
            memset(meta, 0, sizeof meta);
            ReadFile(hm, meta, sizeof meta - sizeof(WCHAR), &got, NULL);
            CloseHandle(hm);
            m = meta[0] == 0xFEFF ? meta + 1 : meta;
            wl = wcslen(want);
            if (wcsncmp(m, want, wl) || (m[wl] && m[wl] != L'\r' && m[wl] != L'\n')) continue;
            swprintf_s(sub, MAX_PATH, L"%s\\%s\\%S", title, fe.cFileName, file);
            hm = CreateFileW(sub, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (hm == INVALID_HANDLE_VALUE) continue;
            got = 0;
            if (ReadFile(hm, buf, (DWORD)cap, &got, NULL)) result = (int)got;
            CloseHandle(hm);
        } while (result < 0 && FindNextFileW(he, &fe));
        FindClose(he);
    } while (result < 0 && FindNextFileW(h, &fd));
    FindClose(h);
    return result;
}

/* Choose Season (native/src/hitz_autosave.c): the folder of a save container, found by its SaveMeta
 * name as above. 1 when found. */
static int save_container_dir(const char *container, WCHAR out[MAX_PATH])
{
    WCHAR top[MAX_PATH], pat[MAX_PATH], sub[MAX_PATH], want[64], meta[256];
    WIN32_FIND_DATAW fd, fe;
    HANDLE h, he, hm;
    DWORD got;
    int found = 0;
    if (!s_initialized) return 0;
    swprintf_s(want, 64, L"Name=%S", container);
    swprintf_s(top, MAX_PATH, L"%s\\UDATA", s_user_dir);
    swprintf_s(pat, MAX_PATH, L"%s\\*", top);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        WCHAR title[MAX_PATH];
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        swprintf_s(title, MAX_PATH, L"%s\\%s", top, fd.cFileName);
        swprintf_s(pat, MAX_PATH, L"%s\\*", title);
        he = FindFirstFileW(pat, &fe);
        if (he == INVALID_HANDLE_VALUE) continue;
        do {
            const WCHAR *m;
            size_t wl;
            if (!(fe.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fe.cFileName[0] == L'.') continue;
            swprintf_s(sub, MAX_PATH, L"%s\\%s\\SaveMeta.xbx", title, fe.cFileName);
            hm = CreateFileW(sub, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (hm == INVALID_HANDLE_VALUE) continue;
            got = 0;
            memset(meta, 0, sizeof meta);
            ReadFile(hm, meta, sizeof meta - sizeof(WCHAR), &got, NULL);
            CloseHandle(hm);
            m = meta[0] == 0xFEFF ? meta + 1 : meta;
            wl = wcslen(want);
            if (wcsncmp(m, want, wl) || (m[wl] && m[wl] != L'\r' && m[wl] != L'\n')) continue;
            swprintf_s(out, MAX_PATH, L"%s\\%s", title, fe.cFileName);
            found = 1;
        } while (!found && FindNextFileW(he, &fe));
        FindClose(he);
    } while (!found && FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

/* The numbered files of a container ("SEASON A.1" ...): for slot n (1..max) its name (names[n-1],
 * "" when free) and its last write time (unix seconds). Returns how many there are. */
int hitz_save_list(const char *container, int max, char names[][64], long long *mtimes)
{
    WCHAR dir[MAX_PATH], pat[MAX_PATH];
    WIN32_FIND_DATAW ff;
    HANDLE hf;
    int n = 0, i;
    for (i = 0; i < max; i++) { names[i][0] = 0; mtimes[i] = 0; }
    if (!save_container_dir(container, dir)) return 0;
    swprintf_s(pat, MAX_PATH, L"%s\\*", dir);
    hf = FindFirstFileW(pat, &ff);
    if (hf == INVALID_HANDLE_VALUE) return 0;
    do {
        const WCHAR *dot = wcsrchr(ff.cFileName, L'.');
        int slot;
        if (ff.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (!dot || dot[1] < L'1' || dot[1] > L'9' || dot[2]) continue;
        slot = dot[1] - L'1';
        if (slot >= max || names[slot][0]) continue;
        WideCharToMultiByte(CP_ACP, 0, ff.cFileName, -1, names[slot], 64, NULL, NULL);
        mtimes[slot] = (long long)((((unsigned long long)ff.ftLastWriteTime.dwHighDateTime << 32) |
                                    ff.ftLastWriteTime.dwLowDateTime) / 10000000ULL) - 11644473600LL;
        n++;
    } while (FindNextFileW(hf, &ff));
    FindClose(hf);
    return n;
}

/* Delete one file of a container. 1 when it is gone. */
int hitz_save_delete(const char *container, const char *file)
{
    WCHAR dir[MAX_PATH], path[MAX_PATH];
    int ok;
    if (!file[0] || strchr(file, '\\') || strchr(file, '/') || !save_container_dir(container, dir)) return 0;
    swprintf_s(path, MAX_PATH, L"%s\\%S", dir, file);
    ok = DeleteFileW(path) != 0;
    fprintf(stderr, "[SAVE] %s \"%s\" %s\n", container, file, ok ? "deleted" : "NOT deleted");
    fflush(stderr);
    return ok;
}

/* Directory opens need real filesystem handles for enumeration and relative
 * child opens, while raw device opens use the memory-only disk. */
void hitz_disk_directory(unsigned part, WCHAR out[MAX_PATH])
{
    const WCHAR *suffix = part >= 3 && part <= 5 ? L"\\Cache"
                        : part == 2 ? L"\\SystemData" : L"";
    swprintf_s(out, MAX_PATH, L"%s%s", s_save_dir, suffix);
}

/* Raw devices are in-memory objects opened by hitz_virtual_disk.h. */
static BOOL xbox_partition_device_path(const char *path, WCHAR *out, DWORD n)
{
    int digit = xbox_partition_device_digit(path);
    if (!digit) return FALSE;
    swprintf_s(out, n, L"HitzVirtualDisk:%c", (WCHAR)digit);
    return TRUE;
}

void xbox_path_init(const char* game_dir, const char* save_dir)
{
    WCHAR save_base[MAX_PATH];

    /* The fallbacks used to name Burnout 3 specifically, so any other title
     * that passed NULL silently pointed its game dir and its saves at another
     * game's folders. Generic now -- a caller that wants a title-specific
     * location should pass one. */
    if (game_dir) {
        MultiByteToWideChar(CP_UTF8, 0, game_dir, -1, s_game_dir, MAX_PATH);
    } else {
        /* Neutral default: the CWD's "game" subdirectory, which is the
         * layout the game projects use (see templates/new-game). */
        GetCurrentDirectoryW(MAX_PATH, s_game_dir);
    }

    if (save_dir) {
        MultiByteToWideChar(CP_UTF8, 0, save_dir, -1, s_save_dir, MAX_PATH);
    } else {
        if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, save_base))) {
            swprintf_s(s_save_dir, MAX_PATH, L"%s\\xboxrecomp", save_base);
        } else {
            GetCurrentDirectoryW(MAX_PATH, s_save_dir);
            wcscat_s(s_save_dir, MAX_PATH, L"\\SaveData");
        }
    }

    size_t len = wcslen(s_game_dir);
    if (len > 0 && s_game_dir[len - 1] == L'\\')
        s_game_dir[len - 1] = L'\0';

    len = wcslen(s_save_dir);
    if (len > 0 && s_save_dir[len - 1] == L'\\')
        s_save_dir[len - 1] = L'\0';

    /* SHCreateDirectoryExW needs an absolute path, including for developer
     * builds that pass a save directory relative to the working directory. */
    {
        WCHAR full[MAX_PATH];
        if (GetFullPathNameW(s_save_dir, MAX_PATH, full, NULL))
            wcscpy_s(s_save_dir, MAX_PATH, full);
    }

    mod_init();
    if (s_mod_name[0]) {   /* the mod's rosters and saves stay apart from the unmodded game's */
        WCHAR modsave[MAX_PATH];
        swprintf_s(modsave, MAX_PATH, L"%s\\mods\\%s", s_save_dir, s_mod_name);
        wcscpy_s(s_save_dir, MAX_PATH, modsave);
    }

    /* Create the save-side directories. T:/U:/Z: map into subdirectories of
     * save_dir, and a title that opens a file there with a create disposition
     * fails if the parent does not exist -- which reads as "cannot create save
     * file" and sends the title down its init-failure path. Halo asserts
     * exactly that at saved games/game_state_xbox.c:97 and then unwinds,
     * clearing global_d3d_device on the way out, so a missing directory
     * surfaces as a graphics failure.
     *
     * Cheap and idempotent: SHCreateDirectoryExW builds intermediates and is
     * happy if they already exist. */
    {
        static const WCHAR *subs[] = { L"TitleData", L"UserData", L"Cache",
                                       L"SystemData" };
        WCHAR dir[MAX_PATH];
        SHCreateDirectoryExW(NULL, s_save_dir, NULL);
        for (int i = 0; i < (int)(sizeof(subs) / sizeof(subs[0])); i++) {
            swprintf_s(dir, MAX_PATH, L"%s\\%s", s_save_dir, subs[i]);
            SHCreateDirectoryExW(NULL, dir, NULL);
        }
    }

    /* RECOMP_SAVE_DIR: the root for the title's UDATA, TDATA and CACHE,
     * created if missing. Absolute; under Wine a DOS path (Z:\home\...) is safest. */
    {
        const char *ov = getenv("RECOMP_SAVE_DIR");
        /* Room for the longest suffix the rules append (UDATA\<title id>\
         * <save>\<file>); a longer root would only truncate later. */
        int n = (ov && ov[0])
              ? MultiByteToWideChar(CP_UTF8, 0, ov, -1, s_user_dir, MAX_PATH) : 0;
        if (ov && ov[0] && (n == 0 || n > MAX_PATH - 96)) {
            xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH,
                     "RECOMP_SAVE_DIR %s: %s; using the default save dir",
                     ov, n == 0 ? "conversion failed (longer than MAX_PATH?)" : "too long for the paths under it");
            ov = NULL;
        }
        if (ov && ov[0]) {
            for (WCHAR *p = s_user_dir; *p; p++)
                if (*p == L'/') *p = L'\\';
            len = wcslen(s_user_dir);
            if (len > 3 && s_user_dir[len - 1] == L'\\')
                s_user_dir[len - 1] = L'\0';
            SHCreateDirectoryExW(NULL, s_user_dir, NULL);
        } else {
            wcscpy_s(s_user_dir, MAX_PATH, s_save_dir);
        }
        {   /* narrow copies: %S means different things on Windows and Linux */
            char a8[MAX_PATH * 3], b8[MAX_PATH * 3];
            WideCharToMultiByte(CP_UTF8, 0, s_save_dir, -1, a8, sizeof a8, NULL, NULL);
            WideCharToMultiByte(CP_UTF8, 0, s_user_dir, -1, b8, sizeof b8, NULL, NULL);
            fprintf(stderr, "[PATH] save root %s, user root %s (lengths %u / %u, RECOMP_SAVE_DIR %s)\n", a8, b8,
                    (unsigned)wcslen(s_save_dir), (unsigned)wcslen(s_user_dir),
                    getenv("RECOMP_SAVE_DIR") ? getenv("RECOMP_SAVE_DIR") : "unset");
        }

        /* Saves still in the game dir stay there (s_user_in_game). */
        for (int k = 0; k < 2; k++) {
            static const WCHAR *names[2] = { L"UDATA", L"TDATA" };
            WCHAR in_save[MAX_PATH], in_game[MAX_PATH];
            DWORD fa, fg;
            swprintf_s(in_save, MAX_PATH, L"%s\\%s", s_save_dir, names[k]);
            swprintf_s(in_game, MAX_PATH, L"%s\\%s", s_game_dir, names[k]);
            fa = GetFileAttributesW(in_save);
            fg = GetFileAttributesW(in_game);
            s_user_in_game[k] = !(ov && ov[0]) && fa == INVALID_FILE_ATTRIBUTES
                             && fg != INVALID_FILE_ATTRIBUTES
                             && (fg & FILE_ATTRIBUTE_DIRECTORY);
            if (s_user_in_game[k])
                xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH,
                         "%S: saves found here and not in the save dir; kept "
                         "here (move it to %S to use the save dir)",
                         in_game, in_save);
        }
    }

    s_initialized = TRUE;
    xbox_log(XBOX_LOG_INFO, XBOX_LOG_PATH, "Path init: game=%S, save=%S, user data=%S",
             s_game_dir, s_save_dir, s_user_dir);
}

/* The host path the last translation produced.
 *
 * A caller that wants to act on the file a title just opened -- playing an FMV
 * the host can decode itself, say -- has the guest path but not the host one,
 * and re-deriving it would duplicate every rule above. */
/* Thread-local: several threads open files at once, and a plain static let one
 * thread's translation overwrite another's between the translate and the read.
 * That showed up as the FMV trigger firing on roughly two runs in three. */

static void xbox_remember_host_path(const wchar_t *p)
{
    if (p) wcsncpy_s(s_last_host_path_shared, MAX_PATH, p, _TRUNCATE);
}



BOOL xbox_translate_path(const char* xbox_path, xbox_host_char* host_path_buf, DWORD buf_size)
{
    const char*  remainder = NULL;
    const WCHAR* base_dir  = NULL;
    const char*  sub_dir   = NULL;
    int          skip;

    if (!xbox_path || !host_path_buf || buf_size == 0)
        return FALSE;

    if (!s_initialized)
        xbox_path_init(NULL, NULL);

    {
        char linked[512];
        if (resolve_symlink(xbox_path, linked, sizeof(linked)))
            return xbox_translate_path(linked, host_path_buf, buf_size);
    }

    if (xbox_partition_device_path(xbox_path, host_path_buf, buf_size)) {
        fprintf(stderr, "  [PATH] %s -> in-memory partition\n", xbox_path);
        fflush(stderr);
        return TRUE;
    }

    for (int i = 0; i < PATH_RULE_COUNT; i++) {
        skip = rule_match(xbox_path, &s_rules[i]);
        if (skip) {
            remainder = xbox_path + skip;
            base_dir  = s_rules[i].to_save == 2 ? USER_RULE_DIR(&s_rules[i])
                      : s_rules[i].to_save     ? s_save_dir : s_game_dir;
            sub_dir   = s_rules[i].sub_win;
            goto translate;
        }
    }

    xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH, "Unrecognized Xbox path: %s", xbox_path);
    MultiByteToWideChar(CP_ACP, 0, xbox_path, -1, host_path_buf, buf_size);
    return TRUE;

translate:
    if (g_xbox_path_hook)
        g_xbox_path_hook(xbox_path);
    fprintf(stderr, "  [PATH] %s\n", xbox_path);
    fflush(stderr);
    {
        WCHAR remainder_wide[MAX_PATH];
        MultiByteToWideChar(CP_ACP, 0, remainder, -1, remainder_wide, MAX_PATH);

        for (WCHAR* p = remainder_wide; *p; p++) {
            if (*p == L'/') *p = L'\\';
        }

        if (sub_dir) {
            WCHAR sub_wide[MAX_PATH];
            MultiByteToWideChar(CP_ACP, 0, sub_dir, -1, sub_wide, MAX_PATH);
            swprintf_s(host_path_buf, buf_size, L"%s%s\\%s", base_dir, sub_wide, remainder_wide);

            WCHAR dir_path[MAX_PATH];
            swprintf_s(dir_path, MAX_PATH, L"%s%s", base_dir, sub_wide);
            CreateDirectoryW(base_dir, NULL);
            CreateDirectoryW(dir_path, NULL);
        } else {
            swprintf_s(host_path_buf, buf_size, L"%s\\%s", base_dir, remainder_wide);
            if (base_dir == s_game_dir && remainder_wide[0]) {
                if (!_wcsicmp(remainder_wide, L"movies\\FMV.avi") && hitz_movie_long()) {
                    /* the game's movie runs hidden under the mod's as the screen's clock: its longest one (6 min), so
                       the title does not come up first; skipped when the mod's ends */
                    wcscpy_s(remainder_wide, MAX_PATH, L"Movies\\Mocap.avi");
                    swprintf_s(host_path_buf, buf_size, L"%s\\%s", base_dir, remainder_wide);
                    fprintf(stderr, "[MOVIE] the game's intro movie runs as Mocap.avi under the mod's\n");
                }
                const WCHAR *layer[2] = { s_patch_dir, s_mod_dir };     /* the recomp's patches (built from the mod's files), then the mod */
                for (int k = 0; k < 2; k++) {
                    WCHAR modded[MAX_PATH];
                    DWORD fa;
                    if (!layer[k][0]) continue;
                    if (k && (s_mod_off & HITZ_PART_MENUS) && !_wcsicmp(remainder_wide, L"FE\\fonts.cmn")) continue;
                    swprintf_s(modded, MAX_PATH, L"%s\\%s", layer[k], remainder_wide);
#ifdef HITZ_LINUX
                    hl_fix_case_w(modded, MAX_PATH);
#endif
                    fa = GetFileAttributesW(modded);
                    if (fa != INVALID_FILE_ATTRIBUTES && !(fa & FILE_ATTRIBUTE_DIRECTORY)) {
                        fprintf(stderr, "[%s] %s -> %S\n", k ? "MOD" : "PATCH", xbox_path, modded);
                        wcscpy_s(host_path_buf, buf_size, modded);
                        break;
                    }
                }
            }
        }

        /* An empty remainder means the title opened the device itself, so
         * the join above leaves a trailing separator -- which CreateFileW
         * rejects even with FILE_FLAG_BACKUP_SEMANTICS, turning an existing
         * directory into STATUS_OBJECT_PATH_NOT_FOUND. */
        {
            size_t n = wcslen(host_path_buf);
            while (n > 1 && (host_path_buf[n - 1] == L'\\'
                             || host_path_buf[n - 1] == L'/'))
                host_path_buf[--n] = L'\0';
        }

#ifdef HITZ_LINUX
        hl_fix_case_w(host_path_buf, buf_size);   /* d:\fe\players.db -> game_files/FE/players.db */
#endif
        XBOX_TRACE(XBOX_LOG_PATH, "%s -> %S", xbox_path, host_path_buf);
        xbox_remember_host_path(host_path_buf);
        return TRUE;
    }
}

/* ======================================================================== */
#else /* !_WIN32  -- POSIX / Linux */
/* ======================================================================== */

#include <unistd.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <errno.h>
#include <fcntl.h>
#if defined(__linux__)
#define HITZ_WRAP_FILESYSTEM
#include "../src/filesystem_linux.h"
#endif

static char s_game_dir[MAX_PATH];
static char s_save_dir[MAX_PATH];
static char s_user_dir[MAX_PATH];   /* UDATA/TDATA/TitleCache root: s_save_dir or RECOMP_SAVE_DIR */
static BOOL s_initialized = FALSE;

/* Strip a single trailing '/' (but never the root '/'). */
static void strip_trailing_slash(char* s)
{
    size_t len = strlen(s);
    if (len > 1 && s[len - 1] == '/')
        s[len - 1] = '\0';
}

/* Recursively create a directory and all missing parents. */
static void mkdir_p(const char* path)
{
    char tmp[MAX_PATH];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(tmp))
        return;
    memcpy(tmp, path, len + 1);

    for (char* p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
                xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH, "mkdir %s: %s", tmp, strerror(errno));
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
        xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH, "mkdir %s: %s", tmp, strerror(errno));
}

void xbox_path_init(const char* game_dir, const char* save_dir)
{
    if (game_dir) {
        snprintf(s_game_dir, sizeof(s_game_dir), "%s", game_dir);
    } else {
        /* Neutral default: CWD/"game", the layout game projects use. */
        char cwd[MAX_PATH];
        if (!getcwd(cwd, sizeof(cwd)))
            snprintf(cwd, sizeof(cwd), ".");
        snprintf(s_game_dir, sizeof(s_game_dir), "%s/game", cwd);
    }

    if (save_dir) {
        snprintf(s_save_dir, sizeof(s_save_dir), "%s", save_dir);
    } else {
        /* XDG base-directory spec: $XDG_DATA_HOME or ~/.local/share */
        const char* xdg = getenv("XDG_DATA_HOME");
        if (xdg && xdg[0]) {
            snprintf(s_save_dir, sizeof(s_save_dir), "%s/xboxrecomp", xdg);
        } else {
            const char* home = getenv("HOME");
            snprintf(s_save_dir, sizeof(s_save_dir), "%s/.local/share/xboxrecomp",
                     (home && home[0]) ? home : ".");
        }
    }

    strip_trailing_slash(s_game_dir);
    strip_trailing_slash(s_save_dir);
#if defined(__linux__)
    hitz_linux_set_save_root(s_save_dir);
#endif

    /* The save-side directories and the partition device images, as the
     * Win32 backend makes them. Without Partition0.img a title's
     * utility-drive mount fails to read the partition table, and a title
     * that treats that as fatal quick-reboots. */
    {
        static const char *subs[] = { "TitleData", "UserData", "Cache",
                                      "SystemData" };
        char path[MAX_PATH];
        unsigned char sector[512];
        int fd;

        mkdir_p(s_save_dir);
        for (int i = 0; i < (int)(sizeof(subs) / sizeof(subs[0])); i++) {
            snprintf(path, sizeof(path), "%s/%s", s_save_dir, subs[i]);
            mkdir_p(path);
        }

        snprintf(path, sizeof(path), "%s/Partition0.img", s_save_dir);
        fd = open(path, O_WRONLY | O_CREAT, 0644);
        if (fd >= 0) {
            xbox_build_partition_table(sector);
            if (pwrite(fd, sector, sizeof(sector), XBOX_PART_TABLE_OFFSET)
                    != (ssize_t)sizeof(sector))
                xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH,
                         "%s: partition table write failed: %s",
                         path, strerror(errno));
            close(fd);
        } else {
            xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH, "%s: %s",
                     path, strerror(errno));
        }

        /* The other partition devices, sized to the table. ftruncate leaves
         * a hole on the filesystems this runs on, so the 750 MB cache
         * partitions cost nothing until something writes to them. An image
         * that is already there keeps its contents; only the size is set. */
        for (int part = 1; part <= 5; part++) {
            snprintf(path, sizeof(path), "%s/Partition%d.img", s_save_dir, part);
            fd = open(path, O_WRONLY | O_CREAT, 0644);
            if (fd < 0)
                continue;
            if (ftruncate(fd, (off_t)(s_part_sectors[part] * 512ull)) != 0)
                xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH, "%s: ftruncate: %s",
                         path, strerror(errno));
            close(fd);
        }
    }

    /* RECOMP_SAVE_DIR: the root for the title's UDATA, TDATA and CACHE,
     * created if missing, so a scripted run can start from an empty save. */
    {
        const char* ov = getenv("RECOMP_SAVE_DIR");
        if (ov && ov[0]) {
            snprintf(s_user_dir, sizeof(s_user_dir), "%s", ov);
            strip_trailing_slash(s_user_dir);
            mkdir_p(s_user_dir);
        } else {
            snprintf(s_user_dir, sizeof(s_user_dir), "%s", s_save_dir);
        }

        /* Saves still in the game dir stay there (s_user_in_game). */
        for (int k = 0; k < 2; k++) {
            static const char *names[2] = { "UDATA", "TDATA" };
            char in_save[MAX_PATH], in_game[MAX_PATH];
            struct stat sa, sg;
            snprintf(in_save, sizeof(in_save), "%s/%s", s_save_dir, names[k]);
            snprintf(in_game, sizeof(in_game), "%s/%s", s_game_dir, names[k]);
            s_user_in_game[k] = !(ov && ov[0]) && stat(in_save, &sa) != 0
                             && stat(in_game, &sg) == 0 && S_ISDIR(sg.st_mode);
            if (s_user_in_game[k])
                xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH,
                         "%s: saves found here and not in the save dir; kept "
                         "here (move it to %s to use the save dir)",
                         in_game, in_save);
        }
    }

    s_initialized = TRUE;
    xbox_log(XBOX_LOG_INFO, XBOX_LOG_PATH, "Path init: game=%s, save=%s, user data=%s",
             s_game_dir, s_save_dir, s_user_dir);
}

BOOL xbox_translate_path(const char* xbox_path, xbox_host_char* host_path_buf, DWORD buf_size)
{
    const char* remainder = NULL;
    const char* base_dir  = NULL;
    const char* sub_dir   = NULL;
    int         skip;

    if (!xbox_path || !host_path_buf || buf_size == 0)
        return FALSE;

    if (!s_initialized)
        xbox_path_init(NULL, NULL);

    {
        char linked[512];
        if (resolve_symlink(xbox_path, linked, sizeof(linked)))
            return xbox_translate_path(linked, host_path_buf, buf_size);
    }

    {
        int digit = xbox_partition_device_digit(xbox_path);
        if (digit) {
            snprintf(host_path_buf, buf_size, "%s/Partition%c.img",
                     s_save_dir, digit);
            fprintf(stderr, "  [PATH] %s -> in-memory partition\n", xbox_path);
            fflush(stderr);
            return TRUE;
        }
    }

    for (int i = 0; i < PATH_RULE_COUNT; i++) {
        skip = rule_match(xbox_path, &s_rules[i]);
        if (skip) {
            remainder = xbox_path + skip;
            base_dir  = s_rules[i].to_save == 2 ? USER_RULE_DIR(&s_rules[i])
                      : s_rules[i].to_save     ? s_save_dir : s_game_dir;
            sub_dir   = s_rules[i].sub_posix;
            goto translate;
        }
    }

    /* Unrecognized path: pass through, just normalize separators. */
    xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH, "Unrecognized Xbox path: %s", xbox_path);
    snprintf(host_path_buf, buf_size, "%s", xbox_path);
    for (char* p = host_path_buf; *p; p++)
        if (*p == '\\') *p = '/';
    return TRUE;

translate:
    {
        char remainder_posix[MAX_PATH];
        snprintf(remainder_posix, sizeof(remainder_posix), "%s", remainder);

        /* Xbox paths use backslashes -> POSIX slashes. */
        for (char* p = remainder_posix; *p; p++)
            if (*p == '\\') *p = '/';

        if (sub_dir) {
            snprintf(host_path_buf, buf_size, "%s%s/%s",
                     base_dir, sub_dir, remainder_posix);

            /* Ensure the save directory tree exists. */
            char dir_path[MAX_PATH];
            snprintf(dir_path, sizeof(dir_path), "%s%s", base_dir, sub_dir);
            mkdir_p(dir_path);
        } else {
            snprintf(host_path_buf, buf_size, "%s/%s", base_dir, remainder_posix);
        }

        {
            size_t n = strlen(host_path_buf);
            while (n > 1 && host_path_buf[n - 1] == '/')
                host_path_buf[--n] = '\0';
        }

        XBOX_TRACE(XBOX_LOG_PATH, "%s -> %s", xbox_path, host_path_buf);
        /* As the Win32 backend does: the bridge reads back the host path
         * the call it just made translated (the missing-file report, the
         * FMV hook). Bytes widen one to one; the readers narrow them the
         * same way, so ASCII host paths survive and others are out of
         * scope on both backends. */
        {
            size_t k;
            for (k = 0; k + 1 < MAX_PATH && host_path_buf[k]; k++)
                s_last_host_path_shared[k] = (wchar_t)(unsigned char)host_path_buf[k];
            s_last_host_path_shared[k] = 0;
        }
        return TRUE;
    }
}

#endif /* _WIN32 */
