#include "robot_tools.h"

#include <cJSON.h>

#include <string>

#include "mcp_server.h"

namespace {

constexpr char kStarted[] = "已开始执行";

}  // namespace

void RegisterRobotTools(RobotContext& robot) {
    auto& mcp = McpServer::GetInstance();
    auto& motion = robot.motion;
    auto& servos = robot.servos;
    auto& spark = robot.spark;
    auto& body = robot.body;
    auto& reflexes = robot.reflexes;

    mcp.AddTool("self.robot.play_action",
                std::string("做一个预设动作，用身体表达情绪。name 可选：") + ActionCatalog(),
                PropertyList({Property("name", kPropertyTypeString)}),
                [&motion, &reflexes](const PropertyList& properties) -> ToolResult {
                    const auto& name = properties["name"].value<std::string>();
                    std::string reason;
                    if (name == "stand") {
                        motion.StopAndStand();
                        return std::string(kStarted);
                    }
                    Motion action;
                    if (!BuildAction(name, action)) {
                        return std::unexpected("没有动作 " + name + "，可用的是：" + ActionNames());
                    }
                    if (!reflexes.CanMoveBody(reason)) {
                        return std::unexpected(reason);
                    }
                    if (!motion.Enqueue(std::move(action), 50)) {
                        return std::unexpected("动作太多，排不进队列，请稍后再试");
                    }
                    return std::string(kStarted);
                });

    mcp.AddTool("self.robot.walk",
                "走路。direction 可选 forward（前进）、backward（后退）、turn_left（左转）、"
                "turn_right（右转）；steps 是步数；speed 越大越快。",
                PropertyList({Property("direction", kPropertyTypeString),
                              Property("steps", kPropertyTypeInteger, 2, 1, 10),
                              Property("speed", kPropertyTypeInteger, 50, 1, 100)}),
                [&motion, &reflexes](const PropertyList& properties) -> ToolResult {
                    const auto& direction = properties["direction"].value<std::string>();
                    if (!IsWalkDirection(direction)) {
                        return std::unexpected("direction 只能是 forward、backward、turn_left、turn_right");
                    }
                    std::string reason;
                    if (!reflexes.CanMoveBody(reason)) {
                        return std::unexpected(reason);
                    }
                    int steps = properties["steps"].value<int>();
                    int speed = properties["speed"].value<int>();
                    if (!motion.Enqueue(BuildWalk(direction, steps), speed)) {
                        return std::unexpected("动作太多，排不进队列，请稍后再试");
                    }
                    return std::string(kStarted);
                });

    mcp.AddTool("self.robot.get_sensors",
                "读取自己的身体状态（是不是被拿在手里、有没有摔倒）和环境传感器（温度℃、湿度%、光照、接近，"
                "环境数据需要星火一号）。问到房间温度、湿度、亮不亮，或者想知道自己现在什么姿态时用。",
                PropertyList(), [&spark, &body](const PropertyList&) -> ToolResult {
                    cJSON* json = cJSON_CreateObject();

                    auto state = body.GetState();
                    cJSON* body_json = cJSON_AddObjectToObject(json, "body");
                    if (state.available) {
                        const char* posture = state.posture == BodySense::Posture::kHeld     ? "被拿在手里"
                                              : state.posture == BodySense::Posture::kFallen ? "摔倒了"
                                                                                              : "站在桌上";
                        cJSON_AddStringToObject(body_json, "posture", posture);
                        cJSON_AddNumberToObject(body_json, "tilt_deg", static_cast<int>(state.tilt_deg));
                    } else {
                        cJSON_AddStringToObject(body_json, "posture", "不知道（没有装姿态传感器）");
                    }

                    spark_sensor_t sensor;
                    uint32_t age_ms = 0;
                    if (!spark.IsOnline() || !spark.GetSensor(sensor, age_ms)) {
                        cJSON_AddStringToObject(json, "environment", "传感器暂不可用（星火一号没有连接）");
                    } else {
                        // 星火的俯仰、横滚是它自己在底座里的姿态，对机器狗没意义，不给大模型
                        cJSON* env = cJSON_AddObjectToObject(json, "environment");
                        cJSON_AddNumberToObject(env, "temperature_c", sensor.temperature / 10.0);
                        cJSON_AddNumberToObject(env, "humidity_percent", sensor.humidity / 10.0);
                        cJSON_AddNumberToObject(env, "light", sensor.light);
                        cJSON_AddNumberToObject(env, "proximity", sensor.proximity);
                        cJSON_AddNumberToObject(env, "age_ms", age_ms);
                    }
                    return json;
                });

    mcp.AddTool("self.robot.ir_send",
                "让红外发射器发一个遥控码，用来控制电视、空调等。code 格式是 协议:十六进制码值，"
                "例如 NEC:00FF30CF，目前只支持 NEC。",
                PropertyList({Property("code", kPropertyTypeString)}),
                [&spark](const PropertyList& properties) -> ToolResult {
                    spark_ir_t ir;
                    if (!spark_ir_parse(properties["code"].value<std::string>().c_str(), &ir)) {
                        return std::unexpected("code 格式不对，应该像 NEC:00FF30CF");
                    }
                    if (!spark.IsOnline()) {
                        return std::string("星火一号没有连接，发不了红外");
                    }
                    if (!spark.SendIr(ir)) {
                        return std::unexpected("发送失败（MQTT 没连上）");
                    }
                    return std::string("已发送");
                });

    // 以下只给用户（调试、校准）用，大模型看不到
    mcp.AddUserOnlyTool("self.robot.move_servo",
                        "单独转一个舵机。id 1~4：1 左前腿、2 右前腿、3 左后腿、4 右后腿；"
                        "angle 是逻辑角，会按限位截断。",
                        PropertyList({Property("id", kPropertyTypeInteger, 1, ServoDriver::kCount),
                                      Property("angle", kPropertyTypeInteger, -90, 90),
                                      Property("speed", kPropertyTypeInteger, 50, 1, 100)}),
                        [&motion, &servos](const PropertyList& properties) -> ToolResult {
                            int index = properties["id"].value<int>() - 1;
                            int angle = static_cast<int>(
                                servos.Clamp(index, properties["angle"].value<int>()));
                            if (!motion.Enqueue(BuildSingleServo(index, angle),
                                                properties["speed"].value<int>())) {
                                return std::unexpected("动作太多，排不进队列，请稍后再试");
                            }
                            return "舵机 " + std::to_string(index + 1) + " 转到 " +
                                   std::to_string(angle) + "°";
                        });

    mcp.AddUserOnlyTool("self.robot.set_trim",
                        "设置一个舵机的校准偏移并保存，id 1~4，trim 单位度。",
                        PropertyList({Property("id", kPropertyTypeInteger, 1, ServoDriver::kCount),
                                      Property("trim", kPropertyTypeInteger, -ServoDriver::kTrimLimit,
                                               ServoDriver::kTrimLimit)}),
                        [&servos](const PropertyList& properties) -> ToolResult {
                            int index = properties["id"].value<int>() - 1;
                            int trim = servos.SetTrim(index, properties["trim"].value<int>());
                            return "舵机 " + std::to_string(index + 1) + " 偏移已保存为 " +
                                   std::to_string(trim) + "°";
                        });

    mcp.AddUserOnlyTool("self.robot.get_trims", "读取 4 个舵机的校准偏移和当前逻辑角。",
                        PropertyList(), [&servos](const PropertyList&) -> ToolResult {
                            cJSON* json = cJSON_CreateArray();
                            for (int i = 0; i < ServoDriver::kCount; i++) {
                                cJSON* item = cJSON_CreateObject();
                                cJSON_AddNumberToObject(item, "id", i + 1);
                                cJSON_AddNumberToObject(item, "trim", servos.Trim(i));
                                cJSON_AddNumberToObject(item, "angle", servos.Get(i));
                                cJSON_AddItemToArray(json, item);
                            }
                            return json;
                        });

    mcp.AddUserOnlyTool("self.robot.calibrate_imu",
                        "把机器狗放平站好、别动，再调用：把当前姿态存为“立正”，之后按它判断倾斜和摔倒。",
                        PropertyList(), [&body](const PropertyList&) -> ToolResult {
                            std::string message;
                            if (!body.Calibrate(message)) {
                                return std::unexpected(message);
                            }
                            return message;
                        });
}
