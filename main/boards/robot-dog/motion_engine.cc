#include "motion_engine.h"

#include <esp_log.h>
#include <freertos/task.h>

#include <algorithm>
#include <cmath>

#include "application.h"

#define TAG "MotionEngine"

namespace {

constexpr int kTickMs = 20;
constexpr int kQueueDepth = 8;
constexpr uint16_t kStandMs = 400;

float TimeScale(int speed) {
    speed = std::clamp(speed, 1, 100);
    return 100.0f / (speed + 50);  // speed 50 → 1.0，100 → 0.67，1 → 1.96
}

}  // namespace

MotionEngine::MotionEngine(ServoDriver& servos) : servos_(servos) {}

void MotionEngine::Start() {
    queue_ = xQueueCreate(kQueueDepth, sizeof(Command*));
    // 优先级低于音频任务，免得动作计算抢录音和播放的时间
    xTaskCreate(TaskEntry, "motion", 4096, this, 4, nullptr);
}

bool MotionEngine::Push(Motion&& motion, float time_scale) {
    auto* command = new Command{std::move(motion), time_scale, generation_.load()};
    if (xQueueSend(queue_, &command, 0) != pdTRUE) {
        delete command;
        return false;
    }
    return true;
}

bool MotionEngine::Enqueue(Motion motion, int speed) { return Push(std::move(motion), TimeScale(speed)); }

void MotionEngine::Drain() {
    Command* command = nullptr;
    while (xQueueReceive(queue_, &command, 0) == pdTRUE) {
        delete command;
    }
}

void MotionEngine::StopAndStand() {
    generation_++;  // 正在做的动作下一拍发现代数变了就停下
    Drain();
    Push({{{{0, 0, 0, 0}, kStandMs}}}, 1.0f);
}

bool MotionEngine::IsBusy() const { return busy_.load() || uxQueueMessagesWaiting(queue_) > 0; }

void MotionEngine::TaskEntry(void* arg) { static_cast<MotionEngine*>(arg)->Run(); }

void MotionEngine::Run() {
    while (true) {
        Command* command = nullptr;
        if (xQueueReceive(queue_, &command, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        // 固件升级时不动，免得电流波动影响写 Flash
        bool upgrading = Application::GetInstance().GetDeviceState() == kDeviceStateUpgrading;
        if (!upgrading && command->generation == generation_.load()) {
            busy_ = true;
            Play(*command);
            busy_ = false;
        }
        delete command;
    }
}

bool MotionEngine::Play(const Command& command) {
    // 相对动作以开始时的姿势为基准
    float base[SERVO_COUNT];
    for (int i = 0; i < SERVO_COUNT; i++) {
        base[i] = servos_.Get(i);
    }

    TickType_t last_wake = xTaskGetTickCount();
    for (const auto& frame : command.motion.frames) {
        float start[SERVO_COUNT];
        float target[SERVO_COUNT];
        for (int i = 0; i < SERVO_COUNT; i++) {
            start[i] = servos_.Get(i);
            if (frame.target[i] == kKeep) {
                target[i] = start[i];
            } else {
                float goal = command.motion.relative ? base[i] + frame.target[i] : frame.target[i];
                target[i] = servos_.Clamp(i, goal);
            }
        }

        int steps = std::max(1, static_cast<int>(frame.duration_ms * command.time_scale) / kTickMs);
        for (int step = 1; step <= steps; step++) {
            if (command.generation != generation_.load()) {
                return false;
            }
            float x = static_cast<float>(step) / steps;
            float eased = (1.0f - cosf(static_cast<float>(M_PI) * x)) / 2.0f;
            for (int i = 0; i < SERVO_COUNT; i++) {
                if (frame.target[i] != kKeep) {
                    servos_.Write(i, start[i] + (target[i] - start[i]) * eased);
                }
            }
            vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(kTickMs));
        }
    }
    return true;
}
