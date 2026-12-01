/*
 * V3.2：I.MX6ULL 工业网关：RS485 -> SQLite -> Qt/UDP + MQTT 服务器确认补传。
 * 学习重点：SQLite 状态机、网络重连、MQTT 的应用层 ACK。
 *
 * 注意：进程只有一个（单线程），方便理解。网络操作有超时，暂不能保证
 * 每 2 秒绝对准时采样。后续产品化应把采集/网络拆成独立线程。
 */
#define _POSIX_C_SOURCE 200809L
#include "sensor_modbus.h"
#include "mqtt_simple.h"
#include "local_udp.h"
#include "storage_sqlite.h"
#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

struct config {
    char broker_ip[64];
    char mqtt_user[64];
    char mqtt_password[128];
    char client_id[64];
    char topic[128];
    char serial_device[128];
    char db_path[256];
    int broker_port;
    int interval_sec;
};

typedef struct {
    Storage *db;
    const char *device_id;
    const char *ack_topic;
    int64_t in_flight_id; /* 当前已经发出、但还没有收到 stored ACK 的记录 */
} AckContext;

static volatile sig_atomic_t running = 1;
static void stop_program(int sig) { (void)sig; running = 0; }

/* monotonic 时钟不受人工校时影响，用于超时和周期计算。 */
static int64_t tick_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void trim(char *s)
{
    size_t n = strlen(s);
    while (n && (s[n-1] == '\n' || s[n-1] == '\r' || s[n-1] == ' '))
        s[--n] = 0;
}

static int load_config(const char *file, struct config *cfg)
{
    FILE *fp = fopen(file, "r");
    if (!fp) { perror("open config"); return -1; }
    memset(cfg, 0, sizeof(*cfg));
    cfg->broker_port = 1883;
    cfg->interval_sec = 2;
    strcpy(cfg->serial_device, "/dev/ttymxc2");
    strcpy(cfg->db_path, "/home/project/data/gateway.db");
    char line[300];
    while (fgets(line, sizeof(line), fp)) {
        char *key = line;
        while (*key == ' ' || *key == '\t') key++;
        if (*key == '#' || *key == '\n' || *key == 0) continue;
        char *sep = strchr(key, '=');
        if (!sep) continue;
        *sep++ = 0;
        trim(key);
        while (*sep == ' ' || *sep == '\t') sep++;
        trim(sep);
#define SETFIELD(k, field) if (strcmp(key, k) == 0) { \
        snprintf(cfg->field, sizeof(cfg->field), "%s", sep); }
        SETFIELD("broker_ip", broker_ip)
        else SETFIELD("mqtt_user", mqtt_user)
        else SETFIELD("mqtt_password", mqtt_password)
        else SETFIELD("client_id", client_id)
        else SETFIELD("topic", topic)
        else SETFIELD("serial_device", serial_device)
        else SETFIELD("db_path", db_path)
        else if (strcmp(key,"broker_port") == 0) cfg->broker_port = atoi(sep);
        else if (strcmp(key,"interval_sec") == 0) cfg->interval_sec = atoi(sep);
#undef SETFIELD
    }
    fclose(fp);
    if (!cfg->broker_ip[0] || !cfg->mqtt_user[0] || !cfg->mqtt_password[0] ||
        !cfg->client_id[0] || !cfg->topic[0] || cfg->broker_port < 1 ||
        cfg->broker_port > 65535 || cfg->interval_sec < 1 || cfg->interval_sec > 60)
        return -1;
    return 0;
}

/* 找 JSON 中的 key，允许服务器使用空格缩进，但只解析我们约定的字段。
 * 不把它当作通用 JSON 解析器：这是为了便于学习协议流程。 */
static const char *json_value(const char *json, const char *key)
{
    char pattern[80];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *pos = strstr(json, pattern);
    if (!pos) return NULL;
    pos += strlen(pattern);
    while (*pos == ' ' || *pos == '\t') pos++;
    if (*pos++ != ':') return NULL;
    while (*pos == ' ' || *pos == '\t') pos++;
    return pos;
}

static int json_string(const char *json, const char *key, char *out, size_t size)
{
    const char *v = json_value(json, key);
    if (!v || *v++ != '"') return -1;
    const char *end = strchr(v, '"');
    if (!end || (size_t)(end - v) >= size) return -1;
    memcpy(out, v, (size_t)(end - v));
    out[end - v] = 0;
    return 0;
}

static int json_seq(const char *json, int64_t *value)
{
    const char *v = json_value(json, "seq");
    if (!v || *v < '0' || *v > '9') return -1;
    errno = 0;
    char *end = NULL;
    long long n = strtoll(v, &end, 10);
    if (errno || n <= 0 || !end || (*end != ',' && *end != '}' && *end != ' '))
        return -1;
    *value = (int64_t)n;
    return 0;
}

/* 当 MQTT Broker 转发 ACK 时执行（不是直接从 Python 发 TCP 到板子）。 */
static void handle_ack(const char *topic, const char *payload, void *ctxptr)
{
    AckContext *ctx = (AckContext *)ctxptr;
    if (strcmp(topic, ctx->ack_topic) != 0) return;
    char device[65], status[32];
    int64_t seq = 0;
    if (json_string(payload, "device_id", device, sizeof(device)) != 0 ||
        json_string(payload, "status", status, sizeof(status)) != 0 ||
        json_seq(payload, &seq) != 0) return;

    /* 只有服务器明确回复 stored，且匹配目前等待的记录才更新数据库。 */
    if (strcmp(device, ctx->device_id) || strcmp(status, "stored") ||
        seq != ctx->in_flight_id) return;

    int rc = storage_mark_uploaded(ctx->db, device, seq);
    if (rc == 1) {
        printf("[ACK] 服务器已入库 id=%" PRId64 ", uploaded=1\n", seq);
        ctx->in_flight_id = 0;
    } else if (rc == 0) {
        /* 记录可能之前已经确认，重新拉取下一个待上传记录。 */
        ctx->in_flight_id = 0;
    } else {
        fprintf(stderr, "ACK received but SQLite update failed: id=%" PRId64 "\n",seq);
    }
}

/* 单次读取 RS485 -> 本地落库 -> Qt 发送。
 * MQTT 发送由下面的补传模块统一负责，避免新老数据走两套不一致逻辑。 */
static void collect_sample(Storage *db, int sensor_fd,
                           const struct config *cfg, int demo, int64_t *demo_seq)
{
    float temperature = 0, humidity = 0;
    int rc = 0;
    if (demo) {
        temperature = 24.0f + (*demo_seq % 15) * 0.1f;
        humidity = 40.0f + (*demo_seq % 20) * 0.1f;
        (*demo_seq)++;
    } else {
        rc = sensor_read(sensor_fd, &temperature, &humidity);
    }
    if (rc != 0) {
        fprintf(stderr, "Modbus read timeout/CRC error; skip this sample.\n");
        return;
    }
    int64_t id = storage_save(db, cfg->client_id, temperature, humidity);
    if (id <= 0) {
        fprintf(stderr, "SQLite insert failed; sample not uploaded.\n");
        return;
    }
    printf("[SQLite] 已保存 id=%" PRId64 " 温度=%.1f 湿度=%.1f\n",
           id, temperature, humidity);
    char json[256];
    snprintf(json, sizeof(json),
             "{\"device_id\":\"%s\",\"temperature\":%.1f,"
             "\"humidity\":%.1f,\"seq\":%" PRId64 "}",
             cfg->client_id, temperature, humidity, id);
    if (local_udp_send(json) != 0) perror("Qt local UDP");
}

/* 发送最旧的待确认记录。必须包含原始采样时间 ts_utc。 */
static int send_oldest_pending(int mqtt_fd, const struct config *cfg,
                               Storage *db, AckContext *ack)
{
    PendingSample sample;
    int rc = storage_next_pending(db, &sample);
    if (rc <= 0) return rc; /* 0 表示全部同步完成；-1 表示数据库错误 */
    char json[512];
    snprintf(json, sizeof(json),
             "{\"device_id\":\"%s\",\"temperature\":%.1f,"
             "\"humidity\":%.1f,\"seq\":%" PRId64 ","
             "\"ts_utc\":\"%s\"}",
             sample.device_id, sample.temperature, sample.humidity,
             sample.id, sample.ts_utc);
    if (mqtt_publish_qos0(mqtt_fd, cfg->topic, json) != 0) return -1;
    ack->in_flight_id = sample.id;
    printf("[MQTT] 发送/补传 id=%" PRId64 "（等待服务器 ACK）\n", sample.id);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "Usage: %s gateway.conf [--demo]\n", argv[0]);
        return 1;
    }
    int demo = argc == 3 && strcmp(argv[2], "--demo") == 0;
    if (argc == 3 && !demo) return 1;

    struct config cfg;
    if (load_config(argv[1], &cfg) != 0) {
        fprintf(stderr, "gateway.conf 配置无效\n");
        return 1;
    }
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, stop_program);
    signal(SIGTERM, stop_program);
    setbuf(stdout, NULL);

    int sensor_fd = -1;
    if (!demo) {
        sensor_fd = sensor_open(cfg.serial_device);
        if (sensor_fd < 0) return 1;
    }
    Storage db;
    if (storage_open(&db, cfg.db_path) != 0) {
        if (sensor_fd >= 0) close(sensor_fd);
        return 1;
    }
    char ack_topic[180];
    /* 和 Ubuntu server.py 的 factory/gateway01/ack 完全一致。 */
    snprintf(ack_topic, sizeof(ack_topic), "factory/gateway01/ack");
    AckContext ack = {&db, cfg.client_id, ack_topic, 0};
    int mqtt_fd = -1;
    int64_t retry_connect_ms = 0;
    int64_t next_sample_ms = tick_ms();
    int64_t next_send_ms = 0;
    int64_t last_tx_ms = tick_ms();
    int64_t demo_seq = 0;
    puts("Gateway V3.2: SQLite + MQTT ACK + offline replay. Ctrl+C to stop.");

    while (running) {
        int64_t now = tick_ms();

        /* 先保证本地采集：不以联网成功作为采集的前提。 */
        if (now >= next_sample_ms) {
            collect_sample(&db, sensor_fd, &cfg, demo, &demo_seq);
            next_sample_ms = tick_ms() + (int64_t)cfg.interval_sec * 1000;
        }

        /* 断线后不反复高速连接；每隔 5 秒尝试一次。 */
        now = tick_ms();
        if (mqtt_fd < 0 && now >= retry_connect_ms) {
            mqtt_fd = mqtt_connect_ipv4(cfg.broker_ip, cfg.broker_port,
                                        cfg.client_id, cfg.mqtt_user,
                                        cfg.mqtt_password);
            if (mqtt_fd >= 0 && mqtt_subscribe(mqtt_fd, ack_topic) == 0) {
                puts("[MQTT] 已连接，并订阅服务器 ACK");
                ack.in_flight_id = 0;
                next_send_ms = 0;
                last_tx_ms = tick_ms();
            } else {
                if (mqtt_fd >= 0) close(mqtt_fd);
                mqtt_fd = -1;
                retry_connect_ms = tick_ms() + 5000;
                puts("[MQTT] 离线，SQLite 继续保存；5 秒后重连");
            }
        }

        if (mqtt_fd >= 0) {
            /* 每轮读一条消息。成功接收 stored ACK 会清空 in_flight_id。 */
            int64_t waiting_before = ack.in_flight_id;
            int polled = mqtt_poll_one(mqtt_fd, 100, handle_ack, &ack);
            /* 收到 ACK 后无需等 3 秒，立即补传下一条旧记录。 */
            if (waiting_before > 0 && ack.in_flight_id == 0)
                next_send_ms = 0;
            if (polled < 0) {
                puts("[MQTT] 连接断开，保留 SQLite 待确认数据");
                close(mqtt_fd);
                mqtt_fd = -1;
                ack.in_flight_id = 0;
                retry_connect_ms = tick_ms() + 5000;
                continue;
            }
            now = tick_ms();
            /* 一次只等一条记录 ACK；3 秒无确认就重发。
             * ACK 到达后立即发下一条，补传速度可以明显快于采集速度。 */
            if (now >= next_send_ms) {
                int rc = send_oldest_pending(mqtt_fd, &cfg, &db, &ack);
                if (rc < 0) {
                    puts("[MQTT/SQLite] 上传失败，稍后重试");
                    close(mqtt_fd);
                    mqtt_fd = -1;
                    retry_connect_ms = tick_ms() + 5000;
                } else {
                    next_send_ms = tick_ms() + (rc > 0 ? 3000 : 1000);
                    if (rc > 0) last_tx_ms = tick_ms();
                }
            }
            /* 没有上行消息时仍要定期 PINGREQ，避免 Broker 清除空闲连接。 */
            if (mqtt_fd >= 0 && tick_ms() - last_tx_ms > 20000) {
                if (mqtt_ping(mqtt_fd) != 0) {
                    close(mqtt_fd);
                    mqtt_fd = -1;
                    retry_connect_ms = tick_ms() + 5000;
                } else {
                    last_tx_ms = tick_ms();
                }
            }
        } else {
            /* 不占满 CPU；本地采集下次按计时器再进行。 */
            struct timespec pause_time = {0, 100000000L};
            nanosleep(&pause_time, NULL);
        }
    }
    if (mqtt_fd >= 0) close(mqtt_fd);
    if (sensor_fd >= 0) close(sensor_fd);
    storage_close(&db);
    puts("Gateway V3.2 stopped.");
    return 0;
}
