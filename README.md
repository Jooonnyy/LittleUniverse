# Little Universe — Pixel Dream

ESP32-S3 全息棱镜桌面物件。240×240 ST7789 屏幕，像素风 UI，九大场景。
从零重建中，一步一步推进，每一步一个可回滚提交。
九个场景各有专属动态背景（代码粒子：数据流/银河流星/飘雪彩灯/气泡波浪/均衡器音符/暖色光斑/爪印爱心/表盘/爱心纸屑）和各自的吉祥物图。

## 硬件

- 微雪 ESP32-S3 开发板（无触摸版）
- ST7789 240×240 SPI 屏幕，经棱镜投影观看（黑底 = 透明）
- 按键：`+` = GPIO4，`-` = GPIO0
- 电池使能：GPIO2（BAT_EN）

引脚定义：

| 功能 | GPIO |
|---|---|
| LCD_SCLK | 38 |
| LCD_MOSI | 39 |
| LCD_CS | 21 |
| LCD_DC | 45 |
| LCD_RST | 40 |
| LCD_BL | 46 |
| BAT_EN | 2 |
| KEY_PLUS | 4 |
| KEY_MINUS | 0 |

## 工具链

- Arduino IDE，框架 Arduino（ESP32 核心 4.0，BLE 使用新版 `<BLE.h>` 统一 API）
- 库：Adafruit_GFX、Adafruit_ST7789
- 全帧缓冲 `GFXcanvas16`，目标 30 FPS

## Arduino 设置（ESP32-S3-LCD-1.54）

- Board: ESP32S3 Dev Module
- Flash Size: 16MB (128Mb)
- PSRAM: OPI PSRAM
- Partition Scheme: 任意（工程内 partitions.csv 覆盖）
- Upload Speed: 921600
- Erase All Flash Before Sketch Upload: Disabled

## 操作（主页）

- `+` 短按：下一个场景
- `-` 短按：上一个场景
- `+` 长按 0.8 秒：切换棱镜镜像模式

## 工程结构

```
11.ino            主程序（Arduino 要求与文件夹同名，保持在根目录）
buttons.h         按键状态与短按/长按检测（自定义类型放头文件，
                  避免 Arduino 自动原型生成时类型未定义）
README.md         本文件
docs/
  index.html      手机网页控制台（Web Bluetooth，GitHub Pages 托管）
  BLE-PROTOCOL.md 蓝牙传图协议
  PIXEL-DREAM.md  设计系统与九大场景规划
  ROADMAP.md      分阶段路线图与进度
mascot_bitmap.h   内置吉祥物位图（用户提供的黑底抠图转 RGB565 + 透明掩码）
mascot_store.h    吉祥物持久化（LittleFS 保存/加载/恢复默认）
ble_image.h       BLE 传图与远程控制（协议见 docs/BLE-PROTOCOL.md）
partitions.csv    16MB 分区表（3MB APP×2 + 9.9MB LittleFS，IDE 自动识别）
tools/
  make_mascot_bitmap.py  抠图转位图脚本
assets/
  README.md       素材管理规则（素材不自创，逐项商量后加入）
```

后续代码拆分时，`.h` / `.cpp` 文件与 `11.ino` 放在同一目录
（Arduino 多文件 sketch 规则），按模块命名，如 `spirit.h`、`scenes.h`。

## 更新方式

本地工程目录 `D:\Study\esp32\11` 已连接本仓库，更新：

```powershell
cd 'D:\Study\esp32\11'
git pull
```

然后在 Arduino IDE 打开 `11.ino` 编译上传。
