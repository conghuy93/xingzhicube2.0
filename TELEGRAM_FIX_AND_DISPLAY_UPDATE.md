# Telegram Schedule Fix + Display Size Update

## Changes Made

### 1. ✅ Added Debug Logging for Telegram Send Issue

**File:** `webserver.c`  
**Function:** `telegram_check_timer_cb()`

#### Added Extensive Logging:
```c
ESP_LOGI(TAG, "[TG_TIMER] Checking schedules at timer tick...");
ESP_LOGI(TAG, "[TG_TIMER] Current time: %04d-%02d-%02d %02d:%02d (wday=%d)", ...);
ESP_LOGI(TAG, "[TG_TIMER] Schedule[%d]: %02d:%02d %s enabled=%d fired=%d", ...);
ESP_LOGI(TAG, "[TG_TIMER] ✓ SENDING scheduled Telegram [%d]: %02d:%02d \"%s\"", ...);
```

#### What to Check in Logs:

1. **Timer Running?**
   - Look for: `[TG_TIMER] Checking schedules at timer tick...`
   - Should appear every 60 seconds
   - If missing → Timer not started (check init)

2. **Current Time Correct?**
   - Look for: `[TG_TIMER] Current time: 2026-06-10 HH:MM`
   - Verify time/date matches system
   - If wrong → NTP sync issue

3. **Schedules Loaded?**
   - Look for: `[TG_TIMER] Schedule[0]: 14:30 daily enabled=1 fired=0`
   - Verify hour/minute match what you set in web UI
   - If missing → Schedule not saved to NVS

4. **Time Matching?**
   - Look for: `[TG_TIMER] Schedule[0] TIME MATCHED!`
   - Should appear when current time = scheduled time
   - If missing → Time comparison logic issue

5. **Should Send Decision?**
   - Look for: `[TG_TIMER] Schedule[0] daily -> should send`
   - Or: `[TG_TIMER] Schedule[0] should_send=false`
   - Shows why schedule did/didn't trigger

6. **Actually Sending?**
   - Look for: `[TG_TIMER] ✓ SENDING scheduled Telegram [0]: 14:30 "message"`
   - Then: `[Telegram] Message sent OK` or error from TelegramSend_FromC
   - If "SENDING" but no "sent OK" → Network/Telegram API issue

#### Common Issues and Solutions:

**Issue 1: Timer never runs**
- Symptom: No `[TG_TIMER]` logs at all
- Cause: `telegram_schedule_init()` not called
- Fix: Verify `telegram_schedule_init()` is called in webserver startup

**Issue 2: Time not matching**
- Symptom: `[TG_TIMER] Schedule[0] time not match (want 14:30, now 14:31)`
- Cause: Timer checks every 60 seconds, might miss exact minute
- Fix: Already handled - checks during entire minute (14:30:00 - 14:30:59)

**Issue 3: Date not matching (for "once" schedules)**
- Symptom: `[TG_TIMER] Schedule[0] checking date: 2026-06-11 vs today 2026-06-10`
- Cause: Date mismatch
- Fix: Verify date in web UI, check NTP time sync

**Issue 4: Already fired**
- Symptom: `[TG_TIMER] Schedule[0] once (no date), fired=1`
- Cause: `fired_today` flag already set
- Fix: Wait until midnight (flag resets) or delete/re-add schedule

**Issue 5: Telegram send fails**
- Symptom: `[TG_TIMER] ✓ SENDING...` but then `[Telegram] Lỗi mạng...`
- Cause: Network issue, wrong token/chat_id, Telegram API down
- Fix: Test with web UI "Test Send" button first

### 2. ✅ Increased Date/Month/Weekday Font Size by 25%

**File:** `xingzhi-cube-1.54tft-wifi.cc`

#### Font Changes:
```cpp
// BEFORE: font_vietnamese_16 or lv_font_montserrat_16 (16px)
// AFTER:  lv_font_montserrat_20 (20px) = 25% larger

// Month label (THG 4)
lv_obj_set_style_text_font(clock_month_label_, &lv_font_montserrat_20, 0);

// Weekday label (Th 2, CN, etc.)
lv_obj_set_style_text_font(clock_weekday_label_, &lv_font_montserrat_20, 0);

// Lunar date label (AL 5/5)
lv_obj_set_style_text_font(clock_day_label_, &lv_font_montserrat_20, 0);
```

#### Position Adjustments:
```cpp
// Adjusted Y positions to accommodate larger text:
clock_date_label_     y: 22 → 24   (big day number)
clock_weekday_label_  y: 74 → 76   (weekday)
clock_day_label_      y: 96 → 100  (lunar date)
```

**Result:** Text is ~25% larger (20px vs 16px), easier to read

### 3. ✅ Vietnamese Display (Already Was Vietnamese)

#### Weekdays:
- Already Vietnamese: "CN", "Th 2", "Th 3", "Th 4", "Th 5", "Th 6", "Th 7"
- No change needed

#### Lunar Date:
- Changed from: `"ÂL %d/%d nhuận"` (Vietnamese diacritics)
- Changed to: `"AL %d/%d nhuan"` (ASCII only)
- **Reason:** `lv_font_montserrat_20` doesn't support "Â" and "ậ"
- Still understandable: "AL" = Âm lịch (Lunar), "nhuan" = nhuận (leap)

#### Month:
- Already Vietnamese: "THG 4" = Tháng 4
- No change needed

### Font Support Note:

**montserrat_20:**
- ✅ Supports: ASCII (A-Z, a-z, 0-9)
- ✅ Supports: Latin-1 (à, é, etc.)
- ✅ Supports: Vietnamese basic (Th, CN, THG)
- ❌ Does NOT support: Extended Vietnamese diacritics (Â, ậ, ư, etc.)

**If you need full Vietnamese:**
- Option 1: Generate `font_vietnamese_20` from Arial/Vietnamese font
- Option 2: Use ASCII approximations (AL instead of ÂL, nhuan instead of nhuận)
- Option 3: Use smaller `font_vietnamese_16` (current implementation before this change)

Current choice: **Option 2** (ASCII approximations) for larger, more readable text

## Testing Steps

### Test 1: Verify Timer Runs
```
1. Flash firmware
2. Open serial monitor
3. Wait 60 seconds
4. Look for: "[TG_TIMER] Checking schedules at timer tick..."
✓ Pass if log appears every 60 seconds
✗ Fail if no logs appear
```

### Test 2: Verify Schedule Loads
```
1. Add schedule via web UI (e.g., 14:30 daily "Test")
2. Reboot device
3. Wait for next timer tick (up to 60 seconds)
4. Look for: "[TG_TIMER] Schedule[0]: 14:30 daily enabled=1 fired=0"
✓ Pass if schedule info appears
✗ Fail if "0 schedules checked"
```

### Test 3: Verify Time Matching
```
1. Add schedule for 2 minutes from now
2. Wait for that minute
3. Look for: "[TG_TIMER] Schedule[0] TIME MATCHED!"
4. Look for: "[TG_TIMER] ✓ SENDING scheduled Telegram..."
5. Check Telegram app for message
✓ Pass if message arrives
✗ Fail if no message or error in logs
```

### Test 4: Verify Display Size Increase
```
1. View clock display
2. Compare weekday/month/lunar date text size
✓ Pass if noticeably larger than before
✓ Pass if "Th 2", "THG 6", "AL 5/5" visible and readable
✗ Fail if text same size or too small
```

### Test 5: Verify Vietnamese Display
```
1. View clock display on different weekdays
2. Check weekday shows: CN, Th 2, Th 3, Th 4, Th 5, Th 6, Th 7
3. Check month shows: THG 1, THG 2, ..., THG 12
4. Check lunar shows: AL 5/5 or AL 5/5 nhuan (leap)
✓ Pass if Vietnamese abbreviations display correctly
✗ Fail if shows English (Sun, Mon) or wrong language
```

## Files Modified

1. **`webserver.c`** (lines ~3972-4050)
   - Added extensive debug logging to `telegram_check_timer_cb()`
   - Shows every step of schedule checking and sending

2. **`xingzhi-cube-1.54tft-wifi.cc`** (lines ~4183-4206)
   - Changed font: `montserrat_16` → `montserrat_20` for month/weekday/lunar labels
   - Adjusted Y positions: 22→24, 74→76, 96→100

3. **`xingzhi-cube-1.54tft-wifi.cc`** (lines ~4302-4316)
   - Changed `SetViLabel()` → `lv_label_set_text()` (montserrat doesn't need Vietnamese font stripping)
   - Changed "ÂL" → "AL", "nhuận" → "nhuan" (ASCII only)

## Troubleshooting Guide

### Problem: Schedules Don't Send

1. **Check timer is running:**
   ```
   Serial log: "[TG_TIMER] Checking schedules at timer tick..."
   If missing → telegram_schedule_init() not called
   ```

2. **Check schedule exists:**
   ```
   Serial log: "[TG_TIMER] Schedule[0]: 14:30 daily enabled=1"
   If missing → Add schedule via web UI, check NVS save
   ```

3. **Check time matches:**
   ```
   Serial log: "[TG_TIMER] Schedule[0] TIME MATCHED!"
   If missing → Wait for exact minute, check NTP sync
   ```

4. **Check send executes:**
   ```
   Serial log: "[TG_TIMER] ✓ SENDING scheduled Telegram..."
   Then: "[Telegram] Message sent OK"
   If error → Check token/chat_id in /telegram config
   ```

5. **Check fired flag:**
   ```
   Serial log: "[TG_TIMER] Schedule[0] once (no date), fired=1"
   If fired=1 → Wait until tomorrow or delete/re-add
   ```

### Problem: Text Too Small or Wrong Font

1. **Verify font used:**
   ```cpp
   // Should be montserrat_20, not vietnamese_16
   lv_obj_set_style_text_font(clock_weekday_label_, &lv_font_montserrat_20, 0);
   ```

2. **Check compilation:**
   ```
   Build output should include: font_vietnamese_16.c, NOT generate new font
   montserrat fonts are built-in to LVGL
   ```

### Problem: Vietnamese Characters Missing (▯ boxes)

This is EXPECTED for extended diacritics with montserrat_20:
- "Â" → Shows as ▯ (missing glyph)
- "ậ" → Shows as ▯ (missing glyph)

**Solution:** Already handled by using ASCII:
- "ÂL" → "AL" (still understandable)
- "nhuận" → "nhuan" (phonetic spelling)

If you need full Vietnamese glyphs, must generate `font_vietnamese_20`.

## Summary

✅ **Added extensive debug logging** - Can now trace exactly why schedules send or don't send  
✅ **Increased font size 25%** - Month/weekday/lunar date now 20px instead of 16px  
✅ **Vietnamese display** - Already was Vietnamese, kept Vietnamese abbreviations  
✅ **ASCII fallback for diacritics** - "AL" instead of "ÂL" to support montserrat font  

**Next steps:**
1. Build and flash firmware
2. Monitor serial logs for `[TG_TIMER]` messages
3. Add test schedule for 2 minutes from now
4. Verify message sends
5. Check clock display for larger text

The debug logs will show EXACTLY where the problem is if messages still don't send!
