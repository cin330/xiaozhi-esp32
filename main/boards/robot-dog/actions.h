#ifndef ACTIONS_H
#define ACTIONS_H

#include <array>
#include <climits>
#include <cstdint>
#include <string>
#include <vector>

#include "config.h"

// 关键帧里取这个值的舵机保持当前角度不动
constexpr int8_t kKeep = INT8_MIN;

struct Keyframe {
    std::array<int8_t, SERVO_COUNT> target;  // 逻辑角，下标 0~3 对应舵机 1~4
    uint16_t duration_ms;                    // speed=50 时走到这一帧的时间
};

struct Motion {
    std::vector<Keyframe> frames;
    // true 时 target 是相对动作开始时姿势的偏移，最后一帧回到 0 就回到原来的姿势。
    // 点头、摇屁股这类小动作用它，坐着、趴着时也能做
    bool relative = false;
};

// 预设动作（不含 stand，stand 由 MotionEngine::StopAndStand 处理）；名字不对返回 false
bool BuildAction(const std::string& name, Motion& out);

// 可用动作名，逗号分隔，含 stand（报错时用）
const char* ActionNames();
// 给大模型看的动作说明：每个动作的名字、做法和适合的情绪，含 stand
const char* ActionCatalog();

bool IsWalkDirection(const std::string& direction);
Motion BuildWalk(const std::string& direction, int steps);

// index 0~3
Motion BuildSingleServo(int index, int logical_deg);

// 反射层用的小动作，不给大模型
Motion ReflexFlinch();  // 被拍头：身子前端一缩
Motion ReflexWag();     // 被摸头：摇两下屁股
Motion ReflexPaddle();  // 被拿起：四条腿在空中划几下

#endif  // ACTIONS_H
