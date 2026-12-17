#ifndef _COLOR_MENU_H_
#define _COLOR_MENU_H_

#include <cmath>
#include <functional>
#include <vector>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "display/lcd_display.h"
#include "config.h"
#include "dragon_leds.h"

// 長按後在圓形螢幕上跳出的色環選單
//   外圈 8 個顏色，中間 3 個按鈕選要改哪裡（Eye 眼睛 / All 全部 / Tail 尾巴）
//   點顏色立刻套用；點空白處或 6 秒沒操作會關閉
class ColorMenu {
    // 版面以 240 像素為基準，依實際螢幕寬度等比例放大（412 吋圓屏約 1.7 倍）
    static constexpr int S(int v) { return v * DISPLAY_WIDTH / 240; }
public:
    ColorMenu(Display* display, DragonLeds* leds, std::function<void(bool)> on_mode)
        : display_(display), leds_(leds), on_mode_(std::move(on_mode)) {}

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

            items_.clear();
            for (int i = 0; i < 8; i++) {
                float a = i * 3.14159265f / 4.0f;
                int x = cx + static_cast<int>(S(88) * sinf(a));
                int y = cy - static_cast<int>(S(88) * cosf(a));
                lv_obj_t* dot = MakeCircle(x, y, S(44));
                lv_obj_set_style_bg_color(dot, lv_color_make(kColors[i][0], kColors[i][1], kColors[i][2]), 0);
                items_.push_back({x, y, S(28), 0, i, dot});
            }
            static const char* kLabels[3] = {"Eye", "All", "Tail"};
            for (int i = 0; i < 3; i++) {
                int x = cx + (i - 1) * S(38);
                lv_obj_t* btn = MakeCircle(x, cy, S(34));
                lv_obj_set_style_bg_color(btn, lv_color_make(60, 60, 60), 0);
                lv_obj_t* label = lv_label_create(btn);
                lv_label_set_text(label, kLabels[i]);
                lv_obj_set_style_text_color(label, lv_color_white(), 0);
                lv_obj_center(label);
                items_.push_back({x, cy, S(20), 1, i, btn});
            }
            lv_obj_move_foreground(overlay_);
            target_index_ = 1;
            Highlight();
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
            items_.clear();
        }
        if (on_mode_) on_mode_(false);
    }

    void OnTap(int x, int y) {
        if (!open_) return;
        deadline_ = xTaskGetTickCount() + pdMS_TO_TICKS(6000);
        for (const auto& it : items_) {
            int dx = x - it.cx, dy = y - it.cy;
            if (dx * dx + dy * dy <= (it.r + S(6)) * (it.r + S(6))) {
                if (it.kind == 0) {
                    leds_->SetZone(kTargets[target_index_], DragonLeds::Mode::kSolid,
                                   kColors[it.index][0], kColors[it.index][1], kColors[it.index][2]);
                } else {
                    target_index_ = it.index;
                    DisplayLockGuard lock(display_);
                    Highlight();
                }
                return;
            }
        }
        Close();
    }

    void Tick() {
        if (open_ && xTaskGetTickCount() > deadline_) Close();
    }

private:
    struct Item {
        int cx, cy, r;
        int kind;   // 0 顏色，1 目標按鈕
        int index;
        lv_obj_t* obj;
    };

    static constexpr uint8_t kColors[8][3] = {
        {255, 0, 0},   {255, 110, 0}, {255, 220, 0}, {0, 255, 60},
        {0, 220, 255}, {0, 80, 255},  {160, 0, 255}, {255, 255, 255}};
    static constexpr int kTargets[3] = {DragonLeds::kEyes, DragonLeds::kAll, DragonLeds::kTail};

    Display* display_;
    DragonLeds* leds_;
    std::function<void(bool)> on_mode_;
    lv_obj_t* overlay_ = nullptr;
    std::vector<Item> items_;
    volatile bool open_ = false;
    int target_index_ = 1;
    TickType_t deadline_ = 0;

    lv_obj_t* MakeCircle(int cx, int cy, int size) {
        lv_obj_t* o = lv_obj_create(overlay_);
        lv_obj_set_size(o, size, size);
        lv_obj_set_pos(o, cx - size / 2, cy - size / 2);
        lv_obj_set_style_pad_all(o, 0, 0);
        lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(o, 0, 0);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
        return o;
    }

    // 呼叫前要已持有顯示鎖
    void Highlight() {
        for (const auto& it : items_) {
            if (it.kind != 1) continue;
            bool sel = (it.index == target_index_);
            lv_obj_set_style_border_width(it.obj, sel ? 3 : 0, 0);
            lv_obj_set_style_border_color(it.obj, lv_color_white(), 0);
        }
    }
};

constexpr uint8_t ColorMenu::kColors[8][3];
constexpr int ColorMenu::kTargets[3];

#endif // _COLOR_MENU_H_
