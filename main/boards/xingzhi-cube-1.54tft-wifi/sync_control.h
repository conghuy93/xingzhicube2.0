/*
 * Sync Control — ESP-NOW broadcast for multi-robot synchronization.
 *
 * One device acts as MASTER (sends commands), all others as SLAVE (execute).
 * All robots on the same WiFi channel automatically participate.
 * Uses ESP-NOW broadcast (FF:FF:FF:FF:FF:FF), no pairing needed.
 *
 * Commands relayed: linkdog actions, stop, dance, emoji, etc.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Sync roles */
#define SYNC_ROLE_OFF    0   /* Not participating */
#define SYNC_ROLE_MASTER 1   /* Sends commands to all slaves */
#define SYNC_ROLE_SLAVE  2   /* Receives and executes commands */

/* Initialize sync control (idempotent, safe to call multiple times). */
void SyncControl_Init(void);

/* Set role (OFF/MASTER/SLAVE). Saved to NVS. */
void SyncControl_SetRole(int role);

/* Get current role. */
int SyncControl_GetRole(void);

/* Enable or disable sync (independent toggle, saved to NVS).
 * Disabling stops ESP-NOW without touching Friend Connect. */
void SyncControl_Enable(int enable);

/* Returns 1 if sync is currently enabled, 0 otherwise. */
int SyncControl_IsEnabled(void);

/* MASTER: broadcast an action to all slaves. Slaves ignore this call. */
void SyncControl_SendAction(int action);

/* MASTER: broadcast action with parameters. */
void SyncControl_SendActionEx(int action, int p1, int p2);

/* MASTER: broadcast stop. */
void SyncControl_SendStop(void);

/* MASTER: broadcast dance record playback. */
void SyncControl_SendDance(int repeats);

/* MASTER: broadcast emoji change. */
void SyncControl_SendEmoji(const char* emoji);

#ifdef __cplusplus
}
#endif
