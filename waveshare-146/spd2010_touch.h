#ifndef _SPD2010_TOUCH_H_
#define _SPD2010_TOUCH_H_

#include <driver/gpio.h>
#include <esp_lcd_touch.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <functional>
#include <atomic>
#include <cstdlib>
#include <utility>

#include "config.h"

// SPD2010 觸控（微雪 1.46 吋，I2C 位址 0x53）：每 20 ms 讀一次座標，自己判斷手勢
//   單擊、雙擊、長按（約 0.8 秒）、上下左右滑
// 單擊會等 350 ms 確認不是雙擊才送出；選單開啟時改成立即送出（SetImmediateTaps）。
class Spd2010Touch {
public:
    enum class Kind { kTap, kDoubleTap, kLongPress, kSwipeUp, kSwipeDown, kSwipeLeft, kSwipeRight };
    struct Event {
        Kind kind;
        int x;
        int y;
    };
    using Handler = std::function<void(const Event&)>;

    Spd2010Touch(esp_lcd_touch_handle_t tp, Handler on_event, std::function<void()> on_tick = nullptr)
        : tp_(tp), on_event_(std::move(on_event)), on_tick_(std::move(on_tick)) {
        xTaskCreate(&Spd2010Touch::TaskEntry, "touch", 4096, this, 2, nullptr);
    }

    void SetImmediateTaps(bool v) { immediate_ = v; }

private:
    esp_lcd_touch_handle_t tp_ = nullptr;
    Handler on_event_;
    std::function<void()> on_tick_;
    std::atomic<bool> immediate_{false};

    static void TaskEntry(void* arg) { static_cast<Spd2010Touch*>(arg)->Run(); }

    void Fire(Kind kind, int x, int y) {
        if (on_event_) on_event_(Event{kind, x, y});
    }

    void Run() {
        bool down = false, long_fired = false, pending = false;
        int x0 = 0, y0 = 0, lx = 0, ly = 0;
        TickType_t t0 = 0, tap_t = 0;
        const TickType_t kLongPress = pdMS_TO_TICKS(800);
        const TickType_t kDoubleGap = pdMS_TO_TICKS(350);
        const int kMove = 20 * DISPLAY_WIDTH / 240;    // 長按時手指可晃動的範圍（像素）
        const int kSwipe = 40 * DISPLAY_WIDTH / 240;   // 滑動至少要移動的距離（像素）

        while (true) {
            esp_lcd_touch_point_data_t pt[1] = {};
            uint8_t cnt = 0;
            esp_err_t err = esp_lcd_touch_read_data(tp_);
            if (err == ESP_OK) err = esp_lcd_touch_get_data(tp_, pt, &cnt, 1);
            TickType_t now = xTaskGetTickCount();
            if (err == ESP_OK) {
                bool touching = cnt > 0;
                int x = touching ? pt[0].x : 0;
                int y = touching ? pt[0].y : 0;

                if (touching) {
                    if (!down) {
                        down = true;
                        long_fired = false;
                        t0 = now;
                        x0 = lx = x;
                        y0 = ly = y;
                    } else {
                        lx = x;
                        ly = y;
                    }
                    if (!long_fired && now - t0 > kLongPress &&
                        abs(lx - x0) < kMove && abs(ly - y0) < kMove) {
                        long_fired = true;
                        pending = false;
                        Fire(Kind::kLongPress, lx, ly);
                    }
                } else if (down) {
                    down = false;
                    if (!long_fired) {
                        int dx = lx - x0, dy = ly - y0;
                        if (abs(dx) >= kSwipe || abs(dy) >= kSwipe) {
                            pending = false;
                            if (abs(dx) > abs(dy)) {
                                Fire(dx > 0 ? Kind::kSwipeRight : Kind::kSwipeLeft, lx, ly);
                            } else {
                                Fire(dy > 0 ? Kind::kSwipeDown : Kind::kSwipeUp, lx, ly);
                            }
                        } else if (immediate_) {
                            pending = false;
                            Fire(Kind::kTap, lx, ly);
                        } else if (pending && now - tap_t < kDoubleGap) {
                            pending = false;
                            Fire(Kind::kDoubleTap, lx, ly);
                        } else {
                            pending = true;
                            tap_t = now;
                        }
                    }
                }

                if (pending && !down && now - tap_t >= kDoubleGap) {
                    pending = false;
                    Fire(Kind::kTap, lx, ly);
                }
            }
            if (on_tick_) on_tick_();
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
};

#endif // _SPD2010_TOUCH_H_
