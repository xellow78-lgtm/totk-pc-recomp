// Adapted from MacNativeGames games/totk/runtime/game_patches.c @ ebe621d (MIT, Copyright (c) 2026 MacNativeGames
// contributors): the player chain of its speed survey (world_survey.c player_actor), as in runtime/frame_rate.c
// player_pos.
// Master Cycle Zero summon: a wedge on the third page of the BotW Abilities mod's ability wheel (1.4.3 only).
//
// The BotW Abilities plugin (a mod's subsdk, layout plugin<N>) builds its wheel pages when the wheel opens. Its
// wheel-open code (plugin+0x61ebc) reads a provider pointer at plugin+0x3506a0 (.bss); nothing in the plugin writes that
// pointer, and when it is set the wheel gets a third page whose eight wedges come from the provider. The provider is
// six function pointers:
//   +0x00 fn() -> bool        NULL, or bit 0 set: the BotW page stays (plugin+0x61ed4)
//   +0x08 fn(cursor) -> char* the wedge's icon path, NULL for an empty wedge (plugin+0x61b7c)
//   +0x10 fn(cursor) -> bool  bit 0: the wedge can be picked (plugin+0x61b90)
//   +0x18 fn(cursor) -> bool  the second wedge flag; the BotW page passes 0 there (plugin+0x62324)
//   +0x20 fn(cursor) -> char16_t* the caption, NULL for the plugin's empty one (plugin+0x628f0)
//   +0x28 fn(cursor)          the pick, when the wheel closes on a pickable wedge and is not cancelled (plugin+0x62100)
// plugins_start (runtime/plugin_init.c) calls mastercycle_attach once the plugins' inits ran: it finds the plugin by
// the instructions that read the pointer and writes a provider whose functions live on the patch page.
//
// Wedge 0 summons MasterCycleZero, the actor the Master Cycle Zero mod adds to the romfs (its RSDB row and packs come
// through the mod merge; without them the game refuses the request and the log says so). The pick makes the request
// the plugin makes for its remote bombs (plugin+0x156ec): main+0x599670 (1.2.1: main+0xab92cc, the plugin's own
// address map) on the instance at [main+0x3ad7450] (1.2.1: [main+0x4722920]), with
//   x1 = &{actor name, 0}, x2 = &params, x3 = &handle (below), w4 = 1, x5..x7 = 0, stack [0] = byte 0,
//   [8] = &u32 result, [16] = 0.
// params, 0x98 bytes, zero but for: +0x00 position, +0x0c rotation (3x3, rows), +0x30 scale (1, 1, 1),
// +0x40 a pointer to an empty string, +0x90 the byte 7. main+0x599670 reads the stack arguments at [x29+0x60..]
// after its 0x60-byte push, so they sit at the caller's sp, which this code lowers below the plugin's frame for the call.
// Link's actor keeps its position at +0x2b4 and its rotation at +0x2c0 (rows; +0x2c8 and +0x2e0 are the forward
// vector's x and z, which the plugin uses for its throw). The bike appears SPAWN_AHEAD metres in front of Link, a little
// above his feet, turned his way.
//
// The request carries a handle (x3), as the plugin's Wolf Link summon passes one (plugin+0x69038): {+0 the pending
// request, +8 an actor link (+0x10 in it the record, +0x18 the actor's id, -1 for none), +0x20 flags}, idle when the
// request word is 0 and the id -1 (plugin+0x68e7c). While the request is pending, main+0x2ae4ca0(handle) (1.2.1
// main+0xfc128c) says whether it finished and main+0x190b0c4(handle, handle+8, 1, 0) (1.2.1 main+0xec9c2c) takes the
// new actor into the link (plugin+0x69170..0x691ac). The link's record (+0x10) holds the actor at +0x40 while its id at
// +0x48 matches, the state word at actor+0x24 outside 7..11 (main+0x191294c, the game's link-to-actor read). One bike at
// a time: a pick while it is on its way is refused; a pick while it is out sends that bike away (main+0x63baa8(actor,
// 0), 1.2.1 main+0x83aa68, the call the plugin retires its remote bombs and Wolf Link with) and summons a new one.
//
// Riding (the inline point at main+0x2daa20, the frame step, once a frame on the game's main thread): while the bike
// exists, every frame keeps it upright (its roll pulled to the lean the steering asks for, its pitch left to the
// ground but its spin bounded, its yaw spin damped while nobody rides it) and, while Link sits on its seat and it
// stands less than 75 degrees over, drives it: the left stick forward (or A) is the gas, the stick back (or B) brakes
// and reverses, the stick steers, B with the stick sideways while going fast drifts, the crouch button while going
// pulls a wheelie, L jumps, and the stick alone while stopped turns it on the spot (BOTW_* are BotW's own numbers, the rest chosen); its
// climb speed is
// capped to what the slope under it asks for, so a bump does not throw it, and past about 45 degrees nose up it gets
// no throttle. A short loss of speed (a slope, snow) is driven through; held back for DRIVE_STALL_S (a wall), the
// asked speed drops to the real one. Ridden on the ground its pitch is held to its path (GROUND_*: the physics' nose-down
// spin is bounded tightly and its nose is pulled toward the pitch of its velocity), and a rock or ledge that holds
// its front wheel is stepped over (STEP_*), since TotK's rigid wheels pivot the bike over what BotW's suspension
// rides over. Tipped more than 75 degrees (ridden: for longer than BOTW_POSTURE_S; or on its nose or tail) nobody rides it, its spin
// is damped so it comes to rest, and after lying still for a second it is turned back onto its wheels (tipped). Seated
// means Link's position in the bike's frame lies on the saddle (SEAT_*) and his animation command is a vehicle one
// (he took the seat through the game's Control prompt; standing on top of the bike does not drive it). The bike's physics body is
// [[[[actor+0x228]+0x50]+0x20]+0x150] (main+0xc3c734 returns the middle step: the plugin's Stasis reads it so,
// plugin+0x690 and +0x700); its linear velocity sits at body+0xf8 and its angular velocity at body+0x104, written
// through main+0x567750(body, &v) and main+0x25a1f0(body, &w) (1.2.1 main+0xacc874 and main+0xacc65c, which the
// plugin's Stasis calls with zero vectors, plugin+0x1960; both compare the new vector with those fields first).
// Top speed, acceleration and turning (DRIVE_*) are chosen: BotW's come from its engine code, not its files.
//
// Link's pose: a Player animation sequence (AS/Player.root.asb, from the user's mods, outside this repository) with
// the blackboard floats MasterCycleRide and MasterCycleSpeed in front of its VehicleDrive and VehicleRideon commands
// plays BotW's motorcycle clips when MasterCycleRide is 1 and the game's own poses at 0. While the bike exists
// and Link stands within RIDE_NEAR metres of it, every frame sets MasterCycleRide to 1 and MasterCycleSpeed to the
// bike's forward speed (0 when he is off the saddle); otherwise MasterCycleRide goes back to 0. The floats are set as
// the game sets Link's own (main+0x84bad4, "Stress"): the blackboard is [AS+0x40], AS =
// [[[[actor+0x228]+0x40]+0x18]+0x18], and its vtable slot 0xa8 (main+0x29390f0 for this class) takes (blackboard,
// &name pointer, s0 = value) and looks the name up, so a sequence without the floats leaves them unset and harmless.
//
// Energy: riding spends Link's Zonai battery the way a Zonai device does. The battery is component 0x1f of the Player
// module's list (main+0x89f9b0(module, 0x1f) gives its holder, whose first virtual takes the type main+0xc1ee50
// returns; the game's energy gauge reads it so, main+0x20e45ac). In it: +0x50 bit 0 the battery ran empty and is
// recharging (set and cleared by its own step, main+0x782158), +0x54 the energy left, +0x58 the extra energy (one
// battery cell is 3000). main+0x1cce94c(component + 0x18) returns the full charge and main+0x1fa4ca8(component, s0 =
// energy a second) spends, the call a Zonai device makes every frame it runs (main+0x9fb718); it does nothing before
// Link has a battery. While Link sits on the bike and it has gas or moves, it spends a full charge in BATTERY_S
// seconds (BotW's FullEnergyLastSec for the bike, 360); with the battery empty it has no gas until the game has
// recharged it.
//
// Fighting from the saddle (TOTK_MASTER_CYCLE_FIGHT=1, a trial): the game lets Link draw his bow and swing only on
// the mounts main+0x1cfd130(seat type) accepts: bit <type> of 0x101b, Horse 0, LargeHorse 1, Lynel 3, Bear 4, Deer
// 12. Its fourteen callers include the two that set the player's riding flags each frame (main+0x48fc9c and
// main+0xbb0624: [player+0x145c] bit 6 for such a mount, bit 8 for a steering stick) and the ones in his sub-action
// code (main+0x22e0b18, main+0x22ea110). At that function's entry (an inline point), while Link rides the bike, a
// steering-stick seat (5) is answered as a horse's (0); every other caller of the seat type still sees a steering
// stick, and other steering sticks are left alone.
//
// TOTK_MASTER_CYCLE=0: no wedge. TOTK_MASTER_CYCLE_ACTOR=<name>: the wedge summons that actor instead (no riding).
// TOTK_MASTER_CYCLE_DRIVE=0: the bike is summoned but not driven or held upright. TOTK_MASTER_CYCLE_SPEED=<m/s>:
// its top speed (5 to 60). TOTK_MASTER_CYCLE_BATTERY=<seconds>: how long a full battery lasts (30 to 3600; 0: riding
// spends none).
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_init.h>

#include "cfg.h"
#include "host.h"
#include "input.h"
#include "layout.h"
#include "platform/platform.h"

#if __has_include("patches.h")
#include "patches.h"
#endif

#ifdef RT_PATCH_PAGE

#define HOST_ICON    (RT_PATCH_PAGE + 0xe70)
#define HOST_PICKABLE (RT_PATCH_PAGE + 0xe80)
#define HOST_FLAG2   (RT_PATCH_PAGE + 0xe90)
#define HOST_CAPTION (RT_PATCH_PAGE + 0xea0)
#define HOST_PICK    (RT_PATCH_PAGE + 0xeb0)

#define PROVIDER_SLOT 0x3506a0      // plugin .bss: the provider pointer
#define SPAWN_FN      0x599670      // main, 1.4.3
#define SPAWN_INST    0x3ad7450     // main, 1.4.3: the instance pointer
#define PLAYER_ROOT   0x3add238     // main, 1.4.3: as frame_rate.c player_pos
#define SPAWN_AHEAD   2.5f
#define SPAWN_UP      0.5f
#define BIKE_WEDGE    0

#define FN_REQ_DONE   0x2ae4ca0     // main, 1.4.3: bool (handle): the request finished
#define FN_REQ_TAKE   0x190b0c4     // main, 1.4.3: bool (handle, link, 1, 0): the new actor into the link
#define FN_LINK_DROP  0x1aff9c      // main, 1.4.3: (link): lets go of a link whose actor is gone (1.2.1 main+0x9de880)
#define FN_ACTOR_RETIRE 0x63baa8    // main, 1.4.3: (actor, 0): asks the actor to go away (1.2.1 main+0x83aa68)
// The model's alpha, with the calls the game's AI node OneShotStartModelAlphaFadeIn makes (main+0x259c8fc, 1.4.3):
// the alpha part of the actor's model is [[actor+0x228]+0x280]; FN_FADE_MODE(part, 1) lets the model take an alpha
// (0: it is solid again), FN_FADE_SET(part, s0 = alpha) sets it. FN_FADE_SET does nothing until the model is there
// (FN_FADE_READY(part) & 1), some frames after the actor is made. The node then leaves the fade to the game (a rate
// at part+0xa8, flags 0xc0 at part+0xb4), which showed nothing on the bike, so the bike's alpha is set here every
// frame instead: clear on the first frame its model is there, solid FADE_IN_NS later.
#define FN_FADE_MODE  0x8576b4
#define FN_FADE_SET   0x9e72d0
#define FN_FADE_READY 0x9e73ac
// The same part carries the game's warp look (what its AI node ExecuteSetModelWarpEffect drives, main+0xf36e48:
// Link's and other models' dissolve when they warp): the amount at part+0x50, 1 fully warped away, 0 the plain model,
// with bit 0x20000000 at part+0xac telling the model it changed. The bike comes out of it over WARP_IN_NS, and
// its alpha comes up over the shorter FADE_IN_NS, so a model whose materials do not show the warp still fades in.
#define FADE_IN_NS    400000000ull
#define WARP_IN_NS    1200000000ull
#define FADE_WAIT_NS  3000000000ull // how long the bike's model is waited for
#define FN_SET_LINVEL 0x567750      // main, 1.4.3: (body, &vec3)
#define FN_SET_ANGVEL 0x25a1f0      // main, 1.4.3: (body, &vec3)
#define FRAME_STEP    0x2daa20      // main, 1.4.3: the inline point (patches-v143.txt)
#define FIGHT_MOUNT   0x1cfd130     // main, 1.4.3: bool (w0 = seat type): a mount Link fights from; the inline point
#define NPAD_READ     0x47afac      // main, 1.4.3: the controller read's inline point (patches-v143.txt, npad_step)
#define FN_COMPONENT  0x89f9b0      // main, 1.4.3: (Player module, index): the holder of that component
#define FN_ENERGY_TYPE 0xc1ee50     // main, 1.4.3: (): the energy component's type
#define FN_ENERGY_MAX 0x1cce94c     // main, 1.4.3: float (component + 0x18): the full charge
#define FN_ENERGY_USE 0x1fa4ca8     // main, 1.4.3: (component, s0 = energy a second), once a frame
#define ENERGY_SLOT   0x1f
#define BATTERY_S     360.0f        // BotW: GameROMMotorcycle FullEnergyLastSec
#define PENDING_NS    15000000000ull   // a request that has not finished by then is given up
#define BB_SET_FLOAT  0xa8          // the AS blackboard's vtable slot: (bb, &name, s0)
#define MAIN_TEXT_END 0x2bb9c00     // main, 1.4.3: the end of .text (a vtable entry outside it is not called)
#define RIDE_NEAR     3.0f          // metres from the bike's origin within which Link's riding poses are the bike's
// Link on the saddle, for the bike pack without its steering-stick seat (the ridable component taken out so he could
// fight; TOTK_MASTER_CYCLE_PIN=1): while he sits his actor is put where he stands on top of the seat and turned with
// the bike every frame. The mod's seat point, bone Saddle_Root (Body_1 0, 0.875, 0.109 plus 0, 0.348,
// -0.134 in Model/Motorcycle.Motorcycle.bfres) with the RidableParam's SaddleOffset (0, -0.13, 0.02), lies inside
// the bike's collision, which the ridable seat used to switch off for its rider; held there, his collision jammed the
// bike and the game ran at a tenth of its speed. So he is held at STAND_*, where he came to rest standing on the seat
// in the game (logged: side 0.04, up 1.17, forward 0.33), and the riding poses (MasterCycle_Player.anim.bfres, made
// from the mod's) have his body moved by the difference, 0.077 m down and 0.335 m back, onto the saddle.
#define SADDLE_UP     1.093f
#define SADDLE_FWD    (-0.005f)
#define STAND_UP      1.175f
#define STAND_FWD     0.33f
#define RIDE_GRACE_NS 500000000ull  // seated this long after his last vehicle animation command
#define JUMP_OFF_NS   1000000000ull // after Link jumps off (his Jump command) he is not taken back for this long

// Seated: Link's position in the bike's frame (right, up, forward from the bike's origin), metres.
#define SEAT_SIDE     0.45f
#define SEAT_UP_MIN   0.2f
#define SEAT_UP_MAX   1.6f
#define SEAT_BACK     (-1.0f)
#define SEAT_FRONT    0.6f
// Driving (stage 2 placeholders): m/s, m/s^2, rad/s, rad.
#define DRIVE_VMAX    26.0f         // TOTK_MASTER_CYCLE_SPEED overrides it
#define DRIVE_VREV    4.0f
#define DRIVE_ACCEL   10.0f
#define DRIVE_BRAKE   14.0f
#define DRIVE_COAST   2.5f
#define DRIVE_TURN    2.2f
#define DRIVE_LEAN    0.35f
#define DRIVE_ROLL_K  10.0f
#define DRIVE_ROLL_MAX 4.0f         // rad/s: the most the uprighting turns it...
#define DRIVE_ROLL_HARD 8.0f        // ...ridden and more than DRIVE_ROLL_FAR off the lean it should have, this much
#define DRIVE_ROLL_FAR 0.25f        // (sine of the angle: about 15 degrees)
#define DRIVE_PITCH_MAX 3.0f        // rad/s: pitch spin kept below this (nose up, and either way with nobody on it)
// Ridden on the ground its pitch is held to its path, as BotW's bike rides over rocks and bumps on its suspension
// instead of pivoting over its front wheel (TotK's wheels are rigid):
#define GROUND_NOSE_DOWN 0.8f       // rad/s: the most of the physics' nose-down spin that is kept...
#define GROUND_PITCH_KEEP 0.5f      // ...this share of the bounded spin is kept, the rest comes from the pull below
#define GROUND_PATH_S 0.15f         // s: the path's pitch (that of its velocity) is smoothed over this
#define GROUND_PITCH_K 4.0f         // 1/s: its nose is pulled toward the path's pitch...
#define GROUND_PITCH_FOLLOW 1.5f    // ...at up to this (rad/s) nose down...
#define GROUND_NOSE_UP 8.0f         // ...and this nose up, at GROUND_NOSE_UP_K: the foot of a hill or a mound taken at
#define GROUND_NOSE_UP_K 12.0f      // speed turns its path up within a tenth of a second, and a nose that lags digs in
#define GROUND_NOSE_LOW 0.35f       // rad: nose this far below its path, it is lifted at GROUND_PITCH_FOLLOW at least
#define STEP_BLOCK    0.5f          // moving below this share of an asked speed above STEP_MIN_V...
#define STEP_MIN_V    5.0f
#define STEP_BLOCK_S  0.08f         // ...for this long on the ground: a rock or a ledge holds its front wheel,
#define STEP_UP       5.0f          // so it is lifted at this (m/s) for STEP_UP_S, STEP_AGAIN_S apart (a ledge of
#define STEP_UP_S     0.2f          // about a metre)
#define STEP_AGAIN_S  0.5f
#define DRIVE_UP_MAX  4.0f          // m/s: the most it climbs on flat ground while driven (a bump does not throw it)
#define DRIVE_CLIMB   1.15f         // on a slope it may climb this times the rise its pitch asks for (speed * tan)
#define DRIVE_CLIMB_GROUND 0.7f     // and, on the ground, up to this times its speed (35 degrees) wherever the ground
                                    // turns its path upward (the foot of a slope, before its pitch has followed)
#define DRIVE_CLIMB_MAX 0.77f       // fwd.y above this (about 50 degrees nose up): no throttle, it rolls back
// The game takes Link off a steering-stick seat once the seat leans about 60 degrees from upright (every such unseat
// logged had up.y between 0.42 and 0.50, whatever the speed; making his seat constraint unbreakable did not stop
// them). Ridden, the bike is kept well inside that:
#define GUARD_NOSE_UP 0.70f         // rad (40 degrees): its nose is turned back down past this...
#define GUARD_NOSE_DOWN 0.80f       // ...and back up past this far down (46 degrees),
#define GUARD_K       15.0f         // at this rate per radian past the limit (1/s),
#define GUARD_RATE    8.0f          // up to this (rad/s); the physics' spin the other way is dropped
#define GUARD_UP      0.75f         // up.y below this (41 degrees over): its roll is righted at DRIVE_ROLL_HARD
#define DRIVE_STALL   0.3f          // moving below this share of the asked speed...
#define DRIVE_STALL_S 0.8f          // ...for this many seconds: held back (a wall), the asked speed drops to the real one
#define DRIVE_TILT    0.2588f       // up.y below this (75 degrees over, BotW's FallOverThresholdAngle): tipped()...
#define BOTW_POSTURE_S 0.6f         // ...at once with nobody on it, ridden only after this long (InvalidPostureLimitSec)
#define DRIVE_YAW_DAMP 0.85f        // per frame while nobody rides it
#define TIP_DAMP      0.9f          // per frame: a tipped bike's spin
#define TIP_STILL     1.5f          // m/s and rad/s: below both a tipped bike counts as lying still
#define TIP_SETTLE_S  1.0f          // s lying still before it is turned back up
#define TIP_RIGHT     2.5f          // rad/s: the turn back up
#define TIP_RIGHT_S   1.5f          // s: the longest one try lasts
// BotW's handling, from its Master Cycle files (Actor/GeneralParamList/GameROMMotorcycle.bgparamlist, object
// Motorcycle, and the MotorcycleRiddenByPlayer action of Actor/AIProgram/GameROMMotorcycle.baiprog, BotW 1.6.0):
#define BOTW_DRIFT_ALLOW_V  12.5f   // DriftAllowSpeedKPH 45: a drift starts above this (m/s)...
#define BOTW_DRIFT_ALLOW_ST 0.6f    // ...with the stick this far over (DriftAllowSteerRate)
#define BOTW_DRIFT_ABORT_V  8.333f  // DriftAbortSpeedKPH 30: it ends below this (m/s)...
#define BOTW_DRIFT_ABORT_ST 0.1f    // ...or with the stick back under this (DriftAbortSteerRate)
#define BOTW_DRIFT_SPEED    0.75f   // DriftSpeedRate: the speed a drift keeps
#define BOTW_WHEELIE_RANGE  20.0f   // PermitManualWheelieAngleRange: degrees of pitch within which a wheelie may start
#define BOTW_WHEELIE_RISE   90.0f   // ManualWheelieRiseDegDelta 3 per frame at BotW's 30 frames a second (deg/s)
#define BOTW_JUMP_INTERVAL  0.35f   // JumpIntervalSec
// Not in BotW's files (its engine code decides them); chosen here:
#define DRIFT_TURN    1.8f          // a drift turns this much faster than a ride...
#define DRIFT_GRIP    3.0f          // ...while its travel follows its nose at this rate (1/s), so the rear slides out
#define WHEELIE_DEG   35.0f         // the nose-up angle a wheelie holds; it lasts while the crouch button is held
                                    // (BotW ends it after ManualWheelieLastSec 2.5 and forbids the next for 1 s; the
                                    // player asked for no limit)
#define WHEELIE_COOL_S 0.3f         // s between wheelies
#define WHEELIE_MIN_V 3.0f          // m/s: going faster than this the crouch button pulls a wheelie
#define JUMP_UP       7.5f          // m/s straight up a jump gives...
#define JUMP_HOLD_S   0.1f          // ...held for this long, so the ground contact of the first frames cannot eat it
#define AIR_NOSE      0.14f         // rad: in the air its nose is held at least this far up (BotW's bike comes off a
                                    // ledge nose up and lands on its rear wheel), higher where its path climbs more
#define SPIN_TURN     2.5f          // rad/s: the turn on the spot while stopped
#define AIR_FRAMES    5             // frames in a row of free fall (vertical speed falling at AIR_G_MIN..MAX)...
#define AIR_G_MIN     5.0f          // ...m/s^2: the ground stops that at once, so it is in the air
#define AIR_G_MAX     25.0f
#define AIR_PITCH_DAMP 0.9f         // per frame in the air: its pitch spin (a ramp's lip no longer flips it)...
#define AIR_PITCH_FOLLOW 1.2f       // ...while its nose turns toward its path at up to this (rad/s)
#define AIR_TURN      0.5f          // share of the steering it keeps in the air
// The controls: the left stick forward is the gas (as far as it is pushed) and A full gas; the stick back or B brakes
// and reverses; B with the stick sideways while going fast drifts; the crouch button (the left stick pressed) while
// going pulls a wheelie; L jumps.
// ZL and ZR are left to the game (ZL is its lock-on, under which A talks to people).
#define BUTTON_A      (1ull << 0)
#define BUTTON_B      (1ull << 1)
#define BUTTON_LS     (1ull << 4)   // the left stick pressed: the game's crouch
#define BUTTON_L      (1ull << 6)

// Instructions of the BotW Abilities build this code knows, at plugin offsets: the loads of the provider pointer
// (adrp-relative, so the same words wherever the plugin is placed).
static const struct { uint32_t off, w[3]; } known[] = {
    {0x61b68, {0xf0001773, 0xd2800014, 0xf9435261}},
    {0x61ec4, {0xf9435000, 0xb4000260, 0x52800021}},
    {0x620fc, {0xf9435000, 0xf9401401, 0x2a1603e0}},
    {0x628d8, {0xf94352c0, 0xf9400401, 0x2a1403e0}},
};

#define DUST_N 8
typedef struct {
    uint64_t provider[6];
    char icon[48], name[32], empty[8];
    uint16_t caption[24];
    uint64_t holder[2];           // {actor name, 0}
    uint8_t handle[0x40];         // the spawn request handle
    float vec[2][4];              // the velocities handed to the body setters
    uint64_t bb_name[6];          // the blackboard names' pointers (the setter takes &pointer)
    char ride_name[24], speed_name[24], trick_name[24];
    char wheel_name[24], steerl_name[24], steerr_name[24];   // the bike's own: WheelRate, SteerL, SteerR
    uint64_t fx_holder[2];        // the effect actor's {name, 0}
    uint8_t fx_handle[0x40];      // and its spawn request handle
    char fx_name[48];
    struct { uint64_t holder[2]; uint8_t handle[0x40]; char name[48]; } dust[DUST_N];   // the wheel dust's actors
} Block;
static Block *blk;   // guest-visible (mem_kernel_alloc)

static uint64_t u64_at(uint64_t a) { return *(volatile uint64_t *)(uintptr_t)a; }

static uint64_t guest(const void *p) { return (uint64_t)(uintptr_t)p; }

// WAIT: its warp plays and the bike is asked for when the first blue shows (APPEAR_LEAD_NS)
enum { BIKE_NONE, BIKE_WAIT, BIKE_PENDING, BIKE_LINKED };
static int bike_state;            // the main thread's (pick and frame step)
static uint64_t pending_since;

static void handle_reset(void) {
    memset(blk->handle, 0, sizeof blk->handle);
    *(int32_t *)(blk->handle + 0x18) = -1;
    bike_state = BIKE_NONE;
}

static void host_icon(Cpu *c) { c->x[0] = (uint32_t)c->x[0] == BIKE_WEDGE ? guest(blk->icon) : 0; }
static void host_pickable(Cpu *c) { c->x[0] = (uint32_t)c->x[0] == BIKE_WEDGE; }
static void host_flag2(Cpu *c) { c->x[0] = 0; }
static void host_caption(Cpu *c) { c->x[0] = (uint32_t)c->x[0] == BIKE_WEDGE ? guest(blk->caption) : 0; }

// Link's actor: the resident actor named "Player" (frame_rate.c player_pos, 1.4.3 root). 0 while there is none.
static uint64_t player_actor(void) {
    uint64_t module = MOD_MAIN_BASE + PLAYER_ROOT;
    if (!mem_guest_readable(module, 8) || !(module = u64_at(module)) || !mem_guest_readable(module + 0x1e8, 8)) return 0;
    uint64_t scene = u64_at(module + 0x1e8);
    if (!scene || !mem_guest_readable(scene + 0x50, 0x10)) return 0;
    int32_t count = *(volatile int32_t *)(uintptr_t)(scene + 0x50);
    if (count < 14 || count > 256) return 0;
    uint64_t comps = u64_at(scene + 0x58);
    if (!comps || !mem_guest_readable(comps + 13 * 8, 8)) return 0;
    uint64_t resident = u64_at(comps + 13 * 8);
    if (!resident || !mem_guest_readable(resident + 0x20, 0x10)) return 0;
    count = *(volatile int32_t *)(uintptr_t)(resident + 0x20);
    if (count < 1 || count > 64) return 0;
    uint64_t links = u64_at(resident + 0x28);
    if (!links || !mem_guest_readable(links, (uint64_t)count * 0x70)) return 0;
    for (int i = 0; i < count; i++) {
        uint64_t data = u64_at(links + (uint64_t)i * 0x70 + 8);
        if (!data || !mem_guest_readable(data + 0x40, 8)) continue;
        uint64_t actor = u64_at(data + 0x40);
        if (!actor || !mem_guest_readable(actor + 0x218, 8) || !mem_guest_readable(actor + 0x2b4, 0x30)) continue;
        uint64_t name = u64_at(actor + 0x218);
        if (name && mem_guest_readable(name, 7) && !memcmp((const void *)(uintptr_t)name, "Player", 7)) return actor;
    }
    return 0;
}

// The bike's actor while the link holds it (main+0x191294c without the reference count), else 0.
static uint64_t bike_actor(void) {
    int32_t id = *(int32_t *)(blk->handle + 0x18);
    if (id == -1) return 0;
    uint64_t rec = u64_at(guest(blk->handle) + 0x10);
    if (!rec || (rec & 7) || !mem_guest_readable(rec + 0x40, 0x10)) return 0;
    if (*(volatile int32_t *)(uintptr_t)(rec + 0x48) != id) return 0;
    uint64_t actor = u64_at(rec + 0x40);
    if (!actor || (actor & 7) || !mem_guest_readable(actor, 0x300)) return 0;
    uint32_t st = *(volatile uint32_t *)(uintptr_t)(actor + 0x24);
    return st - 7 < 5 ? 0 : actor;
}

// ---- The summon's effect: an effect locator actor (one that only shows its effect) is made where the bike appears
// and where it goes, through the same actor creator, and sent away FX_LIFE_NS later. BotW Abilities ships such actors
// for its own summons with their effects in its private effect bank; TOTK_MASTER_CYCLE_FX_ARRIVE and
// TOTK_MASTER_CYCLE_FX_LEAVE name the two (defaults: its Wolf Link's; "none": no effect). One at a time: a new one
// sends the last away.
#define FX_LIFE_NS 4000000000ull
enum { FX_NONE, FX_PENDING, FX_OUT };
static int fx_state;
static uint64_t fx_since;
static char fx_arrive[48] = "EftLoc_BotwWolfArrive", fx_leave[48] = "EftLoc_BotwWolfLeave";
static float bike_at[3];   // where the bike was last seen (drive)
// The warp's particles first show about a second after their actor is made (measured on a clip: actor at 3.7 s,
// first blue at 4.8 s). A summon therefore makes the warp first and asks for the bike APPEAR_LEAD_NS later, with the
// sound, so the bike, the first blue and the sound come together. When the warp could not be shown ahead (it is
// off, or another effect was on its way) the bike comes at once, then the warp, and the sound waits for its blue.
#define APPEAR_LEAD_NS 1000000000ull
static uint64_t appear_snd_at;        // when the appear sound is due, else 0
static uint64_t wait_until, wait_n;   // BIKE_WAIT: when the bike is asked for; the summon's number
static float wait_pos[3], wait_rot[9];
static int warp_ahead;                // the bike being made had its warp shown ahead
static void snd_shot(const char *name, float vol, float pitch);

static uint64_t fx_actor(void) {
    int32_t id = *(int32_t *)(blk->fx_handle + 0x18);
    if (id == -1) return 0;
    uint64_t rec = u64_at(guest(blk->fx_handle) + 0x10);
    if (!rec || (rec & 7) || !mem_guest_readable(rec + 0x40, 0x10)) return 0;
    if (*(volatile int32_t *)(uintptr_t)(rec + 0x48) != id) return 0;
    uint64_t actor = u64_at(rec + 0x40);
    if (!actor || (actor & 7) || !mem_guest_readable(actor, 0x300)) return 0;
    uint32_t st = *(volatile uint32_t *)(uintptr_t)(actor + 0x24);
    return st - 7 < 5 ? 0 : actor;
}

static void fx_end(Cpu *c) {
    if (fx_state == FX_OUT) {
        uint64_t a = fx_actor();
        if (a) rt_call(c, MOD_MAIN_BASE + FN_ACTOR_RETIRE, 2, a, (uint64_t)0);
        rt_call(c, MOD_MAIN_BASE + FN_LINK_DROP, 1, guest(blk->fx_handle) + 8);
    }
    memset(blk->fx_handle, 0, sizeof blk->fx_handle);
    *(int32_t *)(blk->fx_handle + 0x18) = -1;
    fx_state = FX_NONE;
}

static void fx_show(Cpu *c, const char *name, const float at[3]) {
    if (!blk || !*name || !strcmp(name, "none") || fx_state == FX_PENDING) return;
    if (!isfinite(at[0]) || !isfinite(at[1]) || !isfinite(at[2])) return;
    uint64_t slot = MOD_MAIN_BASE + SPAWN_INST, inst = mem_guest_readable(slot, 8) ? u64_at(slot) : 0;
    if (!inst || (inst & 7) || !mem_guest_readable(inst, 0x100)) return;
    fx_end(c);
    snprintf(blk->fx_name, sizeof blk->fx_name, "%s", name);
    blk->fx_holder[0] = guest(blk->fx_name), blk->fx_holder[1] = 0;
    uint64_t sp0 = c->sp, frame = (sp0 - 0x200) & ~0xfull;
    uint8_t *f = (uint8_t *)(uintptr_t)frame;
    memset(f, 0, 0x100);
    *(uint64_t *)(f + 0x08) = frame + 0x50;   // as the bike's request (host_pick): the result's place
    float *pf = (float *)(f + 0x60);
    pf[0] = at[0], pf[1] = at[1], pf[2] = at[2];
    pf[3] = pf[7] = pf[11] = 1.0f;            // no rotation
    pf[12] = pf[13] = pf[14] = 1.0f;
    *(uint64_t *)(f + 0x60 + 0x40) = guest(blk->empty);
    f[0x60 + 0x90] = 7;
    c->sp = frame;
    uint64_t r = rt_call(c, MOD_MAIN_BASE + SPAWN_FN, 8, inst, guest(blk->fx_holder), frame + 0x60,
                         guest(blk->fx_handle), (uint64_t)1, (uint64_t)0, (uint64_t)0, (uint64_t)0);
    c->sp = sp0;
    if (r & 1) fx_state = FX_PENDING, fx_since = plat_now_ns();
    rt_log("mastercycle: effect %s at %.1f %.1f %.1f, accepted %u, result %u", name, at[0], at[1], at[2],
           (unsigned)(r & 0xff), *(uint32_t *)(f + 0x50));
}

// Once a frame: the effect's request is taken once it is done, and the actor is sent away when its time is up.
static void fx_step(Cpu *c) {
    if (appear_snd_at && plat_now_ns() >= appear_snd_at) appear_snd_at = 0, snd_shot("Motorcycle_Appear", 1.0f, 1.0f);
    if (fx_state == FX_PENDING) {
        if (rt_call(c, MOD_MAIN_BASE + FN_REQ_DONE, 1, guest(blk->fx_handle)) & 1) {
            rt_call(c, MOD_MAIN_BASE + FN_REQ_TAKE, 4, guest(blk->fx_handle), guest(blk->fx_handle) + 8, (uint64_t)1,
                    (uint64_t)0);
            if (*(int32_t *)(blk->fx_handle + 0x18) == -1) fx_state = FX_NONE, rt_log("mastercycle: the effect was not made");
            else {
                rt_log("mastercycle: the effect %s is out after %llu ms (id %d)", blk->fx_name,
                       (unsigned long long)((plat_now_ns() - fx_since) / 1000000), *(int32_t *)(blk->fx_handle + 0x18));
                fx_state = FX_OUT, fx_since = plat_now_ns();
            }
        } else if (plat_now_ns() - fx_since > FX_LIFE_NS) {
            rt_log("mastercycle: the effect %s was not made in %llu s; given up", blk->fx_name,
                   FX_LIFE_NS / 1000000000ull);
            fx_state = FX_NONE;
            fx_end(c);
        }
    } else if (fx_state == FX_OUT && plat_now_ns() - fx_since > FX_LIFE_NS) {
        fx_end(c);
    }
}

// Sets the bike's model alpha (1: solid, and the model stops taking an alpha). Returns 0 while the model is not
// there yet, else 1.
static int model_alpha(Cpu *c, uint64_t actor, float alpha) {
    if (!RT_V143) return 1;
    uint64_t m = mem_guest_readable(actor + 0x228, 8) ? u64_at(actor + 0x228) : 0;
    uint64_t part = m && !(m & 7) && mem_guest_readable(m + 0x280, 8) ? u64_at(m + 0x280) : 0;
    if (!part || (part & 7) || !mem_guest_readable(part, 0xc0)) return 0;
    if (!(rt_call(c, MOD_MAIN_BASE + FN_FADE_READY, 1, part) & 1)) return 0;
    rt_call(c, MOD_MAIN_BASE + FN_FADE_MODE, 2, part, (uint64_t)1);
    c->v[0] = 0;
    memcpy(&c->v[0], &alpha, sizeof alpha);
    rt_call(c, MOD_MAIN_BASE + FN_FADE_SET, 1, part);
    if (alpha >= 1.0f) rt_call(c, MOD_MAIN_BASE + FN_FADE_MODE, 2, part, (uint64_t)0);
    return 1;
}
// Sets the warp amount of the bike's model (see WARP_IN_NS).
static void model_warp(uint64_t actor, float amount) {
    if (!RT_V143) return;
    uint64_t m = mem_guest_readable(actor + 0x228, 8) ? u64_at(actor + 0x228) : 0;
    uint64_t part = m && !(m & 7) && mem_guest_readable(m + 0x280, 8) ? u64_at(m + 0x280) : 0;
    if (!part || (part & 7) || !mem_guest_readable(part, 0xc0)) return;
    if (*(volatile float *)(uintptr_t)(part + 0x50) == amount) return;
    *(volatile float *)(uintptr_t)(part + 0x50) = amount;
    *(volatile uint32_t *)(uintptr_t)(part + 0xac) |= 0x20000000;
}
#define LINK_WARP_HINT 0.004f
static int link_warp = 1;     // TOTK_MASTER_CYCLE_WARP_LINK (0: Link's model is left alone, and the bike only fades)
static int link_hint;         // Link's model has the hint now
// Takes the hint off Link's model again (the bike went away while it came out of its warp).
static void link_hint_clear(void) {
    uint64_t pl = link_hint ? player_actor() : 0;
    if (pl) model_warp(pl, 0.0f);
    link_hint = 0;
}
static uint64_t fade_since;   // a made bike that is to fade in: since when it was made, else 0
static uint64_t fade_from;    // its fade's start (the first frame its model was there), 0 before

// Asks the game for the bike at a place and facing (the request's result is taken in frame_step).
static void bike_spawn(Cpu *c, const float pos[3], const float rot[9], uint64_t n) {
    uint64_t slot = MOD_MAIN_BASE + SPAWN_INST, inst = mem_guest_readable(slot, 8) ? u64_at(slot) : 0;
    if (!inst || (inst & 7) || !mem_guest_readable(inst, 0x100)) {
        rt_log("mastercycle: summon refused, the actor creator at main+%#x is not set up (%#llx)", SPAWN_INST,
               (unsigned long long)inst);
        handle_reset();
        return;
    }
    uint64_t sp0 = c->sp, frame = (sp0 - 0x200) & ~0xfull;
    uint8_t *f = (uint8_t *)(uintptr_t)frame;
    memset(f, 0, 0x100);
    uint64_t result = frame + 0x50, params = frame + 0x60;
    *(uint64_t *)(f + 0x08) = result;   // stack argument 1; argument 0 is the zero byte at +0, argument 2 is 0
    handle_reset();
    blk->holder[0] = guest(blk->name), blk->holder[1] = 0;
    float *pf = (float *)(f + 0x60);
    memcpy(pf, pos, 3 * sizeof *pf);
    memcpy(pf + 3, rot, 9 * sizeof *pf);
    pf[12] = pf[13] = pf[14] = 1.0f;
    *(uint64_t *)(f + 0x60 + 0x40) = guest(blk->empty);
    f[0x60 + 0x90] = 7;

    c->sp = frame;
    uint64_t r = rt_call(c, MOD_MAIN_BASE + SPAWN_FN, 8, inst, guest(blk->holder), params, guest(blk->handle),
                         (uint64_t)1, (uint64_t)0, (uint64_t)0, (uint64_t)0);
    c->sp = sp0;
    if (r & 1) bike_state = BIKE_PENDING, pending_since = plat_now_ns();
    rt_log("mastercycle: summon %llu: %s at %.1f %.1f %.1f, accepted %u, result %u", (unsigned long long)n, blk->name,
           pos[0], pos[1], pos[2], (unsigned)(r & 0xff), *(uint32_t *)(f + 0x50));
}

static void host_pick(Cpu *c) {
    static uint64_t picks;
    if ((uint32_t)c->x[0] != BIKE_WEDGE) return;
    uint64_t n = ++picks;
    if (bike_state == BIKE_PENDING || bike_state == BIKE_WAIT) {
        rt_log("mastercycle: summon %llu refused, the bike is already on its way", (unsigned long long)n);
        return;
    }
    if (bike_state == BIKE_LINKED) {
        // summoned again while it is out: the old one goes (as the plugin retires its remote bombs and Wolf Link,
        // plugin+0x692fc) and a new one comes in front of Link, as BotW's rune brings the bike back
        uint64_t old = bike_actor();
        if (old) rt_call(c, MOD_MAIN_BASE + FN_ACTOR_RETIRE, 2, old, (uint64_t)0);
        rt_call(c, MOD_MAIN_BASE + FN_LINK_DROP, 1, guest(blk->handle) + 8);
        handle_reset();
        // (no leave effect here: one effect at a time, and it is the new bike's warp)
        link_hint_clear();
        rt_log("mastercycle: summon %llu: the bike out (%#llx) is sent away for a new one", (unsigned long long)n,
               (unsigned long long)old);
    }
    uint64_t player = player_actor();
    if (!player) {
        rt_log("mastercycle: summon refused, Link's actor not found");
        return;
    }
    float pos[3], rot[9];
    memcpy(pos, (const void *)(uintptr_t)(player + 0x2b4), sizeof pos);
    memcpy(rot, (const void *)(uintptr_t)(player + 0x2c0), sizeof rot);
    float fx = rot[2], fz = rot[8], len = sqrtf(fx * fx + fz * fz);
    if (!isfinite(pos[0]) || !isfinite(pos[1]) || !isfinite(pos[2]) || !isfinite(len) || len < 0.01f) {
        rt_log("mastercycle: summon refused, Link's position or facing is not usable");
        return;
    }
    pos[0] += fx / len * SPAWN_AHEAD, pos[1] += SPAWN_UP, pos[2] += fz / len * SPAWN_AHEAD;

    warp_ahead = 0;
    if (!strcmp(blk->name, "MasterCycleZero")) fx_show(c, fx_arrive, pos);
    if (fx_state == FX_PENDING && !strcmp(blk->fx_name, fx_arrive)) {
        memcpy(wait_pos, pos, sizeof wait_pos), memcpy(wait_rot, rot, sizeof wait_rot);
        wait_n = n, wait_until = plat_now_ns() + APPEAR_LEAD_NS, bike_state = BIKE_WAIT, warp_ahead = 1;
        rt_log("mastercycle: summon %llu: the warp first, the bike in %llu ms", (unsigned long long)n,
               APPEAR_LEAD_NS / 1000000);
        return;
    }
    bike_spawn(c, pos, rot, n);
}

#ifdef RT_INLINE_COUNT
// ---- riding
typedef struct { float x, y, z; } V3;
static V3 v3(float x, float y, float z) { return (V3){x, y, z}; }
static V3 add(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static V3 sub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static V3 mul(V3 a, float k) { return v3(a.x * k, a.y * k, a.z * k); }
static float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 cross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static int finite3(V3 a) { return isfinite(a.x) && isfinite(a.y) && isfinite(a.z); }
static V3 load3(uint64_t a) { const float *p = (const float *)(uintptr_t)a; return v3(p[0], p[1], p[2]); }

// The actor's main physics body, else 0.
static uint64_t main_body(uint64_t actor) {
    static const uint32_t step[] = {0x228, 0x50, 0x20, 0x150};
    uint64_t a = actor;
    for (unsigned i = 0; i < sizeof step / sizeof *step; i++) {
        if (!mem_guest_readable(a + step[i], 8)) return 0;
        a = u64_at(a + step[i]);
        if (!a || (a & 7)) return 0;
    }
    return mem_guest_readable(a, 0x140) ? a : 0;
}

static float drive_vmax = DRIVE_VMAX;
// TOTK_MASTER_CYCLE_PIN=1: Link is held on the seat and gets on with A (for the bike pack without its steering-stick
// seat). Off by default: the mod's pack has that seat, which holds him itself and fights any other placing.
static int pin_link = 0;

static float battery_s = BATTERY_S;

// Link's battery component, 0 while there is none.
static uint64_t battery(Cpu *c) {
    uint64_t module = MOD_MAIN_BASE + PLAYER_ROOT;
    if (!mem_guest_readable(module, 8) || !(module = u64_at(module)) || !mem_guest_readable(module + 0x468, 8)) return 0;
    uint64_t holder = rt_call(c, MOD_MAIN_BASE + FN_COMPONENT, 2, module, (uint64_t)ENERGY_SLOT);
    if (!holder || (holder & 7) || !mem_guest_readable(holder, 8)) return 0;
    uint64_t vt = u64_at(holder), fn = vt && mem_guest_readable(vt, 8) ? u64_at(vt) : 0;
    if (fn < MOD_MAIN_BASE || fn >= MOD_MAIN_BASE + MAIN_TEXT_END || (fn & 3)) return 0;
    uint64_t type = rt_call(c, MOD_MAIN_BASE + FN_ENERGY_TYPE, 0);
    uint64_t comp = rt_call(c, fn, 2, holder, type);
    return comp && !(comp & 7) && mem_guest_readable(comp, 0xf0) ? comp : 0;
}

static float f32_at(uint64_t a) { return *(volatile float *)(uintptr_t)a; }

// The battery ran empty and has not recharged yet, or holds nothing.
static int battery_empty(uint64_t comp) {
    return (*(volatile uint8_t *)(uintptr_t)(comp + 0x50) & 1) || f32_at(comp + 0x54) + f32_at(comp + 0x58) <= 0;
}

// Spends this frame's share of a full charge in battery_s seconds.
static void battery_use(Cpu *c, uint64_t comp) {
    rt_call(c, MOD_MAIN_BASE + FN_ENERGY_MAX, 1, comp + 0x18);
    float full;
    memcpy(&full, &c->v[0], sizeof full);
    if (!(full > 0) || full > 1e6f) return;
    float rate = full / battery_s;
    c->v[0] = 0;
    memcpy(&c->v[0], &rate, sizeof rate);
    rt_call(c, MOD_MAIN_BASE + FN_ENERGY_USE, 1, comp);
}


// ---- The bike's sounds. BotW's Master Cycle sounds as the Master Cycle Zero mod ships them for TotK have no entry in
// the game's sound link tables on 1.4.3 (the mod's own plugin played them, on 1.2.1 only), so the port plays them
// itself: mastercycle-sounds.bin next to totk.exe holds them decoded (16-bit mono; a private file made from the mod's
// archive, header below), and a second SDL audio stream on the default playback device mixes them beside the game's
// own output. Three engine loops are crossfaded by what the bike does (idling standing still, the engine under
// gas with its pitch rising with speed, the off-throttle loop while it rolls without gas), two more loops are the
// drift's slide and the brake, and the rest are one-shots at the moments BotW plays them (engine start getting on,
// the jump, the landing, the wheelie, throttle on and off with now and then a backfire, the empty battery, a crash,
// appearing and disappearing). The mixer runs in SDL's audio callback; the frame step sets the voices' targets under
// the stream's lock. With no frame step for SND_STALE_NS (the game paused or hung) or a menu open, it fades to
// silence. TOTK_MASTER_CYCLE_VOLUME=<percent> (0 to 300, default 100; 0: no sounds).
#define SND_FILE      "mastercycle-sounds.bin"
#define SND_RATE      48000
#define SND_GAIN      3.0f          // the sounds peak near 5000 of 32768: the game's own volume tables made up the rest
#define SND_STALE_NS  300000000ull
#define SND_MAX       32
typedef struct { char name[40]; uint32_t rate, n; int32_t loop_start, loop_end; uint32_t offset, zero; } SndEntry;
typedef struct { const SndEntry *e; const int16_t *pcm; } Snd;
enum { V_IDLE, V_RUN, V_COAST, V_DRIFT, V_BRAKE, V_SHOT, V_COUNT = 14 };
typedef struct { const Snd *s; double pos; float vol, vol_to, pitch, pitch_to; int loop; uint64_t born; } Voice;
static Snd snd[SND_MAX];
static int snd_n, snd_state;   // state: 0 not tried, 1 ready, -1 unavailable
static Voice voice[V_COUNT];
static SDL_AudioStream *snd_stream;
static float snd_master, snd_master_to, snd_volume = 1.0f;
static volatile uint64_t snd_seen_ns;

static void SDLCALL snd_fill(void *ud, SDL_AudioStream *st, int additional, int total) {
    (void)ud, (void)total;
    static float mix[1024];
    static int16_t out[1024];
    if (plat_now_ns() - snd_seen_ns > SND_STALE_NS) snd_master_to = 0;
    for (int frames = additional / 2; frames > 0;) {
        int n = frames < 1024 ? frames : 1024;
        memset(mix, 0, sizeof(float) * (size_t)n);
        for (int k = 0; k < V_COUNT; k++) {
            Voice *v = &voice[k];
            if (!v->s) continue;
            const SndEntry *e = v->s->e;
            const int16_t *pcm = v->s->pcm;
            int looped = v->loop && e->loop_end > e->loop_start;
            double end = looped ? e->loop_end : e->n, back = looped ? e->loop_end - e->loop_start : 0;
            double step = (double)e->rate / SND_RATE;
            for (int i = 0; i < n; i++) {
                v->vol += (v->vol_to - v->vol) * 0.002f;       // about 10 ms
                v->pitch += (v->pitch_to - v->pitch) * 0.0005f; // about 40 ms
                if (v->pos >= end) {
                    if (!looped) { v->s = NULL; break; }
                    v->pos -= back;
                }
                uint32_t at = (uint32_t)v->pos, next = at + 1;
                if (next >= (uint32_t)end) next = looped ? (uint32_t)e->loop_start : at;
                float f = (float)(v->pos - at);
                mix[i] += ((float)pcm[at] + ((float)pcm[next] - (float)pcm[at]) * f) * v->vol;
                v->pos += step * v->pitch;
            }
            if (v->s && !v->loop && v->vol_to == 0 && v->vol < 0.001f) v->s = NULL;
        }
        for (int i = 0; i < n; i++) {
            snd_master += (snd_master_to - snd_master) * 0.0005f;
            float x = mix[i] * snd_master * snd_volume * (SND_GAIN / 32768.0f);
            x = x > 1 ? 1 : x < -1 ? -1 : x * (1.5f - 0.5f * x * x);   // a soft knee instead of a hard clip
            out[i] = (int16_t)(x * 32767.0f);
        }
        SDL_PutAudioStreamData(st, out, n * 2);
        frames -= n;
    }
}

static int snd_ready(void) {
    if (snd_state) return snd_state > 0;
    snd_state = -1;
    const char *vol = cfg_get("TOTK_MASTER_CYCLE_VOLUME");
    if (vol && atof(vol) >= 0 && atof(vol) <= 300) snd_volume = (float)atof(vol) / 100.0f;
    if (snd_volume <= 0) return rt_log("mastercycle: sounds off (TOTK_MASTER_CYCLE_VOLUME=0)"), 0;
    char path[1024];
    if (!plat_exe_path(path, sizeof path - sizeof SND_FILE)) return 0;
    char *slash = strrchr(path, '\\'), *fwd = strrchr(path, '/');
    if (fwd > slash) slash = fwd;
    if (!slash) return 0;
    strcpy(slash + 1, SND_FILE);
    FILE *f = fopen(path, "rb");
    if (!f) return rt_log("mastercycle: no %s next to the game: the bike is silent", SND_FILE), 0;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *d = size > 12 && size < (64 << 20) ? malloc((size_t)size) : NULL;
    if (!d || fread(d, 1, (size_t)size, f) != (size_t)size) return fclose(f), rt_log("mastercycle: %s unreadable", SND_FILE), 0;
    fclose(f);
    uint32_t ver, count;
    memcpy(&ver, d + 4, 4), memcpy(&count, d + 8, 4);
    if (memcmp(d, "MCZS", 4) || ver != 1 || count > SND_MAX || 12 + (uint64_t)count * sizeof(SndEntry) > (uint64_t)size)
        return rt_log("mastercycle: %s is not a sound file of this build", SND_FILE), 0;
    for (uint32_t i = 0; i < count; i++) {
        const SndEntry *e = (const SndEntry *)(d + 12 + i * sizeof(SndEntry));
        if (e->name[39] || !e->rate || e->n < 2 || (uint64_t)e->offset + (uint64_t)e->n * 2 > (uint64_t)size ||
            e->loop_end > (int32_t)e->n || e->loop_start >= (int32_t)e->n)
            return rt_log("mastercycle: %s: sound %u is damaged", SND_FILE, i), 0;
        snd[snd_n].e = e, snd[snd_n].pcm = (const int16_t *)(d + e->offset), snd_n++;
    }
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return rt_log("mastercycle: no audio: %s", SDL_GetError()), 0;
    SDL_AudioSpec spec = {SDL_AUDIO_S16, 1, SND_RATE};
    snd_seen_ns = plat_now_ns();
    snd_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, snd_fill, NULL);
    if (!snd_stream) return rt_log("mastercycle: no audio stream: %s", SDL_GetError()), 0;
    SDL_ResumeAudioStreamDevice(snd_stream);
    rt_log("mastercycle: %d sounds from %s, volume %.0f%%", snd_n, SND_FILE, snd_volume * 100.0f);
    return snd_state = 1;
}

static const Snd *snd_find(const char *name) {
    for (int i = 0; i < snd_n; i++)
        if (!strcmp(snd[i].e->name, name)) return &snd[i];
    return NULL;
}

// A one-shot, on a free voice or over the oldest one.
static void snd_shot(const char *name, float vol, float pitch) {
    if (!snd_ready()) return;
    const Snd *s = snd_find(name);
    if (!s) return;
    SDL_LockAudioStream(snd_stream);
    Voice *v = &voice[V_SHOT];
    for (int k = V_SHOT; k < V_COUNT; k++) {
        if (!voice[k].s) { v = &voice[k]; break; }
        if (voice[k].born < v->born) v = &voice[k];
    }
    *v = (Voice){s, 0, vol, vol, pitch, pitch, 0, plat_now_ns()};
    snd_master_to = 1, snd_seen_ns = plat_now_ns();
    SDL_UnlockAudioStream(snd_stream);
}

// A loop voice's targets; it starts from its loop's beginning when it was silent.
static void snd_loop(int k, const char *name, float vol, float pitch) {
    Voice *v = &voice[k];
    if (!v->s) {
        if (vol <= 0) return;
        const Snd *s = snd_find(name);
        if (!s) return;
        *v = (Voice){s, 0, 0, vol, pitch, pitch, 1, 0};
    }
    v->vol_to = vol, v->pitch_to = pitch;
    if (vol <= 0 && v->vol < 0.001f) v->s = NULL;
}

static float snd_rand(void) {
    static uint32_t x = 0x2545f491u;
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    return (float)(x >> 8) / 16777216.0f;
}

// Once a frame while the bike exists: what it does becomes what is heard. v is its speed along its nose (m/s), vy its
// vertical speed. heard 0: a menu is open or nobody should hear it; the loops fade.
static void snd_ride(int heard, int seated, float v, float vmax, int gas, int brake, int drifting, int wheelie,
                     int airborne, float vy, int empty, int jumped) {
    static int was_seated, was_gas, was_wheelie, was_air, was_empty;
    static float air_s, prev_v, fall_vy;
    static uint64_t crash_ns;
    if (!snd_ready()) return;
    uint64_t now = plat_now_ns();
    float a = fabsf(v), share = fminf(1.0f, a / fmaxf(vmax, 1.0f)), moving = fminf(1.0f, a / 4.0f);
    if (heard && seated) {
        if (!was_seated) snd_shot("Motorcycle_EngineStart", 1.0f, 1.0f);
        if (gas && !was_gas) snd_shot("MotorcycleSlottleOn", 0.8f, 1.0f);
        if (!gas && was_gas && a > 12.0f) {
            snd_shot("Motorcycle_ThrottleOff", 0.8f, 1.0f);
            float r = snd_rand();
            if (r < 0.5f)
                snd_shot(share > 0.8f ? "Motorcycle_AfterFireHigh00" : share > 0.6f ? "Motorcycle_AfterFireMid00"
                                                                                    : "Motorcycle_AfterFireLow02", 1.0f, 1.0f);
        }
        if (wheelie && !was_wheelie)
            snd_shot("Motorcycle_WheelieStartEngine", 1.0f, 1.0f), snd_shot("Motorcycle_WheelieStartWind", 1.0f, 1.0f);
        if (empty && !was_empty) snd_shot("MotorcycleNoGas", 1.0f, 1.0f);
        // the jump; coming back to the ground after a while in the air: the landing
        if (jumped) {
            static const char *const jump[] = {"Motorcycle_EngineJump00", "Motorcycle_EngineJump01", "Motorcycle_EngineJump02"};
            snd_shot(jump[(int)(snd_rand() * 3) % 3], 1.0f, 1.0f);
        }
        if (airborne) air_s += 1.0f / 60, fall_vy = fminf(fall_vy, vy);
        if (!airborne && was_air) {
            if (air_s > 0.25f) {
                static const char *const land[] = {"Motorcycle_WheelLandFall00", "Motorcycle_WheelLandFall01", "Motorcycle_WheelLandFall02"};
                snd_shot(land[(int)(snd_rand() * 3) % 3], 1.0f, 1.0f);
                if (fall_vy < -10.0f) snd_shot("Motorcycle_BodyLand00", fminf(1.0f, -fall_vy / 20.0f), 1.0f);
            }
            air_s = 0, fall_vy = 0;
        }
        // losing most of a good speed within a frame: it hit something
        if (prev_v > 10.0f && a < prev_v - 8.0f && now - crash_ns > 1000000000ull)
            snd_shot("Motorcycle_HitCrash", 1.0f, 1.0f), crash_ns = now;
    }
    SDL_LockAudioStream(snd_stream);
    int on = heard && seated;
    // the engine: idling at a standstill, under gas above it (pitch 0.75 to 1.5 with the speed), else the off-throttle loop
    snd_loop(V_IDLE, "MotorcycleEngineIdling", on ? (1.0f - moving) * 0.9f : 0, 1.0f);
    snd_loop(V_RUN, "MotorcycleEngine", on && gas && !empty ? fmaxf(moving, 0.35f) : 0, 0.75f + 0.75f * share);
    snd_loop(V_COAST, "MotorcycleEngineOffThrottle", on && !(gas && !empty) ? moving * 0.9f : 0, 0.75f + 0.6f * share);
    snd_loop(V_DRIFT, "Motorcycle_SlipOffroad", on && drifting && !airborne ? 1.0f : 0, 0.9f + 0.3f * share);
    snd_loop(V_BRAKE, "Motorcycle_WheelFrictionCmnBrake", on && brake && !drifting && !airborne && a > 3.0f ? moving * 0.6f : 0, 1.0f);
    snd_master_to = heard ? 1.0f : 0;
    snd_seen_ns = now;
    SDL_UnlockAudioStream(snd_stream);
    was_seated = heard && seated, was_gas = gas, was_wheelie = wheelie, was_air = airborne, was_empty = empty, prev_v = a;
}

static void set_vec(Cpu *c, uint64_t fn, uint64_t body, int slot, V3 v) {
    float *p = blk->vec[slot];
    p[0] = v.x, p[1] = v.y, p[2] = v.z, p[3] = 0;
    rt_call(c, MOD_MAIN_BASE + fn, 2, body, guest(p));
}

// Link's animation sequence component (AS), else 0.
static uint64_t player_as(uint64_t player) {
    static const uint32_t step[] = {0x228, 0x40, 0x18, 0x18};
    uint64_t a = player;
    for (unsigned i = 0; i < sizeof step / sizeof *step; i++) {
        if (!a || !mem_guest_readable(a + step[i], 8)) return 0;
        a = u64_at(a + step[i]);
        if (!a || (a & 7)) return 0;
    }
    return mem_guest_readable(a, 0x50) ? a : 0;
}

// The name of the command the AS plays in its first slot (main+0x2ad40c(as, 0) without the call), else "".
static const char *as_command(uint64_t as) {
    if (!as || *(volatile int32_t *)(uintptr_t)(as + 0x18) <= 0) return "";
    uint64_t arr = u64_at(as + 0x20), e = arr && mem_guest_readable(arr, 8) ? u64_at(arr) : 0;
    uint64_t name = e && mem_guest_readable(e + 0x10, 8) ? u64_at(e + 0x10) : 0;
    if (!name || !mem_guest_readable(name, 1)) return "";
    const char *n = (const char *)(uintptr_t)name;
    return memchr(n, 0, 64) ? n : "";
}

// Sets a float on the AS's blackboard (which = 0 MasterCycleRide, 1 MasterCycleSpeed, 2 MasterCycleTrick).
static void bb_float(Cpu *c, uint64_t as, int which, float v) {
    uint64_t bb = as && mem_guest_readable(as + 0x40, 8) ? u64_at(as + 0x40) : 0;
    if (!bb || (bb & 7) || !mem_guest_readable(bb, 0xe0)) return;
    uint64_t vt = u64_at(bb), fn = vt && mem_guest_readable(vt + BB_SET_FLOAT, 8) ? u64_at(vt + BB_SET_FLOAT) : 0;
    if (fn < MOD_MAIN_BASE || fn >= MOD_MAIN_BASE + MAIN_TEXT_END || (fn & 3)) return;
    c->v[0] = 0;
    memcpy(&c->v[0], &v, sizeof v);
    rt_call(c, fn, 2, bb, guest(&blk->bb_name[which]));
}

// While Link sits on the bike the game must not see the bike's own controls: the left stick would steer him, B let go
// of the seat (except while the bike stands still, so B still gets him off), A talk or pick up, L open the ability
// wheel. The inline point at main+0x47afac is where the
// game's controller read (main+0x47aec0) arrives after any of its nn::hid::GetNpadStates calls (main+0x47afa4 and
// the four after it, one per controller style); x22 is then the array of the 16 states just read (0x28 bytes each:
// sampling number, buttons at +8, left stick x, y at +0x10, right stick at +0x18). From there those buttons, the
// left stick and its direction bits are cleared while mask_until (set each frame by drive while Link is seated) has
// not passed. The frame step goes on while a menu is open, so drive also stops at once while a screen holds the
// focus box (menu_ui_focus: the pause menu, the options), and gives the game its buttons back there. The map has no
// focus box while its cursor roams (and its layout counts as open all the time): there drive sees that the world
// stands still, the bike not moving for FROZEN_FRAMES frames while its body still has speed.
#define MASK_HOLD_NS   100000000ull
#define FROZEN_FRAMES  6   // the physics steps 30 times a second, the frame step up to 60: every other frame stands still anyway
#define NPAD_MASKED    ((1ull << 0) | (1ull << 1) | (1ull << 4) | (1ull << 6) | (0xfull << 16))   // A, B, the left stick's press, L, its directions
#define NPAD_B         (1ull << 1)
static volatile uint64_t mask_until;
static volatile int let_b_through;   // set by drive while the bike stands still: B lets go of the seat (gets off)

// The game asks whether a seat type is a mount Link fights from: while he rides the bike, its steering-stick seat
// counts as a horse's. mask_until is ahead of the clock only while he sits on it.
static void fight_mount(Cpu *c) {
    if ((uint32_t)c->x[0] == 5 && plat_now_ns() < mask_until) c->x[0] = 0;
}

static void npad_step(Cpu *c) {
    if (!mask_until || plat_now_ns() > mask_until) return;
    uint64_t st = c->x[22];
    if (!st || (st & 7) || !mem_guest_readable(st, 16 * 0x28)) return;
    for (int i = 0; i < 16; i++) {
        uint64_t e = st + (uint64_t)i * 0x28;
        *(volatile uint64_t *)(uintptr_t)(e + 8) &= ~(let_b_through ? NPAD_MASKED & ~NPAD_B : NPAD_MASKED);
        *(volatile uint64_t *)(uintptr_t)(e + 0x10) = 0;   // left stick x and y
    }
}

// Link's riding poses: MasterCycleRide 1 while he sits on the bike, MasterCycleSpeed its speed, MasterCycleTrick what
// it does (1 wheelie, 2 drift left, 3 drift right, 4 in the air, else 0); all 0 once he leaves.
// The bike's own animation values (AS/MasterCycleZero.root.asb with the wheel rate added, wheel_asb.py): its wheels
// turn at WheelRate times one turn in two seconds, which WHEEL_RATE makes the turn of a wheel of WHEEL_R rolling at
// its speed; SteerL and SteerR (0 to 1) turn its handlebar. Without that file's WheelRate the wheels turn as the mod
// has them (always) and the setter finds no such value.
#define WHEEL_R    0.42f                               // m
#define WHEEL_RATE (2.0f / (6.2831853f * WHEEL_R))     // WheelRate per m/s
static void bike_pose(Cpu *c, uint64_t actor, float speed, float steer) {
    static float bar;   // the handlebar follows the stick over about a tenth of a second
    uint64_t as = player_as(actor);
    if (!as) return;
    bar += (steer - bar) * 0.25f;
    bb_float(c, as, 3, fabsf(speed) * WHEEL_RATE);
    bb_float(c, as, 4, bar < 0 ? fminf(1.0f, -bar) : 0.0f);
    bb_float(c, as, 5, bar > 0 ? fminf(1.0f, bar) : 0.0f);
}

static void ride_pose(Cpu *c, uint64_t player, int near, int seated, float speed, int trick) {
    static int was;
    static char last_cmd[48];
    uint64_t as = player_as(player);
    if (!as) return;
    if (near || was) {
        bb_float(c, as, 0, near ? 1.0f : 0.0f);
        bb_float(c, as, 1, seated ? fabsf(speed) : 0.0f);
        bb_float(c, as, 2, near ? (float)trick : 0.0f);
    }
    if (near != was) rt_log("mastercycle: Link's bike poses %s", near ? "on" : "off");
    was = near;
    const char *cmd = as_command(as);
    if (near && strncmp(cmd, last_cmd, sizeof last_cmd - 1)) {
        strncpy(last_cmd, cmd, sizeof last_cmd - 1);
        rt_log("mastercycle: Link's animation command: %s", *cmd ? cmd : "(none)");
    }
}

// Tipped-over handling (drive): righting is the time spent turning it back up, settled the time it has lain still.
static float righting, settled;

// A tipped bike: its spin is damped each frame so it comes to rest instead of spinning on; once it has lain still for
// TIP_SETTLE_S it is turned about the axis that brings its up toward world up at TIP_RIGHT rad/s, for at most
// TIP_RIGHT_S (then it rests again before the next try, so a bike that cannot come up does not spin there).
static void tipped(Cpu *c, uint64_t body, V3 up, V3 vel, V3 ang, float dt) {
    V3 w = mul(ang, TIP_DAMP);
    if (righting > 0) {
        V3 a = cross(up, v3(0, 1, 0));
        float al = sqrtf(dot(a, a));
        // upside down the axis is not defined; any horizontal one will do
        a = al > 0.05f ? mul(a, 1.0f / al) : v3(1, 0, 0);
        w = add(sub(w, mul(a, dot(w, a))), mul(a, TIP_RIGHT));
        righting += dt;
        if (righting > TIP_RIGHT_S) righting = 0, settled = 0;
    } else if (dot(vel, vel) < TIP_STILL * TIP_STILL && dot(ang, ang) < TIP_STILL * TIP_STILL) {
        settled += dt;
        if (settled > TIP_SETTLE_S) righting = dt, rt_log("mastercycle: the bike is turned back onto its wheels");
    } else {
        settled = 0;
    }
    set_vec(c, FN_SET_ANGVEL, body, 1, w);
}

// Whether Link may get on from the command he plays: not while climbing, swimming, gliding, falling, jumping or hurt.
static int can_mount(const char *cmd) {
    static const char *const no[] = {"Climb", "Swim", "Glide", "Fall", "Jump", "Damage", "Dead", "Sky", "Dive"};
    for (unsigned i = 0; i < sizeof no / sizeof *no; i++)
        if (!strncmp(cmd, no[i], strlen(no[i]))) return 0;
    return 1;
}
// ---- what the ground is made of (a survey, not used for the effects yet)
// The game's reaction-field code asks its physics for the ground under a body and writes the hit's material to the
// effect property "material" in four places (1.4.3: main+0x1b8fd30 and +0x1b908ec with the material in w9,
// +0x1b92f04 and +0x1b9312c with it in w24). With inline points there (patches-v143.txt), every material written is
// counted, and once a second while the bike moves the counts are logged, to learn which numbers stand for which
// ground and whether the bike's own queries can be told from the others'. Without the inline points nothing is
// counted and nothing else changes.
#define GROUND_Q1 0x1b8fd30
#define GROUND_Q2 0x1b908ec
#define GROUND_Q3 0x1b92f04
#define GROUND_Q4 0x1b9312c
static volatile uint32_t ground_hist[4][65];   // per place: materials 0..63, then everything above
static volatile uint32_t ground_big[4];        // the last value above 63 seen at a place
static int ground_hooks;
static void ground_count(int site, uint64_t v) {
    uint32_t m = (uint32_t)v;
    if (m > 63) ground_big[site] = m, m = 64;
    ground_hist[site][m]++;
}
static void ground_q1(Cpu *c) { ground_count(0, c->x[9]); }
static void ground_q2(Cpu *c) { ground_count(1, c->x[9]); }
static void ground_q3(Cpu *c) { ground_count(2, c->x[24]); }
static void ground_q4(Cpu *c) { ground_count(3, c->x[24]); }

// Once a frame from drive while the bike moves: at most once a second, one line with what was counted since.
static void ground_log(V3 pos, float speed) {
    static uint64_t last;
    uint64_t now = plat_now_ns();
    if (!ground_hooks || now - last < 1000000000ull) return;
    last = now;
    char line[420] = "";
    for (int s = 0; s < 4; s++) {
        size_t l = strlen(line);
        snprintf(line + l, sizeof line - l, " q%d:", s + 1);
        for (int m = 0; m < 65; m++) {
            uint32_t n = ground_hist[s][m];
            ground_hist[s][m] = 0;
            l = strlen(line);
            if (!n || l + 24 > sizeof line) continue;
            if (m < 64) snprintf(line + l, sizeof line - l, " %d x%u", m, n);
            else snprintf(line + l, sizeof line - l, " %#x x%u", ground_big[s], n);
        }
    }
    rt_log("mastercycle: ground materials written in the last second (bike at %.0f %.0f %.0f, %.1f m/s):%s", pos.x,
           pos.y, pos.z, speed, line);
}

// ---- wheel effects
// The bike's ground effects are small effect locator actors of this mod (made as the warp's actors are), each
// playing one particle set:
// - the trail: one actor kept at the rear wheel while the bike is on the ground (EftLoc_MasterCycleTrail,
//   EftLoc_MasterCycleTrailDrift while it drifts). Its emitters give off particles by the distance they travel, so
//   the trail's density follows the bike's speed and a standing bike raises nothing. The actor is moved by writing
//   its position and rotation (actor +0x2b4, +0x2c0) every frame. Leaving the ground or changing kind lets go of
//   the actor: it stays where it is for TRAIL_LINGER_NS so its particles live out, then it is sent away. A new one
//   is made on the ground again: carrying one actor through a jump would count the jump as travelled ground.
// - the landing puff (EftLoc_MasterCycleLand), a one-time burst where the bike comes down.
// - TOTK_MASTER_CYCLE_TRAIL=0: the older puffs instead, a short-lived actor (EftLoc_MasterCycleDust,
//   EftLoc_MasterCycleDrift) every DUST_EVERY_NS above DUST_MIN_V.
// TOTK_MASTER_CYCLE_DUST=0: none of them.
#define DUST_EVERY_NS 150000000ull
#define DUST_LIFE_NS  900000000ull
#define DUST_MIN_V    4.0f          // m/s: slower than this the wheel raises no puff
#define DUST_BACK     0.75f         // m from the bike's middle back to its rear wheel
#define TRAIL_LINGER_NS 1300000000ull
#define LAND_LIFE_NS    1200000000ull
static int dust_on = 1, trail_on = 1;
static struct { int state; uint64_t since, until; } dust_host[DUST_N];   // until: when it is sent away; 0: kept
static uint64_t dust_last;
static int trail_slot = -1;
static const char *trail_kind;
// The ground the effects are for. The bike code cannot tell yet what the bike rides on, so it is the plain smoke
// unless TOTK_MASTER_CYCLE_GROUND names one of Snow, Sand, Soil, Stone, Water, Wet or Mud (to look at those sets):
// the actors are then EftLoc_MasterCycleTrail<ground>, ...TrailDrift<ground> and ...Land<ground>.
static char trail_name[48] = "EftLoc_MasterCycleTrail", drift_name[48] = "EftLoc_MasterCycleTrailDrift",
            land_name[48] = "EftLoc_MasterCycleLand";

static void dust_reset(int i) {
    memset(blk->dust[i].handle, 0, sizeof blk->dust[i].handle);
    *(int32_t *)(blk->dust[i].handle + 0x18) = -1;
    dust_host[i].state = FX_NONE;
    if (trail_slot == i) trail_slot = -1;
}

// The actor of a slot whose request was taken, else 0.
static uint64_t dust_actor(int i) {
    uint8_t *h = blk->dust[i].handle;
    int32_t id = *(int32_t *)(h + 0x18);
    uint64_t rec = id == -1 ? 0 : u64_at(guest(h) + 0x10), actor = 0;
    if (rec && !(rec & 7) && mem_guest_readable(rec + 0x40, 0x10) && *(volatile int32_t *)(uintptr_t)(rec + 0x48) == id)
        actor = u64_at(rec + 0x40);
    if (actor && !(actor & 7) && mem_guest_readable(actor, 0x300) &&
        *(volatile uint32_t *)(uintptr_t)(actor + 0x24) - 7 >= 5)
        return actor;
    return 0;
}

static void dust_end(Cpu *c, int i) {
    uint8_t *h = blk->dust[i].handle;
    if (dust_host[i].state == FX_OUT) {
        uint64_t actor = dust_actor(i);
        if (actor) rt_call(c, MOD_MAIN_BASE + FN_ACTOR_RETIRE, 2, actor, (uint64_t)0);
        rt_call(c, MOD_MAIN_BASE + FN_LINK_DROP, 1, guest(h) + 8);
    }
    dust_reset(i);
}

// Once a frame: requests are taken when done, actors are sent away when their time is up.
static void dust_step(Cpu *c) {
    uint64_t now = plat_now_ns();
    for (int i = 0; i < DUST_N; i++) {
        uint8_t *h = blk->dust[i].handle;
        if (dust_host[i].state == FX_PENDING) {
            if (rt_call(c, MOD_MAIN_BASE + FN_REQ_DONE, 1, guest(h)) & 1) {
                rt_call(c, MOD_MAIN_BASE + FN_REQ_TAKE, 4, guest(h), guest(h) + 8, (uint64_t)1, (uint64_t)0);
                if (*(int32_t *)(h + 0x18) == -1) dust_reset(i);
                else dust_host[i].state = FX_OUT;
            } else if (now - dust_host[i].since > 2 * DUST_LIFE_NS) {
                dust_reset(i);
            }
        } else if (dust_host[i].state == FX_OUT && dust_host[i].until && now > dust_host[i].until) {
            dust_end(c, i);
        }
    }
}

static int dust_live(void) {
    for (int i = 0; i < DUST_N; i++) if (dust_host[i].state != FX_NONE) return 1;
    return 0;
}

// Asks for an effect actor at a place, turned as rot (nine floats, rows; null: not turned), sent away life_ns
// later (0: kept until trail_drop). Returns its slot, or -1 when none is free or the game cannot make actors now.
static int dust_spawn(Cpu *c, const char *name, V3 at, const float *rot, uint64_t life_ns) {
    if (!finite3(at)) return -1;
    int i = 0;
    while (i < DUST_N && dust_host[i].state != FX_NONE) i++;
    if (i == DUST_N) return -1;
    uint64_t slot = MOD_MAIN_BASE + SPAWN_INST, inst = mem_guest_readable(slot, 8) ? u64_at(slot) : 0;
    if (!inst || (inst & 7) || !mem_guest_readable(inst, 0x100)) return -1;
    uint64_t now = plat_now_ns();
    dust_reset(i);
    snprintf(blk->dust[i].name, sizeof blk->dust[i].name, "%s", name);
    blk->dust[i].holder[0] = guest(blk->dust[i].name), blk->dust[i].holder[1] = 0;
    uint64_t sp0 = c->sp, frame = (sp0 - 0x200) & ~0xfull;
    uint8_t *f = (uint8_t *)(uintptr_t)frame;
    memset(f, 0, 0x100);
    *(uint64_t *)(f + 0x08) = frame + 0x50;   // as fx_show
    float *pf = (float *)(f + 0x60);
    pf[0] = at.x, pf[1] = at.y, pf[2] = at.z;
    if (rot) memcpy(pf + 3, rot, 9 * sizeof(float));
    else pf[3] = pf[7] = pf[11] = 1.0f;
    pf[12] = pf[13] = pf[14] = 1.0f;
    *(uint64_t *)(f + 0x60 + 0x40) = guest(blk->empty);
    f[0x60 + 0x90] = 7;
    c->sp = frame;
    uint64_t r = rt_call(c, MOD_MAIN_BASE + SPAWN_FN, 8, inst, guest(blk->dust[i].holder), frame + 0x60,
                         guest(blk->dust[i].handle), (uint64_t)1, (uint64_t)0, (uint64_t)0, (uint64_t)0);
    c->sp = sp0;
    if (!(r & 1)) return -1;
    dust_host[i].state = FX_PENDING, dust_host[i].since = now, dust_host[i].until = life_ns ? now + life_ns : 0;
    return i;
}

// A puff at a place, when one is due and a slot is free.
static void dust_puff(Cpu *c, const char *name, V3 at) {
    static int logged;
    uint64_t now = plat_now_ns();
    if (now - dust_last < DUST_EVERY_NS) return;
    int i = dust_spawn(c, name, at, 0, DUST_LIFE_NS);
    if (i >= 0) dust_last = now;
    if (!logged) logged = 1, rt_log("mastercycle: the first dust puff (%s), slot %d", name, i);
}

// Lets go of the trail's actor: it stays where it is and is sent away once its particles have lived out.
static void trail_drop(void) {
    if (trail_slot >= 0) dust_host[trail_slot].until = plat_now_ns() + TRAIL_LINGER_NS;
    trail_slot = -1, trail_kind = 0;
}

// The places that hold an effect locator actor's position, found once by searching one in play for the position it
// was made at (1.4.3): the actor's +0x284 and +0x2b4, and +0x40 of the object its pointer at +0x370 names. The
// trail writes the wheel's place to all three. The third is only overwritten while it still holds the made-at
// position or what was written last, so an object that came to hold something else is left alone.
static float trail_home[3], trail_wrote[3];
static uint64_t trail_for;   // the actor those two belong to

static int near3(const volatile float *f, const float v[3]) {
    return fabsf(f[0] - v[0]) < 2e-3f && fabsf(f[1] - v[1]) < 2e-3f && fabsf(f[2] - v[2]) < 2e-3f;
}

// Once a frame from drive: kind names the trail's actor for the ground the bike is on (null: none, it is in the
// air), at is the rear wheel's place on the ground and rot the bike's rotation.
static void trail_step(Cpu *c, const char *kind, V3 at, const float *rot) {
    static int logged;
    if (trail_slot >= 0 && dust_host[trail_slot].state == FX_NONE) trail_slot = -1, trail_kind = 0;   // not made
    if (trail_slot >= 0 && (!kind || strcmp(kind, trail_kind))) trail_drop();
    if (!kind || !finite3(at)) return;
    if (trail_slot < 0) {
        static uint64_t tried;
        uint64_t now = plat_now_ns();
        if (now - tried < 100000000ull) return;   // a full pool or a refusal is not asked again every frame
        tried = now;
        trail_slot = dust_spawn(c, kind, at, rot, 0);
        trail_kind = trail_slot >= 0 ? kind : 0;
        trail_for = 0;
        if (logged < 4) logged++, rt_log("mastercycle: trail %s, slot %d", kind, trail_slot);
        return;
    }
    uint64_t actor = dust_host[trail_slot].state == FX_OUT ? dust_actor(trail_slot) : 0;
    if (!actor || !mem_guest_readable(actor + 0x2b4, 0x30)) return;
    if (trail_for != actor) {
        trail_for = actor;
        memcpy(trail_home, (const void *)(uintptr_t)(actor + 0x2b4), sizeof trail_home);
        memcpy(trail_wrote, trail_home, sizeof trail_wrote);
    }
    float to[3] = {at.x, at.y, at.z};
    memcpy((void *)(uintptr_t)(actor + 0x2b4), to, sizeof to);
    if (mem_guest_readable(actor + 0x284, 12)) memcpy((void *)(uintptr_t)(actor + 0x284), to, sizeof to);
    uint64_t obj = mem_guest_readable(actor + 0x370, 8) ? u64_at(actor + 0x370) : 0;
    if (obj && !(obj & 7) && mem_guest_readable(obj + 0x40, 12)) {
        volatile float *f = (volatile float *)(uintptr_t)(obj + 0x40);
        if (near3(f, trail_wrote) || near3(f, trail_home)) f[0] = to[0], f[1] = to[1], f[2] = to[2];
    }
    memcpy(trail_wrote, to, sizeof trail_wrote);
    memcpy((void *)(uintptr_t)(actor + 0x2c0), rot, 9 * sizeof(float));
}

static void drive(Cpu *c, uint64_t actor) {
    static uint64_t last_ns, last_log;
    static int seated, logged_body;
    static float speed, stall;
    static int drifting, wheelie;
    static float wheelie_cool, jump_cool, jump_t = 10.0f, wheelie_pitch;
    static int airborne;
    static uint64_t prev_buttons;
    static V3 travel;   // a drift's travel direction (horizontal, unit)
    uint64_t now = plat_now_ns();
    float dt = last_ns ? (float)((now - last_ns) * 1e-9) : 1.0f / 60;
    last_ns = now;
    if (dt < 1.0f / 240) dt = 1.0f / 240;
    if (dt > 1.0f / 15) dt = 1.0f / 15;
    char screen[48];
    uint64_t node = 0;
    static int s_gas, s_brake, s_empty;   // this frame's gas, brake and empty battery, for the sounds
    int s_jump = 0;
    int focused = menu_ui_focus(screen, sizeof screen, &node);
    {   // which screen holds the focus box, logged when it changes
        static char was[48];
        if (strcmp(was, focused ? screen : "")) {
            snprintf(was, sizeof was, "%s", focused ? screen : "");
            rt_log("mastercycle: menu focus: %s", focused ? screen : "none");
        }
    }
    if (focused) {   // a menu is open: the world stands still, the pad is its
        mask_until = 0;
        snd_ride(0, 0, 0, drive_vmax, 0, 0, 0, 0, 0, 0, 0, 0);
        return;
    }
    uint64_t body = main_body(actor);
    if (!body) {
        if (!logged_body)
            logged_body = 1, rt_log("mastercycle: the bike has no physics body (actor %#llx); not driven",
                                    (unsigned long long)actor);
        return;
    }
    // the rotation's columns are the bike's x, y and z axes; with y up and z forward, x points to its left
    const float *r = (const float *)(uintptr_t)(actor + 0x2c0);
    V3 pos = load3(actor + 0x2b4), right = v3(-r[0], -r[3], -r[6]), up = v3(r[1], r[4], r[7]), fwd = v3(r[2], r[5], r[8]);
    V3 vel = load3(body + 0xf8), ang = load3(body + 0x104);
    bike_at[0] = pos.x, bike_at[1] = pos.y, bike_at[2] = pos.z;
    // the world stands still (the map, a cutscene's pause): the body keeps its speed but the bike does not move
    static V3 last_pos;
    static int still, frozen;
    V3 moved = sub(pos, last_pos);
    last_pos = pos;
    still = dot(vel, vel) > 4.0f && dot(moved, moved) < 1e-8f ? still + 1 : 0;
    if (still >= FROZEN_FRAMES && !frozen) frozen = 1, rt_log("mastercycle: the world stands still; the pad goes to the game");
    else if (!still && frozen) frozen = 0, rt_log("mastercycle: the world moves again");
    if (frozen) {
        mask_until = 0;
        snd_ride(0, 0, 0, drive_vmax, 0, 0, 0, 0, 0, 0, 0, 0);
        return;
    }
    if (!finite3(pos) || !finite3(right) || !finite3(up) || !finite3(fwd) || !finite3(vel) || !finite3(ang)) return;
    uint64_t player = player_actor();
    int on = 0, near = 0;
    if (player) {
        V3 d = sub(load3(player + 0x2b4), pos);
        float sx = dot(d, right), sy = dot(d, up), sz = dot(d, fwd);
        on = finite3(d) && fabsf(sx) < SEAT_SIDE && sy > SEAT_UP_MIN && sy < SEAT_UP_MAX && sz > SEAT_BACK &&
             sz < SEAT_FRONT;
        near = finite3(d) && dot(d, d) < RIDE_NEAR * RIDE_NEAR;
        // his own jump (X) takes him off; the saddle does not take him back for JUMP_OFF_NS
        static uint64_t off_until;
        if (seated && !strncmp(as_command(player_as(player)), "Jump", 4)) off_until = now + JUMP_OFF_NS;
        if (now < off_until) on = 0;
        // riding means sitting on the seat through the game's Control prompt: his animation command is one of the
        // vehicle ones (VehicleRideon, VehicleDrive) or a mount's (Ride..., which fighting from the saddle may
        // give him). Standing or landing on top of the bike is not riding. A short
        // other command while he sits (a hit) is ridden through for RIDE_GRACE_NS.
        static uint64_t ride_seen;
        const char *cmd = as_command(player_as(player));
        int riding_cmd = !strncmp(cmd, "Vehicle", 7) || !strncmp(cmd, "Ride", 4);
        static int was_riding_cmd;
        if (seated && was_riding_cmd && !riding_cmd)
        {
            uint64_t held = 0;
            int32_t s0, s1, s2, s3;
            input_poll(&held, &s0, &s1, &s2, &s3);
            rt_log("mastercycle: the game took Link off the seat (his command %s, buttons %#llx; up %.2f, nose %.2f, "
                   "spin %.1f rad/s: about right %.1f up %.1f forward %.1f; moving %.1f m/s, climbing %.1f m/s)", cmd,
                   (unsigned long long)held, up.y, fwd.y, sqrtf(dot(ang, ang)), dot(ang, right), dot(ang, up),
                   dot(ang, fwd), sqrtf(vel.x * vel.x + vel.z * vel.z), vel.y);
        }
        was_riding_cmd = riding_cmd;
        if (on && riding_cmd) ride_seen = now;
        if (!pin_link && (!ride_seen || now - ride_seen > RIDE_GRACE_NS)) {
            static uint64_t told;
            if (on && now - told > 2000000000ull)
                told = now, rt_log("mastercycle: Link is on top of the bike but not on its seat (his command is \"%s\")",
                                   as_command(player_as(player)));
            on = 0;
        }
    }
    float fl = sqrtf(fwd.x * fwd.x + fwd.z * fwd.z), rl = sqrtf(right.x * right.x + right.z * right.z);
    static float over_t;
    over_t = up.y <= DRIVE_TILT ? over_t + dt : 0;
    if (fl < 0.05f || rl < 0.05f || (up.y <= DRIVE_TILT && (!seated || over_t > BOTW_POSTURE_S))) {
        // tipped over (on its side, its nose or its tail; ridden, only once it has been over for BOTW_POSTURE_S, the
        // uprighting below working against it meanwhile): nobody rides it, its spin is damped, and once it lies
        // still it is turned back onto its wheels
        if (seated)
            seated = 0, rt_log("mastercycle: Link is off the bike (it tipped over: up %.2f, nose %.2f, spin %.1f rad/s)",
                               up.y, fwd.y, sqrtf(dot(ang, ang)));
        tipped(c, body, up, vel, ang, dt);
        if (player) ride_pose(c, player, 0, 0, 0, 0);
        bike_pose(c, actor, 0, 0);
        snd_ride(1, 0, 0, drive_vmax, 0, 0, 0, 0, 0, 0, 0, 0);
        return;
    }
    righting = 0, settled = 0;
    V3 fwd_h = v3(fwd.x / fl, 0, fwd.z / fl), right_h = v3(right.x / rl, 0, right.z / rl);
    // getting on (BotW: A by the bike): within RIDE_NEAR of it, on his feet (not climbing, swimming, gliding, falling,
    // jumping or hurt), a press of A puts Link on the seat; from then on he is held there as below
    if (!seated && player && near && pin_link) {
        static uint64_t prev_a;
        uint64_t b = 0;
        int32_t a0, a1, a2, a3;
        input_poll(&b, &a0, &a1, &a2, &a3);
        if ((b & BUTTON_A) && !(prev_a & BUTTON_A) && can_mount(as_command(player_as(player)))) {
            on = 1;
            rt_log("mastercycle: Link gets on the bike (A)");
        }
        prev_a = b;
    }
    if (on != seated) {
        seated = on;
        speed = dot(vel, fwd_h);
        rt_log("mastercycle: Link %s the bike (up %.2f, nose %.2f, spin %.1f rad/s, moving %.1f m/s, his command %s)",
               on ? "sits on" : "is off", up.y, fwd.y, sqrtf(dot(ang, ang)), dot(vel, fwd_h),
               player ? as_command(player_as(player)) : "-");
    }
    if (seated && player && pin_link) {
        // Link's actor at STAND_* on the seat, facing where the bike faces (yaw only: he leans in his poses); where
        // he was before it is set is logged now and then
        V3 at = add(add(pos, mul(up, STAND_UP)), mul(fwd, STAND_FWD));
        static uint64_t pin_log;
        if (now - pin_log > 2000000000ull) {
            V3 was = load3(player + 0x2b4), rel = sub(was, pos);
            rt_log("mastercycle: Link %.2f m from his place on the seat; in the bike's frame side %.2f up %.2f "
                   "forward %.2f",
                   sqrtf(dot(sub(was, at), sub(was, at))), dot(rel, right), dot(rel, up), dot(rel, fwd));
            pin_log = now;
        }
        float *lp = (float *)(uintptr_t)(player + 0x2b4), *lr = (float *)(uintptr_t)(player + 0x2c0);
        if (mem_guest_readable(player + 0x2b4, 0x30)) {
            lp[0] = at.x, lp[1] = at.y, lp[2] = at.z;
            V3 x = v3(fwd_h.z, 0, -fwd_h.x);   // his left: up x forward
            lr[0] = x.x, lr[1] = 0, lr[2] = fwd_h.x;
            lr[3] = 0,   lr[4] = 1, lr[5] = 0;
            lr[6] = x.z, lr[7] = 0, lr[8] = fwd_h.z;
        }
    }

    uint64_t buttons = 0;
    int32_t lx = 0, ly = 0, rx = 0, ry = 0;
    float steer = 0, yaw = 0;
    // in the air: its vertical speed has fallen as in free fall for AIR_FRAMES frames in a row (on the ground, even
    // a bumpy one at full speed, the wheels break that run at once)
    static float prev_vy;
    static int fall_frames;
    float g_now = dt > 0 ? (prev_vy - vel.y) / dt : 0;
    fall_frames = g_now > AIR_G_MIN && g_now < AIR_G_MAX ? fall_frames + 1 : 0;
    prev_vy = vel.y;
    airborne = fall_frames >= AIR_FRAMES;
    int grounded = !airborne;
    if (wheelie_cool > 0) wheelie_cool -= dt;
    if (jump_cool > 0) jump_cool -= dt;
    jump_t += dt;
    if (!seated) drifting = 0, wheelie = 0, s_gas = 0, s_brake = 0, s_empty = 0;
    if (seated) {
        input_poll(&buttons, &lx, &ly, &rx, &ry);
        float stick_up = ly / 32767.0f, stick_down = -stick_up;
        // throttle 0..1: A is full, else the stick forward past a small dead zone
        // (a wheelie keeps full gas: on a keyboard the stick cannot be forward and back at once)
        float throttle = (buttons & BUTTON_A) || wheelie ? 1.0f : stick_up > 0.15f ? fminf(1.0f, (stick_up - 0.15f) / 0.7f) : 0;
        // the battery: empty, the bike has no gas (it coasts and brakes) until the game has recharged it
        static int dead;
        uint64_t cell = battery_s > 0 ? battery(c) : 0;
        int empty = cell && battery_empty(cell);
        if (empty != dead) dead = empty, rt_log("mastercycle: the battery %s", empty ? "is empty: no gas" : "is back");
        if (empty) throttle = 0;
        int gas = throttle > 0, a_held = (buttons & BUTTON_A) != 0;
        // the stick back (without A) or B brakes and reverses, at any speed
        int brake = (buttons & BUTTON_B) || (!a_held && stick_down > 0.5f);
        // the wheelie is asked for by the crouch button alone (the left stick pressed); the player asked for the
        // stick back not to pull one
        int pull = (buttons & BUTTON_LS) != 0, keep = pull;
        float actual = dot(vel, fwd_h);
        s_gas = gas, s_brake = brake, s_empty = empty;
        // held back for a while (a wall, a rock): the asked speed falls to the real one, so it does not shove on.
        // Short losses (a slope's first metres, snow, a bump) leave it alone.
        if (!airborne && fabsf(speed) > 2.0f && fabsf(actual) < fabsf(speed) * DRIVE_STALL) stall += dt;
        else stall = 0;
        if (stall > DRIVE_STALL_S) speed = actual, stall = 0;
        // nose up past DRIVE_CLIMB_MAX in its direction of travel: no throttle, left to the physics (it rolls back)
        int steep = fwd.y * (speed < 0 ? -1.f : 1.f) > DRIVE_CLIMB_MAX;
        if (steep) speed = actual;
        steer = lx / 32767.0f;   // right positive
        // drift (BotW: B and the stick sideways while going fast): starts above BOTW_DRIFT_ALLOW_V with the stick past
        // BOTW_DRIFT_ALLOW_ST, ends below BOTW_DRIFT_ABORT_V, with the stick back or B let go
        if (!drifting && (buttons & BUTTON_B) && speed > BOTW_DRIFT_ALLOW_V && fabsf(steer) > BOTW_DRIFT_ALLOW_ST && grounded) {
            drifting = 1, travel = fwd_h;
            rt_log("mastercycle: drift at %.1f m/s", speed);
        } else if (drifting && (!(buttons & BUTTON_B) || speed < BOTW_DRIFT_ABORT_V || fabsf(steer) < BOTW_DRIFT_ABORT_ST)) {
            drifting = 0;
        }
        if (airborne) drifting = 0;
        if (steep || airborne) ;   // no throttle on a wall or in the air: it keeps what it has
        else if (drifting) speed += (fminf(drive_vmax * BOTW_DRIFT_SPEED, speed) - speed) * fminf(1.0f, 2.0f * dt);
        else if (gas && !brake) speed += DRIVE_ACCEL * throttle * dt;
        else if (brake) speed -= DRIVE_BRAKE * dt;
        else speed -= (speed > 0 ? 1.f : -1.f) * fminf(fabsf(speed), DRIVE_COAST * dt);
        if (speed > drive_vmax) speed = drive_vmax;
        if (speed < -DRIVE_VREV) speed = -DRIVE_VREV;
        if (cell && !empty && (gas || fabsf(actual) > 1.0f)) battery_use(c, cell);
        // the sign of the yaw (about +y) that swings the nose toward the bike's right
        float toward_right = dot(v3(fwd_h.z, 0, -fwd_h.x), right_h) >= 0 ? 1.f : -1.f;
        float grip = fminf(1.0f, fabsf(speed) / 3.0f);
        yaw = steer * DRIVE_TURN * grip * (speed < 0 ? -1.f : 1.f) * toward_right;
        if (drifting) yaw *= DRIFT_TURN;
        if (airborne) yaw *= AIR_TURN;
        // turn on the spot while stopped, no gas or brake (BotW's spin turn)
        if (fabsf(actual) < 1.0f && !gas && !brake && fabsf(steer) > 0.5f) yaw = steer * SPIN_TURN * toward_right;
        // wheelie (BotW: the stick down while going; here the crouch button): starts with the bike within
        // BOTW_WHEELIE_RANGE of level, lasts while the button is held (B ends it), then none for WHEELIE_COOL_S
        float pitch_deg = asinf(fmaxf(-1.0f, fminf(1.0f, fwd.y))) * 57.29578f;
        if (!wheelie && pull && !(buttons & BUTTON_B) && speed > WHEELIE_MIN_V && grounded && wheelie_cool <= 0 &&
            fabsf(pitch_deg) < BOTW_WHEELIE_RANGE) {
            wheelie = 1, wheelie_pitch = pitch_deg;
            rt_log("mastercycle: wheelie at %.1f m/s", speed);
        } else if (wheelie && (!keep || (buttons & BUTTON_B))) {
            wheelie = 0, wheelie_cool = WHEELIE_COOL_S;
        }
        // jump (BotW: L) from the ground, BOTW_JUMP_INTERVAL apart
        if ((buttons & BUTTON_L) && !(prev_buttons & BUTTON_L) && grounded && jump_cool <= 0) {
            jump_cool = BOTW_JUMP_INTERVAL, jump_t = 0, s_jump = 1;
            rt_log("mastercycle: jump at %.1f m/s", speed);
        }
        // The climb the game's physics gave it is kept up to the cap; on a slope the cap is the rise the bike's pitch
        // (it lies on the ground) asks for at this speed, so it climbs the hill instead of the ground eating its speed.
        // The cap only limits the physics' own vertical speed and adds none, so off a ramp it still falls.
        // On the ground it may also climb up to DRIVE_CLIMB_GROUND times its speed: where a slope starts, the ground
        // turns its path upward before its pitch has followed, and capping that ate its speed there.
        float fy = speed < 0 ? -fwd.y : fwd.y;
        float rise = fy > 0 ? fy / sqrtf(fmaxf(0.05f, 1.0f - fy * fy)) : 0;   // tan of its pitch
        float up_max = fmaxf(DRIVE_UP_MAX, fabsf(speed) * rise * DRIVE_CLIMB);
        if (grounded) up_max = fmaxf(up_max, fabsf(speed) * DRIVE_CLIMB_GROUND);
        float vy = jump_t < JUMP_HOLD_S ? JUMP_UP : jump_t < 0.8f ? vel.y : fminf(vel.y, up_max);   // a jump is not capped
        // a rock or a ledge holding its front wheel: lifted over it (BotW's bike rolls over them)
        static float block_t, step_t, step_cool;
        if (step_cool > 0) step_cool -= dt;
        block_t = grounded && !steep && speed > STEP_MIN_V && actual < speed * STEP_BLOCK ? block_t + dt : 0;
        if (block_t > STEP_BLOCK_S && step_cool <= 0) step_t = STEP_UP_S, step_cool = STEP_AGAIN_S, block_t = 0;
        if (step_t > 0) step_t -= dt, vy = fmaxf(vy, STEP_UP);
        // a drift's travel turns toward the nose at DRIFT_GRIP only, so the bike slides with its rear out
        V3 dir = fwd_h;
        if (drifting) {
            V3 t = add(travel, mul(sub(fwd_h, travel), fminf(1.0f, DRIFT_GRIP * dt)));
            float tl = sqrtf(t.x * t.x + t.z * t.z);
            if (tl > 0.01f) travel = v3(t.x / tl, 0, t.z / tl);
            dir = travel;
        }
        if (!steep) set_vec(c, FN_SET_LINVEL, body, 0, add(mul(dir, speed), v3(0, vy, 0)));
        prev_buttons = buttons;
    }
    // The physics' own spin is changed one part at a time (setting the parts side by side would count a spin twice
    // once two of the axes line up): the spin about world up is the stick's yaw while seated, else damped; the roll
    // (about the bike's forward axis) is replaced by the pull toward the lean the turn asks for; the pitch (about its
    // right axis) is kept but bounded.
    float lean = steer * DRIVE_LEAN * (drifting ? 1.5f : 1.0f) * fminf(1.0f, fabsf(speed) / 10.0f);
    V3 want_up = add(v3(0, 1, 0), mul(right_h, tanf(lean)));
    want_up = mul(want_up, 1.0f / sqrtf(dot(want_up, want_up)));
    V3 err = cross(up, want_up);
    V3 w = ang;
    w.y = seated ? yaw : w.y * DRIVE_YAW_DAMP;
    float roll_err = dot(err, fwd);
    // (not with its nose steeply up or down: there a turn about its forward axis is mostly a turn about world up)
    float roll_max = seated && ((fabsf(roll_err) > DRIVE_ROLL_FAR && fl > 0.7f) || up.y < GUARD_UP) ? DRIVE_ROLL_HARD
                                                                                                       : DRIVE_ROLL_MAX;
    float rk = fmaxf(-roll_max, fminf(roll_max, roll_err * DRIVE_ROLL_K));
    w = add(w, mul(fwd, rk - dot(w, fwd)));
    float pr = dot(w, right);
    if (wheelie) {
        // nose up to WHEELIE_DEG above where it started, turning at BOTW_WHEELIE_RISE at most (a spin about the
        // bike's right axis lifts its nose: right x fwd = up, the axes being right, up, forward)
        float now_deg = asinf(fmaxf(-1.0f, fminf(1.0f, fwd.y))) * 57.29578f;
        float want = fmaxf(-BOTW_WHEELIE_RISE, fminf(BOTW_WHEELIE_RISE, (wheelie_pitch + WHEELIE_DEG - now_deg) * 8.0f));
        w = add(w, mul(right, want / 57.29578f - pr));
    } else if (airborne) {
        // in the air nothing turns it but what it took off with: that spin is damped by AIR_PITCH_DAMP a frame and
        // its nose is turned toward its path (the pitch of its velocity) at AIR_PITCH_FOLLOW at most, so it lands on
        // its wheels instead of flipping
        float hv = sqrtf(vel.x * vel.x + vel.z * vel.z);
        float path = atan2f(vel.y, fmaxf(hv, 0.1f)) * (dot(vel, fwd_h) < 0 ? -1.f : 1.f);
        float now = asinf(fmaxf(-1.0f, fminf(1.0f, fwd.y)));
        float follow = fmaxf(-AIR_PITCH_FOLLOW, fminf(AIR_PITCH_FOLLOW, (fmaxf(path, AIR_NOSE) - now) * 3.0f));
        float want = pr * AIR_PITCH_DAMP + follow * (1.0f - AIR_PITCH_DAMP);
        w = add(w, mul(right, want - pr));
    } else if (seated) {
        // ridden on the ground: the physics' pitch spin is bounded (nose down far tighter: that is the flip over the
        // front wheel) and its nose is pulled toward the pitch of its path
        static float path_s;
        float along = dot(vel, fwd_h), now = asinf(fmaxf(-1.0f, fminf(1.0f, fwd.y)));
        float path = fabsf(along) > 3.0f ? atan2f(vel.y, fabsf(along)) * (along < 0 ? -1.f : 1.f) : now;
        path_s += (path - path_s) * fminf(1.0f, dt / GROUND_PATH_S);
        float follow = fmaxf(-GROUND_PITCH_FOLLOW, fminf(GROUND_PITCH_FOLLOW, (path_s - now) * GROUND_PITCH_K));
        float want = fmaxf(-GROUND_NOSE_DOWN, fminf(DRIVE_PITCH_MAX, pr)) * GROUND_PITCH_KEEP +
                     follow * (1.0f - GROUND_PITCH_KEEP);
        if (now < path_s - GROUND_NOSE_LOW) want = fmaxf(want, GROUND_PITCH_FOLLOW);
        // its path already climbs (this frame's, not the smoothed one) and its nose lags: turned up fast
        if (path > now) want = fmaxf(want, fminf(GROUND_NOSE_UP, (path - now) * GROUND_NOSE_UP_K));
        w = add(w, mul(right, want - pr));
    } else {
        w = add(w, mul(right, fmaxf(-DRIVE_PITCH_MAX, fminf(DRIVE_PITCH_MAX, pr)) - pr));
    }
    if (seated) {
        // the posture guard: past either nose limit the pitch spin is at least the turn back, whatever the branch
        // above or the physics wanted
        float at = asinf(fmaxf(-1.0f, fminf(1.0f, fwd.y))), spin = dot(w, right);
        if (at > GUARD_NOSE_UP) {
            float back = -fminf(GUARD_RATE, (at - GUARD_NOSE_UP) * GUARD_K);
            if (spin > back) w = add(w, mul(right, back - spin));
        } else if (at < -GUARD_NOSE_DOWN) {
            float back = fminf(GUARD_RATE, (-GUARD_NOSE_DOWN - at) * GUARD_K);
            if (spin < back) w = add(w, mul(right, back - spin));
        }
    }
    set_vec(c, FN_SET_ANGVEL, body, 1, w);
    // poses only while seated (without a steering-stick seat, standing beside the bike is just standing)
    int trick = airborne ? 4 : wheelie ? 1 : drifting ? (steer < 0 ? 2 : 3) : 0;
    (void)near;
    if (player) ride_pose(c, player, seated, seated, dot(vel, fwd_h), trick);
    bike_pose(c, actor, dot(vel, fwd_h), seated ? steer : 0);
    snd_ride(1, seated, dot(vel, fwd_h), drive_vmax, s_gas, s_brake, drifting, wheelie, airborne, vel.y, s_empty, s_jump);
    if (fabsf(dot(vel, fwd_h)) > 2.0f) ground_log(pos, fabsf(dot(vel, fwd_h)));
    if (dust_on) {
        static int was_airborne;
        V3 wheel = sub(pos, mul(fwd_h, DUST_BACK));
        if (trail_on) {
            trail_step(c, airborne ? 0 : drifting ? drift_name : trail_name, wheel, r);
            if (was_airborne && !airborne) dust_spawn(c, land_name, pos, r, LAND_LIFE_NS);
        } else if (!airborne && fabsf(dot(vel, fwd_h)) > DUST_MIN_V) {
            dust_puff(c, drifting ? "EftLoc_MasterCycleDrift" : "EftLoc_MasterCycleDust", wheel);
        }
        was_airborne = airborne;
    }
    // standing still, B goes to the game, which lets Link off the steering-stick seat as on any Zonai vehicle;
    // while it moves B is the brake and drift
    let_b_through = fabsf(dot(vel, fwd_h)) < 1.0f && fabsf(speed) < 1.0f;
    if (seated) mask_until = plat_now_ns() + MASK_HOLD_NS;

    if (seated && now - last_log > 2000000000ull) {
        last_log = now;
        rt_log("mastercycle: drive speed %.1f m/s (moving %.1f), steer %.2f, buttons %#llx, roll error %.2f, nose "
               "%.2f, pitch spin %.2f rad/s", speed, dot(vel, fwd_h), steer, (unsigned long long)buttons,
               dot(err, fwd), fwd.y, dot(ang, right));
    }
}

static void frame_step(Cpu *c) {
    if (!blk || (bike_state == BIKE_NONE && fx_state == FX_NONE && !dust_live())) return;
    Cpu saved = *c;   // an inline point: the game's registers come back as they were
    fx_step(c);
    dust_step(c);
    if (bike_state != BIKE_LINKED && trail_slot >= 0) trail_drop();   // no bike, or a new one on its way
    if (bike_state == BIKE_NONE) {
        *c = saved;
        return;
    }
    if (bike_state == BIKE_WAIT) {
        if (plat_now_ns() >= wait_until) {
            bike_state = BIKE_NONE;
            bike_spawn(c, wait_pos, wait_rot, wait_n);
            if (bike_state == BIKE_PENDING) snd_shot("Motorcycle_Appear", 1.0f, 1.0f);
        }
    } else if (bike_state == BIKE_PENDING) {
        if (rt_call(c, MOD_MAIN_BASE + FN_REQ_DONE, 1, guest(blk->handle)) & 1) {
            uint64_t took = rt_call(c, MOD_MAIN_BASE + FN_REQ_TAKE, 4, guest(blk->handle), guest(blk->handle) + 8,
                                    (uint64_t)1, (uint64_t)0) & 1;
            int32_t id = *(int32_t *)(blk->handle + 0x18);
            rt_log("mastercycle: the bike is out (taken %u, id %d)", (unsigned)took, id);
            if (id == -1) handle_reset();
            else {
                bike_state = BIKE_LINKED;
                uint64_t made = bike_actor();
                int fades = made && !strcmp(blk->name, "MasterCycleZero") && strcmp(fx_arrive, "none");
                fade_since = fades ? plat_now_ns() : 0, fade_from = 0;
                if (!warp_ahead) {   // (see APPEAR_LEAD_NS)
                    if (made) fx_show(c, fx_arrive, (const float *)(uintptr_t)(made + 0x2b4));
                    appear_snd_at = fx_state == FX_PENDING ? plat_now_ns() + APPEAR_LEAD_NS : 0;
                    if (!appear_snd_at) snd_shot("Motorcycle_Appear", 1.0f, 1.0f);
                }
                warp_ahead = 0;
            }
        } else if (plat_now_ns() - pending_since > PENDING_NS) {
            rt_log("mastercycle: the summon did not finish in %llu s; given up", PENDING_NS / 1000000000ull);
            handle_reset();
        }
    } else {
        uint64_t actor = bike_actor();
        if (!actor) {
            rt_log("mastercycle: the bike is gone");
            link_hint_clear(), fade_since = fade_from = 0;
            snd_ride(0, 0, 0, drive_vmax, 0, 0, 0, 0, 0, 0, 0, 0);
            snd_shot("Motorcycle_Disappear", 1.0f, 1.0f);
            fx_show(c, fx_leave, bike_at);
            uint64_t player = player_actor();
            if (player) ride_pose(c, player, 0, 0, 0, 0);
            rt_call(c, MOD_MAIN_BASE + FN_LINK_DROP, 1, guest(blk->handle) + 8);   // as the plugin's Wolf Link, +0x69234
            handle_reset();
        } else if (!strcmp(blk->name, "MasterCycleZero")) {
            if (fade_since) {
                uint64_t now = plat_now_ns();
                float a = fade_from ? fminf(1.0f, (float)(now - fade_from) / (float)FADE_IN_NS) : 0.0f;
                float w = fade_from ? fmaxf(0.0f, 1.0f - (float)(now - fade_from) / (float)WARP_IN_NS) : 1.0f;
                if (model_alpha(c, actor, a)) {
                    model_warp(actor, w);
                    // The game shows the warp look only while Link's own model has a warp amount above zero
                    // (seen in play: the bike alone never showed it, with Link's it did), so he gets
                    // LINK_WARP_HINT, too little to see on him, while the bike comes out of its warp.
                    if (link_warp) {
                        uint64_t pl = player_actor();
                        if (pl) model_warp(pl, w > 0.0f ? LINK_WARP_HINT : 0.0f);
                        link_hint = w > 0.0f;
                    }
                    if (!fade_from) {
                        fade_from = now;
                        rt_log("mastercycle: the bike's model fades in (ready after %llu ms)",
                               (unsigned long long)((now - fade_since) / 1000000));
                    } else if (a >= 1.0f && w <= 0.0f) {
                        rt_log("mastercycle: the bike's model is solid");
                        fade_since = fade_from = 0;
                    }
                } else if (now - fade_since > FADE_WAIT_NS) {
                    rt_log("mastercycle: the bike's model was not ready in %llu s; no fade",
                           FADE_WAIT_NS / 1000000000ull);
                    fade_since = fade_from = 0;
                }
            }
            drive(c, actor);
        }
    }
    *c = saved;
}
#endif

void mastercycle_attach(void) {
    if (!RT_V143) return;
    const char *e = cfg_get("TOTK_MASTER_CYCLE");
    if (e && !strcmp(e, "0")) return;
    for (int i = 0; i < ldr_count(); i++) {
        const RtLoaded *m = ldr_module(i);
        if (!m->plugin || m->size < PROVIDER_SLOT + 8) continue;
        int ok = 1;
        for (unsigned k = 0; ok && k < sizeof known / sizeof *known; k++)
            ok = !memcmp((const void *)(uintptr_t)(m->base + known[k].off), known[k].w, sizeof known[k].w);
        if (!ok) continue;
        uint64_t slot = m->base + PROVIDER_SLOT;
        if (u64_at(slot)) {
            rt_log("mastercycle: %s already has a wheel page provider (%#llx); no Master Cycle wedge", m->name,
                   (unsigned long long)u64_at(slot));
            return;
        }
        if (!blk && !(blk = mem_kernel_alloc(sizeof *blk, 16))) {
            rt_log("mastercycle: no guest memory for the wheel page");
            return;
        }
        strcpy(blk->icon, "UI/Tex/Icon/Obj_AmiiboItem.bntx");   // the Master Cycle Zero mod's icon
        // TOTK_MASTER_CYCLE_ACTOR: another actor to summon instead (a test of the request with a game actor)
        const char *actor = cfg_get("TOTK_MASTER_CYCLE_ACTOR");
        if (!actor || !*actor || strlen(actor) >= sizeof blk->name) actor = "MasterCycleZero";
        strcpy(blk->name, actor);
        strcpy(blk->ride_name, "MasterCycleRide");
        strcpy(blk->speed_name, "MasterCycleSpeed");
        strcpy(blk->trick_name, "MasterCycleTrick");
        blk->bb_name[0] = guest(blk->ride_name), blk->bb_name[1] = guest(blk->speed_name);
        blk->bb_name[2] = guest(blk->trick_name);
        strcpy(blk->wheel_name, "WheelRate"), strcpy(blk->steerl_name, "SteerL"), strcpy(blk->steerr_name, "SteerR");
        blk->bb_name[3] = guest(blk->wheel_name), blk->bb_name[4] = guest(blk->steerl_name);
        blk->bb_name[5] = guest(blk->steerr_name);
        const char *cap = "Master Cycle Zero";
        for (int k = 0; cap[k]; k++) blk->caption[k] = (uint8_t)cap[k];
        blk->provider[0] = 0;
        blk->provider[1] = HOST_ICON;
        blk->provider[2] = HOST_PICKABLE;
        blk->provider[3] = HOST_FLAG2;
        blk->provider[4] = HOST_CAPTION;
        blk->provider[5] = HOST_PICK;
        *(volatile uint64_t *)(uintptr_t)slot = guest(blk->provider);
        handle_reset();
        rt_log("mastercycle: Master Cycle Zero wedge on the third page of %s's wheel (BotW Abilities) "
               "(TOTK_MASTER_CYCLE=0: none)", m->name);
#ifdef RT_INLINE_COUNT
        const char *v = cfg_get("TOTK_MASTER_CYCLE_SPEED");
        if (v && atof(v) >= 5 && atof(v) <= 60) drive_vmax = (float)atof(v);
        const char *bat = cfg_get("TOTK_MASTER_CYCLE_BATTERY");
        if (bat && !strcmp(bat, "0")) battery_s = 0;
        else if (bat && atof(bat) >= 30 && atof(bat) <= 3600) battery_s = (float)atof(bat);
        const char *fa = cfg_get("TOTK_MASTER_CYCLE_FX_ARRIVE"), *fl = cfg_get("TOTK_MASTER_CYCLE_FX_LEAVE");
        if (fa && strlen(fa) < sizeof fx_arrive) strcpy(fx_arrive, fa);
        if (fl && strlen(fl) < sizeof fx_leave) strcpy(fx_leave, fl);
        const char *pin = cfg_get("TOTK_MASTER_CYCLE_PIN");
        if (pin && !strcmp(pin, "1")) pin_link = 1;
        const char *d = cfg_get("TOTK_MASTER_CYCLE_DRIVE");
        if (d && !strcmp(d, "0")) rt_log("mastercycle: riding off (TOTK_MASTER_CYCLE_DRIVE=0)");
        else if (!rt_inline_host(FRAME_STEP, frame_step))
            rt_log("mastercycle: this build has no inline point at main+%#x (patches-v143.txt); no riding", FRAME_STEP);
        ground_hooks = rt_inline_host(GROUND_Q1, ground_q1) + rt_inline_host(GROUND_Q2, ground_q2) +
                       rt_inline_host(GROUND_Q3, ground_q3) + rt_inline_host(GROUND_Q4, ground_q4);
        rt_log("mastercycle: ground survey: %d of 4 inline points in this build", ground_hooks);
        const char *wt = cfg_get("TOTK_MASTER_CYCLE_WARP_LINK");
        link_warp = !(wt && *wt == '0');
        const char *du = cfg_get("TOTK_MASTER_CYCLE_DUST");
        dust_on = !(du && *du == '0');
        const char *tr = cfg_get("TOTK_MASTER_CYCLE_TRAIL");
        trail_on = !(tr && *tr == '0');
        const char *gr = cfg_get("TOTK_MASTER_CYCLE_GROUND");
        static const char *const grounds[] = {"Snow", "Sand", "Soil", "Stone", "Water", "Wet", "Mud"};
        for (size_t g = 0; gr && g < sizeof grounds / sizeof *grounds; g++) {
            const char *a = gr, *b = grounds[g];
            while (*a && *b && (*a | 0x20) == (*b | 0x20)) a++, b++;
            if (*a || *b) continue;
            snprintf(trail_name, sizeof trail_name, "EftLoc_MasterCycleTrail%s", grounds[g]);
            snprintf(drift_name, sizeof drift_name, "EftLoc_MasterCycleTrailDrift%s", grounds[g]);
            snprintf(land_name, sizeof land_name, "EftLoc_MasterCycleLand%s", grounds[g]);
            rt_log("mastercycle: ground effects forced to %s", grounds[g]);
        }
        const char *fight = cfg_get("TOTK_MASTER_CYCLE_FIGHT");
        if (fight && !strcmp(fight, "1")) {
            if (rt_inline_host(FIGHT_MOUNT, fight_mount))
                rt_log("mastercycle: Link fights from the bike as from a horse (TOTK_MASTER_CYCLE_FIGHT=1, a trial)");
            else
                rt_log("mastercycle: this build has no inline point at main+%#x (patches-v143.txt); no fighting from "
                       "the bike", FIGHT_MOUNT);
        }
        if (!rt_inline_host(NPAD_READ, npad_step))
            rt_log("mastercycle: this build has no inline point at main+%#x (patches-v143.txt): the game still sees "
                   "the bike's buttons while Link rides", NPAD_READ);
#endif
        return;
    }
    rt_log("mastercycle: no BotW Abilities plugin of the build this code knows; no Master Cycle wedge");
}

__attribute__((constructor)) static void mastercycle_register(void) {
    rt_register_host(HOST_ICON, host_icon);
    rt_register_host(HOST_PICKABLE, host_pickable);
    rt_register_host(HOST_FLAG2, host_flag2);
    rt_register_host(HOST_CAPTION, host_caption);
    rt_register_host(HOST_PICK, host_pick);
}

#else
void mastercycle_attach(void) {}
#endif
