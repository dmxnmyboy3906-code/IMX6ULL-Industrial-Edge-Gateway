#include "sensor_modbus.h"
#include <stdint.h>
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <termios.h>

/* 来自你已经在开发板验证成功的 modbus_test.c 请求帧 */
static const unsigned char request[8] = {
    0x01, 0x03, 0x00, 0x00, 0x00, 0x02, 0xC4, 0x0B
};

static uint16_t modbus_crc(const unsigned char *buf, int len)
{
    uint16_t crc = 0xFFFF;
    for (int i = 0; i < len; i++) {
        crc ^= buf[i];
        for (int j = 0; j < 8; j++)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xA001 : 0);
    }
    return crc;
}

int sensor_open(const char *device)
{
    struct termios tty;
    int fd = open(device, O_RDWR | O_NOCTTY);
    if (fd < 0) {
        perror("sensor open");
        return -1;
    }
    if (tcgetattr(fd, &tty) != 0) {
        perror("tcgetattr");
        close(fd);
        return -1;
    }
    cfmakeraw(&tty);
    cfsetispeed(&tty, B9600);
    cfsetospeed(&tty, B9600);
    tty.c_cflag &= ~(PARENB | CSTOPB | CSIZE);
    tty.c_cflag |= CS8 | CLOCAL | CREAD;
    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 10;  /* 最多等待 1 秒/次 read */
    if (tcsetattr(fd, TCSANOW, &tty) != 0) {
        perror("tcsetattr");
        close(fd);
        return -1;
    }
    return fd;
}

/* 成功返回 0；超时、帧头不符或 CRC 错误返回 -1 */
int sensor_read(int fd, float *temperature, float *humidity)
{
    unsigned char response[9] = {0};
    tcflush(fd, TCIFLUSH);
    if (write(fd, request, sizeof(request)) != (ssize_t)sizeof(request))
        return -1;
    tcdrain(fd);

    int got = 0;
    while (got < (int)sizeof(response)) {
        int n = read(fd, response + got, sizeof(response) - (size_t)got);
        if (n <= 0)
            break;
        got += n;
    }
    if (got != 9 || response[0] != 1 || response[1] != 3 || response[2] != 4)
        return -1;

    uint16_t crc = modbus_crc(response, 7);
    uint16_t received_crc = (uint16_t)(response[7] | (response[8] << 8));
    if (crc != received_crc)
        return -1;

    uint16_t raw_humidity = (uint16_t)((response[3] << 8) | response[4]);
    int16_t raw_temperature = (int16_t)((response[5] << 8) | response[6]);
    *humidity = raw_humidity / 10.0f;
    *temperature = raw_temperature / 10.0f;
    return 0;
}
