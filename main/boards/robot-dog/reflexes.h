#ifndef REFLEXES_H
#define REFLEXES_H

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <atomic>
#include <cstdint>
#include <string>

#include "body_sense.h"
#include "eye_display.h"
#include "motion_engine.h"
#include "robot_events.h"

// 反射层：身体感觉到的事件先在本地立刻做出反应（眼睛 + 小动作，不联网），再告诉电脑：
// - 正在对话时，发 MCP 通知 notifications/robot_event，电脑把它当作上下文；
// - 空闲时，只有少数事件（有人靠近、被拿起、摔倒、被摇晃、摸头）在冷却时间过了以后，
//   借用唤醒词入口发 "robot_event:<名字>"，让电脑主动说一句。
class Reflexes {
public:
    Reflexes(MotionEngine& motion, BodySense& body) : motion_(motion), body_(body) {}

    // eyes 可以是 nullptr（屏幕没接上时）
    void Start(EyeDisplay* eyes);
    // 任何任务里都能调用，不阻塞
    void Post(RobotEvent event);
    // 头顶触摸按下、松开时调用（按键任务里）。按着的时候眼睛一直眯成 > <，不等判断是拍还是摸
    void OnHeadTouch(bool down);

    // 被拿起或摔倒时不能做身体动作，返回 false 并给出原因（MCP 工具用）
    bool CanMoveBody(std::string& reason) const;

private:
    static void TaskEntry(void* arg);
    void Run();
    void React(RobotEvent event);
    void Notify(RobotEvent event);
    void Flash(EyeDisplay::Expression expression, int duration_ms);

    MotionEngine& motion_;
    BodySense& body_;
    EyeDisplay* eyes_ = nullptr;
    QueueHandle_t queue_ = nullptr;
    int64_t last_wake_us_[8] = {};
    std::atomic<bool> touch_down_{false};
    std::atomic<bool> patted_while_down_{false};  // 这次按住已经算成摸头了，松手时冒爱心
};

#endif  // REFLEXES_H
