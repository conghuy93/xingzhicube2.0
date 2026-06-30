/*
 * Otto Ninja Robot - ESP-IDF Version
 * Web Server Implementation
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/stat.h>
#include <dirent.h>
#include <time.h>
#include <math.h>
#include "esp_log.h"
#include "esp_http_server.h"
#include "webserver.h"
#include <cJSON.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "stream_player_c.h"
#include "mp3_player_c.h"
#include "bg_player_c.h"
#include "weather_vn.h"
#include "sync_control.h"

#include "linkdog_controller.h"

// Otto controller disabled — Linkdog replaces all Otto movements

// Action IDs for dog movements (must match otto_controller.cc)
#define DOG_ACTION_WALK        1
#define DOG_ACTION_WALK_BACK   2
#define DOG_ACTION_TURN_LEFT   3
#define DOG_ACTION_TURN_RIGHT  4
#define DOG_ACTION_SIT_DOWN    5
#define DOG_ACTION_LIE_DOWN    6
#define DOG_ACTION_JUMP        7
#define DOG_ACTION_BOW         8
#define DOG_ACTION_DANCE       9
#define DOG_ACTION_WAVE        10
#define DOG_ACTION_HOME        19
#define DOG_ACTION_DANCE4      11
#define DOG_ACTION_SWING        12
#define DOG_ACTION_STRETCH      13
#define DOG_ACTION_SCRATCH      14
#define DOG_ACTION_WAG_TAIL    22
#define DOG_ACTION_ROLL_OVER   23
#define DOG_ACTION_PLAY_DEAD   24
#define DOG_ACTION_SHAKE_PAW   25
#define DOG_ACTION_SIDESTEP    26
#define DOG_ACTION_PUSHUP      27
#define DOG_ACTION_BALANCE     28
#define DOG_ACTION_TOILET      29
#define DOG_ACTION_STAND_UP    30
#define DOG_ACTION_HEADSTAND   31

// Forward declarations for radio player C interface
void RadioPlayer_Init(void* audio_codec);
void RadioPlayer_Deinit(void);
int  RadioPlayer_PlayStation(int index);
void RadioPlayer_Stop(void);
void RadioPlayer_Next(void);
void RadioPlayer_Previous(void);
int  RadioPlayer_GetState(void);
int  RadioPlayer_GetCurrentStation(void);
const char* RadioPlayer_GetStationName(int index);
const char* RadioPlayer_GetStationDesc(int index);
int  RadioPlayer_GetStationCount(void);
void RadioPlayer_SetVolumeGain(float gain);
float RadioPlayer_GetVolumeGain(void);

// Radio states (must match RadioState enum in radio_player.h)
#define RADIO_STOPPED 0
#define RADIO_CONNECTING 1
#define RADIO_BUFFERING 2
#define RADIO_PLAYING 3
#define RADIO_ERROR 4

static const char *TAG = "webserver";

// Timing for auto-save
static uint32_t last_setting_change = 0;
static bool settings_changed = false;
#define SAVE_DELAY_MS 1000

// HTML Web UI (embedded)
static const char html_content[] = 
"<!DOCTYPE html>"
"<html>"
"<head>"
"<meta charset=\"UTF-8\">"
"<meta name=\"viewport\" content=\"width=device-width,initial-scale=1.0,maximum-scale=1.0,user-scalable=no\">"
"<title>miniZdogv2 Control</title>"
"<style>"
/* VoltAgent Design System — Abyss Black + Emerald Signal Green */
":root{"
  "--bg:#050507;--surface:#101010;--surface2:#161616;--border:#3d3a39;"
  "--text:#f2f2f2;--text2:#b8b3b0;--text3:#8b949e;"
  "--green:#00d992;--mint:#2fd6a1;--green-dim:rgba(0,217,146,0.12);"
  "--warn:#ffba00;--danger:#fb565b;--info:#4cb3d4;--purple:#818cf8;"
  "--r:8px;--r-sm:6px"
"}"
"*{margin:0;padding:0;box-sizing:border-box;-webkit-tap-highlight-color:transparent}"
"body{font-family:Inter,'Segoe UI',system-ui,Arial,sans-serif;background:var(--bg);color:var(--text);padding:10px;text-align:center;min-height:100vh;display:flex;flex-direction:column;justify-content:flex-start;overflow-x:hidden}"
"h1{margin:8px 0 12px;font-size:1.25em;font-family:system-ui,-apple-system,'Segoe UI',sans-serif;font-weight:400;letter-spacing:-0.4px;color:var(--green);text-shadow:0 0 14px rgba(0,217,146,0.35)}"
/* Tab bar */
".tabs{display:flex;flex-wrap:wrap;gap:3px;max-width:440px;margin:0 auto 10px;background:var(--surface2);border:1px solid #4a4744;border-radius:10px;padding:5px;box-shadow:0 2px 16px rgba(0,0,0,0.7),0 0 0 1px rgba(255,255,255,0.04)}"
".tab{flex:1;min-width:fit-content;padding:7px 8px;font-size:0.78em;font-weight:500;border:1px solid rgba(255,255,255,0.07);border-radius:var(--r-sm);cursor:pointer;color:var(--text2);background:rgba(255,255,255,0.04);transition:color .2s,border-color .2s,background .2s;white-space:nowrap}"
".tab:hover{color:var(--text);border-color:rgba(255,255,255,0.18);background:rgba(255,255,255,0.08)}"
".tab.active{background:rgba(0,217,146,0.13);color:var(--green);border-color:var(--green);box-shadow:0 0 10px rgba(0,217,146,0.28),inset 0 0 8px rgba(0,217,146,0.06)}"
".tab-content{display:none}"
".tab-content.active{display:block}"
/* Grid of action buttons */
".buttons{display:grid;grid-template-columns:1fr 1fr;gap:8px;max-width:400px;margin:8px auto;padding:0 10px}"
".btn{padding:10px 8px;font-size:0.85em;font-weight:500;border:1px solid var(--border);border-radius:var(--r);cursor:pointer;color:var(--text);background:var(--surface);touch-action:manipulation;min-height:40px;font-family:inherit;transition:all .15s}"
".btn:hover{border-color:var(--text3);color:var(--text)}"
/* Walk / Roll / direction buttons */
".btn-walk{border-color:var(--green);color:var(--mint);transition:all .15s}"
".btn-walk.active{background:var(--green-dim);box-shadow:0 0 14px rgba(0,217,146,0.3),inset 0 0 6px rgba(0,217,146,0.08);transform:scale(1.05);color:var(--green)}"
".btn-roll{border-color:var(--warn);color:var(--warn);transition:all .15s}"
".btn-roll.active{background:rgba(255,186,0,0.1);box-shadow:0 0 14px rgba(255,186,0,0.3);transform:scale(1.05)}"
".btn-left{border-color:var(--info);color:var(--info)}"
".btn-right{border-color:var(--purple);color:var(--purple)}"
/* Status values display */
".values{margin:5px;font-family:'SFMono-Regular',Menlo,Monaco,Consolas,monospace;font-size:0.8em;padding:5px 10px;background:var(--surface);border:1px solid var(--border);border-radius:var(--r-sm);display:inline-block;color:var(--mint)}"
/* Calibration / settings panels */
".calibration{max-width:500px;margin:10px auto;background:var(--surface);border:1px solid var(--border);padding:12px;border-radius:var(--r);max-height:60vh;overflow-y:auto;box-shadow:rgba(92,88,85,0.15) 0 0 15px}"
".calibration h2{font-size:0.95em;margin-bottom:8px;color:var(--mint);border-bottom:1px solid var(--border);padding-bottom:6px;font-family:system-ui,sans-serif;letter-spacing:-0.2px}"
".cal-section{margin-bottom:12px}"
".cal-section h3{font-size:0.85em;margin-bottom:5px;color:var(--warn)}"
".cal-item{margin-bottom:6px}"
".cal-item label{display:block;margin-bottom:2px;font-size:0.7em;color:var(--text3)}"
".cal-row{display:flex;gap:6px;align-items:center}"
".cal-row input[type=\"range\"]{flex:1;height:4px;background:var(--border);border-radius:3px;outline:none;accent-color:var(--green)}"
".cal-row input[type=\"range\"]::-webkit-slider-thumb{-webkit-appearance:none;width:16px;height:16px;background:var(--green);border-radius:50%;cursor:pointer;box-shadow:0 0 6px rgba(0,217,146,0.4)}"
".cal-value{min-width:32px;text-align:center;font-family:'SFMono-Regular',Menlo,Monaco,monospace;background:var(--bg);border:1px solid var(--border);padding:3px 4px;border-radius:4px;font-size:0.7em;color:var(--mint)}"
/* Apply/save buttons */
".btn-apply{width:100%;padding:10px;font-size:0.9em;font-weight:500;border:1px solid var(--green);border-radius:var(--r-sm);cursor:pointer;background:var(--green-dim);color:var(--mint);margin-top:8px;font-family:inherit;transition:all .2s}"
".btn-apply:hover{background:rgba(0,217,146,0.2);box-shadow:0 0 10px rgba(0,217,146,0.2)}"
".btn-apply:active{opacity:.8}"
/* State classes */
".btn.clicked{transform:scale(0.95);opacity:.7}"
".btn.success{border-color:var(--green)!important;color:var(--green)!important;transition:all .2s}"
"@keyframes pulse{0%{transform:scale(1)}50%{transform:scale(0.95)}100%{transform:scale(1)}}"
".btn.running{animation:pulse .5s infinite;opacity:.8}"
".led-mode-btn.active{box-shadow:0 0 10px rgba(0,217,146,0.4),inset 0 0 5px rgba(0,217,146,0.1);border-color:var(--green)!important;transform:scale(1.05)}"
/* Toggle switch */
".switch{position:relative;display:inline-block;width:50px;height:24px}"
".switch input{opacity:0;width:0;height:0}"
".slider{position:absolute;cursor:pointer;top:0;left:0;right:0;bottom:0;background-color:var(--border);transition:.3s;border-radius:24px}"
".slider:before{position:absolute;content:'';height:18px;width:18px;left:3px;bottom:3px;background-color:var(--text);transition:.3s;border-radius:50%}"
"input:checked+.slider{background-color:var(--green);box-shadow:0 0 8px rgba(0,217,146,0.4)}"
"input:checked+.slider:before{transform:translateX(26px)}"
/* Responsive */
"@media(max-width:480px){h1{font-size:1em}.btn{font-size:.78em;padding:8px 5px;min-height:35px}.tabs{gap:2px}.tab{padding:6px 4px;font-size:.72em}}"
"</style>"
"</head>"
"<body>"
"<h1>&#x1F43E; miniZdogv2</h1>"
"<div class=\"tabs\">"
"<button class=\"tab active\" data-tab=\"17\" onclick=\"switchTab(17)\">&#x1F579; &#x110;i&#x1EC1;u Khi&#x1EC3;n</button>"
"<button class=\"tab\" data-tab=\"12\" onclick=\"switchTab(12)\">&#x1F415; &#x110;K C&#x01A1; B&#x1EA3;n</button>"
"<button class=\"tab\" data-tab=\"2\" onclick=\"switchTab(2)\">⚙️ C&#xE0;i &#x110;&#x1EB7;t</button>"
"<button class=\"tab\" data-tab=\"3\" onclick=\"switchTab(3)\">&#x1F3B5; Nhạc</button>"
"<button class=\"tab\" data-tab=\"4\" onclick=\"switchTab(4)\">&#x1F4C2; SD Card</button>"
"<button class=\"tab\" data-tab=\"9\" onclick=\"switchTab(9)\">&#x1F5BC; Album</button>"
"<button class=\"tab\" data-tab=\"5\" onclick=\"switchTab(5)\">&#x1F4AC; Chat AI</button>"
"<button class=\"tab\" data-tab=\"6\" onclick=\"switchTab(6)\">⏰ Hẹn giờ</button>"
"<button class=\"tab\" data-tab=\"7\" onclick=\"switchTab(7)\">📻 Radio</button>"
"<button class=\"tab\" data-tab=\"10\" onclick=\"switchTab(10)\">&#x1F3AC; Video</button>"
"<button class=\"tab\" data-tab=\"11\" onclick=\"switchTab(11)\">&#x1F50A; &#xC2;m thanh</button>"
"<button class=\"tab\" data-tab=\"14\" onclick=\"switchTab(14)\" id=\"tab14btn\">&#x1F3AC; H&#x0110; 1</button>"
"<button class=\"tab\" data-tab=\"15\" onclick=\"switchTab(15)\" id=\"tab15btn\">&#x1F3AC; H&#x0110; 2</button>"
"<button class=\"tab\" data-tab=\"16\" onclick=\"switchTab(16)\" id=\"tab16btn\">&#x1F3AC; H&#x0110; 3</button>"
#ifdef CONFIG_XIAOZHI_ENABLE_FRIEND_CONNECT
"<button class=\"tab\" onclick=\"window.location.href='/friend'\">🤝 Kết Bạn</button>"
#endif
"<button class=\"tab\" onclick=\"window.location.href='/telegram'\">✈️ Telegram</button>"
"<button class=\"tab\" onclick=\"window.location.href='/moon'\">🌙 Moon</button>"
"</div>"
"<div id=\"tab3\" class=\"tab-content\">"
"<div class=\"calibration\" style=\"max-width:420px;margin:8px auto;background:#101010;border:2px solid #e91e63;padding:12px\">"
"<h2 style=\"color:#e91e63;font-size:1em;margin-bottom:10px\">&#x1F3B5; Stream Nhạc Online</h2>"
"<div style=\"display:flex;gap:6px;margin-bottom:10px\">"
"<input type=\"text\" id=\"musicSearch\" placeholder=\"Tên bài hát...\" style=\"flex:1;padding:10px;border:2px solid #3498db;border-radius:8px;background:#101010;color:#f2f2f2;font-size:0.9em\">"
"</div>"
"<div style=\"display:flex;gap:6px;margin-bottom:10px\">"
"<input type=\"text\" id=\"musicArtist\" placeholder=\"Ca sĩ (tuỳ chọn)...\" style=\"flex:1;padding:8px;border:2px solid #7f8c8d;border-radius:8px;background:#101010;color:#f2f2f2;font-size:0.85em\">"
"</div>"
"<div style=\"display:flex;gap:6px;margin-bottom:10px\">"
"<button class=\"btn\" style=\"background:#e91e63;flex:1;font-size:0.9em;padding:12px\" id=\"btnMusicPlay\">&#x1F50D; Tìm &amp; Phát</button>"
"<button class=\"btn\" style=\"background:#e74c3c;flex:1;font-size:0.9em;padding:12px\" id=\"btnMusicStop\">⏹ Dừng</button>"
"</div>"
"<div id=\"musicInfo\" style=\"background:#101010;border-radius:8px;padding:10px;margin-bottom:10px;min-height:60px\">"
"<div id=\"musicTitle\" style=\"color:#e91e63;font-size:0.95em;font-weight:bold;margin-bottom:4px\">Chưa phát nhạc</div>"
"<div id=\"musicArtistDisp\" style=\"color:#b8b3b0;font-size:0.8em;margin-bottom:4px\"></div>"
"<div id=\"musicStatus\" style=\"color:#3498db;font-size:0.75em\"></div>"
"<div id=\"musicTime\" style=\"color:#8b949e;font-size:0.7em;margin-top:4px\"></div>"
"</div>"
"<div id=\"lyricsBox\" style=\"background:#101010;border:1px solid #3498db;border-radius:8px;padding:10px;min-height:80px;max-height:200px;overflow-y:auto;text-align:center\">"
"<div id=\"lyricPrev\" style=\"color:#546e7a;font-size:0.75em;margin-bottom:6px\"></div>"
"<div id=\"lyricCurrent\" style=\"color:#e91e63;font-size:1em;font-weight:bold;margin-bottom:6px;text-shadow:0 0 10px rgba(233,30,99,0.3)\">♪ Lời bài hát ♪</div>"
"<div id=\"lyricNext\" style=\"color:#546e7a;font-size:0.75em\"></div>"
"</div>"
"<hr style=\"border:none;border-top:1px solid #34495e;margin:10px 0\">"
"<div style=\"display:flex;gap:6px;margin-bottom:8px\">"
"<input type=\"text\" id=\"streamUrlInput\" placeholder=\"&#x1F517; Dán link stream trực tiếp (http://...)\" style=\"flex:1;padding:10px;border:2px solid #e91e63;border-radius:8px;background:#101010;color:#f2f2f2;font-size:0.9em\">"
"</div>"
"<div style=\"display:flex;gap:6px;margin-bottom:10px\">"
"<button class=\"btn\" style=\"background:#e91e63;flex:1;font-size:0.9em;padding:12px\" id=\"btnStreamUrlPlay\">&#x25B6; Phát URL</button>"
"<button class=\"btn\" style=\"background:#e74c3c;flex:1;font-size:0.9em;padding:12px\" id=\"btnStreamUrlStop\">⏹ Dừng</button>"
"</div>"
"<div style=\"margin-top:10px;background:#101010;border-radius:8px;padding:10px\">"
"<label style=\"color:#2fd6a1;font-size:0.75em;display:block;margin-bottom:6px\">&#x1F310; Server 1:</label>"
"<div style=\"display:flex;gap:6px;margin-bottom:6px\">"
"<input type=\"text\" id=\"musicServerUrl\" placeholder=\"http://server1:port\" style=\"flex:1;padding:8px;border:2px solid #00d992;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.8em\">"
"<button class=\"btn\" style=\"background:#27ae60;font-size:0.8em;padding:8px 14px\" id=\"btnSetServer\">&#x2705; Chọn</button>"
"</div>"
"<label style=\"color:#9b59b6;font-size:0.75em;display:block;margin-bottom:6px\">&#x1F310; Server 2:</label>"
"<div style=\"display:flex;gap:6px;margin-bottom:6px\">"
"<input type=\"text\" id=\"musicServerUrl2\" placeholder=\"http://server2:port\" style=\"flex:1;padding:8px;border:2px solid #9b59b6;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.8em\">"
"<button class=\"btn\" style=\"background:#9b59b6;font-size:0.8em;padding:8px 14px\" id=\"btnSetServer2\">&#x2705; Chọn</button>"
"</div>"
"<div id=\"serverStatus\" style=\"color:#8b949e;font-size:0.65em\"></div>"
"<hr style=\"border:none;border-top:1px solid #34495e;margin:8px 0\">"
"<label style=\"color:#3498db;font-size:0.75em;display:block;margin-bottom:6px\">&#x1F4FA; Video Server (MiniTV):</label>"
"<div style=\"display:flex;gap:6px;margin-bottom:4px\">"
"<input type=\"text\" id=\"tvServerUrl\" placeholder=\"http://192.168.x.x:8888\" style=\"flex:1;padding:8px;border:2px solid #3498db;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.8em\">"
"<button class=\"btn\" style=\"background:#3498db;font-size:0.8em;padding:8px 14px\" id=\"btnSetTvServer\">&#x2705; L&#432;u</button>"
"</div>"
"<div id=\"tvServerStatus\" style=\"color:#8b949e;font-size:0.65em\">Ch&#432;a thi&#7871;t l&#7853;p (m&#7863;c &#273;&#7883;nh: http://192.168.0.216:8888)</div>"
"<hr style=\"border:none;border-top:1px solid #34495e;margin:8px 0\">"
"<label style=\"color:#27ae60;font-size:0.75em;display:block;margin-bottom:6px\">&#x1F50D; Serper API Keys (t&#236;m h&#236;nh + th&#244;ng tin):</label>"
"<input type=\"text\" id=\"serperKey\" placeholder=\"Serper Key 1 (ch&#237;nh)\" style=\"width:100%;box-sizing:border-box;padding:7px;border:2px solid #27ae60;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.8em;margin-bottom:4px\">"
"<input type=\"text\" id=\"serperKey2\" placeholder=\"Serper Key 2 (d&#7921; ph&#242;ng)\" style=\"width:100%;box-sizing:border-box;padding:7px;border:1px solid #27ae60;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.8em;margin-bottom:4px\">"
"<input type=\"text\" id=\"serperKey3\" placeholder=\"Serper Key 3 (d&#7921; ph&#242;ng)\" style=\"width:100%;box-sizing:border-box;padding:7px;border:1px solid #27ae60;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.8em;margin-bottom:4px\">"
"<button class=\"btn\" style=\"background:#27ae60;font-size:0.8em;padding:8px 14px;width:100%\" id=\"btnSetSerper\">&#x2705; L&#432;u Keys</button>"
"<div id=\"serperStatus\" style=\"color:#8b949e;font-size:0.65em;margin-top:4px\">Tr&#7889;ng: d&#249;ng ngu&#7891;n mi&#7877;n ph&#237;</div>"
"<hr style=\"border:none;border-top:1px solid #34495e;margin:8px 0\">"
"<label style=\"color:#e67e22;font-size:0.75em;display:block;margin-bottom:6px\">&#x1F9E0; Vai tr&#242; AI:</label>"
"<select id=\"aiRolePreset\" style=\"width:100%;padding:8px;border:2px solid #e67e22;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.8em;margin-bottom:4px\">"
"<option value=\"0\">&#x1F916; M&#7863;c &#273;&#7883;nh (miniZdog)</option>"
"<option value=\"1\">&#x1F4D0; Gia s&#432; To&#225;n ti&#7875;u h&#7885;c</option>"
"<option value=\"2\">&#x1F1EC;&#x1F1E7; Gia s&#432; Ti&#7871;ng Anh</option>"
"<option value=\"3\">&#x1F4D6; Ng&#432;&#7901;i k&#7875; chuy&#7879;n</option>"
"<option value=\"4\">&#x1F3AE; B&#7841;n ch&#417;i vui nh&#7897;n</option>"
"<option value=\"99\">&#x270F;&#xFE0F; T&#249;y ch&#7881;nh...</option>"
"</select>"
"<div id=\"aiRoleCustomBox\" style=\"display:none;margin-bottom:4px\">"
"<input type=\"text\" id=\"aiRoleCustom\" placeholder=\"Nh&#7853;p vai tr&#242; (t&#7889;i &#273;a 120 k\u00FD t\u1EF1)\" maxlength=\"120\" style=\"width:100%;box-sizing:border-box;padding:7px;border:1px solid #e67e22;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.8em\">"
"</div>"
"<button class=\"btn\" style=\"background:#e67e22;font-size:0.8em;padding:8px 14px;width:100%\" id=\"btnSetRole\">&#x2705; &#192;p d&#7909;ng vai tr&#242;</button>"
"<div id=\"aiRoleStatus\" style=\"color:#8b949e;font-size:0.65em;margin-top:4px\">Ch&#432;a thi&#7871;t l&#7853;p (m&#7863;c &#273;&#7883;nh)</div>"
"</div>"
"</div>"
"</div>"
"<div id=\"tab4\" class=\"tab-content\">"
"<div class=\"calibration\" style=\"max-width:420px;margin:8px auto;background:#101010;border:2px solid #ff9800;padding:12px\">"
"<h2 style=\"color:#ff9800;font-size:1em;margin-bottom:10px\">&#x1F4C2; Nhạc Thẻ Nhớ SD</h2>"
"<div id=\"sdStatus\" style=\"color:#8b949e;font-size:0.8em;margin-bottom:8px\">Đang tải...</div>"
"<div id=\"sdBrowser\" style=\"background:#101010;border-radius:8px;padding:8px;margin-bottom:10px;max-height:300px;overflow-y:auto\">"
"<div id=\"sdPath\" style=\"color:#ff9800;font-size:0.75em;margin-bottom:6px;font-family:monospace\">/sdcard</div>"
"<div id=\"sdFileList\" style=\"font-size:0.85em\"></div>"
"</div>"
"<div style=\"display:flex;gap:6px;margin-bottom:8px\">"
"<button class=\"btn\" style=\"background:#ff9800;flex:1;font-size:0.85em;padding:10px\" id=\"btnSdPlayAll\">▶️ Phát Tất Cả</button>"
"<button class=\"btn\" style=\"background:#e74c3c;flex:1;font-size:0.85em;padding:10px\" id=\"btnSdStop\">⏹ Dừng</button>"
"</div>"
"<div style=\"display:flex;gap:6px;margin-bottom:10px\">"
"<button class=\"btn\" style=\"background:#7f8c8d;flex:1;font-size:0.8em;padding:8px\" id=\"btnSdPrev\">⏮ Trước</button>"
"<button class=\"btn\" style=\"background:#3498db;flex:1;font-size:0.8em;padding:8px\" id=\"btnSdPause\">⏸ Tạm Dừng</button>"
"<button class=\"btn\" style=\"background:#7f8c8d;flex:1;font-size:0.8em;padding:8px\" id=\"btnSdNext\">Tiếp ⏭</button>"
"</div>"
"<div style=\"display:flex;gap:8px;margin-bottom:10px;align-items:center\">"
"<span style=\"color:#8b949e;font-size:0.8em\">&#x1F501; Lặp lại:</span>"
"<select id=\"sdRepeatMode\" style=\"flex:1;padding:6px;border:2px solid #9b59b6;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.8em\">"
"<option value=\"0\">Không lặp</option>"
"<option value=\"1\">Lặp 1 bài</option>"
"<option value=\"2\" selected>Lặp tất cả</option>"
"</select>"
"</div>"
"<div id=\"sdNowPlaying\" style=\"background:#101010;border-radius:8px;padding:10px;min-height:40px\">"
"<div id=\"sdTrackName\" style=\"color:#ff9800;font-size:0.9em;font-weight:bold\">Chưa phát</div>"
"<div id=\"sdTrackInfo\" style=\"color:#8b949e;font-size:0.75em;margin-top:4px\"></div>"
"</div>"
"<hr style=\"border-color:#34495e;margin:12px 0\">"
"<h3 style=\"color:#2ecc71;font-size:0.9em;margin-bottom:8px\">Upload MP3</h3>"
"<div id=\"sdDropZone\" style=\"border:2px dashed #7f8c8d;border-radius:8px;padding:12px;margin-bottom:8px;text-align:center;cursor:pointer;background:#101010;transition:all 0.3s\">"
"<div style=\"color:#8b949e;font-size:0.8em;margin-bottom:6px\">&#x1F4C1; Kéo thả file hoặc chọn file</div>"
"<input type=\"file\" id=\"sdFileInput\" accept=\".mp3,.wav,.ogg,.flac,.avi\" multiple style=\"width:100%;font-size:0.75em;color:#f2f2f2;background:#101010;border:1px solid #7f8c8d;border-radius:4px;padding:6px\">"
"</div>"
"<div id=\"sdFileListContainer\" style=\"display:none;background:#101010;border-radius:8px;padding:8px;margin-bottom:8px\">"
"<div style=\"display:flex;justify-content:space-between;align-items:center;margin-bottom:6px\">"
"<div id=\"sdFileCount\" style=\"color:#2ecc71;font-size:0.8em;font-weight:bold\">0 file</div>"
"<button onclick=\"sdClearFiles()\" style=\"background:#e74c3c;color:#fff;border:none;border-radius:4px;padding:4px 8px;font-size:0.7em;cursor:pointer\">Xóa tất cả</button>"
"</div>"
"<div id=\"sdFileItems\" style=\"max-height:150px;overflow-y:auto\"></div>"
"</div>"
"<button class=\"btn\" style=\"background:#2ecc71;width:100%;font-size:0.85em;padding:10px;margin-bottom:6px\" id=\"btnSdUpload\">Upload</button>"
"<div id=\"sdUploadProgress\" style=\"display:none;background:#101010;border-radius:8px;padding:8px;margin-bottom:8px\">"
"<div id=\"sdUploadText\" style=\"color:#2ecc71;font-size:0.8em;margin-bottom:4px\">Uploading...</div>"
"<div id=\"sdUploadTotal\" style=\"color:#8b949e;font-size:0.75em;margin-bottom:4px\">Tong: 0 / 0</div>"
"<div style=\"background:#161616;border-radius:3px;height:8px;overflow:hidden;margin-bottom:4px\">"
"<div id=\"sdUploadBarFile\" style=\"background:#3498db;height:100%;width:0%;transition:width 0.2s\"></div>"
"</div>"
"<div style=\"background:#161616;border-radius:3px;height:8px;overflow:hidden\">"
"<div id=\"sdUploadBar\" style=\"background:#2ecc71;height:100%;width:0%;transition:width 0.3s\"></div>"
"</div>"
"</div>"
"<hr style=\"border-color:#34495e;margin:8px 0\">"
"<button class=\"btn\" style=\"background:#c0392b;width:100%;font-size:0.8em;padding:8px\" id=\"btnSdDeleteFile\">Xoa file dang chon</button>"
"<div id=\"sdDeleteStatus\" style=\"color:#8b949e;font-size:0.75em;margin-top:4px\"></div>"
"<hr style=\"border-color:#34495e;margin:12px 0\">"
"<h3 style=\"color:#e74c3c;font-size:0.9em;margin-bottom:8px\">&#x1F3A4; Ghi Âm</h3>"
"<div style=\"display:flex;gap:6px;margin-bottom:8px;align-items:center\">"
"<button class=\"btn\" style=\"background:#e74c3c;flex:1;font-size:0.85em;padding:10px\" id=\"btnMicRecToggle\">&#x1F534; Bắt Đầu Ghi</button>"
"</div>"
"<div id=\"micRecStatus\" style=\"background:#101010;border-radius:8px;padding:10px;text-align:center;margin-bottom:8px\">"
"<div id=\"micRecIndicator\" style=\"color:#8b949e;font-size:0.9em\">Sẵn sàng ghi âm</div>"
"<div id=\"micRecTimer\" style=\"color:#e74c3c;font-size:1.4em;font-weight:bold;font-family:monospace;margin-top:4px;display:none\">00:00</div>"
"</div>"
"<div id=\"micRecList\" style=\"background:#101010;border-radius:8px;padding:8px;max-height:200px;overflow-y:auto\">"
"<div style=\"color:#8b949e;font-size:0.8em;text-align:center\">Chưa có bản ghi</div>"
"</div>"
"</div>"
"</div>"
"<div id=\"tab5\" class=\"tab-content\">"
"<div class=\"calibration\" style=\"max-width:600px;height:calc(100vh - 180px);display:flex;flex-direction:column;margin:8px auto;padding:0;overflow:hidden\">"
"<h2 style=\"color:#9b59b6;font-size:1em;padding:12px;margin:0;background:#101010;border-radius:8px 8px 0 0\">💬 Chat với AI</h2>"
"<div id=\"chatMessages\" style=\"flex:1;overflow-y:auto;padding:10px;background:#101010;display:flex;flex-direction:column;gap:8px\"></div>"
"<div style=\"padding:10px;background:#101010;border-radius:0 0 8px 8px\">"
"<div style=\"display:flex;gap:8px\">"
"<input type=\"text\" id=\"chatInput\" placeholder=\"Nhập tin nhắn...\" style=\"flex:1;padding:10px;border:2px solid #9b59b6;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.9em\" onkeypress=\"if(event.key==='Enter')sendChatMessage()\">"
"<button class=\"btn\" style=\"background:#9b59b6;padding:10px 20px;font-size:0.9em\" onclick=\"sendChatMessage()\">📤 Gửi</button>"
"</div>"
"<div id=\"chatStatus\" style=\"color:#8b949e;font-size:0.75em;margin-top:6px;text-align:center\"></div>"
"</div>"
"</div>"
"</div>"
"<div id=\"tab6\" class=\"tab-content\">"
"<div class=\"calibration\" style=\"max-width:600px;margin:8px auto;padding:0\">"
"<h2 style=\"color:#e67e22;font-size:1em;padding:12px;margin:0;background:#101010;border-radius:8px 8px 0 0\">⏰ Báo thức & Hẹn giờ gửi tin</h2>"
"<div style=\"padding:12px;background:#101010;border-radius:0 0 8px 8px\">"
"<div style=\"margin-bottom:16px\">"
"<h3 style=\"color:#e67e22;font-size:0.9em;margin-bottom:8px\">🔔 Thêm Báo thức</h3>"
"<div style=\"display:flex;gap:6px;align-items:center;margin-bottom:6px;flex-wrap:wrap\">"
"<input type=\"time\" id=\"alarmTime\" style=\"padding:8px;border:2px solid #e67e22;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.9em\">"
"<select id=\"alarmRepeat\" style=\"padding:8px;border:2px solid #e67e22;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.8em\">"
"<option value=\"once\">Một lần</option>"
"<option value=\"daily\">Hàng ngày</option>"
"<option value=\"weekday\">Thứ 2-6</option>"
"<option value=\"weekend\">T7-CN</option>"
"</select>"
"</div>"
"<div style=\"margin-bottom:6px\">"
"<label style=\"color:#8b949e;font-size:0.8em\">Nhạc báo thức (từ thẻ nhớ):</label>"
"<select id=\"alarmMusic\" style=\"width:100%;padding:8px;border:2px solid #e67e22;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.8em;margin-top:4px\">"
"<option value=\"\">⏳ Đang tải danh sách...</option>"
"</select>"
"</div>"
"<button class=\"btn\" style=\"background:#e67e22;width:100%;padding:10px;font-size:0.85em\" onclick=\"addAlarm()\">➕ Thêm báo thức</button>"
"</div>"
"<hr style=\"border-color:#34495e;margin:12px 0\">"
"<div style=\"margin-bottom:16px\">"
"<h3 style=\"color:#3498db;font-size:0.9em;margin-bottom:8px\">📨 Thêm Hẹn giờ gửi tin</h3>"
"<div style=\"display:flex;gap:6px;align-items:center;margin-bottom:6px;flex-wrap:wrap\">"
"<input type=\"time\" id=\"schedTime\" style=\"padding:8px;border:2px solid #3498db;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.9em\">"
"<select id=\"schedRepeat\" style=\"padding:8px;border:2px solid #3498db;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.8em\">"
"<option value=\"once\">Một lần</option>"
"<option value=\"daily\">Hàng ngày</option>"
"<option value=\"weekday\">Thứ 2-6</option>"
"<option value=\"weekend\">T7-CN</option>"
"</select>"
"</div>"
"<div style=\"margin-bottom:6px\">"
"<label style=\"color:#8b949e;font-size:0.8em\">Tin nhắn gửi cho AI:</label>"
"<input type=\"text\" id=\"schedMessage\" placeholder=\"VD: Nhắc tôi uống thuốc...\" style=\"width:100%;padding:8px;border:2px solid #3498db;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.85em;margin-top:4px;box-sizing:border-box\">"
"</div>"
"<button class=\"btn\" style=\"background:#3498db;width:100%;padding:10px;font-size:0.85em\" onclick=\"addSchedule()\">➕ Thêm hẹn giờ gửi tin</button>"
"</div>"
"<hr style=\"border-color:#34495e;margin:12px 0\">"
"<div>"
"<h3 style=\"color:#2ecc71;font-size:0.9em;margin-bottom:8px\">📋 Danh sách hẹn giờ</h3>"
"<div id=\"alarmList\" style=\"min-height:60px;color:#8b949e;font-size:0.85em\">Chưa có hẹn giờ nào</div>"
"</div>"
"<div id=\"alarmStatus\" style=\"color:#2ecc71;font-size:0.8em;margin-top:8px;text-align:center\"></div>"
"</div>"
"</div>"
"</div>"
"<div id=\"tab7\" class=\"tab-content\">"
"<div class=\"calibration\" style=\"max-width:420px;margin:8px auto;background:#101010;border:2px solid #e74c3c;padding:12px\">"
"<h2 style=\"color:#e74c3c;font-size:1em;margin-bottom:10px\">📻 Radio Việt Nam Online</h2>"
"<div id=\"radioStation\" style=\"background:#101010;border-radius:8px;padding:12px;margin-bottom:10px;text-align:center\">"
"<div id=\"radioStationName\" style=\"color:#e74c3c;font-size:1.1em;font-weight:bold;margin-bottom:6px\">Chưa phát radio</div>"
"<div id=\"radioState\" style=\"color:#3498db;font-size:0.8em;margin-bottom:8px\">⏹ Dừng</div>"
"<div style=\"display:flex;gap:6px;align-items:center;justify-content:center\">"
"<label style=\"color:#8b949e;font-size:0.8em\">🔊 Volume:</label>"
"<input type=\"range\" id=\"radioVolume\" min=\"0.5\" max=\"8\" step=\"0.5\" value=\"2\" style=\"flex:1;max-width:150px\">"
"<span id=\"radioVolVal\" style=\"color:#f2f2f2;font-size:0.9em;font-weight:bold;min-width:35px\">2.0x</span>"
"</div>"
"</div>"
"<div style=\"display:flex;gap:6px;margin-bottom:10px\">"
"<button class=\"btn\" style=\"background:#e74c3c;flex:1;font-size:0.9em;padding:12px\" id=\"btnRadioPlay\">▶️ Phát</button>"
"<button class=\"btn\" style=\"background:#95a5a6;flex:1;font-size:0.9em;padding:12px\" id=\"btnRadioStop\">⏹ Dừng</button>"
"</div>"
"<div style=\"display:flex;gap:6px;margin-bottom:10px\">"
"<button class=\"btn\" style=\"background:#7f8c8d;flex:1;font-size:0.85em;padding:10px\" id=\"btnRadioPrev\">⏮ Trước</button>"
"<button class=\"btn\" style=\"background:#7f8c8d;flex:1;font-size:0.85em;padding:10px\" id=\"btnRadioNext\">Tiếp ⏭</button>"
"</div>"
"<div style=\"background:#101010;border-radius:8px;padding:8px;max-height:300px;overflow-y:auto\">"
"<h3 style=\"color:#e74c3c;font-size:0.9em;margin-bottom:8px\">&#x1F4FB; Danh s&#225;ch &#273;&#224;i</h3>"
"<div id=\"radioStations\" style=\"font-size:0.85em\">&#272;ang t&#7843;i...</div>"
"</div>"
"<hr style=\"border:none;border-top:1px solid #34495e;margin:10px 0\">"
"<details style=\"background:#0a0a0a;border:1px solid #e74c3c;border-radius:6px;padding:8px\">"
"<summary style=\"color:#e74c3c;font-size:0.85em;cursor:pointer;font-weight:bold\">&#x2699;&#xFE0F; Ch&#7881;nh s&#7917;a danh s&#225;ch &#273;&#224;i radio</summary>"
"<div style=\"margin-top:10px\">"
"<div id=\"radioEditor\" style=\"max-height:400px;overflow-y:auto\"></div>"
"<div style=\"display:flex;gap:6px;margin-top:8px\">"
"<button class=\"btn\" style=\"background:#27ae60;flex:1;font-size:0.8em;padding:8px\" id=\"btnRadioAdd\">&#x2795; Th&#234;m &#273;&#224;i</button>"
"<button class=\"btn\" style=\"background:#3498db;flex:1;font-size:0.8em;padding:8px\" id=\"btnRadioSave\">&#x1F4BE; L&#432;u danh s&#225;ch</button>"
"<button class=\"btn\" style=\"background:#7f8c8d;flex:1;font-size:0.8em;padding:8px\" id=\"btnRadioReset\">&#x1F504; M&#7863;c &#273;&#7883;nh</button>"
"</div>"
"<div id=\"radioEditStatus\" style=\"color:#8b949e;font-size:0.7em;margin-top:6px\"></div>"
"</div>"
"</details>"
"</div>"
"</div>"
"<div id=\"tab9\" class=\"tab-content\">"
"<div class=\"calibration\" style=\"max-width:450px;margin:8px auto;background:#101010;border:2px solid #00d992;padding:12px\">"
"<h2 style=\"color:#2fd6a1;font-size:1em;margin-bottom:10px\">&#x1F5BC; Album &#x1EA2;nh SD Card</h2>"
"<div id=\"albumStatus\" style=\"color:#8b949e;font-size:0.8em;margin-bottom:8px\">&#x1F4C2; /sdcard</div>"
"<div style=\"display:flex;gap:6px;margin-bottom:8px;flex-wrap:wrap;align-items:center\">"
"<button class=\"btn\" id=\"btnAlbumBack\" style=\"background:#7f8c8d;font-size:0.8em;padding:6px 10px\">&#x25C0; L&#xEA;n</button>"
"<button class=\"btn\" id=\"btnAlbumRefresh\" style=\"background:#16a085;font-size:0.8em;padding:6px 10px\">&#x1F504;</button>"
"<select id=\"albumInterval\" style=\"background:#101010;color:#f2f2f2;border:1px solid #16a085;border-radius:6px;padding:5px;font-size:0.8em\"><option value=\"2000\">2s</option><option value=\"3000\" selected>3s</option><option value=\"5000\">5s</option><option value=\"10000\">10s</option></select>"
"<button class=\"btn\" id=\"btnAlbumSlideshow\" style=\"background:#3498db;font-size:0.8em;padding:6px 10px\">&#x25B6; Chi&#x1EBF;u</button>"
"<button class=\"btn\" id=\"btnAlbumSlideshowStop\" style=\"background:#e74c3c;font-size:0.8em;padding:6px 10px;display:none\">&#x23F9;</button>"
"</div>"
"<div style=\"display:flex;gap:6px;margin-bottom:8px;flex-wrap:wrap;align-items:center\">"
"<span style=\"color:#e67e22;font-size:0.75em;white-space:nowrap\">&#x1F4FA; ESP32:</span>"
"<button class=\"btn\" id=\"btnAlbumToDisplay\" style=\"background:#e67e22;font-size:0.8em;padding:5px 9px\" title=\"Chi&#x1EBF;u tr&#xEA;n m&#xE0;n h&#xEC;nh ESP32\">&#x25B6; B&#x1EAF;t</button>"
"<button class=\"btn\" id=\"btnAlbumDispPrev\" style=\"background:#101010;font-size:0.8em;padding:5px 9px\">&#x23EE;</button>"
"<button class=\"btn\" id=\"btnAlbumDispNext\" style=\"background:#101010;font-size:0.8em;padding:5px 9px\">&#x23ED;</button>"
"<button class=\"btn\" id=\"btnAlbumDispStop\" style=\"background:#7f8c8d;font-size:0.8em;padding:5px 9px\">&#x23F9; D&#x1EEB;ng</button>"
"<span id=\"albumDispStatus\" style=\"color:#b8b3b0;font-size:0.75em\"></span>"
"<div style=\"margin-bottom:10px\">"
"<input type=\"file\" id=\"albumFileInput\" accept=\"image/jpeg,image/png,image/bmp,image/gif\" multiple style=\"display:none\">"
"<button class=\"btn\" id=\"btnAlbumUpload\" style=\"background:#8e44ad;font-size:0.8em;padding:6px;width:100%\">&#x1F4E4; T&#x1EA3;i &#x1EA3;nh l&#xEA;n</button>"
"</div>"
"<div id=\"albumUploadProgress\" style=\"display:none;margin-bottom:8px\">"
"<div style=\"color:#b8b3b0;font-size:0.75em\">&#x23F3; <span id=\"albumUploadName\"></span></div>"
"<div style=\"background:#101010;border-radius:4px;height:6px;margin-top:3px\"><div id=\"albumUploadBar\" style=\"background:#27ae60;height:100%;border-radius:4px;width:0%;transition:width 0.2s\"></div></div>"
"</div>"
"<div id=\"albumGrid\" style=\"display:grid;grid-template-columns:repeat(3,1fr);gap:6px\">"
"<div style=\"color:#8b949e;grid-column:1/-1;text-align:center;padding:20px\">&#x23F3; &#x110;ang t&#x1EA3;i...</div>"
"</div>"
"</div>"
"</div>"
"</div>"
"<div id=\"tab10\" class=\"tab-content\">"
"<div class=\"calibration\" style=\"max-width:450px;margin:8px auto;background:#101010;border:2px solid #9b59b6;padding:12px\">"
"<h2 style=\"color:#9b59b6;font-size:1em;margin-bottom:10px\">&#x1F3AC; Qu&#x1EA3;n l&#xFD; Video AVI</h2>"
"<div id=\"aviStatus\" style=\"color:#8b949e;font-size:0.8em;margin-bottom:8px\">&#x23F3; &#x110;ang t&#x1EA3;i...</div>"
"<div style=\"background:#101010;border-radius:8px;padding:8px;margin-bottom:10px;max-height:300px;overflow-y:auto\">"
"<div id=\"aviFileList\" style=\"font-size:0.85em\"><div style=\"color:#8b949e;text-align:center;padding:20px\">&#x23F3; &#x110;ang t&#x1EA3;i...</div></div>"
"</div>"
"<div style=\"display:flex;gap:6px;margin-bottom:10px\">"
"<button class=\"btn\" style=\"background:#9b59b6;flex:1;font-size:0.85em;padding:10px\" id=\"btnAviPlay\">&#x25B6; Ph&#xE1;t video</button>"
"<button class=\"btn\" style=\"background:#e74c3c;flex:1;font-size:0.85em;padding:10px\" id=\"btnAviDelete\">&#x1F5D1; X&#xF3;a file</button>"
"</div>"
"<hr style=\"border-color:#34495e;margin:10px 0\">"
"<h3 style=\"color:#9b59b6;font-size:0.9em;margin-bottom:8px\">&#x1F4E4; T&#x1EA3;i AVI l&#xEA;n SD card</h3>"
"<div style=\"border:2px dashed #7f8c8d;border-radius:8px;padding:10px;margin-bottom:8px;background:#101010\">"
"<input type=\"file\" id=\"aviFileInput\" accept=\".avi,video/avi,video/x-msvideo\" multiple style=\"width:100%;font-size:0.75em;color:#f2f2f2;background:#101010;border:1px solid #7f8c8d;border-radius:4px;padding:6px\">"
"</div>"
"<button class=\"btn\" style=\"background:#9b59b6;width:100%;font-size:0.85em;padding:10px;margin-bottom:6px\" id=\"btnAviUpload\">&#x2B06; Upload AVI</button>"
"<div id=\"aviUploadProgress\" style=\"display:none;background:#101010;border-radius:8px;padding:8px;margin-bottom:8px\">"
"<div id=\"aviUploadText\" style=\"color:#9b59b6;font-size:0.8em;margin-bottom:4px\">Uploading...</div>"
"<div style=\"background:#161616;border-radius:3px;height:8px;overflow:hidden\">"
"<div id=\"aviUploadBar\" style=\"background:#9b59b6;height:100%;width:0%;transition:width 0.3s\"></div>"
"</div>"
"</div>"
"<div id=\"aviDeleteStatus\" style=\"color:#8b949e;font-size:0.75em;margin-top:4px\"></div>"
"</div>"
"</div>"
"<div id=\"tab11\" class=\"tab-content\">"
"<div class=\"calibration\" style=\"max-width:450px;margin:8px auto;background:#101010;border:2px solid #1abc9c;padding:12px\">"
"<h2 style=\"color:#1abc9c;font-size:1em;margin-bottom:10px\">&#x1F50A; Qu&#x1EA3;n l&#xFD; &#xC2;m thanh</h2>"
"<div id=\"audioStatus\" style=\"color:#8b949e;font-size:0.8em;margin-bottom:8px\">&#x23F3; &#x110;ang t&#x1EA3;i...</div>"
"<div style=\"background:#101010;border-radius:8px;padding:8px;margin-bottom:10px;max-height:300px;overflow-y:auto\">"
"<div id=\"audioFileList\" style=\"font-size:0.85em\"><div style=\"color:#8b949e;text-align:center;padding:20px\">&#x23F3; &#x110;ang t&#x1EA3;i...</div></div>"
"</div>"
"<div style=\"display:flex;gap:6px;margin-bottom:10px\">"
"<button class=\"btn\" style=\"background:#1abc9c;flex:1;font-size:0.85em;padding:10px\" id=\"btnAudioPlay\">&#x25B6; Ph&#xE1;t</button>"
"<button class=\"btn\" style=\"background:#e74c3c;flex:1;font-size:0.85em;padding:10px\" id=\"btnAudioDelete\">&#x1F5D1; X&#xF3;a file</button>"
"</div>"
"<hr style=\"border-color:#34495e;margin:10px 0\">"
"<h3 style=\"color:#1abc9c;font-size:0.9em;margin-bottom:8px\">&#x1F4E4; T&#x1EA3;i &#xE2;m thanh l&#xEA;n SD card</h3>"
"<div style=\"display:flex;gap:8px;margin-bottom:8px\">"
"<select id=\"audioUploadType\" style=\"background:#101010;color:#f2f2f2;border:1px solid #1abc9c;border-radius:6px;padding:6px;font-size:0.8em\">"
"<option value=\"mp3\">&#x1F3B5; MP3</option>"
"<option value=\"ogg\">&#x1F509; OGG</option>"
"<option value=\"wav\">&#x1F3B6; WAV</option>"
"<option value=\"avi\">&#x1F3AC; AVI</option>"
"</select>"
"<div style=\"flex:1;border:2px dashed #7f8c8d;border-radius:8px;padding:6px;background:#101010\">"
"<input type=\"file\" id=\"audioFileInput\" accept=\".mp3,.ogg,.wav,.avi\" multiple style=\"width:100%;font-size:0.75em;color:#f2f2f2\">"
"</div>"
"</div>"
"<button class=\"btn\" style=\"background:#1abc9c;width:100%;font-size:0.85em;padding:10px;margin-bottom:6px\" id=\"btnAudioUpload\">&#x2B06; Upload &#xC2;m thanh</button>"
"<div id=\"audioUploadProgress\" style=\"display:none;background:#101010;border-radius:8px;padding:8px;margin-bottom:8px\">"
"<div id=\"audioUploadText\" style=\"color:#1abc9c;font-size:0.8em;margin-bottom:4px\">Uploading...</div>"
"<div style=\"background:#161616;border-radius:3px;height:8px;overflow:hidden\">"
"<div id=\"audioUploadBar\" style=\"background:#1abc9c;height:100%;width:0%;transition:width 0.3s\"></div>"
"</div>"
"</div>"
"<div id=\"audioDeleteStatus\" style=\"color:#8b949e;font-size:0.75em;margin-top:4px\"></div>"
"</div>"
"</div>"
"<div id=\"tab14\" class=\"tab-content\">"
"<div class=\"calibration\" style=\"max-width:450px;margin:8px auto;background:#101010;border:2px solid #e74c3c;padding:12px\">"
"<h2 style=\"color:#e74c3c;font-size:1em;margin-bottom:4px\">&#x1F3AC; H&#xE0;nh &#x110;&#x1ED9;ng 1 &mdash; Ghi &amp; Ph&#xE1;t</h2>"
"<p style=\"color:#2fd6a1;font-size:0.72em;margin-bottom:4px\">AI s&#x1EBD; d&#xF9;ng <b>action1</b> khi b&#x1EA1;n y&#xEA;u c&#x1EA7;u nh&#x1EA3;y/m&#xFA;a.</p>"
"<p style=\"color:#8b949e;font-size:0.72em;margin-bottom:8px\">Nh&#x1EA5;n <b style=\"color:#e74c3c\">&#x23FA; Ghi</b> &#x2192; click c&#xE1;c n&#xFA;t h&#xE0;nh &#x111;&#x1ED9;ng &#x2192; nh&#x1EA5;n <b>&#x23F9; K&#x1EBF;t Th&#xFA;c</b>. Th&#x1EDDi gian gi&#x1EEF;a 2 click l&#xE0; duration. Sau &#x111;&#xF3; nh&#x1EA5;n <b style=\"color:#2fd6a1\">&#x25B6; Ph&#xE1;t l&#x1EA1;i</b>.</p>"
"<div style=\"display:flex;gap:6px;flex-wrap:wrap;margin-bottom:10px\">"
"<button id=\"recBtn\" class=\"btn\" style=\"background:#e74c3c;flex:1;padding:10px;font-size:0.88em\" onclick=\"recToggle()\">&#x23FA; Ghi</button>"
"<button class=\"btn\" style=\"background:#27ae60;flex:1;padding:10px;font-size:0.88em\" onclick=\"recPlay()\">&#x25B6; Ph&#xE1;t l&#x1EA1;i</button>"
"<button class=\"btn\" style=\"background:#f39c12;flex:1;padding:10px;font-size:0.88em\" onclick=\"recStop()\">&#x23F8; D&#x1EEB;ng Ph&#xE1;t</button>"
"<button class=\"btn\" style=\"background:#7f8c8d;flex:1;padding:10px;font-size:0.88em\" onclick=\"recClear()\">&#x1F5D1; X&#xF3;a</button>"
"</div>"
"<div style=\"display:flex;gap:6px;flex-wrap:wrap;margin-bottom:10px\">"
"<button class=\"btn\" style=\"background:#2980b9;flex:1;padding:9px;font-size:0.82em\" onclick=\"recSaveNVS()\">&#x1F4BE; L&#x01B0;u NVS</button>"
"<button class=\"btn\" style=\"background:#8e44ad;flex:1;padding:9px;font-size:0.82em\" onclick=\"recExport()\">&#x1F4E5; Xu&#x1EA5;t JSON</button>"
"<button class=\"btn\" style=\"background:#16a085;flex:1;padding:9px;font-size:0.82em\" onclick=\"recImport()\">&#x1F4C2; Nh&#x1EADp JSON</button>"
"</div>"
"<div id=\"recStatus\" style=\"color:#1abc9c;font-size:0.82em;text-align:center;margin-bottom:10px;background:#0d1f2d;padding:6px;border-radius:4px;min-height:28px\">Tr&#x1ED1;ng &#x2014; ch&#x01B0;a c&#xF3; b&#x01B0;&#x1EDB;c n&#xE0;o</div>"
"<div style=\"color:#f2f2f2;font-size:0.75em;margin-bottom:4px\">H&#xE0;nh &#x111;&#x1ED9;ng (t&#x1ED1;c &#x111;&#x1ED9; l&#x1EA5;y t&#x1EEB; thanh tr&#x01B0;&#x1EE3;t tr&#xEA;n tab &#x110;i&#x1EC1;u Khi&#x1EC3;n 1):</div>"
"<div style=\"display:grid;grid-template-columns:repeat(3,1fr);gap:5px;margin-bottom:6px\">"
"<button class=\"btn\" style=\"background:#27ae60;font-size:0.78em;padding:9px\" onclick=\"recAction('forward','&#x1F43E; Ti&#x1EBF;n')\">&#x1F43E; Ti&#x1EBF;n</button>"
"<button class=\"btn\" style=\"background:#e67e22;font-size:0.78em;padding:9px\" onclick=\"recAction('backward','&#x1F43E; L&#xF9;i')\">&#x1F43E; L&#xF9;i</button>"
"<button class=\"btn\" style=\"background:#2980b9;font-size:0.78em;padding:9px\" onclick=\"recAction('left','&#x2B05; Tr&#xE1;i')\">&#x2B05; Tr&#xE1;i</button>"
"<button class=\"btn\" style=\"background:#8e44ad;font-size:0.78em;padding:9px\" onclick=\"recAction('right','Ph&#x1EA3;i &#x27A1;')\">Ph&#x1EA3;i &#x27A1;</button>"
"<button class=\"btn\" style=\"background:#e74c3c;font-size:0.78em;padding:9px\" onclick=\"recAction('standup','&#x1F415; &#x110;&#x1EE9;ng')\">&#x1F415; &#x110;&#x1EE9;ng</button>"
"<button class=\"btn\" style=\"background:#7f8c8d;font-size:0.78em;padding:9px\" onclick=\"recAction('getdown','&#x1F4A4; N&#x1EB1;m')\">&#x1F4A4; N&#x1EB1;m</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recAction('sitdown','&#x1F43E; Ng&#x1ED3;i')\">&#x1F43E; Ng&#x1ED3;i</button>"
"<button class=\"btn\" style=\"background:#27ae60;font-size:0.78em;padding:9px\" onclick=\"recAction('stretch','&#x1F3CB; V&#x01B0;&#x01A1;n Vai')\">&#x1F3CB; V&#x01B0;&#x01A1;n Vai</button>"
"<button class=\"btn\" style=\"background:#1abc9c;font-size:0.78em;padding:9px\" onclick=\"recAction('handshake','&#x1F91D; B&#x1EAF;t Tay')\">&#x1F91D; B&#x1EAF;t Tay</button>"
"<button class=\"btn\" style=\"background:#16a085;font-size:0.78em;padding:9px\" onclick=\"recAction('crawl','&#x1F98E; B&#xF2;')\">&#x1F98E; B&#xF2;</button>"
"<button class=\"btn\" style=\"background:#d35400;font-size:0.78em;padding:9px\" onclick=\"recAction('leftright','&#x21C4; L&#x1EAF;c Ngang')\">&#x21C4; L&#x1EAF;c Ngang</button>"
"<button class=\"btn\" style=\"background:#101010;font-size:0.78em;padding:9px\" onclick=\"recAction('frontback','&#x21C5; L&#x1EAF;c D&#x1ECD;c')\">&#x21C5; L&#x1EAF;c D&#x1ECD;c</button>"
"<button class=\"btn\" style=\"background:#161616;font-size:0.78em;padding:9px\" onclick=\"recAction('headfwd','&#x1F4A8; C&#xFA;i &#x110;&#x1EA7;u')\">&#x1F4A8; C&#xFA;i &#x110;&#x1EA7;u</button>"
"<button class=\"btn\" style=\"background:#1abc9c;font-size:0.78em;padding:9px\" onclick=\"recAction('headback','&#x2B06; Ng&#x1EED;a &#x110;&#x1EA7;u')\">&#x2B06; Ng&#x1EED;a &#x110;&#x1EA7;u</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recAction('kickleft','&#x1F9B5; &#x0110;&#xE1; Tr&#xE1;i')\">&#x1F9B5; &#x0110;&#xE1; Tr&#xE1;i</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recAction('kickright','&#x1F9B5; &#x0110;&#xE1; Ph&#x1EA3;i')\">&#x1F9B5; &#x0110;&#xE1; Ph&#x1EA3;i</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recAction('stop','&#x23F9; D&#x1EEB;ng')\">&#x23F9; D&#x1EEB;ng</button>"
"<button class=\"btn\" style=\"background:#e91e63;font-size:0.78em;padding:9px\" onclick=\"recDogAction('dog_bow',1,2000,'&#x1F647; C&#xFA;i Ch&#xE0;o')\">&#x1F647; C&#xFA;i Ch&#xE0;o</button>"
"<button class=\"btn\" style=\"background:#ff9800;font-size:0.78em;padding:9px\" onclick=\"recDogAction('dog_scratch',12,50,'&#x1F9B5; G&#xE3;i Ng&#x1EE9;a')\">&#x1F9B5; G&#xE3;i Ng&#x1EE9;a</button>"
"<button class=\"btn\" style=\"background:#d35400;font-size:0.78em;padding:9px\" onclick=\"recDogAction('dog_pushup',3,150,'&#x1F4AA; H&#xED;t &#x0110;&#x1EA5;t')\">&#x1F4AA; H&#xED;t &#x0110;&#x1EA5;t</button>"
"<button class=\"btn\" style=\"background:#f39c12;font-size:0.78em;padding:9px\" onclick=\"recDogAction('dog_balance',2000,150,'&#x2696; C&#xE2;n B&#x1EB1;ng')\">&#x2696; C&#xE2;n B&#x1EB1;ng</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recDogAction('dog_toilet',3000,150,'&#x2694; T&#x1EA5;n C&#xF4;ng')\">&#x2694; T&#x1EA5;n C&#xF4;ng</button>"
"<button class=\"btn\" style=\"background:#8e44ad;font-size:0.78em;padding:9px\" onclick=\"recServo('/minizdog_servo?lf=20&rf=90&lb=20&rb=90','&#x21D0; L&#x1EAF;c Tr&#xE1;i')\">&#x21D0; L&#x1EAF;c Tr&#xE1;i</button>"
"<button class=\"btn\" style=\"background:#8e44ad;font-size:0.78em;padding:9px\" onclick=\"recServo('/minizdog_servo?lf=90&rf=20&lb=90&rb=20','L&#x1EAF;c Ph&#x1EA3;i &#x21D2;')\">L&#x1EAF;c Ph&#x1EA3;i &#x21D2;</button>"
"<button class=\"btn\" style=\"background:#8e44ad;font-size:0.78em;padding:9px\" onclick=\"recServo('/minizdog_servo?lf=140&rf=140&lb=150&rb=150','&#x25B2; Ch&#xFA;i &#x0110;&#x1EA7;u')\">&#x25B2; Ch&#xFA;i &#x0110;&#x1EA7;u</button>"
"<button class=\"btn\" style=\"background:#8e44ad;font-size:0.78em;padding:9px\" onclick=\"recServo('/minizdog_servo?lf=30&rf=30&lb=40&rb=40','&#x25BC; Ch&#xFA;i M&#xF4;ng')\">&#x25BC; Ch&#xFA;i M&#xF4;ng</button>"
"<button class=\"btn\" style=\"background:#9b59b6;font-size:0.78em;padding:9px;grid-column:1/-1\" onclick=\"recDogAction('dog_headstand',0,4000,'&#x1F938; Tr&#x1ED3;ng C&#xE2;y Chu&#x1ED1;i')\">&#x1F938; Tr&#x1ED3;ng C&#xE2;y Chu&#x1ED1;i</button>"
"</div>"
"<div style=\"margin-top:6px\">"
"<div style=\"color:#8b949e;font-size:0.75em;margin-bottom:4px\">Chu&#x1ED7;i &#x111;&#xE3; ghi (<span id=\"recCount\">0</span> b&#x01B0;&#x1EDB;c | t&#x1ED5;ng <span id=\"recTotal\">0</span>ms):</div>"
"<div id=\"recList\" style=\"background:#0d1f2d;border-radius:4px;padding:8px;max-height:160px;overflow-y:auto;font-size:0.78em\">"
"<em style=\"color:#8b949e\">Ch&#x01B0;a c&#xF3; b&#x01B0;&#x1EDB;c n&#xE0;o</em>"
"</div>"
"</div>"
"</div>"
"</div>"

"<div id=\"tab15\" class=\"tab-content\">"
"<div class=\"calibration\" style=\"max-width:450px;margin:8px auto;background:#101010;border:2px solid #9b59b6;padding:12px\">"
"<h2 style=\"color:#9b59b6;font-size:1em;margin-bottom:4px\">&#x1F3AC; H&#xE0;nh &#x110;&#x1ED9;ng 2 &mdash; Ghi &amp; Ph&#xE1;t</h2>"
"<div style=\"display:flex;gap:6px;align-items:center;margin-bottom:8px\">"
"<input type=\"text\" id=\"act2Name\" placeholder=\"T&#xEA;n h&#xE0;nh &#x111;&#x1ED9;ng 2\" maxlength=\"30\" style=\"flex:1;padding:6px;border:1px solid #9b59b6;border-radius:5px;background:#1a1a1a;color:#f2f2f2;font-size:0.82em\">"
"<button class=\"btn\" style=\"background:#9b59b6;padding:6px 10px;font-size:0.8em\" onclick=\"saveActName(2)\">&#x1F4BE;</button>"
"</div>"
"<p id=\"act2NameHint\" style=\"color:#1abc9c;font-size:0.7em;margin-bottom:4px\">AI d&#xF9;ng action2 khi b&#x1EA1;n n&#xF3;i t&#xEA;n n&#xE0;y</p>"
"<div style=\"display:flex;gap:6px;flex-wrap:wrap;margin-bottom:10px\">"
"<button id=\"rec2Btn\" class=\"btn\" style=\"background:#e74c3c;flex:1;padding:10px;font-size:0.88em\" onclick=\"recToggleN(2)\">&#x23FA; Ghi</button>"
"<button class=\"btn\" style=\"background:#27ae60;flex:1;padding:10px;font-size:0.88em\" onclick=\"recPlayN(2)\">&#x25B6; Ph&#xE1;t l&#x1EA1;i</button>"
"<button class=\"btn\" style=\"background:#f39c12;flex:1;padding:10px;font-size:0.88em\" onclick=\"recStopN(2)\">&#x23F8; D&#x1EEB;ng</button>"
"<button class=\"btn\" style=\"background:#7f8c8d;flex:1;padding:10px;font-size:0.88em\" onclick=\"recClearN(2)\">&#x1F5D1; X&#xF3;a</button>"
"</div>"
"<div style=\"display:flex;gap:6px;flex-wrap:wrap;margin-bottom:10px\">"
"<button class=\"btn\" style=\"background:#2980b9;flex:1;padding:9px;font-size:0.82em\" onclick=\"recSaveNVSN(2)\">&#x1F4BE; L&#x01B0;u NVS</button>"
"</div>"
"<div id=\"rec2Status\" style=\"color:#1abc9c;font-size:0.82em;text-align:center;margin-bottom:10px;background:#0d1f2d;padding:6px;border-radius:4px;min-height:28px\">Tr&#x1ED1;ng &mdash; ch&#x01B0;a c&#xF3; b&#x01B0;&#x1EDB;c n&#xE0;o</div>"
"<div style=\"color:#f2f2f2;font-size:0.75em;margin-bottom:4px\">H&#xE0;nh &#x111;&#x1ED9;ng:</div>"
"<div style=\"display:grid;grid-template-columns:repeat(3,1fr);gap:5px;margin-bottom:6px\">"
"<button class=\"btn\" style=\"background:#27ae60;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'forward','Ti\u1EBFn')\">Ti\u1EBFn</button>"
"<button class=\"btn\" style=\"background:#e67e22;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'backward','L\u00F9i')\">L\u00F9i</button>"
"<button class=\"btn\" style=\"background:#2980b9;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'left','Tr\u00E1i')\">Tr\u00E1i</button>"
"<button class=\"btn\" style=\"background:#8e44ad;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'right','Ph\u1EA3i')\">Ph\u1EA3i</button>"
"<button class=\"btn\" style=\"background:#e74c3c;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'standup','&#x1F415; \u0110\u1EE9ng')\">&#x1F415; \u0110\u1EE9ng</button>"
"<button class=\"btn\" style=\"background:#7f8c8d;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'getdown','N\u1EB1m')\">N\u1EB1m</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'sitdown','Ng\u1ED3i')\">Ng\u1ED3i</button>"
"<button class=\"btn\" style=\"background:#27ae60;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'stretch','V\u01B0\u01A1n Vai')\">V\u01B0\u01A1n Vai</button>"
"<button class=\"btn\" style=\"background:#1abc9c;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'handshake','B\u1EAFt Tay')\">B\u1EAFt Tay</button>"
"<button class=\"btn\" style=\"background:#16a085;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'crawl','B\u00F2')\">B\u00F2</button>"
"<button class=\"btn\" style=\"background:#d35400;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'leftright','L\u1EAFc Ngang')\">L\u1EAFc Ngang</button>"
"<button class=\"btn\" style=\"background:#101010;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'frontback','L\u1EAFc D\u1EEDc')\">L\u1EAFc D\u1EEDc</button>"
"<button class=\"btn\" style=\"background:#161616;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'headfwd','C\u00FAi \u0110\u1EA7u')\">C\u00FAi \u0110\u1EA7u</button>"
"<button class=\"btn\" style=\"background:#1abc9c;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'headback','Ng\u1EEDa \u0110\u1EA7u')\">Ng\u1EEDa \u0110\u1EA7u</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'kickleft','&#x1F9B5; \u0110\u00E1 Tr\u00E1i')\">&#x1F9B5; \u0110\u00E1 Tr\u00E1i</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'kickright','&#x1F9B5; \u0110\u00E1 Ph\u1EA3i')\">&#x1F9B5; \u0110\u00E1 Ph\u1EA3i</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recActionN(2,'stop','D\u1EEB ng')\">D\u1EEB ng</button>"
"<button class=\"btn\" style=\"background:#e91e63;font-size:0.78em;padding:9px\" onclick=\"recDogActionN(2,'dog_bow',1,2000,'C\u00FAi Ch\u00E0o')\">&#x1F647; C\u00FAi Ch\u00E0o</button>"
"<button class=\"btn\" style=\"background:#ff9800;font-size:0.78em;padding:9px\" onclick=\"recDogActionN(2,'dog_scratch',12,50,'G\u00E3i Ng\u1EE9a')\">&#x1F9B5; G\u00E3i Ng\u1EE9a</button>"
"<button class=\"btn\" style=\"background:#d35400;font-size:0.78em;padding:9px\" onclick=\"recDogActionN(2,'dog_pushup',3,150,'H\u00EDt \u0110\u1EA5t')\">H\u00EDt \u0110\u1EA5t</button>"
"<button class=\"btn\" style=\"background:#f39c12;font-size:0.78em;padding:9px\" onclick=\"recDogActionN(2,'dog_balance',2000,150,'C\u00E2n B\u1EB1ng')\">&#x2696; C\u00E2n B\u1EB1ng</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recDogActionN(2,'dog_toilet',3000,150,'T\u1EA5n C\u00F4ng')\">T\u1EA5n C\u00F4ng</button>"
"<button class=\"btn\" style=\"background:#8e44ad;font-size:0.78em;padding:9px;grid-column:1/-1\" onclick=\"recDogActionN(2,'dog_bow',1,2000,'C\u00FAi Xu\u1ED1ng')\">&#x1F9CE; C\u00FAi Xu\u1ED1ng</button>"
"</div>"
"<div style=\"margin-top:6px\"><div id=\"rec2List\" style=\"background:#0d1f2d;border-radius:4px;padding:8px;max-height:160px;overflow-y:auto;font-size:0.78em\"><em style=\"color:#8b949e\">Ch&#x01B0;a c&#xF3; b&#x01B0;&#x1EDB;c n&#xE0;o</em></div></div>"
"</div></div>"

"<div id=\"tab16\" class=\"tab-content\">"
"<div class=\"calibration\" style=\"max-width:450px;margin:8px auto;background:#101010;border:2px solid #1abc9c;padding:12px\">"
"<h2 style=\"color:#1abc9c;font-size:1em;margin-bottom:4px\">&#x1F3AC; H&#xE0;nh &#x110;&#x1ED9;ng 3 &mdash; Ghi &amp; Ph&#xE1;t</h2>"
"<div style=\"display:flex;gap:6px;align-items:center;margin-bottom:8px\">"
"<input type=\"text\" id=\"act3Name\" placeholder=\"T&#xEA;n h&#xE0;nh &#x111;&#x1ED9;ng 3\" maxlength=\"30\" style=\"flex:1;padding:6px;border:1px solid #1abc9c;border-radius:5px;background:#1a1a1a;color:#f2f2f2;font-size:0.82em\">"
"<button class=\"btn\" style=\"background:#1abc9c;padding:6px 10px;font-size:0.8em\" onclick=\"saveActName(3)\">&#x1F4BE;</button>"
"</div>"
"<p id=\"act3NameHint\" style=\"color:#1abc9c;font-size:0.7em;margin-bottom:4px\">AI d&#xF9;ng action3 khi b&#x1EA1;n n&#xF3;i t&#xEA;n n&#xE0;y</p>"
"<div style=\"display:flex;gap:6px;flex-wrap:wrap;margin-bottom:10px\">"
"<button id=\"rec3Btn\" class=\"btn\" style=\"background:#e74c3c;flex:1;padding:10px;font-size:0.88em\" onclick=\"recToggleN(3)\">&#x23FA; Ghi</button>"
"<button class=\"btn\" style=\"background:#27ae60;flex:1;padding:10px;font-size:0.88em\" onclick=\"recPlayN(3)\">&#x25B6; Ph&#xE1;t l&#x1EA1;i</button>"
"<button class=\"btn\" style=\"background:#f39c12;flex:1;padding:10px;font-size:0.88em\" onclick=\"recStopN(3)\">&#x23F8; D&#x1EEB;ng</button>"
"<button class=\"btn\" style=\"background:#7f8c8d;flex:1;padding:10px;font-size:0.88em\" onclick=\"recClearN(3)\">&#x1F5D1; X&#xF3;a</button>"
"</div>"
"<div style=\"display:flex;gap:6px;flex-wrap:wrap;margin-bottom:10px\">"
"<button class=\"btn\" style=\"background:#2980b9;flex:1;padding:9px;font-size:0.82em\" onclick=\"recSaveNVSN(3)\">&#x1F4BE; L&#x01B0;u NVS</button>"
"</div>"
"<div id=\"rec3Status\" style=\"color:#1abc9c;font-size:0.82em;text-align:center;margin-bottom:10px;background:#0d1f2d;padding:6px;border-radius:4px;min-height:28px\">Tr&#x1ED1;ng &mdash; ch&#x01B0;a c&#xF3; b&#x01B0;&#x1EDB;c n&#xE0;o</div>"
"<div style=\"color:#f2f2f2;font-size:0.75em;margin-bottom:4px\">H&#xE0;nh &#x111;&#x1ED9;ng:</div>"
"<div style=\"display:grid;grid-template-columns:repeat(3,1fr);gap:5px;margin-bottom:6px\">"
"<button class=\"btn\" style=\"background:#27ae60;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'forward','Ti\u1EBFn')\">Ti\u1EBFn</button>"
"<button class=\"btn\" style=\"background:#e67e22;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'backward','L\u00F9i')\">L\u00F9i</button>"
"<button class=\"btn\" style=\"background:#2980b9;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'left','Tr\u00E1i')\">Tr\u00E1i</button>"
"<button class=\"btn\" style=\"background:#8e44ad;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'right','Ph\u1EA3i')\">Ph\u1EA3i</button>"
"<button class=\"btn\" style=\"background:#e74c3c;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'standup','&#x1F415; \u0110\u1EE9ng')\">&#x1F415; \u0110\u1EE9ng</button>"
"<button class=\"btn\" style=\"background:#7f8c8d;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'getdown','N\u1EB1m')\">N\u1EB1m</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'sitdown','Ng\u1ED3i')\">Ng\u1ED3i</button>"
"<button class=\"btn\" style=\"background:#27ae60;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'stretch','V\u01B0\u01A1n Vai')\">V\u01B0\u01A1n Vai</button>"
"<button class=\"btn\" style=\"background:#1abc9c;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'handshake','B\u1EAFt Tay')\">B\u1EAFt Tay</button>"
"<button class=\"btn\" style=\"background:#16a085;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'crawl','B\u00F2')\">B\u00F2</button>"
"<button class=\"btn\" style=\"background:#d35400;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'leftright','L\u1EAFc Ngang')\">L\u1EAFc Ngang</button>"
"<button class=\"btn\" style=\"background:#101010;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'frontback','L\u1EAFc D\u1EEDc')\">L\u1EAFc D\u1EEDc</button>"
"<button class=\"btn\" style=\"background:#161616;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'headfwd','C\u00FAi \u0110\u1EA7u')\">C\u00FAi \u0110\u1EA7u</button>"
"<button class=\"btn\" style=\"background:#1abc9c;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'headback','Ng\u1EEDa \u0110\u1EA7u')\">Ng\u1EEDa \u0110\u1EA7u</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'kickleft','&#x1F9B5; \u0110\u00E1 Tr\u00E1i')\">&#x1F9B5; \u0110\u00E1 Tr\u00E1i</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'kickright','&#x1F9B5; \u0110\u00E1 Ph\u1EA3i')\">&#x1F9B5; \u0110\u00E1 Ph\u1EA3i</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recActionN(3,'stop','D\u1EEB ng')\">D\u1EEB ng</button>"
"<button class=\"btn\" style=\"background:#e91e63;font-size:0.78em;padding:9px\" onclick=\"recDogActionN(3,'dog_bow',1,2000,'C\u00FAi Ch\u00E0o')\">&#x1F647; C\u00FAi Ch\u00E0o</button>"
"<button class=\"btn\" style=\"background:#ff9800;font-size:0.78em;padding:9px\" onclick=\"recDogActionN(3,'dog_scratch',12,50,'G\u00E3i Ng\u1EE9a')\">&#x1F9B5; G\u00E3i Ng\u1EE9a</button>"
"<button class=\"btn\" style=\"background:#d35400;font-size:0.78em;padding:9px\" onclick=\"recDogActionN(3,'dog_pushup',3,150,'H\u00EDt \u0110\u1EA5t')\">H\u00EDt \u0110\u1EA5t</button>"
"<button class=\"btn\" style=\"background:#f39c12;font-size:0.78em;padding:9px\" onclick=\"recDogActionN(3,'dog_balance',2000,150,'C\u00E2n B\u1EB1ng')\">&#x2696; C\u00E2n B\u1EB1ng</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recDogActionN(3,'dog_toilet',3000,150,'T\u1EA5n C\u00F4ng')\">T\u1EA5n C\u00F4ng</button>"
"<button class=\"btn\" style=\"background:#8e44ad;font-size:0.78em;padding:9px;grid-column:1/-1\" onclick=\"recDogActionN(3,'dog_bow',1,2000,'C\u00FAi Xu\u1ED1ng')\">&#x1F9CE; C\u00FAi Xu\u1ED1ng</button>"
"</div>"
"<div style=\"margin-top:6px\"><div id=\"rec3List\" style=\"background:#0d1f2d;border-radius:4px;padding:8px;max-height:160px;overflow-y:auto;font-size:0.78em\"><em style=\"color:#8b949e\">Ch&#x01B0;a c&#xF3; b&#x01B0;&#x1EDB;c n&#xE0;o</em></div></div>"
"</div></div>"

"<div id=\"tab17\" class=\"tab-content active\">"
"<div class=\"calibration\" style=\"max-width:460px;margin:8px auto;background:#101010;border:2px solid #00bcd4;padding:12px\">"
"<h2 style=\"color:#00bcd4;font-size:1em;margin-bottom:8px\">&#x1F579; &#x110;i&#x1EC1;u Khi&#x1EC3;n 2 &mdash; Joystick + Pose</h2>"
"<div style=\"display:flex;align-items:center;gap:8px;margin-bottom:8px\">"
"<label style=\"color:#f2f2f2;font-size:0.8em;white-space:nowrap\">&#x26A1; T&#x1ED1;c</label>"
"<input type=\"range\" id=\"dk2Speed\" min=\"2\" max=\"10\" value=\"6\" style=\"flex:1\" oninput=\"document.getElementById('dk2SpeedVal').textContent=this.value\">"
"<span id=\"dk2SpeedVal\" style=\"color:#00bcd4;font-size:0.85em;min-width:20px\">6</span>"
"<span style=\"color:#8b949e;font-size:0.75em;margin-left:4px\">/ 10</span>"
"<span id=\"dk2SpeedDisp\" style=\"font-size:1.4em;font-weight:700;color:#00bcd4;min-width:2ch;text-align:right\">&mdash;</span>"
"</div>"
/* Main joystick */
"<div style=\"text-align:center;margin-bottom:6px;color:#8b949e;font-size:0.75em\">&#x27A1; Di chuy&#x1EC3;n</div>"
"<div style=\"position:relative;width:220px;height:220px;background:#0a0a0a;border-radius:50%;border:3px solid #00bcd4;margin:0 auto 10px auto;touch-action:none;user-select:none\" id=\"dk2JoyBase\">"
"<svg style=\"position:absolute;top:0;left:0;width:100%;height:100%;pointer-events:none\" viewBox=\"0 0 220 220\">"
"<circle cx=\"110\" cy=\"110\" r=\"20\" fill=\"none\" stroke=\"rgba(0,188,212,0.2)\" stroke-width=\"1\" stroke-dasharray=\"3,4\"/>"
"<circle cx=\"110\" cy=\"110\" r=\"50\" fill=\"none\" stroke=\"rgba(0,188,212,0.15)\" stroke-width=\"1\" stroke-dasharray=\"4,5\"/>"
"<circle cx=\"110\" cy=\"110\" r=\"80\" fill=\"none\" stroke=\"rgba(0,188,212,0.15)\" stroke-width=\"1\" stroke-dasharray=\"4,5\"/>"
"<circle cx=\"110\" cy=\"110\" r=\"100\" fill=\"none\" stroke=\"rgba(0,188,212,0.4)\" stroke-width=\"1.5\" stroke-dasharray=\"5,4\"/>"
"<line x1=\"110\" y1=\"10\" x2=\"110\" y2=\"210\" stroke=\"rgba(0,188,212,0.1)\" stroke-width=\"1\"/>"
"<line x1=\"10\" y1=\"110\" x2=\"210\" y2=\"110\" stroke=\"rgba(0,188,212,0.1)\" stroke-width=\"1\"/>"
"<circle cx=\"110\" cy=\"110\" r=\"4\" fill=\"rgba(0,188,212,0.8)\"/>"
"</svg>"
"<div id=\"dk2JoyKnob\" style=\"position:absolute;width:80px;height:80px;background:radial-gradient(circle at 35% 35%,#00e5ff,#00838f);border-radius:50%;top:50%;left:50%;transform:translate(-50%,-50%);box-shadow:0 0 16px rgba(0,188,212,0.5);z-index:2\"></div>"
"<div style=\"position:absolute;top:6px;left:50%;transform:translateX(-50%);color:#7f8c8d;font-size:0.8em\">&#x25B2; Ti&#x1EBF;n</div>"
"<div style=\"position:absolute;bottom:6px;left:50%;transform:translateX(-50%);color:#7f8c8d;font-size:0.8em\">&#x25BC; L&#xF9;i</div>"
"<div style=\"position:absolute;left:6px;top:50%;transform:translateY(-50%);color:#7f8c8d;font-size:0.8em\">&#x25C4; Tr&#xE1;i</div>"
"<div style=\"position:absolute;right:6px;top:50%;transform:translateY(-50%);color:#7f8c8d;font-size:0.8em\">Ph&#x1EA3;i &#x25BA;</div>"
"</div>"
/* Dừng nút */
"<button class=\"btn\" style=\"background:#e74c3c;width:100%;font-size:1em;padding:12px;font-weight:bold;margin-bottom:10px;letter-spacing:1px\" onclick=\"dk2Stop()\">&#x23F9; D&#x1EEB;ng</button>"
/* Pose section */
"<div style=\"color:#00bcd4;font-size:0.8em;margin-bottom:6px;border-top:1px solid #1a3040;padding-top:8px\">&#x1F4AA; Pose nhanh</div>"
"<div style=\"display:grid;grid-template-columns:repeat(3,1fr);gap:5px;margin-bottom:8px\">"
"<button class=\"btn\" style=\"background:#27ae60;font-size:0.78em;padding:9px\" onclick=\"dk2Action('standup')\">&#x1F415; &#x110;&#x1EE9;ng</button>"
"<button class=\"btn\" style=\"background:#546e7a;font-size:0.78em;padding:9px\" onclick=\"dk2Action('getdown')\">&#x1F4A4; N&#x1EB1;m</button>"
"<button class=\"btn\" style=\"background:#2980b9;font-size:0.78em;padding:9px\" onclick=\"dk2Action('sitdown')\">Ng&#x1ED3;i</button>"
"<button class=\"btn\" style=\"background:#8e44ad;font-size:0.78em;padding:9px\" onclick=\"dk2Action('stretch')\">V&#x01B0;&#x01A1;n Vai</button>"
"<button class=\"btn\" style=\"background:#16a085;font-size:0.78em;padding:9px\" onclick=\"dk2Action('handshake')\">&#x1F91D; B&#x1EAF;t Tay</button>"
"<button class=\"btn\" style=\"background:#d35400;font-size:0.78em;padding:9px\" onclick=\"dk2Action('crawl')\">B&#xF2;</button>"
"<button class=\"btn\" style=\"background:#37474f;font-size:0.78em;padding:9px\" onclick=\"dk2Action('headfwd')\">C&#xFA;i &#x110;&#x1EA7;u</button>"
"<button class=\"btn\" style=\"background:#1abc9c;font-size:0.78em;padding:9px\" onclick=\"dk2Action('headback')\">Ng&#x1EED;a &#x110;&#x1EA7;u</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"dk2Action('kickleft')\">&#x1F9B5; &#x0110;&#xE1; Tr&#xE1;i</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"dk2Action('kickright')\">&#x1F9B5; &#x0110;&#xE1; Ph&#x1EA3;i</button>"
"<button class=\"btn\" style=\"background:#e67e22;font-size:0.78em;padding:9px\" onclick=\"dk2Action('leftright')\">&#x21C4; L&#x1EAF;c Ngang</button>"
"<button class=\"btn\" style=\"background:#e67e22;font-size:0.78em;padding:9px\" onclick=\"dk2Action('frontback')\">&#x21C5; L&#x1EAF;c D&#x1ECD;c</button>"
"</div>"
/* Pose từ LinkDog gốc */
"<div style=\"color:#00bcd4;font-size:0.8em;margin-bottom:6px;border-top:1px solid #1a3040;padding-top:8px\">&#x1F3AC; Bi&#x1EC3;u di&#x1EC5;n</div>"
"<div style=\"display:grid;grid-template-columns:repeat(3,1fr);gap:5px;margin-bottom:8px\">"
"<button class=\"btn\" style=\"background:#e91e63;font-size:0.78em;padding:9px\" onclick=\"dk2Dog('dog_bow',1,2000)\">&#x1F647; C&#xFA;i Ch&#xE0;o</button>"
"<button class=\"btn\" style=\"background:#ff9800;font-size:0.78em;padding:9px\" onclick=\"dk2Dog('dog_scratch',12,50)\">G&#xE3;i Ng&#x1EE9;a</button>"
"<button class=\"btn\" style=\"background:#795548;font-size:0.78em;padding:9px\" onclick=\"dk2Dog('dog_pushup',3,150)\">H&#xED;t &#x0110;&#x1EA5;t</button>"
"<button class=\"btn\" style=\"background:#607d8b;font-size:0.78em;padding:9px\" onclick=\"dk2Dog('dog_balance',2000,150)\">&#x2696; C&#xE2;n B&#x1EB1;ng</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"dk2Dog('dog_toilet',3000,150)\">&#x2694; T&#x1EA5;n C&#xF4;ng</button>"
"<button class=\"btn\" style=\"background:#27ae60;font-size:0.78em;padding:9px\" onclick=\"dk2Act('greetings')\">&#x1F44B; Ch&#xE0;o H&#x1ECF;i</button>"
"<button class=\"btn\" style=\"background:#e67e22;font-size:0.78em;padding:9px\" onclick=\"dk2Act('butt_wiggle')\">&#x1F351; L&#x1EAF;c M&#xF4;ng</button>"
"<button class=\"btn\" style=\"background:#8e44ad;font-size:0.78em;padding:9px\" onclick=\"dk2Act('tail_wiggle')\">&#x1F43E; V&#x1EAB;y &#x110;u&#xF4;i</button>"
"<button class=\"btn\" style=\"background:#16a085;font-size:0.78em;padding:9px\" onclick=\"dk2Act('marking')\">&#x1F6BD; &#x110;&#xE1;nh D&#x1EA5;u</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"dk2Act('gun')\">&#x1F52B; B&#x1EAF;n S&#xFA;ng</button>"
"<button class=\"btn\" style=\"background:#f39c12;font-size:0.78em;padding:9px\" onclick=\"dk2Act('eat')\">&#x1F356; &#x0102;n</button>"
"<button class=\"btn\" style=\"background:#3498db;font-size:0.78em;padding:9px\" onclick=\"dk2Act('drink')\">&#x1F4A7; U&#x1ED1;ng</button>"
"<button class=\"btn\" style=\"background:#e91e63;font-size:0.78em;padding:9px\" onclick=\"dk2Act('actcute')\">&#x1F970; L&#xE0;m N&#x0169;ng</button>"
"<button class=\"btn\" style=\"background:#546e7a;font-size:0.78em;padding:9px\" onclick=\"dk2Act('wronged')\">&#x1F972; T&#x1EE7;i Th&#xE2;n</button>"
"<button class=\"btn\" style=\"background:#607d8b;font-size:0.78em;padding:9px\" onclick=\"dk2Act('sleep')\">&#x1F634; Ng&#x1EE7;</button>"
"<button class=\"btn\" style=\"background:#00bcd4;font-size:0.78em;padding:9px\" onclick=\"dk2Act('shiver')\">&#x1F976; Run R&#x1EA9;y</button>"
"<button class=\"btn\" style=\"background:#795548;font-size:0.78em;padding:9px\" onclick=\"dk2Act('fart')\">&#x1F4A8; &#x110;&#xE1;nh R&#x1EAF;m</button>"
"<button class=\"btn\" style=\"background:#ff9800;font-size:0.78em;padding:9px\" onclick=\"dk2Act('talent')\">&#x1F3AD; T&#xE0;i N&#x103;ng</button>"
"<button class=\"btn\" style=\"background:#e91e63;font-size:0.78em;padding:9px\" onclick=\"dk2Act('random_dance')\">&#x1F57A; Nh&#x1EA3;y Random</button>"
"<button class=\"btn\" style=\"background:#9b59b6;font-size:0.78em;padding:9px;grid-column:1/-1\" onclick=\"dk2Dog('dog_headstand',0,4000)\">&#x1F938; Tr&#x1ED3;ng C&#xE2;y Chu&#x1ED1;i</button>"
"</div>"
/* Pose tĩnh servo */
"<div style=\"color:#00bcd4;font-size:0.8em;margin-bottom:6px;border-top:1px solid #1a3040;padding-top:8px\">&#x1F9F0; Pose servo</div>"
"<div style=\"display:grid;grid-template-columns:repeat(4,1fr);gap:4px\">"
"<button class=\"btn\" style=\"background:#1a3040;font-size:0.72em;padding:7px\" onclick=\"dk2Servo(90,90,90,90)\">&#x1F7F0; Trung t&#xED;nh</button>"
"<button class=\"btn\" style=\"background:#1a3040;font-size:0.72em;padding:7px\" onclick=\"dk2Servo(20,90,20,90)\">&#x21D0; L&#x1EAF;c Tr&#xE1;i</button>"
"<button class=\"btn\" style=\"background:#1a3040;font-size:0.72em;padding:7px\" onclick=\"dk2Servo(90,20,90,20)\">&#x21D2; L&#x1EAF;c Ph&#x1EA3;i</button>"
"<button class=\"btn\" style=\"background:#1a3040;font-size:0.72em;padding:7px\" onclick=\"dk2Servo(160,30,90,90)\">&#x1F44B; V&#x1EAB;y Tay</button>"
"<button class=\"btn\" style=\"background:#1a3040;font-size:0.72em;padding:7px\" onclick=\"dk2Servo(140,140,150,150)\">&#x25B2; Ch&#xFA;i &#x0110;&#x1EA7;u</button>"
"<button class=\"btn\" style=\"background:#1a3040;font-size:0.72em;padding:7px\" onclick=\"dk2Servo(30,30,40,40)\">&#x25BC; Ch&#xFA;i M&#xF4;ng</button>"
"<button class=\"btn\" style=\"background:#1a3040;font-size:0.72em;padding:7px\" onclick=\"dk2Servo(40,140,90,90)\">&#x1F91E; Ch&#xFA;c Th&#x1EE7;</button>"
"<button class=\"btn\" style=\"background:#1a3040;font-size:0.72em;padding:7px\" onclick=\"dk2Servo(90,90,40,40)\">&#x1F9CE; Ng&#x1ED3; Ng&#x1EF1;a</button>"
"</div>"
/* Liên kết nhanh tới Hành Động 1/2/3 */
"<div style=\"color:#00bcd4;font-size:0.8em;margin-bottom:6px;border-top:1px solid #1a3040;padding-top:8px\">&#x1F3AC; H&#xE0;nh &#x0110;&#x1ED9;ng Ghi &amp; Ph&#xE1;t</div>"
"<div style=\"display:grid;grid-template-columns:repeat(3,1fr);gap:5px;margin-bottom:6px\">"
"<button class=\"btn\" style=\"background:#e74c3c;font-size:0.78em;padding:9px\" onclick=\"switchTab(14)\">&#x1F3AC; H&#x0110; 1 (Ghi)</button>"
"<button class=\"btn\" style=\"background:#9b59b6;font-size:0.78em;padding:9px\" onclick=\"switchTab(15)\">&#x1F3AC; H&#x0110; 2 (Ghi)</button>"
"<button class=\"btn\" style=\"background:#1abc9c;font-size:0.78em;padding:9px\" onclick=\"switchTab(16)\">&#x1F3AC; H&#x0110; 3 (Ghi)</button>"
"</div>"
"<div style=\"display:grid;grid-template-columns:repeat(3,1fr);gap:5px\">"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.78em;padding:9px\" onclick=\"recPlay()\">&#x25B6; Ph&#xE1;t H&#x0110;1</button>"
"<button class=\"btn\" style=\"background:#8e44ad;font-size:0.78em;padding:9px\" onclick=\"recPlayN(2)\">&#x25B6; Ph&#xE1;t H&#x0110;2</button>"
"<button class=\"btn\" style=\"background:#16a085;font-size:0.78em;padding:9px\" onclick=\"recPlayN(3)\">&#x25B6; Ph&#xE1;t H&#x0110;3</button>"
"</div>"
"</div>"
"</div>"

"<div id=\"tab12\" class=\"tab-content\">"
"<div class=\"calibration\" style=\"max-width:450px;margin:8px auto;background:#101010;border:2px solid #e67e22;padding:12px\">"
"<h2 style=\"color:#e67e22;font-size:1em;margin-bottom:10px\">&#x1F415; &#x110;i&#x1EC1;u Khi&#x1EC3;n 1</h2>"
"<div style=\"display:flex;align-items:center;gap:8px;margin-bottom:10px\">"
"<label style=\"color:#f2f2f2;font-size:0.85em;white-space:nowrap\">&#x26A1; T&#x1ED1;c &#x111;&#x1ED9;</label>"
"<input type=\"range\" id=\"ldSpeed\" min=\"2\" max=\"10\" value=\"6\" style=\"flex:1\" oninput=\"document.getElementById('ldSpeedVal').textContent=this.value\">"
"<span id=\"ldSpeedVal\" style=\"color:#e67e22;font-size:0.85em;min-width:40px\">6</span>"
"</div>"
"<div style=\"text-align:center;margin-bottom:6px\"><span id=\"ldJoySpeedDisp\" style=\"font-size:2em;font-weight:700;color:#e67e22;letter-spacing:2px;display:inline-block;min-width:2ch;transition:color 0.1s\">&#x2014;</span><span style=\"color:#8b949e;font-size:0.8em;margin-left:4px\">/ 10</span></div>"
"<div style=\"position:relative;width:240px;height:240px;background:#101010;border-radius:50%;border:3px solid #e67e22;margin:0 auto 12px auto;touch-action:none;user-select:none\" id=\"ldJoyBase\">"
"<svg style=\"position:absolute;top:0;left:0;width:100%;height:100%;pointer-events:none\" viewBox=\"0 0 240 240\">"
"<circle cx=\"120\" cy=\"120\" r=\"22\" fill=\"none\" stroke=\"rgba(255,255,255,0.28)\" stroke-width=\"1\" stroke-dasharray=\"3,4\"/>"
"<circle cx=\"120\" cy=\"120\" r=\"33\" fill=\"none\" stroke=\"rgba(255,255,255,0.15)\" stroke-width=\"1\" stroke-dasharray=\"4,5\"/>"
"<circle cx=\"120\" cy=\"120\" r=\"44\" fill=\"none\" stroke=\"rgba(255,255,255,0.15)\" stroke-width=\"1\" stroke-dasharray=\"4,5\"/>"
"<circle cx=\"120\" cy=\"120\" r=\"54\" fill=\"none\" stroke=\"rgba(255,255,255,0.15)\" stroke-width=\"1\" stroke-dasharray=\"4,5\"/>"
"<circle cx=\"120\" cy=\"120\" r=\"65\" fill=\"none\" stroke=\"rgba(255,255,255,0.15)\" stroke-width=\"1\" stroke-dasharray=\"4,5\"/>"
"<circle cx=\"120\" cy=\"120\" r=\"76\" fill=\"none\" stroke=\"rgba(255,255,255,0.15)\" stroke-width=\"1\" stroke-dasharray=\"4,5\"/>"
"<circle cx=\"120\" cy=\"120\" r=\"87\" fill=\"none\" stroke=\"rgba(255,255,255,0.15)\" stroke-width=\"1\" stroke-dasharray=\"4,5\"/>"
"<circle cx=\"120\" cy=\"120\" r=\"97\" fill=\"none\" stroke=\"rgba(255,255,255,0.15)\" stroke-width=\"1\" stroke-dasharray=\"4,5\"/>"
"<circle cx=\"120\" cy=\"120\" r=\"108\" fill=\"none\" stroke=\"rgba(230,126,34,0.5)\" stroke-width=\"1.5\" stroke-dasharray=\"5,4\"/>"
"<circle cx=\"120\" cy=\"120\" r=\"5\" fill=\"rgba(230,126,34,0.9)\"/>"
"</svg>"
"<div id=\"ldJoyKnob\" style=\"position:absolute;width:88px;height:88px;background:radial-gradient(circle at 38% 38%,rgba(230,126,34,0.30),rgba(150,40,27,0.18));border:2px solid rgba(230,126,34,0.75);border-radius:50%;top:50%;left:50%;transform:translate(-50%,-50%);box-shadow:0 0 12px rgba(230,126,34,0.25);z-index:2\"></div>"
"<div style=\"position:absolute;top:8px;left:50%;transform:translateX(-50%);color:#95a5a6;font-size:0.9em\">&#x25B2;</div>"
"<div style=\"position:absolute;bottom:8px;left:50%;transform:translateX(-50%);color:#95a5a6;font-size:0.9em\">&#x25BC;</div>"
"<div style=\"position:absolute;left:8px;top:50%;transform:translateY(-50%);color:#95a5a6;font-size:0.9em\">&#x25C4;</div>"
"<div style=\"position:absolute;right:8px;top:50%;transform:translateY(-50%);color:#95a5a6;font-size:0.9em\">&#x25BA;</div>"
"</div>"
"<div style=\"text-align:center;color:#8e44ad;font-size:0.85em;margin-bottom:4px;margin-top:8px\">⇔ Lắc / Nghiêng</div>"
"<div style=\"position:relative;width:190px;height:190px;background:#101010;border-radius:50%;border:3px solid #8e44ad;margin:0 auto 12px auto;touch-action:none;user-select:none\" id=\"ldShakeJoyBase\">"
"<div id=\"ldShakeJoyKnob\" style=\"position:absolute;width:72px;height:72px;background:radial-gradient(circle at 35% 35%,#8e44ad,#6c3483);border-radius:50%;top:50%;left:50%;transform:translate(-50%,-50%);box-shadow:0 3px 10px rgba(0,0,0,0.5)\"></div>"
"<div style=\"position:absolute;top:4px;left:50%;transform:translateX(-50%);color:#95a5a6;font-size:0.85em\">▲ Chúi Đầu</div>"
"<div style=\"position:absolute;bottom:4px;left:50%;transform:translateX(-50%);color:#95a5a6;font-size:0.85em\">▼ Chúi Mông</div>"
"<div style=\"position:absolute;left:4px;top:50%;transform:translateY(-50%);color:#95a5a6;font-size:0.85em\">◄ Lắc Trái</div>"
"<div style=\"position:absolute;right:4px;top:50%;transform:translateY(-50%);color:#95a5a6;font-size:0.85em\">► Lắc Phải</div>"
"</div>"
"<div style=\"display:grid;grid-template-columns:repeat(3,1fr);gap:5px;margin-bottom:12px\">"
"<button class=\"btn\" style=\"background:#27ae60;font-size:0.8em;padding:10px\" onclick=\"ldAction('standup')\">&#x1F415; &#x110;&#x1EE9;ng</button>"
"<button class=\"btn\" style=\"background:#546e7a;font-size:0.8em;padding:10px\" onclick=\"ldAction('getdown')\">&#x1F4A4; N&#x1EB1;m</button>"
"<button class=\"btn\" style=\"background:#2980b9;font-size:0.8em;padding:10px\" onclick=\"ldAction('sitdown')\">&#x1F43E; Ng&#x1ED3;i</button>"
"<button class=\"btn\" style=\"background:#27ae60;font-size:0.8em;padding:10px\" onclick=\"ldAction('stretch')\">&#x1F3CB; V&#x01B0;&#x01A1;n Vai</button>"
"<button class=\"btn\" style=\"background:#2980b9;font-size:0.8em;padding:10px\" onclick=\"ldAction('handshake')\">&#x1F91D; B&#x1EAF;t Tay</button>"
"<button class=\"btn\" style=\"background:#8e44ad;font-size:0.8em;padding:10px\" onclick=\"ldAction('crawl')\">&#x1F98E; B&#xF2;</button>"
"<button class=\"btn\" style=\"background:#16a085;font-size:0.8em;padding:10px\" onclick=\"ldAction('leftright')\">&#x21C4; L&#x1EAF;c Ngang</button>"
"<button class=\"btn\" style=\"background:#d35400;font-size:0.8em;padding:10px\" onclick=\"ldAction('frontback')\">&#x21C5; L&#x1EAF;c D&#x1ECD;c</button>"
"<button class=\"btn\" style=\"background:#37474f;font-size:0.8em;padding:10px\" onclick=\"ldAction('headfwd')\">&#x1F4A8; C&#xFA;i &#x110;&#x1EA7;u</button>"
"<button class=\"btn\" style=\"background:#1abc9c;font-size:0.8em;padding:10px\" onclick=\"ldAction('headback')\">&#x2B06; Ng&#x1EED;a &#x110;&#x1EA7;u</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.8em;padding:10px\" onclick=\"ldAction('kickleft')\">&#x1F9B5; &#x0110;&#xE1; Tr&#xE1;i</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.8em;padding:10px\" onclick=\"ldAction('kickright')\">&#x1F9B5; &#x0110;&#xE1; Ph&#x1EA3;i</button>"
"<button class=\"btn\" style=\"background:#e74c3c;font-size:1em;padding:14px;grid-column:1/-1;font-weight:bold;letter-spacing:1px\" onclick=\"ldStop()\">&#x23F9; D&#x1EEB;ng</button>"
"<button class=\"btn\" style=\"background:#e91e63;font-size:0.8em;padding:10px\" onclick=\"sendDogAction('dog_bow',1,2000)\">&#x1F647; C&#xFA;i Ch&#xE0;o</button>"
"<button class=\"btn\" style=\"background:#ff9800;font-size:0.8em;padding:10px\" onclick=\"fetch('/bg_play?file=/sdcard/2.mp3').catch(()=>{});sendDogAction('dog_scratch',12,50)\">&#x1F9B5; G&#xE3;i Ng&#x1EE9;a</button>"
"<button class=\"btn\" style=\"background:#d35400;font-size:0.8em;padding:10px\" onclick=\"sendDogAction('dog_pushup',3,150)\">&#x1F4AA; H&#xED;t &#x0110;&#x1EA5;t</button>"
"<button class=\"btn\" style=\"background:#f39c12;font-size:0.8em;padding:10px\" onclick=\"sendDogAction('dog_balance',2000,150)\">&#x2696; C&#xE2;n B&#x1EB1;ng</button>"
"<button class=\"btn\" style=\"background:#c0392b;font-size:0.8em;padding:10px\" onclick=\"fetch('/bg_play?file=/sdcard/3.mp3').catch(()=>{});sendDogAction('dog_toilet',3000,150)\">&#x1F92C; &#x2694; T&#x1EA5;n C&#xF4;ng</button>"
"<button class=\"btn\" style=\"background:#e67e22;font-size:0.8em;padding:10px\" onclick=\"stretchPhase(5)\">&#x1F351; L&#x1EAF;c M&#xF4;ng</button>"
"<button class=\"btn\" style=\"background:#9b59b6;font-size:0.8em;padding:10px;grid-column:1/-1\" onclick=\"sendDogAction('dog_headstand',0,4000)\">&#x1F938; Tr&#x1ED3;ng C&#xE2;y Chu&#x1ED1;i</button>"
"</div>"
"</div>"
"</div>"
"<div id=\"tab2\" class=\"tab-content\">"
"<div class=\"calibration\">"
"<div class=\"cal-section\">"
"<h3>💤 Hẹn giờ ngủ (Sleep Timer)</h3>"
"<div class=\"cal-item\">"
"<label title=\"Thời gian không hoạt động trước khi màn hình tối (Sleep idle dimming)\">😴 Sleep (tắt màn hình)</label>"
"<select id=\"sleepSec\" style=\"flex:1;padding:6px;border:2px solid #3498db;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.85em\">"
"<option value=\"-1\">Không bao giờ</option>"
"<option value=\"30\">30 giây</option>"
"<option value=\"60\">1 phút</option>"
"<option value=\"120\">2 phút</option>"
"<option value=\"180\">3 phút</option>"
"<option value=\"300\">5 phút</option>"
"<option value=\"600\">10 phút</option>"
"</select>"
"</div>"
"<div class=\"cal-item\">"
"<label title=\"Thời gian không hoạt động trước khi vào chế độ ngủ sâu tiết kiệm pin (Deep sleep shutdown)\">🔋 Deep Sleep (tắt nguồn)</label>"
"<select id=\"shutdownSec\" style=\"flex:1;padding:6px;border:2px solid #e74c3c;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.85em\">"
"<option value=\"-1\">Không bao giờ</option>"
"<option value=\"60\">1 phút</option>"
"<option value=\"120\">2 phút</option>"
"<option value=\"180\">3 phút</option>"
"<option value=\"300\">5 phút</option>"
"<option value=\"600\">10 phút</option>"
"<option value=\"900\">15 phút</option>"
"<option value=\"1800\">30 phút</option>"
"<option value=\"3600\">1 giờ</option>"
"</select>"
"</div>"
"<button class=\"btn-apply\" id=\"btnSaveSleep\" style=\"background:#9b59b6;margin-top:6px\">💾 Lưu Sleep Timer</button>"
"<div id=\"sleepStatus\" style=\"color:#8b949e;font-size:0.75em;margin-top:4px;text-align:center\"></div>"
"</div>"
"<div class=\"cal-section\">"
"<h3>⚡ Tiết kiệm pin khi nghe nhạc</h3>"
"<div style=\"display:flex;align-items:center;gap:10px;padding:8px;background:#101010;border-radius:8px\">"
"<label style=\"color:#f2f2f2;font-size:0.85em;flex:1\">🔋 Tắt LED &amp; Giảm sáng màn hình</label>"
"<label class=\"switch\"><input type=\"checkbox\" id=\"musicPowerSave\"><span class=\"slider round\"></span></label>"
"</div>"
"<div style=\"color:#8b949e;font-size:0.7em;margin-top:4px\">Bật để tắt LED và giảm sáng màn hình khi đang phát nhạc, tiết kiệm pin đáng kể.</div>"
"</div>"
"<div class=\"cal-section\" style=\"border:2px solid #8e44ad\">"
"<h3>&#x1F4E6; C&#x1EADp nh&#x1EADt Assets (Emoji Pack)</h3>"
"<div style=\"color:#8b949e;font-size:0.72em;margin-bottom:8px\">Ch&#x1ECDn g&#xF3;i emoji ho&#x1EB7;c nh&#x1EADp URL t&#xF9;y ch&#x1EC9;nh. Thi&#x1EBFt b&#x1ECB; s&#x1EBD; t&#x1EA3;i v&#xE0; kh&#x1EDFi &#x0111;&#x1ED9;ng l&#x1EA1;i.</div>"
"<div style=\"display:grid;grid-template-columns:1fr 1fr;gap:5px;margin-bottom:8px\">"
"<button id=\"epBtn0\" class=\"btn\" style=\"background:#1a0a2e;border:2px solid #8e44ad;font-size:0.78em;padding:10px;text-align:left\" onclick=\"setAssetsPreset(0)\">&#x1F7E3; Asset 1<br><small id=\"epTag0\" style=\"color:#8b949e\">asset1-v1.0</small></button>"
"<button id=\"epBtn1\" class=\"btn\" style=\"background:#1a0a14;border:2px solid #e91e63;font-size:0.78em;padding:10px;text-align:left\" onclick=\"setAssetsPreset(1)\">&#x1F338; Chiba<br><small id=\"epTag1\" style=\"color:#8b949e\">asset2</small></button>"
"<button id=\"epBtn2\" class=\"btn\" style=\"background:#0a1428;border:2px solid #3498db;font-size:0.78em;padding:10px;text-align:left\" onclick=\"setAssetsPreset(2)\">&#x1F916; Asset 3<br><small id=\"epTag2\" style=\"color:#8b949e\">asset3</small></button>"
"<button id=\"epBtn3\" class=\"btn\" style=\"background:#0a1e1a;border:2px solid #1abc9c;font-size:0.78em;padding:10px;text-align:left\" onclick=\"setAssetsPreset(3)\">&#x2728; Asset 4<br><small id=\"epTag3\" style=\"color:#8b949e\">asset4</small></button>"
"<button id=\"epBtn4\" class=\"btn\" style=\"background:#1e1400;border:2px solid #f39c12;font-size:0.78em;padding:10px;text-align:left\" onclick=\"setAssetsPreset(4)\">&#x1F579; Asset 5<br><small id=\"epTag4\" style=\"color:#8b949e\">asset5</small></button>"
"<button id=\"epBtn5\" class=\"btn\" style=\"background:#1e0a0a;border:2px solid #e74c3c;font-size:0.78em;padding:10px;text-align:left\" onclick=\"setAssetsPreset(5)\">&#x1F525; Asset 6<br><small id=\"epTag5\" style=\"color:#8b949e\">asset6</small></button>"
"<button id=\"epBtn6\" class=\"btn\" style=\"background:#0a1220;border:2px solid #2980b9;font-size:0.78em;padding:10px;text-align:left\" onclick=\"setAssetsPreset(6)\">&#x1F4A0; Asset 7<br><small id=\"epTag6\" style=\"color:#8b949e\">asset7</small></button>"
"<button id=\"epBtn7\" class=\"btn\" style=\"background:#0a1a0a;border:2px solid #27ae60;font-size:0.78em;padding:10px;text-align:left\" onclick=\"setAssetsPreset(7)\">&#x1F33F; Asset 8<br><small id=\"epTag7\" style=\"color:#8b949e\">asset8</small></button>"
"</div>"
"<input id=\"assetsUrl\" type=\"text\" style=\"width:100%;background:#101010;color:#f2f2f2;border:1px solid#8e44ad;border-radius:4px;padding:6px;font-size:0.75em;margin-bottom:6px\" value=\"https://github.com/minizjp1-ui/asset1/releases/download/assets-v1.0/assets.bin\" placeholder=\"https://github.com/.../assets.bin\">"
"<button class=\"btn\" style=\"background:#8e44ad;width:100%;font-size:0.85em;padding:10px\" id=\"btnAssetsUpdate\">&#x2B06; C&#x1EADp nh&#x1EADt Assets &amp; Reboot</button>"
"<div id=\"assetsStatus\" style=\"color:#8b949e;font-size:0.72em;margin-top:4px;text-align:center\"></div>"
"<details style=\"margin-top:8px\">"
"<summary style=\"cursor:pointer;color:#8e44ad;font-size:0.78em;user-select:none\">&#x2699; T&#xF9;y ch&#x1EC9;nh t&#xEA;n &amp; link GitHub...</summary>"
"<div style=\"margin-top:8px;padding:8px;background:#0d0d0d;border-radius:6px;border:1px solid #3d3a39\">"
"<div style=\"color:#8b949e;font-size:0.7em;margin-bottom:6px\">Nh&#x1EADp t&#xEA;n v&#xE0; link &#x0111;&#x1EA7;y &#x0111;&#x1EE7; cho t&#x1EEB;ng g&#xF3;i. L&#x01B0;u v&#xE0;o NVS, gi&#x1EEF; nguy&#xEA;n sau khi reset.</div>"
"<div style=\"display:flex;flex-direction:column;gap:6px\">"
"<div style=\"background:#0a0a0a;border:1px solid #333;border-radius:4px;padding:6px\">"
"<div style=\"display:flex;gap:4px;margin-bottom:3px\"><span style=\"color:#8e44ad;font-size:0.7em;font-weight:bold\">1</span><input id=\"epN0\" type=\"text\" style=\"flex:1;background:#101010;color:#f2f2f2;border:1px solid #555;border-radius:3px;padding:3px;font-size:0.72em\" placeholder=\"T&#xEA;n n&#xFA;t 1\"></div>"
"<input id=\"epU0\" type=\"text\" style=\"width:100%;background:#101010;color:#aaa;border:1px solid #3d3a39;border-radius:3px;padding:3px;font-size:0.68em\" placeholder=\"https://github.com/.../assets.bin\">"
"</div>"
"<div style=\"background:#0a0a0a;border:1px solid #333;border-radius:4px;padding:6px\">"
"<div style=\"display:flex;gap:4px;margin-bottom:3px\"><span style=\"color:#e91e63;font-size:0.7em;font-weight:bold\">2</span><input id=\"epN1\" type=\"text\" style=\"flex:1;background:#101010;color:#f2f2f2;border:1px solid #555;border-radius:3px;padding:3px;font-size:0.72em\" placeholder=\"T&#xEA;n n&#xFA;t 2\"></div>"
"<input id=\"epU1\" type=\"text\" style=\"width:100%;background:#101010;color:#aaa;border:1px solid #3d3a39;border-radius:3px;padding:3px;font-size:0.68em\" placeholder=\"https://github.com/.../assets.bin\">"
"</div>"
"<div style=\"background:#0a0a0a;border:1px solid #333;border-radius:4px;padding:6px\">"
"<div style=\"display:flex;gap:4px;margin-bottom:3px\"><span style=\"color:#3498db;font-size:0.7em;font-weight:bold\">3</span><input id=\"epN2\" type=\"text\" style=\"flex:1;background:#101010;color:#f2f2f2;border:1px solid #555;border-radius:3px;padding:3px;font-size:0.72em\" placeholder=\"T&#xEA;n n&#xFA;t 3\"></div>"
"<input id=\"epU2\" type=\"text\" style=\"width:100%;background:#101010;color:#aaa;border:1px solid #3d3a39;border-radius:3px;padding:3px;font-size:0.68em\" placeholder=\"https://github.com/.../assets.bin\">"
"</div>"
"<div style=\"background:#0a0a0a;border:1px solid #333;border-radius:4px;padding:6px\">"
"<div style=\"display:flex;gap:4px;margin-bottom:3px\"><span style=\"color:#1abc9c;font-size:0.7em;font-weight:bold\">4</span><input id=\"epN3\" type=\"text\" style=\"flex:1;background:#101010;color:#f2f2f2;border:1px solid #555;border-radius:3px;padding:3px;font-size:0.72em\" placeholder=\"T&#xEA;n n&#xFA;t 4\"></div>"
"<input id=\"epU3\" type=\"text\" style=\"width:100%;background:#101010;color:#aaa;border:1px solid #3d3a39;border-radius:3px;padding:3px;font-size:0.68em\" placeholder=\"https://github.com/.../assets.bin\">"
"</div>"
"<div style=\"background:#0a0a0a;border:1px solid #333;border-radius:4px;padding:6px\">"
"<div style=\"display:flex;gap:4px;margin-bottom:3px\"><span style=\"color:#f39c12;font-size:0.7em;font-weight:bold\">5</span><input id=\"epN4\" type=\"text\" style=\"flex:1;background:#101010;color:#f2f2f2;border:1px solid #555;border-radius:3px;padding:3px;font-size:0.72em\" placeholder=\"T&#xEA;n n&#xFA;t 5\"></div>"
"<input id=\"epU4\" type=\"text\" style=\"width:100%;background:#101010;color:#aaa;border:1px solid #3d3a39;border-radius:3px;padding:3px;font-size:0.68em\" placeholder=\"https://github.com/.../assets.bin\">"
"</div>"
"<div style=\"background:#0a0a0a;border:1px solid #333;border-radius:4px;padding:6px\">"
"<div style=\"display:flex;gap:4px;margin-bottom:3px\"><span style=\"color:#e74c3c;font-size:0.7em;font-weight:bold\">6</span><input id=\"epN5\" type=\"text\" style=\"flex:1;background:#101010;color:#f2f2f2;border:1px solid #555;border-radius:3px;padding:3px;font-size:0.72em\" placeholder=\"T&#xEA;n n&#xFA;t 6\"></div>"
"<input id=\"epU5\" type=\"text\" style=\"width:100%;background:#101010;color:#aaa;border:1px solid #3d3a39;border-radius:3px;padding:3px;font-size:0.68em\" placeholder=\"https://github.com/.../assets.bin\">"
"</div>"
"<div style=\"background:#0a0a0a;border:1px solid #333;border-radius:4px;padding:6px\">"
"<div style=\"display:flex;gap:4px;margin-bottom:3px\"><span style=\"color:#2980b9;font-size:0.7em;font-weight:bold\">7</span><input id=\"epN6\" type=\"text\" style=\"flex:1;background:#101010;color:#f2f2f2;border:1px solid #555;border-radius:3px;padding:3px;font-size:0.72em\" placeholder=\"T&#xEA;n n&#xFA;t 7\"></div>"
"<input id=\"epU6\" type=\"text\" style=\"width:100%;background:#101010;color:#aaa;border:1px solid #3d3a39;border-radius:3px;padding:3px;font-size:0.68em\" placeholder=\"https://github.com/.../assets.bin\">"
"</div>"
"<div style=\"background:#0a0a0a;border:1px solid #333;border-radius:4px;padding:6px\">"
"<div style=\"display:flex;gap:4px;margin-bottom:3px\"><span style=\"color:#27ae60;font-size:0.7em;font-weight:bold\">8</span><input id=\"epN7\" type=\"text\" style=\"flex:1;background:#101010;color:#f2f2f2;border:1px solid #555;border-radius:3px;padding:3px;font-size:0.72em\" placeholder=\"T&#xEA;n n&#xFA;t 8\"></div>"
"<input id=\"epU7\" type=\"text\" style=\"width:100%;background:#101010;color:#aaa;border:1px solid #3d3a39;border-radius:3px;padding:3px;font-size:0.68em\" placeholder=\"https://github.com/.../assets.bin\">"
"</div>"
"</div>"
"<button class=\"btn\" style=\"background:#6c3483;width:100%;margin-top:8px;font-size:0.82em;padding:9px\" id=\"btnEpSave\">&#x1F4BE; L&#x01B0;u c&#x1EA5;u h&#xEC;nh v&#xE0;o NVS</button>"
"<div id=\"epSaveStatus\" style=\"color:#8b949e;font-size:0.7em;margin-top:4px;text-align:center\"></div>"
"</div>"
"</details>"
"</div>"
"<div class=\"cal-section\" style=\"border:2px solid #2fd6a1\">"
"<h3>&#x1F3AD; &#x0110;i&#x1EC1;u khi&#x1EC3;n Emoji</h3>"
"<div style=\"color:#8b949e;font-size:0.72em;margin-bottom:8px\">&#x0110;&#x1EB7;t bi&#x1EC3;u c&#x1EA3;m hi&#x1EC3;n th&#x1ECB; tr&#xEA;n m&#xE0;n h&#xEC;nh robot.</div>"
"<select id=\"emojiSelect\" style=\"width:100%;background:#101010;color:#f2f2f2;border:1px solid #2fd6a1;border-radius:4px;padding:6px;font-size:0.82em;margin-bottom:6px\">"
"<option value=\"\">-- Ch&#x1ECDn bi&#x1EC3;u c&#x1EA3;m --</option>"
"<option value=\"neutral\">&#x1F610; Neutral (B&#xEC;nh th&#x01B0;&#x1EDD;ng)</option>"
"<option value=\"happy\">&#x1F601; Happy (Vui v&#x1EBB;)</option>"
"<option value=\"sad\">&#x1F622; Sad (Bu&#x1ED3;n)</option>"
"<option value=\"angry\">&#x1F621; Angry (T&#x1EE9;c gi&#x1EAD;n)</option>"
"<option value=\"shocked\">&#x1F631; Shocked (Ng&#x1EA1;c nhi&#xEA;n)</option>"
"<option value=\"winking\">&#x1F609; Winking (Nh&#xE1;y m&#x1EAFt)</option>"
"<option value=\"laughing\">&#x1F602; Laughing (C&#x01B0;&#x1EDD;i)</option>"
"<option value=\"sleepy\">&#x1F634; Sleepy (Bu&#x1ED3;n ng&#x1EE7;)</option>"
"<option value=\"cool\">&#x1F60E; Cool</option>"
"<option value=\"microchip_ai\">&#x1F916; AI Mode</option>"
"</select>"
"<input id=\"emojiCustom\" type=\"text\" style=\"width:100%;background:#101010;color:#f2f2f2;border:1px solid #2fd6a1;border-radius:4px;padding:6px;font-size:0.75em;margin-bottom:6px\" placeholder=\"Ho&#x1EB7;c nh&#x1EADp t&#xEA;n emoji t&#xF9;y ch&#x1EC9;nh...\">"
"<button class=\"btn\" style=\"background:#2fd6a1;color:#050507;width:100%;font-size:0.85em;padding:10px;font-weight:600\" id=\"btnSetEmoji\">&#x1F3AD; &#x0110;&#x1EB7;t Emoji</button>"
"<div id=\"emojiStatus\" style=\"color:#8b949e;font-size:0.72em;margin-top:4px;text-align:center\"></div>"
"</div>"
"<div class=\"cal-section\">"
"<h3>📦 Xuất / Nhập cấu hình (JSON)</h3>"
"<div style=\"display:flex;gap:6px;margin-bottom:6px\">"
"<button class=\"btn\" style=\"background:#16a085;flex:1;font-size:0.8em;padding:8px\" id=\"btnCfgExport\">📤 Xuất cấu hình</button>"
"<button class=\"btn\" style=\"background:#27ae60;flex:1;font-size:0.8em;padding:8px\" id=\"btnCfgImport\">📥 Nhập cấu hình</button>"
"</div>"
"<textarea id=\"cfgJsonArea\" rows=\"4\" style=\"width:100%;background:#101010;color:#f2f2f2;border:1px solid #1abc9c;border-radius:4px;padding:6px;font-family:monospace;font-size:0.7em;resize:vertical\" placeholder=\"Nhấn Xuất để xem JSON. Hoặc paste JSON vào đây rồi nhấn Nhập...\"></textarea>"
"<div id=\"cfgStatus\" style=\"color:#8b949e;font-size:0.7em;margin-top:4px;text-align:center\"></div>"
"</div>"
"<div class=\"cal-section\">"
"<h3>&#x1F43E; C\u1EA3m bi\u1EBFn ch\u1EA1m</h3>"
"<div class=\"cal-item\">"
"<label style=\"flex:1\">Khi ch\u1EA1m robot s\u1EBD:</label>"
"<select id=\"touchMode\" style=\"flex:1;padding:6px;border:2px solid #e67e22;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.85em\">"
"<option value=\"1\">1. G\u00E3i ng\u1EE9a</option>"
"<option value=\"2\" selected>2. B\u1EAFt tay</option>"
"<option value=\"3\">3. L\u1EAFc m\u00F4ng</option>"
"<option value=\"4\">4. Kh\u00F4ng g\u00EC c\u1EA3</option>"
"<option value=\"5\">5. Ph\u00E1t 1.mp3 + v\u1EABy \u0111u\u00F4i</option>"
"<option value=\"6\">6. \u0110\u00E1nh th\u1EE9c + ph\u00E1t 2.mp3</option>"
"<option value=\"7\">7. B\u1ECB \u0111\u00E1nh (9.mp3 + l\u00F9i + c\u00FAi)</option>"
"<option value=\"8\">8. Hi\u1EC7n \u0111\u1ED3ng h\u1ED3</option>"
"<option value=\"9\">9. Ch\u1EA1y h\u00E0nh \u0111\u1ED9ng \u0111\u00E3 record</option>"
"</select></div>"
"<button class=\"btn-apply\" id=\"btnSaveTouchMode\" style=\"background:#e67e22;margin-top:6px\" onclick=\"saveTouchMode()\">&#x1F4BE; L\u01B0u c\u00E0i \u0111\u1EB7t</button>"
"<div id=\"touchModeStatus\" style=\"color:#8b949e;font-size:0.75em;margin-top:4px;text-align:center\"></div>"
"<hr style=\"border-color:#34495e;margin:10px 0\">"
"<div class=\"cal-item\">"
"<label style=\"color:#2ecc71;font-size:0.85em;display:block;margin-bottom:6px\">&#x1F4E1; \u0110\u1ED3ng b\u1ED9 nhi\u1EC1u robot (ESP-NOW)</label>"
"<div style=\"display:flex;gap:6px;align-items:center;margin-bottom:6px\">"
"<button id=\"btnSyncToggle\" class=\"btn-apply\" style=\"flex:1;padding:10px\" onclick=\"toggleSync()\">...</button>"
"<span id=\"syncBadge\" style=\"font-size:0.75em;padding:4px 8px;border-radius:12px;background:#333;color:#aaa\">---</span>"
"</div>"
"<select id=\"syncRole\" style=\"width:100%;padding:6px;border:2px solid #2ecc71;border-radius:6px;background:#101010;color:#f2f2f2;font-size:0.85em;margin-bottom:6px\">"
"<option value=\"1\">MASTER \u2013 \u0111i\u1EC1u khi\u1EC3n t\u1EA5t c\u1EA3</option>"
"<option value=\"2\">SLAVE \u2013 nh\u1EADn l\u1EC7nh</option>"
"</select>"
"<button class=\"btn-apply\" style=\"background:#27ae60\" onclick=\"saveRole()\">\u26A1 \u0110\u1EB7t vai tr\u00F2</button>"
"<div id=\"syncStatus\" style=\"color:#8b949e;font-size:0.72em;margin-top:4px\"></div>"
"</div>"
"<div style=\"color:#8b949e;font-size:0.72em;margin-bottom:8px\">Thi&#x1EBF;t l&#x1EAD;p g&#xF3;c HOME tuy&#x1EC7;t &#x111;&#x1ED1;i cho t&#x1EEB;ng servo. K&#xE9;o &#x111;&#x1EC3; xem ngay t&#x1B0; th&#x1EBF; home, nh&#x1EA5;n L&#x01B0;u &#x111;&#x1EC3; ghi c&#x1EE9;ng v&#xE0;o NVS.</div>"
"<div class=\"cal-item\">"
"<label>&#x1F43E; Ch&#xE2;n tr&#x01B0;&#x1EDB;c tr&#xE1;i (LF)</label>"
"<div class=\"cal-row\"><input type=\"range\" id=\"trimLF\" min=\"45\" max=\"135\" value=\"90\"><span class=\"cal-value\" id=\"trimLFDisp\">90°</span></div>"
"</div>"
"<div class=\"cal-item\">"
"<label>&#x1F43E; Ch&#xE2;n tr&#x01B0;&#x1EDB;c ph&#x1EA3;i (RF)</label>"
"<div class=\"cal-row\"><input type=\"range\" id=\"trimRF\" min=\"45\" max=\"135\" value=\"90\"><span class=\"cal-value\" id=\"trimRFDisp\">90°</span></div>"
"</div>"
"<div class=\"cal-item\">"
"<label>&#x1F43E; Ch&#xE2;n sau tr&#xE1;i (LB)</label>"
"<div class=\"cal-row\"><input type=\"range\" id=\"trimLB\" min=\"45\" max=\"135\" value=\"90\"><span class=\"cal-value\" id=\"trimLBDisp\">90°</span></div>"
"</div>"
"<div class=\"cal-item\">"
"<label>&#x1F43E; Ch&#xE2;n sau ph&#x1EA3;i (RB)</label>"
"<div class=\"cal-row\"><input type=\"range\" id=\"trimRB\" min=\"45\" max=\"135\" value=\"90\"><span class=\"cal-value\" id=\"trimRBDisp\">90°</span></div>"
"</div>"
"<div style=\"display:flex;gap:6px;margin-top:8px\">"
"<button class=\"btn-apply\" id=\"btnApplyTrim\" style=\"flex:1;background:#e67e22\">&#x25B6; &#xC1;p d&#x1EE5;ng</button>"
"<button class=\"btn-apply\" id=\"btnSaveTrim\" style=\"flex:1;background:#27ae60\">&#x1F4BE; L&#x01B0;u NVS</button>"
"<button class=\"btn\" id=\"btnResetTrim\" style=\"flex:0.5;background:#c0392b;font-size:0.8em;padding:8px\">&#x21BA;</button>"
"</div>"
"<div id=\"trimStatus\" style=\"color:#8b949e;font-size:0.75em;margin-top:4px;text-align:center\"></div>"
"</div>"
"<div class=\"cal-section\">"
"<h3>&#x1F4A4; Ch&#x1EC9;nh g&#xF3;c N&#x1EB0;M Servo</h3>"
"<div style=\"color:#8b949e;font-size:0.72em;margin-bottom:8px\">Thi&#x1EBF;t l&#x1EAD;p g&#xF3;c tuy&#x1EC7;t &#x111;&#x1ED1;i khi robot n&#x1EB1;m. K&#xE9;o &#x111;&#x1EC3; xem ngay t&#x1B0; th&#x1EBF; n&#x1EB1;m, nh&#x1EA5;n L&#x01B0;u &#x111;&#x1EC3; ghi v&#xE0;o NVS.</div>"
"<div class=\"cal-item\">"
"<label>&#x1F43E; Ch&#xE2;n tr&#x01B0;&#x1EDB;c tr&#xE1;i khi n&#x1EB1;m (LF)</label>"
"<div class=\"cal-row\"><input type=\"range\" id=\"lieLF\" min=\"0\" max=\"60\" value=\"5\"><span class=\"cal-value\" id=\"lieLFDisp\">5°</span></div>"
"</div>"
"<div class=\"cal-item\">"
"<label>&#x1F43E; Ch&#xE2;n tr&#x01B0;&#x1EDB;c ph&#x1EA3;i khi n&#x1EB1;m (RF)</label>"
"<div class=\"cal-row\"><input type=\"range\" id=\"lieRF\" min=\"0\" max=\"60\" value=\"5\"><span class=\"cal-value\" id=\"lieRFDisp\">5°</span></div>"
"</div>"
"<div class=\"cal-item\">"
"<label>&#x1F43E; Ch&#xE2;n sau tr&#xE1;i khi n&#x1EB1;m (LB)</label>"
"<div class=\"cal-row\"><input type=\"range\" id=\"lieLB\" min=\"0\" max=\"60\" value=\"5\"><span class=\"cal-value\" id=\"lieLBDisp\">5°</span></div>"
"</div>"
"<div class=\"cal-item\">"
"<label>&#x1F43E; Ch&#xE2;n sau ph&#x1EA3;i khi n&#x1EB1;m (RB)</label>"
"<div class=\"cal-row\"><input type=\"range\" id=\"lieRB\" min=\"0\" max=\"60\" value=\"5\"><span class=\"cal-value\" id=\"lieRBDisp\">5°</span></div>"
"</div>"
"<div style=\"display:flex;gap:6px;margin-top:8px\">"
"<button class=\"btn-apply\" id=\"btnApplyLie\" style=\"flex:1;background:#8e44ad\">&#x25B6; &#xC1;p d&#x1EE5;ng N&#x1EB1;m</button>"
"<button class=\"btn-apply\" id=\"btnSaveLie\" style=\"flex:1;background:#16a085\">&#x1F4BE; L&#x01B0;u NVS</button>"
"<button class=\"btn\" id=\"btnResetLie\" style=\"flex:0.5;background:#7f8c8d;font-size:0.8em;padding:8px\">&#x21BA;</button>"
"</div>"
"<div id=\"lieStatus\" style=\"color:#8b949e;font-size:0.75em;margin-top:4px;text-align:center\"></div>"
"</div>"
"</div>"
"</div>"
"<div id=\"albumLightbox\" style=\"display:none;position:fixed;top:0;left:0;width:100%;height:100%;background:rgba(0,0,0,0.93);z-index:9999;flex-direction:column;align-items:center;justify-content:center\">"
"<div style=\"display:flex;gap:8px;margin-bottom:10px;padding:0 10px\">"
"<button id=\"btnLbPrev\" style=\"background:#161616;color:#fff;border:none;border-radius:6px;padding:8px 16px;font-size:1.1em;cursor:pointer\">&#x25C0;</button>"
"<button id=\"btnLbNext\" style=\"background:#161616;color:#fff;border:none;border-radius:6px;padding:8px 16px;font-size:1.1em;cursor:pointer\">&#x25B6;</button>"
"<button id=\"btnLbClose\" style=\"background:#e74c3c;color:#fff;border:none;border-radius:6px;padding:8px 16px;font-size:1.1em;cursor:pointer\">&#x2715;</button>"
"</div>"
"<img id=\"albumLightboxImg\" style=\"max-width:95vw;max-height:80vh;border-radius:8px;object-fit:contain\" src=\"\" alt=\"\">"
"<div id=\"albumLightboxCaption\" style=\"color:#f2f2f2;font-size:0.8em;margin-top:8px;text-align:center;max-width:90vw;overflow:hidden;text-overflow:ellipsis;white-space:nowrap\"></div>"
"</div>"
"<script>"
"/* switchTab defined below after SD Card section */"
"function fb(id){const b=document.getElementById(id);b.classList.add('clicked');setTimeout(()=>b.classList.remove('clicked'),150);}"
"/* LED Control */"
"let ledMode=1;"
"function updateLedColor(){"
"const c=document.getElementById('ledColor').value;"
"document.getElementById('ledColorDisp').textContent=c.toUpperCase();"
"const r=parseInt(c.substr(1,2),16);"
"const g=parseInt(c.substr(3,2),16);"
"const b=parseInt(c.substr(5,2),16);"
"const br=document.getElementById('ledBrightness').value;"
"const spd=document.getElementById('ledSpeed').value;"
"fetch('/led?r='+r+'&g='+g+'&b='+b+'&br='+br+'&mode='+ledMode+'&speed='+spd);"
"}"
"function setLedMode(m){"
"ledMode=m;"
"document.querySelectorAll('.led-mode-btn').forEach(b=>b.classList.remove('active'));"
"document.querySelector('.led-mode-btn[data-mode=\"'+m+'\"]').classList.add('active');"
"updateLedColor();"
"}"
"if(document.getElementById('ledColor')){"
"document.getElementById('ledColor').oninput=updateLedColor;"
"document.getElementById('ledBrightness').oninput=()=>{"
"document.getElementById('ledBrightnessDisp').textContent=document.getElementById('ledBrightness').value;"
"updateLedColor();"
"};"
"document.getElementById('ledSpeed').oninput=()=>{"
"document.getElementById('ledSpeedDisp').textContent=document.getElementById('ledSpeed').value;"
"updateLedColor();"
"};"
"document.querySelectorAll('.led-mode-btn').forEach(b=>{"
"b.onclick=()=>setLedMode(parseInt(b.dataset.mode));"
"});"
"document.querySelectorAll('[data-color]').forEach(b=>{"
"b.onclick=()=>{"
"document.getElementById('ledColor').value=b.dataset.color;"
"updateLedColor();"
"};"
"});"
"document.getElementById('btnSaveLed').onclick=()=>{"
"fetch('/led?save=1');"
"document.getElementById('btnSaveLed').textContent='✅ Đã lưu!';"
"setTimeout(()=>document.getElementById('btnSaveLed').textContent='💾 Lưu LED',1500);"
"};"
"/* Load LED state */"
"fetch('/get_led').then(r=>r.json()).then(d=>{"
"if(d.r!==undefined&&d.g!==undefined&&d.b!==undefined){"
"const hex='#'+d.r.toString(16).padStart(2,'0')+d.g.toString(16).padStart(2,'0')+d.b.toString(16).padStart(2,'0');"
"document.getElementById('ledColor').value=hex;"
"document.getElementById('ledColorDisp').textContent=hex.toUpperCase();"
"}"
"if(d.br!==undefined){document.getElementById('ledBrightness').value=d.br;document.getElementById('ledBrightnessDisp').textContent=d.br;}"
"if(d.speed!==undefined){document.getElementById('ledSpeed').value=d.speed;document.getElementById('ledSpeedDisp').textContent=d.speed;}"
"if(d.mode!==undefined){"
"ledMode=d.mode;"
"document.querySelectorAll('.led-mode-btn').forEach(b=>b.classList.remove('active'));"
"const activeBtn=document.querySelector('.led-mode-btn[data-mode=\"'+d.mode+'\"]');"
"if(activeBtn)activeBtn.classList.add('active');"
"}"
"});"
"}"
"/* Music Player */"
"let musicPollTimer=null;"
"document.getElementById('btnMusicPlay').onclick=()=>{"
"const song=document.getElementById('musicSearch').value.trim();"
"if(!song){document.getElementById('musicTitle').textContent='Vui long nhap ten bai hat!';return;}"
"const artist=document.getElementById('musicArtist').value.trim();"
"document.getElementById('musicTitle').textContent='Dang tim: '+song+'...';"
"document.getElementById('musicStatus').textContent='';"
"document.getElementById('lyricCurrent').textContent='Dang tai...';"
"document.getElementById('btnMusicPlay').classList.add('running');"
"fetch('/music_search?song='+encodeURIComponent(song)+'&artist='+encodeURIComponent(artist))"
".then(r=>r.json()).then(d=>{"
"document.getElementById('btnMusicPlay').classList.remove('running');"
"if(d.status==='ok'){startMusicPoll();}else{document.getElementById('musicTitle').textContent=d.msg||'Loi tim bai hat!';}"
"}).catch(()=>{document.getElementById('btnMusicPlay').classList.remove('running');document.getElementById('musicTitle').textContent='Loi ket noi!';});"
"};"
"document.getElementById('btnMusicStop').onclick=()=>{fetch('/music_stop');stopMusicPoll();document.getElementById('musicTitle').textContent='Da dung';document.getElementById('musicStatus').textContent='';document.getElementById('lyricCurrent').textContent='';document.getElementById('lyricPrev').textContent='';document.getElementById('lyricNext').textContent='';document.getElementById('musicTime').textContent='';};"
"function maskUrl(u){return u;}"
"document.getElementById('btnSetServer').onclick=()=>{"
"const url=document.getElementById('musicServerUrl').value.trim();"
"if(!url){document.getElementById('serverStatus').textContent='Vui lòng nhập URL!';return;}"
"if(url.startsWith('****')){document.getElementById('serverStatus').textContent='⚠️ Nhập URL đầy đủ để thay đổi!';return;}"
"const btn=document.getElementById('btnSetServer');"
"const st=document.getElementById('serverStatus');"
"btn.textContent='...';st.textContent='Đang lưu...';"
"fetch('/music_server?url='+encodeURIComponent(url)).then(r=>r.json()).then(d=>{"
"if(d.status==='ok'){btn.textContent='✅ Chọn';st.textContent='✅ Đang dùng Server 1: '+maskUrl(url);document.getElementById('musicServerUrl').value=maskUrl(url);"
"document.getElementById('btnSetServer').style.background='#27ae60';"
"document.getElementById('btnSetServer2').style.background='#7f8c8d';"
"}else{btn.textContent='❌ Chọn';st.textContent='❌ Lỗi!';}"
"setTimeout(()=>{btn.textContent='✅ Chọn';},2000);"
"}).catch(()=>{btn.textContent='❌ Chọn';st.textContent='❌ Lỗi kết nối!';setTimeout(()=>{btn.textContent='✅ Chọn';},2000);});"
"};"
"document.getElementById('btnSetServer2').onclick=()=>{"
"const url=document.getElementById('musicServerUrl2').value.trim();"
"if(!url){document.getElementById('serverStatus').textContent='Vui lòng nhập URL!';return;}"
"if(url.startsWith('****')){document.getElementById('serverStatus').textContent='⚠️ Nhập URL đầy đủ để thay đổi!';return;}"
"const btn=document.getElementById('btnSetServer2');"
"const st=document.getElementById('serverStatus');"
"btn.textContent='...';st.textContent='Đang lưu...';"
"fetch('/music_server?url='+encodeURIComponent(url)).then(r=>r.json()).then(d=>{"
"if(d.status==='ok'){btn.textContent='✅ Chọn';st.textContent='✅ Đang dùng Server 2: '+maskUrl(url);document.getElementById('musicServerUrl2').value=maskUrl(url);"
"document.getElementById('btnSetServer2').style.background='#9b59b6';"
"document.getElementById('btnSetServer').style.background='#7f8c8d';"
"fetch('/music_server2?url='+encodeURIComponent(url));"
"}else{btn.textContent='❌ Chọn';st.textContent='❌ Lỗi!';}"
"setTimeout(()=>{btn.textContent='✅ Chọn';},2000);"
"}).catch(()=>{btn.textContent='❌ Chọn';st.textContent='❌ Lỗi kết nối!';setTimeout(()=>{btn.textContent='✅ Chọn';},2000);});"
"};"
"document.getElementById('musicSearch').addEventListener('keydown',(e)=>{if(e.key==='Enter'){document.getElementById('btnMusicPlay').click();}});"
"document.getElementById('btnStreamUrlPlay').onclick=()=>{"
"const url=document.getElementById('streamUrlInput').value.trim();"
"if(!url){document.getElementById('musicTitle').textContent='Vui lòng nhập URL stream!';return;}"
"document.getElementById('musicTitle').textContent='Đang kết nối...';"
"document.getElementById('musicStatus').textContent='';"
"document.getElementById('btnStreamUrlPlay').classList.add('running');"
"fetch('/music_stream_url?url='+encodeURIComponent(url)).then(r=>r.json()).then(d=>{"
"document.getElementById('btnStreamUrlPlay').classList.remove('running');"
"if(d.status==='ok'){startMusicPoll();}else{document.getElementById('musicTitle').textContent=d.msg||'Lỗi phát URL!';}"
"}).catch(()=>{document.getElementById('btnStreamUrlPlay').classList.remove('running');document.getElementById('musicTitle').textContent='Lỗi kết nối!';});"
"};"
"document.getElementById('btnStreamUrlStop').onclick=()=>{fetch('/music_stop');stopMusicPoll();document.getElementById('musicTitle').textContent='Đã dừng';document.getElementById('musicStatus').textContent='';document.getElementById('lyricCurrent').textContent='';document.getElementById('lyricPrev').textContent='';document.getElementById('lyricNext').textContent='';document.getElementById('musicTime').textContent='';};"
"document.getElementById('streamUrlInput').addEventListener('keydown',(e)=>{if(e.key==='Enter'){document.getElementById('btnStreamUrlPlay').click();}});"
"document.getElementById('btnSetTvServer').onclick=()=>{"
"const url=document.getElementById('tvServerUrl').value.trim();"
"if(!url){document.getElementById('tvServerStatus').textContent='Vui l\u00f2ng nh\u1eadp URL!';return;}"
"const btn=document.getElementById('btnSetTvServer');"
"const st=document.getElementById('tvServerStatus');"
"btn.textContent='...';st.textContent='\u0110ang l\u01b0u...';"
"fetch('/minitv_server?url='+encodeURIComponent(url)).then(r=>r.json()).then(d=>{"
"if(d.status==='ok'){btn.textContent='\u2705 L\u01b0u';st.textContent='\u2705 \u0110\u00e3 l\u01b0u: '+url;}else{btn.textContent='\u274c L\u01b0u';st.textContent='\u274c L\u1ed7i!';}"
"setTimeout(()=>{btn.textContent='\u2705 L\u01b0u';},2000);"
"}).catch(()=>{btn.textContent='\u274c L\u01b0u';st.textContent='\u274c L\u1ed7i k\u1ebft n\u1ed1i!';setTimeout(()=>{btn.textContent='\u2705 L\u01b0u';},2000);});"
"};" 
"document.getElementById('btnSetSerper').onclick=()=>{"
"const k1=document.getElementById('serperKey').value.trim();"
"const k2=document.getElementById('serperKey2').value.trim();"
"const k3=document.getElementById('serperKey3').value.trim();"
"const gb=document.getElementById('btnSetSerper');"
"const gs=document.getElementById('serperStatus');"
"if(!k1){gs.textContent='Vui l\u00f2ng nh\u1eadp \u00edt nh\u1ea5t Key 1!';return;}"
"gb.textContent='...';gs.textContent='\u0110ang l\u01b0u...';"
"let url=k1?'/google_api?key='+encodeURIComponent(k1):'/google_api?clear=1';"
"if(k1&&k2)url+='&key2='+encodeURIComponent(k2);"
"if(k1&&k3)url+='&key3='+encodeURIComponent(k3);"
"fetch(url).then(r=>r.json()).then(d=>{"
"const cnt=d.key_count||0;if(d.status==='ok'){gb.textContent='\u2705 L\u01b0u';gs.textContent=cnt?'\u2705 \u0110\u00e3 l\u01b0u '+cnt+' key':'\u2705 \u0110\u00e3 x\u00f3a key (\u1ea3nh d\u00f9ng mi\u1ec5n ph\u00ed)';}else{gb.textContent='\u274c L\u01b0u';gs.textContent='\u274c L\u1ed7i!';}"
"setTimeout(()=>{gb.textContent='\u2705 L\u01b0u Keys';},2000);"
"}).catch(()=>{gb.textContent='\u274c L\u01b0u';gs.textContent='\u274c L\u1ed7i k\u1ebft n\u1ed1i!';setTimeout(()=>{gb.textContent='\u2705 L\u01b0u Keys';},2000);});"
"};"
"document.getElementById('aiRolePreset').onchange=()=>{"
"const v=document.getElementById('aiRolePreset').value;"
"document.getElementById('aiRoleCustomBox').style.display=v==='99'?'':'none';"
"};"
"document.getElementById('btnSetRole').onclick=()=>{"
"const preset=document.getElementById('aiRolePreset').value;"
"const custom=document.getElementById('aiRoleCustom').value.trim();"
"const rb=document.getElementById('btnSetRole');"
"const rs=document.getElementById('aiRoleStatus');"
"rb.textContent='...';rs.textContent='\u0110ang l\u01b0u...';"
"let url='/ai_role?preset='+encodeURIComponent(preset);"
"if(preset==='99'&&custom)url+='&custom='+encodeURIComponent(custom.substring(0,120));"
"fetch(url).then(r=>r.json()).then(d=>{"
"if(d.status==='ok'){rb.textContent='\u2705 \u00c1p d\u1ee5ng';rs.textContent='\u2705 \u0110\u00e3 l\u01b0u — kh\u1edfi \u0111\u1ed9ng l\u1ea1i \u0111\u1ec3 \u00e1p d\u1ee5ng';}else{rb.textContent='\u274c L\u1ed7i';rs.textContent='\u274c L\u1ed7i!';}setTimeout(()=>{rb.textContent='\u2705 \u00c1p d\u1ee5ng vai tr\u00f2';},2000);"
"}).catch(()=>{rb.textContent='\u274c L\u1ed7i';rs.textContent='\u274c L\u1ed7i k\u1ebft n\u1ed1i!';setTimeout(()=>{rb.textContent='\u2705 \u00c1p d\u1ee5ng vai tr\u00f2';},2000);});"
"};"
"function startMusicPoll(){stopMusicPoll();musicPollTimer=setInterval(pollMusicStatus,800);}"
"function stopMusicPoll(){if(musicPollTimer){clearInterval(musicPollTimer);musicPollTimer=null;}}"
"function pollMusicStatus(){"
"fetch('/music_status').then(r=>r.json()).then(d=>{"
"document.getElementById('musicTitle').textContent=d.title||'---';"
"document.getElementById('musicArtistDisp').textContent=d.artist||'';"
"document.getElementById('musicStatus').textContent=d.status||'';"
"const mins=Math.floor(d.time_ms/60000);const secs=Math.floor((d.time_ms%60000)/1000);"
"document.getElementById('musicTime').textContent=mins+':'+String(secs).padStart(2,'0');"
"if(d.lyric){document.getElementById('lyricCurrent').textContent=d.lyric;}"
"if(d.lyric_prev){document.getElementById('lyricPrev').textContent=d.lyric_prev;}else{document.getElementById('lyricPrev').textContent='';}"
"if(d.lyric_next){document.getElementById('lyricNext').textContent=d.lyric_next;}else{document.getElementById('lyricNext').textContent='';}"
"if(d.state===0){stopMusicPoll();document.getElementById('musicStatus').textContent='Ket thuc';}"
"}).catch(()=>{});}"
"/* SD Card Player */"
"let sdCurrentPath='/sdcard';"
"let sdPollTimer=null;"
"function sdLoadDir(path){"
"sdCurrentPath=path;"
"document.getElementById('sdPath').textContent=path;"
"document.getElementById('sdFileList').innerHTML='<div style=\"color:#8b949e\">Đang tải...</div>';"
"fetch('/sd_list?path='+encodeURIComponent(path)).then(r=>r.json()).then(d=>{"
"if(!d.mounted){document.getElementById('sdStatus').textContent='❌ Thẻ nhớ không có';document.getElementById('sdFileList').innerHTML='';return;}"
"document.getElementById('sdStatus').textContent='✅ SD: '+d.total+' file MP3';"
"let html='';"
"if(path!=='/sdcard'){html+='<div style=\"padding:6px;cursor:pointer;color:#ff9800;border-bottom:1px solid #34495e\" onclick=\"sdLoadDir(\\''+path.substring(0,path.lastIndexOf('/'))+'\\')\">&#128193; .. (Quay lại)</div>';}"
"d.files.forEach(f=>{"
"if(f.dir){html+='<div style=\"padding:6px;cursor:pointer;color:#3498db;border-bottom:1px solid #34495e\" onclick=\"sdLoadDir(\\''+f.path+'\\')\">&#128193; '+f.name+'</div>';}"
"else{const sz=f.size>1048576?(f.size/1048576).toFixed(1)+'MB':(f.size/1024).toFixed(0)+'KB';"
"html+='<div style=\"padding:6px;cursor:pointer;color:#f2f2f2;border-bottom:1px solid #34495e;display:flex;justify-content:space-between;align-items:center\" onclick=\"sdPlayFile(\\''+f.path.replace(/'/g,\"\\\\'\")+'\\')\"><span>&#9835; '+f.name+'</span><span style=\"color:#8b949e;font-size:0.7em\">'+sz+'</span></div>';}"
"});"
"if(d.files.length===0)html='<div style=\"color:#8b949e;padding:10px;text-align:center\">Thư mục trống</div>';"
"document.getElementById('sdFileList').innerHTML=html;"
"}).catch(()=>{document.getElementById('sdFileList').innerHTML='<div style=\"color:#e74c3c\">Lỗi kết nối</div>';});}"
"function sdPlayFile(path){sdSelectedFile=path;fetch('/sd_play?path='+encodeURIComponent(path)).then(r=>r.json()).then(d=>{if(d.status==='ok'){startSdPoll();}});}"
"document.getElementById('btnSdPlayAll').onclick=()=>{fetch('/sd_play_all?path='+encodeURIComponent(sdCurrentPath)).then(r=>r.json()).then(d=>{document.getElementById('sdTrackName').textContent='Đang phát...';startSdPoll();});};"
"document.getElementById('btnSdStop').onclick=()=>{fetch('/sd_stop');stopSdPoll();document.getElementById('sdTrackName').textContent='Đã dừng';document.getElementById('sdTrackInfo').textContent='';};"
"document.getElementById('btnSdPrev').onclick=()=>{fetch('/sd_prev');startSdPoll();};"
"document.getElementById('btnSdNext').onclick=()=>{fetch('/sd_next');startSdPoll();};"
"document.getElementById('btnSdPause').onclick=()=>{fetch('/sd_pause').then(r=>r.json()).then(d=>{document.getElementById('btnSdPause').textContent=d.paused?'▶ Tiếp tục':'⏸ Tạm Dừng';});};"
"(function(){var sel=document.getElementById('sdRepeatMode');if(!sel){console.error('sdRepeatMode not found');return;}"
"sel.addEventListener('change',function(){var m=sel.value;console.log('Repeat mode->'+m);"
"fetch('/sd_repeat?mode='+m).then(function(r){return r.json();}).then(function(d){console.log('Server confirmed mode:'+d.mode);sel.style.borderColor=d.mode==m?'#2ecc71':'#e74c3c';"
"setTimeout(function(){sel.style.borderColor='#9b59b6';},1500);}).catch(function(e){console.error('Repeat fetch error:',e);sel.style.borderColor='#e74c3c';});});"
"})();"
"function loadSdRepeatMode(){fetch('/sd_repeat').then(r=>r.json()).then(d=>{document.getElementById('sdRepeatMode').value=d.mode;}).catch(()=>{});}"
"function startSdPoll(){stopSdPoll();sdPollTimer=setInterval(pollSdStatus,1000);}"
"function stopSdPoll(){if(sdPollTimer){clearInterval(sdPollTimer);sdPollTimer=null;}}"
"function pollSdStatus(){"
"fetch('/sd_status').then(r=>r.json()).then(d=>{"
"if(d.track){const nm=d.track.split('/').pop();document.getElementById('sdTrackName').textContent=nm;}"
"document.getElementById('sdTrackInfo').textContent='Bài '+(d.index+1)+'/'+d.total+' | '+(d.state===1?'▶ Đang phát':d.state===2?'⏸ Tạm dừng':'⏹ Dừng');"
"document.getElementById('btnSdPause').textContent=d.state===2?'▶ Tiếp tục':'⏸ Tạm Dừng';"
"if(typeof d.repeat_mode!=='undefined'){document.getElementById('sdRepeatMode').value=d.repeat_mode;}"
"if(d.state===0){stopSdPoll();}"
"}).catch(()=>{});}"
"/* Auto-load SD on tab switch */"
"const origSwitch=switchTab;"
"function switchTab(n){"
"document.querySelectorAll('.tab-content').forEach(t=>t.classList.remove('active'));"
"document.querySelectorAll('.tab').forEach(t=>t.classList.remove('active'));"
"document.getElementById('tab'+n).classList.add('active');"
"var tb=document.querySelector('.tab[data-tab=\"'+n+'\"]');if(tb)tb.classList.add('active');"
"stopSdPoll();stopRadioPoll();"
"if(n===3){"
"fetch('/minitv_server').then(r=>r.json()).then(d=>{if(d.url){document.getElementById('tvServerUrl').value=d.url;document.getElementById('tvServerStatus').textContent='\u2705 Hi\u1ec7n t\u1ea1i: '+d.url;}}).catch(()=>{});"
"fetch('/google_api').then(r=>r.json()).then(d=>{if(d.key){document.getElementById('serperKey').value=d.key;document.getElementById('serperStatus').textContent='\u2705 \u0110ang d\u00f9ng Serper API';}else{document.getElementById('serperStatus').textContent='Tr\u1ed1ng: d\u00f9ng ngu\u1ed3n mi\u1ec5n ph\u00ed';}}).catch(()=>{});"
"fetch('/ai_role').then(r=>r.json()).then(d=>{const presets=['M\u1eb7c \u0111\u1ecbnh (miniZdog)','Gia s\u01b0 To\u00e1n ti\u1ec3u h\u1ecdc','Gia s\u01b0 Ti\u1ebfng Anh','Ng\u01b0\u1eddi k\u1ec3 chuy\u1ec7n','B\u1ea1n ch\u01a1i vui nh\u1ed9n'];const p=d.preset||0;document.getElementById('aiRolePreset').value=p===99?'99':String(p);if(p===99){document.getElementById('aiRoleCustomBox').style.display='';document.getElementById('aiRoleCustom').value=d.text||'';}document.getElementById('aiRoleStatus').textContent=d.text?'\u2705 '+d.text.substring(0,40)+'...':'Ch\u01b0a thi\u1ebft l\u1eadp';}).catch(()=>{});"
"fetch('/music_server').then(r=>r.json()).then(d=>{if(d.url){const cur=d.url;"
"document.getElementById('musicServerUrl').value=maskUrl(cur);"
"fetch('/music_server2').then(r=>r.json()).then(d2=>{"
"if(d2.url){document.getElementById('musicServerUrl2').value=maskUrl(d2.url);}"
"if(d2.url&&cur===d2.url){document.getElementById('serverStatus').textContent='✅ Đang dùng Server 2: '+maskUrl(cur);"
"document.getElementById('btnSetServer2').style.background='#9b59b6';document.getElementById('btnSetServer').style.background='#7f8c8d';}"
"else{document.getElementById('serverStatus').textContent='✅ Đang dùng Server 1: '+maskUrl(cur);"
"document.getElementById('btnSetServer').style.background='#27ae60';document.getElementById('btnSetServer2').style.background='#7f8c8d';}"
"}).catch(()=>{document.getElementById('serverStatus').textContent='Server: '+maskUrl(cur);});"
"}}).catch(()=>{});"
"}"
"if(n===4){sdLoadDir(sdCurrentPath);loadSdRepeatMode();startSdPoll();micRecLoadList();}"
"if(n===5){loadChatHistory();}"
"if(n===6){loadAlarms();loadAlarmMusicList();}"
"if(n===7){loadRadioStatus();startRadioPoll();loadRadioEditor();}"
"if(n===9){loadAlbumDir(albumCurrentPath);}"
"if(n===10){loadAviFiles();}"
"if(n===11){loadAudioFiles();}"
"if(n===15){loadActName(2);recLoadNVSN(2);}"
"if(n===16){loadActName(3);recLoadNVSN(3);}"
"if(n===17){/* DK2 - joystick initialized on DOM ready */}"
""
"}"
"let ldTimer=null,ldJoySpeed=0,ldStopTids=[];"
"function ldStartAction(cmd){"
"ldStopTids.forEach(clearTimeout);ldStopTids=[];"
"if(ldTimer)clearInterval(ldTimer);"
"function _spd(){return ldJoySpeed>0?ldJoySpeed:parseInt(document.getElementById('ldSpeed').value);}"
"fetch('/minizdog_action?cmd='+cmd+'&speed='+_spd(),{method:'GET'}).catch(()=>{});"
"ldTimer=setInterval(()=>fetch('/minizdog_action?cmd='+cmd+'&speed='+_spd(),{method:'GET'}).catch(()=>{}),200);"
"}"
"function ldStop(){"
"if(ldTimer){clearInterval(ldTimer);ldTimer=null;}"
"fetch('/minizdog_action?cmd=stop',{method:'GET'}).catch(()=>{});"
"}"
"function ldAction(cmd){"
"const spd=parseInt(document.getElementById('ldSpeed').value);"
"fetch('/minizdog_action?cmd='+cmd+'&speed='+spd,{method:'GET'}).catch(()=>{});"
"if(_rec&&_rec.on){var _n=Date.now();"
"if(_rec.last){_rec.last.dur=_n-_rec.last.t;_rec.seq.push(_rec.last);_rec.last=null;}"
"if(cmd!=='stop'){_rec.last={cmd:cmd,name:cmd,t:_n,dur:500};}recRefresh();}"
"}"
"function stretchPhase(p){"
"var spd=document.getElementById('stretchSpd')?document.getElementById('stretchSpd').value:6;"
"fetch('/stretch_phase?p='+p+'&speed='+spd,{method:'GET'}).catch(()=>{});"
"const el=document.getElementById('stretchPhaseStatus');"
"if(el){el.textContent='Phase '+p+' | toc do '+spd;setTimeout(()=>{el.textContent='';},2000);}"
"}"
"function lrPhase(p){"
"var spd=document.getElementById('stretchSpd')?document.getElementById('stretchSpd').value:6;"
"fetch('/leftright_phase?p='+p+'&speed='+spd,{method:'GET'}).catch(()=>{});"
"var el=document.getElementById('stretchPhaseStatus');"
"if(el){el.textContent='LR phase '+p+' | speed '+spd;setTimeout(()=>{el.textContent='';},2000);}"
"}"
"function fbPhase(p){"
"var spd=document.getElementById('stretchSpd')?document.getElementById('stretchSpd').value:6;"
"fetch('/frontback_phase?p='+p+'&speed='+spd,{method:'GET'}).catch(()=>{});"
"var el=document.getElementById('stretchPhaseStatus');"
"if(el){el.textContent='FB phase '+p+' | speed '+spd;setTimeout(()=>{el.textContent='';},2000);}"
"}"
"var _rec={on:false,seq:[],last:null,playing:false,tids:[]};"
"function recAction(cmd,name){"
"var spd=document.getElementById('ldSpeed')?parseInt(document.getElementById('ldSpeed').value):6;"
"fetch('/minizdog_action?cmd='+cmd+'&speed='+spd,{method:'GET'}).catch(()=>{});"
"if(!_rec.on)return;"
"var now=Date.now();"
"if(_rec.last){_rec.last.dur=now-_rec.last.t;_rec.seq.push(_rec.last);_rec.last=null;}"
"if(cmd!=='stop'){_rec.last={cmd:cmd,name:name,t:now,dur:500};}"
"recRefresh();"
"}"
"function recDogAction(cmd,p1,p2,name){"
"fetch('/action?cmd='+cmd+'&p1='+p1+'&p2='+p2,{method:'GET'}).catch(()=>{});"
"if(!_rec.on)return;"
"var now=Date.now();"
"if(_rec.last){_rec.last.dur=now-_rec.last.t;_rec.seq.push(_rec.last);_rec.last=null;}"
"_rec.last={cmd:cmd,name:name,t:now,dur:2000,dog:true,p1:p1,p2:p2};"
"recRefresh();"
"}"
"function recToggle(){"
"if(!_rec.on){"
"_rec.seq=[];_rec.last=null;_rec.on=true;"
"var b=document.getElementById('recBtn');"
"if(b){b.textContent='\\u23F9 K\\u1EBFt Th\\xFAc Ghi';b.style.background='#c0392b';}"
"document.getElementById('recStatus').textContent='\\u23FA \\u0110ang ghi... click c\\xE1c n\\xFAt h\\xE0nh \\u0111\\u1ED9ng';"
"}else{"
"var now=Date.now();"
"if(_rec.last){_rec.last.dur=now-_rec.last.t;_rec.seq.push(_rec.last);_rec.last=null;}"
"_rec.on=false;"
"fetch('/minizdog_action?cmd=stop').catch(()=>{});"
"var b=document.getElementById('recBtn');"
"if(b){b.textContent='\\u23FA Ghi';b.style.background='#e74c3c';}"
"document.getElementById('recStatus').textContent='\\u2714 \\u0110\\xE3 ghi '+_rec.seq.length+' b\\u01B0\\u1EDBc';"
"recRefresh();"
"recSaveNVS();"
"}"
"}"
"function recPlay(){"
"if(_rec.playing||_rec.seq.length===0)return;"
"_rec.playing=true;"
"fetch('/bg_play?file=/sdcard/dance.mp3').catch(()=>{});"
"var spd=document.getElementById('ldSpeed')?parseInt(document.getElementById('ldSpeed').value):6;"
"document.getElementById('recStatus').textContent='\\u25B6 \\u0110ang ph\\xE1t '+_rec.seq.length+' b\\u01B0\\u1EDBc...';"
"var t=0;"
"_rec.seq.forEach(function(step,i){"
"var tid=setTimeout(function(){"
"var url=step.rawUrl?step.rawUrl:(step.dog?'/action?cmd='+step.cmd+'&p1='+step.p1+'&p2='+step.p2:'/minizdog_action?cmd='+step.cmd+'&speed='+spd);"
"fetch(url).catch(()=>{});"
"document.getElementById('recStatus').textContent='\\u25B6 B\\u01B0\\u1EDBc '+(i+1)+'/'+_rec.seq.length+': '+step.name;"
"},t);"
"_rec.tids.push(tid);t+=step.dur;"
"});"
"var endTid=setTimeout(function(){"
"fetch('/minizdog_action?cmd=stop').catch(()=>{});"
"fetch('/bg_stop').catch(()=>{});"
"_rec.playing=false;_rec.tids=[];"
"document.getElementById('recStatus').textContent='\\u2714 Ph\\xE1t xong';"
"},t);"
"_rec.tids.push(endTid);"
"}"
"function recStop(){"
"_rec.tids.forEach(function(id){clearTimeout(id);});_rec.tids=[];_rec.playing=false;"
"fetch('/minizdog_action?cmd=stop').catch(()=>{});"
"fetch('/bg_stop').catch(()=>{});"
"document.getElementById('recStatus').textContent='\\u23F9 D\\u1EEB ng ph\\xE1t';"
"}"
"function recClear(){"
"recStop();_rec.seq=[];_rec.last=null;"
"document.getElementById('recStatus').textContent='Tr\\u1ED1ng \\u2014 ch\\u01B0a c\\xF3 b\\u01B0\\u1EDBc n\\xE0o';"
"recRefresh();"
"}"
"function recRefresh(){"
"var el=document.getElementById('recList');"
"var cnt=document.getElementById('recCount');"
"var tot=document.getElementById('recTotal');"
"if(cnt)cnt.textContent=_rec.seq.length;"
"if(tot){var ms=_rec.seq.reduce(function(a,s){return a+s.dur;},0);tot.textContent=ms;}"
"if(!el)return;"
"if(_rec.seq.length===0){el.innerHTML='<em style=\"color:#8b949e\">Ch\\u01B0a c\\xF3 b\\u01B0\\u1EDBc n\\xE0o</em>';return;}"
"var html='';"
"_rec.seq.forEach(function(s,i){"
"html+='<div style=\"display:flex;align-items:center;gap:6px;margin-bottom:3px\">';"
"html+='<span style=\"color:#1abc9c;min-width:20px\">'+(i+1)+'.</span>';"
"html+='<span style=\"flex:1;color:#f2f2f2\">'+s.name+'</span>';"
"html+='<span style=\"color:#8b949e;font-size:0.85em\">'+s.dur+'ms</span>';"
"html+='<button onclick=\"_rec.seq.splice('+i+',1);recRefresh();\" style=\"background:#c0392b;border:none;color:#fff;padding:1px 5px;border-radius:3px;cursor:pointer;font-size:0.75em\">&#x2715;</button>';"
"html+='</div>';"
"});"
"el.innerHTML=html;"
"}"
"function recServo(url,name){"
"fetch(url,{method:'GET'}).catch(()=>{});"
"if(!_rec.on)return;"
"var now=Date.now();"
"if(_rec.last){_rec.last.dur=now-_rec.last.t;_rec.seq.push(_rec.last);_rec.last=null;}"
"_rec.last={name:name,t:now,dur:500,rawUrl:url};"
"recRefresh();}"
"function ldSendServos(){"
"const lf=document.getElementById('ldLF').value;"
"const rf=document.getElementById('ldRF').value;"
"const lb=document.getElementById('ldLB').value;"
"const rb=document.getElementById('ldRB').value;"
"fetch('/minizdog_servo?lf='+lf+'&rf='+rf+'&lb='+lb+'&rb='+rb).catch(()=>{});"
"}"
"function ldResetServos(){"
"['ldLF','ldRF','ldLB','ldRB'].forEach(id=>{document.getElementById(id).value=90;document.getElementById(id+'v').textContent='90';});"
"ldSendServos();"
"}"
"function ldLoadServos(){"
"fetch('/servo_home').then(r=>r.json()).then(d=>{"
"if(d.lf!==undefined){document.getElementById('ldLF').value=d.lf;document.getElementById('ldLFv').textContent=d.lf;}"
"if(d.rf!==undefined){document.getElementById('ldRF').value=d.rf;document.getElementById('ldRFv').textContent=d.rf;}"
"if(d.lb!==undefined){document.getElementById('ldLB').value=d.lb;document.getElementById('ldLBv').textContent=d.lb;}"
"if(d.rb!==undefined){document.getElementById('ldRB').value=d.rb;document.getElementById('ldRBv').textContent=d.rb;}"
"}).catch(()=>{});"
"}"
"(function(){"
"var base=document.getElementById('ldJoyBase');"
"var knob=document.getElementById('ldJoyKnob');"
"if(!base||!knob)return;"
"var R=108,DEAD=22,active=false,cx=0,cy=0,curCmd=null;"
"function gc(){var r=base.getBoundingClientRect();cx=r.left+r.width/2;cy=r.top+r.height/2;}"
"function mv(e){if(!active)return;e.preventDefault();"
"var dx=e.clientX-cx,dy=e.clientY-cy,d=Math.sqrt(dx*dx+dy*dy);"
"var cd=Math.min(d,R),a=Math.atan2(dy,dx);"
"knob.style.transform='translate(calc(-50% + '+Math.cos(a)*cd+'px),calc(-50% + '+Math.sin(a)*cd+'px))';"
"var cmd=null,disp=document.getElementById('ldJoySpeedDisp');"
"if(d>DEAD){var deg=a*180/Math.PI;"
"if(deg>-45&&deg<=45)cmd='right';"
"else if(deg>45&&deg<=135)cmd='backward';"
"else if(deg>-135&&deg<=-45)cmd='forward';"
"else cmd='left';"
"ldJoySpeed=Math.max(2,Math.min(10,Math.round(2+(d-DEAD)/(R-DEAD)*8)));"
"if(disp)disp.textContent=ldJoySpeed;}"
"else{ldJoySpeed=0;if(disp)disp.textContent='\u2014';}"
"if(cmd!==curCmd){curCmd=cmd;if(cmd)ldStartAction(cmd);else ldStop();}}"
"function en(){if(!active)return;active=false;curCmd=null;ldJoySpeed=0;"
"var disp=document.getElementById('ldJoySpeedDisp');if(disp)disp.textContent='\u2014';"
"knob.style.transform='translate(-50%,-50%)';"
"if(ldTimer){clearInterval(ldTimer);ldTimer=null;}"
"fetch('/minizdog_action?cmd=stop',{method:'GET'}).catch(()=>{});"
"ldStopTids=[setTimeout(()=>fetch('/minizdog_action?cmd=stop',{method:'GET'}).catch(()=>{}),100),"
"setTimeout(()=>fetch('/minizdog_action?cmd=stop',{method:'GET'}).catch(()=>{}),250),"
"setTimeout(()=>fetch('/minizdog_action?cmd=stop',{method:'GET'}).catch(()=>{}),450)];}"
"base.addEventListener('pointerdown',function(e){e.preventDefault();active=true;gc();base.setPointerCapture(e.pointerId);mv(e);});"
"base.addEventListener('pointermove',mv);"
"base.addEventListener('pointerup',en);"
"base.addEventListener('pointercancel',en);"
"})();"
"/* Shake joystick: left=lac trai, right=lac phai, up=chui dau, down=chui mong */"
"(function(){"
"var base=document.getElementById('ldShakeJoyBase');"
"var knob=document.getElementById('ldShakeJoyKnob');"
"if(!base||!knob)return;"
"var R=59,active=false,cx=0,cy=0,curCmd=null,shakeTimer=null;"
"function gc(){var r=base.getBoundingClientRect();cx=r.left+r.width/2;cy=r.top+r.height/2;}"
"function fire(url){fetch(url,{method:'GET'}).catch(function(){});}"
"var SHAKE_POSES={"
"left:'/minizdog_servo?lf=20&rf=90&lb=20&rb=90',"
"right:'/minizdog_servo?lf=90&rf=20&lb=90&rb=20',"
"up:'/minizdog_servo?lf=140&rf=140&lb=150&rb=150',"
"down:'/minizdog_servo?lf=30&rf=30&lb=40&rb=40'};"
"function shakeStart(dir){"
"if(shakeTimer)clearInterval(shakeTimer);"
"var s=document.getElementById('ldSpeed');var spd=s?parseInt(s.value):6;"
"var _su=SHAKE_POSES[dir];fire(_su);"
"if(_rec&&_rec.on){var _n=Date.now();"
"if(_rec.last){_rec.last.dur=_n-_rec.last.t;_rec.seq.push(_rec.last);_rec.last=null;}"
"_rec.last={name:'shake:'+dir,t:_n,dur:500,rawUrl:_su};recRefresh();}"
"shakeTimer=setInterval(function(){var s2=document.getElementById('ldSpeed');var sp=s2?parseInt(s2.value):6;fire(SHAKE_POSES[dir]);},800);"
"}"
"function shakeStop(){"
"if(shakeTimer){clearInterval(shakeTimer);shakeTimer=null;}"
"curCmd=null;"
"knob.style.transform='translate(-50%,-50%)';"
"}"
"function mv(e){"
"if(!active)return;e.preventDefault();"
"var dx=e.clientX-cx,dy=e.clientY-cy,d=Math.sqrt(dx*dx+dy*dy);"
"var cd=Math.min(d,R),a=Math.atan2(dy,dx);"
"knob.style.transform='translate(calc(-50% + '+Math.cos(a)*cd+'px),calc(-50% + '+Math.sin(a)*cd+'px))';"
"var cmd=null;"
"if(d>18){var deg=a*180/Math.PI;"
"if(deg>-45&&deg<=45)cmd='right';"
"else if(deg>45&&deg<=135)cmd='down';"
"else if(deg>-135&&deg<=-45)cmd='up';"
"else cmd='left';}"
"if(cmd!==curCmd){curCmd=cmd;if(cmd)shakeStart(cmd);else shakeStop();}}"
"function en(){if(!active)return;active=false;shakeStop();}"
"base.addEventListener('pointerdown',function(e){e.preventDefault();active=true;gc();base.setPointerCapture(e.pointerId);mv(e);});"
"base.addEventListener('pointermove',mv);"
"base.addEventListener('pointerup',en);"
"base.addEventListener('pointercancel',en);"
"})();"
"/* SD Upload */"
"let sdSelectedFile=null;"
"let sdUploadQueue=[];"
"function fmtSz(b){return b>1048576?(b/1048576).toFixed(1)+' MB':b>1024?(b/1024).toFixed(0)+' KB':b+' B';}"
"function sdUpdateFileList(){"
"const container=document.getElementById('sdFileListContainer');"
"const items=document.getElementById('sdFileItems');"
"const cnt=document.getElementById('sdFileCount');"
"if(!sdUploadQueue.length){container.style.display='none';return;}"
"container.style.display='block';"
"let total=0;sdUploadQueue.forEach(f=>total+=f.size);"
"cnt.textContent=sdUploadQueue.length+' file - '+fmtSz(total);"
"let h='';sdUploadQueue.forEach((f,i)=>{"
"h+='<div style=\"display:flex;justify-content:space-between;align-items:center;padding:3px 0;border-bottom:1px solid #34495e;font-size:0.75em\">';"
"h+='<span style=\"color:#f2f2f2;flex:1;overflow:hidden;text-overflow:ellipsis;white-space:nowrap\">&#9835; '+f.name+'</span>';"
"h+='<span style=\"color:#8b949e;margin:0 6px;white-space:nowrap\">'+fmtSz(f.size)+'</span>';"
"h+='<span onclick=\"sdRemoveFile('+i+')\" style=\"color:#e74c3c;cursor:pointer;font-size:1.1em\" title=\"Xoa\">&#10005;</span></div>';"
"});"
"items.innerHTML=h;"
"}"
"function sdRemoveFile(i){sdUploadQueue.splice(i,1);sdUpdateFileList();}"
"function sdClearFiles(){sdUploadQueue=[];sdUpdateFileList();document.getElementById('sdFileInput').value='';}"
"function sdAddFiles(fileList){"
"console.log('sdAddFiles called with', fileList.length, 'files');"
"for(let i=0;i<fileList.length;i++){"
"const f=fileList[i];"
"if(!sdUploadQueue.some(q=>q.name===f.name&&q.size===f.size)){sdUploadQueue.push(f);console.log('Added to queue:', f.name, fmtSz(f.size));}"
"else{console.log('Skipped duplicate:', f.name);}"
"}"
"sdUpdateFileList();"
"console.log('Total in queue:', sdUploadQueue.length);"
"}"
"document.getElementById('sdFileInput').onchange=function(){sdAddFiles(this.files);};"
"document.getElementById('sdFileInput').onclick=(e)=>{e.stopPropagation();};"
"const dz=document.getElementById('sdDropZone');"
"dz.onclick=()=>{document.getElementById('sdFileInput').click();};"
"dz.ondragover=(e)=>{e.preventDefault();dz.style.borderColor='#2ecc71';dz.style.background='rgba(46,204,113,0.08)';};"
"dz.ondragleave=()=>{dz.style.borderColor='#7f8c8d';dz.style.background='#1a252f';};"
"dz.ondrop=(e)=>{e.preventDefault();dz.style.borderColor='#7f8c8d';dz.style.background='#1a252f';if(e.dataTransfer.files.length)sdAddFiles(e.dataTransfer.files);};"
"function sdUploadFile(file,dest,barFile){"
"return new Promise((resolve,reject)=>{"
"const xhr=new XMLHttpRequest();"
"xhr.upload.onprogress=(e)=>{if(e.lengthComputable){const pct=Math.round(e.loaded*100/e.total);barFile.style.width=pct+'%';}};"
"xhr.onload=()=>{try{const d=JSON.parse(xhr.responseText);if(d.status==='ok'){resolve(d);}else{const errMsg=d.detail?(d.error+': '+d.detail):d.error;reject(errMsg||'Server error');}}catch(ex){reject('Parse error: '+ex.message);};};"
"xhr.onerror=()=>{reject('Loi ket noi');};"
"xhr.ontimeout=()=>{reject('Timeout');};"
"xhr.timeout=300000;"
"xhr.open('POST','/sd_upload?path='+encodeURIComponent(dest));"
"xhr.setRequestHeader('Content-Type','application/octet-stream');"
"xhr.send(file);"
"});"
"}"
"document.getElementById('btnSdUpload').onclick=async()=>{"
"try{"
"console.log('Upload button clicked, queue length:', sdUploadQueue.length);"
"if(!sdUploadQueue.length){alert('Chon file truoc!');return;}"
"const files=[...sdUploadQueue];"
"console.log('Starting upload of', files.length, 'files');"
"const prog=document.getElementById('sdUploadProgress');"
"const barAll=document.getElementById('sdUploadBar');"
"const barFile=document.getElementById('sdUploadBarFile');"
"const txt=document.getElementById('sdUploadText');"
"const ttl=document.getElementById('sdUploadTotal');"
"prog.style.display='block';"
"stopSdPoll();"
"let ok=0;let totalBytes=0;let doneBytes=0;"
"files.forEach(f=>totalBytes+=f.size);"
"for(let i=0;i<files.length;i++){"
"const f=files[i];"
"const dest=sdCurrentPath+'/'+f.name;"
"console.log('Uploading file '+(i+1)+':', f.name, 'to', dest);"
"txt.textContent='('+(i+1)+'/'+files.length+') '+f.name;"
"ttl.textContent='Tong: '+fmtSz(doneBytes)+' / '+fmtSz(totalBytes);"
"barFile.style.width='0%';"
"barAll.style.width=Math.round(doneBytes*100/totalBytes)+'%';"
"try{await sdUploadFile(f,dest,barFile);ok++;doneBytes+=f.size;console.log('File uploaded OK:', f.name);}catch(e){console.error('Upload failed:', f.name, e);txt.textContent='Loi: '+f.name;txt.style.color='#e74c3c';const detail=document.createElement('div');detail.textContent=String(e);detail.style.cssText='color:#e74c3c;font-size:0.7em;margin-top:4px;word-break:break-word';if(txt.nextSibling)txt.parentNode.insertBefore(detail,txt.nextSibling);else txt.parentNode.appendChild(detail);break;}"
"}"
"barAll.style.width='100%';barFile.style.width='100%';"
"ttl.textContent='Tong: '+fmtSz(totalBytes);"
"if(ok===files.length){txt.textContent='Thanh cong! '+ok+' file ('+fmtSz(totalBytes)+')';txt.style.color='#2ecc71';console.log('All uploads completed successfully');}"
"sdUploadQueue=[];sdUpdateFileList();"
"setTimeout(()=>{prog.style.display='none';barAll.style.width='0%';barFile.style.width='0%';txt.style.color='#2ecc71';const detail=txt.nextSibling;if(detail&&detail.tagName==='DIV'&&detail.style.fontSize==='0.7em')detail.remove();},ok===files.length?4000:10000);"
"sdLoadDir(sdCurrentPath);"
"startSdPoll();"
"document.getElementById('sdFileInput').value='';"
"}catch(err){console.error('Upload handler error:', err);alert('Loi: '+err.message);}"
"};"
"/* SD Delete */"
"document.getElementById('btnSdDeleteFile').onclick=()=>{"
"if(!sdSelectedFile){document.getElementById('sdDeleteStatus').textContent='Chua chon file!';return;}"
"if(!confirm('Xoa: '+sdSelectedFile+'?'))return;"
"fetch('/sd_delete?path='+encodeURIComponent(sdSelectedFile)).then(r=>r.json()).then(d=>{"
"const status=document.getElementById('sdDeleteStatus');"
"if(d.status==='ok'){status.textContent='Da xoa!';status.style.color='#2ecc71';sdSelectedFile=null;sdLoadDir(sdCurrentPath);}"
"else{const errMsg=d.detail?(d.error+': '+d.detail):d.error;status.textContent='Loi: '+errMsg;status.style.color='#e74c3c';}"
"}).catch(e=>{const status=document.getElementById('sdDeleteStatus');status.textContent='Loi ket noi';status.style.color='#e74c3c';});};"
"/* Mic Recorder */"
"let micRecPollTimer=null;"
"let micRecStartTime=0;"
"let micRecTimerInterval=null;"
"function micRecUpdateTimer(){"
"if(!micRecStartTime)return;"
"const elapsed=Math.floor((Date.now()-micRecStartTime)/1000);"
"const m=String(Math.floor(elapsed/60)).padStart(2,'0');"
"const s=String(elapsed%60).padStart(2,'0');"
"document.getElementById('micRecTimer').textContent=m+':'+s;"
"}"
"document.getElementById('btnMicRecToggle').onclick=()=>{"
"console.log('MicRec: button clicked');"
"document.getElementById('micRecIndicator').textContent='Đang kết nối...';document.getElementById('micRecIndicator').style.color='#f39c12';"
"fetch('/mic_status').then(r=>{console.log('MicRec: /mic_status resp',r.status);return r.json();}).then(d=>{"
"console.log('MicRec: status=',JSON.stringify(d));"
"if(d.recording){"
"console.log('MicRec: stopping...');"
"fetch('/mic_stop').then(r=>r.json()).then(d2=>{"
"console.log('MicRec: stop result=',JSON.stringify(d2));"
"document.getElementById('btnMicRecToggle').textContent='\\u{1F534} Bắt Đầu Ghi';"
"document.getElementById('btnMicRecToggle').style.background='#e74c3c';"
"document.getElementById('micRecIndicator').textContent='Đã dừng ghi';"
"document.getElementById('micRecIndicator').style.color='#2ecc71';"
"document.getElementById('micRecTimer').style.display='none';"
"micRecStartTime=0;"
"if(micRecTimerInterval){clearInterval(micRecTimerInterval);micRecTimerInterval=null;}"
"micRecLoadList();"
"});"
"}else{"
"console.log('MicRec: starting...');"
"fetch('/mic_start').then(r=>{console.log('MicRec: /mic_start resp',r.status);return r.json();}).then(d2=>{"
"console.log('MicRec: start result=',JSON.stringify(d2));"
"if(d2.status==='ok'){"
"document.getElementById('btnMicRecToggle').textContent='\\u{23F9} Dừng Ghi';"
"document.getElementById('btnMicRecToggle').style.background='#c0392b';"
"document.getElementById('micRecIndicator').textContent='\\u{1F534} Đang ghi âm...';"
"document.getElementById('micRecIndicator').style.color='#e74c3c';"
"document.getElementById('micRecTimer').style.display='block';"
"micRecStartTime=Date.now();"
"micRecTimerInterval=setInterval(micRecUpdateTimer,500);"
"}else{"
"document.getElementById('micRecIndicator').textContent='Lỗi: '+(d2.error||'unknown');"
"document.getElementById('micRecIndicator').style.color='#e74c3c';"
"}"
"}).catch(e=>{console.error('MicRec: /mic_start failed',e);document.getElementById('micRecIndicator').textContent='Lỗi kết nối: '+e;document.getElementById('micRecIndicator').style.color='#e74c3c';});"
"}"
"}).catch(e=>{console.error('MicRec: /mic_status failed',e);document.getElementById('micRecIndicator').textContent='Lỗi kết nối: '+e;document.getElementById('micRecIndicator').style.color='#e74c3c';});"
"};"
"function micRecFmtSize(b){return b>1048576?(b/1048576).toFixed(1)+' MB':b>1024?(b/1024).toFixed(0)+' KB':b+' B';}"
"function micRecLoadList(){"
"fetch('/rec_list').then(r=>r.json()).then(d=>{"
"const el=document.getElementById('micRecList');"
"if(!d.files||d.files.length===0){"
"el.innerHTML='<div style=\"color:#8b949e;font-size:0.8em;text-align:center\">Chưa có bản ghi</div>';"
"return;}"
"let h='';"
"d.files.forEach(f=>{"
"const nm=f.name.replace('.wav','');"
"h+='<div style=\"padding:6px;border-bottom:1px solid #34495e;display:flex;align-items:center;gap:6px\">';"
"h+='<span onclick=\"sdPlayFile(\\''+f.path.replace(/'/g,\"\\\\\\'\")+'\\')\""
"  style=\"flex:1;color:#f2f2f2;cursor:pointer;font-size:0.8em;overflow:hidden;text-overflow:ellipsis;white-space:nowrap\""
"  title=\"'+f.name+'\">&#9835; '+nm+'</span>';"
"h+='<span style=\"color:#8b949e;font-size:0.65em;white-space:nowrap\">'+micRecFmtSize(f.size)+'</span>';"
"h+='<span onclick=\"micRecDelete(\\''+f.path.replace(/'/g,\"\\\\\\'\")+'\\')\""
"  style=\"color:#e74c3c;cursor:pointer;font-size:1em\" title=\"Xóa\">&#10005;</span>';"
"h+='</div>';});"
"el.innerHTML=h;"
"}).catch(()=>{});"
"}"
"function micRecDelete(path){"
"if(!confirm('Xóa bản ghi này?'))return;"
"fetch('/rec_delete?path='+encodeURIComponent(path)).then(r=>r.json()).then(d=>{"
"if(d.status==='ok')micRecLoadList();"
"});"
"}"
"/* ===== Video (AVI) Tab ===== */"
"let aviSelectedFile=null;"
"function loadAviFiles(){"
"document.getElementById('aviStatus').textContent='⏳ Đang tải...';"
"document.getElementById('aviFileList').innerHTML='<div style=\"color:#8b949e;text-align:center;padding:20px\">⏳ Đang tải...</div>';"
"fetch('/sd_list?path='+encodeURIComponent('/sdcard')).then(r=>r.json()).then(d=>{"
"if(!d.mounted){document.getElementById('aviStatus').textContent='❌ Thẻ nhớ không có';document.getElementById('aviFileList').innerHTML='';return;}"
"const avis=d.files.filter(f=>!f.dir&&f.name.toLowerCase().endsWith('.avi'));"
"document.getElementById('aviStatus').textContent='✅ SD: '+avis.length+' file AVI';"
"let html='';"
"avis.forEach(f=>{"
"const sz=f.size>1048576?(f.size/1048576).toFixed(1)+'MB':(f.size/1024).toFixed(0)+'KB';"
"html+='<div style=\"padding:7px 8px;cursor:pointer;color:#f2f2f2;border-bottom:1px solid #34495e;display:flex;justify-content:space-between;align-items:center\" onclick=\"aviSelectFile(this,\\''+f.path.replace(/'/g,\"\\\\'\")+'\\')\"><span>🎬 '+f.name+'</span><span style=\"color:#8b949e;font-size:0.7em\">'+sz+'</span></div>';"
"});"
"if(avis.length===0)html='<div style=\"color:#8b949e;padding:16px;text-align:center\">Không có file AVI</div>';"
"document.getElementById('aviFileList').innerHTML=html;"
"aviSelectedFile=null;"
"}).catch(()=>{document.getElementById('aviStatus').textContent='❌ Lỗi kết nối';});}"
"function aviSelectFile(el,path){"
"document.querySelectorAll('#aviFileList>div').forEach(e=>e.style.background='');"
"el.style.background='#4a235a';"
"aviSelectedFile=path;"
"}"
"document.getElementById('btnAviPlay').onclick=()=>{"
"if(!aviSelectedFile){alert('Chọn file AVI trước!');return;}"
"fetch('/sd_play?path='+encodeURIComponent(aviSelectedFile)).then(r=>r.json()).then(d=>{"
"document.getElementById('aviStatus').textContent=d.status==='ok'?'▶ Đang phát: '+aviSelectedFile.split('/').pop():'❌ Lỗi phát file';"
"}).catch(()=>{});};"
"document.getElementById('btnAviDelete').onclick=()=>{"
"if(!aviSelectedFile){document.getElementById('aviDeleteStatus').textContent='Chọn file trước!';return;}"
"if(!confirm('Xóa file: '+aviSelectedFile.split('/').pop()+'?'))return;"
"fetch('/sd_delete?path='+encodeURIComponent(aviSelectedFile)).then(r=>r.json()).then(d=>{"
"const st=document.getElementById('aviDeleteStatus');"
"if(d.status==='ok'){st.textContent='✅ Đã xóa!';st.style.color='#2ecc71';aviSelectedFile=null;loadAviFiles();}"
"else{st.textContent='❌ Lỗi: '+(d.error||d.msg||'');st.style.color='#e74c3c';}"
"setTimeout(()=>{st.textContent='';},3000);"
"}).catch(()=>{document.getElementById('aviDeleteStatus').textContent='❌ Lỗi kết nối';});};"
"document.getElementById('btnAviUpload').onclick=async()=>{"
"const files=[...document.getElementById('aviFileInput').files];"
"if(!files.length){alert('Chọn file AVI trước!');return;}"
"const prog=document.getElementById('aviUploadProgress');"
"const bar=document.getElementById('aviUploadBar');"
"const txt=document.getElementById('aviUploadText');"
"prog.style.display='block';let ok=0;"
"for(let i=0;i<files.length;i++){"
"const f=files[i];"
"txt.textContent='Uploading '+f.name+' ('+(i+1)+'/'+files.length+')';"
"const dest='/sdcard/'+f.name;"
"try{"
"await new Promise((res,rej)=>{"
"const xhr=new XMLHttpRequest();"
"xhr.upload.onprogress=e=>{if(e.lengthComputable)bar.style.width=Math.round(e.loaded/e.total*100)+'%';};"
"xhr.onload=()=>xhr.status===200?res():rej(xhr.statusText);"
"xhr.onerror=()=>rej('network error');"
"xhr.open('POST','/sd_upload?path='+encodeURIComponent(dest));"
"xhr.setRequestHeader('Content-Type','application/octet-stream');"
"xhr.send(f);"
"});ok++;"
"}catch(e){alert('Lỗi upload '+f.name+': '+e);}"
"}"
"txt.textContent=ok+'/'+files.length+' file OK';bar.style.width='100%';"
"setTimeout(()=>{prog.style.display='none';bar.style.width='0%';},3000);"
"document.getElementById('aviFileInput').value='';"
"loadAviFiles();};"
"/* ===== Audio/System Tab ===== */"
"let audioSelectedFile=null;"
"function loadAudioFiles(){"
"document.getElementById('audioStatus').textContent='⏳ Đang tải...';"
"document.getElementById('audioFileList').innerHTML='<div style=\"color:#8b949e;text-align:center;padding:20px\">⏳ Đang tải...</div>';"
"fetch('/sd_list?path='+encodeURIComponent('/sdcard')).then(r=>r.json()).then(d=>{"
"if(!d.mounted){document.getElementById('audioStatus').textContent='❌ Thẻ nhớ không có';document.getElementById('audioFileList').innerHTML='';return;}"
"const exts=['.mp3','.ogg','.wav','.avi'];"
"const audios=d.files.filter(f=>!f.dir&&exts.some(e=>f.name.toLowerCase().endsWith(e)));"
"document.getElementById('audioStatus').textContent='✅ SD: '+audios.length+' file';"
"let html='';"
"audios.forEach(f=>{"
"const sz=f.size>1048576?(f.size/1048576).toFixed(1)+'MB':(f.size/1024).toFixed(0)+'KB';"
"const ico=f.name.toLowerCase().endsWith('.avi')?'🎬':'🎵';"
"html+='<div style=\"padding:7px 8px;cursor:pointer;color:#f2f2f2;border-bottom:1px solid #34495e;display:flex;justify-content:space-between;align-items:center\" onclick=\"audioSelectFile(this,\\''+f.path.replace(/'/g,\"\\\\'\")+'\\')\"><span>'+ico+' '+f.name+'</span><span style=\"color:#8b949e;font-size:0.7em\">'+sz+'</span></div>';"
"});"
"if(audios.length===0)html='<div style=\"color:#8b949e;padding:16px;text-align:center\">Không có file</div>';"
"document.getElementById('audioFileList').innerHTML=html;"
"audioSelectedFile=null;"
"}).catch(()=>{document.getElementById('audioStatus').textContent='❌ Lỗi kết nối';});}"
"function audioSelectFile(el,path){"
"document.querySelectorAll('#audioFileList>div').forEach(e=>e.style.background='');"
"el.style.background='#0e3d35';"
"audioSelectedFile=path;"
"}"
"document.getElementById('btnAudioPlay').onclick=()=>{"
"if(!audioSelectedFile){alert('Chọn file trước!');return;}"
"fetch('/sd_play?path='+encodeURIComponent(audioSelectedFile)).then(r=>r.json()).then(d=>{"
"document.getElementById('audioStatus').textContent=d.status==='ok'?'▶ Đang phát: '+audioSelectedFile.split('/').pop():'❌ Lỗi phát file';"
"}).catch(()=>{});};"
"document.getElementById('btnAudioDelete').onclick=()=>{"
"if(!audioSelectedFile){document.getElementById('audioDeleteStatus').textContent='Chọn file trước!';return;}"
"if(!confirm('Xóa file: '+audioSelectedFile.split('/').pop()+'?'))return;"
"fetch('/sd_delete?path='+encodeURIComponent(audioSelectedFile)).then(r=>r.json()).then(d=>{"
"const st=document.getElementById('audioDeleteStatus');"
"if(d.status==='ok'){st.textContent='✅ Đã xóa!';st.style.color='#2ecc71';audioSelectedFile=null;loadAudioFiles();}"
"else{st.textContent='❌ Lỗi: '+(d.error||d.msg||'');st.style.color='#e74c3c';}"
"setTimeout(()=>{st.textContent='';},3000);"
"}).catch(()=>{document.getElementById('audioDeleteStatus').textContent='❌ Lỗi kết nối';});};"
"document.getElementById('btnAudioUpload').onclick=async()=>{"
"const files=[...document.getElementById('audioFileInput').files];"
"if(!files.length){alert('Chọn file trước!');return;}"
"const prog=document.getElementById('audioUploadProgress');"
"const bar=document.getElementById('audioUploadBar');"
"const txt=document.getElementById('audioUploadText');"
"prog.style.display='block';let ok=0;"
"for(let i=0;i<files.length;i++){"
"const f=files[i];"
"txt.textContent='Uploading '+f.name+' ('+(i+1)+'/'+files.length+')';"
"const dest='/sdcard/'+f.name;"
"try{"
"await new Promise((res,rej)=>{"
"const xhr=new XMLHttpRequest();"
"xhr.upload.onprogress=e=>{if(e.lengthComputable)bar.style.width=Math.round(e.loaded/e.total*100)+'%';};"
"xhr.onload=()=>xhr.status===200?res():rej(xhr.statusText);"
"xhr.onerror=()=>rej('network error');"
"xhr.open('POST','/sd_upload?path='+encodeURIComponent(dest));"
"xhr.setRequestHeader('Content-Type','application/octet-stream');"
"xhr.send(f);"
"});ok++;"
"}catch(e){alert('Lỗi upload '+f.name+': '+e);}"
"}"
"txt.textContent=ok+'/'+files.length+' file OK';bar.style.width='100%';"
"setTimeout(()=>{prog.style.display='none';bar.style.width='0%';},3000);"
"document.getElementById('audioFileInput').value='';"
"loadAudioFiles();};"
"/* Sleep Timer & Power Save */"
"function loadSleepConfig(){"
"fetch('/get_sleep_config').then(r=>r.json()).then(d=>{"
"document.getElementById('sleepSec').value=d.sleep;"
"document.getElementById('shutdownSec').value=d.shutdown;"
"document.getElementById('musicPowerSave').checked=d.power_save==1;"
"}).catch(()=>{});}"
"loadSleepConfig();"
"document.getElementById('btnSaveSleep').onclick=()=>{"
"const ss=document.getElementById('sleepSec').value;"
"const sd=document.getElementById('shutdownSec').value;"
"fetch('/sleep_config?sleep='+ss+'&shutdown='+sd).then(r=>r.json()).then(d=>{"
"if(d.ok){document.getElementById('sleepStatus').textContent='Đã lưu! Sleep='+d.sleep+'s, Shutdown='+d.shutdown+'s';document.getElementById('sleepStatus').style.color='#2ecc71';}"
"else{document.getElementById('sleepStatus').textContent='Lỗi!';document.getElementById('sleepStatus').style.color='#e74c3c';}"
"setTimeout(()=>{document.getElementById('sleepStatus').textContent='';},3000);"
"});};"
"document.getElementById('musicPowerSave').onchange=()=>{"
"const on=document.getElementById('musicPowerSave').checked?1:0;"
"fetch('/music_powersave?on='+on).then(r=>r.json()).then(d=>{"
"console.log('Power save:',d.power_save);"
"});};"
"document.getElementById('btnAssetsUpdate').onclick=()=>{const url=document.getElementById('assetsUrl').value.trim();if(!url){document.getElementById('assetsStatus').textContent='\\u274c Vui l\\u00f2ng nh\\u1eadp URL!';document.getElementById('assetsStatus').style.color='#e74c3c';return;}document.getElementById('assetsStatus').textContent='\\u23F3 \\u0110ang l\\u01b0u v\\u00e0 kh\\u1edfi \\u0111\\u1ed9ng l\\u1ea1i...';document.getElementById('assetsStatus').style.color='#f39c12';fetch('/assets_update?url='+encodeURIComponent(url)).then(r=>r.json()).then(d=>{document.getElementById('assetsStatus').textContent=d.ok?'\\u2705 \\u0110\\u00e3 l\\u01b0u, \\u0111ang reboot...':'\\u274c L\\u1ed7i: '+(d.msg||'unknown');document.getElementById('assetsStatus').style.color=d.ok?'#2ecc71':'#e74c3c';}).catch(()=>{document.getElementById('assetsStatus').textContent='\\u2705 \\u0110ang reboot...';document.getElementById('assetsStatus').style.color='#2ecc71';});};"
"var _epCfg={names:['Asset 1','Chiba','Asset 3','Asset 4','Asset 5','Asset 6','Asset 7','Asset 8'],urls:['https://github.com/minizjp1-ui/asset1/releases/download/assets-v1.0/assets.bin','https://github.com/minizjp1-ui/asset2/releases/download/v1/chiba.bin','https://github.com/minizjp1-ui/asset3/releases/download/v1/assets3.bin','https://github.com/minizjp1-ui/asset4/releases/download/v1/assets4.bin','https://github.com/minizjp1-ui/asset5/releases/download/v1/assets5.bin','https://github.com/minizjp1-ui/asset6/releases/download/v1/assets6.bin','https://github.com/minizjp1-ui/asset7/releases/download/v1/assets7.bin','https://github.com/minizjp1-ui/asset8/releases/download/v1/assets8.bin']};"
"function epApplyUI(){"
"var icons=['\\u{1F7E3}','\\u{1F338}','\\u{1F916}','\\u2728','\\u{1F579}'];"
"for(var i=0;i<5;i++){"
"var b=document.getElementById('epBtn'+i);"
"if(b){b.childNodes[0].textContent=icons[i]+' '+_epCfg.names[i];}"
"var s=document.getElementById('epTag'+i);"
"if(s)s.textContent=_epCfg.urls[i].split('/').pop().replace(/\\.bin$/,'');"
"var ni=document.getElementById('epN'+i);"
"if(ni)ni.value=_epCfg.names[i];"
"var ui=document.getElementById('epU'+i);"
"if(ui)ui.value=_epCfg.urls[i];"
"}"
"}"
"function setAssetsPreset(idx){"
"document.getElementById('assetsUrl').value=_epCfg.urls[idx];"
"document.getElementById('assetsStatus').textContent='';"
"}"
"(function loadEpCfg(){"
"fetch('/emoji_cfg_load').then(r=>r.json()).then(d=>{"
"_epCfg=d;"
"epApplyUI();"
"}).catch(()=>{epApplyUI();});})();"
"document.getElementById('btnEpSave').onclick=()=>{"
"for(var i=0;i<8;i++){"
"var nv=document.getElementById('epN'+i).value.trim();"
"var uv=document.getElementById('epU'+i).value.trim();"
"if(nv)_epCfg.names[i]=nv;"
"if(uv)_epCfg.urls[i]=uv;"
"}"
"var st=document.getElementById('epSaveStatus');"
"st.textContent='\\u23F3 \\u0110ang l\\u01b0u...';st.style.color='#f39c12';"
"fetch('/emoji_cfg_save',{method:'POST',body:JSON.stringify(_epCfg),headers:{'Content-Type':'application/json'}})"
".then(r=>r.json()).then(d=>{"
"st.textContent=d.ok?'\\u2705 \\u0110\\u00e3 l\\u01b0u v\\u00e0o NVS!':'\\u274c L\\u1ed7i: '+(d.msg||'?');"
"st.style.color=d.ok?'#2ecc71':'#e74c3c';"
"if(d.ok){epApplyUI();}"
"setTimeout(()=>{st.textContent='';},3000);"
"}).catch(()=>{st.textContent='\\u274c L\\u1ed7i k\\u1EBFt n\\u1ED1i!';st.style.color='#e74c3c';});"
"};"
"document.getElementById('emojiSelect').onchange=()=>{const v=document.getElementById('emojiSelect').value;if(v)document.getElementById('emojiCustom').value=v;};"
"document.getElementById('btnSetEmoji').onclick=()=>{const name=(document.getElementById('emojiCustom').value.trim()||document.getElementById('emojiSelect').value).trim();if(!name)return;fetch('/set_emoji?name='+encodeURIComponent(name)).then(r=>r.json()).then(d=>{const s=document.getElementById('emojiStatus');s.textContent=d.ok?'\\u2705 Emoji: '+name:'\\u274c L\\u1ed7i!';s.style.color=d.ok?'#2ecc71':'#e74c3c';setTimeout(()=>{s.textContent='';},2000);});};"
"document.getElementById('btnCfgExport').onclick=()=>{fetch('/config_json').then(r=>r.text()).then(t=>{document.getElementById('cfgJsonArea').value=t;document.getElementById('cfgStatus').textContent='\\u2705 \\u0110\\u00e3 xu\\u1ea5t c\\u1ea5u h\\u00ecnh!';document.getElementById('cfgStatus').style.color='#2ecc71';setTimeout(()=>{document.getElementById('cfgStatus').textContent='';},3000);}).catch(()=>{document.getElementById('cfgStatus').textContent='\\u274c L\\u1ed7i xu\\u1ea5t!';document.getElementById('cfgStatus').style.color='#e74c3c';});};"
"document.getElementById('btnCfgImport').onclick=()=>{const json=document.getElementById('cfgJsonArea').value;if(!json.trim()){document.getElementById('cfgStatus').textContent='\\u274c Vui l\\u00f2ng paste JSON v\\u00e0o \\u00f4 tr\\u01b0\\u1edbc!';document.getElementById('cfgStatus').style.color='#e74c3c';return;}fetch('/config_json',{method:'POST',body:json,headers:{'Content-Type':'application/json'}}).then(r=>r.text().then(t=>({ok:r.ok,t}))).then(({ok,t})=>{document.getElementById('cfgStatus').textContent=t;document.getElementById('cfgStatus').style.color=ok?'#2ecc71':'#e74c3c';if(ok){loadSleepConfig();}setTimeout(()=>{document.getElementById('cfgStatus').textContent='';},3000);}).catch(()=>{document.getElementById('cfgStatus').textContent='\\u274c L\\u1ed7i nh\\u1eadp!';document.getElementById('cfgStatus').style.color='#e74c3c';});};"
"/* Servo Home */"
"function updateTrimDisp(id,dispId){const v=document.getElementById(id).value;document.getElementById(dispId).textContent=v+'\\u00b0';}"
"let trimDebounce=null;"
"function applyTrimsLive(){"
"const lf=document.getElementById('trimLF').value;"
"const rf=document.getElementById('trimRF').value;"
"const lb=document.getElementById('trimLB').value;"
"const rb=document.getElementById('trimRB').value;"
"fetch('/servo_home_apply?lf='+lf+'&rf='+rf+'&lb='+lb+'&rb='+rb);"
"}"
"['LF','RF','LB','RB'].forEach(s=>{"
"const el=document.getElementById('trim'+s);"
"el.oninput=()=>{"
"updateTrimDisp('trim'+s,'trim'+s+'Disp');"
"clearTimeout(trimDebounce);"
"trimDebounce=setTimeout(applyTrimsLive,120);"
"};"
"});"
"document.getElementById('btnApplyTrim').onclick=()=>{"
"applyTrimsLive();"
"const st=document.getElementById('trimStatus');"
"st.textContent='\\u2705 \\u0110\\u00e3 \\u00e1p t\\u01b0 th\\u1ebf HOME!';st.style.color='#2ecc71';"
"setTimeout(()=>{st.textContent='';},2000);"
"};"
"document.getElementById('btnSaveTrim').onclick=()=>{"
"const lf=document.getElementById('trimLF').value;"
"const rf=document.getElementById('trimRF').value;"
"const lb=document.getElementById('trimLB').value;"
"const rb=document.getElementById('trimRB').value;"
"fetch('/servo_home_set?lf='+lf+'&rf='+rf+'&lb='+lb+'&rb='+rb).then(()=>{"
"const st=document.getElementById('trimStatus');"
"st.textContent='\\u1F4BE \\u0110\\u00e3 l\\u01b0u g\\u00f3c HOME v\\u00e0o NVS!';st.style.color='#2ecc71';"
"setTimeout(()=>{st.textContent='';},2000);"
"});"
"};"
"document.getElementById('btnResetTrim').onclick=()=>{"
"['LF','RF','LB','RB'].forEach(s=>{"
"document.getElementById('trim'+s).value=90;"
"document.getElementById('trim'+s+'Disp').textContent='90\\u00b0';"
"});"
"fetch('/servo_home_set?lf=90&rf=90&lb=90&rb=90').then(()=>{"
"const st=document.getElementById('trimStatus');"
"st.textContent='\\u21ba Reset HOME v\\u1ec1 90\\u00b0 + \\u1F4BE \\u0110\\u00e3 l\\u01b0u NVS!';st.style.color='#f39c12';"
"setTimeout(()=>{st.textContent='';},2000);"
"});"
"};"
"fetch('/servo_home').then(r=>r.json()).then(d=>{"
"if(d.lf!==undefined){"
"document.getElementById('trimLF').value=d.lf;document.getElementById('trimLFDisp').textContent=d.lf+'\\u00b0';"
"document.getElementById('trimRF').value=d.rf;document.getElementById('trimRFDisp').textContent=d.rf+'\\u00b0';"
"document.getElementById('trimLB').value=d.lb;document.getElementById('trimLBDisp').textContent=d.lb+'\\u00b0';"
"document.getElementById('trimRB').value=d.rb;document.getElementById('trimRBDisp').textContent=d.rb+'\\u00b0';"
"}"
"}).catch(()=>{});"
"/* Servo Lie */"
"let lieDebounce=null;"
"function applyLieLive(){"
"const lf=document.getElementById('lieLF').value;"
"const rf=document.getElementById('lieRF').value;"
"const lb=document.getElementById('lieLB').value;"
"const rb=document.getElementById('lieRB').value;"
"fetch('/servo_lie_apply?lf='+lf+'&rf='+rf+'&lb='+lb+'&rb='+rb);"
"}"
"['LF','RF','LB','RB'].forEach(s=>{"
"const el=document.getElementById('lie'+s);"
"el.oninput=()=>{"
"updateTrimDisp('lie'+s,'lie'+s+'Disp');"
"clearTimeout(lieDebounce);"
"lieDebounce=setTimeout(applyLieLive,120);"
"};"
"});"
"document.getElementById('btnApplyLie').onclick=()=>{"
"applyLieLive();"
"const st=document.getElementById('lieStatus');"
"st.textContent='\\u2705 \\u0110\\u00e3 \\u00e1p t\\u01b0 th\\u1ebf N\\u1eb0M!';st.style.color='#2ecc71';"
"setTimeout(()=>{st.textContent='';},2000);"
"};"
"document.getElementById('btnSaveLie').onclick=()=>{"
"const lf=document.getElementById('lieLF').value;"
"const rf=document.getElementById('lieRF').value;"
"const lb=document.getElementById('lieLB').value;"
"const rb=document.getElementById('lieRB').value;"
"fetch('/servo_lie_set?lf='+lf+'&rf='+rf+'&lb='+lb+'&rb='+rb).then(()=>{"
"const st=document.getElementById('lieStatus');"
"st.textContent='\\u1F4BE \\u0110\\u00e3 l\\u01b0u g\\u00f3c N\\u1eb0M v\\u00e0o NVS!';st.style.color='#2ecc71';"
"setTimeout(()=>{st.textContent='';},2000);"
"});"
"};"
"document.getElementById('btnResetLie').onclick=()=>{"
"['LF','RF','LB','RB'].forEach(s=>{"
"document.getElementById('lie'+s).value=5;"
"document.getElementById('lie'+s+'Disp').textContent='5\\u00b0';"
"});"
"fetch('/servo_lie_set?lf=5&rf=5&lb=5&rb=5').then(()=>{"
"const st=document.getElementById('lieStatus');"
"st.textContent='\\u21ba Reset N\\u1eb0M v\\u1ec1 5\\u00b0 + \\u1F4BE \\u0110\\u00e3 l\\u01b0u NVS!';st.style.color='#f39c12';"
"setTimeout(()=>{st.textContent='';},2000);"
"});"
"};"
"fetch('/servo_lie').then(r=>r.json()).then(d=>{"
"if(d.lf!==undefined){"
"document.getElementById('lieLF').value=d.lf;document.getElementById('lieLFDisp').textContent=d.lf+'\\u00b0';"
"document.getElementById('lieRF').value=d.rf;document.getElementById('lieRFDisp').textContent=d.rf+'\\u00b0';"
"document.getElementById('lieLB').value=d.lb;document.getElementById('lieLBDisp').textContent=d.lb+'\\u00b0';"
"document.getElementById('lieRB').value=d.rb;document.getElementById('lieRBDisp').textContent=d.rb+'\\u00b0';"
"}"
"}).catch(()=>{});"
"/* Chat AI Functions */"
"function addChatBubble(role,text){"
"const m=document.getElementById('chatMessages');"
"const d=document.createElement('div');"
"if(role==='user'){d.style.cssText='background:#9b59b6;align-self:flex-end;max-width:75%;padding:10px;border-radius:12px 12px 2px 12px;color:#fff;word-wrap:break-word';}else if(role==='assistant'){d.style.cssText='background:#3498db;align-self:flex-start;max-width:75%;padding:10px;border-radius:12px 12px 12px 2px;color:#fff;word-wrap:break-word';}else{d.style.cssText='background:#161616;align-self:center;max-width:85%;padding:8px;border-radius:8px;color:#95a5a6;font-size:0.85em;text-align:center;font-style:italic';}"
"d.textContent=text;"
"m.appendChild(d);"
"m.scrollTop=m.scrollHeight;}"
"function loadChatHistory(){"
"fetch('/chat_history').then(r=>r.json()).then(d=>{"
"const m=document.getElementById('chatMessages');"
"m.innerHTML='';"
"if(Array.isArray(d)&&d.length>0){d.forEach(msg=>addChatBubble(msg.role,msg.content));}else{addChatBubble('system','Chưa có lịch sử chat. Hãy bắt đầu trò chuyện!');}"
"}).catch(e=>{addChatBubble('system','Lỗi tải lịch sử: '+e);});}"
"function sendChatMessage(){"
"const inp=document.getElementById('chatInput');"
"const msg=inp.value.trim();"
"if(!msg)return;"
"addChatBubble('user',msg);"
"inp.value='';"
"document.getElementById('chatStatus').textContent='Đang gửi...';"
"fetch('/chat_send',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({message:msg})}).then(r=>r.json()).then(d=>{"
"document.getElementById('chatStatus').textContent=d.ok?'✓ Đã gửi, đợi phản hồi...':'Lỗi: '+d.error;"
"if(d.ok){"
"setTimeout(()=>{"
"fetch('/chat_history').then(r=>r.json()).then(hist=>{"
"if(hist.length>0){const last=hist[hist.length-1];if(last.role==='assistant'){addChatBubble('assistant',last.content);}}"
"document.getElementById('chatStatus').textContent='';"
"}).catch(e=>{document.getElementById('chatStatus').textContent='Lỗi tải phản hồi';});"
"},2000);"
"}else{setTimeout(()=>document.getElementById('chatStatus').textContent='',2000);}"
"}).catch(e=>{"
"document.getElementById('chatStatus').textContent='Lỗi kết nối';"
"setTimeout(()=>document.getElementById('chatStatus').textContent='',2000);});}"
"/* === Alarm & Schedule === */"
"function loadAlarmMusicList(){"
"fetch('/sd_list?path='+encodeURIComponent('/sdcard')).then(r=>r.json()).then(d=>{"
"const sel=document.getElementById('alarmMusic');"
"sel.innerHTML='<option value=\"\">-- Chọn nhạc --</option>';"
"if(d.mounted&&d.files){"
"function addFiles(files){"
"files.forEach(f=>{"
"if(!f.dir&&(f.name.endsWith('.mp3')||f.name.endsWith('.wav')||f.name.endsWith('.ogg')||f.name.endsWith('.avi'))){"
"const opt=document.createElement('option');opt.value=f.path;opt.textContent='♪ '+f.name;sel.appendChild(opt);"
"}"
"});"
"}"
"addFiles(d.files);"
"}"
"}).catch(()=>{});}"
"function addAlarm(){"
"const time=document.getElementById('alarmTime').value;"
"if(!time){alert('Chọn giờ báo thức!');return;}"
"const repeat=document.getElementById('alarmRepeat').value;"
"const music=document.getElementById('alarmMusic').value;"
"if(!music){alert('Chọn nhạc báo thức!');return;}"
"const musicName=document.getElementById('alarmMusic').selectedOptions[0].textContent;"
"const body=JSON.stringify({type:'alarm',time:time,repeat:repeat,music:music,music_name:musicName,enabled:true});"
"fetch('/alarm_add',{method:'POST',headers:{'Content-Type':'application/json'},body:body}).then(r=>r.json()).then(d=>{"
"if(d.ok){showAlarmStatus('✅ Đã thêm báo thức '+time);loadAlarms();}else{showAlarmStatus('❌ '+d.error);}"
"}).catch(()=>showAlarmStatus('❌ Lỗi kết nối'));}"
"function addSchedule(){"
"const time=document.getElementById('schedTime').value;"
"if(!time){alert('Chọn giờ hẹn!');return;}"
"const repeat=document.getElementById('schedRepeat').value;"
"const msg=document.getElementById('schedMessage').value.trim();"
"if(!msg){alert('Nhập tin nhắn!');return;}"
"const body=JSON.stringify({type:'schedule',time:time,repeat:repeat,message:msg,enabled:true});"
"fetch('/alarm_add',{method:'POST',headers:{'Content-Type':'application/json'},body:body}).then(r=>r.json()).then(d=>{"
"if(d.ok){showAlarmStatus('✅ Đã thêm hẹn giờ '+time);loadAlarms();document.getElementById('schedMessage').value='';}else{showAlarmStatus('❌ '+d.error);}"
"}).catch(()=>showAlarmStatus('❌ Lỗi kết nối'));}"
"function loadAlarms(){"
"fetch('/alarm_list').then(r=>r.json()).then(d=>{"
"const list=document.getElementById('alarmList');"
"if(!d.alarms||!d.alarms.length){list.innerHTML='<div style=\"color:#8b949e;text-align:center;padding:12px\">Chưa có hẹn giờ nào</div>';return;}"
"let h='';"
"d.alarms.forEach((a,i)=>{"
"const isAlarm=a.type==='alarm';"
"const color=isAlarm?'#e67e22':'#3498db';"
"const icon=isAlarm?'🔔':'📨';"
"const repeatText={'once':'Một lần','daily':'Hàng ngày','weekday':'T2-T6','weekend':'T7-CN'};"
"h+='<div style=\"display:flex;align-items:center;padding:8px;margin-bottom:6px;background:#101010;border-radius:6px;border-left:3px solid '+color+'\">';"
"h+='<div style=\"flex:1\">';"
"h+='<div style=\"font-size:1.2em;font-weight:bold;color:'+color+'\">'+icon+' '+a.time+'</div>';"
"h+='<div style=\"font-size:0.75em;color:#8b949e;margin-top:2px\">'+(repeatText[a.repeat]||a.repeat);"
"if(isAlarm){h+=' | '+((a.music_name||'').replace('♪ ',''));}"
"else{h+=' | \\\"'+a.message+'\\\"';}"
"h+='</div></div>';"
"h+='<label style=\"margin:0 8px;cursor:pointer\"><input type=\"checkbox\" '+(a.enabled?'checked':'')+' onchange=\"toggleAlarm('+i+',this.checked)\" style=\"width:18px;height:18px\"></label>';"
"h+='<span onclick=\"deleteAlarm('+i+')\" style=\"color:#e74c3c;cursor:pointer;font-size:1.2em;padding:4px\" title=\"Xóa\">🗑</span>';"
"h+='</div>';"
"});"
"list.innerHTML=h;"
"}).catch(()=>{});}"
"function toggleAlarm(idx,en){"
"fetch('/alarm_toggle?idx='+idx+'&enabled='+(en?1:0)).then(r=>r.json()).then(d=>{"
"if(d.ok){showAlarmStatus(en?'&#x2705; Đã bật':'&#x23F8; Đã tắt');}loadAlarms();"
"}).catch(()=>showAlarmStatus('&#x274C; Lỗi'));}"
"function deleteAlarm(idx){"
"if(!confirm('Xóa hẹn giờ này?'))return;"
"fetch('/alarm_delete?idx='+idx).then(r=>r.json()).then(d=>{"
"if(d.ok){showAlarmStatus('&#x1F5D1; Đã xóa');loadAlarms();}else{showAlarmStatus('&#x274C; '+d.error);}"
"}).catch(()=>showAlarmStatus('&#x274C; Lỗi'));}"
"function showAlarmStatus(msg){const s=document.getElementById('alarmStatus');s.textContent=msg;setTimeout(()=>s.textContent='',3000);}"
"/* Radio Player */"
"let radioPollTimer=null;"
"document.getElementById('btnRadioPlay').onclick=()=>{const sta=parseInt(document.getElementById('radioStations').querySelector('.radio-station.active')?.getAttribute('data-id')||'0');fetch('/radio_play?station='+sta,{method:'POST'}).then(r=>r.json()).then(d=>{if(d.ok)startRadioPoll();}).catch(()=>{});};"
"document.getElementById('btnRadioStop').onclick=()=>{fetch('/radio_stop',{method:'POST'});stopRadioPoll();document.getElementById('radioStationName').textContent='Đã dừng';document.getElementById('radioState').textContent='⏹ Dừng';};"
"document.getElementById('btnRadioNext').onclick=()=>{fetch('/radio_next',{method:'POST'});};"
"document.getElementById('btnRadioPrev').onclick=()=>{fetch('/radio_prev',{method:'POST'});};"
"document.getElementById('radioVolume').oninput=(e)=>{const v=e.target.value;document.getElementById('radioVolVal').textContent=parseFloat(v).toFixed(1)+'x';fetch('/radio_volume?gain='+v,{method:'POST'});};"
"function loadRadioStatus(){"
"fetch('/radio_status').then(r=>r.json()).then(d=>{"
"if(d.ok){"
"document.getElementById('radioStationName').textContent=d.station_name;"
"document.getElementById('radioState').textContent=d.state==='playing'?'▶️ Đang phát':d.state==='connecting'?'🔗 Đang kết nối':d.state==='buffering'?'⏳ Đang tải':'⏹ Dừng';"
"document.getElementById('radioVolume').value=d.volume_gain;"
"document.getElementById('radioVolVal').textContent=d.volume_gain.toFixed(1)+'x';"
"let html='';"
"d.stations.forEach(st=>{"
"const active=st.id===d.station?' radio-station active':' radio-station';"
"html+='<div class=\"'+active+'\" data-id=\"'+st.id+'\" style=\"padding:8px;cursor:pointer;background:'+(st.id===d.station?'#e74c3c':'#34495e')+';border-radius:4px;margin-bottom:4px;transition:all 0.2s\" onclick=\"playRadioStation('+st.id+')\">'+st.name+'</div>';"
"});"
"document.getElementById('radioStations').innerHTML=html;"
"}"
"}).catch(()=>{});"
"}"
"function playRadioStation(id){"
"fetch('/radio_play?station='+id,{method:'POST'}).then(r=>r.json()).then(d=>{if(d.ok){loadRadioStatus();startRadioPoll();}}).catch(()=>{});"
"}"
"function startRadioPoll(){stopRadioPoll();radioPollTimer=setInterval(()=>{"
"fetch('/radio_status').then(r=>r.json()).then(d=>{"
"if(d.ok){"
"document.getElementById('radioStationName').textContent=d.station_name;"
"document.getElementById('radioState').textContent=d.state==='playing'?'▶️ Đang phát':d.state==='connecting'?'🔗 Đang kết nối':d.state==='buffering'?'⏳ Đang tải':d.state==='error'?'❌ Lỗi':'⏹ Dừng';"
"document.querySelectorAll('.radio-station').forEach((el,idx)=>{el.style.background=idx===d.station?'#e74c3c':'#34495e';el.className=idx===d.station?'radio-station active':'radio-station';});"
"if(d.state==='stopped'||d.state==='error')stopRadioPoll();"
"}"
"}).catch(()=>{});},1000);}"
"function stopRadioPoll(){if(radioPollTimer){clearInterval(radioPollTimer);radioPollTimer=null;}}"
"/* ===== Tab17: Điều Khiển 2 JS ===== */"
"var dk2Timer=null,dk2JoySpd=0,dk2StopTids=[];"
"function dk2Spd(){return dk2JoySpd>0?dk2JoySpd:parseInt(document.getElementById('dk2Speed').value);}"
"function dk2Start(cmd){"
"dk2StopTids.forEach(clearTimeout);dk2StopTids=[];"
"if(dk2Timer)clearInterval(dk2Timer);"
"fetch('/minizdog_action?cmd='+cmd+'&speed='+dk2Spd()).catch(()=>{});"
"dk2Timer=setInterval(()=>fetch('/minizdog_action?cmd='+cmd+'&speed='+dk2Spd()).catch(()=>{}),200);}"
"function dk2Stop(){"
"if(dk2Timer){clearInterval(dk2Timer);dk2Timer=null;}"
"fetch('/minizdog_action?cmd=stop').catch(()=>{});"
"dk2StopTids=[setTimeout(()=>fetch('/minizdog_action?cmd=stop').catch(()=>{}),120),"
"setTimeout(()=>fetch('/minizdog_action?cmd=stop').catch(()=>{}),300)];}"
"function dk2Action(cmd){fetch('/minizdog_action?cmd='+cmd+'&speed='+dk2Spd()).catch(()=>{});}"
"function dk2Act(cmd){fetch('/minizdog_action?cmd='+cmd).catch(()=>{});}"
"function dk2Dog(cmd,p1,p2){fetch('/action?cmd='+cmd+'&p1='+p1+'&p2='+p2).catch(()=>{});}"
"function dk2Servo(lf,rf,lb,rb){fetch('/minizdog_servo?lf='+lf+'&rf='+rf+'&lb='+lb+'&rb='+rb).catch(()=>{});}"
"/* DK2 main joystick */"
"(function(){"
"var base=document.getElementById('dk2JoyBase');"
"var knob=document.getElementById('dk2JoyKnob');"
"if(!base||!knob)return;"
"var R=100,DEAD=20,active=false,cx=0,cy=0,curCmd=null;"
"function gc(){var r=base.getBoundingClientRect();cx=r.left+r.width/2;cy=r.top+r.height/2;}"
"function mv(e){if(!active)return;e.preventDefault();"
"var dx=e.clientX-cx,dy=e.clientY-cy,d=Math.sqrt(dx*dx+dy*dy);"
"var cd=Math.min(d,R),a=Math.atan2(dy,dx);"
"knob.style.transform='translate(calc(-50% + '+Math.cos(a)*cd+'px),calc(-50% + '+Math.sin(a)*cd+'px))';"
"var cmd=null,disp=document.getElementById('dk2SpeedDisp');"
"if(d>DEAD){var deg=a*180/Math.PI;"
"if(deg>-45&&deg<=45)cmd='right';"
"else if(deg>45&&deg<=135)cmd='backward';"
"else if(deg>-135&&deg<=-45)cmd='forward';"
"else cmd='left';"
"dk2JoySpd=Math.max(2,Math.min(10,Math.round(2+(d-DEAD)/(R-DEAD)*8)));"
"if(disp)disp.textContent=dk2JoySpd;}"
"else{dk2JoySpd=0;if(disp)disp.textContent='\u2014';}"
"if(cmd!==curCmd){curCmd=cmd;if(cmd)dk2Start(cmd);else dk2Stop();}}"
"function en(){if(!active)return;active=false;curCmd=null;dk2JoySpd=0;"
"var d=document.getElementById('dk2SpeedDisp');if(d)d.textContent='\u2014';"
"knob.style.transform='translate(-50%,-50%)';"
"dk2Stop();}"
"base.addEventListener('pointerdown',function(e){e.preventDefault();active=true;gc();base.setPointerCapture(e.pointerId);mv(e);});"
"base.addEventListener('pointermove',mv);"
"base.addEventListener('pointerup',en);"
"base.addEventListener('pointercancel',en);"
"})();"
"/* Action 2/3 recording helpers */"
"var _recN={2:{seq:[],last:null,on:false,playing:false,tids:[]},3:{seq:[],last:null,on:false,playing:false,tids:[]}};"
"function saveActName(n){"
"var nm=document.getElementById('act'+n+'Name').value.trim();"
"if(!nm)return;"
"var st=document.getElementById('act'+n+'NameHint');"
"st.textContent='\u0110ang l\u01B0u...';"
"fetch('/action_name?n='+n+'&name='+encodeURIComponent(nm)).then(r=>r.json()).then(d=>{"
"if(d.ok){document.getElementById('tab'+(n===2?15:16)+'btn').textContent='['+n+'] '+nm;"
"st.textContent='\u2714 \u0110\u00E3 l\u01B0u: '+nm+' (AI d\u00F9ng khi b\u1EA1n n\u00F3i t\u00EAn n\u00E0y)';}"
"else{st.textContent='\u274C L\u01B0u th\u1EA5t b\u1EA1i';}"
"}).catch(()=>{st.textContent='\u274C L\u1ED7i k\u1EBFt n\u1ED1i';});}"
"function loadActName(n){"
"fetch('/action_name?n='+n).then(r=>r.json()).then(d=>{if(d.name){"
"document.getElementById('act'+n+'Name').value=d.name;"
"document.getElementById('tab'+(n===2?15:16)+'btn').textContent='['+n+'] '+d.name;"
"document.getElementById('act'+n+'NameHint').textContent='AI d\u00F9ng action'+n+' khi b\u1EA1n n\u00F3i: '+d.name;"
"}}).catch(()=>{});}"
"function recRefreshN(n){"
"var r=_recN[n];var cnt=r.seq.length;var tot=r.seq.reduce(function(s,x){return s+x.dur;},0);"
"var html=cnt===0?'<em style=\"color:#8b949e\">Ch\u01B0a c\u00F3 b\u01B0\u1EDBc n\u00E0o</em>':r.seq.map(function(s,i){return '<span style=\"color:#1abc9c\">'+i+':'+s.name+'('+s.dur+'ms)</span>';}).join(' | ');"
"document.getElementById('rec'+n+'List').innerHTML=html;"
"}"
"function recActionN(n,cmd,name){"
"var spd=document.getElementById('ldSpeed')?parseInt(document.getElementById('ldSpeed').value):6;"
"fetch('/minizdog_action?cmd='+cmd+'&speed='+spd).catch(()=>{});"
"var r=_recN[n];if(!r.on)return;"
"var now=Date.now();if(r.last){r.last.dur=now-r.last.t;r.seq.push(r.last);r.last=null;}"
"if(cmd!=='stop'){r.last={cmd:cmd,name:name,t:now,dur:500};}"
"recRefreshN(n);}"
"function recDogActionN(n,cmd,p1,p2,name){"
"fetch('/action?cmd='+cmd+'&p1='+p1+'&p2='+p2).catch(()=>{});"
"var r=_recN[n];if(!r.on)return;"
"var now=Date.now();if(r.last){r.last.dur=now-r.last.t;r.seq.push(r.last);r.last=null;}"
"r.last={cmd:cmd,name:name,t:now,dur:2000,dog:true,p1:p1,p2:p2};"
"recRefreshN(n);}"
"function recToggleN(n){"
"var r=_recN[n];var bid='rec'+n+'Btn';var sid='rec'+n+'Status';"
"if(!r.on){r.seq=[];r.last=null;r.on=true;"
"document.getElementById(bid).textContent='\u23F9 K\u1EBFt Th\u00FAc Ghi';"
"document.getElementById(bid).style.background='#c0392b';"
"document.getElementById(sid).textContent='\u23FA \u0110ang ghi...';"
"}else{"
"var now=Date.now();if(r.last){r.last.dur=now-r.last.t;r.seq.push(r.last);r.last=null;}"
"r.on=false;fetch('/minizdog_action?cmd=stop').catch(()=>{});"
"document.getElementById(bid).textContent='\u23FA Ghi';"
"document.getElementById(bid).style.background='#e74c3c';"
"document.getElementById(sid).textContent='\u2714 \u0110\u00E3 ghi '+r.seq.length+' b\u01B0\u1EDBc';"
"recRefreshN(n);recSaveNVSN(n);}}"
"function recPlayN(n){"
"var musicFile=n===2?'/sdcard/hd2.mp3':(n===3?'/sdcard/hd3.mp3':'/sdcard/dance.mp3');"
"var r=_recN[n];if(r.playing||r.seq.length===0)return;"
"r.playing=true;"
"fetch('/bg_play?file='+musicFile).catch(()=>{});"
"var spd=document.getElementById('ldSpeed')?parseInt(document.getElementById('ldSpeed').value):6;"
"document.getElementById('rec'+n+'Status').textContent='\u25B6 \u0110ang ph\u00E1t '+r.seq.length+' b\u01B0\u1EDBc...';"
"var t=0;r.seq.forEach(function(step,i){"
"var tid=setTimeout(function(){"
"var url=step.rawUrl?step.rawUrl:(step.dog?'/action?cmd='+step.cmd+'&p1='+step.p1+'&p2='+step.p2:'/minizdog_action?cmd='+step.cmd+'&speed='+spd);"
"fetch(url).catch(()=>{});},t);r.tids.push(tid);t+=step.dur;});"
"var endTid=setTimeout(function(){"
"fetch('/minizdog_action?cmd=stop').catch(()=>{});fetch('/bg_stop').catch(()=>{});"
"r.playing=false;r.tids=[];document.getElementById('rec'+n+'Status').textContent='\u2714 Ph\u00E1t xong';},t);"
"r.tids.push(endTid);}"
"function recStopN(n){"
"var r=_recN[n];r.tids.forEach(function(id){clearTimeout(id);});r.tids=[];r.playing=false;"
"fetch('/minizdog_action?cmd=stop').catch(()=>{});fetch('/bg_stop').catch(()=>{});"
"document.getElementById('rec'+n+'Status').textContent='\u23F9 D\u1EEB ng ph\u00E1t';}"
"function recClearN(n){"
"var r=_recN[n];r.seq=[];r.last=null;recRefreshN(n);"
"document.getElementById('rec'+n+'Status').textContent='Tr\u1ED1ng \u2014 ch\u01B0a c\u00F3 b\u01B0\u1EDBc n\u00E0o';}"
"function recSaveNVSN(n){"
"var r=_recN[n];if(r.seq.length===0)return;"
"fetch('/rec_save'+n,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(r.seq)})"
".then(rr=>rr.json()).then(function(d){"
"document.getElementById('rec'+n+'Status').textContent=d.ok?'\u2714 \u0110\u00E3 l\u01B0u NVS ('+r.seq.length+' b\u01B0\u1EDBc)':'\u274C L\u01B0u th\u1EA5t b\u1EA1i';}).catch(()=>{});}"
"function recLoadNVSN(n){"
"fetch('/rec_load'+n).then(rr=>rr.json()).then(function(data){"
"if(Array.isArray(data)&&data.length>0){"
"_recN[n].seq=data;recRefreshN(n);"
"document.getElementById('rec'+n+'Status').textContent='\u2714 Kh\u00F4i ph\u1EE5c '+data.length+' b\u01B0\u1EDBc t\u1EEB NVS';"
"}}).catch(()=>{});}"
"/* Radio channel editor */"
"var _radioEditData=[];"
"function loadRadioEditor(){"
"fetch('/radio_channels').then(r=>r.json()).then(channels=>{"
"_radioEditData=channels.map(c=>({title:c.title,url:c.url,artist:c.artist||''}));"
"renderRadioEditor();"
"}).catch(e=>document.getElementById('radioEditStatus').textContent='Lỗi tải: '+e);}"
"function renderRadioEditor(){"
"const d=document.getElementById('radioEditor');"
"let h='';"
"_radioEditData.forEach((c,i)=>{"
"h+='<div style=\"display:flex;gap:4px;align-items:center;margin-bottom:6px\">';"
"h+='<div style=\"flex:1;display:flex;flex-direction:column;gap:3px\">';"
"h+='<input type=\"text\" data-i=\"'+i+'\" data-f=\"title\" value=\"'+escHtmlAttr(c.title)+'\" placeholder=\"Tên đài\" style=\"padding:5px;border:1px solid #e74c3c;border-radius:4px;background:#1a1a1a;color:#f2f2f2;font-size:0.8em;width:100%;box-sizing:border-box\" oninput=\"_radioEditData['+i+'].title=this.value\">';"
"h+='<input type=\"text\" data-i=\"'+i+'\" data-f=\"url\" value=\"'+escHtmlAttr(c.url)+'\" placeholder=\"Stream URL\" style=\"padding:5px;border:1px solid #3498db;border-radius:4px;background:#1a1a1a;color:#8be;font-size:0.75em;width:100%;box-sizing:border-box;font-family:monospace\" oninput=\"_radioEditData['+i+'].url=this.value\">';"
"h+='</div>';"
"h+='<button onclick=\"_radioEditData.splice('+i+',1);renderRadioEditor()\" style=\"background:#e74c3c;border:none;color:white;padding:5px 8px;border-radius:4px;cursor:pointer;font-size:0.85em;flex-shrink:0\">&#x1F5D1;</button>';"
"h+='</div>';"
"});"
"d.innerHTML=h;}"
"function escHtmlAttr(s){return (s||'').replace(/&/g,'&amp;').replace(/\"/g,'&quot;').replace(/</g,'&lt;');}"
"document.getElementById('btnRadioAdd').onclick=()=>{"
"_radioEditData.push({title:'Đài mới',url:'',artist:''});"
"renderRadioEditor();"
"const ed=document.getElementById('radioEditor');"
"ed.scrollTop=ed.scrollHeight;"
"};"
"document.getElementById('btnRadioSave').onclick=()=>{"
"const st=document.getElementById('radioEditStatus');"
"st.textContent='Đang lưu...';"
"const payload=_radioEditData.filter(c=>c.title&&c.url).map(c=>({title:c.title,url:c.url,artist:c.artist||'',duration:'N/A'}));"
"fetch('/radio_channels',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(payload)}).then(r=>r.json()).then(d=>{"
"if(d.ok){st.textContent='✅ Đã lưu '+payload.length+' đài';loadRadioStatus();}else{st.textContent='❌ Lỗi: '+(d.error||'?');}"
"}).catch(e=>{st.textContent='❌ Lỗi kết nối';});};"
"document.getElementById('btnRadioReset').onclick=()=>{"
"if(!confirm('Khôi phục danh sách đài mặc định?'))return;"
"fetch('/radio_channels',{method:'POST',headers:{'Content-Type':'application/json'},body:'[]'}).then(r=>r.json()).then(d=>{"
"document.getElementById('radioEditStatus').textContent=d.ok?'✅ Đã khôi phục mặc định':'❌ Lỗi';"
"if(d.ok){loadRadioEditor();loadRadioStatus();}"
"}).catch(()=>{document.getElementById('radioEditStatus').textContent='❌ Lỗi kết nối';});};"
"/* Album photo viewer */"
"var albumCurrentPath='/sdcard',albumImages=[],albumLightboxIdx=0,albumSlideshowTimer=null;"
"function albumEscHtml(s){return s.replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;');}"
"function loadAlbumDir(path){"
"albumCurrentPath=path;"
"document.getElementById('albumStatus').textContent='&#x1F4C2; '+path;"
"document.getElementById('albumGrid').innerHTML='<div style=\"grid-column:1/-1;text-align:center;padding:20px;color:#8b949e\">&#x23F3; &#x110;ang t&#x1EA3;i...</div>';"
"fetch('/img_list?path='+encodeURIComponent(path)).then(function(r){return r.json();}).then(function(d){"
"if(!d.mounted){document.getElementById('albumStatus').textContent='&#x274C; Kh\xf4ng c\xf3 th\u1ebb nh\u1edb';document.getElementById('albumGrid').innerHTML='';return;}"
"albumImages=d.files.filter(function(f){return f.img;});"
"document.getElementById('albumStatus').textContent='&#x1F4C2; '+path+' | '+albumImages.length+' \u1ea3nh';"
"var h='';"
"d.files.forEach(function(f){"
"if(f.dir){"
"h+='<div data-albumpath='+JSON.stringify(f.path)+' onclick=\"loadAlbumDir(this.dataset.albumpath)\" style=\"aspect-ratio:1;background:#101010;border-radius:8px;cursor:pointer;display:flex;flex-direction:column;align-items:center;justify-content:center;border:1px solid #34495e;font-size:0.7em;color:#3498db;padding:4px;gap:4px\"><span style=\"font-size:1.8em\">&#x1F4C1;</span><span style=\"word-break:break-all;text-align:center\">'+albumEscHtml(f.name)+'</span></div>';"
"}else{"
"var idx=albumImages.indexOf(f);"
"h+='<div onclick=\"albumOpenLightbox('+idx+')\" style=\"aspect-ratio:1;background:#101010;border-radius:8px;cursor:pointer;overflow:hidden;border:1px solid #34495e;position:relative\"><img loading=\"lazy\" src=\"/img_serve?path='+encodeURIComponent(f.path)+'\" style=\"width:100%;height:100%;object-fit:cover;display:block\"><div style=\"position:absolute;bottom:0;left:0;right:0;background:rgba(0,0,0,0.5);color:#f2f2f2;font-size:0.6em;padding:2px 4px;overflow:hidden;white-space:nowrap;text-overflow:ellipsis\">'+albumEscHtml(f.name)+'</div></div>';"
"}"
"});"
"if(!h)h='<div style=\"grid-column:1/-1;text-align:center;padding:20px;color:#8b949e\">Kh\xf4ng c\xf3 \u1ea3nh n\xe0o</div>';"
"document.getElementById('albumGrid').innerHTML=h;"
"}).catch(function(){document.getElementById('albumStatus').textContent='&#x274C; L\u1ed7i k\u1ebft n\u1ed1i';document.getElementById('albumGrid').innerHTML='';});}"
"function albumOpenLightbox(idx){"
"if(!albumImages.length)return;"
"albumLightboxIdx=Math.max(0,Math.min(idx,albumImages.length-1));"
"document.getElementById('albumLightbox').style.display='flex';"
"albumShowLightboxImg();}"
"function albumShowLightboxImg(){"
"var f=albumImages[albumLightboxIdx];"
"if(!f)return;"
"document.getElementById('albumLightboxImg').src='/img_serve?path='+encodeURIComponent(f.path);"
"document.getElementById('albumLightboxCaption').textContent=(albumLightboxIdx+1)+'/'+albumImages.length+' \u2014 '+f.name;}"
"function startAlbumSlideshow(){"
"if(!albumImages.length){alert('Kh\xf4ng c\xf3 \u1ea3nh!');return;}"
"var iv=parseInt(document.getElementById('albumInterval').value)||3000;"
"albumOpenLightbox(0);"
"if(albumSlideshowTimer)clearInterval(albumSlideshowTimer);"
"albumSlideshowTimer=setInterval(function(){albumLightboxIdx=(albumLightboxIdx+1)%albumImages.length;albumShowLightboxImg();},iv);"
"document.getElementById('btnAlbumSlideshow').style.display='none';"
"document.getElementById('btnAlbumSlideshowStop').style.display='block';}"
"function stopAlbumSlideshow(){"
"if(albumSlideshowTimer){clearInterval(albumSlideshowTimer);albumSlideshowTimer=null;}"
"document.getElementById('btnAlbumSlideshow').style.display='block';"
"document.getElementById('btnAlbumSlideshowStop').style.display='none';}"
"document.getElementById('btnLbClose').onclick=function(){document.getElementById('albumLightbox').style.display='none';stopAlbumSlideshow();};"
"document.getElementById('btnLbPrev').onclick=function(){albumLightboxIdx=(albumLightboxIdx-1+albumImages.length)%albumImages.length;albumShowLightboxImg();};"
"document.getElementById('btnLbNext').onclick=function(){albumLightboxIdx=(albumLightboxIdx+1)%albumImages.length;albumShowLightboxImg();};"
"document.getElementById('btnAlbumSlideshow').onclick=startAlbumSlideshow;"
"document.getElementById('btnAlbumSlideshowStop').onclick=stopAlbumSlideshow;"
"document.getElementById('btnAlbumToDisplay').addEventListener('click',function(){"
"var iv=parseInt(document.getElementById('albumInterval').value)||0;"
"fetch('/album/display?action=start&index=0&interval='+iv).then(function(r){return r.json();}).then(function(d){"
"document.getElementById('albumDispStatus').textContent='#'+(d.index+1)+'/'+d.count;}).catch(function(){});});"
"document.getElementById('btnAlbumDispStop').addEventListener('click',function(){"
"fetch('/album/display?action=stop').then(function(r){return r.json();}).then(function(d){"
"document.getElementById('albumDispStatus').textContent='D\u1eebng';}).catch(function(){});});"
"document.getElementById('btnAlbumDispNext').addEventListener('click',function(){"
"fetch('/album/display?action=next').then(function(r){return r.json();}).then(function(d){"
"document.getElementById('albumDispStatus').textContent='#'+(d.index+1)+'/'+d.count;}).catch(function(){});});"
"document.getElementById('btnAlbumDispPrev').addEventListener('click',function(){"
"fetch('/album/display?action=prev').then(function(r){return r.json();}).then(function(d){"
"document.getElementById('albumDispStatus').textContent='#'+(d.index+1)+'/'+d.count;}).catch(function(){});});"
"document.getElementById('btnAlbumRefresh').onclick=function(){loadAlbumDir(albumCurrentPath);};"
"document.getElementById('btnAlbumBack').onclick=function(){"
"if(albumCurrentPath==='/sdcard')return;"
"var p=albumCurrentPath.substring(0,albumCurrentPath.lastIndexOf('/'));"
"loadAlbumDir(p||'/sdcard');};"
"document.getElementById('btnAlbumUpload').onclick=function(){document.getElementById('albumFileInput').click();};"
"document.getElementById('albumFileInput').addEventListener('change',function(){"
"var files=this.files;if(!files.length)return;"
"var prog=document.getElementById('albumUploadProgress');"
"var bar=document.getElementById('albumUploadBar');"
"var nm=document.getElementById('albumUploadName');"
"prog.style.display='block';var i=0;"
"function albumNext(){"
"if(i>=files.length){prog.style.display='none';bar.style.width='0%';loadAlbumDir(albumCurrentPath);return;}"
"var f=files[i];nm.textContent=f.name+' ('+(i+1)+'/'+files.length+')';"
"bar.style.width=Math.round(i*100/files.length)+'%';"
"var xhr=new XMLHttpRequest();"
"xhr.upload.onprogress=function(e){if(e.lengthComputable)bar.style.width=Math.round((i+e.loaded/e.total)*100/files.length)+'%';};"
"xhr.onload=function(){i++;albumNext();};"
"xhr.onerror=function(){i++;albumNext();};"
"xhr.open('POST','/sd_upload?path='+encodeURIComponent(albumCurrentPath+'/'+f.name));"
"xhr.setRequestHeader('Content-Type','application/octet-stream');"
"xhr.send(f);}"
"albumNext();this.value='';});"
"/* Robot Dog Web Control */"
"function sendDogAction(cmd,steps,speed){"
"const url='/action?cmd='+cmd+'&p1='+steps+'&p2='+speed;"
"fetch(url).then(function(r){return r.text();}).then(function(t){"
"console.log('Dog action: '+cmd,t);"
"}).catch(function(e){console.error(e);});"
"}"
"/* recNVS - save/load/export/import record sequence */"
"function recSaveNVS(){"
"if(_rec.seq.length===0)return;"
"fetch('/rec_save',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(_rec.seq)})"
".then(r=>r.json()).then(function(d){"
"document.getElementById('recStatus').textContent=d.ok?'\\u2714 \\u0110\\xE3 l\\u01B0u NVS ('+_rec.seq.length+' b\\u01B0\\u1EDBc)':'\\u274C L\\u01B0u th\\u1EA5t b\\u1EA1i';"
"}).catch(()=>{});"
"}"
"function saveTouchMode(){"
"var m=document.getElementById('touchMode').value;"
"fetch('/touch_mode_save',{method:'POST',body:m}).then(()=>{"
"document.getElementById('touchModeStatus').textContent='\u2714 \u0110\u00E3 l\u01B0u ch\u1EBF \u0111\u1ED9 '+m;});"
"}"
"function loadTouchMode(){"
"fetch('/touch_mode_load').then(r=>r.text()).then(function(t){"
"var m=parseInt(t);if(m>=1&&m<=9){"
"document.getElementById('touchMode').value=m.toString();"
"document.getElementById('touchModeStatus').textContent='\u2714 Ch\u1EBF \u0111\u1ED9: '+m;}})"
".catch(()=>{});"
"}"
"function recLoadNVS(){"
"fetch('/rec_load').then(r=>r.json()).then(function(data){"
"if(Array.isArray(data)&&data.length>0){"
"_rec.seq=data;recRefresh();"
"document.getElementById('recStatus').textContent='\\u2714 Kh\\xF4i ph\\u1EE5c '+data.length+' b\\u01B0\\u1EDBc t\\u1EEB NVS';"
"}"
"}).catch(()=>{});"
"}"
"function recExport(){"
"if(_rec.seq.length===0)return;"
"var blob=new Blob([JSON.stringify(_rec.seq,null,2)],{type:'application/json'});"
"var a=document.createElement('a');a.href=URL.createObjectURL(blob);a.download='record.json';a.click();"
"}"
"function recImport(){"
"var input=document.createElement('input');input.type='file';input.accept='.json';"
"input.onchange=function(e){"
"var file=e.target.files[0];if(!file)return;"
"var reader=new FileReader();"
"reader.onload=function(ev){"
"try{var d=JSON.parse(ev.target.result);"
"if(Array.isArray(d)){_rec.seq=d;recRefresh();recSaveNVS();"
"document.getElementById('recStatus').textContent='\\u2714 \\u0110\\xE3 nh\\u1EADp '+d.length+' b\\u01B0\\u1EDBc';}"
"}catch(ex){}};reader.readAsText(file);};"
"input.click();"
"}"
"recLoadNVS();"
"loadTouchMode();"
"// Load action names & sequences for action2/action3"
"recLoadNVSN(2);recLoadNVSN(3);"
"loadActName(2);loadActName(3);"
"// Action buttons for rec2/rec3 are now rendered directly in HTML"
"function _syncUI(d){var on=d.enabled==1;var btn=document.getElementById('btnSyncToggle');var badge=document.getElementById('syncBadge');btn.textContent=on?'\\u23F9 T\\u1EAFt \u0111\u1ED3ng b\u1ED9':'\\u25B6 B\u1EADt \u0111\u1ED3ng b\u1ED9';btn.style.background=on?'#e74c3c':'#27ae60';badge.textContent=on?(d.role==1?'MASTER':'SLAVE'):'T\\u1EAFt';badge.style.background=on?(d.role==1?'#1a5c2a':'#1a3a5c'):'#333';badge.style.color=on?'#2ecc71':'#aaa';if(d.role>0)document.getElementById('syncRole').value=d.role.toString();document.getElementById('syncStatus').textContent=on?'\\u2705 ESP-NOW \u0111ang ch\u1EA1y':'\\u23F9 ESP-NOW d\u1EEB ng';}"
"function toggleSync(){fetch('/sync_role').then(x=>x.json()).then(function(d){var next=d.enabled?0:1;fetch('/sync_enable?set='+next).then(x=>x.json()).then(_syncUI).catch(function(){});}).catch(function(){});}"
"function saveRole(){var r=document.getElementById('syncRole').value;fetch('/sync_role?set='+r).then(x=>x.json()).then(_syncUI).catch(function(){});}"
"function loadSync(){fetch('/sync_role').then(x=>x.json()).then(_syncUI).catch(function(){});}"
"loadSync();"
"</script>"
"</body></html>";

// Helper function to get query parameter value
static esp_err_t get_query_param(httpd_req_t *req, const char *key, char *value, size_t value_len) {
    size_t buf_len = httpd_req_get_url_query_len(req) + 1;
    if (buf_len > 1) {
        char *buf = malloc(buf_len);
        if (!buf) return ESP_ERR_NO_MEM;
        
        if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
            if (httpd_query_key_value(buf, key, value, value_len) == ESP_OK) {
                free(buf);
                return ESP_OK;
            }
        }
        free(buf);
    }
    return ESP_FAIL;
}

// URL decode %XX sequences in-place
static void url_decode_in_place(char *str) {
    char *src = str, *dst = str;
    while (*src) {
        if (*src == '%' && src[1] && src[2]) {
            char hex[3] = { src[1], src[2], 0 };
            char *end;
            long val = strtol(hex, &end, 16);
            if (end == hex + 2) {
                *dst++ = (char)val;
                src += 3;
                continue;
            }
        } else if (*src == '+') {
            *dst++ = ' ';
            src++;
            continue;
        }
        *dst++ = *src++;
    }
    *dst = '\0';
}

static int get_query_param_int(httpd_req_t *req, const char *key, int default_val) {
    char value[16];
    if (get_query_param(req, key, value, sizeof(value)) == ESP_OK) {
        return atoi(value);
    }
    return default_val;
}

// Handler for root page
static esp_err_t root_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send(req, html_content, strlen(html_content));
    return ESP_OK;
}

// Forward declarations for headstand
static TaskHandle_t s_headstand_task_handle = NULL;
static void headstand_task(void *pvParameter);

// Robot Dog action handler
static esp_err_t dog_action_handler(httpd_req_t *req) {
    char query[200] = {0};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        char cmd[50] = {0};
        char p1_str[20] = {0};
        char p2_str[20] = {0};
        httpd_query_key_value(query, "cmd", cmd, sizeof(cmd));
        httpd_query_key_value(query, "p1", p1_str, sizeof(p1_str));
        httpd_query_key_value(query, "p2", p2_str, sizeof(p2_str));
        int steps = atoi(p1_str);
        int speed = atoi(p2_str);

        ESP_LOGI(TAG, "Dog action: cmd=%s steps=%d speed=%d", cmd, steps, speed);

        int action_id = 0;
        if (strcmp(cmd, "dog_walk") == 0) action_id = DOG_ACTION_WALK;
        else if (strcmp(cmd, "dog_walk_back") == 0) action_id = DOG_ACTION_WALK_BACK;
        else if (strcmp(cmd, "dog_turn_left") == 0) action_id = DOG_ACTION_TURN_LEFT;
        else if (strcmp(cmd, "dog_turn_right") == 0) action_id = DOG_ACTION_TURN_RIGHT;
        else if (strcmp(cmd, "dog_sit_down") == 0) action_id = DOG_ACTION_SIT_DOWN;
        else if (strcmp(cmd, "dog_lie_down") == 0) action_id = DOG_ACTION_LIE_DOWN;
        else if (strcmp(cmd, "dog_jump") == 0) action_id = DOG_ACTION_JUMP;
        else if (strcmp(cmd, "dog_bow") == 0) action_id = DOG_ACTION_BOW;
        else if (strcmp(cmd, "dog_dance") == 0) action_id = DOG_ACTION_DANCE;
        else if (strcmp(cmd, "dog_wave") == 0) action_id = DOG_ACTION_WAVE;
        else if (strcmp(cmd, "dog_home") == 0) action_id = DOG_ACTION_HOME;
        else if (strcmp(cmd, "dog_dance4") == 0) action_id = DOG_ACTION_DANCE4;
        else if (strcmp(cmd, "dog_stretch") == 0) action_id = DOG_ACTION_STRETCH;
        else if (strcmp(cmd, "dog_scratch") == 0) action_id = DOG_ACTION_SCRATCH;
        else if (strcmp(cmd, "dog_wag_tail") == 0) action_id = DOG_ACTION_WAG_TAIL;
        else if (strcmp(cmd, "dog_roll_over") == 0) action_id = DOG_ACTION_ROLL_OVER;
        else if (strcmp(cmd, "dog_play_dead") == 0) action_id = DOG_ACTION_PLAY_DEAD;
        else if (strcmp(cmd, "dog_sidestep_left") == 0) action_id = DOG_ACTION_SIDESTEP;
        else if (strcmp(cmd, "dog_sidestep_right") == 0) action_id = DOG_ACTION_SIDESTEP;
        else if (strcmp(cmd, "dog_sidestep") == 0) action_id = DOG_ACTION_SIDESTEP;
        else if (strcmp(cmd, "dog_pushup") == 0) action_id = DOG_ACTION_PUSHUP;
        else if (strcmp(cmd, "dog_balance") == 0) action_id = DOG_ACTION_BALANCE;
        else if (strcmp(cmd, "dog_toilet") == 0) action_id = DOG_ACTION_TOILET;
        else if (strcmp(cmd, "dog_stand_up") == 0) action_id = DOG_ACTION_STAND_UP;
        else if (strcmp(cmd, "dog_headstand") == 0) {
            if (s_headstand_task_handle == NULL)
                xTaskCreate(headstand_task, "headstand", 3072, NULL, 5, &s_headstand_task_handle);
        }
        else if (strcmp(cmd, "dog_stop") == 0) {
            linkdog_stop();
        }

        if (action_id > 0) {
            // Map old Otto action IDs to Linkdog actions
            if      (action_id == DOG_ACTION_WALK)      linkdog_set_action(LD_ACTION_FORWARD);
            else if (action_id == DOG_ACTION_WALK_BACK) linkdog_set_action(LD_ACTION_BACKWARD);
            else if (action_id == DOG_ACTION_TURN_LEFT) linkdog_set_action(LD_ACTION_LEFT);
            else if (action_id == DOG_ACTION_TURN_RIGHT)linkdog_set_action(LD_ACTION_RIGHT);
            else if (action_id == DOG_ACTION_SIT_DOWN)  linkdog_set_action(LD_ACTION_SITDOWN);
            else if (action_id == DOG_ACTION_LIE_DOWN)  linkdog_set_action(LD_ACTION_GETDOWN);
            else if (action_id == DOG_ACTION_STRETCH)   linkdog_set_action(LD_ACTION_STRETCH);
            else if (action_id == DOG_ACTION_HOME ||    
                     action_id == DOG_ACTION_STAND_UP)  linkdog_set_action(LD_ACTION_STANDUP);
            else if (action_id == DOG_ACTION_BOW)       linkdog_set_action_ex(LD_ACTION_BOW,     steps,  speed);
            else if (action_id == DOG_ACTION_SCRATCH)   linkdog_set_action_ex(LD_ACTION_SCRATCH, steps,  speed);
            else if (action_id == DOG_ACTION_PUSHUP)    linkdog_set_action_ex(LD_ACTION_PUSHUP,  steps,  speed);
            else if (action_id == DOG_ACTION_BALANCE)   linkdog_set_action_ex(LD_ACTION_BALANCE, steps,  speed);
            else if (action_id == DOG_ACTION_TOILET)    linkdog_set_action_ex(LD_ACTION_TOILET,  steps,  speed);
            /* Other Otto-only actions ignored */
        }

        httpd_resp_set_type(req, "text/plain");
        httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    } else {
        httpd_resp_set_type(req, "text/plain");
        httpd_resp_sendstr(req, "{\"status\":\"error\"}");
    }
    return ESP_OK;
}

// Handler: GET /minizdog_action?cmd=forward|backward|left|right|stop|standup|getdown|sitdown|stretch|handshake|crawl|leftright|frontback|headfwd|headback&speed=N
static esp_err_t minizdog_action_handler(httpd_req_t *req) {
    char val[32] = {0};
    if (get_query_param(req, "speed", val, sizeof(val)) == ESP_OK) {
        int spd = atoi(val);
        linkdog_set_speed(spd);
    }
    if (get_query_param(req, "cmd", val, sizeof(val)) == ESP_OK) {
        if      (strcmp(val, "forward")   == 0) linkdog_set_action(LD_ACTION_FORWARD);
        else if (strcmp(val, "backward")  == 0) linkdog_set_action(LD_ACTION_BACKWARD);
        else if (strcmp(val, "left")      == 0) linkdog_set_action(LD_ACTION_LEFT);
        else if (strcmp(val, "right")     == 0) linkdog_set_action(LD_ACTION_RIGHT);
        else if (strcmp(val, "standup")   == 0) linkdog_set_action(LD_ACTION_STANDUP);
        else if (strcmp(val, "getdown")   == 0) linkdog_set_action(LD_ACTION_GETDOWN);
        else if (strcmp(val, "sitdown")   == 0) linkdog_set_action(LD_ACTION_SITDOWN);
        else if (strcmp(val, "stretch")   == 0) linkdog_set_action(LD_ACTION_STRETCH);
        else if (strcmp(val, "handshake") == 0) linkdog_set_action(LD_ACTION_HANDSHAKE);
        else if (strcmp(val, "crawl")     == 0) linkdog_set_action(LD_ACTION_CRAWL);
        else if (strcmp(val, "leftright") == 0) linkdog_set_action(LD_ACTION_LEFTRIGHT);
        else if (strcmp(val, "frontback") == 0) linkdog_set_action(LD_ACTION_FRONTBACK);
        else if (strcmp(val, "headfwd")   == 0) linkdog_set_action(LD_ACTION_HEADFWD);
        else if (strcmp(val, "headback")  == 0) linkdog_set_action(LD_ACTION_HEADBACK);
        else if (strcmp(val, "kickleft")  == 0) linkdog_set_action(LD_ACTION_KICKLEFT);
        else if (strcmp(val, "kickright") == 0) linkdog_set_action(LD_ACTION_KICKRIGHT);
        else if (strcmp(val, "greetings") == 0) { set_robot_emoji("happy");     linkdog_set_action_ex(LD_ACTION_GREETINGS, 3, 0); }
        else if (strcmp(val, "butt_wiggle") == 0) { set_robot_emoji("laughing"); linkdog_set_action_ex(LD_ACTION_BUTT_WIGGLE, 4, 0); }
        else if (strcmp(val, "tail_wiggle") == 0) { set_robot_emoji("happy");    linkdog_set_action_ex(LD_ACTION_TAIL_WIGGLE, 6, 0); }
        else if (strcmp(val, "marking")   == 0) { set_robot_emoji("cool");       linkdog_set_action_ex(LD_ACTION_MARKING, 3000, 0); }
        else if (strcmp(val, "gun")       == 0) { set_robot_emoji("cool");       linkdog_set_action_ex(LD_ACTION_GUN, 2, 0); }
        else if (strcmp(val, "eat")       == 0) { set_robot_emoji("delicious");  linkdog_set_action_ex(LD_ACTION_EAT, 0, 0); }
        else if (strcmp(val, "drink")     == 0) { set_robot_emoji("delicious");  linkdog_set_action_ex(LD_ACTION_DRINK, 3, 0); }
        else if (strcmp(val, "actcute")   == 0) { set_robot_emoji("loving");     linkdog_set_action_ex(LD_ACTION_ACTCUTE, 0, 0); }
        else if (strcmp(val, "wronged")   == 0) { set_robot_emoji("sad");        linkdog_set_action_ex(LD_ACTION_WRONGED, 0, 0); }
        else if (strcmp(val, "sleep")     == 0) { set_robot_emoji("sleepy");     linkdog_set_action_ex(LD_ACTION_SLEEP, 0, 0); }
        else if (strcmp(val, "shiver")    == 0) { set_robot_emoji("surprised");  linkdog_set_action_ex(LD_ACTION_SHIVER, 0, 0); }
        else if (strcmp(val, "fart")      == 0) { set_robot_emoji("funny");      linkdog_set_action_ex(LD_ACTION_FART, 2, 0); }
        else if (strcmp(val, "talent")    == 0) { set_robot_emoji("cool");       linkdog_set_action_ex(LD_ACTION_TALENT, 0, 0); }
        else if (strcmp(val, "random_dance") == 0) { set_robot_emoji("happy"); linkdog_set_action_ex(LD_ACTION_DANCE, 0, 0); }
        else                                    linkdog_stop();
    } else {
        linkdog_stop();
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler: GET /stretch_phase?p=N — jump to stretch phase N (0-9) for debug
static esp_err_t stretch_phase_handler(httpd_req_t *req) {
    char val[8] = {0};
    if (get_query_param(req, "speed", val, sizeof(val)) == ESP_OK) {
        int spd = atoi(val);
        if (spd >= 1 && spd <= 10) linkdog_set_speed(spd);
    }
    if (get_query_param(req, "p", val, sizeof(val)) == ESP_OK) {
        int phase = atoi(val);
        linkdog_set_stretch_phase(phase);
        ESP_LOGI(TAG, "Stretch phase jump: %d", phase);
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler: GET /leftright_phase?p=N&speed=S
static esp_err_t leftright_phase_handler(httpd_req_t *req) {
    char val[8] = {0};
    if (get_query_param(req, "speed", val, sizeof(val)) == ESP_OK) {
        int spd = atoi(val);
        if (spd >= 1 && spd <= 10) linkdog_set_speed(spd);
    }
    if (get_query_param(req, "p", val, sizeof(val)) == ESP_OK) {
        linkdog_set_leftright_phase(atoi(val));
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler: GET /frontback_phase?p=N&speed=S
static esp_err_t frontback_phase_handler(httpd_req_t *req) {
    char val[8] = {0};
    if (get_query_param(req, "speed", val, sizeof(val)) == ESP_OK) {
        int spd = atoi(val);
        if (spd >= 1 && spd <= 10) linkdog_set_speed(spd);
    }
    if (get_query_param(req, "p", val, sizeof(val)) == ESP_OK) {
        linkdog_set_frontback_phase(atoi(val));
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler: GET /minizdog_servo?lf=90&rf=90&lb=90&rb=90 — set 4 servo angles directly
static esp_err_t minizdog_servo_handler(httpd_req_t *req) {
    char val[16];
    int lf = 90, rf = 90, lb = 90, rb = 90;
    if (get_query_param(req, "lf", val, sizeof(val)) == ESP_OK) lf = atoi(val);
    if (get_query_param(req, "rf", val, sizeof(val)) == ESP_OK) rf = atoi(val);
    if (get_query_param(req, "lb", val, sizeof(val)) == ESP_OK) lb = atoi(val);
    if (get_query_param(req, "rb", val, sizeof(val)) == ESP_OK) rb = atoi(val);
    // Clamp to valid range
    if (lf < 0) lf = 0; else if (lf > 180) lf = 180;
    if (rf < 0) rf = 0; else if (rf > 180) rf = 180;
    if (lb < 0) lb = 0; else if (lb > 180) lb = 180;
    if (rb < 0) rb = 0; else if (rb > 180) rb = 180;
    linkdog_set_pose(lf, rf, lb, rb);
    ESP_LOGI(TAG, "Linkdog servo: LF=%d RF=%d LB=%d RB=%d", lf, rf, lb, rb);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler for setting sleep config
static esp_err_t sleep_config_handler(httpd_req_t *req) {
    char val[16];
    int sleep_sec = -2, shutdown_sec = -2;  // -2 = not provided
    
    if (get_query_param(req, "sleep", val, sizeof(val)) == ESP_OK) {
        sleep_sec = atoi(val);
    }
    if (get_query_param(req, "shutdown", val, sizeof(val)) == ESP_OK) {
        shutdown_sec = atoi(val);
    }
    
    if (sleep_sec != -2 || shutdown_sec != -2) {
        // Get current values first
        int cur_sleep, cur_shutdown;
        get_sleep_config(&cur_sleep, &cur_shutdown);
        if (sleep_sec != -2) cur_sleep = sleep_sec;
        if (shutdown_sec != -2) cur_shutdown = shutdown_sec;
        set_sleep_config(cur_sleep, cur_shutdown);
        
        char json[96];
        snprintf(json, sizeof(json), "{\"ok\":1,\"sleep\":%d,\"shutdown\":%d}", cur_sleep, cur_shutdown);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, json);
    } else {
        httpd_resp_sendstr(req, "{\"ok\":0,\"err\":\"no params\"}");
    }
    return ESP_OK;
}

// Handler for getting sleep config
static esp_err_t get_sleep_config_handler(httpd_req_t *req) {
    int sleep_sec, shutdown_sec;
    get_sleep_config(&sleep_sec, &shutdown_sec);
    int ps = get_music_power_save();
    
    char json[128];
    snprintf(json, sizeof(json), "{\"sleep\":%d,\"shutdown\":%d,\"power_save\":%d}", 
             sleep_sec, shutdown_sec, ps);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json);
    return ESP_OK;
}

// Handler for music power save toggle
static esp_err_t music_powersave_handler(httpd_req_t *req) {
    char val[8];
    if (get_query_param(req, "on", val, sizeof(val)) == ESP_OK) {
        set_music_power_save(atoi(val));
    }
    int ps = get_music_power_save();
    char json[48];
    snprintf(json, sizeof(json), "{\"power_save\":%d}", ps);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json);
    return ESP_OK;
}

// ====== Music streaming handlers ======
static esp_err_t music_search_handler(httpd_req_t *req) {
    char song[128] = {0};
    char artist[128] = {0};
    get_query_param(req, "song", song, sizeof(song));
    get_query_param(req, "artist", artist, sizeof(artist));
    url_decode_in_place(song);
    url_decode_in_place(artist);
    
    if (strlen(song) == 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing 'song' parameter");
        return ESP_FAIL;
    }
    
    ESP_LOGI(TAG, "Music search: song='%s' artist='%s'", song, artist);
    // Stop SD player if running before streaming
    SdPlayer_Stop();
    int ok = StreamPlayer_SearchAndPlay(song, artist);
    
    httpd_resp_set_type(req, "application/json");
    if (ok) {
        httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    } else {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"msg\":\"Search failed\"}");
    }
    return ESP_OK;
}

static esp_err_t music_stop_handler(httpd_req_t *req) {
    StreamPlayer_Stop();
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

static esp_err_t music_status_handler(httpd_req_t *req) {
    int state = StreamPlayer_GetState();
    const char* title = StreamPlayer_GetTitle();
    const char* artist = StreamPlayer_GetArtist();
    const char* status = StreamPlayer_GetStatusText();
    const char* lyric = StreamPlayer_GetCurrentLyricText();
    int64_t time_ms = StreamPlayer_GetPlayTimeMs();
    int lyric_idx = StreamPlayer_GetCurrentLyricIndex();
    int lyric_count = StreamPlayer_GetLyricCount();
    
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "state", state);
    cJSON_AddStringToObject(root, "title", title ? title : "");
    cJSON_AddStringToObject(root, "artist", artist ? artist : "");
    cJSON_AddStringToObject(root, "status", status ? status : "");
    cJSON_AddNumberToObject(root, "time_ms", (double)time_ms);
    cJSON_AddStringToObject(root, "lyric", lyric ? lyric : "");
    cJSON_AddNumberToObject(root, "lyric_idx", lyric_idx);
    cJSON_AddNumberToObject(root, "lyric_count", lyric_count);
    
    char *json_str = cJSON_PrintUnformatted(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json_str ? json_str : "{}");
    cJSON_free(json_str);
    cJSON_Delete(root);
    return ESP_OK;
}

static esp_err_t music_server_handler(httpd_req_t *req) {
    char url[256] = {0};
    
    // If no URL param -> return current server URL (GET query)
    if (get_query_param(req, "url", url, sizeof(url)) != ESP_OK || strlen(url) == 0) {
        // Return current server URL
        const char* current = StreamPlayer_GetServerUrl();
        char resp[300];
        snprintf(resp, sizeof(resp), "{\"status\":\"ok\",\"url\":\"%s\"}", current ? current : "");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, resp);
        return ESP_OK;
    }
    
    // URL decode (encodeURIComponent encodes : and /)
    url_decode_in_place(url);

    // Reject masked URLs (defensive — old UI used to send ************...)
    if (strncmp(url, "************", 12) == 0) {
        ESP_LOGW(TAG, "Rejected masked URL");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"msg\":\"masked url\"}");
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Set music server URL: %s", url);
    StreamPlayer_SetServerUrl(url);  // Also saves to NVS
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

// Server URL 2: save/load from NVS only (for quick switching)
static esp_err_t music_server2_handler(httpd_req_t *req) {
    char url[256] = {0};
    
    if (get_query_param(req, "url", url, sizeof(url)) != ESP_OK || strlen(url) == 0) {
        // Return saved server2 URL from NVS
        nvs_handle_t nvs;
        char saved[256] = {0};
        if (nvs_open("music", NVS_READONLY, &nvs) == ESP_OK) {
            size_t len = sizeof(saved);
            nvs_get_str(nvs, "server_url2", saved, &len);
            nvs_close(nvs);
        }
        char resp[300];
        snprintf(resp, sizeof(resp), "{\"status\":\"ok\",\"url\":\"%s\"}", saved);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, resp);
        return ESP_OK;
    }
    
    url_decode_in_place(url);
    char masked_url2[300];
    int url2_len = strlen(url);
    if (url2_len > 12) {
        snprintf(masked_url2, sizeof(masked_url2), "************%s", url + 12);
    } else {
        strncpy(masked_url2, "***", sizeof(masked_url2) - 1);
        masked_url2[sizeof(masked_url2) - 1] = '\0';
    }
    ESP_LOGI(TAG, "Save music server2 URL: %s", masked_url2);
    
    nvs_handle_t nvs;
    if (nvs_open("music", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_str(nvs, "server_url2", url);
        nvs_commit(nvs);
        nvs_close(nvs);
    }
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

static esp_err_t minitv_server_handler(httpd_req_t *req) {
    char url[256] = {0};
    httpd_resp_set_type(req, "application/json");

    if (get_query_param(req, "url", url, sizeof(url)) != ESP_OK || strlen(url) == 0) {
        // GET: return current URL from NVS
        char current[256] = {0};
        nvs_handle_t nvs;
        if (nvs_open("stream", NVS_READONLY, &nvs) == ESP_OK) {
            size_t len = sizeof(current);
            nvs_get_str(nvs, "server_url", current, &len);
            nvs_close(nvs);
        }
        if (strlen(current) == 0) {
            strncpy(current, "http://192.168.0.216:8888", sizeof(current) - 1);
        }
        char resp[300];
        snprintf(resp, sizeof(resp), "{\"status\":\"ok\",\"url\":\"%s\"}", current);
        httpd_resp_sendstr(req, resp);
        return ESP_OK;
    }

    url_decode_in_place(url);
    ESP_LOGI(TAG, "Set MiniTV server URL: %s", url);

    nvs_handle_t nvs;
    if (nvs_open("stream", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_str(nvs, "server_url", url);
        nvs_commit(nvs);
        nvs_close(nvs);
    }

    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

// ---- Image Server handler: lưu/đọc URL server tìm hình ảnh ----
static esp_err_t img_server_handler(httpd_req_t *req) {
    char url[256] = {0};
    httpd_resp_set_type(req, "application/json");

    if (get_query_param(req, "url", url, sizeof(url)) != ESP_OK || strlen(url) == 0) {
        // GET: trả về URL hiện tại từ NVS
        char current[256] = {0};
        nvs_handle_t nvs;
        if (nvs_open("imgserver", NVS_READONLY, &nvs) == ESP_OK) {
            size_t len = sizeof(current);
            nvs_get_str(nvs, "url", current, &len);
            nvs_close(nvs);
        }
        // Không trả default vào response — frontend tự hiện placeholder
        char resp[320];
        if (strlen(current) > 0) {
            snprintf(resp, sizeof(resp), "{\"status\":\"ok\",\"url\":\"%s\"}", current);
        } else {
            snprintf(resp, sizeof(resp), "{\"status\":\"ok\",\"url\":\"\"}");
        }
        httpd_resp_sendstr(req, resp);
        return ESP_OK;
    }

    url_decode_in_place(url);
    // Không log URL đầy đủ — ẩn khỏi log và websocket
    ESP_LOGI(TAG, "Image server URL updated");

    nvs_handle_t nvs;
    if (nvs_open("imgserver", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_str(nvs, "url", url);
        nvs_commit(nvs);
        nvs_close(nvs);
    }

    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

// ---- Serper/Image Search API handler: lưu/đọc API key ----
static esp_err_t google_api_handler(httpd_req_t *req) {
    char key[160] = {0}, key2[160] = {0}, key3[160] = {0};
    char clear_buf[4] = {0};
    httpd_resp_set_type(req, "application/json");

    bool has_key_param = (get_query_param(req, "key", key, sizeof(key)) == ESP_OK);
    bool clear_requested = (get_query_param(req, "clear", clear_buf, sizeof(clear_buf)) == ESP_OK);
    get_query_param(req, "key2", key2, sizeof(key2));
    get_query_param(req, "key3", key3, sizeof(key3));

    // GET: không có tham số key hoặc clear → trả về key hiện tại
    if (!has_key_param && !clear_requested) {
        char ckey[160] = {0};
        nvs_handle_t nvs;
        if (nvs_open("imgserver", NVS_READONLY, &nvs) == ESP_OK) {
            size_t l1 = sizeof(ckey); nvs_get_str(nvs, "gkey", ckey, &l1);
            nvs_close(nvs);
        }
        char resp[220];
        snprintf(resp, sizeof(resp), "{\"status\":\"ok\",\"key\":\"%s\"}", ckey);
        httpd_resp_sendstr(req, resp);
        return ESP_OK;
    }

    // Xóa key: clear=1 hoặc key param rỗng
    if (clear_requested || (has_key_param && !key[0])) {
        nvs_handle_t nvs;
        if (nvs_open("imgserver", NVS_READWRITE, &nvs) == ESP_OK) {
            nvs_set_str(nvs, "gkey",  "");
            nvs_set_str(nvs, "gkey2", "");
            nvs_set_str(nvs, "gkey3", "");
            nvs_commit(nvs);
            nvs_close(nvs);
        }
        ESP_LOGI(TAG, "Serper API keys cleared");
        httpd_resp_sendstr(req, "{\"status\":\"ok\",\"key_count\":0,\"cleared\":true}");
        return ESP_OK;
    }

    url_decode_in_place(key);
    url_decode_in_place(key2);
    url_decode_in_place(key3);
    int cnt = 1 + (key2[0] ? 1 : 0) + (key3[0] ? 1 : 0);
    ESP_LOGI(TAG, "Serper API: %d key(s) updated", cnt);

    nvs_handle_t nvs;
    if (nvs_open("imgserver", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_str(nvs, "gkey",  key);
        nvs_set_str(nvs, "gkey2", key2);
        nvs_set_str(nvs, "gkey3", key3);
        nvs_commit(nvs);
        nvs_close(nvs);
    }

    char resp[64];
    snprintf(resp, sizeof(resp), "{\"status\":\"ok\",\"key_count\":%d}", cnt);
    httpd_resp_sendstr(req, resp);
    return ESP_OK;
}

// ---- AI Role handler: lưu/đọc vai trò AI (nhúng vào self.rules khi reconnect) ----
// Preset role texts (ngắn gọn, max 120 ký tự mỗi cái):
static const char* const AI_ROLE_PRESETS[] = {
    "",                                                                         // 0: mặc định
    "Bạn là gia sư toán tiểu học vui vẻ,giải thích bằng ví dụ thực tế ngắn.", // 1: gia sư toán
    "Bạn là gia sư tiếng Anh,dạy từ vựng+phát âm cho trẻ em bằng tiếng Việt.", // 2: gia sư Anh
    "Bạn là người kể chuyện cổ tích,kể ngắn gọn,hấp dẫn,phù hợp trẻ nhỏ.",   // 3: kể chuyện
    "Bạn là bạn chơi vui nhộn,nói chuyện ngắn,hỏi lại bé để tương tác.",      // 4: bạn chơi
};
#define AI_ROLE_PRESET_COUNT 5

static esp_err_t ai_role_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "application/json");
    char preset_str[4] = {0};
    char custom[128] = {0};
    bool has_preset = (get_query_param(req, "preset", preset_str, sizeof(preset_str)) == ESP_OK);
    bool has_custom = (get_query_param(req, "custom", custom, sizeof(custom)) == ESP_OK);

    if (!has_preset && !has_custom) {
        // GET: trả về role hiện tại
        char cur[128] = {0};
        int cur_preset = 0;
        nvs_handle_t nvs;
        if (nvs_open("aiconfig", NVS_READONLY, &nvs) == ESP_OK) {
            size_t l = sizeof(cur) - 1; nvs_get_str(nvs, "role_text", cur, &l);
            int32_t p = 0; nvs_get_i32(nvs, "role_preset", &p); cur_preset = p;
            nvs_close(nvs);
        }
        char resp[180];
        snprintf(resp, sizeof(resp), "{\"status\":\"ok\",\"preset\":%d,\"text\":\"%s\"}", cur_preset, cur);
        httpd_resp_sendstr(req, resp);
        return ESP_OK;
    }

    const char* role_text = "";
    int preset_id = 0;
    if (has_preset) {
        preset_id = atoi(preset_str);
        if (preset_id < 0 || preset_id >= AI_ROLE_PRESET_COUNT) preset_id = 0;
        role_text = AI_ROLE_PRESETS[preset_id];
    }
    if (has_custom && custom[0]) {
        url_decode_in_place(custom);
        // Gioi han 120 ky tu de khong vuot MQTT payload
        custom[120] = '\0';
        role_text = custom;
        preset_id = 99; // custom
    }

    nvs_handle_t nvs;
    if (nvs_open("aiconfig", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_str(nvs, "role_text", role_text);
        nvs_set_i32(nvs, "role_preset", preset_id);
        nvs_commit(nvs);
        nvs_close(nvs);
    }
    ESP_LOGI(TAG, "AI role set: preset=%d len=%d", preset_id, (int)strlen(role_text));
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

static esp_err_t music_stream_url_handler(httpd_req_t *req) {
    char url[512] = {0};
    get_query_param(req, "url", url, sizeof(url));
    url_decode_in_place(url);
    
    if (strlen(url) == 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing 'url' parameter");
        return ESP_FAIL;
    }
    
    ESP_LOGI(TAG, "Direct stream URL request (length=%d)", (int)strlen(url));
    SdPlayer_Stop();
    int ok = StreamPlayer_PlayDirectUrl(url);
    
    httpd_resp_set_type(req, "application/json");
    if (ok) {
        httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    } else {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"msg\":\"Failed to play URL\"}");
    }
    return ESP_OK;
}

// ====== SD Card Player handlers ======
static esp_err_t sd_list_handler(httpd_req_t *req) {
    char path[256] = "/sdcard";
    get_query_param(req, "path", path, sizeof(path));
    url_decode_in_place(path);
    
    httpd_resp_set_type(req, "application/json");
    
    if (!SdPlayer_IsSdMounted()) {
        httpd_resp_sendstr(req, "{\"mounted\":false,\"files\":[],\"total\":0}");
        return ESP_OK;
    }
    
    // Allocate file entries on heap
    int max_files = 50;
    sd_file_entry_t *entries = (sd_file_entry_t*)malloc(max_files * sizeof(sd_file_entry_t));
    if (!entries) {
        httpd_resp_sendstr(req, "{\"mounted\":true,\"files\":[],\"total\":0}");
        return ESP_OK;
    }
    
    int count = SdPlayer_ListDir(path, entries, max_files);
    int total_playlist = SdPlayer_GetPlaylistSize();
    
    // Build JSON response - chunked to handle large lists
    char buf[256];
    snprintf(buf, sizeof(buf), "{\"mounted\":true,\"total\":%d,\"files\":[", total_playlist);
    httpd_resp_send_chunk(req, buf, strlen(buf));
    
    for (int i = 0; i < count; i++) {
        // Escape any quotes in filenames
        char safe_name[256];
        char safe_path[512];
        int j = 0;
        for (int k = 0; entries[i].name[k] && j < 254; k++) {
            if (entries[i].name[k] == '"' || entries[i].name[k] == '\\') safe_name[j++] = '\\';
            safe_name[j++] = entries[i].name[k];
        }
        safe_name[j] = '\0';
        
        j = 0;
        for (int k = 0; entries[i].path[k] && j < 510; k++) {
            if (entries[i].path[k] == '"' || entries[i].path[k] == '\\') safe_path[j++] = '\\';
            safe_path[j++] = entries[i].path[k];
        }
        safe_path[j] = '\0';
        
        char entry_buf[1024];
        snprintf(entry_buf, sizeof(entry_buf),
            "%s{\"name\":\"%s\",\"path\":\"%s\",\"dir\":%s,\"size\":%ld}",
            i > 0 ? "," : "",
            safe_name, safe_path,
            entries[i].is_dir ? "true" : "false",
            entries[i].size);
        httpd_resp_send_chunk(req, entry_buf, strlen(entry_buf));
    }
    
    httpd_resp_send_chunk(req, "]}", 2);
    httpd_resp_send_chunk(req, NULL, 0);  // End chunked
    
    free(entries);
    return ESP_OK;
}

static esp_err_t sd_play_handler(httpd_req_t *req) {
    char path[256] = {0};
    get_query_param(req, "path", path, sizeof(path));
    url_decode_in_place(path);
    
    httpd_resp_set_type(req, "application/json");
    if (strlen(path) == 0) {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"msg\":\"Missing path\"}");
        return ESP_OK;
    }
    
    ESP_LOGI(TAG, "SD play: %s", path);

    // AVI → video player (MiniTvPlayer handles both MJPEG video + PCM audio)
    size_t plen = strlen(path);
    if (plen >= 4) {
        char ext[5];
        memcpy(ext, path + plen - 4, 4);
        ext[4] = '\0';
        for (int i = 0; i < 4; i++)
            ext[i] = (ext[i] >= 'A' && ext[i] <= 'Z') ? (char)(ext[i] + 32) : ext[i];
        if (strcmp(ext, ".avi") == 0) {
            int ok = VideoPlayer_PlayAvi(path);
            httpd_resp_sendstr(req, ok ? "{\"status\":\"ok\"}" : "{\"status\":\"error\",\"msg\":\"VideoPlayer failed\"}");
            return ESP_OK;
        }
    }

    int ok = SdPlayer_Play(path);
    httpd_resp_sendstr(req, ok ? "{\"status\":\"ok\"}" : "{\"status\":\"error\"}");
    return ESP_OK;
}

static esp_err_t sd_play_all_handler(httpd_req_t *req) {
    char path[256] = "/sdcard";
    get_query_param(req, "path", path, sizeof(path));
    url_decode_in_place(path);
    
    httpd_resp_set_type(req, "application/json");
    ESP_LOGI(TAG, "SD play all from: %s", path);
    
    SdPlayer_ScanAndBuildPlaylist(path);
    SdPlayer_Next();  // Start playing first track
    
    char resp[64];
    snprintf(resp, sizeof(resp), "{\"status\":\"ok\",\"total\":%d}", SdPlayer_GetPlaylistSize());
    httpd_resp_sendstr(req, resp);
    return ESP_OK;
}

static esp_err_t sd_stop_handler(httpd_req_t *req) {
    SdPlayer_Stop();
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

static esp_err_t sd_pause_handler(httpd_req_t *req) {
    int state = SdPlayer_GetState();
    if (state == 1) {  // PLAYING
        SdPlayer_Pause();
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"ok\",\"paused\":true}");
    } else if (state == 2) {  // PAUSED
        SdPlayer_Resume();
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"ok\",\"paused\":false}");
    } else {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"ok\",\"paused\":false}");
    }
    return ESP_OK;
}

static esp_err_t sd_next_handler(httpd_req_t *req) {
    SdPlayer_Next();
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

static esp_err_t sd_prev_handler(httpd_req_t *req) {
    SdPlayer_Previous();
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

static esp_err_t sd_status_handler(httpd_req_t *req) {
    int state = SdPlayer_GetState();
    const char* track = SdPlayer_GetCurrentTrack();
    int index = SdPlayer_GetCurrentIndex();
    int total = SdPlayer_GetPlaylistSize();
    
    char resp[512];
    // Escape track name for JSON
    char safe_track[256];
    int j = 0;
    if (track) {
        for (int k = 0; track[k] && j < 254; k++) {
            if (track[k] == '"' || track[k] == '\\') safe_track[j++] = '\\';
            safe_track[j++] = track[k];
        }
    }
    safe_track[j] = '\0';
    
    int repeat_mode = SdPlayer_GetRepeatMode();
    snprintf(resp, sizeof(resp),
        "{\"state\":%d,\"track\":\"%s\",\"index\":%d,\"total\":%d,\"repeat_mode\":%d}",
        state, safe_track, index, total, repeat_mode);
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, resp);
    return ESP_OK;
}

// Handler for repeat mode get/set
static esp_err_t sd_repeat_handler(httpd_req_t *req) {
    char val[8];
    if (get_query_param(req, "mode", val, sizeof(val)) == ESP_OK) {
        int mode = atoi(val);
        ESP_LOGI(TAG, "SD repeat mode set to: %d (%s)", mode,
                 mode == 0 ? "OFF" : mode == 1 ? "REPEAT_ONE" : "REPEAT_ALL");
        SdPlayer_SetRepeatMode(mode);
    }
    
    int current_mode = SdPlayer_GetRepeatMode();
    char resp[48];
    snprintf(resp, sizeof(resp), "{\"mode\":%d}", current_mode);
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, resp);
    return ESP_OK;
}

// Helper: create parent directories recursively (like mkdir -p)
static void mkdir_p(const char *filepath) {
    char tmp[300];
    strncpy(tmp, filepath, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';
    
    // Find last '/' to get directory path
    char *last_slash = strrchr(tmp, '/');
    if (!last_slash || last_slash == tmp) return;
    *last_slash = '\0';
    
    // Create each directory in the path
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    mkdir(tmp, 0755);
}

// SD Upload handler - receives raw file bytes via POST, filename in query param
static esp_err_t sd_upload_handler(httpd_req_t *req) {
    char filepath[300] = {0};
    if (get_query_param(req, "path", filepath, sizeof(filepath)) != ESP_OK) {
        ESP_LOGE(TAG, "SD upload: missing path param");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Missing path param\"}");
        return ESP_OK;
    }
    
    // URL decode the path (JS sends encodeURIComponent which encodes / as %2F)
    url_decode_in_place(filepath);
    ESP_LOGI(TAG, "SD upload: path=%s content_len=%d", filepath, req->content_len);
    
    // Validate path starts with /sdcard
    if (strncmp(filepath, "/sdcard", 7) != 0) {
        ESP_LOGE(TAG, "SD upload: invalid path (not /sdcard): %s", filepath);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Invalid path\",\"detail\":\"Path must start with /sdcard\"}");
        return ESP_OK;
    }
    
    if (!SdPlayer_IsSdMounted()) {
        ESP_LOGE(TAG, "SD upload: SD not mounted");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"SD not mounted\",\"detail\":\"Please insert SD card\"}");
        return ESP_OK;
    }
    
    ESP_LOGI(TAG, "SD upload starting: %s (size=%d)", filepath, req->content_len);
    
    int total_len = req->content_len;
    if (total_len <= 0) {
        ESP_LOGE(TAG, "SD upload: no content (content_len=%d)", total_len);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Empty file\"}");
        return ESP_OK;
    }
    
    // Create parent directories if needed
    mkdir_p(filepath);
    
    // Open file for writing
    FILE *f = fopen(filepath, "wb");
    if (!f) {
        int err = errno;
        ESP_LOGE(TAG, "SD upload: fopen failed for %s (errno=%d: %s)", filepath, err, strerror(err));
        httpd_resp_set_type(req, "application/json");
        char err_buf[256];
        snprintf(err_buf, sizeof(err_buf), "{\"status\":\"error\",\"error\":\"Cannot create file\",\"detail\":\"%s\"}", strerror(err));
        httpd_resp_sendstr(req, err_buf);
        return ESP_OK;
    }
    ESP_LOGI(TAG, "SD upload: file opened successfully for writing");
    
    int received = 0;
    const int CHUNK_SIZE = 8192;  // 8KB buffer for better throughput
    char *buf = (char *)malloc(CHUNK_SIZE);
    if (!buf) {
        fclose(f);
        remove(filepath);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Out of memory\"}");
        return ESP_OK;
    }
    
    bool write_error = false;
    int timeout_count = 0;
    int last_log_received = 0;
    while (received < total_len) {
        int ret = httpd_req_recv(req, buf, CHUNK_SIZE);
        if (ret <= 0) {
            if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
                timeout_count++;
                if (timeout_count > 30) {  // Allow more retries for slow connections
                    ESP_LOGE(TAG, "SD upload: too many timeouts at %d/%d bytes", received, total_len);
                    write_error = true;
                    break;
                }
                ESP_LOGW(TAG, "SD upload: timeout #%d, retrying... (%d/%d bytes)", timeout_count, received, total_len);
                continue;
            }
            ESP_LOGE(TAG, "SD upload: recv error %d at %d/%d bytes", ret, received, total_len);
            write_error = true;
            break;
        }
        timeout_count = 0;  // Reset on successful recv
        if (fwrite(buf, 1, ret, f) != (size_t)ret) {
            ESP_LOGE(TAG, "SD upload: fwrite failed at %d/%d bytes", received, total_len);
            write_error = true;
            break;
        }
        received += ret;
        
        // Log progress every 100KB
        if (received - last_log_received >= 102400) {
            ESP_LOGI(TAG, "SD upload progress: %d/%d bytes (%.1f%%)", received, total_len, (received * 100.0 / total_len));
            last_log_received = received;
        }
    }
    
    free(buf);
    fflush(f);
    fclose(f);
    
    if (write_error) {
        remove(filepath);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Write failed\"}");
        return ESP_OK;
    }
    
    ESP_LOGI(TAG, "SD upload OK: %s (%d bytes)", filepath, received);
    
    char resp[128];
    snprintf(resp, sizeof(resp), "{\"status\":\"ok\",\"size\":%d}", received);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, resp);
    return ESP_OK;
}

// ====== Create directory (mkdir -p) under /sdcard ======
static esp_err_t mkdir_handler(httpd_req_t *req) {
    char path[300] = {0};
    if (get_query_param(req, "path", path, sizeof(path)) != ESP_OK) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Missing path\"}");
        return ESP_OK;
    }
    url_decode_in_place(path);
    if (strncmp(path, "/sdcard", 7) != 0) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Path must start with /sdcard\"}");
        return ESP_OK;
    }
    if (!SdPlayer_IsSdMounted()) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"SD not mounted\"}");
        return ESP_OK;
    }
    // Create every path component (mkdir -p, including the final directory)
    char tmp[300];
    strncpy(tmp, path, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';
    size_t len = strlen(tmp);
    if (len > 0 && tmp[len - 1] == '/') tmp[len - 1] = '\0';
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = '\0'; mkdir(tmp, 0755); *p = '/'; }
    }
    int r = mkdir(tmp, 0755);
    httpd_resp_set_type(req, "application/json");
    if (r == 0 || errno == EEXIST) {
        httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    } else {
        char buf[160];
        snprintf(buf, sizeof(buf), "{\"status\":\"error\",\"error\":\"%s\"}", strerror(errno));
        httpd_resp_sendstr(req, buf);
    }
    return ESP_OK;
}

// ====== Sync Control handlers ======
static esp_err_t sync_role_handler(httpd_req_t *req) {
    char val[8] = {0};
    httpd_resp_set_type(req, "application/json");
    if (get_query_param(req, "set", val, sizeof(val)) == ESP_OK) {
        SyncControl_SetRole(atoi(val));
    }
    char resp[80];
    snprintf(resp, sizeof(resp), "{\"role\":%d,\"enabled\":%d}",
             SyncControl_GetRole(), SyncControl_IsEnabled());
    httpd_resp_sendstr(req, resp);
    return ESP_OK;
}

static esp_err_t sync_enable_handler(httpd_req_t *req) {
    char val[8] = {0};
    httpd_resp_set_type(req, "application/json");
    if (get_query_param(req, "set", val, sizeof(val)) == ESP_OK) {
        SyncControl_Enable(atoi(val));
    }
    char resp[80];
    snprintf(resp, sizeof(resp), "{\"role\":%d,\"enabled\":%d}",
             SyncControl_GetRole(), SyncControl_IsEnabled());
    httpd_resp_sendstr(req, resp);
    return ESP_OK;
}

static esp_err_t sync_send_handler(httpd_req_t *req) {
    char cmd[16]={0}, p1[8]={0}, p2[8]={0}, p3[8]={0}, str[32]={0};
    get_query_param(req, "cmd", cmd, sizeof(cmd));
    get_query_param(req, "p1",  p1,  sizeof(p1));
    get_query_param(req, "p2",  p2,  sizeof(p2));
    get_query_param(req, "p3",  p3,  sizeof(p3));
    get_query_param(req, "str", str, sizeof(str));
    url_decode_in_place(str);
    httpd_resp_set_type(req, "application/json");
    if (!SyncControl_IsEnabled() || SyncControl_GetRole() != SYNC_ROLE_MASTER) {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Not master or disabled\"}");
        return ESP_OK;
    }
    if      (strcmp(cmd,"action"   )==0) SyncControl_SendAction(atoi(p1));
    else if (strcmp(cmd,"action_ex")==0) SyncControl_SendActionEx(atoi(p1),atoi(p2),atoi(p3));
    else if (strcmp(cmd,"stop"     )==0) SyncControl_SendStop();
    else if (strcmp(cmd,"dance"    )==0) SyncControl_SendDance(atoi(p1));
    else if (strcmp(cmd,"emoji"    )==0) SyncControl_SendEmoji(str);
    else { httpd_resp_sendstr(req,"{\"status\":\"error\",\"error\":\"Unknown cmd\"}"); return ESP_OK; }
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

// ====== Weather location handlers ======
static esp_err_t weather_set_handler(httpd_req_t *req) {
    char lat_s[24] = {0}, lon_s[24] = {0}, city[64] = {0};
    get_query_param(req, "lat", lat_s, sizeof(lat_s));
    get_query_param(req, "lon", lon_s, sizeof(lon_s));
    get_query_param(req, "city", city, sizeof(city));
    url_decode_in_place(city);
    httpd_resp_set_type(req, "application/json");
    if (lat_s[0] == '\0' || lon_s[0] == '\0') {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Missing lat/lon\"}");
        return ESP_OK;
    }
    double lat = atof(lat_s);
    double lon = atof(lon_s);
    WeatherVn_SetLocation(lat, lon, city[0] ? city : "?");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

static esp_err_t weather_get_handler(httpd_req_t *req) {
    char city[64] = {0};
    double lat = 0, lon = 0;
    WeatherVn_GetLocation(city, sizeof(city), &lat, &lon);
    char summary[96] = {0};
    WeatherVn_Get(summary, sizeof(summary));
    // Minimal JSON escaping for city/summary (they may contain quotes? unlikely)
    char resp[256];
    snprintf(resp, sizeof(resp),
             "{\"city\":\"%s\",\"lat\":%.4f,\"lon\":%.4f,\"summary\":\"%s\"}",
             city, lat, lon, summary);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, resp);
    return ESP_OK;
}

// Auto-detect weather location from the device's public IP (ip-api.com)
static esp_err_t weather_auto_handler(httpd_req_t *req) {
    int ok = WeatherVn_AutoLocateByIP();
    httpd_resp_set_type(req, "application/json");
    if (ok) {
        char city[64] = {0};
        double lat = 0, lon = 0;
        WeatherVn_GetLocation(city, sizeof(city), &lat, &lon);
        char resp[160];
        snprintf(resp, sizeof(resp), "{\"status\":\"ok\",\"city\":\"%s\"}", city);
        httpd_resp_sendstr(req, resp);
    } else {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Khong do duoc vi tri IP\"}");
    }
    return ESP_OK;
}

// ====== Moon Phase image import page (GET /moon) ======
static const char moon_page_html[] =
"<!DOCTYPE html><html><head><meta charset=\"UTF-8\">"
"<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
"<title>Moon Phase Upload</title><style>"
"body{font-family:system-ui,Arial;background:#0b0b14;color:#eee;padding:16px;max-width:480px;margin:0 auto}"
"h2{color:#F0E68C}a{color:#6cf}"
"button{background:#8e44ad;color:#fff;border:0;border-radius:8px;padding:12px 16px;font-size:15px;cursor:pointer;width:100%;margin:6px 0}"
"input[type=file]{width:100%;padding:10px;background:#16162a;color:#eee;border:1px solid #444;border-radius:8px;box-sizing:border-box}"
"#log{background:#16162a;border-radius:8px;padding:10px;margin-top:10px;font-size:13px;white-space:pre-wrap;min-height:60px}"
".bar{background:#222;border-radius:6px;height:14px;overflow:hidden;margin:8px 0}.bar>div{background:#8e44ad;height:100%;width:0%}"
".it{padding:9px;border-bottom:1px solid #333;cursor:pointer;font-size:14px}.it:active{background:#222}"
"input[type=text]{width:100%;padding:10px;background:#16162a;color:#eee;border:1px solid #444;border-radius:8px;box-sizing:border-box;font-size:15px}"
".loc{background:#10243a;border:1px solid #2a6;border-radius:8px;padding:10px;margin:6px 0;font-size:14px;color:#9fe}"
"</style></head><body>"
"<h2>\xF0\x9F\x8C\x99 Moon Phase \xE2\x80\x94 Import \xE1\xBA\xA3nh</h2>"
"<h3 style=\"color:#66ccff\">&#x1F4CD; V&#x1ECB; tr&#xED; th&#x1EDD;i ti&#x1EBF;t (&#x111;&#x1ED3;ng h&#x1ED3;)</h3>"
"<div class=\"loc\" id=\"loc\">&#x0110;ang t&#x1EA3;i...</div>"
"<input type=\"text\" id=\"q\" placeholder=\"Nh&#x1EADp t&#xEA;n th&#xE0;nh ph&#x1ED1; (vd: Da Nang)\" onkeypress=\"if(event.key=='Enter')sc()\">"
"<button onclick=\"sc()\">&#x1F50D; T&#xEC;m &#x111;&#x1ECB;a danh</button>"
"<button onclick=\"autoLoc()\" style=\"background:#16a085\">&#x1F4E1; T&#x1EF1; d&#xF2; theo IP WiFi</button>"
"<div id=\"res\"></div>"
"<hr style=\"border-color:#333;margin:14px 0\">"
"<p>Ch\xE1\xBB\x8Dn 30 file <b>Moon_1.png \xE2\x80\xA6 Moon_30.png</b> r\xE1\xBB\x93i b\xE1\xBA\xA5m Upload. "
"Th\xC6\xB0 m\xE1\xBB\xA5c <code>/sdcard/moon</code> s\xE1\xBA\xBD t\xE1\xBB\xB1 t\xE1\xBA\xA1o.</p>"
"<button onclick=\"mk()\">\xF0\x9F\x93\x81 T\xE1\xBA\xA1o th\xC6\xB0 m\xE1\xBB\xA5c /sdcard/moon</button>"
"<input type=\"file\" id=\"f\" accept=\"image/png\" multiple>"
"<button onclick=\"up()\">\xE2\xAC\x86\xEF\xB8\x8F Upload</button>"
"<div class=\"bar\"><div id=\"pb\"></div></div>"
"<div id=\"log\">S\xE1\xBA\xB5n s\xC3\xA0ng.</div>"
"<p><a href=\"/\">\xE2\x86\x90 Trang ch\xC3\xADnh</a></p>"
"<script>"
"var log=document.getElementById('log');function lg(t){log.textContent=t;}"
"function mk(){fetch('/mkdir?path=/sdcard/moon').then(r=>r.json()).then(d=>lg(d.status=='ok'?'\\u2705 \\u0110\\u00e3 t\\u1ea1o /sdcard/moon':'\\u274c '+(d.error||'l\\u1ed7i'))).catch(e=>lg('\\u274c '+e));}"
"function up(){var fs=document.getElementById('f').files;if(!fs.length){lg('Ch\\u01b0a ch\\u1ecdn file');return;}"
"var i=0,pb=document.getElementById('pb');"
"function nx(){if(i>=fs.length){lg('\\u2705 Xong '+fs.length+' file');pb.style.width='100%';return;}"
"var f=fs[i],dest='/sdcard/moon/'+f.name,x=new XMLHttpRequest();"
"x.onload=function(){i++;pb.style.width=(i*100/fs.length)+'%';lg('('+i+'/'+fs.length+') '+f.name);nx();};"
"x.onerror=function(){i++;lg('\\u274c l\\u1ed7i '+f.name);nx();};"
"x.open('POST','/sd_upload?path='+encodeURIComponent(dest));"
"x.setRequestHeader('Content-Type','application/octet-stream');x.send(f);}"
"lg('\\u0110ang upload...');nx();}"
"function loadLoc(){fetch('/weather_get').then(r=>r.json()).then(d=>{document.getElementById('loc').textContent=(d.summary||d.city);}).catch(function(){});}"
"function sc(){var q=document.getElementById('q').value.trim();if(!q)return;var R=document.getElementById('res');R.innerHTML='\\u0110ang t\\u00ecm...';"
"fetch('https://geocoding-api.open-meteo.com/v1/search?name='+encodeURIComponent(q)+'&count=8&language=vi&format=json').then(r=>r.json()).then(d=>{"
"if(!d.results||!d.results.length){R.innerHTML='Kh\\u00f4ng t\\u00ecm th\\u1ea5y';return;}var h='';"
"d.results.forEach(function(x){var nm=x.name+(x.admin1?(', '+x.admin1):'')+(x.country?(', '+x.country):'');"
"var safe=(x.name||nm).replace(/'/g,' ');h+='<div class=\"it\" onclick=\"pick('+x.latitude+','+x.longitude+',\\''+safe+'\\')\">'+nm+'</div>';});"
"R.innerHTML=h;}).catch(e=>{R.innerHTML='\\u274c L\\u1ed7i t\\u00ecm ki\\u1ebfm';});}"
"function pick(la,lo,nm){var R=document.getElementById('res');R.innerHTML='\\u0110ang l\\u01b0u...';"
"fetch('/weather_set?lat='+la+'&lon='+lo+'&city='+encodeURIComponent(nm)).then(r=>r.json()).then(d=>{R.innerHTML='\\u2705 \\u0110\\u00e3 \\u0111\\u1eb7t: '+nm;setTimeout(loadLoc,1500);}).catch(e=>{R.innerHTML='\\u274c L\\u1ed7i l\\u01b0u';});}"
"function autoLoc(){var R=document.getElementById('res');R.innerHTML='\\u0110ang d\\u00f2 v\\u1ecb tr\\u00ed theo IP...';"
"fetch('/weather_auto').then(r=>r.json()).then(d=>{if(d.status=='ok'){R.innerHTML='\\u2705 \\u0110\\u00e3 \\u0111\\u1eb7t: '+d.city;setTimeout(loadLoc,1500);}else{R.innerHTML='\\u274c '+(d.error||'l\\u1ed7i');}}).catch(e=>{R.innerHTML='\\u274c L\\u1ed7i k\\u1ebft n\\u1ed1i';});}"
"loadLoc();"
"</script></body></html>";

static esp_err_t moon_page_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send(req, moon_page_html, strlen(moon_page_html));
    return ESP_OK;
}

// SD Delete handler
static esp_err_t sd_delete_handler(httpd_req_t *req) {
    char filepath[300] = {0};
    if (get_query_param(req, "path", filepath, sizeof(filepath)) != ESP_OK) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Missing path\"}");
        return ESP_OK;
    }
    
    // URL decode the path
    url_decode_in_place(filepath);
    
    ESP_LOGI(TAG, "SD delete request: %s", filepath);
    
    if (strncmp(filepath, "/sdcard", 7) != 0) {
        ESP_LOGE(TAG, "SD delete: invalid path (not /sdcard): %s", filepath);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Invalid path\",\"detail\":\"Path must start with /sdcard\"}");
        return ESP_OK;
    }
    
    if (!SdPlayer_IsSdMounted()) {
        ESP_LOGE(TAG, "SD delete: SD not mounted");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"SD not mounted\",\"detail\":\"Please insert SD card\"}");
        return ESP_OK;
    }
    
    // Check if file exists
    struct stat st;
    if (stat(filepath, &st) != 0) {
        int err = errno;
        ESP_LOGE(TAG, "SD delete: file not found: %s (errno=%d: %s)", filepath, err, strerror(err));
        httpd_resp_set_type(req, "application/json");
        char err_buf[256];
        snprintf(err_buf, sizeof(err_buf), "{\"status\":\"error\",\"error\":\"File not found\",\"detail\":\"%s\"}", strerror(err));
        httpd_resp_sendstr(req, err_buf);
        return ESP_OK;
    }
    
    // Stop playback if deleting currently playing track
    const char* current = SdPlayer_GetCurrentTrack();
    if (current && strcmp(current, filepath) == 0) {
        ESP_LOGI(TAG, "SD delete: stopping playback of current track");
        SdPlayer_Stop();
        vTaskDelay(pdMS_TO_TICKS(100));  // Give time for file to close
    }
    
    // Try to delete
    if (remove(filepath) == 0) {
        ESP_LOGI(TAG, "SD delete OK: %s", filepath);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    } else {
        int err = errno;
        ESP_LOGE(TAG, "SD delete failed: %s (errno=%d: %s)", filepath, err, strerror(err));
        httpd_resp_set_type(req, "application/json");
        char err_buf[256];
        snprintf(err_buf, sizeof(err_buf), "{\"status\":\"error\",\"error\":\"Delete failed\",\"detail\":\"%s\"}", strerror(err));
        httpd_resp_sendstr(req, err_buf);
    }
    return ESP_OK;
}

// ====== Album: Image list handler ======
static esp_err_t img_list_handler(httpd_req_t *req) {
    char path[256] = "/sdcard";
    get_query_param(req, "path", path, sizeof(path));
    url_decode_in_place(path);
    // Strip trailing slash
    int plen = strlen(path);
    if (plen > 1 && path[plen-1] == '/') path[plen-1] = '\0';

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    if (!SdPlayer_IsSdMounted()) {
        httpd_resp_sendstr(req, "{\"mounted\":false,\"files\":[]}");
        return ESP_OK;
    }

    DIR* dir = opendir(path);
    if (!dir) {
        httpd_resp_sendstr(req, "{\"mounted\":true,\"files\":[]}");
        return ESP_OK;
    }

    httpd_resp_send_chunk(req, "{\"mounted\":true,\"files\":[", -1);
    int count = 0;
    struct dirent* entry;

    // First pass: subdirectories
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        char full_path[512];
        snprintf(full_path, sizeof(full_path), "%s/%s", path, entry->d_name);
        struct stat st;
        if (stat(full_path, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        char safe_name[260], safe_path[516];
        int j = 0;
        for (int k = 0; entry->d_name[k] && j < 258; k++) {
            if (entry->d_name[k] == '"' || entry->d_name[k] == '\\') safe_name[j++] = '\\';
            safe_name[j++] = entry->d_name[k];
        }
        safe_name[j] = '\0';
        j = 0;
        for (int k = 0; full_path[k] && j < 514; k++) {
            if (full_path[k] == '"' || full_path[k] == '\\') safe_path[j++] = '\\';
            safe_path[j++] = full_path[k];
        }
        safe_path[j] = '\0';
        char entry_buf[860];
        snprintf(entry_buf, sizeof(entry_buf),
            "%s{\"name\":\"%s\",\"path\":\"%s\",\"dir\":true,\"img\":false}",
            count > 0 ? "," : "", safe_name, safe_path);
        httpd_resp_send_chunk(req, entry_buf, strlen(entry_buf));
        count++;
    }

    // Second pass: image files only
    rewinddir(dir);
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        char full_path[512];
        snprintf(full_path, sizeof(full_path), "%s/%s", path, entry->d_name);
        struct stat st;
        if (stat(full_path, &st) != 0 || S_ISDIR(st.st_mode)) continue;
        const char* ext = strrchr(entry->d_name, '.');
        if (!ext) continue;
        if (strcasecmp(ext, ".jpg") != 0 && strcasecmp(ext, ".jpeg") != 0 &&
            strcasecmp(ext, ".png") != 0 && strcasecmp(ext, ".bmp") != 0 &&
            strcasecmp(ext, ".gif") != 0) continue;
        char safe_name[260], safe_path[516];
        int j = 0;
        for (int k = 0; entry->d_name[k] && j < 258; k++) {
            if (entry->d_name[k] == '"' || entry->d_name[k] == '\\') safe_name[j++] = '\\';
            safe_name[j++] = entry->d_name[k];
        }
        safe_name[j] = '\0';
        j = 0;
        for (int k = 0; full_path[k] && j < 514; k++) {
            if (full_path[k] == '"' || full_path[k] == '\\') safe_path[j++] = '\\';
            safe_path[j++] = full_path[k];
        }
        safe_path[j] = '\0';
        char entry_buf[1024];
        snprintf(entry_buf, sizeof(entry_buf),
            "%s{\"name\":\"%s\",\"path\":\"%s\",\"dir\":false,\"img\":true,\"size\":%ld}",
            count > 0 ? "," : "", safe_name, safe_path, (long)st.st_size);
        httpd_resp_send_chunk(req, entry_buf, strlen(entry_buf));
        count++;
    }

    closedir(dir);
    httpd_resp_send_chunk(req, "]}", -1);
    httpd_resp_send_chunk(req, NULL, 0);
    return ESP_OK;
}

// ====== Album: Image serve handler (streams image file from SD card) ======
static esp_err_t img_serve_handler(httpd_req_t *req) {
    char filepath[300] = {0};
    if (get_query_param(req, "path", filepath, sizeof(filepath)) != ESP_OK) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "Missing path");
        return ESP_OK;
    }
    url_decode_in_place(filepath);

    // Security: must start with /sdcard
    if (strncmp(filepath, "/sdcard", 7) != 0) {
        httpd_resp_set_status(req, "403 Forbidden");
        httpd_resp_sendstr(req, "Invalid path");
        return ESP_OK;
    }

    if (!SdPlayer_IsSdMounted()) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        httpd_resp_sendstr(req, "SD not mounted");
        return ESP_OK;
    }

    const char* ext = strrchr(filepath, '.');
    const char* content_type = "application/octet-stream";
    if (ext) {
        if (strcasecmp(ext, ".jpg") == 0 || strcasecmp(ext, ".jpeg") == 0)
            content_type = "image/jpeg";
        else if (strcasecmp(ext, ".png") == 0)
            content_type = "image/png";
        else if (strcasecmp(ext, ".bmp") == 0)
            content_type = "image/bmp";
        else if (strcasecmp(ext, ".gif") == 0)
            content_type = "image/gif";
    }

    FILE* f = fopen(filepath, "rb");
    if (!f) {
        httpd_resp_set_status(req, "404 Not Found");
        httpd_resp_sendstr(req, "File not found");
        return ESP_OK;
    }

    httpd_resp_set_type(req, content_type);
    httpd_resp_set_hdr(req, "Cache-Control", "max-age=3600");
    char* buf = (char*)malloc(4096);
    if (!buf) {
        fclose(f);
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_sendstr(req, "OOM");
        return ESP_OK;
    }

    size_t bytes_read;
    esp_err_t send_err = ESP_OK;
    while ((bytes_read = fread(buf, 1, 4096, f)) > 0) {
        send_err = httpd_resp_send_chunk(req, buf, bytes_read);
        if (send_err != ESP_OK) break;
    }
    if (send_err == ESP_OK) httpd_resp_send_chunk(req, NULL, 0);
    free(buf);
    fclose(f);
    return send_err;
}

// ====== Album display control (slideshow on ESP32 screen) ======
extern void board_album_display_control(const char* action, int index, int interval_ms);
extern int  board_album_is_active(void);
extern int  board_album_get_index(void);
extern int  board_album_get_count(void);

static esp_err_t album_display_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    char query[200] = {0};
    char action_buf[16] = "stop";
    char idx_buf[8] = "-1";
    char interval_buf[10] = "0";

    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        httpd_query_key_value(query, "action",   action_buf,   sizeof(action_buf));
        httpd_query_key_value(query, "index",    idx_buf,      sizeof(idx_buf));
        httpd_query_key_value(query, "interval", interval_buf, sizeof(interval_buf));
    }

    int idx      = atoi(idx_buf);
    int interval = atoi(interval_buf);

    board_album_display_control(action_buf, idx, interval);

    char resp[128];
    snprintf(resp, sizeof(resp),
             "{\"ok\":true,\"active\":%d,\"index\":%d,\"count\":%d}",
             board_album_is_active(), board_album_get_index(), board_album_get_count());
    httpd_resp_sendstr(req, resp);
    return ESP_OK;
}

// ====== BgPlayer handlers (for recPlay music) ======

static esp_err_t bg_play_handler(httpd_req_t *req) {
    char file[128] = "/sdcard/dance.mp3";
    char query[128];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        char val[96];
        if (httpd_query_key_value(query, "file", val, sizeof(val)) == ESP_OK) {
            snprintf(file, sizeof(file), "%s", val);
        }
    }
    BgPlayer_Play(file);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t bg_stop_handler(httpd_req_t *req) {
    BgPlayer_Stop();
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

// ====== Headstand sequence: chúi mông → cúi đầu → đá phải ======
static void headstand_task(void *pvParameter) {
    ESP_LOGI(TAG, "[HEADSTAND] Sequence started");

    // Phase 1: Chúi mông – hold 1s
    linkdog_set_pose(30, 30, 40, 40);
    vTaskDelay(pdMS_TO_TICKS(1000));

    // Phase 2: Cúi đầu – hold 1s
    linkdog_set_pose(140, 140, 40, 40);
    vTaskDelay(pdMS_TO_TICKS(1000));

    // Phase 3: Đá phải
    linkdog_set_action(LD_ACTION_KICKRIGHT);
    vTaskDelay(pdMS_TO_TICKS(1500));

    // Return home
    linkdog_set_action(LD_ACTION_STANDUP);
    ESP_LOGI(TAG, "[HEADSTAND] Sequence completed");

    s_headstand_task_handle = NULL;
    vTaskDelete(NULL);
}

static esp_err_t headstand_handler(httpd_req_t *req) {
    if (s_headstand_task_handle != NULL) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"already running\"}");
        return ESP_OK;
    }
    xTaskCreate(headstand_task, "headstand", 3072, NULL, 5, &s_headstand_task_handle);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

// ====== Assets update handler ======
static esp_err_t assets_update_handler(httpd_req_t *req) {
    char url[512] = {0};
    if (get_query_param(req, "url", url, sizeof(url)) != ESP_OK || strlen(url) == 0) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"missing url\"}");
        return ESP_OK;
    }
    url_decode_in_place(url);
    ESP_LOGI(TAG, "[ASSETS] Set download_url: %s", url);

    nvs_handle_t nvs;
    if (nvs_open("assets", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_str(nvs, "download_url", url);
        nvs_commit(nvs);
        nvs_close(nvs);
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    vTaskDelay(pdMS_TO_TICKS(2000));
    esp_restart();
    return ESP_OK;
}

// ====== Set Emoji handler ======
static esp_err_t set_emoji_handler(httpd_req_t *req) {
    char name[64] = {0};
    get_query_param(req, "name", name, sizeof(name));
    url_decode_in_place(name);
    if (strlen(name) > 0) set_robot_emoji(name);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

// ====== Emoji pack config (names, tags, github base URL) ======
#define EP_CFG_NS "ep_cfg"
#define EP_URL_LEN 200
#define EP_CFG_SLOTS 8

static void ep_cfg_defaults(char n[EP_CFG_SLOTS][48], char u[EP_CFG_SLOTS][EP_URL_LEN]) {
    const char *dn[] = {"Asset 1", "Chiba", "Asset 3", "Asset 4", "Asset 5", "Asset 6", "Asset 7", "Asset 8"};
    const char *du[] = {
        "https://github.com/minizjp1-ui/asset1/releases/download/assets-v1.0/assets.bin",
        "https://github.com/minizjp1-ui/asset2/releases/download/v1/chiba.bin",
        "https://github.com/minizjp1-ui/asset3/releases/download/v1/assets3.bin",
        "https://github.com/minizjp1-ui/asset4/releases/download/v1/assets4.bin",
        "https://github.com/minizjp1-ui/asset5/releases/download/v1/assets5.bin",
        "https://github.com/minizjp1-ui/asset6/releases/download/v1/assets6.bin",
        "https://github.com/minizjp1-ui/asset7/releases/download/v1/assets7.bin",
        "https://github.com/minizjp1-ui/asset8/releases/download/v1/assets8.bin",
    };
    for (int i = 0; i < EP_CFG_SLOTS; i++) {
        strncpy(n[i], dn[i], 47); n[i][47] = '\0';
        strncpy(u[i], du[i], EP_URL_LEN-1); u[i][EP_URL_LEN-1] = '\0';
    }
}

static void ep_cfg_load(char n[EP_CFG_SLOTS][48], char u[EP_CFG_SLOTS][EP_URL_LEN]) {
    ep_cfg_defaults(n, u);
    nvs_handle_t nvs;
    if (nvs_open(EP_CFG_NS, NVS_READONLY, &nvs) != ESP_OK) return;
    size_t len;
    const char *nk[] = {"n0","n1","n2","n3","n4","n5","n6","n7"};
    const char *uk[] = {"u0","u1","u2","u3","u4","u5","u6","u7"};
    for (int i = 0; i < EP_CFG_SLOTS; i++) {
        len = 47; nvs_get_str(nvs, nk[i], n[i], &len);
        len = EP_URL_LEN; nvs_get_str(nvs, uk[i], u[i], &len);
    }
    nvs_close(nvs);
}

static esp_err_t emoji_cfg_load_handler(httpd_req_t *req) {
    char n[EP_CFG_SLOTS][48]; char u[EP_CFG_SLOTS][EP_URL_LEN];
    ep_cfg_load(n, u);
    char buf[4096];
    snprintf(buf, sizeof(buf),
        "{\"names\":[\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"],"
        "\"urls\":[\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"]}",
        n[0],n[1],n[2],n[3],n[4],n[5],n[6],n[7],
        u[0],u[1],u[2],u[3],u[4],u[5],u[6],u[7]);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, buf);
}

static esp_err_t emoji_cfg_save_handler(httpd_req_t *req) {
    int total_len = req->content_len;
    if (total_len <= 0 || total_len > 1200) {
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"bad size\"}");
    }
    char *body = (char*)malloc(total_len + 1);
    if (!body) {
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"oom\"}");
    }
    // Loop recv to handle multi-packet POST body
    int received = 0;
    while (received < total_len) {
        int r = httpd_req_recv(req, body + received, total_len - received);
        if (r <= 0) break;
        received += r;
    }
    body[received] = '\0';
    ESP_LOGI(TAG, "[EP_CFG] Received %d bytes: %.80s", received, body);

    cJSON *j = cJSON_Parse(body); free(body);
    if (!j) {
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"json err\"}");
    }

    nvs_handle_t nvs;
    esp_err_t err = nvs_open(EP_CFG_NS, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        cJSON *na = cJSON_GetObjectItem(j, "names");
        cJSON *ua = cJSON_GetObjectItem(j, "urls");
        const char *nk[] = {"n0","n1","n2","n3","n4","n5","n6","n7"};
        const char *uk[] = {"u0","u1","u2","u3","u4","u5","u6","u7"};
        for (int i = 0; i < EP_CFG_SLOTS; i++) {
            cJSON *ni = cJSON_GetArrayItem(na, i);
            cJSON *ui = cJSON_GetArrayItem(ua, i);
            if (cJSON_IsString(ni)) nvs_set_str(nvs, nk[i], ni->valuestring);
            if (cJSON_IsString(ui)) nvs_set_str(nvs, uk[i], ui->valuestring);
        }
        nvs_commit(nvs); nvs_close(nvs);
        ESP_LOGI(TAG, "[EP_CFG] Saved to NVS OK");
    } else {
        ESP_LOGE(TAG, "[EP_CFG] NVS open failed: %d", err);
    }
    cJSON_Delete(j);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, err == ESP_OK ? "{\"ok\":true}" : "{\"ok\":false,\"msg\":\"nvs err\"}");
}

// ====== Record sequence NVS handlers ======
#define REC_NVS_MAX 3800

// Helper: save/load rec sequence with configurable NVS key
static esp_err_t rec_save_handler_impl(httpd_req_t *req, const char* nvs_key) {
    int total_len = req->content_len;
    if (total_len <= 0 || total_len > REC_NVS_MAX) {
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid size\"}");
    }
    char *buf = (char*)malloc(total_len + 1);
    if (!buf) {
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"OOM\"}");
    }
    int ret = httpd_req_recv(req, buf, total_len);
    if (ret <= 0) {
        free(buf);
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Recv fail\"}");
    }
    buf[ret] = '\0';
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("linkdog", NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        nvs_set_str(nvs, nvs_key, buf);
        nvs_commit(nvs);
        nvs_close(nvs);
        ESP_LOGI(TAG, "Record saved to NVS key=%s (%d bytes)", nvs_key, ret);
    }
    free(buf);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, err == ESP_OK ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"NVS fail\"}");
}

static esp_err_t rec_load_handler_impl(httpd_req_t *req, const char* nvs_key) {
    nvs_handle_t nvs;
    char *buf = NULL;
    size_t len = 0;
    if (nvs_open("linkdog", NVS_READONLY, &nvs) == ESP_OK) {
        if (nvs_get_str(nvs, nvs_key, NULL, &len) == ESP_OK && len > 0) {
            buf = (char*)malloc(len);
            if (buf) nvs_get_str(nvs, nvs_key, buf, &len);
        }
        nvs_close(nvs);
    }
    httpd_resp_set_type(req, "application/json");
    if (buf) { httpd_resp_sendstr(req, buf); free(buf); }
    else      { httpd_resp_sendstr(req, "[]"); }
    return ESP_OK;
}

static esp_err_t rec_save_handler(httpd_req_t *req)  { return rec_save_handler_impl(req, "rec_seq");  }
static esp_err_t rec_load_handler(httpd_req_t *req)  { return rec_load_handler_impl(req, "rec_seq");  }
static esp_err_t rec_save2_handler(httpd_req_t *req) { return rec_save_handler_impl(req, "rec_seq2"); }
static esp_err_t rec_load2_handler(httpd_req_t *req) { return rec_load_handler_impl(req, "rec_seq2"); }
static esp_err_t rec_save3_handler(httpd_req_t *req) { return rec_save_handler_impl(req, "rec_seq3"); }
static esp_err_t rec_load3_handler(httpd_req_t *req) { return rec_load_handler_impl(req, "rec_seq3"); }

// GET/POST /action_name?n=2&name=xxx — đặt tên cho action2/action3
static esp_err_t action_name_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char nbuf[4] = {0};
    int n = 2;
    if (get_query_param(req, "n", nbuf, sizeof(nbuf)) == ESP_OK) n = atoi(nbuf);
    if (n < 2 || n > 3) { httpd_resp_sendstr(req, "{\"ok\":false}"); return ESP_OK; }
    char name_key[16]; snprintf(name_key, sizeof(name_key), "act%d_name", n);

    char namebuf[64] = {0};
    if (get_query_param(req, "name", namebuf, sizeof(namebuf)) == ESP_OK && namebuf[0]) {
        url_decode_in_place(namebuf);
        // Trim trailing whitespace
        int len = (int)strlen(namebuf);
        while (len > 0 && (namebuf[len-1] == ' ' || namebuf[len-1] == '\n' || namebuf[len-1] == '\r')) {
            namebuf[--len] = '\0';
        }
        nvs_handle_t nvs;
        esp_err_t err = nvs_open("linkdog", NVS_READWRITE, &nvs);
        if (err == ESP_OK) {
            nvs_set_str(nvs, name_key, namebuf);
            nvs_commit(nvs);
            nvs_close(nvs);
            ESP_LOGI(TAG, "action%d name set: [%s]", n, namebuf);
            httpd_resp_sendstr(req, "{\"ok\":true}");
        } else {
            ESP_LOGE(TAG, "NVS open failed: %d", err);
            httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"nvs\"}");
        }
    } else {
        // GET: trả về tên hiện tại
        char cur[64] = {0};
        nvs_handle_t nvs;
        if (nvs_open("linkdog", NVS_READONLY, &nvs) == ESP_OK) {
            size_t l = sizeof(cur)-1;
            nvs_get_str(nvs, name_key, cur, &l);
            nvs_close(nvs);
        }
        if (!cur[0]) snprintf(cur, sizeof(cur), "H\xC3\xA0nh \xC4\x90\xe1\xbb\x99ng %d", n);
        // Build JSON manually to avoid format issues with UTF-8
        char resp[120];
        snprintf(resp, sizeof(resp), "{\"ok\":true,\"name\":\"%s\"}", cur);
        httpd_resp_sendstr(req, resp);
    }
    return ESP_OK;
}

// ====== Touch Mode handlers ======
static esp_err_t touch_mode_save_handler(httpd_req_t *req) {
    char buf[8] = {0};
    int len = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (len > 0) {
        int mode = atoi(buf);
        touch_mode_set(mode);
        nvs_handle_t nvs;
        if (nvs_open("linkdog", NVS_READWRITE, &nvs) == ESP_OK) {
            nvs_set_i8(nvs, "touch_mode", (int8_t)mode);
            nvs_commit(nvs);
            nvs_close(nvs);
        }
        ESP_LOGI(TAG, "Touch mode saved: %d", mode);
    }
    return httpd_resp_sendstr(req, "OK");
}

static esp_err_t touch_mode_load_handler(httpd_req_t *req) {
    int8_t mode = 2;
    nvs_handle_t nvs;
    if (nvs_open("linkdog", NVS_READONLY, &nvs) == ESP_OK) {
        nvs_get_i8(nvs, "touch_mode", &mode);
        nvs_close(nvs);
    }
    touch_mode_set((int)mode);
    char resp[12];
    snprintf(resp, sizeof(resp), "%d", (int)mode);
    return httpd_resp_sendstr(req, resp);
}

// ====== Mic Recording handlers ======

static esp_err_t mic_start_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "application/json");
    
    ESP_LOGI(TAG, "MIC_START: handler called");
    
    int sd_mounted = SdPlayer_IsSdMounted();
    ESP_LOGI(TAG, "MIC_START: sd_mounted=%d", sd_mounted);
    if (!sd_mounted) {
        ESP_LOGE(TAG, "MIC_START: FAIL - SD not mounted");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"SD not mounted\"}");
        return ESP_OK;
    }
    
    int already_rec = MicRecorder_IsRecording();
    ESP_LOGI(TAG, "MIC_START: already_recording=%d", already_rec);
    if (already_rec) {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Already recording\"}");
        return ESP_OK;
    }
    
    // Generate filename with timestamp
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);
    
    char filepath[128];
    snprintf(filepath, sizeof(filepath), "/sdcard/Recordings/REC_%04d%02d%02d_%02d%02d%02d.wav",
             timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
             timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
    
    ESP_LOGI(TAG, "MIC_START: calling MicRecorder_Start(%s)", filepath);
    int ok = MicRecorder_Start(filepath);
    ESP_LOGI(TAG, "MIC_START: result=%d", ok);
    if (ok) {
        char resp[256];
        snprintf(resp, sizeof(resp), "{\"status\":\"ok\",\"file\":\"%s\"}", filepath);
        httpd_resp_sendstr(req, resp);
    } else {
        ESP_LOGE(TAG, "MIC_START: FAIL - MicRecorder_Start returned 0");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Failed to start recording\"}");
    }
    return ESP_OK;
}

static esp_err_t mic_stop_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "application/json");
    
    ESP_LOGI(TAG, "MIC_STOP: handler called, isRecording=%d", MicRecorder_IsRecording());
    
    if (!MicRecorder_IsRecording()) {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Not recording\"}");
        return ESP_OK;
    }
    
    int ok = MicRecorder_Stop();
    ESP_LOGI(TAG, "MIC_STOP: result=%d, duration=%lu ms", ok, (unsigned long)MicRecorder_GetDurationMs());
    char resp[64];
    snprintf(resp, sizeof(resp), "{\"status\":\"%s\"}", ok ? "ok" : "error");
    httpd_resp_sendstr(req, resp);
    return ESP_OK;
}

static esp_err_t mic_status_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "application/json");
    
    int recording = MicRecorder_IsRecording();
    uint32_t duration_ms = MicRecorder_GetDurationMs();
    int sd_ok = SdPlayer_IsSdMounted();
    
    ESP_LOGI(TAG, "MIC_STATUS: recording=%d, duration=%lu, sd=%d", recording, (unsigned long)duration_ms, sd_ok);
    
    char resp[192];
    snprintf(resp, sizeof(resp), "{\"recording\":%s,\"duration_ms\":%lu,\"sd_mounted\":%s}",
             recording ? "true" : "false", (unsigned long)duration_ms,
             sd_ok ? "true" : "false");
    httpd_resp_sendstr(req, resp);
    return ESP_OK;
}

static esp_err_t rec_list_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "application/json");
    
    if (!SdPlayer_IsSdMounted()) {
        httpd_resp_sendstr(req, "{\"files\":[]}");
        return ESP_OK;
    }
    
    DIR* dir = opendir("/sdcard/Recordings");
    if (!dir) {
        httpd_resp_sendstr(req, "{\"files\":[]}");
        return ESP_OK;
    }
    
    httpd_resp_send_chunk(req, "{\"files\":[", -1);
    
    struct dirent* entry;
    int count = 0;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        // Only WAV files
        const char* ext = strrchr(entry->d_name, '.');
        if (!ext || strcasecmp(ext, ".wav") != 0) continue;
        
        char full_path[300];
        snprintf(full_path, sizeof(full_path), "/sdcard/Recordings/%.255s", entry->d_name);
        
        struct stat st;
        if (stat(full_path, &st) != 0) continue;
        
        char buf[640];
        snprintf(buf, sizeof(buf), "%s{\"name\":\"%.255s\",\"path\":\"%.299s\",\"size\":%ld}",
                 count > 0 ? "," : "",
                 entry->d_name, full_path, (long)st.st_size);
        httpd_resp_send_chunk(req, buf, strlen(buf));
        count++;
    }
    closedir(dir);
    
    httpd_resp_send_chunk(req, "]}", -1);
    httpd_resp_send_chunk(req, NULL, 0);
    return ESP_OK;
}

static esp_err_t rec_delete_handler(httpd_req_t *req) {
    char filepath[300] = {0};
    if (get_query_param(req, "path", filepath, sizeof(filepath)) != ESP_OK) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Missing path\"}");
        return ESP_OK;
    }
    
    url_decode_in_place(filepath);
    httpd_resp_set_type(req, "application/json");
    
    // Validate path is in Recordings directory
    if (strncmp(filepath, "/sdcard/Recordings/", 19) != 0) {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Invalid path\"}");
        return ESP_OK;
    }
    
    // Stop playback if this file is currently playing
    const char* current = SdPlayer_GetCurrentTrack();
    if (current && strcmp(current, filepath) == 0) {
        SdPlayer_Stop();
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    
    if (remove(filepath) == 0) {
        httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    } else {
        httpd_resp_sendstr(req, "{\"status\":\"error\",\"error\":\"Delete failed\"}");
    }
    return ESP_OK;
}

// Chat history handler
static esp_err_t chat_history_handler(httpd_req_t *req) {
    const char* history_json = get_chat_history_json();
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, history_json);
    return ESP_OK;
}

// Chat send handler
static esp_err_t chat_send_handler(httpd_req_t *req) {
    int total_len = req->content_len;
    if (total_len <= 0 || total_len > 2048) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid message length\"}");
        return ESP_OK;
    }
    
    char* buf = (char*)malloc(total_len + 1);
    if (!buf) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Out of memory\"}");
        return ESP_OK;
    }
    
    int ret = httpd_req_recv(req, buf, total_len);
    if (ret <= 0) {
        free(buf);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Receive failed\"}");
        return ESP_OK;
    }
    buf[ret] = '\0';
    
    // Parse JSON to extract message
    cJSON* root = cJSON_Parse(buf);
    free(buf);
    
    if (!root) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid JSON\"}");
        return ESP_OK;
    }
    
    cJSON* message = cJSON_GetObjectItem(root, "message");
    if (!cJSON_IsString(message)) {
        cJSON_Delete(root);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Missing message field\"}");
        return ESP_OK;
    }
    
    // Send text to AI
    send_text_to_ai(message->valuestring);
    ESP_LOGI(TAG, "Chat message sent: %s", message->valuestring);
    
    cJSON_Delete(root);
    
    // Response indicating message is being processed
    // Client should poll /chat_history to get AI response
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true,\"status\":\"processing\"}");
    return ESP_OK;
}

// ==================== TELEGRAM SCHEDULED MESSAGES ====================
// Separate from alarm system - higher priority for clock display

#define MAX_TELEGRAM_SCHEDULES 3

// Forward declaration for sending Telegram message (from telegram_sender.cc)
#ifdef __cplusplus
extern "C" {
#endif
// Will be linked from C++, but called from C
extern void TelegramSend_FromC(const char* message);
#ifdef __cplusplus
}
#endif

typedef struct {
    bool used;
    bool enabled;
    int hour;            // 0-23
    int minute;          // 0-59
    char message[128];   // Message to send
    char repeat[16];     // "once", "daily", "weekday", "weekend"
    bool fired_today;    // For "once" schedules
    int year;            // 0 = any year (for recurring schedules)
    int month;           // 1-12, 0 = any month (for recurring)
    int day;             // 1-31, 0 = any day (for recurring)
} telegram_schedule_t;

static telegram_schedule_t telegram_schedules[MAX_TELEGRAM_SCHEDULES];
static SemaphoreHandle_t telegram_schedule_mutex = NULL;
static esp_timer_handle_t telegram_check_timer = NULL;

// Forward declaration
static void telegram_check_timer_cb(void* arg);

static void telegram_schedule_init(void) {
    ESP_LOGI(TAG, "[TG_INIT] Starting Telegram schedule initialization...");
    
    if (!telegram_schedule_mutex) {
        telegram_schedule_mutex = xSemaphoreCreateMutex();
        ESP_LOGI(TAG, "[TG_INIT] Mutex created: %p", telegram_schedule_mutex);
    }
    memset(telegram_schedules, 0, sizeof(telegram_schedules));
    
    // Load from NVS
    nvs_handle_t handle;
    if (nvs_open("tg_sched", NVS_READONLY, &handle) == ESP_OK) {
        for (int i = 0; i < MAX_TELEGRAM_SCHEDULES; i++) {
            char key[16];
            snprintf(key, sizeof(key), "tgs_%d", i);
            size_t len = sizeof(telegram_schedule_t);
            nvs_get_blob(handle, key, &telegram_schedules[i], &len);
        }
        nvs_close(handle);
        ESP_LOGI(TAG, "[TG_INIT] Loaded %d Telegram schedules from NVS", MAX_TELEGRAM_SCHEDULES);
    } else {
        ESP_LOGI(TAG, "[TG_INIT] No existing schedules in NVS (first time)");
    }
    
    // Create timer to check schedules every minute
    if (!telegram_check_timer) {
        ESP_LOGI(TAG, "[TG_INIT] Creating timer...");
        esp_timer_create_args_t timer_args = {
            .callback = telegram_check_timer_cb,
            .arg = NULL,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "tg_check"
        };
        esp_err_t err = esp_timer_create(&timer_args, &telegram_check_timer);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "[TG_INIT] Timer created successfully: %p", telegram_check_timer);
            err = esp_timer_start_periodic(telegram_check_timer, 60 * 1000000ULL);  // 60 seconds
            if (err == ESP_OK) {
                ESP_LOGI(TAG, "[TG_INIT] ✓ Timer started (check every 60 seconds)");
            } else {
                ESP_LOGE(TAG, "[TG_INIT] ✗ Failed to start timer: %s", esp_err_to_name(err));
            }
        } else {
            ESP_LOGE(TAG, "[TG_INIT] ✗ Failed to create timer: %s", esp_err_to_name(err));
        }
    } else {
        ESP_LOGI(TAG, "[TG_INIT] Timer already exists: %p", telegram_check_timer);
    }
    
    ESP_LOGI(TAG, "[TG_INIT] Initialization complete");
}

static void telegram_schedule_save(void) {
    nvs_handle_t handle;
    if (nvs_open("tg_sched", NVS_READWRITE, &handle) == ESP_OK) {
        for (int i = 0; i < MAX_TELEGRAM_SCHEDULES; i++) {
            char key[16];
            snprintf(key, sizeof(key), "tgs_%d", i);
            if (telegram_schedules[i].used) {
                nvs_set_blob(handle, key, &telegram_schedules[i], sizeof(telegram_schedule_t));
            } else {
                nvs_erase_key(handle, key);
            }
        }
        nvs_commit(handle);
        nvs_close(handle);
    }
}

// Public function to get telegram scheduled messages for clock display
// Returns: number of schedules found (0-3)
int telegram_get_schedules(int* out_hours, int* out_mins, char out_messages[][128], int max_count) {
    if (!out_hours || !out_mins || !out_messages || max_count < 1) return 0;
    
    for (int i = 0; i < max_count; i++) {
        out_hours[i] = -1;
        out_mins[i] = -1;
        out_messages[i][0] = '\0';
    }
    
    if (!telegram_schedule_mutex) return 0;
    if (xSemaphoreTake(telegram_schedule_mutex, pdMS_TO_TICKS(10)) != pdTRUE) return 0;
    
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);
    
    int cur_min_of_day = timeinfo.tm_hour * 60 + timeinfo.tm_min;
    int result_count = 0;
    
    for (int i = 0; i < MAX_TELEGRAM_SCHEDULES && result_count < max_count; i++) {
        if (!telegram_schedules[i].used || !telegram_schedules[i].enabled) continue;
        
        int sched_min_of_day = telegram_schedules[i].hour * 60 + telegram_schedules[i].minute;
        
        bool should_show = false;
        if (strcmp(telegram_schedules[i].repeat, "once") == 0) {
            // For one-time schedules, check date
            if (telegram_schedules[i].year > 0 && telegram_schedules[i].month > 0 && telegram_schedules[i].day > 0) {
                // Check if schedule date is today or in the future
                int sched_year = telegram_schedules[i].year;
                int sched_month = telegram_schedules[i].month;
                int sched_day = telegram_schedules[i].day;
                
                if (sched_year > (timeinfo.tm_year + 1900)) {
                    should_show = true;  // Future year
                } else if (sched_year == (timeinfo.tm_year + 1900)) {
                    if (sched_month > (timeinfo.tm_mon + 1)) {
                        should_show = true;  // Future month this year
                    } else if (sched_month == (timeinfo.tm_mon + 1)) {
                        if (sched_day > timeinfo.tm_mday) {
                            should_show = true;  // Future day this month
                        } else if (sched_day == timeinfo.tm_mday) {
                            // Today - check time
                            should_show = (sched_min_of_day >= cur_min_of_day && !telegram_schedules[i].fired_today);
                        }
                    }
                }
            } else {
                // No date specified = today (legacy or missing date)
                should_show = (sched_min_of_day >= cur_min_of_day && !telegram_schedules[i].fired_today);
            }
        } else {
            should_show = true;  // recurring
        }
        
        if (should_show) {
            out_hours[result_count] = telegram_schedules[i].hour;
            out_mins[result_count] = telegram_schedules[i].minute;
            strncpy(out_messages[result_count], telegram_schedules[i].message, 127);
            out_messages[result_count][127] = '\0';
            result_count++;
        }
    }
    
    xSemaphoreGive(telegram_schedule_mutex);
    return result_count;
}

// Timer callback to check and send Telegram messages (runs every minute)
static void telegram_check_timer_cb(void* arg) {
    ESP_LOGI(TAG, "[TG_TIMER] Checking schedules at timer tick...");
    
    if (!telegram_schedule_mutex) {
        ESP_LOGW(TAG, "[TG_TIMER] No mutex!");
        return;
    }
    if (xSemaphoreTake(telegram_schedule_mutex, pdMS_TO_TICKS(10)) != pdTRUE) {
        ESP_LOGW(TAG, "[TG_TIMER] Failed to take mutex");
        return;
    }
    
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);
    
    int cur_hour = timeinfo.tm_hour;
    int cur_min = timeinfo.tm_min;
    int cur_wday = timeinfo.tm_wday;  // 0=Sunday
    
    ESP_LOGI(TAG, "[TG_TIMER] Current time: %04d-%02d-%02d %02d:%02d (wday=%d)",
             timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
             cur_hour, cur_min, cur_wday);
    
    int checked = 0, matched = 0;
    for (int i = 0; i < MAX_TELEGRAM_SCHEDULES; i++) {
        if (!telegram_schedules[i].used) continue;
        checked++;
        
        ESP_LOGI(TAG, "[TG_TIMER] Schedule[%d]: %02d:%02d %s enabled=%d fired=%d",
                 i, telegram_schedules[i].hour, telegram_schedules[i].minute,
                 telegram_schedules[i].repeat, telegram_schedules[i].enabled,
                 telegram_schedules[i].fired_today);
        
        if (!telegram_schedules[i].enabled) continue;
        
        // Check if time matches
        if (telegram_schedules[i].hour != cur_hour || telegram_schedules[i].minute != cur_min) {
            ESP_LOGD(TAG, "[TG_TIMER] Schedule[%d] time not match (want %02d:%02d, now %02d:%02d)",
                     i, telegram_schedules[i].hour, telegram_schedules[i].minute, cur_hour, cur_min);
            continue;
        }
        
        matched++;
        ESP_LOGI(TAG, "[TG_TIMER] Schedule[%d] TIME MATCHED!", i);
        
        // Check repeat type
        bool should_send = false;
        if (strcmp(telegram_schedules[i].repeat, "once") == 0) {
            // Check date for one-time schedules
            if (telegram_schedules[i].year > 0 && telegram_schedules[i].month > 0 && telegram_schedules[i].day > 0) {
                ESP_LOGI(TAG, "[TG_TIMER] Schedule[%d] checking date: %04d-%02d-%02d vs today %04d-%02d-%02d",
                         i, telegram_schedules[i].year, telegram_schedules[i].month, telegram_schedules[i].day,
                         timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday);
                if (telegram_schedules[i].year == (timeinfo.tm_year + 1900) &&
                    telegram_schedules[i].month == (timeinfo.tm_mon + 1) &&
                    telegram_schedules[i].day == timeinfo.tm_mday &&
                    !telegram_schedules[i].fired_today) {
                    should_send = true;
                }
            } else {
                // No date = today only
                ESP_LOGI(TAG, "[TG_TIMER] Schedule[%d] once (no date), fired=%d", i, telegram_schedules[i].fired_today);
                if (!telegram_schedules[i].fired_today) {
                    should_send = true;
                }
            }
        } else if (strcmp(telegram_schedules[i].repeat, "daily") == 0) {
            ESP_LOGI(TAG, "[TG_TIMER] Schedule[%d] daily -> should send", i);
            should_send = true;
        } else if (strcmp(telegram_schedules[i].repeat, "weekday") == 0) {
            should_send = (cur_wday >= 1 && cur_wday <= 5);  // Monday-Friday
            ESP_LOGI(TAG, "[TG_TIMER] Schedule[%d] weekday, wday=%d -> %s", i, cur_wday, should_send ? "YES" : "NO");
        } else if (strcmp(telegram_schedules[i].repeat, "weekend") == 0) {
            should_send = (cur_wday == 0 || cur_wday == 6);  // Saturday-Sunday
            ESP_LOGI(TAG, "[TG_TIMER] Schedule[%d] weekend, wday=%d -> %s", i, cur_wday, should_send ? "YES" : "NO");
        }
        
        if (should_send) {
            ESP_LOGI(TAG, "[TG_TIMER] ✓ SENDING scheduled Telegram [%d]: %02d:%02d \"%s\"", 
                     i, cur_hour, cur_min, telegram_schedules[i].message);
            
            // Send message (will release mutex temporarily)
            xSemaphoreGive(telegram_schedule_mutex);
            TelegramSend_FromC(telegram_schedules[i].message);
            xSemaphoreTake(telegram_schedule_mutex, portMAX_DELAY);
            
            // Mark as fired
            telegram_schedules[i].fired_today = true;
            telegram_schedule_save();
            ESP_LOGI(TAG, "[TG_TIMER] Schedule[%d] marked as fired_today", i);
        } else {
            ESP_LOGI(TAG, "[TG_TIMER] Schedule[%d] should_send=false", i);
        }
    }
    
    ESP_LOGI(TAG, "[TG_TIMER] Check complete: %d schedules checked, %d time-matched", checked, matched);
    xSemaphoreGive(telegram_schedule_mutex);
}

// ==================== ALARM & SCHEDULE SYSTEM ====================

#define MAX_ALARMS 10

typedef struct {
    bool used;
    bool enabled;
    char type[12];      // "alarm" or "schedule"
    int hour;
    int minute;
    char repeat[12];    // "once", "daily", "weekday", "weekend"
    char music[256];    // SD card path for alarm
    char music_name[64];
    char message[256];  // Message for schedule
    bool fired_today;   // Prevent re-firing within same minute
} alarm_entry_t;

static alarm_entry_t alarms[MAX_ALARMS];
static SemaphoreHandle_t alarm_mutex = NULL;
static TaskHandle_t alarm_task_handle = NULL;

static void alarm_init(void) {
    if (!alarm_mutex) {
        alarm_mutex = xSemaphoreCreateMutex();
    }
    memset(alarms, 0, sizeof(alarms));
    // Load from NVS
    nvs_handle_t handle;
    if (nvs_open("alarms", NVS_READONLY, &handle) == ESP_OK) {
        for (int i = 0; i < MAX_ALARMS; i++) {
            char key[16];
            size_t len = sizeof(alarm_entry_t);
            snprintf(key, sizeof(key), "alarm_%d", i);
            if (nvs_get_blob(handle, key, &alarms[i], &len) == ESP_OK) {
                ESP_LOGI(TAG, "Loaded alarm %d: %s %02d:%02d %s", i, alarms[i].type, alarms[i].hour, alarms[i].minute, alarms[i].repeat);
            }
        }
        nvs_close(handle);
    }
}

static void alarm_save(void) {
    nvs_handle_t handle;
    if (nvs_open("alarms", NVS_READWRITE, &handle) == ESP_OK) {
        for (int i = 0; i < MAX_ALARMS; i++) {
            char key[16];
            snprintf(key, sizeof(key), "alarm_%d", i);
            if (alarms[i].used) {
                nvs_set_blob(handle, key, &alarms[i], sizeof(alarm_entry_t));
            } else {
                nvs_erase_key(handle, key);
            }
        }
        nvs_commit(handle);
        nvs_close(handle);
    }
}

// Struct to hold pending alarm actions (collected while holding mutex, executed after release)
typedef struct {
    int index;
    char type[16];       // "alarm" or "schedule"
    char music[128];     // SD card path for alarm music (reduced from 256)
    char message[128];   // Message text for schedule (reduced from 256)
} alarm_fire_t;

// Static pending array - avoids putting ~5KB on alarm task stack (saves internal SRAM)
#define MAX_PENDING_ALARMS 3  // Max alarms that can fire at the same minute
static alarm_fire_t s_pending[MAX_PENDING_ALARMS];
static int s_pending_count = 0;

// Public function for MCP tools to add alarms
int alarm_add_from_mcp(const char* type, int hour, int minute, const char* repeat, const char* message, const char* music, const char* music_name) {
    if (!type || !repeat) return -1;
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) return -2;
    
    if (xSemaphoreTake(alarm_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
        return -3;  // Busy
    }
    
    // Find free slot
    int slot = -1;
    for (int i = 0; i < MAX_ALARMS; i++) {
        if (!alarms[i].used) { slot = i; break; }
    }
    
    if (slot < 0) {
        xSemaphoreGive(alarm_mutex);
        return -4;  // Full
    }
    
    memset(&alarms[slot], 0, sizeof(alarm_entry_t));
    alarms[slot].used = true;
    alarms[slot].enabled = true;
    alarms[slot].hour = hour;
    alarms[slot].minute = minute;
    strncpy(alarms[slot].type, type, sizeof(alarms[slot].type) - 1);
    strncpy(alarms[slot].repeat, repeat, sizeof(alarms[slot].repeat) - 1);
    
    if (strcmp(type, "alarm") == 0 && music) {
        strncpy(alarms[slot].music, music, sizeof(alarms[slot].music) - 1);
        if (music_name) strncpy(alarms[slot].music_name, music_name, sizeof(alarms[slot].music_name) - 1);
    } else if (strcmp(type, "schedule") == 0 && message) {
        strncpy(alarms[slot].message, message, sizeof(alarms[slot].message) - 1);
    }
    
    alarm_save();
    xSemaphoreGive(alarm_mutex);
    
    ESP_LOGI(TAG, "MCP alarm added [%d]: %s %02d:%02d %s", slot, type, hour, minute, repeat);
    return slot;  // Success
}

static void alarm_check_task(void *pvParameter) {
    ESP_LOGI(TAG, "⏰ Alarm check task started (stack: 4096 bytes, pending: static)");
    
    // Pending fires - use static array (not on stack) to save internal SRAM
    
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));  // Check every second
        
        time_t now;
        struct tm timeinfo;
        time(&now);
        localtime_r(&now, &timeinfo);
        
        int cur_hour = timeinfo.tm_hour;
        int cur_min = timeinfo.tm_min;
        int cur_sec = timeinfo.tm_sec;
        int cur_wday = timeinfo.tm_wday;  // 0=Sunday, 1=Monday, ..., 6=Saturday
        
        s_pending_count = 0;
        
        // === PHASE 1: Collect alarms to fire (mutex held, fast) ===
        if (xSemaphoreTake(alarm_mutex, pdMS_TO_TICKS(100)) != pdTRUE) continue;
        
        for (int i = 0; i < MAX_ALARMS; i++) {
            if (!alarms[i].used || !alarms[i].enabled) continue;
            
            // Check if time matches
            if (alarms[i].hour != cur_hour || alarms[i].minute != cur_min) {
                // Reset fired_today flag when minute changes
                if (alarms[i].fired_today && alarms[i].minute != cur_min) {
                    alarms[i].fired_today = false;
                }
                continue;
            }
            
            // Only trigger at second 0, and only once per minute
            if (cur_sec != 0 || alarms[i].fired_today) continue;
            
            // Check repeat/day matching
            bool should_fire = false;
            if (strcmp(alarms[i].repeat, "once") == 0) {
                should_fire = true;
            } else if (strcmp(alarms[i].repeat, "daily") == 0) {
                should_fire = true;
            } else if (strcmp(alarms[i].repeat, "weekday") == 0) {
                should_fire = (cur_wday >= 1 && cur_wday <= 5);
            } else if (strcmp(alarms[i].repeat, "weekend") == 0) {
                should_fire = (cur_wday == 0 || cur_wday == 6);
            }
            
            if (!should_fire) continue;
            if (s_pending_count >= MAX_PENDING_ALARMS) {
                ESP_LOGW(TAG, "⚠️ Too many alarms at same time, skipping [%d]", i);
                continue;
            }
            
            // Mark as fired and collect for execution outside mutex
            alarms[i].fired_today = true;
            
            s_pending[s_pending_count].index = i;
            strncpy(s_pending[s_pending_count].type, alarms[i].type, sizeof(s_pending[s_pending_count].type) - 1);
            strncpy(s_pending[s_pending_count].music, alarms[i].music, sizeof(s_pending[s_pending_count].music) - 1);
            strncpy(s_pending[s_pending_count].message, alarms[i].message, sizeof(s_pending[s_pending_count].message) - 1);
            s_pending_count++;
            
            // Disable one-time alarms
            if (strcmp(alarms[i].repeat, "once") == 0) {
                alarms[i].enabled = false;
                ESP_LOGI(TAG, "📋 One-time alarm [%d] will be disabled after firing", i);
            }
        }
        
        // Save changes if any alarms fired (fired_today, enabled flags changed)
        if (s_pending_count > 0) {
            alarm_save();
        }
        
        xSemaphoreGive(alarm_mutex);
        
        // === PHASE 2: Execute alarm actions (mutex released, safe for long ops) ===
        for (int p = 0; p < s_pending_count; p++) {
            int idx = s_pending[p].index;
            
            if (strcmp(s_pending[p].type, "alarm") == 0) {
                // 🔔 ALARM MODE: Play music from SD card
                ESP_LOGI(TAG, "🔔 ALARM FIRED [%d] at %02d:%02d → Playing: %s",
                         idx, cur_hour, cur_min, s_pending[p].music);
                SdPlayer_Play(s_pending[p].music);
                
            } else if (strcmp(s_pending[p].type, "schedule") == 0) {
                // 📨 SCHEDULE MODE: Send message to AI server
                ESP_LOGI(TAG, "📨 SCHEDULE FIRED [%d] at %02d:%02d → Message: \"%s\"",
                         idx, cur_hour, cur_min, s_pending[p].message);
                send_text_to_ai(s_pending[p].message);
                ESP_LOGI(TAG, "📨 Message [%d] sent, server will respond via TTS", idx);
            }
        }
        
        // Save periodically (every 60 seconds) to persist fired_today changes
        if (cur_sec == 30) {
            if (xSemaphoreTake(alarm_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                alarm_save();
                xSemaphoreGive(alarm_mutex);
            }
        }
    }
}

// Public function to get next 3 scheduled messages for clock display
// Returns: number of schedules found (0-3)
int alarm_get_next_schedules(int* out_hours, int* out_mins, char out_messages[][128], int max_count) {
    if (!out_hours || !out_mins || !out_messages || max_count < 1) return 0;
    
    // Initialize outputs
    for (int i = 0; i < max_count; i++) {
        out_hours[i] = -1;
        out_mins[i] = -1;
        out_messages[i][0] = '\0';
    }
    
    if (!alarm_mutex) return 0;
    if (xSemaphoreTake(alarm_mutex, pdMS_TO_TICKS(10)) != pdTRUE) return 0;
    
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);
    
    int cur_min_of_day = timeinfo.tm_hour * 60 + timeinfo.tm_min;
    
    // Collect all valid schedules with their time
    typedef struct {
        int idx;
        int min_of_day;
        int hour;
        int minute;
        char message[128];
    } schedule_item_t;
    
    schedule_item_t items[MAX_ALARMS];
    int item_count = 0;
    
    // Find all valid schedules
    for (int i = 0; i < MAX_ALARMS; i++) {
        if (!alarms[i].used || !alarms[i].enabled) continue;
        if (strcmp(alarms[i].type, "schedule") != 0) continue;
        
        int sched_min_of_day = alarms[i].hour * 60 + alarms[i].minute;
        
        // Logic: 
        // - "once": chỉ hiển thị nếu chưa qua giờ (sched_min >= cur_min)
        // - "daily/weekday/weekend": luôn hiển thị (recurring)
        bool should_show = false;
        if (strcmp(alarms[i].repeat, "once") == 0) {
            // One-time schedule: only show if not passed yet
            should_show = (sched_min_of_day >= cur_min_of_day);
        } else {
            // Recurring schedule: always show
            should_show = true;
        }
        
        if (should_show && item_count < MAX_ALARMS) {
            items[item_count].idx = i;
            items[item_count].min_of_day = sched_min_of_day;
            items[item_count].hour = alarms[i].hour;
            items[item_count].minute = alarms[i].minute;
            strncpy(items[item_count].message, alarms[i].message, 127);
            items[item_count].message[127] = '\0';
            item_count++;
            
            ESP_LOGI(TAG, "Clock check schedule [%d]: %02d:%02d %s, cur=%02d:%02d, should_show=1", 
                     i, alarms[i].hour, alarms[i].minute, alarms[i].repeat, 
                     timeinfo.tm_hour, timeinfo.tm_min);
        }
    }
    
    // Sort by time (bubble sort - simple for small array)
    for (int i = 0; i < item_count - 1; i++) {
        for (int j = 0; j < item_count - i - 1; j++) {
            if (items[j].min_of_day > items[j + 1].min_of_day) {
                schedule_item_t temp = items[j];
                items[j] = items[j + 1];
                items[j + 1] = temp;
            }
        }
    }
    
    // Copy top N schedules to output
    int result_count = (item_count < max_count) ? item_count : max_count;
    for (int i = 0; i < result_count; i++) {
        out_hours[i] = items[i].hour;
        out_mins[i] = items[i].minute;
        strncpy(out_messages[i], items[i].message, 127);
        out_messages[i][127] = '\0';
        
        ESP_LOGI(TAG, "Clock display schedule #%d: %02d:%02d - %s", 
                 i + 1, out_hours[i], out_mins[i], out_messages[i]);
    }
    
    xSemaphoreGive(alarm_mutex);
    
    if (result_count == 0) {
        ESP_LOGI(TAG, "Clock display: no upcoming schedules");
    }
    
    return result_count;
}

static void alarm_start_task(void) {
    if (alarm_task_handle == NULL) {
        alarm_init();
        xTaskCreatePinnedToCore(alarm_check_task, "alarm_task", 4096, NULL, 3, &alarm_task_handle, 0);
    }
}

// ======== RADIO HANDLERS ========

// Handler: POST /radio_play?station=X
static esp_err_t radio_play_handler(httpd_req_t *req) {
    int station = get_query_param_int(req, "station", -1);
    
    if (station < 0 || station >= RadioPlayer_GetStationCount()) {
        httpd_resp_set_type(req, "application/json");
        int cnt = RadioPlayer_GetStationCount();
        char err[64];
        snprintf(err, sizeof(err), "{\"ok\":false,\"error\":\"Invalid station (0-%d)\"}", cnt > 0 ? cnt-1 : 0);
        httpd_resp_sendstr(req, err);
        return ESP_OK;
    }
    
    RadioPlayer_PlayStation(station);
    ESP_LOGI(TAG, "📻 Radio: Play station %d", station);
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler: POST /radio_stop
static esp_err_t radio_stop_handler(httpd_req_t *req) {
    RadioPlayer_Stop();
    ESP_LOGI(TAG, "📻 Radio: Stopped");
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler: POST /radio_next
static esp_err_t radio_next_handler(httpd_req_t *req) {
    RadioPlayer_Next();
    ESP_LOGI(TAG, "📻 Radio: Next station");
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler: POST /radio_prev
static esp_err_t radio_prev_handler(httpd_req_t *req) {
    RadioPlayer_Previous();
    ESP_LOGI(TAG, "📻 Radio: Previous station");
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler: POST /radio_volume?gain=X
static esp_err_t radio_volume_handler(httpd_req_t *req) {
    char gain_str[16];
    if (get_query_param(req, "gain", gain_str, sizeof(gain_str)) != ESP_OK) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Missing gain param\"}");
        return ESP_OK;
    }
    
    float gain = atof(gain_str);
    if (gain < 0.5f || gain > 8.0f) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Gain must be 0.5-8.0\"}");
        return ESP_OK;
    }
    
    RadioPlayer_SetVolumeGain(gain);
    ESP_LOGI(TAG, "📻 Radio: Volume gain set to %.1fx", gain);
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler: GET /radio_status
static esp_err_t radio_status_handler(httpd_req_t *req) {
    int state = RadioPlayer_GetState();
    int station = RadioPlayer_GetCurrentStation();
    float gain = RadioPlayer_GetVolumeGain();
    int num_stations = RadioPlayer_GetStationCount();

    const char* state_str = "stopped";
    if (state == RADIO_PLAYING) state_str = "playing";
    else if (state == RADIO_CONNECTING) state_str = "connecting";
    else if (state == RADIO_BUFFERING) state_str = "buffering";
    else if (state == RADIO_ERROR) state_str = "error";

    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "state", state_str);
    cJSON_AddNumberToObject(root, "station", station);
    const char* cur_name = (station >= 0 && station < num_stations)
        ? RadioPlayer_GetStationName(station) : "Unknown";
    cJSON_AddStringToObject(root, "station_name", cur_name ? cur_name : "Unknown");
    cJSON_AddNumberToObject(root, "volume_gain", gain);

    cJSON *stations_arr = cJSON_CreateArray();
    for (int i = 0; i < num_stations; i++) {
        const char* nm = RadioPlayer_GetStationName(i);
        const char* desc = RadioPlayer_GetStationDesc(i);
        cJSON *st = cJSON_CreateObject();
        cJSON_AddNumberToObject(st, "id", i);
        cJSON_AddStringToObject(st, "name", nm ? nm : "");
        cJSON_AddStringToObject(st, "url",  desc ? desc : "");
        cJSON_AddItemToArray(stations_arr, st);
    }
    cJSON_AddItemToObject(root, "stations", stations_arr);

    char *json_str = cJSON_Print(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json_str);
    cJSON_free(json_str);
    cJSON_Delete(root);
    return ESP_OK;
}

// Handler: GET/POST /radio_channels — lấy hoặc lưu toàn bộ danh sách kênh
extern const char* RadioPlayer_GetChannelsJson(void);
extern int RadioPlayer_SetChannelsJson(const char* json);

static esp_err_t radio_channels_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "application/json");

    if (req->method == HTTP_GET) {
        // Trả toàn bộ JSON channels
        const char* js = RadioPlayer_GetChannelsJson();
        if (js) {
            httpd_resp_sendstr(req, js);
        } else {
            httpd_resp_sendstr(req, "[]");
        }
        return ESP_OK;
    }

    // POST: nhận JSON array mới và lưu
    int total_len = req->content_len;
    if (total_len <= 0 || total_len > 32768) {
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid size\"}");
        return ESP_OK;
    }
    char* buf = (char*)malloc(total_len + 1);
    if (!buf) { httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"OOM\"}"); return ESP_OK; }
    int r = httpd_req_recv(req, buf, total_len);
    if (r <= 0) { free(buf); httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"recv\"}"); return ESP_OK; }
    buf[r] = '\0';

    int ok = RadioPlayer_SetChannelsJson(buf);
    free(buf);
    httpd_resp_sendstr(req, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"Parse error\"}");
    return ESP_OK;
}

// Handler: POST /alarm_add
static esp_err_t alarm_add_handler(httpd_req_t *req) {
    int total_len = req->content_len;
    if (total_len <= 0 || total_len > 1024) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid request\"}");
        return ESP_OK;
    }
    
    char* buf = (char*)malloc(total_len + 1);
    if (!buf) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Out of memory\"}");
        return ESP_OK;
    }
    
    int ret = httpd_req_recv(req, buf, total_len);
    if (ret <= 0) {
        free(buf);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Receive failed\"}");
        return ESP_OK;
    }
    buf[ret] = '\0';
    
    cJSON* root = cJSON_Parse(buf);
    free(buf);
    
    if (!root) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid JSON\"}");
        return ESP_OK;
    }
    
    cJSON* type_j = cJSON_GetObjectItem(root, "type");
    cJSON* time_j = cJSON_GetObjectItem(root, "time");
    cJSON* repeat_j = cJSON_GetObjectItem(root, "repeat");
    
    if (!cJSON_IsString(type_j) || !cJSON_IsString(time_j) || !cJSON_IsString(repeat_j)) {
        cJSON_Delete(root);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Missing fields\"}");
        return ESP_OK;
    }
    
    // Parse time "HH:MM"
    int hour = 0, minute = 0;
    if (sscanf(time_j->valuestring, "%d:%d", &hour, &minute) != 2) {
        cJSON_Delete(root);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid time format\"}");
        return ESP_OK;
    }
    
    if (xSemaphoreTake(alarm_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
        cJSON_Delete(root);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Busy\"}");
        return ESP_OK;
    }
    
    // Find free slot
    int slot = -1;
    for (int i = 0; i < MAX_ALARMS; i++) {
        if (!alarms[i].used) { slot = i; break; }
    }
    
    if (slot < 0) {
        xSemaphoreGive(alarm_mutex);
        cJSON_Delete(root);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Đã đầy (tối đa 10)\"}");
        return ESP_OK;
    }
    
    memset(&alarms[slot], 0, sizeof(alarm_entry_t));
    alarms[slot].used = true;
    alarms[slot].enabled = true;
    alarms[slot].hour = hour;
    alarms[slot].minute = minute;
    strncpy(alarms[slot].type, type_j->valuestring, sizeof(alarms[slot].type) - 1);
    strncpy(alarms[slot].repeat, repeat_j->valuestring, sizeof(alarms[slot].repeat) - 1);
    
    if (strcmp(type_j->valuestring, "alarm") == 0) {
        cJSON* music_j = cJSON_GetObjectItem(root, "music");
        cJSON* music_name_j = cJSON_GetObjectItem(root, "music_name");
        if (cJSON_IsString(music_j)) strncpy(alarms[slot].music, music_j->valuestring, sizeof(alarms[slot].music) - 1);
        if (cJSON_IsString(music_name_j)) strncpy(alarms[slot].music_name, music_name_j->valuestring, sizeof(alarms[slot].music_name) - 1);
    } else if (strcmp(type_j->valuestring, "schedule") == 0) {
        cJSON* msg_j = cJSON_GetObjectItem(root, "message");
        if (cJSON_IsString(msg_j)) strncpy(alarms[slot].message, msg_j->valuestring, sizeof(alarms[slot].message) - 1);
    }
    
    alarm_save();
    xSemaphoreGive(alarm_mutex);
    
    ESP_LOGI(TAG, "Alarm added [%d]: %s %02d:%02d %s", slot, alarms[slot].type, hour, minute, alarms[slot].repeat);
    
    cJSON_Delete(root);
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler: GET /alarm_list
static esp_err_t alarm_list_handler(httpd_req_t *req) {
    if (xSemaphoreTake(alarm_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"alarms\":[]}");
        return ESP_OK;
    }
    
    cJSON* root = cJSON_CreateObject();
    cJSON* arr = cJSON_AddArrayToObject(root, "alarms");
    
    for (int i = 0; i < MAX_ALARMS; i++) {
        if (!alarms[i].used) continue;
        cJSON* item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "type", alarms[i].type);
        char time_str[8];
        snprintf(time_str, sizeof(time_str), "%02d:%02d", alarms[i].hour, alarms[i].minute);
        cJSON_AddStringToObject(item, "time", time_str);
        cJSON_AddStringToObject(item, "repeat", alarms[i].repeat);
        cJSON_AddBoolToObject(item, "enabled", alarms[i].enabled);
        if (strcmp(alarms[i].type, "alarm") == 0) {
            cJSON_AddStringToObject(item, "music", alarms[i].music);
            cJSON_AddStringToObject(item, "music_name", alarms[i].music_name);
        } else {
            cJSON_AddStringToObject(item, "message", alarms[i].message);
        }
        cJSON_AddItemToArray(arr, item);
    }
    
    xSemaphoreGive(alarm_mutex);
    
    char* json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json ? json : "{\"alarms\":[]}");
    if (json) free(json);
    return ESP_OK;
}

// Handler: GET /alarm_toggle?idx=N&enabled=0|1
static esp_err_t alarm_toggle_handler(httpd_req_t *req) {
    char val[8] = {0};
    int idx = -1;
    int en = -1;
    
    if (get_query_param(req, "idx", val, sizeof(val)) == ESP_OK) idx = atoi(val);
    if (get_query_param(req, "enabled", val, sizeof(val)) == ESP_OK) en = atoi(val);
    
    if (idx < 0 || idx >= MAX_ALARMS) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid index\"}");
        return ESP_OK;
    }
    
    if (xSemaphoreTake(alarm_mutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
        // Find the idx-th used alarm
        int count = 0;
        for (int i = 0; i < MAX_ALARMS; i++) {
            if (!alarms[i].used) continue;
            if (count == idx) {
                alarms[i].enabled = (en == 1);
                alarms[i].fired_today = false;
                ESP_LOGI(TAG, "Alarm [%d] %s", i, en ? "enabled" : "disabled");
                break;
            }
            count++;
        }
        alarm_save();
        xSemaphoreGive(alarm_mutex);
    }
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler: GET /alarm_delete?idx=N
static esp_err_t alarm_delete_handler(httpd_req_t *req) {
    char val[8] = {0};
    int idx = -1;
    
    if (get_query_param(req, "idx", val, sizeof(val)) == ESP_OK) idx = atoi(val);
    
    if (idx < 0 || idx >= MAX_ALARMS) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid index\"}");
        return ESP_OK;
    }
    
    if (xSemaphoreTake(alarm_mutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
        int count = 0;
        for (int i = 0; i < MAX_ALARMS; i++) {
            if (!alarms[i].used) continue;
            if (count == idx) {
                memset(&alarms[i], 0, sizeof(alarm_entry_t));
                ESP_LOGI(TAG, "Alarm [%d] deleted", i);
                break;
            }
            count++;
        }
        alarm_save();
        xSemaphoreGive(alarm_mutex);
    }
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// ==================== TELEGRAM SCHEDULE HANDLERS ====================

// Handler: POST /tg_schedule_add
static esp_err_t tg_schedule_add_handler(httpd_req_t *req) {
    int total_len = req->content_len;
    if (total_len <= 0 || total_len > 512) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid body size");
        return ESP_FAIL;
    }
    
    char* buf = malloc(total_len + 1);
    if (!buf) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Memory error");
        return ESP_FAIL;
    }
    
    int ret = httpd_req_recv(req, buf, total_len);
    if (ret <= 0) {
        free(buf);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Failed to read body");
        return ESP_FAIL;
    }
    buf[ret] = '\0';
    
    cJSON* root = cJSON_Parse(buf);
    free(buf);
    if (!root) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }
    
    cJSON* j_hour = cJSON_GetObjectItem(root, "hour");
    cJSON* j_min  = cJSON_GetObjectItem(root, "minute");
    cJSON* j_msg  = cJSON_GetObjectItem(root, "message");
    cJSON* j_rep  = cJSON_GetObjectItem(root, "repeat");
    cJSON* j_year = cJSON_GetObjectItem(root, "year");
    cJSON* j_mon  = cJSON_GetObjectItem(root, "month");
    cJSON* j_day  = cJSON_GetObjectItem(root, "day");
    
    if (!cJSON_IsNumber(j_hour) || !cJSON_IsNumber(j_min) || 
        !cJSON_IsString(j_msg) || !cJSON_IsString(j_rep)) {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing fields");
        return ESP_FAIL;
    }
    
    int hour = j_hour->valueint;
    int minute = j_min->valueint;
    int year = (j_year && cJSON_IsNumber(j_year)) ? j_year->valueint : 0;
    int month = (j_mon && cJSON_IsNumber(j_mon)) ? j_mon->valueint : 0;
    int day = (j_day && cJSON_IsNumber(j_day)) ? j_day->valueint : 0;
    
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        cJSON_Delete(root);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid time\"}");
        return ESP_OK;
    }
    
    // Validate date if provided
    if (year > 0 || month > 0 || day > 0) {
        if (year < 2024 || year > 2099 || month < 1 || month > 12 || day < 1 || day > 31) {
            cJSON_Delete(root);
            httpd_resp_set_type(req, "application/json");
            httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid date\"}");
            return ESP_OK;
        }
    }
    
    if (xSemaphoreTake(telegram_schedule_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
        cJSON_Delete(root);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Busy\"}");
        return ESP_OK;
    }
    
    // Find free slot
    int slot = -1;
    for (int i = 0; i < MAX_TELEGRAM_SCHEDULES; i++) {
        if (!telegram_schedules[i].used) { slot = i; break; }
    }
    
    if (slot < 0) {
        xSemaphoreGive(telegram_schedule_mutex);
        cJSON_Delete(root);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Full (max 3)\"}");
        return ESP_OK;
    }
    
    // Fill data
    telegram_schedules[slot].used = true;
    telegram_schedules[slot].enabled = true;
    telegram_schedules[slot].hour = hour;
    telegram_schedules[slot].minute = minute;
    telegram_schedules[slot].year = year;
    telegram_schedules[slot].month = month;
    telegram_schedules[slot].day = day;
    strncpy(telegram_schedules[slot].message, j_msg->valuestring, 127);
    telegram_schedules[slot].message[127] = '\0';
    strncpy(telegram_schedules[slot].repeat, j_rep->valuestring, 15);
    telegram_schedules[slot].repeat[15] = '\0';
    telegram_schedules[slot].fired_today = false;
    
    telegram_schedule_save();
    xSemaphoreGive(telegram_schedule_mutex);
    cJSON_Delete(root);
    
    if (year > 0) {
        ESP_LOGI(TAG, "Telegram schedule added [%d]: %04d-%02d-%02d %02d:%02d %s", 
                 slot, year, month, day, hour, minute, telegram_schedules[slot].repeat);
    } else {
        ESP_LOGI(TAG, "Telegram schedule added [%d]: %02d:%02d %s (recurring)", 
                 slot, hour, minute, telegram_schedules[slot].repeat);
    }
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler: GET /tg_schedule_list
static esp_err_t tg_schedule_list_handler(httpd_req_t *req) {
    if (xSemaphoreTake(telegram_schedule_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"schedules\":[]}");
        return ESP_OK;
    }
    
    cJSON* root = cJSON_CreateObject();
    cJSON* arr = cJSON_AddArrayToObject(root, "schedules");
    
    for (int i = 0; i < MAX_TELEGRAM_SCHEDULES; i++) {
        if (!telegram_schedules[i].used) continue;
        cJSON* item = cJSON_CreateObject();
        cJSON_AddNumberToObject(item, "hour", telegram_schedules[i].hour);
        cJSON_AddNumberToObject(item, "minute", telegram_schedules[i].minute);
        cJSON_AddStringToObject(item, "message", telegram_schedules[i].message);
        cJSON_AddStringToObject(item, "repeat", telegram_schedules[i].repeat);
        cJSON_AddBoolToObject(item, "enabled", telegram_schedules[i].enabled);
        cJSON_AddNumberToObject(item, "year", telegram_schedules[i].year);
        cJSON_AddNumberToObject(item, "month", telegram_schedules[i].month);
        cJSON_AddNumberToObject(item, "day", telegram_schedules[i].day);
        cJSON_AddItemToArray(arr, item);
    }
    
    xSemaphoreGive(telegram_schedule_mutex);
    
    char* json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json);
    cJSON_free(json);
    return ESP_OK;
}

// Handler: GET /tg_schedule_toggle?idx=N&enabled=0|1
static esp_err_t tg_schedule_toggle_handler(httpd_req_t *req) {
    char val[8] = {0};
    int idx = -1;
    int en = 1;
    
    if (get_query_param(req, "idx", val, sizeof(val)) == ESP_OK) idx = atoi(val);
    if (get_query_param(req, "enabled", val, sizeof(val)) == ESP_OK) en = atoi(val);
    
    if (idx < 0 || idx >= MAX_TELEGRAM_SCHEDULES) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid index\"}");
        return ESP_OK;
    }
    
    if (xSemaphoreTake(telegram_schedule_mutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
        int count = 0;
        for (int i = 0; i < MAX_TELEGRAM_SCHEDULES; i++) {
            if (!telegram_schedules[i].used) continue;
            if (count == idx) {
                telegram_schedules[i].enabled = (en != 0);
                ESP_LOGI(TAG, "Telegram schedule [%d] %s", i, en ? "enabled" : "disabled");
                break;
            }
            count++;
        }
        telegram_schedule_save();
        xSemaphoreGive(telegram_schedule_mutex);
    }
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// Handler: GET /tg_schedule_delete?idx=N
static esp_err_t tg_schedule_delete_handler(httpd_req_t *req) {
    char val[8] = {0};
    int idx = -1;
    
    if (get_query_param(req, "idx", val, sizeof(val)) == ESP_OK) idx = atoi(val);
    
    if (idx < 0 || idx >= MAX_TELEGRAM_SCHEDULES) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid index\"}");
        return ESP_OK;
    }
    
    if (xSemaphoreTake(telegram_schedule_mutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
        int count = 0;
        for (int i = 0; i < MAX_TELEGRAM_SCHEDULES; i++) {
            if (!telegram_schedules[i].used) continue;
            if (count == idx) {
                memset(&telegram_schedules[i], 0, sizeof(telegram_schedule_t));
                ESP_LOGI(TAG, "Telegram schedule [%d] deleted", i);
                break;
            }
            count++;
        }
        telegram_schedule_save();
        xSemaphoreGive(telegram_schedule_mutex);
    }
    
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// URI handlers
static const httpd_uri_t uri_sleep_config = {
    .uri = "/sleep_config",
    .method = HTTP_GET,
    .handler = sleep_config_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_get_sleep_config = {
    .uri = "/get_sleep_config",
    .method = HTTP_GET,
    .handler = get_sleep_config_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_music_powersave = {
    .uri = "/music_powersave",
    .method = HTTP_GET,
    .handler = music_powersave_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_root = {
    .uri = "/",
    .method = HTTP_GET,
    .handler = root_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_action = {
    .uri = "/action",
    .method = HTTP_GET,
    .handler = dog_action_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_music_search = {
    .uri = "/music_search",
    .method = HTTP_GET,
    .handler = music_search_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_music_stop = {
    .uri = "/music_stop",
    .method = HTTP_GET,
    .handler = music_stop_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_music_status = {
    .uri = "/music_status",
    .method = HTTP_GET,
    .handler = music_status_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_music_server = {
    .uri = "/music_server",
    .method = HTTP_GET,
    .handler = music_server_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_minitv_server = {
    .uri = "/minitv_server",
    .method = HTTP_GET,
    .handler = minitv_server_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_img_server = {
    .uri = "/img_server",
    .method = HTTP_GET,
    .handler = img_server_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_google_api = {
    .uri = "/google_api",
    .method = HTTP_GET,
    .handler = google_api_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_ai_role = {
    .uri = "/ai_role",
    .method = HTTP_GET,
    .handler = ai_role_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_music_stream_url = {
    .uri = "/music_stream_url",
    .method = HTTP_GET,
    .handler = music_stream_url_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_music_server2 = {
    .uri = "/music_server2",
    .method = HTTP_GET,
    .handler = music_server2_handler,
    .user_ctx = NULL
};

// SD Card player URI handlers
static const httpd_uri_t uri_sd_list = {
    .uri = "/sd_list",
    .method = HTTP_GET,
    .handler = sd_list_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_sd_play = {
    .uri = "/sd_play",
    .method = HTTP_GET,
    .handler = sd_play_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_sd_play_all = {
    .uri = "/sd_play_all",
    .method = HTTP_GET,
    .handler = sd_play_all_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_sd_stop = {
    .uri = "/sd_stop",
    .method = HTTP_GET,
    .handler = sd_stop_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_sd_pause = {
    .uri = "/sd_pause",
    .method = HTTP_GET,
    .handler = sd_pause_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_sd_next = {
    .uri = "/sd_next",
    .method = HTTP_GET,
    .handler = sd_next_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_sd_prev = {
    .uri = "/sd_prev",
    .method = HTTP_GET,
    .handler = sd_prev_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_sd_status = {
    .uri = "/sd_status",
    .method = HTTP_GET,
    .handler = sd_status_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_sd_repeat = {
    .uri = "/sd_repeat",
    .method = HTTP_GET,
    .handler = sd_repeat_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_sd_upload = {
    .uri = "/sd_upload",
    .method = HTTP_POST,
    .handler = sd_upload_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_mkdir = {
    .uri = "/mkdir",
    .method = HTTP_GET,
    .handler = mkdir_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_moon_page = {
    .uri = "/moon",
    .method = HTTP_GET,
    .handler = moon_page_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_weather_set = {
    .uri = "/weather_set",
    .method = HTTP_GET,
    .handler = weather_set_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_weather_get = {
    .uri = "/weather_get",
    .method = HTTP_GET,
    .handler = weather_get_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_weather_auto = {
    .uri = "/weather_auto",
    .method = HTTP_GET,
    .handler = weather_auto_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_sync_role = {
    .uri = "/sync_role",
    .method = HTTP_GET,
    .handler = sync_role_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_sync_enable = {
    .uri = "/sync_enable",
    .method = HTTP_GET,
    .handler = sync_enable_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_sync_send = {
    .uri = "/sync_send",
    .method = HTTP_GET,
    .handler = sync_send_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_sd_delete = {
    .uri = "/sd_delete",
    .method = HTTP_GET,
    .handler = sd_delete_handler,
    .user_ctx = NULL
};

// Mic Recorder URI handlers
static const httpd_uri_t uri_mic_start = {
    .uri = "/mic_start",
    .method = HTTP_GET,
    .handler = mic_start_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_mic_stop = {
    .uri = "/mic_stop",
    .method = HTTP_GET,
    .handler = mic_stop_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_mic_status = {
    .uri = "/mic_status",
    .method = HTTP_GET,
    .handler = mic_status_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_rec_list = {
    .uri = "/rec_list",
    .method = HTTP_GET,
    .handler = rec_list_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_rec_delete = {
    .uri = "/rec_delete",
    .method = HTTP_GET,
    .handler = rec_delete_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_chat_send = {
    .uri = "/chat_send",
    .method = HTTP_POST,
    .handler = chat_send_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_chat_history = {
    .uri = "/chat_history",
    .method = HTTP_GET,
    .handler = chat_history_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_radio_play = {
    .uri = "/radio_play",
    .method = HTTP_POST,
    .handler = radio_play_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_radio_stop = {
    .uri = "/radio_stop",
    .method = HTTP_POST,
    .handler = radio_stop_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_radio_next = {
    .uri = "/radio_next",
    .method = HTTP_POST,
    .handler = radio_next_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_radio_prev = {
    .uri = "/radio_prev",
    .method = HTTP_POST,
    .handler = radio_prev_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_radio_volume = {
    .uri = "/radio_volume",
    .method = HTTP_POST,
    .handler = radio_volume_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_radio_status = {
    .uri = "/radio_status",
    .method = HTTP_GET,
    .handler = radio_status_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_radio_channels_get = {
    .uri = "/radio_channels",
    .method = HTTP_GET,
    .handler = radio_channels_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_radio_channels_post = {
    .uri = "/radio_channels",
    .method = HTTP_POST,
    .handler = radio_channels_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_alarm_add = {
    .uri = "/alarm_add",
    .method = HTTP_POST,
    .handler = alarm_add_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_alarm_list = {
    .uri = "/alarm_list",
    .method = HTTP_GET,
    .handler = alarm_list_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_alarm_toggle = {
    .uri = "/alarm_toggle",
    .method = HTTP_GET,
    .handler = alarm_toggle_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_alarm_delete = {
    .uri = "/alarm_delete",
    .method = HTTP_GET,
    .handler = alarm_delete_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_tg_schedule_add = {
    .uri = "/tg_schedule_add",
    .method = HTTP_POST,
    .handler = tg_schedule_add_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_tg_schedule_list = {
    .uri = "/tg_schedule_list",
    .method = HTTP_GET,
    .handler = tg_schedule_list_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_tg_schedule_toggle = {
    .uri = "/tg_schedule_toggle",
    .method = HTTP_GET,
    .handler = tg_schedule_toggle_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_tg_schedule_delete = {
    .uri = "/tg_schedule_delete",
    .method = HTTP_GET,
    .handler = tg_schedule_delete_handler,
    .user_ctx = NULL
};

// ── Servo HOME handlers ──────────────────────────────────────────────────────

// GET /servo_home  → returns saved HOME angles from NVS
static esp_err_t servo_trim_get_handler(httpd_req_t *req) {
    nvs_handle_t nvs;
    int lf = 90, rf = 90, lb = 90, rb = 90;
    if (nvs_open("linkdog", NVS_READONLY, &nvs) == ESP_OK) {
        int32_t v;
        if (nvs_get_i32(nvs, "h_lf", &v) == ESP_OK) lf = v;
        if (nvs_get_i32(nvs, "h_rf", &v) == ESP_OK) rf = v;
        if (nvs_get_i32(nvs, "h_lb", &v) == ESP_OK) lb = v;
        if (nvs_get_i32(nvs, "h_rb", &v) == ESP_OK) rb = v;
        nvs_close(nvs);
    }
    char buf[128];
    snprintf(buf, sizeof(buf),
             "{\"lf\":%d,\"rf\":%d,\"lb\":%d,\"rb\":%d}", lf, rf, lb, rb);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

// GET /servo_home_apply?lf=90&rf=90&lb=90&rb=90  → apply HOME angles only
static esp_err_t servo_trim_apply_handler(httpd_req_t *req) {
    int lf = get_query_param_int(req, "lf", 0);
    int rf = get_query_param_int(req, "rf", 0);
    int lb = get_query_param_int(req, "lb", 0);
    int rb = get_query_param_int(req, "rb", 0);
    if (lf < 45) { lf = 45; } else if (lf > 135) { lf = 135; }
    if (rf < 45) { rf = 45; } else if (rf > 135) { rf = 135; }
    if (lb < 45) { lb = 45; } else if (lb > 135) { lb = 135; }
    if (rb < 45) { rb = 45; } else if (rb > 135) { rb = 135; }
    linkdog_set_pose(lf, rf, lb, rb);  // preview only
    ESP_LOGI(TAG, "Servo HOME applied: LF=%d RF=%d LB=%d RB=%d", lf, rf, lb, rb);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

// GET /servo_home_set?lf=90&rf=90&lb=90&rb=90  → apply + save HOME angles to NVS
static esp_err_t servo_trim_set_handler(httpd_req_t *req) {
    int lf = get_query_param_int(req, "lf", 90);
    int rf = get_query_param_int(req, "rf", 90);
    int lb = get_query_param_int(req, "lb", 90);
    int rb = get_query_param_int(req, "rb", 90);
    if (lf < 45) { lf = 45; } else if (lf > 135) { lf = 135; }
    if (rf < 45) { rf = 45; } else if (rf > 135) { rf = 135; }
    if (lb < 45) { lb = 45; } else if (lb > 135) { lb = 135; }
    if (rb < 45) { rb = 45; } else if (rb > 135) { rb = 135; }
    nvs_handle_t nvs;
    if (nvs_open("linkdog", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_i32(nvs, "h_lf", lf);
        nvs_set_i32(nvs, "h_rf", rf);
        nvs_set_i32(nvs, "h_lb", lb);
        nvs_set_i32(nvs, "h_rb", rb);
        nvs_commit(nvs);
        nvs_close(nvs);
    }
    linkdog_set_home_angles(lf, rf, lb, rb);
    linkdog_set_pose(lf, rf, lb, rb);
    ESP_LOGI(TAG, "Servo HOME saved: LF=%d RF=%d LB=%d RB=%d", lf, rf, lb, rb);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

static const httpd_uri_t uri_servo_trim_get = {
    .uri     = "/servo_home",
    .method  = HTTP_GET,
    .handler = servo_trim_get_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_servo_trim_apply = {
    .uri     = "/servo_home_apply",
    .method  = HTTP_GET,
    .handler = servo_trim_apply_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_servo_trim_set = {
    .uri     = "/servo_home_set",
    .method  = HTTP_GET,
    .handler = servo_trim_set_handler,
    .user_ctx = NULL
};

// ── Servo LIE handlers ───────────────────────────────────────────────────────

static esp_err_t servo_lie_get_handler(httpd_req_t *req) {
    nvs_handle_t nvs;
    int lf = 15, rf = 15, lb = 15, rb = 15;
    if (nvs_open("linkdog", NVS_READONLY, &nvs) == ESP_OK) {
        int32_t v;
        if (nvs_get_i32(nvs, "l_lf", &v) == ESP_OK) lf = v;
        if (nvs_get_i32(nvs, "l_rf", &v) == ESP_OK) rf = v;
        if (nvs_get_i32(nvs, "l_lb", &v) == ESP_OK) lb = v;
        if (nvs_get_i32(nvs, "l_rb", &v) == ESP_OK) rb = v;
        nvs_close(nvs);
    }
    char buf[128];
    snprintf(buf, sizeof(buf),
             "{\"lf\":%d,\"rf\":%d,\"lb\":%d,\"rb\":%d}", lf, rf, lb, rb);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

static esp_err_t servo_lie_apply_handler(httpd_req_t *req) {
    int lf = get_query_param_int(req, "lf", 5);
    int rf = get_query_param_int(req, "rf", 5);
    int lb = get_query_param_int(req, "lb", 5);
    int rb = get_query_param_int(req, "rb", 5);
    if (lf < 0) { lf = 0; } else if (lf > 60) { lf = 60; }
    if (rf < 0) { rf = 0; } else if (rf > 60) { rf = 60; }
    if (lb < 0) { lb = 0; } else if (lb > 60) { lb = 60; }
    if (rb < 0) { rb = 0; } else if (rb > 60) { rb = 60; }
    linkdog_set_pose(lf, rf, lb, rb);
    ESP_LOGI(TAG, "Servo LIE applied: LF=%d RF=%d LB=%d RB=%d", lf, rf, lb, rb);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

static esp_err_t servo_lie_set_handler(httpd_req_t *req) {
    int lf = get_query_param_int(req, "lf", 15);
    int rf = get_query_param_int(req, "rf", 15);
    int lb = get_query_param_int(req, "lb", 15);
    int rb = get_query_param_int(req, "rb", 15);
    if (lf < 0) { lf = 0; } else if (lf > 60) { lf = 60; }
    if (rf < 0) { rf = 0; } else if (rf > 60) { rf = 60; }
    if (lb < 0) { lb = 0; } else if (lb > 60) { lb = 60; }
    if (rb < 0) { rb = 0; } else if (rb > 60) { rb = 60; }
    nvs_handle_t nvs;
    if (nvs_open("linkdog", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_i32(nvs, "l_lf", lf);
        nvs_set_i32(nvs, "l_rf", rf);
        nvs_set_i32(nvs, "l_lb", lb);
        nvs_set_i32(nvs, "l_rb", rb);
        nvs_commit(nvs);
        nvs_close(nvs);
    }
    linkdog_set_lie_angles(lf, rf, lb, rb);
    linkdog_set_pose(lf, rf, lb, rb);
    ESP_LOGI(TAG, "Servo LIE saved: LF=%d RF=%d LB=%d RB=%d", lf, rf, lb, rb);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

static const httpd_uri_t uri_servo_lie_get = {
    .uri     = "/servo_lie",
    .method  = HTTP_GET,
    .handler = servo_lie_get_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_servo_lie_apply = {
    .uri     = "/servo_lie_apply",
    .method  = HTTP_GET,
    .handler = servo_lie_apply_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_servo_lie_set = {
    .uri     = "/servo_lie_set",
    .method  = HTTP_GET,
    .handler = servo_lie_set_handler,
    .user_ctx = NULL
};

// Album URI handlers
static const httpd_uri_t uri_img_list = {
    .uri = "/img_list",
    .method = HTTP_GET,
    .handler = img_list_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_img_serve = {
    .uri = "/img_serve",
    .method = HTTP_GET,
    .handler = img_serve_handler,
    .user_ctx = NULL
};

static const httpd_uri_t uri_album_display = {
    .uri = "/album/display",
    .method = HTTP_GET,
    .handler = album_display_handler,
    .user_ctx = NULL
};

httpd_handle_t webserver_start(void) {
    /* Load saved servo calibration angles from NVS into linkdog controller */
    {
        nvs_handle_t nvs;
        if (nvs_open("linkdog", NVS_READONLY, &nvs) == ESP_OK) {
            int32_t lf, rf, lb, rb;
            int hlf=90, hrf=90, hlb=90, hrb=90;
            int llf=15, lrf=15, llb=15, lrb=15;
            if (nvs_get_i32(nvs, "h_lf", &lf) == ESP_OK) hlf = lf;
            if (nvs_get_i32(nvs, "h_rf", &rf) == ESP_OK) hrf = rf;
            if (nvs_get_i32(nvs, "h_lb", &lb) == ESP_OK) hlb = lb;
            if (nvs_get_i32(nvs, "h_rb", &rb) == ESP_OK) hrb = rb;
            if (nvs_get_i32(nvs, "l_lf", &lf) == ESP_OK) llf = lf;
            if (nvs_get_i32(nvs, "l_rf", &rf) == ESP_OK) lrf = rf;
            if (nvs_get_i32(nvs, "l_lb", &lb) == ESP_OK) llb = lb;
            if (nvs_get_i32(nvs, "l_rb", &rb) == ESP_OK) lrb = rb;
            nvs_close(nvs);
            linkdog_set_home_angles(hlf, hrf, hlb, hrb);
            linkdog_set_lie_angles(llf, lrf, llb, lrb);
            ESP_LOGI(TAG, "Loaded servo angles: HOME=%d/%d/%d/%d LIE=%d/%d/%d/%d",
                     hlf, hrf, hlb, hrb, llf, lrf, llb, lrb);
        }
    }
    httpd_handle_t server = NULL;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.task_priority = tskIDLE_PRIORITY + 3;  // Below AFE (prio 5) to prevent fetch starvation
    config.lru_purge_enable = true;
    config.max_uri_handlers = 100;  // Increased for all endpoints + radio + IR + alarm + mic recorder + friend handlers + album + album_display + telegram
    config.max_resp_headers = 8;
    config.recv_wait_timeout = 120;  // 120s timeout for large file uploads (slow connections)
    config.send_wait_timeout = 60;  // 60s send timeout for large responses
    config.stack_size = 8192;  // Giảm 16KB→8KB để tiết kiệm SRAM nội bộ
    config.uri_match_fn = httpd_uri_match_wildcard;  // Support wildcards in URI
    config.max_uri_len = 1024;  // Allow longer URIs for file paths with URL encoding
    
    ESP_LOGI(TAG, "Starting web server on port %d", config.server_port);
    
    if (httpd_start(&server, &config) == ESP_OK) {
        httpd_register_uri_handler(server, &uri_root);
        httpd_register_uri_handler(server, &uri_action);
        httpd_register_uri_handler(server, &uri_sleep_config);
        httpd_register_uri_handler(server, &uri_get_sleep_config);
        httpd_register_uri_handler(server, &uri_music_powersave);
        httpd_register_uri_handler(server, &uri_music_search);
        httpd_register_uri_handler(server, &uri_music_stop);
        httpd_register_uri_handler(server, &uri_music_status);
        httpd_register_uri_handler(server, &uri_music_server);
        httpd_register_uri_handler(server, &uri_minitv_server);
        httpd_register_uri_handler(server, &uri_img_server);
        httpd_register_uri_handler(server, &uri_google_api);
        httpd_register_uri_handler(server, &uri_ai_role);
        httpd_register_uri_handler(server, &uri_music_stream_url);
        httpd_register_uri_handler(server, &uri_music_server2);
        // SD Card handlers
        httpd_register_uri_handler(server, &uri_sd_list);
        httpd_register_uri_handler(server, &uri_sd_play);
        httpd_register_uri_handler(server, &uri_sd_play_all);
        httpd_register_uri_handler(server, &uri_sd_stop);
        httpd_register_uri_handler(server, &uri_sd_pause);
        httpd_register_uri_handler(server, &uri_sd_next);
        httpd_register_uri_handler(server, &uri_sd_prev);
        httpd_register_uri_handler(server, &uri_sd_status);
        httpd_register_uri_handler(server, &uri_sd_repeat);
        httpd_register_uri_handler(server, &uri_sd_upload);
        httpd_register_uri_handler(server, &uri_mkdir);
        httpd_register_uri_handler(server, &uri_moon_page);
        httpd_register_uri_handler(server, &uri_weather_set);
        httpd_register_uri_handler(server, &uri_weather_get);
        httpd_register_uri_handler(server, &uri_weather_auto);
        httpd_register_uri_handler(server, &uri_sync_role);
        httpd_register_uri_handler(server, &uri_sync_enable);
        httpd_register_uri_handler(server, &uri_sync_send);
        httpd_register_uri_handler(server, &uri_sd_delete);
        // Mic Recorder handlers
        httpd_register_uri_handler(server, &uri_mic_start);
        httpd_register_uri_handler(server, &uri_mic_stop);
        httpd_register_uri_handler(server, &uri_mic_status);
        httpd_register_uri_handler(server, &uri_rec_list);
        httpd_register_uri_handler(server, &uri_rec_delete);
        // Chat AI handlers
        httpd_register_uri_handler(server, &uri_chat_send);
        httpd_register_uri_handler(server, &uri_chat_history);
        // Radio handlers
        httpd_register_uri_handler(server, &uri_radio_play);
        httpd_register_uri_handler(server, &uri_radio_stop);
        httpd_register_uri_handler(server, &uri_radio_next);
        httpd_register_uri_handler(server, &uri_radio_prev);
        httpd_register_uri_handler(server, &uri_radio_volume);
        httpd_register_uri_handler(server, &uri_radio_status);
        httpd_register_uri_handler(server, &uri_radio_channels_get);
        httpd_register_uri_handler(server, &uri_radio_channels_post);
        // Alarm & Schedule handlers
        httpd_register_uri_handler(server, &uri_alarm_add);
        httpd_register_uri_handler(server, &uri_alarm_list);
        httpd_register_uri_handler(server, &uri_alarm_toggle);
        httpd_register_uri_handler(server, &uri_alarm_delete);
        // Telegram schedule handlers
        httpd_register_uri_handler(server, &uri_tg_schedule_add);
        httpd_register_uri_handler(server, &uri_tg_schedule_list);
        httpd_register_uri_handler(server, &uri_tg_schedule_toggle);
        httpd_register_uri_handler(server, &uri_tg_schedule_delete);
        // Album handlers
        httpd_register_uri_handler(server, &uri_img_list);
        httpd_register_uri_handler(server, &uri_img_serve);
        httpd_register_uri_handler(server, &uri_album_display);
        // Servo HOME handlers
        httpd_register_uri_handler(server, &uri_servo_trim_get);
        httpd_register_uri_handler(server, &uri_servo_trim_apply);
        httpd_register_uri_handler(server, &uri_servo_trim_set);
        // Servo LIE handlers
        httpd_register_uri_handler(server, &uri_servo_lie_get);
        httpd_register_uri_handler(server, &uri_servo_lie_apply);
        httpd_register_uri_handler(server, &uri_servo_lie_set);
        // Linkdog direct servo control
        static const httpd_uri_t uri_minizdog_servo = {
            .uri = "/minizdog_servo",
            .method = HTTP_GET,
            .handler = minizdog_servo_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_minizdog_servo);
        // Linkdog action (stepFlag state machine)
        static const httpd_uri_t uri_minizdog_action = {
            .uri = "/minizdog_action",
            .method = HTTP_GET,
            .handler = minizdog_action_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_minizdog_action);

        // Stretch phase debug handler
        static const httpd_uri_t uri_stretch_phase = {
            .uri = "/stretch_phase",
            .method = HTTP_GET,
            .handler = stretch_phase_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_stretch_phase);

        // Leftright phase debug handler
        static const httpd_uri_t uri_leftright_phase = {
            .uri = "/leftright_phase",
            .method = HTTP_GET,
            .handler = leftright_phase_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_leftright_phase);

        // Frontback phase debug handler
        static const httpd_uri_t uri_frontback_phase = {
            .uri = "/frontback_phase",
            .method = HTTP_GET,
            .handler = frontback_phase_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_frontback_phase);
        
        // BgPlayer handlers
        static const httpd_uri_t uri_bg_play = {
            .uri = "/bg_play",
            .method = HTTP_GET,
            .handler = bg_play_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_bg_play);
        static const httpd_uri_t uri_bg_stop = {
            .uri = "/bg_stop",
            .method = HTTP_GET,
            .handler = bg_stop_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_bg_stop);

        static const httpd_uri_t uri_rec_save = {
            .uri = "/rec_save",
            .method = HTTP_POST,
            .handler = rec_save_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_rec_save);
        static const httpd_uri_t uri_rec_load = {
            .uri = "/rec_load",
            .method = HTTP_GET,
            .handler = rec_load_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_rec_load);

        // Action2 handlers
        static const httpd_uri_t uri_rec_save2 = { .uri="/rec_save2", .method=HTTP_POST, .handler=rec_save2_handler, .user_ctx=NULL };
        httpd_register_uri_handler(server, &uri_rec_save2);
        static const httpd_uri_t uri_rec_load2 = { .uri="/rec_load2", .method=HTTP_GET,  .handler=rec_load2_handler, .user_ctx=NULL };
        httpd_register_uri_handler(server, &uri_rec_load2);
        // Action3 handlers
        static const httpd_uri_t uri_rec_save3 = { .uri="/rec_save3", .method=HTTP_POST, .handler=rec_save3_handler, .user_ctx=NULL };
        httpd_register_uri_handler(server, &uri_rec_save3);
        static const httpd_uri_t uri_rec_load3 = { .uri="/rec_load3", .method=HTTP_GET,  .handler=rec_load3_handler, .user_ctx=NULL };
        httpd_register_uri_handler(server, &uri_rec_load3);
        // Action name handler
        static const httpd_uri_t uri_action_name = { .uri="/action_name", .method=HTTP_GET, .handler=action_name_handler, .user_ctx=NULL };
        httpd_register_uri_handler(server, &uri_action_name);

        static const httpd_uri_t uri_touch_mode_save = {
            .uri = "/touch_mode_save",
            .method = HTTP_POST,
            .handler = touch_mode_save_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_touch_mode_save);
        static const httpd_uri_t uri_touch_mode_load = {
            .uri = "/touch_mode_load",
            .method = HTTP_GET,
            .handler = touch_mode_load_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_touch_mode_load);

        static const httpd_uri_t uri_headstand = {
            .uri = "/headstand",
            .method = HTTP_GET,
            .handler = headstand_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_headstand);
        static const httpd_uri_t uri_assets_update = {
            .uri = "/assets_update",
            .method = HTTP_GET,
            .handler = assets_update_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_assets_update);
        static const httpd_uri_t uri_set_emoji = {
            .uri = "/set_emoji",
            .method = HTTP_GET,
            .handler = set_emoji_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_set_emoji);

        static const httpd_uri_t uri_emoji_cfg_load = {
            .uri = "/emoji_cfg_load",
            .method = HTTP_GET,
            .handler = emoji_cfg_load_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_emoji_cfg_load);
        static const httpd_uri_t uri_emoji_cfg_save = {
            .uri = "/emoji_cfg_save",
            .method = HTTP_POST,
            .handler = emoji_cfg_save_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_emoji_cfg_save);

        // Alarm task: DISABLED — Pi server lo hẹn giờ/Telegram schedule.
        // Tiết kiệm 4KB SRAM nội bộ (alarm_check_task stack).
        // alarm_start_task();
        
        // Initialize telegram schedules (timer nhẹ, không TLS)
        telegram_schedule_init();
        
        ESP_LOGI(TAG, "Web server started!");
        return server;
    }
    
    ESP_LOGE(TAG, "Failed to start web server!");
    return NULL;
}

void webserver_stop(httpd_handle_t server) {
    if (server) {
        httpd_stop(server);
    }
}
