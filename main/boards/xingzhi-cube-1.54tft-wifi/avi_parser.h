#ifndef _AVI_PARSER_H_
#define _AVI_PARSER_H_

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <freertos/semphr.h>
#include <esp_log.h>
#include <esp_heap_caps.h>

enum class AVIChunkType {
    VIDEO,
    AUDIO
};

// Simple AVI container parser for MJPEG+PCM files.
// Each instance owns a FILE* and tracks position independently,
// so video and audio tasks can each have their own parser.
class AVIParser {
public:
    AVIParser(const char* filename, AVIChunkType required_type,
              SemaphoreHandle_t io_mutex = nullptr)
        : required_type_(required_type), io_mutex_(io_mutex)
    {
        strncpy(filename_, filename, sizeof(filename_) - 1);
        filename_[sizeof(filename_) - 1] = '\0';
    }

    ~AVIParser() { Close(); }

    AVIParser(const AVIParser&) = delete;
    AVIParser& operator=(const AVIParser&) = delete;

    bool Open() {
        Lock();
        file_ = fopen(filename_, "rb");
        if (!file_) {
            ESP_LOGE(TAG, "Cannot open: %s", filename_);
            Unlock();
            return false;
        }
        // Use a PSRAM DMA buffer for stdio buffering.
        // ESP32-S3 SDMMC can DMA directly to/from PSRAM. Using PSRAM instead of
        // internal SRAM avoids competing for the scarce ~181KB internal DMA pool
        // that WiFi and other drivers also need.
        file_buf_ = heap_caps_malloc(FILE_BUF_SIZE, MALLOC_CAP_SPIRAM);
        read_scratch_ = heap_caps_malloc(FILE_BUF_SIZE, MALLOC_CAP_SPIRAM);
        if (!file_buf_ || !read_scratch_) {
            ESP_LOGE(TAG, "Failed to allocate AVI I/O buffers");
            Close();
            Unlock();
            return false;
        }
        if (file_buf_) {
            setvbuf(file_, (char*)file_buf_, _IOFBF, FILE_BUF_SIZE);
        }

        // RIFF header
        ChunkHeader hdr;
        if (!ReadChunkHeader(&hdr) || strncmp(hdr.id, "RIFF", 4) != 0) {
            ESP_LOGE(TAG, "Not RIFF"); Close(); Unlock(); return false;
        }
        char riff_type[4];
        if (ReadBytes(riff_type, sizeof(riff_type)) != sizeof(riff_type) || strncmp(riff_type, "AVI ", 4) != 0) {
            ESP_LOGE(TAG, "Not AVI"); Close(); Unlock(); return false;
        }

        // Find movi LIST, parse headers along the way
        while (!feof(file_) && !ferror(file_)) {
            if (!ReadChunkHeader(&hdr)) break;
            if (strncmp(hdr.id, "LIST", 4) == 0) {
                char list_type[4];
                if (ReadBytes(list_type, sizeof(list_type)) != sizeof(list_type)) break;
                uint32_t list_remaining = hdr.size - 4;

                if (strncmp(list_type, "hdrl", 4) == 0) {
                    ParseHeaderList(list_remaining);
                } else if (strncmp(list_type, "movi", 4) == 0) {
                    movi_pos_ = ftell(file_);
                    movi_len_ = list_remaining;
                    movi_remaining_ = list_remaining;
                    ESP_LOGI(TAG, "movi: pos=%ld len=%u fps=%d audio=%dHz/%dch/%dbit",
                             movi_pos_, movi_len_, fps_,
                             audio_sample_rate_, audio_channels_, audio_bits_per_sample_);
                    break;
                } else {
                    fseek(file_, list_remaining, SEEK_CUR);
                }
            } else {
                fseek(file_, hdr.size, SEEK_CUR);
            }
        }

        if (movi_pos_ == 0) {
            ESP_LOGE(TAG, "No movi list found"); Close(); Unlock(); return false;
        }
        Unlock();
        return true;
    }

    void Close() {
        if (file_) { fclose(file_); file_ = nullptr; }
        if (file_buf_) { heap_caps_free(file_buf_); file_buf_ = nullptr; }
        if (read_scratch_) { heap_caps_free(read_scratch_); read_scratch_ = nullptr; }
    }

    // Returns size of next matching chunk, 0 if no more, (size_t)-1 on SD read error.
    // *buffer is caller-allocated (PSRAM), may be reallocated if chunk is larger.
    // Automatically recovers by reopening file after 3 consecutive SD errors.
    size_t GetNextChunk(uint8_t** buffer, size_t* buf_capacity) {
        if (!file_ || movi_pos_ == 0) return 0;

        Lock();
    retry:
        ChunkHeader hdr;
        if (!ReadChunkHeader(&hdr)) {
            if (ferror(file_)) {
                sd_error_count_++;
                ESP_LOGW(TAG, "SD error on chunk header, count=%d", sd_error_count_);
                if (sd_error_count_ >= 3) {
                    ESP_LOGW(TAG, "Too many SD errors, reopening file...");
                    sd_error_count_ = 0;
                    if (ReopenAndSeekUnsafe()) {
                        goto retry;
                    }
                    Unlock();
                    return (size_t)-1;
                }
            }
            Unlock();
            return (ferror(file_)) ? (size_t)-1 : 0;
        }
        movi_remaining_ -= 8;
        if (hdr.size > movi_remaining_) goto retry;

        bool wanted = (required_type_ == AVIChunkType::VIDEO && strncmp(hdr.id, "00dc", 4) == 0) ||
                      (required_type_ == AVIChunkType::AUDIO && strncmp(hdr.id, "01wb", 4) == 0);

        if (wanted && hdr.size > 0) {
            // Sanity check: reject absurdly large chunks (corrupted header)
            if (hdr.size > 10 * 1024 * 1024) {
                ESP_LOGE(TAG, "Rejecting absurdly large chunk: %u", hdr.size);
                fseek(file_, hdr.size, SEEK_CUR);
                movi_remaining_ -= hdr.size;
                SkipPadding(hdr.size);
                goto retry;
            }
            if (hdr.size > *buf_capacity) {
                uint8_t* nb = (uint8_t*)heap_caps_realloc(*buffer, hdr.size, MALLOC_CAP_SPIRAM);
                if (!nb) {
                    ESP_LOGE(TAG, "Realloc %u failed", hdr.size);
                    fseek(file_, hdr.size, SEEK_CUR);
                    movi_remaining_ -= hdr.size;
                    SkipPadding(hdr.size);
                    goto retry;
                }
                *buffer = nb;
                *buf_capacity = hdr.size;
            }
            size_t r = ReadSafe(*buffer, hdr.size);
            movi_remaining_ -= hdr.size;
            SkipPadding(hdr.size);
            if (r != hdr.size) {
                if (ferror(file_)) {
                    sd_error_count_++;
                    ESP_LOGW(TAG, "SD error on data chunk, count=%d", sd_error_count_);
                    if (sd_error_count_ >= 3) {
                        ESP_LOGW(TAG, "Too many SD errors, reopening file...");
                        sd_error_count_ = 0;
                        if (ReopenAndSeekUnsafe()) {
                            goto retry;
                        }
                        Unlock();
                        return (size_t)-1;
                    }
                    Unlock();
                    return (size_t)-1;
                }
                Unlock();
                return 0;
            }
            sd_error_count_ = 0;
            Unlock();
            return hdr.size;
        }

        // Skip unwanted chunk
        fseek(file_, hdr.size, SEEK_CUR);
        movi_remaining_ -= hdr.size;
        SkipPadding(hdr.size);
        goto retry;
    }

    void Rewind() {
        Lock();
        if (file_ && movi_pos_ > 0) {
            fseek(file_, movi_pos_, SEEK_SET);
            movi_remaining_ = movi_len_;
        }
        Unlock();
    }

    // Recovery: seek to movi position to retry reading from a known-good location.
    // Assumes caller holds the lock.
    bool SeekToMoviUnsafe() {
        if (!file_ || movi_pos_ == 0) return false;
        clearerr(file_);
        if (fseek(file_, movi_pos_, SEEK_SET) != 0) return false;
        movi_remaining_ = movi_len_;
        return true;
    }

    // Recovery: close and reopen the file, then seek to movi.
    // Assumes caller holds the lock.
    bool ReopenAndSeekUnsafe() {
        // Close and free existing buffers
        if (file_) { fclose(file_); file_ = nullptr; }
        if (file_buf_) { heap_caps_free(file_buf_); file_buf_ = nullptr; }
        if (read_scratch_) { heap_caps_free(read_scratch_); read_scratch_ = nullptr; }
        // Reopen
        file_ = fopen(filename_, "rb");
        if (!file_) {
            ESP_LOGE(TAG, "Reopen failed: %s", filename_);
            return false;
        }
        // Reallocate buffers from PSRAM to avoid internal SRAM pressure
        file_buf_ = heap_caps_malloc(FILE_BUF_SIZE, MALLOC_CAP_SPIRAM);
        read_scratch_ = heap_caps_malloc(FILE_BUF_SIZE, MALLOC_CAP_SPIRAM);
        if (!file_buf_ || !read_scratch_) {
            ESP_LOGE(TAG, "Reopen: failed to allocate DMA buffers");
            if (file_) { fclose(file_); file_ = nullptr; }
            if (file_buf_) { heap_caps_free(file_buf_); file_buf_ = nullptr; }
            if (read_scratch_) { heap_caps_free(read_scratch_); read_scratch_ = nullptr; }
            return false;
        }
        setvbuf(file_, (char*)file_buf_, _IOFBF, FILE_BUF_SIZE);
        clearerr(file_);
        if (fseek(file_, movi_pos_, SEEK_SET) != 0) {
            ESP_LOGE(TAG, "Reopen: seek to movi failed");
            return false;
        }
        movi_remaining_ = movi_len_;
        ESP_LOGI(TAG, "File reopened and seeked to movi");
        return true;
    }

    // Public: safe seek to movi (acquires lock).
    bool SeekToMovi() {
        Lock();
        bool ok = SeekToMoviUnsafe();
        Unlock();
        return ok;
    }

    // Public: reopen file and seek to movi (acquires lock).
    bool ReopenAndSeek() {
        Lock();
        bool ok = ReopenAndSeekUnsafe();
        Unlock();
        return ok;
    }

    // Read n bytes into dest (which may be in PSRAM or on a PSRAM-backed task stack).
    // Always read into a DMA-capable scratch buffer first, then copy to dest, so
    // SDMMC never needs to DMA directly into non-DMA memory.
    size_t ReadBytes(void* dest, size_t n) {
        uint8_t* out = static_cast<uint8_t*>(dest);
        size_t done = 0;

        while (done < n) {
            clearerr(file_);
            size_t chunk = n - done;
            if (chunk > FILE_BUF_SIZE) chunk = FILE_BUF_SIZE;
            size_t r = fread(read_scratch_, 1, chunk, file_);
            if (r > 0) {
                memcpy(out + done, read_scratch_, r);
                done += r;
            }
            if (r != chunk) {
                if (ferror(file_)) {
                    if (retry_count_ < 5) {
                        retry_count_++;
                        ESP_LOGW(TAG, "SD read error, retry %d/5", retry_count_);
                        clearerr(file_);
                        vTaskDelay(pdMS_TO_TICKS(10 * retry_count_));
                        continue;
                    }
                    retry_count_ = 0;
                    break;
                }
                break;
            }
            retry_count_ = 0;
        }
        return done;
    }

    size_t ReadSafe(uint8_t* dest, size_t n) {
        size_t r = ReadBytes(dest, n);
        if (r != n) {
            ESP_LOGW(TAG, "ReadSafe: got %u/%u bytes", r, n);
        }
        return r;
    }

    int GetFps() const { return fps_; }
    int GetAudioSampleRate() const { return audio_sample_rate_; }
    int GetAudioChannels() const { return audio_channels_; }
    int GetAudioBitsPerSample() const { return audio_bits_per_sample_; }
    bool HasAudio() const { return has_audio_; }

private:
    static constexpr const char* TAG = "AVIParser";

    void Lock() {
        if (io_mutex_) xSemaphoreTake(io_mutex_, portMAX_DELAY);
    }

    void Unlock() {
        if (io_mutex_) xSemaphoreGive(io_mutex_);
    }

    struct ChunkHeader {
        char id[4];
        uint32_t size;
    };

    bool ReadChunkHeader(ChunkHeader* h) {
        return ReadBytes(h->id, sizeof(h->id)) == sizeof(h->id) &&
               ReadBytes(&h->size, sizeof(h->size)) == sizeof(h->size);
    }

    void SkipPadding(uint32_t chunk_size) {
        if (chunk_size % 2 && movi_remaining_ > 0) {
            fseek(file_, 1, SEEK_CUR);
            movi_remaining_--;
        }
    }

    void ParseHeaderList(uint32_t remaining) {
        long end_pos = ftell(file_) + remaining;
        int stream_idx = 0;

        while (ftell(file_) < end_pos - 8 && !feof(file_)) {
            ChunkHeader hdr;
            if (!ReadChunkHeader(&hdr)) break;

            if (strncmp(hdr.id, "avih", 4) == 0) {
                if (hdr.size >= 4) {
                    uint32_t us_per_frame = 0;
                    ReadBytes(&us_per_frame, sizeof(us_per_frame));
                    if (us_per_frame > 0) fps_ = 1000000 / us_per_frame;
                    if (hdr.size > 4) fseek(file_, hdr.size - 4, SEEK_CUR);
                } else {
                    fseek(file_, hdr.size, SEEK_CUR);
                }
            } else if (strncmp(hdr.id, "LIST", 4) == 0) {
                char lt[4];
                if (ReadBytes(lt, sizeof(lt)) != sizeof(lt)) break;
                uint32_t lr = hdr.size - 4;
                if (strncmp(lt, "strl", 4) == 0) {
                    ParseStreamList(lr, stream_idx++);
                } else {
                    fseek(file_, lr, SEEK_CUR);
                }
            } else {
                fseek(file_, hdr.size, SEEK_CUR);
            }
            if (hdr.size % 2 && ftell(file_) < end_pos) fseek(file_, 1, SEEK_CUR);
        }
        fseek(file_, end_pos, SEEK_SET);
    }

    void ParseStreamList(uint32_t remaining, int stream_idx) {
        long end_pos = (long)((uint32_t)ftell(file_) + remaining);
        char stream_type[4] = {};

        while (ftell(file_) < end_pos - 8 && !feof(file_)) {
            ChunkHeader hdr;
            if (!ReadChunkHeader(&hdr)) break;

            if (strncmp(hdr.id, "strh", 4) == 0) {
                if (hdr.size >= 4) {
                    ReadBytes(stream_type, sizeof(stream_type));
                    ESP_LOGI(TAG, "strl[%d] strh type=%.4s", stream_idx, stream_type);
                    if (hdr.size > 4) fseek(file_, hdr.size - 4, SEEK_CUR);
                } else {
                    fseek(file_, hdr.size, SEEK_CUR);
                }
            } else if (strncmp(hdr.id, "strf", 4) == 0) {
                if (strncmp(stream_type, "auds", 4) == 0) {
                    // Accept WAVEFORMAT (14 bytes) or WAVEFORMATEX (16+ bytes)
                    if (hdr.size >= 14) {
                        long strf_start = ftell(file_);
                        uint16_t fmt_tag = 0, ch = 1, bps = 0, block_align = 0;
                        uint32_t sr = 16000, avg_bps = 0;
                        ReadBytes(&fmt_tag,     sizeof(fmt_tag));
                        ReadBytes(&ch,          sizeof(ch));
                        ReadBytes(&sr,          sizeof(sr));
                        ReadBytes(&avg_bps,     sizeof(avg_bps));
                        ReadBytes(&block_align, sizeof(block_align));
                        if (hdr.size >= 16) {
                            ReadBytes(&bps, sizeof(bps));
                        } else {
                            bps = (ch > 0) ? (uint16_t)((block_align * 8u) / ch) : 8;
                            if (bps == 0) bps = 8;
                        }
                        audio_channels_ = ch;
                        audio_sample_rate_ = sr;
                        audio_bits_per_sample_ = bps;
                        has_audio_ = true;
                        ESP_LOGI(TAG, "Audio: %dHz %dch %dbit fmt=%d strf=%u",
                                 sr, ch, bps, fmt_tag, hdr.size);
                        fseek(file_, strf_start + (long)hdr.size, SEEK_SET);
                    } else {
                        ESP_LOGW(TAG, "Audio strf too small (%u bytes), skipping", hdr.size);
                        fseek(file_, hdr.size, SEEK_CUR);
                    }
                } else {
                    fseek(file_, hdr.size, SEEK_CUR);
                }
            } else {
                fseek(file_, hdr.size, SEEK_CUR);
            }
            if (hdr.size % 2 && ftell(file_) < end_pos) fseek(file_, 1, SEEK_CUR);
        }
        fseek(file_, end_pos, SEEK_SET);
    }

    static constexpr size_t FILE_BUF_SIZE = 256; // Smaller to reduce internal SRAM DMA pressure
    char filename_[256];
    AVIChunkType required_type_;
    SemaphoreHandle_t io_mutex_ = nullptr;
    FILE* file_ = nullptr;
    void* file_buf_ = nullptr;
    void* read_scratch_ = nullptr;
    int retry_count_ = 0;  // Track SD read retry attempts
    int sd_error_count_ = 0;  // Consecutive SD errors for auto-recovery
    long movi_pos_ = 0;
    uint32_t movi_len_ = 0;
    uint32_t movi_remaining_ = 0;
    int fps_ = 15;
    int audio_sample_rate_ = 16000;
    int audio_channels_ = 1;
    int audio_bits_per_sample_ = 8;
    bool has_audio_ = false;
};

#endif // _AVI_PARSER_H_
