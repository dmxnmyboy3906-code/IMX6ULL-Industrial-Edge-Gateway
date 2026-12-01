#ifndef SENSOR_MODBUS_H
#define SENSOR_MODBUS_H

int sensor_open(const char *device);
int sensor_read(int fd, float *temperature, float *humidity);

#endif
