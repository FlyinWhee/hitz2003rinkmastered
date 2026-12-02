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
 * alphabetical by city in 2003; Winnipeg and Utah took Atlanta's and Phoenix's slots). */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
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

static int s_loaded, s_n, s_norder;
static uint32_t s_extra[MAX_EXTRA], s_order[MAX_NHL];

static int is_nhl(uint32_t t)
{
    int j;
    if (t <= LAST_NHL) return 1;
    for (j = 0; j < s_n; j++) if (t == s_extra[j]) return 1;
    return 0;
}

#ifdef _WIN32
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
#ifdef _WIN32
    extern const WCHAR *hitz_mod_dir(void);
    const WCHAR *dir;
    WCHAR ini[MAX_PATH], buf[512];
    uint32_t tmp[MAX_NHL];
    int i, n;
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
    if (s_n || s_norder) {
        fprintf(stderr, "[TEAMS] mod.ini: %d extra NHL team(s):", s_n);
        for (i = 0; i < s_n; i++) fprintf(stderr, " %u", s_extra[i]);
        fprintf(stderr, "; order of %d\n", s_norder);
    }
#else
    s_loaded = 1;
#endif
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
