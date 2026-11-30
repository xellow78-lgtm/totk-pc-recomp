// Layout animation walk guard (patch set "animwalk", recomp/patches-v143.txt; 1.4.3 only).
//
// main+0x1fbb50 advances every animation bound to a UI layout: it walks the intrusive list whose head node sits at
// object+0x70 (x21), node by node (x24; each node's next at +8, saved in x25 before the node is handled), calls each
// animation's update and its end event, and stops when the saved next is the head again. A freeze report
// (runtime/hang_watch.c) caught a job worker at 100% CPU inside this walk while the main thread waited for it
// (main+0x74240 in nn::os::WaitLightEvent), in a fight, with the frames stopped for good. The walk cannot end once the
// saved next never comes back to the head: a node unlinked while the walk still holds it links to itself (the list's
// remove leaves a node pointing at itself, main+0x1fbc38), and a node moved into another list leads around that list's
// head instead. Why the node went is not known yet; the log line below says when the guard fires and on what.
//
// The loop's end `cmp x25, x21; mov x24, x25; b.ne loop` becomes `cmp x25, x21; bl page+0xe60; mov x24, x0; cbnz x0,
// loop` (the cmp stays because a site's alternatives write the same flags; nothing reads them now): the call returns
// the next node, or 0 to end the walk as the head would. Every path of the loop body reaches that compare, so
// this is the only way round. It ends the walk early when the next node is the node just handled (it links to itself)
// or after WALK_MAX nodes in one walk (a longer cycle); the nodes after it miss one frame's step, and the walk starts
// from the head again next frame. The answer travels in x0 because the lifted caller keeps x24 and x25 (callee-saved)
// in C locals across the call and reloads only the caller-saved registers; x0 is dead there (the loop body writes it
// before reading it, and the exit path does not read it). x30 is saved by the prologue and clobbered by the body's
// calls anyway.
#include <stdint.h>

#include "host.h"

#if __has_include("patches.h")
#include "patches.h"
#endif

#ifdef RT_PATCH_PAGE

#define HOST_ANIM_WALK (RT_PATCH_PAGE + 0xe60)
#define WALK_MAX 16384   // nodes in one walk; a layout binds tens of animations

static void host_anim_walk(Cpu *c) {
    static _Thread_local uint64_t walk_head, walked;
    static uint64_t fired;
    uint64_t node = c->x[24], next = c->x[25], head = c->x[21];
    if (next == head) {   // the walk's own end
        walk_head = 0, walked = 0;
        c->x[0] = 0;
        return;
    }
    if (head != walk_head) walk_head = head, walked = 0;
    const char *why = next == node ? "the next node links to itself" : ++walked > WALK_MAX ? "the walk runs in a cycle" : 0;
    if (!why) {
        c->x[0] = next;
        return;
    }
    uint64_t n = __atomic_add_fetch(&fired, 1, __ATOMIC_RELAXED);
    if (n <= 20 || !(n & (n - 1)))
        rt_log("anim walk: ended early, %s: layout animations at %#llx (head %#llx), node %#llx, next %#llx, %llu nodes "
               "walked; %llu times so far (TOTK_ANIM_WALK_GUARD=0: no guard)",
               why, (unsigned long long)(head - 0x70), (unsigned long long)head, (unsigned long long)node,
               (unsigned long long)next, (unsigned long long)walked, (unsigned long long)n);
    walk_head = 0, walked = 0;
    c->x[0] = 0;
}

__attribute__((constructor)) static void anim_walk_register(void) {
    rt_register_host(HOST_ANIM_WALK, host_anim_walk);
}

#endif
