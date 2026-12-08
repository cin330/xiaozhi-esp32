/*
 * 星火一号 ⇄ ESP32 的 MQTT 主题和消息格式（方案第六节）
 *
 * 主副本在仓库的 shared/spark_proto.h；固件板型目录和星火工程各放一份拷贝，改动时三处一起改。
 *
 * 两边都连局域网里同一个 MQTT broker，QoS 0，消息都是 UTF-8 文本：
 *
 *   主题                     方向      内容
 *   robotdog/spark/sensor    星火 →    每 SPARK_SENSOR_MS 一次，JSON，见 spark_sensor_to_json
 *   robotdog/spark/event     星火 →    JSON：{"event":"approach"}、{"event":"ir_recv","code":"NEC:00FF30CF"}
 *   robotdog/spark/status    星火 →    保留消息："online"（连上 broker 时发）/"offline"（遗嘱，星火掉线后 broker 代发）
 *   robotdog/spark/ir_send   → 星火    红外码文本，和 MCP 工具 ir_send 的 code 一样，例如 NEC:00FF30CF
 *
 * ESP32 超过 SPARK_OFFLINE_MS 没收到星火的消息、或收到 "offline"，就当星火离线。
 */
#ifndef SPARK_PROTO_H
#define SPARK_PROTO_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SPARK_TOPIC_SENSOR "robotdog/spark/sensor"
#define SPARK_TOPIC_EVENT "robotdog/spark/event"
#define SPARK_TOPIC_STATUS "robotdog/spark/status"
#define SPARK_TOPIC_IR_SEND "robotdog/spark/ir_send"

#define SPARK_STATUS_ONLINE "online"
#define SPARK_STATUS_OFFLINE "offline"

#define SPARK_EVT_APPROACH "approach" /* 有人靠近 */
#define SPARK_EVT_IR_RECV "ir_recv"   /* 收到红外码，带 code */

#define SPARK_SENSOR_MS 1000
#define SPARK_OFFLINE_MS 3000

typedef struct {
    int16_t temperature; /* ×0.1℃ */
    uint16_t humidity;   /* ×0.1% */
    uint16_t light;      /* lux */
    uint16_t proximity;  /* 0～1023，越近越大 */
    int16_t pitch;       /* ×0.1°，星火自己的姿态 */
    int16_t roll;        /* ×0.1° */
} spark_sensor_t;

enum {
    SPARK_IR_NEC = 1, /* 先只支持 NEC */
};

typedef struct {
    uint8_t protocol; /* SPARK_IR_* */
    uint32_t code;
} spark_ir_t;

/* 把 ×0.1 的整数写成一位小数，-5 → "-0.5" */
static inline int spark_format_x10(char* out, size_t size, int value) {
    unsigned int abs_value = value < 0 ? (unsigned int)(-value) : (unsigned int)value;
    return snprintf(out, size, "%s%u.%u", value < 0 ? "-" : "", abs_value / 10, abs_value % 10);
}

/* 传感器 JSON：{"temperature":23.5,"humidity":41.0,"light":320,"proximity":12,"pitch":-1.5,"roll":3.0}
 * 单位 ℃、%、lux、0～1023、°。返回写入的长度，空间不够返回 0 */
static inline size_t spark_sensor_to_json(const spark_sensor_t* s, char* out, size_t size) {
    char t[12], h[12], p[12], r[12];
    spark_format_x10(t, sizeof(t), s->temperature);
    spark_format_x10(h, sizeof(h), s->humidity);
    spark_format_x10(p, sizeof(p), s->pitch);
    spark_format_x10(r, sizeof(r), s->roll);
    int n = snprintf(out, size, "{\"temperature\":%s,\"humidity\":%s,\"light\":%u,\"proximity\":%u,\"pitch\":%s,\"roll\":%s}",
                     t, h, (unsigned int)s->light, (unsigned int)s->proximity, p, r);
    return (n > 0 && (size_t)n < size) ? (size_t)n : 0;
}

/* "NEC:00FF30CF"（协议名不分大小写，码值 1～8 位十六进制）→ 协议号和码值；格式不对返回 0 */
static inline int spark_ir_parse(const char* text, spark_ir_t* out) {
    if (!((text[0] == 'N' || text[0] == 'n') && (text[1] == 'E' || text[1] == 'e') &&
          (text[2] == 'C' || text[2] == 'c') && text[3] == ':')) {
        return 0;
    }
    uint32_t code = 0;
    int digits = 0;
    for (const char* c = text + 4; *c != '\0'; c++, digits++) {
        int v;
        if (*c >= '0' && *c <= '9') {
            v = *c - '0';
        } else if (*c >= 'a' && *c <= 'f') {
            v = *c - 'a' + 10;
        } else if (*c >= 'A' && *c <= 'F') {
            v = *c - 'A' + 10;
        } else {
            return 0;
        }
        if (digits >= 8) {
            return 0;
        }
        code = (code << 4) | (uint32_t)v;
    }
    if (digits == 0) {
        return 0;
    }
    out->protocol = SPARK_IR_NEC;
    out->code = code;
    return 1;
}

/* 协议号和码值 → "NEC:00FF30CF"；协议不认识或空间不够返回 0 */
static inline size_t spark_ir_format(const spark_ir_t* ir, char* out, size_t size) {
    if (ir->protocol != SPARK_IR_NEC) {
        return 0;
    }
    int n = snprintf(out, size, "NEC:%08lX", (unsigned long)ir->code);
    return (n > 0 && (size_t)n < size) ? (size_t)n : 0;
}

#ifdef __cplusplus
}
#endif

#endif /* SPARK_PROTO_H */
