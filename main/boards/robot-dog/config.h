#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

#include <driver/gpio.h>

// 音频、OLED、按键和 bread-compact-wifi 完全相同（方案第三节）

#define AUDIO_INPUT_SAMPLE_RATE  16000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000

#define AUDIO_I2S_MIC_GPIO_WS   GPIO_NUM_4
#define AUDIO_I2S_MIC_GPIO_SCK  GPIO_NUM_5
#define AUDIO_I2S_MIC_GPIO_DIN  GPIO_NUM_6
#define AUDIO_I2S_SPK_GPIO_DOUT GPIO_NUM_7
#define AUDIO_I2S_SPK_GPIO_BCLK GPIO_NUM_15
#define AUDIO_I2S_SPK_GPIO_LRCK GPIO_NUM_16

#define BUILTIN_LED_GPIO        GPIO_NUM_48
#define BOOT_BUTTON_GPIO        GPIO_NUM_0
#define TOUCH_BUTTON_GPIO       GPIO_NUM_47
#define VOLUME_UP_BUTTON_GPIO   GPIO_NUM_40
#define VOLUME_DOWN_BUTTON_GPIO GPIO_NUM_39

#define DISPLAY_SDA_PIN GPIO_NUM_41
#define DISPLAY_SCL_PIN GPIO_NUM_42
#define DISPLAY_WIDTH   128

#if CONFIG_OLED_SSD1306_128X64
#define DISPLAY_HEIGHT  64
#elif CONFIG_OLED_SH1106_128X64
#define DISPLAY_HEIGHT  64
#define SH1106
#else
#error "robot-dog 需要 128x64 的 OLED，请在 config.json 的变体里选 SH1106 或 SSD1306 128x64"
#endif

#define DISPLAY_MIRROR_X true
#define DISPLAY_MIRROR_Y true

// 舵机（方案第三节）：只有 4 条腿，头部固定在机身上。下标 0~3 对应舵机 1~4。
// 逻辑角 0 是站立，正方向和 3d/ 模型的关节约定一致：腿（HIP_*）正值脚往后。
// 限位取 3d/params.py 里检查过不干涉的范围 LEG_SWING_DEG。
// 方向（dir）是根据左右两侧舵机镜像安装推出来的初始值，装好后用 self.robot.move_servo 逐个验证，转反了就改这里的正负号。
#define SERVO_COUNT 4
#define SERVO_TABLE                                                       \
    {                                                                     \
        {GPIO_NUM_8, -35, 35, 1},   /* 舵机 1 左前腿，分电板 J2 */      \
        {GPIO_NUM_9, -35, 35, -1},  /* 舵机 2 右前腿，J3 */             \
        {GPIO_NUM_10, -35, 35, 1},  /* 舵机 3 左后腿，J4 */             \
        {GPIO_NUM_11, -35, 35, -1}, /* 舵机 4 右后腿，J5 */             \
    }

// 头顶触摸：TTP223 模块，默认点动、触摸时输出高电平（方案第三节）
#define HEAD_TOUCH_GPIO GPIO_NUM_1
#define HEAD_PAT_MS     800   // 按住超过这么久算“摸头”，短按算“拍一下”

// 机身 IMU：MPU6050（GY-521 模块），和 OLED 共用 I2C 总线（GPIO41/42），地址 0x68（AD0 接地）。
// 没接或读不到时只是没有姿态事件，不影响其它功能。
#define IMU_I2C_ADDR 0x68
#define IMU_SAMPLE_MS 20

// 姿态事件的阈值，装好实物后按日志调
#define IMU_MOTION_G        0.12f  // 合加速度偏离 1g 超过这么多算在动
#define IMU_MOTION_DPS      40.0f  // 角速度超过这么多算在动
#define IMU_LIFT_ACTIVE_MS  400    // 自己没在做动作时，连续动这么久算“被拿起”
#define IMU_PUTDOWN_MS      1500   // 被拿起后静止这么久、且基本立正，算“被放下”
#define IMU_FALL_TILT_DEG   60.0f  // 倾斜超过这个角度持续一会儿算“摔倒”
#define IMU_FALL_HOLD_MS    700
#define IMU_UPRIGHT_DEG     30.0f  // 倾斜小于这个角度算立正
#define IMU_SHAKE_DPS       250.0f // 角速度超过这个值持续一会儿算“被摇晃”
#define IMU_SHAKE_MS        300

#endif // _BOARD_CONFIG_H_
