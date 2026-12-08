#ifndef ROBOT_EVENTS_H
#define ROBOT_EVENTS_H

// 身体感觉到的事件。名字是和电脑端约定的协议（robot-server/agent/events.py），改名要两边一起改。
enum class RobotEvent {
    kApproach,   // 星火报有人靠近
    kHeadTap,    // 头顶被拍了一下
    kHeadPat,    // 头顶被摸（按住）
    kPickedUp,   // 被拿起
    kPutDown,    // 被放下
    kShaken,     // 被摇晃
    kFallen,     // 摔倒或翻过来了
    kRecovered,  // 又立正了
};

inline const char* RobotEventName(RobotEvent event) {
    switch (event) {
        case RobotEvent::kApproach: return "approach";
        case RobotEvent::kHeadTap: return "head_tap";
        case RobotEvent::kHeadPat: return "head_pat";
        case RobotEvent::kPickedUp: return "picked_up";
        case RobotEvent::kPutDown: return "put_down";
        case RobotEvent::kShaken: return "shaken";
        case RobotEvent::kFallen: return "fallen";
        case RobotEvent::kRecovered: return "recovered";
    }
    return "unknown";
}

#endif  // ROBOT_EVENTS_H
