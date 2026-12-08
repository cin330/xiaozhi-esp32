#ifndef IMU_MPU6050_H
#define IMU_MPU6050_H

#include <driver/i2c_master.h>

struct Vec3 {
    float x, y, z;
};

// MPU6050（也兼容 MPU6500 一类寄存器相同的克隆片）。
// 不用小智的 I2cDevice：它读写出错会 ESP_ERROR_CHECK 重启，而 IMU 是可选件，没接也要能跑。
class Mpu6050 {
public:
    // 探测并配置：±4g、±500°/s、低通 44Hz。没找到返回 false
    bool Init(i2c_master_bus_handle_t bus, uint8_t address);
    bool Read(Vec3& accel_g, Vec3& gyro_dps);

private:
    bool WriteReg(uint8_t reg, uint8_t value);
    bool ReadRegs(uint8_t reg, uint8_t* buffer, size_t length);

    i2c_master_dev_handle_t device_ = nullptr;
};

#endif  // IMU_MPU6050_H
