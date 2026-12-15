# ESP-NOW 遥控飞机

基于 **ESP32-C3FN4** 和 **ESP-NOW Long Range** 的低成本双发遥控飞机项目，包含遥控端、接收端、共享协议栈、摇杆安全处理和 160×80 横屏 HUD。

![遥控端 HUD](screenshots/esp-now-rc-hud.png)

## 功能概览

### 遥控端

- ESP32-C3FN4，ESP-NOW Long Range，固定信道 6。
- 两路双轴摇杆、4 个独立按键和 2 个摇杆中键，按键通过 PCA9554 扩展。
- 启动时自动校准四轴机械中位；ADC 数据经过一阶低通、斜率校准和 `±300 mV` 死区。
- THR 使用积分锁定逻辑：上拨按杆量增加，回中保持，下拨减少，范围限制为 `0–100%`。
- STR、S1、S2 支持 LOW/HIGH 速率、EXPO 曲线和独立微调。
- ST7735S 0.96 英寸 LCD，横屏 `160×80`，显示链路、解锁状态、RSSI、电池电压、THR、STR、S1 和 S2。
- 50 Hz 控制帧，使用 CRC16-CCITT、序号检查和遥测超时保护。

### 接收端

- 两路 25 kHz 低边 AO3400A PWM，用于两路直流空心杯电机。
- 两路 50 Hz 舵机 PWM，支持 3.2–5 V 舵机。
- 100 ms 无合法控制帧时关闭电机并将舵机回中。
- 上锁、KILL、链路丢失和按钮故障会清零电机输出。
- MAC、设备 ID、CRC 和序号验证，绑定信息保存在 NVS。
- WS2812B 状态灯显示未连接、未解锁、已解锁和配对状态。
- 运行中长按接收端 BOOT 2 秒，进入 30 秒重新配对窗口。

> 当前链路使用 CRC、MAC/设备 ID 绑定和序号检查，但未启用 ESP-NOW 加密，不能视为安全加密遥控链路。

## 硬件概要

| 部分 | 当前方案 |
|---|---|
| 主控 | ESP32-C3FN4，4 MB 内置 Flash |
| 遥控输入 | 2 个双轴模拟摇杆、6 个按键，PCA9554 I²C 扩展 |
| 显示 | ST7735S 0.96 英寸 IPS，`160×80` 横屏 |
| 接收输出 | 2 路 25 kHz 电机 PWM、2 路 50 Hz 舵机 PWM |
| 电机驱动 | 每路独立 AO3400A N-MOSFET，低边驱动，仅支持单向旋转 |
| 接收供电 | 1S 电池直接供电机和舵机，ME6217C33M5G 为 MCU 提供 3.3 V |
| 状态指示 | WS2812B |
| 无线 | ESP-NOW Long Range，2.4 GHz |

详细硬件说明、BOM、引脚和 PCB 约束见 [plan.md](plan.md)。电路网表见：

- [遥控端网表](Netlist_Schematic3_2026-11-13.tel)
- [接收端网表](Netlist_Schematic4_2026-11-13.tel)

## 仓库结构

```text
.
├─ firmware/
│  ├─ components/      共享协议、输入、控制、显示、链路和输出组件
│  ├─ remote/          遥控端 ESP-IDF 工程
│  ├─ receiver/        接收端 ESP-IDF 工程
│  ├─ tests/           输入、油门、LCD 和电机启动安全测试
│  └─ tools/           ESP-IDF 环境与批量构建脚本
├─ docs/               HUD 设计与实现记录
├─ screenshots/        HUD 状态截图
├─ plan.md             硬件设计、接口和安全约束
├─ Netlist_*.tel       EasyEDA 导出网表
├─ esp32c3.pdf         ESP32-C3 参考资料
└─ KAC-LCD-096-8pin-SPI.pdf LCD 模组资料
```

固件细节见 [firmware/README.md](firmware/README.md)。

## 开发环境

- ESP-IDF **5.5.4**
- PowerShell 7（`pwsh`）
- Git
- Python 3（用于主机侧合约测试）

`firmware/tools/enter-idf.ps1` 当前按 Windows 默认安装目录配置：

```text
C:\Espressif\frameworks\esp-idf-v5.5.4
C:\Espressif
```

如果本机安装路径不同，请先修改该脚本。

## 构建

在仓库根目录执行：

```powershell
pwsh -File .\firmware\tools\build-all.ps1
```

只构建一端：

```powershell
pwsh -File .\firmware\tools\build-all.ps1 -Target remote
pwsh -File .\firmware\tools\build-all.ps1 -Target receiver
```

也可手动加载环境后构建：

```powershell
. .\firmware\tools\enter-idf.ps1

Push-Location .\firmware\remote
idf.py build
Pop-Location

Push-Location .\firmware\receiver
idf.py build
Pop-Location
```

生成文件位于：

```text
firmware/remote/build/esp_now_remote.bin
firmware/receiver/build/esp_now_receiver.bin
```

## 运行测试

```powershell
py -3 -m unittest discover -s firmware/tests -p "test_*.py" -v
```

Linux/macOS 或未安装 Python Launcher 的环境可将 `py -3` 替换为 `python3`。

当前主机侧测试覆盖：

- 摇杆中点、增益和死区逻辑
- 四轴低通滤波参数
- THR 积分锁定及安全清零
- HUD 与固件字段一致性
- LCD 初始化参数
- 电机上电低电平保持和 LEDC 初始化安全

## 烧录

### 遥控端

遥控端使用 USB-C 连接 ESP32-C3 USB Serial/JTAG：

```powershell
. .\firmware\tools\enter-idf.ps1
Set-Location .\firmware\remote
idf.py -p COMx flash monitor
```

### 接收端

接收端使用 4-pin `CN1` 连接 3.3 V USB-UART：

```text
CN1.2 TX  -> USB-UART RX
CN1.3 RX  -> USB-UART TX
CN1.4 3V3 -> USB-UART 3V3（可选，避免与电池供电冲突）
CN1.1 GND -> USB-UART GND
```

```powershell
. .\firmware\tools\enter-idf.ps1
Set-Location .\firmware\receiver
idf.py -p COMx flash monitor
```

接收端没有独立 RESET 按键。需要进入下载模式时，按住 BOOT 后重新上电或复位。

## 基本操作

| 输入 | 功能 |
|---|---|
| 左摇杆纵向 | THR 积分锁定油门：上拨增加、回中保持、下拨减少 |
| 左摇杆横向 | STR 差速转向 |
| 右摇杆纵向 | S1 舵机 |
| 右摇杆横向 | S2 舵机，微调模式下用于修改当前微调值 |
| A 短按 | 条件满足时 ARM；已解锁时上锁并清零油门 |
| A 长按 1.2 秒 | 清空全部微调 |
| B 短按 | KILL：立即上锁并清零油门 |
| B 长按 1.2 秒 | 进入或退出微调模式 |
| C 短按 | LOW/HIGH 速率切换 |
| C 长按 1.2 秒 | EXPO 开关 |
| D 短按 | 微调模式下切换 STR/S1/S2 微调轴 |
| D 长按 2 秒 | 发送配对请求 |
| 接收端 BOOT 长按 2 秒 | 打开 30 秒重新配对窗口 |

正常飞行前顺序：

```text
接收端上电
→ 遥控端链路正常
→ 确认锁定油门为 0%
→ 短按 A 解锁
→ 上拨 THR 增加油门
```

## 安全边界

**首次上电、修改接线或烧录新固件后必须拆掉螺旋桨。**

1. 未按 A 解锁时两路电机必须保持停止。
2. B 键必须能在任意油门下立即上锁并停止电机。
3. 关闭遥控端后，接收端必须在 100 ms 内进入失控保护。
4. 检查两路电机方向、舵机方向和机械限位后再安装螺旋桨。
5. 当前硬件使用低边单 MOS，电机只能单向旋转；转向依赖左右差速。
6. 当前接收端电池入口没有 PTC、反接保护和独立 TVS，电池轨仅有一颗 10 µF 电容；高电流电机应用需评估连接器、线材、电池压降和补加储能电容。
7. 遥控端 GPIO2 直接连接右摇杆 X 轴，属于 ESP32-C3 Strapping 引脚，量产前应处理启动电平风险。

更多安全细节见 [plan.md](plan.md) 和 [firmware/README.md](firmware/README.md)。

## 第三方资料

`02-瀚彩0.96IPS显示屏STM32F103C8T6_SPI例程` 与配套 PDF 仅作为 LCD 驱动移植的硬件/固件参考，版权归原厂商或原作者所有。本项目尚未声明开源许可证。
