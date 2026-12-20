/* Autosave (docs/SAVES.md): the game's own save jobs, run with no screen.
 *
 * A save job is the object the save screens keep (ctor 0x125590, vtable 0x2C8F30): built once here in
 * guest heap memory, then for each save `job->vtable[3]` = 0x124E20(type, name, previous name) starts
 * the write and the job's update 0x123FC0(dt) drives it to the end, once a frame, on the game thread
 * (guest registers are thread-local). Types: 0 settings (SETTINGS\hitz20-03.db), 1 season / playoffs
 * (SEASONS\<name>), 2 tourney (TOURNEYS\<name>), 3 franchise (FRANCHISES\FRANCHISE.db).
 *
 * When (hooks in recomp_manual.c): the settings when trivia ends after a match (instead of the game's
 * "save your settings?" prompt) and on leaving Options; the season / tourney when its central screen
 * comes back after a match and when it is left for the main menu. A season or tourney with no slot yet
 * (a new one) gets the first free slot, named as the slot screen would ("SEASON B.2").
 *
 * The renderer shows a disk icon while hitz_autosave_active() (backend_d3d11.c). */
#include <stdio.h>
#include "hitz_home.h"   /* the data folder: %LOCALAPPDATA% or a portable install */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <time.h>
#if defined(_WIN32) || defined(HITZ_LINUX)   /* HITZ_LINUX: windows.h is the compat stand-in */
#include <windows.h>
#define HITZ_TLS __declspec(thread)

extern HITZ_TLS uint32_t g_eax, g_ebx, g_ecx, g_edx, g_esi, g_edi, g_ebp, g_esp;
extern ptrdiff_t g_xbox_mem_offset;
extern uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);
extern int hitz_save_slots_used(const char *container);   /* kernel_path.c */
extern int hitz_save_read(const char *container, const char *file, void *buf, int cap);   /* kernel_path.c */
extern uint32_t hitz_fehash(const char *s);                 /* hitz_fe_patch.c */

extern void sub_00125590(void);   /* job ctor */
extern void sub_00124720(void);   /* job setup(type): what Save Options' ctor runs */
extern void sub_00124E20(void);   /* save(type, name, previous name) */
extern void sub_00123FC0(void);   /* job update(float dt) */
extern void sub_00176A40(void);   /* FE manager: post a message to the packages */
extern void sub_00193260(void);   /* serialize franchise team (team index, slot) */
extern void sub_00193150(void);   /* checksum (data, size) */

#define G32(a) (*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))
#define G8(a)  (*(volatile uint8_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))
#define GSTR(a) ((char *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))

#define JOB_SIZE      0x70000u          /* 0x5E5B4 job + its I/O object (to ~0x5E900); names at the end */
#define JOB_NAME      0x6F000u          /* the save's file name (guest string) */
#define JOB_OP        0x5E5ACu          /* the operation in flight; 0 once it has finished */
#define JOB_STATE     0x4u              /* result code: 4 saved; 5 / 0xB / 0xC / 0x11 failed */
#define JOB_STATUS    0xCu              /* 2 = the save refused to start */
#define VA_SLOT_NAME  0x0044DA50u       /* the current season / tourney file ("SEASON A.1"), "" = none */
#define VA_SLOT_MODE  0x0044D8C0u       /* slot screen mode: 1 save season, 3 save playoff, 5 save tourney */
#define VA_GAME       0x004911D4u       /* game object: +0x1C = mode (1 franchise, 2 season, 4 tourney) */
#define VA_IO_BUSY    0x002F5B58u       /* a flag the save code clears while it writes */
#define VA_FE_MGR     0x0044D898u

typedef struct { int type; char name[40]; int fresh; } Item;
static Item s_q[6];
static int s_qn;
static uint32_t s_job;                  /* guest VA of the job, 0 until the first save */
static int s_busy, s_frames;
static DWORD s_t0, s_last;
static uint8_t s_io_flag;
static volatile LONG s_active_until;    /* tick: the icon shows while saving (and a little after) */
static volatile LONG s_active;
static volatile LONG s_until_set;     /* s_active_until holds a time (it is 0 before the first save) */
static volatile LONG s_pump_tick;     /* the last time the pump ran (hitz_autosave_active) */
static DWORD s_progress_due;            /* tick: decide the season / tourney save then (see below) */
static const char *s_progress_why;

#define REGS_SAVE uint32_t r_eax = g_eax, r_ebx = g_ebx, r_ecx = g_ecx, r_edx = g_edx, r_esi = g_esi, \
    r_edi = g_edi, r_ebp = g_ebp, r_esp = g_esp; g_esp -= 0x100
#define REGS_RESTORE g_eax = r_eax; g_ebx = r_ebx; g_ecx = r_ecx; g_edx = r_edx; g_esi = r_esi; \
    g_edi = r_edi; g_ebp = r_ebp; g_esp = r_esp

static void push(uint32_t v) { g_esp -= 4; G32(g_esp) = v; }

/* The icon (renderer thread). Before the first save there is no "until": compared with 0, the clock read as
 * negative on a PC up more than 24.8 days since its last restart (Windows' fast startup does not restart the
 * clock), and the icon showed from the start. A save the pump has not driven for 20 s is not running (the pump
 * gives one up after 15 s): the icon goes, said once in the log, rather than staying up until the game quits. */
int hitz_autosave_active(void)
{
    DWORD now = GetTickCount();
    if (s_active) {
        static LONG said;
        if (now - (DWORD)s_pump_tick < 20000) return 1;
        if (!InterlockedExchange(&said, 1))
            fprintf(stderr, "[AUTOSAVE] the save icon was on with no save running (queued %d, busy %d): off\n", s_qn, s_busy);
        return 0;
    }
    return s_until_set && (LONG)(now - (DWORD)s_active_until) < 0;
}

static const char *type_name(int t)
{
    static const char *n[4] = { "settings", "season", "tourney", "franchise" };
    return t >= 0 && t < 4 ? n[t] : "?";
}

/* queue one save; a second request for the same thing while it waits is the same save */
static void queue(int type, const char *name, int fresh)
{
    int i;
    for (i = 0; i < s_qn; i++)
        if (s_q[i].type == type && !strcmp(s_q[i].name, name)) return;
    if (s_qn == (int)(sizeof s_q / sizeof s_q[0])) return;
    s_q[s_qn].type = type;
    strncpy(s_q[s_qn].name, name, sizeof s_q[s_qn].name - 1);
    s_q[s_qn].name[sizeof s_q[s_qn].name - 1] = 0;
    s_q[s_qn].fresh = fresh;
    s_qn++;
    InterlockedExchange(&s_pump_tick, (LONG)GetTickCount());   /* the 20 s start from the request */
    InterlockedExchange(&s_active, 1);
}

void hitz_autosave_settings(void) { queue(0, "hitz20-03.db", 0); }

static int game_mode(void)
{
    uint32_t g = G32(VA_GAME);
    return g ? (int)G32(g + 0x1C) : -1;
}

static void fe_post(const char *msg);
static char s_central[40];             /* the central screen up now ("" when none) */
static int s_slot_asked;               /* the slot screen was offered (once until the main menu) */
static int s_fr_active;                /* a franchise hub has been up since the main menu */

/* All three slots taken: the game's own slot screen, opened the way the central screen's SAVE entry
 * did (its package links "LAUNCH SAVE ..." to loadseason.fng; the central screen's constructor has
 * set the slot mode to save). The player picks a slot to overwrite (and names it); the slot screen
 * writes 0x44DA50, and every autosave after that goes there. Offered once per visit. */
static void offer_slot_screen(void)
{
    const char *launch = !_stricmp(s_central, "playoffcentral.fng") ? "LAUNCH SAVE PLAYOFFS"
                       : !_stricmp(s_central, "stanleycupcentral.fng") || !_stricmp(s_central, "midwaycupcentral.fng") ? "LAUNCH SAVE"
                       : s_central[0] ? "LAUNCH SAVE SEASON" : NULL;
    if (!launch || s_slot_asked) return;
    s_slot_asked = 1;
    fe_post(launch);
    fprintf(stderr, "[AUTOSAVE] every slot taken: the slot screen (%s on %s)\n", launch, s_central);
}

/* Is the season / tourney still in memory? The save (0x124E20) serializes it into the job's buffer
 * (0x193590 season or playoffs, 0x1938C0 tourney) only when it is; otherwise those return at once and
 * the job writes its buffer anyway, with the checksum dword left at 0xFFFFFFFF, a file LOAD SEASON
 * refuses. That happened when the main menu came back (the season is gone by then). The serializers'
 * own tests: season 0x4B4FB8, or the bracket 0x4B4F64 when its kind 0x4B4F68 is 1 (playoffs); a
 * tourney is the bracket with kind 0. */
#define VA_SEASON     0x004B4FB8u
#define VA_BRACKET    0x004B4F64u
#define VA_BRACKET_K  0x004B4F68u
static int progress_live(int type)
{
    if (type == 1) return G32(VA_SEASON) || (G32(VA_BRACKET_K) == 1 && G32(VA_BRACKET));
    if (type == 2) return !G32(VA_BRACKET_K) && G32(VA_BRACKET);
    return 1;
}

/* the season / tourney being played, if any: its save type, and its file (assigned now if new) */
void hitz_autosave_progress(const char *why)
{
    int mode = game_mode(), slot = (int)G32(VA_SLOT_MODE), type, used, k, fresh = 0;
    char *cur = GSTR(VA_SLOT_NAME);
    const char *prefix, *container;
    if (mode == 1 && (s_fr_active || !s_central[0])) {   /* franchise: one file; only once a franchise hub has been up */
        if (s_fr_active) queue(3, "FRANCHISE.db", 0);
        return;
    }
    /* playoffs started from the season menu are not game mode 2 (user, 2026-12-19: never saved): playoff
     * central's save mode 3 is enough, in any mode but franchise and tourney */
    if ((mode == 2 && slot == 1) || (slot == 3 && mode != 4)) { type = 1; container = "SEASONS"; prefix = slot == 3 ? "PLAYOFF" : "SEASON"; }
    else if (mode == 4 && slot == 5) { type = 2; container = "TOURNEYS"; prefix = "TOURNEY"; }
    else {
        if (s_central[0]) fprintf(stderr, "[AUTOSAVE] %s: nothing to save on %s (game mode %d, slot mode %d)\n", why, s_central, mode, slot);
        return;
    }
    if (!progress_live(type)) {
        fprintf(stderr, "[AUTOSAVE] %s: no %s in memory, nothing to save\n", why, type_name(type));
        return;
    }
    if (cur[0] && !strchr(cur, '.')) { /* the slot screen leaves "SEASON A" after a load: its file is "SEASON A.<n>" */
        static uint8_t probe[16];
        char full[48];
        for (k = 1; k <= 3; k++) {
            snprintf(full, sizeof full, "%s.%d", cur, k);
            if (hitz_save_read(container, full, probe, (int)sizeof probe) >= 0) break;
        }
        if (k > 3) snprintf(full, sizeof full, "%s.%d", cur, cur[strlen(cur) - 1] - 'A' + 1);
        fprintf(stderr, "[AUTOSAVE] %s: current file \"%s\" is \"%s\"\n", why, cur, full);
        strcpy(cur, full);
    }
    if (!cur[0]) {                     /* a new season / tourney: the first free slot, as the slot screen names it */
        used = hitz_save_slots_used(container);
        for (k = 0; k < 3 && used >= 0 && (used & (1 << k)); k++) ;
        if (used < 0 || k == 3) {
            fprintf(stderr, "[AUTOSAVE] %s: no free %s slot\n", why, type_name(type));
            offer_slot_screen();
            return;
        }
        sprintf(cur, "%s %c.%d", prefix, 'A' + k, k + 1);
        fresh = 1;
        fprintf(stderr, "[AUTOSAVE] %s: new %s, slot %d: \"%s\"\n", why, type_name(type), k + 1, cur);
    }
    queue(type, cur, fresh);
}

/* the save itself: 0x124E20(type, name, previous name: overwrite that file, or 0: a new one) */
static int write_start(int type, const char *name, int fresh)
{
    REGS_SAVE;
    strcpy(GSTR(s_job + JOB_NAME), name);
    G32(s_job + JOB_STATUS) = 0;
    g_ecx = s_job;
    push(fresh ? 0 : s_job + JOB_NAME);
    push(s_job + JOB_NAME);                       /* type 3 ignores it: always FRANCHISE.db */
    push((uint32_t)type);
    push(0x00124E20u);
    sub_00124E20();
    REGS_RESTORE;
    if (G32(s_job + JOB_STATUS) == 2) {
        fprintf(stderr, "[AUTOSAVE] %s \"%s\" refused (state %X)\n", type_name(type), name, G32(s_job + JOB_STATE));
        return 0;
    }
    return 1;
}

/* Franchise. FRANCHISE.db holds up to five franchise teams: a checksum dword (the sum of the rest), then
 * five 0xE04-byte slots (empty: first dword 0); on disk after a 0x18-byte header (size, signature). The
 * game's loader (0x1948F0, what LOAD FRANCHISE ran) empties the in-memory franchise list ([[db]+0x28]:
 * first team +0x1C, count +0x20) and adds the non-empty slots in order. With autosave the file is loaded
 * by itself once, at the first main menu (hitz_franchise_boot_load), so the list in memory is the whole
 * truth from then on: a save serializes every team in it (0x193260(team, slot)) into slots 1..n,
 * checksums it (0x193150) and writes the file. Choose Franchise holds at most 5 teams (the file's slots;
 * the game's own limit is 16), and removing one there saves again (the count drops). */
#define FR_BUF   0x59E90u
#define FR_SIZE  0x4618u
#define FR_SLOT  0xE04u
#define FR_MAX   5
#define VA_GAMEDB 0x004B4F9Cu
extern void sub_001948F0(void);   /* the franchise loader: list emptied, slots added */
static int s_fr_synced;          /* the file has been loaded into the game (or there was none) */
static int s_fr_count = -1;      /* franchise teams in memory, as last seen */

static uint32_t fr_list(void)
{
    uint32_t db = G32(VA_GAMEDB);
    return db ? G32(db + 0x28) : 0;
}

void hitz_franchise_boot_load(void)
{
    static int done;
    static uint8_t file[0x4618 + 0x18 + 64];
    uint32_t list = fr_list(), db = G32(VA_GAMEDB), buf, sum = 0, i;
    int n;
    if (done || !list) return;
    done = 1;
    n = hitz_save_read("FRANCHISES", "FRANCHISE.db", file, (int)sizeof file);
    if (n < 0) { s_fr_synced = 1; s_fr_count = (int)G32(list + 0x20); fprintf(stderr, "[AUTOSAVE] franchise: no FRANCHISE.db yet%c", 10); return; }
    if (n != (int)(FR_SIZE + 0x18)) { fprintf(stderr, "[AUTOSAVE] franchise: FRANCHISE.db is %d bytes, not loaded (franchise saves off)%c", n, 10); return; }
    for (i = 1; i < FR_SIZE / 4; i++) sum += ((uint32_t *)(file + 0x18))[i];
    if (sum != ((uint32_t *)(file + 0x18))[0]) { fprintf(stderr, "[AUTOSAVE] franchise: FRANCHISE.db damaged (checksum), not loaded (franchise saves off)%c", 10); return; }
    {
        REGS_SAVE;
        buf = xbox_HeapAlloc(FR_SIZE, 16);
        if (buf) {
            memcpy(GSTR(buf), file + 0x18, FR_SIZE);
            g_ecx = db; push(buf); push(0x001948F0u); sub_001948F0();
            s_fr_synced = (g_eax & 0xFF) != 0;
        }
        REGS_RESTORE;
    }
    s_fr_count = (int)G32(list + 0x20);
    fprintf(stderr, "[AUTOSAVE] franchise: FRANCHISE.db %s, %d team%s%c", s_fr_synced ? "loaded" : "NOT loaded (franchise saves off)",
            s_fr_count, s_fr_count == 1 ? "" : "s", 10);
}

/* the franchise list in memory, serialized into the job's buffer */
static int franchise_compose(void)
{
    uint32_t buf = s_job + FR_BUF, db = G32(VA_GAMEDB), list = fr_list(), first, count, k;
    if (!s_fr_synced) { fprintf(stderr, "[AUTOSAVE] franchise: the file was never loaded, not saved over%c", 10); return 0; }
    if (!list) return 0;
    first = G32(list + 0x1C);
    count = G32(list + 0x20);
    if (count > FR_MAX) { fprintf(stderr, "[AUTOSAVE] franchise: %u teams, the first %d saved%c", count, FR_MAX, 10); count = FR_MAX; }
    memset(GSTR(buf), 0, FR_SIZE);
    {
        REGS_SAVE;
        for (k = 0; k < count; k++) { g_ecx = db; push(buf + 4 + k * FR_SLOT); push(first + k); push(0x00193260u); sub_00193260(); }
        g_ecx = db; push(FR_SIZE); push(buf); push(0x00193150u); sub_00193150();
        G32(buf) = g_eax;
        REGS_RESTORE;
    }
    s_fr_count = (int)G32(list + 0x20);
    fprintf(stderr, "[AUTOSAVE] franchise: %u team%s (first %u)%c", count, count == 1 ? "" : "s", first, 10);
    return 1;
}

/* once a frame: a team removed on Choose Franchise (the count dropped) is saved at once */
static void franchise_watch(void)
{
    uint32_t list;
    int n;
    if (!s_fr_synced || !(list = fr_list())) return;
    n = (int)G32(list + 0x20);
    if (s_fr_count >= 0 && n < s_fr_count) { fprintf(stderr, "[AUTOSAVE] franchise: a team removed (%d -> %d)%c", s_fr_count, n, 10); queue(3, "FRANCHISE.db", 0); }
    s_fr_count = n;
}

/* Choose Franchise (ctor 0xD66C0 / remove at 0xD6B93 decide "full" at 16 teams): with 5 it is full
 * too, as the game shows it at 16: NEW FRANCHISE unselectable, the cursor on the first team. */
int hitz_franchise_full(void)
{
    uint32_t list = fr_list();
    return list && (int)G32(list + 0x20) >= FR_MAX;
}

/* start the first queued save; 0 when it could not start */
static int start(const Item *it)
{
    if (!s_job) {
        REGS_SAVE;
        s_job = xbox_HeapAlloc(JOB_SIZE, 4096);
        if (!s_job) { REGS_RESTORE; fprintf(stderr, "[AUTOSAVE] no guest memory for the save job\n"); return 0; }
        memset(GSTR(s_job), 0, JOB_SIZE);
        g_ecx = s_job; push(0x00125590u); sub_00125590();
        REGS_RESTORE;
    }
    s_io_flag = G8(VA_IO_BUSY);
    {                                  /* setup: the container listing (what the save screens' ctors run) */
        REGS_SAVE;
        uint32_t e0 = G32(s_job + 0x5E8E0u);
        g_ecx = s_job; push((uint32_t)it->type); push(0x00124720u); sub_00124720();
        REGS_RESTORE;
        if (getenv("RECOMP_AUTOSAVE_TEST"))
            fprintf(stderr, "[AUTOSAVE] setup(%d): io error %X -> %X, op %X%c", it->type, e0, G32(s_job + 0x5E8E0u), G32(s_job + JOB_OP), 10);
    }
    if (it->type == 3) {               /* the list in memory; a new file when the container has none */
        static uint8_t probe[16];
        int exists = hitz_save_read("FRANCHISES", "FRANCHISE.db", probe, (int)sizeof probe) >= 0;
        if (!franchise_compose() || !write_start(3, "FRANCHISE.db", !exists)) {
            fprintf(stderr, "[AUTOSAVE] franchise not saved%c", 10);
            G8(VA_IO_BUSY) = s_io_flag;
            return 0;
        }
        return 1;
    }
    if (!progress_live(it->type)) {     /* gone while queued: writing now would store an unloadable file */
        fprintf(stderr, "[AUTOSAVE] %s \"%s\" not saved: no longer in memory%c", type_name(it->type), it->name, 10);
        G8(VA_IO_BUSY) = s_io_flag;
        return 0;
    }
    if (!write_start(it->type, it->name, it->fresh)) { G8(VA_IO_BUSY) = s_io_flag; return 0; }
    return 1;
}

static void pop(void)
{
    memmove(s_q, s_q + 1, (size_t)(--s_qn) * sizeof s_q[0]);
}

/* once a frame on the game thread (the XInputGetState wrapper, recomp_manual.c) */
void hitz_autosave_progress(const char *why);
static void cs_pump(void);
void hitz_autosave_pump(void)
{
    DWORD now;
    InterlockedExchange(&s_pump_tick, (LONG)GetTickCount());
    if (s_progress_due && (int)(GetTickCount() - s_progress_due) >= 0) {
        s_progress_due = 0;
        hitz_autosave_progress(s_progress_why);
    }
    franchise_watch();
    cs_pump();
    if (!s_qn && !s_busy) return;
    now = GetTickCount();
    if (!s_busy) {
        if (!start(&s_q[0])) { pop(); if (!s_qn) InterlockedExchange(&s_active, 0); return; }
        s_busy = 1; s_frames = 0; s_t0 = now; s_last = 0;
        InterlockedExchange(&s_active_until, (LONG)(now + 1200));   /* the icon shows for at least this long */
        InterlockedExchange(&s_until_set, 1);
        return;
    }
    if (now - s_last < 15) return;
    s_last = now;
    {
        float dt = 1.0f / 60.0f;
        uint32_t bits;
        REGS_SAVE;
        memcpy(&bits, &dt, 4);
        g_ecx = s_job; push(bits); push(0x00123FC0u); sub_00123FC0();
        REGS_RESTORE;
    }
    s_frames++;
    if (G32(s_job + JOB_OP) && now - s_t0 < 15000) return;
    fprintf(stderr, "[AUTOSAVE] %s \"%s\" %s (state %X, %d frames, %u ms)\n", type_name(s_q[0].type), s_q[0].name,
            G32(s_job + JOB_OP) ? "TIMED OUT" : G32(s_job + JOB_STATE) == 4 ? "saved" : "FAILED",
            G32(s_job + JOB_STATE), s_frames, (unsigned)(now - s_t0));
    fflush(stderr);
    G8(VA_IO_BUSY) = s_io_flag;
    s_busy = 0;
    pop();
    if (!s_qn) InterlockedExchange(&s_active, 0);
}

/* ---------------------------------------------------------------- triggers */

/* post a message to the front-end packages, as the screens' code does (0x176A40 on the FE manager) */
static void fe_post_to(const char *msg, uint32_t obj)
{
    REGS_SAVE;
    push(0); push(obj); push(0); push(0); push(hitz_fehash(msg));
    push(0x00176A40u);
    g_ecx = G32(VA_FE_MGR);
    sub_00176A40();
    REGS_RESTORE;
}
static void fe_post(const char *msg)
{
    REGS_SAVE;
    push(0); push(0); push(0); push(0); push(hitz_fehash(msg));
    push(0x00176A40u);
    g_ecx = G32(VA_FE_MGR);
    sub_00176A40();
    REGS_RESTORE;
}

/* Choose Franchise (screen object: rows +0x108 = NEW FRANCHISE, LOAD FRANCHISE, TEAM 1..6; cursor
 * +0x128 (0 new, 1 load, 2.. the team rows), team scroll +0x12C, +0x131 = room for a new team, +0x134 the
 * team count). LOAD FRANCHISE is hidden (the file loads at boot, hitz_franchise_boot_load), so the cursor
 * never stops on row 1; and the list is full at 5 teams, as the game makes it at 16. */
extern void sub_000D6490(void);   /* the rows refreshed */
#define CF_CURSOR 0x128u
#define CF_SCROLL 0x12Cu
#define CF_ROOM   0x131u
#define CF_COUNT  0x134u
void hitz_franchise_screen(uint32_t self)
{
    if (!self || !hitz_franchise_full() || !G8(self + CF_ROOM)) return;
    G32(self + CF_CURSOR) = 2;
    G32(self + CF_SCROLL) = 0;
    G8(self + CF_ROOM) = 0;
    {
        REGS_SAVE;
        g_ecx = self; push(0x000D6490u); sub_000D6490();
        REGS_RESTORE;
    }
    fprintf(stderr, "[AUTOSAVE] franchise: %d teams, the list is full%c", FR_MAX, 10);
}
/* before the move: -1 = no move; 1 / 2 = moved through row 1, fixed after */
int hitz_franchise_nav_before(uint32_t self, int dir)
{
    uint32_t cur = G32(self + CF_CURSOR);
    if (G8(self + 0x130)) return 0;                             /* accepted: the game ignores moves */
    if (cur == 0 && dir > 0) {                                  /* NEW down: to the first team */
        if (!(int)G32(self + CF_COUNT)) return -1;
        G32(self + CF_CURSOR) = 1;
        return 1;
    }
    if (cur == 2 && dir < 0 && !G32(self + CF_SCROLL) && G8(self + CF_ROOM)) {   /* first team up: to NEW */
        G32(self + CF_CURSOR) = 1;
        return 2;
    }
    return 0;
}
void hitz_franchise_nav_after(uint32_t self, int how)
{   /* the game moved from row 1 (it unlit the hidden row): unlight the row really left */
    fe_post_to("BUTTON_UNHIGHLIGHT", G32(self + 0x108u + (how == 1 ? 0u : 8u)));
}

/* ---------------------------------------------------------------- Choose Season / Choose Tourney: the saves */
/* chooseseason.fng and choosetourney.fng as patched (hitz_fe_patch.c, patch_choose_slots): NEW, then the
 * three slot rows (the old LOAD button and two copies) showing the SEASONS / TOURNEYS files x.1 .. .3.
 * The package tells the code which button is lit and hands X / A on a row over (RECOMP SEASON ..., the
 * same names on both screens), seen in every screen's message handler (0xCDF90, recomp_manual.c). A
 * picked save is loaded here (the file read from disk, checked, then the game's own unpacker, as
 * loadseason.fng does) and the screen goes straight to its central screen. X asks with the game's yes /
 * no pop-up (as Choose Franchise) and removes the file. With three saved, NEW is stepped over. */
extern void sub_000CE180(void);   /* screen: find an object by name (thiscall, name) */
extern void sub_0017F6C0(void);   /* text: set from ASCII (thiscall on object +0x54, string) */
extern void sub_00194A40(void);   /* season / playoffs unpacker (thiscall on [0x4B4F9C], block) */
extern void sub_00194DD0(void);   /* tourney unpacker (the same) */
extern int hitz_save_list(const char *container, int max, char names[][64], long long *mtimes);   /* kernel_path.c */
extern int hitz_save_delete(const char *container, const char *file);
extern void sub_000CD070(void);   /* screen: inputs over to a pop-up (thiscall, 1) */
extern void sub_000CD800(void);   /* screen: the pop-up's text (thiscall, kind, string) */
#define CS_HEAD   0x18u              /* a save file: 0x18 header, then the game's block */
#define CS_FILE   (CS_HEAD + s_cs->block)
/* the two screens: Choose Tourney is Choose Season's package with other names (2026-12-12) */
typedef struct {
    const char *screen, *container, *row[4], *ask, *central, *log;
    uint32_t block, dwords, slot_mode, unpack;
    void (*unpacker)(void);
} CsKind;
static const CsKind CS_KINDS[2] = {
    { "chooseseason.fng", "SEASONS", { "NEW SEASON", "LOAD SEASON", "SEASON ROW 2", "SEASON ROW 3" },
      "DELETE THIS SEASON?\r\nTHIS CANNOT BE UNDONE.", "Go To Season Central", "SEASONS",
      0x36064u, 0xD818u, 0, 0x00194A40u, sub_00194A40 },
    { "choosetourney.fng", "TOURNEYS", { "NEW", "LOAD", "TOURNEY ROW 2", "TOURNEY ROW 3" },
      "DELETE THIS TOURNEY?\r\nTHIS CANNOT BE UNDONE.", "Go To Tourney Central", "TOURNEYS",
      0x16038u, 0x580Du, 4, 0x00194DD0u, sub_00194DD0 },
};
static const CsKind *s_cs = &CS_KINDS[0];
#define CS_BLOCK  (s_cs->block)
#define CS_ROW    (s_cs->row)
static int s_cs_open;               /* chooseseason.fng / choosetourney.fng is the screen */
static uint32_t s_cs_screen;        /* its screen object, once a message showed it */
static int s_cs_focus;              /* 0 NEW SEASON, 1..3 the rows */
static char s_cs_names[3][64];      /* the file in each slot, "" free */
static int s_cs_playoffs[3];
static uint32_t s_cs_g;             /* guest scratch: a name at +0, the row texts at +0x40 * (1 + row) */
static DWORD s_cs_focus_due;        /* tick: put the cursor right once the package has set its own */
static int s_cs_load;               /* row to load (1..3) at the next pump; -1 asking to delete */
static int s_cs_del_row;
static int s_cs_del_answer;         /* the pop-up: 1 yes (OVERLAY_PAD_ACCEPT), 2 no */
static DWORD s_cs_central_due;      /* tick: the link to the central screen after the slide-off */
static int s_cs_central_playoffs;

static uint32_t cs_obj(int i)
{
    uint32_t r;
    if (!s_cs_screen || !s_cs_g) return 0;
    strcpy(GSTR(s_cs_g), CS_ROW[i]);
    {
        REGS_SAVE;
        g_ecx = s_cs_screen; push(s_cs_g); push(0x000CE180u); sub_000CE180();
        r = g_eax;
        REGS_RESTORE;
    }
    return r;
}
static void cs_text(int i, const char *text)
{
    uint32_t o = cs_obj(i), s = s_cs_g + 0x40u * (uint32_t)(i + 1);
    if (!o) return;
    strncpy(GSTR(s), text, 0x3F); GSTR(s)[0x3F] = 0;
    {
        REGS_SAVE;
        g_ecx = o + 0x54u; push(s); push(0x0017F6C0u); sub_0017F6C0();
        REGS_RESTORE;
    }
}
static int cs_used(int row) { return row >= 1 && row <= 3 && s_cs_names[row - 1][0]; }
static int cs_full(void) { return cs_used(1) && cs_used(2) && cs_used(3); }

/* a row's line: the season's name and the day it was last saved ("SEASON A  DEC 12"), or PLAYOFFS.
 * Not a team: a season can have several (user, 2026-12-12). */
static void cs_row_text(int slot, long long mtime, char *out, size_t cap)
{
    static uint8_t b[CS_HEAD + 0x80];
    static const char *const mon[12] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };
    char name[64];
    char *dot;
    time_t t = (time_t)mtime;
    struct tm tmv;
    snprintf(name, sizeof name, "%s", s_cs_names[slot]);
    if ((dot = strrchr(name, '.')) != NULL) *dot = 0;
    s_cs_playoffs[slot] = s_cs == &CS_KINDS[0] &&
                          hitz_save_read(s_cs->container, s_cs_names[slot], b, (int)sizeof b) == (int)sizeof b &&
                          *(const uint16_t *)(b + CS_HEAD + 0x48) != 0;
    if (!strncmp(name, "PLAYOFF ", 8)) {         /* playoffs started on their own: "PLAYOFFS A  DEC 12" */
        if (mtime && localtime_s(&tmv, &t) == 0) snprintf(out, cap, "PLAYOFFS %s  %s %d", name + 8, mon[tmv.tm_mon], tmv.tm_mday);
        else snprintf(out, cap, "PLAYOFFS %s", name + 8);
    }
    else if (s_cs_playoffs[slot]) snprintf(out, cap, "%s  PLAYOFFS", name);   /* a season into its playoffs */
    else if (mtime && localtime_s(&tmv, &t) == 0) snprintf(out, cap, "%s  %s %d", name, mon[tmv.tm_mon], tmv.tm_mday);
    else snprintf(out, cap, "%s", name);
}
static void cs_fill(void)
{
    long long mt[3];
    int i;
    hitz_save_list(s_cs->container, 3, s_cs_names, mt);
    for (i = 0; i < 3; i++) {
        char line[64];
        if (s_cs_names[i][0]) cs_row_text(i, mt[i], line, sizeof line);
        else snprintf(line, sizeof line, "-EMPTY-");
        cs_text(i + 1, line);
        fprintf(stderr, "[%s] row %d: %s%s%s\n", s_cs->log, i + 1, line, s_cs_names[i][0] ? " = " : "", s_cs_names[i]);
    }
    fflush(stderr);
}
static void cs_focus(int to)
{
    char nm[32];
    if (to == s_cs_focus) return;
    fe_post_to("Button_UnHighlight", cs_obj(s_cs_focus));
    snprintf(nm, sizeof nm, "RECOMP SEASON FOCUS %d", to);
    fe_post(nm);
    fe_post_to("Button_Highlight", cs_obj(to));
    s_cs_focus = to;
}
/* where the cursor may rest: NEW unless full, the used rows */
static int cs_can(int i) { return i == 0 ? !cs_full() : cs_used(i); }
static int cs_home(void)
{
    int i;
    for (i = 0; i < 4; i++) if (cs_can(i)) return i;
    return 0;
}

/* every FE screen opened (hitz_autosave_screen) */
static void cs_screen(const char *name)
{
    int was = s_cs_open;
    if (!_strnicmp(name, "OVERLAY_", 8)) return;      /* its own yes / no pop-up comes and goes over it */
    s_cs_open = 0;
    for (int k = 0; k < 2; k++)
        if (!_stricmp(name, CS_KINDS[k].screen)) { s_cs_open = 1; s_cs = &CS_KINDS[k]; }
    if (s_cs_open || was) { s_cs_screen = 0; s_cs_focus = 0; s_cs_load = 0; s_cs_focus_due = 0; }
}

/* every message to every screen (0xCDF90's entry; game thread). *msg may be rewritten: 0 = nothing */
static uint32_t H_DOWN, H_UP, H_DEL, H_ACCEPT, H_LOAD[3], H_DOWNLIM, H_UPLIM, H_AT[4], H_OV_YES, H_OV_NO, H_UNLIT, H_LIT;
void hitz_season_msg(uint32_t screen, uint32_t *msg)
{
    uint32_t m = *msg;
    int i;
    if (!s_cs_open) return;
    if (!H_DOWN) {
        H_DOWN = hitz_fehash("RECOMP SEASON DOWN"); H_UP = hitz_fehash("RECOMP SEASON UP");
        H_UNLIT = hitz_fehash("RECOMP SEASON NEW UNLIT"); H_LIT = hitz_fehash("RECOMP SEASON NEW LIT");
        H_DEL = hitz_fehash("RECOMP SEASON DELETE"); H_ACCEPT = hitz_fehash("accept");
        H_OV_YES = hitz_fehash("OVERLAY_PAD_ACCEPT"); H_OV_NO = hitz_fehash("OVERLAY_PAD_BACK");
        H_LOAD[0] = hitz_fehash("RECOMP SEASON LOAD 1"); H_LOAD[1] = hitz_fehash("RECOMP SEASON LOAD 2");
        H_LOAD[2] = hitz_fehash("RECOMP SEASON LOAD 3");
        H_DOWNLIM = hitz_fehash("MENU AT DOWN LIMIT"); H_UPLIM = hitz_fehash("MENU AT UP LIMIT");
        for (i = 0; i < 4; i++) { char nm[32]; snprintf(nm, sizeof nm, "RECOMP SEASON AT %d", i); H_AT[i] = hitz_fehash(nm); }
    }
    if (!s_cs_screen) {                /* which screen is Choose Season: the one holding the slot rows */
        uint32_t keep = s_cs_screen;
        if (!s_cs_g) { s_cs_g = xbox_HeapAlloc(0x200, 16); if (!s_cs_g) return; }
        s_cs_screen = screen;
        if (!cs_obj(2)) { s_cs_screen = keep; return; }
        fprintf(stderr, "[%s] %s is screen %08X (handler %08X)\n", s_cs->log, s_cs->screen, screen, G32(G32(screen) + 8));
        cs_fill();
        s_cs_focus_due = GetTickCount() + 750;   /* after the 600 ms slide-on: a script run on a row mid-slide cancels its slide (it jumped into place) */
        if (!s_cs_focus_due) s_cs_focus_due = 1;
    }
    if (screen != s_cs_screen) return;
    /* The cursor is the game's own (its focus moves on the pad by itself): a lit button tells where it
     * is. Lit on a row it may not rest on (empty; NEW SEASON when full), it goes on in the same
     * direction, or back where it was. */
    for (i = 0; i < 4; i++)
        if (m == H_AT[i]) {
            int prev = s_cs_focus, to = i;
            *msg = 0;
            s_cs_focus = i;
            if (!cs_can(i)) {
                int d = i > prev ? 1 : -1;
                for (to = i + d; to >= 0 && to <= 3 && !cs_can(to); to += d) { }
                if (to < 0 || to > 3) to = cs_can(prev) ? prev : cs_home();
                if (to != i) {
                    char nm[32];
                    snprintf(nm, sizeof nm, "RECOMP SEASON FOCUS %d", to);
                    fe_post(nm);
                }
            }
            fprintf(stderr, "[%s] lit %d (was %d)%s%d\n", s_cs->log, i, prev, to != i ? ", on to " : "", to != i ? to : i);
            return;
        }
    if (m == H_DOWN || m == H_UP) { *msg = 0; return; }   /* the game moves the cursor itself */
    if (m == H_LIT || m == H_UNLIT) {   /* NEW SEASON lit / let go: the game's look, or grey while it cannot be used */
        const char *look = cs_full() ? "RECOMP NEW GREY" : m == H_LIT ? "RECOMP NEW HILIGHT" : "RECOMP NEW WHITE";
        *msg = 0;
        fe_post_to(look, cs_obj(0));
        fprintf(stderr, "[%s] new %s: %s\n", s_cs->log, m == H_LIT ? "lit" : "unlit", look + 11);
        return;
    }
    if (s_cs_load == -1 && (m == H_OV_YES || m == H_OV_NO)) {   /* the pop-up's answer */
        s_cs_del_answer = m == H_OV_YES ? 1 : 2;
        return;
    }
    if (m == H_DEL) {                /* asked as Choose Franchise asks: the game's yes / no pop-up */
        *msg = 0;
        if (s_cs_load > 0 || !cs_used(s_cs_focus)) return;
        s_cs_del_row = s_cs_focus;
        s_cs_load = -1;
        s_cs_del_answer = 0;
        strcpy(GSTR(s_cs_g + 0x140u), s_cs->ask);
        {
            REGS_SAVE;
            g_ecx = s_cs_screen; push(1); push(0x000CD070u); sub_000CD070();
            REGS_RESTORE;
        }
        fe_post("Show Warning Overlay");
        {
            REGS_SAVE;
            g_ecx = s_cs_screen; push(s_cs_g + 0x140u); push(0); push(0x000CD800u); sub_000CD800();
            REGS_RESTORE;
        }
        fprintf(stderr, "[%s] delete %s? asked\n", s_cs->log, s_cs_names[s_cs_del_row - 1]);
        return;
    }
    if (m == H_ACCEPT && s_cs_focus >= 1) {          /* a row: the screen's code must not act on NEW SEASON */
        *msg = 0;
        if (!s_cs_load && cs_used(s_cs_focus)) {
            fe_post_to("Button_Pressed", cs_obj(s_cs_focus));
            s_cs_load = s_cs_focus;
        }
        return;
    }
    for (i = 0; i < 3; i++)
        if (m == H_LOAD[i]) { *msg = 0; if (!s_cs_load && cs_used(i + 1)) s_cs_load = i + 1; return; }
}

/* the picked season into the game (pump, game thread, outside the message handlers) */
static int cs_load_now(int row)
{
    static uint8_t file[CS_HEAD + 0x36064u + 16];
    static uint32_t gbuf;
    const char *name = s_cs_names[row - 1];
    uint32_t sum = 0, i, *k;
    int got = hitz_save_read(s_cs->container, name, file, (int)sizeof file);
    if (got < (int)CS_FILE) { fprintf(stderr, "[%s] %s: read %d bytes, too short\n", s_cs->log, name, got); return 0; }
    k = (uint32_t *)(file + CS_HEAD);
    for (i = 1; i <= s_cs->dwords; i++) sum += k[i];
    if (sum != k[0]) { fprintf(stderr, "[%s] %s: checksum %08X, the file says %08X\n", s_cs->log, name, sum, k[0]); return 0; }
    if (!gbuf && !(gbuf = xbox_HeapAlloc((0x36064u + 0xFFFu) & ~0xFFFu, 16))) return 0;
    memcpy(GSTR(gbuf), file + CS_HEAD, CS_BLOCK);
    G32(VA_SLOT_MODE) = s_cs->slot_mode;             /* as loadseason.fng's "load season" / "load tourney" */
    {
        REGS_SAVE;
        g_ecx = G32(VA_GAMEDB); push(gbuf); push(s_cs->unpack); s_cs->unpacker();
        REGS_RESTORE;
    }
    if (!progress_live(s_cs == &CS_KINDS[0] ? 1 : 2)) { fprintf(stderr, "[%s] %s: the game did not take it\n", s_cs->log, name); return 0; }
    strncpy(GSTR(VA_SLOT_NAME), name, 0x3F);
    s_cs_central_playoffs = s_cs == &CS_KINDS[0] && *(uint16_t *)(file + CS_HEAD + 0x48) != 0;
    fprintf(stderr, "[%s] %s loaded (%s)\n", s_cs->log, name, s_cs_central_playoffs ? "playoffs" : s_cs == &CS_KINDS[0] ? "season" : "tourney");
    return 1;
}
static void cs_pump(void)
{
    if (s_cs_central_due && (int)(GetTickCount() - s_cs_central_due) >= 0) {
        s_cs_central_due = 0;
        fe_post(s_cs_central_playoffs ? "Go To Playoff Central" : s_cs->central);
        return;
    }
    if (!s_cs_open || !s_cs_screen) return;
    if (s_cs_focus_due && (int)(GetTickCount() - s_cs_focus_due) >= 0) {
        s_cs_focus_due = 0;
        if (!cs_can(s_cs_focus)) { int h = cs_home(); s_cs_focus = 0; fe_post_to("Button_UnHighlight", cs_obj(0)); if (h) { char nm[32]; snprintf(nm, sizeof nm, "RECOMP SEASON FOCUS %d", h); fe_post(nm); fe_post_to("Button_Highlight", cs_obj(h)); s_cs_focus = h; } }
    }
    if (s_cs_load == -1) {                          /* the pop-up's answer */
        int a = s_cs_del_answer;
        if (!a) return;
        s_cs_del_answer = 0;
        fprintf(stderr, "[%s] delete %s: %s\n", s_cs->log, s_cs_names[s_cs_del_row - 1], a == 1 ? "yes" : "no");
        if (a == 1 && hitz_save_delete(s_cs->container, s_cs_names[s_cs_del_row - 1])) {
            int was_full = cs_full();
            cs_fill();
            if (was_full && !cs_full()) fe_post_to("RECOMP NEW WHITE", cs_obj(0));   /* NEW SEASON usable again */
            if (!cs_can(s_cs_focus)) {
                int to = s_cs_focus;
                while (to > 0 && !cs_can(to)) to--;
                if (!cs_can(to)) to = cs_home();
                cs_focus(to);
            }
        }
        s_cs_load = 0;
        return;
    }
    if (s_cs_load > 0) {
        int row = s_cs_load;
        if (cs_load_now(row)) {
            fe_post("LEAVE ALL");
            fe_post("SEND SLIDER");
            s_cs_central_due = GetTickCount() + 450;
            if (!s_cs_central_due) s_cs_central_due = 1;
            s_cs_open = 0;
        } else {
            fe_post("Enable Inputs");
            s_cs_load = 0;
        }
    }
}

static int s_skip_trivia = -1;
void hitz_autosave_set_skip_trivia(int on) { s_skip_trivia = on ? 1 : 0; }
static int skip_trivia(void)
{
    if (s_skip_trivia < 0) {
        char ini[MAX_PATH];
        DWORD n = hitz_base_a(ini, MAX_PATH);
        s_skip_trivia = 0;
        if (n && n < MAX_PATH - 40) {
            strcat(ini, "\\NHLHitz2003\\settings.ini");
            s_skip_trivia = (int)GetPrivateProfileIntA("saves", "skip_trivia", 0, ini) != 0;
        }
    }
    return s_skip_trivia;
}

/* The trivia screen's update (0x11D070, this = the screen). Once the answer is shown (+0x15C) and its
 * timer (+0x154) runs out the game asks "WOULD YOU LIKE TO SAVE YOUR GAME SETTINGS AND USER DATA NOW?"
 * (+0x178 = asked) and, on yes (+0x179), opens savesettings.fng. Instead: mark it asked, answer no,
 * leave the screen the way the no button does ("Forward Delay", "Leave All") and save silently. With
 * [saves] skip_trivia=1 that happens on its first frame, before the question is even shown.
 * We run before the update, which takes the frame's time (dt, its argument) off the timer and asks in that
 * same frame: the timer must be judged as it will be, not as it is, or the game always asks first. */
void hitz_autosave_trivia(uint32_t self, float dt)
{
    float timer, limit;
    uint32_t lb;
    if (!self || G8(self + 0x178)) return;
    lb = G32(0x002B9780u);
    memcpy(&limit, &lb, 4);
    lb = G32(self + 0x154);
    memcpy(&timer, &lb, 4);
    if (!skip_trivia() && !(G8(self + 0x15C) && timer - dt < limit + 0.001f)) return;
    G8(self + 0x178) = 1;
    G8(self + 0x179) = 0;
    fe_post("Forward Delay");
    fe_post("Leave All");
    hitz_autosave_settings();
    fprintf(stderr, "[AUTOSAVE] trivia %s: settings save instead of the prompt\n", skip_trivia() ? "skipped" : "over");
}

/* Skip trivia without ever showing it. Back from a match the front end's state 15 (in 0x132AB0) queues
 * bg.fng and trivia.fng (0x133708, the only place trivia is opened) and goes to state 0x13; trivia's end
 * (0x11CE40, no save asked) sets state 0x10 (0x132190: +0x10 = 0x10, 0x2DFD6C = 0), and state 0x10 brings
 * back the mode's screens (0x138A20). With [saves] skip_trivia=1 the queue call for trivia.fng (0x135D40,
 * recomp_manual.c) is dropped and that end is done at once. Returns 1 when the call is to be dropped. */
int hitz_autosave_trivia_queue(void)
{
    uint32_t fe;
    if (!skip_trivia()) return 0;
    fe = G32(0x004911D4u);
    if (!fe) return 0;
    G32(fe + 0x10) = 0x10;
    G32(0x002DFD6Cu) = 0;
    hitz_autosave_settings();
    fprintf(stderr, "[AUTOSAVE] trivia skipped (never opened): settings save\n");
    return 1;
}

static int is_central(const char *n)
{
    return !_stricmp(n, "seasoncentral.fng") || !_stricmp(n, "playoffcentral.fng") ||
           !_stricmp(n, "stanleycupcentral.fng") || !_stricmp(n, "midwaycupcentral.fng") ||
           !_stricmp(n, "tourneycentral.fng");
}
static int is_franchise_hub(const char *n)
{
    return !_stricmp(n, "globe.fng") || !_stricmp(n, "headquarters.fng");
}
static int is_options(const char *n)
{
    return !_strnicmp(n, "options_", 8) || !_stricmp(n, "configure_controller.fng") ||
           !_stricmp(n, "user_control.fng") || !_stricmp(n, "records.fng");
}

/* every FE screen / pop-up opened (fe_trace, recomp_manual.c; game thread) */
void hitz_autosave_screen(const char *name)
{
    extern volatile unsigned g_hitz_match_ticks;
    static unsigned ticks_seen;
    static int in_options, played;
    if (g_hitz_match_ticks != ticks_seen) { ticks_seen = g_hitz_match_ticks; played = 1; }
    if (_stricmp(name, "bg.fng") && _stricmp(name, "savesettings.fng")) cs_screen(name);
    if (is_options(name)) { in_options = 1; return; }
    if (!_stricmp(name, "mainmenu.fng")) {
        if (in_options) { hitz_autosave_settings(); fprintf(stderr, "[AUTOSAVE] left Options\n"); }
        if (GSTR(VA_SLOT_NAME)[0] || s_fr_active) {   /* leaving: the last state, then nothing is current */
            hitz_autosave_progress("left for the main menu");
            GSTR(VA_SLOT_NAME)[0] = 0;
        }
        s_fr_active = 0;
        in_options = 0;
        played = 0;
        s_central[0] = 0;
        s_slot_asked = 0;
        return;
    }
    if (!_stricmp(name, "bg.fng") || !_stricmp(name, "savesettings.fng")) return;   /* backdrops, our own */
    in_options = 0;
    if (is_central(name)) { strncpy(s_central, name, sizeof s_central - 1); s_central[sizeof s_central - 1] = 0; }
    else s_central[0] = 0;
    if (is_franchise_hub(name) && game_mode() == 1) {
        s_fr_active = 1;
        if (played) { s_progress_why = "back from a match"; s_progress_due = GetTickCount() + 500; if (!s_progress_due) s_progress_due = 1; played = 0; }
    }
    if (is_central(name) && (played || !GSTR(VA_SLOT_NAME)[0])) {
        /* decided a moment later: the central screen's code sets the slot mode (0x44D8C0) after this */
        s_progress_why = played ? "back from a match" : "new";
        s_progress_due = GetTickCount() + 500;
        if (!s_progress_due) s_progress_due = 1;
        played = 0;
    }
}
/* every yes/no pop-up (hitz_popup_trace, hitz_pads.c; game thread). On a season / tourney hub that is
 * how it is left ("DO YOU WANT TO LEAVE THIS SEASON?"): save while it is still in memory, since the
 * main menu comes back only after it has been torn down. Any other pop-up there just saves once more. */
void hitz_autosave_popup(void)
{
    if (s_central[0] && GSTR(VA_SLOT_NAME)[0]) hitz_autosave_progress("leave prompt");
}

/* Pop-up texts reworded (hitz_popup_trace hands over the text as it logs it, line breaks as " / ";
 * the answer is a guest string the pop-up shows instead). Removing a franchise team deletes it from
 * FRANCHISE.db at once (autosave), so the game's "remove" says DELETE (user, 2026-12-12). */
uint32_t hitz_popup_text(const char *shown)
{
    static const char *map[][2] = {
        { "ARE YOU SURE YOU WANT / TO REMOVE THIS TEAM?", "DELETE THIS FRANCHISE?\r\nTHIS CANNOT BE UNDONE." },
    };
    static uint32_t va[sizeof map / sizeof map[0]];
    size_t i;
    for (i = 0; i < sizeof map / sizeof map[0]; i++) {
        if (strcmp(shown, map[i][0])) continue;
        if (!va[i]) {
            size_t n = strlen(map[i][1]) + 1;
            va[i] = xbox_HeapAlloc((uint32_t)((n + 15) & ~15u), 16);
            if (!va[i]) return 0;
            memcpy(GSTR(va[i]), map[i][1], n);
        }
        return va[i];
    }
    return 0;
}

/* RECOMP_AUTOSAVE_TEST, on the main menu's first message (the save path without a match):
 *   settings      save the settings;
 *   <name>        save the season in memory as a new file of that name ("ZTEST C.3");
 *   over:<name>   the same, overwriting that file;
 *   franchise     the franchise save (every franchise team in memory);
 *   slots         only log which season / tourney slots are taken. */
void hitz_autosave_test(void)
{
    static int done;
    const char *t;
    hitz_franchise_boot_load();        /* the main menu: the game's data is up */
    if (done) return;
    done = 1;
    if (!(t = getenv("RECOMP_AUTOSAVE_TEST")) || !*t) return;
    if (!_stricmp(t, "settings")) hitz_autosave_settings();
    else if (!_strnicmp(t, "over:", 5)) queue(1, t + 5, 0);
    else if (!_stricmp(t, "franchise")) queue(3, "FRANCHISE.db", 0);   /* the franchise teams in memory */
    else if (_stricmp(t, "slots")) queue(1, t, 1);
    fprintf(stderr, "[AUTOSAVE] test: %s (slots taken: seasons %X, tourneys %X)\n", t,
            hitz_save_slots_used("SEASONS"), hitz_save_slots_used("TOURNEYS"));
}
#else
#include <stdint.h>
void hitz_autosave_pump(void) { }
void hitz_autosave_screen(const char *name) { (void)name; }
void hitz_autosave_trivia(uint32_t self, float dt) { (void)self; (void)dt; }
int hitz_autosave_trivia_queue(void) { return 0; }
void hitz_autosave_test(void) { }
void hitz_autosave_popup(void) { }
void hitz_season_msg(uint32_t screen, uint32_t *msg) { (void)screen; (void)msg; }
uint32_t hitz_popup_text(const char *shown) { (void)shown; return 0; }
int hitz_autosave_active(void) { return 0; }
#endif
