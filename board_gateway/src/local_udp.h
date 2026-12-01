#ifndef LOCAL_UDP_H
#define LOCAL_UDP_H

/* 将一条 JSON 消息发送给本机 Qt 界面。返回 0 表示 UDP 发送成功。 */
int local_udp_send(const char *json);

#endif
