#ifndef BODY_SENSE_H
#define BODY_SENSE_H

#include <driver/i2c_master.h>

#include <functional>
#include <mutex>
#include <string>

#include "imu_mpu6050.h"
#include "motion_engine.h"
#include "robot_events.h"

// 机身 IMU 的姿态判断：被拿起、被放下、被摇晃、摔倒、立正。
// 自己在做动作时不判断“被拿起”，免得把自己走路当成被人拿起来。
class BodySense {
public:
    enum class Posture { kOnGround, kHeld, kFallen };

    struct State {
        bool available = false;  // IMU 没接时为 false
        Posture posture = Posture::kOnGround;
        float tilt_deg = 0;      // 相对校准时“立正”方向的倾斜角
        float motion_g = 0;      // 合加速度偏离 1g 的量
        float gyro_dps = 0;      // 角速度大小
    };

    using EventCallback = std::function<void(RobotEvent)>;

    explicit BodySense(MotionEngine& motion) : motion_(motion) {}

    // 在 IMU 任务里调用回调，回调里不要做耗时操作
    void OnEvent(EventCallback callback) { callback_ = std::move(callback); }
    // 没找到 IMU 返回 false，此后 GetState().available 一直是 false
    bool Start(i2c_master_bus_handle_t bus);
    State GetState() const;

    // 把当前的重力方向存成“立正”（NVS 命名空间 robot_imu）。要先把机器狗放平站好、别动
    bool Calibrate(std::string& message);

private:
    static void TaskEntry(void* arg);
    void Run();
    void Step(const Vec3& accel, const Vec3& gyro);
    void Emit(RobotEvent event);

    Mpu6050 imu_;
    MotionEngine& motion_;
    EventCallback callback_;

    mutable std::mutex mutex_;
    State state_;
    Vec3 gravity_ = {0, 0, 1};
    Vec3 reference_ = {0, 0, 1};
    int still_ms_ = 0;

    // 以下只在 IMU 任务里访问
    int active_ms_ = 0;
    int tilt_ms_ = 0;
    int upright_ms_ = 0;
    int shake_ms_ = 0;
    int64_t last_shake_us_ = 0;
};

#endif  // BODY_SENSE_H
