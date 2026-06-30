#pragma once
#include <vector>
#include <functional>

#include <esp_timer.h>
#include <driver/gpio.h>
#include <esp_adc/adc_oneshot.h>
#include "sdkconfig.h"
#include "button.h"
#include "board.h"
#include "display.h"
#include "config.h"


class PowerManager {
private:
    esp_timer_handle_t timer_handle_;
    esp_timer_handle_t power_timer_handle_;
    std::function<void(bool)> on_charging_status_changed_;
    std::function<void(bool)> on_low_battery_status_changed_;

    gpio_num_t charging_pin_ = GPIO_NUM_NC;
    std::vector<uint16_t> adc_values_;
    uint32_t battery_level_ = 0;
    bool is_charging_ = false;
    bool is_low_battery_ = false;
    int ticks_ = 0;
    adc_oneshot_unit_handle_t adc_handle_;
    const int kBatteryAdcInterval = 60;
    const int kBatteryAdcDataCount = 3;
    const int kLowBatteryLevel = 20;

    bool pressed = false;
    int PowerControl_ticks_ = 0;
    int press_ticks_ = 0;
    int press_interval_ticks_ = 0;
    bool is_first_boot = true;
    uint8_t PowerDec_level_ = 0;
    const int power_off_ticks_ = 5; // 按键按下5秒后关机

    void Volumecontrol() {
        int VolumeButton_adc_value;
        ESP_ERROR_CHECK(adc_oneshot_read(adc_handle_, POWER_VOLUME_ADC_CHANNEL, &VolumeButton_adc_value));
        if (1100 < VolumeButton_adc_value && VolumeButton_adc_value < 2800) {
            auto& board = Board::GetInstance();
            auto display = board.GetDisplay();
            auto codec = board.GetAudioCodec();
            auto volume = codec->output_volume() + 10;
            if (volume > 100) volume = 100;
            codec->SetOutputVolume(volume);
            display->ShowNotification(Lang::Strings::VOLUME + std::to_string(volume));
        }
        if (50 < VolumeButton_adc_value && VolumeButton_adc_value < 1000) {
            auto& board = Board::GetInstance();
            auto display = board.GetDisplay();
            auto codec = board.GetAudioCodec();
            auto volume = codec->output_volume() - 10;
            if (volume < 0) volume = 0;
            codec->SetOutputVolume(volume);
            display->ShowNotification(Lang::Strings::VOLUME + std::to_string(volume));
        }
    }

    void PowrSwitch() {
        Volumecontrol();
        PowerDec_level_ = gpio_get_level(Power_Dec);

        if (PowerDec_level_ == 1) {
            is_first_boot = false;
        }

        if (!is_first_boot) {
            PowerControl_ticks_++;
            if (PowerDec_level_ == 0 && pressed == false) {
                press_ticks_ = PowerControl_ticks_;
                pressed = true;
            }
            if (press_ticks_ != 0 && PowerControl_ticks_ - press_ticks_ == power_off_ticks_) {
                if (timer_handle_) {
                    esp_timer_stop(timer_handle_);
                    esp_timer_delete(timer_handle_);
                }
                gpio_set_level(DISPLAY_RES, 0); // 屏幕复位
                ESP_LOGI("powercontrol", "shut down...");
                gpio_set_level(Power_Control, 0);
            }
            if (PowerDec_level_ == 1 && press_ticks_ != 0) {
                PowerDec_level_ = gpio_get_level(Power_Dec);
                if (PowerDec_level_ == 1) {
                    press_interval_ticks_ = PowerControl_ticks_ - press_ticks_;
                    pressed = false;
                    press_ticks_ = 0;
                }
            }
            if (press_interval_ticks_ != 0) {
                if (press_interval_ticks_ < power_off_ticks_) {
                    ESP_LOGI("powercontrol", "Rebooting...");
                    esp_restart();
                }
            }
        }
    }

    void CheckBatteryStatus() {
        int usb_adc_value;
        ESP_ERROR_CHECK(adc_oneshot_read(adc_handle_, POWER_USBIN_ADC_CHANNEL, &usb_adc_value));
        bool new_charging_status = (1500 < usb_adc_value && usb_adc_value < 4000);

        if (new_charging_status != is_charging_) {
            is_charging_ = new_charging_status;
            if (on_charging_status_changed_) {
                on_charging_status_changed_(is_charging_);
            }
            ReadBatteryAdcData();
            return;
        }

        if (adc_values_.size() < kBatteryAdcDataCount) {
            ReadBatteryAdcData();
            return;
        }

        ticks_++;
        if (ticks_ % kBatteryAdcInterval == 0) {
            ReadBatteryAdcData();
        }
    }

    void ReadBatteryAdcData() {
        int adc_value;
        ESP_ERROR_CHECK(adc_oneshot_read(adc_handle_, POWER_BATTERY_ADC_CHANNEL, &adc_value));

        adc_values_.push_back(adc_value);
        if (adc_values_.size() > kBatteryAdcDataCount) {
            adc_values_.erase(adc_values_.begin());
        }
        uint32_t average_adc = 0;
        for (auto value : adc_values_) {
            average_adc += value;
        }
        average_adc /= adc_values_.size();

        const struct {
            uint16_t adc;
            uint8_t level;
        } levels[] = {
            {1970,  0},
            {2062, 20},
            {2154, 40},
            {2246, 60},
            {2338, 80},
            {2430, 100}
        };

        if (average_adc < levels[0].adc) {
            battery_level_ = 0;
        } else if (average_adc >= levels[5].adc) {
            battery_level_ = 100;
        } else {
            for (int i = 0; i < 5; i++) {
                if (average_adc >= levels[i].adc && average_adc < levels[i+1].adc) {
                    float ratio = static_cast<float>(average_adc - levels[i].adc) / (levels[i+1].adc - levels[i].adc);
                    battery_level_ = levels[i].level + ratio * (levels[i+1].level - levels[i].level);
                    break;
                }
            }
        }

        if (adc_values_.size() >= kBatteryAdcDataCount) {
            bool new_low_battery_status = battery_level_ <= kLowBatteryLevel;
            if (new_low_battery_status != is_low_battery_) {
                is_low_battery_ = new_low_battery_status;
                if (on_low_battery_status_changed_) {
                    on_low_battery_status_changed_(is_low_battery_);
                }
            }
        }

        ESP_LOGI("PowerManager", "ADC value: %d average: %ld level: %ld", adc_value, average_adc, battery_level_);
    }

public:
    PowerManager(gpio_num_t pin) : charging_pin_(pin) {
        // Init power button detect pin (input, no pull)
        gpio_config_t powerdec_conf = {};
        powerdec_conf.intr_type = GPIO_INTR_DISABLE;
        powerdec_conf.mode = GPIO_MODE_INPUT;
        powerdec_conf.pin_bit_mask = (1ULL << Power_Dec);
        powerdec_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
        powerdec_conf.pull_up_en = GPIO_PULLUP_DISABLE;
        gpio_config(&powerdec_conf);

        // Init power latch output pin
        gpio_config_t powercont_conf = {};
        powercont_conf.intr_type = GPIO_INTR_DISABLE;
        powercont_conf.mode = GPIO_MODE_OUTPUT;
        powercont_conf.pin_bit_mask = (1ULL << Power_Control);
        powercont_conf.pull_down_en = GPIO_PULLDOWN_ENABLE;
        powercont_conf.pull_up_en = GPIO_PULLUP_DISABLE;
        gpio_config(&powercont_conf);
        gpio_set_level(Power_Control, 1);
        ESP_LOGI("powercontrol", "turned on...");

        // Power button poll timer (200 ms interval)
        esp_timer_create_args_t power_timer_args = {
            .callback = [](void* arg) {
                PowerManager* self = static_cast<PowerManager*>(arg);
                self->PowrSwitch();
            },
            .arg = this,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "power_control_timer",
            .skip_unhandled_events = true,
        };
        ESP_ERROR_CHECK(esp_timer_create(&power_timer_args, &power_timer_handle_));
        ESP_ERROR_CHECK(esp_timer_start_periodic(power_timer_handle_, 200000));

        // Init USB detect / charging pin
        gpio_config_t io_conf = {};
        io_conf.intr_type = GPIO_INTR_DISABLE;
        io_conf.mode = GPIO_MODE_INPUT;
        io_conf.pin_bit_mask = (1ULL << charging_pin_);
        io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
        io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
        gpio_config(&io_conf);

        // Battery check timer (1 s interval)
        esp_timer_create_args_t timer_args = {
            .callback = [](void* arg) {
                PowerManager* self = static_cast<PowerManager*>(arg);
                self->CheckBatteryStatus();
            },
            .arg = this,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "battery_check_timer",
            .skip_unhandled_events = true,
        };
        ESP_ERROR_CHECK(esp_timer_create(&timer_args, &timer_handle_));
        ESP_ERROR_CHECK(esp_timer_start_periodic(timer_handle_, 1000000));

        // ADC init (ADC_UNIT_1: USB detect, volume key, battery)
        adc_oneshot_unit_init_cfg_t init_config = {
            .unit_id = POWER_CBS_ADC_UNIT,
            .ulp_mode = ADC_ULP_MODE_DISABLE,
        };
        ESP_ERROR_CHECK(adc_oneshot_new_unit(&init_config, &adc_handle_));

        adc_oneshot_chan_cfg_t chan_config = {
            .atten = ADC_ATTEN_DB_12,
            .bitwidth = ADC_BITWIDTH_12,
        };
        ESP_ERROR_CHECK(adc_oneshot_config_channel(adc_handle_, POWER_BATTERY_ADC_CHANNEL, &chan_config));
        ESP_ERROR_CHECK(adc_oneshot_config_channel(adc_handle_, POWER_VOLUME_ADC_CHANNEL, &chan_config));
        ESP_ERROR_CHECK(adc_oneshot_config_channel(adc_handle_, POWER_USBIN_ADC_CHANNEL, &chan_config));
    }

    ~PowerManager() {
        if (timer_handle_) {
            esp_timer_stop(timer_handle_);
            esp_timer_delete(timer_handle_);
        }
        if (power_timer_handle_) {
            esp_timer_stop(power_timer_handle_);
            esp_timer_delete(power_timer_handle_);
        }
        if (adc_handle_ != nullptr) {
            adc_oneshot_del_unit(adc_handle_);
        }
    }

    bool IsCharging() {
        if (battery_level_ == 100) return false;
        return is_charging_;
    }

    bool IsDischarging() {
        return !is_charging_;
    }

    uint8_t GetBatteryLevel() {
        return battery_level_;
    }

    void OnLowBatteryStatusChanged(std::function<void(bool)> callback) {
        on_low_battery_status_changed_ = callback;
    }

    void OnChargingStatusChanged(std::function<void(bool)> callback) {
        on_charging_status_changed_ = callback;
    }
};
