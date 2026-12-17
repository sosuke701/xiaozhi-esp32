#ifndef _DRAGON_LEDS_H_
#define _DRAGON_LEDS_H_

#include <led_strip.h>
#include <esp_log.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <functional>
#include <algorithm>

#include "config.h"

// 兩條 WS2812B 燈帶，四個區域：
//   頭部燈帶（DRAGON_LED_HEAD_GPIO）：左眼 → 右眼 → 嘴巴
//   底座燈帶（DRAGON_LED_BASE_GPIO）：底座光環 → 尾巴（光環末端接進尾巴）
// 模式：關閉 / 單色 / 火焰（閃爍的橘黃色）
class DragonLeds {
public:
    enum Target { kEyes = 1, kTail = 2, kMouth = 4, kRing = 8, kAll = 15 };
    enum class Mode { kOff, kSolid, kFlame };

    DragonLeds(gpio_num_t head_pin, gpio_num_t base_pin,
               int eye_count, int mouth_count, int tail_count, int ring_count)
        : eye_count_(eye_count), mouth_count_(mouth_count),
          tail_count_(tail_count), ring_count_(ring_count) {
        mutex_ = xSemaphoreCreateMutex();
        head_ = NewStrip(head_pin, eye_count_ * 2 + mouth_count_);
        base_ = NewStrip(base_pin, ring_count_ + tail_count_);

        // 預設：眼睛橘色常亮，嘴巴、尾巴、光環火焰
        zone_[0] = {Mode::kSolid, 255, 110, 0};  // 眼睛
        zone_[1] = {Mode::kFlame, 255, 70, 0};   // 尾巴
        zone_[2] = {Mode::kFlame, 255, 70, 0};   // 嘴巴
        zone_[3] = {Mode::kFlame, 255, 70, 0};   // 底座光環
        brightness_ = DRAGON_LED_DEFAULT_BRIGHTNESS;

        xTaskCreate(&DragonLeds::TaskEntry, "dragon_leds", 4096, this, 3, nullptr);
    }

    // 使用者操作（觸控、語音、手機）會通知待機管理，重置「久沒互動」計時
    void SetUserCallback(std::function<void()> cb) { on_user_ = std::move(cb); }

    void SetZoneQuiet(int target, Mode mode, uint8_t r, uint8_t g, uint8_t b) {
        Lock();
        for (int i = 0; i < 4; i++) {
            if (target & (1 << i)) zone_[i] = {mode, r, g, b};
        }
        Unlock();
    }

    void SetBrightnessQuiet(int percent) {
        percent = std::max(0, std::min(100, percent));
        Lock();
        brightness_ = percent;
        Unlock();
    }

    void SetZone(int target, Mode mode, uint8_t r, uint8_t g, uint8_t b) {
        SetZoneQuiet(target, mode, r, g, b);
        NotifyUser();
    }

    void SetOff(int target) {
        Lock();
        for (int i = 0; i < 4; i++) {
            if (target & (1 << i)) zone_[i].mode = Mode::kOff;
        }
        Unlock();
        NotifyUser();
    }

    void SetBrightness(int percent) {
        SetBrightnessQuiet(percent);
        NotifyUser();
    }

    // 自動調暗：100 = 正常，20 = 暗
    void SetDim(int percent) {
        percent = std::max(0, std::min(100, percent));
        Lock();
        dim_ = percent;
        Unlock();
    }

    // 雙擊用：火焰（尾巴＋嘴巴）開／關，回傳切換後是否為開
    bool ToggleTailFlame() {
        Lock();
        bool on;
        if (zone_[1].mode == Mode::kFlame) {
            zone_[1].mode = Mode::kOff;
            zone_[2].mode = Mode::kOff;
            on = false;
        } else {
            zone_[1] = {Mode::kFlame, 255, 70, 0};
            zone_[2] = {Mode::kFlame, 255, 70, 0};
            on = true;
        }
        Unlock();
        NotifyUser();
        return on;
    }

    int GetBrightness() {
        Lock();
        int b = brightness_;
        Unlock();
        return b;
    }

    // 手機網頁用：目前狀態（zones 順序：眼睛、尾巴、嘴巴、光環）
    std::string StateJson() {
        Lock();
        char buf[300];
        snprintf(buf, sizeof(buf),
                 "{\"brightness\":%d,\"zones\":["
                 "{\"mode\":%d,\"r\":%d,\"g\":%d,\"b\":%d},"
                 "{\"mode\":%d,\"r\":%d,\"g\":%d,\"b\":%d},"
                 "{\"mode\":%d,\"r\":%d,\"g\":%d,\"b\":%d},"
                 "{\"mode\":%d,\"r\":%d,\"g\":%d,\"b\":%d}]}",
                 brightness_,
                 (int)zone_[0].mode, zone_[0].r, zone_[0].g, zone_[0].b,
                 (int)zone_[1].mode, zone_[1].r, zone_[1].g, zone_[1].b,
                 (int)zone_[2].mode, zone_[2].r, zone_[2].g, zone_[2].b,
                 (int)zone_[3].mode, zone_[3].r, zone_[3].g, zone_[3].b);
        Unlock();
        return std::string(buf);
    }

    // 觸控或喚醒時讓眼睛閃一下
    void FlashEyes() {
        Lock();
        flash_until_ = xTaskGetTickCount() + pdMS_TO_TICKS(400);
        Unlock();
    }

private:
    struct Zone {
        Mode mode;
        uint8_t r, g, b;
    };

    led_strip_handle_t head_ = nullptr;
    led_strip_handle_t base_ = nullptr;
    SemaphoreHandle_t mutex_ = nullptr;
    int eye_count_, mouth_count_, tail_count_, ring_count_;
    Zone zone_[4];
    int brightness_ = 60;
    int dim_ = 100;
    TickType_t flash_until_ = 0;
    std::function<void()> on_user_;

    void NotifyUser() {
        if (on_user_) on_user_();
    }

    void Lock() { xSemaphoreTake(mutex_, portMAX_DELAY); }
    void Unlock() { xSemaphoreGive(mutex_); }

    static led_strip_handle_t NewStrip(gpio_num_t pin, int count) {
        led_strip_handle_t strip = nullptr;
        led_strip_config_t cfg = {};
        cfg.strip_gpio_num = pin;
        cfg.max_leds = count;
        cfg.led_model = LED_MODEL_WS2812;
        cfg.color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB;
        cfg.flags.invert_out = false;

        led_strip_rmt_config_t rmt = {};
        rmt.clk_src = RMT_CLK_SRC_DEFAULT;
        rmt.resolution_hz = 10 * 1000 * 1000;
        rmt.flags.with_dma = false;

        ESP_ERROR_CHECK(led_strip_new_rmt_device(&cfg, &rmt, &strip));
        led_strip_clear(strip);
        return strip;
    }

    static void TaskEntry(void* arg) { static_cast<DragonLeds*>(arg)->Run(); }

    static uint8_t Scale(int value, int percent) {
        return static_cast<uint8_t>(value * percent / 100);
    }

    static int Rand(int lo, int span) {
        return lo + static_cast<int>(esp_random() & 0xFF) % span;
    }

    void Put(led_strip_handle_t strip, int index, const Zone& z, int flicker_lo, int flicker_span, int percent) {
        if (z.mode == Mode::kOff) {
            led_strip_set_pixel(strip, index, 0, 0, 0);
            return;
        }
        int r = z.r, g = z.g, b = z.b;
        if (z.mode == Mode::kFlame) {
            int flicker = Rand(flicker_lo, flicker_span);  // 亮時偏黃，暗時偏紅
            r = r * flicker / 100;
            g = g * flicker * flicker / 10000;
            b = b * flicker * flicker / 10000;
        }
        led_strip_set_pixel(strip, index, Scale(r, percent), Scale(g, percent), Scale(b, percent));
    }

    void Run() {
        while (true) {
            Lock();
            Zone z[4] = {zone_[0], zone_[1], zone_[2], zone_[3]};
            int percent = brightness_ * dim_ / 100;
            bool flashing = xTaskGetTickCount() < flash_until_;
            Unlock();

            // 總亮度上限，避免電源與燈帶過熱
            percent = std::min(percent, static_cast<int>(DRAGON_LED_MAX_PERCENT));
            if (flashing) {
                z[0] = {Mode::kSolid, 255, 255, 255};
                percent = DRAGON_LED_MAX_PERCENT;
            }

            // 頭部燈帶：左眼、右眼、嘴巴
            for (int i = 0; i < eye_count_ * 2; i++) Put(head_, i, z[0], 60, 41, percent);
            for (int i = 0; i < mouth_count_; i++) Put(head_, eye_count_ * 2 + i, z[2], 40, 61, percent);
            led_strip_refresh(head_);

            // 底座燈帶：光環、尾巴
            for (int i = 0; i < ring_count_; i++) Put(base_, i, z[3], 50, 51, percent);
            for (int i = 0; i < tail_count_; i++) Put(base_, ring_count_ + i, z[1], 40, 61, percent);
            led_strip_refresh(base_);

            vTaskDelay(pdMS_TO_TICKS(40));
        }
    }
};

#endif // _DRAGON_LEDS_H_
