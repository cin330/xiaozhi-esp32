# robot-dog：四足桌面机器狗

基于 `bread-compact-wifi`（面包板 OLED 版）：音频、OLED、按键的引脚完全相同，另外加了 4 路腿部舵机、头顶触摸、机身 IMU，并经 MQTT 连星火一号。头部固定在机身上，没有舵机。
设计和接线以上层仓库的《AI 桌面机器人 · 最终方案》为准，模块划分见《系统设计框架》第三节。

## 硬件

| 外设 | ESP32-S3 引脚 |
| --- | --- |
| INMP441 麦克风 | WS 4，SCK 5，SD 6 |
| MAX98357A 功放 | DIN 7，BCLK 15，LRC 16 |
| OLED 128×64（SH1106 或 SSD1306） | SDA 41，SCL 42 |
| 舵机 1～4（左前、右前、左后、右后腿） | 8、9、10、11 |
| 头顶触摸 TTP223 | OUT 1 |
| 机身 IMU MPU6050（地址 0x68） | 和 OLED 共用 SDA 41、SCL 42 |

## 编译和烧录

```bash
. ~/esp/esp-idf/export.sh
python scripts/build.py robot-dog --name robot-dog-sh1106 --language zh-CN   # SSD1306 屏用 robot-dog-ssd1306
# 唤醒词换成“你好十二”：build.py 每次都会重置唤醒词，所以每次都要再跑这两步
python main/boards/robot-dog/use_custom_wake_word.py
idf.py build
# 先关掉机身总开关，再插 USB
idf.py -p /dev/ttyACM0 flash monitor
```

不加 `--language zh-CN` 会编成英文界面和英文唤醒词。

## 文件

| 文件 | 内容 |
| --- | --- |
| `config.h` | 引脚、舵机表（GPIO、限位、方向）、触摸和 IMU 的阈值 |
| `robot_dog_board.cc` | 板型类，初始化顺序：舵机 → 屏幕 → 按键（含头顶触摸）→ 动作引擎 → 反射层 → 机身 IMU → 星火链路 → MCP 工具 |
| `servo_driver.*` | LEDC 4 路 PWM，逻辑角 ↔ 脉宽，校准偏移存 NVS（`robot_trims`/`s1`～`s4`） |
| `motion_engine.*` | 一个动作队列，20ms 插值，支持相对动作（在当前姿势上叠加），`StopAndStand` 急停 |
| `actions.*` | 预设动作和步态的关键帧；动作表里的中文说明拼成 `play_action` 的工具说明 |
| `eye_display.*` | 在 OLED 上画眼睛，按情绪和设备状态切换眼型 |
| `spark_link.*` | 星火的 MQTT 收发（broker 地址由电脑端 OTA 下发，存在 NVS 的 websocket 命名空间）、在线判断、传感器缓存 |
| `spark_proto.h` | 上层仓库 `shared/spark_proto.h` 的拷贝 |
| `robot_tools.cc` | `self.robot.*` MCP 工具 |
| `robot_events.h` | 身体事件名，和电脑端 `agent/events.py` 一致 |
| `imu_mpu6050.*` | IMU 驱动，没接或读失败只记日志 |
| `body_sense.*` | 姿态判断：被拿起、放下、摇晃、摔倒、重新站好 |
| `reflexes.*` | 反射层：身体事件先本地反应，再告诉电脑 |

## 装机和校准

1. 舵机先通电回到逻辑角 0（物理 90°）再装舵盘和腿。
2. 按 BOOT 键进入对话，在电脑上用 `robot-server/tools/mcp_call.py` 调 `self.robot.move_servo` 逐个转一下。
   正方向应该是腿脚往后。转反了就改 `config.h` 里 `SERVO_TABLE` 那一路的方向（1 / -1）。
3. 用 `self.robot.set_trim` 把站立姿态调准，`self.robot.get_trims` 查看。
4. 动作和步态的角度、时长都是起点，在 `actions.cc` 里按实物调。
5. 装好 IMU 后放平站好、别动，调用 `self.robot.calibrate_imu`。拿起、放下、摇晃、放倒各试几次，看串口日志里 `BodySense` 打出的事件，误报或漏报就调 `config.h` 里的 `IMU_*` 阈值。
6. 头顶触摸：日志里 `Reflexes` 会打出 `head_tap`、`head_pat`。TTP223 上电那一刻会自动校准，上电时手别碰。
