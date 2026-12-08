#include "spark_link.h"

#include <cJSON.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cmath>

#include "board.h"
#include "settings.h"
#include "system_info.h"

#define TAG "SparkLink"

namespace {

constexpr int kPollMs = 500;
constexpr int kKeepAliveS = 30;

// 等 broker 配置和网络时的查询间隔。第一次开机 NVS 里还没有配置，要等 OTA 检查下发
constexpr int kWaitConfigMs = 5000;

bool NetworkUp() {
    esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip;
    return netif != nullptr && esp_netif_get_ip_info(netif, &ip) == ESP_OK && ip.ip.addr != 0;
}

// "mqtt://192.168.1.20:1883"、"192.168.1.20:1883"、"192.168.1.20" 都行，端口默认 1883
bool ParseBroker(std::string url, std::string& host, int& port) {
    auto scheme = url.find("://");
    if (scheme != std::string::npos) {
        url = url.substr(scheme + 3);
    }
    port = 1883;
    auto colon = url.rfind(':');
    if (colon != std::string::npos) {
        port = atoi(url.c_str() + colon + 1);
        url = url.substr(0, colon);
    }
    host = url;
    return !host.empty() && port > 0 && port < 65536;
}

int16_t ToX10(const cJSON* item) {
    return cJSON_IsNumber(item) ? static_cast<int16_t>(lround(item->valuedouble * 10)) : 0;
}

uint16_t ToU16(const cJSON* item) {
    return cJSON_IsNumber(item) && item->valuedouble > 0 ? static_cast<uint16_t>(item->valuedouble) : 0;
}

}  // namespace

void SparkLink::Start() { xTaskCreate(TaskEntry, "spark_link", 4096, this, 3, nullptr); }

bool SparkLink::IsOnline() const {
    int64_t last = last_rx_us_.load();
    return last != 0 && (esp_timer_get_time() - last) / 1000 < SPARK_OFFLINE_MS;
}

bool SparkLink::GetSensor(spark_sensor_t& out, uint32_t& age_ms) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!has_sensor_) {
        return false;
    }
    out = sensor_;
    age_ms = static_cast<uint32_t>((esp_timer_get_time() - sensor_time_us_) / 1000);
    return true;
}

bool SparkLink::SendIr(const spark_ir_t& ir) {
    char text[16];
    if (!mqtt_ready_ || spark_ir_format(&ir, text, sizeof(text)) == 0) {
        return false;
    }
    return mqtt_->Publish(SPARK_TOPIC_IR_SEND, text);
}

void SparkLink::TaskEntry(void* arg) { static_cast<SparkLink*>(arg)->Run(); }

void SparkLink::Run() {
    std::string host, user, pass;
    int port = 0;
    bool logged_missing = false;
    while (true) {
        Settings settings("websocket");
        if (ParseBroker(settings.GetString("spark_broker"), host, port) && NetworkUp()) {
            user = settings.GetString("spark_user");
            pass = settings.GetString("spark_pass");
            break;
        }
        if (!logged_missing && NetworkUp()) {
            ESP_LOGI(TAG, "No spark broker configured yet (server config spark.mqtt_url)");
            logged_missing = true;
        }
        vTaskDelay(pdMS_TO_TICKS(kWaitConfigMs));
    }

    mqtt_ = Board::GetInstance().GetNetwork()->CreateMqtt(1);
    mqtt_->SetKeepAlive(kKeepAliveS);
    // 每次连上（包括断线自动重连后）都要重新订阅：会话不保留
    mqtt_->OnConnected([this]() {
        ESP_LOGI(TAG, "Broker connected");
        mqtt_->Subscribe(SPARK_TOPIC_SENSOR);
        mqtt_->Subscribe(SPARK_TOPIC_EVENT);
        mqtt_->Subscribe(SPARK_TOPIC_STATUS);
    });
    mqtt_->OnDisconnected([]() { ESP_LOGW(TAG, "Broker disconnected"); });
    mqtt_->OnMessage([this](const std::string& topic, const std::string& payload) { HandleMessage(topic, payload); });
    mqtt_ready_ = true;

    // 第一次连不上也不用重试：底层的 esp-mqtt 会自己每隔一会儿重连
    std::string client_id = "robotdog-" + SystemInfo::GetMacAddress();
    ESP_LOGI(TAG, "Connecting to broker %s:%d", host.c_str(), port);
    auto result = mqtt_->Connect(host, port, client_id, user, pass);
    if (!result) {
        ESP_LOGW(TAG, "Broker connect failed, will keep retrying in background");
    }

    bool was_online = false;
    while (true) {
        bool online = IsOnline();
        if (online != was_online) {
            was_online = online;
            ESP_LOGI(TAG, "Spark %s", online ? "online" : "offline");
        }
        vTaskDelay(pdMS_TO_TICKS(kPollMs));
    }
}

void SparkLink::HandleMessage(const std::string& topic, const std::string& payload) {
    if (topic == SPARK_TOPIC_STATUS) {
        // "online" 不算数，要等真正收到数据；"offline" 是星火的遗嘱，马上标离线
        if (payload == SPARK_STATUS_OFFLINE) {
            last_rx_us_ = 0;
        }
        return;
    }

    cJSON* root = cJSON_ParseWithLength(payload.data(), payload.size());
    if (root == nullptr) {
        ESP_LOGW(TAG, "Bad JSON on %s", topic.c_str());
        return;
    }
    last_rx_us_ = esp_timer_get_time();

    if (topic == SPARK_TOPIC_SENSOR) {
        spark_sensor_t sensor = {};
        sensor.temperature = ToX10(cJSON_GetObjectItem(root, "temperature"));
        sensor.humidity = static_cast<uint16_t>(ToX10(cJSON_GetObjectItem(root, "humidity")));
        sensor.light = ToU16(cJSON_GetObjectItem(root, "light"));
        sensor.proximity = ToU16(cJSON_GetObjectItem(root, "proximity"));
        sensor.pitch = ToX10(cJSON_GetObjectItem(root, "pitch"));
        sensor.roll = ToX10(cJSON_GetObjectItem(root, "roll"));
        std::lock_guard<std::mutex> lock(mutex_);
        sensor_ = sensor;
        has_sensor_ = true;
        sensor_time_us_ = esp_timer_get_time();
    } else if (topic == SPARK_TOPIC_EVENT) {
        const cJSON* event = cJSON_GetObjectItem(root, "event");
        const cJSON* code = cJSON_GetObjectItem(root, "code");
        if (cJSON_IsString(event)) {
            ESP_LOGI(TAG, "Event %s", event->valuestring);
            if (event_callback_) {
                event_callback_(event->valuestring, cJSON_IsString(code) ? code->valuestring : "");
            }
        }
    }
    cJSON_Delete(root);
}
