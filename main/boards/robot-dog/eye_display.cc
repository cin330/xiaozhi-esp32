#include "eye_display.h"

#include <esp_random.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "application.h"

namespace {

// 和 OledDisplay 的约定一致：黑色像素点亮，白色熄灭
inline lv_color_t On() { return lv_color_black(); }
inline lv_color_t Off() { return lv_color_white(); }

constexpr int kEyeCenterX[2] = {36, 92};
constexpr int kEyeCenterY = 32;
constexpr uint32_t kTickMs = 50;
constexpr uint32_t kSleepAfterIdleMs = 5 * 60 * 1000;
constexpr float kBlinkFrames[] = {0.5f, 0.1f, 0.5f};

// 空闲时眼睛四处看的落点，(0, 0) 多放几个，大部分时间看前面
constexpr int kGazeTargets[][2] = {{0, 0}, {0, 0}, {0, 0}, {-7, 0}, {7, 0}, {-5, -4}, {5, -4}, {0, -4}, {-4, 3}, {4, 3}};

lv_obj_t* CreateBlock(lv_obj_t* parent, lv_color_t color) {
    lv_obj_t* obj = lv_obj_create(parent);
    lv_obj_set_style_bg_color(obj, color, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_outline_width(obj, 0, 0);
    lv_obj_set_style_shadow_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    return obj;
}

lv_obj_t* CreateLine(lv_obj_t* parent, lv_color_t color, int width, int height) {
    lv_obj_t* obj = lv_line_create(parent);
    lv_obj_set_pos(obj, 0, 0);
    lv_obj_set_size(obj, width, height);  // 点的坐标就是整个眼睛层的坐标
    lv_obj_set_style_line_color(obj, color, 0);
    lv_obj_set_style_line_rounded(obj, true, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    return obj;
}

}  // namespace

void EyeDisplay::SetupUI() {
    if (IsSetupUICalled()) {
        return;
    }
    OledDisplay::SetupUI();

    DisplayLockGuard lock(this);
    layer_ = CreateBlock(lv_layer_top(), Off());
    lv_obj_set_style_radius(layer_, 0, 0);
    lv_obj_set_size(layer_, width_, height_);
    lv_obj_set_pos(layer_, 0, 0);
    lv_obj_remove_flag(layer_, LV_OBJ_FLAG_HIDDEN);
    // 后创建的画在上面：先亮的部分，再熄灭的遮罩
    for (int i = 0; i < 2; i++) {
        for (auto& obj : on_rects_[i]) {
            obj = CreateBlock(layer_, On());
        }
        for (auto& line : on_lines_[i]) {
            line.obj = CreateLine(layer_, On(), width_, height_);
        }
    }
    for (int i = 0; i < 2; i++) {
        for (auto& obj : off_rects_[i]) {
            obj = CreateBlock(layer_, Off());
        }
        cuts_[i].obj = CreateLine(layer_, Off(), width_, height_);
    }
    zzz_ = lv_label_create(layer_);
    lv_obj_set_style_text_color(zzz_, On(), 0);
    lv_obj_set_style_text_font(zzz_, &lv_font_montserrat_14, 0);
    lv_obj_add_flag(zzz_, LV_OBJ_FLAG_HIDDEN);

    Apply(Expression::kNormal, 0, 1.0f);
    lv_timer_create(OnTick, kTickMs, this);
}

EyeDisplay::Expression EyeDisplay::ShapeForEmotion(const char* emotion) {
    struct Entry {
        const char* emotion;
        Expression shape;
    };
    static const Entry kMap[] = {
        {"happy", Expression::kHappy},         {"laughing", Expression::kHappy},
        {"funny", Expression::kHappy},         {"delicious", Expression::kHappy},
        {"silly", Expression::kHappy},         {"loving", Expression::kLoving},
        {"kissy", Expression::kLoving},        {"winking", Expression::kWink},
        {"thinking", Expression::kThinking},   {"confused", Expression::kConfused},
        {"embarrassed", Expression::kConfused}, {"sleepy", Expression::kSleepy},
        {"surprised", Expression::kSurprised}, {"shocked", Expression::kSurprised},
        {"sad", Expression::kSad},             {"crying", Expression::kSad},
        {"angry", Expression::kAngry},
    };
    if (emotion != nullptr) {
        for (const auto& entry : kMap) {
            if (strcmp(emotion, entry.emotion) == 0) {
                return entry.shape;
            }
        }
    }
    return Expression::kNormal;  // neutral、relaxed、confident、cool 和没列到的
}

bool EyeDisplay::Blinkable(Expression shape) {
    return shape == Expression::kNormal || shape == Expression::kConfused || shape == Expression::kSurprised ||
           shape == Expression::kThinking;
}

bool EyeDisplay::SetEmotion(const char* emotion) {
    emotion_shape_ = ShapeForEmotion(emotion);
    OledDisplay::SetEmotion(emotion);  // 文字页上的小图标也跟着变
    return true;
}

void EyeDisplay::SetChatMessage(const char* role, const char* content) {
    OledDisplay::SetChatMessage(role, content);
    if (role != nullptr && strcmp(role, "system") == 0) {
        DisplayLockGuard lock(this);
        system_text_ = content != nullptr && content[0] != '\0';
    }
}

void EyeDisplay::ClearChatMessages() {
    OledDisplay::ClearChatMessages();
    DisplayLockGuard lock(this);
    system_text_ = false;
}

void EyeDisplay::ShowNotification(const char* notification, int duration_ms) {
    OledDisplay::ShowNotification(notification, duration_ms);
    DisplayLockGuard lock(this);
    text_until_ms_ = lv_tick_get() + std::max(duration_ms, 0);
}

void EyeDisplay::Flash(Expression expression, int duration_ms) {
    flash_shape_ = expression;
    flash_until_ms_ = lv_tick_get() + std::max(duration_ms, 0);
}

void EyeDisplay::OnTick(lv_timer_t* timer) {
    static_cast<EyeDisplay*>(lv_timer_get_user_data(timer))->Tick();
}

EyeDisplay::Expression EyeDisplay::ShapeForState(DeviceState state, uint32_t now) const {
    switch (state) {
        case kDeviceStateListening:
            return Expression::kSurprised;  // 睁大眼睛听
        case kDeviceStateConnecting:
            return Expression::kThinking;
        case kDeviceStateIdle:
            return now - idle_since_ms_ > kSleepAfterIdleMs ? Expression::kSleepy : Expression::kNormal;
        default:
            return Expression::kNormal;
    }
}

// 在 LVGL 任务里运行，已经持有 LVGL 锁
void EyeDisplay::Tick() {
    uint32_t now = lv_tick_get();
    DeviceState state = Application::GetInstance().GetDeviceState();
    if (state != last_state_) {
        last_state_ = state;
        if (state == kDeviceStateIdle) {
            idle_since_ms_ = now;
        }
    }

    bool show_text = system_text_ || static_cast<int32_t>(text_until_ms_ - now) > 0;
    if (show_text) {
        lv_obj_add_flag(layer_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(layer_, LV_OBJ_FLAG_HIDDEN);

    // 优先级：头顶正被按着 > 反射层的临时表情 > 服务端给的情绪 > 设备状态
    Expression shape = emotion_shape_.load();
    if (shape == Expression::kNormal) {
        shape = ShapeForState(state, now);
    }
    bool touched = held_.load();
    if (static_cast<int32_t>(flash_until_ms_.load() - now) > 0) {
        shape = flash_shape_.load();
        touched = true;
    }
    if (held_.load()) {
        shape = Expression::kPleased;
    }
    if (touched) {
        idle_since_ms_ = now;  // 被摸了、有反应了，就不算一直没人理，睡着了也会醒
    }

    float blink = 1.0f;
    if (Blinkable(shape)) {
        if (blink_frame_ < 0 && static_cast<int32_t>(now - next_blink_ms_) >= 0) {
            blink_frame_ = 0;
        }
        if (blink_frame_ >= 0) {
            blink = kBlinkFrames[blink_frame_++];
            if (blink_frame_ >= static_cast<int>(sizeof(kBlinkFrames) / sizeof(kBlinkFrames[0]))) {
                blink_frame_ = -1;
                next_blink_ms_ = now + 2500 + esp_random() % 3500;
            }
        }
    }
    UpdateGaze(state == kDeviceStateIdle && shape == Expression::kNormal, now);
    Apply(shape, now, blink);
}

void EyeDisplay::UpdateGaze(bool wander, uint32_t now) {
    if (wander) {
        if (static_cast<int32_t>(now - next_gaze_ms_) >= 0) {
            const auto& target = kGazeTargets[esp_random() % (sizeof(kGazeTargets) / sizeof(kGazeTargets[0]))];
            gaze_tx_ = target[0];
            gaze_ty_ = target[1];
            next_gaze_ms_ = now + 1500 + esp_random() % 3500;
        }
    } else {
        gaze_tx_ = 0;
        gaze_ty_ = 0;
    }
    // 每帧最多挪 2 像素，看起来是转过去的
    gaze_x_ += std::clamp(gaze_tx_ - gaze_x_, -2, 2);
    gaze_y_ += std::clamp(gaze_ty_ - gaze_y_, -2, 2);
}

// eye 0 在屏幕左边；s 指向屏幕中间（内眼角那一侧）
void EyeDisplay::Compose(Expression shape, int eye, uint32_t now, float blink, EyeParts& p) const {
    const int s = eye == 0 ? 1 : -1;
    int cx = kEyeCenterX[eye];
    int cy = kEyeCenterY;
    int on = 0, lines = 0, off = 0;

    auto rect = [](int cx, int cy, int w, int h, int r) {
        RectPart part;
        part.visible = true;
        part.x = cx - w / 2;
        part.y = cy - h / 2;
        part.w = w;
        part.h = h;
        part.r = std::min({r, w / 2, h / 2});
        return part;
    };
    auto line = [](std::initializer_list<lv_point_precise_t> points, int width) {
        LinePart part;
        part.visible = true;
        part.width = width;
        for (const auto& pt : points) {
            part.points[part.count++] = pt;
        }
        return part;
    };
    auto blinked = [blink](int h) { return std::max(4, static_cast<int>(h * blink)); };
    // 0 和 1 来回切，period_ms 切一次
    auto phase = [now](uint32_t period_ms) { return static_cast<int>((now / period_ms) % 2); };

    switch (shape) {
        case Expression::kNormal:
        default:
            cx += gaze_x_;
            cy += gaze_y_;
            p.on_rects[on++] = rect(cx, cy, 28, blinked(34), 8);
            if (blink >= 1.0f) {
                p.off_rects[off++] = rect(cx + 6, cy - 9, 7, 7, 4);
            }
            break;
        case Expression::kSurprised:
            cx += gaze_x_;
            cy += gaze_y_;
            p.on_rects[on++] = rect(cx, cy, 38, blinked(38), 19);
            if (blink >= 1.0f) {
                p.off_rects[off++] = rect(cx + 8, cy - 8, 10, 10, 5);
                p.off_rects[off++] = rect(cx - 7, cy + 9, 4, 4, 2);
            }
            break;
        case Expression::kHappy: {
            int y = cy - 2 * phase(300);
            p.on_rects[on++] = rect(cx, y, 32, 30, 15);
            p.off_rects[off++] = rect(cx, y + 12, 38, 30, 15);
            break;
        }
        case Expression::kLoving: {
            int k = 16 + 2 * phase(450);
            int y = cy - 6;
            p.on_rects[on++] = rect(cx - k / 2 + 1, y, k, k, k);
            p.on_rects[on++] = rect(cx + k / 2 - 1, y, k, k, k);
            p.on_rects[on++] = rect(cx, y + 5, k + 4, 8, 0);
            p.on_rects[on++] = rect(cx, y + 10, 8, 8, 0);
            p.on_lines[lines++] = line({{cx - k + 4, y + 3}, {cx, y + k}, {cx + k - 4, y + 3}}, 8);
            break;
        }
        case Expression::kSad: {
            int y = cy + 5;
            p.on_rects[on++] = rect(cx, y, 28, 28, 8);
            p.cut = line({{cx - s * 20, y - 2}, {cx + s * 12, y - 22}}, 10);
            int k = static_cast<int>((now / 80) % 20);
            if (eye == 1 && k < 14) {
                p.on_rects[on++] = rect(cx - s * 11, y + 18 + k, 5, 7, 3);  // 眼泪往下掉
            }
            break;
        }
        case Expression::kAngry: {
            int y = cy + 3;
            p.on_rects[on++] = rect(cx, y, 30, 30, 7);
            p.cut = line({{cx - s * 20, y - 24}, {cx + s * 20, y - 4}}, 12);
            break;
        }
        case Expression::kThinking: {
            int h = eye == 0 ? 34 : 22;
            cx += 6;
            cy -= 5;
            p.on_rects[on++] = rect(cx, cy, 28, blinked(h), 8);
            if (blink >= 1.0f) {
                p.off_rects[off++] = rect(cx + 6, cy - h / 2 + 8, 6, 6, 3);
            }
            break;
        }
        case Expression::kConfused: {
            int w = eye == 0 ? 30 : 22;
            int h = eye == 0 ? 36 : 24;
            cy += eye == 0 ? 0 : 4;
            p.on_rects[on++] = rect(cx, cy, w, blinked(h), 8);
            if (blink >= 1.0f) {
                p.off_rects[off++] = rect(cx + w / 4, cy - h / 4, 6, 6, 3);
            }
            break;
        }
        case Expression::kSleepy:
            p.on_rects[on++] = rect(cx, cy + 10, 30, 4, 2);
            break;
        case Expression::kWink:
            if (eye == 0) {
                p.on_rects[on++] = rect(cx, cy, 28, 34, 8);
                p.off_rects[off++] = rect(cx + 6, cy - 9, 7, 7, 4);
            } else {
                p.on_lines[lines++] = line({{cx - 13, cy + 3}, {cx, cy - 6}, {cx + 13, cy + 3}}, 5);
            }
            break;
        case Expression::kPleased: {
            int y = cy - 2 * phase(250);
            p.on_lines[lines++] = line({{cx - s * 10, y - 11}, {cx + s * 10, y}, {cx - s * 10, y + 11}}, 6);
            break;
        }
        case Expression::kDizzy:
            if (phase(200) == 0) {
                p.on_lines[lines++] = line({{cx - 11, cy - 11}, {cx + 11, cy + 11}}, 6);
                p.on_lines[lines++] = line({{cx + 11, cy - 11}, {cx - 11, cy + 11}}, 6);
            } else {
                p.on_lines[lines++] = line({{cx, cy - 14}, {cx, cy + 14}}, 6);
                p.on_lines[lines++] = line({{cx - 14, cy}, {cx + 14, cy}}, 6);
            }
            break;
    }
}

void EyeDisplay::SetRect(lv_obj_t* obj, const RectPart& part, RectPart& current) {
    if (part == current) {
        return;
    }
    if (part.visible) {
        lv_obj_set_size(obj, part.w, part.h);
        lv_obj_set_pos(obj, part.x, part.y);
        lv_obj_set_style_radius(obj, part.r, 0);
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
    current = part;
}

void EyeDisplay::SetLine(LineObj& line, const LinePart& part) {
    auto& cur = line.part;
    bool same = part.visible == cur.visible && part.width == cur.width && part.count == cur.count;
    for (int i = 0; same && i < part.count; i++) {
        same = part.points[i].x == cur.points[i].x && part.points[i].y == cur.points[i].y;
    }
    if (same) {
        return;
    }
    cur = part;
    if (part.visible) {
        lv_obj_set_style_line_width(line.obj, part.width, 0);
        lv_line_set_points(line.obj, cur.points, cur.count);
        lv_obj_remove_flag(line.obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(line.obj, LV_OBJ_FLAG_HIDDEN);
    }
}

void EyeDisplay::Apply(Expression shape, uint32_t now, float blink) {
    for (int i = 0; i < 2; i++) {
        EyeParts parts;
        Compose(shape, i, now, blink, parts);
        for (int j = 0; j < kOnRects; j++) {
            SetRect(on_rects_[i][j], parts.on_rects[j], on_rect_state_[i][j]);
        }
        for (int j = 0; j < kOnLines; j++) {
            SetLine(on_lines_[i][j], parts.on_lines[j]);
        }
        for (int j = 0; j < kOffRects; j++) {
            SetRect(off_rects_[i][j], parts.off_rects[j], off_rect_state_[i][j]);
        }
        SetLine(cuts_[i], parts.cut);
    }

    // 睡着时右上角冒 z，一边往上飘一边变大
    if (shape == Expression::kSleepy) {
        int k = static_cast<int>((now / 120) % 16);
        lv_label_set_text_static(zzz_, k < 8 ? "z" : "Z");
        lv_obj_set_pos(zzz_, 104 + k / 3, 14 - k);
        lv_obj_remove_flag(zzz_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(zzz_, LV_OBJ_FLAG_HIDDEN);
    }
}
