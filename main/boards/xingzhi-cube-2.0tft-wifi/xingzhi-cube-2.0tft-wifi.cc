#include "wifi_board.h"
#include "codecs/box_audio_codec.h"
#include "codecs/es8311_audio_codec.h"

#include "display/lcd_display.h"
#include "system_reset.h"
#include "application.h"
#include "button.h"
#include "config.h"
#include "power_save_timer.h"
#include "led/circular_strip.h"
#include "assets/lang_config.h"
#include "power_manager.h"
#include "stream_player.h"
#include "radio_player.h"
#include "weather_vn.h"
#include "mp3_player.h"
#include "minitv_player.h"
#include "webserver_2tft.h"
#include "qrcode_display.h"
#include "mcp_server.h"

#include <esp_log.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_lvgl_port.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <esp_crt_bundle.h>
#include <nvs_flash.h>
#include <nvs.h>
#include <wifi_station.h>
#include <wifi_manager.h>

#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <driver/i2c_master.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>
#include <driver/sdspi_host.h>
#include <dirent.h>
#include <esp_wifi.h>
#include <esp_netif.h>
#include <time.h>
#include <cmath>
#include <string>
#include <algorithm>
#include "settings.h"
#include "lwip/ip4_addr.h"  // IPSTR / IP2STR

#define TAG "XINGZHI_CUBE_2_0TFT_WIFI"

// Font tiếng Việt 16px (có dấu) — dùng cho đồng hồ để chữ Việt không bị lỗi.
// Định nghĩa trong font_vietnamese_16.c (copy từ board 1.54).
extern "C" const lv_font_t font_vietnamese_16;

// ── Radio start helper (needs forward declaration) ──────────────────────────
struct RadioStartParams2 {
    class XINGZHI_CUBE_2_0TFT_WIFI* self;
    int station;
};

// Forward declaration for C interface pointer (defined after class)
class XINGZHI_CUBE_2_0TFT_WIFI;
static XINGZHI_CUBE_2_0TFT_WIFI* g_board_2tft_ptr = nullptr;

class XINGZHI_CUBE_2_0TFT_WIFI : public WifiBoard {private:
    Button boot_button_;
    LcdDisplay* display_;
    PowerSaveTimer* power_save_timer_;
    PowerManager* power_manager_;
    esp_lcd_panel_io_handle_t panel_io_ = nullptr;
    esp_lcd_panel_handle_t panel_ = nullptr;
    i2c_master_bus_handle_t i2c_bus_;

    esp_err_t err;
    bool is_device_41_found = false;
    bool is_device_18_found = false;

    // ── Radio state ────────────────────────────────────────────────────────
    bool radio_mode_ = false;

    // ── Stream music state ─────────────────────────────────────────────────
    bool stream_music_mode_ = false;

    // ── Clock overlay (LVGL) ───────────────────────────────────────────────
    lv_obj_t* clock_panel_         = nullptr;
    lv_obj_t* clock_hour_label_    = nullptr;
    lv_obj_t* clock_ampm_label_    = nullptr;
    lv_obj_t* clock_date_label_    = nullptr;
    lv_obj_t* clock_month_label_   = nullptr;
    lv_obj_t* clock_weekday_label_ = nullptr;
    lv_obj_t* clock_day_label_     = nullptr;
    lv_obj_t* clock_batt_label_    = nullptr;
    lv_obj_t* clock_weather_label_ = nullptr;
    esp_timer_handle_t clock_display_timer_ = nullptr;
    bool clock_display_visible_ = false;

    // ── Menu điều hướng bằng Vol+/Vol- ──────────────────────────────────────
    lv_obj_t* menu_panel_ = nullptr;
    lv_obj_t* menu_items_[8] = { nullptr };
    int  menu_count_ = 0;
    int  menu_index_ = 0;
    bool menu_visible_ = false;
    esp_timer_handle_t menu_timeout_timer_ = nullptr;

    // ── Moon image (downloaded from Pi server or default) ─────────────────
    lv_obj_t*      clock_moon_img_       = nullptr;  // lv_image widget
    uint8_t*       clock_png_buf_        = nullptr;  // PSRAM buffer for PNG bytes
    size_t         clock_png_cap_        = 0;        // allocated capacity
    lv_image_dsc_t clock_png_dsc_        = {};       // LVGL descriptor
    int            clock_moon_last_yday_ = -1;       // redraw once per day

    // ── Webserver handle ───────────────────────────────────────────────────
    httpd_handle_t robot_webserver_ = nullptr;

    // ── SD card ─────────────────────────────────────────────────────────────
    bool sd_card_mounted_ = false;
    Mp3Player* mp3_player_ = nullptr;   // Trình phát MP3 từ thẻ SD
    MiniTvPlayer* minitv_player_ = nullptr;  // Trình phát video AVI từ thẻ SD

    // ══════════════════════════════════════════════════════════════════════
    // Hardware init
    // ══════════════════════════════════════════════════════════════════════
    void InitializeI2c() {
        ESP_LOGI("I2C", "Scanning I2C devices...");
        i2c_master_bus_config_t i2c_bus_cfg = {
            .i2c_port = (i2c_port_t)1,
            .sda_io_num = AUDIO_CODEC_I2C_SDA_PIN,
            .scl_io_num = AUDIO_CODEC_I2C_SCL_PIN,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .intr_priority = 0,
            .trans_queue_depth = 0,
            .flags = { .enable_internal_pullup = 1 },
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_cfg, &i2c_bus_));
        for (uint8_t addr = 1; addr < 127; addr++) {
            err = i2c_master_probe(i2c_bus_, addr, 100);
            if (err == ESP_OK) {
                ESP_LOGI(TAG, "Device found at address 0x%02X", addr);
                if (addr == 0x41) is_device_41_found = true;
                if (addr == 0x18) is_device_18_found = true;
            }
        }
    }

    void InitializePowerManager() {
        power_manager_ = new PowerManager(POWER_USB_IN);
        power_manager_->OnChargingStatusChanged([this](bool is_charging) {
            if (is_charging) power_save_timer_->SetEnabled(false);
            else             power_save_timer_->SetEnabled(true);
        });
    }

    void InitializePowerSaveTimer() {
        power_save_timer_ = new PowerSaveTimer(-1, 60, -1);
        power_save_timer_->OnEnterSleepMode([this]() {
            display_->SetChatMessage("system", "");
            display_->SetEmotion("sleepy");
            GetBacklight()->SetBrightness(1);
        });
        power_save_timer_->OnExitSleepMode([this]() {
            display_->SetChatMessage("system", "");
            display_->SetEmotion("neutral");
            GetBacklight()->RestoreBrightness();
        });
        power_save_timer_->SetEnabled(true);
    }

    void InitializeSpi() {
        spi_bus_config_t buscfg = {};
        buscfg.mosi_io_num = DISPLAY_SDA;
        buscfg.miso_io_num = GPIO_NUM_NC;
        buscfg.sclk_io_num = DISPLAY_SCL;
        buscfg.quadwp_io_num = GPIO_NUM_NC;
        buscfg.quadhd_io_num = GPIO_NUM_NC;
        buscfg.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        ESP_ERROR_CHECK(spi_bus_initialize(DISPLAY_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO));
    }

    void InitializeSt7789Display() {
        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = DISPLAY_CS;
        io_config.dc_gpio_num = DISPLAY_DC;
        io_config.spi_mode = 3;
        io_config.pclk_hz = 80 * 1000 * 1000;
        io_config.trans_queue_depth = 10;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(DISPLAY_SPI_HOST, &io_config, &panel_io_));

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = DISPLAY_RES;
        panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
        panel_config.bits_per_pixel = 16;
        ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(panel_io_, &panel_config, &panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_init(panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel_, DISPLAY_SWAP_XY));
        ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel_, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y));
        ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel_, true));

        display_ = new SpiLcdDisplay(panel_io_, panel_,
            DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y,
            DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
    }

    void InitializeGpio() {
        if (NETWORK_MODULE_POWER_IN != GPIO_NUM_NC) {
            gpio_config_t io_conf = {};
            io_conf.intr_type = GPIO_INTR_DISABLE;
            io_conf.mode = GPIO_MODE_OUTPUT;
            io_conf.pin_bit_mask = (1ULL << NETWORK_MODULE_POWER_IN);
            io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
            io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
            gpio_config(&io_conf);
            gpio_set_level((gpio_num_t)NETWORK_MODULE_POWER_IN, 1);
        }
    }

    // ══════════════════════════════════════════════════════════════════════
    // SD card (SPI mode) — mount tại /sdcard
    // ══════════════════════════════════════════════════════════════════════
    void InitializeSdCard() {
        ESP_LOGI(TAG, "Khởi tạo thẻ SD...");

        sdmmc_host_t host = SDSPI_HOST_DEFAULT();
        host.slot = SDCARD_SPI_HOST;

        spi_bus_config_t bus_cfg = {};
        bus_cfg.mosi_io_num     = SDCARD_SPI_MOSI;
        bus_cfg.miso_io_num     = SDCARD_SPI_MISO;
        bus_cfg.sclk_io_num     = SDCARD_SPI_SCLK;
        bus_cfg.quadwp_io_num   = -1;
        bus_cfg.quadhd_io_num   = -1;
        bus_cfg.max_transfer_sz = 4000;

        esp_err_t ret = spi_bus_initialize((spi_host_device_t)SDCARD_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Không khởi tạo được SPI bus cho SD: %s", esp_err_to_name(ret));
            sd_card_mounted_ = false;
            return;
        }

        sdspi_device_config_t slot_config = SDSPI_DEVICE_CONFIG_DEFAULT();
        slot_config.gpio_cs = (gpio_num_t)SDCARD_SPI_CS;
        slot_config.host_id = (spi_host_device_t)SDCARD_SPI_HOST;

        esp_vfs_fat_sdmmc_mount_config_t mount_config = {};
        mount_config.format_if_mount_failed   = false;
        mount_config.max_files                = 10;
        mount_config.allocation_unit_size     = 0;
        mount_config.disk_status_check_enable = true;

        sdmmc_card_t* card = nullptr;
        ret = esp_vfs_fat_sdspi_mount(SDCARD_MOUNT_POINT, &host, &slot_config, &mount_config, &card);
        if (ret == ESP_OK) {
            sdmmc_card_print_info(stdout, card);
            ESP_LOGI(TAG, "Đã mount thẻ SD tại %s", SDCARD_MOUNT_POINT);
            sd_card_mounted_ = true;
            // Liệt kê thư mục gốc để xác nhận đọc được
            ListSdRoot();
        } else {
            ESP_LOGW(TAG, "Mount thẻ SD thất bại: %s", esp_err_to_name(ret));
            sd_card_mounted_ = false;
        }
    }

    // Khởi tạo trình phát MP3 từ thẻ SD (gọi sau khi audio codec sẵn sàng).
    // Quét thư mục gốc thẻ SD để tạo playlist, tự chuyển bài khi hết.
    void InitializeSdPlayer() {
        if (!sd_card_mounted_ || mp3_player_) return;
        mp3_player_ = new Mp3Player(GetAudioCodec());
        mp3_player_->SetRepeatMode(Mp3RepeatMode::REPEAT_ALL);
        mp3_player_->OnTrackChanged([this](const std::string& track) {
            size_t pos = track.find_last_of("/");
            std::string name = (pos != std::string::npos) ? track.substr(pos + 1) : track;
            GetDisplay()->ShowNotification(name);
        });
        mp3_player_->OnPlaybackFinished([this]() {
            // Tự phát bài tiếp theo theo chế độ lặp
            if (!mp3_player_) return;
            auto mode = mp3_player_->GetRepeatMode();
            int idx = mp3_player_->GetCurrentIndex();
            int total = mp3_player_->GetPlaylistSize();
            if (mode == Mp3RepeatMode::REPEAT_ONE) {
                mp3_player_->PlayAt(idx);
            } else if (mode == Mp3RepeatMode::REPEAT_ALL || mode == Mp3RepeatMode::SHUFFLE) {
                mp3_player_->Next();
            } else if (idx + 1 < total) {
                mp3_player_->Next();
            }
        });
        mp3_player_->OnError([](const std::string& e) {
            ESP_LOGE(TAG, "SD MP3 error: %s", e.c_str());
        });
        int n = mp3_player_->ScanDirectory(SDCARD_MOUNT_POINT);
        ESP_LOGI(TAG, "SD player sẵn sàng: %d bài hát", n);
    }

    // Xóa đen toàn bộ panel (dùng trước khi phát video để 2 dải bên không
    // còn dính emoji/giao diện cũ — video MJPEG 240px căn giữa màn 292px).
    void ClearPanelBlack() {
        const int W = DISPLAY_WIDTH;
        const int ROWS = 16;
        size_t sz = (size_t)W * ROWS * sizeof(uint16_t);
        uint16_t* buf = (uint16_t*)heap_caps_malloc(sz, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        if (!buf) return;
        memset(buf, 0, sz);
        for (int y = 0; y < DISPLAY_HEIGHT; y += ROWS) {
            int h = (y + ROWS <= DISPLAY_HEIGHT) ? ROWS : (DISPLAY_HEIGHT - y);
            esp_lcd_panel_draw_bitmap(panel_, 0, y, W, y + h, buf);
        }
        heap_caps_free(buf);
    }

    // Khởi tạo trình phát video AVI từ thẻ SD
    void InitializeMiniTv() {
        if (!sd_card_mounted_ || minitv_player_) return;
        minitv_player_ = new MiniTvPlayer(panel_, GetAudioCodec(),
                                          DISPLAY_WIDTH, DISPLAY_HEIGHT);
        minitv_player_->SetRepeatMode(MiniTvRepeatMode::REPEAT_ALL);
        minitv_player_->OnDisplayAcquire([this]() {
            // Dừng hẳn LVGL để GIF emoji/mặt cảm xúc KHÔNG vẽ đè lên video.
            if (clock_display_visible_) ShowClockDisplay(false);
            // QUAN TRỌNG: lvgl_port_lock(0) chờ LVGL hoàn tất flush callback
            // hiện tại (bao gồm SPI DMA transfer) trước khi stop.
            // Nếu chỉ gọi lvgl_port_stop() trực tiếp, SPI DMA của emoji đang
            // vẽ dở vẫn chạy → ClearPanelBlack() đụng độ DMA → crash/assert.
            lvgl_port_lock(0);
            lvgl_port_stop();
            lvgl_port_unlock();
            // Xóa đen toàn màn — video 240px căn giữa màn 292px, nếu không xóa
            // thì 2 dải bên vẫn dính emoji cũ (trông như bị che/đơ).
            ClearPanelBlack();
        });
        minitv_player_->OnDisplayRelease([this]() {
            // Phát xong: bật lại LVGL và vẽ lại toàn màn hình
            lvgl_port_resume();
            lvgl_port_lock(0);
            lv_obj_invalidate(lv_screen_active());
            lvgl_port_unlock();
        });
        minitv_player_->OnTrackChanged([this](const std::string& path) {
            size_t pos = path.find_last_of("/");
            std::string name = (pos != std::string::npos) ? path.substr(pos + 1) : path;
            GetDisplay()->ShowNotification(name);
        });
        minitv_player_->OnPlaybackFinished([this]() {
            if (minitv_player_) minitv_player_->Next();
        });
        int n = minitv_player_->ScanDirectory(SDCARD_MOUNT_POINT);
        ESP_LOGI(TAG, "MiniTV sẵn sàng: %d video", n);
    }

    // Liệt kê file ở thư mục gốc thẻ SD (in ra log)
    void ListSdRoot() {
        DIR* dir = opendir(SDCARD_MOUNT_POINT);
        if (!dir) {
            ESP_LOGW(TAG, "SD: không mở được thư mục gốc");
            return;
        }
        int count = 0;
        struct dirent* ent;
        while ((ent = readdir(dir)) != nullptr) {
            ESP_LOGI(TAG, "SD file: %s", ent->d_name);
            count++;
        }
        closedir(dir);
        ESP_LOGI(TAG, "SD: tổng %d mục ở thư mục gốc", count);
    }

    // ══════════════════════════════════════════════════════════════════════
    // Clock display (LVGL overlay, 292×240)
    // ══════════════════════════════════════════════════════════════════════
    void CreateClockDisplay() {
        if (clock_panel_) return;
        lvgl_port_lock(0);
        auto screen = lv_screen_active();

        clock_panel_ = lv_obj_create(screen);
        lv_obj_set_size(clock_panel_, DISPLAY_WIDTH, DISPLAY_HEIGHT);
        lv_obj_align(clock_panel_, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_style_bg_color(clock_panel_, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(clock_panel_, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(clock_panel_, 0, 0);
        lv_obj_set_style_radius(clock_panel_, 0, 0);
        lv_obj_set_style_pad_all(clock_panel_, 0, 0);
        lv_obj_set_scrollbar_mode(clock_panel_, LV_SCROLLBAR_MODE_OFF);
        lv_obj_add_flag(clock_panel_, LV_OBJ_FLAG_HIDDEN);

        // ── Moon image — left-center, 120×120, downloaded from Pi server ──
        clock_moon_img_ = lv_image_create(clock_panel_);
        lv_obj_set_size(clock_moon_img_, 120, 120);
        lv_obj_align(clock_moon_img_, LV_ALIGN_LEFT_MID, 10, -10);
        lv_image_set_inner_align(clock_moon_img_, LV_IMAGE_ALIGN_CENTER);
        lv_obj_add_flag(clock_moon_img_, LV_OBJ_FLAG_HIDDEN);  // shown after first download

        // Big HH:MM time — left half, vertically centered (dưới moon)
        clock_hour_label_ = lv_label_create(clock_panel_);
        lv_obj_align(clock_hour_label_, LV_ALIGN_LEFT_MID, 10, 30);
        lv_label_set_text(clock_hour_label_, "00:00");
        lv_obj_set_style_text_font(clock_hour_label_, &lv_font_montserrat_48, 0);
        lv_obj_set_style_text_color(clock_hour_label_, lv_color_hex(0x9fd0ff), 0);
        lv_obj_set_style_transform_pivot_x(clock_hour_label_, lv_pct(50), 0);
        lv_obj_set_style_transform_pivot_y(clock_hour_label_, lv_pct(50), 0);
        lv_obj_set_style_transform_scale_x(clock_hour_label_, 256, 0);  // native size
        lv_obj_set_style_transform_scale_y(clock_hour_label_, 256, 0);

        // AM/PM badge — bên phải label giờ, giữa màn
        clock_ampm_label_ = lv_label_create(clock_panel_);
        lv_obj_align(clock_ampm_label_, LV_ALIGN_LEFT_MID, 10, -18);
        lv_obj_set_style_text_font(clock_ampm_label_, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(clock_ampm_label_, lv_color_hex(0xffffff), 0);
        lv_obj_set_style_bg_color(clock_ampm_label_, lv_color_hex(0xe53935), 0);
        lv_obj_set_style_bg_opa(clock_ampm_label_, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(clock_ampm_label_, 6, 0);
        lv_obj_set_style_pad_hor(clock_ampm_label_, 5, 0);
        lv_obj_set_style_pad_ver(clock_ampm_label_, 2, 0);
        lv_label_set_text(clock_ampm_label_, "AM");

        // Date block — right side, layout gọn cho màn 240px cao
        clock_month_label_ = lv_label_create(clock_panel_);
        lv_obj_align(clock_month_label_, LV_ALIGN_TOP_RIGHT, -8, 10);
        lv_obj_set_style_text_font(clock_month_label_, &font_vietnamese_16, 0);
        lv_obj_set_style_text_color(clock_month_label_, lv_color_hex(0xaaaaaa), 0);
        lv_label_set_text(clock_month_label_, "Thang 1");

        clock_date_label_ = lv_label_create(clock_panel_);
        lv_obj_align(clock_date_label_, LV_ALIGN_TOP_RIGHT, -6, 28);
        lv_obj_set_style_text_font(clock_date_label_, &lv_font_montserrat_48, 0);
        lv_obj_set_style_text_color(clock_date_label_, lv_color_hex(0xffffff), 0);
        lv_label_set_text(clock_date_label_, "1");

        clock_weekday_label_ = lv_label_create(clock_panel_);
        lv_obj_align(clock_weekday_label_, LV_ALIGN_TOP_RIGHT, -8, 88);
        lv_obj_set_style_text_font(clock_weekday_label_, &font_vietnamese_16, 0);
        lv_obj_set_style_text_color(clock_weekday_label_, lv_color_hex(0x9fd0ff), 0);
        lv_label_set_text(clock_weekday_label_, "Thu 2");

        // Ngày âm lịch nhỏ dưới thứ
        clock_day_label_ = lv_label_create(clock_panel_);
        lv_obj_align(clock_day_label_, LV_ALIGN_TOP_RIGHT, -8, 108);
        lv_obj_set_style_text_font(clock_day_label_, &font_vietnamese_16, 0);
        lv_obj_set_style_text_color(clock_day_label_, lv_color_hex(0xe6b800), 0);
        lv_label_set_text(clock_day_label_, "");

        // ── Nút đóng clock (X) — góc trên trái, trên battery ────────────
        lv_obj_t* close_btn = lv_button_create(clock_panel_);
        lv_obj_set_size(close_btn, 36, 24);
        lv_obj_align(close_btn, LV_ALIGN_TOP_LEFT, 8, 36);
        lv_obj_set_style_bg_color(close_btn, lv_color_hex(0x444444), 0);
        lv_obj_set_style_radius(close_btn, 5, 0);
        lv_obj_set_style_pad_all(close_btn, 0, 0);
        lv_obj_set_style_border_width(close_btn, 0, 0);
        lv_obj_add_event_cb(close_btn, [](lv_event_t* e) {
            auto* self = static_cast<XINGZHI_CUBE_2_0TFT_WIFI*>(lv_event_get_user_data(e));
            self->ShowClockDisplay(false);
        }, LV_EVENT_CLICKED, this);
        lv_obj_t* close_lbl = lv_label_create(close_btn);
        lv_label_set_text(close_lbl, LV_SYMBOL_CLOSE);
        lv_obj_set_style_text_color(close_lbl, lv_color_hex(0xffffff), 0);
        lv_obj_set_style_text_font(close_lbl, &lv_font_montserrat_14, 0);
        lv_obj_center(close_lbl);

        // Battery — top-left (above moon)
        clock_batt_label_ = lv_label_create(clock_panel_);
        lv_obj_align(clock_batt_label_, LV_ALIGN_TOP_LEFT, 8, 8);
        lv_obj_set_style_text_font(clock_batt_label_, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(clock_batt_label_, lv_color_hex(0x00bfff), 0);
        lv_label_set_text(clock_batt_label_, LV_SYMBOL_BATTERY_FULL);

        // Weather — bottom full width
        clock_weather_label_ = lv_label_create(clock_panel_);
        lv_obj_set_width(clock_weather_label_, DISPLAY_WIDTH - 16);
        lv_obj_set_height(clock_weather_label_, LV_SIZE_CONTENT);
        lv_obj_align(clock_weather_label_, LV_ALIGN_BOTTOM_MID, 0, -6);
        lv_label_set_long_mode(clock_weather_label_, LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_obj_set_style_text_font(clock_weather_label_, &font_vietnamese_16, 0);
        lv_obj_set_style_text_color(clock_weather_label_, lv_color_hex(0x66ccff), 0);
        lv_label_set_text(clock_weather_label_, "");

        lvgl_port_unlock();
    }

    // ── Download moon PNG từ server Pi (chạy trong background task) ────────
    // Server URL lấy từ NVS "imgserver"/"url" (mặc định hinhanh.minizjp.com).
    // Gọi với lvgl_port_lock KHÔNG được giữ — hàm tự lock khi cập nhật widget.
    void LoadMoonImageFromServer(int idx0) {
        if (!clock_moon_img_) return;
        if (idx0 < 0) idx0 = 0;
        if (idx0 > 29) idx0 = 29;

        // Đọc server base từ NVS
        char server_url[128] = "http://hinhanh.minizjp.com";
        {
            nvs_handle_t nvs_h;
            if (nvs_open("imgserver", NVS_READONLY, &nvs_h) == ESP_OK) {
                size_t len = sizeof(server_url) - 1;
                nvs_get_str(nvs_h, "url", server_url, &len);
                nvs_close(nvs_h);
            }
        }
        std::string base(server_url);
        if (base.find("http://") != 0 && base.find("https://") != 0)
            base = "http://" + base;
        while (!base.empty() && base.back() == '/') base.pop_back();

        char url[192];
        snprintf(url, sizeof(url), "%s/moon/Moon_%d.png", base.c_str(), idx0 + 1);
        ESP_LOGI(TAG, "Moon: tải %s", url);

        constexpr size_t kMaxPng = 200 * 1024;
        esp_http_client_config_t cfg = {};
        cfg.url         = url;
        cfg.timeout_ms  = 10000;
        cfg.buffer_size = 4096;
        cfg.crt_bundle_attach = esp_crt_bundle_attach;

        esp_http_client_handle_t cli = esp_http_client_init(&cfg);
        size_t total = 0;
        bool ok = false;

        if (cli) {
            if (esp_http_client_open(cli, 0) == ESP_OK) {
                int content_len = esp_http_client_fetch_headers(cli);
                int status = esp_http_client_get_status_code(cli);
                if (status == 200) {
                    size_t cap = (content_len > 0 && (size_t)content_len <= kMaxPng)
                                 ? (size_t)content_len : 16 * 1024;
                    // (Re)allocate PSRAM buffer
                    lvgl_port_lock(0);
                    if (clock_png_cap_ < cap) {
                        uint8_t* nb = (uint8_t*)heap_caps_realloc(
                            clock_png_buf_, cap, MALLOC_CAP_SPIRAM);
                        if (nb) { clock_png_buf_ = nb; clock_png_cap_ = cap; }
                    }
                    lvgl_port_unlock();

                    if (clock_png_buf_) {
                        while (total < kMaxPng) {
                            lvgl_port_lock(0);
                            int space = (int)(clock_png_cap_ - total);
                            if (space <= 0) {
                                size_t nc = std::min(clock_png_cap_ * 2, kMaxPng);
                                if (nc <= clock_png_cap_) { lvgl_port_unlock(); break; }
                                uint8_t* nb = (uint8_t*)heap_caps_realloc(
                                    clock_png_buf_, nc, MALLOC_CAP_SPIRAM);
                                if (!nb) { lvgl_port_unlock(); break; }
                                clock_png_buf_ = nb; clock_png_cap_ = nc;
                                space = (int)(clock_png_cap_ - total);
                            }
                            lvgl_port_unlock();
                            int r = esp_http_client_read(
                                cli, (char*)clock_png_buf_ + total, space);
                            if (r <= 0) break;
                            total += (size_t)r;
                        }
                        ok = (total >= 4);
                    }
                } else {
                    ESP_LOGW(TAG, "Moon: server HTTP %d", status);
                }
                esp_http_client_close(cli);
            }
            esp_http_client_cleanup(cli);
        }

        if (!ok) {
            ESP_LOGW(TAG, "Moon: tải thất bại %s", url);
            return;
        }

        // Cập nhật LVGL widget
        lvgl_port_lock(0);
        lv_memzero(&clock_png_dsc_, sizeof(clock_png_dsc_));
        clock_png_dsc_.data      = clock_png_buf_;
        clock_png_dsc_.data_size = total;
        if (lv_image_decoder_get_info(&clock_png_dsc_, &clock_png_dsc_.header) == LV_RESULT_OK) {
            lv_image_set_src(clock_moon_img_, &clock_png_dsc_);
            lv_obj_remove_flag(clock_moon_img_, LV_OBJ_FLAG_HIDDEN);
            ESP_LOGI(TAG, "Moon: hiển thị %zu bytes từ server", total);
        } else {
            ESP_LOGW(TAG, "Moon: LVGL không decode được PNG");
        }
        lvgl_port_unlock();
    }

    void UpdateClockDisplay() {
        if (!clock_panel_ || !clock_display_visible_) return;
        auto state = Application::GetInstance().GetDeviceState();
        if (state == kDeviceStateListening || state == kDeviceStateSpeaking) {
            ShowClockDisplay(false);
            return;
        }

        time_t now = time(NULL);
        struct tm* tm = localtime(&now);
        if (!tm) return;

        // ── Moon: trigger tải 1 lần/ngày trong background task ───────────
        if (tm->tm_yday != clock_moon_last_yday_) {
            clock_moon_last_yday_ = tm->tm_yday;
            // Tính lunar age → index 0..29
            int y = tm->tm_year + 1900, mo = tm->tm_mon + 1, d = tm->tm_mday;
            double jd = 367.0 * y
                - (int)(7.0 * (y + (int)((mo + 9) / 12)) / 4.0)
                + (int)(275.0 * mo / 9.0) + d + 1721013.5;
            double age = fmod(jd - 2451549.5, 29.53058867);
            if (age < 0) age += 29.53058867;
            int idx0 = (int)(age / 29.53058867 * 30.0);
            if (idx0 > 29) idx0 = 29;

            struct MoonArgs { XINGZHI_CUBE_2_0TFT_WIFI* self; int idx; };
            auto* ma = new MoonArgs{this, idx0};
            xTaskCreate([](void* arg) {
                auto* a = static_cast<MoonArgs*>(arg);
                a->self->LoadMoonImageFromServer(a->idx);
                delete a;
                vTaskDelete(nullptr);
            }, "moon_dl", 4096, ma, 2, nullptr);
        }

        char buf[64];
        int hour12 = tm->tm_hour % 12;
        if (hour12 == 0) hour12 = 12;

        lvgl_port_lock(0);

        snprintf(buf, sizeof(buf), "%d:%02d", hour12, tm->tm_min);
        lv_label_set_text(clock_hour_label_, buf);
        lv_label_set_text(clock_ampm_label_, tm->tm_hour < 12 ? "AM" : "PM");

        snprintf(buf, sizeof(buf), "Th\xc3\xa1ng %d", tm->tm_mon + 1);
        lv_label_set_text(clock_month_label_, buf);

        snprintf(buf, sizeof(buf), "%d", tm->tm_mday);
        lv_label_set_text(clock_date_label_, buf);

        static const char* wday_vi[] = {
            "Ch\xe1\xbb\xa7 Nh\xe1\xba\xadt", "Th\xe1\xbb\xa9 2", "Th\xe1\xbb\xa9 3",
            "Th\xe1\xbb\xa9 4", "Th\xe1\xbb\xa9 5", "Th\xe1\xbb\xa9 6", "Th\xe1\xbb\xa9 7"
        };
        lv_label_set_text(clock_weekday_label_, wday_vi[tm->tm_wday]);

        // Weather summary
        char wbuf[96] = "";
        WeatherVn_Get(wbuf, sizeof(wbuf));
        lv_label_set_text(clock_weather_label_, wbuf[0] ? wbuf : "");

        // Battery
        int batt = power_manager_ ? power_manager_->GetBatteryLevel() : 0;
        const char* batt_icon = batt <= 10 ? LV_SYMBOL_BATTERY_EMPTY :
                                batt <= 30 ? LV_SYMBOL_BATTERY_1 :
                                batt <= 50 ? LV_SYMBOL_BATTERY_2 :
                                batt <= 75 ? LV_SYMBOL_BATTERY_3 : LV_SYMBOL_BATTERY_FULL;
        lv_label_set_text(clock_batt_label_, batt_icon);

        lvgl_port_unlock();
    }

    void ShowClockDisplay(bool show) {
        if (!clock_panel_) return;
        if (show == clock_display_visible_) return;
        clock_display_visible_ = show;
        lvgl_port_lock(0);
        if (show) {
            lv_obj_remove_flag(clock_panel_, LV_OBJ_FLAG_HIDDEN);
            WeatherVn_Refresh();
        } else {
            lv_obj_add_flag(clock_panel_, LV_OBJ_FLAG_HIDDEN);
        }
        lvgl_port_unlock();
    }

    void StartClockDisplayTimer() {
        if (clock_display_timer_) return;
        esp_timer_create_args_t args = {};
        args.callback = [](void* arg) {
            static_cast<XINGZHI_CUBE_2_0TFT_WIFI*>(arg)->UpdateClockDisplay();
        };
        args.arg = this;
        args.name = "clock_2tft";
        esp_timer_create(&args, &clock_display_timer_);
        esp_timer_start_periodic(clock_display_timer_, 1000000); // 1 s
    }

    // ══════════════════════════════════════════════════════════════════════
    // Menu điều hướng bằng Vol+ / Vol- (chọn bằng nút BOOT)
    // ══════════════════════════════════════════════════════════════════════
    void CreateMenu() {
        if (menu_panel_) return;
        static const char* items[] = {
            "\xC4\x90\xE1\xBB\x93ng h\xE1\xBB\x93",   // Đồng hồ
            "Nh\xE1\xBA\xA1c SD",                       // Nhạc SD
            "Radio",
            "Video",
            "T\xE1\xBA\xAFt nh\xE1\xBA\xA1c",           // Tắt nhạc
            "Tho\xC3\xA1t"                              // Thoát
        };
        menu_count_ = sizeof(items) / sizeof(items[0]);

        lvgl_port_lock(0);
        auto screen = lv_screen_active();
        menu_panel_ = lv_obj_create(screen);
        lv_obj_set_size(menu_panel_, DISPLAY_WIDTH, DISPLAY_HEIGHT);
        lv_obj_align(menu_panel_, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_style_bg_color(menu_panel_, lv_color_hex(0x101418), 0);
        lv_obj_set_style_bg_opa(menu_panel_, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(menu_panel_, 0, 0);
        lv_obj_set_style_radius(menu_panel_, 0, 0);
        lv_obj_set_scrollbar_mode(menu_panel_, LV_SCROLLBAR_MODE_OFF);
        lv_obj_add_flag(menu_panel_, LV_OBJ_FLAG_HIDDEN);

        lv_obj_t* title = lv_label_create(menu_panel_);
        lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 6);
        lv_obj_set_style_text_font(title, &font_vietnamese_16, 0);
        lv_obj_set_style_text_color(title, lv_color_hex(0x58a6ff), 0);
        lv_label_set_text(title, "MENU  (Vol +/- ch\xE1\xBB\x8Dn, BOOT OK)");

        for (int i = 0; i < menu_count_; i++) {
            menu_items_[i] = lv_label_create(menu_panel_);
            lv_obj_set_width(menu_items_[i], DISPLAY_WIDTH - 40);
            lv_obj_align(menu_items_[i], LV_ALIGN_TOP_LEFT, 20, 32 + i * 32);
            lv_obj_set_style_text_font(menu_items_[i], &font_vietnamese_16, 0);
            lv_obj_set_style_text_color(menu_items_[i], lv_color_hex(0xc9d1d9), 0);
            lv_obj_set_style_pad_ver(menu_items_[i], 4, 0);
            lv_obj_set_style_pad_hor(menu_items_[i], 8, 0);
            lv_obj_set_style_radius(menu_items_[i], 6, 0);
            lv_label_set_text(menu_items_[i], items[i]);
        }
        lvgl_port_unlock();

        // Timer tự ẩn menu sau 10s không thao tác
        esp_timer_create_args_t targs = {};
        targs.callback = [](void* arg) {
            static_cast<XINGZHI_CUBE_2_0TFT_WIFI*>(arg)->ShowMenu(false);
        };
        targs.arg = this;
        targs.name = "menu_to";
        esp_timer_create(&targs, &menu_timeout_timer_);
    }

    void UpdateMenuHighlight() {
        lvgl_port_lock(0);
        for (int i = 0; i < menu_count_; i++) {
            if (!menu_items_[i]) continue;
            if (i == menu_index_) {
                lv_obj_set_style_bg_opa(menu_items_[i], LV_OPA_COVER, 0);
                lv_obj_set_style_bg_color(menu_items_[i], lv_color_hex(0x238636), 0);
                lv_obj_set_style_text_color(menu_items_[i], lv_color_hex(0xffffff), 0);
            } else {
                lv_obj_set_style_bg_opa(menu_items_[i], LV_OPA_TRANSP, 0);
                lv_obj_set_style_text_color(menu_items_[i], lv_color_hex(0xc9d1d9), 0);
            }
        }
        lvgl_port_unlock();
    }

    void ShowMenu(bool show) {
        if (!menu_panel_) return;
        menu_visible_ = show;
        lvgl_port_lock(0);
        if (show) lv_obj_remove_flag(menu_panel_, LV_OBJ_FLAG_HIDDEN);
        else      lv_obj_add_flag(menu_panel_, LV_OBJ_FLAG_HIDDEN);
        lvgl_port_unlock();
        if (show) {
            UpdateMenuHighlight();
            ArmMenuTimeout();
        }
    }

    void ArmMenuTimeout() {
        if (!menu_timeout_timer_) return;
        esp_timer_stop(menu_timeout_timer_);
        esp_timer_start_once(menu_timeout_timer_, 10 * 1000000); // 10s
    }

    void MenuMove(int dir) {
        if (!menu_visible_ || menu_count_ == 0) return;
        menu_index_ = (menu_index_ + dir + menu_count_) % menu_count_;
        UpdateMenuHighlight();
        ArmMenuTimeout();
    }

    void MenuSelect() {
        if (!menu_visible_) return;
        int sel = menu_index_;
        ShowMenu(false);
        switch (sel) {
            case 0: ShowClockDisplay(true); break;                 // Đồng hồ
            case 1: if (mp3_player_) {                              // Nhạc SD
                        Application::GetInstance().GetAudioService().EnableWakeWordDetection(false);
                        Application::GetInstance().GetAudioService().SuspendPowerManagement();
                        mp3_player_->PlayAt(0);
                    } break;
            case 2: if (!radio_mode_) StartRadio(0); break;        // Radio
            case 3: if (minitv_player_) {                          // Video
                        Application::GetInstance().GetAudioService().EnableWakeWordDetection(false);
                        Application::GetInstance().GetAudioService().SuspendPowerManagement();
                        minitv_player_->PlayAt(0);
                    } break;
            case 4:                                                // Tắt nhạc
                StreamPlayer_Stop();
                if (mp3_player_) mp3_player_->Stop();
                if (minitv_player_) minitv_player_->Stop();
                if (radio_mode_) StopRadio();
                Application::GetInstance().GetAudioService().ResumePowerManagement();
                Application::GetInstance().GetAudioService().EnableWakeWordDetection(true);
                break;
            default: break;                                        // Thoát
        }
    }

    // ══════════════════════════════════════════════════════════════════════
    // Radio online
    // ══════════════════════════════════════════════════════════════════════
    void StartRadio(int station_index = 0) {
        auto* params = new RadioStartParams2{this, station_index};

        static StackType_t*  s_radio_stack = nullptr;
        static StaticTask_t* s_radio_tcb   = nullptr;
        if (s_radio_stack) { heap_caps_free(s_radio_stack); s_radio_stack = nullptr; }
        if (s_radio_tcb)   { heap_caps_free(s_radio_tcb);   s_radio_tcb   = nullptr; }

        const size_t STACK = 4096;
        s_radio_stack = (StackType_t*)heap_caps_malloc(STACK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_radio_tcb   = (StaticTask_t*)heap_caps_malloc(sizeof(StaticTask_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!s_radio_stack || !s_radio_tcb) {
            ESP_LOGE(TAG, "StartRadio: alloc failed");
            heap_caps_free(s_radio_stack); heap_caps_free(s_radio_tcb);
            s_radio_stack = nullptr; s_radio_tcb = nullptr;
            delete params; return;
        }

        xTaskCreateStaticPinnedToCore([](void* arg) {
            auto* p = static_cast<RadioStartParams2*>(arg);
            auto* self = p->self;
            int station = p->station;
            delete p;

            StreamPlayer_Stop();

            // Stop AI if speaking
            {
                auto& app = Application::GetInstance();
                auto st = app.GetDeviceState();
                if (st == kDeviceStateListening || st == kDeviceStateSpeaking) {
                    app.ToggleChatState();
                    vTaskDelay(pdMS_TO_TICKS(500));
                }
            }

            self->radio_mode_ = true;
            self->power_save_timer_->SetEnabled(false);
            esp_wifi_set_ps(WIFI_PS_NONE);

            auto& app = Application::GetInstance();
            app.GetAudioService().EnableWakeWordDetection(false);
            app.GetAudioService().SuspendPowerManagement();

            if (!RadioPlayer_PlayStation(station)) {
                ESP_LOGE(TAG, "Radio: start failed");
                self->radio_mode_ = false;
                self->power_save_timer_->SetEnabled(true);
                app.GetAudioService().ResumePowerManagement();
                app.GetAudioService().EnableWakeWordDetection(true);
                self->GetDisplay()->ShowNotification("Radio: Lỗi!");
            } else {
                const char* name = RadioPlayer_GetStationName(station);
                self->GetDisplay()->ShowNotification(std::string("Radio: ") + name);
            }
            vTaskDelete(nullptr);
        }, "radio_start", STACK, params, 5, s_radio_stack, s_radio_tcb, tskNO_AFFINITY);
    }

    void StopRadio() {
        if (!radio_mode_) return;
        radio_mode_ = false;
        RadioPlayer_Stop();
        power_save_timer_->SetEnabled(true);
        esp_wifi_set_ps(WIFI_PS_MAX_MODEM);
        auto& app = Application::GetInstance();
        app.GetAudioService().ResumePowerManagement();
        app.GetAudioService().EnableWakeWordDetection(true);
        GetDisplay()->ShowNotification("Radio OFF");
    }

    // ══════════════════════════════════════════════════════════════════════
    // Stream music online (YouTube search via server)
    // ══════════════════════════════════════════════════════════════════════
    void StartStreamMusic(const std::string& song, const std::string& artist = "") {
        StreamPlayer_Stop();
        stream_music_mode_ = true;
        power_save_timer_->SetEnabled(false);

        struct StreamArgs { std::string song, artist; XINGZHI_CUBE_2_0TFT_WIFI* self; };
        auto* args = new StreamArgs{song, artist, this};

        static StackType_t*  s_stack = nullptr;
        static StaticTask_t* s_tcb   = nullptr;
        if (s_stack) { heap_caps_free(s_stack); s_stack = nullptr; }
        if (s_tcb)   { heap_caps_free(s_tcb);   s_tcb   = nullptr; }
        const size_t STACK = 8192;
        s_stack = (StackType_t*)heap_caps_malloc(STACK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_tcb   = (StaticTask_t*)heap_caps_malloc(sizeof(StaticTask_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!s_stack || !s_tcb) {
            ESP_LOGE(TAG, "StartStreamMusic: alloc failed");
            heap_caps_free(s_stack); heap_caps_free(s_tcb);
            s_stack = nullptr; s_tcb = nullptr;
            delete args; stream_music_mode_ = false; return;
        }

        xTaskCreateStaticPinnedToCore([](void* arg) {
            auto* a = static_cast<StreamArgs*>(arg);
            std::string s = a->song, ar = a->artist;
            auto* self = a->self;
            delete a;

            // Stop AI first
            {
                auto& app = Application::GetInstance();
                if (app.GetDeviceState() == kDeviceStateListening ||
                    app.GetDeviceState() == kDeviceStateSpeaking) {
                    app.ToggleChatState();
                    vTaskDelay(pdMS_TO_TICKS(500));
                }
            }

            int ret = StreamPlayer_SearchAndPlay(s.c_str(), ar.c_str());
            if (ret != 1) {
                self->stream_music_mode_ = false;
                self->power_save_timer_->SetEnabled(true);
                self->GetDisplay()->ShowNotification("Stream: Lỗi!");
            }
            vTaskDelete(nullptr);
        }, "stream_start", STACK, args, 3, s_stack, s_tcb, 1);
    }

    void StopStreamMusic() {
        StreamPlayer_Stop();
        stream_music_mode_ = false;
        power_save_timer_->SetEnabled(true);
        GetDisplay()->ShowNotification("Stream OFF");
    }

    // ══════════════════════════════════════════════════════════════════════
    // MCP tools: radio + stream music
    // ══════════════════════════════════════════════════════════════════════
    void RegisterStreamMcpTools() {
        auto& mcp = McpServer::GetInstance();

        // Nhạc online
        mcp.AddTool(
            "self.music.stream",
            "Nhạc online. action:play/stop. song:tên bài. artist:ca sĩ.",
            PropertyList({
                Property("action", kPropertyTypeString, std::string("play")),
                Property("song",   kPropertyTypeString, std::string("")),
                Property("artist", kPropertyTypeString, std::string("")),
            }),
            [this](const PropertyList& props) -> ReturnValue {
                std::string action = "play";
                try { action = props["action"].value<std::string>(); } catch(...) {}
                if (action == "stop") {
                    StopStreamMusic();
                    return std::string("Đã dừng nhạc");
                }
                std::string song, artist;
                try { song   = props["song"].value<std::string>();   } catch(...) {}
                try { artist = props["artist"].value<std::string>(); } catch(...) {}
                if (song.empty()) return std::string("Vui lòng nhập tên bài hát");
                StartStreamMusic(song, artist);
                return std::string("OK, đang phát: ") + song;
            }
        );

        // Radio
        mcp.AddTool(
            "self.radio.control",
            "Radio online. action:play/stop/next/previous/list. station:số 0-N.",
            PropertyList({
                Property("action",  kPropertyTypeString),
                Property("station", kPropertyTypeInteger, 0),
            }),
            [this](const PropertyList& props) -> ReturnValue {
                std::string action;
                try { action = props["action"].value<std::string>(); } catch(...) {}
                if (action == "play") {
                    int st = 0;
                    try { st = props["station"].value<int>(); } catch(...) {}
                    if (st < 0 || st >= RadioPlayer_GetStationCount()) st = 0;
                    if (radio_mode_) StopRadio();
                    StartRadio(st);
                    return std::string("Đang phát radio: ") + RadioPlayer_GetStationName(st);
                } else if (action == "stop") {
                    StopRadio();
                    return std::string("Đã tắt radio");
                } else if (action == "next") {
                    RadioPlayer_Next();
                    return std::string("Đài tiếp: ") + RadioPlayer_GetStationName(RadioPlayer_GetCurrentStation());
                } else if (action == "previous") {
                    RadioPlayer_Previous();
                    return std::string("Đài trước: ") + RadioPlayer_GetStationName(RadioPlayer_GetCurrentStation());
                } else if (action == "list") {
                    std::string list = "Danh sách đài:\n";
                    for (int i = 0; i < RadioPlayer_GetStationCount(); i++)
                        list += std::to_string(i) + ": " + RadioPlayer_GetStationName(i) + "\n";
                    return list;
                }
                return std::string("Hành động không hợp lệ: ") + action;
            }
        );
    }

    // ══════════════════════════════════════════════════════════════════════
    // Buttons
    // ══════════════════════════════════════════════════════════════════════
    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            power_save_timer_->WakeUp();

            // Nếu menu đang mở → chọn mục hiện tại
            if (menu_visible_) {
                MenuSelect();
                return;
            }
            // If clock visible → hide it
            if (clock_display_visible_) {
                ShowClockDisplay(false);
                return;
            }
            // Toggle radio with long-press; single click = AI / WiFi config
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        });

        boot_button_.OnLongPress([this]() {
            power_save_timer_->WakeUp();
            // Long press: toggle clock
            if (clock_display_visible_) {
                ShowClockDisplay(false);
            } else {
                // Stop stream/radio before showing clock
                if (stream_music_mode_) StopStreamMusic();
                if (radio_mode_) StopRadio();
                ShowClockDisplay(true);
            }
        });

        boot_button_.OnDoubleClick([this]() {
            power_save_timer_->WakeUp();
            // Double-click: mở/đóng MENU điều hướng bằng Vol+/Vol-
            if (clock_display_visible_) ShowClockDisplay(false);
            ShowMenu(!menu_visible_);
        });
    }

    // ══════════════════════════════════════════════════════════════════════
    // MCP tool: hiển thị QR trang điều khiển
    // ══════════════════════════════════════════════════════════════════════
    void RegisterQrMcpTool() {
        auto& mcp = McpServer::GetInstance();

        mcp.AddTool(
            "self.display.qr",
            "Hiện thị mã QR để truy cập trang điều khiển thiết bị qua WiFi. "
            "Chủ nhân quét mã QR để mở trang web điều khiển.",
            PropertyList({
                Property("duration_sec", kPropertyTypeInteger, 20),
            }),
            [this](const PropertyList& props) -> ReturnValue {
                int dur = 20;
                try { dur = props["duration_sec"].value<int>(); } catch(...) {}
                if (dur <= 0 || dur > 120) dur = 20;

                char qr_url[64] = "http://robot";
                esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
                if (netif) {
                    esp_netif_ip_info_t ip;
                    if (esp_netif_get_ip_info(netif, &ip) == ESP_OK && ip.ip.addr != 0)
                        snprintf(qr_url, sizeof(qr_url), "http://" IPSTR, IP2STR(&ip.ip));
                }
                qrcode_display_show(qr_url, dur * 1000);
                return std::string("QR hiển thị: ") + qr_url;
            }
        );

        // Tool ẩn QR
        mcp.AddTool(
            "self.display.hide_qr",
            "Ẩn mã QR đang hiển thị.",
            PropertyList(),
            [](const PropertyList&) -> ReturnValue {
                qrcode_display_hide();
                return std::string("Đã ẩn mã QR");
            }
        );

        // Tool đọc danh sách file trên thẻ SD
        mcp.AddTool(
            "self.sdcard.list",
            "Liệt kê các file/thư mục trên thẻ nhớ SD. path: đường dẫn con (mặc định gốc).",
            PropertyList({
                Property("path", kPropertyTypeString, std::string("")),
            }),
            [this](const PropertyList& props) -> ReturnValue {
                if (!sd_card_mounted_) return std::string("Thẻ SD chưa gắn hoặc lỗi");
                std::string sub;
                try { sub = props["path"].value<std::string>(); } catch(...) {}
                std::string full = SDCARD_MOUNT_POINT;
                if (!sub.empty()) {
                    if (sub.front() != '/') full += "/";
                    full += sub;
                }
                DIR* dir = opendir(full.c_str());
                if (!dir) return std::string("Không mở được: ") + full;
                std::string out = "Nội dung " + full + ":\n";
                int count = 0;
                struct dirent* ent;
                while ((ent = readdir(dir)) != nullptr && count < 200) {
                    out += "- ";
                    out += ent->d_name;
                    if (ent->d_type == DT_DIR) out += "/";
                    out += "\n";
                    count++;
                }
                closedir(dir);
                if (count == 0) out += "(trống)";
                return out;
            }
        );

        // Phát nhạc MP3 từ thẻ SD
        mcp.AddTool(
            "self.sdcard.music",
            "Phát nhạc MP3 từ thẻ SD. action: play/stop/next/previous/pause/resume. "
            "index: số thứ tự bài hát (0-N) khi play.",
            PropertyList({
                Property("action", kPropertyTypeString, std::string("play")),
                Property("index",  kPropertyTypeInteger, -1),
            }),
            [this](const PropertyList& props) -> ReturnValue {
                if (!mp3_player_) return std::string("Thẻ SD chưa sẵn sàng");
                std::string action = "play";
                try { action = props["action"].value<std::string>(); } catch(...) {}
                int index = -1;
                try { index = props["index"].value<int>(); } catch(...) {}

                if (action == "stop")     { mp3_player_->Stop();
                    Application::GetInstance().GetAudioService().ResumePowerManagement();
                    Application::GetInstance().GetAudioService().EnableWakeWordDetection(true);
                    return std::string("Đã dừng nhạc SD"); }
                if (action == "pause")    { mp3_player_->Pause();    return std::string("Tạm dừng"); }
                if (action == "resume")   { mp3_player_->Resume();   return std::string("Tiếp tục"); }
                if (action == "next")     { mp3_player_->Next();     return std::string("Bài tiếp"); }
                if (action == "previous") { mp3_player_->Previous(); return std::string("Bài trước"); }

                // play
                int total = mp3_player_->GetPlaylistSize();
                if (total <= 0) return std::string("Thẻ SD không có bài MP3 nào");
                // Dừng stream/radio nếu đang phát
                StreamPlayer_Stop();
                if (radio_mode_) StopRadio();
                if (index < 0) index = 0;
                if (index >= total) index = total - 1;
                // Tắt power-management để nhạc không bị giật
                Application::GetInstance().GetAudioService().EnableWakeWordDetection(false);
                Application::GetInstance().GetAudioService().SuspendPowerManagement();
                mp3_player_->PlayAt(index);
                std::string track = mp3_player_->GetPlaylistEntry(index);
                size_t pos = track.find_last_of("/");
                if (pos != std::string::npos) track = track.substr(pos + 1);
                return std::string("Đang phát SD: ") + track;
            }
        );

        // Phát video AVI từ thẻ SD
        mcp.AddTool(
            "self.sdcard.video",
            "Phát video AVI từ thẻ SD. action: play/stop/next/previous. "
            "index: số thứ tự video (0-N).",
            PropertyList({
                Property("action", kPropertyTypeString, std::string("play")),
                Property("index",  kPropertyTypeInteger, -1),
            }),
            [this](const PropertyList& props) -> ReturnValue {
                if (!minitv_player_) return std::string("Thẻ SD chưa sẵn sàng hoặc không có video AVI");
                std::string action = "play";
                try { action = props["action"].value<std::string>(); } catch(...) {}
                int index = -1;
                try { index = props["index"].value<int>(); } catch(...) {}

                if (action == "stop") {
                    minitv_player_->Stop();
                    Application::GetInstance().GetAudioService().ResumePowerManagement();
                    Application::GetInstance().GetAudioService().EnableWakeWordDetection(true);
                    return std::string("Đã dừng video");
                }
                if (action == "next")     { minitv_player_->Next();     return std::string("Video tiếp"); }
                if (action == "previous") { minitv_player_->Previous(); return std::string("Video trước"); }

                int total = minitv_player_->GetPlaylistSize();
                if (total <= 0) return std::string("Không có file AVI/MJPEG nào trong thẻ SD");
                if (index < 0) index = 0;
                if (index >= total) index = total - 1;
                // Dừng các phát khác
                StreamPlayer_Stop();
                if (mp3_player_) mp3_player_->Stop();
                if (radio_mode_) StopRadio();
                Application::GetInstance().GetAudioService().EnableWakeWordDetection(false);
                Application::GetInstance().GetAudioService().SuspendPowerManagement();
                bool ok = minitv_player_->PlayAt(index);
                if (!ok) return std::string("Lỗi phát video");
                return std::string("Đang phát: ") + minitv_player_->GetVideoName(index);
            }
        );

        ESP_LOGI(TAG, "QR MCP tools registered");
    }
    void StartServices() {
        if (robot_webserver_) return;

        // Init audio streaming services
        StreamPlayer_Init(GetAudioCodec());
        RadioPlayer_Init(GetAudioCodec());
        WeatherVn_Start(21.0285, 105.8542, "Hà Nội");
        InitializeSdPlayer();   // Trình phát MP3 từ thẻ SD
        InitializeMiniTv();     // Trình phát video AVI từ thẻ SD

        // Start control webserver
        robot_webserver_ = webserver_2tft_start();
        if (robot_webserver_) {
            char ip_url[64] = "http://robot";
            esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
            if (netif) {
                esp_netif_ip_info_t ip;
                if (esp_netif_get_ip_info(netif, &ip) == ESP_OK && ip.ip.addr != 0)
                    snprintf(ip_url, sizeof(ip_url), "http://" IPSTR, IP2STR(&ip.ip));
            }
            GetDisplay()->ShowNotification(std::string("Web: ") + ip_url);
            ESP_LOGI(TAG, "Control webserver: %s", ip_url);
        }

        ESP_LOGI(TAG, "All services started");
    }

    static void wifi_event_handler(void* arg, esp_event_base_t event_base,
                                   int32_t event_id, void* event_data) {
        auto* self = static_cast<XINGZHI_CUBE_2_0TFT_WIFI*>(arg);
        if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
            ESP_LOGI(TAG, "WiFi connected — starting services");
            self->StartServices();
        }
    }

    void RegisterWifiEventHandler() {
        esp_event_handler_register(IP_EVENT,    IP_EVENT_STA_GOT_IP,  &wifi_event_handler, this);
        esp_event_handler_register(WIFI_EVENT,  WIFI_EVENT_STA_START, &wifi_event_handler, this);
        esp_event_handler_register(WIFI_EVENT,  WIFI_EVENT_AP_START,  &wifi_event_handler, this);
    }

    void SetupNetworkCallback() {
        // WifiBoard callback — được gọi khi NetworkEvent::Connected
        auto parent_cb = network_event_callback_;
        SetNetworkEventCallback([this, parent_cb](NetworkEvent event, const std::string& data) {
            if (parent_cb) parent_cb(event, data);
            if (event == NetworkEvent::Connected) {
                ESP_LOGI(TAG, "NetworkCallback: Connected — starting services");
                StartServices();
            }
        });

        // Fallback: nếu cả hai cơ chế trên bị bỏ lỡ, poll 2s trong 30s
        // Stack internal SRAM vì task này đọc NVS/flash
        xTaskCreate([](void* arg) {
            auto* self = static_cast<XINGZHI_CUBE_2_0TFT_WIFI*>(arg);
            for (int i = 0; i < 15; i++) {
                vTaskDelay(pdMS_TO_TICKS(2000));
                if (self->robot_webserver_) {
                    ESP_LOGI(TAG, "Delayed check: webserver already started");
                    vTaskDelete(nullptr);
                    return;
                }
                esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
                if (netif) {
                    esp_netif_ip_info_t ip_info = {};
                    if (esp_netif_get_ip_info(netif, &ip_info) == ESP_OK && ip_info.ip.addr != 0) {
                        ESP_LOGI(TAG, "Delayed check: WiFi connected, starting services");
                        self->StartServices();
                        vTaskDelete(nullptr);
                        return;
                    }
                }
            }
            ESP_LOGW(TAG, "Delayed check: WiFi not connected after 30s");
            vTaskDelete(nullptr);
        }, "web_start", 4096, this, 1, nullptr);
    }

public:
    XINGZHI_CUBE_2_0TFT_WIFI() :
        boot_button_(BOOT_BUTTON_GPIO) {
        InitializeI2c();
        InitializeGpio();
        InitializePowerManager();
        InitializePowerSaveTimer();
        InitializeSpi();
        InitializeButtons();
        InitializeSt7789Display();
        InitializeSdCard();
        RegisterWifiEventHandler();
        SetupNetworkCallback();
        RegisterStreamMcpTools();
        RegisterQrMcpTool();
        GetBacklight()->RestoreBrightness();
        // Clock overlay — create now, show on demand
        CreateClockDisplay();
        StartClockDisplayTimer();
        CreateMenu();
        // Vol+/Vol- điều hướng menu (nếu menu đang mở), ngược lại chỉnh âm lượng
        power_manager_->OnVolumeUp([this]() -> bool {
            if (menu_visible_) { MenuMove(+1); return true; }
            return false;
        });
        power_manager_->OnVolumeDown([this]() -> bool {
            if (menu_visible_) { MenuMove(-1); return true; }
            return false;
        });
        SetBoardInstance();  // expose pointer cho C interface (webserver)
    }

    virtual AudioCodec* GetAudioCodec() override {
        if (!is_device_41_found && is_device_18_found) {
            static Es8311AudioCodec audio_codec(
                i2c_bus_, I2C_NUM_1,
                AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
                AUDIO_I2S_GPIO_MCK, AUDIO_I2S_GPIO_BCLK,
                AUDIO_I2S_GPIO_WS, AUDIO_I2S_GPIO_DOUT, AUDIO_I2S_GPIO_DIN,
                AUDIO_CODEC_PA_PIN, AUDIO_CODEC_ES8311_ADDR);
            return &audio_codec;
        }
        static BoxAudioCodec audio_codec(
            i2c_bus_,
            AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_MCK, AUDIO_I2S_GPIO_BCLK,
            AUDIO_I2S_GPIO_WS, AUDIO_I2S_GPIO_DOUT, AUDIO_I2S_GPIO_DIN,
            AUDIO_CODEC_PA_PIN, AUDIO_CODEC_ES8311_ADDR,
            AUDIO_CODEC_ES7210_ADDR, AUDIO_INPUT_REFERENCE);
        return &audio_codec;
    }

    virtual Led* GetLed() override {
        static CircularStrip led(BUILTIN_LED_GPIO, 3);
        return &led;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }

    virtual Backlight* GetBacklight() override {
        static PwmBacklight backlight(DISPLAY_BACKLIGHT_PIN, DISPLAY_BACKLIGHT_OUTPUT_INVERT);
        return &backlight;
    }

    virtual bool GetBatteryLevel(int& level, bool& charging, bool& discharging) override {
        static bool last_discharging = false;
        charging    = power_manager_->IsCharging();
        discharging = power_manager_->IsDischarging();
        if (discharging != last_discharging) {
            power_save_timer_->SetEnabled(discharging);
            last_discharging = discharging;
        }
        level = power_manager_->GetBatteryLevel();
        return true;
    }

    virtual void SetPowerSaveLevel(PowerSaveLevel level) override {
        if (level != PowerSaveLevel::LOW_POWER) power_save_timer_->WakeUp();
        WifiBoard::SetPowerSaveLevel(level);
    }

    // Public accessors cho C interface
    bool IsClock() const { return clock_display_visible_; }
    void ShowClockPublic(bool show) { ShowClockDisplay(show); }
    void SetBoardInstance() {
        g_board_2tft_ptr = this;
    }

    // ── SD MP3 cho webserver ────────────────────────────────────────────────
    bool SdMounted() const { return sd_card_mounted_; }
    int  SdMp3Count() { return mp3_player_ ? mp3_player_->GetPlaylistSize() : 0; }
    const char* SdMp3Name(int i) {
        static std::string s;
        if (!mp3_player_) return "";
        s = mp3_player_->GetPlaylistEntry(i);
        size_t pos = s.find_last_of("/");
        if (pos != std::string::npos) s = s.substr(pos + 1);
        return s.c_str();
    }
    void SdMp3Play(int i) {
        if (!mp3_player_ || mp3_player_->GetPlaylistSize() <= 0) return;
        StreamPlayer_Stop();
        if (radio_mode_) StopRadio();
        if (i < 0) i = 0;
        if (i >= mp3_player_->GetPlaylistSize()) i = mp3_player_->GetPlaylistSize() - 1;
        Application::GetInstance().GetAudioService().EnableWakeWordDetection(false);
        Application::GetInstance().GetAudioService().SuspendPowerManagement();
        mp3_player_->PlayAt(i);
    }
    void SdMp3Stop() {
        if (mp3_player_) mp3_player_->Stop();
        Application::GetInstance().GetAudioService().ResumePowerManagement();
        Application::GetInstance().GetAudioService().EnableWakeWordDetection(true);
    }
    void SdMp3Next() { if (mp3_player_) mp3_player_->Next(); }

    // ── Video AVI cho webserver ─────────────────────────────────────────────
    int  SdVideoCount()  { return minitv_player_ ? minitv_player_->GetPlaylistSize() : 0; }
    const char* SdVideoName(int i) {
        static std::string s;
        if (!minitv_player_) return "";
        s = minitv_player_->GetVideoName(i);
        return s.c_str();
    }
    void SdVideoPlay(int i) {
        if (!minitv_player_ || minitv_player_->GetPlaylistSize() <= 0) return;
        StreamPlayer_Stop();
        if (mp3_player_) mp3_player_->Stop();
        if (radio_mode_) StopRadio();
        if (i < 0) i = 0;
        if (i >= minitv_player_->GetPlaylistSize()) i = minitv_player_->GetPlaylistSize() - 1;
        Application::GetInstance().GetAudioService().EnableWakeWordDetection(false);
        Application::GetInstance().GetAudioService().SuspendPowerManagement();
        minitv_player_->PlayAt(i);
    }
    void SdVideoStop() {
        if (minitv_player_) minitv_player_->Stop();
        Application::GetInstance().GetAudioService().ResumePowerManagement();
        Application::GetInstance().GetAudioService().EnableWakeWordDetection(true);
    }
    void SdVideoNext() { if (minitv_player_) minitv_player_->Next(); }
};  // end class XINGZHI_CUBE_2_0TFT_WIFI

DECLARE_BOARD(XINGZHI_CUBE_2_0TFT_WIFI);

// ── C interface cho webserver gọi clock ─────────────────────────────────
extern "C" {

void Board2tft_SetInstance(void* inst) {
    g_board_2tft_ptr = static_cast<XINGZHI_CUBE_2_0TFT_WIFI*>(inst);
}

void Board2tft_ShowClock(int mode) {
    if (!g_board_2tft_ptr) return;
    bool show = (mode == -1) ? !g_board_2tft_ptr->IsClock() : (mode != 0);
    g_board_2tft_ptr->ShowClockPublic(show);
}

int Board2tft_IsClockVisible(void) {
    return g_board_2tft_ptr ? (g_board_2tft_ptr->IsClock() ? 1 : 0) : 0;
}

// ── SD MP3 cho webserver ────────────────────────────────────────────────
int Board2tft_SdMounted(void) {
    return g_board_2tft_ptr ? (g_board_2tft_ptr->SdMounted() ? 1 : 0) : 0;
}
int Board2tft_SdMp3Count(void) {
    return g_board_2tft_ptr ? g_board_2tft_ptr->SdMp3Count() : 0;
}
const char* Board2tft_SdMp3Name(int index) {
    return g_board_2tft_ptr ? g_board_2tft_ptr->SdMp3Name(index) : "";
}
void Board2tft_SdMp3Play(int index) {
    if (g_board_2tft_ptr) g_board_2tft_ptr->SdMp3Play(index);
}
void Board2tft_SdMp3Stop(void) {
    if (g_board_2tft_ptr) g_board_2tft_ptr->SdMp3Stop();
}
void Board2tft_SdMp3Next(void) {
    if (g_board_2tft_ptr) g_board_2tft_ptr->SdMp3Next();
}

// ── Video AVI ─────────────────────────────────────────────────────────────
int Board2tft_SdVideoCount(void) {
    return g_board_2tft_ptr ? g_board_2tft_ptr->SdVideoCount() : 0;
}
const char* Board2tft_SdVideoName(int index) {
    return g_board_2tft_ptr ? g_board_2tft_ptr->SdVideoName(index) : "";
}
void Board2tft_SdVideoPlay(int index) {
    if (g_board_2tft_ptr) g_board_2tft_ptr->SdVideoPlay(index);
}
void Board2tft_SdVideoStop(void) {
    if (g_board_2tft_ptr) g_board_2tft_ptr->SdVideoStop();
}
void Board2tft_SdVideoNext(void) {
    if (g_board_2tft_ptr) g_board_2tft_ptr->SdVideoNext();
}

} // extern "C"
