// Freeze reports: when no present comes for TOTK_HANG_SECONDS (default 6), the log gets every thread of the process with
// its CPU time over one second (a spinning thread against a waiting one) and its host call stack, each frame named by
// the lifted function it is in (f_<guest address> = main+0x...), so a freeze, which leaves no crash report, says where
// each thread stands. A thread that is busy in the game's code also gets its guest registers and the two words each of
// x19..x29 points at (a list walk's nodes, the object it works on). A second report follows 30 s into the same
// freeze; at most three freezes are reported in a run. TOTK_HANG_WATCH=0 turns it off. It is an install-side file
// (tools/build_game.py INSTALL_SIDE) so that an install with a prebuilt runtime library gets it too.
//
// Each thread is suspended alone, only for the copy of its context and the unwind of its stack into a buffer made
// beforehand: nothing that allocates or takes the log's lock runs while another thread is stopped, as that thread may
// hold the lock. Windows only; elsewhere this file is empty.
#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "dispatch.h"
#include "gfx.h"
#include "host.h"

#define HW_THREADS 256
#define HW_FRAMES 24

typedef struct { uintptr_t host; uint64_t guest; } HwFn;
static HwFn *hw_fns;
static uint64_t hw_nfns;
static uintptr_t hw_exe_lo, hw_exe_hi;

static int hw_by_host(const void *a, const void *b) {
    uintptr_t x = ((const HwFn *)a)->host, y = ((const HwFn *)b)->host;
    return x < y ? -1 : x > y;
}

// The table main.c lifted_function_at builds for crash reports, built here once before any thread is stopped.
static void hw_table(void) {
    static RtModule mods[16];
    int n = rt_linked_modules(mods, 16);
    uint64_t total = 0;
    for (int i = 0; i < n; i++) total += mods[i].count;
    hw_fns = malloc((total ? total : 1) * sizeof *hw_fns);
    if (!hw_fns) return;
    for (int i = 0; i < n; i++)
        for (uint64_t k = 0; k < mods[i].count; k++)
            hw_fns[hw_nfns++] = (HwFn){(uintptr_t)mods[i].fns[k], mods[i].addrs[k]};
    qsort(hw_fns, hw_nfns, sizeof *hw_fns, hw_by_host);
    HMODULE exe = GetModuleHandleW(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((uint8_t *)exe + ((IMAGE_DOS_HEADER *)exe)->e_lfanew);
    hw_exe_lo = (uintptr_t)exe;
    hw_exe_hi = hw_exe_lo + nt->OptionalHeader.SizeOfImage;
}

static uint64_t hw_lifted(uintptr_t rip, uintptr_t *start) {
    // as main.c lifted_function_at: the lifted code is one range and an address above its last start is host code
    if (!hw_nfns || rip < hw_fns[0].host || rip > hw_fns[hw_nfns - 1].host) return 0;
    uint64_t lo = 0, hi = hw_nfns;
    while (lo < hi) {
        uint64_t mid = (lo + hi) / 2;
        if (hw_fns[mid].host <= rip) lo = mid + 1;
        else hi = mid;
    }
    if (!lo) return 0;
    *start = hw_fns[lo - 1].host;
    return hw_fns[lo - 1].guest;
}

typedef struct {
    DWORD tid;
    HANDLE h;
    uint64_t cpu0, cpu1;
    int n, has_cpu;
    uintptr_t rip[HW_FRAMES];
    uint64_t cpu[32];   // the guest registers x0-x30 and sp, from the Cpu the lifted code was running on
    uint64_t at[11][2]; // the two words at x19..x29 where those are readable
    WCHAR name[64];
} HwThread;
static HwThread hw_t[HW_THREADS];

static uint64_t hw_cpu(HANDLE h) {
    FILETIME c, e, k, u;
    if (!GetThreadTimes(h, &c, &e, &k, &u)) return 0;
    return (((uint64_t)k.dwHighDateTime << 32 | k.dwLowDateTime) + ((uint64_t)u.dwHighDateTime << 32 | u.dwLowDateTime));
}

// A lifted function keeps its Cpu * in a callee-saved host register: the one that points at a Cpu whose sp is aligned,
// whose thread object and TLS pointer are set and whose x30 is in the guest's code. The registers there are as the
// lifted code last stored them: every call and SVC stores the ones it changed (recomp/regs.py).
static void hw_find_cpu(HwThread *t, const CONTEXT *x) {
    const DWORD64 cand[] = {x->Rbx, x->Rbp, x->Rsi, x->Rdi, x->R12, x->R13, x->R14, x->R15};
    for (size_t i = 0; i < sizeof cand / sizeof *cand; i++) {
        uint64_t p = cand[i];
        if (!p || (p & 15) || IsBadReadPtr((void *)(uintptr_t)p, 336)) continue;
        const uint64_t *w = (const uint64_t *)(uintptr_t)p;
        uint64_t sp = w[32], lr = w[30], tls = w[35], thread = w[39];
        if (!sp || (sp & 15) || !tls || !thread || !(lr >= 0x7000000000ull && lr < 0x7010000000ull)) continue;
        memcpy(t->cpu, w, 31 * 8);
        t->cpu[31] = sp;
        for (int r = 19; r <= 29; r++) {
            uint64_t v = w[r];
            t->at[r - 19][0] = t->at[r - 19][1] = 0;
            if (v && !(v & 7) && !IsBadReadPtr((void *)(uintptr_t)v, 16)) {
                t->at[r - 19][0] = ((const uint64_t *)(uintptr_t)v)[0];
                t->at[r - 19][1] = ((const uint64_t *)(uintptr_t)v)[1];
            }
        }
        t->has_cpu = 1;
        return;
    }
}

// The thread's stack while it is stopped: RtlVirtualUnwind through every function with unwind data, a return address
// popped for a leaf without it.
static void hw_walk(HwThread *t) {
    CONTEXT ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.ContextFlags = CONTEXT_FULL;
    t->n = 0;
    t->has_cpu = 0;
    if (!GetThreadContext(t->h, &ctx)) return;
    hw_find_cpu(t, &ctx);
    for (int i = 0; i < HW_FRAMES && ctx.Rip; i++) {
        t->rip[t->n++] = (uintptr_t)ctx.Rip;
        DWORD64 base = 0;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &base, NULL);
        if (fn) {
            void *handler_data = NULL;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, ctx.Rip, fn, &ctx, &handler_data, &frame, NULL);
        } else {
            if (IsBadReadPtr((void *)(uintptr_t)ctx.Rsp, 8)) break;
            ctx.Rip = *(DWORD64 *)(uintptr_t)ctx.Rsp;
            ctx.Rsp += 8;
        }
        if (!ctx.Rsp) break;
    }
}

static void hw_frame(uintptr_t rip, char *out, size_t n) {
    uintptr_t start = 0;
    uint64_t g = hw_lifted(rip, &start);
    char d[160];
    if (g) {
        snprintf(out, n, "f_%llx = %s, host +%#llx", (unsigned long long)g, ldr_describe(g, d, sizeof d),
                 (unsigned long long)(rip - start));
        return;
    }
    if (rip >= hw_exe_lo && rip < hw_exe_hi) {
        snprintf(out, n, "totk+%#llx", (unsigned long long)(rip - hw_exe_lo));
        return;
    }
    HMODULE m = NULL;
    char path[MAX_PATH];
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)rip, &m) && GetModuleFileNameA(m, path, sizeof path)) {
        const char *b = strrchr(path, '\\');
        snprintf(out, n, "%s+%#llx", b ? b + 1 : path, (unsigned long long)(rip - (uintptr_t)m));
    } else {
        snprintf(out, n, "%#llx (outside every module)", (unsigned long long)rip);
    }
}

typedef HRESULT(WINAPI *GetThreadDescriptionFn)(HANDLE, PWSTR *);

static void hw_report(int nth, double frozen_s) {
    DWORD self = GetCurrentThreadId(), pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    int n = 0;
    THREADENTRY32 te = {.dwSize = sizeof te};
    for (BOOL ok = Thread32First(snap, &te); ok && n < HW_THREADS; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
        HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE,
                              te.th32ThreadID);
        if (!h) continue;
        hw_t[n] = (HwThread){.tid = te.th32ThreadID, .h = h};
        n++;
    }
    CloseHandle(snap);
    GetThreadDescriptionFn describe =
        (GetThreadDescriptionFn)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription");
    for (int i = 0; i < n; i++) {
        hw_t[i].cpu0 = hw_cpu(hw_t[i].h);
        PWSTR w = NULL;
        if (describe && SUCCEEDED(describe(hw_t[i].h, &w)) && w) {
            wcsncpy(hw_t[i].name, w, 63);
            LocalFree(w);
        }
    }
    Sleep(1000);
    for (int i = 0; i < n; i++) {
        hw_t[i].cpu1 = hw_cpu(hw_t[i].h);
        if (SuspendThread(hw_t[i].h) == (DWORD)-1) continue;
        hw_walk(&hw_t[i]);
        ResumeThread(hw_t[i].h);
    }
    rt_log("hang: no new frame for %.0f s (report %d of this freeze): %d threads; busy = CPU time over one second", frozen_s,
           nth, n);
    char line[320];
    for (int i = 0; i < n; i++) {
        HwThread *t = &hw_t[i];
        int lifted = 0;
        for (int k = 0; k < t->n; k++) {
            uintptr_t s;
            if (hw_lifted(t->rip[k], &s)) lifted = 1;
        }
        double busy = (double)(t->cpu1 - t->cpu0) / 1e4;   // 100 ns units to ms
        rt_log("hang: thread %lu \"%ls\": busy %.0f ms, %d frames%s", (unsigned long)t->tid, t->name, busy, t->n,
               lifted ? ", in game code" : "");
        // the threads outside the game code: only where they stand (the driver's and the OS's workers)
        int show = lifted || busy > 50 ? t->n : (t->n < 3 ? t->n : 3);
        for (int k = 0; k < show; k++) {
            hw_frame(t->rip[k], line, sizeof line);
            rt_log("hang:   %2d %s", k, line);
        }
        // a busy thread in the game's code: its guest registers, and what x19..x29 point at (list links, objects)
        if (lifted && busy > 50 && t->has_cpu) {
            for (int r = 0; r < 28; r += 4)
                rt_log("hang:   x%-2d %016llx  x%-2d %016llx  x%-2d %016llx  x%-2d %016llx", r,
                       (unsigned long long)t->cpu[r], r + 1, (unsigned long long)t->cpu[r + 1], r + 2,
                       (unsigned long long)t->cpu[r + 2], r + 3, (unsigned long long)t->cpu[r + 3]);
            rt_log("hang:   x28 %016llx  x29 %016llx  x30 %016llx  sp  %016llx", (unsigned long long)t->cpu[28],
                   (unsigned long long)t->cpu[29], (unsigned long long)t->cpu[30], (unsigned long long)t->cpu[31]);
            for (int r = 19; r <= 29; r++)
                if (t->at[r - 19][0] || t->at[r - 19][1])
                    rt_log("hang:   [x%d] %016llx %016llx", r, (unsigned long long)t->at[r - 19][0],
                           (unsigned long long)t->at[r - 19][1]);
        }
        CloseHandle(t->h);
    }
    rt_log("hang: end of the report");
}

static DWORD WINAPI hw_main(LPVOID arg) {
    (void)arg;
    while (!gfx_presents_shown()) Sleep(500);   // the game window is up: cfg and the log are too
    const char *on = cfg_get("TOTK_HANG_WATCH");
    if (on && *on == '0') return 0;
    const char *sec = cfg_get("TOTK_HANG_SECONDS");
    double limit = sec && *sec ? atof(sec) : 6.0;
    if (limit < 2) limit = 2;
    hw_table();
    rt_log("hang: freeze reports on: a report when no frame comes for %.0f s", limit);
    uint64_t last = gfx_presents_shown();
    ULONGLONG since = GetTickCount64();
    int freezes = 0, reports = 0;
    for (;;) {
        Sleep(250);
        uint64_t p = gfx_presents_shown();
        ULONGLONG now = GetTickCount64();
        if (p != last) {
            if (reports) rt_log("hang: frames again after %.1f s", (double)(now - since) / 1000.0);
            last = p, since = now, reports = 0;
            continue;
        }
        double frozen = (double)(now - since) / 1000.0;
        if (freezes >= 3 && !reports) continue;
        if ((reports == 0 && frozen >= limit) || (reports == 1 && frozen >= 30.0)) {
            if (!reports) freezes++;
            hw_report(++reports, frozen);
        }
    }
    return 0;
}

__attribute__((constructor)) static void hw_start(void) {
    HANDLE h = CreateThread(NULL, 256 << 10, hw_main, NULL, 0, NULL);
    if (h) CloseHandle(h);
}
#endif
