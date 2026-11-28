# STC8G1K08A-SOP8：标准反相 SBUS 转 12CH PPM

目标 PCB：24 MHz 内部 IRC，P3.3 接标准反相 SBUS，P3.0 输出正脉冲 PPM，飞控为 INAV 1.9.1。工程包含 `src/main.c`、芯片寄存器头文件、参数头文件、`build.sh`、已生成的 `build/sbus2ppm.hex` 和 `inav-1.9.1.cli`。

## 接线

| SOP8 脚 | MCU 功能 | 连接 |
|---|---|---|
| 8 | P3.3 / INT1 | 接收机标准反相 SBUS 信号，经 PCB 上串联的 1 kΩ 电阻输入。软件设高阻输入、关闭内部上拉。 |
| 5 | P3.0 / ISP RXD | 接飞控的 PPM 输入。软件设推挽输出，启动和保护期间为低电平。烧录时由下载器 TX 接此脚。 |
| 6 | P3.1 / ISP TXD | 保留给下载器 RX；固件不改其工作模式。 |
| 3 | VCC | 按芯片和 PCB 的额定电压供电。 |
| 4 | GND | 与接收机、飞控、下载器共地。 |

下载器 TX 接 P3.0，RX 接 P3.1；若飞控 PPM 线路妨碍 ISP 握手，烧录时断开该线路。下载器和飞控不可同时主动驱动 P3.0。**在下载器提示等待上电时，先确保芯片断电，再重新上电进入 ISP；下载结束后断电、撤去下载器、恢复 PPM 接线，再上电。** 本次未执行这些实物操作。

## 编译及烧录

使用 SDCC 4.2 的 MCS-51 目标：

```sh
./build.sh
```

若 `sdcc` 不在 PATH，可设置 `SDCC_BIN=/path/to/sdcc ./build.sh`。烧录文件为 `build/sbus2ppm.hex`。**用 STC ISP 工具选择准确的 STC8G1K08A 型号，并将内部 IRC 目标频率配置为 24.000 MHz。** 固件仅将 CLKDIV 设为 1 分频，不能替代 ISP 对 IRC 基频的设定。P3.0 的 ISP RXD 功能在复位后的下载阶段仍可使用；应用程序运行后才转为 PPM 输出。

## 固件逻辑

- STC8G1K08A 官方寄存器表中 UART1 没有接收反相配置位，且 PCB 的 P3.3 不是 UART1 RXD 复用脚，因此使用 INT1 + T1 软件解码。中断向量分别为 T0 `000BH`、INT1 `0013H`、T1 `001BH`；优先级由 IP/IPH 设为 T1=3、INT1=2、T0=1。
- INT1 由 P3.3 的起始上升沿启动 T1。T1 以 1T / 8 位自动重载每 10 μs 采样一次，先在 5 μs 处检查起始位，然后读取 8 位数据、偶校验和两个停止位；物理电平在软件中取反。任一字节出错则丢弃当前帧。
- 只接受帧头 `0x0F`、25 字节、帧尾 `0x00` 和 flags 高四位为零的帧。SBUS2 的其他帧尾值未启用。
- CH1～CH11 从 SBUS 11 位通道值换算至 1000～2000 μs。CH12 为 RSSI；最近 32 个合法且无 Failsafe 的帧中只统计 bit2 Frame Lost。未满窗口的空位按正常帧计。bit3 Failsafe 只触发停发，不计入 RSSI。
- T0 用 12T / 16 位定时器生成每个 PPM 边沿，正脉冲标称 300 μs。CH12 后单独发一个 300 μs 的同步脉冲，再留低电平；相邻同步脉冲与下帧 CH1 的上升沿相隔 4000 μs。完整帧长为 12 个通道值之和加 4000 μs，即 16～28 ms。
- 主循环写备用通道组，T0 仅在帧边界交换组索引，避免帧内通道撕裂。T1 优先级 3，INT1 优先级 2，T0 优先级 1；串口采样可抢占 PPM ISR。软件接收在完整帧处理期间短暂关闭 INT1，正常 SBUS 帧间隔留有处理时间。
- 短时 Frame Lost 保持 CH1～CH11，继续更新 CH12。自最后正常控制帧起 1200 ms 持续丢帧，或 100 ms 无合法帧，或 bit3 置位，停止 PPM 并保持 P3.0 低电平，内部 RSSI 百分比清零。上电及保护后须连续 5 个正常帧才重新输出。看门狗约 1 秒，主循环持续喂狗。

## INAV 1.9.1 CLI

将 `inav-1.9.1.cli` 的命令输入飞控 CLI。还需在飞控目标板上选用实际支持 PPM 输入的引脚/资源，确认通道排列与遥控器一致，并配置 RTH 所需的导航条件。`rssi_channel = 12` 使 INAV 把第 12 路 PPM 当作 RSSI。

INAV 1.9.1 原版 PPM 驱动接受 4～16 路、750～2250 μs 的通道间隔，靠大于 2700 μs 的同步间隔分帧，并要求约 25 帧稳定帧数后确认路数。因此固件在 CH12 后保留独立同步脉冲。原版 RX 层在 PPM 断流后约 100 ms 判定无接收信号；Failsafe 层另有 200 ms 基础延时与 `failsafe_delay` 的 100 ms 单位。持续 bit2 丢帧时，本固件约 1.2 秒停发，加 INAV 的约 0.1 + 0.2 + 0.5 秒，目标合计约 2 秒。断流 100 ms 或 bit3 立即停发的情况会更早触发飞控保护。

## 尚未实机验证

本次只完成源码审查和编译，**未烧录、未连接接收机/飞控、未做时序仿真或飞行测试**。仍需在实机逐项检查：24 MHz IRC 实际误差、SBUS 每位采样裕量、T1/T0 抢占导致的 PPM 脉宽与同步间隔抖动、25 字节帧的连续接收、奇偶/停止位错误拦截、32 帧 RSSI 窗口、100 ms 断流、1200 ms 连续 bit2、bit3 立即停发、5 帧恢复、INAV 识别 12 路和 RTH 进入时刻。编译成功不代表飞行可靠。

## 核对资料

- STC 官方 [STC8G1K08A 特性和 SOP8 引脚](https://www.stcmicro.com/datasheet/STC8G1K08A_Features.pdf)
- STC 官方 [STC8G 技术手册](https://www.stcmicro.com/datasheet/STC8G-cn.pdf)：STC8G1K08A 的 SFR、GPIO、INT1、T0/T1、WDT 章节
- INAV 1.9.1 原版 [PPM 接收驱动](https://github.com/iNavFlight/inav/blob/1.9.1/src/main/drivers/rx_pwm.c)、[RX 层](https://github.com/iNavFlight/inav/blob/1.9.1/src/main/rx/rx.c)、[Failsafe](https://github.com/iNavFlight/inav/blob/1.9.1/src/main/flight/failsafe.c)、[CLI 参数表](https://github.com/iNavFlight/inav/blob/1.9.1/src/main/fc/settings.yaml)
