/* The jersey tour: a clip of every NHL team on the Choose Jerseys screen, for a trailer.
 *
 * Ctrl+F9 on that screen (backend_d3d11.c, hitz_clips_render.h). For each NHL team, in the mod's order
 * (hitz_teams.c): back to Choose Players (B), both sides set to the team with the game's own function
 * (sub_00192110), forward again (A), so the screen builds itself for the team as always: home on the left,
 * away on the right. When the skaters have settled a take is recorded, and if the team has an alternate, a
 * second one with it on the left. The two teams that were chosen are put back at the end.
 *
 *     [clips] tour_seconds = length of a take (3), tour_settle_ms = wait before it (2200)
 *
 * Or by hand: F9 (or L3 + R3) on that screen films the next [clips] tour_seconds, named after the two teams
 * and jerseys on it (hitz_clips_jersey_take).
 *
 * Runs from the game's pad poll (hitz_clips_pump), so the game's functions are called on its own thread.
 * The button presses go through the scripted pad (usb_gamepad.c). */
#include "hitz_clips.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <windows.h>
#include "hitz_home.h"

extern ptrdiff_t g_xbox_mem_offset;
#define HITZ_TLS __declspec(thread)
extern HITZ_TLS uint32_t g_eax, g_ebx, g_ecx, g_edx, g_esi, g_edi, g_ebp, g_esp;
#define GP(a)  ((uintptr_t)g_xbox_mem_offset + (uint32_t)(a))
#define G32(a) (*(volatile uint32_t *)GP(a))
#define G8(a)  (*(volatile uint8_t *)GP(a))

#define VA_MATCH  0x44D89Cu            /* the match being set up: +0x1C the two sides' teams, */
#define TEAM_OFF  0x1Cu
#define KIND_OFF  0x24u                /* +0x24 their jerseys (0 home, 1 away, 2 alternate), */
#define REC_PTR   0x88u                /* +0x88 -> their two records of 0xD8 bytes: */
#define REC_ABBR  108u                 /* 4 letters */

extern void sub_00192110(void);        /* thiscall: set side's team (and its record) */
extern int hitz_teams_nhl(uint32_t *out, int max);     /* hitz_teams.c */
extern int hitz_teams_has_alt(uint32_t team);
extern void usb_gamepad_script_line(const char *text); /* overrides/usb_gamepad.c */

enum { T_OFF, T_BACK, T_BACK_WAIT, T_OPEN, T_OPEN_WAIT, T_SETTLE, T_TAKE, T_ALT, T_ALT_WAIT };
static int s_st, s_i, s_n, s_alt, s_tries, s_on_screen;
static uint32_t s_list[40], s_orig[2], s_t;
static volatile int s_screens, s_jersey_screens;
static int s_seen;
static int s_secs, s_settle;

static int setting(const char *key, int def)
{
    char p[MAX_PATH];
    if (!hitz_base_a(p, sizeof p) || strlen(p) > MAX_PATH - 40) return def;
    strcat(p, "\\NHLHitz2003\\settings.ini");
    return (int)GetPrivateProfileIntA("clips", key, def, p);
}

void hitz_clips_screen(const char *name)
{
    s_screens++;
    s_on_screen = !_stricmp(name, "teamoptions.fng");
    if (s_on_screen) s_jersey_screens++;
}

static uint32_t match(void) { uint32_t m = G32(VA_MATCH); return m >= 0x10000u && m < 0x8000000u ? m : 0; }

static void set_team(uint32_t side, uint32_t team)
{
    uint32_t m = match();
    uint32_t a = g_eax, b = g_ebx, c = g_ecx, d = g_edx, si = g_esi, di = g_edi, bp = g_ebp, sp = g_esp;
    if (!m) return;
    g_esp -= 0x100;
    g_ecx = m;
    g_esp -= 4; G32(g_esp) = team;
    g_esp -= 4; G32(g_esp) = side;
    g_esp -= 4; G32(g_esp) = 0x00192110u;
    sub_00192110();
    g_eax = a; g_ebx = b; g_ecx = c; g_edx = d; g_esi = si; g_edi = di; g_ebp = bp; g_esp = sp;
}

static void go(int st) { s_st = st; s_t = GetTickCount(); s_seen = s_screens; }

static void info(HitzClipInfo *f, int alt)
{
    uint32_t r = G32(match() + REC_PTR);
    int i;
    memset(f, 0, sizeof *f);
    strcpy(f->kind, "jersey");
    strcpy(f->look, "Enhanced");
    for (i = 0; i < 4 && r >= 0x10000u && r < 0x8000000u; i++) { char ch = (char)G8(r + REC_ABBR + i); if (!ch) break; f->team[i] = ch; }
    strcpy(f->jersey, alt ? "alternate" : "home-away");
    snprintf(f->label, sizeof f->label, "%02d_%s%s", s_i + 1, f->team, alt ? "_alt" : "");
}

int hitz_clips_tour_on(void) { return s_st != T_OFF; }

static void stop(void)
{
    hitz_clips_take_end(NULL);
    hitz_clips_tour_mode(0);
    if (s_st == T_BACK_WAIT || s_st == T_OPEN || !s_on_screen) { set_team(0, s_orig[0]); set_team(1, s_orig[1]); }
    s_st = T_OFF;
}

/* one take, asked for by the player: the teams' letters, home (side 0) first */
static volatile int s_hand;            /* 1 asked, 2 filming */
int hitz_clips_jersey_take(void)
{
    if (s_st != T_OFF || !s_on_screen || !match()) return 0;
    if (!s_hand) s_hand = 1;
    return 1;
}

static void hand(void)
{
    HitzClipInfo f;
    char b[8] = "";
    uint32_t k, r;
    int i;
    if (s_hand == 1) {
        s_secs = setting("tour_seconds", 3); if (s_secs < 1) s_secs = 1; else if (s_secs > 15) s_secs = 15;
        hitz_clips_tour_mode(1);
        hitz_clips_take_begin();
        s_hand = 2; s_t = GetTickCount();
        return;
    }
    if (s_on_screen && GetTickCount() - s_t < (uint32_t)s_secs * 1000u) return;
    s_hand = 0;
    if (!s_on_screen || !match()) { hitz_clips_take_end(NULL); hitz_clips_tour_mode(0); return; }   /* left the screen */
    info(&f, 0);
    r = G32(match() + REC_PTR) + 0xD8u;
    for (i = 0; i < 4 && r >= 0x10000u && r < 0x8000000u; i++) { char ch = (char)G8(r + REC_ABBR + i); if (!ch) break; b[i] = ch; }
    k = G32(match() + KIND_OFF);
    if (G32(match() + KIND_OFF + 4) == 2 || k == 2) k = 2;
    strcpy(f.jersey, k == 2 ? "alternate" : "home-away");
    if (strcmp(b, f.team)) snprintf(f.label, sizeof f.label, "%s-%s%s", f.team, b, k == 2 ? "_alt" : "");
    else snprintf(f.label, sizeof f.label, "%s%s", f.team, k == 2 ? "_alt" : "");
    hitz_clips_take_end(&f);
    hitz_clips_tour_mode(0);
    snprintf(f.label, sizeof f.label, "%s filmed", f.team);
    hitz_clips_say(f.label);
}

static volatile int s_ask;             /* the key arrives on the window's side; the pump acts on it */
int hitz_clips_tour_toggle(void)
{
    if (s_st != T_OFF) { s_ask = 2; return 2; }
    if (!s_on_screen || !match()) return 0;
    s_ask = 1;
    return 1;
}

void hitz_clips_pump(void)
{
    uint32_t now, ms;
    HitzClipInfo f;
    if (s_ask) {
        int a = s_ask;
        s_ask = 0;
        if (a == 2) { stop(); return; }
        s_n = hitz_teams_nhl(s_list, 40);
        s_i = 0;
        s_orig[0] = G32(match() + TEAM_OFF); s_orig[1] = G32(match() + TEAM_OFF + 4);
        s_secs = setting("tour_seconds", 3); if (s_secs < 1) s_secs = 1; else if (s_secs > 15) s_secs = 15;
        s_settle = setting("tour_settle_ms", 2200);
        hitz_clips_tour_mode(1);
        fprintf(stderr, "[CLIPS] jersey tour: %d teams\n", s_n);
        go(T_BACK);
        return;
    }
    if (s_hand && s_st == T_OFF) { hand(); return; }
    if (s_st == T_OFF) return;
    now = GetTickCount(); ms = now - s_t;
    switch (s_st) {
    case T_BACK:
        usb_gamepad_script_line("b:120");
        s_on_screen = 0;
        go(T_BACK_WAIT);
        break;
    case T_BACK_WAIT:
        if (ms < 1600) break;
        if (s_i >= s_n) {              /* finished: the player's teams, and the screen as it was */
            set_team(0, s_orig[0]); set_team(1, s_orig[1]);
            usb_gamepad_script_line("a:120");
            hitz_clips_tour_mode(0);
            hitz_clips_say("Jersey tour finished");
            fprintf(stderr, "[CLIPS] jersey tour finished\n");
            s_st = T_OFF;
            break;
        }
        s_tries = 0;
        go(T_OPEN);
        break;
    case T_OPEN:
        set_team(0, s_list[s_i]); set_team(1, s_list[s_i]);
        usb_gamepad_script_line("a:120");
        s_seen = s_jersey_screens;
        s_st = T_OPEN_WAIT; s_t = now;
        break;
    case T_OPEN_WAIT:
        if (s_jersey_screens != s_seen) { s_alt = 0; go(T_SETTLE); break; }
        if (ms < 700) break;           /* Choose Players: one A for each skater to pick */
        if (++s_tries < 14) { usb_gamepad_script_line("a:120"); s_t = now; break; }
        fprintf(stderr, "[CLIPS] jersey tour: Choose Jerseys did not open again\n");
        hitz_clips_say("Jersey tour stopped: the screen did not open");
        stop();
        break;
    case T_SETTLE:
        if (ms < (uint32_t)s_settle) break;
        hitz_clips_take_begin();
        go(T_TAKE);
        break;
    case T_TAKE:
        if (ms < (uint32_t)s_secs * 1000u) break;
        info(&f, s_alt);
        hitz_clips_take_end(&f);
        if (!s_alt && hitz_teams_has_alt(s_list[s_i])) { go(T_ALT); break; }
        s_i++;
        go(T_BACK);
        break;
    case T_ALT:                        /* the controller's side, a jersey at a time, until it is the alternate */
        if (s_alt && (G32(match() + KIND_OFF) == 2 || G32(match() + KIND_OFF + 4) == 2)) { go(T_SETTLE); break; }
        if (getenv("RECOMP_CLIPS_LOG")) fprintf(stderr, "[CLIPS] tour: jerseys %u and %u\n", G32(match() + KIND_OFF), G32(match() + KIND_OFF + 4));
        if (s_alt >= 4) { fprintf(stderr, "[CLIPS] jersey tour: team %u's alternate did not come up\n", s_list[s_i]); s_i++; go(T_BACK); break; }
        usb_gamepad_script_line("right:100");
        s_alt++;
        go(T_ALT_WAIT);
        break;
    case T_ALT_WAIT:
        if (ms > 700) go(T_ALT);
        break;
    }
}
