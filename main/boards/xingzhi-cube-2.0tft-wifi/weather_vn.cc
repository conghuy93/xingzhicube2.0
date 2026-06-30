#include "weather_vn.h"

#include <esp_http_client.h>
#include <esp_crt_bundle.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <nvs_flash.h>
#include <nvs.h>
#include <cJSON.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <string>

static const char* TAG = "WeatherVn";

// Shared state
static SemaphoreHandle_t  s_mutex      = nullptr;
static char               s_summary[96] = {0};
static volatile bool      s_valid      = false;
static volatile int       s_temp_c     = -999;
static double             s_lat        = 21.0285;   // Hà Nội default
static double             s_lon        = 105.8542;
static char               s_city[40]   = "Ha Noi";
static bool               s_started    = false;
static bool               s_has_saved  = false;   // NVS had a saved location
static volatile bool      s_fetch_busy = false;   // a one-shot fetch task is running
static volatile TickType_t s_last_fetch = 0;      // tick of last successful fetch

// WMO weather_code -> Vietnamese description
static const char* WmoToVietnamese(int code) {
    switch (code) {
        case 0:  return "Trời quang";
        case 1:  return "Ít mây";
        case 2:  return "Có mây";
        case 3:  return "Nhiều mây";
        case 45: case 48: return "Sương mù";
        case 51: case 53: case 55: return "Mưa phùn";
        case 56: case 57: return "Mưa phùn lạnh";
        case 61: case 63: case 65: return "Mưa";
        case 66: case 67: return "Mưa lạnh";
        case 71: case 73: case 75: return "Tuyết";
        case 77: return "Hạt tuyết";
        case 80: case 81: case 82: return "Mưa rào";
        case 85: case 86: return "Tuyết rào";
        case 95: return "Dông";
        case 96: case 99: return "Dông kèm mưa đá";
        default: return "Không rõ";
    }
}

static bool DoFetch(void) {
    // Lấy thời tiết QUA Pi server bằng HTTP thường (KHÔNG TLS) để tránh spike
    // SRAM (board này chỉ còn ~3.5KB free; TLS handshake làm rớt audio/MQTT).
    // Pi proxy: GET <base>/weather?latitude=..&longitude=.. -> trả JSON dạng
    // open-meteo ({"current":{"temperature_2m":..,"weather_code":..}}).
    char base[160] = "http://hinhanh.minizjp.com";
    {
        nvs_handle_t nvs_b;
        if (nvs_open("imgserver", NVS_READONLY, &nvs_b) == ESP_OK) {
            char buf[128] = {}; size_t len = sizeof(buf) - 1;
            if (nvs_get_str(nvs_b, "url", buf, &len) == ESP_OK && buf[0]) {
                // bỏ "https://"/"http://" rồi ép tiền tố http:// (Pi phục vụ HTTP)
                const char* p = buf;
                if (strncmp(p, "https://", 8) == 0) p += 8;
                else if (strncmp(p, "http://", 7) == 0) p += 7;
                snprintf(base, sizeof(base), "http://%s", p);
                size_t bl = strlen(base);
                while (bl > 0 && base[bl - 1] == '/') base[--bl] = '\0';
            }
            nvs_close(nvs_b);
        }
    }

    char url[256];
    snprintf(url, sizeof(url),
             "%s/weather?latitude=%.4f&longitude=%.4f",
             base, s_lat, s_lon);

    esp_http_client_config_t cfg = {};
    cfg.url               = url;
    cfg.timeout_ms        = 10000;
    cfg.buffer_size       = 1024;   // nhỏ để tiết kiệm SRAM

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return false;

    if (esp_http_client_open(client, 0) != ESP_OK) {
        esp_http_client_cleanup(client);
        return false;
    }
    esp_http_client_fetch_headers(client);
    int status = esp_http_client_get_status_code(client);

    std::string body;
    if (status == 200) {
        char chunk[256];
        int rd;
        while ((rd = esp_http_client_read(client, chunk, sizeof(chunk))) > 0 &&
               body.size() < 4096) {
            body.append(chunk, rd);
        }
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    if (body.empty() || status != 200) {
        ESP_LOGW(TAG, "fetch failed: HTTP %d", status);
        return false;
    }

    cJSON* root = cJSON_Parse(body.c_str());
    if (!root) return false;

    cJSON* cur = cJSON_GetObjectItem(root, "current");
    bool ok = false;
    if (cur) {
        cJSON* t  = cJSON_GetObjectItem(cur, "temperature_2m");
        cJSON* wc = cJSON_GetObjectItem(cur, "weather_code");
        if (cJSON_IsNumber(t) && cJSON_IsNumber(wc)) {
            int temp = (int)lround(t->valuedouble);
            int code = (int)wc->valuedouble;
            char tmp[96];
            snprintf(tmp, sizeof(tmp), "%s %d\xC2\xB0""C, %s",
                     s_city, temp, WmoToVietnamese(code));
            if (s_mutex) xSemaphoreTake(s_mutex, portMAX_DELAY);
            strncpy(s_summary, tmp, sizeof(s_summary) - 1);
            s_summary[sizeof(s_summary) - 1] = '\0';
            s_temp_c = temp;
            s_valid  = true;
            if (s_mutex) xSemaphoreGive(s_mutex);
            ESP_LOGI(TAG, "%s", tmp);
            ok = true;
        }
    }
    cJSON_Delete(root);
    return ok;
}

// One-shot fetch task: lấy thời tiết MỘT lần rồi tự xoá để trả lại 4096 byte
// stack nội bộ ngay lập tức. KHÔNG chạy thường trú (board chỉ còn vài KB SRAM —
// task thường trú + fetch nền làm esp-aes/MQTT hết RAM, rớt audio).
// Chỉ được spawn khi người dùng mở đồng hồ (qua WeatherVn_Refresh()).
static void WeatherFetchOnceTask(void* /*arg*/) {
    if (DoFetch()) {
        s_last_fetch = xTaskGetTickCount();
    }
    s_fetch_busy = false;
    vTaskDelete(nullptr);
}

extern "C" void WeatherVn_Start(double lat, double lon, const char* city) {
    if (s_started) return;
    s_started = true;
    s_lat = lat;
    s_lon = lon;
    if (city && city[0]) {
        strncpy(s_city, city, sizeof(s_city) - 1);
        s_city[sizeof(s_city) - 1] = '\0';
    }
    // Override defaults with any saved location from NVS
    nvs_handle_t nvs;
    if (nvs_open("weather", NVS_READONLY, &nvs) == ESP_OK) {
        int32_t lat_e6 = 0, lon_e6 = 0;
        if (nvs_get_i32(nvs, "lat", &lat_e6) == ESP_OK &&
            nvs_get_i32(nvs, "lon", &lon_e6) == ESP_OK) {
            s_lat = lat_e6 / 1000000.0;
            s_lon = lon_e6 / 1000000.0;
            s_has_saved = true;
        }
        size_t len = sizeof(s_city);
        nvs_get_str(nvs, "city", s_city, &len);
        nvs_close(nvs);
    }
    s_mutex = xSemaphoreCreateMutex();
    // KHÔNG tạo task thường trú ở đây — chỉ khởi tạo state. Việc fetch diễn ra
    // on-demand qua WeatherVn_Refresh() khi mở đồng hồ.
    ESP_LOGI(TAG, "Weather init on-demand (%.4f, %.4f) city=%s", s_lat, s_lon, s_city);
}

extern "C" void WeatherVn_SetLocation(double lat, double lon, const char* city) {
    if (s_mutex) xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_lat = lat;
    s_lon = lon;
    if (city && city[0]) {
        strncpy(s_city, city, sizeof(s_city) - 1);
        s_city[sizeof(s_city) - 1] = '\0';
    }
    s_valid = false;  // force "đang tải" until the next fetch completes
    if (s_mutex) xSemaphoreGive(s_mutex);

    // Persist to NVS (lat/lon stored as micro-degrees)
    nvs_handle_t nvs;
    if (nvs_open("weather", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_i32(nvs, "lat", (int32_t)lround(lat * 1000000.0));
        nvs_set_i32(nvs, "lon", (int32_t)lround(lon * 1000000.0));
        nvs_set_str(nvs, "city", s_city);
        nvs_commit(nvs);
        nvs_close(nvs);
    }
    ESP_LOGI(TAG, "Location set: %s (%.4f, %.4f)", s_city, lat, lon);
    WeatherVn_Refresh();
}

extern "C" void WeatherVn_GetLocation(char* city, int city_size, double* lat, double* lon) {
    if (s_mutex) xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (city && city_size > 0) {
        strncpy(city, s_city, city_size - 1);
        city[city_size - 1] = '\0';
    }
    if (lat) *lat = s_lat;
    if (lon) *lon = s_lon;
    if (s_mutex) xSemaphoreGive(s_mutex);
}

// Auto-detect location from the public IP (ip-api.com, free, no key, HTTP).
// On success applies the location (saves NVS + refresh). Returns 1 on success.
extern "C" int WeatherVn_AutoLocateByIP(void) {
    esp_http_client_config_t cfg = {};
    cfg.url        = "http://ip-api.com/json/?fields=status,message,city,lat,lon";
    cfg.timeout_ms = 10000;

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return 0;
    if (esp_http_client_open(client, 0) != ESP_OK) {
        esp_http_client_cleanup(client);
        return 0;
    }
    esp_http_client_fetch_headers(client);
    int status = esp_http_client_get_status_code(client);

    std::string body;
    if (status == 200) {
        char chunk[256];
        int rd;
        while ((rd = esp_http_client_read(client, chunk, sizeof(chunk))) > 0 &&
               body.size() < 2048) {
            body.append(chunk, rd);
        }
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    if (body.empty() || status != 200) {
        ESP_LOGW(TAG, "IP locate failed: HTTP %d", status);
        return 0;
    }

    cJSON* root = cJSON_Parse(body.c_str());
    if (!root) return 0;

    int ok = 0;
    cJSON* st = cJSON_GetObjectItem(root, "status");
    if (st && cJSON_IsString(st) && strcmp(st->valuestring, "success") == 0) {
        cJSON* jlat  = cJSON_GetObjectItem(root, "lat");
        cJSON* jlon  = cJSON_GetObjectItem(root, "lon");
        cJSON* jcity = cJSON_GetObjectItem(root, "city");
        if (cJSON_IsNumber(jlat) && cJSON_IsNumber(jlon)) {
            const char* city = (jcity && cJSON_IsString(jcity)) ? jcity->valuestring : "Vi tri IP";
            ESP_LOGI(TAG, "IP locate: %s (%.4f, %.4f)", city, jlat->valuedouble, jlon->valuedouble);
            WeatherVn_SetLocation(jlat->valuedouble, jlon->valuedouble, city);
            ok = 1;
        }
    }
    cJSON_Delete(root);
    return ok;
}

extern "C" int WeatherVn_Get(char* out, int out_size) {
    if (!out || out_size <= 0) return 0;
    int valid = 0;
    if (s_mutex) xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (s_valid) {
        strncpy(out, s_summary, out_size - 1);
        out[out_size - 1] = '\0';
        valid = 1;
    } else {
        strncpy(out, "Đang tải thời tiết...", out_size - 1);
        out[out_size - 1] = '\0';
    }
    if (s_mutex) xSemaphoreGive(s_mutex);
    return valid;
}

extern "C" int WeatherVn_GetTemp(void) {
    return s_temp_c;
}

extern "C" void WeatherVn_Refresh(void) {
    if (!s_started) return;
    if (s_fetch_busy) return;   // đã có task fetch đang chạy

    // Throttle: nếu vừa fetch thành công trong 10 phút thì dùng cache, khỏi gọi
    // lại (tránh spike SRAM/HTTP mỗi lần đóng-mở đồng hồ). SetLocation đặt
    // s_valid=false nên sẽ luôn fetch lại sau khi đổi vị trí.
    const TickType_t kMinInterval = pdMS_TO_TICKS(10 * 60 * 1000);
    TickType_t now = xTaskGetTickCount();
    if (s_valid && s_last_fetch != 0 && (now - s_last_fetch) < kMinInterval) return;

    s_fetch_busy = true;
    // Task ngắn 4096 byte, tự xoá sau khi fetch xong → không giữ SRAM thường trú.
    if (xTaskCreate(WeatherFetchOnceTask, "weather_1shot", 4096, nullptr,
                    3, nullptr) != pdPASS) {
        s_fetch_busy = false;   // hết RAM để spawn → thử lại lần mở đồng hồ sau
        ESP_LOGW(TAG, "Weather: không tạo được task fetch (SRAM thấp), bỏ qua");
    }
}
