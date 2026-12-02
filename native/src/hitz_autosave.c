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
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#define HITZ_TLS __declspec(thread)

extern HITZ_TLS uint32_t g_eax, g_ebx, g_ecx, g_edx, g_esi, g_edi, g_ebp, g_esp;
extern ptrdiff_t g_xbox_mem_offset;
extern uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);
extern int hitz_save_slots_used(const char *container);   /* kernel_path.c */
extern uint32_t hitz_fehash(const char *s);                 /* hitz_fe_patch.c */

extern void sub_00125590(void);   /* job ctor */
extern void sub_00124720(void);   /* job setup(type): what Save Options' ctor runs */
extern void sub_00124E20(void);   /* save(type, name, previous name) */
extern void sub_00123FC0(void);   /* job update(float dt) */
extern void sub_00176A40(void);   /* FE manager: post a message to the packages */
extern void sub_00124AD0(void);   /* load(type, name): job op 2 = read (0x124880, op 3, is the delete) */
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
static DWORD s_progress_due;            /* tick: decide the season / tourney save then (see below) */
static const char *s_progress_why;

#define REGS_SAVE uint32_t r_eax = g_eax, r_ebx = g_ebx, r_ecx = g_ecx, r_edx = g_edx, r_esi = g_esi, \
    r_edi = g_edi, r_ebp = g_ebp, r_esp = g_esp; g_esp -= 0x100
#define REGS_RESTORE g_eax = r_eax; g_ebx = r_ebx; g_ecx = r_ecx; g_edx = r_edx; g_esi = r_esi; \
    g_edi = r_edi; g_ebp = r_ebp; g_esp = r_esp

static void push(uint32_t v) { g_esp -= 4; G32(g_esp) = v; }

int hitz_autosave_active(void) { return s_active || (LONG)(GetTickCount() - (DWORD)s_active_until) < 0; }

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

/* the season / tourney being played, if any: its save type, and its file (assigned now if new) */
void hitz_autosave_progress(const char *why)
{
    int mode = game_mode(), slot = (int)G32(VA_SLOT_MODE), type, used, k, fresh = 0;
    char *cur = GSTR(VA_SLOT_NAME);
    const char *prefix, *container;
    if (mode == 1) {                   /* franchise: one file; only once a franchise hub has been up */
        if (s_fr_active) queue(3, "FRANCHISE.db", 0);
        return;
    }
    if (mode == 2 && (slot == 1 || slot == 3)) { type = 1; container = "SEASONS"; prefix = slot == 3 ? "PLAYOFF" : "SEASON"; }
    else if (mode == 4 && slot == 5) { type = 2; container = "TOURNEYS"; prefix = "TOURNEY"; }
    else return;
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
 * five 0xE04-byte slots (empty: first dword 0). Loading it (0x1948F0) adds the non-empty slots in order
 * after the league's teams, from the franchise list's first index ([[game]+0x28]+0x1C); the franchise
 * memory-card screen saves by serializing the current team ([0x44D8A8], 0x193260) into the slot picked,
 * over the file as loaded, checksummed by 0x193150. Here: the file is loaded into the job, the current
 * team's slot found the way the loader assigned it (the j-th non-empty slot; a team added since, the
 * first empty one), written, and saved back. */
#define FR_BUF   0x59E90u
#define FR_SIZE  0x4618u
#define FR_SLOT  0xE04u
#define VA_GAMEDB 0x004B4F9Cu
#define VA_FR_TEAM 0x0044D8A8u
static int fr_loaded_ok;

static int franchise_load_start(void)
{
    REGS_SAVE;
    memset(GSTR(s_job + FR_BUF), 0, FR_SIZE);
    G32(s_job + JOB_STATUS) = 0;
    g_ecx = s_job; push(0); push(3); push(0x00124AD0u); sub_00124AD0();   /* load(type 3, no name) */
    REGS_RESTORE;
    return 1;
}

static int franchise_compose(int *exists)
{
    uint32_t buf = s_job + FR_BUF, db = G32(VA_GAMEDB), team = G32(VA_FR_TEAM), first, sum = 0, i;
    int j, k, n = 0, slot = -1;
    *exists = 0;
    if (!db || !G32(db + 0x28)) return 0;
    first = G32(G32(db + 0x28) + 0x1C);
    j = (int)(team - first);
    if (j < 0 || j >= 5) { fprintf(stderr, "[AUTOSAVE] franchise: team %u is not a franchise team (first %u)\n", team, first); return 0; }
    for (i = 1; i < FR_SIZE / 4; i++) sum += G32(buf + 4 * i);
    if (!fr_loaded_ok || sum != G32(buf)) memset(GSTR(buf), 0, FR_SIZE);   /* none, or damaged: start clean */
    else *exists = 1;
    for (k = 0; k < 5; k++)                                     /* the j-th non-empty slot */
        if (G32(buf + 4 + k * FR_SLOT) && n++ == j) { slot = k; break; }
    if (slot < 0)                                               /* a team added since: the first empty slot */
        for (k = 0; k < 5; k++) if (!G32(buf + 4 + k * FR_SLOT)) { slot = k; break; }
    if (slot < 0) return 0;
    {
        REGS_SAVE;
        g_ecx = db; push(buf + 4 + (uint32_t)slot * FR_SLOT); push(team); push(0x00193260u); sub_00193260();
        g_ecx = db; push(FR_SIZE); push(buf); push(0x00193150u); sub_00193150();
        G32(buf) = g_eax;
        REGS_RESTORE;
    }
    fprintf(stderr, "[AUTOSAVE] franchise: team %u into slot %d of %s\n", team, slot + 1, *exists ? "FRANCHISE.db" : "a new FRANCHISE.db");
    return 1;
}

/* RECOMP_AUTOSAVE_TEST=franchise-new: an empty franchise file (no teams), to test the load path */
static int franchise_blank(void)
{
    memset(GSTR(s_job + FR_BUF), 0, FR_SIZE);
    return 1;
}

/* start the first queued save; 0 when it could not start */
static int s_phase;                     /* franchise: 3 listing, 1 loading, 2 saving */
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
    if (it->type == 3) {               /* no FRANCHISES container yet: nothing to load (a load would never end) */
        int c = hitz_save_slots_used("FRANCHISES"), exists;
        if (c >= 0 && (c & 0x100)) { s_phase = 3; return 1; }   /* the listing first, then the load */
        s_phase = 2;
        fr_loaded_ok = 0;
        if (!(it->fresh ? franchise_blank() : franchise_compose(&exists)) || !write_start(3, "FRANCHISE.db", 1)) {
            fprintf(stderr, "[AUTOSAVE] franchise not saved%c", 10);
            G8(VA_IO_BUSY) = s_io_flag;
            return 0;
        }
        return 1;
    }
    s_phase = 2;
    if (!write_start(it->type, it->name, it->fresh)) { G8(VA_IO_BUSY) = s_io_flag; return 0; }
    return 1;
}

static void pop(void)
{
    memmove(s_q, s_q + 1, (size_t)(--s_qn) * sizeof s_q[0]);
}

/* once a frame on the game thread (the XInputGetState wrapper, recomp_manual.c) */
void hitz_autosave_progress(const char *why);
void hitz_autosave_pump(void)
{
    DWORD now;
    if (s_progress_due && (int)(GetTickCount() - s_progress_due) >= 0) {
        s_progress_due = 0;
        hitz_autosave_progress(s_progress_why);
    }
    if (!s_qn && !s_busy) return;
    now = GetTickCount();
    if (!s_busy) {
        if (!start(&s_q[0])) { pop(); if (!s_qn) InterlockedExchange(&s_active, 0); return; }
        s_busy = 1; s_frames = 0; s_t0 = now; s_last = 0;
        InterlockedExchange(&s_active_until, (LONG)(now + 1200));   /* the icon shows for at least this long */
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
    if (s_phase == 3 && !G32(s_job + JOB_OP)) {          /* franchise: listed; now the load */
        fprintf(stderr, "[AUTOSAVE] franchise: listed (state %X), loading%c", G32(s_job + JOB_STATE), 10);
        s_phase = 1;
        franchise_load_start();
        return;
    }
    if (s_phase == 1 && !G32(s_job + JOB_OP)) {          /* franchise: loaded (or none yet): now the save */
        int exists;
        fr_loaded_ok = G32(s_job + JOB_STATE) == 0x1A;
        s_phase = 2;
        if ((s_q[0].fresh ? franchise_blank() : franchise_compose(&exists)) && write_start(3, "FRANCHISE.db", s_q[0].fresh ? 0 : !exists)) return;
        fprintf(stderr, "[AUTOSAVE] franchise not saved\n");
        G8(VA_IO_BUSY) = s_io_flag;
        s_busy = 0;
        pop();
        if (!s_qn) InterlockedExchange(&s_active, 0);
        return;
    }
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
static void fe_post(const char *msg)
{
    REGS_SAVE;
    push(0); push(0); push(0); push(0); push(hitz_fehash(msg));
    push(0x00176A40u);
    g_ecx = G32(VA_FE_MGR);
    sub_00176A40();
    REGS_RESTORE;
}

static int s_skip_trivia = -1;
void hitz_autosave_set_skip_trivia(int on) { s_skip_trivia = on ? 1 : 0; }
static int skip_trivia(void)
{
    if (s_skip_trivia < 0) {
        char ini[MAX_PATH];
        DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", ini, MAX_PATH);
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
 * [saves] skip_trivia=1 that happens on its first frame, before the question is even shown. */
void hitz_autosave_trivia(uint32_t self)
{
    float timer, limit;
    uint32_t lb;
    if (!self || G8(self + 0x178)) return;
    lb = G32(0x002B9780u);
    memcpy(&limit, &lb, 4);
    lb = G32(self + 0x154);
    memcpy(&timer, &lb, 4);
    if (!skip_trivia() && !(G8(self + 0x15C) && timer < limit)) return;
    G8(self + 0x178) = 1;
    G8(self + 0x179) = 0;
    fe_post("Forward Delay");
    fe_post("Leave All");
    hitz_autosave_settings();
    fprintf(stderr, "[AUTOSAVE] trivia %s: settings save instead of the prompt\n", skip_trivia() ? "skipped" : "over");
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
/* RECOMP_AUTOSAVE_TEST, on the main menu's first message (the save path without a match):
 *   settings      save the settings;
 *   <name>        save the season in memory as a new file of that name ("ZTEST C.3");
 *   over:<name>   the same, overwriting that file;
 *   franchise     the franchise save (from the main menu it loads FRANCHISE.db, then finds no current
 *                 franchise team and stops: the load path);
 *   franchise-new an empty FRANCHISE.db (no teams), so the load path has a file to read;
 *   slots         only log which season / tourney slots are taken. */
void hitz_autosave_test(void)
{
    static int done;
    const char *t;
    if (done) return;
    done = 1;
    if (!(t = getenv("RECOMP_AUTOSAVE_TEST")) || !*t) return;
    if (!_stricmp(t, "settings")) hitz_autosave_settings();
    else if (!_strnicmp(t, "over:", 5)) queue(1, t + 5, 0);
    else if (!_stricmp(t, "franchise")) queue(3, "FRANCHISE.db", 0);   /* loads; saves only with a franchise team */
    else if (!_stricmp(t, "franchise-new")) queue(3, "FRANCHISE.db", 1);   /* an empty FRANCHISE.db */
    else if (_stricmp(t, "slots")) queue(1, t, 1);
    fprintf(stderr, "[AUTOSAVE] test: %s (slots taken: seasons %X, tourneys %X)\n", t,
            hitz_save_slots_used("SEASONS"), hitz_save_slots_used("TOURNEYS"));
}
#else
#include <stdint.h>
void hitz_autosave_pump(void) { }
void hitz_autosave_screen(const char *name) { (void)name; }
void hitz_autosave_trivia(uint32_t self) { (void)self; }
void hitz_autosave_test(void) { }
int hitz_autosave_active(void) { return 0; }
#endif
