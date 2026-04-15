# 系统架构

## 最终架构全景图

```
                        ┌─────────────────────────┐
                        │      PC端 (Flask)        │
                        │  TCP Server :8266        │
                        │  Web UI     :5000        │
                        │  Three.js 3D骨骼可视化    │
                        └─────┬──────────┬─────────┘
                              │TCP       │TCP
                    ┌─────────┘          └──────────┐
                    │                               │
          ┌─────────▼──────────┐          ┌─────────▼──────────┐
          │   左手 ART-Pi2     │          │   右手 ART-Pi2     │
          │                    │          │                    │
          │ ● 11路IMU采集      │          │ ● 11路IMU采集      │
          │ ● WiFi TCP上报     │          │ ● WiFi TCP上报     │
          │ ● BLE → ROCK      │          │ ● BLE → ROCK      │
          │ ● BLE ← ROCK文本  │          │ ● INMP441麦克风    │
          │ ● VTX316喇叭播报  │          │ ● 语音转文字(STT)  │
          │ ● 翻译文本TCP上报  │          │ ● OLED显示STT结果  │
          └────────┬───────────┘          └────────┬───────────┘
                   │BLE                            │BLE
                   └────────────┬──────────────────┘
                                │
                      ┌─────────▼──────────┐
                      │   ROCK (RK3588)    │
                      │                    │
                      │ ● BLE接收IMU数据    │
                      │ ● AI手语推理       │
                      │ ● BLE返回翻译文本   │
                      └────────────────────┘
```

## 当前临时架构（右手单手演示）

```
          ┌──────────────────────────────┐
          │        PC端 (Flask)          │
          │  TCP Server :8266            │
          │  接收传感器数据               │
          └──────────┬───────────────────┘
                     │TCP
                     │
          ┌──────────▼───────────┐
          │   右手 ART-Pi2       │
          │                      │
          │ ● 11路IMU采集        │
          │ ● WiFi TCP上报       │
          │ ● OLED单区显示       │
          │   语音转文字结果      │
          └──────────┬───────────┘
                     │有线UART
                     │
          ┌──────────▼───────────┐
          │   ROCK (RK3588)      │
          │                      │
          │ ● 发送data_start命令 │
          │ ● 接收IMU数据(有线)  │
          │ ● AI推理 → 返回文本  │
          │   (如"eat")          │
          └──────────────────────┘

当前阶段：右手单手演示，以 WiFi TCP 上报传感器数据与语音转文字显示为主；ROCK 有线链路当前不作为主实现路径。
```

## 通信协议汇总

| 链路 | 协议 | 方向 | 数据 | 状态 |
|------|------|------|------|------|
| 右手 → PC | WiFi TCP JSON | 单向 | 传感器数据 + 电池状态 | ✅ 已实现 |
| ROCK → 右手 | 有线 UART4 | 单向 | 翻译文本 | ⏸️ 当前阶段忽略该链路 |
| 右手 → ROCK | 有线 UART4 | 单向 | IMU数据 | ⏸️ 当前阶段忽略该链路 |
| 左手 → PC | WiFi TCP JSON | 单向 | 传感器数据 10Hz | 🔲 左手FPC未焊 |
| 左手 ↔ ROCK | BLE | 双向 | IMU数据 / 翻译文本 | 🔲 ROCK蓝牙未就绪 |
| 右手 → ROCK | BLE | 单向 | IMU数据 | 🔲 ROCK蓝牙未就绪 |
| 左手 → PC | WiFi TCP JSON | 单向 | 翻译文本 | 🔲 最终方案 |

## 关键模块文件

### 右手端 (art_pi2_right)
| 模块 | 文件 | 说明 |
|------|------|------|
| 主程序 | applications/main.c | 线程创建 + 自启动 |
| TCP客户端 | applications/tcp_client.c | 传感器JSON + 自定义数据发送 |
| OLED显示 | UART/uart_oled_thread.c | 语音转文字显示 |
| IMU采集 | mpu6050/mpu6050_thread.c | 11通道10Hz轮询 |
| 语音助手 | applications/voice_assistant.c | I2S + VAD + 云端STT |
| 电池监测 | applications/adc_battery.c | ADC + 滑动平均 |
| BLE | applications/ble_app.c | NimBLE广播(备用) |

### 左手端 (art_pi2_left)
| 模块 | 文件 | 说明 |
|------|------|------|
| 主程序 | applications/main.c | 线程创建 |
| TCP客户端 | applications/tcp_client.c | 传感器JSON发送 |
| VTX316 | vtx316/vtx316.c | 语音合成 |
| BLE | applications/ble_app.c | NimBLE广播 |

### PC端 (leading_end)
| 模块 | 文件 | 说明 |
|------|------|------|
| TCP服务器 | app/services/tcp_server.py | 多设备管理 |
| API路由 | app/views/api.py | REST接口 |
| 3D可视化 | static/js/three-controller.js | Madgwick + Three.js |
