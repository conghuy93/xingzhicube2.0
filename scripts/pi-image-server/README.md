# miniZ Image Server (chạy trên Raspberry Pi)

Server tìm kiếm và chuẩn bị ảnh cho robot **miniZdog**. Tương thích với firmware
(`Board_ShowImage`): khi AI yêu cầu "cho xem ảnh con voi", robot gọi server này,
server tìm ảnh trên web, resize về 240×240 JPEG và trả về cho robot hiển thị lên LCD.

## API

| Method | Endpoint | Mô tả |
|--------|----------|-------|
| POST | `/slideshow/show_image` | Body `{"query":"...", "image_url":"..."}` — tìm/tải ảnh, chuẩn bị JPEG 240×240. Trả `{"success":true,"image_url":"..."}` |
| GET | `/frame/3/0` | Trả JPEG 240×240 vừa chuẩn bị |
| GET | `/health` | Kiểm tra server sống |

Ưu tiên `image_url` nếu có; nếu không có thì tìm theo `query` qua DuckDuckGo (không cần API key).

---

## Cài đặt trên Raspberry Pi

### 1. Copy thư mục này lên Pi

```bash
# Trên Pi (ví dụ đặt ở /home/pi/pi-image-server)
mkdir -p /home/pi/pi-image-server
# rồi copy app.py, requirements.txt, minizimg.service vào đó
```

### 2. Tạo virtualenv & cài thư viện

```bash
cd /home/pi/pi-image-server
python3 -m venv venv
source venv/bin/activate
pip install -r requirements.txt
```

### 3. Chạy thử

```bash
python app.py
```

Mở trình duyệt trên máy khác cùng mạng: `http://<IP_của_Pi>:8001/health`
→ nếu thấy `{"ok": true, ...}` là server chạy được.

Test thử tìm ảnh:

```bash
curl -X POST http://<IP_của_Pi>:8001/slideshow/show_image \
     -H "Content-Type: application/json" \
     -d '{"query":"cute shiba dog"}'
# rồi tải frame:
curl http://<IP_của_Pi>:8001/frame/3/0 --output test.jpg
```

### 4. Chạy nền tự động (systemd)

```bash
# Sửa User/WorkingDirectory trong minizimg.service cho đúng máy bạn
sudo cp minizimg.service /etc/systemd/system/minizimg.service
sudo systemctl daemon-reload
sudo systemctl enable minizimg
sudo systemctl start minizimg

# Xem log
sudo systemctl status minizimg
journalctl -u minizimg -f
```

---

## Trỏ robot tới server Pi

Firmware mặc định dùng `http://192.168.0.216:8001`. Có 2 cách đổi:

**Cách 1 — Đặt IP tĩnh cho Pi = 192.168.0.216** (không cần đổi firmware).

**Cách 2 — Cấu hình server URL qua trang web điều khiển của robot.**
Server URL được lưu trong NVS (namespace `stream`, key `server_url`). Nhập
`http://<IP_của_Pi>:8001` vào ô cấu hình server trên trang web điều khiển robot,
lưu lại, khởi động robot.

> Lưu ý: nên đặt **IP tĩnh** cho Pi (qua router hoặc `/etc/dhcpcd.conf`) để IP
> không đổi sau khi khởi động lại.

---

## Tùy chỉnh

Mở `app.py`, phần đầu file:

- `PORT` — đổi cổng (mặc định 8001)
- `DISPLAY_W` / `DISPLAY_H` — kích thước màn hình (mặc định 240×240)
- `JPEG_QUALITY` — chất lượng nén JPEG (mặc định 85)
- `HTTP_TIMEOUT` — thời gian chờ tải mỗi ảnh

---

## Khắc phục sự cố

| Vấn đề | Cách xử lý |
|--------|-----------|
| `/health` không truy cập được | Kiểm tra firewall Pi, đảm bảo cùng mạng WiFi với robot |
| Tìm ảnh không ra | Cài lại `pip install ddgs`; thử query tiếng Anh |
| Robot không hiển thị ảnh | Kiểm tra robot đã trỏ đúng IP:8001 chưa; xem `journalctl -u minizimg -f` |
| Ảnh méo/lệch | Server đã letterbox 240×240; nếu vẫn lỗi, kiểm tra log decode JPEG trên robot |
| `ModuleNotFoundError: ddgs` | `source venv/bin/activate && pip install ddgs` |
