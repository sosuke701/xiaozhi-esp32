# 龍桌寵：Waveshare 1.46 版

板子：Waveshare ESP32-S3-Touch-LCD-1.46B 或 1.46C（412×412 圓形螢幕，觸控、麥克風、喇叭都在板上）。

## 腳位
| 用途 | 腳位 |
|---|---|
| 頭部燈帶資料（眼睛、嘴巴） | GPIO12（排針） |
| 底座燈帶資料（光環、尾巴） | GPIO13（排針） |
| 電源 | 5V、GND 由底座 USB-C 直接分出，不經過板子 |
| 資料線 | 各串 330Ω，電源端並 1000µF |

GPIO14、16、17 是 SD 卡槽，GPIO6、7 是電源開關，不能用。

## 編譯（雲端，不用裝環境）
1. 在 GitHub 把 78/xiaozhi-esp32 fork 到自己的帳號
2. 把整個 waveshare-146 資料夾上傳到 fork 的根目錄
3. 把 build_146.yml 放到 `.github/workflows/build_dragon.yml`
4. Actions → Build dragon desk → Run workflow
5. 完成後下載 merged-binary.bin

## 燒錄
用 Chrome 開 esptool-js，連上板子，把 merged-binary.bin 燒到位址 0x0。

## 本機編譯
    python waveshare-146/install_146.py <xiaozhi-esp32 資料夾>
    cd <xiaozhi-esp32>
    python scripts/build.py esp32-s3-touch-lcd-1.46
（需要 ESP-IDF 6.0.1 以上，官方建議 release/v6.1）

## 還沒測過的地方
- 程式還沒編譯過，第一次編譯若報錯，把錯誤貼給我
- 觸控方向若上下左右顛倒，改 config.h 的 TOUCH_SWAP_XY、TOUCH_MIRROR_X、TOUCH_MIRROR_Y
- 觸控用輪詢讀取，若反應遲鈍再改成中斷
