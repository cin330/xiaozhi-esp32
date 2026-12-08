#include "reflexes.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/task.h>

#include "actions.h"
#include "application.h"

#define TAG "Reflexes"

namespace {

// 电脑端靠这个前缀认出是身体事件而不是唤醒词（robot-server/agent/events.py）
constexpr char kWakePrefix[] = "robot_event:";

// 空闲时哪些事件可以把它“叫醒”主动说话，冷却多久；0 表示空闲时不说话
int64_t IdleWakeCooldownMs(RobotEvent event) {
    switch (event) {
        case RobotEvent::kApproach: return 5 * 60 * 1000;
        case RobotEvent::kPickedUp: return 2 * 60 * 1000;
        case RobotEvent::kShaken: return 2 * 60 * 1000;
        case RobotEvent::kFallen: return 30 * 1000;
        case RobotEvent::kHeadPat: return 2 * 60 * 1000;
        default: return 0;
    }
}

}  // namespace

void Reflexes::Start(EyeDisplay* eyes) {
    eyes_ = eyes;
    queue_ = xQueueCreate(8, sizeof(RobotEvent));
    xTaskCreate(TaskEntry, "reflexes", 4096, this, 4, nullptr);
}

void Reflexes::Post(RobotEvent event) {
    if (queue_ != nullptr) {
        xQueueSend(queue_, &event, 0);
    }
}

void Reflexes::OnHeadTouch(bool down) {
    ESP_LOGI(TAG, "head touch %s", down ? "down" : "up");
    touch_down_ = down;
    if (eyes_ != nullptr) {
        eyes_->SetHeld(down);
    }
    if (!down && patted_while_down_.exchange(false)) {
        Flash(EyeDisplay::Expression::kLoving, 2500);
    }
}

bool Reflexes::CanMoveBody(std::string& reason) const {
    switch (body_.GetState().posture) {
        case BodySense::Posture::kHeld:
            reason = "我现在被拿在手里，放下我才能做身体动作";
            return false;
        case BodySense::Posture::kFallen:
            reason = "我摔倒了，要先扶我站起来才能动";
            return false;
        default:
            return true;
    }
}

void Reflexes::TaskEntry(void* arg) { static_cast<Reflexes*>(arg)->Run(); }

void Reflexes::Run() {
    RobotEvent event;
    while (true) {
        if (xQueueReceive(queue_, &event, pdMS_TO_TICKS(1000)) == pdTRUE) {
            ESP_LOGI(TAG, "event %s", RobotEventName(event));
            React(event);
            Notify(event);
        } else if (body_.GetState().posture == BodySense::Posture::kFallen) {
            Flash(EyeDisplay::Expression::kSad, 1500);  // 倒着的时候一直委屈
        }
    }
}

void Reflexes::Flash(EyeDisplay::Expression expression, int duration_ms) {
    if (eyes_ != nullptr) {
        eyes_->Flash(expression, duration_ms);
    }
}

void Reflexes::React(RobotEvent event) {
    using E = EyeDisplay::Expression;
    switch (event) {
        case RobotEvent::kApproach:
            Flash(E::kSurprised, 800);
            break;
        case RobotEvent::kHeadTap:
            // 先愣一下（身子前端一缩），再冲你眨眨眼。正在做别的动作时只动眼睛，免得排队等到很久以后才缩
            if (!motion_.IsBusy()) {
                motion_.Enqueue(ReflexFlinch(), 70);
            }
            Flash(E::kSurprised, 300);
            vTaskDelay(pdMS_TO_TICKS(300));
            Flash(E::kWink, 900);
            break;
        case RobotEvent::kHeadPat:
            if (!motion_.IsBusy()) {
                motion_.Enqueue(ReflexWag(), 50);  // 摇屁股，像在摇尾巴
            }
            if (touch_down_) {
                patted_while_down_ = true;  // 还按着就继续眯眼，松手再冒爱心
            } else {
                Flash(E::kLoving, 2500);  // 连着拍了几下
            }
            break;
        case RobotEvent::kPickedUp:
            motion_.StopAndStand();  // 正在走路也立刻停
            Flash(E::kSurprised, 2000);
            motion_.Enqueue(ReflexPaddle(), 70);
            break;
        case RobotEvent::kPutDown:
            motion_.StopAndStand();
            Flash(E::kNormal, 0);
            break;
        case RobotEvent::kShaken:
            Flash(E::kDizzy, 2000);
            break;
        case RobotEvent::kFallen:
            motion_.StopAndStand();  // 腿回中间，别一直使劲
            Flash(E::kSad, 3000);
            break;
        case RobotEvent::kRecovered:
            Flash(E::kHappy, 1500);
            break;
    }
}

void Reflexes::Notify(RobotEvent event) {
    auto& app = Application::GetInstance();
    auto state = app.GetDeviceState();
    const char* name = RobotEventName(event);

    if (state == kDeviceStateListening || state == kDeviceStateSpeaking) {
        app.SendMcpMessage(std::string(R"({"jsonrpc":"2.0","method":"notifications/robot_event","params":{"event":")") +
                           name + "\"}}");
        return;
    }

    int64_t cooldown_ms = IdleWakeCooldownMs(event);
    if (state != kDeviceStateIdle || cooldown_ms == 0) {
        return;
    }
    int64_t now = esp_timer_get_time();
    int64_t& last = last_wake_us_[static_cast<int>(event)];
    if (last != 0 && (now - last) / 1000 < cooldown_ms) {
        return;
    }
    last = now;
    app.WakeWordInvoke(std::string(kWakePrefix) + name);
}
