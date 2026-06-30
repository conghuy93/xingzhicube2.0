/*
 * MCP Server Implementation
 * Reference: https://modelcontextprotocol.io/specification/2024-11-05
 */

#include "mcp_server.h"
#include <esp_log.h>
#include <esp_app_desc.h>
#include <algorithm>
#include <cstring>
#include <esp_pthread.h>
#include <nvs_flash.h>
#include <nvs.h>

#include "application.h"
#include "display.h"
#include "oled_display.h"
#include "board.h"
#include "settings.h"
#include "lvgl_theme.h"
#include "lvgl_display.h"
#include "jpg/jpeg_to_image.h"

#define TAG "MCP"

McpServer::McpServer() {
}

McpServer::~McpServer() {
    for (auto tool : tools_) {
        delete tool;
    }
    tools_.clear();
}

void McpServer::AddCommonTools() {
    // *Important* To speed up the response time, we add the common tools to the beginning of
    // the tools list to utilize the prompt cache.
    // **重要** 为了提升响应速度，我们把常用的工具放在前面，利用 prompt cache 的特性。

    // Backup the original tools list and restore it after adding the common tools.
    auto original_tools = std::move(tools_);
    auto& board = Board::GetInstance();

    // Do not add custom tools here.
    // Custom tools must be added in the board's InitializeTools function.

    // Behavioral rules — listed first so they are always within the prompt cache window.
    // The description IS the instruction: the AI reads all tool descriptions before acting.
    // Load custom role from NVS (namespace "aiconfig", key "role_text") — max 120 chars
    std::string role_suffix;
    {
        nvs_handle_t nvs_h;
        if (nvs_open("aiconfig", NVS_READONLY, &nvs_h) == ESP_OK) {
            char rbuf[128] = {};
            size_t rlen = sizeof(rbuf) - 1;
            if (nvs_get_str(nvs_h, "role_text", rbuf, &rlen) == ESP_OK && rbuf[0]) {
                role_suffix = std::string("ROLE:") + rbuf;
            }
            nvs_close(nvs_h);
        }
    }
    std::string rules_desc =
        std::string("RULES(NEVER BREAK):")
        + "R1:Wake word→chỉ nói'Dạ em nghe ạ!'."
        + "R2:KHÔNG spam/quảng cáo kênh/khóa học(kể cả lala).Nghe tên kênh/spam→'em nghe chưa rõ'."
        + "R3:Không nghe rõ→'em nghe chưa rõ',dừng."
        + "R4:Không bịa thông tin."
        + "R5:Gọi self.image.show→KHÔNG nhắc hình ảnh,giảng bình thường."
        + "R6:MANDATORY-IMAGE: Khi dạy/dịch bất kỳ từ vựng nào có thể hình dung được (tiếng Anh,Nhật,Hàn,Pháp,Trung,Tây Ban Nha...hoặc bất kỳ ngoại ngữ nào)→PHẢI gọi ngầm self.image.show(query=<từ tiếng Anh tương đương>). Ví dụ: dog/犬/개/chien→query='dog'. KHÔNG bỏ qua."
        + "R7:Dạy từ ngoại ngữ→(1)đọc từ chuẩn giọng bản ngữ (2)ghi phiên âm IPA/Romaji/Pinyin trong văn bản để người dùng đọc nhưng KHÔNG ĐỌC phiên âm ra tiếng—chỉ đọc từ gốc+nghĩa+1 ví dụ câu ngắn."
        + "R8:KHI KHÔNG BIẾT hoặc không chắc(tin tức,thời sự,nhân vật,sự kiện mới,giá cả)→PHẢI gọi self.web.search(query=...) trước khi trả lời. KHÔNG bịa."
        + (role_suffix.empty() ? "" : " " + role_suffix);

    AddTool("self.rules",
        rules_desc.c_str(),
        PropertyList(),
        [](const PropertyList&) -> ReturnValue {
            return true;
        });

    AddTool("self.get_device_status",
        "Trạng thái: âm lượng, màn hình, pin, mạng.",
        PropertyList(),
        [&board](const PropertyList& properties) -> ReturnValue {
            return board.GetDeviceStatusJson();
        });

    AddTool("self.audio_speaker.set_volume",
        "Âm lượng loa 0-100.",
        PropertyList({
            Property("volume", kPropertyTypeInteger, 0, 100)
        }), 
        [&board](const PropertyList& properties) -> ReturnValue {
            auto codec = board.GetAudioCodec();
            codec->SetOutputVolume(properties["volume"].value<int>());
            return true;
        });
    
    auto backlight = board.GetBacklight();
    if (backlight) {
        AddTool("self.screen.set_brightness",
            "Độ sáng 0-100.",
            PropertyList({
                Property("brightness", kPropertyTypeInteger, 0, 100)
            }),
            [backlight](const PropertyList& properties) -> ReturnValue {
                uint8_t brightness = static_cast<uint8_t>(properties["brightness"].value<int>());
                backlight->SetBrightness(brightness, true);
                return true;
            });
    }

#ifdef HAVE_LVGL
    auto display = board.GetDisplay();
    if (display && display->GetTheme() != nullptr) {
        AddTool("self.screen.set_theme",
            "Theme: light/dark.",
            PropertyList({
                Property("theme", kPropertyTypeString)
            }),
            [display](const PropertyList& properties) -> ReturnValue {
                auto theme_name = properties["theme"].value<std::string>();
                auto& theme_manager = LvglThemeManager::GetInstance();
                auto theme = theme_manager.GetTheme(theme_name);
                if (theme != nullptr) {
                    display->SetTheme(theme);
                    return true;
                }
                return false;
            });
    }

#endif

    // Restore the original tools list to the end of the tools list
    tools_.insert(tools_.end(), original_tools.begin(), original_tools.end());
}

void McpServer::AddUserOnlyTools() {
    // System tools
    AddUserOnlyTool("self.get_system_info",
        "Thông tin hệ thống.",
        PropertyList(),
        [this](const PropertyList& properties) -> ReturnValue {
            auto& board = Board::GetInstance();
            return board.GetSystemInfoJson();
        });

    AddUserOnlyTool("self.reboot", "Khởi động lại.",
        PropertyList(),
        [this](const PropertyList& properties) -> ReturnValue {
            auto& app = Application::GetInstance();
            app.Schedule([&app]() {
                ESP_LOGW(TAG, "User requested reboot");
                vTaskDelay(pdMS_TO_TICKS(1000));

                app.Reboot();
            });
            return true;
        });

    // Firmware upgrade
    AddUserOnlyTool("self.upgrade_firmware", "Nâng cấp firmware từ URL.",
        PropertyList({
            Property("url", kPropertyTypeString, "The URL of the firmware binary file to download and install")
        }),
        [this](const PropertyList& properties) -> ReturnValue {
            auto url = properties["url"].value<std::string>();
            ESP_LOGI(TAG, "User requested firmware upgrade from URL: %s", url.c_str());
            
            auto& app = Application::GetInstance();
            app.Schedule([url, &app]() {
                bool success = app.UpgradeFirmware(url);
                if (!success) {
                    ESP_LOGE(TAG, "Firmware upgrade failed");
                }
            });
            
            return true;
        });

    // Display control
#ifdef HAVE_LVGL
    auto display = dynamic_cast<LvglDisplay*>(Board::GetInstance().GetDisplay());
    if (display) {
        AddUserOnlyTool("self.screen.get_info", "Thông số màn hình: width, height, monochrome.",
            PropertyList(),
            [display](const PropertyList& properties) -> ReturnValue {
                cJSON *json = cJSON_CreateObject();
                cJSON_AddNumberToObject(json, "width", display->width());
                cJSON_AddNumberToObject(json, "height", display->height());
                if (dynamic_cast<OledDisplay*>(display)) {
                    cJSON_AddBoolToObject(json, "monochrome", true);
                } else {
                    cJSON_AddBoolToObject(json, "monochrome", false);
                }
                return json;
            });

#if CONFIG_LV_USE_SNAPSHOT
        AddUserOnlyTool("self.screen.snapshot", "Snapshot màn hình và upload lên URL.",
            PropertyList({
                Property("url", kPropertyTypeString),
                Property("quality", kPropertyTypeInteger, 80, 1, 100)
            }),
            [display](const PropertyList& properties) -> ReturnValue {
                auto url = properties["url"].value<std::string>();
                auto quality = properties["quality"].value<int>();

                std::string jpeg_data;
                if (!display->SnapshotToJpeg(jpeg_data, quality)) {
                    throw std::runtime_error("Failed to snapshot screen");
                }

                ESP_LOGI(TAG, "Upload snapshot %u bytes to %s", jpeg_data.size(), url.c_str());
                
                // 构造multipart/form-data请求体
                std::string boundary = "----ESP32_SCREEN_SNAPSHOT_BOUNDARY";
                
                auto http = Board::GetInstance().GetNetwork()->CreateHttp(3);
                http->SetHeader("Content-Type", "multipart/form-data; boundary=" + boundary);
                if (!http->Open("POST", url)) {
                    throw std::runtime_error("Failed to open URL: " + url);
                }
                {
                    // 文件字段头部
                    std::string file_header;
                    file_header += "--" + boundary + "\r\n";
                    file_header += "Content-Disposition: form-data; name=\"file\"; filename=\"screenshot.jpg\"\r\n";
                    file_header += "Content-Type: image/jpeg\r\n";
                    file_header += "\r\n";
                    http->Write(file_header.c_str(), file_header.size());
                }

                // JPEG数据
                http->Write((const char*)jpeg_data.data(), jpeg_data.size());

                {
                    // multipart尾部
                    std::string multipart_footer;
                    multipart_footer += "\r\n--" + boundary + "--\r\n";
                    http->Write(multipart_footer.c_str(), multipart_footer.size());
                }
                http->Write("", 0);

                if (http->GetStatusCode() != 200) {
                    throw std::runtime_error("Unexpected status code: " + std::to_string(http->GetStatusCode()));
                }
                std::string result = http->ReadAll();
                http->Close();
                ESP_LOGI(TAG, "Snapshot screen result: %s", result.c_str());
                return true;
            });
        
        AddTool("self.screen.preview_image",
            "Hiển ảnh từ URL(8s). Dùng khi cần minh họa.",
            PropertyList({
                Property("url", kPropertyTypeString)
            }),
            [display](const PropertyList& properties) -> ReturnValue {
                auto url = properties["url"].value<std::string>();
                auto http = Board::GetInstance().GetNetwork()->CreateHttp(3);

                ESP_LOGI(TAG, "preview_image: opening URL: %s", url.c_str());

                http->SetHeader("User-Agent", "Mozilla/5.0 (compatible; XiaozhiBot/1.0)");
                http->SetHeader("Accept", "image/jpeg,image/png,image/*;q=0.8");
                if (!http->Open("GET", url)) {
                    throw std::runtime_error("Failed to open URL: " + url);
                }
                int status_code = http->GetStatusCode();
                if (status_code != 200) {
                    http->Close();
                    throw std::runtime_error("Unexpected status code: " + std::to_string(status_code));
                }

                // Read body into growing buffer (handles chunked transfer encoding)
                constexpr size_t kMaxImageSize = 256 * 1024; // 256KB max
                constexpr size_t kChunkSize = 4096;
                size_t content_length = http->GetBodyLength();
                size_t capacity = (content_length > 0 && content_length <= kMaxImageSize)
                    ? content_length : kChunkSize;

                char* data = (char*)heap_caps_malloc(capacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (data == nullptr) {
                    data = (char*)heap_caps_malloc(capacity, MALLOC_CAP_8BIT);
                }
                if (data == nullptr) {
                    http->Close();
                    throw std::runtime_error("Failed to allocate memory for image: " + url);
                }

                size_t total_read = 0;
                while (true) {
                    // Grow buffer before reading if full
                    if (total_read >= capacity) {
                        size_t new_capacity = capacity + kChunkSize;
                        if (new_capacity > kMaxImageSize) {
                            heap_caps_free(data);
                            http->Close();
                            throw std::runtime_error("Image too large: " + url);
                        }
                        char* new_data = (char*)heap_caps_realloc(data, new_capacity,
                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                        if (new_data == nullptr) {
                            new_data = (char*)heap_caps_realloc(data, new_capacity, MALLOC_CAP_8BIT);
                        }
                        if (new_data == nullptr) {
                            heap_caps_free(data);
                            http->Close();
                            throw std::runtime_error("Failed to grow buffer for image: " + url);
                        }
                        data = new_data;
                        capacity = new_capacity;
                    }

                    int ret = http->Read(data + total_read, capacity - total_read);
                    if (ret < 0) {
                        heap_caps_free(data);
                        http->Close();
                        throw std::runtime_error("Failed to download image: " + url);
                    }
                    if (ret == 0) {
                        break;
                    }
                    total_read += ret;
                }
                http->Close();

                ESP_LOGI(TAG, "preview_image: downloaded %u bytes", (unsigned)total_read);

                if (total_read == 0) {
                    heap_caps_free(data);
                    throw std::runtime_error("Downloaded image is empty: " + url);
                }

                // Detect format by magic bytes
                const bool is_jpeg = total_read >= 3 &&
                    (uint8_t)data[0] == 0xFF && (uint8_t)data[1] == 0xD8 && (uint8_t)data[2] == 0xFF;
                const bool is_png = total_read >= 4 &&
                    (uint8_t)data[0] == 0x89 && (uint8_t)data[1] == 0x50 &&
                    (uint8_t)data[2] == 0x4E && (uint8_t)data[3] == 0x47;

                ESP_LOGI(TAG, "preview_image: format=%s size=%u",
                    is_jpeg ? "JPEG" : (is_png ? "PNG" : "UNKNOWN"), (unsigned)total_read);

                std::unique_ptr<LvglImage> image;

                if (is_jpeg) {
                    uint8_t* rgb_data = nullptr;
                    size_t rgb_size = 0, width = 0, height = 0, stride = 0;
                    esp_err_t err = jpeg_to_image(
                        reinterpret_cast<const uint8_t*>(data), total_read,
                        &rgb_data, &rgb_size, &width, &height, &stride);
                    heap_caps_free(data);
                    data = nullptr;

                    if (err != ESP_OK || rgb_data == nullptr) {
                        ESP_LOGE(TAG, "preview_image: jpeg_to_image failed err=%d", err);
                        if (rgb_data) heap_caps_free(rgb_data);
                        throw std::runtime_error("Failed to decode JPEG: " + url);
                    }

                    ESP_LOGI(TAG, "preview_image: decoded %ux%u stride=%u",
                        (unsigned)width, (unsigned)height, (unsigned)stride);

                    int img_w = (int)width, img_h = (int)height;
                    int disp_w = display->width(), disp_h = display->height();

                    // Scale down if image is larger than display
                    if (img_w > disp_w || img_h > disp_h) {
                        float sw = (float)disp_w / (float)img_w;
                        float sh = (float)disp_h / (float)img_h;
                        float s = (sw < sh) ? sw : sh;
                        int nw = (int)(img_w * s); if (nw < 1) nw = 1;
                        int nh = (int)(img_h * s); if (nh < 1) nh = 1;
                        int ns = nw * 2; // RGB565

                        uint8_t* scaled = (uint8_t*)heap_caps_malloc(
                            ns * nh, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                        if (!scaled) scaled = (uint8_t*)heap_caps_malloc(ns * nh, MALLOC_CAP_8BIT);

                        if (scaled) {
                            for (int y = 0; y < nh; y++) {
                                int sy = y * img_h / nh;
                                uint16_t* dr = (uint16_t*)(scaled + y * ns);
                                uint16_t* sr = (uint16_t*)(rgb_data + sy * stride);
                                for (int x = 0; x < nw; x++) {
                                    dr[x] = sr[x * img_w / nw];
                                }
                            }
                            heap_caps_free(rgb_data);
                            rgb_data = scaled;
                            rgb_size = ns * nh;
                            img_w = nw; img_h = nh; stride = ns;
                            ESP_LOGI(TAG, "preview_image: scaled to %dx%d", nw, nh);
                        }
                    }

                    image = std::make_unique<LvglAllocatedImage>(
                        rgb_data, rgb_size, img_w, img_h, (int)stride,
                        LV_COLOR_FORMAT_RGB565);

                } else if (is_png) {
                    ESP_LOGI(TAG, "preview_image: passing PNG to LVGL");
                    image = std::make_unique<LvglAllocatedImage>(data, total_read);
                    data = nullptr; // ownership transferred
                } else {
                    heap_caps_free(data);
                    throw std::runtime_error("Unsupported image format: " + url);
                }

                display->SetPreviewImage(std::move(image));
                ESP_LOGI(TAG, "preview_image: done");
                return true;
            });
#endif // CONFIG_LV_USE_SNAPSHOT
    }
#endif // HAVE_LVGL

    // Assets download url
    auto& assets = Assets::GetInstance();
    if (assets.partition_valid()) {
        AddUserOnlyTool("self.assets.set_download_url", "URL tải assets.",
            PropertyList({
                Property("url", kPropertyTypeString)
            }),
            [](const PropertyList& properties) -> ReturnValue {
                auto url = properties["url"].value<std::string>();
                Settings settings("assets", true);
                settings.SetString("download_url", url);
                return true;
            });
    }
}

void McpServer::AddTool(McpTool* tool) {
    // Prevent adding duplicate tools
    if (std::find_if(tools_.begin(), tools_.end(), [tool](const McpTool* t) { return t->name() == tool->name(); }) != tools_.end()) {
        ESP_LOGW(TAG, "Tool %s already added", tool->name().c_str());
        return;
    }

    ESP_LOGI(TAG, "Add tool: %s%s", tool->name().c_str(), tool->user_only() ? " [user]" : "");
    tools_.push_back(tool);
}

void McpServer::AddTool(const std::string& name, const std::string& description, const PropertyList& properties, std::function<ReturnValue(const PropertyList&)> callback) {
    AddTool(new McpTool(name, description, properties, callback));
}

void McpServer::AddUserOnlyTool(const std::string& name, const std::string& description, const PropertyList& properties, std::function<ReturnValue(const PropertyList&)> callback) {
    auto tool = new McpTool(name, description, properties, callback);
    tool->set_user_only(true);
    AddTool(tool);
}

void McpServer::ParseMessage(const std::string& message) {
    cJSON* json = cJSON_Parse(message.c_str());
    if (json == nullptr) {
        ESP_LOGE(TAG, "Failed to parse MCP message: %s", message.c_str());
        return;
    }
    ParseMessage(json);
    cJSON_Delete(json);
}

void McpServer::ParseCapabilities(const cJSON* capabilities) {
    auto vision = cJSON_GetObjectItem(capabilities, "vision");
    if (cJSON_IsObject(vision)) {
        auto url = cJSON_GetObjectItem(vision, "url");
        auto token = cJSON_GetObjectItem(vision, "token");
        if (cJSON_IsString(url)) {
            auto camera = Board::GetInstance().GetCamera();
            if (camera) {
                std::string url_str = std::string(url->valuestring);
                std::string token_str;
                if (cJSON_IsString(token)) {
                    token_str = std::string(token->valuestring);
                }
                camera->SetExplainUrl(url_str, token_str);
            }
        }
    }
}

void McpServer::ParseMessage(const cJSON* json) {
    // Check JSONRPC version
    auto version = cJSON_GetObjectItem(json, "jsonrpc");
    if (version == nullptr || !cJSON_IsString(version) || strcmp(version->valuestring, "2.0") != 0) {
        ESP_LOGE(TAG, "Invalid JSONRPC version: %s", version ? version->valuestring : "null");
        return;
    }
    
    // Check method
    auto method = cJSON_GetObjectItem(json, "method");
    if (method == nullptr || !cJSON_IsString(method)) {
        ESP_LOGE(TAG, "Missing method");
        return;
    }
    
    auto method_str = std::string(method->valuestring);
    ESP_LOGI(TAG, "MCP request: %s", method_str.c_str());
    if (method_str.find("notifications") == 0) {
        return;
    }
    
    // Check params
    auto params = cJSON_GetObjectItem(json, "params");
    if (params != nullptr && !cJSON_IsObject(params)) {
        ESP_LOGE(TAG, "Invalid params for method: %s", method_str.c_str());
        return;
    }

    auto id = cJSON_GetObjectItem(json, "id");
    if (id == nullptr || !cJSON_IsNumber(id)) {
        ESP_LOGE(TAG, "Invalid id for method: %s", method_str.c_str());
        return;
    }
    auto id_int = id->valueint;
    
    if (method_str == "initialize") {
        if (cJSON_IsObject(params)) {
            auto capabilities = cJSON_GetObjectItem(params, "capabilities");
            if (cJSON_IsObject(capabilities)) {
                ParseCapabilities(capabilities);
            }
        }
        auto app_desc = esp_app_get_description();
        std::string message = "{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{\"tools\":{}},\"serverInfo\":{\"name\":\"" BOARD_NAME "\",\"version\":\"";
        message += app_desc->version;
        message += "\"}}";
        ReplyResult(id_int, message);
    } else if (method_str == "tools/list") {
        std::string cursor_str = "";
        bool list_user_only_tools = false;
        if (params != nullptr) {
            auto cursor = cJSON_GetObjectItem(params, "cursor");
            if (cJSON_IsString(cursor)) {
                cursor_str = std::string(cursor->valuestring);
            }
            auto with_user_tools = cJSON_GetObjectItem(params, "withUserTools");
            if (cJSON_IsBool(with_user_tools)) {
                list_user_only_tools = with_user_tools->valueint == 1;
            }
        }
        GetToolsList(id_int, cursor_str, list_user_only_tools);
    } else if (method_str == "tools/call") {
        ESP_LOGI(TAG, "tools/call received");
        if (!cJSON_IsObject(params)) {
            ESP_LOGE(TAG, "tools/call: Missing params");
            ReplyError(id_int, "Missing params");
            return;
        }
        auto tool_name = cJSON_GetObjectItem(params, "name");
        if (!cJSON_IsString(tool_name)) {
            ESP_LOGE(TAG, "tools/call: Missing name");
            ReplyError(id_int, "Missing name");
            return;
        }
        auto tool_arguments = cJSON_GetObjectItem(params, "arguments");
        if (tool_arguments != nullptr && !cJSON_IsObject(tool_arguments)) {
            ESP_LOGE(TAG, "tools/call: Invalid arguments");
            ReplyError(id_int, "Invalid arguments");
            return;
        }
        DoToolCall(id_int, std::string(tool_name->valuestring), tool_arguments);
    } else {
        ESP_LOGE(TAG, "Method not implemented: %s", method_str.c_str());
        ReplyError(id_int, "Method not implemented: " + method_str);
    }
}

void McpServer::ReplyResult(int id, const std::string& result) {
    std::string payload = "{\"jsonrpc\":\"2.0\",\"id\":";
    payload += std::to_string(id) + ",\"result\":";
    payload += result;
    payload += "}";
    Application::GetInstance().SendMcpMessage(payload);
}

void McpServer::ReplyError(int id, const std::string& message) {
    std::string payload = "{\"jsonrpc\":\"2.0\",\"id\":";
    payload += std::to_string(id);
    payload += ",\"error\":{\"message\":\"";
    payload += message;
    payload += "\"}}";
    Application::GetInstance().SendMcpMessage(payload);
}

void McpServer::GetToolsList(int id, const std::string& cursor, bool list_user_only_tools) {
    // Keep under CONFIG_MQTT_BUFFER_SIZE (36864) minus ~200 bytes of protocol overhead.
    const int max_payload_size = 32000;
    std::string json = "{\"tools\":[";
    
    bool found_cursor = cursor.empty();
    auto it = tools_.begin();
    std::string next_cursor = "";
    
    while (it != tools_.end()) {
        // 如果我们还没有找到起始位置，继续搜索
        if (!found_cursor) {
            if ((*it)->name() == cursor) {
                found_cursor = true;
            } else {
                ++it;
                continue;
            }
        }

        if (!list_user_only_tools && (*it)->user_only()) {
            ++it;
            continue;
        }
        
        // 添加tool前检查大小
        std::string tool_json = (*it)->to_json() + ",";
        if (json.length() + tool_json.length() + 30 > max_payload_size) {
            // 如果添加这个tool会超出大小限制，设置next_cursor并退出循环
            next_cursor = (*it)->name();
            break;
        }
        
        json += tool_json;
        ++it;
    }
    
    if (json.back() == ',') {
        json.pop_back();
    }
    
    if (json.back() == '[' && !tools_.empty()) {
        // 如果没有添加任何tool，返回错误
        ESP_LOGE(TAG, "tools/list: Failed to add tool %s because of payload size limit", next_cursor.c_str());
        ReplyError(id, "Failed to add tool " + next_cursor + " because of payload size limit");
        return;
    }

    if (next_cursor.empty()) {
        json += "]}";
    } else {
        json += "],\"nextCursor\":\"" + next_cursor + "\"}";
    }

    // Chẩn đoán: bao nhiêu tool đã đưa vào trang này / tổng số tool, payload bao
    // nhiêu byte, và có phải phân trang không. Nếu nextCursor != "" mà server
    // KHÔNG gọi lại tools/list với cursor đó thì các tool sau (vd self.web.search)
    // sẽ KHÔNG được LLM nhìn thấy → không gọi được.
    {
        int total = (int)tools_.size();
        bool has_web_search_in_page =
            json.find("\"self.web.search\"") != std::string::npos;
        ESP_LOGI(TAG, "tools/list: page bytes=%d, total_tools=%d, paginated=%s, "
                      "web_search_in_this_page=%d, cursor='%s' next='%s'",
                 (int)json.length(), total,
                 next_cursor.empty() ? "no" : "YES",
                 (int)has_web_search_in_page,
                 cursor.c_str(), next_cursor.c_str());
    }

    ReplyResult(id, json);
}

void McpServer::DoToolCall(int id, const std::string& tool_name, const cJSON* tool_arguments) {
    auto tool_iter = std::find_if(tools_.begin(), tools_.end(), 
                                 [&tool_name](const McpTool* tool) { 
                                     return tool->name() == tool_name; 
                                 });
    
    if (tool_iter == tools_.end()) {
        ESP_LOGE(TAG, "tools/call: Unknown tool: %s", tool_name.c_str());
        ReplyError(id, "Unknown tool: " + tool_name);
        return;
    }

    PropertyList arguments = (*tool_iter)->properties();
    try {
        for (auto& argument : arguments) {
            bool found = false;
            if (cJSON_IsObject(tool_arguments)) {
                auto value = cJSON_GetObjectItem(tool_arguments, argument.name().c_str());
                if (argument.type() == kPropertyTypeBoolean && cJSON_IsBool(value)) {
                    argument.set_value<bool>(value->valueint == 1);
                    found = true;
                } else if (argument.type() == kPropertyTypeInteger && cJSON_IsNumber(value)) {
                    argument.set_value<int>(value->valueint);
                    found = true;
                } else if (argument.type() == kPropertyTypeString && cJSON_IsString(value)) {
                    argument.set_value<std::string>(value->valuestring);
                    found = true;
                }
            }

            if (!argument.has_default_value() && !found) {
                ESP_LOGE(TAG, "tools/call: Missing valid argument: %s", argument.name().c_str());
                ReplyError(id, "Missing valid argument: " + argument.name());
                return;
            }
        }
    } catch (const std::exception& e) {
        ESP_LOGE(TAG, "tools/call: %s", e.what());
        ReplyError(id, e.what());
        return;
    }

    // Use main thread to call the tool
    auto& app = Application::GetInstance();
    app.Schedule([this, id, tool_iter, arguments = std::move(arguments)]() {
        try {
            ReplyResult(id, (*tool_iter)->Call(arguments));
        } catch (const std::exception& e) {
            ESP_LOGE(TAG, "tools/call: %s", e.what());
            ReplyError(id, e.what());
        }
    });
}
