# Tính năng Menu Chọn Emoji/Asset trên ESP32

## Tổng quan
Đã thêm một mục menu mới "Emoji/Assets" vào App Menu của ESP32, cho phép người dùng:
- Xem danh sách 5 gói asset đã cấu hình từ web
- Tên hiển thị theo tên user đặt từ web socket (lưu trong NVS)
- Dùng nút Vol+/Vol- để chọn
- Bấm BOOT để update asset đã chọn
- Tự động reboot sau khi update

## Các thay đổi đã thực hiện

### 1. File: `xingzhi-cube-1.54tft-wifi.cc`

#### A. Thêm enum APP_MENU_EMOJI
```cpp
enum AppMenuItem {
    ...
    APP_MENU_FIND_PHONE,   // Tìm điện thoại
    APP_MENU_EMOJI,        // Chọn gói Emoji/Asset  <-- MỚI
    APP_MENU_COUNT
};
```

#### B. Thêm biến state
```cpp
// Emoji/Asset selection mode
bool emoji_selection_mode_ = false;
int emoji_selected_index_ = 0;
lv_obj_t* emoji_panel_ = nullptr;
lv_obj_t* emoji_title_label_ = nullptr;
lv_obj_t* emoji_items_[5] = {nullptr};
esp_timer_handle_t emoji_selection_timer_ = nullptr;
char emoji_names_[5][48] = {0};  // Tên user từ NVS
char emoji_urls_[5][192] = {0};  // URLs từ NVS
```

#### C. Cập nhật CreateAppMenu()
Thêm icon và label cho menu Emoji:
- Icon: 🎨 (LV_SYMBOL_IMAGE)
- Label: "Emoji/Assets"
- Color: 0x8e44ad (tím)

#### D. Thêm các hàm mới

**LoadEmojiConfigFromNVS():**
- Load 5 tên và URLs từ NVS namespace "ep_cfg"
- Keys: n0-n4 (tên), u0-u4 (URLs)
- Fallback về tên mặc định nếu không có trong NVS

**CreateEmojiSelection():**
- Tạo UI full-screen hiển thị 5 item
- Mỗi item có icon + số thứ tự + tên
- Style giống playlist selection
- Auto-hide sau 10 giây

**UpdateEmojiSelection():**
- Cập nhật highlight cho item đang chọn
- Load lại tên từ NVS (để sync với web)
- Reset timeout timer

**ShowEmojiSelection():**
- Hiển thị panel chọn emoji
- Set mode = true
- Reset index về 0

**HideEmojiSelection():**
- Ẩn panel
- Stop timer
- Set mode = false

**ApplySelectedEmoji():**
- Lấy URL của asset đã chọn
- Lưu vào NVS key "assets_url"
- Hiển thị notification
- Reboot ESP32

**EmojiSelectionMoveUp() / MoveDown():**
- Di chuyển selection lên/xuống
- Wrap around (vòng lại)

## Cách sử dụng

### Từ ESP32:

1. **Mở App Menu:**
   - Nhấn giữ nút **BOOT** 

2. **Chọn Emoji/Assets:**
   - Dùng **Vol+/Vol-** để di chuyển đến "Emoji/Assets"
   - Nhấn **BOOT** để vào

3. **Chọn Asset:**
   - Dùng **Vol+** để di chuyển lên
   - Dùng **Vol-** để di chuyển xuống
   - Danh sách hiển thị 5 asset packages

4. **Update Asset:**
   - Nhấn **BOOT** để update asset đã chọn
   - ESP32 sẽ tải asset và reboot tự động

### Từ Web Interface:

Người dùng có thể đặt tên cho các asset từ web (tab Cài Đặt):

```
🎨 Asset Packages (Emoji/Hình)

Chọn gói emoji hoặc nhập URL tùy chỉnh. Thiết bị sẽ tải và khởi động lại.

[🟣 Asset 1]      [🌸 Chiba]
[🤖 Asset 3]      [✨ Asset 4]
[🕹 Asset 5]

━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
🎨 Tuỳ biến tên & URL (không bị mất khi reset)

Nhập tên và URL cho 5 nút preset:

1 [Tên nút 1_____]
  [https://github.com/.../assets.bin________]

2 [Tên nút 2_____]
  [https://github.com/.../assets.bin________]

... (tương tự cho 3, 4, 5)

[💾 Lưu cấu hình]
```

## Tích hợp Button Handlers

Để hoàn thiện tính năng, cần thêm xử lý button trong main loop hoặc button callback:

### Trong button handler (cần tìm và thêm):

```cpp
// Volume Up button
if (volume_up_pressed) {
    if (emoji_selection_mode_) {
        EmojiSelectionMoveUp();
    } else if (app_menu_visible_) {
        AppMenuMoveLeft();
    }
    // ... existing handlers
}

// Volume Down button
if (volume_down_pressed) {
    if (emoji_selection_mode_) {
        EmojiSelectionMoveDown();
    } else if (app_menu_visible_) {
        AppMenuMoveRight();
    }
    // ... existing handlers
}

// BOOT button
if (boot_button_clicked) {
    if (emoji_selection_mode_) {
        ApplySelectedEmoji();  // Update và reboot
    } else if (app_menu_visible_) {
        ExecuteAppMenuItem(app_menu_selected_);
    }
    // ... existing handlers
}
```

## Luồng hoạt động

```
1. User nhấn giữ BOOT
   └─> Hiển thị App Menu

2. User chọn "Emoji/Assets" và nhấn BOOT
   └─> ShowEmojiSelection()
       ├─> LoadEmojiConfigFromNVS() - Load 5 tên từ NVS
       ├─> CreateEmojiSelection() - Tạo UI
       └─> UpdateEmojiSelection() - Hiển thị

3. User dùng Vol+/Vol- để chọn asset
   └─> EmojiSelectionMoveUp/Down()
       └─> UpdateEmojiSelection() - Update highlight

4. User nhấn BOOT
   └─> ApplySelectedEmoji()
       ├─> Lấy URL từ emoji_urls_[index]
       ├─> Lưu vào NVS "assets_url"
       ├─> ShowNotification("Đang update...")
       └─> esp_restart()

5. ESP32 reboot và tải asset mới từ URL
```

## Storage (NVS)

### Namespace: "ep_cfg" (emoji preset config)
- **n0** - **n4**: Tên của 5 asset packages (string, max 48 bytes)
- **u0** - **u4**: URLs của 5 asset packages (string, max 192 bytes)

### Namespace: "config"
- **assets_url**: URL asset hiện đang được chọn để update (string)

## UI Design

### Emoji Selection Panel
```
┌────────────────────────────┐
│   🎨 Chọn gói Emoji       │
├────────────────────────────┤
│                            │
│  🟣 1. Asset 1            │ <- Highlight (tím sáng)
│  🌸 2. Chiba              │
│  🤖 3. Asset 3            │
│  ✨ 4. Asset 4            │
│  🕹 5. Asset 5            │
│                            │
├────────────────────────────┤
│  ▲ ▼ chọn  |  BOOT = update│
└────────────────────────────┘
```

### App Menu (thêm item mới)
```
┌────────────────────────────┐
│   ⚙ Menu                  │
├────────────────────────────┤
│  👁 AI                     │
│  🎵 Music                  │
│  ...                       │
│  📞 Tìm điện thoại        │
│  🎨 Emoji/Assets          │ <- MỚI
├────────────────────────────┤
│  ▲ ▼ chọn  |  BOOT = mở   │
└────────────────────────────┘
```

## Màu sắc theme

- **Panel background:** #1a1a2e (xanh đen đậm)
- **Gradient:** #16213e
- **Title color:** #8e44ad (tím)
- **Selected item:** 
  - Background: Item color với opacity 30%
  - Border: Item color, width 2px
  - Text: #ffffff (trắng)
- **Unselected item:**
  - Background: #0a0a0a
  - Border: #333333, width 1px
  - Text: #b8b3b0 (xám nhạt)

## Icon mapping (5 assets)

| Index | Icon | Unicode | Color |
|-------|------|---------|-------|
| 0 | 🟣 | U+1F7E3 | #8e44ad (tím) |
| 1 | 🌸 | U+1F338 | #e91e63 (hồng) |
| 2 | 🤖 | U+1F916 | #3498db (xanh dương) |
| 3 | ✨ | U+2728 | #1abc9c (xanh lá) |
| 4 | 🕹 | U+1F579 | #f39c12 (cam vàng) |

## Lưu ý kỹ thuật

1. **Auto-hide:** Panel tự ẩn sau 10 giây nếu không có tương tác
2. **Reload on show:** Mỗi lần show panel sẽ reload config từ NVS để sync với web
3. **Reboot required:** Sau khi update asset, ESP32 PHẢI reboot để tải asset mới
4. **URL validation:** Chưa validate URL, cần thêm check trong ApplySelectedEmoji() nếu cần
5. **Thread safety:** Các hàm LVGL đều được bảo vệ bằng lvgl_port_lock/unlock

## TODO / Cải tiến

- [ ] Thêm button handlers vào main loop (cần tìm vị trí chính xác)
- [ ] Thêm icon hiện trạng asset đang dùng (checkmark ✓)
- [ ] Thêm progress bar khi đang download asset
- [ ] Validate URL trước khi apply
- [ ] Cho phép xóa/reset asset về mặc định
- [ ] Thêm preview thumbnail cho mỗi asset

## Khắc phục sự cố

### Panel không hiện?
- Kiểm tra `emoji_selection_mode_` = true
- Kiểm tra `emoji_panel_` đã được tạo chưa
- Xem log: "Emoji selection mode: ON"

### Tên không đúng?
- Kiểm tra NVS có keys n0-n4 chưa
- Dùng web interface để set lại tên
- Xem log khi LoadEmojiConfigFromNVS()

### Update không hoạt động?
- Kiểm tra URL trong NVS (u0-u4)
- Kiểm tra WiFi đã kết nối
- Xem log: "Updating asset: [name] -> [url]"

---

**Phiên bản:** 1.0  
**Ngày tạo:** 06/06/2026  
**Board:** xingzhi-cube-1.54tft-wifi  
**Tích hợp với:** Find Phone Feature, Asset Links Update
