# 📻 Cardputer FM Radio v2 — v2.1.0

与 CardputerZero FM 2.1.0 同步的接收质量更新，目标硬件不变：**M5Stack Cardputer v1.1（ESP32-S3）+ TEA5767（Grove：SCL=G1, SDA=G2）**。

## ✨ 本次更新

- 🛡️ **STEREO / MONO 徽标去抖** — TEA5767 导频检测器在弱台边缘会漏电误判（AN10133 §3.6.2）。界面改为连续 3 次读到立体声才显示 `STEREO`、连续 4 次读到单声道才退回 `MONO`；芯片原始标志仍用于扫描候选判断。
- 📡 **信号跟随式降噪默认开启** — 上电默认 `AUTO` 档：SNC（弱信号立体声平滑混向单声道）+ HCC（高切控制压嘶声）+ 软静音（SMUTE，过渡平滑）。按 `o` 在 `AUTO → HIFI → DX` 间切换：HIFI 关闭软静音与高切（本地强台最宽音质），DX 强制单声道（远距离弱台）。
- 🎯 **IF 计数器数字 AFC** — 按 AN10133 §4.3，IF 计数器必须先写调谐器、等待至少 27 ms 再读，原来只读不写得到的常是旧值。每次调台稳定后读取新鲜 IF 计数（32.768 kHz 晶振下标称 225 kHz ≈ 55），按 4096 Hz/计数换算、以 8.192 kHz PLL 步进对中，限幅 ±3 步（约 ±25 kHz），消化偏调造成的嘶声/失真。
- 🖼️ **镜像频点自动回避（IMAGE SIDE）** — 新增 `g` 键在 `LOW → HIGH → AUTO` 间切换（默认 AUTO）。AUTO 档在每次调台稳定后短暂静音，按 AN10133 §4.5 探测 f+450 kHz 与 f−450 kHz 两个镜像槽的信号电平，保留干扰更小的一侧本振注入，然后自动恢复原频率与静音状态。
- ⏱️ **状态回读节奏对齐** — 调台后 900 ms 内 35 ms 间隔快速轮询，之后 180 ms（原固定 500 ms）。
- 💾 **设置持久化** — 接收档位与镜像侧选择保存到 SD `/FMRadio.cfg`（`rx=`、`hilo=`），下次上电自动恢复。
- 📺 扫描页实时刷新频率数字本来就已具备（`prescanStations()` 每 40 ms 重绘），本次保持不变。

## 🎮 新增按键

| 按键 | 功能 |
|---|---|
| `o` | 接收档位 AUTO → HIFI → DX（toast 显示当前档，写 SD） |
| `g` | IMAGE SIDE LOW → HIGH → AUTO（写 SD） |

原按键全部不变：`/ ,` 列表、`[ ]` SEEK、`d` 存台、`x` 删台、`c` 模式、`s` 扫描/重载、`m` 静音、`f` 强制单声道、`.` `;` 微调、数字键输入频率、`Enter` 重调、`Fn + =/-` 亮度。

## ⚠️ 与 Zero 版的差异

- Cardputer 是独立固件，没有“退出应用”概念，因此 Grove 口随整机上电常通，不做进入/退出断电控制（Zero 版的 `grove_5v_out`/`grove_fun` 生命周期属于 CardputerZero 平台专属）。
- Cardputer 的 SEEK 是主机逐点扫描，不是 TEA5767 硬件 SM 搜台，因此 AN10133 §4.5.2 的“搜索起点 +1 栅格”只适用于 Zero 版硬件搜索路径。
- TEA5767 无音量寄存器、无 RDS、无数字音频输出，音频从模块自身 3.5 mm / L R 输出，软件无法做 DSP 重低音或均衡。

## 📦 附件

| 文件 | 说明 | 刷写地址 |
|---|---|---|
| `Cardputer_FM_Radio_v2.bin` | 应用固件（647,568 字节，编译通过：app 647,415 B / 49% flash，全局变量 33,604 B / 10% RAM） | `0x10000` |
| `Cardputer_FM_Radio_v2-v2.1.0-source.zip` | 源码包 | — |
| `RadioSta.txt` | SD 卡存台示例 | 放 SD 根目录 |
| `SHA256SUMS.txt` | 校验和 | — |

```bash
python -m esptool --port COM3 --chip esp32s3 --baud 921600 write-flash 0x10000 Cardputer_FM_Radio_v2.bin
```
