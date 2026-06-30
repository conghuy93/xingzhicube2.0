# Music Player System Sound Filter

## Problem
Music player app scans and plays ALL .mp3 files on SD card, including system sound files like `dance.mp3`, `1.mp3`, `2.mp3`, etc. This affects the music listening experience.

## Solution
Added filter to exclude system sound files from music player playlist.

## Changes Made

### Files Modified
1. `main/boards/xingzhi-cube-1.54tft-wifi/mp3_player.cc`
2. `main/boards/xiaozhi-ai-iot-vietnam-lcd-2.8/mp3_player.cc`

### Code Change

**Function:** `Mp3Player::ScanDirectoryRecursive()`

**Before:**
```cpp
if (ext == ".mp3") {
    ESP_LOGI(TAG, "Found audio file: %s", full_path.c_str());
    playlist_.push_back(full_path);
}
```

**After:**
```cpp
if (ext == ".mp3") {
    // Skip system sound files
    static const char* system_files[] = {
        "dance.mp3", "1.mp3", "2.mp3", "3.mp3", "4.mp3", "5.mp3",
        "6.mp3", "7.mp3", "8.mp3", "9.mp3",
        "alert.mp3", "beep.mp3", "notification.mp3", "pomodoro.mp3",
        nullptr
    };
    
    bool is_system_file = false;
    for (int i = 0; system_files[i] != nullptr; i++) {
        if (name == system_files[i]) {
            is_system_file = true;
            ESP_LOGD(TAG, "Skipping system sound: %s", name.c_str());
            break;
        }
    }
    
    if (!is_system_file) {
        ESP_LOGI(TAG, "Found audio file: %s", full_path.c_str());
        playlist_.push_back(full_path);
    }
}
```

## System Sound Files (Filtered)

### Background Music
- `dance.mp3` - Used for dance actions
- `1.mp3` - Background music 1
- `2.mp3` - Background music 2
- `3.mp3` - Background music 3
- `4.mp3` - Background music 4
- `5.mp3` - Background music 5
- `6.mp3` - Background music 6
- `7.mp3` - Background music 7
- `8.mp3` - Background music 8
- `9.mp3` - Background music 9

### System Alerts
- `alert.mp3` - Generic alert sound
- `beep.mp3` - Beep notification
- `notification.mp3` - Notification sound
- `pomodoro.mp3` - Pomodoro timer end sound

## Usage Locations

These files are used by:

### 1. `otto_controller.cc`
```cpp
BgPlayer_Play("/sdcard/dance.mp3");  // Dance actions
BgPlayer_Play("/sdcard/1.mp3");      // Touch gestures
```

### 2. `xingzhi-cube-1.54tft-wifi.cc`
```cpp
mp3_player_->Play("/sdcard/pomodoro.mp3");  // Pomodoro end
mp3_player_->Play("/sdcard/alert.mp3");      // Alerts
```

### 3. Touch Controls
- Touch action 5: `/sdcard/1.mp3`
- Touch action 6: `/sdcard/2.mp3`
- Touch action 7: `/sdcard/9.mp3`

## Benefits

✅ **Clean playlist** - Only user music files shown  
✅ **Better UX** - System sounds don't interrupt music playback  
✅ **No confusion** - Users won't accidentally select system sounds  
✅ **Still functional** - System sounds still work when triggered by code  

## Behavior

### Before Filter
```
SD Card MP3 files:
├── dance.mp3          ← Added to playlist ❌
├── 1.mp3              ← Added to playlist ❌
├── 2.mp3              ← Added to playlist ❌
├── My Song.mp3        ← Added to playlist ✓
└── Music/
    └── Favorite.mp3   ← Added to playlist ✓

Playlist: 5 files (includes system sounds)
```

### After Filter
```
SD Card MP3 files:
├── dance.mp3          ← Skipped (system file)
├── 1.mp3              ← Skipped (system file)
├── 2.mp3              ← Skipped (system file)
├── My Song.mp3        ← Added to playlist ✓
└── Music/
    └── Favorite.mp3   ← Added to playlist ✓

Playlist: 2 files (only user music)
```

## Logs

### Before
```
I (xxxx) Mp3Player: Found audio file: /sdcard/dance.mp3
I (xxxx) Mp3Player: Found audio file: /sdcard/1.mp3
I (xxxx) Mp3Player: Found audio file: /sdcard/2.mp3
I (xxxx) Mp3Player: Found audio file: /sdcard/My Song.mp3
```

### After
```
D (xxxx) Mp3Player: Skipping system sound: dance.mp3
D (xxxx) Mp3Player: Skipping system sound: 1.mp3
D (xxxx) Mp3Player: Skipping system sound: 2.mp3
I (xxxx) Mp3Player: Found audio file: /sdcard/My Song.mp3
```

## Testing

1. **Add system files to SD card:**
   ```
   /sdcard/dance.mp3
   /sdcard/1.mp3
   /sdcard/2.mp3
   /sdcard/My Music.mp3
   ```

2. **Open music player app**
   - Should show only "My Music.mp3"
   - System files not visible

3. **Test system sounds still work:**
   - Trigger dance action → `dance.mp3` plays
   - Touch gesture 5 → `1.mp3` plays
   - Pomodoro ends → `pomodoro.mp3` plays

4. **Verify logs:**
   ```bash
   idf.py monitor | grep "Mp3Player"
   ```
   - Look for: "Skipping system sound: ..."

## Adding More System Files

To add more files to the filter list:

```cpp
static const char* system_files[] = {
    "dance.mp3", "1.mp3", "2.mp3",  // ... existing ...
    "system.mp3",        // ← Add new system file
    "internal.mp3",      // ← Add another
    nullptr              // Keep nullptr at end
};
```

## Edge Cases

### Case 1: User file named "dance.mp3" in subfolder
```
/sdcard/Music/dance.mp3  ← NOT filtered (different path)
/sdcard/dance.mp3        ← Filtered (exact match)
```

Filter only checks **filename**, not full path. Files in subfolders are OK.

### Case 2: Case sensitivity
```
DANCE.MP3  ← NOT filtered (uppercase)
dance.mp3  ← Filtered
Dance.mp3  ← NOT filtered (mixed case)
```

Filter is **case-sensitive**. Only exact lowercase match is filtered.

If you want case-insensitive matching, change to:
```cpp
std::string name_lower = name;
for (auto& c : name_lower) c = tolower(c);
if (name_lower == system_files[i]) {
    is_system_file = true;
    break;
}
```

### Case 3: Numeric files
```
1.mp3  ← Filtered
10.mp3 ← NOT filtered (not in list)
01.mp3 ← NOT filtered (not in list)
```

Only `1.mp3` through `9.mp3` are filtered. If you need `10.mp3`, add it to the list.

## Alternative Approaches (Not Used)

### Option 1: Subfolder separation
```
/sdcard/Music/        ← User music
/sdcard/System/       ← System sounds
```
**Pros:** Clear separation  
**Cons:** Requires SD card reorganization

### Option 2: Prefix filtering
```
sys_dance.mp3
sys_alert.mp3
```
**Pros:** Easy to identify  
**Cons:** Requires renaming all system files

### Option 3: Hidden files
```
.dance.mp3
._1.mp3
```
**Pros:** Standard Unix convention  
**Cons:** FAT32 doesn't really hide files

**Chosen:** Explicit filename filter list (current implementation)  
**Reason:** No SD card changes needed, clear and maintainable

## Maintenance

When adding new system sounds, update the filter list in:
- `xingzhi-cube-1.54tft-wifi/mp3_player.cc`
- `xiaozhi-ai-iot-vietnam-lcd-2.8/mp3_player.cc`

Keep both files synchronized!

## Status

✅ COMPLETED - Filter implemented in both board variants  
⏳ PENDING - Build and test on hardware  

## Summary

Music player now excludes system sound files from playlist, providing a clean music listening experience while keeping system sounds functional for their intended purposes.
