# Tính năng Hẹn giờ Gửi Tin nhắn Telegram

## Tổng quan

Thêm hệ thống **scheduled messages cho Telegram**, tách biệt với alarm system:
- **Storage**: Lưu riêng vào NVS namespace "tg_sched"
- **Capacity**: Tối đa 3 telegram schedules
- **Priority**: Telegram schedules hiển thị **trước** alarm schedules trên clock
- **Features**: One-time hoặc recurring (daily/weekday/weekend)

## Thay đổi cần thêm vào webserver.c

### 1. Data Structure (đã thêm - dòng ~3820)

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

static telegram_schedule_t telegram_schedules[MAX_TELEGRAM_SCHEDULES];
static SemaphoreHandle_t telegram_schedule_mutex = NULL;
```

### 2. Init & Save Functions (đã thêm)

```c
static void telegram_schedule_init(void);      // Load from NVS
static void telegram_schedule_save(void);      // Save to NVS
int telegram_get_schedules(...);               // For clock display
```

### 3. Cần thêm: HTTP Handlers

#### A. POST /tg_schedule_add
```c
static esp_err_t tg_schedule_add_handler(httpd_req_t *req) {
    // Parse JSON: {hour, minute, message, repeat}
    // Find free slot (max 3)
    // Save to telegram_schedules[]
    // Call telegram_schedule_save()
    // Return {ok: true/false, error: "..."}
}
```

#### B. GET /tg_schedule_list  
```c
static esp_err_t tg_schedule_list_handler(httpd_req_t *req) {
    // Return JSON array of telegram schedules
    // Format: [{hour, minute, message, repeat, enabled}, ...]
}
```

#### C. GET /tg_schedule_toggle?idx=N&enabled=0|1
```c
static esp_err_t tg_schedule_toggle_handler(httpd_req_t *req) {
    // Toggle enabled flag
    // Save changes
}
```

#### D. GET /tg_schedule_delete?idx=N
```c
static esp_err_t tg_schedule_delete_handler(httpd_req_t *req) {
    // Mark slot as unused
    // Save changes
}
```

### 4. URI Definitions (thêm sau uri_alarm_delete)

```c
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
```

### 5. Register routes (trong start_webserver, sau alarm routes)

```c
// Telegram schedule handlers
httpd_register_uri_handler(server, &uri_tg_schedule_add);
httpd_register_uri_handler(server, &uri_tg_schedule_list);
httpd_register_uri_handler(server, &uri_tg_schedule_toggle);
httpd_register_uri_handler(server, &uri_tg_schedule_delete);
```

### 6. Init call (trong start_webserver)

```c
// Start tasks
alarm_start_task();
telegram_schedule_init();  // ← Thêm dòng này
```

## Thay đổi telegram_web.h - Web UI

Cập nhật HTML để thêm section scheduled messages:

```html
<!-- Sau phần test message, thêm: -->
<h2 style="margin-top:24px">📅 Hẹn giờ gửi tin</h2>
<div class="schedule-form">
  <label>Giờ gửi</label>
  <input type="time" id="sched_time">
  
  <label>Lặp lại</label>
  <select id="sched_repeat">
    <option value="once">Một lần</option>
    <option value="daily">Hàng ngày</option>
    <option value="weekday">Thứ 2-6</option>
    <option value="weekend">T7-CN</option>
  </select>
  
  <label>Tin nhắn</label>
  <textarea id="sched_message" rows="3" placeholder="Nhập tin nhắn..."></textarea>
  
  <button class="btn" onclick="addSchedule()">➕ Thêm hẹn giờ</button>
</div>

<div id="schedule_list" style="margin-top:16px">
  <!-- Danh sách schedules sẽ được load bằng JS -->
</div>

<script>
async function addSchedule() {
  const time = document.getElementById('sched_time').value;
  if (!time) { showStatus('Chọn giờ gửi', false); return; }
  
  const [hour, minute] = time.split(':').map(Number);
  const message = document.getElementById('sched_message').value.trim();
  const repeat = document.getElementById('sched_repeat').value;
  
  if (!message) { showStatus('Nhập tin nhắn', false); return; }
  
  try {
    const r = await fetch('/tg_schedule_add', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({hour, minute, message, repeat})
    });
    const d = await r.json();
    showStatus(d.ok ? 'Đã thêm ✓' : d.error, d.ok);
    if (d.ok) loadSchedules();
  } catch(e) { showStatus('Lỗi: ' + e.message, false); }
}

async function loadSchedules() {
  try {
    const r = await fetch('/tg_schedule_list');
    const d = await r.json();
    const list = document.getElementById('schedule_list');
    if (!d.schedules || d.schedules.length === 0) {
      list.innerHTML = '<p style="color:#888;text-align:center">Chưa có hẹn giờ</p>';
      return;
    }
    
    list.innerHTML = d.schedules.map((s, i) => `
      <div class="sched-item" style="border:1px solid #ddd;padding:10px;margin-bottom:8px;border-radius:8px">
        <div style="display:flex;justify-content:space-between;align-items:center">
          <div>
            <strong>🔔 ${s.hour.toString().padStart(2,'0')}:${s.minute.toString().padStart(2,'0')}</strong>
            <span style="color:#888;font-size:0.85em">(${s.repeat})</span>
            <p style="margin:4px 0 0;font-size:0.9em">${s.message}</p>
          </div>
          <div>
            <button onclick="toggleSchedule(${i}, ${!s.enabled})" style="background:#28a745;color:#fff;border:none;padding:6px 10px;border-radius:6px;cursor:pointer">
              ${s.enabled ? '✓' : '✗'}
            </button>
            <button onclick="deleteSchedule(${i})" style="background:#dc3545;color:#fff;border:none;padding:6px 10px;border-radius:6px;cursor:pointer;margin-left:4px">
              🗑
            </button>
          </div>
        </div>
      </div>
    `).join('');
  } catch(e) {}
}

async function toggleSchedule(idx, enabled) {
  try {
    await fetch(`/tg_schedule_toggle?idx=${idx}&enabled=${enabled ? 1 : 0}`);
    loadSchedules();
  } catch(e) {}
}

async function deleteSchedule(idx) {
  if (!confirm('Xóa hẹn giờ này?')) return;
  try {
    await fetch(`/tg_schedule_delete?idx=${idx}`);
    loadSchedules();
  } catch(e) {}
}

// Load schedules on page load
loadSchedules();
</script>
```

## Thay đổi xingzhi-cube-1.54tft-wifi.cc

### 1. Extern declaration

```cpp
extern "C" int telegram_get_schedules(int* out_hours, int* out_mins, char out_messages[][128], int max_count);
```

### 2. UpdateClockDisplayLocked() - Priority logic

```cpp
// Get telegram schedules FIRST (priority)
int tg_hours[3], tg_mins[3];
char tg_messages[3][128];
int tg_count = telegram_get_schedules(tg_hours, tg_mins, tg_messages, 3);

// Get alarm schedules
int alarm_hours[3], alarm_mins[3];
char alarm_messages[3][128];
int alarm_count = alarm_get_next_schedules(alarm_hours, alarm_mins, alarm_messages, 3);

// Merge: Telegram first, then alarms (total max 3)
int hours[3], mins[3];
char messages[3][128];
int total = 0;

// Add telegram schedules
for (int i = 0; i < tg_count && total < 3; i++) {
    hours[total] = tg_hours[i];
    mins[total] = tg_mins[i];
    strcpy(messages[total], tg_messages[i]);
    total++;
}

// Add alarm schedules (if room left)
for (int i = 0; i < alarm_count && total < 3; i++) {
    hours[total] = alarm_hours[i];
    mins[total] = alarm_mins[i];
    strcpy(messages[total], alarm_messages[i]);
    total++;
}

// Display on 3 labels
for (int i = 0; i < 3; i++) {
    if (clock_schedule_labels_[i]) {
        if (i < total) {
            char text[160];
            snprintf(text, sizeof(text), LV_SYMBOL_BELL " %02d:%02d - %s", 
                     hours[i], mins[i], messages[i]);
            SetViLabel(clock_schedule_labels_[i], text);
        } else {
            SetViLabel(clock_schedule_labels_[i], "");
        }
    }
}
```

## Ưu tiên hiển thị trên Clock

| Priority | Source | Màu sắc | Ví dụ |
|----------|--------|---------|-------|
| 1 (cao nhất) | Telegram schedule #1 | 🟡 Gold | 🔔 08:00 - Uống thuốc |
| 2 | Telegram schedule #2 | 🟠 Orange | 🔔 14:30 - Họp team |
| 3 | Telegram schedule #3 | 🟤 Coral | 🔔 18:00 - Tập gym |
| 4 | Alarm schedule #1 | (nếu < 3 TG) | 🔔 20:00 - Nhắc ngủ |

**Logic**:
- Telegram schedules luôn được hiển thị trước
- Nếu có đủ 3 telegram schedules → chỉ hiển thị telegram
- Nếu có < 3 telegram → lấp đầy bằng alarm schedules

## Test Cases

### Case 1: 2 Telegram + 1 Alarm
```
Input:
- TG: 08:00 "Uống thuốc", 14:30 "Họp"
- Alarm: 18:00 "Tập gym"

Display:
🔔 08:00 - Uống thuốc  (gold, từ TG)
🔔 14:30 - Họp         (orange, từ TG)
🔔 18:00 - Tập gym     (coral, từ Alarm)
```

### Case 2: 3 Telegram
```
Input:
- TG: 08:00, 14:30, 18:00
- Alarm: 20:00, 22:00

Display:
🔔 08:00 - ...  (gold, TG)
🔔 14:30 - ...  (orange, TG)
🔔 18:00 - ...  (coral, TG)

Alarm schedules KHÔNG hiển thị (đầy)
```

### Case 3: 0 Telegram + 3 Alarm
```
Input:
- TG: (none)
- Alarm: 08:00, 14:30, 18:00

Display:
🔔 08:00 - ...  (gold, từ Alarm)
🔔 14:30 - ...  (orange, từ Alarm)
🔔 18:00 - ...  (coral, từ Alarm)
```

## Implementation Checklist

- [x] Data structure telegram_schedule_t
- [x] Init/Save functions (NVS)
- [x] telegram_get_schedules() wrapper
- [ ] HTTP handlers (add/list/toggle/delete)
- [ ] URI definitions & registration
- [ ] Web UI HTML update
- [ ] JavaScript functions
- [ ] C++ extern declaration
- [ ] UpdateClockDisplayLocked() merge logic
- [ ] Testing với các scenarios

## Lợi ích

✅ **Tách biệt**: Telegram schedules riêng với alarm system  
✅ **Ưu tiên cao**: Telegram messages quan trọng hơn, hiển thị trước  
✅ **Linh hoạt**: Tối đa 3 telegram schedules + bổ sung bằng alarms  
✅ **UI riêng**: Quản lý telegram schedules trong /telegram page  
✅ **Persistent**: Lưu vào NVS, tồn tại qua reboot  
✅ **Thread-safe**: Mutex riêng cho telegram schedules
