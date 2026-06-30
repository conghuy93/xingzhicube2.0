#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Linkdog action IDs */
#define LD_ACTION_NONE      0
#define LD_ACTION_FORWARD   1
#define LD_ACTION_BACKWARD  2
#define LD_ACTION_LEFT      3
#define LD_ACTION_RIGHT     4
#define LD_ACTION_STANDUP   5
#define LD_ACTION_GETDOWN   6
#define LD_ACTION_SITDOWN   7
#define LD_ACTION_STRETCH   8
#define LD_ACTION_HANDSHAKE 9
#define LD_ACTION_CRAWL     10  /* arms-only crawl           */
#define LD_ACTION_LEFTRIGHT 11  /* sway left–right           */
#define LD_ACTION_FRONTBACK 12  /* sway front–back           */
#define LD_ACTION_HEADFWD   13  /* head-forward one-shot     */
#define LD_ACTION_HEADBACK  14  /* head-backward one-shot    */
#define LD_ACTION_BOW       15  /* otto DogBow (blocking)    */
#define LD_ACTION_SCRATCH   16  /* otto DogScratch (blocking) */
#define LD_ACTION_PUSHUP    17  /* otto DogPushup (blocking) */
#define LD_ACTION_BALANCE   18  /* otto DogBalance (blocking) */
#define LD_ACTION_TOILET    19  /* otto DogToilet (blocking) */
#define LD_ACTION_KICKLEFT  20  /* kick with left  front arm (one-shot) */
#define LD_ACTION_KICKRIGHT 21  /* kick with right front arm (one-shot) */
#define LD_ACTION_POSE      22  /* hold static pose — keeps servos powered */
#define LD_ACTION_GREETINGS 23  /* bark greeting — arm raise sequence    */
#define LD_ACTION_BUTT_WIGGLE 24 /* butt wiggle — maps to leftright       */
#define LD_ACTION_TAIL_WIGGLE 25 /* tail wag — rapid tail servo sweep     */
#define LD_ACTION_MARKING   26  /* pee marking — leg raise + bow         */
#define LD_ACTION_GUN       27  /* shooting — kick + quick sequence      */
#define LD_ACTION_EAT       28  /* eating — bow head repeatedly          */
#define LD_ACTION_DRINK     29  /* drinking — deep bow head              */
#define LD_ACTION_ACTCUTE   30  /* act cute — rocking side to side       */
#define LD_ACTION_WRONGED   31  /* wronged/sad — droop arms              */
#define LD_ACTION_SLEEP     32  /* sleep — lie flat + snore sequence     */
#define LD_ACTION_SHIVER    33  /* shiver/cold — tremble arms+legs       */
#define LD_ACTION_FART      34  /* fart — raise butt + wiggle            */
#define LD_ACTION_TALENT    35  /* talent show — multi-phase poses + emoji */
#define LD_ACTION_DANCE     36  /* random dance — 3-5 random moves (original linkdog) */

/* Servo IDs — same order as otto_controller */
#define LD_SERVO_LH   0   /* left  hand  = SERVO_LF */
#define LD_SERVO_RH   1   /* right hand  = SERVO_RF */
#define LD_SERVO_LL   2   /* left  leg   = SERVO_LB */
#define LD_SERVO_RL   3   /* right leg   = SERVO_RB */
#define LD_SERVO_TAIL 4   /* tail        = SERVO_TAIL (GPIO44) */

/**
 * Start the linkdog FreeRTOS task.
 * Call once at startup (or before first use).
 */
void linkdog_controller_init(void);

/**
 * Set current movement action (runs continuously until stopped).
 * Call from HTTP handler. Thread-safe.
 */
void linkdog_set_action(int action);

/**
 * Set action with automatic stop after N full gait cycles.
 * steps=0 is equivalent to linkdog_set_action (continuous).
 * Applies to: forward, backward, left, right, crawl, leftright, frontback.
 */
void linkdog_set_action_steps(int action, int steps);

/**
 * Get current action ID (LD_ACTION_NONE = 0 if idle).
 */
int linkdog_get_action(void);

/**
 * Block until the current one-shot action completes (g_action returns to NONE).
 * Safe to call from any task. Polls every 20ms. Returns immediately if already idle.
 * timeout_ms = 0 means no timeout (wait forever).
 */
void linkdog_wait_done(int timeout_ms);

/**
 * Stop all movement immediately.
 */
void linkdog_stop(void);

/* Action hook — called on every set_action / set_action_ex / set_action_steps /
 * stop. Used by Sync Control so a MASTER robot broadcasts its movements to all
 * SLAVE robots over ESP-NOW. kind: 0=action, 1=action_ex, 2=stop, 3=steps. */
typedef void (*linkdog_hook_t)(int action, int p1, int p2, int kind);
void linkdog_set_action_hook(linkdog_hook_t hook);

/**
 * Set movement speed (2–10, matching linkdog original).
 * Higher = faster angular change per step.
 */
void linkdog_set_speed(int speed);

/**
 * Directly move all 4 servos to the given angles (LH/RH/LL/RL).
 * Useful for calibration or testing individual poses.
 */
void linkdog_set_pose(int lh, int rh, int ll, int rl);

/**
 * Set the standing HOME angles used by reset_to_stand().
 * Call this after loading from NVS at startup.
 */
void linkdog_set_home_angles(int lh, int rh, int ll, int rl);

/**
 * Set the lying (getdown) target angles.
 * Call this after loading from NVS at startup.
 */
void linkdog_set_lie_angles(int lh, int rh, int ll, int rl);

/**
 * Directly jump to a specific stretch phase (0-9) for debug.
 * Automatically sets action to LD_ACTION_STRETCH.
 */
void linkdog_set_stretch_phase(int phase);

/**
 * Jump to a specific leftright phase (0-2) for debug.
 * 0=init, 1=lean-left, 2=lean-right. Sets action to LD_ACTION_LEFTRIGHT.
 */
void linkdog_set_leftright_phase(int phase);

/**
 * Jump to a specific frontback phase (0-2) for debug.
 * 0=init, 1=all-down, 2=all-up. Sets action to LD_ACTION_FRONTBACK.
 */
void linkdog_set_frontback_phase(int phase);

/**
 * Set action with p1/p2 parameters (used for otto one-shot actions).
 * p1/p2 meaning depends on action:
 *   LD_ACTION_BOW     : p1=delay_ms, p2=unused
 *   LD_ACTION_SCRATCH : p1=scratches, p2=speed_delay_ms
 *   LD_ACTION_PUSHUP  : p1=pushups,   p2=speed_delay_ms
 *   LD_ACTION_BALANCE : p1=duration_ms, p2=speed_delay_ms
 *   LD_ACTION_TOILET  : p1=hold_ms,   p2=speed_delay_ms
 */
void linkdog_set_action_ex(int action, int p1, int p2);

/* Otto dog movement C wrappers — implemented in otto_controller.cc */
void otto_dog_bow(int delay_time);
void otto_dog_scratch(int scratches, int speed_delay);
void otto_dog_pushup(int pushups, int speed_delay);
void otto_dog_balance(int duration_ms, int speed_delay);
void otto_dog_toilet(int hold_ms, int speed_delay);

/* Play recorded dance synchronously in the caller's task (no new task spawned).
 * Plays NVS rec_seq with music; falls back to DogDance if empty. */
void otto_play_dance_sync(int repeats);

/* Wag robot tail (times: number of wags, speed: ms per step). */
void otto_controller_wag_tail(int times, int speed);

/* Touch sensor action mode.
 *  1=gãi ngứa  2=bắt tay  3=lắc mông  4=không gì  5=bg1.mp3+vẩy đuôi */
void touch_mode_set(int mode);
int  touch_mode_get(void);

/* Queue recorded dance sequence through the OttoController ActionTask.
 * Plays back NVS rec_seq with music; falls back to DogDance if empty. */
void otto_controller_queue_dance_record(int repeats);

#ifdef __cplusplus
}
#endif
