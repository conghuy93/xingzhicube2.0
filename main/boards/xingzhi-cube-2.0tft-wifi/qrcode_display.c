/**
 * qrcode_display.c - QR Code display for LVGL (ESP-IDF)
 *
 * Uses the proven qrcodegen library (Project Nayuki, MIT) for encoding,
 * supporting all versions 1-40 and automatic mode/mask selection, plus
 * LVGL canvas rendering. Reliable for any URL like "http://192.168.x.x".
 */

#include "qrcode_display.h"
#include "qrcodegen.h"
#include <lvgl.h>
#include <esp_lvgl_port.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <string.h>
#include <stdlib.h>

#define TAG "QR_DISPLAY"

// Limit the version so the module size stays scannable on a 240x240 panel.
// Version 10 => 57x57 modules, more than enough for short URLs.
#define QR_MAX_VERSION 10

// ============================================================
// LVGL Display
// ============================================================

static lv_obj_t* qr_panel = NULL;
static esp_timer_handle_t qr_timer = NULL;

static void canvas_delete_cb(lv_event_t* e) {
    void* buf = lv_event_get_user_data(e);
    if (buf) heap_caps_free(buf);
}

static void qr_timer_cb(void* arg) {
    qrcode_display_hide();
}

void qrcode_display_hide(void) {
    if (!qr_panel) return;
    lvgl_port_lock(0);
    lv_obj_del(qr_panel);
    qr_panel = NULL;
    lvgl_port_unlock();

    if (qr_timer) {
        esp_timer_stop(qr_timer);
        esp_timer_delete(qr_timer);
        qr_timer = NULL;
    }
    ESP_LOGI(TAG, "QR code hidden");
}

void qrcode_display_show(const char* url, int duration_ms) {
    if (!url || strlen(url) == 0) return;

    // Hide previous if any
    if (qr_panel) {
        qrcode_display_hide();
    }

    // ---- Encode QR using qrcodegen ----
    size_t buf_len = qrcodegen_BUFFER_LEN_FOR_VERSION(QR_MAX_VERSION);
    uint8_t* qrcode  = (uint8_t*)malloc(buf_len);
    uint8_t* tempbuf = (uint8_t*)malloc(buf_len);
    if (!qrcode || !tempbuf) {
        ESP_LOGE(TAG, "Failed to allocate QR buffers");
        free(qrcode);
        free(tempbuf);
        return;
    }

    bool ok = qrcodegen_encodeText(url, tempbuf, qrcode,
                                   qrcodegen_Ecc_MEDIUM,
                                   qrcodegen_VERSION_MIN, QR_MAX_VERSION,
                                   qrcodegen_Mask_AUTO, true);
    free(tempbuf);
    if (!ok) {
        ESP_LOGE(TAG, "Failed to encode QR for: %s", url);
        free(qrcode);
        return;
    }

    int qr_size = qrcodegen_getSize(qrcode);
    ESP_LOGI(TAG, "QR encoded: %dx%d modules, url=%s", qr_size, qr_size, url);

    // Calculate module pixel size for 240x240 display
    // Reserve space for title text (~30px top) and URL text (~25px bottom)
    int available = 240 - 55;  // ~185 pixels for QR
    int module_px = available / qr_size;
    if (module_px < 2) module_px = 2;
    int qr_px = module_px * qr_size;

    lvgl_port_lock(0);

    lv_obj_t* screen = lv_screen_active();

    // Create overlay panel
    qr_panel = lv_obj_create(screen);
    lv_obj_set_size(qr_panel, 240, 240);
    lv_obj_set_pos(qr_panel, 0, 0);
    lv_obj_set_style_bg_color(qr_panel, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(qr_panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(qr_panel, 0, 0);
    lv_obj_set_style_radius(qr_panel, 0, 0);
    lv_obj_set_style_pad_all(qr_panel, 0, 0);
    lv_obj_clear_flag(qr_panel, LV_OBJ_FLAG_SCROLLABLE);

    // Title label
    lv_obj_t* title = lv_label_create(qr_panel);
    lv_label_set_text(title, LV_SYMBOL_WIFI " Web Control");
    lv_obj_set_style_text_color(title, lv_color_black(), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_14, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 4);

    // Container for the QR modules with a white quiet zone
    lv_obj_t* qr_container = lv_obj_create(qr_panel);
    lv_obj_set_size(qr_container, qr_px + 8, qr_px + 8); // 4px quiet zone
    lv_obj_align(qr_container, LV_ALIGN_CENTER, 0, -5);
    lv_obj_set_style_bg_color(qr_container, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(qr_container, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(qr_container, 0, 0);
    lv_obj_set_style_radius(qr_container, 0, 0);
    lv_obj_set_style_pad_all(qr_container, 4, 0);
    lv_obj_clear_flag(qr_container, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_layout(qr_container, LV_LAYOUT_NONE);

    // Canvas to draw the QR code efficiently (RGB565)
    int canvas_w = qr_px;
    int canvas_h = qr_px;
    size_t cbuf_size = LV_CANVAS_BUF_SIZE(canvas_w, canvas_h, 16, LV_DRAW_BUF_STRIDE_ALIGN);
    void* canvas_buf = heap_caps_malloc(cbuf_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!canvas_buf) {
        canvas_buf = heap_caps_malloc(cbuf_size, MALLOC_CAP_8BIT);
    }

    if (canvas_buf) {
        lv_obj_t* canvas = lv_canvas_create(qr_container);
        lv_canvas_set_buffer(canvas, canvas_buf, canvas_w, canvas_h, LV_COLOR_FORMAT_RGB565);
        lv_canvas_fill_bg(canvas, lv_color_white(), LV_OPA_COVER);
        lv_obj_align(canvas, LV_ALIGN_CENTER, 0, 0);

        // Draw modules
        for (int y = 0; y < qr_size; y++) {
            for (int x = 0; x < qr_size; x++) {
                if (qrcodegen_getModule(qrcode, x, y)) {
                    for (int dy = 0; dy < module_px; dy++) {
                        for (int dx = 0; dx < module_px; dx++) {
                            lv_canvas_set_px(canvas, x * module_px + dx, y * module_px + dy,
                                             lv_color_black(), LV_OPA_COVER);
                        }
                    }
                }
            }
        }

        // Store buffer pointer for cleanup
        lv_obj_add_event_cb(canvas, canvas_delete_cb, LV_EVENT_DELETE, canvas_buf);
    } else {
        ESP_LOGW(TAG, "Canvas alloc failed, drawing with objects");
        // Fallback: draw with rectangles
        for (int y = 0; y < qr_size; y++) {
            for (int x = 0; x < qr_size; x++) {
                if (qrcodegen_getModule(qrcode, x, y)) {
                    lv_obj_t* px = lv_obj_create(qr_container);
                    lv_obj_set_size(px, module_px, module_px);
                    lv_obj_set_pos(px, x * module_px, y * module_px);
                    lv_obj_set_style_bg_color(px, lv_color_black(), 0);
                    lv_obj_set_style_bg_opa(px, LV_OPA_COVER, 0);
                    lv_obj_set_style_border_width(px, 0, 0);
                    lv_obj_set_style_radius(px, 0, 0);
                    lv_obj_set_style_pad_all(px, 0, 0);
                }
            }
        }
    }

    // URL label at bottom
    lv_obj_t* url_label = lv_label_create(qr_panel);
    lv_label_set_text(url_label, url);
    lv_obj_set_style_text_color(url_label, lv_color_make(0x33, 0x33, 0x33), 0);
    lv_obj_set_style_text_font(url_label, &lv_font_montserrat_14, 0);
    lv_obj_set_width(url_label, 230);
    lv_obj_set_style_text_align(url_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(url_label, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_align(url_label, LV_ALIGN_BOTTOM_MID, 0, -4);

    lvgl_port_unlock();

    free(qrcode);

    ESP_LOGI(TAG, "QR code displayed: %s (module=%dpx, total=%dpx)", url, module_px, qr_px);

    // Setup auto-dismiss timer
    if (duration_ms > 0) {
        esp_timer_create_args_t timer_args = {
            .callback = qr_timer_cb,
            .arg = NULL,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "qr_dismiss",
            .skip_unhandled_events = true,
        };
        if (esp_timer_create(&timer_args, &qr_timer) == ESP_OK) {
            esp_timer_start_once(qr_timer, (uint64_t)duration_ms * 1000);
        }
    }
}
