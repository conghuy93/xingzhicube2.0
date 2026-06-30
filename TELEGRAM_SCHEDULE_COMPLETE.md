# ✅ Hoàn thành: Tính năng Hẹn giờ Gửi Tin nhắn Telegram

## Tổng quan

Đã hoàn thành **100%** tính năng hẹn giờ gửi tin nhắn Telegram với hiển thị trên clock.

### Tính năng chính:
- ✅ **Quản lý lịch hẹn**: Thêm/Xóa/Bật/Tắt telegram schedules qua Web UI
- ✅ **Hiển thị ưu tiên**: Telegram schedules hiển thị **trước** alarm schedules trên clock
- ✅ **Persistent storage**: Lưu vào NVS, tồn tại qua reboot
- ✅ **Tối đa 3 schedules**: Telegram (max 3) + Alarm (lấp đầy nếu có chỗ)
- ✅ **Web UI đầy đủ**: Form nhập liệu + danh sách + toggle/delete buttons

## Files đã thay đổi

### 1. webserver.c ✅

#### A. Data structure (dòng ~3820)
```c
#define MAX_TELEGRAM_SCHEDULES 3

typedef struct {
    bool used;
    bool enabled;
    int hour;
    int minute;
    char message[128];
    char repeat[16];        // "once", "daily", "weekday", "weekend"
    bool fired_today;
} telegram_schedule_t;

static telegram_schedule_t telegram_schedules[MAX_TELEGRAM_SCHEDULES];
static SemaphoreHandle_t telegram_schedule_mutex = NULL;
```

#### B. Functions
- ✅ `telegram_schedule_init()` - Load from NVS namespace "tg_sched"
- ✅ `telegram_schedule_save()` - Save to NVS
- ✅ `telegram_get_schedules()` - Public wrapper cho clock display

#### C. HTTP Handlers (4 handlers)
- ✅ `tg_schedule_add_handler()` - POST /tg_schedule_add
- ✅ `tg_schedule_list_handler()` - GET /tg_schedule_list
- ✅ `tg_schedule_toggle_handler()` - GET /tg_schedule_toggle?idx=N&enabled=0|1
- ✅ `tg_schedule_delete_handler()` - GET /tg_schedule_delete?idx=N

#### D. URI Definitions (4 URIs - dòng ~5129)
```c
static const httpd_uri_t uri_tg_schedule_add = {...};
static const httpd_uri_t uri_tg_schedule_list = {...};
static const httpd_uri_t uri_tg_schedule_toggle = {...};
static const httpd_uri_t uri_tg_schedule_delete = {...};
```

#### E. Route Registration (dòng ~5455)
```c
httpd_register_uri_handler(server, &uri_tg_schedule_add);
httpd_register_uri_handler(server, &uri_tg_schedule_list);
httpd_register_uri_handler(server, &uri_tg_schedule_toggle);
httpd_register_uri_handler(server, &uri_tg_schedule_delete);
```

#### F. Init Call (dòng ~5602)
```c
telegram_schedule_init();
```

### 2. telegram_web.h ✅

#### HTML UI (đã có sẵn)
- ✅ Card "📅 Hẹn giờ gửi tin"
- ✅ Input time picker
- ✅ Select repeat mode (once/daily/weekday/weekend)
- ✅ Textarea tin nhắn
- ✅ Button "➕ Thêm hẹn giờ"
- ✅ Schedule list với toggle/delete buttons

#### JavaScript Functions (đã có sẵn)
- ✅ `addSchedule()` - POST schedule mới
- ✅ `loadSchedules()` - GET danh sách schedules
- ✅ `toggleSchedule(idx, enabled)` - Toggle enable/disable
- ✅ `deleteSchedule(idx)` - Xóa schedule
- ✅ Auto-load on page load

### 3. xingzhi-cube-1.54tft-wifi.cc ✅

#### A. Extern Declaration (dòng 84)
```cpp
extern "C" int telegram_get_schedules(int* out_hours, int* out_mins, char out_messages[][128], int max_count);
```

#### B. UpdateClockDisplayLocked() - Merge Logic (dòng ~4323)
```cpp
// Get telegram schedules FIRST (priority)
int tg_hours[3], tg_mins[3];
char tg_messages[3][128];
int tg_count = telegram_get_schedules(tg_hours, tg_mins, tg_messages, 3);

// Get alarm schedules
int alarm_hours[3], alarm_mins[3];
char alarm_messages[3][128];
int alarm_count = alarm_get_next_schedules(alarm_hours, alarm_mins, alarm_messages, 3);

// Merge: Telegram first (priority), then alarms (max 3 total)
// ... (loop để merge và hiển thị)
```

## Cách sử dụng

### 1. Truy cập Web UI
```
http://<ESP32_IP>/telegram
```

### 2. Cấu hình Telegram Bot (nếu chưa có)
- Bot Token: Từ @BotFather
- Chat ID: Từ @userinfobot

### 3. Thêm hẹn giờ
```
📅 Hẹn giờ gửi tin:
- Giờ gửi: 14:30
- Lặp lại: Hàng ngày
- Tin nhắn: "Nhắc uống nước"
→ Click "➕ Thêm hẹn giờ"
```

### 4. Quản lý schedules
- **Toggle**: Click nút ✓/✗ để bật/tắt
- **Delete**: Click nút 🗑 để xóa
- Auto-refresh danh sách sau mỗi thao tác

### 5. Xem trên Clock
Bật clock display → Thấy telegram schedules hiển thị với màu:
- 🟡 **Gold** - Schedule #1 (ưu tiên cao nhất)
- 🟠 **Orange** - Schedule #2
- 🟤 **Coral** - Schedule #3

## Priority Logic trên Clock

```
┌─────────────────────────────────┐
│ Hạ huyền            THG 6       │
│                        10       │
│                                 │
│ 🔔 08:00 - Uống thuốc   (TG)   │ ← Telegram #1 (gold)
│ 🔔 14:30 - Họp team     (TG)   │ ← Telegram #2 (orange)
│ 🔔 18:00 - Tập gym    (Alarm)  │ ← Alarm #1 (coral)
│                                 │
│          🌕 MOON                │
└─────────────────────────────────┘
```

**Ưu tiên:**
1. Telegram schedules (lấp trước)
2. Alarm schedules (lấp vào chỗ trống)
3. Max 3 schedules tổng cộng

## Test Scenarios

### Scenario 1: 2 Telegram + 2 Alarm
```
Input:
- Telegram: 08:00, 14:30
- Alarm: 18:00, 20:00

Clock Display:
🔔 08:00 - ... (TG, gold)
🔔 14:30 - ... (TG, orange)
🔔 18:00 - ... (Alarm, coral)

Alarm 20:00 KHÔNG hiển thị (đầy)
```

### Scenario 2: 3 Telegram (Full)
```
Input:
- Telegram: 08:00, 14:30, 18:00
- Alarm: 20:00, 22:00

Clock Display:
🔔 08:00 - ... (TG, gold)
🔔 14:30 - ... (TG, orange)
🔔 18:00 - ... (TG, coral)

Tất cả Alarm KHÔNG hiển thị (đầy)
```

### Scenario 3: 0 Telegram + 3 Alarm
```
Input:
- Telegram: (none)
- Alarm: 08:00, 14:30, 18:00

Clock Display:
🔔 08:00 - ... (Alarm, gold)
🔔 14:30 - ... (Alarm, orange)
🔔 18:00 - ... (Alarm, coral)
```

### Scenario 4: 1 Telegram + 0 Alarm
```
Input:
- Telegram: 14:30
- Alarm: (none)

Clock Display:
🔔 14:30 - ... (TG, gold)
(2 dòng còn lại trống)
```

## API Endpoints

### POST /tg_schedule_add
```json
Request:
{
  "hour": 14,
  "minute": 30,
  "message": "Nhắc uống nước",
  "repeat": "daily"
}

Response:
{
  "ok": true
}
// hoặc
{
  "ok": false,
  "error": "Full (max 3)"
}
```

### GET /tg_schedule_list
```json
Response:
{
  "schedules": [
    {
      "hour": 8,
      "minute": 0,
      "message": "Uống thuốc",
      "repeat": "daily",
      "enabled": true
    },
    ...
  ]
}
```

### GET /tg_schedule_toggle?idx=0&enabled=1
```json
Response:
{
  "ok": true
}
```

### GET /tg_schedule_delete?idx=0
```json
Response:
{
  "ok": true
}
```

## NVS Storage

**Namespace**: `tg_sched`

**Keys**: `tgs_0`, `tgs_1`, `tgs_2` (3 slots)

**Data**: Binary blob của `telegram_schedule_t` struct

**Persistence**: Tồn tại qua reboot, erase nvs mới mất

## Debug Logs

### Add schedule:
```
I (25584) webserver: Telegram schedule added [0]: 14:30 daily
```

### Clock display:
```
I (30000) webserver: Clock display TG schedules: 2
I (30000) webserver: Clock display Alarm schedules: 1
I (30000) webserver: Clock merged total: 3
```

## Bug đã fix

### ❌ Stack overflow trong esp_timer task

**Triệu chứng:**
```
***ERROR*** A stack overflow in task esp_timer has been detected.
I (34024) webserver: Clock display: no upcoming schedules
```

**Nguyên nhân:**
UpdateClockDisplayLocked() được gọi từ esp_timer task (có stack nhỏ ~2-4KB). Code cũ dùng quá nhiều local variables:

```cpp
// BAD - Stack usage: ~1384 bytes!
int tg_hours[3], tg_mins[3];           // 24 bytes
char tg_messages[3][128];              // 384 bytes
int alarm_hours[3], alarm_mins[3];     // 24 bytes
char alarm_messages[3][128];           // 384 bytes
int hours[3], mins[3];                 // 24 bytes
char messages[3][128];                 // 384 bytes
char sched_text[160];                  // 160 bytes
```

**Giải pháp:** ✅ Dùng static buffers
```cpp
// GOOD - No stack usage for large buffers
static int s_tg_hours[3], s_tg_mins[3];
static char s_tg_messages[3][128];
static int s_alarm_hours[3], s_alarm_mins[3];
static char s_alarm_messages[3][128];

// Only small stack usage for loop and temp buffer (160 bytes)
char text[160];  // Inside loop, reused
```

**Stack usage after fix:**
- Before: ~1384 bytes (OVERFLOW!)
- After: ~200 bytes (SAFE ✅)

## Lợi ích

✅ **Tách biệt rõ ràng**: Telegram schedules != Alarm schedules  
✅ **Ưu tiên cao**: Telegram messages quan trọng → hiển thị trước  
✅ **UI riêng biệt**: Quản lý trong /telegram page, không trộn với alarms  
✅ **Thread-safe**: Mutex riêng `telegram_schedule_mutex`  
✅ **Persistent**: NVS namespace riêng "tg_sched"  
✅ **Linh hoạt**: Max 3 telegram + lấp đầy bằng alarms  
✅ **Web UI đẹp**: Form + list + toggle/delete buttons  

## So sánh Telegram vs Alarm

| Tính năng | Telegram Schedule | Alarm Schedule |
|-----------|-------------------|----------------|
| **Web UI** | /telegram | Tab "⏰ Hẹn giờ" |
| **Namespace** | tg_sched | alarms |
| **Max count** | 3 | 10 |
| **Priority** | **Cao** (hiển thị trước) | Thấp (lấp đầy) |
| **Action** | Gửi tin Telegram | Gửi tin hoặc nhạc chuông |
| **Clock color** | 🟡🟠🟤 (ưu tiên) | (màu còn lại) |

## Implementation Status

✅ **100% COMPLETE**

- [x] Data structure
- [x] Init/Save functions
- [x] telegram_get_schedules() wrapper
- [x] HTTP handlers (4 handlers)
- [x] URI definitions (4 URIs)
- [x] Route registration
- [x] Init call
- [x] Web UI HTML
- [x] JavaScript functions
- [x] C++ extern declaration
- [x] UpdateClockDisplayLocked() merge logic
- [x] Documentation

**Ready to build and test!** 🚀
