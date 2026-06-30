# Cập nhật Đồng hồ - Hiển thị 3 Tin nhắn Hẹn giờ

## ✅ Tính năng mới

### Hiển thị 3 mốc thời gian hẹn giờ
- ✅ **Số lượng**: Hiển thị **3 schedules tiếp theo** thay vì 1
- ✅ **Vị trí**: Xếp dọc dưới tên pha trăng (y=45, 63, 81)
- ✅ **Màu sắc phân biệt**:
  - Schedule #1: **Vàng gold** (#FFD700) - ưu tiên cao nhất
  - Schedule #2: **Cam** (#FFA500) - ưu tiên trung bình
  - Schedule #3: **Cam nhạt** (#FF7F50) - ưu tiên thấp
- ✅ **Format**: "🔔 HH:MM - Nội dung tin nhắn"
- ✅ **Sắp xếp**: Theo thời gian tăng dần (sớm nhất → muộn nhất)
- ✅ **Truncate**: Dùng "..." nếu tin nhắn quá dài (thay vì scroll)

## Layout đồng hồ cập nhật (240x240 pixels)

```
┌────────────────────────────────────────┐
│         [🔋 Batt] (y=2, center)       │
├────────────────────────────────────────┤
│ Hạ huyền            THG 4 (y=8)       │
│ (y=8, w=100)           15 (y=22)      │
│                      Th 3 (y=74)      │
│ 🔔 08:00 - Uống...  ÂL 15/3 (y=96)   │
│ 🔔 14:30 - Họp...    ← 3 SCHEDULES    │
│ 🔔 18:00 - Tập...                     │
│ (y=45/63/81, w=220)                    │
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

### Chi tiết 3 schedule labels:

| Schedule | Y Position | Màu sắc | Hex | Ghi chú |
|----------|-----------|---------|-----|---------|
| #1 (sớm nhất) | y=45 | 🟡 Vàng gold | #FFD700 | Ưu tiên cao nhất |
| #2 | y=63 | 🟠 Cam | #FFA500 | Ưu tiên trung bình |
| #3 (muộn nhất) | y=81 | 🟤 Cam nhạt | #FF7F50 | Ưu tiên thấp |

**Khoảng cách**: 18px giữa mỗi dòng  
**Không overlap**: Schedule #3 (y=81 + 16px = ~97px) ≈ Lunar date (y=96) ✅

## Chi tiết thay đổi code

### File: `webserver.c`

#### Thay function `alarm_get_next_schedule` bằng `alarm_get_next_schedules`

```c
// Public function to get next 3 scheduled messages for clock display
// Returns: number of schedules found (0-3)
int alarm_get_next_schedules(int* out_hours, int* out_mins, char out_messages[][128], int max_count) {
    // 1. Collect all valid schedules
    // 2. Sort by time (earliest first)
    // 3. Return top N schedules (max 3)
    // 4. Log each schedule found
}
```

**Logic cải tiến:**
- Thu thập tất cả schedules hợp lệ vào mảng tạm
- Sắp xếp theo thời gian tăng dần (bubble sort)
- Trả về tối đa 3 schedules đầu tiên
- Log chi tiết từng schedule

### File: `xingzhi-cube-1.54tft-wifi.cc`

#### 1. Thay đổi extern declaration
```cpp
// OLD: Single schedule
extern "C" int alarm_get_next_schedule(int* out_hour, int* out_min, char* out_message, size_t msg_size);

// NEW: Multiple schedules (max 3)
extern "C" int alarm_get_next_schedules(int* out_hours, int* out_mins, char out_messages[][128], int max_count);
```

#### 2. Member variables: 1 label → 3 labels
```cpp
// OLD
lv_obj_t* clock_schedule_label_ = nullptr;

// NEW
static constexpr int CLOCK_SCHEDULE_COUNT = 3;
lv_obj_t* clock_schedule_labels_[CLOCK_SCHEDULE_COUNT] = {nullptr};
```

#### 3. CreateClockDisplay(): Tạo 3 labels với màu khác nhau
```cpp
const uint32_t schedule_colors[CLOCK_SCHEDULE_COUNT] = {0xffd700, 0xffa500, 0xff7f50};
const int schedule_y_offsets[CLOCK_SCHEDULE_COUNT] = {45, 63, 81};  // 18px spacing

for (int i = 0; i < CLOCK_SCHEDULE_COUNT; i++) {
    clock_schedule_labels_[i] = lv_label_create(clock_panel_);
    lv_obj_set_width(clock_schedule_labels_[i], 220);
    lv_obj_set_height(clock_schedule_labels_[i], LV_SIZE_CONTENT);
    lv_obj_align(clock_schedule_labels_[i], LV_ALIGN_TOP_LEFT, 8, schedule_y_offsets[i]);
    lv_label_set_long_mode(clock_schedule_labels_[i], LV_LABEL_LONG_DOT);  // "..." truncate
    lv_label_set_text(clock_schedule_labels_[i], "");
    lv_obj_set_style_text_font(clock_schedule_labels_[i], &font_vietnamese_16, 0);
    lv_obj_set_style_text_color(clock_schedule_labels_[i], lv_color_hex(schedule_colors[i]), 0);
}
```

**Thay đổi quan trọng:**
- Dùng `LV_LABEL_LONG_DOT` thay vì `LV_LABEL_LONG_SCROLL_CIRCULAR` để tránh scroll chồng chéo
- 3 màu khác nhau để phân biệt độ ưu tiên

#### 4. UpdateClockDisplayLocked(): Gọi function mới
```cpp
// Get up to 3 schedules
int hours[CLOCK_SCHEDULE_COUNT];
int mins[CLOCK_SCHEDULE_COUNT];
char messages[CLOCK_SCHEDULE_COUNT][128];

int count = alarm_get_next_schedules(hours, mins, messages, CLOCK_SCHEDULE_COUNT);

// Update all 3 labels
for (int i = 0; i < CLOCK_SCHEDULE_COUNT; i++) {
    if (clock_schedule_labels_[i]) {
        if (i < count && hours[i] >= 0) {
            char sched_text[160];
            snprintf(sched_text, sizeof(sched_text), LV_SYMBOL_BELL " %02d:%02d - %s", 
                     hours[i], mins[i], messages[i]);
            SetViLabel(clock_schedule_labels_[i], sched_text);
        } else {
            SetViLabel(clock_schedule_labels_[i], "");  // Hide if no schedule
        }
    }
}
```

## Ví dụ hiển thị

### Trường hợp 1: Có 3 schedules
```
Hạ huyền               THG 6
                          10

🔔 08:00 - Uống thuốc     Th 4
🔔 14:30 - Họp team     ÂL 15/4
🔔 18:00 - Tập gym

       🌕 MOON
```

### Trường hợp 2: Có 2 schedules
```
Hạ huyền               THG 6
                          10

🔔 10:30 - Gọi khách      Th 4
🔔 15:00 - Dọn phòng    ÂL 15/4
                        
       🌕 MOON
```

### Trường hợp 3: Có 1 schedule
```
Hạ huyền               THG 6
                          10

🔔 16:00 - Nấu cơm        Th 4
                        ÂL 15/4
                        
       🌕 MOON
```

### Trường hợp 4: Không có schedule
```
Hạ huyền               THG 6
                          10

                          Th 4
                        ÂL 15/4
                        
       🌕 MOON
```

## Cách sử dụng

### 1. Tạo nhiều schedules qua Web UI
```
Web UI → ⏰ Hẹn giờ → 📨 Thêm Hẹn giờ gửi tin

Schedule 1:
- Giờ: 08:00
- Repeat: daily
- Tin nhắn: "Uống thuốc"

Schedule 2:
- Giờ: 14:30
- Repeat: daily
- Tin nhắn: "Họp team"

Schedule 3:
- Giờ: 18:00
- Repeat: daily
- Tin nhắn: "Tập gym"
```

### 2. Xem trên đồng hồ
Bật clock display → Thấy 3 tin nhắn xếp dọc với màu khác nhau

### 3. Sắp xếp tự động
Hệ thống tự động sắp xếp theo thời gian:
- **08:00** (vàng) ← Sớm nhất
- **14:30** (cam)
- **18:00** (cam nhạt) ← Muộn nhất

## Lợi ích

✅ **Xem được nhiều lịch hẹn**: 3 mốc thời gian thay vì 1  
✅ **Phân biệt ưu tiên**: Màu sắc khác nhau (vàng → cam → cam nhạt)  
✅ **Sắp xếp thông minh**: Tự động theo thời gian tăng dần  
✅ **Không overlap**: Layout tối ưu, không đè lên lunar date  
✅ **Tiết kiệm không gian**: Dùng truncate "..." thay vì scroll  
✅ **Hỗ trợ tiếng Việt**: Font Vietnamese 16px  

## Debug & Testing

### Log mẫu khi có 3 schedules
```
I (25584) webserver: Clock check schedule [0]: 08:00 daily, cur=10:30, should_show=1
I (25584) webserver: Clock check schedule [1]: 14:30 daily, cur=10:30, should_show=1
I (25584) webserver: Clock check schedule [2]: 18:00 daily, cur=10:30, should_show=1
I (25584) webserver: Clock display schedule #1: 08:00 - Uống thuốc
I (25584) webserver: Clock display schedule #2: 14:30 - Họp team
I (25584) webserver: Clock display schedule #3: 18:00 - Tập gym
```

### Test cases

| Số schedules | Hiển thị | Màu sắc |
|--------------|----------|---------|
| 0 | (trống) | - |
| 1 | Label #1 | Vàng |
| 2 | Label #1, #2 | Vàng, Cam |
| 3 | Label #1, #2, #3 | Vàng, Cam, Cam nhạt |
| >3 | Top 3 sớm nhất | Vàng, Cam, Cam nhạt |

## So sánh với version cũ

| Tính năng | Cũ (1 schedule) | Mới (3 schedules) |
|-----------|----------------|-------------------|
| **Số tin nhắn** | 1 | 3 |
| **Hiển thị** | Scroll circular | Truncate "..." |
| **Màu sắc** | Gold duy nhất | Gold, Orange, Coral |
| **Sắp xếp** | N/A (1 duy nhất) | Theo thời gian tăng dần |
| **Function** | `alarm_get_next_schedule()` | `alarm_get_next_schedules()` |
| **Return** | 0/1 | 0-3 (count) |

## Implementation Status

✅ **HOÀN TẤT** - Tất cả thay đổi đã được áp dụng
- ✅ webserver.c: Function mới `alarm_get_next_schedules()` với sorting
- ✅ xingzhi-cube-1.54tft-wifi.cc:
  - Extern declaration mới
  - Member variables: array 3 labels
  - CreateClockDisplay: tạo 3 labels với màu khác nhau
  - UpdateClockDisplayLocked: gọi function mới, update 3 labels

Sẵn sàng để build và test với 3 schedules! 🎯
