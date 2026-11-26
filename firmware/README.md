# ESP-NOW 遥控器固件

本目录包含两个独立的 ESP-IDF 5.5.4 工程和一个共享组件目录：

```text
firmware/
  components/      共享协议、输入、显示、无线、安全和输出组件
  remote/          遥控端工程
  receiver/        接收端工程
  tools/           ESP-IDF 环境辅助脚本
```

## 已实现功能

### 遥控端

- ESP32-C3FN4，ESP-NOW Long Range，固定信道 6。
- 4 路 ADC 摇杆输入，启动时自动校准回中中心并保存到 NVS。
- PCA9554/PCA9554A 六路按键轮询与 60 ms 软件消抖，启动时自动检测 `0x20/0x38` 地址。
- 50 Hz 控制帧发送，CRC16-CCITT 和 16 位序号检查。
- ST7735S 0.96 英寸 LCD，横向 `160x80` RGB565 全帧刷新。
- 屏幕显示：
  - 顶栏 `SAFE/ARMED/PAIRING/LOST/ERR` 状态、RSSI 和电池电压
  - `THR` 油门百分比与竖向刻度
  - `STR` 转向中位值与横向刻度
  - `SERVO` 面板中的 `S1/S2` 舵机输出
  - 底栏状态消息与 `HI/EXPO/TRIM` 模式标签
  - 琥珀色安全、绿色已解锁、青色配对/微调、红色失控
- 接收端遥测 500 ms 超时后自动上锁。

### 接收端

- 双路 25 kHz PWM，低边驱动 AO3400A。
- 双路 50 Hz 舵机 PWM，输出安全中位。
- 100 ms 无有效控制帧时立即关闭电机并把舵机回中。
- 油门上升斜率限制和电机启动死区补偿。
- 控制帧 MAC、设备 ID、CRC 和序号验证。
- AES 未启用；当前为 CRC 防误码和 MAC/ID 绑定，不等同于加密遥控。
- 绑定信息保存在 NVS。
- 单颗 WS2812B 显示绑定、链路、上锁和失控状态。
- 当前实装灯珠实测使用 RGB 字节顺序；若替换为数据手册标称 GRB 的灯珠，将 `RC_STATUS_LED_COLOR_ORDER_RGB` 改为 `0`。
- 运行中长按 BOOT 键 2 秒，进入 30 秒重新配对模式；蓝灯闪烁表示正在等待新遥控器绑定。

## 首次编译

在 PowerShell 中执行：

```powershell
. C:\Users\hqz\Desktop\esp32s3\esp-now-remote\firmware\tools\enter-idf.ps1

cd C:\Users\hqz\Desktop\esp32s3\esp-now-remote\firmware\remote
idf.py set-target esp32c3
idf.py build

cd C:\Users\hqz\Desktop\esp32s3\esp-now-remote\firmware\receiver
idf.py set-target esp32c3
idf.py build
```

也可以直接运行：

```powershell
pwsh -File C:\Users\hqz\Desktop\esp32s3\esp-now-remote\firmware\tools\build-all.ps1
```

已验证生成：

```text
remote/build/esp_now_remote.bin
receiver/build/esp_now_receiver.bin
```

## 烧录

先查看串口：

```powershell
idf.py -p COMx flash monitor
```

### 遥控端

- 板载 USB-C 连接 ESP32-C3 USB Serial/JTAG。
- 也可以使用 UART 测试点。

### 接收端

- 使用 4-pin `CN1` 和 3.3 V USB-UART：

```text
CN1.2 TX -> USB-UART RX
CN1.3 RX -> USB-UART TX
CN1.4 3V3（可选，确认不会与电池冲突）
CN1.1 GND -> USB-UART GND
```

- 当前没有硬件 RESET 按键。烧录时按住 BOOT，再重新上电或复位，然后启动 `idf.py flash`。

## LCD

- 控制器：ST7735S
- 分辨率：`80x160`
- 固件横屏：`160x80`
- 数据格式：RGB565，ST7735 大端字节序
- MOSI：GPIO6
- SCLK：GPIO7
- DC：GPIO8
- RESET：GPIO10
- BLK：GPIO5
- 面板没有连接独立 CS，驱动使用无 CS 模式

如果屏幕镜像或旋转方向不对，修改 `components/app_config/include/app_config.h` 中的屏幕偏移，或修改 `rc_display.c` 的 `MADCTL` 值。当前使用示例程序 `USE_HORIZONTAL=3` 对应的 `0xA8` 横屏参数和 `X+1/Y+26` 偏移。

## 操作方式

| 输入 | 功能 |
|---|---|
| 左摇杆纵向 | 积分锁定油门：上拨增加、回中保持、下拨减少 |
| 左摇杆横向 | 差速转向 |
| 右摇杆纵向 | 舵机 1 |
| 右摇杆横向 | 舵机 2 |
| A 短按 | 满足安全条件后 ARM，已解锁时再按上锁 |
| A 长按 | 清空全部微调 |
| B 短按 | KILL，立即上锁 |
| B 长按 | 进入或退出微调模式 |
| C 短按 | 低速率/高速率切换 |
| C 长按 | 指数曲线开关 |
| D 短按 | 微调模式下选择 STR/SERVO1/SERVO2 |
| D 长按 2 秒 | 发送绑定请求 |
| 左摇杆中键短按 | 微调模式下清零当前轴 |
| 右摇杆中键 | 当前版本预留 |

### 摇杆量程校正

遥控端每次启动都会重新测量所有摇杆的机械中位，不能继续使用可能已经失效的旧
NVS 中点。第一级先把实测电压转换为相对新中位的轴值，第二级只做各轴增益校正：

| 显示轴 | 物理输入 | 低端（相对新中位） | 中位 | 高端（相对新中位） |
|---|---|---:|---:|---:|
| `THR` | 左摇杆纵向 | -500 | 0 | 500 |
| `STR` | 左摇杆横向 | -500 | 0 | 500 |
| `S1` | 右摇杆纵向 | -500 | 0 | 500 |
| `S2` | 右摇杆横向 | -500 | 0 | 500 |

固件先将这些点各自校正在 `-1000..1000`，再应用高/低速率。`THR` 不再直接
等于摇杆位置，而是按摇杆偏离中位的幅度积分：

```text
摇杆向上：throttle += 正杆量 × 600 permille/s × dt
摇杆回中：throttle 保持不变
摇杆向下：throttle -= 负杆量绝对值 × 600 permille/s × dt
```

油门初始为 0%，始终限制在 `0–1000`。满杆从 0% 到 100% 约需 1.67 秒，半杆约需
3.33 秒。速度参数是 `RC_THROTTLE_INTEGRAL_PERMILLE_PER_SECOND`。

四个轴每 5 ms 采样一次，并在原始 mV 数据上执行一阶低通：

```text
filtered_mv += (sample_mv - filtered_mv) * 0.18
```

以当前 200 Hz 采样率计算，截止频率约为 `6.3 Hz`。低通之后，每轴以本次启动测得
的机械中位为中心，设置 `±300 mV` 死区；只有滤波后的电压偏离中位超过 `300 mV`
才开始量程映射和显示。该值按实机手感在 `RC_JOY_DEADZONE_MV` 中调整。

串口每 500 ms 输出一次
`axis mv LX=... LY=... RX=... RY=... f LX=... out LX=...`，其中 `mv` 是
ADC 平均电压，`f` 是低通后的电压，`out` 是完成中点与增益校正后的物理杆量。
THR/STR 串扰如果低于 `300 mV`，会直接落入死区；如果仍然超过 `300 mV`，需要用
日志测量横向串扰量与 THR 行程的比例，再配置交叉轴补偿，不能靠猜测提高通用死区。

ARM 必须同时满足：

1. 接收端遥测状态为已绑定链路；
2. 已锁定的油门值不高于 `30/1000`；
3. 遥控器电池不低于 3.3 V；
4. PCA9554 无故障。

上锁、KILL、进入按钮故障或运行中失去接收端链路时，锁定油门会立即清零，避免重新
上锁后恢复旧油门。接收端未连接时，遥控端仍可单独调整油门用于检查，但无法 ARM。

## 首次绑定

1. 接收端上电；只要尚未绑定，就一直开放配对请求。
2. 遥控端首次上电后保持所有摇杆回中，等待约 0.8 秒自动中心校准。
3. 在接收端绑定窗口内，长按遥控端 D 键 2 秒。
4. 接收端把遥控端 MAC 和设备 ID 写入 NVS。
5. 接收端返回遥测，遥控端屏幕显示 `LINKED`。

接收端已经绑定后，长按接收端 BOOT 键 2 秒进入 30 秒重新配对模式，再长按新遥控器 D 键 2 秒。若要清除旧绑定，可运行：

```powershell
idf.py -p COMx erase-flash
idf.py -p COMx flash
```

## 失控逻辑

- 接收端连续 `100 ms` 没有合法控制帧：两路电机为 0，两路舵机回中。
- 遥控端连续 `500 ms` 没有遥测：显示 `NO RX` 并自动上锁。
- 接收端上电、复位或掉电重建时，电机 PWM 首先配置为 0。
- 每次新 ARM 后，油门从 0 按斜率上升，不会直接跳到当前杆量。

## 轴方向和行程

默认假设 ADC 电压升高对应摇杆向上/向右。若实机方向相反，在 `app_config.h` 中修改：

```c
RC_JOY_LX_INVERT
RC_JOY_LY_INVERT
RC_JOY_RX_INVERT
RC_JOY_RY_INVERT
```

默认 ADC 有效范围为 `0-2500 mV`，回中值自动测量。死区为 `45/1000`。

## 安全测试

首次实机运行必须拆掉螺旋桨：

1. 确认未按 A 时两个电机完全不转；
2. 确认 B 键在任何油门位置都能立即停机；
3. 关闭接收端电源，确认电机在 100 ms 内停止；
4. 关闭遥控端，确认接收端进入失控保护；
5. 检查两路舵机方向和行程；
6. 确认锂电池、ME6217、PTC/线材和舵机连接器温升正常；
7. 完成地面拉距后才安装螺旋桨。

当前发射端原理图仍把右摇杆 X 轴直接接在 GPIO2 Strapping 脚。若出现随机无法启动或下载模式异常，需要先处理该硬件风险。
