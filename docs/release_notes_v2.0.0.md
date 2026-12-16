# 📻 Cardputer FM Radio v2 — v2.0.0

首次公开发布：为 **M5Stack Cardputer v1.1** 打造的完整版 FM 收音机固件，配合 **TEA5767** 模块（Grove 口直连）使用。

## ✨ 本次亮点

- 🎛️ **全新深色 UI**：大号频率数字、刻度尺、信号强度条、状态胶囊（FM / SAVED / SCANNED / STEREO / MUTE），240×135 全屏画布
- 🔍 **完整 FM 功能**：全频段扫描（87.5–108.0，0.1 步进，可取消）、SEEK 上/下、手动频率输入、±0.1 MHz 微调、静音、强制单声道、SAVED / SCANNED 双模式、SD 存台/删台
- 🔧 **TEA5767 驱动本机化**（`TEA5767Local.h`）：I2C 地址修正为 `0x60`（7 位），32.768 kHz 晶振 + HLSI，支持状态读取、静音、单声道、软静音 / HCC / SNC / 去加重位
- 📡 **弱信号立体声判据**：`LEV ≥ 6/15` 或 `LEV ≥ 4/15 且 STEREO=1` 记为候选台，相邻 ±0.26 MHz 合并取最强；实测室内弱信号下也可扫出 7–11 个台
- 🖥️ **屏幕旋转自适应**：规避 M5GFX 0.3.1 对 ST7789V2 的 `rotation_offset`，杜绝 90° 歪屏
- 🧹 **UI 修复**：状态栏信号值与索引不再重叠，扫描进度页精简排版
- 💡 **Fn + `+` / `-`**：屏幕亮度 32 步进

## 📦 下载物

| 文件 | 说明 | 刷写地址 |
|---|---|---|
| `Cardputer_FM_Radio_v2.bin` | 应用固件（645,376 字节） | `0x10000` |
| `Cardputer_FM_Radio_v2-v2.0.0-source.zip` | 源码包（ino / 驱动 / README / LICENSE / 文档 / 示意图） | — |
| `RadioSta.txt` | SD 卡存台示例 | 放 SD 根目录 |
| `SHA256SUMS.txt` | 所有附件 SHA-256 | — |

## 🚀 烧录

```bash
pip install esptool
python -m esptool --port COM3 --chip esp32s3 --baud 921600 write-flash 0x10000 Cardputer_FM_Radio_v2.bin
```

- 只刷 app 到 `0x10000`，不动 bootloader / 分区表（适用于出厂分区布局的 Cardputer v1.1）
- 需要硬件：M5Stack Cardputer v1.1（ESP32-S3，8 MB Flash）+ TEA5767（Grove：SCL=G1, SDA=G2, 5V, GND）
- 音频从 TEA5767 模块的 3.5 mm 口 / L R 引脚输出；Grove 不带音频

## ⚠️ 说明

- TEA5767 无音量寄存器，仅支持静音开关；音量请用外部音箱 / 耳机线控调节
- 建议在模块 `ANT` 焊盘接 70–75 cm 导线天线，信号可从 4–6/15 提升到 8/15 以上
- 编译环境：Arduino core `m5stack:esp32` 3.3.10，FQBN `m5stack:esp32:m5stack_cardputer`，M5Cardputer 1.1.1 / M5Unified 0.3.1 / M5GFX 0.3.1

## 🙏 致谢

基于 [PatsBotBench/Cardputer_FM_Radio](https://github.com/PatsBotBench/Cardputer_FM_Radio)（MIT）改写，寄存器配置参考 [big12boy/TEA5767](https://github.com/big12boy/TEA5767) 与 TEA5767HN 数据手册。
