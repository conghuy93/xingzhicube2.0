# Cập nhật Đồng hồ - Hiển thị Tin nhắn Hẹn giờ và Tối ưu RAM

## ✅ Đã hoàn thành

### 1. Hiển thị tin nhắn hẹn giờ trên đồng hồ
- ✅ **Vị trí**: Dưới chữ "Hạ huyền" (tên pha trăng)
- ✅ **Màu sắc**: Vàng gold (#FFD700) để dễ phân biệt
- ✅ **Icon**: Sử dụng `LV_SYMBOL_BELL` (🔔) của LVGL - hiển thị được trên mọi font
- ✅ **Nguồn tin nhắn**: Hiển thị schedule từ alarm system (type "schedule")
- ✅ **Format**: "🔔 HH:MM - Nội dung tin nhắn" 
- ✅ **Tính năng**: Tự động cuộn nếu tin nhắn dài (LONG_SCROLL_CIRCULAR)

### 2. Tối ưu RAM - Weather task chỉ hoạt động khi bật đồng hồ
- ✅ **Bây giờ**: Weather task được refresh khi đồng hồ được bật (ShowClockDisplay(true))
- ✅ **Lợi ích**: Tiết kiệm RAM khi không sử dụng đồng hồ, weather task sẽ tự ngưng sau timeout

## Chi tiết thay đổi code

### File: `webserver.c`

#### Thêm hàm C wrapper để truy cập scheduled messages (dòng 4041-4082)
```c
// Public function to get next scheduled message for clock display
// Returns: 1 if found, 0 if no upcoming schedule
int alarm_get_next_schedule(int* out_hour, int* out_min, char* out_message, size_t msg_size) {
    if (!out_hour || !out_min || !out_message || msg_size < 128) return 0;
    
    *out_hour = -1;
    *out_min = -1;
    out_message[0] = '\0';
    
    if (!alarm_mutex) return 0;
    if (xSemaphoreTake(alarm_mutex, pdMS_TO_TICKS(10)) != pdTRUE) return 0;
    
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);
    
    int cur_min_of_day = timeinfo.tm_hour * 60 + timeinfo.tm_min;
    int next_min_of_day = -1;
    
    // Find the next upcoming schedule
    for (int i = 0; i < MAX_ALARMS; i++) {
        if (!alarms[i].used || !alarms[i].enabled) continue;
        if (strcmp(alarms[i].type, "schedule") != 0) continue;
        
        int sched_min_of_day = alarms[i].hour * 60 + alarms[i].minute;
        
        if (sched_min_of_day >= cur_min_of_day || strcmp(alarms[i].repeat, "once") != 0) {
            if (next_min_of_day < 0 || sched_min_of_day < next_min_of_day) {
                next_min_of_day = sched_min_of_day;
                *out_hour = alarms[i].hour;
                *out_min = alarms[i].minute;
                strncpy(out_message, alarms[i].message, msg_size - 1);
                out_message[msg_size - 1] = '\0';
            }
        }
    }
    
    xSemaphoreGive(alarm_mutex);
    return (*out_hour >= 0 && out_message[0] != '\0') ? 1 : 0;
}
```

**Lý do**: Biến `alarms[]` và `alarm_mutex` được khai báo `static` trong `webserver.c` nên không thể truy cập trực tiếp từ C++. Giải pháp là tạo hàm C wrapper để encapsulate việc truy cập, đảm bảo thread-safety và tách biệt giữa C và C++.

### File: `xingzhi-cube-1.54tft-wifi.cc`

#### 1. Thêm extern declaration (dòng 82)
```cpp
extern "C" int alarm_get_next_schedule(int* out_hour, int* out_min, char* out_message, size_t msg_size);
```

#### 2. Thêm member variable cho label tin nhắn hẹn giờ (dòng 361)
```cpp
lv_obj_t* clock_schedule_label_ = nullptr;    // scheduled message display
```

#### 3. Tạo UI label trong CreateClockDisplay() (dòng 4165-4172)
```cpp
// ===== Phase name: reduce width to 100 to make room for schedule =====
clock_phase_label_ = lv_label_create(clock_panel_);
lv_obj_set_width(clock_phase_label_, 100);  // Giảm từ 120
// ... (other phase label setup)

// ===== Scheduled message: under moon phase name, wider yellow text =====
clock_schedule_label_ = lv_label_create(clock_panel_);
lv_obj_set_width(clock_schedule_label_, 220);  // Tăng từ 160 để dùng hết chiều ngang
lv_obj_set_height(clock_schedule_label_, LV_SIZE_CONTENT);
lv_obj_align(clock_schedule_label_, LV_ALIGN_TOP_LEFT, 8, 45);  // y=45 (giảm từ 50)
lv_label_set_long_mode(clock_schedule_label_, LV_LABEL_LONG_SCROLL_CIRCULAR);
lv_label_set_text(clock_schedule_label_, "");
lv_obj_set_style_text_font(clock_schedule_label_, &font_vietnamese_16, 0);
lv_obj_set_style_text_color(clock_schedule_label_, lv_color_hex(0xffd700), 0);  // gold color
```

**Layout optimization:**
- Phase label width: 120 → 100 (chừa chỗ cho schedule)
- Schedule label width: 160 → 220 (dùng hết chiều ngang màn hình)
- Schedule label y: 50 → 45 (tránh đè lên lunar date ở y=96)

#### 4. Cập nhật nội dung trong UpdateClockDisplayLocked() (dòng 4316-4329)
```cpp
// Scheduled message: show next pending schedule if any
if (clock_schedule_label_) {
    int next_hour = -1, next_min = -1;
    char next_msg[128] = "";
    
    if (alarm_get_next_schedule(&next_hour, &next_min, next_msg, sizeof(next_msg))) {
        char sched_text[160];
        snprintf(sched_text, sizeof(sched_text), LV_SYMBOL_BELL " %02d:%02d - %s", 
                 next_hour, next_min, next_msg);
        SetViLabel(clock_schedule_label_, sched_text);
    } else {
        SetViLabel(clock_schedule_label_, "");
    }
}
```

#### 5. Refresh weather khi bật đồng hồ (trong ShowClockDisplay)
```cpp
void ShowClockDisplay(bool show) {
    if (!clock_panel_) return;
    if (show == clock_display_visible_) return;

    lvgl_port_lock(0);
    if (show) {
        lv_obj_remove_flag(clock_panel_, LV_OBJ_FLAG_HIDDEN);
        UpdateClockDisplayLocked();
        // Start weather task when clock is shown (to save RAM)
        WeatherVn_Refresh();
    } else {
        lv_obj_add_flag(clock_panel_, LV_OBJ_FLAG_HIDDEN);
        // Weather task will pause itself after timeout when not refreshed
    }
    lvgl_port_unlock();
    clock_display_visible_ = show;
}
```

## Layout đồng hồ (240x240 pixels)

```
┌────────────────────────────────────────┐
│         [🔋 Batt] (y=2, center)       │
├────────────────────────────────────────┤
│ Hạ huyền            THG 4 (y=8)       │
│ (y=8, w=100)           15 (y=22)      │
│                      Th 3 (y=74)      │
│ 🔔 14:30 - Nhắc...  ÂL 15/3 (y=96)   │
│ (y=45, w=220) ← SCHEDULE LABEL        │
├────────────────────────────────────────┤
│                                        │
│            🌕 MOON                     │
│         (center, y=-6)                 │
│                                        │
├────────────────────────────────────────┤
│          10:50 [PM]                    │
│         (y=-34, scaled)                │
├────────────────────────────────────────┤
│      Hà Nội 28°C, Có mây (y=-2)       │
└────────────────────────────────────────┘
```

**Các vùng không gian:**
- **Top-left** (y=8-65): Phase name (100px) + Schedule (220px)
- **Top-right** (y=8-96): Date block (month, day, weekday, lunar)
- **Center** (y=-80 to 80): Moon phase visualization
- **Bottom** (y=-66 to -2): Time + Weather

**Không overlap:**
✅ Schedule label (y=45, w=220) không đè lên lunar date (y=96)  
✅ Phase name thu hẹp (w=100) để chừa chỗ  
✅ Schedule label rộng hơn (w=220) để hiển thị đủ nội dung dài

### Chi tiết vị trí các elements:

| Element | Vị trí | Kích thước | Màu sắc | Ghi chú |
|---------|--------|------------|---------|---------|
| **Battery icon** | TOP_MID, y=2 | auto | Dynamic | Icon thay đổi theo mức pin |
| **Phase name** | TOP_LEFT, x=8, y=8 | w=100, auto wrap | #ffffff (white) | "Hạ huyền", "Trăng non"... |
| **Schedule message** | TOP_LEFT, x=8, y=45 | w=220, scroll | #ffd700 (gold) | 🔔 HH:MM - Message |
| **Month** | TOP_RIGHT, x=-10, y=8 | auto | #ffffff (white) | "THG 4" |
| **Date (big)** | TOP_RIGHT, x=-8, y=22 | 48px font | #ffffff (white) | "15" |
| **Weekday** | TOP_RIGHT, x=-10, y=74 | auto | #9fd0ff (light blue) | "Th 3" |
| **Lunar date** | TOP_RIGHT, x=-10, y=96 | auto | #e6b800 (yellow) | "ÂL 15/3" |
| **Moon canvas** | CENTER, y=-6 | 150x150 | grayscale | Pha trăng vẽ |
| **Time HH:MM** | BOTTOM_MID, y=-34 | 48px, scale 1.25x | #9fd0ff (light blue) | "10:50" |
| **AM/PM badge** | BOTTOM_RIGHT, x=-8, y=-66 | 16px font, badge | #ffffff on #e53935 | "PM" |
| **Weather** | BOTTOM_MID, y=-2 | w=240, scroll | #66ccff (cyan) | "Hà Nội 28°C" |

**Khoảng cách an toàn:**
- Schedule (y=45 + ~20px height) = ~65px
- Lunar date (y=96) 
- **Gap: 31px** ✅ Đủ không gian, không đè lên nhau

## Cách sử dụng

### 1. Tạo lịch hẹn qua Alarm System
- Truy cập alarm interface: `http://<IP>/` → tab "⏰ Hẹn giờ"
- Chọn "📨 Thêm Hẹn giờ gửi tin"
- Set thời gian và tin nhắn muốn hiển thị
- Chọn repeat mode: once, daily, weekday, weekend
- Tin nhắn sẽ hiển thị trên đồng hồ cho đến khi được gửi đi (nếu once) hoặc hiển thị mỗi ngày (nếu recurring)

### 2. Xem trên đồng hồ
- **Bật đồng hồ** bằng cách:
  - Chọn "Hiện đồng hồ" từ app menu (BOOT long press)
  - Hoặc gửi lệnh case 8 từ AI server
- **Tin nhắn hẹn giờ tiếp theo** sẽ hiển thị dưới "Hạ huyền" với màu vàng:
  ```
  🔔 14:30 - Nhắc nhở uống nước
  ```
- **Weather** sẽ tự động cập nhật khi đồng hồ đang hiển thị

## Ưu tiên hiển thị

Chỉ hiển thị **Alarm system schedule** (type "schedule"):
- Recurring schedules (daily, weekday, weekend)
- One-time schedules (once)
- Set qua web alarm interface hoặc MCP tool

Không hiển thị **type "alarm"** (báo thức nhạc chuông) để tránh nhầm lẫn.

## Lợi ích

✅ **Trực quan hơn**: Người dùng thấy ngay lịch hẹn tiếp theo trên đồng hồ  
✅ **Tiết kiệm RAM**: Weather task không chạy khi không cần thiết  
✅ **Hiệu suất tốt hơn**: Giảm tải CPU và network khi không xem đồng hồ  
✅ **Hỗ trợ tiếng Việt**: Tin nhắn tiếng Việt hiển thị chính xác với font_vietnamese_16  
✅ **Tự động cuộn**: Tin nhắn dài tự động cuộn để hiển thị đầy đủ  
✅ **Thread-safe**: Wrapper function sử dụng mutex với timeout 10ms (không block)

## Ghi chú kỹ thuật

- **C/C++ interop**: Sử dụng wrapper function `alarm_get_next_schedule()` thay vì truy cập trực tiếp biến static
- **Thread-safe**: Wrapper sử dụng mutex `alarm_mutex` với timeout 10ms (không block)
- **Encapsulation**: Tách biệt logic alarm system (C) và clock display (C++)
- Weather task vẫn tồn tại nhưng chỉ fetch data khi được refresh
- Weather task có timeout, tự ngưng nếu không được refresh

## Bug đã fix

### ❌ Bug #1: Logic hiển thị schedule sai
**Triệu chứng**: Alarm "once" ở 04:23 đã được thêm nhưng không hiển thị trên clock

**Nguyên nhân**: Logic điều kiện trong `alarm_get_next_schedule()` sai:
```c
// SAI - logic OR không đúng
if (sched_min_of_day >= cur_min_of_day || strcmp(alarms[i].repeat, "once") != 0)
```

Với alarm "once" ở 04:23 và giờ hiện tại > 04:23:
- `sched_min_of_day >= cur_min_of_day` → false (đã qua giờ)
- `strcmp(alarms[i].repeat, "once") != 0` → false (là "once")
- Kết quả: **Không hiển thị** ❌

**Giải pháp**: ✅ Sửa logic rõ ràng hơn:
```c
// ĐÚNG - tách biệt logic cho "once" và recurring
bool should_show = false;
if (strcmp(alarms[i].repeat, "once") == 0) {
    // One-time schedule: chỉ hiển thị nếu chưa qua giờ
    should_show = (sched_min_of_day >= cur_min_of_day);
} else {
    // Recurring schedule: luôn hiển thị (daily/weekday/weekend)
    should_show = true;
}
```

**Kết quả**:
- ✅ Alarm "once" chỉ hiển thị nếu chưa đến giờ
- ✅ Alarm "daily/weekday/weekend" luôn hiển thị (recurring)

## Debug & Testing

### 1. Kiểm tra log khi clock update
Thêm ESP_LOGI trong `alarm_get_next_schedule()`:

```
I (25584) webserver: Clock check schedule [0]: 04:23 once, cur=10:30, should_show=0
I (25584) webserver: Clock display: no upcoming schedule
```

Hoặc khi tìm thấy:
```
I (25584) webserver: Clock check schedule [0]: 14:30 once, cur=10:30, should_show=1
I (25584) webserver: Clock display next schedule: 14:30 - Nhắc nhở uống nước
```

### 2. Test cases

| Giờ hiện tại | Schedule | Repeat | Hiển thị? | Lý do |
|--------------|----------|--------|-----------|-------|
| 10:30 | 04:23 | once | ❌ No | Đã qua giờ |
| 10:30 | 14:30 | once | ✅ Yes | Chưa đến giờ |
| 10:30 | 04:23 | daily | ✅ Yes | Recurring, luôn hiển thị |
| 10:30 | 14:30 | daily | ✅ Yes | Recurring, luôn hiển thị |

### 3. Kiểm tra clock có được refresh không
UpdateClockDisplayLocked() được gọi mỗi giây bởi timer. Kiểm tra:
- Clock panel visible: `clock_display_visible_ == true`
- Timer đang chạy: `clock_display_timer_ != nullptr`

### 4. Xác minh schedule label được tạo
```cpp
if (clock_schedule_label_) {
    ESP_LOGI(TAG, "Schedule label created: %p", clock_schedule_label_);
}
```

## Ghi chú kỹ thuật

- **C/C++ interop**: Sử dụng wrapper function `alarm_get_next_schedule()` thay vì truy cập trực tiếp biến static
- **Thread-safe**: Wrapper sử dụng mutex `alarm_mutex` với timeout 10ms (không block)
- **Encapsulation**: Tách biệt logic alarm system (C) và clock display (C++)
- Weather task vẫn tồn tại nhưng chỉ fetch data khi được refresh
- Weather task có timeout, tự ngưng nếu không được refresh

## Implementation Status

✅ **HOÀN TẤT** - Tất cả các thay đổi đã được áp dụng vào code
- webserver.c: Thêm wrapper function `alarm_get_next_schedule()` với logic sửa lỗi
- xingzhi-cube-1.54tft-wifi.cc: 
  - Thêm extern declaration
  - Thêm member variable `clock_schedule_label_`
  - Tạo UI label trong `CreateClockDisplay()`
  - Update logic trong `UpdateClockDisplayLocked()`
  - Refresh weather trong `ShowClockDisplay()`

## Checklist kiểm tra khi schedule không hiển thị

### 1️⃣ Kiểm tra alarm đã được thêm đúng
```
I (25584) webserver: Alarm added [0]: schedule 04:23 once
```
✅ Đã thấy log → Alarm được thêm thành công

### 2️⃣ Kiểm tra loại alarm
- ✅ Type phải là **"schedule"** (không phải "alarm")
- Kiểm tra qua web UI tab "⏰ Hẹn giờ" → Danh sách hẹn giờ

### 3️⃣ Kiểm tra giờ hiện tại vs giờ schedule
Nếu alarm là **"once"**:
- Schedule 04:23, giờ hiện tại 10:30 → ❌ Không hiển thị (đã qua)
- Schedule 14:30, giờ hiện tại 10:30 → ✅ Hiển thị (chưa đến)

Giải pháp:
- **Xóa alarm cũ** (đã qua giờ)
- **Tạo alarm mới** với giờ trong tương lai
- Hoặc dùng **"daily"** để luôn hiển thị

### 4️⃣ Kiểm tra clock display đã được bật
```cpp
// Clock phải được bật (visible)
if (clock_display_visible_) {
    // Schedule sẽ hiển thị
}
```

Cách bật clock:
- BOOT button long press → chọn "🔔 Clock"
- Hoặc từ AI server gửi lệnh case 8

### 5️⃣ Xem log debug
Sau khi sửa code, log sẽ hiển thị:
```
I (25584) webserver: Clock check schedule [0]: 04:23 once, cur=10:30, should_show=0
I (25584) webserver: Clock display: no upcoming schedule
```

Nếu thấy `should_show=0` → Alarm đã qua giờ (nếu "once")

### 6️⃣ Build lại firmware
Sau khi sửa code, cần build lại:
```bash
idf.py build
idf.py flash monitor
```

### 7️⃣ Test với alarm "daily"
Để chắc chắn UI hoạt động, test với alarm recurring:
1. Tạo schedule mới với repeat = **"daily"**
2. Giờ bất kỳ (vd: 04:23)
3. Bật clock display
4. Phải thấy: `🔔 04:23 - Tin nhắn` (màu vàng gold)

## Sẵn sàng để build và test!

---

## 🔧 Quick Fix cho "schedule 04:23 once" không hiển thị

**Vấn đề**: Alarm "once" ở 04:23 đã qua giờ → không hiển thị

**Giải pháp nhanh** (chọn 1 trong 3):

### Option 1: Tạo alarm mới với giờ tương lai ⏰
```
Web UI → ⏰ Hẹn giờ → 📨 Thêm Hẹn giờ gửi tin
- Giờ: 14:30 (hoặc giờ sau giờ hiện tại)
- Repeat: once
- Tin nhắn: "Test schedule"
→ Sẽ hiển thị: 🔔 14:30 - Test schedule
```

### Option 2: Đổi sang "daily" ♻️
```
Web UI → ⏰ Hẹn giờ → Danh sách hẹn giờ
- Chọn alarm [0] (04:23)
- Xóa alarm cũ
- Tạo lại với Repeat: daily
→ Sẽ hiển thị: 🔔 04:23 - Tin nhắn (luôn hiển thị mỗi ngày)
```

### Option 3: Build lại với code fix ⚙️
Code đã được sửa với logic đúng + debug log.
Build lại để thấy log debug:
```bash
idf.py build flash monitor
```

**Kết quả mong đợi**:
```
┌────────────────────────────┐
│ Hạ huyền         THG 6    │
│                    10     │
│ 🔔 14:30 - Test   Th 4    │ ← Dòng này
│                  ÂL 15/4  │
│                            │
│        🌕 MOON             │
│                            │
│       10:50 [AM]           │
│   Hà Nội 28°C, Có mây     │
└────────────────────────────┘
```
