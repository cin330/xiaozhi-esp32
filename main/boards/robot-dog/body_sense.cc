#include "body_sense.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <cmath>

#include "config.h"
#include "settings.h"

#define TAG "BodySense"

namespace {

// NVS 键名一旦用了就别改
constexpr char kNamespace[] = "robot_imu";
constexpr float kGravityAlpha = 0.1f;   // 重力方向的低通系数
constexpr int kShakeCooldownUs = 3 * 1000 * 1000;
constexpr int kRecoverMs = 1000;

float Length(const Vec3& v) { return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z); }

Vec3 Normalize(const Vec3& v) {
    float n = Length(v);
    return n > 1e-6f ? Vec3{v.x / n, v.y / n, v.z / n} : Vec3{0, 0, 1};
}

float AngleDeg(const Vec3& a, const Vec3& b) {
    float dot = std::clamp(a.x * b.x + a.y * b.y + a.z * b.z, -1.0f, 1.0f);
    return acosf(dot) * 180.0f / static_cast<float>(M_PI);
}

}  // namespace

bool BodySense::Start(i2c_master_bus_handle_t bus) {
    if (!imu_.Init(bus, IMU_I2C_ADDR)) {
        return false;
    }
    Settings settings(kNamespace, false);
    if (settings.GetInt("set", 0) == 1) {
        reference_ = Normalize({settings.GetInt("gx", 0) / 1000.0f, settings.GetInt("gy", 0) / 1000.0f,
                                settings.GetInt("gz", 1000) / 1000.0f});
    }
    gravity_ = reference_;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_.available = true;
    }
    xTaskCreate(TaskEntry, "body_sense", 4096, this, 3, nullptr);
    return true;
}

BodySense::State BodySense::GetState() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

bool BodySense::Calibrate(std::string& message) {
    Vec3 reference;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!state_.available) {
            message = "没有检测到 IMU";
            return false;
        }
        if (still_ms_ < 500) {
            message = "请先把机器狗放平站好，别动，再校准";
            return false;
        }
        reference = Normalize(gravity_);
        reference_ = reference;
        state_.posture = Posture::kOnGround;
    }
    Settings settings(kNamespace, true);
    settings.SetInt("gx", static_cast<int>(reference.x * 1000));
    settings.SetInt("gy", static_cast<int>(reference.y * 1000));
    settings.SetInt("gz", static_cast<int>(reference.z * 1000));
    settings.SetInt("set", 1);
    message = "已把当前姿态存为立正";
    return true;
}

void BodySense::TaskEntry(void* arg) { static_cast<BodySense*>(arg)->Run(); }

void BodySense::Run() {
    TickType_t last_wake = xTaskGetTickCount();
    int failures = 0;
    while (true) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(IMU_SAMPLE_MS));
        Vec3 accel, gyro;
        if (!imu_.Read(accel, gyro)) {
            if (++failures == 50) {
                ESP_LOGW(TAG, "IMU read keeps failing, check wiring");
            }
            continue;
        }
        failures = 0;
        Step(accel, gyro);
    }
}

void BodySense::Step(const Vec3& accel, const Vec3& gyro) {
    constexpr int dt = IMU_SAMPLE_MS;
    float motion_g = fabsf(Length(accel) - 1.0f);
    float gyro_dps = Length(gyro);
    bool active = motion_g > IMU_MOTION_G || gyro_dps > IMU_MOTION_DPS;
    // 自己在做动作时的晃动不算被拿起
    bool own_motion = motion_.IsBusy();

    std::lock_guard<std::mutex> lock(mutex_);
    gravity_ = {gravity_.x + (accel.x - gravity_.x) * kGravityAlpha,
                gravity_.y + (accel.y - gravity_.y) * kGravityAlpha,
                gravity_.z + (accel.z - gravity_.z) * kGravityAlpha};
    float tilt = AngleDeg(Normalize(gravity_), reference_);

    active_ms_ = (active && !own_motion) ? active_ms_ + dt : 0;
    still_ms_ = active ? 0 : still_ms_ + dt;
    tilt_ms_ = tilt > IMU_FALL_TILT_DEG ? tilt_ms_ + dt : 0;
    upright_ms_ = tilt < IMU_UPRIGHT_DEG ? upright_ms_ + dt : 0;
    shake_ms_ = gyro_dps > IMU_SHAKE_DPS ? shake_ms_ + dt : std::max(0, shake_ms_ - dt);

    int64_t now = esp_timer_get_time();
    if (shake_ms_ >= IMU_SHAKE_MS && now - last_shake_us_ > kShakeCooldownUs) {
        last_shake_us_ = now;
        shake_ms_ = 0;
        Emit(RobotEvent::kShaken);
    }

    switch (state_.posture) {
        case Posture::kOnGround:
            if (tilt_ms_ >= IMU_FALL_HOLD_MS) {
                state_.posture = Posture::kFallen;
                Emit(RobotEvent::kFallen);
            } else if (active_ms_ >= IMU_LIFT_ACTIVE_MS) {
                state_.posture = Posture::kHeld;
                Emit(RobotEvent::kPickedUp);
            }
            break;
        case Posture::kHeld:
            // 拿在手里倾斜不算摔倒；静止下来才看是被放正了还是被放倒了
            if (still_ms_ >= IMU_PUTDOWN_MS) {
                if (tilt < IMU_UPRIGHT_DEG) {
                    state_.posture = Posture::kOnGround;
                    Emit(RobotEvent::kPutDown);
                } else if (tilt > IMU_FALL_TILT_DEG) {
                    state_.posture = Posture::kFallen;
                    Emit(RobotEvent::kFallen);
                }
            }
            break;
        case Posture::kFallen:
            if (upright_ms_ >= kRecoverMs) {
                state_.posture = Posture::kOnGround;
                active_ms_ = 0;
                Emit(RobotEvent::kRecovered);
            }
            break;
    }
    state_.tilt_deg = tilt;
    state_.motion_g = motion_g;
    state_.gyro_dps = gyro_dps;
}

// 调用方持有 mutex_
void BodySense::Emit(RobotEvent event) {
    ESP_LOGI(TAG, "%s (tilt %.0f°)", RobotEventName(event), state_.tilt_deg);
    if (callback_) {
        callback_(event);
    }
}
