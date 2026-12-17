#ifndef _VOLUME_PANEL_H_
#define _VOLUME_PANEL_H_

#include <cstdio>
#include <functional>
#include <vector>
#include <algorithm>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "display/lcd_display.h"
#include "config.h"

// 音量面板：中間顯示音量數字和進度條，左邊「−」、右邊「＋」，每按一下 ±10
// 說「開啟音量控制面板」會叫出；點空白處或 6 秒沒操作自動關閉
class VolumePanel {
    static constexpr int S(int v) { return v * DISPLAY_WIDTH / 240; }

public:
    VolumePanel(Display* display, std::function<int()> get_volume,
                std::function<void(int)> set_volume, std::function<void(bool)> on_mode)
        : display_(display), get_(std::move(get_volume)), set_(std::move(set_volume)),
          on_mode_(std::move(on_mode)) {}

    bool IsOpen() const { return open_; }

    void Open() {
        if (open_) return;
        const int cx = DISPLAY_WIDTH / 2, cy = DISPLAY_HEIGHT / 2;
        {
            DisplayLockGuard lock(display_);
            overlay_ = lv_obj_create(lv_screen_active());
            lv_obj_set_size(overlay_, DISPLAY_WIDTH, DISPLAY_HEIGHT);
            lv_obj_set_pos(overlay_, 0, 0);
            lv_obj_set_style_pad_all(overlay_, 0, 0);
            lv_obj_set_style_border_width(overlay_, 0, 0);
            lv_obj_set_style_radius(overlay_, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(overlay_, lv_color_black(), 0);
            lv_obj_set_style_bg_opa(overlay_, LV_OPA_90, 0);
            lv_obj_remove_flag(overlay_, LV_OBJ_FLAG_SCROLLABLE);

            label_ = lv_label_create(overlay_);
            lv_obj_set_style_text_color(label_, lv_color_white(), 0);
#if defined(LV_FONT_MONTSERRAT_48) && LV_FONT_MONTSERRAT_48
            lv_obj_set_style_text_font(label_, &lv_font_montserrat_48, 0);
#elif defined(LV_FONT_MONTSERRAT_32) && LV_FONT_MONTSERRAT_32
            lv_obj_set_style_text_font(label_, &lv_font_montserrat_32, 0);
#endif
            lv_obj_align(label_, LV_ALIGN_CENTER, 0, -S(30));

            bar_ = lv_bar_create(overlay_);
            lv_obj_set_size(bar_, S(120), S(10));
            lv_bar_set_range(bar_, 0, 100);
            lv_obj_align(bar_, LV_ALIGN_CENTER, 0, S(8));
            lv_obj_set_style_bg_color(bar_, lv_color_make(60, 60, 60), LV_PART_MAIN);
            lv_obj_set_style_bg_color(bar_, lv_color_make(255, 140, 0), LV_PART_INDICATOR);

            items_.clear();
            MakeButton(cx - S(62), cy + S(58), S(50), "-", -10);
            MakeButton(cx + S(62), cy + S(58), S(50), "+", +10);
            lv_obj_move_foreground(overlay_);
            Refresh();
        }
        open_ = true;
        deadline_ = xTaskGetTickCount() + pdMS_TO_TICKS(6000);
        if (on_mode_) on_mode_(true);
    }

    void Close() {
        if (!open_) return;
        open_ = false;
        {
            DisplayLockGuard lock(display_);
            if (overlay_) lv_obj_delete(overlay_);
            overlay_ = nullptr;
            label_ = nullptr;
            bar_ = nullptr;
            items_.clear();
        }
        if (on_mode_) on_mode_(false);
    }

    void OnTap(int x, int y) {
        if (!open_) return;
        deadline_ = xTaskGetTickCount() + pdMS_TO_TICKS(6000);
        for (const auto& it : items_) {
            int dx = x - it.cx, dy = y - it.cy;
            if (dx * dx + dy * dy <= (it.r + S(8)) * (it.r + S(8))) {
                int v = std::max(0, std::min(100, get_() + it.step));
                set_(v);
                DisplayLockGuard lock(display_);
                Refresh();
                return;
            }
        }
        Close();
    }

    // 語音或手勢在面板開著時改了音量，呼叫這個更新畫面
    void Update() {
        if (!open_) return;
        DisplayLockGuard lock(display_);
        Refresh();
    }

    void Tick() {
        if (open_ && xTaskGetTickCount() > deadline_) Close();
    }

private:
    struct Item {
        int cx, cy, r, step;
    };

    Display* display_;
    std::function<int()> get_;
    std::function<void(int)> set_;
    std::function<void(bool)> on_mode_;
    lv_obj_t* overlay_ = nullptr;
    lv_obj_t* label_ = nullptr;
    lv_obj_t* bar_ = nullptr;
    std::vector<Item> items_;
    volatile bool open_ = false;
    TickType_t deadline_ = 0;

    void MakeButton(int cx, int cy, int size, const char* text, int step) {
        lv_obj_t* o = lv_obj_create(overlay_);
        lv_obj_set_size(o, size, size);
        lv_obj_set_pos(o, cx - size / 2, cy - size / 2);
        lv_obj_set_style_pad_all(o, 0, 0);
        lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(o, 0, 0);
        lv_obj_set_style_bg_color(o, lv_color_make(60, 60, 60), 0);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_t* t = lv_label_create(o);
        lv_label_set_text(t, text);
        lv_obj_set_style_text_color(t, lv_color_white(), 0);
        lv_obj_center(t);
        items_.push_back({cx, cy, size / 2, step});
    }

    // 呼叫前要已持有顯示鎖
    void Refresh() {
        int v = get_();
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", v);
        if (label_) lv_label_set_text(label_, buf);
        if (bar_) lv_bar_set_value(bar_, v, LV_ANIM_OFF);
    }
};

#endif // _VOLUME_PANEL_H_
