#include "mqtt_simple.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <unistd.h>
#include <stdlib.h>

static int send_all(int fd, const unsigned char *buf, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, buf + sent, len - sent, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        sent += (size_t)n;
    }
    return 0;
}

static int recv_exact(int fd, unsigned char *buf, size_t len)
{
    size_t got = 0;
    while (got < len) {
        ssize_t n = recv(fd, buf + got, len - got, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        got += (size_t)n;
    }
    return 0;
}

/* MQTT 的长度字段采用 7 位可变长度编码 */
static size_t encode_length(unsigned char *out, size_t value)
{
    size_t n = 0;
    do {
        unsigned char digit = (unsigned char)(value % 128);
        value /= 128;
        if (value) digit |= 0x80;
        out[n++] = digit;
    } while (value);
    return n;
}

static size_t write_string(unsigned char *out, const char *s)
{
    size_t n = strlen(s);
    out[0] = (unsigned char)(n >> 8);
    out[1] = (unsigned char)n;
    memcpy(out + 2, s, n);
    return n + 2;
}

int mqtt_connect_ipv4(const char *ip, int port, const char *client_id,
                      const char *username, const char *password)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct timeval timeout = {5, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, ip, &addr.sin_addr) != 1) {
        close(fd);
        return -1;
    }
    /* 非阻塞 connect，避免 Broker 断线时长时间卡住采集循环 */
    int old_flags = fcntl(fd, F_GETFL, 0);
    if (old_flags < 0 || fcntl(fd, F_SETFL, old_flags | O_NONBLOCK) < 0) {
        close(fd);
        return -1;
    }
    int rc = connect(fd, (struct sockaddr *)&addr, sizeof(addr));
    if (rc < 0 && errno == EINPROGRESS) {
        fd_set wfds;
        FD_ZERO(&wfds);
        FD_SET(fd, &wfds);
        struct timeval tv = {3, 0};
        rc = select(fd + 1, NULL, &wfds, NULL, &tv);
        if (rc > 0) {
            int err = 0;
            socklen_t errlen = sizeof(err);
            if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &errlen) == 0 && err == 0)
                rc = 0;
            else
                rc = -1;
        } else {
            rc = -1;
        }
    }
    if (rc < 0 || fcntl(fd, F_SETFL, old_flags) < 0) {
        close(fd);
        return -1;
    }

    /* MQTT v3.1.1 CONNECT: MQTT/4、Clean Session、Username+Password */
    unsigned char body[512] = {0};
    size_t pos = 0;
    pos += write_string(body + pos, "MQTT");
    body[pos++] = 4;       /* Protocol Level */
    body[pos++] = 0xC2;    /* User + Password + Clean Session */
    body[pos++] = 0;
    body[pos++] = 60;      /* Keepalive: 60 s */
    pos += write_string(body + pos, client_id);
    pos += write_string(body + pos, username);
    pos += write_string(body + pos, password);

    unsigned char packet[520];
    size_t header = 0;
    packet[header++] = 0x10;
    header += encode_length(packet + header, pos);
    memcpy(packet + header, body, pos);
    if (send_all(fd, packet, header + pos) != 0) {
        close(fd);
        return -1;
    }

    unsigned char reply[4] = {0};
    if (recv_exact(fd, reply, sizeof(reply)) != 0) {
        close(fd);
        return -1;
    }
    if (reply[0] != 0x20 || reply[1] != 0x02 ||
        reply[2] != 0x00 || reply[3] != 0x00) {
        if (reply[0] == 0x20 && reply[1] == 0x02)
            fprintf(stderr, "MQTT broker refused connection, code=%u\n", reply[3]);
        close(fd);
        return -1;
    }
    return fd;
}

int mqtt_publish_qos0(int fd, const char *topic, const char *message)
{
    size_t topic_len = strlen(topic);
    size_t message_len = strlen(message);
    size_t body_len = 2 + topic_len + message_len;
    if (body_len > 1000) return -1;

    unsigned char packet[1010];
    size_t n = 0;
    packet[n++] = 0x30; /* PUBLISH QoS 0 */
    n += encode_length(packet + n, body_len);
    n += write_string(packet + n, topic);
    memcpy(packet + n, message, message_len);
    n += message_len;
    return send_all(fd, packet, n);
}

/* 发送 SUBSCRIBE：0x82 是固定头；报文标识符用于匹配 SUBACK。 */
int mqtt_subscribe(int fd, const char *topic)
{
    unsigned char body[512], packet[520];
    if (strlen(topic) > 400) return -1;
    size_t n = 0;
    body[n++] = 0x00; body[n++] = 0x01; /* packet ID = 1 */
    n += write_string(body + n, topic);
    body[n++] = 0x01;                  /* 希望以 QoS 1 接收服务器 ACK */
    size_t h = 0;
    packet[h++] = 0x82;
    h += encode_length(packet + h, n);
    memcpy(packet + h, body, n);
    if (send_all(fd, packet, h + n) != 0) return -1;

    /* 此时等待 MQTT Broker 返回 SUBACK，确认订阅是否获准。 */
    unsigned char ack[5];
    if (recv_exact(fd, ack, sizeof(ack)) != 0) return -1;
    if (ack[0] != 0x90 || ack[1] != 0x03 || ack[2] != 0 || ack[3] != 1 ||
        ack[4] > 1) return -1;
    return 0;
}

/* 心跳：在较长时间没有报文发送时通知服务器连接仍然活跃。 */
int mqtt_ping(int fd)
{
    unsigned char packet[2] = {0xC0, 0x00};
    return send_all(fd, packet, sizeof(packet));
}

/* 收取一个完整 MQTT 报文。演示版最多支持 2048 字节的固定长度缓冲区。
 * TCP 是字节流，因此不能以一次 recv() == 一条 MQTT 消息来处理。 */
static int read_packet(int fd, unsigned char *first, unsigned char *body,
                       size_t capacity, size_t *len)
{
    if (recv_exact(fd, first, 1) != 0) return -1;
    size_t remaining = 0;
    size_t factor = 1;
    for (int k = 0; k < 4; ++k) {
        unsigned char b;
        if (recv_exact(fd, &b, 1) != 0) return -1;
        remaining += (size_t)(b & 127) * factor;
        if (!(b & 128)) break;
        if (k == 3) return -1;
        factor *= 128;
    }
    if (remaining > capacity) return -1;
    if (recv_exact(fd, body, remaining) != 0) return -1;
    *len = remaining;
    return 0;
}

int mqtt_poll_one(int fd, int timeout_ms, mqtt_message_callback callback, void *ctx)
{
    fd_set readfds;
    FD_ZERO(&readfds); FD_SET(fd, &readfds);
    struct timeval tv = {timeout_ms / 1000, (timeout_ms % 1000) * 1000};
    int ready = select(fd + 1, &readfds, NULL, NULL, &tv);
    if (ready == 0) return 0;
    if (ready < 0) return errno == EINTR ? 0 : -1;

    unsigned char first = 0;
    unsigned char data[2048];
    size_t len = 0;
    if (read_packet(fd, &first, data, sizeof(data), &len) < 0) return -1;

    unsigned char kind = first >> 4;
    if (kind == 3) {  /* PUBLISH */
        if (len < 2) return -1;
        size_t topic_len = ((size_t)data[0] << 8) | data[1];
        if (topic_len == 0 || topic_len >= 256 || len < topic_len + 2) return -1;
        char topic[256];
        memcpy(topic, data + 2, topic_len);
        topic[topic_len] = '\0';
        size_t pos = 2 + topic_len;
        int qos = (first >> 1) & 3;
        unsigned short packet_id = 0;
        if (qos > 1) return -1; /* 此教学版仅接收 QoS 0/1 */
        if (qos == 1) {
            if (len - pos < 2) return -1;
            packet_id = ((unsigned short)data[pos] << 8) | data[pos + 1];
            pos += 2;
        }
        if (len - pos >= 1024) return -1;
        char payload[1024];
        memcpy(payload, data + pos, len - pos);
        payload[len - pos] = '\0';
        if (callback) callback(topic, payload, ctx);
        if (qos == 1) {
            /* Broker 按 QoS1 发来的 ACK 消息也要回 MQTT PUBACK。
             * 这个 PUBACK 属于 MQTT 协议层，和 Python 的 stored 业务 ACK 不同。 */
            unsigned char ack[4] = {0x40, 0x02,
                                    (unsigned char)(packet_id >> 8),
                                    (unsigned char)packet_id};
            if (send_all(fd, ack, sizeof(ack)) != 0) return -1;
        }
    } else if (kind == 13) { /* PINGRESP */
        if (len != 0) return -1;
    } else if (kind == 14) { /* DISCONNECT：Broker 通常直接断 TCP */
        return -1;
    }
    return 1;
}
