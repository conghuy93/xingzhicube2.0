/*
 * Background MP3 Player
 * Wraps Mp3Player with silent mode (no UI callbacks) and handles
 * AudioService power-management suspension so the codec stays enabled
 * throughout playback.
 *
 * Intended files: /sdcard/dance.mp3, /sdcard/1.mp3 … /sdcard/4.mp3
 */

#include "bg_player_c.h"
#include "mp3_player.h"
#include "application.h"

#include <esp_log.h>

static const char* TAG = "BgPlayer";

static Mp3Player* s_player = nullptr;

// ────────────────────────────────────────────────────────────────────────────
// Internal helpers
// ────────────────────────────────────────────────────────────────────────────

static void SuspendAudioPM() {
    Application::GetInstance().GetAudioService().SuspendPowerManagement();
}

static void ResumeAudioPM() {
    Application::GetInstance().GetAudioService().ResumePowerManagement();
}

// Called by Mp3Player when a track finishes naturally (not via Stop()).
static void OnFinished() {
    ESP_LOGI(TAG, "Playback finished");
    ResumeAudioPM();
}

// ────────────────────────────────────────────────────────────────────────────
// Public C interface
// ────────────────────────────────────────────────────────────────────────────

extern "C" void BgPlayer_Init(AudioCodec* codec) {
    if (s_player) return;  // already initialized
    s_player = new Mp3Player(codec);
    // Do NOT use SetSilentMode(true): it blocks OnPlaybackFinished callback,
    // preventing ResumeAudioPM() from being called when track ends naturally.
    s_player->SetRepeatMode(Mp3RepeatMode::OFF);  // play once, then stop
    // Action/background sound effects must yield to TTS/AI voice so they don't
    // interleave on the I2S bus and distort the speech.
    s_player->SetLowPriorityOutput(true);
    s_player->OnPlaybackFinished(OnFinished);
    ESP_LOGI(TAG, "Initialized");
}

extern "C" void BgPlayer_Play(const char* filepath) {
    if (!s_player) {
        ESP_LOGE(TAG, "Not initialized");
        return;
    }
    if (!filepath || filepath[0] == '\0') {
        ESP_LOGE(TAG, "Empty filepath");
        return;
    }

    ESP_LOGI(TAG, "Play: %s", filepath);
    SuspendAudioPM();
    if (!s_player->Play(std::string(filepath))) {
        // Play() failed synchronously (e.g. no PSRAM) – restore PM
        ResumeAudioPM();
    }
}

extern "C" void BgPlayer_Stop(void) {
    if (!s_player) return;
    s_player->Stop();
    ResumeAudioPM();
    ESP_LOGI(TAG, "Stopped");
}

extern "C" int BgPlayer_IsPlaying(void) {
    if (!s_player) return 0;
    return s_player->GetState() == Mp3PlayerState::PLAYING ? 1 : 0;
}
