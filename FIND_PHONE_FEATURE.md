# Tính năng Tìm Điện Thoại (Find Phone)

## Mô tả
Tính năng này cho phép bạn dễ dàng tìm điện thoại của mình thông qua thiết bị XingZhi Dog bằng cách gửi thông báo Telegram với âm thanh.

## Cách sử dụng

### 1. Cấu hình Telegram Bot
Trước tiên, bạn cần cấu hình Telegram bot:

1. Truy cập `http://<IP_thiết_bị>/telegram` từ trình duyệt
2. Nhập **Bot Token** (lấy từ @BotFather trên Telegram)
3. Nhập **Chat ID** (ID của bạn, lấy từ @userinfobot)
4. Lưu cấu hình

### 2. Kích hoạt tính năng
Có 2 cách để kích hoạt tìm điện thoại:

#### Cách 1: Từ Menu App
1. Nhấn giữ nút **BOOT** để mở menu ứng dụng
2. Dùng nút **Vol+/Vol-** để chọn "Tìm điện thoại"
3. Nhấn **BOOT** để xác nhận

#### Cách 2: Từ Web Interface (nếu có)
- Truy cập trang web điều khiển robot và nhấn nút "Find Phone"

## Chức năng

Khi được kích hoạt, thiết bị sẽ:

1. ✅ Hiển thị thông báo "Đang tìm điện thoại..." trên màn hình
2. ✅ Gửi tin nhắn Telegram đến điện thoại với:
   - Icon 🔊📱 nổi bật
   - Thông báo "TÌM ĐIỆN THOẠI!"
   - Thời gian gửi (HH:MM:SS DD/MM/YYYY)
3. ✅ Phát âm thanh cảnh báo từ SD card (nếu có file alert.mp3, beep.mp3 hoặc notification.mp3)

## File âm thanh tùy chọn

Bạn có thể đặt các file âm thanh sau vào thẻ SD để tăng hiệu quả:
- `/sdcard/alert.mp3` - ưu tiên đầu tiên
- `/sdcard/beep.mp3` - ưu tiên thứ 2
- `/sdcard/notification.mp3` - ưu tiên thứ 3

## Lưu ý

- ⚠️ Điện thoại cần có kết nối internet để nhận tin nhắn Telegram
- ⚠️ Cần cấu hình Telegram bot trước khi sử dụng tính năng
- ⚠️ Đảm bảo điện thoại đã bật thông báo cho ứng dụng Telegram
- 💡 Nên bật âm thanh thông báo cho Telegram để dễ tìm hơn

## Khắc phục sự cố

### Không nhận được tin nhắn?
1. Kiểm tra kết nối WiFi của thiết bị
2. Kiểm tra Bot Token và Chat ID đã đúng chưa
3. Đảm bảo đã bắt đầu chat với bot trên Telegram (/start)
4. Kiểm tra điện thoại có kết nối internet không

### Không có âm thanh?
- Đặt file âm thanh alert.mp3/beep.mp3 vào thẻ SD card
- Kiểm tra loa của thiết bị hoạt động bình thường

## Thông tin kỹ thuật

**File code:**
- `xingzhi-cube-1.54tft-wifi.cc` - Chức năng chính
- `telegram_sender.cc` - API gửi Telegram

**Hàm chính:**
- `TriggerFindPhone()` - Kích hoạt tính năng
- `TelegramSend()` - Gửi tin nhắn Telegram

**Menu icon:** 📞 LV_SYMBOL_CALL (màu cam đỏ 0xFF5733)
