/*
 * host_time.c - see host_time.h.
 *
 * Windows (and Wine): QueryPerformanceCounter, and a high-resolution
 * waitable timer per thread (Windows 10 1803+; Wine has it too), which waits
 * to the 100 ns unit where Sleep rounds to the system tick. Without one,
 * Sleep in whole milliseconds, rounded up.
 * POSIX: CLOCK_MONOTONIC and nanosleep.
 */
#include "host_time.h"

#if defined(_WIN32) || defined(HITZ_LINUX)   /* HITZ_LINUX: the same clocks over the compat layer */
#include <windows.h>
#include <stdio.h>
/* Not xbox_winnt.h's XBOX_THREAD_LOCAL: that header is the POSIX build's
 * Win32 vocabulary and is not included on Windows here. */
#if defined(_MSC_VER)
#define HOST_THREAD_LOCAL __declspec(thread)
#else
#define HOST_THREAD_LOCAL _Thread_local
#endif
#else
#include <time.h>
#include <pthread.h>
#ifdef __APPLE__
#include <stdio.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#endif
#endif

#if defined(_WIN32) || defined(HITZ_LINUX)
/* PROJECT OVERRIDE (NHL Hitz 2003): pause. While paused the clock below holds still
 * (the time spent paused is taken out when it ends) and the timer thread, which
 * runs the vblank, the guest's timers and its DPCs, waits in xbox_HostTimerSleepNs
 * until the pause ends. */
static SRWLOCK s_hp_lock = SRWLOCK_INIT;
static LONGLONG s_hp_total, s_hp_begin;
static int s_hp_on;
static HANDLE s_hp_resume;                 /* signaled while running */
static INIT_ONCE s_hp_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK hp_init(PINIT_ONCE o, PVOID p, PVOID *c)
{
    (void)o; (void)p; (void)c;
    s_hp_resume = CreateEventW(NULL, TRUE, TRUE, NULL);
    return TRUE;
}

void xbox_host_pause_begin(void)
{
    LARGE_INTEGER n;
    InitOnceExecuteOnce(&s_hp_once, hp_init, NULL, NULL);
    QueryPerformanceCounter(&n);
    AcquireSRWLockExclusive(&s_hp_lock);
    if (!s_hp_on) { s_hp_begin = n.QuadPart; s_hp_on = 1; ResetEvent(s_hp_resume); }
    ReleaseSRWLockExclusive(&s_hp_lock);
}

void xbox_host_pause_end(void)
{
    LARGE_INTEGER n;
    InitOnceExecuteOnce(&s_hp_once, hp_init, NULL, NULL);
    QueryPerformanceCounter(&n);
    AcquireSRWLockExclusive(&s_hp_lock);
    if (s_hp_on) { s_hp_total += n.QuadPart - s_hp_begin; s_hp_on = 0; SetEvent(s_hp_resume); }
    ReleaseSRWLockExclusive(&s_hp_lock);
}

/* PROJECT OVERRIDE (NHL Hitz 2003): start-up fast-forward. The boot screens (NHL logos, legal
 * text) run on timers; while this is active every guest clock runs `k` times faster than real
 * time, so they pass in a fraction of their 15 s. It ends when the first movie is opened
 * (kernel_file.c), or after 20 s of real time, and the time it gained stays added, so clocks
 * remain monotonic. Returned in QPC counts to ADD to a reading taken at `now`; the pause
 * offsets here and in kernel_hal.c subtract it. */
static volatile LONG s_ff_state;            /* 0 never, 1 running, 2 ended, 3 paused (USB bring-up) */
static LONGLONG s_ff_start, s_ff_gained;
static LONGLONG s_ff_k = 1, s_ff_limit;
void xbox_time_ff_end(void);
void xbox_time_ff_begin(int k)
{
    LARGE_INTEGER n, f;
    if (k < 2 || s_ff_state) return;
    QueryPerformanceCounter(&n); QueryPerformanceFrequency(&f);
    s_ff_start = n.QuadPart; s_ff_k = k; s_ff_limit = f.QuadPart * 20;
    InterlockedExchange(&s_ff_state, 1);
}
/* s_ff_gained holds what earlier running stretches gained; a running stretch adds its own */
LONGLONG xbox_time_ff_counts(LONGLONG now)
{
    LONG st = s_ff_state;
    if (st == 2 || st == 3) return s_ff_gained;
    if (st != 1) return 0;
    if (now - s_ff_start > s_ff_limit) { xbox_time_ff_end(); return s_ff_gained; }
    return s_ff_gained + (now - s_ff_start) * (s_ff_k - 1);
}
/* Paused while the title's USB driver brings the controller up (ohci.c): its resets, settle
 * delays and enumeration timeouts must run in real time, or it never takes the pad. */
void xbox_time_ff_pause(void)
{
    LARGE_INTEGER n;
    if (s_ff_state != 1) return;
    QueryPerformanceCounter(&n);
    s_ff_gained += (n.QuadPart - s_ff_start) * (s_ff_k - 1);
    InterlockedExchange(&s_ff_state, 3);
    fprintf(stderr, "[TIME] start-up fast-forward paused: the USB driver is starting\n");
}
void xbox_time_ff_resume(void)
{
    LARGE_INTEGER n;
    if (s_ff_state != 3) return;
    QueryPerformanceCounter(&n);
    s_ff_start = n.QuadPart;
    InterlockedExchange(&s_ff_state, 1);
    fprintf(stderr, "[TIME] start-up fast-forward resumed\n");
}
int xbox_time_ff_paused(void) { return s_ff_state == 3; }
void xbox_time_ff_end(void)
{
    LARGE_INTEGER n;
    if (s_ff_state == 3) { InterlockedExchange(&s_ff_state, 2); fprintf(stderr, "[TIME] start-up fast-forward ended (while paused)\n"); return; }
    if (s_ff_state != 1) return;
    QueryPerformanceCounter(&n);
    s_ff_gained += (n.QuadPart - s_ff_start) * (s_ff_k - 1);
    if (InterlockedCompareExchange(&s_ff_state, 2, 1) == 1)
        fprintf(stderr, "[TIME] start-up fast-forward ended after %.2f s (x%lld)\n",
                (double)(n.QuadPart - s_ff_start) / (double)(s_ff_limit / 20), (long long)s_ff_k);
}
int xbox_time_ff_active(void) { return s_ff_state == 1; }
/* once more after the boot's own has ended (RECOMP_DEMO_NOW: the wait on the title screen); same 20 s limit */
void xbox_time_ff_again(int k)
{
    LARGE_INTEGER n;
    if (k < 2 || s_ff_state != 2) return;
    QueryPerformanceCounter(&n);
    s_ff_start = n.QuadPart; s_ff_k = k;
    InterlockedExchange(&s_ff_state, 1);
}

static LONGLONG hp_counts(LONGLONG now)
{
    LONGLONG t;
    AcquireSRWLockShared(&s_hp_lock);
    t = s_hp_total + (s_hp_on ? now - s_hp_begin : 0);
    ReleaseSRWLockShared(&s_hp_lock);
    return t - xbox_time_ff_counts(now);
}
#else
static pthread_mutex_t s_hp_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_hp_cv = PTHREAD_COND_INITIALIZER;
static uint64_t s_hp_begin, s_hp_total;
static int s_hp_on;
static uint64_t hp_raw_ns(void)
{
    struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
    return (uint64_t)ts.tv_sec*1000000000ull+(uint64_t)ts.tv_nsec;
}
void xbox_host_pause_begin(void)
{
    pthread_mutex_lock(&s_hp_lock);
    if(!s_hp_on){s_hp_begin=hp_raw_ns();s_hp_on=1;}
    pthread_mutex_unlock(&s_hp_lock);
    xbox_HostTimerWake();
}
void xbox_host_pause_end(void)
{
    pthread_mutex_lock(&s_hp_lock);
    if(s_hp_on){s_hp_total+=hp_raw_ns()-s_hp_begin;s_hp_on=0;pthread_cond_broadcast(&s_hp_cv);}
    pthread_mutex_unlock(&s_hp_lock);
}
#endif

uint64_t xbox_HostNowNs(void)
{
#if defined(_WIN32) || defined(HITZ_LINUX)
    static LARGE_INTEGER freq;
    LARGE_INTEGER t;

    if (!freq.QuadPart)
        QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t);
    t.QuadPart -= hp_counts(t.QuadPart);
    /* Split so the product never overflows: QPC runs at 10 MHz under Wine
     * and on most hosts, and t * 1e9 would wrap after 29 minutes. */
    return (uint64_t)(t.QuadPart / freq.QuadPart) * 1000000000ull
           + (uint64_t)(t.QuadPart % freq.QuadPart) * 1000000000ull
             / (uint64_t)freq.QuadPart;
#else
    pthread_mutex_lock(&s_hp_lock);
    uint64_t now=s_hp_on?s_hp_begin:hp_raw_ns(), result=now-s_hp_total;
    pthread_mutex_unlock(&s_hp_lock);
    return result;
#endif
}

void xbox_HostSleepNs(uint64_t ns)
{
    if (!ns)
        return;
#if defined(_WIN32) || defined(HITZ_LINUX)
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
    {
        static HOST_THREAD_LOCAL HANDLE timer;
        static HOST_THREAD_LOCAL int timer_failed;

        if (!timer && !timer_failed) {
            timer = CreateWaitableTimerExW(NULL, NULL,
                                           CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                           TIMER_ALL_ACCESS);
            timer_failed = !timer;
        }
        if (timer) {
            LARGE_INTEGER due;
            due.QuadPart = -(LONGLONG)((ns + 99u) / 100u);   /* relative, 100 ns */
            if (SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE) &&
                WaitForSingleObject(timer, INFINITE) == WAIT_OBJECT_0)
                return;
        }
        Sleep((DWORD)((ns + 999999u) / 1000000u));
    }
#else
    {
        struct timespec ts = { (time_t)(ns / 1000000000u),
                               (long)(ns % 1000000000u) };
        nanosleep(&ts, NULL);
    }
#endif
}

/* The timer thread's wakeable sleep. The deadline is the instant the
 * nanosleep would have ended at (the same clock, the same slop on both
 * hosts), so the vblank schedule keeps its edges; what changes is that
 * KeInsertQueueDpc can end it early. On Windows the high-resolution waitable
 * timer stays, with an auto-reset event beside it: an event signalled before
 * the wait stays signalled, which is the latch. POSIX latches it in a flag
 * under the condition variable's mutex. A wait that returns early for any
 * other reason (a spurious wake-up) costs the caller one pass, which it
 * handles anyway. */
#if defined(_WIN32) || defined(HITZ_LINUX)
static HANDLE s_timer_wake;             /* auto-reset */
static INIT_ONCE s_timer_wake_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK timer_wake_init(PINIT_ONCE once, PVOID param, PVOID *ctx)
{
    (void)once; (void)param; (void)ctx;
    s_timer_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    return TRUE;
}

void xbox_HostTimerSleepNs(uint64_t ns)
{
    static HOST_THREAD_LOCAL HANDLE timer;
    static HOST_THREAD_LOCAL int timer_failed;
    HANDLE hs[2];

    InitOnceExecuteOnce(&s_hp_once, hp_init, NULL, NULL);
    WaitForSingleObject(s_hp_resume, INFINITE);        /* held while paused */
    InitOnceExecuteOnce(&s_timer_wake_once, timer_wake_init, NULL, NULL);
    if (!ns || !s_timer_wake) {
        xbox_HostSleepNs(ns);
        return;
    }
    if (!timer && !timer_failed) {
        timer = CreateWaitableTimerExW(NULL, NULL,
                                       CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                       TIMER_ALL_ACCESS);
        timer_failed = !timer;
    }
    if (timer) {
        LARGE_INTEGER due;
        due.QuadPart = -(LONGLONG)((ns + 99u) / 100u);
        if (SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) {
            hs[0] = s_timer_wake;
            hs[1] = timer;
            WaitForMultipleObjects(2, hs, FALSE, INFINITE);
            return;
        }
    }
    WaitForSingleObject(s_timer_wake, (DWORD)((ns + 999999u) / 1000000u));
}

void xbox_HostTimerWake(void)
{
    InitOnceExecuteOnce(&s_timer_wake_once, timer_wake_init, NULL, NULL);
    if (s_timer_wake)
        SetEvent(s_timer_wake);
}
#else
static pthread_mutex_t s_timer_wake_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_timer_wake_cv;
static pthread_once_t s_timer_wake_once = PTHREAD_ONCE_INIT;
static int s_timer_wake_pending;

static void timer_wake_init(void)
{
#ifdef __APPLE__
    /* No pthread_condattr_setclock: the relative wait below is on the
     * monotonic clock already. */
    pthread_cond_init(&s_timer_wake_cv, NULL);
#else
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&s_timer_wake_cv, &a);
    pthread_condattr_destroy(&a);
#endif
}

void xbox_HostTimerSleepNs(uint64_t ns)
{
    pthread_mutex_lock(&s_hp_lock);
    while(s_hp_on)pthread_cond_wait(&s_hp_cv,&s_hp_lock);
    pthread_mutex_unlock(&s_hp_lock);
    pthread_once(&s_timer_wake_once, timer_wake_init);
    pthread_mutex_lock(&s_timer_wake_lock);
    if (ns && !s_timer_wake_pending) {
#ifdef __APPLE__
        struct timespec rel = { (time_t)(ns / 1000000000u),
                                (long)(ns % 1000000000u) };
        pthread_cond_timedwait_relative_np(&s_timer_wake_cv,
                                           &s_timer_wake_lock, &rel);
#else
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        ts.tv_sec += (time_t)(ns / 1000000000u);
        ts.tv_nsec += (long)(ns % 1000000000u);
        if (ts.tv_nsec >= 1000000000L) {
            ts.tv_sec += 1;
            ts.tv_nsec -= 1000000000L;
        }
        pthread_cond_timedwait(&s_timer_wake_cv, &s_timer_wake_lock, &ts);
#endif
    }
    s_timer_wake_pending = 0;
    pthread_mutex_unlock(&s_timer_wake_lock);
}

void xbox_HostTimerWake(void)
{
    pthread_once(&s_timer_wake_once, timer_wake_init);
    pthread_mutex_lock(&s_timer_wake_lock);
    s_timer_wake_pending = 1;
    pthread_cond_signal(&s_timer_wake_cv);
    pthread_mutex_unlock(&s_timer_wake_lock);
}
#endif

void xbox_HostTimerThreadInit(void)
{
#ifdef __APPLE__
    /* A 60 Hz period. The computation budget is generous because the timer
     * thread runs guest ISRs and DPCs between sleeps, and it is preemptible.
     * XNU demotes a real-time thread only after seconds of continuous work
     * past its budget, so a guest routine that spins on this thread can hold
     * a core for that long before the scheduler steps in. Refused (a
     * sandbox, a future macOS), the thread stays a normal one: the vblank
     * grid keeps its rate and only the wake-up jitter is the old one. */
    mach_timebase_info_data_t tb;
    thread_time_constraint_policy_data_t p;
    double per_ms;

    if (mach_timebase_info(&tb) != KERN_SUCCESS || !tb.numer)
        return;
    per_ms = 1e6 * (double)tb.denom / (double)tb.numer;
    p.period = (uint32_t)(per_ms * 1000.0 / 60.0);
    p.computation = (uint32_t)(per_ms * 2.0);
    p.constraint = (uint32_t)(per_ms * 8.0);
    p.preemptible = 1;
    {
        kern_return_t kr = thread_policy_set(
            pthread_mach_thread_np(pthread_self()), THREAD_TIME_CONSTRAINT_POLICY,
            (thread_policy_t)&p, THREAD_TIME_CONSTRAINT_POLICY_COUNT);
        if (kr != KERN_SUCCESS)
            fprintf(stderr, "[KERNEL] timer thread: time-constraint policy refused"
                    " (%d); vblank wake-ups may run late by a few ms\n", (int)kr);
    }
#endif
}
