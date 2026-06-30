
#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

#include <driver/gpio.h>

// ── Audio (ES8311 + ES7210 via I2S, same as xingzhi-cube-2.0tft) ──────────────
#define AUDIO_INPUT_SAMPLE_RATE  24000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000

#define AUDIO_I2S_GPIO_WS   GPIO_NUM_4
#define AUDIO_I2S_GPIO_MCK  GPIO_NUM_5
#define AUDIO_I2S_GPIO_BCLK GPIO_NUM_6
#define AUDIO_I2S_GPIO_DOUT GPIO_NUM_15
#define AUDIO_I2S_GPIO_DIN  GPIO_NUM_17

#define AUDIO_INPUT_REFERENCE    true
#define AUDIO_CODEC_PA_PIN       GPIO_NUM_3
#define AUDIO_CODEC_I2C_SDA_PIN  GPIO_NUM_41
#define AUDIO_CODEC_I2C_SCL_PIN  GPIO_NUM_42
#define AUDIO_CODEC_ES8311_ADDR  (0x30)
#define AUDIO_CODEC_ES7210_ADDR  (0x82)

// ── Buttons ───────────────────────────────────────────────────────────────────
#define BUILTIN_LED_GPIO        GPIO_NUM_45
#define BOOT_BUTTON_GPIO        GPIO_NUM_0
#define VOLUME_UP_BUTTON_GPIO   GPIO_NUM_NC
#define VOLUME_DOWN_BUTTON_GPIO GPIO_NUM_NC

// ── Display (ST7789, SPI3_HOST, 292×240) ─────────────────────────────────────
#define DISPLAY_SPI_HOST SPI3_HOST
#define DISPLAY_SDA GPIO_NUM_10
#define DISPLAY_SCL GPIO_NUM_9
#define DISPLAY_DC  GPIO_NUM_8
#define DISPLAY_CS  GPIO_NUM_14
#define DISPLAY_RES GPIO_NUM_18
#define DISPLAY_BACKLIGHT_PIN GPIO_NUM_13
#define DISPLAY_WIDTH   292
#define DISPLAY_HEIGHT  240
#define DISPLAY_SWAP_XY  true
#define DISPLAY_MIRROR_X false
#define DISPLAY_MIRROR_Y true
#define BACKLIGHT_INVERT false
#define DISPLAY_OFFSET_X  0
#define DISPLAY_OFFSET_Y  0
#define DISPLAY_BACKLIGHT_OUTPUT_INVERT false

// ── SD Card SPI Config (NC — not connected on 2.0tft hardware) ───────────────
#define SDCARD_SPI_MISO GPIO_NUM_NC
#define SDCARD_SPI_MOSI GPIO_NUM_NC
#define SDCARD_SPI_SCLK GPIO_NUM_NC
#define SDCARD_SPI_CS   GPIO_NUM_NC
#define SDCARD_SPI_HOST SPI2_HOST
#define SDCARD_MOUNT_POINT "/sdcard"

// ── Servo pins (NC — not connected on 2.0tft hardware) ───────────────────────
#define DOG_LEFT_FRONT_PIN   GPIO_NUM_NC  // LF - Left Front leg
#define DOG_RIGHT_FRONT_PIN  GPIO_NUM_NC  // RF - Right Front leg
#define DOG_LEFT_BACK_PIN    GPIO_NUM_NC  // LB - Left Back leg
#define DOG_RIGHT_BACK_PIN   GPIO_NUM_NC  // RB - Right Back leg
#define DOG_TAIL_PIN         GPIO_NUM_NC  // Tail servo

// Legacy compatibility for OttoController
#define LEFT_LEG_PIN   DOG_LEFT_FRONT_PIN
#define RIGHT_LEG_PIN  DOG_RIGHT_FRONT_PIN
#define LEFT_FOOT_PIN  DOG_LEFT_BACK_PIN
#define RIGHT_FOOT_PIN DOG_RIGHT_BACK_PIN
#define TAIL_PIN       DOG_TAIL_PIN

// ── Touch sensor (GPIO48, active HIGH) ───────────────────────────────────────
#define TOUCH_SENSOR_GPIO GPIO_NUM_48

// ── 4G module power ───────────────────────────────────────────────────────────
#define NETWORK_MODULE_POWER_IN GPIO_NUM_NC  // not present on this board

// ── Power management (same as xingzhi-cube-2.0tft) ───────────────────────────
#define POWER_USB_IN  GPIO_NUM_1   // USB detect pin (shared with SDCARD_SPI_MISO — see note)
#define Power_Control GPIO_NUM_48  // Keep power latch (HIGH = on)
#define Power_Dec     GPIO_NUM_16  // Power button detect (LOW = pressed)
#define POWER_CBS_ADC_UNIT       ADC_UNIT_1
#define POWER_USBIN_ADC_CHANNEL  ADC_CHANNEL_0  // USB detect ADC (GPIO1)
#define POWER_VOLUME_ADC_CHANNEL ADC_CHANNEL_1  // Volume key ADC (GPIO2)
#define POWER_BATTERY_ADC_CHANNEL ADC_CHANNEL_6 // Battery level ADC (GPIO7)

#endif // _BOARD_CONFIG_H_
