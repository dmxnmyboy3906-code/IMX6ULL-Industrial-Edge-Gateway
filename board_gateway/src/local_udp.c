#include "local_udp.h"
#include <arpa/inet.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/*
 * 本地 UDP 是一种轻量 IPC（进程间通信）方式。
 * 127.0.0.1 代表开发板自己，不经过 Ubuntu 或外部网线。
 * 5678 是我们约定给 Qt 监听的端口。
 */
int local_udp_send(const char *json)
{
    static int fd = -1;  /* 第一次调用时创建，后续重复使用 */
    if (fd < 0)
        fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -1;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(5678);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    size_t len = strlen(json);
    ssize_t n = sendto(fd, json, len, 0,
                       (struct sockaddr *)&addr, sizeof(addr));
    return n == (ssize_t)len ? 0 : -1;
}
