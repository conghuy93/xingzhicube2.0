/*
 * Sync Control — ESP-NOW broadcast cho đồng bộ nhiều robot.
 *
 * Hoàn toàn độc lập với Friend Connect / Walkie-talkie.
 * Tự quản lý esp_now_init / deinit, recv callback riêng.
 * Khi Friend Connect đang dùng ESP-NOW → tắt Sync trước khi bật FC,
 * bật Sync lại sau khi FC tắt (người dùng chỉ bật 1 trong 2).
 *
 * Vai trò:
 *   MASTER  — mọi linkdog_set_action/stop tự broadcast đến tất cả slave
 *   SLAVE   — nhận broadcast, thực thi hành động (KHÔNG re-broadcast)
 *   OFF     — không tham gia, ESP-NOW sync không chạy
 *
 * Lưu: NVS namespace "sync_ctrl", key "role" (int8)
 *       key "enabled" (int8: 0/1 trạng thái bật)
 */
#include "sync_control.h"
#include "linkdog_controller.h"

#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_log.h>
#include <nvs_flash.h>
#include <nvs.h>
#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

static const char* TAG = "SyncCtrl";

// ─── Protocol ────────────────────────────────────────────────────────────────
#define SYNC_MAGIC   0x4D5A4447u  // "MZDG"
#define SYNC_VERSION 1u

enum SyncCmd : uint8_t {
    SYNC_CMD_ACTION    = 1,
    SYNC_CMD_ACTION_EX = 2,
    SYNC_CMD_STOP      = 3,
    SYNC_CMD_DANCE     = 4,
    SYNC_CMD_EMOJI     = 5,
};

#pragma pack(push, 1)
struct SyncPkt {
    uint32_t magic;
    uint8_t  version;
    uint8_t  cmd;
    int16_t  p1, p2, p3;
    char     str[32];
};
#pragma pack(pop)

static const uint8_t BC_ADDR[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// ─── State ───────────────────────────────────────────────────────────────────
static volatile int  s_role      = SYNC_ROLE_OFF;
static volatile bool s_enabled   = false;   // user toggle (web button)
static volatile bool s_espnow_up = false;   // we own ESP-NOW init
static SemaphoreHandle_t s_mutex = nullptr;

// ─── Forward declarations ────────────────────────────────────────────────────
extern "C" void set_robot_emoji(const char* emotion);
extern "C" void otto_controller_queue_dance_record(int repeats);

// ─── Helpers ─────────────────────────────────────────────────────────────────
static inline void Lock()   { if (s_mutex) xSemaphoreTake(s_mutex, portMAX_DELAY); }
static inline void Unlock() { if (s_mutex) xSemaphoreGive(s_mutex); }

static void NVSSave(void) {
    nvs_handle_t nvs;
    if (nvs_open("sync_ctrl", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_i8(nvs, "role",    (int8_t)s_role);
        nvs_set_i8(nvs, "enabled", (int8_t)(s_enabled ? 1 : 0));
        nvs_commit(nvs);
        nvs_close(nvs);
    }
}

static void NVSLoad(void) {
    nvs_handle_t nvs;
    if (nvs_open("sync_ctrl", NVS_READONLY, &nvs) == ESP_OK) {
        int8_t r = 0, e = 0;
        nvs_get_i8(nvs, "role",    &r);
        nvs_get_i8(nvs, "enabled", &e);
        s_role    = (int)r;
        s_enabled = (e != 0);
        nvs_close(nvs);
    }
}

// ─── ESP-NOW receive callback ─────────────────────────────────────────────────
static void OnRecv(const esp_now_recv_info_t* info,
                   const uint8_t* data, int len)
{
    if (!s_enabled || s_role != SYNC_ROLE_SLAVE) return;
    if (len < (int)sizeof(SyncPkt)) return;
    const SyncPkt* p = (const SyncPkt*)data;
    if (p->magic != SYNC_MAGIC || p->version != SYNC_VERSION) return;

    ESP_LOGI(TAG, "SLAVE rx cmd=%d p1=%d p2=%d", p->cmd, p->p1, p->p2);
    switch (p->cmd) {
        case SYNC_CMD_ACTION:    linkdog_set_action(p->p1);                   break;
        case SYNC_CMD_ACTION_EX: linkdog_set_action_ex(p->p1, p->p2, p->p3); break;
        case SYNC_CMD_STOP:      linkdog_stop();                              break;
        case SYNC_CMD_DANCE:     otto_controller_queue_dance_record(p->p1 > 0 ? p->p1 : 1); break;
        case SYNC_CMD_EMOJI:     if (p->str[0]) set_robot_emoji(p->str);      break;
        default: break;
    }
}

// ─── Start / Stop ESP-NOW independently ─────────────────────────────────────
static bool StartEspNow(void) {
    if (s_espnow_up) return true;

    // Init ESP-NOW (may already be inited by another subsystem — detect cleanly)
    esp_err_t ret = esp_now_init();
    if (ret == ESP_ERR_ESPNOW_EXIST) {
        // Already inited — we still register our callback but DON'T deinit on stop
        ESP_LOGW(TAG, "esp_now already inited by another module — sharing (no stop)");
        esp_now_register_recv_cb(OnRecv);
        // Add broadcast peer
        esp_now_peer_info_t peer = {};
        memcpy(peer.peer_addr, BC_ADDR, 6);
        peer.ifidx   = WIFI_IF_STA;
        peer.encrypt = false;
        esp_now_add_peer(&peer);
        esp_wifi_set_ps(WIFI_PS_NONE);
        s_espnow_up = true;   // mark as "up" but do not deinit on our own
        return true;
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_now_init failed: %s", esp_err_to_name(ret));
        return false;
    }

    esp_wifi_set_ps(WIFI_PS_NONE);

    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, BC_ADDR, 6);
    peer.ifidx   = WIFI_IF_STA;
    peer.encrypt = false;
    esp_now_add_peer(&peer);

    esp_now_register_recv_cb(OnRecv);

    s_espnow_up = true;
    ESP_LOGI(TAG, "ESP-NOW started (PS disabled)");
    return true;
}

static void StopEspNow(void) {
    if (!s_espnow_up) return;
    // Unregister our callback and remove peer
    esp_now_unregister_recv_cb();
    esp_now_del_peer(BC_ADDR);
    // Only deinit if WE inited it (not shared)
    // Check: if peer count == 0 it's safe; simpler: just unregister + del peer,
    // leave deinit to the owner to avoid crashing Friend Connect.
    s_espnow_up = false;
    ESP_LOGI(TAG, "ESP-NOW stopped");
}

// ─── Linkdog hook: MASTER auto-broadcasts every movement ─────────────────────
static void ActionHook(int action, int p1, int p2, int kind)
{
    if (!s_enabled || s_role != SYNC_ROLE_MASTER) return;
    if (!s_espnow_up) return;

    SyncPkt pkt = {};
    pkt.magic   = SYNC_MAGIC;
    pkt.version = SYNC_VERSION;

    switch (kind) {
        case 1:  // set_action_ex
            pkt.cmd = SYNC_CMD_ACTION_EX;
            pkt.p1  = (int16_t)action;
            pkt.p2  = (int16_t)p1;
            pkt.p3  = (int16_t)p2;
            break;
        case 2:  // stop
            pkt.cmd = SYNC_CMD_STOP;
            break;
        case 0:  // set_action
        case 3:  // set_action_steps
        default:
            pkt.cmd = SYNC_CMD_ACTION;
            pkt.p1  = (int16_t)action;
            break;
    }

    esp_err_t ret = esp_now_send(BC_ADDR, (const uint8_t*)&pkt, sizeof(pkt));
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "broadcast failed: %s", esp_err_to_name(ret));
    }
}

// ─── Public API ──────────────────────────────────────────────────────────────

extern "C" void SyncControl_Init(void) {
    static bool once = false;
    if (once) return;
    once = true;

    s_mutex = xSemaphoreCreateMutex();
    NVSLoad();
    linkdog_set_action_hook(ActionHook);  // always install hook; hook is no-op when off

    if (s_enabled && s_role != SYNC_ROLE_OFF) {
        StartEspNow();
    }
    ESP_LOGI(TAG, "Init: role=%d enabled=%d", s_role, (int)s_enabled);
}

extern "C" void SyncControl_SetRole(int role) {
    if (role < 0 || role > 2) role = 0;
    Lock();
    s_role = role;
    NVSSave();
    // Re-apply ESP-NOW state
    if (s_enabled && role != SYNC_ROLE_OFF) StartEspNow();
    else StopEspNow();
    Unlock();
    ESP_LOGI(TAG, "Role -> %d", role);
}

extern "C" int SyncControl_GetRole(void) {
    return s_role;
}

extern "C" void SyncControl_Enable(int enable) {
    Lock();
    s_enabled = (enable != 0);
    NVSSave();
    if (s_enabled && s_role != SYNC_ROLE_OFF) StartEspNow();
    else StopEspNow();
    Unlock();
    ESP_LOGI(TAG, "Enabled -> %d", (int)s_enabled);
}

extern "C" int SyncControl_IsEnabled(void) {
    return s_enabled ? 1 : 0;
}

// Convenience send helpers (also execute locally on master)
extern "C" void SyncControl_SendAction(int action)              { linkdog_set_action(action); }
extern "C" void SyncControl_SendActionEx(int action, int p1, int p2) { linkdog_set_action_ex(action, p1, p2); }
extern "C" void SyncControl_SendStop(void)                      { linkdog_stop(); }

extern "C" void SyncControl_SendDance(int repeats) {
    if (s_enabled && s_role == SYNC_ROLE_MASTER && s_espnow_up) {
        SyncPkt pkt = {}; pkt.magic = SYNC_MAGIC; pkt.version = SYNC_VERSION;
        pkt.cmd = SYNC_CMD_DANCE; pkt.p1 = (int16_t)repeats;
        esp_now_send(BC_ADDR, (const uint8_t*)&pkt, sizeof(pkt));
    }
    otto_controller_queue_dance_record(repeats > 0 ? repeats : 1);
}

extern "C" void SyncControl_SendEmoji(const char* emoji) {
    if (s_enabled && s_role == SYNC_ROLE_MASTER && s_espnow_up && emoji) {
        SyncPkt pkt = {}; pkt.magic = SYNC_MAGIC; pkt.version = SYNC_VERSION;
        pkt.cmd = SYNC_CMD_EMOJI;
        strncpy(pkt.str, emoji, sizeof(pkt.str) - 1);
        esp_now_send(BC_ADDR, (const uint8_t*)&pkt, sizeof(pkt));
    }
    if (emoji) set_robot_emoji(emoji);
}
