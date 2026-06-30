# Sửa lỗi Compile và Hướng dẫn Build

## ✅ Lỗi đã sửa

### Lỗi: Duplicate declarations
```
error: redeclaration of 'lv_obj_t* XINGZHI_CUBE_1_54TFT_WIFI::app_menu_labels_ [13]'
error: redeclaration of 'lv_obj_t* XINGZHI_CUBE_1_54TFT_WIFI::app_menu_bgs_ [13]'
error: redeclaration of 'esp_timer* XINGZHI_CUBE_1_54TFT_WIFI::app_menu_timer_'
```

### Nguyên nhân:
Khi thêm emoji selection mode, tôi đã thêm các biến này 2 lần:
- `app_menu_labels_` (dòng 317 và 331)
- `app_menu_bgs_` (dòng 318 và 332)
- `app_menu_timer_` (dòng 319 và 333)

### Giải pháp:
Đã xóa 3 dòng duplicate ở dòng 331-333.

**File:** `xingzhi-cube-1.54tft-wifi.cc`  
**Dòng:** 331-333 (đã xóa)

---

## 🔧 Hướng dẫn Compile

### Cách 1: Dùng ESP-IDF Terminal

1. **Mở ESP-IDF PowerShell/CMD:**
   - Start Menu → "ESP-IDF PowerShell" hoặc "ESP-IDF CMD"

2. **Navigate to project:**
   ```powershell
   cd C:\Users\congh\Documents\xingzhidog-master\xingzhidog-master
   ```

3. **Build:**
   ```powershell
   idf.py build
   ```

4. **Flash (nếu build thành công):**
   ```powershell
   idf.py -p COM3 flash monitor
   ```
   *(Thay COM3 bằng cổng COM của bạn)*

### Cách 2: Dùng VS Code

1. **Ctrl + Shift + P** → "ESP-IDF: Build your project"
2. Hoặc click icon Build ở status bar
3. Sau khi build xong → "ESP-IDF: Flash your project"

### Cách 3: Dùng CMD thông thường

1. **Mở CMD**

2. **Activate ESP-IDF environment:**
   ```cmd
   C:\Espressif\frameworks\esp-idf-v5.5.4\export.bat
   ```

3. **Navigate & Build:**
   ```cmd
   cd C:\Users\congh\Documents\xingzhidog-master\xingzhidog-master
   idf.py build
   ```

---

## 🐛 Kiểm tra lỗi còn lại

Sau khi sửa lỗi duplicate, có thể còn các lỗi khác:

### 1. Missing includes
Nếu báo lỗi thiếu include, thêm vào đầu file:
```cpp
#include <nvs_flash.h>
#include <nvs.h>
#include <time.h>
```

### 2. Undefined functions
Nếu báo lỗi hàm không tồn tại, kiểm tra:
- `TelegramSend()` - cần include "telegram_sender.h"
- `GetDisplay()` - phương thức của class
- `esp_restart()` - có trong esp_system.h

### 3. LVGL version issues
Nếu có lỗi LVGL API, kiểm tra:
- Project dùng LVGL 9 (managed_components/lvgl__lvgl)
- Một số API có thể khác giữa LVGL 8 và 9

---

## 📊 Expected Build Output

Nếu build thành công, bạn sẽ thấy:

```
[100%] Linking CXX static library libesp_local_ctrl.a
[100%] Built target __idf_esp_local_ctrl
[100%] Linking CXX executable xingzhi-cube-1.54tft-wifi.elf
[100%] Built target xingzhi-cube-1.54tft-wifi.elf

Project build complete. To flash, run:
 idf.py flash
or
 idf.py -p PORT flash
```

---

## ⚠️ Lưu ý quan trọng

### 1. Board target
Đảm bảo đang build cho đúng board:
```
idf.py set-target esp32s3
```

### 2. Clean build (nếu cần)
Nếu gặp lỗi lạ, thử clean và build lại:
```
idf.py fullclean
idf.py build
```

### 3. Dependencies
Kiểm tra managed_components đã được tải đầy đủ:
```
idf.py reconfigure
```

### 4. Disk space
Cần ít nhất 2GB trống cho build artifacts

---

## 🚀 Sau khi compile thành công

### Flash to device:
```powershell
idf.py -p COM3 flash
```

### Monitor output:
```powershell
idf.py -p COM3 monitor
```

### Flash + Monitor (combo):
```powershell
idf.py -p COM3 flash monitor
```

### Thoát monitor:
Press `Ctrl + ]`

---

## 📝 Log file location

Build logs được lưu tại:
```
C:\Users\congh\Documents\xingzhidog-master\xingzhidog-master\build\
```

Nếu có lỗi, check file:
```
build\build.ninja
build\compile_commands.json
```

---

## 🆘 Troubleshooting

### Lỗi: "idf.py not found"
**Giải pháp:** Dùng ESP-IDF terminal hoặc chạy export.bat

### Lỗi: "CMAKE_C_COMPILER not found"
**Giải pháp:** Cài lại ESP-IDF tools:
```
C:\Espressif\frameworks\esp-idf-v5.5.4\install.bat
```

### Lỗi: "No module named 'esp_idf_size'"
**Giải pháp:** Update pip packages:
```
python -m pip install --upgrade idf-component-manager
```

### Build quá lâu
**Giải pháp:** 
- Đóng antivirus tạm thời
- Thêm thư mục build vào exception của Windows Defender

---

**Cập nhật:** 06/06/2026  
**Board:** xingzhi-cube-1.54tft-wifi  
**ESP-IDF:** v5.5.4
