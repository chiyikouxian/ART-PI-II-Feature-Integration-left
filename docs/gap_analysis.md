# 当前方案 vs 最终方案 差异分析

> 记录当前临时实现与最终理想方案的偏差，以便后续重构时有据可循。

---

## 差异总览

| 模块 | 当前方案 (Phase 0/1) | 最终方案 (Phase 4) | 影响的文件 |
|------|---------------------|-------------------|-----------|
| ROCK通信 | 当前阶段暂不走UART4数据链路 | BLE无线 | main.c, ble_app.c |
| 翻译文本接收 | 左手BLE直接接收 | 左手BLE直接接收 | 左手ble_app.c |
| 翻译文本播报 | 无(右手无VTX316) | 左手VTX316喇叭 | 左手固件 |
| 翻译文本上报 | 左手 TCP | 左手 TCP | 左手tcp_client.c |
| 右手OLED | 单一功能: 语音转文字 | 单一功能: 仅语音转文字 | uart_oled_thread.c |
| 左手OLED | 无显示职责 | 无显示职责 | - |
| TCP数据 | 右手传感器+电池，左手后续补齐 | 双手真实数据+电池 | 双端tcp_client.c |
| 上电自启动 | WiFi→TCP→语音助手 | WiFi→TCP→BLE→语音助手 | main.c |

---

## 详细差异说明

### 1. ROCK通信方式

**当前**: 当前阶段不再保留右手 UART4 数据发送与文本提取链路；ROCK有线通路相关临时代码已被回退/忽略。

**最终**: 双手通过BLE各自向ROCK发送IMU数据，ROCK通过BLE返回翻译文本到左手。

**重构点**:
- 右手: 保持 BLE 发送角色，不承担接收翻译文本
- 左手: 新增BLE接收翻译文本功能
- ROCK: 最终以BLE为主通路

### 2. 翻译文本提取机制

**当前**: 不再通过UART4 + MSH + `command not found` 路径提取文本。

**最终**: 左手通过BLE GATT RX特征直接接收翻译文本。

**重构点**:
- `uart_oled_thread.c` 中与 `detect_external_command()`、`rt_kprintf` 重写相关逻辑已删除/需删除
- 左手 `ble_app.c` 需增加GATT RX处理回调

### 3. 右手OLED用途

**当前**: 恢复为单区显示，仅显示语音转文字。

**最终**: 右手OLED专用于显示语音转文字结果。

**重构点**:
- `uart_oled_thread.c` 保持单区显示模型
- 不再承担控制台镜像或翻译文本显示职责

### 4. TCP上报内容

**当前**: 右手上报传感器数据 + 电池状态；左手后续上报真实传感器数据与翻译文本。

**最终**: 双手各自上报真实传感器数据与电池状态。翻译文本由左手上报。

**重构点**:
- 右手 `tcp_client.c`: 增加 `battery` 字段
- 左手 `tcp_client.c`: 需增加翻译文本上报(data来自BLE)
- PC端: 合并双设备数据帧

---

## 需要保留的临时代码标记

以下代码在前一阶段曾存在，但按当前修正要求已经删除或应删除：

| 文件 | 代码位置 | 用途 | 当前处置 |
|------|---------|------|---------|
| uart_oled_thread.c | `detect_external_command()` | 提取UART4外部文本 | 删除 |
| uart_oled_thread.c | `rt_kprintf`重写第3步 | ext_cmd TCP上报 | 删除 |
| uart_oled_thread.c | 双区显示逻辑 (upper/lower) | 控制台+语音双显 | 恢复单区 |
| tcp_client.c | `build_hand_json("left", RT_FALSE)` | 左手占位0数据 | Phase 2 后由左手自行上报 |
| main.c | autostart中`voice_assistant_init` | 演示用自启动 | 可保留 |
