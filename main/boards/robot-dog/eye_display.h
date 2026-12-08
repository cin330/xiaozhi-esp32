#ifndef EYE_DISPLAY_H
#define EYE_DISPLAY_H

#include <atomic>

#include "device_state.h"
#include "display/oled_display.h"

// 128×64 OLED 上画两只眼睛。小智原来的状态栏和文字界面还在下面，
// 平时被眼睛层盖住；只有系统提示（配网、激活码、报错）和音量之类的通知才露出来。
//
// 每只眼睛由几块亮的圆角块和粗线、几块熄灭的遮罩拼出来：圆角块做眼睛本体、爱心的两瓣和眼泪，
// 粗线做 > <、X、眨一只眼的弧线，熄灭的遮罩挖出弯月、下垂和斜眉，再加一个高光点。
class EyeDisplay : public OledDisplay {
public:
    using OledDisplay::OledDisplay;

    void SetupUI() override;
    bool SetEmotion(const char* emotion) override;
    void SetChatMessage(const char* role, const char* content) override;
    void ClearChatMessages() override;
    using OledDisplay::ShowNotification;
    void ShowNotification(const char* notification, int duration_ms = 3000) override;

    enum class Expression {
        kNormal,
        kHappy,     // ^ ^ 弯月，轻轻跳
        kConfused,  // 一大一小
        kSleepy,    // 一条线，冒 z
        kSurprised, // 圆眼睛
        kSad,       // 外眼角下垂，掉眼泪
        kAngry,     // 内眼角压低
        kLoving,    // 爱心，一跳一跳
        kThinking,  // 往右上看
        kWink,      // 眨一只眼
        kPleased,   // > <，被摸头时眯眼
        kDizzy,     // X 和 + 交替转
    };

    // 反射层用：临时显示一个表情 duration_ms 毫秒，优先于服务端给的情绪。任何任务里都能调用
    void Flash(Expression expression, int duration_ms);
    // 头顶正被按着时一直眯眼（> <），优先级最高。任何任务里都能调用
    void SetHeld(bool held) { held_ = held; }

private:
    static constexpr int kOnRects = 4;   // 每只眼睛的亮块
    static constexpr int kOnLines = 2;   // 每只眼睛的亮线
    static constexpr int kOffRects = 2;  // 每只眼睛的遮罩和高光
    static constexpr int kMaxPoints = 3;

    struct RectPart {
        bool visible = false;
        int x = 0, y = 0, w = 0, h = 0, r = 0;
        bool operator==(const RectPart&) const = default;
    };
    struct LinePart {
        bool visible = false;
        int width = 0;
        int count = 0;
        lv_point_precise_t points[kMaxPoints] = {};
    };
    struct EyeParts {
        RectPart on_rects[kOnRects];
        LinePart on_lines[kOnLines];
        RectPart off_rects[kOffRects];
        LinePart cut;  // 熄灭的粗线，斜着切掉一角
    };
    struct LineObj {
        lv_obj_t* obj = nullptr;
        LinePart part;  // 当前画着的，points 必须一直有效（lv_line 只存指针）
    };

    static Expression ShapeForEmotion(const char* emotion);
    static bool Blinkable(Expression shape);
    static void OnTick(lv_timer_t* timer);
    void Tick();
    Expression ShapeForState(DeviceState state, uint32_t now) const;
    // wander 为 true 时隔几秒换个地方看，否则慢慢回到正前方
    void UpdateGaze(bool wander, uint32_t now);
    void Compose(Expression shape, int eye, uint32_t now, float blink, EyeParts& parts) const;
    void Apply(Expression shape, uint32_t now, float blink);
    static void SetRect(lv_obj_t* obj, const RectPart& part, RectPart& current);
    static void SetLine(LineObj& line, const LinePart& part);

    lv_obj_t* layer_ = nullptr;
    lv_obj_t* on_rects_[2][kOnRects] = {};
    LineObj on_lines_[2][kOnLines];
    lv_obj_t* off_rects_[2][kOffRects] = {};
    LineObj cuts_[2];
    lv_obj_t* zzz_ = nullptr;
    RectPart on_rect_state_[2][kOnRects];
    RectPart off_rect_state_[2][kOffRects];

    std::atomic<Expression> emotion_shape_{Expression::kNormal};
    std::atomic<Expression> flash_shape_{Expression::kNormal};
    std::atomic<uint32_t> flash_until_ms_{0};
    std::atomic<bool> held_{false};

    // 以下只在持有 LVGL 锁时访问
    bool system_text_ = false;
    uint32_t text_until_ms_ = 0;
    DeviceState last_state_ = kDeviceStateUnknown;
    uint32_t idle_since_ms_ = 0;
    uint32_t next_blink_ms_ = 0;
    int blink_frame_ = -1;
    int gaze_x_ = 0, gaze_y_ = 0;          // 眼珠现在的偏移
    int gaze_tx_ = 0, gaze_ty_ = 0;        // 要看向的偏移
    uint32_t next_gaze_ms_ = 0;
};

#endif  // EYE_DISPLAY_H
