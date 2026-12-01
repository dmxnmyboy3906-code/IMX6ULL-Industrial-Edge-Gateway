# 正点原子 I.MX6ULL Qt 5.12.9 / 1024x600 LinuxFB
# 一套程序三个页面：温湿度、CPU/内存/温度、OV5640 V4L2 摄像头。
QT += core gui widgets network
CONFIG += c++11
TEMPLATE = app
TARGET = edge_hmi_v4_control
SOURCES += main.cpp mainwindow.cpp dashboard.cpp systempage.cpp camerapage.cpp cameraworker.cpp
HEADERS += mainwindow.h dashboard.h systempage.h camerapage.h cameraworker.h
