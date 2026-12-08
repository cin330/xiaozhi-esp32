#ifndef SERVO_DRIVER_H
#define SERVO_DRIVER_H

#include <driver/gpio.h>

#include <array>
#include <mutex>

#include "config.h"

struct ServoSpec {
    gpio_num_t gpio;
    int min_deg;  // 逻辑角下限
    int max_deg;  // 逻辑角上限
    int dir;      // 1 或 -1，抵消左右镜像安装
};

// 4 路腿部舵机的 LEDC PWM 输出。对外只用逻辑角（见 config.h），内部换算成物理角和脉宽：
// 物理角 = 90° + dir × (逻辑角 + 校准偏移)，再按 0~180° 对应 500~2500µs。
class ServoDriver {
public:
    static constexpr int kCount = SERVO_COUNT;
    static constexpr int kTrimLimit = 30;

    ServoDriver();

    // 配置 LEDC、读 NVS 里的校准偏移，立刻输出全 0（站立）姿态
    void Init();

    // index 0~3；角度按限位截断后输出，返回截断后的值
    float Write(int index, float logical_deg);
    float Get(int index) const;
    float Clamp(int index, float logical_deg) const;
    const ServoSpec& Spec(int index) const { return specs_[index]; }

    int Trim(int index) const;
    // 保存到 NVS（命名空间 robot_trims，键 s1~s4），并按新偏移重新输出当前角度
    int SetTrim(int index, int trim);

private:
    void Output(int index);

    std::array<ServoSpec, kCount> specs_;
    std::array<float, kCount> current_{};
    std::array<int, kCount> trims_{};
    mutable std::mutex mutex_;
    bool initialized_ = false;
};

#endif  // SERVO_DRIVER_H
