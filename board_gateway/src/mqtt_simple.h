#ifndef MQTT_SIMPLE_H
#define MQTT_SIMPLE_H

/* MQTT 3.1.1 学习版：只实现项目需要的 CONNECT、SUBSCRIBE、QoS0 发布、
 * QoS1 消息接收和 PUBACK；完整工业产品建议换为 libmosquitto。 */
int mqtt_connect_ipv4(const char *ip, int port, const char *client_id,
                      const char *username, const char *password);
int mqtt_subscribe(int fd, const char *topic);
int mqtt_publish_qos0(int fd, const char *topic, const char *message);
int mqtt_ping(int fd);

/* 处理 Broker 发来的一条消息：收到 PUBLISH 时调用 callback。
 * 超时且无数据返回 0；收到并处理返回 1；错误/断线返回 -1。 */
typedef void (*mqtt_message_callback)(const char *topic, const char *payload, void *ctx);
int mqtt_poll_one(int fd, int timeout_ms, mqtt_message_callback cb, void *ctx);

#endif
