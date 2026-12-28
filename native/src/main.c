/**
 * NHL Hitz 2003 - Recompiled Game Entry Point
 *
 * This is the Windows executable that hosts the recompiled game code.
 * It performs the following initialization sequence:
 *
 * 1. Load the original XBE file from disk
 * 2. Initialize the Xbox memory layout (map data sections to original VAs)
 * 3. Initialize the Xbox kernel replacement layer
 * 4. Initialize the kernel bridge (thunk table in Xbox memory)
 * 5. Set up game file paths for I/O redirection
 * 6. Initialize the stack pointer
 * 7. Install VEH crash handler for diagnostics
 * 8. Call the game's original entry point (recompiled)
 *
 * Customize this file for your game:
 *   - Set YOUR_GAME_ENTRY_POINT to the XBE entry point address
 *   - Set YOUR_GAME_XBE_PATH to where the XBE file lives
 *   - Set YOUR_GAME_DIR to the game data directory
 *   - Add any CRT global pre-initialization your game needs
 *   - Customize the VEH handler for game-specific crash diagnosis
 *
 * XBE Details (fill in from xbe_parser output):
 *   Title:       NHL Hitz 2003
 *   Title ID:    0x4D57000B
 *   Base addr:   0x00010000
 *   Entry point: 0x001C5F4E
 *   Code size:   ~2033 KB (.text)
 *   Sections:    12 (.text D3D D3DX XGRPH DSOUND WMADECXM WMADEC XPP .rdata .data DOLBY $$XTIMAGE)
 *   Kernel imports: 141
 */

#include <windows.h>
#include "hitz_defaults.h"
#include "hitz_home.h"   /* the data folder: %LOCALAPPDATA% or a portable install */
#include <dbghelp.h>
#include <stdio.h>
#include <io.h>        /* _dup2, _fileno: console output -> last_run.log */
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

/* Driver-recognized hybrid-laptop GPU requests. These must be exports of the EXE. */
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 1;

/* xboxrecomp runtime headers */
#include <xbox/xboxrecomp.h>

/*
 * If xboxrecomp.h is not an umbrella header in your setup, include
 * the individual headers directly:
 *
 * #include "kernel.h"
 * #include "xbox_memory_layout.h"
 * #include "d3d8_xbox.h"
 * #include "dsound_xbox.h"
 * #include "xinput_xbox.h"
 */

/* ── Global register state (defined in xbox_memory_layout.c) ── */

/* RECOMP_TLS is not optional here. The runtime defines these thread-local, and
 * a plain `extern` referencing a __declspec(thread) variable does not resolve
 * to the calling thread's copy -- it resolves to the image's TLS template. The
 * host side then writes g_esp somewhere the generated code never reads, so the
 * guest starts with every register at zero and faults immediately, having
 * apparently ignored the setup that visibly ran. */
extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp;
extern RECOMP_TLS uint32_t g_ebx, g_esi, g_edi;
extern RECOMP_TLS uint32_t g_seh_ebp;
/* x87 and SSE state. Global for the same reason the volatile GPRs are: one
 * guest routine can lift to several C functions, so a value written in one
 * body is read in the next. Defined in xbox_memory_layout.c like the rest of
 * the register file. */
extern RECOMP_TLS double g_fp_stack[8];
extern RECOMP_TLS int g_fp_top;
extern RECOMP_TLS uint16_t g_fp_control_word;
extern RECOMP_TLS uint32_t g_mxcsr;
extern RECOMP_TLS int g_fp_cmp;
extern RECOMP_TLS RecompXmm g_xmm0, g_xmm1, g_xmm2, g_xmm3;
extern RECOMP_TLS RecompXmm g_xmm4, g_xmm5, g_xmm6, g_xmm7;
extern ptrdiff_t g_xbox_mem_offset;

/* ── XBE Constants ─────────────────────────────────────────── */

/*
 * TODO: Set these from your xbe_parser output.
 * Run: py -3 -m tools.xbe_parser game/default.xbe
 */
#define YOUR_GAME_ENTRY_POINT   0x001C5F4E  /* XBE entry point VA */
#ifdef NHL_RELEASE
#define YOUR_GAME_XBE_PATH      "game_files\\default.xbe"
#define YOUR_GAME_DIR           "game_files"
static char s_player_save_dir[MAX_PATH];
static int player_init(void)
{
    char exe[MAX_PATH],base[MAX_PATH],cache[MAX_PATH],*slash;
    DWORD length;
    LPCH inherited,entry;
    /* Kept for process lifetime: Setup/uninstall must not remove open game files. */
    if(!CreateMutexA(NULL,FALSE,"Local\\NHLHitz2003Player"))return 0;
    length=GetModuleFileNameA(NULL,exe,sizeof exe);
    if(!length||length>=sizeof exe)return 0;
    slash=strrchr(exe,'\\');if(!slash)slash=strrchr(exe,'/');   /* '/' on Linux */
    if(!slash)return 0;
    *slash=0;if(!SetCurrentDirectoryA(exe))return 0;
#ifndef XRDBG
#ifndef HITZ_LINUX
    freopen("NUL","w",stdout);freopen("NUL","w",stderr);
#endif
    inherited=GetEnvironmentStringsA();
    if(inherited){
        for(entry=inherited;*entry;entry+=strlen(entry)+1)if(!strncmp(entry,"RECOMP_",7)){
            char name[128];size_t length=strcspn(entry,"=");
            if(length<sizeof name){memcpy(name,entry,length);name[length]=0;
                SetEnvironmentVariableA(name,NULL);_putenv_s(name,"");}
        }
        FreeEnvironmentStringsA(inherited);
    }
#else
    (void)inherited;(void)entry;
#endif
    length=hitz_base_a(base,sizeof base);
    if(!length||length>MAX_PATH-64)return 0;
    strcat(base,"\\NHLHitz2003");
    if(!CreateDirectoryA(base,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)return 0;
    snprintf(s_player_save_dir,sizeof s_player_save_dir,"%s\\SaveData",base);
#if defined(HITZ_LINUX) && !defined(XRDBG)
    {   /* Linux: no "NUL" device (it made a file of that name); the output goes to
         * <data>/last_run.log as in the development build, the previous run kept as
         * last_run.prev.log, unbuffered so a hang or crash still leaves its last lines.
         * DXVK writes its own logs beside it. */
        char lp[MAX_PATH],prev[MAX_PATH];FILE *t;
        snprintf(lp,sizeof lp,"%s\\last_run.log",base);
        setenv("DXVK_LOG_LEVEL","debug",0);   /* bring-up: DXVK's detail in its own log beside ours */
        snprintf(prev,sizeof prev,"%s\\last_run.prev.log",base);
        MoveFileExA(lp,prev,MOVEFILE_REPLACE_EXISTING);
        t=fopen(lp,"w");if(t)fclose(t);
        freopen(lp,"a",stdout);freopen(lp,"a",stderr);
        setvbuf(stdout,NULL,_IONBF,0);setvbuf(stderr,NULL,_IONBF,0);
        if(!getenv("DXVK_LOG_PATH")){
            char dl[MAX_PATH],*c;snprintf(dl,sizeof dl,"%s",base);
            for(c=dl;*c;c++)if(*c=='\\')*c='/';
            setenv("DXVK_LOG_PATH",dl,1);
        }
        printf("[linux] data folder: %s\n",base);
    }
#endif
    snprintf(cache,sizeof cache,"%s\\shadercache",base);
    _putenv_s("RECOMP_D3D11_SHADERCACHE_DIR",cache);
    return 1;
}
#else
#define YOUR_GAME_XBE_PATH      "game\\default.xbe"
#define YOUR_GAME_DIR            "game"
#endif

/* ── Forward declarations ──────────────────────────────────── */

static BOOL load_xbe(const char *path, void **out_data, size_t *out_size);

/* Recompiled entry point (generated by recomp pipeline) */
extern void xbe_entry_point(void);

/* ── VEH crash handler ─────────────────────────────────────── */

/*
 * Vectored Exception Handler for crash diagnostics.
 *
 * When the recompiled game hits an access violation, this handler prints
 * the faulting address, all Xbox register values, and a native stack trace.
 * This is your primary debugging tool during bring-up.
 *
 * Customize this for your game:
 *   - Add game-specific address checks (GPU register probes, etc.)
 *   - Add dumps of game-specific globals (heap handles, state flags)
 *   - Add SEH simulation if your game uses __try/__except
 */
/* Name the guest function a fault happened in, and recover the call chain.
 *
 * Recompiled code faults as ordinary native code, so the exception record
 * carries a host RIP and nothing else -- there is no guest program counter to
 * report, and the host address changes every build. Two things recover the
 * guest view:
 *
 *   - every generated function is a real symbol in the image (sub_005A03C0
 *     and so on), so the linker's PDB already maps host address back to guest
 *     function. dbghelp turns an anonymous RIP into that name.
 *
 *   - every lifted call pushes its guest return address onto the guest stack
 *     before jumping, so the stack still holds the chain. Scanning up from esp
 *     for values inside the code sections recovers it.
 *
 * ponytail: the stack scan is a scan, not a frame walk -- these are FPO frames
 * with no reliable ebp chain, so there is nothing to walk. It over-reports,
 * since addresses from returned-from calls linger below esp, but naming the
 * guest function is the whole question at a fault.
 *
 * Requires linking dbghelp and keeping the .pdb beside the .exe.
 */
#ifndef HITZ_PLAYER_BUILD
static void print_guest_context(void *rip)
{
    /* SYMBOL_INFO is variable-length: the name is written past the struct, so
     * it must be over-allocated with MaxNameLen set to the slack. */
    char buf[sizeof(SYMBOL_INFO) + 256];
    SYMBOL_INFO *sym = (SYMBOL_INFO *)buf;
    DWORD64 disp = 0;

    memset(buf, 0, sizeof(buf));
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 255;
    if (SymFromAddr(GetCurrentProcess(), (DWORD64)(uintptr_t)rip, &disp, sym))
        fprintf(stderr, "  in %s+0x%llX\n",
                sym->Name, (unsigned long long)disp);

    if (g_xbox_mem_offset && g_esp) {
        const uint32_t *sp =
            (const uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp);
        int shown = 0, i;
        fprintf(stderr, "  guest stack (return addresses, innermost first):\n");
        for (i = 0; i < 256 && shown < 24; i++) {
            uint32_t v = sp[i];
            if (v > g_xbox_code_lo && v < g_xbox_code_hi) {
                fprintf(stderr, "    [esp+%-4d] 0x%08X\n", i * 4, v);
                shown++;
            }
        }
        /* When the frame is gone, say so, and fall back on what is left.
         *
         * A fault inside a block copy leaves no return address in range: the
         * copy is a host memmove and its caller's frame is further up than
         * this reaches. Worse, a copy that ran past its buffer overwrites the
         * stack itself, so the list comes out empty exactly when it is most
         * needed -- and an empty list under a promising heading reads like
         * "nothing to see" rather than "the evidence is destroyed". */
        if (!shown)
            fprintf(stderr, "    (no return addresses in range)\n");

        /* Everything below only pays for itself when the scan came back
         * empty. A crash where the chain was recovered already says what
         * happened, and burying that under another twenty lines makes the
         * common report worse to read. */
        if (!shown) {
            uint32_t k;

            /* The indirect-call history, which the stack cannot overwrite.
             * recomp_manual.c prints this too, but only from
             * recomp_icall_fail_log -- a page fault inside a block copy
             * never reaches that path, and this is the same information by
             * the route the fault actually took.
             *
             * Declared here rather than included: main.c does not pull in
             * recomp_types.h, and recomp_manual.c spells it the same way. */
            extern volatile uint32_t g_icall_trace[16];
            extern volatile uint32_t g_icall_trace_idx;

            fprintf(stderr, "  recent ICALL targets:");
            for (k = 0; k < 16; k++)
                fprintf(stderr, " %08X",
                        g_icall_trace[(g_icall_trace_idx + k) & 15]);
            fprintf(stderr, "\n");

            /* The frame unfiltered. The pointers and lengths handed to
             * whatever faulted live here and look nothing like code, so the
             * filter above drops exactly what is wanted. On the crash this
             * was written for, one of these words was the end of the mapped
             * RAM mirror -- which is what identified the fault as a copy
             * running off its buffer rather than a stray pointer. */
            for (i = 0; i < 20; i++)
                fprintf(stderr, "    raw[esp+%-4d] 0x%08X\n", i * 4, sp[i]);
        }
    }
}

#endif /* !HITZ_PLAYER_BUILD */

/* The emulated APU.
 *
 * Two entry points that had no callers anywhere in the tree. apu_mmio_hook.c
 * documents apu_hook_handle_mmio as "called from VEH in main.c" and no main.c
 * called it; apu_decode_and_handle's first line is `if (!g_apu_state) return
 * false` and nothing assigned g_apu_state. So with RECOMP_AC97_READY set the
 * APU's registers were unmapped to be trapped, and every trap was then
 * declined and surfaced as an access violation on the first register
 * DirectSound touched. The VEH below now reaches apu_hook_handle_mmio
 * through the toolkit's xbox_VehMmioFault.
 *
 * Declared rather than included so this does not depend on src/apu being on
 * the include path. */
typedef struct MCPXAPUState MCPXAPUState;
extern MCPXAPUState *mcpx_apu_init_standalone(uint8_t *ram_ptr);
extern MCPXAPUState *g_apu_state;

#ifndef HITZ_PLAYER_BUILD
/* RECOMP_HANG_DUMP=<secs>: once, that long after start, print every thread's
 * host stack (symbolised from the PDB) and carry on. Meant for hangs where the
 * guest's own watchdog only sees the guest thread. */
#include <tlhelp32.h>
static DWORD WINAPI hang_dump_thread(LPVOID arg)
{
    DWORD secs = (DWORD)(uintptr_t)arg, me = GetCurrentThreadId(), pid = GetCurrentProcessId();
    HANDLE snap, proc = GetCurrentProcess();
    THREADENTRY32 te;
    Sleep(secs * 1000u);
    snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    te.dwSize = sizeof te;
    fprintf(stderr, "[HANGDUMP] after %lu s\n", (unsigned long)secs);
    if (Thread32First(snap, &te)) do {
        HANDLE th; CONTEXT c; STACKFRAME64 sf; int n;
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == me) continue;
        th = OpenThread(THREAD_ALL_ACCESS, FALSE, te.th32ThreadID);
        if (!th) continue;
        SuspendThread(th);
        memset(&c, 0, sizeof c); c.ContextFlags = CONTEXT_FULL;
        if (GetThreadContext(th, &c)) {
            memset(&sf, 0, sizeof sf);
            sf.AddrPC.Offset = c.Rip; sf.AddrPC.Mode = AddrModeFlat;
            sf.AddrFrame.Offset = c.Rbp; sf.AddrFrame.Mode = AddrModeFlat;
            sf.AddrStack.Offset = c.Rsp; sf.AddrStack.Mode = AddrModeFlat;
            fprintf(stderr, "[HANGDUMP] thread %lu:", (unsigned long)te.th32ThreadID);
            for (n = 0; n < 14; n++) {
                char buf[sizeof(SYMBOL_INFO) + 128]; SYMBOL_INFO *s = (SYMBOL_INFO *)buf;
                memset(buf, 0, sizeof buf); s->SizeOfStruct = sizeof(SYMBOL_INFO); s->MaxNameLen = 127;
                if (SymFromAddr(proc, sf.AddrPC.Offset, NULL, s)) fprintf(stderr, " %s", s->Name);
                else fprintf(stderr, " %llx", (unsigned long long)sf.AddrPC.Offset);
                if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, proc, th, &sf, &c, NULL,
                                 SymFunctionTableAccess64, SymGetModuleBase64, NULL)) break;
            }
            fprintf(stderr, "\n");
        }
        ResumeThread(th);
        CloseHandle(th);
    } while (Thread32Next(snap, &te));
    CloseHandle(snap);
    fflush(stderr);
    return 0;
}

static void dump_crash_guest_ram(void)
{
    const char *path = getenv("RECOMP_CRASH_GUEST_DUMP");
    static LONG dumping;
    FILE *out;
    unsigned char block[65536];
    uint32_t va;
    if (!path || !*path || !g_xbox_mem_offset || InterlockedExchange(&dumping, 1)) return;
    out = fopen(path, "wb");
    if (!out) return;
    for (va = 0; va < 64u * 1024u * 1024u; va += sizeof block) {
        SIZE_T got = 0;
        memset(block, 0, sizeof block);
        ReadProcessMemory(GetCurrentProcess(), (const void *)((uintptr_t)g_xbox_mem_offset + va),
                          block, sizeof block, &got);
        if (fwrite(block, 1, sizeof block, out) != sizeof block) break;
    }
    fclose(out);
    fprintf(stderr, "[CRASH] guest RAM snapshot: %s\n", path);
}

#endif /* !HITZ_PLAYER_BUILD */

#ifdef HITZ_LINUX
#include <signal.h>
#include <ucontext.h>
#include <dlfcn.h>
#include <execinfo.h>
#include <sys/prctl.h>
/* Linux: trapped hardware registers (APU, USB OHCI) fault into the toolkit's decoder, as upstream's
 * main_linux.c does; anything else falls through to the default action (a core dump). */
extern int xbox_PosixMmioFault(void *, uintptr_t);
static void linux_fault(int sig, siginfo_t *info, void *ctx)
{
    struct sigaction dfl;
    if ((sig == SIGSEGV || sig == SIGBUS) && xbox_PosixMmioFault(ctx, (uintptr_t)info->si_addr)) return;
    fprintf(stderr, "[CRASH] signal %d at %p\n", sig, info ? info->si_addr : NULL);
    {   /* where: the faulting instruction, the return address on top of the stack (the caller,
         * when a NULL function pointer was called), the program's load base, then a backtrace */
        ucontext_t *uc = (ucontext_t *)ctx;
        uintptr_t rip = uc ? (uintptr_t)uc->uc_mcontext.gregs[REG_RIP] : 0;
        uintptr_t rsp = uc ? (uintptr_t)uc->uc_mcontext.gregs[REG_RSP] : 0;
        uintptr_t ret = rsp ? *(uintptr_t *)rsp : 0;
        Dl_info di; void *bt[48]; int n;
        memset(&di, 0, sizeof di); dladdr((void *)linux_fault, &di);
        fprintf(stderr, "[CRASH] rip=%p top-of-stack=%p exe base=%p\n", (void *)rip, (void *)ret, di.dli_fbase);
        if (ret && dladdr((void *)ret, &di))
            fprintf(stderr, "[CRASH] caller: %s+0x%lx (%s)\n", di.dli_sname ? di.dli_sname : "?",
                    (unsigned long)(ret - (uintptr_t)(di.dli_saddr ? di.dli_saddr : di.dli_fbase)), di.dli_fname ? di.dli_fname : "?");
        {   /* the thread, the registers, and the stack's words with what each points into */
            char tn[32] = "?"; FILE *mf;
            static const char *rn[] = {"r8","r9","r10","r11","r12","r13","r14","r15","rdi","rsi","rbp","rbx","rdx","rax","rcx","rsp","rip"};
            prctl(PR_GET_NAME, tn, 0, 0, 0);
            fprintf(stderr, "[CRASH] thread \"%s\"\n", tn);
            if (uc) for (int r = 0; r < 17; r++) fprintf(stderr, "[CRASH]  %s=%016llx%s", rn[r],
                    (unsigned long long)uc->uc_mcontext.gregs[r], (r % 4 == 3) ? "\n" : "");
            fprintf(stderr, "\n");
            for (int w = 0; rsp && w < 32; w++) {
                uintptr_t v = ((uintptr_t *)rsp)[w];
                memset(&di, 0, sizeof di);
                if (v > 0x10000 && dladdr((void *)v, &di) && di.dli_fname)
                    fprintf(stderr, "[CRASH]  [rsp+%02x] %016lx %s+0x%lx (%s)\n", w * 8, (unsigned long)v,
                            di.dli_sname ? di.dli_sname : "?",
                            (unsigned long)(v - (uintptr_t)(di.dli_saddr ? di.dli_saddr : di.dli_fbase)), di.dli_fname);
                else fprintf(stderr, "[CRASH]  [rsp+%02x] %016lx\n", w * 8, (unsigned long)v);
            }
            if ((mf = fopen("/proc/self/maps", "r"))) {   /* the regions holding the stack and its first word */
                char line[512];
                while (fgets(line, sizeof line, mf)) {
                    unsigned long a, b;
                    if (sscanf(line, "%lx-%lx", &a, &b) == 2 && ((rsp >= a && rsp < b) || (ret >= a && ret < b)))
                        fprintf(stderr, "[CRASH]  map %s", line);
                }
                fclose(mf);
            }
        }
        n = backtrace(bt, 48);
        for (int i = 0; i < n; i++) {
            memset(&di, 0, sizeof di);
            if (dladdr(bt[i], &di))
                fprintf(stderr, "[CRASH]  #%d %p %s+0x%lx (%s)\n", i, bt[i], di.dli_sname ? di.dli_sname : "?",
                        (unsigned long)((uintptr_t)bt[i] - (uintptr_t)(di.dli_saddr ? di.dli_saddr : di.dli_fbase)),
                        di.dli_fname ? di.dli_fname : "?");
            else fprintf(stderr, "[CRASH]  #%d %p\n", i, bt[i]);
        }
    }
    fflush(stderr);
    memset(&dfl, 0, sizeof dfl); dfl.sa_handler = SIG_DFL; sigaction(sig, &dfl, NULL);
    raise(sig);
}
static void install_fault_handler(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = linux_fault; sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); sigaction(SIGILL, &sa, NULL); sigaction(SIGABRT, &sa, NULL);
}
#else
static LONG CALLBACK veh_handler(PEXCEPTION_POINTERS ep)
{
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        uintptr_t fault_addr = ep->ExceptionRecord->ExceptionInformation[1];

        /* Trapped hardware registers (APU, USB OHCI) -> their models.
         *
         * The other half of RECOMP_AC97_READY: reporting the codec ready is
         * what lets DirectSoundCreate past its first gate, and from there it
         * drives the APU directly, so the registers have to fault to be seen.
         * "Handled" means the access was decoded and the instruction stepped
         * over, so execution resumes instead of unwinding. */
        if (xbox_VehMmioFault(ep))
            return EXCEPTION_CONTINUE_EXECUTION;

#ifndef HITZ_PLAYER_BUILD
        fprintf(stderr, "[CRASH] Access violation at RIP=0x%llX, fault addr=0x%llX (%s)\n",
            (unsigned long long)ep->ContextRecord->Rip,
            (unsigned long long)fault_addr,
            ep->ExceptionRecord->ExceptionInformation[0] ? "write" : "read");
        fprintf(stderr, "  Xbox regs: eax=0x%08X ecx=0x%08X edx=0x%08X esp=0x%08X\n",
            g_eax, g_ecx, g_edx, g_esp);
        fprintf(stderr, "  Xbox regs: ebx=0x%08X esi=0x%08X edi=0x%08X\n",
            g_ebx, g_esi, g_edi);
        fprintf(stderr, "  Xbox VA of fault: 0x%08X\n",
            (uint32_t)(fault_addr - (uintptr_t)g_xbox_mem_offset));
        print_guest_context((void *)ep->ContextRecord->Rip);
        dump_crash_guest_ram();

        /*
         * TODO: Add game-specific diagnostics here. Examples:
         *
         * Dump CRT heap handle:
         *   uint32_t heap = *(uint32_t *)((uint8_t *)g_xbox_mem_offset + HEAP_HANDLE_VA);
         *   fprintf(stderr, "  CRT heap handle: 0x%08X\n", heap);
         *
         * Dump game state:
         *   uint32_t state = *(uint32_t *)((uint8_t *)g_xbox_mem_offset + GAME_STATE_VA);
         *   fprintf(stderr, "  Game state: %u\n", state);
         */

        {   /* the calling chain with each module's name, system DLLs too (unwound from the fault) */
            CONTEXT c = *ep->ContextRecord;
            int i;
            fprintf(stderr, "  Thread %lu, calls:\n", GetCurrentThreadId());
            for (i = 0; i < 24 && c.Rip; i++) {
                DWORD64 base = 0, frame = 0;
                PVOID hd = NULL;
                HMODULE m = NULL;
                char name[MAX_PATH] = "?", *sl;
                PRUNTIME_FUNCTION rf;
                if (GetModuleHandleExA(6 /* from address, no reference */, (LPCSTR)(uintptr_t)c.Rip, &m)) GetModuleFileNameA(m, name, sizeof name);
                sl = strrchr(name, '\\');
                fprintf(stderr, "    %s+0x%llX\n", sl ? sl + 1 : name, (unsigned long long)(c.Rip - (uintptr_t)m));
                rf = RtlLookupFunctionEntry(c.Rip, &base, NULL);
                if (!rf) { if (!c.Rsp) break; c.Rip = *(DWORD64 *)(uintptr_t)c.Rsp; c.Rsp += 8; continue; }
                RtlVirtualUnwind(0, base, c.Rip, rf, &c, &hd, &frame, NULL);
            }
            fflush(stderr);
        }

        /* Print native stack return addresses for debugging */
        {
            uintptr_t *sp = (uintptr_t *)ep->ContextRecord->Rsp;
            fprintf(stderr, "  Native stack (first 8 return addrs):\n");
            for (int i = 0; i < 64 && sp[i]; i++) {
                if (sp[i] >= 0x140000000ULL && sp[i] < 0x150000000ULL) {
                    fprintf(stderr, "    [%d] 0x%llX\n", i, (unsigned long long)sp[i]);
                }
            }
        }
        fflush(stderr);
#endif
    }

    return EXCEPTION_CONTINUE_SEARCH;
}
#endif /* HITZ_LINUX */

#ifdef XRDBG
/* xrdbg (hitz_debug.c), on a fatal exception: the guest registers and the
 * call chain. veh_handler has already printed its [CRASH] block for an access
 * violation; this also covers the other fatal paths (abort, bad CRT
 * parameter, non-AV exceptions). Plain reads and fprintf only. */
void hitz_crash_context(PEXCEPTION_POINTERS ep)
{
    fprintf(stderr, "  Xbox regs: eax=0x%08X ecx=0x%08X edx=0x%08X esp=0x%08X\n", g_eax, g_ecx, g_edx, g_esp);
    fprintf(stderr, "  Xbox regs: ebx=0x%08X esi=0x%08X edi=0x%08X\n", g_ebx, g_esi, g_edi);
    if (ep && ep->ExceptionRecord)
        print_guest_context(ep->ExceptionRecord->ExceptionAddress);
}

extern void hitz_debug_init(void);
#endif

/* ── WinMain ───────────────────────────────────────────────── */

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                   LPSTR lpCmdLine, int nCmdShow)
{
    void *xbe_data = NULL;
    size_t xbe_size = 0;

    (void)hInstance;
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

#ifndef HITZ_LINUX
    {   /* Per-monitor DPI awareness, before any window exists. Unaware, a 1920x1200 panel at 150%
         * scaling reported 1280x800: "fullscreen" was a 1280x800 image Windows stretched (soft),
         * and render-scale defaults were picked for the wrong height. Loaded at run time so the
         * exe still starts on Windows versions without these calls. */
        typedef BOOL (WINAPI *set_ctx_fn)(HANDLE);
        HMODULE u32 = GetModuleHandleA("user32.dll");
        set_ctx_fn set_ctx = u32 ? (set_ctx_fn)(void *)GetProcAddress(u32, "SetProcessDpiAwarenessContext") : NULL;
        if (!set_ctx || !set_ctx((HANDLE)(intptr_t)-4 /* PER_MONITOR_AWARE_V2 */))
            SetProcessDPIAware();
    }
#endif

#ifdef NHL_RELEASE
    if(!player_init()){
        MessageBoxA(NULL,"The game could not open its installation or your local data folder.","NHL Hitz 2003",MB_ICONERROR);
        return 1;
    }
#endif

#ifdef XRDBG
    /* Debug-kit build: first, before anything prints -- stdout and stderr go
     * to %LOCALAPPDATA%\NHLHitz2003\debug\session_*.log from here on. */
    hitz_debug_init();
#endif

#if !defined(XRDBG) && !defined(NHL_RELEASE)
    {   /* Output that would go to a console window (play.bat's "start") goes to
         * %LOCALAPPDATA%\NHLHitz2003\last_run.log instead. Console writes are slow, and
         * the boot's unbuffered logging through them shifted the timing of the
         * emulated USB pad's enumeration enough that the game missed the controller
         * for the whole session; launches with output redirected to a file never
         * did. A redirected launch (2> file, a pipe) keeps its own destination. */
        HANDLE eh = GetStdHandle(STD_ERROR_HANDLE);
        DWORD ft = (eh && eh != INVALID_HANDLE_VALUE) ? GetFileType(eh) : FILE_TYPE_UNKNOWN;
        char lp[MAX_PATH];
        DWORD n = hitz_base_a(lp, sizeof lp);
        if ((ft == FILE_TYPE_CHAR || ft == FILE_TYPE_UNKNOWN) && n && n < sizeof lp - 40) {
            strcat(lp, "\\NHLHitz2003");
            CreateDirectoryA(lp, NULL);
            strcat(lp, "\\last_run.log");
            {   /* the previous session's log is kept as last_run.prev.log (a relaunch used to wipe
                 * the evidence of a bug); then emptied, and both streams append (each write lands
                 * at the end, so they interleave) */
                char prev[MAX_PATH];
                FILE *t;
                strcpy(prev, lp);
                strcpy(prev + strlen(prev) - 4, ".prev.log");
                MoveFileExA(lp, prev, MOVEFILE_REPLACE_EXISTING);
                t = fopen(lp, "w");
                if (t) fclose(t);
                freopen(lp, "a", stdout);
                freopen(lp, "a", stderr);
            }
        }
    }
    /* Unbuffered output for immediate visibility during debugging. The debug
     * kit sets up both streams itself (and has written to them already, after
     * which the CRT does not allow re-buffering). */
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
#endif

    printf("=== NHL Hitz 2003 - Static Recompilation ===\n");
    printf("Loading XBE...\n");

    /* Install VEH handler (first handler in chain) */
    /* Load symbols up front rather than from inside the handler: at fault
     * time the process is already in a bad way, and SymInitialize
     * allocates. Failure is not fatal -- the handler prints no name. */
#ifndef HITZ_PLAYER_BUILD
    SymSetOptions(SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME);
    SymInitialize(GetCurrentProcess(), NULL, TRUE);
#endif
#ifdef HITZ_LINUX
    install_fault_handler();
#else
    AddVectoredExceptionHandler(1, veh_handler);
#endif
#ifndef HITZ_PLAYER_BUILD
    if (getenv("RECOMP_HANG_DUMP")) CreateThread(NULL, 0, hang_dump_thread, (LPVOID)(uintptr_t)atoi(getenv("RECOMP_HANG_DUMP")), 0, NULL);

#endif

    /* Step 1: Load XBE */
    if (!load_xbe(YOUR_GAME_XBE_PATH, &xbe_data, &xbe_size)) {
        MessageBoxA(NULL, "Failed to load default.xbe.\n"
#ifdef NHL_RELEASE
                    "Run Setup to import your NHL Hitz 2003 USA disc image or game folder.",
#else
                    "Place the game files in the 'game' subdirectory.",
#endif
                    "Recomp", MB_ICONERROR);
        return 1;
    }
    printf("XBE loaded: %zu bytes\n", xbe_size);

    /* Xbox D3D submits NV2A pushbuffers directly. Enable the hardware models
     * before memory layout initialization starts their polling threads. */
    if (!getenv("RECOMP_PB_EXEC")) _putenv_s("RECOMP_PB_EXEC", "1");
    if (!getenv("RECOMP_PB_WALK")) _putenv_s("RECOMP_PB_WALK", "segment");
    if (!getenv("RECOMP_AC97_READY")) _putenv_s("RECOMP_AC97_READY", "1");
    if (!getenv("RECOMP_USB")) _putenv_s("RECOMP_USB", "1");
    if (!getenv("RECOMP_TITLE_KEVENTS")) _putenv_s("RECOMP_TITLE_KEVENTS", "1");
    if (!getenv("RECOMP_KEYBOARD")) _putenv_s("RECOMP_KEYBOARD", "1");
    if (!getenv("RECOMP_INPUT_BACKEND")) {   /* [input] backend = sdl (default: SDL3, up to 8 pads) | xinput */
        char ini[MAX_PATH], be[16];
        DWORD n = hitz_base_a(ini, MAX_PATH);
        if (n && n < MAX_PATH - 40) {
            strcat(ini, "\\NHLHitz2003\\settings.ini");
            GetPrivateProfileStringA("input", "backend", "sdl", be, sizeof be, ini);
            _putenv_s("RECOMP_INPUT_BACKEND", be);
        }
    }
    if (!getenv("RECOMP_PAD_JOIN")) {   /* [input] join = 1 (default: a controller joins on its first button press) | 0 (on connect) */
        char ini[MAX_PATH];
        DWORD n = hitz_base_a(ini, MAX_PATH);
        if (n && n < MAX_PATH - 40) {
            strcat(ini, "\\NHLHitz2003\\settings.ini");
            _putenv_s("RECOMP_PAD_JOIN", GetPrivateProfileIntA("input", "join", 1, ini) ? "1" : "0");
        }
    }
    /* The one-CPU dispatch gate: without it DSOUND's ISR runs beside its DPC
     * and the DPC's voice-list walk on the timer thread runs for seconds,
     * which also stops the vblank tick -- 5/10 s in-match freezes. Two match
     * runs with it on: 0 freezes vs 22 without (STATUS.md). */
    if (!getenv("RECOMP_DISPATCH_GATE")) _putenv_s("RECOMP_DISPATCH_GATE", "1");
    /* Read-only extracted disc assets use the host cache; saves/writes keep
     * their requested flags. Byte/EOF tests and gameplay read timing verified. */
    if (!getenv("RECOMP_DISC_BUFFERED")) _putenv_s("RECOMP_DISC_BUFFERED", "1");
    if (!getenv("RECOMP_VBLANK")) _putenv_s("RECOMP_VBLANK", "paced");
    if (!getenv("RECOMP_D3D11")) _putenv_s("RECOMP_D3D11", "1");
    if (getenv("RECOMP_D3D11")[0] == '1') {
        /* This title reuses texture/vertex storage before the asynchronous
         * renderer consumes it. Synchronous submission preserves lifetime. */
        if (!getenv("RECOMP_GFX_THREAD")) _putenv_s("RECOMP_GFX_THREAD", "0");
        _putenv_s("RECOMP_FB_WINDOW", "");
        if (!getenv("RECOMP_FLIP_PACING")) _putenv_s("RECOMP_FLIP_PACING", "0");
        /* Frame rate and VSync come from settings.ini (F1) in every build. Development builds
         * used to force RECOMP_PRESENT_HZ=0 (uncapped) and VSync off here, which overrode the
         * player's choice; uncapped presentation also breaks the game's screen timers (the boot
         * and menu screens linger for a random 20-60 s). Set the variables to profile uncapped. */
        if (!getenv("RECOMP_D3D11_RC")) _putenv_s("RECOMP_D3D11_RC", "1");
        if (!getenv("RECOMP_D3D11_GPUVS")) _putenv_s("RECOMP_D3D11_GPUVS", "1");
        /* FFP math is verified against the CPU reference. Unsupported batches
         * keep the CPU path; shader compilation can run on a worker while
         * that same fallback renders, without delaying the frame. */
        if (!getenv("RECOMP_GPU_FFP")) _putenv_s("RECOMP_GPU_FFP", "1");
        if (!getenv("RECOMP_D3D11_GPUVS_ASYNC")) _putenv_s("RECOMP_D3D11_GPUVS_ASYNC", "1");
        /* 2,369 runtime texture comparisons matched the scalar decoder.
         * Cache compiled bytecode so repeat visits avoid D3DCompile hitches. */
        if (!getenv("RECOMP_TEXDEC_FAST")) _putenv_s("RECOMP_TEXDEC_FAST", "1");
        if (!getenv("RECOMP_D3D11_SHADERCACHE")) _putenv_s("RECOMP_D3D11_SHADERCACHE", "1");
        if (!getenv("RECOMP_SHADER_PREWARM")) _putenv_s("RECOMP_SHADER_PREWARM", "1");
        /* Hardware binding/readback tests and same-match crossover verified. */
        if (!getenv("RECOMP_D3D11_STATECACHE")) _putenv_s("RECOMP_D3D11_STATECACHE", "1");
        if (!getenv("RECOMP_D3D11_CONSTCACHE")) _putenv_s("RECOMP_D3D11_CONSTCACHE", "1");
#ifdef XRDBG
        if (!getenv("RECOMP_RENDER_PROGRESS")) _putenv_s("RECOMP_RENDER_PROGRESS", "1");
        if (!getenv("RECOMP_KERNEL_SUMMARY")) _putenv_s("RECOMP_KERNEL_SUMMARY", "1");
        if (!getenv("RECOMP_READ_LOG")) _putenv_s("RECOMP_READ_LOG", "1");
        if (!getenv("RECOMP_FB_PROBE")) _putenv_s("RECOMP_FB_PROBE", "1");
#else
        if (!getenv("RECOMP_RENDER_PROGRESS")) _putenv_s("RECOMP_RENDER_PROGRESS", "0");
        if (!getenv("RECOMP_KERNEL_SUMMARY")) _putenv_s("RECOMP_KERNEL_SUMMARY", "0");
        if (!getenv("RECOMP_READ_LOG")) _putenv_s("RECOMP_READ_LOG", "0");
        if (!getenv("RECOMP_FB_PROBE")) _putenv_s("RECOMP_FB_PROBE", "0");
#endif
        if (!getenv("RECOMP_PB_BULK")) _putenv_s("RECOMP_PB_BULK", "1");
        if (!getenv("RECOMP_D3D11_SHAREZ")) _putenv_s("RECOMP_D3D11_SHAREZ", "1");
        if (!getenv("RECOMP_NV_BLIT")) _putenv_s("RECOMP_NV_BLIT", "1");
        if (!getenv("RECOMP_INLINE_SHORTFIX")) _putenv_s("RECOMP_INLINE_SHORTFIX", "1");
        if (!getenv("RECOMP_INLINE_FFP")) _putenv_s("RECOMP_INLINE_FFP", "1");
    }

    /* Step 2: Initialize Xbox memory layout */
    printf("Initializing Xbox memory layout...\n");
    if (!xbox_MemoryLayoutInit(xbe_data, xbe_size)) {
        MessageBoxA(NULL, "Failed to initialize Xbox memory layout.\n"
                    "The required virtual address range may be unavailable.",
                    "Recomp", MB_ICONERROR);
        free(xbe_data);
        return 1;
    }

    g_xbox_mem_offset = xbox_GetMemoryOffset();
    printf("Xbox memory mapped. Offset: 0x%llX\n", (unsigned long long)g_xbox_mem_offset);

    /* Bring up the emulated APU.
     *
     * Gated on the same variable that unmaps its registers, because the two
     * halves are useless apart: a trap with no model declines every access,
     * and a model nothing traps into never sees a register. The APU walks
     * Xbox physical RAM to find voice buffers, so it gets the guest RAM
     * base. */
    if (getenv("RECOMP_AC97_READY")) {
        g_apu_state = mcpx_apu_init_standalone((uint8_t *)xbox_GetMemoryBase());
        fprintf(stderr, "[BOOT] emulated APU %s\n",
                g_apu_state ? "up" : "FAILED to initialise");
    }

    {
        extern void xbox_OhciInit(void);
        xbox_OhciInit();
    }
    if (getenv("RECOMP_D3D11")[0] == '1') {
        extern void backend_d3d11_register(void);
        backend_d3d11_register();
    }

    /* Step 3: Initialize Xbox kernel */
    printf("Initializing Xbox kernel replacement...\n");
    xbox_kernel_init();

    /* Step 4: Set game directory for file I/O path translation */
    {
        extern void xbox_path_init(const char *game_dir, const char *save_dir);
#ifdef NHL_RELEASE
        xbox_path_init(YOUR_GAME_DIR,s_player_save_dir);
#else
        xbox_path_init(YOUR_GAME_DIR, "../runtime/SaveData");
#endif
    }

    /* Step 5: Initialize kernel bridge (thunk table in Xbox memory) */
    printf("Initializing kernel bridge...\n");
    xbox_kernel_bridge_init();

    /* Step 6: Initialize stack */
    g_esp = XBOX_STACK_TOP;

    /*
     * TODO: Pre-initialize CRT globals if needed.
     *
     * Many Xbox games use the MSVC CRT. The CRT's __heap_init sets up a
     * heap descriptor at a game-specific address. You may need to
     * pre-initialize __active_heap to avoid small-block heap issues:
     *
     *   uint32_t *active_heap = (uint32_t *)((uint8_t *)g_xbox_mem_offset + ACTIVE_HEAP_VA);
     *   *active_heap = 1;  // 1 = system heap (HeapAlloc), avoids SBH init
     *
     * Find ACTIVE_HEAP_VA by searching the disassembly for __heap_init
     * or by looking for the CRT's __active_heap global in the data section.
     */

    printf("\n=== Initialization complete ===\n");
    printf("Entry point: 0x%08X\n", YOUR_GAME_ENTRY_POINT);
    printf("ESP: 0x%08X\n", g_esp);

    /* Build the flat dispatch table before the guest runs.
     *
     * Without this recomp_lookup falls back to a binary search over the
     * whole function table -- roughly log2(n) branches on *every*
     * indirect call, which for a 45,000-function C++ title is about 16
     * every time the game goes through a vtable. Half-Life 2 spent most
     * of its static initialisation inside recomp_lookup for exactly this
     * reason, and it read as a hang.
     *
     * Optional by design: if the allocation fails the search still works,
     * so a failure is worth one line and not a fatal error. */
    extern int recomp_dispatch_init(void);
    if (!recomp_dispatch_init())
        fprintf(stderr, "[BOOT] flat dispatch unavailable; "
                        "indirect calls will use the binary search\n");

    /* Arm the hang watchdog. Does nothing unless RECOMP_WATCHDOG_SECS is set,
     * and must be called from this thread -- the guest registers it samples are
     * thread-local, so it has to be handed the copies belonging to the thread
     * that runs guest code.
     *
     * Not optional boilerplate: without this call RECOMP_WATCHDOG_SECS is
     * silently inert, and the one diagnostic that tells a hang from slowness
     * does nothing while appearing to be set. */
#ifndef HITZ_PLAYER_BUILD
    xbox_WatchdogStart();
#endif

    {   /* Start-up fast-forward (host_time.c): the boot screens before the first movie run on
         * timers, ~15 s of logos and legal text. settings.ini [startup] fast_intro=1
         * runs every guest clock FAST_INTRO_FACTOR times faster until the first movie opens, 2 (default) twice that, hidden.
         * RECOMP_FAST_INTRO=<factor> overrides it (0 or 1: off). Movies are never skipped. */
        extern void xbox_time_ff_begin(int k);
        enum { FAST_INTRO_FACTOR = 6 };
        int k = FAST_INTRO_FACTOR;
        char ini[MAX_PATH], base[MAX_PATH];
        const char *e = getenv("RECOMP_FAST_INTRO");
        if (e && *e) k = atoi(e);
        else if (hitz_base_a(base, sizeof base) && strlen(base) < MAX_PATH - 40) {
            snprintf(ini, sizeof ini, "%s\\NHLHitz2003\\settings.ini", base);
            int lvl = (int)GetPrivateProfileIntA("startup", "fast_intro", ENH_FAST_INTRO, ini);
            if (!lvl) k = 0;
            else if (lvl == 2) k = 2 * FAST_INTRO_FACTOR;   /* skip: the logo screens as fast as they load */
        }
        if (k > 1) {
            xbox_time_ff_begin(k);
            fprintf(stderr, "[TIME] start-up fast-forward on (x%d) until the first movie\n", k);
        }
    }

    /* Step 7: Call the recompiled entry point */
    printf("\nStarting game...\n");
    fflush(stdout);

    xbe_entry_point();

    printf("\nGame returned. Cleaning up...\n");

    /* Cleanup */
    xbox_kernel_shutdown();
    xbox_MemoryLayoutShutdown();
    free(xbe_data);

    return 0;
}

/* ── XBE Loading ───────────────────────────────────────────── */

static BOOL load_xbe(const char *path, void **out_data, size_t *out_size)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "Cannot open XBE: %s\n", path);
        return FALSE;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size <= 0) {
        fclose(f);
        return FALSE;
    }

    void *data = malloc((size_t)size);
    if (!data) {
        fclose(f);
        return FALSE;
    }

    if (fread(data, 1, (size_t)size, f) != (size_t)size) {
        free(data);
        fclose(f);
        return FALSE;
    }

    fclose(f);
    *out_data = data;
    *out_size = (size_t)size;
    return TRUE;
}

/* Console entry point (for debugging -- lets you see printf output) */
int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return WinMain(GetModuleHandle(NULL), NULL, GetCommandLineA(), SW_SHOW);
}
