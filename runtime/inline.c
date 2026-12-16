// Inline points (recomp/patches.py `inline`): the port's own functions run inside the game's code.
//
// A line `inline main <address> <original word>` of the patch table makes the generated C call rt_inline_hook(c, n)
// before the instruction at that address while rt_inline_on[n] is set (recomp/gen.py), with every guest register in
// the Cpu; the function may change any of them. n is the line's place among the inline lines, and patches.h lists
// the points for runtime/patches.c, which holds rt_inline_on and rt_inline_points. A feature of the port asks for a
// point by its address in main with rt_inline_host at start (mastercycle.c: the frame step, the controller read);
// a build whose table lacks the line answers 0 and the feature says so in the log. Up to INLINE_HOSTS functions may
// share one point; they run in the order they asked.
//
// What a function at a point may rely on: x0-x30, sp and the flags in the Cpu are the game's at that instruction, and
// what it leaves there is what the game goes on with. The V registers are not: a game function keeps some of them in
// C locals (recomp/vlocals.py, whose call syncs do not know rt_inline_hook), so c->v may be stale there and a value
// written to it may not be read. A function that calls into the game (rt_call) saves the Cpu first and puts it back
// (mastercycle.c frame_step), because the callee is free to change every caller-saved register.
//
// Built with the install-side sources (tools/build_game.py INSTALL_SIDE): 0.5.3's library has no inline points.
#include <stdint.h>
#include <string.h>

#include "cpu.h"
#include "host.h"

extern uint8_t rt_inline_on[];
extern const int rt_inline_count;
extern const RtInlinePoint rt_inline_points[];

#define INLINE_POINTS 256
#define INLINE_HOSTS 4
static struct {
    void (*fn[INLINE_HOSTS])(Cpu *c);
    int n;
} hosts[INLINE_POINTS];

int rt_inline_host(uint64_t main_off, void (*fn)(Cpu *c)) {
    for (int n = 0; n < rt_inline_count && n < INLINE_POINTS; n++) {
        if (rt_inline_points[n].off != main_off || !rt_inline_points[n].module || strcmp(rt_inline_points[n].module, "main"))
            continue;
        if (hosts[n].n >= INLINE_HOSTS) {
            rt_log("inline: main+%#llx already has %d functions; one more is left out", (unsigned long long)main_off,
                   INLINE_HOSTS);
            return 0;
        }
        hosts[n].fn[hosts[n].n] = fn;   // (the function first, then the count the hook reads, then the switch)
        hosts[n].n++;
        rt_inline_on[n] = 1;
        return 1;
    }
    return 0;
}

void rt_inline_hook(Cpu *c, int n) {
    if (n < 0 || n >= INLINE_POINTS) return;
    for (int i = 0, k = hosts[n].n; i < k; i++) hosts[n].fn[i](c);
}
