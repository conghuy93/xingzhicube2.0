# Moon Phase Clock — Dùng 30 ảnh PNG thật

## Tại sao trước đây không nhúng PNG vào firmware?
- File `.c` đã export (LVGL 8, RGB565+Alpha) ~86KB/ảnh × 30 ≈ **2.6MB** → vượt phân vùng app, và **sai định dạng** cho LVGL 9.
- Nhưng **file PNG gốc chỉ ~1MB tổng** (nén). Board lại **có sẵn bộ giải mã PNG** (`CONFIG_LV_USE_LODEPNG=y`).

## Giải pháp đang dùng: PNG trên thẻ SD + giải mã runtime
- Copy 30 ảnh PNG vào thẻ SD: `/sdcard/moon/Moon_1.png` … `/sdcard/moon/Moon_30.png`
- Firmware đọc đúng ảnh theo pha mặt trăng, giải mã bằng lodepng, hiển thị.
- **Nếu thiếu file** → tự động vẽ mặt trăng bằng canvas (fallback an toàn).

## Cách copy ảnh lên thẻ SD

### Cách 1: Chép trực tiếp (tháo thẻ SD ra)
1. Cắm thẻ SD vào máy tính
2. Tạo thư mục `moon` ở gốc thẻ
3. Copy toàn bộ 30 file từ:
   `T-Display-S3-YT\07-Moon-Phase-Clock\Assets\Moon_Phase\Moon_*.png`
   vào `<thẻ SD>\moon\`
4. Cắm lại vào robot

### Cách 2: Dùng PowerShell (nếu thẻ SD là ổ E:)
```powershell
$src = "C:\Users\congh\Documents\xingzhidog-master\xingzhidog-master\T-Display-S3-YT\07-Moon-Phase-Clock\Assets\Moon_Phase"
$dst = "E:\moon"
New-Item -ItemType Directory -Force -Path $dst
Copy-Item "$src\Moon_*.png" -Destination $dst
```
(Thay `E:` bằng ký tự ổ thẻ SD của bạn)

## Ánh xạ ảnh theo pha
- Chỉ số ảnh = `(int)(phase × 30)` → 0..29 → `Moon_1.png` … `Moon_30.png`
- `phase` = tuổi trăng / 29.53 (0 = trăng non, 0.5 = trăng tròn)
- Ảnh chỉ tải lại **1 lần/ngày** (pha không đổi trong ngày) → tiết kiệm CPU/RAM

## Bố cục hiển thị (240×240)
```
┌────────────────────────────┐
│                      [🔋]  │
│       ╭──────────╮         │
│       │   PNG    │         │  ← Ảnh PNG thật ~112px (hoặc canvas)
│       ╰──────────╯         │
│      Waxing Gibbous        │  ← Tên pha
│         10:45              │  ← Giờ HH:MM
│        SUN 03 APR          │  ← Ngày
│     Illumination 87%       │  ← % độ sáng
└────────────────────────────┘
```

## Lưu ý kỹ thuật
- Ảnh được đọc vào PSRAM (buffer ~38KB), giải mã 170×170.
- Giải mã PNG cần bộ nhớ tạm; nhờ PSRAM nên ổn. Nếu hết RAM khi giải mã, firmware tự fallback canvas.
- Không cần API thời tiết; pha tính cục bộ từ ngày (Julian Day).

## Khắc phục sự cố
| Hiện tượng | Nguyên nhân | Cách xử lý |
|---|---|---|
| Hiện mặt trăng vẽ (không phải ảnh) | Thiếu file trên SD | Kiểm tra `/sdcard/moon/Moon_*.png` |
| Ảnh sai pha | Sai ánh xạ ngày/giờ | Đảm bảo đã đồng bộ NTP |
| Không hiện gì | Lỗi giải mã PNG | Xem log serial; fallback canvas sẽ chạy |
