/*
 * Webserver nhỏ gọn cho xingzhi-cube-2.0tft-wifi
 * Tính năng: trang điều khiển + nhạc stream online + radio
 */
#include "webserver_2tft.h"
#include "stream_player.h"
#include "radio_player.h"
#include "weather_vn.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "esp_log.h"
#include "esp_http_server.h"
#include <cJSON.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_netif.h"
#include "lwip/ip4_addr.h"

// Clock C interface (defined at bottom of xingzhi-cube-2.0tft-wifi.cc)
extern "C" {
    void Board2tft_ShowClock(int mode);
    int  Board2tft_IsClockVisible(void);
    int  Board2tft_SdMounted(void);
    int  Board2tft_SdMp3Count(void);
    const char* Board2tft_SdMp3Name(int index);
    void Board2tft_SdMp3Play(int index);
    void Board2tft_SdMp3Stop(void);
    void Board2tft_SdMp3Next(void);
}
#include "lwip/ip4_addr.h"

#define TAG "WEB2TFT"

/* ── URL-decode helper ───────────────────────────────────────────── */
static void url_decode(char *s) {
    char *p = s, *q = s;
    while (*p) {
        if (*p == '%' && p[1] && p[2]) {
            char h[3] = {p[1], p[2], 0};
            *q++ = (char)strtol(h, NULL, 16);
            p += 3;
        } else if (*p == '+') {
            *q++ = ' '; p++;
        } else {
            *q++ = *p++;
        }
    }
    *q = '\0';
}

static esp_err_t get_param(httpd_req_t *req, const char *key, char *out, size_t out_sz) {
    size_t qlen = httpd_req_get_url_query_len(req) + 1;
    if (qlen <= 1) return ESP_FAIL;
    char *buf = (char*)malloc(qlen);
    if (!buf) return ESP_FAIL;
    esp_err_t err = ESP_FAIL;
    if (httpd_req_get_url_query_str(req, buf, qlen) == ESP_OK) {
        if (httpd_query_key_value(buf, key, out, out_sz) == ESP_OK) {
            url_decode(out);
            err = ESP_OK;
        }
    }
    free(buf);
    return err;
}

/* ── Trang HTML điều khiển chính ────────────────────────────────── */
static const char* HTML_PAGE =
"<!DOCTYPE html><html><head><meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>XingZhi 2.0 Control</title>"
"<style>"
"body{background:#0d1117;color:#c9d1d9;font-family:sans-serif;max-width:480px;margin:auto;padding:12px}"
"h2{color:#58a6ff;margin:8px 0}"
"h3{color:#3fb950;font-size:0.9em;margin:12px 0 6px}"
".card{background:#161b22;border-radius:10px;padding:12px;margin-bottom:12px}"
"input[type=text]{width:100%;box-sizing:border-box;background:#21262d;color:#c9d1d9;"
"border:1px solid #30363d;border-radius:6px;padding:8px;font-size:0.85em;margin-bottom:6px}"
".btn{background:#238636;color:#fff;border:none;border-radius:6px;padding:9px 14px;"
"font-size:0.85em;cursor:pointer;margin:3px 2px;width:calc(50% - 6px)}"
".btn:hover{background:#2ea043}"
".btn.red{background:#da3633}"
".btn.red:hover{background:#f85149}"
".btn.blue{background:#1f6feb}"
".btn.blue:hover{background:#388bfd}"
".btn.orange{background:#e36209}"
".status{background:#0d1117;border-radius:6px;padding:8px;font-size:0.8em;"
"color:#8b949e;margin-top:6px;min-height:24px}"
"#musicTitle{color:#f0883e;font-size:0.9em}"
"#musicArtist{color:#8b949e;font-size:0.8em}"
"#radioStatus{color:#3fb950;font-size:0.85em}"
".full{width:calc(100% - 4px)}"
"</style></head><body>"
"<h2>&#x1F916; XingZhi 2.0 Control</h2>"

/* ── Nhạc stream online ── */
"<div class='card'>"
"<h3>&#x1F3B5; Nh&#x1EA1;c online</h3>"
"<input type='text' id='songName' placeholder='T&#xEA;n b&#xE0;i h&#xE1;t...'>"
"<input type='text' id='artistName' placeholder='Ca s&#x129; (t&#xF9;y ch&#x1ECD;n)'>"
"<div style='display:flex'>"
"<button class='btn' onclick='playStream()'>&#x25B6; Ph&#xE1;t</button>"
"<button class='btn red' onclick='stopStream()'>&#x23F9; D&#x1EEB;ng</button>"
"</div>"
"<h3>&#x1F517; Ph&#xE1;t URL tr&#x1EF1;c ti&#x1EBF;p</h3>"
"<input type='text' id='directUrl' placeholder='http://... (MP3 stream URL)'>"
"<button class='btn full blue' onclick='playUrl()'>&#x25B6; Ph&#xE1;t URL</button>"
"<div class='status'><div id='musicTitle'>-</div><div id='musicArtist'></div>"
"<div id='musicStatus' style='color:#58a6ff;font-size:0.75em'></div></div>"
"<h3>&#x2699;&#xFE0F; Server nh&#x1EA1;c (l&#x01B0;u v&#xE0;o NVS)</h3>"
"<input type='text' id='serverUrl' placeholder='http://192.168.x.x:8001'>"
"<button class='btn full orange' onclick='saveServer()'>&#x1F4BE; L&#x01B0;u server</button>"
"<div id='serverStatus' class='status'></div>"
"</div>"

/* ── Radio ── */
"<div class='card'>"
"<h3>&#x1F4FB; Radio online</h3>"
"<select id='radioStation' style='width:100%;padding:8px;background:#21262d;color:#c9d1d9;"
"border:1px solid #30363d;border-radius:6px;margin-bottom:6px' id='radioStation'></select>"
"<div style='display:flex'>"
"<button class='btn' onclick='playRadio()'>&#x25B6; Ph&#xE1;t</button>"
"<button class='btn red' onclick='stopRadio()'>&#x23F9; D&#x1EEB;ng</button>"
"<button class='btn blue' onclick='nextRadio()'>&#x23ED;</button>"
"</div>"
"<div id='radioStatus' class='status'>-</div>"
"</div>"

/* ── Thời tiết ── */
"<div class='card'>"
"<h3>&#x1F326;&#xFE0F; Th&#x1EDD;i ti&#x1EBF;t</h3>"
"<input type='text' id='cityName' placeholder='Th&#xE0;nh ph&#x1ED1; (VD: Ha Noi)'>"
"<button class='btn full blue' onclick='setCity()'>&#x1F4CD; C&#x1EAD;p nh&#x1EAD;t v&#x1ECB; tr&#xED;</button>"
"<div id='weatherStatus' class='status'></div>"
"</div>"

/* ── Nhạc MP3 từ thẻ SD ── */
"<div class='card'>"
"<h3>&#x1F4BD; Nh&#x1EA1;c MP3 (th&#x1EBB; SD)</h3>"
"<select id='sdList' style='width:100%;padding:8px;background:#21262d;color:#c9d1d9;"
"border:1px solid #30363d;border-radius:6px;margin-bottom:6px'></select>"
"<div style='display:flex'>"
"<button class='btn' onclick='sdPlay()'>&#x25B6; Ph&#xE1;t</button>"
"<button class='btn red' onclick='sdStop()'>&#x23F9; D&#x1EEB;ng</button>"
"<button class='btn blue' onclick='sdNext()'>&#x23ED;</button>"
"</div>"
"<button class='btn full' style='background:#6e40c9' onclick='loadSd()'>&#x1F504; L&#xE0;m m&#x1EDB;i danh s&#xE1;ch</button>"
"<div id='sdStatus' class='status'></div>"
"<h3>&#x2B06;&#xFE0F; T&#x1EA3;i nh&#x1EA1;c l&#xEA;n th&#x1EBB; SD</h3>"
"<input type='file' id='sdFile' accept='.mp3' style='width:100%;color:#c9d1d9;margin-bottom:6px'>"
"<button class='btn full orange' onclick='sdUpload()'>&#x1F4E4; T&#x1EA3;i l&#xEA;n</button>"
"<div id='sdUpStatus' class='status'></div>"
"</div>"

/* ── Màn hình ── */
"<div class='card'>"
"<h3>&#x1F553; M&#xE0;n h&#xEC;nh</h3>"
"<button id='btnClock' class='btn full blue' onclick='toggleClock()'>&#x1F552; Hi&#x1EC7;n &#x111;&#x1ED3;ng h&#x1ED3;</button>"
"<div id='clockStatus' class='status'></div>"
"</div>"
;

static const char* HTML_SCRIPT =
"<script>"
/* Music */
"let pollT=null;"
"function playStream(){const s=document.getElementById('songName').value.trim();"
"const a=document.getElementById('artistName').value.trim();"
"if(!s){alert('Nhập tên bài hát!');return;}"
"document.getElementById('musicTitle').textContent='Đang tìm: '+s;"
"fetch('/stream_play?song='+encodeURIComponent(s)+'&artist='+encodeURIComponent(a))"
".then(r=>r.json()).then(d=>{"
"if(d.status==='ok'){startPoll();}else{document.getElementById('musicTitle').textContent='Lỗi: '+d.msg;}"
"});}"
"function stopStream(){fetch('/stream_stop');stopPoll();document.getElementById('musicTitle').textContent='-';}"
"function playUrl(){const u=document.getElementById('directUrl').value.trim();"
"if(!u)return;"
"fetch('/stream_url?url='+encodeURIComponent(u)).then(r=>r.json()).then(d=>{"
"if(d.status==='ok'){startPoll();}else{document.getElementById('musicTitle').textContent='Lỗi: '+d.msg;}});}"
"function saveServer(){const u=document.getElementById('serverUrl').value.trim();"
"if(!u)return;"
"fetch('/stream_server?url='+encodeURIComponent(u)).then(r=>r.json()).then(d=>{"
"document.getElementById('serverStatus').textContent=d.status==='ok'?'✅ Đã lưu: '+u:'❌ '+d.msg;});}"
"function startPoll(){stopPoll();pollT=setInterval(pollMusic,2000);}"
"function stopPoll(){if(pollT){clearInterval(pollT);pollT=null;}}"
"function pollMusic(){fetch('/stream_status').then(r=>r.json()).then(d=>{"
"document.getElementById('musicTitle').textContent=d.title||'-';"
"document.getElementById('musicArtist').textContent=d.artist||'';"
"document.getElementById('musicStatus').textContent=d.status||'';"
"if(d.state===0){stopPoll();}});}"
/* Radio */
"function loadStations(){fetch('/radio_list').then(r=>r.json()).then(d=>{"
"const sel=document.getElementById('radioStation');sel.innerHTML='';"
"(d.stations||[]).forEach((s,i)=>{"
"const o=document.createElement('option');o.value=i;o.textContent=s;sel.appendChild(o);});});}"
"function playRadio(){const i=document.getElementById('radioStation').value;"
"fetch('/radio_play?station='+i).then(r=>r.json()).then(d=>{"
"document.getElementById('radioStatus').textContent=d.status==='ok'?'▶ '+d.name:'❌';});}"
"function stopRadio(){fetch('/radio_stop').then(r=>r.json()).then(()=>{"
"document.getElementById('radioStatus').textContent='Đã dừng';});}"
"function nextRadio(){fetch('/radio_next').then(r=>r.json()).then(d=>{"
"document.getElementById('radioStatus').textContent='▶ '+d.name;});}"
/* Weather */
"function setCity(){const c=document.getElementById('cityName').value.trim();"
"if(!c)return;"
"fetch('/weather_city?city='+encodeURIComponent(c)).then(r=>r.json()).then(d=>{"
"document.getElementById('weatherStatus').textContent=d.status==='ok'?'✅ '+d.msg:'❌';});}"
/* Load initial */
"window.onload=function(){loadStations();"
"fetch('/stream_server').then(r=>r.json()).then(d=>{"
"if(d.url)document.getElementById('serverUrl').value=d.url;});"
"loadClockState();loadSd();};"
"document.getElementById('songName').addEventListener('keydown',e=>{if(e.key==='Enter')playStream();});"
/* Clock */
"function toggleClock(){fetch('/clock_toggle').then(r=>r.json()).then(d=>{"
"updateClockBtn(d.visible);});}"
"function loadClockState(){fetch('/clock_status').then(r=>r.json()).then(d=>{"
"updateClockBtn(d.visible);});}"
"function updateClockBtn(vis){"
"const b=document.getElementById('btnClock');"
"const s=document.getElementById('clockStatus');"
"if(vis){b.textContent='\\u23F9 Tắt đồng hồ';b.className='btn full red';"
"s.textContent='\\u23F0 Đồng hồ đang hiện';}"
"else{b.textContent='\\uD83D\\uDD52 Hiện đồng hồ';b.className='btn full blue';"
"s.textContent='';}"
"}"
/* SD MP3 */
"function loadSd(){fetch('/sd_list').then(r=>r.json()).then(d=>{"
"const sel=document.getElementById('sdList');sel.innerHTML='';"
"if(!d.mounted){document.getElementById('sdStatus').textContent='\\u274C Th\\u1ebb SD ch\\u01b0a g\\u1eafn';return;}"
"(d.files||[]).forEach((f,i)=>{const o=document.createElement('option');o.value=i;o.textContent=f;sel.appendChild(o);});"
"document.getElementById('sdStatus').textContent=(d.files||[]).length+' b\\u00e0i';});}"
"function sdPlay(){const i=document.getElementById('sdList').value;if(i==='')return;"
"fetch('/sd_play?index='+i).then(r=>r.json()).then(d=>{"
"document.getElementById('sdStatus').textContent=d.status==='ok'?'\\u25B6 '+d.name:'\\u274C';});}"
"function sdStop(){fetch('/sd_stop').then(()=>{document.getElementById('sdStatus').textContent='\\u0110\\u00e3 d\\u1eebng';});}"
"function sdNext(){fetch('/sd_next').then(r=>r.json()).then(d=>{document.getElementById('sdStatus').textContent='\\u23ED '+(d.name||'');});}"
"function sdUpload(){const f=document.getElementById('sdFile').files[0];"
"if(!f){alert('Ch\\u1ecdn file MP3!');return;}"
"document.getElementById('sdUpStatus').textContent='\\u0110ang t\\u1ea3i: '+f.name+' ...';"
"fetch('/sd_upload?name='+encodeURIComponent(f.name),{method:'POST',body:f}).then(r=>r.json()).then(d=>{"
"document.getElementById('sdUpStatus').textContent=d.status==='ok'?'\\u2705 Xong: '+f.name:'\\u274C '+(d.msg||'l\\u1ed7i');loadSd();})"
".catch(e=>{document.getElementById('sdUpStatus').textContent='\\u274C L\\u1ed7i t\\u1ea3i l\\u00ean';});}"
"</script></body></html>"
;

/* ── HTTP Handlers ──────────────────────────────────────────────── */

/* GET / — trang điều khiển */
static esp_err_t index_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr_chunk(req, HTML_PAGE);
    httpd_resp_sendstr_chunk(req, HTML_SCRIPT);
    httpd_resp_sendstr_chunk(req, NULL);
    return ESP_OK;
}

/* GET /stream_play?song=...&artist=... */
static esp_err_t stream_play_handler(httpd_req_t *req) {
    char song[128] = {0}, artist[64] = {0};
    get_param(req, "song",   song,   sizeof(song));
    get_param(req, "artist", artist, sizeof(artist));
    httpd_resp_set_type(req, "application/json");
    if (!strlen(song)) {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"msg\":\"missing song\"}");
        return ESP_OK;
    }
    // Trả response ngay, tìm kiếm trong background để tránh HTTP timeout
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");

    // Background task để search & play (FetchSongInfo có thể mất 5-15s).
    // Dùng PSRAM stack pin core 1 vì SRAM nội bộ rất ít (~7KB) — xTaskCreate
    // thường (SRAM) có thể fail alloc hoặc tràn stack khi bắt tay TLS.
    struct PlayArgs { char song[128]; char artist[64]; };
    auto* args = new PlayArgs{};
    strncpy(args->song,   song,   sizeof(args->song)   - 1);
    strncpy(args->artist, artist, sizeof(args->artist) - 1);

    static StackType_t*  s_bg_stack = nullptr;
    static StaticTask_t* s_bg_tcb   = nullptr;
    if (s_bg_stack) { heap_caps_free(s_bg_stack); s_bg_stack = nullptr; }
    if (s_bg_tcb)   { heap_caps_free(s_bg_tcb);   s_bg_tcb   = nullptr; }
    const size_t BG_STACK = 8192;
    s_bg_stack = (StackType_t*)heap_caps_malloc(BG_STACK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_bg_tcb   = (StaticTask_t*)heap_caps_malloc(sizeof(StaticTask_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!s_bg_stack || !s_bg_tcb) {
        ESP_LOGE(TAG, "stream_play: alloc bg task failed");
        if (s_bg_stack) { heap_caps_free(s_bg_stack); s_bg_stack = nullptr; }
        if (s_bg_tcb)   { heap_caps_free(s_bg_tcb);   s_bg_tcb   = nullptr; }
        delete args;
        return ESP_OK;
    }
    xTaskCreateStaticPinnedToCore([](void* arg) {
        auto* a = static_cast<PlayArgs*>(arg);
        StreamPlayer_SearchAndPlay(a->song, a->artist);
        delete a;
        vTaskDelete(nullptr);
    }, "stream_bg", BG_STACK, args, 4, s_bg_stack, s_bg_tcb, 1);

    return ESP_OK;
}

/* GET /stream_stop */
static esp_err_t stream_stop_handler(httpd_req_t *req) {
    StreamPlayer_Stop();
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

/* GET /stream_url?url=... — phát URL MP3 trực tiếp */
static esp_err_t stream_url_handler(httpd_req_t *req) {
    char url[512] = {0};
    get_param(req, "url", url, sizeof(url));
    httpd_resp_set_type(req, "application/json");
    if (!strlen(url)) {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"msg\":\"missing url\"}");
        return ESP_OK;
    }
    int ok = StreamPlayer_PlayDirectUrl(url);
    httpd_resp_sendstr(req, ok == 1 ? "{\"status\":\"ok\"}" : "{\"status\":\"error\",\"msg\":\"failed\"}");
    return ESP_OK;
}

/* GET /stream_status */
static esp_err_t stream_status_handler(httpd_req_t *req) {
    char buf[256];
    int state  = StreamPlayer_GetState();
    const char* title  = StreamPlayer_GetTitle();
    const char* artist = StreamPlayer_GetArtist();
    const char* status = StreamPlayer_GetStatusText();
    snprintf(buf, sizeof(buf),
        "{\"state\":%d,\"title\":\"%s\",\"artist\":\"%s\",\"status\":\"%s\"}",
        state,
        title  ? title  : "",
        artist ? artist : "",
        status ? status : "");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

/* GET /stream_server[?url=...] — lấy/lưu server URL */
static esp_err_t stream_server_handler(httpd_req_t *req) {
    char url[256] = {0};
    httpd_resp_set_type(req, "application/json");
    if (get_param(req, "url", url, sizeof(url)) != ESP_OK) {
        /* GET — trả về URL hiện tại */
        const char* cur = StreamPlayer_GetServerUrl();
        char buf[300];
        snprintf(buf, sizeof(buf), "{\"status\":\"ok\",\"url\":\"%s\"}", cur ? cur : "");
        httpd_resp_sendstr(req, buf);
        return ESP_OK;
    }
    StreamPlayer_SetServerUrl(url);  /* cũng lưu NVS bên trong */
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

/* GET /radio_list */
static esp_err_t radio_list_handler(httpd_req_t *req) {
    int count = RadioPlayer_GetStationCount();
    cJSON *root = cJSON_CreateObject();
    cJSON *arr  = cJSON_CreateArray();
    for (int i = 0; i < count; i++)
        cJSON_AddItemToArray(arr, cJSON_CreateString(RadioPlayer_GetStationName(i)));
    cJSON_AddItemToObject(root, "stations", arr);
    char *s = cJSON_PrintUnformatted(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, s ? s : "{}");
    cJSON_free(s);
    cJSON_Delete(root);
    return ESP_OK;
}

/* GET /radio_play?station=N */
static esp_err_t radio_play_handler(httpd_req_t *req) {
    char idx_s[8] = "0";
    get_param(req, "station", idx_s, sizeof(idx_s));
    int idx = atoi(idx_s);
    if (idx < 0 || idx >= RadioPlayer_GetStationCount()) idx = 0;
    char buf[128];
    httpd_resp_set_type(req, "application/json");
    if (RadioPlayer_PlayStation(idx)) {
        snprintf(buf, sizeof(buf), "{\"status\":\"ok\",\"name\":\"%s\"}",
                 RadioPlayer_GetStationName(idx));
    } else {
        snprintf(buf, sizeof(buf), "{\"status\":\"error\",\"name\":\"\"}");
    }
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

/* GET /radio_stop */
static esp_err_t radio_stop_handler(httpd_req_t *req) {
    RadioPlayer_Stop();
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

/* GET /radio_next */
static esp_err_t radio_next_handler(httpd_req_t *req) {
    RadioPlayer_Next();
    char buf[128];
    snprintf(buf, sizeof(buf), "{\"status\":\"ok\",\"name\":\"%s\"}",
             RadioPlayer_GetStationName(RadioPlayer_GetCurrentStation()));
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

/* GET /weather_city?city=... */
static esp_err_t weather_city_handler(httpd_req_t *req) {
    char city[64] = {0};
    get_param(req, "city", city, sizeof(city));
    httpd_resp_set_type(req, "application/json");
    if (!strlen(city)) {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"msg\":\"missing city\"}");
        return ESP_OK;
    }
    /* IP-based auto-locate or city name lookup */
    WeatherVn_SetLocation(0, 0, city);   /* lat/lon=0 → geocode từ tên */
    WeatherVn_Refresh();
    char buf[128];
    snprintf(buf, sizeof(buf), "{\"status\":\"ok\",\"msg\":\"Đã cập nhật: %s\"}", city);
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

/* ── Clock handlers ─────────────────────────────────────────────── */

static esp_err_t clock_toggle_handler(httpd_req_t *req) {
    Board2tft_ShowClock(-1);
    int vis = Board2tft_IsClockVisible();
    char buf[48];
    snprintf(buf, sizeof(buf), "{\"status\":\"ok\",\"visible\":%s}", vis ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

static esp_err_t clock_status_handler(httpd_req_t *req) {
    int vis = Board2tft_IsClockVisible();
    char buf[40];
    snprintf(buf, sizeof(buf), "{\"visible\":%s}", vis ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

/* ── SD MP3 handlers ────────────────────────────────────────────────────── */

/* GET /sd_list — danh sách bài MP3 trên thẻ SD */
static esp_err_t sd_list_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "application/json");
    cJSON *root = cJSON_CreateObject();
    int mounted = Board2tft_SdMounted();
    cJSON_AddBoolToObject(root, "mounted", mounted);
    cJSON *arr = cJSON_CreateArray();
    if (mounted) {
        int n = Board2tft_SdMp3Count();
        for (int i = 0; i < n && i < 300; i++)
            cJSON_AddItemToArray(arr, cJSON_CreateString(Board2tft_SdMp3Name(i)));
    }
    cJSON_AddItemToObject(root, "files", arr);
    char *s = cJSON_PrintUnformatted(root);
    httpd_resp_sendstr(req, s ? s : "{}");
    cJSON_free(s);
    cJSON_Delete(root);
    return ESP_OK;
}

/* GET /sd_play?index=N */
static esp_err_t sd_play_handler(httpd_req_t *req) {
    char idx_s[8] = "0";
    get_param(req, "index", idx_s, sizeof(idx_s));
    int idx = atoi(idx_s);
    Board2tft_SdMp3Play(idx);
    char buf[160];
    snprintf(buf, sizeof(buf), "{\"status\":\"ok\",\"name\":\"%s\"}", Board2tft_SdMp3Name(idx));
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

/* GET /sd_stop */
static esp_err_t sd_stop_handler(httpd_req_t *req) {
    Board2tft_SdMp3Stop();
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

/* GET /sd_next */
static esp_err_t sd_next_handler(httpd_req_t *req) {
    Board2tft_SdMp3Next();
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

/* POST /sd_upload?name=song.mp3 — body là dữ liệu file, ghi vào /sdcard */
static esp_err_t sd_upload_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "application/json");
    if (!Board2tft_SdMounted()) {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"msg\":\"SD chua gan\"}");
        return ESP_OK;
    }
    char name[128] = {0};
    if (get_param(req, "name", name, sizeof(name)) != ESP_OK || !strlen(name)) {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"msg\":\"thieu ten file\"}");
        return ESP_OK;
    }
    // Chỉ lấy phần tên file, chặn path traversal
    char* slash = strrchr(name, '/');
    char* bslash = strrchr(name, '\\');
    char* base = name;
    if (slash && slash + 1 > base) base = slash + 1;
    if (bslash && bslash + 1 > base) base = bslash + 1;

    char path[200];
    snprintf(path, sizeof(path), "/sdcard/%s", base);
    FILE* f = fopen(path, "wb");
    if (!f) {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"msg\":\"khong mo duoc file\"}");
        return ESP_OK;
    }

    char* buf = (char*)malloc(4096);
    if (!buf) { fclose(f); httpd_resp_sendstr(req, "{\"status\":\"error\",\"msg\":\"het ram\"}"); return ESP_OK; }
    int remaining = req->content_len;
    bool ok = true;
    while (remaining > 0) {
        int to_read = remaining > 4096 ? 4096 : remaining;
        int r = httpd_req_recv(req, buf, to_read);
        if (r <= 0) { ok = false; break; }
        if ((int)fwrite(buf, 1, r, f) != r) { ok = false; break; }
        remaining -= r;
    }
    free(buf);
    fclose(f);
    httpd_resp_sendstr(req, ok ? "{\"status\":\"ok\"}" : "{\"status\":\"error\",\"msg\":\"ghi loi\"}");
    return ESP_OK;
}

/* ── URI table ──────────────────────────────────────────────────── */
#define URI(path, fn) { .uri=(path), .method=HTTP_GET, .handler=(fn), .user_ctx=NULL }

static const httpd_uri_t uris[] = {
    URI("/",              index_handler),
    URI("/stream_play",   stream_play_handler),
    URI("/stream_stop",   stream_stop_handler),
    URI("/stream_url",    stream_url_handler),
    URI("/stream_status", stream_status_handler),
    URI("/stream_server", stream_server_handler),
    URI("/radio_list",    radio_list_handler),
    URI("/radio_play",    radio_play_handler),
    URI("/radio_stop",    radio_stop_handler),
    URI("/radio_next",    radio_next_handler),
    URI("/weather_city",  weather_city_handler),
    URI("/clock_toggle",  clock_toggle_handler),
    URI("/clock_status",  clock_status_handler),
    URI("/sd_list",       sd_list_handler),
    URI("/sd_play",       sd_play_handler),
    URI("/sd_stop",       sd_stop_handler),
    URI("/sd_next",       sd_next_handler),
    { .uri="/sd_upload", .method=HTTP_POST, .handler=sd_upload_handler, .user_ctx=NULL },
};

httpd_handle_t webserver_2tft_start(void) {
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_uri_handlers = 24;
    cfg.stack_size       = 8192;
    cfg.lru_purge_enable = true;

    httpd_handle_t server = NULL;
    if (httpd_start(&server, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start webserver");
        return NULL;
    }
    for (int i = 0; i < (int)(sizeof(uris)/sizeof(uris[0])); i++)
        httpd_register_uri_handler(server, &uris[i]);

    ESP_LOGI(TAG, "Webserver started (port 80)");
    return server;
}

void webserver_2tft_stop(httpd_handle_t server) {
    if (server) httpd_stop(server);
}
