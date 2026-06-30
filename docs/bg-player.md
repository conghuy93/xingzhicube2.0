# BgPlayer — Background MP3 Player (Không UI)

BgPlayer là một wrapper nhỏ gọn của `Mp3Player`, chạy ngầm để phát các file âm thanh ngắn mà **không hiển thị bất kỳ UI nào** (không notification, không màn hình player). Dùng cho: `dance.mp3`, `1.mp3`, `2.mp3`, `3.mp3`, `4.mp3`, ...

---

## Kiến trúc

```
otto_controller.cc          bg_player.cc              mp3_player.cc
────────────────────        ─────────────────────     ────────────────────────
BgPlayer_Play("/sdcard/     → Mp3Player::Play()   →   FreeRTOS task (PSRAM)
  dance.mp3")                 silent_mode = true        minimp3 decode
                              RepeatMode::OFF           AudioCodec::Write()
BgPlayer_Stop()             → Mp3Player::Stop()
```

**Điểm khác biệt so với `SdPlayer_Play`:**

| | SdPlayer | BgPlayer |
|---|---|---|
| Hiện notification trên màn hình | ✅ | ❌ |
| Chạy callback `on_track_changed_` | ✅ | ❌ |
| Lặp lại playlist | ✅ | ❌ (OFF) |
| Suspend AudioService PM | Không | **Có** |
| Mục đích | Nghe nhạc chính | Âm thanh phụ trợ |

---

## Các file

| File | Mô tả |
|---|---|
| `bg_player_c.h` | C interface — dùng từ cả C và C++ |
| `bg_player.cc` | Implementation (C++) |

---

## Cách tạo lại từ đầu

### Bước 1: Tạo `bg_player_c.h`

```c
#ifndef BG_PLAYER_C_H
#define BG_PLAYER_C_H

#ifdef __cplusplus
extern "C" {
#endif

class AudioCodec;

void BgPlayer_Init(AudioCodec* codec);
void BgPlayer_Play(const char* filepath);
void BgPlayer_Stop(void);
int  BgPlayer_IsPlaying(void);

#ifdef __cplusplus
}
#endif

#endif
```

### Bước 2: Tạo `bg_player.cc`

```cpp
#include "bg_player_c.h"
#include "mp3_player.h"
#include "application.h"
#include <esp_log.h>

static const char* TAG = "BgPlayer";
static Mp3Player* s_player = nullptr;

static void SuspendAudioPM() {
    Application::GetInstance().GetAudioService().SuspendPowerManagement();
}
static void ResumeAudioPM() {
    Application::GetInstance().GetAudioService().ResumePowerManagement();
}

static void OnFinished() {
    ESP_LOGI(TAG, "Playback finished");
    ResumeAudioPM();
}

extern "C" void BgPlayer_Init(AudioCodec* codec) {
    if (s_player) return;  // idempotent
    s_player = new Mp3Player(codec);
    s_player->SetSilentMode(true);
    s_player->SetRepeatMode(Mp3RepeatMode::OFF);
    s_player->OnPlaybackFinished(OnFinished);
    ESP_LOGI(TAG, "Initialized");
}

extern "C" void BgPlayer_Play(const char* filepath) {
    if (!s_player || !filepath || !filepath[0]) return;
    ESP_LOGI(TAG, "Play: %s", filepath);
    SuspendAudioPM();
    if (!s_player->Play(std::string(filepath))) {
        ResumeAudioPM();
    }
}

extern "C" void BgPlayer_Stop(void) {
    if (!s_player) return;
    s_player->Stop();
    ResumeAudioPM();
}

extern "C" int BgPlayer_IsPlaying(void) {
    if (!s_player) return 0;
    return s_player->GetState() == Mp3PlayerState::PLAYING ? 1 : 0;
}
```

### Bước 3: Khởi tạo trong board file

Trong `xingzhi-cube-1.54tft-wifi.cc`, tại **mỗi nơi** tạo `Mp3Player`:

```cpp
#include "bg_player_c.h"

// Trong block tạo mp3_player_:
if (!mp3_player_) {
    mp3_player_ = new Mp3Player(GetAudioCodec());
    g_sd_player = mp3_player_;
    g_mp3_player = mp3_player_;
    BgPlayer_Init(GetAudioCodec());   // ← thêm dòng này
}
```

> `BgPlayer_Init` có guard `if (s_player) return` nên gọi nhiều lần cũng an toàn.

### Bước 4: Gọi từ action handler

Ví dụ trong `otto_controller.cc`:

```cpp
#include "bg_player_c.h"

case ACTION_DOG_DANCE:
    BgPlayer_Play("/sdcard/dance.mp3");   // phát nhạc ngầm
    controller->otto_.DogDance(params.steps, params.speed);
    controller->otto_.WagTail(5, 80);
    BgPlayer_Stop();                       // dừng khi xong
    SdPlayer_Stop();
    break;
```

---

## Tại sao phải SuspendPowerManagement?

`AudioService` có một timer định kỳ (~15s) gọi `EnableOutput(false)` khi không có AI audio. Nếu BgPlayer ghi trực tiếp vào `AudioCodec` mà không suspend timer này, codec sẽ bị tắt giữa chừng → âm thanh im lặng sau vài giây.

```
BgPlayer_Play()
  → SuspendAudioPM()     ← tắt timer 15s
  → Mp3Player::Play()    ← bắt đầu decode + write AudioCodec
  → (phát xong hoặc Stop)
  → ResumeAudioPM()      ← bật lại timer 15s
```

---

## Lưu ý

- **File phải tồn tại trên SD card** (`/sdcard/dance.mp3`, `/sdcard/1.mp3`, ...)
- **Cần PSRAM**: `Mp3Player` dùng PSRAM cho task stack (24KB) và input buffer. Nếu không có PSRAM, `Play()` trả về `false`.
- **CMakeLists**: Board dùng `file(GLOB)` nên các file `.cc` mới trong thư mục board được tự động thêm vào build — không cần chỉnh `CMakeLists.txt`.
- **Không thread-safe nếu gọi từ nhiều nơi song song**: BgPlayer dùng một `Mp3Player` singleton, nếu nhiều task cùng gọi `BgPlayer_Play()` sẽ stop bài hiện tại và phát bài mới.
