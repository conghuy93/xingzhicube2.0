/*
    Otto Robot Controller for Xingzhi Cube 1.54 TFT
*/

#include <cJSON.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_heap_caps.h>
#include <nvs.h>

#include <cstring>

#include "application.h"
#include "board.h"
#include "display.h"
#include "config.h"
#include "mcp_server.h"
#include "otto_movements.h"
#include "mp3_player_c.h"
#include "bg_player_c.h"
#include "sdkconfig.h"
#include "settings.h"
#include "linkdog_controller.h"

#define TAG "OttoController"

class OttoController {
private:
    Otto otto_;
    TaskHandle_t action_task_handle_ = nullptr;
    QueueHandle_t action_queue_;
    bool is_action_in_progress_ = false;
    int idle_no_action_ticks_ = 0;
    int64_t idle_timeout_ms_ = 3600000;
    static constexpr int LOOP_IDLE_INCREMENT_MS = 20;
    bool idle_mode_ = false;

    bool is_charging_mode_ = false;

    struct OttoActionParams {
        int action_type;
        int steps;
        int speed;
        int direction;
        int amount;
    };

    enum ActionType {
        ACTION_DOG_WALK = 1,
        ACTION_DOG_WALK_BACK = 2,
        ACTION_DOG_TURN_LEFT = 3,
        ACTION_DOG_TURN_RIGHT = 4,
        ACTION_DOG_SIT_DOWN = 5,
        ACTION_DOG_LIE_DOWN = 6,
        ACTION_DOG_JUMP = 7,
        ACTION_DOG_BOW = 8,
        ACTION_DOG_DANCE = 9,
        ACTION_DOG_WAVE_RIGHT_FOOT = 10,
        ACTION_DOG_DANCE_4_FEET = 11,
        ACTION_DOG_SWING = 12,
        ACTION_DOG_STRETCH = 13,
        ACTION_DOG_SCRATCH = 14,
        ACTION_WALK = 15,
        ACTION_TURN = 16,
        ACTION_JUMP = 17,
        ACTION_BEND = 18,
        ACTION_HOME = 19,
        ACTION_DELAY = 20,
        ACTION_DOG_JUMP_HAPPY = 21,
        ACTION_DOG_WAG_TAIL = 22,
        ACTION_DOG_ROLL_OVER = 23,
        ACTION_DOG_PLAY_DEAD = 24,
        ACTION_DOG_SHAKE_PAW = 25,
        ACTION_DOG_SIDESTEP = 26,
        ACTION_DOG_PUSHUP = 27,
        ACTION_DOG_BALANCE = 28,
        ACTION_DOG_TOILET = 29,
        ACTION_DOG_STAND_UP = 30
    };

    void CheckChargingMode() {
        if (is_charging_mode_) {
            ESP_LOGI(TAG, "Charging mode active - movements blocked");
        }
    }

    static bool ShouldReturnHomeAfterAction(int action_type) {
        switch (action_type) {
            case ACTION_DOG_SIT_DOWN:
            case ACTION_DOG_LIE_DOWN:
            case ACTION_HOME:
            case ACTION_DELAY:
                return false;
            default:
                return true;
        }
    }

    static void ActionTask(void* arg) {
        OttoController* controller = static_cast<OttoController*>(arg);
        OttoActionParams params;

        ESP_LOGI(TAG, "ActionTask started! Attaching servos...");
        controller->otto_.AttachServos();
        ESP_LOGI(TAG, "Servos attached successfully");

        while (true) {
            if (xQueueReceive(controller->action_queue_, &params, pdMS_TO_TICKS(100)) == pdTRUE) {
                ESP_LOGI(TAG, "Executing action: type=%d, steps=%d, speed=%d",
                         params.action_type, params.steps, params.speed);
                controller->is_action_in_progress_ = true;
                controller->idle_no_action_ticks_ = 0;

                if (controller->idle_mode_) {
                    ESP_LOGI(TAG, "Waking up from idle - re-attaching servos");
                    auto display = Board::GetInstance().GetDisplay();
                    if (display) {
                        display->SetPowerSaveMode(false);
                    }
                    auto backlight = Board::GetInstance().GetBacklight();
                    if (backlight) {
                        backlight->RestoreBrightness();
                    }
                    controller->otto_.AttachServos();
                    vTaskDelay(pdMS_TO_TICKS(50));
                }
                controller->idle_mode_ = false;

                switch (params.action_type) {
                    case ACTION_DOG_WALK:
                        controller->otto_.DogWalk(params.steps, params.speed);
                        controller->otto_.WagTail(3, 100);
                        break;
                    case ACTION_DOG_WALK_BACK:
                        controller->otto_.DogWalkBack(params.steps, params.speed);
                        controller->otto_.WagTail(3, 100);
                        break;
                    case ACTION_DOG_TURN_LEFT:
                        controller->otto_.DogTurnLeft(params.steps, params.speed);
                        controller->otto_.WagTail(3, 100);
                        break;
                    case ACTION_DOG_TURN_RIGHT:
                        controller->otto_.DogTurnRight(params.steps, params.speed);
                        controller->otto_.WagTail(3, 100);
                        break;
                    case ACTION_DOG_SIT_DOWN:
                        controller->otto_.DogSitDown(params.speed);
                        controller->otto_.WagTail(3, 100);
                        break;
                    case ACTION_DOG_LIE_DOWN:
                        controller->otto_.DogLieDown(params.speed);
                        break;
                    case ACTION_DOG_JUMP:
                        {
                            auto display = Board::GetInstance().GetDisplay();
                            if (display) display->SetEmotion("angry");
                            controller->otto_.DogJump(params.speed);
                            controller->otto_.WagTail(3, 100);
                            if (display) display->SetEmotion("neutral");
                        }
                        break;
                    case ACTION_DOG_JUMP_HAPPY:
                        {
                            auto display = Board::GetInstance().GetDisplay();
                            if (display) display->SetEmotion("happy");
                            controller->otto_.DogJump(params.speed);
                            controller->otto_.WagTail(3, 100);
                            if (display) display->SetEmotion("neutral");
                        }
                        break;
                    case ACTION_DOG_BOW:
                        controller->otto_.DogBow(params.speed);
                        controller->otto_.WagTail(3, 100);
                        break;
                    case ACTION_DOG_DANCE:
                        BgPlayer_Play("/sdcard/dance.mp3");
                        controller->otto_.DogDance(params.steps, params.speed);
                        controller->otto_.WagTail(5, 80);
                        BgPlayer_Stop();
                        SdPlayer_Stop();
                        break;
                    case ACTION_DOG_WAVE_RIGHT_FOOT:
                        controller->otto_.DogWaveRightFoot(params.steps, params.speed);
                        controller->otto_.WagTail(3, 100);
                        break;
                    case ACTION_DOG_DANCE_4_FEET:
                        BgPlayer_Play("/sdcard/dance.mp3");
                        controller->otto_.DogDance4Feet(params.steps, params.speed);
                        controller->otto_.WagTail(5, 80);
                        BgPlayer_Stop();
                        SdPlayer_Stop();
                        break;
                    case ACTION_DOG_SWING:
                        controller->otto_.DogSwing(params.steps, params.speed);
                        controller->otto_.WagTail(3, 100);
                        break;
                    case ACTION_DOG_STRETCH:
                        {
                            auto display = Board::GetInstance().GetDisplay();
                            if (display) display->SetEmotion("sleepy");
                            controller->otto_.DogStretch(params.steps, params.speed);
                            if (display) display->SetEmotion("neutral");
                        }
                        break;
                    case ACTION_DOG_SCRATCH:
                        controller->otto_.DogScratch(params.steps, params.speed);
                        controller->otto_.WagTail(3, 100);
                        break;
                    case ACTION_DOG_WAG_TAIL:
                        controller->otto_.WagTail(params.steps, params.speed);
                        break;
                    case ACTION_DOG_ROLL_OVER:
                        {
                            auto display = Board::GetInstance().GetDisplay();
                            if (display) display->SetEmotion("excited");
                            controller->otto_.DogLieDown(1000);
                            vTaskDelay(pdMS_TO_TICKS(500));
                            controller->otto_.DogSwing(3, 10);
                            vTaskDelay(pdMS_TO_TICKS(500));
                            controller->otto_.DogLieDown(1000);
                            vTaskDelay(pdMS_TO_TICKS(500));
                            controller->otto_.Home();
                            controller->otto_.WagTail(5, 100);
                            if (display) display->SetEmotion("happy");
                        }
                        break;
                    case ACTION_DOG_PLAY_DEAD:
                        {
                            auto display = Board::GetInstance().GetDisplay();
                            if (display) display->SetEmotion("neutral");
                            controller->otto_.DogLieDown(1000);
                            vTaskDelay(pdMS_TO_TICKS(params.speed * 1000));
                            controller->otto_.DogSitDown(800);
                            vTaskDelay(pdMS_TO_TICKS(500));
                            controller->otto_.Home();
                            if (display) display->SetEmotion("happy");
                        }
                        break;
                    case ACTION_DOG_SHAKE_PAW:
                        controller->otto_.DogShakePaw(params.steps, params.speed);
                        break;
                    case ACTION_DOG_SIDESTEP:
                        controller->otto_.DogSidestep(params.steps, params.speed, params.direction);
                        break;
                    case ACTION_DOG_PUSHUP:
                        {
                            auto display = Board::GetInstance().GetDisplay();
                            if (display) display->SetEmotion("confused");
                            controller->otto_.DogPushup(params.steps, params.speed);
                            vTaskDelay(pdMS_TO_TICKS(500));
                            if (display) display->SetEmotion("happy");
                        }
                        break;
                    case ACTION_DOG_BALANCE:
                        controller->otto_.DogBalance(params.steps, params.speed);
                        break;
                    case ACTION_DOG_TOILET:
                        controller->otto_.DogToilet(params.steps, params.speed);
                        break;
                    case ACTION_DOG_STAND_UP:
                        controller->otto_.StandUp();
                        break;
                    case ACTION_WALK:
                        controller->otto_.Walk(params.steps, params.speed, params.direction);
                        controller->otto_.WagTail(3, 100);
                        break;
                    case ACTION_TURN:
                        controller->otto_.Turn(params.steps, params.speed, params.direction);
                        controller->otto_.WagTail(3, 100);
                        break;
                    case ACTION_JUMP:
                        {
                            auto display = Board::GetInstance().GetDisplay();
                            if (display) display->SetEmotion("angry");
                            controller->otto_.Jump(params.steps, params.speed);
                            controller->otto_.WagTail(3, 100);
                            if (display) display->SetEmotion("neutral");
                        }
                        break;
                    case ACTION_BEND:
                        controller->otto_.Bend(params.steps, params.speed, params.direction);
                        controller->otto_.WagTail(3, 100);
                        break;
                    case ACTION_HOME:
                        ESP_LOGI(TAG, "Going Home");
                        controller->otto_.Home();
                        break;
                    case ACTION_DELAY:
                        ESP_LOGI(TAG, "Delay: %d ms", params.speed);
                        vTaskDelay(pdMS_TO_TICKS(params.speed));
                        break;
                    case 50: /* ACTION_DANCE_RECORD */
                        ESP_LOGI(TAG, "Playing recorded dance x%d", params.steps);
                        BgPlayer_Play("/sdcard/dance.mp3");
                        if (!controller->PlayRecordedDance(params.steps)) {
                            ESP_LOGI(TAG, "No recorded dance — using DogDance");
                            controller->otto_.DogDance(params.steps > 0 ? params.steps : 1, params.speed > 0 ? params.speed : 150);
                        }
                        linkdog_stop();
                        controller->otto_.WagTail(5, 80);
                        BgPlayer_Stop();
                        SdPlayer_Stop();
                        break;
                    default:
                        ESP_LOGW(TAG, "Unknown action type: %d", params.action_type);
                        break;
                }

                if (ShouldReturnHomeAfterAction(params.action_type)) {
                    ESP_LOGI(TAG, "Returning to stored HOME pose after action %d", params.action_type);
                    controller->otto_.Home();
                }

                controller->is_action_in_progress_ = false;
                ESP_LOGI(TAG, "Action completed");
                vTaskDelay(pdMS_TO_TICKS(20));
            } else {
                controller->idle_no_action_ticks_ += LOOP_IDLE_INCREMENT_MS;

                if (!controller->idle_mode_ && (controller->idle_no_action_ticks_ % 300000) == 0) {
                    int minutes = controller->idle_no_action_ticks_ / 60000;
                    int timeout_minutes = controller->idle_timeout_ms_ / 60000;
                    ESP_LOGI(TAG, "Idle for %d min (%.1f%% of %d min timeout)",
                             minutes,
                             (controller->idle_no_action_ticks_ * 100.0f) / controller->idle_timeout_ms_,
                             timeout_minutes);
                }

                if (!controller->idle_mode_ && controller->idle_no_action_ticks_ >= controller->idle_timeout_ms_) {
                    int timeout_minutes = controller->idle_timeout_ms_ / 60000;
                    ESP_LOGI(TAG, "Idle timeout reached (%d min). Entering power save.", timeout_minutes);
                    controller->idle_mode_ = true;

                    controller->otto_.DogLieDown(1500);
                    vTaskDelay(pdMS_TO_TICKS(500));

                    auto display = Board::GetInstance().GetDisplay();
                    if (display) {
                        display->SetPowerSaveMode(true);
                    }
                    auto backlight = Board::GetInstance().GetBacklight();
                    if (backlight) {
                        backlight->SetBrightness(0);
                    }

                    ESP_LOGI(TAG, "Position settled, proceeding with servo detach");
                    controller->otto_.DetachServos();
                    ESP_LOGI(TAG, "Servos detached - power saving mode activated");
                }
            }
        }
    }

    void StartActionTaskIfNeeded() {
        if (action_task_handle_ == nullptr) {
            ESP_LOGI(TAG, "Creating ActionTask...");
            BaseType_t result = xTaskCreateWithCaps(ActionTask, "otto_action", 1024 * 3, this,
                                           configMAX_PRIORITIES - 1, &action_task_handle_, MALLOC_CAP_SPIRAM);
            if (result == pdPASS) {
                ESP_LOGI(TAG, "ActionTask created successfully");
            } else {
                ESP_LOGE(TAG, "Failed to create ActionTask!");
                action_task_handle_ = nullptr;
            }
        }
    }

    void QueueAction(int action_type, int steps, int speed, int direction, int amount) {
        ESP_LOGI(TAG, "QueueAction called: type=%d, steps=%d, speed=%d, direction=%d, amount=%d",
                 action_type, steps, speed, direction, amount);

        if (action_queue_ == nullptr) {
            ESP_LOGE(TAG, "Action queue is NULL! Cannot queue action.");
            return;
        }

        OttoActionParams params = {action_type, steps, speed, direction, amount};

        BaseType_t result = xQueueSend(action_queue_, &params, pdMS_TO_TICKS(100));
        if (result == pdTRUE) {
            ESP_LOGI(TAG, "Action queued successfully. Queue space remaining: %d",
                     uxQueueSpacesAvailable(action_queue_));
            StartActionTaskIfNeeded();
        } else {
            ESP_LOGW(TAG, "Queue full, dropping oldest action...");
            OttoActionParams dummy;
            if (xQueueReceive(action_queue_, &dummy, 0) == pdTRUE) {
                ESP_LOGW(TAG, "Dropped action type %d to make room", dummy.action_type);
                result = xQueueSend(action_queue_, &params, pdMS_TO_TICKS(100));
                if (result == pdTRUE) {
                    ESP_LOGI(TAG, "Action queued after dropping oldest");
                    StartActionTaskIfNeeded();
                }
            }
        }
    }

    void LoadTrimsFromNVS() {
        nvs_handle_t handle;
        esp_err_t err = nvs_open("otto_trims", NVS_READONLY, &handle);
        if (err != ESP_OK) {
            ESP_LOGI(TAG, "No trim data in NVS, using defaults (0)");
            return;
        }
        int32_t lf = 0, rf = 0, lb = 0, rb = 0;
        nvs_get_i32(handle, "left_front", &lf);
        nvs_get_i32(handle, "right_front", &rf);
        nvs_get_i32(handle, "left_back", &lb);
        nvs_get_i32(handle, "right_back", &rb);
        nvs_close(handle);
        ESP_LOGI(TAG, "Loading servo trims from NVS: LF=%d, RF=%d, LB=%d, RB=%d",
                 lf, rf, lb, rb);
        otto_.SetTrims(lf, rf, lb, rb);
    }

    void LoadServoHomeFromNVS() {
        nvs_handle_t nvs_handle;
        esp_err_t err = nvs_open("storage", NVS_READONLY, &nvs_handle);
        if (err != ESP_OK) {
            ESP_LOGI(TAG, "No servo calibration found in NVS, using defaults (90)");
            return;
        }

        int32_t lf = 90, rf = 90, lb = 90, rb = 90;

        esp_err_t err_lf = nvs_get_i32(nvs_handle, "servo_lf", &lf);
        esp_err_t err_rf = nvs_get_i32(nvs_handle, "servo_rf", &rf);
        esp_err_t err_lb = nvs_get_i32(nvs_handle, "servo_lb", &lb);
        esp_err_t err_rb = nvs_get_i32(nvs_handle, "servo_rb", &rb);

        nvs_close(nvs_handle);

        // Only apply if at least one value was found
        if (err_lf == ESP_OK || err_rf == ESP_OK || err_lb == ESP_OK || err_rb == ESP_OK) {
            if (lf < 45) { lf = 45; } else if (lf > 135) { lf = 135; }
            if (rf < 45) { rf = 45; } else if (rf > 135) { rf = 135; }
            if (lb < 45) { lb = 45; } else if (lb > 135) { lb = 135; }
            if (rb < 45) { rb = 45; } else if (rb > 135) { rb = 135; }
            ESP_LOGI(TAG, "Loading servo home positions from NVS: LF=%d RF=%d LB=%d RB=%d",
                (int)lf, (int)rf, (int)lb, (int)rb);
            otto_.SetServoHome(lf, rf, lb, rb);
            ESP_LOGI(TAG, "Servo home positions loaded into HOME pose");
        } else {
            ESP_LOGI(TAG, "No servo calibration found in NVS, using defaults (90)");
        }
    }

    void LoadServoLieFromNVS() {
        nvs_handle_t nvs_handle;
        esp_err_t err = nvs_open("storage", NVS_READONLY, &nvs_handle);
        if (err != ESP_OK) {
            ESP_LOGI(TAG, "No lie pose found in NVS, using defaults (5)");
            return;
        }

        int32_t lf = 5, rf = 5, lb = 5, rb = 5;

        esp_err_t err_lf = nvs_get_i32(nvs_handle, "lie_lf", &lf);
        esp_err_t err_rf = nvs_get_i32(nvs_handle, "lie_rf", &rf);
        esp_err_t err_lb = nvs_get_i32(nvs_handle, "lie_lb", &lb);
        esp_err_t err_rb = nvs_get_i32(nvs_handle, "lie_rb", &rb);

        nvs_close(nvs_handle);

        if (err_lf == ESP_OK || err_rf == ESP_OK || err_lb == ESP_OK || err_rb == ESP_OK) {
            if (lf < 0) { lf = 0; } else if (lf > 60) { lf = 60; }
            if (rf < 0) { rf = 0; } else if (rf > 60) { rf = 60; }
            if (lb < 0) { lb = 0; } else if (lb > 60) { lb = 60; }
            if (rb < 0) { rb = 0; } else if (rb > 60) { rb = 60; }
            ESP_LOGI(TAG, "Loading servo lie positions from NVS: LF=%d RF=%d LB=%d RB=%d",
                (int)lf, (int)rf, (int)lb, (int)rb);
            otto_.SetServoLie(lf, rf, lb, rb);
            ESP_LOGI(TAG, "Servo lie positions loaded into LIE pose");
        } else {
            ESP_LOGI(TAG, "No lie pose found in NVS, using defaults (5)");
        }
    }

    void LoadIdleTimeoutFromNVS() {
        nvs_handle_t nvs_handle;
        esp_err_t open_err = nvs_open("otto", NVS_READONLY, &nvs_handle);
        if (open_err != ESP_OK) {
            ESP_LOGI(TAG, "No idle timeout found in NVS, using default (60 minutes)");
            return;
        }

        uint32_t timeout_minutes = 60;
        esp_err_t err = nvs_get_u32(nvs_handle, "idle_timeout", &timeout_minutes);
        nvs_close(nvs_handle);

        if (err == ESP_OK) {
            idle_timeout_ms_ = (int64_t)timeout_minutes * 60 * 1000;
            ESP_LOGI(TAG, "Loaded idle timeout from NVS: %lu minutes (%lld ms)", timeout_minutes, idle_timeout_ms_);
        }
    }

public:
    ~OttoController() {
        if (action_queue_ != nullptr) {
            vQueueDelete(action_queue_);
            action_queue_ = nullptr;
        }
        if (action_task_handle_ != nullptr) {
            vTaskDeleteWithCaps(action_task_handle_);
            action_task_handle_ = nullptr;
        }
        otto_.DetachServos();
        ESP_LOGI(TAG, "OttoController resources cleaned up");
    }

    OttoController() {
        ESP_LOGI(TAG, "Initializing OttoController...");
        ESP_LOGI(TAG, "Servo pins: LF=%d, RF=%d, LB=%d, RB=%d, TAIL=%d",
                 LEFT_LEG_PIN, RIGHT_LEG_PIN, LEFT_FOOT_PIN, RIGHT_FOOT_PIN, TAIL_PIN);

        otto_.Init(LEFT_LEG_PIN, RIGHT_LEG_PIN, LEFT_FOOT_PIN, RIGHT_FOOT_PIN, TAIL_PIN);
        ESP_LOGI(TAG, "Otto initialized with 5 servos (4 legs + tail GPIO%d)", TAIL_PIN);

        LoadTrimsFromNVS();
        LoadServoHomeFromNVS();
        LoadServoLieFromNVS();
        LoadIdleTimeoutFromNVS();

        ESP_LOGI(TAG, "Creating action queue (size=10)...");
        action_queue_ = xQueueCreate(10, sizeof(OttoActionParams));

        if (action_queue_ == nullptr) {
            ESP_LOGE(TAG, "FATAL: Failed to create action queue!");
        } else {
            ESP_LOGI(TAG, "Action queue created successfully");
        }

        ESP_LOGI(TAG, "Queuing initial HOME action...");
        QueueAction(ACTION_HOME, 1, 1000, 0, 0);

        RegisterMcpTools();
        ESP_LOGI(TAG, "OttoController initialization complete!");
    }

    // Called by board to set charging state
    void SetChargingMode(bool charging) {
        is_charging_mode_ = charging;
        if (charging) {
            ESP_LOGI(TAG, "Charging mode ON - robot sitting down");
            // Stop current action and sit down
            if (action_queue_ != nullptr) {
                xQueueReset(action_queue_);
            }
            otto_.DogSitDown(800);
        } else {
            ESP_LOGI(TAG, "Charging mode OFF - robot lying down");
            otto_.DogLieDown(1000);
        }
    }

    /* Play the NVS-recorded action sequence as a dance.
     * Returns true if a non-empty sequence was found and executed. */
    bool PlayRecordedDance(int repeats) {
        nvs_handle_t nvs;
        if (nvs_open("linkdog", NVS_READONLY, &nvs) != ESP_OK) return false;
        size_t len = 0;
        bool played = false;
        if (nvs_get_str(nvs, "rec_seq", nullptr, &len) == ESP_OK && len > 2) {
            char* buf = (char*)heap_caps_malloc(len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!buf) buf = (char*)malloc(len);
            if (buf && nvs_get_str(nvs, "rec_seq", buf, &len) == ESP_OK) {
                cJSON* arr = cJSON_Parse(buf);
                if (arr && cJSON_IsArray(arr) && cJSON_GetArraySize(arr) > 0) {
                    ESP_LOGI(TAG, "Playing recorded dance: %d steps x%d", cJSON_GetArraySize(arr), repeats);
                    for (int rep = 0; rep < repeats; rep++) {
                        cJSON* step;
                        cJSON_ArrayForEach(step, arr) {
                            cJSON* j_dur    = cJSON_GetObjectItem(step, "dur");
                            cJSON* j_rawUrl = cJSON_GetObjectItem(step, "rawUrl");
                            cJSON* j_dog    = cJSON_GetObjectItem(step, "dog");
                            cJSON* j_cmd    = cJSON_GetObjectItem(step, "cmd");
                            cJSON* j_p1     = cJSON_GetObjectItem(step, "p1");
                            cJSON* j_p2     = cJSON_GetObjectItem(step, "p2");
                            int dur = (j_dur && j_dur->valueint > 50) ? j_dur->valueint : 500;

                            if (j_rawUrl && j_rawUrl->valuestring &&
                                strncmp(j_rawUrl->valuestring, "/linkdog_servo", 14) == 0) {
                                /* Direct servo pose */
                                const char* url = j_rawUrl->valuestring;
                                const char* s;
                                int lf=90, rf=90, lb=90, rb=90;
                                if ((s = strstr(url, "lf=")) != nullptr) lf = atoi(s+3);
                                if ((s = strstr(url, "rf=")) != nullptr) rf = atoi(s+3);
                                if ((s = strstr(url, "lb=")) != nullptr) lb = atoi(s+3);
                                if ((s = strstr(url, "rb=")) != nullptr) rb = atoi(s+3);
                                linkdog_set_pose(lf, rf, lb, rb);
                                vTaskDelay(pdMS_TO_TICKS(dur));
                            } else if (cJSON_IsTrue(j_dog) && j_cmd && j_cmd->valuestring) {
                                /* Blocking dog one-shot (bow/scratch/pushup/balance/toilet) */
                                int p1 = j_p1 ? j_p1->valueint : 0;
                                int p2 = j_p2 ? j_p2->valueint : 0;
                                const char* cmd = j_cmd->valuestring;
                                int act = (strcmp(cmd, "dog_bow")     == 0) ? LD_ACTION_BOW     :
                                          (strcmp(cmd, "dog_scratch") == 0) ? LD_ACTION_SCRATCH :
                                          (strcmp(cmd, "dog_pushup")  == 0) ? LD_ACTION_PUSHUP  :
                                          (strcmp(cmd, "dog_balance") == 0) ? LD_ACTION_BALANCE :
                                          (strcmp(cmd, "dog_toilet")  == 0) ? LD_ACTION_TOILET  :
                                                                              LD_ACTION_NONE;
                                if (act != LD_ACTION_NONE) {
                                    linkdog_set_action_ex(act, p1, p2);
                                    int waited = 0;
                                    while (linkdog_get_action() != LD_ACTION_NONE && waited < 10000) {
                                        vTaskDelay(pdMS_TO_TICKS(50));
                                        waited += 50;
                                    }
                                    if (dur > waited) vTaskDelay(pdMS_TO_TICKS(dur - waited));
                                }
                            } else if (j_cmd && j_cmd->valuestring) {
                                /* Continuous linkdog action */
                                const char* cmd = j_cmd->valuestring;
                                int act = (strcmp(cmd, "forward")   == 0) ? LD_ACTION_FORWARD   :
                                          (strcmp(cmd, "backward")  == 0) ? LD_ACTION_BACKWARD  :
                                          (strcmp(cmd, "left")      == 0) ? LD_ACTION_LEFT       :
                                          (strcmp(cmd, "right")     == 0) ? LD_ACTION_RIGHT      :
                                          (strcmp(cmd, "standup")   == 0) ? LD_ACTION_STANDUP    :
                                          (strcmp(cmd, "getdown")   == 0) ? LD_ACTION_GETDOWN    :
                                          (strcmp(cmd, "sitdown")   == 0) ? LD_ACTION_SITDOWN    :
                                          (strcmp(cmd, "stretch")   == 0) ? LD_ACTION_STRETCH    :
                                          (strcmp(cmd, "handshake") == 0) ? LD_ACTION_HANDSHAKE  :
                                          (strcmp(cmd, "crawl")     == 0) ? LD_ACTION_CRAWL      :
                                          (strcmp(cmd, "leftright") == 0) ? LD_ACTION_LEFTRIGHT  :
                                          (strcmp(cmd, "frontback") == 0) ? LD_ACTION_FRONTBACK  :
                                          (strcmp(cmd, "headfwd")   == 0) ? LD_ACTION_HEADFWD    :
                                          (strcmp(cmd, "headback")  == 0) ? LD_ACTION_HEADBACK   :
                                          (strcmp(cmd, "kickleft")  == 0) ? LD_ACTION_KICKLEFT   :
                                          (strcmp(cmd, "kickright") == 0) ? LD_ACTION_KICKRIGHT  :
                                                                            LD_ACTION_NONE;
                                if (act != LD_ACTION_NONE) {
                                    linkdog_set_action(act);
                                    vTaskDelay(pdMS_TO_TICKS(dur));
                                    linkdog_stop();
                                }
                            }
                        }
                    }
                    played = true;
                }
                cJSON_Delete(arr);
            }
            free(buf);
        }
        nvs_close(nvs);
        return played;
    }

    void RegisterMcpTools() {
        auto& mcp_server = McpServer::GetInstance();

        ESP_LOGI(TAG, "Registering Dog Robot MCP Tools...");

        // CONSOLIDATED DOG CONTROL TOOL
        mcp_server.AddTool("self.dog",
            "Di chuyển miniZdogv2. action:walk_forward|walk_backward|turn_left|turn_right|sit|lie|stand|jump|bow|dance|wave|dance4|swing|stretch|pushup|wag|toilet|stop|home. steps:1-10. speed:50-500ms.",
            PropertyList({
                Property("action", kPropertyTypeString),
                Property("steps", kPropertyTypeInteger, 3, 1, 10),
                Property("speed", kPropertyTypeInteger, 150, 50, 500)
            }),
            [this](const PropertyList& properties) -> ReturnValue {
                std::string action = properties["action"].value<std::string>();
                int steps = properties["steps"].value<int>();
                int speed = properties["speed"].value<int>();

                auto display = Board::GetInstance().GetDisplay();
                auto finish_action = [&](bool should_return_home = true) -> ReturnValue {
                    if (should_return_home) {
                        ESP_LOGI(TAG, "Returning to stored HOME pose after MCP action: %s", action.c_str());
                        otto_.Home();
                    }
                    return true;
                };

                if (action == "walk_forward" || action == "forward" || action == "walk") {
                    ESP_LOGI(TAG, "Walking forward %d steps", steps);
                    otto_.DogWalk(steps, speed);
                    otto_.WagTail(3, 100);
                    return finish_action();
                }
                else if (action == "walk_backward" || action == "backward" || action == "back") {
                    ESP_LOGI(TAG, "Walking backward %d steps", steps);
                    otto_.DogWalkBack(steps, speed);
                    otto_.WagTail(3, 100);
                    return finish_action();
                }
                else if (action == "turn_left" || action == "left") {
                    ESP_LOGI(TAG, "Turning left %d steps", steps);
                    otto_.DogTurnLeft(steps, speed);
                    otto_.WagTail(3, 100);
                    return finish_action();
                }
                else if (action == "turn_right" || action == "right") {
                    ESP_LOGI(TAG, "Turning right %d steps", steps);
                    otto_.DogTurnRight(steps, speed);
                    otto_.WagTail(3, 100);
                    return finish_action();
                }
                else if (action == "sit" || action == "sit_down") {
                    ESP_LOGI(TAG, "Sitting down");
                    otto_.DogSitDown(speed * 3);
                    return true;
                }
                else if (action == "lie" || action == "lie_down") {
                    ESP_LOGI(TAG, "Lying down");
                    otto_.DogLieDown(speed * 6);
                    return true;
                }
                else if (action == "stand" || action == "stand_up") {
                    ESP_LOGI(TAG, "Standing up");
                    otto_.StandUp();
                    return true;
                }
                else if (action == "jump") {
                    ESP_LOGI(TAG, "Jumping");
                    otto_.DogJump(speed);
                    return finish_action();
                }
                else if (action == "bow") {
                    ESP_LOGI(TAG, "Bowing");
                    otto_.DogBow(speed * 10);
                    return finish_action();
                }
                else if (action == "dance") {
                    ESP_LOGI(TAG, "Dancing %d cycles", steps);
                    if (display) display->SetEmotion("happy");
                    BgPlayer_Play("/sdcard/dance.mp3");
                    if (!PlayRecordedDance(steps)) {
                        ESP_LOGI(TAG, "No recorded dance - using default DogDance");
                        otto_.DogDance(steps, speed);
                    }
                    linkdog_stop();
                    otto_.WagTail(5, 80);
                    BgPlayer_Stop();
                    SdPlayer_Stop();
                    return finish_action();
                }
                else if (action == "wave" || action == "wave_right_foot") {
                    ESP_LOGI(TAG, "Waving paw %d times", steps);
                    otto_.DogWaveRightFoot(steps, speed / 3);
                    return finish_action();
                }
                else if (action == "dance4" || action == "dance_4_feet") {
                    ESP_LOGI(TAG, "Dancing with 4 feet");
                    if (display) display->SetEmotion("happy");
                    BgPlayer_Play("/sdcard/dance.mp3");
                    otto_.DogDance4Feet(steps, speed * 2);
                    otto_.WagTail(5, 80);
                    BgPlayer_Stop();
                    SdPlayer_Stop();
                    return finish_action();
                }
                else if (action == "swing") {
                    ESP_LOGI(TAG, "Swinging");
                    if (display) display->SetEmotion("happy");
                    otto_.DogSwing(steps, speed / 25);
                    return finish_action();
                }
                else if (action == "stretch" || action == "relax") {
                    ESP_LOGI(TAG, "Stretching");
                    if (display) display->SetEmotion("sleepy");
                    otto_.DogStretch(steps, speed / 10);
                    return finish_action();
                }
                else if (action == "pushup") {
                    ESP_LOGI(TAG, "Doing pushups %d times", steps);
                    if (display) display->SetEmotion("confused");
                    otto_.DogPushup(steps, speed);
                    if (display) display->SetEmotion("happy");
                    return finish_action();
                }
                else if (action == "wag" || action == "wag_tail") {
                    ESP_LOGI(TAG, "Wagging tail");
                    if (display) display->SetEmotion("happy");
                    otto_.WagTail(steps, speed / 1.5);
                    return finish_action();
                }
                else if (action == "toilet") {
                    ESP_LOGI(TAG, "Toilet pose");
                    if (display) display->SetEmotion("embarrassed");
                    otto_.DogToilet(speed * 20, speed);
                    if (display) display->SetEmotion("neutral");
                    return finish_action();
                }
                else if (action == "stop") {
                    ESP_LOGI(TAG, "Stopping all actions");
                    if (action_task_handle_ != nullptr) {
                        vTaskDeleteWithCaps(action_task_handle_);
                        action_task_handle_ = nullptr;
                    }
                    is_action_in_progress_ = false;
                    xQueueReset(action_queue_);
                    otto_.Home();
                    return true;
                }
                else if (action == "home") {
                    ESP_LOGI(TAG, "Going to home position");
                    otto_.Home();
                    return true;
                }
                else {
                    return std::string("{\"success\": false, \"message\": \"Unknown action: ") + action +
                           ". Use: walk_forward/backward, turn_left/right, sit, lie, stand, jump, bow, dance, wave, dance4, swing, stretch, pushup, wag, toilet, stop, home\"}";
                }
            });

        ESP_LOGI(TAG, "Dog Robot MCP tools registered!");
    }

    void ExecuteAction(int action_type, int steps, int speed, int direction, int amount) {
        QueueAction(action_type, steps, speed, direction, amount);
    }

    void StopAll() {
        ESP_LOGI(TAG, "StopAll() called - clearing queue");

        if (action_queue_ != nullptr) {
            xQueueReset(action_queue_);
            ESP_LOGI(TAG, "Queue cleared");
        }

        is_action_in_progress_ = false;
        otto_.Home();

        ESP_LOGI(TAG, "Robot stopped and at home position");
    }

    void DetachServos() {
        otto_.DetachServos();
    }

    void AttachServos() {
        otto_.AttachServos();
    }

    void SetServoAngle(int servo_id, int angle) {
        otto_.ServoAngleSet(servo_id, angle, 0);
    }

    int GetServoAngle(int servo_id) {
        return otto_.GetServoAngle(servo_id);
    }

    static int ClampServoHomeAngle(int angle) {
        if (angle < 45) {
            return 45;
        }
        if (angle > 135) {
            return 135;
        }
        return angle;
    }

    static int ClampServoLieAngle(int angle) {
        if (angle < 0) {
            return 0;
        }
        if (angle > 60) {
            return 60;
        }
        return angle;
    }

    void ApplyServoHome(int lf, int rf, int lb, int rb) {
        lf = ClampServoHomeAngle(lf);
        rf = ClampServoHomeAngle(rf);
        lb = ClampServoHomeAngle(lb);
        rb = ClampServoHomeAngle(rb);
        ESP_LOGI(TAG, "Applying servo home: LF=%d RF=%d LB=%d RB=%d", lf, rf, lb, rb);
        otto_.ServoInit(lf, rf, lb, rb, 0);
        otto_.SetRestState(true);
    }

    void SetServoHomeAndSave(int lf, int rf, int lb, int rb) {
        ApplyServoHome(lf, rf, lb, rb);

        nvs_handle_t handle;
        esp_err_t err = nvs_open("storage", NVS_READWRITE, &handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to open NVS for servo home save: %s", esp_err_to_name(err));
            return;
        }

        nvs_set_i32(handle, "servo_lf", lf);
        nvs_set_i32(handle, "servo_rf", rf);
        nvs_set_i32(handle, "servo_lb", lb);
        nvs_set_i32(handle, "servo_rb", rb);
        err = nvs_commit(handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to commit NVS servo home: %s", esp_err_to_name(err));
        } else {
            ESP_LOGI(TAG, "Servo home saved to NVS OK");
        }
        nvs_close(handle);
    }

    void GetServoHome(int* lf, int* rf, int* lb, int* rb) {
        otto_.GetServoHome(lf, rf, lb, rb);
    }

    void ApplyServoLie(int lf, int rf, int lb, int rb) {
        lf = ClampServoLieAngle(lf);
        rf = ClampServoLieAngle(rf);
        lb = ClampServoLieAngle(lb);
        rb = ClampServoLieAngle(rb);
        ESP_LOGI(TAG, "Applying servo lie: LF=%d RF=%d LB=%d RB=%d", lf, rf, lb, rb);
        otto_.SetServoLie(lf, rf, lb, rb);
        otto_.DogLieDown(0);
    }

    void SetServoLieAndSave(int lf, int rf, int lb, int rb) {
        ApplyServoLie(lf, rf, lb, rb);

        nvs_handle_t handle;
        esp_err_t err = nvs_open("storage", NVS_READWRITE, &handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to open NVS for servo lie save: %s", esp_err_to_name(err));
            return;
        }

        nvs_set_i32(handle, "lie_lf", lf);
        nvs_set_i32(handle, "lie_rf", rf);
        nvs_set_i32(handle, "lie_lb", lb);
        nvs_set_i32(handle, "lie_rb", rb);
        err = nvs_commit(handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to commit NVS servo lie: %s", esp_err_to_name(err));
        } else {
            ESP_LOGI(TAG, "Servo lie saved to NVS OK");
        }
        nvs_close(handle);
    }

    void GetServoLie(int* lf, int* rf, int* lb, int* rb) {
        otto_.GetServoLie(lf, rf, lb, rb);
    }

    void SetTrimsAndSave(int lf, int rf, int lb, int rb) {
        otto_.SetTrims(lf, rf, lb, rb);
        ESP_LOGI(TAG, "Set servo trims: LF=%d RF=%d LB=%d RB=%d", lf, rf, lb, rb);
        nvs_handle_t handle;
        esp_err_t err = nvs_open("otto_trims", NVS_READWRITE, &handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to open NVS for trim save: %s", esp_err_to_name(err));
            return;
        }
        nvs_set_i32(handle, "left_front", lf);
        nvs_set_i32(handle, "right_front", rf);
        nvs_set_i32(handle, "left_back", lb);
        nvs_set_i32(handle, "right_back", rb);
        err = nvs_commit(handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to commit NVS trims: %s", esp_err_to_name(err));
        } else {
            ESP_LOGI(TAG, "Servo trims saved to NVS OK");
        }
        nvs_close(handle);
    }

    void GetTrims(int* lf, int* rf, int* lb, int* rb) {
        nvs_handle_t handle;
        int32_t v_lf = 0, v_rf = 0, v_lb = 0, v_rb = 0;
        esp_err_t err = nvs_open("otto_trims", NVS_READONLY, &handle);
        if (err == ESP_OK) {
            nvs_get_i32(handle, "left_front",  &v_lf);
            nvs_get_i32(handle, "right_front", &v_rf);
            nvs_get_i32(handle, "left_back",   &v_lb);
            nvs_get_i32(handle, "right_back",  &v_rb);
            nvs_close(handle);
        }
        *lf = v_lf; *rf = v_rf; *lb = v_lb; *rb = v_rb;
    }

    void SetIdleTimeout(int64_t timeout_ms) {
        idle_timeout_ms_ = timeout_ms;
        int minutes = timeout_ms / 60000;
        ESP_LOGI(TAG, "Idle timeout set to %d minutes (%lld ms)", minutes, timeout_ms);
    }
};

/* ---------- Standalone recorded-dance player (no OttoController needed) -----
   Reads NVS rec_seq and drives Linkdog directly.  Returns true if non-empty. */
static bool play_recorded_dance_impl(int repeats) {
    nvs_handle_t nvs;
    if (nvs_open("linkdog", NVS_READONLY, &nvs) != ESP_OK) return false;
    size_t len = 0;
    bool played = false;
    if (nvs_get_str(nvs, "rec_seq", nullptr, &len) == ESP_OK && len > 2) {
        char* buf = (char*)heap_caps_malloc(len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!buf) buf = (char*)malloc(len);
        if (buf && nvs_get_str(nvs, "rec_seq", buf, &len) == ESP_OK) {
            cJSON* arr = cJSON_Parse(buf);
            if (arr && cJSON_IsArray(arr) && cJSON_GetArraySize(arr) > 0) {
                ESP_LOGI(TAG, "Standalone dance: %d steps x%d", cJSON_GetArraySize(arr), repeats);
                for (int rep = 0; rep < repeats; rep++) {
                    cJSON* step;
                    cJSON_ArrayForEach(step, arr) {
                        cJSON* j_dur    = cJSON_GetObjectItem(step, "dur");
                        cJSON* j_rawUrl = cJSON_GetObjectItem(step, "rawUrl");
                        cJSON* j_dog    = cJSON_GetObjectItem(step, "dog");
                        cJSON* j_cmd    = cJSON_GetObjectItem(step, "cmd");
                        cJSON* j_p1     = cJSON_GetObjectItem(step, "p1");
                        cJSON* j_p2     = cJSON_GetObjectItem(step, "p2");
                        int dur = (j_dur && j_dur->valueint > 50) ? j_dur->valueint : 500;
                        if (j_rawUrl && j_rawUrl->valuestring &&
                            strncmp(j_rawUrl->valuestring, "/linkdog_servo", 14) == 0) {
                            const char* url = j_rawUrl->valuestring; const char* s;
                            int lf=90, rf=90, lb=90, rb=90;
                            if ((s=strstr(url,"lf="))!=nullptr) lf=atoi(s+3);
                            if ((s=strstr(url,"rf="))!=nullptr) rf=atoi(s+3);
                            if ((s=strstr(url,"lb="))!=nullptr) lb=atoi(s+3);
                            if ((s=strstr(url,"rb="))!=nullptr) rb=atoi(s+3);
                            linkdog_set_pose(lf, rf, lb, rb);
                            vTaskDelay(pdMS_TO_TICKS(dur));
                        } else if (cJSON_IsTrue(j_dog) && j_cmd && j_cmd->valuestring) {
                            const char* cmd = j_cmd->valuestring;
                            int p1 = j_p1 ? j_p1->valueint : 0;
                            int p2 = j_p2 ? j_p2->valueint : 0;
                            int act = (strcmp(cmd,"dog_bow")==0)     ? LD_ACTION_BOW     :
                                      (strcmp(cmd,"dog_scratch")==0) ? LD_ACTION_SCRATCH :
                                      (strcmp(cmd,"dog_pushup")==0)  ? LD_ACTION_PUSHUP  :
                                      (strcmp(cmd,"dog_balance")==0) ? LD_ACTION_BALANCE :
                                      (strcmp(cmd,"dog_toilet")==0)  ? LD_ACTION_TOILET  :
                                                                        LD_ACTION_NONE;
                            if (act != LD_ACTION_NONE) {
                                linkdog_set_action_ex(act, p1, p2);
                                int waited = 0;
                                while (linkdog_get_action() != LD_ACTION_NONE && waited < 10000) {
                                    vTaskDelay(pdMS_TO_TICKS(50)); waited += 50;
                                }
                                if (dur > waited) vTaskDelay(pdMS_TO_TICKS(dur - waited));
                            }
                        } else if (j_cmd && j_cmd->valuestring) {
                            const char* cmd = j_cmd->valuestring;
                            int act = (strcmp(cmd,"forward")==0)   ? LD_ACTION_FORWARD   :
                                      (strcmp(cmd,"backward")==0)  ? LD_ACTION_BACKWARD  :
                                      (strcmp(cmd,"left")==0)      ? LD_ACTION_LEFT       :
                                      (strcmp(cmd,"right")==0)     ? LD_ACTION_RIGHT      :
                                      (strcmp(cmd,"standup")==0)   ? LD_ACTION_STANDUP    :
                                      (strcmp(cmd,"getdown")==0)   ? LD_ACTION_GETDOWN    :
                                      (strcmp(cmd,"sitdown")==0)   ? LD_ACTION_SITDOWN    :
                                      (strcmp(cmd,"stretch")==0)   ? LD_ACTION_STRETCH    :
                                      (strcmp(cmd,"handshake")==0) ? LD_ACTION_HANDSHAKE  :
                                      (strcmp(cmd,"crawl")==0)     ? LD_ACTION_CRAWL      :
                                      (strcmp(cmd,"leftright")==0) ? LD_ACTION_LEFTRIGHT  :
                                      (strcmp(cmd,"frontback")==0) ? LD_ACTION_FRONTBACK  :
                                      (strcmp(cmd,"headfwd")==0)   ? LD_ACTION_HEADFWD    :
                                      (strcmp(cmd,"headback")==0)  ? LD_ACTION_HEADBACK   :
                                      (strcmp(cmd,"kickleft")==0)  ? LD_ACTION_KICKLEFT   :
                                      (strcmp(cmd,"kickright")==0) ? LD_ACTION_KICKRIGHT  :
                                                                      LD_ACTION_NONE;
                            if (act != LD_ACTION_NONE) {
                                linkdog_set_action(act);
                                vTaskDelay(pdMS_TO_TICKS(dur));
                                linkdog_stop();
                            }
                        }
                    }
                }
                played = true;
            }
            cJSON_Delete(arr);
        }
        free(buf);
    }
    nvs_close(nvs);
    return played;
}

/* -------------------------------------------------------------------------- */

static OttoController* g_otto_controller = nullptr;

/* Lightweight servo-only Otto — used by linkdog_controller when full
   OttoController is not initialized.  No task, no MCP tools. */
static Otto* g_otto_servos = nullptr;

void InitializeOttoController() {
    if (g_otto_controller == nullptr) {
        g_otto_controller = new OttoController();
        ESP_LOGI(TAG, "Otto controller initialized");
    }
}

void otto_servos_init_only() {
    if (g_otto_servos != nullptr) return;
    g_otto_servos = new Otto();
    g_otto_servos->Init(LEFT_LEG_PIN, RIGHT_LEG_PIN, LEFT_FOOT_PIN, RIGHT_FOOT_PIN, TAIL_PIN);
    g_otto_servos->ServoInit(90, 90, 90, 90, 0, 90);
    ESP_LOGI(TAG, "Servo-only init done (no action task)");
}

static void dance_record_task(void* arg) {
    int repeats = (int)(intptr_t)arg;
    BgPlayer_Play("/sdcard/dance.mp3");
    if (!play_recorded_dance_impl(repeats)) {
        ESP_LOGI(TAG, "No recorded dance — using DogDance fallback");
        if (g_otto_servos != nullptr) {
            g_otto_servos->DogDance(repeats > 0 ? repeats : 1, 150);
        }
    }
    linkdog_stop();
    if (g_otto_servos != nullptr) g_otto_servos->WagTail(5, 80);
    BgPlayer_Stop();
    SdPlayer_Stop();
    vTaskDelete(nullptr);
}

/* Fallback dance khi không có recorded sequence — dùng DogDance trực tiếp.
 * Gọi được từ PSRAM task vì không đọc NVS/flash. */
extern "C" void otto_dog_dance_fallback(int repeats) {
    if (g_otto_servos != nullptr) {
        g_otto_servos->DogDance(repeats > 0 ? repeats : 1, 150);
    }
}

#ifdef __cplusplus
extern "C" {
#endif

    esp_err_t otto_controller_queue_action(int action_type, int steps, int speed, int direction, int amount) {
        ESP_LOGI(TAG, "Action request: type=%d, steps=%d, speed=%d",
                 action_type, steps, speed);

        if (g_otto_controller == nullptr) {
            ESP_LOGE(TAG, "Otto controller not initialized!");
            return ESP_ERR_INVALID_STATE;
        }

        g_otto_controller->ExecuteAction(action_type, steps, speed, direction, amount);
        return ESP_OK;
    }

    esp_err_t otto_controller_stop_all() {
        ESP_LOGI(TAG, "Stop all requested");

        if (g_otto_controller == nullptr) {
            ESP_LOGE(TAG, "Otto controller not initialized!");
            return ESP_ERR_INVALID_STATE;
        }

        g_otto_controller->StopAll();
        return ESP_OK;
    }

    void otto_controller_set_servo_angle(int servo_id, int angle) {
        if (g_otto_controller != nullptr) {
            g_otto_controller->SetServoAngle(servo_id, angle);
        } else if (g_otto_servos != nullptr) {
            g_otto_servos->ServoAngleSet(servo_id, angle, 0);
        } else {
            ESP_LOGE(TAG, "No servo backend initialized!");
        }
    }

    void otto_controller_get_servo_angles(int* angles) {
        if (g_otto_controller == nullptr) {
            ESP_LOGE(TAG, "Otto controller not initialized!");
            return;
        }
        angles[0] = g_otto_controller->GetServoAngle(0);
        angles[1] = g_otto_controller->GetServoAngle(1);
        angles[2] = g_otto_controller->GetServoAngle(2);
        angles[3] = g_otto_controller->GetServoAngle(3);
    }

    void otto_controller_apply_servo_home(int lf, int rf, int lb, int rb) {
        if (g_otto_controller == nullptr) {
            ESP_LOGE(TAG, "Otto controller not initialized!");
            return;
        }
        g_otto_controller->ApplyServoHome(lf, rf, lb, rb);
    }

    void otto_controller_apply_servo_lie(int lf, int rf, int lb, int rb) {
        if (g_otto_controller == nullptr) {
            ESP_LOGE(TAG, "Otto controller not initialized!");
            return;
        }
        g_otto_controller->ApplyServoLie(lf, rf, lb, rb);
    }

    void otto_controller_set_servo_home(int lf, int rf, int lb, int rb) {
        if (g_otto_controller == nullptr) {
            ESP_LOGE(TAG, "Otto controller not initialized!");
            return;
        }
        g_otto_controller->SetServoHomeAndSave(lf, rf, lb, rb);
    }

    void otto_controller_get_servo_home(int* lf, int* rf, int* lb, int* rb) {
        if (g_otto_controller == nullptr) {
            *lf = 90;
            *rf = 90;
            *lb = 90;
            *rb = 90;
            return;
        }
        g_otto_controller->GetServoHome(lf, rf, lb, rb);
    }

    void otto_controller_set_servo_lie(int lf, int rf, int lb, int rb) {
        if (g_otto_controller == nullptr) {
            ESP_LOGE(TAG, "Otto controller not initialized!");
            return;
        }
        g_otto_controller->SetServoLieAndSave(lf, rf, lb, rb);
    }

    void otto_controller_get_servo_lie(int* lf, int* rf, int* lb, int* rb) {
        if (g_otto_controller == nullptr) {
            *lf = 5;
            *rf = 5;
            *lb = 5;
            *rb = 5;
            return;
        }
        g_otto_controller->GetServoLie(lf, rf, lb, rb);
    }

    void otto_controller_set_charging_mode(bool charging) {
        if (g_otto_controller == nullptr) {
            return;
        }
        g_otto_controller->SetChargingMode(charging);
    }

    /* --- Direct Otto dog movement wrappers (used by linkdog for one-shot actions) --- */
    void otto_dog_bow(int delay_time) {
        if (g_otto_servos != nullptr) g_otto_servos->DogBow(delay_time);
    }
    void otto_dog_scratch(int scratches, int speed_delay) {
        if (g_otto_servos != nullptr) g_otto_servos->DogScratch(scratches, speed_delay);
    }
    void otto_dog_pushup(int pushups, int speed_delay) {
        if (g_otto_servos != nullptr) g_otto_servos->DogPushup(pushups, speed_delay);
    }
    void otto_dog_balance(int duration_ms, int speed_delay) {
        if (g_otto_servos != nullptr) g_otto_servos->DogBalance(duration_ms, speed_delay);
    }
    void otto_dog_toilet(int hold_ms, int speed_delay) {
        if (g_otto_servos != nullptr) g_otto_servos->DogToilet(hold_ms, speed_delay);
    }

    void otto_controller_set_idle_timeout(uint32_t timeout_ms) {
        if (g_otto_controller == nullptr) {
            ESP_LOGE(TAG, "Otto controller not initialized!");
            return;
        }
        g_otto_controller->SetIdleTimeout((int64_t)timeout_ms);
    }

    void otto_controller_set_trims(int lf, int rf, int lb, int rb) {
        if (g_otto_controller == nullptr) {
            ESP_LOGE(TAG, "Otto controller not initialized!");
            return;
        }
        g_otto_controller->SetTrimsAndSave(lf, rf, lb, rb);
    }

    void otto_play_dance_sync(int repeats) {
        /* Runs synchronously in the caller's task — no extra stack allocation,
           avoids DMA internal-RAM exhaustion from xTaskCreate. */
        int r = repeats > 0 ? repeats : 1;
        ESP_LOGI(TAG, "Dance sync x%d", r);
        BgPlayer_Play("/sdcard/dance.mp3");
        if (!play_recorded_dance_impl(r)) {
            ESP_LOGI(TAG, "No recorded dance — DogDance fallback");
            if (g_otto_servos != nullptr) {
                g_otto_servos->DogDance(r, 150);
            }
        }
        linkdog_stop();
        if (g_otto_servos != nullptr) g_otto_servos->WagTail(5, 80);
        BgPlayer_Stop();
        SdPlayer_Stop();
    }

    void otto_controller_queue_dance_record(int repeats) {
        int r = repeats > 0 ? repeats : 1;
        if (g_otto_controller != nullptr) {
            /* Full controller: serialize via ActionTask */
            g_otto_controller->ExecuteAction(50, r, 150, 0, 0);
            return;
        }
        /* No ActionTask — spawn a one-shot task using standalone impl */
        ESP_LOGI(TAG, "Dance record: spawning standalone task (x%d)", r);
        xTaskCreate(dance_record_task, "dance_rec", 8192,
                    (void*)(intptr_t)r, 5, nullptr);
    }

    void otto_controller_detach_servos(void) {
        if (g_otto_controller != nullptr) {
            g_otto_controller->DetachServos();
        } else if (g_otto_servos != nullptr) {
            g_otto_servos->DetachServos();
        }
    }

    void otto_controller_attach_servos(void) {
        if (g_otto_controller != nullptr) {
            g_otto_controller->AttachServos();
        } else if (g_otto_servos != nullptr) {
            g_otto_servos->AttachServos();
        }
    }

    void otto_controller_wag_tail(int times, int speed) {
        if (g_otto_servos != nullptr) {
            g_otto_servos->WagTail(times, speed);
        } else if (g_otto_controller != nullptr) {
            g_otto_controller->ExecuteAction(22 /* WAG_TAIL */, times, speed, 0, 0);
        }
    }

    void otto_controller_get_trims(int* lf, int* rf, int* lb, int* rb) {
        if (g_otto_controller == nullptr) {
            *lf = *rf = *lb = *rb = 0;
            return;
        }
        g_otto_controller->GetTrims(lf, rf, lb, rb);
    }

#ifdef __cplusplus
}
#endif
