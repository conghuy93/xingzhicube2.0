#include "audio_codec.h"
#include "board.h"
#include "settings.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <cstring>
#include <driver/i2s_common.h>

#define TAG "AudioCodec"

// While TTS/music wrote within this window, action sound effects are ducked.
#define AUDIO_DUCK_WINDOW_US (150 * 1000)

AudioCodec::AudioCodec() {
}

AudioCodec::~AudioCodec() {
}

void AudioCodec::OutputData(std::vector<int16_t>& data) {
    std::lock_guard<std::mutex> lock(output_mutex_);
    last_priority_output_us_.store(esp_timer_get_time());
    Write(data.data(), data.size());
}

void AudioCodec::OutputData(const int16_t* data, int samples) {
    std::lock_guard<std::mutex> lock(output_mutex_);
    last_priority_output_us_.store(esp_timer_get_time());
    Write(data, samples);
}

bool AudioCodec::OutputDataDuck(std::vector<int16_t>& data) {
    // If high-priority audio (TTS / AI voice) played very recently, skip this
    // frame so the speaker isn't shared mid-stream (which distorts the TTS).
    int64_t since = esp_timer_get_time() - last_priority_output_us_.load();
    if (since < AUDIO_DUCK_WINDOW_US) {
        return false;  // ducked
    }
    std::lock_guard<std::mutex> lock(output_mutex_);
    // Do NOT update last_priority_output_us_ — this is low-priority audio.
    Write(data.data(), data.size());
    return true;
}

bool AudioCodec::InputData(std::vector<int16_t>& data) {
    int samples = Read(data.data(), data.size());
    if (samples > 0) {
        if (input_tap_) {
            input_tap_(data.data(), samples);
        }
        return true;
    }
    return false;
}

void AudioCodec::Start() {
    Settings settings("audio", false);
    output_volume_ = settings.GetInt("output_volume", output_volume_);
    if (output_volume_ <= 0) {
        ESP_LOGW(TAG, "Output volume value (%d) is too small, setting to default (10)", output_volume_);
        output_volume_ = 10;
    }

    if (tx_handle_ != nullptr) {
        ESP_ERROR_CHECK(i2s_channel_enable(tx_handle_));
    }

    if (rx_handle_ != nullptr) {
        ESP_ERROR_CHECK(i2s_channel_enable(rx_handle_));
    }

    EnableInput(true);
    EnableOutput(true);
    ESP_LOGI(TAG, "Audio codec started");
}

void AudioCodec::SetOutputVolume(int volume) {
    output_volume_ = volume;
    ESP_LOGI(TAG, "Set output volume to %d", output_volume_);
    
    Settings settings("audio", true);
    settings.SetInt("output_volume", output_volume_);
}

void AudioCodec::SetInputGain(float gain) {
    input_gain_ = gain;
    ESP_LOGI(TAG, "Set input gain to %.1f", input_gain_);
}

void AudioCodec::EnableInput(bool enable) {
    if (enable == input_enabled_) {
        return;
    }
    input_enabled_ = enable;
    ESP_LOGI(TAG, "Set input enable to %s", enable ? "true" : "false");
}

void AudioCodec::EnableOutput(bool enable) {
    if (enable == output_enabled_) {
        return;
    }
    output_enabled_ = enable;
    ESP_LOGI(TAG, "Set output enable to %s", enable ? "true" : "false");
}
