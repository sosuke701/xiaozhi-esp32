#ifndef _DRAGON_AMBIENT_H_
#define _DRAGON_AMBIENT_H_

#include <ctime>
#include <cstdlib>
#include <cstdio>
#include <functional>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "display/lcd_display.h"
#include "config.h"
#include "dragon_leds.h"

// 待機管理：每秒檢查一次
//   1. 待機一段時間後，圓螢幕顯示時鐘（摸一下回到表情）
//   2. 深夜，或久沒互動：燈與螢幕自動調暗
//   3. 生日當天：火焰全開，時鐘下方顯示 Happy Birthday!
// 時間來自小智連網後同步的系統時間；時間還沒同步（年份 < 2025）就不顯示時鐘、不判斷深夜與生日。
class DragonAmbient {
    static constexpr int S(int v) { return v * DISPLAY_WIDTH / 240; }
public:
    DragonAmbient(Display* display, DragonLeds* leds,
                  std::function<bool()> is_idle, std::function<void(bool)> on_screen_dim)
        : display_(display), leds_(leds), is_idle_(std::move(is_idle)),
          on_screen_dim_(std::move(on_screen_dim)) {
        setenv("TZ", DRAGON_TZ, 1);
        tzset();
        last_activity_ = xTaskGetTickCount();
        xTaskCreate(&DragonAmbient::TaskEntry, "ambient", 4096, this, 2, nullptr);
    }

    void Activity() { last_activity_ = xTaskGetTickCount(); }

    bool ClockVisible() const { return clock_shown_; }

    void HideClock() {
        if (!clock_shown_) return;
        clock_shown_ = false;
        DisplayLockGuard lock(display_);
        if (overlay_) lv_obj_delete(overlay_);
        overlay_ = nullptr;
        time_label_ = nullptr;
        sub_label_ = nullptr;
    }

    bool IsBirthday() {
        struct tm t;
        if (!GetTime(t)) return false;
        return (t.tm_mon + 1) == DRAGON_BIRTHDAY_MONTH && t.tm_mday == DRAGON_BIRTHDAY_DAY;
    }

private:
    Display* display_;
    DragonLeds* leds_;
    std::function<bool()> is_idle_;
    std::function<void(bool)> on_screen_dim_;
    volatile TickType_t last_activity_ = 0;
    volatile bool clock_shown_ = false;
    bool dimmed_ = false;
    int birthday_applied_yday_ = -1;
    lv_obj_t* overlay_ = nullptr;
    lv_obj_t* time_label_ = nullptr;
    lv_obj_t* sub_label_ = nullptr;

    static void TaskEntry(void* arg) { static_cast<DragonAmbient*>(arg)->Run(); }

    static bool GetTime(struct tm& out) {
        time_t now = 0;
        time(&now);
        localtime_r(&now, &out);
        return (out.tm_year + 1900) >= 2025;  // 還沒同步時間時是 1970 年
    }

    void ShowOrUpdateClock(const char* time_text, const char* sub_text) {
        DisplayLockGuard lock(display_);
        if (!overlay_) {
            overlay_ = lv_obj_create(lv_screen_active());
            lv_obj_set_size(overlay_, DISPLAY_WIDTH, DISPLAY_HEIGHT);
            lv_obj_set_pos(overlay_, 0, 0);
            lv_obj_set_style_pad_all(overlay_, 0, 0);
            lv_obj_set_style_border_width(overlay_, 0, 0);
            lv_obj_set_style_radius(overlay_, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(overlay_, lv_color_black(), 0);
            lv_obj_set_style_bg_opa(overlay_, LV_OPA_COVER, 0);
            lv_obj_remove_flag(overlay_, LV_OBJ_FLAG_SCROLLABLE);

            time_label_ = lv_label_create(overlay_);
            lv_obj_set_style_text_color(time_label_, lv_color_make(255, 140, 0), 0);
#if defined(LV_FONT_MONTSERRAT_48) && LV_FONT_MONTSERRAT_48
            lv_obj_set_style_text_font(time_label_, &lv_font_montserrat_48, 0);
#elif defined(LV_FONT_MONTSERRAT_32) && LV_FONT_MONTSERRAT_32
            lv_obj_set_style_text_font(time_label_, &lv_font_montserrat_32, 0);
#endif
            lv_obj_align(time_label_, LV_ALIGN_CENTER, 0, -S(14));

            sub_label_ = lv_label_create(overlay_);
            lv_obj_set_style_text_color(sub_label_, lv_color_make(200, 200, 200), 0);
            lv_obj_align(sub_label_, LV_ALIGN_CENTER, 0, S(36));
            lv_obj_move_foreground(overlay_);
            clock_shown_ = true;
        }
        lv_label_set_text(time_label_, time_text);
        lv_label_set_text(sub_label_, sub_text);
        lv_obj_align(time_label_, LV_ALIGN_CENTER, 0, -S(14));
        lv_obj_align(sub_label_, LV_ALIGN_CENTER, 0, S(36));
    }

    void SetDimmed(bool dim) {
        if (dim == dimmed_) return;
        dimmed_ = dim;
        leds_->SetDim(dim ? DRAGON_DIM_PERCENT : 100);
        if (on_screen_dim_) on_screen_dim_(dim);
    }

    void Run() {
        while (true) {
            vTaskDelay(pdMS_TO_TICKS(1000));

            bool idle = is_idle_ ? is_idle_() : true;
            TickType_t now = xTaskGetTickCount();
            if (!idle) last_activity_ = now;
            int idle_s = static_cast<int>((now - last_activity_) * portTICK_PERIOD_MS / 1000);

            struct tm t;
            bool time_ok = GetTime(t);
            bool night = time_ok && (t.tm_hour >= DRAGON_NIGHT_START_HOUR || t.tm_hour < DRAGON_NIGHT_END_HOUR);
            bool birthday = time_ok && (t.tm_mon + 1) == DRAGON_BIRTHDAY_MONTH && t.tm_mday == DRAGON_BIRTHDAY_DAY;

            // 生日當天第一次：火焰全開
            if (birthday) {
                if (birthday_applied_yday_ != t.tm_yday) {
                    birthday_applied_yday_ = t.tm_yday;
                    leds_->SetZoneQuiet(DragonLeds::kAll, DragonLeds::Mode::kFlame, 255, 70, 0);
                    leds_->SetBrightnessQuiet(100);
                }
            } else {
                birthday_applied_yday_ = -1;
            }

            // 調暗：深夜只要安靜 30 秒就暗；白天久沒互動 5 分鐘才暗；生日白天不調暗
            bool dim = (night && idle_s > 30) || (!(birthday && !night) && idle_s > DRAGON_DIM_AFTER_SEC);
            SetDimmed(dim);

            // 時鐘
            if (idle && time_ok && idle_s >= DRAGON_CLOCK_AFTER_SEC) {
                char hm[8], sub[24];
                strftime(hm, sizeof(hm), "%H:%M", &t);
                if (birthday) snprintf(sub, sizeof(sub), "Happy Birthday!");
                else strftime(sub, sizeof(sub), "%m/%d %a", &t);
                ShowOrUpdateClock(hm, sub);
            } else if (clock_shown_) {
                HideClock();
            }
        }
    }
};

#endif // _DRAGON_AMBIENT_H_
