#!/usr/bin/env python3
"""把「龍」功能裝進 xiaozhi-esp32 內建的 Waveshare ESP32-S3-Touch-LCD-1.46 板型。

用法（在 waveshare-146 資料夾裡）：
    python install_146.py C:\\path\\to\\xiaozhi-esp32

做三件事（重複執行不會重複加）：
1. 備份原本的板型檔（加 .orig），再把這個資料夾的檔案複製進
   main/boards/waveshare/esp32-s3-touch-lcd-1.46/
2. 在 main/idf_component.yml 加入 SPD2010 觸控元件
3. 在 main/CMakeLists.txt 結尾加入 esp_http_server／esp_netif 連結
之後照常編譯這個板型：python scripts/build.py esp32-s3-touch-lcd-1.46
"""
import shutil
import sys
from pathlib import Path

BOARD = "esp32-s3-touch-lcd-1.46"
SKIP = {"install_146.py", "README_146.md", "build_146.yml"}


def die(msg):
    print("錯誤：" + msg)
    sys.exit(1)


def main():
    if len(sys.argv) != 2:
        die("用法：python install_146.py <xiaozhi-esp32 資料夾>")
    repo = Path(sys.argv[1])
    board_dir = repo / "main" / "boards" / "waveshare" / BOARD
    if not board_dir.is_dir():
        die(f"找不到 {board_dir}。請確認小智版本含有 Waveshare 1.46 板型（v2.4.0 以上）")

    here = Path(__file__).resolve().parent
    for src in sorted(here.iterdir()):
        if not src.is_file() or src.name in SKIP:
            continue
        dst = board_dir / src.name
        orig = board_dir / (src.name + ".orig")
        if dst.exists() and not orig.exists() and dst.read_bytes() != src.read_bytes():
            shutil.copy2(dst, orig)
        shutil.copy2(src, dst)
        print("已複製：" + src.name)

    comp = repo / "main" / "idf_component.yml"
    text = comp.read_text(encoding="utf-8")
    if "esp_lcd_touch_spd2010" in text:
        print("idf_component.yml：已有 SPD2010 觸控元件，略過")
    else:
        key = "  espressif/esp_lcd_spd2010:"
        i = text.find(key)
        if i < 0:
            die("idf_component.yml 找不到 esp_lcd_spd2010 那一行，請手動加入：\n"
                "  espressif/esp_lcd_touch_spd2010: ^2.1.0")
        j = text.find("\n", i) + 1
        text = text[:j] + "  espressif/esp_lcd_touch_spd2010: ^2.1.0\n" + text[j:]
        comp.write_text(text, encoding="utf-8")
        print("idf_component.yml：已加入 esp_lcd_touch_spd2010")

    cmake = repo / "main" / "CMakeLists.txt"
    text = cmake.read_text(encoding="utf-8")
    marker = "# dragon-desk extra links"
    if marker in text:
        print("CMakeLists：額外連結已存在，略過")
    else:
        text += ("\n" + marker + "\n"
                 "target_link_libraries(${COMPONENT_LIB} PRIVATE idf::esp_http_server idf::esp_netif)\n")
        cmake.write_text(text, encoding="utf-8")
        print("CMakeLists：已加入 esp_http_server／esp_netif 連結")

    print("\n完成。編譯指令：python scripts/build.py " + BOARD)


if __name__ == "__main__":
    main()
