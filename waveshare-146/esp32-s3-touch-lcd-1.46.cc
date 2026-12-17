#include "wifi_board.h"
#include "codecs/no_audio_codec.h"
#include "display/lcd_display.h"
#include "system_reset.h"
#include "application.h"
#include "button.h"
#include "config.h"

#include <esp_log.h>
#include "i2c_device.h"
#include <driver/i2c_master.h>
#include <driver/ledc.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_spd2010.h>
#include <esp_timer.h>
#include "esp_io_expander_tca9554.h"
#include "lcd_display.h"
#include <iot_button.h>
#include <esp_lcd_touch_spd2010.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include <string>
#include "mcp_server.h"

#include "dragon_leds.h"
#include "spd2010_touch.h"
#include "color_menu.h"
#include "volume_panel.h"
#include "dragon_web.h"
#include "dragon_ambient.h"

#define TAG "waveshare_lcd_1_46"

// 在waveshare_lcd_1_46类之前添加新的显示类
class CustomLcdDisplay : public SpiLcdDisplay {
public:
    static void rounder_event_cb(lv_event_t * e) {
        lv_area_t * area = (lv_area_t *)lv_event_get_param(e);
        uint16_t x1 = area->x1;
        uint16_t x2 = area->x2;

        area->x1 = (x1 >> 2) << 2;          // round the start of coordinate down to the nearest 4M number
        area->x2 = ((x2 >> 2) << 2) + 3;    // round the end of coordinate up to the nearest 4N+3 number
    }

    CustomLcdDisplay(esp_lcd_panel_io_handle_t io_handle, 
                    esp_lcd_panel_handle_t panel_handle,
                    int width,
                    int height,
                    int offset_x,
                    int offset_y,
                    bool mirror_x,
                    bool mirror_y,
                    bool swap_xy) 
        : SpiLcdDisplay(io_handle, panel_handle,
                    width, height, offset_x, offset_y, mirror_x, mirror_y, swap_xy) {
        // Note: UI customization should be done in SetupUI(), not in constructor
        // to ensure lvgl objects are created before accessing them
    }

    virtual void SetupUI() override {
        // Call parent SetupUI() first to create all lvgl objects
        SpiLcdDisplay::SetupUI();

        DisplayLockGuard lock(this);
        lv_display_add_event_cb(display_, rounder_event_cb, LV_EVENT_INVALIDATE_AREA, NULL);
    }
};

// 數位增益喇叭：先放大再柔和限幅，再交給原本的音量處理（音量 100 時＝剛好放大 AUDIO_OUTPUT_GAIN 倍）
class BoostCodec : public NoAudioCodecSimplex {
public:
    using NoAudioCodecSimplex::NoAudioCodecSimplex;

protected:
    int Write(const int16_t* data, int samples) override {
        if (boost_buf_.size() < (size_t)samples) boost_buf_.resize(samples);
        constexpr float kKnee = 22000.0f;          // 超過這個振幅開始柔和壓縮
        constexpr float kMax = 32700.0f;
        for (int i = 0; i < samples; i++) {
            float v = (float)data[i] * AUDIO_OUTPUT_GAIN;
            float a = v < 0 ? -v : v;
            if (a > kKnee) {
                a = kKnee + (kMax - kKnee) * tanhf((a - kKnee) / (kMax - kKnee));
            }
            boost_buf_[i] = (int16_t)(v < 0 ? -a : a);
        }
        return NoAudioCodecSimplex::Write(boost_buf_.data(), samples);
    }

private:
    std::vector<int16_t> boost_buf_;
};

class CustomBoard : public WifiBoard {
private:
    i2c_master_bus_handle_t i2c_bus_;
    esp_io_expander_handle_t io_expander = NULL;
    LcdDisplay* display_;
    button_handle_t boot_btn, pwr_btn;
    button_driver_t* boot_btn_driver_ = nullptr;
    button_driver_t* pwr_btn_driver_ = nullptr;
    static CustomBoard* instance_;

    Spd2010Touch* touch_ = nullptr;
    DragonLeds* leds_ = nullptr;
    ColorMenu* menu_ = nullptr;
    VolumePanel* volume_ = nullptr;
    DragonWeb* web_ = nullptr;
    DragonAmbient* ambient_ = nullptr;

    void InitializeI2c() {
        // Initialize I2C peripheral
        i2c_master_bus_config_t i2c_bus_cfg = {
            .i2c_port = (i2c_port_t)0,
            .sda_io_num = I2C_SDA_IO,
            .scl_io_num = I2C_SCL_IO,
            .clk_source = I2C_CLK_SRC_DEFAULT,
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_cfg, &i2c_bus_));
    }
    
    void InitializeTca9554(void) {
        esp_err_t ret = esp_io_expander_new_i2c_tca9554(i2c_bus_, I2C_ADDRESS, &io_expander);
        if(ret != ESP_OK)
            ESP_LOGE(TAG, "TCA9554 create returned error");        

        // uint32_t input_level_mask = 0;
        // ret = esp_io_expander_set_dir(io_expander, IO_EXPANDER_PIN_NUM_0 | IO_EXPANDER_PIN_NUM_1, IO_EXPANDER_INPUT);               // 设置引脚 EXIO0 和 EXIO1 模式为输入 
        // ret = esp_io_expander_get_level(io_expander, IO_EXPANDER_PIN_NUM_0 | IO_EXPANDER_PIN_NUM_1, &input_level_mask);             // 获取引脚 EXIO0 和 EXIO1 的电平状态,存放在 input_level_mask 中

        // ret = esp_io_expander_set_dir(io_expander, IO_EXPANDER_PIN_NUM_2 | IO_EXPANDER_PIN_NUM_3, IO_EXPANDER_OUTPUT);              // 设置引脚 EXIO2 和 EXIO3 模式为输出
        // ret = esp_io_expander_set_level(io_expander, IO_EXPANDER_PIN_NUM_2 | IO_EXPANDER_PIN_NUM_3, 1);                             // 将引脚电平设置为 1
        // ret = esp_io_expander_print_state(io_expander);                                                                             // 打印引脚状态

        ret = esp_io_expander_set_dir(io_expander, IO_EXPANDER_PIN_NUM_0 | IO_EXPANDER_PIN_NUM_1, IO_EXPANDER_OUTPUT);                 // 设置引脚 EXIO0 和 EXIO1 模式为输出
        ESP_ERROR_CHECK(ret);
        ret = esp_io_expander_set_level(io_expander, IO_EXPANDER_PIN_NUM_0 | IO_EXPANDER_PIN_NUM_1, 1);                                // 复位 LCD 与 TouchPad
        ESP_ERROR_CHECK(ret);
        vTaskDelay(pdMS_TO_TICKS(300));
        ret = esp_io_expander_set_level(io_expander, IO_EXPANDER_PIN_NUM_0 | IO_EXPANDER_PIN_NUM_1, 0);                                // 复位 LCD 与 TouchPad
        ESP_ERROR_CHECK(ret);
        vTaskDelay(pdMS_TO_TICKS(300));
        ret = esp_io_expander_set_level(io_expander, IO_EXPANDER_PIN_NUM_0 | IO_EXPANDER_PIN_NUM_1, 1);                                // 复位 LCD 与 TouchPad
        ESP_ERROR_CHECK(ret);
    }

    void InitializeSpi() {
        ESP_LOGI(TAG, "Initialize QSPI bus");

        const spi_bus_config_t bus_config = TAIJIPI_SPD2010_PANEL_BUS_QSPI_CONFIG(QSPI_PIN_NUM_LCD_PCLK,
                                                                        QSPI_PIN_NUM_LCD_DATA0,
                                                                        QSPI_PIN_NUM_LCD_DATA1,
                                                                        QSPI_PIN_NUM_LCD_DATA2,
                                                                        QSPI_PIN_NUM_LCD_DATA3,
                                                                        QSPI_LCD_H_RES * 80 * sizeof(uint16_t));
        ESP_ERROR_CHECK(spi_bus_initialize(QSPI_LCD_HOST, &bus_config, SPI_DMA_CH_AUTO));
    }

    void InitializeSpd2010Display() {
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;

        ESP_LOGI(TAG, "Install panel IO");
        
        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = QSPI_PIN_NUM_LCD_CS;
        io_config.dc_gpio_num = GPIO_NUM_NC;
        io_config.spi_mode = 3;
        io_config.pclk_hz = 40 * 1000 * 1000;
        io_config.trans_queue_depth = 10;
        io_config.lcd_cmd_bits = 32;
        io_config.lcd_param_bits = 8;
        io_config.flags.quad_mode = true;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)QSPI_LCD_HOST, &io_config, &panel_io));

        ESP_LOGI(TAG, "Install SPD2010 panel driver");
        
        spd2010_vendor_config_t vendor_config = {
            .flags = {
                .use_qspi_interface = 1,
            },
        };
        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
        panel_config.bits_per_pixel = QSPI_LCD_BIT_PER_PIXEL;
        panel_config.reset_gpio_num = QSPI_PIN_NUM_LCD_RST;
        panel_config.vendor_config = &vendor_config;
        ESP_ERROR_CHECK(esp_lcd_new_panel_spd2010(panel_io, &panel_config, &panel));

        esp_lcd_panel_reset(panel);
        esp_lcd_panel_init(panel);
        esp_lcd_panel_disp_on_off(panel, true);
        esp_lcd_panel_swap_xy(panel, DISPLAY_SWAP_XY);
        esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y);
        display_ = new CustomLcdDisplay(panel_io, panel,
                                    DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
    }
 
    void InitializeButtonsCustom() {
        gpio_reset_pin(BOOT_BUTTON_GPIO);                                     
        gpio_set_direction(BOOT_BUTTON_GPIO, GPIO_MODE_INPUT);   
        gpio_reset_pin(PWR_BUTTON_GPIO);                                     
        gpio_set_direction(PWR_BUTTON_GPIO, GPIO_MODE_INPUT);   
        gpio_reset_pin(PWR_Control_PIN);                                     
        gpio_set_direction(PWR_Control_PIN, GPIO_MODE_OUTPUT);     
        // gpio_set_level(PWR_Control_PIN, false);
        gpio_set_level(PWR_Control_PIN, true);
    }

    void InitializeButtons() {
        instance_ = this;
        InitializeButtonsCustom();

        // Boot Button
        button_config_t boot_btn_config = {
            .long_press_time = 2000,
            .short_press_time = 0
        };
        boot_btn_driver_ = (button_driver_t*)calloc(1, sizeof(button_driver_t));
        boot_btn_driver_->enable_power_save = false;
        boot_btn_driver_->get_key_level = [](button_driver_t *button_driver) -> uint8_t {
            return !gpio_get_level(BOOT_BUTTON_GPIO);
        };
        ESP_ERROR_CHECK(iot_button_create(&boot_btn_config, boot_btn_driver_, &boot_btn));
        iot_button_register_cb(boot_btn, BUTTON_SINGLE_CLICK, nullptr, [](void* button_handle, void* usr_data) {
            auto self = static_cast<CustomBoard*>(usr_data);
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                self->EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        }, this);
        iot_button_register_cb(boot_btn, BUTTON_LONG_PRESS_START, nullptr, [](void* button_handle, void* usr_data) {
            // 长按无处理
        }, this);

        // Power Button
        button_config_t pwr_btn_config = {
            .long_press_time = 5000,
            .short_press_time = 0
        };
        pwr_btn_driver_ = (button_driver_t*)calloc(1, sizeof(button_driver_t));
        pwr_btn_driver_->enable_power_save = false;
        pwr_btn_driver_->get_key_level = [](button_driver_t *button_driver) -> uint8_t {
            return !gpio_get_level(PWR_BUTTON_GPIO);
        };
        ESP_ERROR_CHECK(iot_button_create(&pwr_btn_config, pwr_btn_driver_, &pwr_btn));
        iot_button_register_cb(pwr_btn, BUTTON_SINGLE_CLICK, nullptr, [](void* button_handle, void* usr_data) {
            // 短按无处理
        }, this);
        iot_button_register_cb(pwr_btn, BUTTON_LONG_PRESS_START, nullptr, [](void* button_handle, void* usr_data) {
            auto self = static_cast<CustomBoard*>(usr_data);
            if(self->GetBacklight()->brightness() > 0) {
                self->GetBacklight()->SetBrightness(0);
                gpio_set_level(PWR_Control_PIN, false);
            }
            else {
                self->GetBacklight()->RestoreBrightness();
                gpio_set_level(PWR_Control_PIN, true);
            }
        }, this);
    }

    // ---------- 觸控手勢 ----------
    //   單擊：開始／結束對話　雙擊：尾巴火焰開關　長按：色環選單
    //   上／下滑：亮度 ±20　左／右滑：音量 ∓10 ／ ±10
    void Notify(const char* text) {
        if (display_) display_->ShowNotification(text);
    }

    void OnTouchEvent(const Spd2010Touch::Event& e) {
        using Kind = Spd2010Touch::Kind;
        if (ambient_) {
            bool clock_was_shown = ambient_->ClockVisible();
            ambient_->Activity();
            if (clock_was_shown) {   // 時鐘顯示中：摸一下只負責喚醒，回到表情畫面
                ambient_->HideClock();
                return;
            }
        }
        if (volume_ && volume_->IsOpen()) {
            if (e.kind == Kind::kTap) volume_->OnTap(e.x, e.y);
            else if (e.kind == Kind::kLongPress) volume_->Close();
            return;
        }
        if (menu_ && menu_->IsOpen()) {
            if (e.kind == Kind::kTap) menu_->OnTap(e.x, e.y);
            else if (e.kind == Kind::kLongPress) menu_->Close();
            return;
        }
        char buf[32];
        switch (e.kind) {
            case Kind::kTap:
                leds_->FlashEyes();
                Application::GetInstance().ToggleChatState();
                break;
            case Kind::kDoubleTap: {
                bool on = leds_->ToggleTailFlame();
                Notify(on ? "Flame ON" : "Flame OFF");
                break;
            }
            case Kind::kLongPress:
                menu_->Open();
                break;
            case Kind::kSwipeUp:
            case Kind::kSwipeDown: {
                int b = leds_->GetBrightness() + (e.kind == Kind::kSwipeUp ? 20 : -20);
                b = std::max(0, std::min(100, b));
                leds_->SetBrightness(b);
                snprintf(buf, sizeof(buf), "Brightness %d", b);
                Notify(buf);
                break;
            }
            case Kind::kSwipeLeft:
            case Kind::kSwipeRight: {
                auto codec = GetAudioCodec();
                int v = codec->output_volume() + (e.kind == Kind::kSwipeRight ? 10 : -10);
                v = std::max(0, std::min(100, v));
                codec->SetOutputVolume(v);
                if (volume_) volume_->Update();
                snprintf(buf, sizeof(buf), "Volume %d", v);
                Notify(buf);
                break;
            }
        }
    }

    void InitializeTouch() {
        // 不用元件附的設定巨集（新版 IDF 的欄位順序和它不合），改成逐欄位指定
        esp_lcd_panel_io_i2c_config_t io_cfg = {};
        io_cfg.dev_addr = 0x53;              // SPD2010 觸控的 I2C 位址
        io_cfg.scl_speed_hz = 400000;
        io_cfg.control_phase_bytes = 1;
        io_cfg.dc_bit_offset = 0;
        io_cfg.lcd_cmd_bits = 16;
        io_cfg.flags.disable_control_phase = 1;
        esp_lcd_panel_io_handle_t tp_io = nullptr;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(i2c_bus_, &io_cfg, &tp_io));

        esp_lcd_touch_config_t tp_cfg = {};
        tp_cfg.x_max = DISPLAY_WIDTH;
        tp_cfg.y_max = DISPLAY_HEIGHT;
        tp_cfg.rst_gpio_num = GPIO_NUM_NC;   // 重置已由 TCA9554 的 EXIO1 在開機時處理
        tp_cfg.int_gpio_num = GPIO_NUM_NC;   // 用輪詢，不靠中斷腳（TOUCH_INT_PIN 保留備用）
        tp_cfg.levels.reset = 0;
        tp_cfg.levels.interrupt = 0;
        tp_cfg.flags.swap_xy = TOUCH_SWAP_XY;
        tp_cfg.flags.mirror_x = TOUCH_MIRROR_X;
        tp_cfg.flags.mirror_y = TOUCH_MIRROR_Y;
        esp_lcd_touch_handle_t tp = nullptr;
        ESP_ERROR_CHECK(esp_lcd_touch_new_i2c_spd2010(tp_io, &tp_cfg, &tp));

        menu_ = new ColorMenu(display_, leds_, [this](bool open) {
            if (touch_) touch_->SetImmediateTaps(open);
        });
        volume_ = new VolumePanel(
            display_,
            [this]() { return GetAudioCodec()->output_volume(); },
            [this](int v) { GetAudioCodec()->SetOutputVolume(v); },
            [this](bool open) { if (touch_) touch_->SetImmediateTaps(open); });
        touch_ = new Spd2010Touch(
            tp,
            [this](const Spd2010Touch::Event& e) { OnTouchEvent(e); },
            [this]() {
                if (menu_) menu_->Tick();
                if (volume_) volume_->Tick();
            });
    }

    // ---------- LED 與語音控制（MCP 工具）----------
    static bool ParseTarget(const std::string& s, int& target) {
        if (s == "eyes") target = DragonLeds::kEyes;
        else if (s == "tail") target = DragonLeds::kTail;
        else if (s == "mouth") target = DragonLeds::kMouth;
        else if (s == "ring") target = DragonLeds::kRing;
        else if (s == "all") target = DragonLeds::kAll;
        else return false;
        return true;
    }

    void InitializeLeds() {
        leds_ = new DragonLeds(DRAGON_LED_HEAD_GPIO, DRAGON_LED_BASE_GPIO,
                               DRAGON_LED_EYE_COUNT, DRAGON_LED_MOUTH_COUNT,
                               DRAGON_LED_TAIL_COUNT, DRAGON_LED_RING_COUNT);

        auto& mcp = McpServer::GetInstance();

        mcp.AddTool("self.dragon.set_color",
            "Set a solid color on the dragon's LEDs. target is 'eyes', 'mouth', 'tail', 'ring' (the glowing ring around the base) or 'all'. "
            "red, green, blue are 0-255. Convert color names to RGB yourself, "
            "e.g. red=255,0,0; blue=0,80,255; green=0,255,60; purple=160,0,255; white=255,255,255.",
            PropertyList({
                Property("target", kPropertyTypeString),
                Property("red", kPropertyTypeInteger, 0, 255),
                Property("green", kPropertyTypeInteger, 0, 255),
                Property("blue", kPropertyTypeInteger, 0, 255)
            }),
            [this](const PropertyList& p) -> ReturnValue {
                int target = 0;
                if (!ParseTarget(p["target"].value<std::string>(), target)) return false;
                leds_->SetZone(target, DragonLeds::Mode::kSolid,
                               p["red"].value<int>(), p["green"].value<int>(), p["blue"].value<int>());
                return true;
            });

        mcp.AddTool("self.dragon.set_flame",
            "Make the dragon's LEDs flicker like fire in orange. Use when the user asks for "
            "fire, flame, burning, or to light up the tail flame. target is 'eyes', 'mouth', 'tail', 'ring' (the glowing ring around the base) or 'all'.",
            PropertyList({
                Property("target", kPropertyTypeString)
            }),
            [this](const PropertyList& p) -> ReturnValue {
                int target = 0;
                if (!ParseTarget(p["target"].value<std::string>(), target)) return false;
                leds_->SetZone(target, DragonLeds::Mode::kFlame, 255, 70, 0);
                return true;
            });

        mcp.AddTool("self.dragon.turn_off",
            "Turn off the dragon's LEDs. target is 'eyes', 'mouth', 'tail', 'ring' (the glowing ring around the base) or 'all'.",
            PropertyList({
                Property("target", kPropertyTypeString)
            }),
            [this](const PropertyList& p) -> ReturnValue {
                int target = 0;
                if (!ParseTarget(p["target"].value<std::string>(), target)) return false;
                leds_->SetOff(target);
                return true;
            });

        mcp.AddTool("self.dragon.show_volume_panel",
            "Open the volume control panel on the round screen so the user can tap minus or plus. "
            "Use when the user asks to open the volume panel or volume control.",
            PropertyList(),
            [this](const PropertyList& p) -> ReturnValue {
                if (volume_) volume_->Open();
                return true;
            });

        mcp.AddTool("self.dragon.get_ip",
            "Get the dragon's Wi-Fi IP address. Use when the user asks for the IP address or "
            "how to open the phone control page.",
            PropertyList(),
            [this](const PropertyList& p) -> ReturnValue {
                std::string ip = web_ ? web_->GetIp() : std::string();
                return "{\"ip\": \"" + ip + "\"}";
            });

        mcp.AddTool("self.dragon.is_birthday",
            "Check whether today is the owner's birthday. Call this at the start of a conversation. "
            "Returns {\"birthday\": true} on the birthday.",
            PropertyList(),
            [this](const PropertyList& p) -> ReturnValue {
                bool b = ambient_ && ambient_->IsBirthday();
                return b ? "{\"birthday\": true}" : "{\"birthday\": false}";
            });

        mcp.AddTool("self.dragon.birthday_show",
            "Play the birthday light show: eyes and tail flames at full brightness. "
            "Call it when wishing the owner a happy birthday.",
            PropertyList(),
            [this](const PropertyList& p) -> ReturnValue {
                leds_->SetBrightness(100);
                leds_->SetZone(DragonLeds::kAll, DragonLeds::Mode::kFlame, 255, 70, 0);
                leds_->FlashEyes();
                return true;
            });

        mcp.AddTool("self.dragon.set_brightness",
            "Set the brightness of all the dragon's LEDs, 0 to 100 percent.",
            PropertyList({
                Property("brightness", kPropertyTypeInteger, 0, 100)
            }),
            [this](const PropertyList& p) -> ReturnValue {
                leds_->SetBrightness(p["brightness"].value<int>());
                return true;
            });
    }

public:
    CustomBoard() { 
        InitializeI2c();
        InitializeTca9554();
        InitializeSpi();
        InitializeSpd2010Display();
        InitializeButtons();
        InitializeLeds();
        InitializeTouch();
        web_ = new DragonWeb(leds_);
        ambient_ = new DragonAmbient(
            display_, leds_,
            []() { return Application::GetInstance().GetDeviceState() == kDeviceStateIdle; },
            [this](bool dim) {
                auto bl = GetBacklight();
                if (dim) bl->SetBrightness(DRAGON_SCREEN_DIM_LEVEL);
                else bl->RestoreBrightness();
            });
        leds_->SetUserCallback([this]() { if (ambient_) ambient_->Activity(); });
        GetBacklight()->RestoreBrightness();
    }

    virtual AudioCodec* GetAudioCodec() override {
        static BoostCodec audio_codec(AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_SPK_GPIO_BCLK, AUDIO_I2S_SPK_GPIO_LRCK, AUDIO_I2S_SPK_GPIO_DOUT, I2S_STD_SLOT_LEFT, AUDIO_I2S_MIC_GPIO_SCK, AUDIO_I2S_MIC_GPIO_WS, AUDIO_I2S_MIC_GPIO_DIN, I2S_STD_SLOT_RIGHT); // I2S_STD_SLOT_LEFT / I2S_STD_SLOT_RIGHT / I2S_STD_SLOT_BOTH

        return &audio_codec;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }
    
    virtual Backlight* GetBacklight() override {
        static PwmBacklight backlight(DISPLAY_BACKLIGHT_PIN, DISPLAY_BACKLIGHT_OUTPUT_INVERT);
        return &backlight;
    }
};

DECLARE_BOARD(CustomBoard);

CustomBoard* CustomBoard::instance_ = nullptr;
