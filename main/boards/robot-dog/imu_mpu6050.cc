#include "imu_mpu6050.h"

#include <esp_log.h>

#define TAG "Mpu6050"

namespace {

constexpr uint8_t kRegSmplrtDiv = 0x19;
constexpr uint8_t kRegConfig = 0x1A;
constexpr uint8_t kRegGyroConfig = 0x1B;
constexpr uint8_t kRegAccelConfig = 0x1C;
constexpr uint8_t kRegAccelXoutH = 0x3B;
constexpr uint8_t kRegPwrMgmt1 = 0x6B;
constexpr uint8_t kRegWhoAmI = 0x75;

constexpr float kAccelLsbPerG = 8192.0f;   // ±4g
constexpr float kGyroLsbPerDps = 65.5f;    // ±500°/s
constexpr int kTimeoutMs = 20;

int16_t BigEndian(const uint8_t* p) { return static_cast<int16_t>((p[0] << 8) | p[1]); }

}  // namespace

bool Mpu6050::Init(i2c_master_bus_handle_t bus, uint8_t address) {
    if (i2c_master_probe(bus, address, 50) != ESP_OK) {
        ESP_LOGW(TAG, "No IMU at 0x%02X, body events disabled", address);
        return false;
    }
    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = address;
    config.scl_speed_hz = 400 * 1000;
    if (i2c_master_bus_add_device(bus, &config, &device_) != ESP_OK) {
        return false;
    }

    uint8_t who = 0;
    ReadRegs(kRegWhoAmI, &who, 1);
    ESP_LOGI(TAG, "IMU found at 0x%02X, WHO_AM_I=0x%02X", address, who);

    return WriteReg(kRegPwrMgmt1, 0x01) &&      // 唤醒，时钟用陀螺 X 轴 PLL
           WriteReg(kRegSmplrtDiv, 19) &&       // 1kHz / (1 + 19) = 50Hz
           WriteReg(kRegConfig, 0x03) &&        // 低通 44Hz，滤掉舵机的高频振动
           WriteReg(kRegGyroConfig, 0x08) &&    // ±500°/s
           WriteReg(kRegAccelConfig, 0x08);     // ±4g
}

bool Mpu6050::Read(Vec3& accel_g, Vec3& gyro_dps) {
    uint8_t raw[14];
    if (device_ == nullptr || !ReadRegs(kRegAccelXoutH, raw, sizeof(raw))) {
        return false;
    }
    accel_g = {BigEndian(raw + 0) / kAccelLsbPerG, BigEndian(raw + 2) / kAccelLsbPerG,
               BigEndian(raw + 4) / kAccelLsbPerG};
    // raw[6..7] 是温度，不用
    gyro_dps = {BigEndian(raw + 8) / kGyroLsbPerDps, BigEndian(raw + 10) / kGyroLsbPerDps,
                BigEndian(raw + 12) / kGyroLsbPerDps};
    return true;
}

bool Mpu6050::WriteReg(uint8_t reg, uint8_t value) {
    uint8_t buffer[2] = {reg, value};
    return i2c_master_transmit(device_, buffer, sizeof(buffer), kTimeoutMs) == ESP_OK;
}

bool Mpu6050::ReadRegs(uint8_t reg, uint8_t* buffer, size_t length) {
    return i2c_master_transmit_receive(device_, &reg, 1, buffer, length, kTimeoutMs) == ESP_OK;
}
