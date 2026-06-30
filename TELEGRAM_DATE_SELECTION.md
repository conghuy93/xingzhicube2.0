# Telegram Schedule Date Selection Feature

## Overview
Added date selection functionality to Telegram scheduled messages. Users can now specify a specific date (year, month, day) for one-time scheduled messages.

## Changes Made

### 1. Backend Structure (`webserver.c`)

#### Updated `telegram_schedule_t` struct
```c
typedef struct {
    bool used;
    bool enabled;
    int hour;            // 0-23
    int minute;          // 0-59
    char message[128];   // Message to send
    char repeat[16];     // "once", "daily", "weekday", "weekend"
    bool fired_today;    // For "once" schedules
    int year;            // 0 = any year (for recurring schedules)
    int month;           // 1-12, 0 = any month (for recurring)
    int day;             // 1-31, 0 = any day (for recurring)
} telegram_schedule_t;
```

#### Updated `tg_schedule_add_handler()`
- Now parses `year`, `month`, `day` from JSON request
- Validates date ranges (year: 2024-2099, month: 1-12, day: 1-31)
- Stores date fields in schedule struct
- Enhanced logging to show date when present

#### Updated `telegram_get_schedules()`
- For one-time schedules with date specified:
  - Checks if schedule date is in the future (future year/month/day)
  - Checks if schedule date is today and time hasn't passed
  - Only shows schedules that haven't fired today
- For one-time schedules without date:
  - Treats as "today" (legacy behavior)
- For recurring schedules:
  - Ignores date fields (year=0, month=0, day=0)

#### Updated `tg_schedule_list_handler()`
- Added `year`, `month`, `day` fields to JSON response
- Frontend can now display date information

### 2. Frontend Updates (`telegram_web.h`)

#### Updated form
- Date input field already existed: `<input id="sched_date" type="date">`
- Hint text explains usage: "Bỏ trống = hôm nay. Chỉ dùng cho lặp lại 'Một lần'"

#### Updated `addSchedule()` function
```javascript
// Parse date if provided (only for "once" repeat mode)
let year = 0, month = 0, day = 0;
if (dateInput && repeat === 'once') {
  const d = new Date(dateInput);
  year = d.getFullYear();
  month = d.getMonth() + 1;
  day = d.getDate();
} else if (!dateInput && repeat === 'once') {
  // No date = today
  const now = new Date();
  year = now.getFullYear();
  month = now.getMonth() + 1;
  day = now.getDate();
}
```
- Sends `year`, `month`, `day` to backend
- Clears date input after successful add

#### Updated `loadSchedules()` function
- Displays date in schedule list when present
- Format: `📅 YYYY-MM-DD` in blue color
- Only shows date for one-time schedules with date specified

## Behavior

### One-time schedules with date
- User specifies: `2026-06-15 14:30` with message "Meeting"
- Will appear on clock display on 2026-06-15 when time approaches
- Will NOT appear on other days
- After time passes or fired, will not show again

### One-time schedules without date
- User specifies: `14:30` with message "Reminder" (no date selected)
- System treats as today's date
- Will show on clock if time hasn't passed today
- Legacy behavior maintained for existing schedules

### Recurring schedules
- Date field ignored (year=0, month=0, day=0)
- Shows every matching day based on repeat type:
  - `daily`: Every day
  - `weekday`: Monday-Friday
  - `weekend`: Saturday-Sunday

## UI Flow

1. User selects repeat mode:
   - If "Một lần" (once): Date picker is relevant
   - If recurring: Date picker ignored

2. User optionally selects date:
   - Empty = today (for one-time only)
   - Specified = that specific date

3. Schedule shows in list with date badge if specified

4. Clock display shows schedules based on date logic

## Testing Scenarios

✓ One-time schedule for tomorrow → Should show tomorrow, not today
✓ One-time schedule for today later time → Should show today
✓ One-time schedule for yesterday → Should NOT show
✓ One-time schedule without date → Should show today only
✓ Recurring daily schedule → Should show every day
✓ Date field with recurring schedule → Should be ignored

## Files Modified

1. `c:\Users\congh\Documents\xingzhidog2-43\xingzhidog2-43b\main\boards\xingzhi-cube-1.54tft-wifi\webserver.c`
   - Lines ~3820-3920: struct definition
   - Lines ~4596-4830: handlers (add, list, toggle, delete)
   - Lines ~3870-3930: `telegram_get_schedules()` function

2. `c:\Users\congh\Documents\xingzhidog2-43\xingzhidog2-43b\main\boards\xingzhi-cube-1.54tft-wifi\telegram_web.h`
   - Lines ~50-70: HTML form (already had date input)
   - Lines ~125-150: `addSchedule()` function
   - Lines ~150-200: `loadSchedules()` function

## Next Steps

Build and test the firmware to verify:
1. Date selection works correctly
2. Schedule display logic filters by date properly
3. Clock display shows correct schedules
4. NVS storage/retrieval includes date fields

## Status

✅ COMPLETED - All code changes implemented
⏳ PENDING - Build and hardware testing
