#ifndef ROBOT_TOOLS_H
#define ROBOT_TOOLS_H

#include "body_sense.h"
#include "motion_engine.h"
#include "reflexes.h"
#include "servo_driver.h"
#include "spark_link.h"

struct RobotContext {
    MotionEngine& motion;
    ServoDriver& servos;
    SparkLink& spark;
    BodySense& body;
    Reflexes& reflexes;
};

// 注册 self.robot.* 工具（方案第五节）。move_servo、set_trim、get_trims、calibrate_imu 是 user-only，不给大模型看。
void RegisterRobotTools(RobotContext& robot);

#endif  // ROBOT_TOOLS_H
