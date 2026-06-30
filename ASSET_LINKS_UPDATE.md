# Cập nhật Link Asset Packages

## Tổng quan
Đã thay thế 5 link asset packages mặc định bằng 5 link mới từ GitHub repositories. Các link này được lưu vào NVS (Non-Volatile Storage) nên **không bị mất khi reset**.

## Các thay đổi

### 1. File: `webserver.c`

#### A. Cập nhật default URLs (Hàm `ep_cfg_defaults`)
**Vị trí:** Dòng ~3191-3200

**Trước:**
```c
const char *dn[] = {"Mac Dinh", "De Thuong", "Robot", "Anime", "Pixel Art"};
const char *du[] = {
    "https://github.com/minizjp1-ui/asset1/releases/download/emoji-default/assets.bin",
    "https://github.com/minizjp1-ui/asset1/releases/download/emoji-cute/assets.bin",
    "https://github.com/minizjp1-ui/asset1/releases/download/emoji-robot/assets.bin",
    "https://github.com/minizjp1-ui/asset1/releases/download/emoji-anime/assets.bin",
    "https://github.com/minizjp1-ui/asset1/releases/download/emoji-pixel/assets.bin",
};
```

**Sau:**
```c
const char *dn[] = {"Asset 1", "Chiba", "Asset 3", "Asset 4", "Asset 5"};
const char *du[] = {
    "https://github.com/minizjp1-ui/asset1/releases/download/assets-v1.0/assets.bin",
    "https://github.com/minizjp1-ui/asset2/releases/download/v1/chiba.bin",
    "https://github.com/minizjp1-ui/asset3/releases/download/v1/assets3.bin",
    "https://github.com/minizjp1-ui/asset4/releases/download/v1/assets4.bin",
    "https://github.com/minizjp1-ui/asset5/releases/download/v1/assets5.bin",
};
```

#### B. Cập nhật JavaScript config (Biến `_epCfg`)
**Vị trí:** Dòng ~1564

**Trước:**
```javascript
var _epCfg={names:['Mac Dinh','De Thuong','Robot','Anime','Pixel Art'],
urls:['https://github.com/minizjp1-ui/asset1/releases/download/emoji-default/assets.bin',...]};
```

**Sau:**
```javascript
var _epCfg={names:['Asset 1','Chiba','Asset 3','Asset 4','Asset 5'],
urls:['https://github.com/minizjp1-ui/asset1/releases/download/assets-v1.0/assets.bin',
      'https://github.com/minizjp1-ui/asset2/releases/download/v1/chiba.bin',
      'https://github.com/minizjp1-ui/asset3/releases/download/v1/assets3.bin',
      'https://github.com/minizjp1-ui/asset4/releases/download/v1/assets4.bin',
      'https://github.com/minizjp1-ui/asset5/releases/download/v1/assets5.bin']};
```

#### C. Cập nhật HTML buttons
**Vị trí:** Dòng ~643-650

Đã cập nhật tên hiển thị và tag của 5 nút:
- **Nút 1:** "Asset 1" (asset1-v1.0)
- **Nút 2:** "Chiba" (asset2)
- **Nút 3:** "Asset 3" (asset3)
- **Nút 4:** "Asset 4" (asset4)
- **Nút 5:** "Asset 5" (asset5)

#### D. Cập nhật default URL trong input field
**Vị trí:** Dòng ~649

**Trước:**
```html
value="https://github.com/minizjp1-ui/asset1/releases/download/emoji-default/assets.bin"
```

**Sau:**
```html
value="https://github.com/minizjp1-ui/asset1/releases/download/assets-v1.0/assets.bin"
```

## Chi tiết 5 link mới

| # | Tên | URL | File |
|---|-----|-----|------|
| 1 | Asset 1 | https://github.com/minizjp1-ui/asset1/releases/download/assets-v1.0/assets.bin | assets.bin |
| 2 | Chiba | https://github.com/minizjp1-ui/asset2/releases/download/v1/chiba.bin | chiba.bin |
| 3 | Asset 3 | https://github.com/minizjp1-ui/asset3/releases/download/v1/assets3.bin | assets3.bin |
| 4 | Asset 4 | https://github.com/minizjp1-ui/asset4/releases/download/v1/assets4.bin | assets4.bin |
| 5 | Asset 5 | https://github.com/minizjp1-ui/asset5/releases/download/v1/assets5.bin | assets5.bin |

## Cách sử dụng

### Từ Web Interface:

1. **Truy cập:** `http://<IP_robot>/` 
2. **Chọn tab:** Cài Đặt (⚙️)
3. **Cuộn xuống:** Phần "🎨 Asset Packages (Emoji/Hình)"
4. **Chọn preset:** Bấm vào một trong 5 nút
5. **Cập nhật:** Bấm "⬆ Cập nhật Assets & Reboot"
6. **Đợi:** Thiết bị sẽ tải asset và reboot tự động

### Hoặc nhập URL tùy chỉnh:

1. Dán link asset vào ô "URL tùy chỉnh"
2. Bấm "⬆ Cập nhật Assets & Reboot"

## Lưu trữ vào NVS

- Các link asset được lưu vào **NVS (Non-Volatile Storage)**
- Namespace: `"ep_cfg"` 
- Keys: `"n0"` - `"n4"` (tên), `"u0"` - `"u4"` (URLs)
- **Không bị mất** khi:
  - Reset thiết bị
  - Mất điện
  - Reboot
- **Chỉ bị mất** khi:
  - Xóa toàn bộ NVS flash
  - Flash firmware mới với erase all

## Kiểm tra cấu hình đã lưu

Để xem cấu hình hiện tại, có thể dùng ESP-IDF monitor:
```bash
esptool.py read_flash 0x9000 0x6000 nvs_dump.bin
```

Hoặc kiểm tra qua web interface - các nút preset sẽ hiển thị URL đã lưu.

## Ghi chú kỹ thuật

- **EP_URL_LEN:** 192 bytes (giới hạn độ dài URL)
- **EP_CFG_NS:** "ep_cfg" (NVS namespace)
- **Số lượng preset:** 5 (có thể mở rộng)
- **Format file:** `.bin` (binary asset package)

## Khắc phục sự cố

### Nếu không tải được asset:
1. Kiểm tra WiFi đã kết nối chưa
2. Kiểm tra link GitHub còn hoạt động không
3. Kiểm tra dung lượng flash còn trống
4. Xem log qua serial monitor

### Nếu muốn reset về mặc định:
1. Xóa NVS: `nvs_flash_erase()`
2. Hoặc flash lại firmware

## Bonus: Tính năng "Find Phone" đã thêm

Ngoài việc cập nhật asset links, project này cũng đã bổ sung tính năng "Tìm điện thoại" qua Telegram. Xem file `FIND_PHONE_FEATURE.md` để biết thêm chi tiết.

---

**Ngày cập nhật:** 06/06/2026  
**Phiên bản:** 1.0  
**Board:** xingzhi-cube-1.54tft-wifi
