#ifndef SPARK_LINK_H
#define SPARK_LINK_H

#include <mqtt.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "spark_proto.h"

// 和星火一号的 MQTT 链路（方案第六节）。星火是可选的：broker 没配、连不上或星火不在线时只是标成离线，不阻塞任何东西。
// broker 地址和账号由电脑端 OTA 接口下发，存在 NVS 的 websocket 命名空间里（spark_broker / spark_user / spark_pass）。
class SparkLink {
public:
    // 在 MQTT 任务里调用，不要在回调里做耗时操作。ir_code 只有 ir_recv 事件才有
    using EventCallback = std::function<void(const std::string& event, const std::string& ir_code)>;

    void Start();
    void OnEvent(EventCallback callback) { event_callback_ = std::move(callback); }

    // 最近 SPARK_OFFLINE_MS 内收到过星火的消息，且星火没报 offline
    bool IsOnline() const;
    // 有缓存的传感器数据时返回 true，age_ms 是数据收到至今的毫秒数
    bool GetSensor(spark_sensor_t& out, uint32_t& age_ms) const;

    bool SendIr(const spark_ir_t& ir);

private:
    static void TaskEntry(void* arg);
    void Run();
    void HandleMessage(const std::string& topic, const std::string& payload);

    EventCallback event_callback_;
    std::unique_ptr<Mqtt> mqtt_;
    std::atomic<bool> mqtt_ready_{false};

    mutable std::mutex mutex_;
    spark_sensor_t sensor_ = {};
    bool has_sensor_ = false;
    int64_t sensor_time_us_ = 0;
    std::atomic<int64_t> last_rx_us_{0};
};

#endif  // SPARK_LINK_H
