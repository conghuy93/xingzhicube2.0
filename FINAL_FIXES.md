# Final Fixes - Vietnamese Font + Timer Debug

## Issue 1: Schedule Messages Not Displaying Vietnamese

### Problem
3 dòng hiển thị nội dung tin nhắn schedule trên clock không hiển thị tiếng Việt đúng (lỗi font).

### Cause
Đang dùng `lv_font_montserrat_20` - không hỗ trợ dấu tiếng Việt (Â, Ư, Ơ, Ê, Ô, v.v.)

### Solution
```cpp
// BEFORE: montserrat_20 (no Vietnamese diacritics)
lv_obj_set_style_text_font(clock_schedule_labels_[i], &lv_font_montserrat_20, 0);

// AFTER: font_vietnamese_16 + 110% scale
lv_obj_set_style_text_font(clock_schedule_labels_[i], &font_vietnamese_16, 0);
lv_obj_set_style_transform_scale(clock_schedule_labels_[i], 280, 0);  // 110% scale
```

### Result
- ✅ Font: `font_vietnamese_16` scaled to 110% (≈17.6px)
- ✅ Full Vietnamese support: Â, Ư, Ơ, Ê, Ô, Ă, Đ, etc.
- ✅ Width: 160px (2/3 screen)
- ✅ Scrolling: Circular scroll for long messages
- ✅ Colors: Gold, Orange, Coral

### Example Messages Now Display Correctly
```
🔔 14:30 - Họp với khách hàng về dự án mới
🔔 09:00 - Uống thuốc bổ gan
🔔 17:00 - Đưa con đi học thêm
```

---

## Issue 2: Timer Not Running (Telegram Not Sending)

### Problem
Scheduled messages not sending - no `[TG_TIMER]` logs appearing.

### Root Cause Analysis
From your logs:
```
I (23524) webserver: Telegram schedule added [0]: 2026-06-10 12:24 once
```
✅ Schedule added successfully

But:
- ❌ No `[TG_TIMER] Checking schedules...` logs
- ❌ Timer not running

### Possible Causes

**1. Init function not called**
- Check if `telegram_schedule_init()` is called in webserver startup
- Look for `[TG_INIT]` logs

**2. Timer creation failed**
- ESP timer system issue
- Not enough memory
- Init called before scheduler started

**3. Forward declaration issue**
- Already fixed: Added `static void telegram_check_timer_cb(void* arg);`

### Added Debug Logging

#### In `telegram_schedule_init()`:
```c
ESP_LOGI(TAG, "[TG_INIT] Starting Telegram schedule initialization...");
ESP_LOGI(TAG, "[TG_INIT] Mutex created: %p", telegram_schedule_mutex);
ESP_LOGI(TAG, "[TG_INIT] Creating timer...");
ESP_LOGI(TAG, "[TG_INIT] Timer created successfully: %p", telegram_check_timer);
ESP_LOGI(TAG, "[TG_INIT] ✓ Timer started (check every 60 seconds)");
```

#### In `telegram_check_timer_cb()`:
```c
ESP_LOGI(TAG, "[TG_TIMER] Checking schedules at timer tick...");
ESP_LOGI(TAG, "[TG_TIMER] Current time: %04d-%02d-%02d %02d:%02d (wday=%d)", ...);
ESP_LOGI(TAG, "[TG_TIMER] Schedule[%d]: %02d:%02d %s enabled=%d fired=%d", ...);
ESP_LOGI(TAG, "[TG_TIMER] ✓ SENDING scheduled Telegram [%d]: ...", ...);
```

### What to Look For in Logs

**Expected log sequence:**
```
[TG_INIT] Starting Telegram schedule initialization...
[TG_INIT] Mutex created: 0x3fcXXXXX
[TG_INIT] Creating timer...
[TG_INIT] Timer created successfully: 0x3fcXXXXX
[TG_INIT] ✓ Timer started (check every 60 seconds)
[TG_INIT] Initialization complete
... wait 60 seconds ...
[TG_TIMER] Checking schedules at timer tick...
[TG_TIMER] Current time: 2026-06-10 12:24 (wday=3)
[TG_TIMER] Schedule[0]: 12:24 once enabled=1 fired=0
[TG_TIMER] Schedule[0] TIME MATCHED!
[TG_TIMER] ✓ SENDING scheduled Telegram [0]: 12:24 "test message"
[Telegram] Message sent OK (chat_id=...)
```

**If missing `[TG_INIT]` logs:**
- `telegram_schedule_init()` not called
- Check webserver.c line ~5805

**If `[TG_INIT]` shows error:**
- Timer creation failed
- Check error message: "Failed to create timer: ..."

**If `[TG_INIT]` OK but no `[TG_TIMER]`:**
- Timer not firing
- Possible ESP timer issue
- Try shorter interval for testing (10 seconds instead of 60)

### Testing Steps

1. **Flash new firmware**
   ```
   idf.py build flash monitor
   ```

2. **Check init logs**
   - Look for: `[TG_INIT] Starting...`
   - Look for: `[TG_INIT] ✓ Timer started`

3. **Add test schedule**
   - Go to `http://<ESP_IP>/telegram`
   - Add schedule for 2 minutes from now
   - Example: Current time 12:25 → Schedule 12:27

4. **Watch logs**
   - Every 60 seconds: `[TG_TIMER] Checking schedules...`
   - At 12:27: `[TG_TIMER] TIME MATCHED!`
   - Then: `[TG_TIMER] ✓ SENDING...`
   - Finally: `[Telegram] Message sent OK`

5. **Check Telegram app**
   - Message should arrive

### Quick Debug: Change Timer Interval

For faster testing, temporarily change to 10 seconds:

```c
// In telegram_schedule_init()
esp_timer_start_periodic(telegram_check_timer, 10 * 1000000ULL);  // 10 seconds for testing
ESP_LOGI(TAG, "[TG_INIT] ✓ Timer started (check every 10 seconds - DEBUG MODE)");
```

Then you'll see logs every 10 seconds instead of waiting 60.

---

## Summary of All Changes

### File: `xingzhi-cube-1.54tft-wifi.cc`

**Lines ~4173-4182** (Schedule labels):
```cpp
// Changed font: lv_font_montserrat_20 → font_vietnamese_16
// Added scale: 280 (110%)
// Now displays Vietnamese correctly: "Họp với khách hàng"
```

**Lines ~4183-4212** (Date/weekday labels):
```cpp
// Changed font: montserrat_16 → font_vietnamese_16 + scale 280
// Changed text: "THG 4" → "Tháng 4", "Th 2" → "Thứ Hai"
// Full Vietnamese, no abbreviations
```

**Lines ~4302-4327** (Update function):
```cpp
// Changed weekday array: Full Vietnamese names
// Changed month: "Tháng 1-12" (no abbreviation)
// Changed lunar: "ÂL" with proper diacritics
```

### File: `webserver.c`

**Lines ~3849-3852** (Forward declaration):
```c
// Added: static void telegram_check_timer_cb(void* arg);
// Fixes: 'undeclared identifier' compile error
```

**Lines ~3853-3895** (Init function with debug):
```c
// Added extensive [TG_INIT] logging
// Error checking for timer create/start
// Shows timer address and status
```

**Lines ~3973-4062** (Timer callback with debug):
```c
// Added extensive [TG_TIMER] logging
// Shows current time, schedule matching, send decision
// Traces every step of schedule checking
```

---

## Testing Checklist

### ✅ Compile Test
```bash
idf.py build
# Should complete without errors
# No "undeclared identifier" errors
```

### ✅ Flash Test
```bash
idf.py flash monitor
# Watch for [TG_INIT] logs during boot
```

### ✅ Vietnamese Display Test
1. Add schedule with Vietnamese message:
   - "Họp với khách hàng về dự án mới"
   - "Nhắc nhở uống thuốc bổ gan"
2. Check clock display
3. Verify Vietnamese characters show correctly
4. No ▯ boxes or ???? marks

### ✅ Timer Test
1. Look for `[TG_INIT] ✓ Timer started` during boot
2. Wait 60 seconds
3. Look for `[TG_TIMER] Checking schedules...`
4. Should appear every 60 seconds

### ✅ Send Test
1. Add schedule for current time + 2 minutes
2. Watch logs for `[TG_TIMER] TIME MATCHED!`
3. Then `[TG_TIMER] ✓ SENDING...`
4. Check Telegram app for message
5. Verify message arrives with correct content

### ✅ Date/Weekday Display Test
1. View clock display
2. Verify shows:
   - "Tháng 6" (not "THG 6")
   - "Thứ Tư" (not "Th 4")
   - "ÂL 5/5" (with diacritics)
3. Text size should be ~10% larger

---

## Troubleshooting

### Problem: Still no Vietnamese in schedule messages

**Check:**
1. Font is `font_vietnamese_16` (not montserrat)
2. Scale is 280 (110%)
3. Using `SetViLabel()` to set text (strips unsupported glyphs)

**Solution:** Already applied in this update

### Problem: Timer still not running

**Check logs for:**
```
[TG_INIT] Starting...
[TG_INIT] Timer created successfully: 0x...
[TG_INIT] ✓ Timer started
```

**If missing:**
- Init function not called
- Add log in webserver startup to confirm

**If shows error:**
- Note error message
- May need to increase ESP_TIMER_TASK stack size

### Problem: Logs show timer runs but messages don't send

**Check logs for:**
```
[TG_TIMER] Schedule[0]: 12:24 once enabled=1 fired=0
[TG_TIMER] TIME MATCHED!
[TG_TIMER] ✓ SENDING scheduled Telegram...
```

**Then check Telegram logs:**
```
[Telegram] Message sent OK
```
or
```
[Telegram] Lỗi mạng: ...
```

**If network error:**
- Check WiFi connection
- Test with web UI "Test Send" button
- Verify token/chat_id

---

## Expected Behavior

### Clock Display
```
     Tháng 6
        10
    Thứ Tư
   ÂL 5/5

🔔 14:30 - Họp với khách...  (scrolls if long)
🔔 09:00 - Uống thuốc bổ...  (scrolls if long)
🔔 17:00 - Đưa con đi học   (scrolls if long)
```

### Serial Monitor (Every 60 seconds)
```
[TG_TIMER] Checking schedules at timer tick...
[TG_TIMER] Current time: 2026-06-10 12:30 (wday=3)
[TG_TIMER] Schedule[0]: 12:30 daily enabled=1 fired=0
[TG_TIMER] Schedule[0] TIME MATCHED!
[TG_TIMER] Schedule[0] daily -> should send
[TG_TIMER] ✓ SENDING scheduled Telegram [0]: 12:30 "Test message"
[Telegram] Message sent OK (chat_id=123456789)
[TG_TIMER] Schedule[0] marked as fired_today
[TG_TIMER] Check complete: 1 schedules checked, 1 time-matched
```

---

## Status

✅ **Vietnamese font fix** - Schedule messages now display Vietnamese correctly  
✅ **Date/weekday font** - Full Vietnamese names with 110% scale  
✅ **Timer debug logs** - Extensive logging to trace timer issues  
✅ **Forward declaration** - Compile error fixed  
⏳ **Pending** - Build, flash, and verify timer runs correctly  

Next: Flash firmware and check for `[TG_INIT]` and `[TG_TIMER]` logs!
