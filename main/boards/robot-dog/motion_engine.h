#ifndef MOTION_ENGINE_H
#define MOTION_ENGINE_H

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <atomic>

#include "actions.h"
#include "servo_driver.h"

// 一个动作队列和一个任务。Enqueue 只放进队列就返回，
// 动作在后台每 20ms 插值一步，所以 MCP 工具可以立刻回复，大模型边说边动。
class MotionEngine {
public:
    explicit MotionEngine(ServoDriver& servos);

    void Start();

    // speed 1~100，50 是关键帧里写的原始时长；队列满返回 false
    bool Enqueue(Motion motion, int speed);

    // 急停：作废排队和正在做的动作，平滑回到站立
    void StopAndStand();

    bool IsBusy() const;

private:
    struct Command {
        Motion motion;
        float time_scale;
        uint32_t generation;
    };

    static void TaskEntry(void* arg);
    void Run();
    bool Play(const Command& command);
    bool Push(Motion&& motion, float time_scale);
    void Drain();

    ServoDriver& servos_;
    QueueHandle_t queue_ = nullptr;
    std::atomic<uint32_t> generation_{0};
    std::atomic<bool> busy_{false};
};

#endif  // MOTION_ENGINE_H
