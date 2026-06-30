/*
 * linkdog_controller.c
 *
 * Replicates the LinkDog robot movement logic (stepFlag state machine) on
 * cube-49 / xingzhi hardware.  Runs a 20 ms FreeRTOS task that increments
 * servo angles according to the current action, mirroring the original
 * Arduino main-loop behaviour.
 *
 * Servo mapping (linkdog → cube-49 otto):
 *   LH (left  hand)  → SERVO_LF (id 0)
 *   RH (right hand)  → SERVO_RF (id 1)
 *   LL (left  leg)   → SERVO_LB (id 2)
 *   RL (right leg)   → SERVO_RB (id 3)
 */

#include "linkdog_controller.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "nvs.h"

static const char *TAG = "linkdog";

/* -----------------------------------------------------------------------
 * External C-linkage from otto_controller.cc
 * --------------------------------------------------------------------- */
extern void otto_controller_set_servo_angle(int servo_id, int angle);
extern void otto_controller_detach_servos(void);

/* C-callable wrappers từ otto_controller.cc (blocking actions) */
extern void otto_dog_bow(int delay_time);
extern void otto_dog_toilet(int hold_ms, int speed_delay);

/* BgPlayer C wrapper — defined in bg_player.cc */
extern void BgPlayer_Play(const char* filepath);
extern void BgPlayer_Stop(void);
extern void otto_controller_attach_servos(void);

/* OGG sound player — gọi trực tiếp Application::PlaySound() rồi block chờ
 * WaitForPlaybackQueueEmpty(). BLOCKING cho đến khi speaker phát xong.
 * An toàn từ linkdog PSRAM task (AudioService dùng mutex nội bộ).
 * name: "barking1","barking2","barking3","eat","drink","actcute",
 *       "wronged","sleep1","sleep2","shiver","fart","pee" */
extern void linkdog_play_ogg(const char* name);

/* -----------------------------------------------------------------------
 * Constants (matching linkdog original)
 * --------------------------------------------------------------------- */
#define THRESHOLD_ANGLE  65
#define SPEED_MIN        2
#define SPEED_MAX        10
#define STEP_MS          20   /* task period (ms) */

/* -----------------------------------------------------------------------
 * Module state (accessed only from the linkdog task)
 * --------------------------------------------------------------------- */
static volatile int  g_action    = LD_ACTION_NONE;
static volatile int  g_speed     = 6;
static volatile bool g_stop_req  = false;
static volatile int  g_ticks_remaining = 0;  /* 0 = chạy liên tục; >0 = đếm xuống mỗi STEP_MS */

/* 1 bước = 2000ms = 2000/STEP_MS ticks */
#define TICKS_PER_STEP  (2000 / STEP_MS)

static int lh = 90, rh = 90, ll = 90, rl = 90;
static int stepFlag = 0;
static int lastAction = LD_ACTION_NONE;

/* Tail oscillation state (period = 2 * TAIL_HALF_TICKS * STEP_MS) */
#define TAIL_HALF_TICKS  12   /* 12 × 20ms = 240ms per side → ~480ms full wag */
#define TAIL_LEFT        40
#define TAIL_RIGHT       140
#define TAIL_CENTER      90
static int tail_tick = 0;     /* counts ticks within one half-period */
static int tail_side = 0;     /* 0 = left, 1 = right */
static int tail_idle_set = 0; /* 1 = center already written */
static volatile int g_stretch_phase_lock = 0; /* protect stretch_phase from reset */
static volatile int g_stepflag_lock = 0;      /* protect stepFlag when jumping leftright/frontback phase */
static volatile int g_stepflag_val  = 0;
static volatile int g_one_shot = 0;           /* 0=loop, 1=run 1 cycle then stop (used by phase debug) */
static volatile int g_action_p1 = 0;          /* param 1 for ex actions (bow delay, scratch count, etc.) */
static volatile int g_action_p2 = 0;          /* param 2 for ex actions (speed_delay_ms) */

/* "Đang chạy" flag cho one-shot blocking actions (poses + otto bow/scratch...).
 * Các case pose đặt g_action=NONE ngay đầu rồi block ~4s, nên KHÔNG thể dùng
 * g_action để biết pose đã xong. Flag này set=1 lúc gọi set_action_ex và chỉ
 * clear=0 SAU KHI case blocking chạy xong. linkdog_wait_done() poll flag này. */
static volatile int g_oneshot_running = 0;

/* Sync Control hook (broadcasts MASTER actions over ESP-NOW). */
static linkdog_hook_t g_action_hook = NULL;

/* Calibration angles (NVS-backed, loaded by webserver at startup) */
static int g_home_lh = 90, g_home_rh = 90, g_home_ll = 90, g_home_rl = 90;
static int g_lie_lh  = 15, g_lie_rh  = 15, g_lie_ll  = 15, g_lie_rl  = 15;

/* Idle servo detach: after IDLE_DETACH_TICKS of inactivity, lie down then
 * detach PWM from all servos to save power.  Re-attach on next action. */
#define IDLE_DETACH_TICKS  (5000 / STEP_MS)  /* 5 s of no action */
static int  g_idle_ticks          = 0;   /* ticks while LD_ACTION_NONE */
static bool g_idle_detach_pending = false; /* getdown triggered for detach */
static bool g_servos_detached     = false; /* servos currently detached */

/* Touch sensor mode (saved to NVS key "touch_mode"):
 *  1=gãi ngứa  2=bắt tay  3=lắc mông  4=không gì  5=bg1.mp3+vẩy đuôi
 *  6=đánh thức+2.mp3  7=bị đánh+9.mp3 */
static int8_t g_touch_mode = 2;  /* default: bắt tay */
void touch_mode_set(int mode) { g_touch_mode = (int8_t)mode; }
int  touch_mode_get(void)     { return (int)g_touch_mode; }

/* -----------------------------------------------------------------------
 * Helpers
 * --------------------------------------------------------------------- */
static inline void clamp_angles(void)
{
    if (lh < 0) lh = 0; else if (lh > 180) lh = 180;
    if (rh < 0) rh = 0; else if (rh > 180) rh = 180;
    if (ll < 0) ll = 0; else if (ll > 180) ll = 180;
    if (rl < 0) rl = 0; else if (rl > 180) rl = 180;
}

static void write_servos(void)
{
    clamp_angles();
    otto_controller_set_servo_angle(LD_SERVO_LH, lh);
    otto_controller_set_servo_angle(LD_SERVO_RH, rh);
    otto_controller_set_servo_angle(LD_SERVO_LL, ll);
    otto_controller_set_servo_angle(LD_SERVO_RL, rl);
}

static void reset_to_stand(void)
{
    lh = g_home_lh; rh = g_home_rh; ll = g_home_ll; rl = g_home_rl;
    stepFlag = 0;
    write_servos();
}

/* -----------------------------------------------------------------------
 * Movement implementations (direct port of linkdog state machine)
 * --------------------------------------------------------------------- */
static void action_forward(int spd)
{
    if (stepFlag == 0) {
        lh -= spd; rl -= spd;
        if (lh <= THRESHOLD_ANGLE) stepFlag = 1;
    } else if (stepFlag == 1) {
        rh += spd; ll += spd;
        if (rh >= (180 - THRESHOLD_ANGLE)) stepFlag = 2;
    } else if (stepFlag == 2) {
        lh += spd; rl += spd;
        if (lh >= 90) stepFlag = 3;
    } else if (stepFlag == 3) {
        rh -= spd; ll -= spd;
        if (rh <= THRESHOLD_ANGLE) stepFlag = 4;
    } else if (stepFlag == 4) {
        lh += spd; rl += spd;
        if (lh >= (180 - THRESHOLD_ANGLE)) stepFlag = 5;
    } else if (stepFlag == 5) {
        rh += spd; ll += spd;
        if (rh >= 90) stepFlag = 6;
    } else if (stepFlag == 6) {
        lh -= spd; rl -= spd;
        if (lh <= 90) stepFlag = 0;
    }
    write_servos();
}

static void action_backward(int spd)
{
    if (stepFlag == 0) {
        lh += spd; rl += spd;
        if (lh >= (180 - THRESHOLD_ANGLE)) stepFlag = 1;
    } else if (stepFlag == 1) {
        rh -= spd; ll -= spd;
        if (rh <= THRESHOLD_ANGLE) stepFlag = 2;
    } else if (stepFlag == 2) {
        lh -= spd; rl -= spd;
        if (lh <= 90) stepFlag = 3;
    } else if (stepFlag == 3) {
        rh += spd; ll += spd;
        if (rh >= (180 - THRESHOLD_ANGLE)) stepFlag = 4;
    } else if (stepFlag == 4) {
        lh -= spd; rl -= spd;
        if (lh <= THRESHOLD_ANGLE) stepFlag = 5;
    } else if (stepFlag == 5) {
        rh -= spd; ll -= spd;
        if (rh <= 90) stepFlag = 6;
    } else if (stepFlag == 6) {
        lh += spd; rl += spd;
        if (lh >= 90) stepFlag = 0;
    }
    write_servos();
}

static void action_left(int spd)
{
    if (stepFlag == 0) {
        rh -= spd; ll += spd;
        if (rh <= THRESHOLD_ANGLE) stepFlag = 1;
    } else if (stepFlag == 1) {
        rl += spd; lh -= spd;
        if (rl >= (180 - THRESHOLD_ANGLE)) stepFlag = 2;
    } else if (stepFlag == 2) {
        rh += spd; ll -= spd;
        if (rh >= 90) stepFlag = 3;
    } else if (stepFlag == 3) {
        rl -= spd; lh += spd;
        if (rl <= 90) stepFlag = 0;
    }
    write_servos();
}

static void action_right(int spd)
{
    if (stepFlag == 0) {
        lh -= spd; rl += spd;
        if (lh <= THRESHOLD_ANGLE) stepFlag = 1;
    } else if (stepFlag == 1) {
        ll += spd; rh -= spd;
        if (ll >= (180 - THRESHOLD_ANGLE)) stepFlag = 2;
    } else if (stepFlag == 2) {
        lh += spd; rl -= spd;
        if (lh >= 90) stepFlag = 3;
    } else if (stepFlag == 3) {
        ll -= spd; rh += spd;
        if (ll <= 90) stepFlag = 0;
    }
    write_servos();
}

/* ----------------------------------------------------------------------- *
 * Helper: move *val toward target by step, clamp at target, return true
 * when already at target.
 * --------------------------------------------------------------------- */
static inline bool move_to(int *val, int target, int step)
{
    if (*val == target) return true;
    if (*val < target) { *val += step; if (*val > target) *val = target; }
    else               { *val -= step; if (*val < target) *val = target; }
    return (*val == target);
}

/* One-shot actions: run to completion then set action = NONE.
 * Angles match the original linkdog source code (logical angles before
 * hardware reversal; otto_movements ServoWrite() handles the RH/RL flip
 * exactly as original linkdog updateServo() does).
 */

/* standUp: legs → g_home_ll/rl first, then arms → g_home_lh/rh */
static int standup_phase = 0;
static void action_standup(int spd)
{
    (void)spd;
    if (standup_phase == 0) {
        bool a = move_to(&ll, g_home_ll, 3);
        bool b = move_to(&rl, g_home_rl, 3);
        write_servos();
        if (a && b) standup_phase = 1;
    } else {
        bool a = move_to(&lh, g_home_lh, 5);
        bool b = move_to(&rh, g_home_rh, 5);
        write_servos();
        if (a && b) { g_action = LD_ACTION_NONE; standup_phase = 0; }
    }
}

/* getDown: legs → g_lie_ll/rl first, then arms → g_lie_lh/rh */
static int getdown_phase = 0;
static void action_getdown(int spd)
{
    (void)spd;
    if (getdown_phase == 0) {
        bool a = move_to(&ll, g_lie_ll, 5);
        bool b = move_to(&rl, g_lie_rl, 5);
        write_servos();
        if (a && b) getdown_phase = 1;
    } else {
        bool a = move_to(&lh, g_lie_lh, 5);
        bool b = move_to(&rh, g_lie_rh, 5);
        write_servos();
        if (a && b) { g_action = LD_ACTION_NONE; getdown_phase = 0; }
    }
}

/* sitDown: legs → 40 first (step 3), then arms → 100 (step 5) */
static int sitdown_phase = 0;
static void action_sitdown(int spd)
{
    (void)spd;
    if (sitdown_phase == 0) {
        bool a = move_to(&ll, 40, 3);
        bool b = move_to(&rl, 40, 3);
        write_servos();
        if (a && b) sitdown_phase = 1;
    } else {
        bool a = move_to(&lh, 100, 5);
        bool b = move_to(&rh, 100, 5);
        write_servos();
        if (a && b) { g_action = LD_ACTION_NONE; sitdown_phase = 0; }
    }
}

/* stretch: 10-phase state machine matching original linkdog stretch():
 *  0-1  standUp (legs then arms to 90)
 *  2    lower arms (-3/tick) and legs (-1/tick) until lh ≤ 15
 *  3-4  bounce arms up to 25, down to 14, × 2
 *  5    push all four limbs up (+3/tick) until ll ≥ 165
 *  6-7  bounce legs down to 155, up to 165, × 2
 *  8    arms return (-1/tick) until lh ≤ 90
 *  9    legs return (-3/tick) until ll ≤ 90
 */
static int stretch_phase = 0;
static int stretch_bounce = 0;
static void action_stretch(int spd)
{
    /* s1: fine step (~1/3 of spd, min 1); s2: medium step (~1/2 of spd, min 1) */
    int s1 = (spd + 2) / 3; if (s1 < 1) s1 = 1;
    int s2 = (spd + 1) / 2; if (s2 < 1) s2 = 1;
    switch (stretch_phase) {
    case 0:  /* standUp phase A: legs → 90 */
        { bool a = move_to(&ll, 90, spd); bool b = move_to(&rl, 90, spd);
          write_servos(); if (a && b) stretch_phase = 1; }
        break;
    case 1:  /* standUp phase B: arms → 90 */
        { bool a = move_to(&lh, 90, spd); bool b = move_to(&rh, 90, spd);
          write_servos(); if (a && b) stretch_phase = 2; }
        break;
    case 2:  /* lower arms (−spd) and legs (−s1) until lh ≤ 15 */
        lh -= spd; if (lh < 0) lh = 0;
        rh -= spd; if (rh < 0) rh = 0;
        ll -= s1;  if (ll < 0) ll = 0;
        rl -= s1;  if (rl < 0) rl = 0;
        write_servos();
        if (lh <= 15) { stretch_phase = 3; stretch_bounce = 0; }
        break;
    case 3:  /* bounce arms up (+s1) until ≥ 25 */
        lh += s1; rh += s1;
        write_servos();
        if (lh >= 25) stretch_phase = 4;
        break;
    case 4:  /* bounce arms down (−s2) until ≤ 14 */
        lh -= s2; if (lh < 0) lh = 0;
        rh -= s2; if (rh < 0) rh = 0;
        write_servos();
        if (lh <= 14) {
            stretch_bounce++;
            stretch_phase = (stretch_bounce < 2) ? 3 : 5;
        }
        break;
    case 5:  /* push all limbs up (+spd) until ll ≥ 165 */
        lh += spd; if (lh > 180) lh = 180;
        rh += spd; if (rh > 180) rh = 180;
        ll += spd; if (ll > 180) ll = 180;
        rl += spd; if (rl > 180) rl = 180;
        write_servos();
        if (ll >= 165) { stretch_phase = 6; stretch_bounce = 0; }
        break;
    case 6:  /* bounce legs down (−s1) until ≤ 155 */
        ll -= s1; rl -= s1;
        write_servos();
        if (ll <= 155) stretch_phase = 7;
        break;
    case 7:  /* bounce legs up (+s2) until ≥ 165 */
        ll += s2; if (ll > 180) ll = 180;
        rl += s2; if (rl > 180) rl = 180;
        write_servos();
        if (ll >= 165) {
            stretch_bounce++;
            stretch_phase = (stretch_bounce < 2) ? 6 : 8;
        }
        break;
    case 8:  /* arms return (−s1) until lh ≤ 90 */
        lh -= s1; if (lh < 0) lh = 0;
        rh -= s1; if (rh < 0) rh = 0;
        write_servos();
        if (lh <= 90) { lh = 90; rh = 90; stretch_phase = 9; }
        break;
    case 9:  /* legs return (−spd) until ll ≤ 90, then snap to home */
        ll -= spd; if (ll < 0) ll = 0;
        rl -= spd; if (rl < 0) rl = 0;
        write_servos();
        if (ll <= 90) {
            stretch_phase = 0; stretch_bounce = 0;
            g_action = LD_ACTION_NONE;
            reset_to_stand();
        }
        break;
    }
}

/* handshake: sit down first, then wave RH between 15 and 50 continuously.
 * Phases 0-1 mirror sitDown; phases 2-3 loop until stop is requested.
 */
static int shake_phase = 0;
static void action_handshake(int spd)
{
    (void)spd;
    switch (shake_phase) {
    case 0:  /* sitDown phase A: legs → 40 */
        { bool a = move_to(&ll, 40, 3); bool b = move_to(&rl, 40, 3);
          write_servos(); if (a && b) shake_phase = 1; }
        break;
    case 1:  /* sitDown phase B: arms → 100 */
        { bool a = move_to(&lh, 100, 5); bool b = move_to(&rh, 100, 5);
          write_servos(); if (a && b) shake_phase = 2; }
        break;
    case 2:  /* wave RH down to 15 */
        rh -= 5; if (rh < 0) rh = 0;
        write_servos();
        if (rh <= 15) { rh = 15; shake_phase = 3; }
        break;
    case 3:  /* wave RH up to 50 */
        rh += 5;
        write_servos();
        if (rh >= 50) { rh = 50; shake_phase = 2; }
        break;
    }
}

/* -----------------------------------------------------------------------
 * Continuous animations (run until action changes)
 * --------------------------------------------------------------------- */

/* crawl: phase 0 = flatten legs to 180, phases 1-6 = arm crawl loop */
static void action_crawl(int spd)
{
    if (stepFlag == 0) {
        bool a = move_to(&ll, 180, spd);
        bool b = move_to(&rl, 180, spd);
        write_servos();
        if (a && b) stepFlag = 1;
        return;
    }
    if (stepFlag == 1) {
        lh -= spd; if (lh <= 60) { lh = 60; stepFlag = 2; }
    } else if (stepFlag == 2) {
        rh += spd; if (rh >= 140) { rh = 140; stepFlag = 3; }
    } else if (stepFlag == 3) {
        lh += spd; if (lh >= 100) { lh = 100; stepFlag = 4; }
    } else if (stepFlag == 4) {
        rh -= spd; if (rh <= 60) { rh = 60; stepFlag = 5; }
    } else if (stepFlag == 5) {
        lh += spd; if (lh >= 140) { lh = 140; stepFlag = 6; }
    } else {
        rh += spd; if (rh >= 100) { rh = 100; stepFlag = 1; }
    }
    write_servos();
}

/* leftRight: init → lean left → lean right → lean left → return home → stop
 * stepFlag 0: rh/rl → 20 (asymmetric start)
 * stepFlag 1: lean left  — lh/ll↓(→20), rh/rl↑(→90)  [left side low]
 * stepFlag 2: lean right — lh/ll↑(→90), rh/rl↓(→20)  [right side high]
 * stepFlag 3: lean left  — lh/ll↓(→20), rh/rl↑(→90)  [left side low again]
 * stepFlag 4: return home — all → 90
 */
static void action_leftright(int spd)
{
    if (stepFlag == 0) {
        /* Initialise: bring rh/rl to 20 for asymmetric lean-left start */
        bool a = move_to(&rh, 20, spd);
        bool b = move_to(&rl, 20, spd);
        write_servos();
        if (a && b) stepFlag = 1;
    } else if (stepFlag == 1) {
        /* Lean left: left side goes down, right side comes up to neutral */
        lh -= spd; if (lh < 0) lh = 0;
        rh += spd; if (rh > 180) rh = 180;
        ll -= spd; if (ll < 0) ll = 0;
        rl += spd; if (rl > 180) rl = 180;
        write_servos();
        if (lh <= 20) stepFlag = 2;
    } else if (stepFlag == 2) {
        /* Lean right: left side comes back up, right side goes down */
        lh += spd; if (lh > 180) lh = 180;
        rh -= spd; if (rh < 0) rh = 0;
        ll += spd; if (ll > 180) ll = 180;
        rl -= spd; if (rl < 0) rl = 0;
        write_servos();
        /* End of phase 2: lh≈90, rh≈20, ll≈90, rl≈20 — go to phase 3 (lean left again) */
        if (lh >= 90) stepFlag = 3;
    } else if (stepFlag == 3) {
        /* Lean left again: mirror of phase 1, starting from right-lean position */
        lh -= spd; if (lh < 0) lh = 0;
        rh += spd; if (rh > 180) rh = 180;
        ll -= spd; if (ll < 0) ll = 0;
        rl += spd; if (rl > 180) rl = 180;
        write_servos();
        /* End of phase 3: lh≈20, rh≈90 — same as end of phase 1.
         * Loop: jump to phase 2 (right). One-shot: go to phase 4 (home). */
        if (lh <= 20) stepFlag = g_one_shot ? 4 : 2;
    } else {
        /* Return home (one-shot only) */
        bool a = move_to(&lh, 90, spd);
        bool b = move_to(&rh, 90, spd);
        bool c = move_to(&ll, 90, spd);
        bool d = move_to(&rl, 90, spd);
        write_servos();
        if (a && b && c && d) { g_action = LD_ACTION_NONE; stepFlag = 0; }
    }
}

/* frontBack: 1 full cycle — init → all down → all up → return home → stop
 * stepFlag 0: ll/rl → 160 (legs raised, init tilt)
 * stepFlag 1: all limbs down (→ ~20)
 * stepFlag 2: all limbs up (→ ~90)
 * stepFlag 3: return home — all → 90
 */
static void action_frontback(int spd)
{
    if (stepFlag == 0) {
        /* Initialise: raise legs to 160 for front-back tilt start */
        bool a = move_to(&ll, 160, spd);
        bool b = move_to(&rl, 160, spd);
        write_servos();
        if (a && b) stepFlag = 1;
    } else if (stepFlag == 1) {
        /* All limbs down */
        lh -= spd; if (lh < 0) lh = 0;
        rh -= spd; if (rh < 0) rh = 0;
        ll -= spd; if (ll < 0) ll = 0;
        rl -= spd; if (rl < 0) rl = 0;
        write_servos();
        if (lh <= 20) stepFlag = 2;
    } else if (stepFlag == 2) {
        /* All limbs up */
        lh += spd; if (lh > 180) lh = 180;
        rh += spd; if (rh > 180) rh = 180;
        ll += spd; if (ll > 180) ll = 180;
        rl += spd; if (rl > 180) rl = 180;
        write_servos();
        /* End of phase 2: lh≈90, rh≈90, ll≈160, rl≈160 — exactly phase-1 start state.
         * Loop: jump directly to phase 1.
         * One-shot: go to phase 3 (return home then stop). */
        if (lh >= 90) stepFlag = g_one_shot ? 3 : 1;
    } else {
        /* Return home (one-shot only) */
        bool a = move_to(&lh, 90, spd);
        bool b = move_to(&rh, 90, spd);
        bool c = move_to(&ll, 90, spd);
        bool d = move_to(&rl, 90, spd);
        write_servos();
        if (a && b && c && d) { g_action = LD_ACTION_NONE; stepFlag = 0; }
    }
}

/* headFwd: standUp → all→(arms=140,legs=150) wait → arms→90 wait → legs→90 */
static int headfwd_phase = 0;
static int headfwd_wait  = 0;
static void action_headfwd(int spd)
{
    (void)spd;
    switch (headfwd_phase) {
    case 0:  /* ensure standing: legs → 90 */
        { bool a = move_to(&ll, 90, 3); bool b = move_to(&rl, 90, 3);
          write_servos(); if (a && b) headfwd_phase = 1; }
        break;
    case 1:  /* arms → 90 */
        { bool a = move_to(&lh, 90, 5); bool b = move_to(&rh, 90, 5);
          write_servos(); if (a && b) headfwd_phase = 2; }
        break;
    case 2:  /* push arms=140 legs=150 then wait 200ms (10 ticks) */
        lh = 140; rh = 140; ll = 150; rl = 150;
        write_servos();
        headfwd_wait = 0; headfwd_phase = 3;
        break;
    case 3:
        if (++headfwd_wait >= 10) headfwd_phase = 4;
        break;
    case 4:  /* arms → 90, wait 100ms (5 ticks) */
        lh = 90; rh = 90; write_servos();
        headfwd_wait = 0; headfwd_phase = 5;
        break;
    case 5:
        if (++headfwd_wait >= 5) headfwd_phase = 6;
        break;
    case 6:  /* done: snap to home */
        headfwd_phase = 0; headfwd_wait = 0;
        g_action = LD_ACTION_NONE;
        reset_to_stand();
        break;
    }
}

/* headBack: standUp → all→(arms=30,legs=40) wait → legs→90 wait → arms→90 */
static int headback_phase = 0;
static int headback_wait  = 0;
static void action_headback(int spd)
{
    (void)spd;
    switch (headback_phase) {
    case 0:
        { bool a = move_to(&ll, 90, 3); bool b = move_to(&rl, 90, 3);
          write_servos(); if (a && b) headback_phase = 1; }
        break;
    case 1:
        { bool a = move_to(&lh, 90, 5); bool b = move_to(&rh, 90, 5);
          write_servos(); if (a && b) headback_phase = 2; }
        break;
    case 2:
        lh = 30; rh = 30; ll = 40; rl = 40;
        write_servos();
        headback_wait = 0; headback_phase = 3;
        break;
    case 3:
        if (++headback_wait >= 10) headback_phase = 4;
        break;
    case 4:
        ll = 90; rl = 90; write_servos();
        headback_wait = 0; headback_phase = 5;
        break;
    case 5:
        if (++headback_wait >= 5) headback_phase = 6;
        break;
    case 6:  /* done: snap to home */
        headback_phase = 0; headback_wait = 0;
        g_action = LD_ACTION_NONE;
        reset_to_stand();
        break;
    }
}

/* kickLeft: LH 90 → 0 → 90  (one-shot, kicks with left front arm) */
static int kickleft_phase = 0;
static void action_kickleft(int spd)
{
    switch (kickleft_phase) {
    case 0:  /* kick forward: LH → 0 */
        { bool a = move_to(&lh, 0, spd); write_servos(); if (a) kickleft_phase = 1; }
        break;
    case 1:  /* return: LH → 90 */
        { bool a = move_to(&lh, 90, spd); write_servos();
          if (a) { kickleft_phase = 0; g_action = LD_ACTION_NONE; } }
        break;
    }
}

/* kickRight: RH 90 → 0 → 90  (one-shot, kicks with right front arm) */
static int kickright_phase = 0;
static void action_kickright(int spd)
{
    switch (kickright_phase) {
    case 0:  /* kick forward: RH → 0 */
        { bool a = move_to(&rh, 0, spd); write_servos(); if (a) kickright_phase = 1; }
        break;
    case 1:  /* return: RH → 90 */
        { bool a = move_to(&rh, 90, spd); write_servos();
          if (a) { kickright_phase = 0; g_action = LD_ACTION_NONE; } }
        break;
    }
}

/* -----------------------------------------------------------------------
 * Main task
 * --------------------------------------------------------------------- */
static void linkdog_task(void *arg)
{
    ESP_LOGI(TAG, "Linkdog task started");
    reset_to_stand();

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(STEP_MS));

        int act = g_action;
        int spd = g_speed;

        /* Reset state when action changes */
        if (act != lastAction) {
            /* Re-attach servos when a real action arrives after idle detach */
            if (g_servos_detached && act != LD_ACTION_NONE) {
                otto_controller_attach_servos();
                g_servos_detached = false;
                g_idle_ticks = 0;
                ESP_LOGI(TAG, "Servos re-attached");
            }
            /* (g_idle_detach_pending unused — direct detach on timeout) */
            if (g_stepflag_lock) { stepFlag = g_stepflag_val; g_stepflag_lock = 0; }
            else { stepFlag = 0; }
            standup_phase = 0;
            getdown_phase = 0;
            sitdown_phase = 0;
            if (!g_stretch_phase_lock) { stretch_phase = 0; stretch_bounce = 0; }
            g_stretch_phase_lock = 0;
            shake_phase = 0;
            headfwd_phase = 0; headfwd_wait = 0;
            headback_phase = 0; headback_wait = 0;
            kickleft_phase  = 0;
            kickright_phase = 0;            lastAction = act;
        }

        switch (act) {
            case LD_ACTION_FORWARD:   action_forward(spd);   break;
            case LD_ACTION_BACKWARD:  action_backward(spd);  break;
            case LD_ACTION_LEFT:      action_left(spd);      break;
            case LD_ACTION_RIGHT:     action_right(spd);     break;
            case LD_ACTION_STANDUP:   action_standup(spd);   break;
            case LD_ACTION_GETDOWN:   action_getdown(spd);   break;
            case LD_ACTION_SITDOWN:   action_sitdown(spd);   break;
            case LD_ACTION_STRETCH:   action_stretch(spd);   break;
            case LD_ACTION_HANDSHAKE: action_handshake(spd); break;
            case LD_ACTION_CRAWL:     action_crawl(spd);     break;
            case LD_ACTION_LEFTRIGHT: action_leftright(spd); break;
            case LD_ACTION_FRONTBACK: action_frontback(spd); break;
            case LD_ACTION_HEADFWD:   action_headfwd(spd);   break;
            case LD_ACTION_HEADBACK:  action_headback(spd);  break;
            case LD_ACTION_KICKLEFT:  action_kickleft(spd);  break;
            case LD_ACTION_KICKRIGHT: action_kickright(spd); break;
            case LD_ACTION_POSE:      write_servos();         break; /* hold pose, servo stays powered */
            /* Otto one-shot blocking actions */
            case LD_ACTION_BOW:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                otto_dog_bow(g_action_p1 > 0 ? g_action_p1 : 2000);
                break;
            case LD_ACTION_SCRATCH:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                otto_dog_scratch(g_action_p1 > 0 ? g_action_p1 : 5,
                                 g_action_p2 > 0 ? g_action_p2 : 50);
                break;
            case LD_ACTION_PUSHUP:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                otto_dog_pushup(g_action_p1 > 0 ? g_action_p1 : 3,
                                g_action_p2 > 0 ? g_action_p2 : 150);
                break;
            case LD_ACTION_BALANCE:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                otto_dog_balance(g_action_p1 > 0 ? g_action_p1 : 2000,
                                 g_action_p2 > 0 ? g_action_p2 : 150);
                break;
            case LD_ACTION_TOILET:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                otto_dog_toilet(g_action_p1 > 0 ? g_action_p1 : 3000,
                                g_action_p2 > 0 ? g_action_p2 : 150);
                break;

            /* ========================= NEW ACTIONS ========================= */

            /* GREETINGS: chào hỏi/sủa — góc khớp ACTION_MODEL_GREETINGS gốc.
             * linkdog_play_ogg() blocks đến khi audio xong → servo đồng bộ chặt. */
            case LD_ACTION_GREETINGS:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    int times = g_action_p1 > 0 ? g_action_p1 : 3;
                    lh = 100; rh = 100; ll = 35; rl = 35; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(450));
                    lh = 50; rh = 50; ll = 35; rl = 35; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(250));
                    for (int i = 0; i < times; i++) {
                        /* vào pose trước, rồi phát tiếng (blocking) */
                        lh = 50; rh = 50; ll = 45; rl = 45; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(400));
                        lh = 90; rh = 90; ll = 45; rl = 45; write_servos();
                        linkdog_play_ogg("barking1");  /* block đến khi sủa xong */
                        /* không cần delay 550ms nữa — đã block trong play_ogg */
                    }
                    lh = 100; rh = 100; ll = 35; rl = 35; write_servos();
                }
                break;

            /* BUTT_WIGGLE: lắc mông — giống leftright nhưng chỉ 3 chu kỳ */
            case LD_ACTION_BUTT_WIGGLE:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    int cycles = g_action_p1 > 0 ? g_action_p1 : 3;
                    for (int i = 0; i < cycles; i++) {
                        lh = 20; rh = 90; ll = 20; rl = 90; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(280));
                        lh = 90; rh = 20; ll = 90; rl = 20; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(280));
                    }
                    lh = 90; rh = 90; ll = 90; rl = 90; write_servos();
                }
                break;

            /* TAIL_WIGGLE: vẫy đuôi nhanh (qua linkdog_set_action_ex TOILET ngắn) */
            case LD_ACTION_TAIL_WIGGLE:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    /* Vẫy đuôi: lắc nhanh tay trái-phải nhiều lần nhỏ */
                    int waves = g_action_p1 > 0 ? g_action_p1 : 5;
                    lh = 90; rh = 90; ll = 90; rl = 90; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(100));
                    for (int i = 0; i < waves; i++) {
                        lh = 70; rh = 110; ll = 90; rl = 90; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(120));
                        lh = 110; rh = 70; ll = 90; rl = 90; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(120));
                    }
                    lh = 90; rh = 90; ll = 90; rl = 90; write_servos();
                }
                break;

            /* MARKING: đánh dấu lãnh thổ — giơ chân + tiếng tè (blocking) */
            case LD_ACTION_MARKING:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    /* Giơ chân lên đánh dấu */
                    lh = 90; rh = 90; ll = 150; rl = 40; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(500));
                    /* Phát tiếng tè — blocking, giữ pose trong lúc âm thanh chạy */
                    linkdog_play_ogg("pee");
                    /* Tiếp tục giữ pose thêm (pee.ogg ~2s, hold thêm 1.5s) */
                    lh = 80; rh = 80; ll = 150; rl = 40; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(1500));
                    lh = 90; rh = 90; ll = 90; rl = 90; write_servos();
                }
                break;

            /* GUN: bắn súng — giơ tay phải ra trước 2 lần (kick quick) */
            case LD_ACTION_GUN:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    int shots = g_action_p1 > 0 ? g_action_p1 : 2;
                    for (int i = 0; i < shots; i++) {
                        /* Giơ tay phải */
                        lh = 90; rh = 20; ll = 90; rl = 90; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(180));
                        /* Giật lại */
                        lh = 90; rh = 60; ll = 90; rl = 90; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(80));
                        /* Nghỉ giữa shots */
                        lh = 90; rh = 90; ll = 90; rl = 90; write_servos();
                        if (i < shots - 1) vTaskDelay(pdMS_TO_TICKS(350));
                    }
                    lh = 90; rh = 90; ll = 90; rl = 90; write_servos();
                }
                break;

            /* EAT: ăn — tiếng play_ogg blocking → servo gật đầu sau âm */
            case LD_ACTION_EAT:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    lh = 90; rh = 90; ll = 90; rl = 90; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(300));
                    lh = 35; rh = 35; ll = 90; rl = 90; write_servos();
                    /* Phát tiếng ăn — blocking */
                    linkdog_play_ogg("eat");
                    /* Gật đầu ăn 6 lần đồng bộ sau âm */
                    for (int i = 0; i < 6; i++) {
                        lh = 20; rh = 20; ll = 90; rl = 90; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(250));
                        lh = 35; rh = 35; ll = 90; rl = 90; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(250));
                    }
                    lh = 90; rh = 90; ll = 90; rl = 90; write_servos();
                }
                break;

            /* DRINK: uống — mỗi nhịp: pose cúi → tiếng (blocking) → ngẩng */
            case LD_ACTION_DRINK:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    int times = g_action_p1 > 0 ? g_action_p1 : 3;
                    lh = 90; rh = 90; ll = 90; rl = 90; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(300));
                    lh = 35; rh = 35; ll = 90; rl = 90; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(200));
                    for (int i = 0; i < times; i++) {
                        /* Cúi sâu xuống TRƯỚC */
                        lh = 20; rh = 20; ll = 90; rl = 90; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(150));
                        /* Phát tiếng uống — blocking */
                        linkdog_play_ogg("drink");
                        /* Ngẩng lên sau khi tiếng xong */
                        lh = 35; rh = 35; ll = 90; rl = 90; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(200));
                    }
                    lh = 90; rh = 90; ll = 90; rl = 90; write_servos();
                }
                break;

            /* ACTCUTE: làm nũng — tiếng blocking rồi lắc người */
            case LD_ACTION_ACTCUTE:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    lh = 90; rh = 90; ll = 80; rl = 80; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(300));
                    lh = 35; rh = 35; ll = 80; rl = 80; write_servos();
                    /* Phát tiếng nũng — blocking */
                    linkdog_play_ogg("actcute");
                    /* Sau khi tiếng xong, bắt đầu lắc người */
                    for (int i = 0; i < 2; i++) {
                        lh = 15; rh = 15; ll = 80; rl = 80; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(200));
                        lh = 35; rh = 35; ll = 80; rl = 80; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(200));
                    }
                    lh = 35; rh = 35; ll = 35; rl = 35; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(150));
                    for (int i = 0; i < 3; i++) {
                        lh = 60; rh = 35; ll = 60; rl = 35; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(150));
                        lh = 35; rh = 35; ll = 35; rl = 35; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(150));
                        lh = 35; rh = 60; ll = 35; rl = 60; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(150));
                        lh = 35; rh = 35; ll = 35; rl = 35; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(150));
                    }
                    lh = 35; rh = 35; ll = 35; rl = 35; write_servos();
                }
                break;

            /* WRONGED: tủi thân — pose trước, tiếng blocking, rồi run rũ */
            case LD_ACTION_WRONGED:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    lh = 100; rh = 100; ll = 35; rl = 35; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(300));
                    /* Phát tiếng tủi thân — blocking */
                    linkdog_play_ogg("wronged");
                    /* Run rũ sau khi tiếng xong */
                    for (int i = 0; i < 3; i++) {
                        lh = 100; rh = 100; ll = 35; rl = 35; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(200));
                        lh = 110; rh = 110; ll = 35; rl = 35; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(200));
                        lh = 120; rh = 120; ll = 35; rl = 35; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(200));
                        lh = 110; rh = 110; ll = 35; rl = 35; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(200));
                    }
                    lh = 90; rh = 90; ll = 35; rl = 35; write_servos();
                }
                break;

            /* SLEEP: ngủ ngáy — nằm trước, rồi ngáy (blocking) + thở đồng bộ.
             * sleep1=hít vào, sleep2=thở ra — mỗi cái block ~1s */
            case LD_ACTION_SLEEP:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    lh = 35; rh = 35; ll = 35; rl = 35; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(300));
                    lh = 15; rh = 15; ll = 15; rl = 15; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(200));
                    for (int rep = 0; rep < 3; rep++) {
                        /* Phát sleep1 — blocking, trong lúc đó servo hít vào */
                        linkdog_play_ogg("sleep1");
                        /* Thở phồng lên (hít vào) ngay khi tiếng xong */
                        for (int j = 0; j < 5; j++) {
                            int a = 15 + j * 5;
                            lh = a; rh = a; ll = a; rl = a; write_servos();
                            vTaskDelay(pdMS_TO_TICKS(80));
                        }
                        /* Phát sleep2 — blocking */
                        linkdog_play_ogg("sleep2");
                        /* Thở xẹp xuống (thở ra) */
                        for (int j = 0; j < 5; j++) {
                            int a = 35 - j * 5;
                            lh = a; rh = a; ll = a; rl = a; write_servos();
                            vTaskDelay(pdMS_TO_TICKS(80));
                        }
                    }
                    lh = 15; rh = 15; ll = 15; rl = 15; write_servos();
                }
                break;

            /* SHIVER: run rẩy — mỗi lần: tiếng blocking → run 2 nhịp */
            case LD_ACTION_SHIVER:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    lh = 145; rh = 145; ll = 35; rl = 35; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(300));
                    for (int i = 0; i < 5; i++) {
                        /* Phát tiếng run — blocking */
                        linkdog_play_ogg("shiver");
                        /* Run ngay sau tiếng */
                        for (int j = 0; j < 2; j++) {
                            lh = 165; rh = 165; ll = 15; rl = 15; write_servos();
                            vTaskDelay(pdMS_TO_TICKS(150));
                            lh = 155; rh = 155; ll = 25; rl = 25; write_servos();
                            vTaskDelay(pdMS_TO_TICKS(150));
                        }
                    }
                    lh = 100; rh = 100; ll = 35; rl = 35; write_servos();
                }
                break;

            /* FART: đánh rắm — giơ mông trước → tiếng blocking → hạ mông */
            case LD_ACTION_FART:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    int times = g_action_p1 > 0 ? g_action_p1 : 2;
                    lh = 35; rh = 35; ll = 35; rl = 35; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(400));
                    for (int i = 0; i < times; i++) {
                        /* Giơ mông lên — chuẩn bị "rắm" */
                        lh = 35; rh = 35; ll = 70; rl = 70; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(100));
                        /* Phát tiếng rắm — blocking, servo giữ mông cao trong suốt tiếng */
                        linkdog_play_ogg("fart");
                        /* Hạ mông xuống ngay khi tiếng xong */
                        lh = 35; rh = 35; ll = 35; rl = 35; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(300));
                    }
                    lh = 100; rh = 100; ll = 35; rl = 35; write_servos();
                }
                break;

            /* TALENT: biểu diễn tài năng — chuỗi multi-phase poses.
             * Port từ ACTION_MODEL_TALENT gốc, map servo:
             *   SLIDER_LEFTHAND → lh, SLIDER_RIGHTHAND → rh
             *   SLIDER_LEFTLEG → ll, SLIDER_RIGHTLEG → rl */
            case LD_ACTION_TALENT:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    /* Phase 1: tiến - lùi ngắn */
                    lh = 60; rh = 60; ll = 90; rl = 90; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(1000));
                    lh = 120; rh = 120; ll = 90; rl = 90; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(1000));
                    /* Phase 2: chân xuống 75, tay vẫy giảm dần 150→110 */
                    ll = 75; rl = 75; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(200));
                    int angle = 150;
                    for (int i = 0; i < 8; i++) {
                        lh = angle; rh = angle; ll = 75; rl = 75; write_servos();
                        angle -= 5;
                        vTaskDelay(pdMS_TO_TICKS(200));
                    }
                    /* Phase 3: chân cao 180, tay lắc lên-xuống 3 lần */
                    ll = 180; rl = 180; write_servos();
                    for (int j = 0; j < 3; j++) {
                        for (int i = 0; i < 3; i++) {
                            angle += 5;
                            lh = angle; rh = angle; write_servos();
                            vTaskDelay(pdMS_TO_TICKS(200));
                        }
                        for (int i = 0; i < 3; i++) {
                            angle -= 5;
                            lh = angle; rh = angle; write_servos();
                            vTaskDelay(pdMS_TO_TICKS(200));
                        }
                    }
                    /* Phase 4: chân thấp 0, tay nhấc lên dần 6 bước */
                    ll = 0; rl = 0; write_servos();
                    for (int i = 0; i < 6; i++) {
                        angle += 10;
                        lh = angle; rh = angle; write_servos();
                        vTaskDelay(pdMS_TO_TICKS(200));
                    }
                    /* Kết thúc: về đứng */
                    rh = 90; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(200));
                    lh = 90; write_servos();
                    vTaskDelay(pdMS_TO_TICKS(200));
                    lh = 90; rh = 90; ll = 90; rl = 90; write_servos();
                }
                break;

            /* DANCE: nhảy random — port ACTION_MODEL_DANCE gốc LinkDog.
             * Random 3-5 động tác liên tiếp, mỗi cái chạy 1-2s, kết thúc standup.
             * Gọi trực tiếp action_xxx() trong vòng lặp STEP_MS (giống main loop). */
            case LD_ACTION_DANCE:
                g_action = LD_ACTION_NONE; lastAction = LD_ACTION_NONE;
                {
                    int num = (esp_random() % 3) + 3;  /* 3-5 nhóm */
                    for (int i = 0; i < num; i++) {
                        int dur = 1000 + (esp_random() % 1000);  /* 1000-2000ms */
                        int move = esp_random() % 6;  /* chỉ dùng continuous actions */
                        stepFlag = 0;
                        /* Chạy action dur ms bằng cách gọi step function mỗi STEP_MS */
                        int elapsed = 0;
                        while (elapsed < dur) {
                            switch (move) {
                                case 0: action_forward(g_speed);  break;
                                case 1: action_backward(g_speed); break;
                                case 2: action_left(g_speed);     break;
                                case 3: action_right(g_speed);    break;
                                case 4: action_leftright(g_speed); break;
                                case 5: action_crawl(g_speed);    break;
                            }
                            vTaskDelay(pdMS_TO_TICKS(STEP_MS));
                            elapsed += STEP_MS;
                        }
                    }
                    /* Kết thúc: standup */
                    standup_phase = 0;
                    int wait = 0;
                    while (wait < 3000) {
                        action_standup(g_speed);
                        vTaskDelay(pdMS_TO_TICKS(STEP_MS));
                        wait += STEP_MS;
                        if (lh == g_home_lh && rh == g_home_rh && ll == g_home_ll && rl == g_home_rl) break;
                    }
                    reset_to_stand();
                }
                break;

            case LD_ACTION_NONE:
            default:
                break;
        }

        /* Clear cờ one-shot SAU KHI case blocking đã chạy xong (act != NONE).
         * Không clear khi act==NONE để tránh race xóa cờ vừa được set_action_ex bật
         * (trường hợp task đọc g_action trước khi set_action_ex commit action mới). */
        if (act != LD_ACTION_NONE) {
            g_oneshot_running = 0;
        }

        /* Auto-stop: đếm xuống mỗi tick, dừng khi hết */
        if (g_ticks_remaining > 0) {
            if (--g_ticks_remaining == 0) {
                g_action = LD_ACTION_NONE;
            }
        }

        /* Idle timeout: detach servos after IDLE_DETACH_TICKS, keep current pose */
        if (act == LD_ACTION_NONE && !g_servos_detached) {
            if (++g_idle_ticks >= IDLE_DETACH_TICKS) {
                g_idle_ticks = 0;
                otto_controller_detach_servos();
                g_servos_detached = true;
                ESP_LOGI(TAG, "Idle timeout - servos detached, pose kept");
            }
        } else if (act != LD_ACTION_NONE) {
            g_idle_ticks = 0;
        }

        /* Tail oscillation: vẫy khi có action, về giữa khi idle */
        if (act != LD_ACTION_NONE) {
            tail_idle_set = 0;
            if (++tail_tick >= TAIL_HALF_TICKS) {
                tail_tick = 0;
                tail_side ^= 1;
                int angle = tail_side ? TAIL_RIGHT : TAIL_LEFT;
                otto_controller_set_servo_angle(LD_SERVO_TAIL, angle);
            }
        } else {
            tail_tick = 0;
            if (!tail_idle_set) {
                otto_controller_set_servo_angle(LD_SERVO_TAIL, TAIL_CENTER);
                tail_idle_set = 1;
            }
        }
    }  /* end while(1) */
}

/* -----------------------------------------------------------------------
 * Public API
 * --------------------------------------------------------------------- */
void linkdog_controller_init(void)
{
    /* Restore touch mode from NVS on every boot */
    nvs_handle_t nvs;
    if (nvs_open("linkdog", NVS_READONLY, &nvs) == ESP_OK) {
        int8_t mode = 2;
        if (nvs_get_i8(nvs, "touch_mode", &mode) == ESP_OK) {
            g_touch_mode = mode;
            ESP_LOGI(TAG, "Touch mode loaded from NVS: %d", (int)mode);
        }
        nvs_close(nvs);
    }
    xTaskCreateWithCaps(linkdog_task, "linkdog", 4096, NULL, 4, NULL, MALLOC_CAP_SPIRAM);
    ESP_LOGI(TAG, "Linkdog controller initialised");
}

void linkdog_set_action(int action)
{
    ESP_LOGI(TAG, "Set action: %d (continuous)", action);
    g_one_shot = 0;        /* normal tab buttons always loop */
    g_ticks_remaining = 0;
    g_action = action;
    if (g_action_hook) g_action_hook(action, 0, 0, 0);
}

void linkdog_set_action_steps(int action, int steps)
{
    int ticks = (steps > 0) ? (steps * TICKS_PER_STEP) : 0;
    ESP_LOGI(TAG, "Set action: %d, steps: %d (=%dms, %d ticks)", action, steps, steps * 2000, ticks);
    g_ticks_remaining = ticks;
    g_action = action;
    if (g_action_hook) g_action_hook(action, steps, 0, 3);
}

void linkdog_set_action_ex(int action, int p1, int p2)
{
    ESP_LOGI(TAG, "Set action ex: %d p1=%d p2=%d", action, p1, p2);
    g_action_p1 = p1;
    g_action_p2 = p2;
    g_oneshot_running = 1;  /* one-shot blocking action bắt đầu — wait_done sẽ chờ */
    g_action = action;
    if (g_action_hook) g_action_hook(action, p1, p2, 1);
}

int linkdog_get_action(void)
{
    return g_action;
}

void linkdog_wait_done(int timeout_ms)
{
    int elapsed = 0;
    /* Chờ cờ one-shot (set bởi set_action_ex, clear khi case blocking chạy xong).
     * KHÔNG dùng g_action vì các pose đặt g_action=NONE ngay đầu case rồi mới block. */
    while (g_oneshot_running) {
        vTaskDelay(pdMS_TO_TICKS(20));
        if (timeout_ms > 0) {
            elapsed += 20;
            if (elapsed >= timeout_ms) break;
        }
    }
}

void linkdog_stop(void)
{
    g_action = LD_ACTION_NONE;
    reset_to_stand();
    if (g_action_hook) g_action_hook(0, 0, 0, 2);
}

void linkdog_set_action_hook(linkdog_hook_t hook)
{
    g_action_hook = hook;
}

void linkdog_set_speed(int speed)
{
    if (speed < SPEED_MIN) speed = SPEED_MIN;
    if (speed > SPEED_MAX) speed = SPEED_MAX;
    g_speed = speed;
}

void linkdog_set_pose(int lh_ang, int rh_ang, int ll_ang, int rl_ang)
{
    /* Re-attach servos if they were detached */
    if (g_servos_detached) {
        otto_controller_attach_servos();
        g_servos_detached = false;
        ESP_LOGI(TAG, "Servos re-attached for pose");
    }
    g_idle_ticks = 0;
    g_idle_detach_pending = false;
    lh = lh_ang; rh = rh_ang; ll = ll_ang; rl = rl_ang;
    /* Enter POSE state: task loop re-writes servos every tick, keeping them powered */
    g_action = LD_ACTION_POSE;
    write_servos();
}

void linkdog_set_home_angles(int lh_ang, int rh_ang, int ll_ang, int rl_ang)
{
    g_home_lh = lh_ang; g_home_rh = rh_ang;
    g_home_ll = ll_ang; g_home_rl = rl_ang;
}

void linkdog_set_lie_angles(int lh_ang, int rh_ang, int ll_ang, int rl_ang)
{
    g_lie_lh = lh_ang; g_lie_rh = rh_ang;
    g_lie_ll = ll_ang; g_lie_rl = rl_ang;
}

void linkdog_set_stretch_phase(int phase)
{
    if (phase < 0) phase = 0;
    if (phase > 9) phase = 9;
    stretch_phase = phase;
    stretch_bounce = 0;
    g_stretch_phase_lock = 1;  /* prevent reset block from overwriting stretch_phase */
    lastAction = LD_ACTION_NONE; /* force reset of other phase vars */
    g_ticks_remaining = 0;
    g_action = LD_ACTION_STRETCH;
    ESP_LOGI(TAG, "Stretch phase set to %d", phase);
}

void linkdog_set_leftright_phase(int phase)
{
    /* leftright phases: 0=init(rh/rl→20), 1=lean left, 2=lean right */
    if (phase < 0) phase = 0;
    if (phase > 2) phase = 2;
    g_one_shot = 1;        /* phase debug: run 1 cycle then stop */
    g_stepflag_val = phase;
    g_stepflag_lock = 1;
    lastAction = LD_ACTION_NONE;
    g_ticks_remaining = 0;
    g_action = LD_ACTION_LEFTRIGHT;
    ESP_LOGI(TAG, "Leftright phase set to %d", phase);
}

void linkdog_set_frontback_phase(int phase)
{
    /* frontback phases: 0=init(ll/rl→160), 1=all down, 2=all up */
    if (phase < 0) phase = 0;
    if (phase > 2) phase = 2;
    g_one_shot = 1;        /* phase debug: run 1 cycle then stop */
    g_stepflag_val = phase;
    g_stepflag_lock = 1;
    lastAction = LD_ACTION_NONE;
    g_ticks_remaining = 0;
    g_action = LD_ACTION_FRONTBACK;
    ESP_LOGI(TAG, "Frontback phase set to %d", phase);
}
