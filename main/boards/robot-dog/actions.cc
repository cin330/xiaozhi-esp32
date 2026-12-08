#include "actions.h"

#include <cstring>

// 所有角度和时长都是装好实物之前的起点，要在桌面上实测再调。
// 腿只有一个前后摆的舵机：正值脚往后，负值脚往前（见 config.h）。腿是 62.6mm 长的直腿，限位 ±35°，
// 往哪边摆那一角都只降一点：15° 降 2mm，25° 降 6mm，35° 降 11mm；机身离地 22mm，怎么摆肚子都着不了地。
// 所以动作都是靠“哪一角低下去”“左右或前后交替”“快慢节奏”组合出来的，幅度要到 30° 上下才看得出来。
// 抬一条腿时剩三条腿撑着，重心要落在这三只脚围成的三角形里，所以先让身子后仰（见 kLeanBack）；
// 两条前腿不能同时离地，前面没东西撑会往前栽。

static_assert(SERVO_COUNT == 4, "动作按 4 条腿写的");

namespace {

Keyframe Body(int lf, int rf, int lb, int rb, uint16_t ms) {
    return {{static_cast<int8_t>(lf), static_cast<int8_t>(rf), static_cast<int8_t>(lb),
             static_cast<int8_t>(rb)},
            ms};
}

// 只动前腿或后腿，另一对保持不动
Keyframe Front(int left, int right, uint16_t ms) { return Body(left, right, kKeep, kKeep, ms); }
Keyframe Rear(int left, int right, uint16_t ms) { return Body(kKeep, kKeep, left, right, ms); }

// 扭身子：左边两条腿往后、右边两条往前（deg 为负时反过来），脚在桌上蹭，身体绕竖直方向扭一下
Keyframe Twist(int deg, uint16_t ms) { return Body(deg, -deg, deg, -deg, ms); }

// 身子后仰：两条后腿往前收，后脚挪到身子下面，抬一条前腿时剩下三只脚撑得住（重心离三角形的边约 15mm）
constexpr int kLeanBack = -20;

std::vector<Keyframe> Sit() {
    // 后腿往后撑，屁股低 11mm、身子后仰约 7°。后腿往前收也能坐，但后脚太靠近重心，容易往后翻
    return {Body(0, 0, 35, 35, 600)};
}

std::vector<Keyframe> LieDown() { return {Body(-35, -35, 35, 35, 800)}; }

std::vector<Keyframe> Stretch() {
    // 先前端压低、屁股翘着停一会儿，再前腿收回、后腿往后蹬
    return {Body(-35, -35, 0, 0, 600), Body(-35, -35, 0, 0, 1000), Body(0, 0, 35, 35, 700),
            Body(0, 0, 35, 35, 800), Body(0, 0, 0, 0, 600)};
}

std::vector<Keyframe> Wave() {
    // 身子后仰，抬左前腿来回摆：-35° 时脚离地约 11mm
    std::vector<Keyframe> frames = {Body(0, 0, kLeanBack, kLeanBack, 400)};
    for (int i = 0; i < 3; i++) {
        frames.push_back(Body(-35, 0, kLeanBack, kLeanBack, 300));
        frames.push_back(Body(-15, 0, kLeanBack, kLeanBack, 300));
    }
    frames.push_back(Body(0, 0, 0, 0, 500));
    return frames;
}

std::vector<Keyframe> Sway() {
    // 一侧两条腿前后撑开 35°，那一侧低 11mm，身子往那边歪约 6°；左右轮流
    std::vector<Keyframe> frames;
    for (int i = 0; i < 2; i++) {
        frames.push_back(Body(-35, 0, 35, 0, 450));
        frames.push_back(Body(0, -35, 0, 35, 450));
    }
    frames.push_back(Body(0, 0, 0, 0, 400));
    return frames;
}

// 以下 5 个是相对动作：在当前姿势上做，做完回到原来的姿势

std::vector<Keyframe> Nod() {
    // 两条前腿往后收 25° 点两下，身子前端低 6mm。往后收而不是往前伸：趴着时前腿已经在 -35°，
    // 再往前伸会顶到限位不动，往后收则是前端抬起再落下，也有点头的样子
    return {Front(25, 25, 250), Front(0, 0, 250), Front(25, 25, 250), Front(0, 0, 300)};
}

std::vector<Keyframe> ShakeHead() {
    return {Twist(20, 250), Twist(-20, 250), Twist(20, 250), Twist(-20, 250), Twist(0, 300)};
}

std::vector<Keyframe> LookAround() {
    return {Twist(25, 700), Twist(25, 600), Twist(-25, 1200), Twist(-25, 600), Twist(0, 700)};
}

std::vector<Keyframe> Wag() {
    // 两条后腿反向快速交替，屁股左右扭，相当于摇尾巴
    std::vector<Keyframe> frames;
    for (int i = 0; i < 4; i++) {
        frames.push_back(Rear(20, -20, 150));
        frames.push_back(Rear(-20, 20, 150));
    }
    frames.push_back(Rear(0, 0, 200));
    return frames;
}

std::vector<Keyframe> Shiver() {
    std::vector<Keyframe> frames;
    for (int i = 0; i < 5; i++) {
        frames.push_back(Body(5, -5, -5, 5, 80));
        frames.push_back(Body(-5, 5, 5, -5, 80));
    }
    frames.push_back(Body(0, 0, 0, 0, 150));
    return frames;
}

std::vector<Keyframe> Bounce() {
    // 四条腿一起往外撑开 30° 再收回，身体上下颠 8mm
    std::vector<Keyframe> frames;
    for (int i = 0; i < 4; i++) {
        frames.push_back(Body(-30, -30, 30, 30, 180));
        frames.push_back(Body(0, 0, 0, 0, 180));
    }
    return frames;
}

std::vector<Keyframe> Bow() {
    // 前腿往前伸到底，前端低 11mm、屁股翘着，摇两下屁股
    return {Body(-35, -35, 0, 0, 400), Rear(15, -15, 150),        Rear(-15, 15, 150),
            Rear(15, -15, 150),        Rear(-15, 15, 150),        Rear(0, 0, 150),
            Body(-35, -35, 0, 0, 400), Body(0, 0, 0, 0, 500)};
}

std::vector<Keyframe> Paw() {
    // 身子后仰，右前腿在 -30°（脚离地约 8mm）和 +10°（脚蹭着地往后）之间快速来回（招手用的是左前腿）
    std::vector<Keyframe> frames = {Body(0, 0, kLeanBack, kLeanBack, 300)};
    for (int i = 0; i < 3; i++) {
        frames.push_back(Body(0, -30, kLeanBack, kLeanBack, 200));
        frames.push_back(Body(0, 10, kLeanBack, kLeanBack, 200));
    }
    frames.push_back(Body(0, 0, 0, 0, 400));
    return frames;
}

std::vector<Keyframe> Beg() {
    // 两条前腿不能同时抬，所以身子后仰，左右前腿轮流抬起来晃，代替作揖
    std::vector<Keyframe> frames = {Body(0, 0, kLeanBack, kLeanBack, 500)};
    for (int i = 0; i < 2; i++) {
        frames.push_back(Body(-30, 0, kLeanBack, kLeanBack, 300));
        frames.push_back(Body(0, 0, kLeanBack, kLeanBack, 250));
        frames.push_back(Body(0, -30, kLeanBack, kLeanBack, 300));
        frames.push_back(Body(0, 0, kLeanBack, kLeanBack, 250));
    }
    frames.push_back(Body(0, 0, 0, 0, 500));
    return frames;
}

std::vector<Keyframe> PushUp() {
    std::vector<Keyframe> frames;
    for (int i = 0; i < 3; i++) {
        frames.push_back(Body(-35, -35, 0, 0, 500));
        frames.push_back(Body(0, 0, 0, 0, 500));
    }
    return frames;
}

std::vector<Keyframe> Rock() {
    // 前端、后端轮流低下去（各 11mm），像摇摇马
    std::vector<Keyframe> frames;
    for (int i = 0; i < 3; i++) {
        frames.push_back(Body(-35, -35, 0, 0, 450));
        frames.push_back(Body(0, 0, 35, 35, 450));
    }
    frames.push_back(Body(0, 0, 0, 0, 400));
    return frames;
}

std::vector<Keyframe> Doze() {
    // 趴下后四条腿慢慢收一点再撑开，身子起伏 4mm，像在呼吸，做完保持趴着
    std::vector<Keyframe> frames = {Body(-35, -35, 35, 35, 800)};
    for (int i = 0; i < 2; i++) {
        frames.push_back(Body(-28, -28, 28, 28, 1200));
        frames.push_back(Body(-35, -35, 35, 35, 1200));
    }
    return frames;
}

struct ActionEntry {
    const char* name;
    const char* description;  // 做法和适合的情绪，拼进 play_action 的工具说明
    bool relative;
    std::vector<Keyframe> (*build)();
};

const ActionEntry kActions[] = {
    {"sit", "后腿往后撑、屁股沉下去（坐下）", false, Sit},
    {"lie_down", "四条腿往外撑开、整个身子压低（趴下）", false, LieDown},
    {"nod", "身子前端点两下（点头：同意、听懂了）", true, Nod},
    {"shake_head", "左右扭身子（摇头：不要、否定）", true, ShakeHead},
    {"look_around", "慢慢左右扭身子（张望：好奇）", true, LookAround},
    {"wave", "身子后仰、抬左前腿招手（打招呼、再见）", false, Wave},
    {"wag", "摇屁股（开心、被夸）", true, Wag},
    {"bounce", "四条腿快速张开收拢、身子上下颠（兴奋、欢迎）", false, Bounce},
    {"bow", "前端压低、屁股翘着摇两下（邀你玩：想玩、调皮）", false, Bow},
    {"paw", "身子后仰、右前腿刨地（着急、等不及）", false, Paw},
    {"beg", "身子后仰、左右前腿轮流抬起来作揖（拜托、撒娇）", false, Beg},
    {"push_up", "前端压低再撑起来三次（炫耀、逞强）", false, PushUp},
    {"stretch", "先前端压低、再后腿往后蹬（伸懒腰：刚睡醒、放松）", false, Stretch},
    {"sway", "身子左右轮流歪（得意、跟着节奏）", false, Sway},
    {"rock", "身子前后轮流低下去，像摇摇马（无聊、自己玩）", false, Rock},
    {"shiver", "发抖（冷、害怕）", true, Shiver},
    {"doze", "趴下、身子慢慢起伏（打盹：困了）", false, Doze},
};

}  // namespace

bool BuildAction(const std::string& name, Motion& out) {
    for (const auto& action : kActions) {
        if (name == action.name) {
            out.frames = action.build();
            out.relative = action.relative;
            return true;
        }
    }
    return false;
}

const char* ActionNames() {
    static const std::string names = [] {
        std::string text = "stand";
        for (const auto& action : kActions) {
            text += ", ";
            text += action.name;
        }
        return text;
    }();
    return names.c_str();
}

const char* ActionCatalog() {
    static const std::string catalog = [] {
        std::string text = "stand 站好（也用来立刻停下所有动作）";
        for (const auto& action : kActions) {
            text += "；";
            text += action.name;
            text += " ";
            text += action.description;
        }
        return text + "。nod、shake_head、look_around、wag、shiver 在当前姿势上做，坐着、趴着也能做；"
                      "sit、lie_down、doze 做完保持那个姿势，其余做完回到站立。";
    }();
    return catalog.c_str();
}

bool IsWalkDirection(const std::string& direction) {
    return direction == "forward" || direction == "backward" || direction == "turn_left" ||
           direction == "turn_right";
}

Motion BuildWalk(const std::string& direction, int steps) {
    // 直腿抬不起脚，只能“慢推、快收”往前蹭：四条腿一起慢慢往后推（脚抓着地，身子往前走），
    // 再一起快速收回（脚在桌上打滑，身子靠惯性留在原地）。
    // 腿始终在竖直线的同一侧摆、不过 0°：往后推时腿越来越直，把身子顶高、脚压得更紧；
    // 收回时腿越来越斜，身子往下落、脚上压力变小，更容易打滑。
    // 前进时四条腿都在脚往前的一侧（负角度）摆，后退都在脚往后的一侧，转弯时左右两侧相反。
    constexpr int kFar = 25;   // 收回到的角度；再大的话，前进时后脚（后退时前脚）收得离重心太近，容易翻
    constexpr int kNear = 5;   // 推到的角度，不过 0°
    constexpr uint16_t kPushMs = 500;
    constexpr uint16_t kReturnMs = 120;
    int side[4] = {-1, -1, -1, -1};  // 左前、右前、左后、右后
    if (direction == "backward") {
        for (int& s : side) s = 1;
    } else if (direction == "turn_left") {
        side[0] = side[2] = 1;  // 左侧两条腿往后退、右侧往前走，身子往左转
    } else if (direction == "turn_right") {
        side[1] = side[3] = 1;
    }
    auto pose = [&side](int deg, uint16_t ms) {
        return Body(side[0] * deg, side[1] * deg, side[2] * deg, side[3] * deg, ms);
    };

    Motion motion;
    motion.frames.push_back(pose(kFar, 300));
    for (int step = 0; step < steps; step++) {
        motion.frames.push_back(pose(kNear, kPushMs));
        if (step + 1 < steps) {
            motion.frames.push_back(pose(kFar, kReturnMs));
        }
    }
    motion.frames.push_back(pose(0, 250));
    return motion;
}

// 前腿往后收 20°，前端低 4mm
Motion ReflexFlinch() { return {{Front(20, 20, 120), Front(0, 0, 300)}, true}; }

Motion ReflexWag() {
    return {{Rear(15, -15, 150), Rear(-15, 15, 150), Rear(15, -15, 150), Rear(-15, 15, 150),
             Rear(0, 0, 150)},
            true};
}

Motion ReflexPaddle() {
    Motion motion;
    for (int i = 0; i < 3; i++) {
        motion.frames.push_back(Body(20, -20, -20, 20, 200));
        motion.frames.push_back(Body(-20, 20, 20, -20, 200));
    }
    motion.frames.push_back(Body(0, 0, 0, 0, 300));
    return motion;
}

Motion BuildSingleServo(int index, int logical_deg) {
    Keyframe frame{{}, 500};
    frame.target.fill(kKeep);
    frame.target[index] = static_cast<int8_t>(logical_deg);
    return {{frame}};
}
