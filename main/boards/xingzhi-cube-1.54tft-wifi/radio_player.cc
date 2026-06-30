/*
 * Radio Player - C API implementation wrapping RadioService
 * Delegates to RadioService for channel management and StreamPlayer for playback
 */
#include "radio_player.h"
#include "radio_service.h"
#include "settings.h"

#include <esp_log.h>
#include <cstring>
#include <vector>
#include <cJSON.h>

static const char* TAG = "RadioPlayer";
static RadioService* s_service = nullptr;
static int s_current_station = -1;
static float s_volume_gain = 1.0f;

// Temporary buffers for returning C strings
static char s_name_buf[128];
static char s_desc_buf[128];

extern "C" {

void RadioPlayer_Init(void* audio_codec) {
    if (s_service) return;
    s_service = new RadioService();
    if (!s_service->Initialize()) {
        ESP_LOGE(TAG, "RadioService initialization failed");
        delete s_service;
        s_service = nullptr;
        return;
    }
    ESP_LOGI(TAG, "RadioPlayer initialized with %d channels",
             (int)s_service->GetChannels().size());
}

void RadioPlayer_Deinit(void) {
    if (s_service) {
        s_service->Stop();
        delete s_service;
        s_service = nullptr;
    }
    s_current_station = -1;
}

int RadioPlayer_PlayStation(int index) {
    if (!s_service) {
        RadioPlayer_Init(nullptr);
        if (!s_service) return 0;
    }
    
    if (index < 0 || index >= (int)s_service->GetChannels().size()) {
        ESP_LOGW(TAG, "Station index %d out of range", index);
        return 0;
    }
    
    bool ok = s_service->PlayChannelByIndex((size_t)index);
    if (ok) {
        s_current_station = index;
    }
    return ok ? 1 : 0;
}

void RadioPlayer_Stop(void) {
    if (s_service) {
        s_service->Stop();
    }
    s_current_station = -1;
}

void RadioPlayer_Next(void) {
    if (!s_service) return;
    int count = (int)s_service->GetChannels().size();
    if (count == 0) return;
    int next = (s_current_station + 1) % count;
    RadioPlayer_PlayStation(next);
}

void RadioPlayer_Previous(void) {
    if (!s_service) return;
    int count = (int)s_service->GetChannels().size();
    if (count == 0) return;
    int prev = s_current_station - 1;
    if (prev < 0) prev = count - 1;
    RadioPlayer_PlayStation(prev);
}

int RadioPlayer_GetState(void) {
    if (!s_service) return RADIO_STATE_STOPPED;
    if (s_service->IsPlaying()) return RADIO_STATE_PLAYING;
    return RADIO_STATE_STOPPED;
}

int RadioPlayer_GetCurrentStation(void) {
    return s_current_station;
}

const char* RadioPlayer_GetStationName(int index) {
    if (!s_service) return "";
    const auto& channels = s_service->GetChannels();
    if (index < 0 || index >= (int)channels.size()) return "";
    strncpy(s_name_buf, channels[index].title.c_str(), sizeof(s_name_buf) - 1);
    s_name_buf[sizeof(s_name_buf) - 1] = '\0';
    return s_name_buf;
}

const char* RadioPlayer_GetStationDesc(int index) {
    if (!s_service) return "";
    const auto& channels = s_service->GetChannels();
    if (index < 0 || index >= (int)channels.size()) return "";
    strncpy(s_desc_buf, channels[index].artist.c_str(), sizeof(s_desc_buf) - 1);
    s_desc_buf[sizeof(s_desc_buf) - 1] = '\0';
    return s_desc_buf;
}

int RadioPlayer_GetStationCount(void) {
    if (!s_service) return 0;
    return (int)s_service->GetChannels().size();
}

void RadioPlayer_SetVolumeGain(float gain) {
    s_volume_gain = gain;
}

float RadioPlayer_GetVolumeGain(void) {
    return s_volume_gain;
}

const char* RadioPlayer_GetChannelsJson(void) {
    if (!s_service) return "[]";
    static std::string s_cached;
    s_cached = s_service->ChannelsAsJsonString();
    return s_cached.c_str();
}

int RadioPlayer_SetChannelsJson(const char* json) {
    if (!s_service || !json) return 0;
    // Array rong = xoa NVS, reset ve default
    cJSON* root = cJSON_Parse(json);
    if (!root || !cJSON_IsArray(root)) {
        if (root) cJSON_Delete(root);
        return 0;
    }
    bool is_empty = (cJSON_GetArraySize(root) == 0);
    if (is_empty) {
        cJSON_Delete(root);
        // Xoa NVS (SetChannels rong + EraseKey count), roi reinit tu default
        Settings settings("radio", true);
        settings.SetInt("count", 0);
        s_service->Initialize();  // reinit = load from NVS (empty) -> fallback default
        return 1;
    }
    std::vector<RadioService::Channel> channels;
    cJSON* item = nullptr;
    cJSON_ArrayForEach(item, root) {
        cJSON* title    = cJSON_GetObjectItem(item, "title");
        cJSON* artist   = cJSON_GetObjectItem(item, "artist");
        cJSON* duration = cJSON_GetObjectItem(item, "duration");
        cJSON* url      = cJSON_GetObjectItem(item, "url");
        if (!cJSON_IsString(title) || !cJSON_IsString(url)) continue;
        RadioService::Channel ch;
        ch.title    = title->valuestring;
        ch.artist   = cJSON_IsString(artist)   ? artist->valuestring   : "";
        ch.duration = cJSON_IsString(duration) ? duration->valuestring : "N/A";
        ch.url      = url->valuestring;
        if (!ch.title.empty() && !ch.url.empty()) channels.push_back(ch);
    }
    cJSON_Delete(root);
    bool ok = s_service->SetChannels(channels);
    return ok ? 1 : 0;
}

}  // extern "C"
