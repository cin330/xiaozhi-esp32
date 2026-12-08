#include "servo_driver.h"

#include <driver/ledc.h>
#include <esp_log.h>

#include <algorithm>
#include <iterator>
#include <string>

#include "settings.h"

#define TAG "ServoDriver"

namespace {

constexpr ledc_mode_t kMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t kTimer = LEDC_TIMER_0;
constexpr ledc_timer_bit_t kResolution = LEDC_TIMER_14_BIT;
constexpr uint32_t kFrequency = 50;
constexpr uint32_t kPeriodUs = 1000000 / kFrequency;
constexpr uint32_t kMinPulseUs = 500;
constexpr uint32_t kMaxPulseUs = 2500;

// NVS 键名一旦用了就别改，改了要写迁移
constexpr char kTrimNamespace[] = "robot_trims";

const ServoSpec kServoTable[SERVO_COUNT] = SERVO_TABLE;

std::string TrimKey(int index) { return "s" + std::to_string(index + 1); }

}  // namespace

ServoDriver::ServoDriver() {
    std::copy(std::begin(kServoTable), std::end(kServoTable), specs_.begin());
}

void ServoDriver::Init() {
    ledc_timer_config_t timer = {};
    timer.speed_mode = kMode;
    timer.duty_resolution = kResolution;
    timer.timer_num = kTimer;
    timer.freq_hz = kFrequency;
    timer.clk_cfg = LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    Settings settings(kTrimNamespace, false);
    for (int i = 0; i < kCount; i++) {
        trims_[i] = std::clamp<int>(settings.GetInt(TrimKey(i), 0), -kTrimLimit, kTrimLimit);
        current_[i] = 0;

        ledc_channel_config_t channel = {};
        channel.gpio_num = specs_[i].gpio;
        channel.speed_mode = kMode;
        channel.channel = static_cast<ledc_channel_t>(LEDC_CHANNEL_0 + i);
        channel.timer_sel = kTimer;
        channel.duty = 0;
        channel.hpoint = 0;
        ESP_ERROR_CHECK(ledc_channel_config(&channel));
    }

    std::lock_guard<std::mutex> lock(mutex_);
    initialized_ = true;
    for (int i = 0; i < kCount; i++) {
        Output(i);
    }
    ESP_LOGI(TAG, "Servos initialized, trims: %d %d %d %d", trims_[0], trims_[1], trims_[2], trims_[3]);
}

float ServoDriver::Clamp(int index, float logical_deg) const {
    return std::clamp(logical_deg, static_cast<float>(specs_[index].min_deg),
                      static_cast<float>(specs_[index].max_deg));
}

float ServoDriver::Write(int index, float logical_deg) {
    if (index < 0 || index >= kCount) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    current_[index] = Clamp(index, logical_deg);
    Output(index);
    return current_[index];
}

float ServoDriver::Get(int index) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return current_[index];
}

int ServoDriver::Trim(int index) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return trims_[index];
}

int ServoDriver::SetTrim(int index, int trim) {
    trim = std::clamp(trim, -kTrimLimit, kTrimLimit);
    {
        Settings settings(kTrimNamespace, true);
        settings.SetInt(TrimKey(index), trim);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    trims_[index] = trim;
    Output(index);
    return trim;
}

// 调用方持有 mutex_
void ServoDriver::Output(int index) {
    if (!initialized_) {
        return;
    }
    const auto& spec = specs_[index];
    float physical = 90.0f + spec.dir * (current_[index] + trims_[index]);
    physical = std::clamp(physical, 0.0f, 180.0f);
    uint32_t pulse_us = kMinPulseUs + static_cast<uint32_t>(physical / 180.0f * (kMaxPulseUs - kMinPulseUs));
    uint32_t duty = pulse_us * ((1u << kResolution) - 1) / kPeriodUs;
    auto channel = static_cast<ledc_channel_t>(LEDC_CHANNEL_0 + index);
    ledc_set_duty(kMode, channel, duty);
    ledc_update_duty(kMode, channel);
}
