/* Extra NHL teams (docs/MOD_FORMATS.md, "More NHL teams").
 *
 * The game has 30 NHL team slots. A mod can turn other complete team slots into NHL teams (the NHL
 * import puts Vegas in slot 50 and Seattle in slot 54: the fictional Monte Carlo High Rollers and
 * Hong Kong Silicon, which the developers first built as Las Vegas and Seattle -- their arenas are
 * Stadium/j_lv.xtp and j_seat.xtp). The mod lists them in <mod>\mod.ini:
 *
 *     [teams]
 *     nhl=50,54
 *
 *     order=0,3,4,...       (optional: the NHL teams' order in the list, e.g. by city)
 *
 * Choose Teams builds its list of teams once per visit (sub_000DBD90: the screen object's
 * +0x168 holds team numbers, +0x568 their count: 0..35, the 30 NHL teams and 6 national teams, then
 * whatever is unlocked). After it, the NHL teams -- 0..29 and the mod's extra ones -- are laid out
 * together where the league starts, in the mod's order (the game's lists them by slot, which was
 * alphabetical by city in 2003; Winnipeg and Utah took Atlanta's and Phoenix's slots).
 *
 * The stadium list (exhibition's arena select) names each arena from a table in the game's data, by
 * stadium number (0x30AC30: 88 pointers; a team's home arena has its slot's number: "MONTE CARLO" at
 * 50). The mod names the arenas of its extra teams and of the teams whose city it changed (Winnipeg in
 * Atlanta's slot 1, Utah in Phoenix's 22):
 *
 *     arena50=VEGAS         (capitals, up to 31 letters; written by the Studio from the team's city)
 *     arena1=WINNIPEG
 *
 * and the table's entries are pointed at those (kept in free guest memory).
 *
 * The season's dates carry their year in the code: 2002 for October to December, 2003 after. A mod's:
 *
 *     season=2026           (the year it starts in; 1990-2098)
 *
 * changes the twelve years by month at 0x2CC3C4, the calendar's titles "2002" / "2003" (0x2C1930, 0x2C1938),
 * the two screens with the years in their code (gen_patches.py SEASON_YEAR) and the calendar's months, which
 * have the 2002-03 weekdays built in (sub_000D3D40, recomp_manual.c). The dates themselves are the game's.
 *
 * Each stadium number also picks its arena pack (0x30A7C8: Stadium/<name>.xtp), rink model (0x30A650),
 * rink size (0x30ADB8), crowd (0x30AF30) and the stadium list's preview and icon (0x30AAB8, 0x30A940).
 * The fictional North American teams' stadiums (48-55) are junior rinks, small, for the franchise
 * tour's first rounds (jnr_rink, rink_jnr.txt, jnr_crd). A mod gives an extra NHL team an NHL arena:
 *
 *     pack50=vgk            (Stadium/vgk.xtp in the mod: an NHL team's pack with the team's centre ice
 *                            and ice logo, built by the Studio's logos)
 *
 * and, when the file is there, every match outside franchise mode uses the NHL rink, rink size, crowd,
 * preview and icon at that stadium with that pack; franchise keeps the junior rink as designed
 * (hitz_teams_stadium, at each match load: the game's mode at [0x4911D4]+0x1C, 1 = franchise). */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32) || defined(HITZ_LINUX)
#include <windows.h>
#endif

extern ptrdiff_t g_xbox_mem_offset;
#define G32(a) (*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))

#define LIST_OFF  0x168u
#define COUNT_OFF 0x568u
#define LIST_MAX  256
#define LAST_NHL  29u
#define MAX_EXTRA 8
#define MAX_NHL   (30 + MAX_EXTRA)
#define ARENA_NAMES_VA 0x30AC30u    /* char *name[88], by stadium number */
#define ARENA_COUNT    88u
#define ARENA_TEXT_VA  0x601A00u    /* free guest memory (docs/SIX_PLAYER.md map): MAX_NHL names of 32 bytes (to 0x601EC0) */
#define ARENA_TEXT_LEN 32u
#define PACK_TEXT_VA   0x601900u    /* free guest memory: MAX_EXTRA pack names of 32 bytes */
#define GAME_VA        0x4911D4u    /* the game: +0x1C its mode (1 franchise, 2 season, 4 tourney) */
#define MODE_FRANCHISE 1u
#define STAD_TABLES    6
/* by stadium number: pack, rink model, rink size, crowd, stadium list preview, icon */
static const uint32_t k_stad[STAD_TABLES] = {0x30A7C8u, 0x30A650u, 0x30ADB8u, 0x30AF30u, 0x30AAB8u, 0x30A940u};

#define YEARS_VA       0x2CC3C4u    /* int year[12], by month (January first) */
#define YEAR_TEXT_VA   0x2C1930u    /* "2002", 8 bytes; "2003" after it */

static int s_loaded, s_n, s_norder, s_season = 2002;
static uint32_t s_extra[MAX_EXTRA], s_order[MAX_NHL];
static int s_has_pack[MAX_EXTRA], s_stad_junior = -1;
static uint32_t s_junior[MAX_EXTRA][STAD_TABLES], s_full[MAX_EXTRA][STAD_TABLES];

static int is_nhl(uint32_t t)
{
    int j;
    if (t <= LAST_NHL) return 1;
    for (j = 0; j < s_n; j++) if (t == s_extra[j]) return 1;
    return 0;
}

#if defined(_WIN32) || defined(HITZ_LINUX)
static int numbers(const WCHAR *p, uint32_t *out, int max)
{
    WCHAR *end;
    int n = 0;
    while (*p && n < max) {
        unsigned long v = wcstoul(p, &end, 10);
        if (end == p) { p++; continue; }
        if (v < 110) out[n++] = (uint32_t)v;
        p = end;
    }
    return n;
}
#endif

static void load(void)
{
#if defined(_WIN32) || defined(HITZ_LINUX)
    extern const WCHAR *hitz_mod_dir(void);
    const WCHAR *dir;
    WCHAR ini[MAX_PATH], buf[512];
    uint32_t tmp[MAX_NHL];
    int i, n, named = 0;
    if (s_loaded) return;
    s_loaded = 1;
    dir = hitz_mod_dir();
    if (!dir) return;
    swprintf_s(ini, MAX_PATH, L"%s\\mod.ini", dir);
    GetPrivateProfileStringW(L"teams", L"nhl", L"", buf, 512, ini);
    n = numbers(buf, tmp, MAX_EXTRA);
    for (i = 0; i < n; i++) if (tmp[i] > LAST_NHL) s_extra[s_n++] = tmp[i];
    GetPrivateProfileStringW(L"teams", L"order", L"", buf, 512, ini);
    n = numbers(buf, tmp, MAX_NHL);
    for (i = 0; i < n; i++) {                       /* NHL teams only, each once */
        int j, dup = 0;
        for (j = 0; j < s_norder; j++) if (s_order[j] == tmp[i]) dup = 1;
        if (!dup && is_nhl(tmp[i])) s_order[s_norder++] = tmp[i];
    }
    n = (int)GetPrivateProfileIntW(L"teams", L"season", 0, ini);
    if (n >= 1990 && n <= 2098) {                   /* the season's years */
        s_season = n;
        for (i = 0; i < 12; i++) G32(YEARS_VA + 4u * (uint32_t)i) = (uint32_t)(i >= 9 ? n : n + 1);
        for (i = 0; i < 2; i++) {
            char y[8] = {0};
            int k;
            snprintf(y, sizeof y, "%d", n + i);
            for (k = 0; k < 5; k++) *(volatile uint8_t *)((uintptr_t)g_xbox_mem_offset + YEAR_TEXT_VA + 8u * (uint32_t)i + (uint32_t)k) = (uint8_t)y[k];
        }
        fprintf(stderr, "[TEAMS] season %d-%d\n", n, n + 1);
    }
    for (i = 0; i < (int)ARENA_COUNT && named < MAX_NHL; i++) {    /* the arena names: extra teams, moved teams */
        WCHAR key[16];
        char name[ARENA_TEXT_LEN];
        uint32_t va = ARENA_TEXT_VA + ARENA_TEXT_LEN * (uint32_t)named;
        int k, len;
        swprintf_s(key, 16, L"arena%u", (unsigned)i);
        GetPrivateProfileStringW(L"teams", key, L"", buf, 512, ini);
        len = WideCharToMultiByte(1252, 0, buf, -1, name, (int)ARENA_TEXT_LEN, NULL, NULL);
        if (len <= 1) continue;                     /* none (or too long): the game's own */
        for (k = 0; k < len; k++) *(volatile uint8_t *)((uintptr_t)g_xbox_mem_offset + va + (uint32_t)k) = (uint8_t)name[k];
        G32(ARENA_NAMES_VA + 4u * (uint32_t)i) = va;
        named++;
        fprintf(stderr, "[TEAMS] arena %u: %s\n", (unsigned)i, name);
    }
    for (i = 0; i < s_n; i++) {                     /* the extra teams' NHL arena packs */
        WCHAR key[16], file[MAX_PATH];
        char name[ARENA_TEXT_LEN];
        uint32_t va = PACK_TEXT_VA + ARENA_TEXT_LEN * (uint32_t)i, slot = s_extra[i];
        int k, t, len;
        if (slot >= ARENA_COUNT) continue;
        swprintf_s(key, 16, L"pack%u", slot);
        GetPrivateProfileStringW(L"teams", key, L"", buf, 512, ini);
        len = WideCharToMultiByte(1252, 0, buf, -1, name, (int)ARENA_TEXT_LEN, NULL, NULL);
        if (len <= 1) continue;
        swprintf_s(file, MAX_PATH, L"%s\\Stadium\\%s.xtp", dir, buf);
        if (GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES) {   /* not built yet: the junior arena */
            fprintf(stderr, "[TEAMS] stadium %u: no Stadium\\%s.xtp in the mod; its junior arena stays\n", slot, name);
            continue;
        }
        for (k = 0; k < len; k++) *(volatile uint8_t *)((uintptr_t)g_xbox_mem_offset + va + (uint32_t)k) = (uint8_t)name[k];
        for (t = 0; t < STAD_TABLES; t++) {
            s_junior[i][t] = G32(k_stad[t] + 4u * slot);
            s_full[i][t] = t == 0 ? va : G32(k_stad[t]);   /* stadium 0's: the NHL rink's */
        }
        s_has_pack[i] = 1;
        fprintf(stderr, "[TEAMS] stadium %u: NHL arena with Stadium\\%s.xtp outside franchise\n", slot, name);
    }
    if (s_n || s_norder) {
        fprintf(stderr, "[TEAMS] mod.ini: %d extra NHL team(s):", s_n);
        for (i = 0; i < s_n; i++) fprintf(stderr, " %u", s_extra[i]);
        fprintf(stderr, "; order of %d\n", s_norder);
    }
#else
    s_loaded = 1;
#endif
}

/* at each match load (the stadium loader sub_0003F680, the rink size sub_000581B0) and at start-up:
 * the extra teams' stadiums as junior rinks in franchise mode, NHL arenas otherwise */
void hitz_teams_stadium(void)
{
    uint32_t game;
    int i, t, junior;
    load();
    game = G32(GAME_VA);
    junior = game && G32(game + 0x1Cu) == MODE_FRANCHISE;
    if (junior == s_stad_junior) return;
    s_stad_junior = junior;
    for (i = 0; i < s_n; i++) {
        if (!s_has_pack[i]) continue;
        for (t = 0; t < STAD_TABLES; t++)
            G32(k_stad[t] + 4u * s_extra[i]) = junior ? s_junior[i][t] : s_full[i][t];
        fprintf(stderr, "[TEAMS] stadium %u: %s\n", s_extra[i], junior ? "junior rink (franchise)" : "NHL arena");
    }
}

/* the season's year: the one it starts in, or (second) the one it ends in */
uint32_t hitz_season_year(int second)
{
    load();
    return (uint32_t)(s_season + (second ? 1 : 0));
}

/* the season calendar's page for a month (0 January) in a mod's season: 5 weeks of 7 cells, day 1 in cell
 * *first, *end the cell after the last day. Returns how many columns the weekdays' names are moved right
 * (the game's way for a month that would need 6 weeks: day 1 in the first column), or -1: the game's own */
int hitz_season_month(uint32_t month, uint32_t *first, uint32_t *end)
{
    static const int k_days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};   /* the schedule's: no Feb 29 */
    static const int k_t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    int y, w, turn = 0;
    load();
    if (s_season == 2002 || month > 11u || (month > 3u && month < 9u)) return -1;
    y = s_season + (month < 9u);
    if (month < 2u) y--;                                /* the weekday of the 1st, 0 Sunday (Sakamoto) */
    w = (y + y / 4 - y / 100 + y / 400 + k_t[month] + 1) % 7;
    if (w + k_days[month] > 35) { turn = 7 - w; w = 0; }
    *first = (uint32_t)w;
    *end = (uint32_t)(w + k_days[month]);
    return turn;
}

/* every NHL team's slot, in the mod's order (then any it does not list): the clips' jersey tour */
int hitz_teams_nhl(uint32_t *out, int max)
{
    int n = 0, i;
    uint32_t t;
    load();
    for (i = 0; i < s_norder && n < max; i++) out[n++] = s_order[i];
    for (t = 0; t < 110u && n < max; t++) {
        int j, have = 0;
        if (!is_nhl(t)) continue;
        for (j = 0; j < n; j++) if (out[j] == t) have = 1;
        if (!have) out[n++] = t;
    }
    return n;
}

int hitz_teams_extra(const uint32_t **out)
{
    load();
    *out = s_extra;
    return s_n;
}

/* after the Choose Teams list is built: the NHL teams together, in the mod's order */
void hitz_teams_list_built(uint32_t self)
{
    uint32_t list[LIST_MAX], out[LIST_MAX + MAX_NHL], block[MAX_NHL];
    int n, i, j, k = 0, nb = 0, placed = 0;
    load();
    if (!self || (!s_n && !s_norder)) return;
    n = (int)G32(self + COUNT_OFF);
    if (n <= 0 || n > LIST_MAX) return;
    for (i = 0; i < n; i++) list[i] = G32(self + LIST_OFF + 4u * (uint32_t)i);
    for (i = 0; i < s_norder; i++) block[nb++] = s_order[i];          /* the mod's order ... */
    for (i = 0; i <= (int)LAST_NHL + s_n; i++) {                       /* ... then any NHL team it left out */
        uint32_t t = i <= (int)LAST_NHL ? (uint32_t)i : s_extra[i - LAST_NHL - 1];
        int have = 0;
        for (j = 0; j < nb; j++) if (block[j] == t) have = 1;
        if (!have && nb < MAX_NHL) block[nb++] = t;
    }
    for (i = 0; i < n; i++) {
        if (!is_nhl(list[i])) { out[k++] = list[i]; continue; }
        if (placed) continue;
        for (j = 0; j < nb; j++) out[k++] = block[j];
        placed = 1;
    }
    if (!placed || k > LIST_MAX) return;
    for (i = 0; i < k; i++) G32(self + LIST_OFF + 4u * (uint32_t)i) = out[i];
    G32(self + COUNT_OFF) = (uint32_t)k;
}

/* ---------------------------------------------------------------- franchise (the world tour)
 * A new franchise team gets its eight rounds of opponents once (sub_001A6470): each is found by its
 * nickname ("SILICONS", "THRASHERS", ...: 46 strings at 0x2CFF70) among the teams' names, the first
 * match in slot order (sub_001A7990; 0xFF when there is none, and the globe then reads a missing
 * team). A mod's renames break that (Jets, Ducks, Mammoth: no THRASHERS, MIGHTY DUCKS, COYOTES), so
 * each nickname is answered with the slot it had in 2003.
 *
 * The fictional North American teams exist twice: 48-55 weak, the tour's first two rounds, and
 * 102-109 strong, the ones unlocked for exhibition by beating the weak ones. A mod that makes one of
 * 48-55 an NHL team (Vegas 50, Seattle 54) plays its twin (slot + 54) on the tour instead (the Studio
 * gives the twin the weak roster: nhl.franchise_twins), and the unlocks that ask for a win over the
 * slot (table 0x3065E8: 151 records of 0x6C; +0 type, 3 = "beat <team> by 2 goals in franchise mode",
 * +7 the team) ask for one over the twin. */
static const struct { const char *name; uint8_t slot; } k_tour[] = {
    {"LUMBERJACKS", 40}, {"WOLVES", 47}, {"THUNDER", 42}, {"VIKINGS", 44}, {"BARONS", 45}, {"HERONS", 43},
    {"BLIZZARD", 41}, {"PIRANHA", 52}, {"LOBSTERS", 49}, {"BRAWLERS", 48}, {"HIGH ROLLERS", 50},
    {"GLADIATORS", 46}, {"KAHUNAS", 51}, {"SEAGULL", 55}, {"HAZARD", 53}, {"SILICONS", 54},
    {"AVALANCHE", 7}, {"SHARKS", 24}, {"MAPLE LEAFS", 27}, {"RED WINGS", 10}, {"FLYERS", 21}, {"BRUINS", 2},
    {"DEVILS", 17}, {"SENATORS", 20}, {"CANUCKS", 28}, {"BLUES", 25}, {"BLACKHAWKS", 6}, {"KINGS", 13},
    {"OILERS", 11}, {"HURRICANES", 5}, {"STARS", 9}, {"ISLANDERS", 18}, {"CANADIENS", 15}, {"COYOTES", 22},
    {"RANGERS", 19}, {"FLAMES", 4}, {"CAPITALS", 29}, {"SABRES", 3}, {"PENGUINS", 23}, {"LIGHTNING", 26},
    {"MIGHTY DUCKS", 0}, {"WILD", 14}, {"PREDATORS", 16}, {"BLUE JACKETS", 8}, {"PANTHERS", 12},
    {"THRASHERS", 1},
};
#define TWIN_FIRST 48u
#define TWIN_LAST  55u
#define TWIN_STEP  54u
#define UNLOCKS_VA    0x3065E8u
#define UNLOCK_COUNT  151u
#define UNLOCK_SIZE   0x6Cu

static uint32_t tour_slot(uint32_t t)
{
    int j;
    if (t >= TWIN_FIRST && t <= TWIN_LAST)
        for (j = 0; j < s_n; j++) if (s_extra[j] == t) return t + TWIN_STEP;
    return t;
}

/* the slot a tour nickname stands for, or -1 (not one of the tour's) */
int hitz_teams_franchise_slot(const char *name)
{
    size_t i;
    load();
    for (i = 0; i < sizeof k_tour / sizeof k_tour[0]; i++)
        if (!strcmp(name, k_tour[i].name)) return (int)tour_slot(k_tour[i].slot);
    return -1;
}

/* once, when the first screen opens: the unlocks that ask for a win over a slot that plays its twin */
void hitz_teams_boot(void)
{
    static int done;
    uint32_t i;
    if (done) return;
    done = 1;
    load();
    hitz_teams_stadium();
    for (i = 0; i < UNLOCK_COUNT; i++) {
        uint32_t rec = UNLOCKS_VA + i * UNLOCK_SIZE;
        volatile uint8_t *team = (volatile uint8_t *)((uintptr_t)g_xbox_mem_offset + rec + 7u);
        if (G32(rec) == 3u && tour_slot(*team) != *team) {
            fprintf(stderr, "[TEAMS] unlock %u: a franchise win over %u -> %u\n", i, (unsigned)*team, tour_slot(*team));
            *team = (uint8_t)tour_slot(*team);
        }
    }
}

/* RECOMP_FRANCHISE_ROUNDS=<n> (testing): when the franchise globe opens, the current team's first n
 * rounds (1..7) count as won, every city of them (the team's story record, 0xB0 bytes at
 * [0x4B4FE4] + 0x1F4 + team * 0xB0, team = [0x44D8A8] - the first franchise team [[0x4B4FEC]+0x1C]:
 * 8 rounds of 0x14 bytes, +5..+9 each city's state, 0x80 = beaten, the low bits its tasks).
 * RECOMP_FRANCHISE_BOOST=1 with it: the team's level (+0xA6) 16, its points (+0xA8) 9999. */
void hitz_teams_globe(void)
{
    static int rounds = -1, boost;
    uint32_t story, mgr, team, rec, r, c;
    if (rounds < 0) {
        const char *e = getenv("RECOMP_FRANCHISE_ROUNDS");
        rounds = e ? atoi(e) : 0;
        if (rounds < 0) rounds = 0;
        if (rounds > 7) rounds = 7;
        e = getenv("RECOMP_FRANCHISE_BOOST");
        boost = e && atoi(e) != 0;
    }
    if (!rounds) return;
    story = G32(0x4B4FE4u); mgr = G32(0x4B4FECu);
    if (!story || !mgr) return;
    team = G32(0x44D8A8u) - G32(mgr + 0x1Cu);
    if (team > 4u) return;
    rec = story + 0x1F4u + team * 0xB0u;
    for (r = 0; r < (uint32_t)rounds; r++)
        for (c = 5; c <= 9; c++)
            *(volatile uint8_t *)((uintptr_t)g_xbox_mem_offset + rec + r * 0x14u + c) |= 0x8Fu;
    if (boost) {
        *(volatile uint16_t *)((uintptr_t)g_xbox_mem_offset + rec + 0xA6u) = 16;
        *(volatile uint16_t *)((uintptr_t)g_xbox_mem_offset + rec + 0xA8u) = 9999;
    }
    fprintf(stderr, "[TEAMS] franchise team %u: %d round(s) marked won%s\n", team, rounds, boost ? ", boosted" : "");
}

/* ---------------------------------------------------------------- season: Choose User Teams' replace list
 * A season keeps the game's 30 teams (a 32-team season would mean rebuilding the season engine: user,
 * 2026-12-12, kept for later). Choose User Teams (chooseuserteams.fng) can swap a season team for one
 * outside it: its list (sub_000DFE40, this = the screen: +0x144 up to 18 team slots, +0x18C the count,
 * +0x190 the season) has the franchise teams and the NHL teams 0..29 not in the season. The mod's extra
 * NHL teams go in too, when not in the season already; accepting one writes its slot into the season's
 * team list (season +4, the swap the game makes for slots above 30), so it takes the dropped team's
 * place, division and schedule. The prompt and rows are then shown as the game shows them for a
 * list that is not empty (its "appear" / "HIDE" / "SHOW" scripts), and the list drawn again. */
#if defined(_WIN32) || defined(HITZ_LINUX)
extern __declspec(thread) uint32_t g_eax, g_ebx, g_ecx, g_edx, g_esi, g_edi, g_ebp, g_esp;
extern uint32_t hitz_fehash(const char *s);
extern void sub_00178760(void);   /* an FE object: run a script (thiscall, its name's hash) */
extern void sub_000DF810(void);   /* Choose User Teams: draw the replace list (thiscall) */
#define REPL_LIST  0x144u
#define REPL_COUNT 0x18Cu
#define REPL_MAX   18u
#define REPL_SEASON 0x190u

static void tg_push(uint32_t v) { g_esp -= 4; G32(g_esp) = v; }
static void tg_script(uint32_t obj, const char *name)
{
    uint32_t a = g_eax, b = g_ebx, c = g_ecx, d = g_edx, si = g_esi, di = g_edi, bp = g_ebp, sp = g_esp;
    if (obj) {
        g_esp -= 0x100;
        g_ecx = obj; tg_push(hitz_fehash(name)); tg_push(0x00178760u); sub_00178760();
    }
    g_eax = a; g_ebx = b; g_ecx = c; g_edx = d; g_esi = si; g_edi = di; g_ebp = bp; g_esp = sp;
}
void hitz_teams_replace_list(uint32_t self)
{
    uint32_t season, n, n0, i, k;
    int added = 0;
    load();
    if (!self || !s_n || !(season = G32(self + REPL_SEASON))) return;
    n0 = n = G32(self + REPL_COUNT);
    if (n > REPL_MAX) return;
    for (i = 0; i < (uint32_t)s_n && n < REPL_MAX; i++) {
        uint32_t t = s_extra[i];
        int have = 0;
        for (k = 0; k < 30; k++) if (G32(season + 4u + 4u * k) == t) have = 1;
        for (k = 0; k < n; k++) if (G32(self + REPL_LIST + 4u * k) == t) have = 1;
        if (have) continue;
        G32(self + REPL_LIST + 4u * n) = t;
        n++;
        added++;
    }
    if (!added) return;
    G32(self + REPL_COUNT) = n;
    if (!n0) { tg_script(G32(self + 0x110u), "appear"); tg_script(G32(self + 0x134u), "HIDE"); }
    for (k = n0; k < 4 && k < n; k++) { tg_script(G32(self + 0x114u + 4u * k), "SHOW"); tg_script(G32(self + 0x124u + 4u * k), "SHOW"); }
    {
        uint32_t a = g_eax, b = g_ebx, c = g_ecx, d = g_edx, si = g_esi, di = g_edi, bp = g_ebp, sp = g_esp;
        g_esp -= 0x100;
        g_ecx = self; tg_push(0x000DF810u); sub_000DF810();
        g_eax = a; g_ebx = b; g_ecx = c; g_edx = d; g_esi = si; g_edi = di; g_ebp = bp; g_esp = sp;
    }
    fprintf(stderr, "[TEAMS] season replace list: %u -> %u teams (the mod's extra NHL teams)\n", n0, n);
    fflush(stderr);
}

/* Playoffs (choose_seeding_playoffs.fng, sub_000FF5F0) and Tourney (choose_seeding_tourney.fng,
 * sub_00116E40) build the pools a seed is picked from: NHL teams 0..29 (playoffs: split by conference,
 * teams.db byte 184 >= 3 the West), then national / franchise / unlocked teams, leaving out the teams
 * already seeded (two lists of 8). The mod's extra NHL teams go in after the NHL teams; the bracket is
 * any 16 teams, so nothing else changes. Entry 0 of a pool is the seed being changed. */
static int in_list(uint32_t base, uint32_t n, uint32_t t)
{
    uint32_t k;
    for (k = 0; k < n; k++) if (G32(base + 4u * k) == t) return 1;
    return 0;
}
static int pool_add(uint32_t list, uint32_t count_at, uint32_t cap, uint32_t t)
{
    uint32_t n = G32(count_at), at = 1, k;
    if (n < 1 || n >= cap || in_list(list, n, t)) return 0;
    for (k = 1; k < n; k++) if (is_nhl(G32(list + 4u * k))) at = k + 1;   /* after the last NHL team */
    for (k = n; k > at; k--) G32(list + 4u * k) = G32(list + 4u * (k - 1));
    G32(list + 4u * at) = t;
    G32(count_at) = n + 1;
    return 1;
}
extern void sub_001A7900(void);   /* the team manager [0x4B4FEC]: a slot's teams.db record (thiscall, slot) */
static uint32_t team_record(uint32_t t)            /* a slot's teams.db record (guest address, or 0) */
{
    uint32_t a = g_eax, b = g_ebx, c = g_ecx, d = g_edx, si = g_esi, di = g_edi, bp = g_ebp, sp = g_esp, rec;
    if (!G32(0x4B4FECu)) return 0;
    g_esp -= 0x100;
    g_ecx = G32(0x4B4FECu); tg_push(t); tg_push(0x001A7900u); sub_001A7900();
    rec = g_eax;
    g_eax = a; g_ebx = b; g_ecx = c; g_edx = d; g_esi = si; g_edi = di; g_ebp = bp; g_esp = sp;
    return rec;
}
#define G8(a) (*(volatile uint8_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))
static uint32_t team_division(uint32_t t)          /* teams.db byte 184 (0-2 East, 3-5 West) */
{
    uint32_t rec = team_record(t);
    return rec ? G8(rec + 0xB8u) : 0;
}

/* A team's jerseys (sub_0018EE70, thiscall (team, with unlocked throwbacks), returns how many): the
 * regular ones are teams.db byte 185 of the record of the team's art (record +0xD1) -- 2 home and
 * away, 3 with the alternate (<art>_3, no unlock) -- but a team whose art is 30 or more (the fictional
 * and national teams, so a mod's Vegas and Seattle) always gets 2. The throwbacks are counted after
 * them (picker: kind = index - regular + 3), so one more regular jersey leaves them as they are. A
 * team with art 30+ whose byte 185 is 3 (the Studio's alternate, docs/MOD_FORMATS.md) gets its third. */
uint32_t hitz_teams_jerseys(uint32_t team, uint32_t n)
{
    uint32_t rec = team_record(team), art, rec2;
    if (!rec || (art = G8(rec + 0xD1u)) < 30) return n;
    rec2 = team_record(art);
    return rec2 && G8(rec2 + 0xB9u) == 3 ? n + 1 : n;
}
/* has this team an alternate among its regular jerseys? (the clips' jersey tour; game thread) */
int hitz_teams_has_alt(uint32_t team)
{
    uint32_t rec = team_record(team);
    if (rec) rec = team_record(G8(rec + 0xD1u));
    return rec && G8(rec + 0xB9u) == 3;
}
void hitz_teams_playoff_pool(uint32_t self)
{
    int i, n = 0;
    load();
    if (!self || !s_n) return;
    for (i = 0; i < s_n; i++) {
        uint32_t t = s_extra[i];
        if (in_list(self + 0x2B8u, 16, t)) continue;            /* seeded already (both conferences) */
        n += team_division(t) >= 3 ? pool_add(self + 0x238u, self + 0x1BCu, 30, t)
                                   : pool_add(self + 0x1C0u, self + 0x1B8u, 30, t);
    }
    if (n) { fprintf(stderr, "[TEAMS] playoff seeding pools: +%d (the mod's extra NHL teams)\n", n); fflush(stderr); }
}
void hitz_teams_tourney_pool(uint32_t self)
{
    int i, n = 0;
    load();
    if (!self || !s_n) return;
    for (i = 0; i < s_n; i++) {
        uint32_t t = s_extra[i];
        if (in_list(self + 0x418u, 16, t)) continue;
        n += pool_add(self + 0x1B8u, self + 0x1B4u, 150, t);
    }
    if (n) { fprintf(stderr, "[TEAMS] tourney seeding pool: +%d (the mod's extra NHL teams)\n", n); fflush(stderr); }
}
#else
uint32_t hitz_teams_jerseys(uint32_t team, uint32_t n) { (void)team; return n; }
int hitz_teams_has_alt(uint32_t team) { (void)team; return 0; }
void hitz_teams_replace_list(uint32_t self) { (void)self; }
void hitz_teams_playoff_pool(uint32_t self) { (void)self; }
void hitz_teams_tourney_pool(uint32_t self) { (void)self; }
#endif
