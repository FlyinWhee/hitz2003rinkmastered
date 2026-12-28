/* Trailer / highlight clips (hitz_clips.c: the encoder; hitz_clips_render.h: the frames and the keys;
 * hitz_clips_tour.c: the Choose Jerseys tour). docs/DEVELOPING.md, "Clips". */
#ifndef HITZ_CLIPS_H
#define HITZ_CLIPS_H
#include <stdint.h>

typedef struct {
    char kind[12];        /* replay (the last seconds), take (a recording), jersey, compare */
    char look[12];        /* Original, Enhanced, Custom */
    char team[8];         /* jersey: the team's abbreviation */
    char jersey[12];      /* jersey: home-away or alternate */
    char pair[24];        /* compare: the two files' shared id */
    char label[40];       /* the end of the file name, or "" */
} HitzClipInfo;

/* the encoder (all times: hitz_clips_now(), 100 ns units) */
int64_t hitz_clips_now(void);
int  hitz_clips_arm(int on);                 /* the running capture; 0 = this system cannot (no encoder) */
int  hitz_clips_armed(void);
uint8_t *hitz_clips_buf(int w, int h);       /* a free NV12 frame (w x h, then w x h/2), NULL while all are in use */
void hitz_clips_drop(uint8_t *buf);          /* give it back unused */
void hitz_clips_push(uint8_t *buf, int w, int h, int64_t pts);
void hitz_clips_missed(void);                /* a frame could not be taken */
void hitz_clips_cut(void);                   /* the next frame starts a new segment (an exact first frame) */
void hitz_clips_keep(int64_t from);          /* keep everything since then (a recording); 0 = the last seconds only */
void hitz_clips_save(int64_t from, int64_t to, const HitzClipInfo *info);
void hitz_clips_direct_begin(int w, int h, const HitzClipInfo *info);  /* a file of its own, no sound: */
void hitz_clips_direct_push(uint8_t *buf, int w, int h, int64_t pts);  /* pts from 0 */
void hitz_clips_direct_end(int ok);
int  hitz_clips_note(char *out, int n);      /* the next message for the player, 0 = none */
void hitz_clips_stamp(char *out, int n);     /* YYYYMMDD-HHMMSS */
void hitz_clips_audio(const int16_t *samples, int n);   /* 48 kHz stereo, as handed to the speakers */

/* the frames (backend_d3d11.c) */
void hitz_clips_take_begin(void);
void hitz_clips_take_end(const HitzClipInfo *info);     /* info NULL = throw it away */
void hitz_clips_say(const char *text);
void hitz_clips_tour_mode(int on);           /* menus cropped to their own 4:3 */
void hitz_clips_replay_tick(uint32_t esp);          /* the pause menu's replay is about to update */

/* the tour (hitz_clips_tour.c) */
void hitz_clips_pump(void);                  /* once a frame on the game's thread */
void hitz_clips_screen(const char *name);
int  hitz_clips_tour_toggle(void);           /* 1 = started, 2 = stopped, 0 = not on Choose Jerseys */
int  hitz_clips_tour_on(void);
int  hitz_clips_jersey_take(void);           /* on Choose Jerseys: film the next seconds; 0 = not there */
#endif
