#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

#include <driver/gpio.h>
#include <driver/spi_master.h>

#define AUDIO_INPUT_SAMPLE_RATE  16000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000
// 喇叭數位增益（倍數）。1.0＝不放大；2.0＝約 +6dB；太大會破音，建議 1.5～2.5
#define AUDIO_OUTPUT_GAIN        2.0f

#define BOOT_BUTTON_GPIO        GPIO_NUM_0
#define PWR_BUTTON_GPIO         GPIO_NUM_6
#define PWR_Control_PIN         GPIO_NUM_7

#define AUDIO_I2S_MIC_GPIO_WS   GPIO_NUM_2
#define AUDIO_I2S_MIC_GPIO_SCK  GPIO_NUM_15
#define AUDIO_I2S_MIC_GPIO_DIN  GPIO_NUM_39
#define AUDIO_I2S_SPK_GPIO_DOUT GPIO_NUM_47
#define AUDIO_I2S_SPK_GPIO_BCLK GPIO_NUM_48
#define AUDIO_I2S_SPK_GPIO_LRCK GPIO_NUM_38

#define I2C_SCL_IO          GPIO_NUM_10       
#define I2C_SDA_IO          GPIO_NUM_11        


#define I2C_ADDRESS         ESP_IO_EXPANDER_I2C_TCA9554_ADDRESS_000

#define DISPLAY_WIDTH       412
#define DISPLAY_HEIGHT      412
#define DISPLAY_MIRROR_X    false
#define DISPLAY_MIRROR_Y    false
#define DISPLAY_SWAP_XY     false

#define QSPI_LCD_H_RES           (412)
#define QSPI_LCD_V_RES           (412)
#define QSPI_LCD_BIT_PER_PIXEL   (16)

#define QSPI_LCD_HOST           SPI2_HOST
#define QSPI_PIN_NUM_LCD_PCLK   GPIO_NUM_40
#define QSPI_PIN_NUM_LCD_CS     GPIO_NUM_21
#define QSPI_PIN_NUM_LCD_DATA0  GPIO_NUM_46
#define QSPI_PIN_NUM_LCD_DATA1  GPIO_NUM_45
#define QSPI_PIN_NUM_LCD_DATA2  GPIO_NUM_42
#define QSPI_PIN_NUM_LCD_DATA3  GPIO_NUM_41
#define QSPI_PIN_NUM_LCD_RST    GPIO_NUM_NC
#define QSPI_PIN_NUM_LCD_BL     GPIO_NUM_5

#define DISPLAY_OFFSET_X  0
#define DISPLAY_OFFSET_Y  0

#define TP_PORT          (I2C_NUM_1)
#define TP_PIN_NUM_SDA   (I2C_SDA_IO)
#define TP_PIN_NUM_SCL   (I2C_SCL_IO)
#define TP_PIN_NUM_RST   (GPIO_NUM_NC)
#define TP_PIN_NUM_INT   (GPIO_NUM_4)

#define DISPLAY_BACKLIGHT_PIN           QSPI_PIN_NUM_LCD_BL
#define DISPLAY_BACKLIGHT_OUTPUT_INVERT false

#define TAIJIPI_SPD2010_PANEL_BUS_QSPI_CONFIG(sclk, d0, d1, d2, d3, max_trans_sz) \
    {                                                                             \
        .data0_io_num = d0,                                                       \
        .data1_io_num = d1,                                                       \
        .sclk_io_num = sclk,                                                      \
        .data2_io_num = d2,                                                       \
        .data3_io_num = d3,                                                       \
        .max_transfer_sz = max_trans_sz,                                          \
    }



// ===== 觸控：SPD2010（I2C 位址 0x53，與 IMU、RTC、IO 擴展共用 I2C 匯流排）=====
// 觸控的重置腳接在 IO 擴展 EXIO1，開機時由 InitializeTca9554() 一起重置
#define TOUCH_INT_PIN  GPIO_NUM_4
// 觸控方向校正：點的位置和畫面對不上時，調整這三個（0 或 1）
#define TOUCH_SWAP_XY   0
#define TOUCH_MIRROR_X  0
#define TOUCH_MIRROR_Y  0

// ===== 手機控制網頁 =====
// 手機連同一個 Wi-Fi，打開 http://裝置IP/?k=這個密碼
// 送人前請改成自己的密碼（只用英文和數字）
#define DRAGON_WEB_KEY  "dragon"

// ===== LED 燈帶（WS2812B COB 160 顆／米）=====
// 微雪 1.46 排針上的空腳位：GPIO12、GPIO13（GPIO14/16/17 是 SD 卡槽，不用 SD 卡也建議避開）
// 兩條資料線（資料線串 330Ω 電阻）：
//   頭部燈帶 GPIO12：左眼 → 右眼 → 嘴巴
//   底座燈帶 GPIO13：底座光環 → 尾巴（光環末端接進尾巴）
#define DRAGON_LED_HEAD_GPIO   GPIO_NUM_12
#define DRAGON_LED_BASE_GPIO   GPIO_NUM_13
#define DRAGON_LED_EYE_COUNT   3    // 每隻眼睛幾顆
#define DRAGON_LED_MOUTH_COUNT 6    // 嘴巴火焰幾顆（約 4 cm，依實際長度改）
#define DRAGON_LED_TAIL_COUNT  24   // 尾巴幾顆（15 cm ≈ 24 顆）
#define DRAGON_LED_RING_COUNT  44   // 底座光環幾顆（Φ88 一圈約 276 mm ≈ 44 顆）
#define DRAGON_LED_DEFAULT_BRIGHTNESS 60  // 預設亮度 0~100
#define DRAGON_LED_MAX_PERCENT 80   // 亮度上限：全部燈約 80 顆，全白約 1.2 A，限制在 80% 約 1 A

// ===== 待機時鐘、自動調暗、生日彩蛋 =====
#define DRAGON_TZ                 "UTC0"   // 小智伺服器已把系統時間換成當地時間，所以這裡不能再加時區
#define DRAGON_BIRTHDAY_MONTH     3        // 收禮人生日：3 月
#define DRAGON_BIRTHDAY_DAY       8        // 8 日
#define DRAGON_CLOCK_AFTER_SEC    15       // 待機幾秒後顯示時鐘
#define DRAGON_DIM_AFTER_SEC      300      // 久沒互動幾秒後燈調暗
#define DRAGON_DIM_PERCENT        20       // 調暗後的亮度比例（%）
#define DRAGON_NIGHT_START_HOUR   23       // 深夜開始（含）
#define DRAGON_NIGHT_END_HOUR     7        // 深夜結束（不含）
#define DRAGON_SCREEN_DIM_LEVEL   15       // 調暗時螢幕背光（0~100）


#endif // _BOARD_CONFIG_H_
