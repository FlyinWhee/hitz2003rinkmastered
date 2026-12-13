/* The active mod's announcer name calls, written into the game's speech bank (Sound\BaSpeech.*).
 *
 * The Studio's Commentator page saves a player's calls in the mod's voice library as
 * speech/voice/<key>/pNNN.wav (16-bit PCM; NNN = the bank part of the context, one of the 13 player
 * contexts below; <key> nhl<NHL id> or id<game id>), and speech/players.txt maps game ids to folders
 * ("<id> <key>" per line; scripts/modstudio/commentator.py write_map). At start-up
 * the game writes them into its own copy of the bank in the patches layer (kernel_path.c), so the
 * announcer says the mod's players' names. Format: docs/MOD_FORMATS.md "Speech".
 *
 * How the game finds a name (read from the code, 2026-12-12): at a match's start the announcer code
 * (sub_00150080) hands the speech library (bSpeech, sub_001D1980) the player ids it may name, once per
 * name part. For each id the library scans that part's lookup list (QLKP; lists 0 and 1 are the 897
 * player ids, linear, unsorted is fine, the count is the QLKP table's) and copies the cache entry at
 * the same position (CACH ELEM: u32 .dat offset, u32 clip size, u16 60, u16 pad) into one of the part's
 * 32 slots; the clip is streamed from the .dat when it plays. So a new player is an id appended to
 * lookups 0 and 1 plus one cache entry in each of the 13 player caches at the same position, and a
 * player the announcer already calls gets his entries repointed.
 *
 * The header (.hdr): u32 fields at 0x100. 0x100 the main block's size (read whole at start-up:
 * sentences, parts, lookups), 0x130 QLKP TABL, 0x134 its count, 0x13C QLKP ELEM (list offsets are
 * relative to it); 0x148 the cache block's file offset, read on its own with size 0x164; in it 0x14C
 * CACH TABL (8 bytes: u32 offset relative to CACH ELEM, u16 count, u16 key = 0x4000 | lookup<<10 |
 * part), 0x154 their count, 0x158 CACH ELEM; 0x140 and 0x15C the number of cache entries, 0x144 and
 * 0x160 the lookup and cache areas' sizes (kept in step). The patched header keeps everything where it
 * was, appends the grown lookup lists to the main block, moves the cache block after it (4 KB
 * aligned) and appends the grown cache lists to it.
 *
 * The .dat: Xbox ADPCM clips (RIFF, format 0x69, 22050 Hz mono, 36-byte blocks of 65 samples, a 60-byte
 * header with a fact chunk) on 2048-byte boundaries. The patched .dat is a copy of the original made
 * once (350 MB); each rebuild cuts it back to the original size and appends the mod's clips. A clip is
 * capped at the longest original take of its context (the slots have only ever held those). */
#if defined(_WIN32) || defined(HITZ_LINUX)
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SPEECH_VERSION 3   /* 2: the mod's voice library (speech/voice/<key>/, speech/players.txt); 3: team calls */
#define NCTX 13
static const int k_parts[NCTX] = { 78, 255, 80, 3, 90, 598, 177, 179, 178, 180, 181, 182, 66 };
/* the context used when a player has no take for one: the nearest delivery */
static const int k_fallback[NCTX][4] = {
    { 255, 182, 90, 0 }, { 78, 182, 90, 0 }, { 181, 3, 177, 0 }, { 598, 177, 90, 0 }, { 182, 78, 3, 0 },
    { 3, 177, 90, 0 }, { 598, 3, 179, 0 }, { 177, 90, 3, 0 }, { 180, 3, 177, 0 }, { 178, 3, 177, 0 },
    { 80, 3, 182, 0 }, { 78, 90, 181, 0 }, { 3, 177, 78, 0 } };

/* the 10 team contexts (lookups 2-4, keyed by the team's slot): city, full name, nickname */
#define NTCTX 10
static const int k_tparts[NTCTX] = { 8, 65, 9, 11, 14, 13, 22, 54, 93, 332 };
static const int k_tfallback[NTCTX][4] = {
    { 65, 0, 0, 0 }, { 8, 0, 0, 0 }, { 11, 14, 0, 0 }, { 9, 14, 0, 0 }, { 11, 9, 0, 0 },
    { 93, 22, 54, 0 }, { 54, 93, 332, 0 }, { 22, 93, 332, 0 }, { 22, 54, 13, 0 }, { 22, 54, 93, 0 } };

typedef struct { int id, team; char key[64]; uint8_t have[NCTX]; uint32_t off[NCTX], size[NCTX]; } Player;

static const int k_steps[89] = { 7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,
    157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,
    2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,
    22385,24623,27086,29794,32767 };
static const int k_idx[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

static uint8_t *sp_read(const wchar_t *path, size_t *n)
{
    FILE *f;
    uint8_t *b = NULL;
    long len;
    *n = 0;
    if (_wfopen_s(&f, path, L"rb") || !f) return NULL;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len > 0 && (b = (uint8_t *)malloc((size_t)len + 1)) != NULL && fread(b, 1, (size_t)len, f) == (size_t)len) *n = (size_t)len;
    else { free(b); b = NULL; }
    fclose(f);
    return b;
}

static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t rd16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static void wr32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void wr16(uint8_t *p, uint16_t v) { memcpy(p, &v, 2); }

/* a PCM .wav (8/16-bit, any rate, mono or stereo) as 22050 Hz mono 16-bit; NULL if it is not one */
static int16_t *sp_wav(const wchar_t *path, size_t *ns)
{
    size_t n, p = 12, k, cnt;
    uint8_t *b = sp_read(path, &n), *data = NULL;
    uint32_t dsz = 0, rate = 0;
    int ch = 0, bits = 0, fmt = 0;
    int16_t *out;
    double step;
    *ns = 0;
    if (!b || n < 44 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4)) { free(b); return NULL; }
    while (p + 8 <= n) {
        uint32_t cs = rd32(b + p + 4);
        if (!memcmp(b + p, "fmt ", 4) && cs >= 16 && p + 24 <= n) { fmt = rd16(b + p + 8); ch = rd16(b + p + 10); rate = rd32(b + p + 12); bits = rd16(b + p + 22); }
        else if (!memcmp(b + p, "data", 4)) { data = b + p + 8; dsz = (uint32_t)((p + 8 + cs <= n) ? cs : n - p - 8); break; }
        p += 8 + cs + (cs & 1);
    }
    if (!data || (fmt != 1 && fmt != 0xFFFE) || ch < 1 || ch > 2 || (bits != 16 && bits != 8) || rate < 8000) { free(b); return NULL; }
    cnt = dsz / (size_t)(ch * bits / 8);
    step = rate / 22050.0;
    *ns = (size_t)(cnt / step);
    out = (int16_t *)malloc((*ns + 1) * 2);
    if (!out) { free(b); return NULL; }
    for (k = 0; k < *ns; k++) {   /* linear resampling; the Studio's takes are already 22050 Hz */
        double x = k * step;
        size_t i = (size_t)x;
        double f = x - i, s[2];
        int j;
        for (j = 0; j < 2; j++) {
            size_t q = i + j < cnt ? i + j : cnt - 1;
            double v = 0;
            int c;
            for (c = 0; c < ch; c++)
                v += bits == 16 ? (int16_t)rd16(data + (q * ch + c) * 2) : (data[q * ch + c] - 128) * 256;
            s[j] = v / ch;
        }
        out[k] = (int16_t)(s[0] + (s[1] - s[0]) * f);
    }
    free(b);
    return out;
}

/* PCM -> one bank clip (60-byte header + Xbox ADPCM blocks), at most cap bytes */
static uint8_t *sp_encode(const int16_t *pcm, size_t ns, uint32_t cap, uint32_t *len)
{
    size_t nb = (ns + 64) / 65, b, i;
    uint8_t *o;
    int pred = 0, idx = 0;
    if (cap > 60 && 60 + nb * 36 > cap) nb = (cap - 60) / 36;
    if (!nb) nb = 1;
    if (ns > nb * 65) ns = nb * 65;
    *len = (uint32_t)(60 + nb * 36);
    o = (uint8_t *)calloc(1, *len);
    if (!o) return NULL;
    memcpy(o, "RIFF", 4); wr32(o + 4, *len - 8); memcpy(o + 8, "WAVEfmt ", 8); wr32(o + 16, 20);
    wr16(o + 20, 0x69); wr16(o + 22, 1); wr32(o + 24, 22050); wr32(o + 28, 12403); wr16(o + 32, 36); wr16(o + 34, 4);
    wr16(o + 36, 2); wr16(o + 38, 64); memcpy(o + 40, "fact", 4); wr32(o + 44, 4); wr32(o + 48, (uint32_t)ns);
    memcpy(o + 52, "data", 4); wr32(o + 56, (uint32_t)(nb * 36));
    for (b = 0; b < nb; b++) {
        uint8_t *q = o + 60 + b * 36;
        size_t s0 = b * 65;
        pred = s0 < ns ? pcm[s0] : 0;
        wr16(q, (uint16_t)(int16_t)pred); q[2] = (uint8_t)idx; q[3] = 0;
        for (i = 0; i < 64; i++) {   /* IMA ADPCM, the decoder's (scripts/speech/xadpcm.c) inverse */
            int x = s0 + 1 + i < ns ? pcm[s0 + 1 + i] : 0, d = x - pred, st = k_steps[idx], nib = 0, dq = st >> 3;
            if (d < 0) { nib = 8; d = -d; }
            if (d >= st) { nib |= 4; d -= st; dq += st; }
            if (d >= st >> 1) { nib |= 2; d -= st >> 1; dq += st >> 1; }
            if (d >= st >> 2) { nib |= 1; dq += st >> 2; }
            pred += (nib & 8) ? -dq : dq;
            if (pred > 32767) pred = 32767;
            if (pred < -32768) pred = -32768;
            idx += k_idx[nib & 7];
            if (idx < 0) idx = 0;
            if (idx > 88) idx = 88;
            q[4 + i / 2] |= (uint8_t)(i & 1 ? nib << 4 : nib);
        }
    }
    return o;
}

static void sp_remove(const wchar_t *hdr, const wchar_t *dat, const wchar_t *stamp)
{
    if (GetFileAttributesW(hdr) != INVALID_FILE_ATTRIBUTES) {
        DeleteFileW(hdr);
        fprintf(stderr, "[PATCH] speech: no name calls in the mod; the game's own bank\n");
    }
    DeleteFileW(dat);
    DeleteFileW(stamp);
}

static int sp_ctx(int part) { int c; for (c = 0; c < NCTX; c++) if (k_parts[c] == part) return c; return -1; }
static int sp_tctx(int part) { int c; for (c = 0; c < NTCTX; c++) if (k_tparts[c] == part) return c; return -1; }

/* speech\<file> ("<id> <voice folder>" per line) and the takes in each folder; adds to *list a
 * fingerprint of them (ids, contexts, sizes, times). 0 on running out of memory */
static int sp_load(const wchar_t *mod_dir, const wchar_t *file, int team, Player **pl, int *np, uint64_t *list)
{
    wchar_t pat[MAX_PATH];
    WIN32_FIND_DATAW fw;
    size_t mn;
    char *m, *line, *next;
    int c;
    swprintf_s(pat, MAX_PATH, L"%s\\speech\\%s", mod_dir, file);
    m = (char *)sp_read(pat, &mn);
    if (m) m[mn] = 0;
    for (line = m; line && *line; line = next) {
        char key[64];
        int id, n = team ? NTCTX : NCTX;
        HANDLE wh;
        Player p;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
#ifdef HITZ_LINUX
        if (sscanf(line, "%d %63s", &id, key) != 2
#else
        if (sscanf_s(line, "%d %63s", &id, key, (unsigned)sizeof key) != 2
#endif
 || id < (team ? 0 : 1) || id >= 0xFFFF ||
            strpbrk(key, "\\/:.")) continue;
        memset(&p, 0, sizeof p);
        p.id = id;
        p.team = team;
        strcpy_s(p.key, sizeof p.key, key);
        swprintf_s(pat, MAX_PATH, L"%s\\speech\\voice\\%S\\p*.wav", mod_dir, key);
        wh = FindFirstFileW(pat, &fw);
        if (wh == INVALID_HANDLE_VALUE) continue;
        do {
            int part = _wtoi(fw.cFileName + 1), k = team ? sp_tctx(part) : sp_ctx(part);
            if (k < 0) continue;
            p.have[k] = 1;
            *list += (uint64_t)(id + (team << 20)) * 0x9E3779B97F4A7C15ull ^ ((uint64_t)part << 40 ^ fw.nFileSizeLow ^
                     (uint64_t)fw.ftLastWriteTime.dwLowDateTime << 20 ^ (uint64_t)fw.ftLastWriteTime.dwHighDateTime << 7);
        } while (FindNextFileW(wh, &fw));
        FindClose(wh);
        for (c = 0; c < n && !p.have[c]; c++) {}
        if (c == n) continue;
        if (!(*np & 63)) { Player *q = (Player *)realloc(*pl, (*np + 64) * sizeof *q); if (!q) { free(m); return 0; } *pl = q; }
        (*pl)[(*np)++] = p;
    }
    free(m);
    return 1;
}

/* each entry's takes (a missing context: its nearest one) as bank clips at *cur on, 2 KB aligned */
static int sp_clips(HANDLE dh, uint64_t *cur, const wchar_t *mod_dir, Player *pl, int np, const uint32_t *maxsz, int *made)
{
    static const uint8_t zero[2048] = { 0 };
    int i, c;
    for (i = 0; i < np; i++) {
        int n = pl[i].team ? NTCTX : NCTX;
        const int *parts = pl[i].team ? k_tparts : k_parts;
        for (c = 0; c < n; c++) {
            int k = c, f;
            wchar_t wp[MAX_PATH];
            int16_t *pcm;
            size_t ns;
            uint8_t *clip;
            uint32_t len;
            DWORD w;
            LARGE_INTEGER at;
            if (!pl[i].have[k]) for (f = 0; f < 3; f++) {
                int part = pl[i].team ? k_tfallback[c][f] : k_fallback[c][f], q = pl[i].team ? sp_tctx(part) : sp_ctx(part);
                if (part && q >= 0 && pl[i].have[q]) { k = q; break; }
            }
            if (!pl[i].have[k]) for (k = 0; k < n && !pl[i].have[k]; k++) {}
            swprintf_s(wp, MAX_PATH, L"%s\\speech\\voice\\%S\\p%03d.wav", mod_dir, pl[i].key, parts[k]);
            pcm = sp_wav(wp, &ns);
            if (!pcm || !ns) { free(pcm); continue; }
            clip = sp_encode(pcm, ns, maxsz[c] ? maxsz[c] : 0x8000, &len);
            free(pcm);
            if (!clip) continue;
            at.QuadPart = (LONGLONG)*cur;
            if (!SetFilePointerEx(dh, at, NULL, FILE_BEGIN) || !WriteFile(dh, clip, len, &w, NULL) || w != len ||
                ((len & 2047) && (!WriteFile(dh, zero, 2048 - (len & 2047), &w, NULL)))) { free(clip); return 0; }
            pl[i].off[c] = (uint32_t)*cur;
            pl[i].size[c] = len;
            *cur += (len + 2047) & ~2047u;
            free(clip);
            (*made)++;
        }
    }
    return *cur < 0xFFFFFFFFull;
}

int hitz_speech_ensure(const wchar_t *patch_dir, const wchar_t *game_dir, const wchar_t *mod_dir)
{
    wchar_t dir[MAX_PATH], hdr_dst[MAX_PATH], dat_dst[MAX_PATH], hdr_src[MAX_PATH], dat_src[MAX_PATH], stamp[MAX_PATH], tmp[MAX_PATH];
    char want[3 * MAX_PATH + 128], have[3 * MAX_PATH + 128];
    WIN32_FILE_ATTRIBUTE_DATA fa, fb;
    HANDLE dh = INVALID_HANDLE_VALUE;
    Player *pl = NULL, *tm = NULL;
    int np = 0, nt = 0, i, made = 0, ok = 0;
    uint64_t list = 0, dat_size;
    uint8_t *h = NULL, *nh = NULL, *old;
    size_t hn = 0, sn;
    uint32_t maxsz[NCTX] = { 0 }, maxt[NTCTX] = { 0 };
    DWORD t0 = GetTickCount();

    swprintf_s(dir, MAX_PATH, L"%s\\Sound", patch_dir);
    swprintf_s(hdr_dst, MAX_PATH, L"%s\\BaSpeech.hdr", dir);
    swprintf_s(dat_dst, MAX_PATH, L"%s\\BaSpeech.dat", dir);
    swprintf_s(stamp, MAX_PATH, L"%s\\speech.stamp", patch_dir);
    swprintf_s(hdr_src, MAX_PATH, L"%s\\Sound\\BaSpeech.hdr", game_dir);
    swprintf_s(dat_src, MAX_PATH, L"%s\\Sound\\BaSpeech.dat", game_dir);
    if (!mod_dir || !mod_dir[0]) { sp_remove(hdr_dst, dat_dst, stamp); return 1; }

    /* the mod's players and teams with takes (speech\players.txt, speech\teams.txt: "<id> <voice
     * folder>" per line, the folders under speech\voice\) */
    if (!sp_load(mod_dir, L"players.txt", 0, &pl, &np, &list) || !sp_load(mod_dir, L"teams.txt", 1, &tm, &nt, &list)) { free(pl); free(tm); return 0; }
    if (!np && !nt) { free(pl); free(tm); sp_remove(hdr_dst, dat_dst, stamp); return 1; }
    if (!GetFileAttributesExW(hdr_src, GetFileExInfoStandard, &fa) || !GetFileAttributesExW(dat_src, GetFileExInfoStandard, &fb)) { free(pl); free(tm); return 0; }
    snprintf(want, sizeof want, "hitz-speech %d\n%S\n%lu %lu %lu %lu %lu\n%d %016llX\n", SPEECH_VERSION, hdr_src, fa.nFileSizeLow,
             fa.ftLastWriteTime.dwLowDateTime, fb.nFileSizeHigh, fb.nFileSizeLow, fb.ftLastWriteTime.dwLowDateTime, np * 1000 + nt, (unsigned long long)list);
    old = sp_read(stamp, &sn);
    if (old && sn < sizeof have) { memcpy(have, old, sn); have[sn] = 0; } else have[0] = 0;
    free(old);
    if (!strcmp(want, have) && GetFileAttributesW(hdr_dst) != INVALID_FILE_ATTRIBUTES && GetFileAttributesW(dat_dst) != INVALID_FILE_ATTRIBUTES) { free(pl); free(tm); return 1; }
    DeleteFileW(stamp);
    DeleteFileW(hdr_dst);          /* without the header the game uses its own bank, whatever the .dat holds */
    CreateDirectoryW(patch_dir, NULL);
    CreateDirectoryW(dir, NULL);
    dat_size = (uint64_t)fb.nFileSizeHigh << 32 | fb.nFileSizeLow;

    h = sp_read(hdr_src, &hn);
    if (!h || hn < 0x174) goto done;
    {
        uint32_t main_sz = rd32(h + 0x100), qt = rd32(h + 0x130), nq = rd32(h + 0x134), qe = rd32(h + 0x13C);
        uint32_t cb = rd32(h + 0x148), ct = rd32(h + 0x14C), nc = rd32(h + 0x154), ce = rd32(h + 0x158), cs = rd32(h + 0x164);
        uint32_t n0, l0, nnew = 0, total, add_q, new_main, new_cb, add_c = 0, ncache_pl = 0, pos;
        int *slot;
        if (nq < 2 || main_sz > hn || (uint64_t)cb + cs > hn || qt + 16 > main_sz || ct + 8ull * nc > cs) goto done;
        n0 = rd32(h + qt + 4); l0 = rd32(h + qt);
        if (rd32(h + qt + 12) != n0 || qe + l0 + 2ull * n0 > main_sz) goto done;   /* lookups 0 and 1: the same 897 ids */
        /* which mod players are already in the list, which are new */
        slot = (int *)malloc((np ? np : 1) * sizeof *slot);
        if (!slot) goto done;
        for (i = 0; i < np; i++) {
            uint32_t j;
            slot[i] = -1;
            for (j = 0; j < n0; j++) if (rd16(h + qe + l0 + 2 * j) == pl[i].id) { slot[i] = (int)j; break; }
            if (slot[i] < 0) slot[i] = (int)(n0 + nnew++);
        }
        total = n0 + nnew;
        for (i = 0; i < (int)nc; i++) {   /* the player caches and the longest take of each context */
            uint16_t key = rd16(h + cb + ct + 8 * i + 6), cnt = rd16(h + cb + ct + 8 * i + 4);
            uint32_t eo = rd32(h + cb + ct + 8 * i), j;
            int q = (key >> 10) & 0xF, k = sp_ctx(key & 0x3FF), kt = sp_tctx(key & 0x3FF);
            if (q >= 2 && q <= 4 && kt >= 0) {
                for (j = 0; j < cnt; j++) { uint32_t s = rd32(h + cb + ce + eo + 12 * j + 4); if (s > maxt[kt] && s < 0x100000) maxt[kt] = s; }
                continue;
            }
            if ((q != 0 && q != 1) || k < 0) continue;
            ncache_pl++;
            for (j = 0; j < cnt; j++) { uint32_t s = rd32(h + cb + ce + eo + 12 * j + 4); if (s > maxsz[k] && s < 0x100000) maxsz[k] = s; }
        }
        /* the clips, appended to the patched .dat */
        if (GetFileAttributesExW(dat_dst, GetFileExInfoStandard, &fa) &&
            ((uint64_t)fa.nFileSizeHigh << 32 | fa.nFileSizeLow) >= dat_size)
            dh = CreateFileW(dat_dst, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (dh != INVALID_HANDLE_VALUE) {   /* a copy made before: the same first block as the original's? */
            uint8_t a[4096], b2[4096];
            DWORD ga = 0, gb = 0;
            HANDLE sh = CreateFileW(dat_src, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            LARGE_INTEGER at;
            at.QuadPart = (LONGLONG)dat_size - 4096;
            if (sh == INVALID_HANDLE_VALUE || !SetFilePointerEx(sh, at, NULL, FILE_BEGIN) || !ReadFile(sh, a, 4096, &ga, NULL) ||
                !SetFilePointerEx(dh, at, NULL, FILE_BEGIN) || !ReadFile(dh, b2, 4096, &gb, NULL) || ga != 4096 || gb != 4096 || memcmp(a, b2, 4096)) {
                CloseHandle(dh);
                dh = INVALID_HANDLE_VALUE;
            }
            if (sh != INVALID_HANDLE_VALUE) CloseHandle(sh);
        }
        if (dh == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "[PATCH] speech: copying the announcer bank once (%llu MB)...\n", (unsigned long long)(dat_size >> 20));
            swprintf_s(tmp, MAX_PATH, L"%s\\BaSpeech.dat.tmp", dir);
            DeleteFileW(dat_dst);
            if (!CopyFileW(dat_src, tmp, FALSE) || !MoveFileExW(tmp, dat_dst, MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(tmp); free(slot); goto done; }
            dh = CreateFileW(dat_dst, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            if (dh == INVALID_HANDLE_VALUE) { free(slot); goto done; }
        }
        {
            LARGE_INTEGER at;
            uint64_t cur = (dat_size + 2047) & ~2047ull;
            at.QuadPart = (LONGLONG)dat_size;
            if (!SetFilePointerEx(dh, at, NULL, FILE_BEGIN) || !SetEndOfFile(dh)) { free(slot); goto done; }
            if (!sp_clips(dh, &cur, mod_dir, pl, np, maxsz, &made) || !sp_clips(dh, &cur, mod_dir, tm, nt, maxt, &made)) { free(slot); goto done; }
        }
        /* the patched header: the main block with lookups 0 and 1 grown at its end, then the cache block
         * with the player caches' lists grown at its end */
        add_q = 2 * (2 * total);
        new_main = (main_sz + 3) & ~3u;
        new_cb = (new_main + add_q + 0xFFF) & ~0xFFFu;
        add_c = ncache_pl * 12 * total;
        nh = (uint8_t *)malloc((size_t)new_cb + cs + add_c);
        if (!nh) { free(slot); goto done; }
        memset(nh, 0xCD, (size_t)new_cb + cs + add_c);
        memcpy(nh, h, main_sz);
        pos = new_main;
        for (i = 0; i < 2; i++) {
            uint32_t j;
            memcpy(nh + pos, h + qe + l0, 2 * n0);
            for (j = 0; j < (uint32_t)np; j++) wr16(nh + pos + 2 * slot[j], (uint16_t)pl[j].id);
            wr32(nh + qt + 8 * i, pos - qe);
            wr32(nh + qt + 8 * i + 4, total);
            pos += 2 * total;
        }
        wr32(nh + 0x100, pos);
        wr32(nh + 0x144, rd32(h + 0x144) + add_q);
        memcpy(nh + new_cb, h + cb, cs);
        pos = cs;
        for (i = 0; i < (int)nc; i++) {
            uint8_t *t = nh + new_cb + ct + 8 * i;
            uint16_t key = rd16(t + 6), cnt = rd16(t + 4);
            uint32_t eo = rd32(t), j;
            int q = (key >> 10) & 0xF, k = sp_ctx(key & 0x3FF);
            if ((q != 0 && q != 1) || k < 0 || cnt != n0) continue;
            memcpy(nh + new_cb + pos, h + cb + ce + eo, 12 * (size_t)n0);
            for (j = n0; j < total; j++) memcpy(nh + new_cb + pos + 12 * j, h + cb + ce + eo, 12);   /* placeholders, all overwritten */
            for (j = 0; j < (uint32_t)np; j++) {
                uint8_t *e = nh + new_cb + pos + 12 * slot[j];
                if (!pl[j].size[k]) continue;   /* a take that would not read: the original (or placeholder) stays */
                wr32(e, pl[j].off[k]); wr32(e + 4, pl[j].size[k]); wr16(e + 8, 60); wr16(e + 10, 0xCDCD);
            }
            wr32(t, pos - ce);
            wr16(t + 4, (uint16_t)total);
            pos += 12 * total;
        }
        for (i = 0; i < (int)nc; i++) {   /* team calls: the slot's entries repointed in place */
            uint8_t *t = nh + new_cb + ct + 8 * i;
            uint16_t key = rd16(t + 6), cnt = rd16(t + 4);
            uint32_t eo = rd32(t), j, lo, lc;
            int q = (key >> 10) & 0xF, k = sp_tctx(key & 0x3FF), a;
            if (q < 2 || q > 4 || k < 0 || q >= (int)nq) continue;
            lo = rd32(h + qt + 8 * q); lc = rd32(h + qt + 8 * q + 4);
            if (lc > cnt || qe + lo + 2ull * lc > main_sz) continue;
            for (a = 0; a < nt; a++) {
                if (!tm[a].size[k]) continue;
                for (j = 0; j < lc; j++) if (rd16(h + qe + lo + 2 * j) == tm[a].id) break;
                if (j == lc) continue;   /* a slot the announcer has no take for in this context */
                {
                    uint8_t *e = nh + new_cb + ce + eo + 12 * j;
                    wr32(e, tm[a].off[k]); wr32(e + 4, tm[a].size[k]); wr16(e + 8, 60); wr16(e + 10, 0xCDCD);
                }
            }
        }
        wr32(nh + 0x148, new_cb);
        wr32(nh + 0x164, pos);
        wr32(nh + 0x140, rd32(h + 0x140) + ncache_pl * nnew);
        wr32(nh + 0x15C, rd32(h + 0x15C) + ncache_pl * nnew);
        wr32(nh + 0x160, rd32(h + 0x160) + add_c);
        {
            FILE *f;
            swprintf_s(tmp, MAX_PATH, L"%s\\BaSpeech.hdr.tmp", dir);
            if (_wfopen_s(&f, tmp, L"wb") || !f) { free(slot); goto done; }
            ok = fwrite(nh, 1, (size_t)new_cb + pos, f) == (size_t)new_cb + pos;
            ok = !fclose(f) && ok && MoveFileExW(tmp, hdr_dst, MOVEFILE_REPLACE_EXISTING);
            if (!ok) DeleteFileW(tmp);
        }
        fprintf(stderr, "[PATCH] speech: %d player(s) (%u new to the announcer), %d team(s), %d clips, in %lu ms\n", np, nnew, nt, made, GetTickCount() - t0);
        free(slot);
    }
done:
    if (dh != INVALID_HANDLE_VALUE) CloseHandle(dh);
    if (ok) {
        FILE *f;
        if (!_wfopen_s(&f, stamp, L"wb") && f) { fputs(want, f); fclose(f); }
    } else {
        DeleteFileW(hdr_dst);
        fprintf(stderr, "[PATCH] speech: could not build the bank; the game's own names\n");
    }
    free(h); free(nh); free(pl); free(tm);
    return ok;
}
#endif
