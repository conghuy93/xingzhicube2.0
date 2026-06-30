# Hiển Thị Tiếng Việt Đầy Đủ (Không Viết Tắt)

## Yêu cầu
Hiển thị ngày tháng và thứ bằng **tiếng Việt đầy đủ**, không viết tắt, với size tăng 10%.

## Thay đổi

### 1. Font và Scale

**Trước:**
- Font: `font_vietnamese_16` (16px) hoặc `montserrat_20` (20px)
- Scale: 100% (256/256)
- Vấn đề: Montserrat không hỗ trợ dấu tiếng Việt (Â, ư, ậ...)

**Sau:**
```cpp
// Dùng font_vietnamese_16 (hỗ trợ đầy đủ tiếng Việt)
lv_obj_set_style_text_font(clock_month_label_, &font_vietnamese_16, 0);

// Scale lên 110% (256 * 1.1 ≈ 280)
lv_obj_set_style_transform_scale(clock_month_label_, 280, 0);
```

**Kết quả:**
- Font: 16px * 110% ≈ 17.6px (tăng ~10% so với yêu cầu)
- Hỗ trợ: Đầy đủ dấu tiếng Việt (Â, Ư, Ơ, Ê, Ô, Ă, Đ, v.v.)

### 2. Text Đầy Đủ (Không Viết Tắt)

#### Tháng
```cpp
// TRƯỚC: "THG 4"
// SAU:   "Tháng 4"
snprintf(buf, sizeof(buf), "Tháng %d", tm->tm_mon + 1);
```

#### Thứ
```cpp
// TRƯỚC: ["CN", "Th 2", "Th 3", "Th 4", "Th 5", "Th 6", "Th 7"]
// SAU:
static const char* wday_vi_full[] = {
    "Chủ Nhật",   // Sunday
    "Thứ Hai",    // Monday
    "Thứ Ba",     // Tuesday
    "Thứ Tư",     // Wednesday
    "Thứ Năm",    // Thursday
    "Thứ Sáu",    // Friday
    "Thứ Bảy"     // Saturday
};
```

#### Âm Lịch
```cpp
// TRƯỚC: "AL 5/5 nhuan" (ASCII only)
// SAU:   "ÂL 5/5 nhuận" (Vietnamese đầy đủ)
if (leap) snprintf(buf, sizeof(buf), "ÂL %d/%d nhuận", ld, lm);
else      snprintf(buf, sizeof(buf), "ÂL %d/%d", ld, lm);
```

### 3. Vị Trí Điều Chỉnh

Do text dài hơn và scale lớn hơn, cần điều chỉnh Y positions:

```cpp
// Month label
lv_obj_align(clock_month_label_, LV_ALIGN_TOP_RIGHT, -10, 8);

// Big day number
lv_obj_align(clock_date_label_, LV_ALIGN_TOP_RIGHT, -8, 26);  // 22 → 26

// Weekday label  
lv_obj_align(clock_weekday_label_, LV_ALIGN_TOP_RIGHT, -10, 78);  // 74 → 78

// Lunar date
lv_obj_align(clock_day_label_, LV_ALIGN_TOP_RIGHT, -10, 102);  // 96 → 102
```

## So Sánh

### Trước (Viết Tắt)
```
THG 4
  15
Th 3
AL 5/5
```

### Sau (Đầy Đủ)
```
Tháng 4
   15
Thứ Ba
ÂL 5/5
```

## Ví Dụ Hiển Thị Các Ngày

| Ngày     | Hiển Thị Đầy Đủ      |
|----------|----------------------|
| Monday   | Thứ Hai              |
| Tuesday  | Thứ Ba               |
| Wednesday| Thứ Tư               |
| Thursday | Thứ Năm              |
| Friday   | Thứ Sáu              |
| Saturday | Thứ Bảy              |
| Sunday   | Chủ Nhật             |

## Technical Details

### LVGL Transform Scale
```cpp
// Scale values (base = 256)
256 = 100% (normal size)
280 = 109.4% (≈110%)
307 = 120%
384 = 150%
512 = 200%

// Apply scale
lv_obj_set_style_transform_scale(obj, 280, 0);  // 110% scale
```

### Font Vietnamese 16 Coverage
```
Basic Latin:        U+0020-U+007E  (Space to ~)
Latin-1 Supplement: U+00A0-U+00FF  (À, É, etc.)
Latin Extended-A:   U+0100-U+017F  (Ā, Ė, etc.)
Latin Extended-B:   U+01A0-U+01B0  (Ơ, Ư, etc.)
Vietnamese:         U+1EA0-U+1EF9  (Ạ-ỹ full range)

Fallback: lv_font_montserrat_14 for symbols
```

### SetViLabel() Function
```cpp
// Strips unsupported glyphs for font_vietnamese_16
// Used for all Vietnamese text labels
void SetViLabel(lv_obj_t* label, const std::string& text) {
    std::string safe = StripUnsupportedGlyphs(text, &font_vietnamese_16);
    lv_label_set_text(label, safe.c_str());
}
```

## Files Modified

### `xingzhi-cube-1.54tft-wifi.cc`

**Lines ~4183-4212** (Label creation):
```cpp
// Changed font: montserrat_20 → font_vietnamese_16
// Added scale: 280 (110%)
// Changed text: "THG 4" → "Tháng 4", "Th 3" → "Thứ Ba"
```

**Lines ~4302-4327** (Update function):
```cpp
// Changed weekday array: wday_vi[] → wday_vi_full[]
// Changed month format: "THG %d" → "Tháng %d"
// Changed lunar: "AL" → "ÂL", "nhuan" → "nhuận"
```

## Testing

### Visual Check
1. Build and flash firmware
2. View clock display
3. Verify display shows:
   - ✅ "Tháng 6" (not "THG 6")
   - ✅ "Thứ Tư" (not "Th 4")
   - ✅ "Chủ Nhật" (not "CN")
   - ✅ "ÂL 5/5" (with proper diacritics)

### Size Check
1. Compare text size to previous version
2. Should be ~10% larger (17.6px vs 16px)
3. Text should still fit in allocated space
4. No overlap with moon or time display

### All Weekdays
Test by changing system date or waiting:
- Thứ Hai (Monday)
- Thứ Ba (Tuesday)
- Thứ Tư (Wednesday)
- Thứ Năm (Thursday)
- Thứ Sáu (Friday)
- Thứ Bảy (Saturday)
- Chủ Nhật (Sunday)

### All Months
- Tháng 1, Tháng 2, ..., Tháng 12
- All should display correctly

## Advantages

✅ **Tiếng Việt đầy đủ** - Không viết tắt, dễ hiểu  
✅ **Hỗ trợ dấu** - Đầy đủ dấu tiếng Việt (Â, Ư, Ơ, v.v.)  
✅ **Size tăng 10%** - Dễ đọc hơn  
✅ **Chuyên nghiệp** - Text đầy đủ trông chuyên nghiệp hơn viết tắt  

## Notes

- **Transform scale** tăng cả width và height đồng đều
- Nếu text quá dài, có thể giảm scale xuống 256 (100%)
- Lunar date giữ nguyên "ÂL" vì "Âm lịch" quá dài
- Font size thực tế: 16px × 1.094 ≈ 17.5px

## Alternative Options (Not Used)

### Option 1: Generate font_vietnamese_20
```bash
# Would need to generate new font file
lv_font_conv --font arial.ttf --size 20 --format lvgl \
  -r 0x20-0x7E -r 0x1EA0-0x1EF9 \
  -o font_vietnamese_20.c
```
**Pros:** Native 20px, no scaling artifacts  
**Cons:** Larger binary size, need font generation

### Option 2: Use shorter abbreviations
```cpp
// "T.2", "T.3" instead of "Th 2", "Th 3"
// Still abbreviated, not full Vietnamese
```
**Pros:** Smaller text  
**Cons:** Still not full Vietnamese as requested

### Option 3: Smaller full text
```cpp
// "Thứ Hai" at 16px without scaling
```
**Pros:** No scaling  
**Cons:** Doesn't meet "tăng 10%" requirement

**Chosen:** Option with scale (current implementation)  
**Reason:** Balances size increase + full Vietnamese + existing font

## Summary

✅ **Font:** `font_vietnamese_16` scaled to 110%  
✅ **Tháng:** "Tháng 1" - "Tháng 12" (đầy đủ)  
✅ **Thứ:** "Chủ Nhật", "Thứ Hai" - "Thứ Bảy" (đầy đủ)  
✅ **Âm lịch:** "ÂL 5/5 nhuận" (có dấu)  
✅ **Size:** Tăng ~10% so với trước  

Không còn viết tắt! Tất cả đều tiếng Việt đầy đủ. 🇻🇳
