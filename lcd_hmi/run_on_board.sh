#!/bin/sh
# 在 I.MX6ULL 上运行；不会启动网关，避免重复占用串口。
cd /home/project || exit 1
export QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0
exec ./edge_hmi_v4_control
