---
name: linkdog-movement
description: >
  Hướng dẫn hệ thống điều khiển chuyển động Linkdog trên cube-49 (ESP32-S3).
  Dùng khi: thêm action mới, sửa góc pose, debug servo, hiểu state machine,
  thêm nút web UI, hoặc mở rộng HTTP handler cho Linkdog.
argument-hint: "tên action hoặc vấn đề cần giải quyết"
---

# Linkdog Movement System

## Kiến trúc tổng quan

```
webserver.c  ──HTTP GET /linkdog_action──►  linkdog_controller.c  ──►  otto_controller.cc  ──►  servo phần cứng
   (UI)            (parse cmd/speed)         (FreeRTOS task, 20ms)       (ServoWrite reversal)
```

**3 file liên quan:**

| File | Vai trò |
|------|---------|
| `main/boards/xingzhi-cube-1.54tft-wifi/linkdog_controller.h` | Defines hằng số action + servo ID |
| `main/boards/xingzhi-cube-1.54tft-wifi/linkdog_controller.c` | Logic state machine, tất cả action functions |
| `main/boards/xingzhi-cube-1.54tft-wifi/webserver.c` | HTML button + HTTP handler `/linkdog_action` |

---

## Servo mapping

| Linkdog gốc | Cube-49 ID | otto `SERVO_*` | Ghi chú |
|-------------|-----------|----------------|---------|
| LH (tay trái) | `LD_SERVO_LH = 0` | `SERVO_LF` | Không đảo |
| RH (tay phải) | `LD_SERVO_RH = 1` | `SERVO_RF` | **Tự đảo** trong `ServoWrite()` |
| LL (chân trái) | `LD_SERVO_LL = 2` | `SERVO_LB` | Không đảo |
| RL (chân phải) | `LD_SERVO_RL = 3` | `SERVO_RB` | **Tự đảo** trong `ServoWrite()` |

**⚠️ Quan trọng về đảo servo:** `otto_movements.cc::ServoWrite()` tự động áp dụng `angle = 180 - angle` cho `SERVO_RF` và `SERVO_RB`. Điều này giống hệt hardware reversal trong `updateServo()` của linkdog gốc. **Dùng góc logic gốc trực tiếp — không cần tự đảo.**

---

## Danh sách action hiện tại

| ID | Constant | Cmd HTTP | Loại | Mô tả |
|----|----------|----------|------|-------|
| 0 | `LD_ACTION_NONE` | `stop` | — | Dừng |
| 1 | `LD_ACTION_FORWARD` | `forward` | loop | Đi tới |
| 2 | `LD_ACTION_BACKWARD` | `backward` | loop | Đi lùi |
| 3 | `LD_ACTION_LEFT` | `left` | loop | Quẹo trái |
| 4 | `LD_ACTION_RIGHT` | `right` | loop | Quẹo phải |
| 5 | `LD_ACTION_STANDUP` | `standup` | one-shot | Đứng dậy |
| 6 | `LD_ACTION_GETDOWN` | `getdown` | one-shot | Nằm xuống |
| 7 | `LD_ACTION_SITDOWN` | `sitdown` | one-shot | Ngồi xuống |
| 8 | `LD_ACTION_STRETCH` | `stretch` | one-shot | Vươn vai |
| 9 | `LD_ACTION_HANDSHAKE` | `handshake` | loop | Bắt tay (loop) |
| 10 | `LD_ACTION_CRAWL` | `crawl` | loop | Bò (tay) |
| 11 | `LD_ACTION_LEFTRIGHT` | `leftright` | loop | Lắc ngang |
| 12 | `LD_ACTION_FRONTBACK` | `frontback` | loop | Lắc dọc |
| 13 | `LD_ACTION_HEADFWD` | `headfwd` | one-shot | Cúi đầu |
| 14 | `LD_ACTION_HEADBACK` | `headback` | one-shot | Ngửa đầu |
| 15 | `LD_ACTION_BOW` | `dog_bow` ¹ | one-shot | Cúi chào (Otto blocking) |
| 16 | `LD_ACTION_SCRATCH` | `dog_scratch` ¹ | one-shot | Gãi ngứa (Otto blocking) |
| 17 | `LD_ACTION_PUSHUP` | `dog_pushup` ¹ | one-shot | Hít đất (Otto blocking) |
| 18 | `LD_ACTION_BALANCE` | `dog_balance` ¹ | one-shot | Cân bằng (Otto blocking) |
| 19 | `LD_ACTION_TOILET` | `dog_toilet` ¹ | one-shot | Lấy đà (Otto blocking) |

¹ Actions 15–19 dùng endpoint `/action?cmd=dog_bow&p1=N&p2=N` (không qua `/linkdog_action`). Xem mục HTTP API.

---

## Góc pose chuẩn (từ linkdog gốc)

Đây là góc **logic** (trước hardware reversal). Otto tự xử lý đảo RH/RL.

| Pose | LH | RH | LL | RL |
|------|----|----|----|----|
| Đứng (home) | 90 | 90 | 90 | 90 |
| Nằm (getDown) | 15 | 15 | 15 | 15 |
| Ngồi (sitDown) | 100 | 100 | 40 | 40 |
| headForward | 140 | 140 | 150 | 150 |
| headBackward | 30 | 30 | 40 | 40 |

---

## Cách thêm một action mới

### 1. Thêm constant — `linkdog_controller.h`

```c
#define LD_ACTION_MYTHING  15   /* mô tả ngắn */
```

### 2. Implement function — `linkdog_controller.c`

**Pattern cho loop action:**
```c
static void action_mything(int spd)
{
    if (stepFlag == 0) {
        lh -= spd; if (lh <= 60) { lh = 60; stepFlag = 1; }
    } else {
        lh += spd; if (lh >= 90) { lh = 90; stepFlag = 0; }
    }
    write_servos();
}
```

**Pattern cho one-shot action (multi-phase):**
```c
static int mything_phase = 0;
static void action_mything(int spd)
{
    (void)spd;
    switch (mything_phase) {
    case 0:
        { bool a = move_to(&ll, 40, 3); bool b = move_to(&rl, 40, 3);
          write_servos(); if (a && b) mything_phase = 1; }
        break;
    case 1:
        /* ... thêm phases ... */
        g_action = LD_ACTION_NONE; mything_phase = 0;  /* kết thúc */
        break;
    }
}
```

**Hàm helper `move_to()`** — có sẵn trong file:
```c
// Di chuyển *val về target theo step, trả về true khi đến nơi
static inline bool move_to(int *val, int target, int step);
```

### 3. Đăng ký trong task loop — `linkdog_controller.c`

Trong `switch (act)`:
```c
case LD_ACTION_MYTHING: action_mything(spd); break;
```

Trong khối reset khi action thay đổi:
```c
mything_phase = 0;
```

### 4. Thêm HTTP handler — `webserver.c`

Trong `linkdog_action_handler()`:
```c
else if (strcmp(val, "mything") == 0) linkdog_set_action(LD_ACTION_MYTHING);
```

Cập nhật comment trên handler:
```c
// Handler: GET /linkdog_action?cmd=...|mything&speed=N
```

**Với Otto one-shot action (actions 15+):** không thêm vào `linkdog_action_handler`. Thay vào đó dùng `linkdog_set_action_ex()` trong handler `/action`:
```c
else if (action_id == DOG_ACTION_MYTHING) linkdog_set_action_ex(LD_ACTION_MYTHING, p1, p2);
```

### 5. Thêm nút HTML — `webserver.c`

Trong grid nút pose (tab12):
```c
"<button class=\"btn\" style=\"background:#COLOR;font-size:0.8em;padding:10px\" "
"onclick=\"ldAction('mything')\">EMOJI Tên</button>"
```

---

## State machine — cách hoạt động

- Task chạy mỗi **20ms** (`STEP_MS`), gọi đúng một action function mỗi tick
- **Loop action**: chạy mãi cho đến khi `g_action` đổi (di chuyển, lắc...)
- **One-shot action**: tự set `g_action = LD_ACTION_NONE` khi xong
- Khi action thay đổi: toàn bộ `*_phase`, `*_wait`, `stepFlag` reset về 0
- `write_servos()` gọi `otto_controller_set_servo_angle(id, angle)` cho 4 servo

**Biến servo toàn cục:** `lh`, `rh`, `ll`, `rl` (int, 0–180), cập nhật mỗi tick rồi flush qua `write_servos()`.

---

## HTTP API

### Endpoint 1 — Điều khiển chính (actions 0–14)

```
GET /linkdog_action?cmd=COMMAND&speed=N
```

- `speed`: 2–10 (mặc định 6), tốc độ bước servo mỗi tick
- `cmd`: xem cột "Cmd HTTP" trong bảng action (actions 0–14)
- Response: `{"ok":true}`

Joystick gửi keepalive mỗi 200ms khi giữ ngón tay. Khi nhả → gửi `stop` 3 lần (0ms, 120ms, 300ms).

### Endpoint 2 — Otto one-shot actions (actions 15–19)

```
GET /action?cmd=COMMAND&p1=N&p2=N
```

| cmd | p1 | p2 |
|-----|----|----|
| `dog_bow` | delay_ms (vd: 2000) | không dùng |
| `dog_scratch` | số lần gãi (vd: 5) | speed_delay_ms (vd: 50) |
| `dog_pushup` | số lần hít đất (vd: 3) | speed_delay_ms (vd: 150) |
| `dog_balance` | duration_ms (vd: 2000) | speed_delay_ms (vd: 150) |
| `dog_toilet` | hold_ms (vd: 3000) | speed_delay_ms (vd: 150) |

JavaScript helper: `sendDogAction('dog_bow', 2000, 0)` → gọi `GET /action?cmd=dog_bow&p1=2000&p2=0`.

---

## Tốc độ và timing

| Constant | Giá trị | Ý nghĩa |
|----------|---------|---------|
| `STEP_MS` | 20 ms | Chu kỳ task |
| `SPEED_MIN` | 2 | Tốc độ tối thiểu (°/tick) |
| `SPEED_MAX` | 10 | Tốc độ tối đa (°/tick) |
| `THRESHOLD_ANGLE` | 65° | Giới hạn góc cực trong chuyển động |

Step tiêu chuẩn của linkdog gốc: chân = 3°/tick, tay = 5°/tick, delay gốc 20ms ≈ 1 tick.

---

## Calibration angles (NVS-backed)

Có **hai bộ góc** lưu trong NVS và load khi khởi động:

| Bộ góc | API | Default | Dùng cho |
|--------|-----|---------|---------|
| **home** | `linkdog_set_home_angles(lh,rh,ll,rl)` | 90,90,90,90 | `standup`, `stretch` kết thúc, `reset_to_stand()` |
| **lie** | `linkdog_set_lie_angles(lh,rh,ll,rl)` | 15,15,15,15 | `getdown` đích đến |

Nếu người dùng chỉnh qua web UI Calibration, hai bộ này thay đổi theo và `getdown`/`standup` sẽ dùng góc đó.

---

## Debug Phase API (chỉ dùng để test/debug)

| HTTP endpoint | Mô tả |
|---------------|-------|
| `GET /stretch_phase?p=N&speed=S` | Nhảy vào stretch phase N (0–9), chạy từ đó đến hết |
| `GET /leftright_phase?p=N&speed=S` | Chạy 1 chu kỳ leftright từ phase N (0–2) rồi dừng |
| `GET /frontback_phase?p=N&speed=S` | Chạy 1 chu kỳ frontback từ phase N (0–2) rồi dừng |

C API tương ứng: `linkdog_set_stretch_phase(n)`, `linkdog_set_leftright_phase(n)`, `linkdog_set_frontback_phase(n)`.
