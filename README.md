# 📻 Cardputer FM Radio v2

> **给你的 M5Stack Cardputer v1.1 装上一台真正的 FM 收音机** —— 深色霓虹风 UI、大号频率数字、完整的搜台 / 存台 / SEEK 功能，全部基于一块 **TEA5767** 模块 + 一根 Grove 线。📡✨

<p align="center">
  <img alt="Board" src="https://img.shields.io/badge/Board-M5Stack%20Cardputer%20v1.1-35D6E8?style=for-the-badge">
  <img alt="Radio" src="https://img.shields.io/badge/Radio-TEA5767-FBBC4A?style=for-the-badge">
  <img alt="Platform" src="https://img.shields.io/badge/ESP32--S3-Arduino-00979D?style=for-the-badge&logo=arduino&logoColor=white">
  <img alt="License" src="https://img.shields.io/badge/License-MIT-3EDC97?style=for-the-badge">
</p>
<p align="center">
  <a href="https://github.com/sipjjeo/cardputer-fm-radio-v2/releases/latest"><img alt="Release" src="https://img.shields.io/github/v/release/sipjjeo/cardputer-fm-radio-v2?style=flat-square&color=F87171"></a>
  <img alt="Firmware" src="https://img.shields.io/badge/firmware-v2.1.0-131C30?style=flat-square">
  <img alt="Size" src="https://img.shields.io/badge/app.bin-632%20KB-64748B?style=flat-square">
  <img alt="I2C" src="https://img.shields.io/badge/I2C-0x60-8D9BB8?style=flat-square">
</p>

---

## 🖼️ 一眼入魂

<p align="center">
  <img src="docs/preview.svg" alt="UI Preview: main / tune entry / scanning / mute" width="92%">
</p>

<p align="center">
  <img src="docs/screenshots/montage.svg" alt="界面示意：开机 / 扫描结果 / 立体声 / 静音" width="92%">
</p>

> 🎨 以上为按固件 `drawUI()` 实际 240×135 坐标与配色重绘的矢量界面示意（主界面 / 频率输入 / 扫描进度 / 静音，以及 扫描 `1/11` / `96.20 MHz STEREO` / 静音提示）。真机实拍截图与发布包见 [Releases](https://github.com/sipjjeo/cardputer-fm-radio-v2/releases/latest)。

---

## ✨ 为什么值得刷

| | 功能 | 说明 |
|---|---|---|
| 🎛️ | **全新深色 UI** | 240×135 画布，大号频率数字、刻度尺、信号强度条、状态胶囊（FM / SAVED / SCANNED / STEREO / MUTE） |
| 🔍 | **全频段扫描** | 87.5 – 108.0 MHz、0.1 MHz 步进、实时进度条 + `FOUND n` 计数、`DEL` 中途取消 |
| 🎯 | **弱信号也能扫到台** | 判据 = `LEV ≥ 6/15` **或** `LEV ≥ 4/15 且检测到立体声导频`，专治室内 / 短线天线信号偏低 |
| ⏭️ | **SEEK 上/下** | `[` / `]` 自动搜下一个台，界面显示 `SEEKING >>` |
| ⌨️ | **手动输入频率** | 数字键 + `-` 小数点 + Enter，支持 `98.5` 这种直接输 |
| 🎚️ | **微调** | `.` / `;` 以 0.1 MHz 步进微调 |
| 💾 | **存台 / 删台** | SD 卡 `/RadioSta.txt` 持久化（`频率,台名`），临时文件+重命名安全写回 |
| 📻 | **SAVED / SCANNED 双模式** | `c` 一键切换已存台列表 / 扫描结果列表 |
| 🔇 | **静音 / 强制单声道** | `m` 静音、`f` 单声道 ↔ 立体声切换 |
| 💡 | **Fn + `+` / `-` 亮度** | 屏幕亮度 32 步进（音量控制见下方说明） |
| 📟 | **屏幕旋转自适应** | 自动规避 M5GFX 0.3.1 对 ST7789V2 面板的 `rotation_offset`，不再出现 90° 歪屏 |
| 🔇 | **信号跟随式降噪（v2.1.0，默认 AUTO）** | 开启 TEA5767 芯片自带 SNC（立体声弱信号平滑混向单声道）、HCC（高切压嘶声）、SMUTE（软静音无咔哒）；`o` 键在 AUTO / HIFI / DX 三档间切换（HIFI 关软静音与高切；DX 强制单声道） |
| 🎯 | **深度调谐（v2.1.0）** | 每次调台稳定后：先按 AN10133 §4.5 探测 ±450 kHz 镜像频点自动选低/高侧本振注入（`g` 键在 IMAGE LOW/HIGH/AUTO 间切换），再用 7 位 IF 计数器（写→≥27 ms→读，225 kHz≈55）做数字 AFC 对中（8.192 kHz 步进，限幅 ±3 步） |
| 🛡️ | **STEREO 徽标去抖（v2.1.0）** | 连续 3 次读到立体声才显示 STEREO、连续 4 次读单声道才退回 MONO，弱台边缘不再乱跳；调台后 900 ms 内 35 ms 快速回读状态，之后 180 ms |

---

## 🔌 硬件与接线

| Cardputer Grove 口 | TEA5767 模块 | 备注 |
|---|---|---|
| `GND` | `GND` | — |
| `5V` | `VCC` | — |
| `G2` (GPIO2) | `SDA` | I2C 数据 |
| `G1` (GPIO1) | `SCL` | I2C 时钟 |

- TEA5767 的 **7 位 I2C 地址是 `0x60`**（数据手册写地址 `0xC0` / 读地址 `0xC1`）。
- 驱动默认按 **32.768 kHz 晶振 + 高边注入（HLSI）** 配置，这也是淘宝 Grove TEA5767 模块的常见配置。若你的模块是 13 MHz 晶振，把 `TEA5767Local.h` 里 `_use32k` 改为 `false`。
- 🔊 **音频从 TEA5767 模块的 3.5 mm 耳机口 / L R 引脚输出**，Grove 线只负责 I2C + 供电，不带音频。接有源音箱或耳机即可。
- 📡 **强烈建议接天线**：在模块 `ANT` 焊盘/天线口接一根 70–75 cm 导线放窗边，信号能从 4–6/15 提升到 8/15 以上，扫描更稳。
- 💾 SD 卡（SPI）：`SCK=40, MISO=39, MOSI=14, CS=12`，把 `RadioSta.txt` 放 SD 卡根目录（格式 `97.50,Station name`，每行一个台）。

---

## 🎮 按键操作

| 按键 | 功能 |
|---|---|
| `,` / `/` | 列表中上一个 / 下一个电台（已存或扫描结果） |
| `[` / `]` | SEEK 上一个 / 下一个台（`DEL` 可取消） |
| `0-9` `-`(小数点) + `Enter` | 手动输入频率；`DEL` 退格，`` ` `` 取消 |
| `.` / `;` | 微调 −0.1 / +0.1 MHz |
| `s` | SCANNED 模式：重新全频段扫描（`DEL` 停止）；SAVED 模式：重新读取 SD 列表 |
| `c` | 切换 SCANNED / SAVED 模式 |
| `d` / `x` | 保存当前频率到 SD / 从 SD 删除当前频率 |
| `m` | 静音开 / 关 |
| `f` | 强制单声道 / 恢复立体声 |
| `o` | 接收档位：AUTO（SNC+HCC+软静音）→ HIFI → DX（并存 SD `/FMRadio.cfg`） |
| `g` | 镜像抑制本振侧：LOW → HIGH → AUTO（默认 AUTO，并存 SD `/FMRadio.cfg`） |
| `Enter` | 重设当前频率（关闭提示条） |
| `Fn` + `=`（即 `+`） / `Fn` + `-` | 屏幕亮度 + / − |

---

## 🚀 快速上手

### 方式 A：直接烧 Release 里的固件（推荐）

从 [Releases](https://github.com/sipjjeo/cardputer-fm-radio-v2/releases/latest) 下载 `Cardputer_FM_Radio_v2.bin`：

```bash
pip install esptool
python -m esptool --port COM3 --chip esp32s3 --baud 921600 \
  write-flash 0x10000 Cardputer_FM_Radio_v2.bin
```

Windows 也可以双击 `tools\flash_app.bat COM3`（需要 PATH 里有 python + esptool）。

> ⚠️ **只刷 app 分区（0x10000）**，不动 bootloader / 分区表，前提是设备上已有 M5Stack 出厂分区布局（app 从 0x10000 开始，大小 ≥ 0x9D900）。如果你之前把整片刷过别的分区表，请用 Arduino IDE 重新编译烧录整包。

### 方式 B：Arduino CLI / IDE 从源码编译

```bash
arduino-cli compile -b m5stack:esp32:m5stack_cardputer src/Cardputer_FM_Radio_v2
arduino-cli upload  -b m5stack:esp32:m5stack_cardputer -p COM3 src/Cardputer_FM_Radio_v2
```

或 Arduino IDE 打开 `src/Cardputer_FM_Radio_v2/Cardputer_FM_Radio_v2.ino`（文件夹名与 ino 同名），开发板选 **M5Stack Cardputer**。

编译环境（实测通过）：

| 组件 | 版本 |
|---|---|
| Arduino ESP32 core | `m5stack:esp32` **3.3.10** |
| FQBN | `m5stack:esp32:m5stack_cardputer` |
| M5Cardputer | 1.1.1 |
| M5Unified | 0.3.1 |
| M5GFX | 0.3.1 |

---

## 🧠 实现笔记（踩过的坑）

- **I2C 地址**：TEA5767 是 `0x60`（7 位）。网上不少老驱动写 `0x10`，会报 `not found`。
- **调谐公式**：`N = round(4 × (f_RF + 225 kHz) / f_ref)`，`f_ref = 32768 Hz`（XTAL=1，byte4 bit4），写入 byte1/byte2 的 `PLL[13:8]`/`PLL[7:0]`；byte3 置 `HLSI`(bit4)，byte4 置 `XTAL`(bit4)。调谐后等待 ≥ 100 ms 再读状态更稳。
- **状态读取**：读 5 字节 → `byte3 bit7 = STEREO`、`byte3[6:0] = IF 计数`、`byte4[7:4] = LEV(0–15)`。
- **扫描合并**：相邻命中在 ±0.26 MHz 内合并为信号最强的一个，避免同一个台刷出好几条。
- **屏幕旋转**：M5GFX 0.3.1 对 Cardputer 面板自带 `rotation_offset=1`，代码里先 `setRotation(0)`，若宽高不是 240×135 再 `setRotation(1)`，彻底避免 90° 歪屏。
- **音量**：TEA5767 **没有音量寄存器**，只有整体 MUTE 位。Grove 接口也无法输出音频。真正的音量请调外部音箱 / 耳机线控；`Fn + +/-` 目前映射为屏幕亮度，代码里集中在 `adjustBrightness()` 一处，将来接 I2C 音量芯片可直接改这里。

---

## 📁 仓库结构

```
cardputer-fm-radio-v2/
├── README.md
├── LICENSE
├── firmware/
│   └── Cardputer_FM_Radio_v2.bin        # 预编译固件（0x10000）
├── src/
│   └── Cardputer_FM_Radio_v2/
│       ├── Cardputer_FM_Radio_v2.ino    # 主程序
│       └── TEA5767Local.h               # 自包含 TEA5767 驱动
├── tools/
│   ├── flash_app.bat                    # Windows 一键烧录脚本
│   └── RadioSta.txt                     # 存台文件示例
├── docs/
│   ├── preview.svg                      # 四宫格 UI 矢量示意
│   ├── release_notes_v2.0.0.md          # 发布说明
│   └── screenshots/
│       └── montage.svg                  # 开机 / 扫描 / 立体声 / 静音 矢量示意
└── SHA256SUMS.txt
```

---

## 🧾 版本与更新

- **v2.1.0** — 与 CardputerZero FM 2.1.0 同步的接收可靠性升级：
  - STEREO/MONO 徽标去抖（连续 3 次立体声点亮、4 次单声道熄灭）；
  - 默认开启芯片 SNC + HCC + 软静音（AUTO 档），`o` 键切换 AUTO / HIFI / DX 并写入 SD `/FMRadio.cfg`；
  - IF 计数器按 AN10133 先写后读（≥27 ms），据此做数字 AFC 对中（±3 PLL 步内，8.192 kHz 步进）；
  - 新增 `IMAGE SIDE` 自动/手动本振注入侧选择（LOW / HIGH / AUTO，AUTO 探测 ±450 kHz 镜像槽）；
  - 调台后 900 ms 内 35 ms 快速状态轮询，之后 180 ms（原 500 ms）。
- **v2.0.0** — 首个公开版本：全新 UI、完整 FM 功能、TEA5767 驱动本机化、0x60 地址修复、弱信号立体声判据、旋转自适应、状态栏防重叠。详见 [docs/release_notes_v2.0.0.md](docs/release_notes_v2.0.0.md)。

---

## 🙏 致谢与许可

- 项目基于 [PatsBotBench/Cardputer_FM_Radio](https://github.com/PatsBotBench/Cardputer_FM_Radio)（MIT）改写，致谢原作者。
- 驱动寄存器配置参考 [big12boy/TEA5767](https://github.com/big12boy/TEA5767) 与 TEA5767HN 数据手册。
- 本项目以 **MIT License** 开源，见 [LICENSE](LICENSE)。

---

## ⚠️ 已知限制

- 室内无外接天线时信号读数偏低（实测 2–7/15），两次扫描结果可能有小幅出入；接上 `ANT` 天线后会稳定很多。
- 硬件无电子音量调节，仅支持软件静音（`m`）。
- 串口调试命令（`SHOT` / `K x` 等）仅用于开发验证，不影响正常使用。