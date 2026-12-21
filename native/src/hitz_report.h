/* Bug reports for testers (hitz_report.c): what the renderer hands over at an F12 press. */
#ifndef HITZ_REPORT_H
#define HITZ_REPORT_H
#include <stdint.h>
#include <stddef.h>

typedef struct { uint32_t *px; uint32_t w, h; } HitzReportPic;   /* 0xAARRGGBB, tightly packed, malloc'd */
typedef struct {
    HitzReportPic *frames;    /* the ring, oldest first (malloc'd array) */
    int nframes;
    HitzReportPic shot;       /* the frame of the press, full size */
    uint8_t *ram;             /* a copy of the guest's RAM (malloc'd) */
    size_t ram_n;
    uint32_t flip;
    SYSTEMTIME st;            /* the press, local time: the file's name */
} HitzReport;

/* takes r (malloc'd, and everything in it) and writes the zip on a worker thread; 0 if it was dropped
 * (one already being written) */
int hitz_report_submit(HitzReport *r);
/* a report is being written (the autosave disk icon shows) */
int hitz_report_busy(void);
#endif
