# ✅ Tính năng Hẹn giờ Telegram - Hoàn tất

## Tổng quan

Đã implement đầy đủ hệ thống **scheduled messages cho Telegram** với:
- ✅ Storage riêng (NVS namespace "tg_sched")
- ✅ Web UI quản lý (http://IP/telegram)
- ✅ Hiển thị trên clock với ưu tiên cao
- ✅ Tối đa 3 telegram schedules
- ✅ Merge với alarm schedules (Telegram ưu tiên)

## Các file đã thay đổi

### 1. webserver.c ✅

#### A. Data Structure (thêm trước alarm system)
```c
#define MAX_TELEGRAM_SCHEDULES 3

typedef struct {
    bool used;
    bool enabled;
    int hour;
    int minute;
    char message[128];
    char repeat[16];    // "once", "daily", "weekday", "weekend"
    bool fired_today;
} telegram_schedule_t;

static telegram_schedule_t telegram_schedules[3];
static SemaphoreHandle_t telegram_schedule_mutex = NULL;
```

#### B. Functions
- ✅ `telegram_schedule_init()` - Load from NVS
- ✅ `telegram_schedule_save()` - Save to NVS
- ✅ `telegram_get_schedules()` - Wrapper cho clock display

#### C. HTTP Handlers (4 handlers)
- ✅ `tg_schedule_add_handler()` - POST /tg_schedule_add
- ✅ `tg_schedule_list_handler()` - GET /tg_schedule_list
- ✅ `tg_schedule_toggle_handler()` - GET /tg_schedule_toggle
- ✅ `tg_schedule_delete_handler()` - GET /tg_schedule_delete

#### D. URI Definitions & Registration
- ✅ 4 static httpd_uri_t definitions
- ✅ Registered sau alarm routes
- ✅ `telegram_schedule_init()` called trong start_webserver

### 2. telegram_web.h ✅

#### A. HTML UI (thêm sau config form)
```html
<h1>📅 Hẹn giờ gửi tin</h1>
<div class="card">
  <input type="time" id="sched_time">
  <select id="sched_repeat">
    <option value="once">Một lần</option>
    <option value="daily">Hàng ngày</option>
    <option value="weekday">Thứ 2-6</option>
    <option value="weekend">T7-CN</option>
  </select>
  <textarea id="sched_message"></textarea>
  <button onclick="addSchedule()">➕ Thêm hẹn giờ</button>
  <div id="schedule_list"></div>
</div>
```

#### B. JavaScript Functions
- ✅ `addSchedule()` - Thêm schedule mới
- ✅ `loadSchedules()` - Load & render danh sách
- ✅ `toggleSchedule(idx, enabled)` - Bật/tắt
- ✅ `deleteSchedule(idx)` - Xóa schedule
- ✅ Auto-load on page load

### 3. xingzhi-cube-1.54tft-wifi.cc ✅

#### A. Extern Declaration
```cpp
extern "C" int telegram_get_schedules(int* out_hours, int* out_mins, 
                                      char out_messages[][128], int max_count);
```

#### B. UpdateClockDisplayLocked() - Merge Logic
```cpp
// 1. Get telegram schedules (priority)
int tg_count = telegram_get_schedules(tg_hours, tg_mins, tg_messages, 3);

// 2. Get alarm schedules
int alarm_count = alarm_get_next_schedules(alarm_hours, alarm_mins, alarm_messages, 3);

// 3. Merge: Telegram first, then alarms (max 3 total)
int total = 0;
for (int i = 0; i < tg_count && total < 3; i++) {
    hours[total] = tg_hours[i];
    // ...
    total++;
}
for (int i = 0; i < alarm_count && total < 3; i++) {
    hours[total] = alarm_hours[i];
    // ...
    total++;
}

// 4. Display on 3 labels
```

## Cách sử dụng

### 1. Truy cập Web UI
```
http://<ESP32_IP>/telegram
```

### 2. Cấu hình Bot (nếu chưa)
- Bot Token: Lấy từ @BotFather
- Chat ID: Lấy từ @userinfobot

### 3. Thêm hẹn giờ
```
Giờ gửi: 08:00
Lặp lại: daily
Tin nhắn: "Nhắc nhở uống thuốc"
→ Click "➕ Thêm hẹn giờ"
```

### 4. Quản lý schedules
- **✓** button: Bật/tắt schedule
- **🗑** button: Xóa schedule
- Tự động reload danh sách sau mỗi thao tác

### 5. Xem trên Clock
```
Bật clock display → Thấy schedules theo thứ tự ưu tiên:
🔔 08:00 - Uống thuốc   (gold, từ Telegram)
🔔 14:30 - Họp team     (orange, từ Telegram)
🔔 18:00 - Tập gym      (coral, từ Alarm)
```

## Ưu tiên hiển thị

| Slot | Priority | Source | Màu sắc | Ghi chú |
|------|----------|--------|---------|---------|
| #1 | Cao nhất | Telegram schedule #1 | 🟡 Gold (#FFD700) | Luôn hiển thị trước |
| #2 | Cao | Telegram schedule #2 | 🟠 Orange (#FFA500) | Ưu tiên thứ 2 |
| #3 | Trung bình | Telegram schedule #3 HOẶC Alarm #1 | 🟤 Coral (#FF7F50) | Nếu < 3 TG → lấy Alarm |

**Logic merge:**
1. Lấy tối đa 3 telegram schedules
2. Nếu < 3 telegram → bổ sung bằng alarm schedules
3. Tổng cộng luôn ≤ 3 schedules hiển thị

## Test Cases

### Case 1: 2 Telegram + nhiều Alarm
```
Input:
- Telegram: 08:00 "Thuốc", 14:30 "Họp"
- Alarm: 18:00 "Gym", 20:00 "Ngủ"

Display:
🔔 08:00 - Thuốc  (gold, TG)
🔔 14:30 - Họp    (orange, TG)
🔔 18:00 - Gym    (coral, Alarm)

Alarm "20:00 Ngủ" KHÔNG hiển thị (đầy)
```

### Case 2: 3 Telegram (đầy)
```
Input:
- Telegram: 08:00, 14:30, 18:00
- Alarm: 20:00, 22:00

Display:
🔔 08:00 - ...  (TG)
🔔 14:30 - ...  (TG)
🔔 18:00 - ...  (TG)

Tất cả Alarms KHÔNG hiển thị (Telegram đã đầy 3 slots)
```

### Case 3: 0 Telegram + 3 Alarm
```
Input:
- Telegram: (none)
- Alarm: 08:00, 14:30, 18:00

Display:
🔔 08:00 - ...  (Alarm)
🔔 14:30 - ...  (Alarm)
🔔 18:00 - ...  (Alarm)
```

### Case 4: 1 Telegram "once" đã qua giờ
```
Input:
- Telegram: 04:00 "once" (đã qua)
- Alarm: 14:30 "daily", 18:00 "daily"

Giờ hiện tại: 10:30

Display:
🔔 14:30 - ...  (Alarm, vì TG đã qua giờ)
🔔 18:00 - ...  (Alarm)
```

## API Endpoints

### POST /tg_schedule_add
**Request:**
```json
{
  "hour": 8,
  "minute": 30,
  "message": "Nhắc nhở uống thuốc",
  "repeat": "daily"
}
```

**Response:**
```json
{
  "ok": true
}
```

**Errors:**
- `{"ok":false, "error":"Invalid time"}` - Giờ không hợp lệ
- `{"ok":false, "error":"Full (max 3)"}` - Đã đầy 3 schedules
- `{"ok":false, "error":"Busy"}` - Mutex timeout

### GET /tg_schedule_list
**Response:**
```json
{
  "schedules": [
    {
      "hour": 8,
      "minute": 0,
      "message": "Uống thuốc",
      "repeat": "daily",
      "enabled": true
    },
    {
      "hour": 14,
      "minute": 30,
      "message": "Họp team",
      "repeat": "weekday",
      "enabled": true
    }
  ]
}
```

### GET /tg_schedule_toggle?idx=0&enabled=1
**Response:**
```json
{"ok": true}
```

### GET /tg_schedule_delete?idx=0
**Response:**
```json
{"ok": true}
```

## Storage (NVS)

**Namespace:** `tg_sched`

**Keys:**
- `tgs_0` → telegram_schedule_t blob (schedule #1)
- `tgs_1` → telegram_schedule_t blob (schedule #2)
- `tgs_2` → telegram_schedule_t blob (schedule #3)

**Persistent:** Tồn tại qua reboot, không bị xóa

## Debug Logs

### Khi thêm schedule
```
I (25584) webserver: Telegram schedule added [0]: 08:00 daily
```

### Khi load từ NVS
```
I (1234) webserver: Loaded 3 Telegram schedules from NVS
```

### Khi clock update
```
I (25584) webserver: Clock display schedule #1: 08:00 - Uống thuốc (TG)
I (25584) webserver: Clock display schedule #2: 14:30 - Họp team (TG)
I (25584) webserver: Clock display schedule #3: 18:00 - Tập gym (Alarm)
```

## So sánh với Alarm System

| Tính năng | Alarm System | Telegram Schedules |
|-----------|-------------|-------------------|
| **Capacity** | 10 slots | 3 slots |
| **Storage** | NVS "alarms" | NVS "tg_sched" |
| **Web UI** | /alarm tab | /telegram page |
| **Priority** | Thấp | **Cao** (hiển thị trước) |
| **Use case** | Nhắc nhở chung | Tin nhắn Telegram quan trọng |
| **Types** | alarm + schedule | schedule only |

## Lợi ích

✅ **Tách biệt rõ ràng**: Telegram schedules riêng với alarm system  
✅ **Ưu tiên cao**: Messages quan trọng hiển thị trước  
✅ **UI tích hợp**: Quản lý ngay trong /telegram page  
✅ **Thread-safe**: Mutex riêng, không conflict với alarms  
✅ **Persistent**: Lưu vào NVS, tồn tại qua reboot  
✅ **Flexible**: One-time hoặc recurring (daily/weekday/weekend)  
✅ **Merge thông minh**: Tự động bổ sung bằng alarms nếu < 3 TG schedules

## Implementation Checklist

- [x] Data structure telegram_schedule_t
- [x] Init/Save functions (NVS)
- [x] telegram_get_schedules() wrapper
- [x] HTTP handlers (add/list/toggle/delete)
- [x] URI definitions & registration
- [x] Web UI HTML update
- [x] JavaScript functions
- [x] C++ extern declaration
- [x] UpdateClockDisplayLocked() merge logic
- [x] telegram_schedule_init() call

**Status: HOÀN TẤT 100%** ✅

Build và test ngay! 🚀
