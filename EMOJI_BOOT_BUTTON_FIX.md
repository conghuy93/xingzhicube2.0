# Emoji Menu Boot Button Fix + Asset Name Update

## Changes Made

### 1. ✅ Fixed Boot Button to Open Emoji Menu

**Problem:**
- Pressing BOOT button when idle does NOT open emoji menu
- Only toggles chat state

**Solution:**
Added check for idle state to open emoji menu before toggling chat.

**Code Change:**

**File:** `xingzhi-cube-1.54tft-wifi.cc`  
**Function:** `InitializeButtons()` → `boot_button_.OnClick()`

```cpp
// BEFORE:
auto& app = Application::GetInstance();
if (app.GetDeviceState() == kDeviceStateStarting) {
    EnterWifiConfigMode();
    return;
}
app.ToggleChatState();

// AFTER:
auto& app = Application::GetInstance();
if (app.GetDeviceState() == kDeviceStateStarting) {
    EnterWifiConfigMode();
    return;
}

// When idle, BOOT button opens emoji selection menu
if (app.GetDeviceState() == kDeviceStateIdle) {
    ESP_LOGI(TAG, "Boot button: showing emoji menu");
    ShowEmojiSelection();
    return;
}

app.ToggleChatState();
```

**Behavior:**

| State | Before | After |
|-------|--------|-------|
| Starting | Enter WiFi config | Enter WiFi config ✓ |
| **Idle** | Toggle chat | **Open emoji menu** ✅ |
| Listening | Toggle chat | Toggle chat ✓ |
| Speaking | Toggle chat | Toggle chat ✓ |

---

### 2. ✅ Updated Default Asset Names

**Problem:**
Default asset names were:
```
1. "Asset 1"
2. "Chiba"     (typo? should be "shiba")
3. "Asset 3"
4. "Asset 4"
5. "Asset 5"
```

**Solution:**
Changed to meaningful names in correct order:

```cpp
// BEFORE:
const char* defaults[] = {"Asset 1", "Chiba", "Asset 3", "Asset 4", "Asset 5"};

// AFTER:
const char* defaults[] = {"mochi", "shiba", "shiba2", "japangirl", "robot"};
```

**New Default Order:**

| Slot | Name | Description |
|------|------|-------------|
| 1 | **mochi** | Mochi character |
| 2 | **shiba** | Shiba dog (original) |
| 3 | **shiba2** | Shiba dog variant 2 |
| 4 | **japangirl** | Japanese girl character |
| 5 | **robot** | Robot character |

---

## How It Works

### Boot Button Logic Flow

```
User presses BOOT button
    ↓
Check state
    ↓
┌───────────────────────────────┐
│ App Menu visible?             │ YES → Select menu item
└───────────────────────────────┘
    ↓ NO
┌───────────────────────────────┐
│ Pomodoro mode?                │ YES → Pause/Resume timer
└───────────────────────────────┘
    ↓ NO
┌───────────────────────────────┐
│ Clock display visible?        │ YES → Hide clock
└───────────────────────────────┘
    ↓ NO
┌───────────────────────────────┐
│ PC Info mode?                 │ YES → Stop PC Info
└───────────────────────────────┘
    ↓ NO
... (many other mode checks) ...
    ↓
┌───────────────────────────────┐
│ Music mode?                   │ YES → Pause/Resume music
└───────────────────────────────┘
    ↓ NO
┌───────────────────────────────┐
│ State = Starting?             │ YES → Enter WiFi config
└───────────────────────────────┘
    ↓ NO
┌───────────────────────────────┐
│ State = Idle?                 │ YES → **Open emoji menu** ✅ (NEW!)
└───────────────────────────────┘
    ↓ NO
Toggle chat state (start/stop AI)
```

### Asset Name Loading

```
System boots
    ↓
Load emoji names from NVS
    ↓
NVS exists?
    ↓ YES          ↓ NO
Load from NVS    Use defaults
    ↓                ↓
["mochi", "shiba", "shiba2", "japangirl", "robot"]
    ↓
Display in emoji menu
```

---

## Testing

### Test 1: Boot Button Opens Emoji Menu
1. Device in idle state (no music, no chat active)
2. Press BOOT button
3. **Expected:** Emoji selection menu appears
4. **Before:** Would toggle chat state
5. **After:** Opens emoji menu ✅

### Test 2: Boot Button in Other States
1. Start music playback
2. Press BOOT button
3. **Expected:** Pauses/resumes music (NOT emoji menu)
4. **Verify:** Other modes still work correctly

### Test 3: Default Asset Names
1. Fresh install (no NVS data)
2. Open emoji menu
3. **Expected:** Shows "mochi", "shiba", "shiba2", "japangirl", "robot"
4. **Before:** Showed "Asset 1", "Chiba", "Asset 3", etc.
5. **After:** Shows meaningful names ✅

### Test 4: Asset Names from NVS
1. Already configured assets in web UI
2. Reboot device
3. Open emoji menu
4. **Expected:** Shows custom names from NVS (not defaults)
5. **Verify:** NVS overrides defaults ✅

---

## Emoji Menu Navigation

Once emoji menu is open:

| Button | Action |
|--------|--------|
| **BOOT** | Confirm selection & reboot |
| **VOL+** | Move up in list |
| **VOL-** | Move down in list |

---

## Web UI vs Default Names

### Scenario 1: Fresh Device (No NVS)
```
Emoji menu shows:
1. mochi
2. shiba
3. shiba2
4. japangirl
5. robot
```

### Scenario 2: After Web UI Configuration
User configures via web UI:
```
Slot 1: "Happy Mochi"
Slot 2: "Cute Shiba"
Slot 3: "Cool Dog"
Slot 4: "Anime Girl"
Slot 5: "Cyborg"
```

Emoji menu shows:
```
1. Happy Mochi
2. Cute Shiba
3. Cool Dog
4. Anime Girl
5. Cyborg
```

### Scenario 3: After NVS Erase
```bash
idf.py erase-flash
```

Emoji menu shows (defaults restored):
```
1. mochi
2. shiba
3. shiba2
4. japangirl
5. robot
```

---

## Code Locations

### Boot Button Handler
**File:** `xingzhi-cube-1.54tft-wifi.cc`  
**Line:** ~4686-4835  
**Function:** `InitializeButtons()` → `boot_button_.OnClick()`

### Default Asset Names
**File:** `xingzhi-cube-1.54tft-wifi.cc`  
**Line:** ~968-973  
**Function:** Constructor initialization

### ShowEmojiSelection()
**File:** `xingzhi-cube-1.54tft-wifi.cc`  
**Line:** ~963-1000  
**Function:** Creates and displays emoji selection UI

---

## Notes

### 1. Priority Order
Boot button checks states in order:
- Special modes (app menu, pomodoro, clock, etc.) take priority
- Idle state check is near the end
- Chat toggle is the final fallback

### 2. Emoji Selection vs App Menu
- **Emoji selection:** Choose asset/theme (5 slots)
- **App menu:** Choose app (music, video, radio, etc.)
- Different menus for different purposes

### 3. Asset Names are Display Only
- Asset names are just labels for user convenience
- Actual asset data comes from URLs stored separately
- Changing name doesn't change the asset itself

### 4. NVS Namespace
Assets stored in NVS namespace: `"ep_cfg"`
- Keys: `"asset_1_n"` through `"asset_5_n"` (names)
- Keys: `"asset_1_u"` through `"asset_5_u"` (URLs)

---

## Alternative Approaches (Not Used)

### Option 1: Long Press for Emoji Menu
```cpp
boot_button_.OnLongPress([this]() {
    ShowEmojiSelection();
});
```
**Pros:** Doesn't interfere with single click  
**Cons:** Long press already used for other functions  
**Why not chosen:** Long press conflicts with existing features

### Option 2: Double Click for Emoji Menu
```cpp
boot_button_.OnDoubleClick([this]() {
    ShowEmojiSelection();
});
```
**Pros:** Clear gesture  
**Cons:** Double click already used  
**Why not chosen:** Already assigned to other features

### Option 3: Dedicated Emoji Button
**Pros:** No conflicts  
**Cons:** Requires hardware change  
**Why not chosen:** Hardware is fixed

**Chosen:** Single click when idle (current implementation)  
**Reason:** Idle state means no active features, so BOOT button is "free" to use

---

## Troubleshooting

### Problem: Boot button doesn't open emoji menu

**Check:**
1. Is device in idle state?
   ```
   Serial log: Check device state
   Not idle → Button has different function
   ```

2. Is emoji menu already open?
   ```
   If emoji_selection_mode_ = true
   → Button selects emoji instead of opening menu
   ```

3. Is another mode active?
   ```
   music_mode_, radio_mode_, etc.
   → Button controls that mode
   ```

### Problem: Default names not showing

**Check:**
1. NVS has data?
   ```cpp
   nvs_open("ep_cfg", NVS_READONLY, &nvs)
   If SUCCESS → Uses NVS names (not defaults)
   If FAIL → Uses defaults
   ```

2. Correct namespace?
   ```
   Should be "ep_cfg", not "emoji" or other
   ```

---

## Summary

✅ **Boot button now opens emoji menu when idle**  
✅ **Default asset names updated to meaningful names**  
✅ **Order: mochi, shiba, shiba2, japangirl, robot**  
✅ **NVS configuration overrides defaults**  
✅ **Other button functions unchanged**  

Users can now easily access emoji menu by pressing BOOT when device is idle!
