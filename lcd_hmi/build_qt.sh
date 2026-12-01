#!/bin/sh
set -eu
# 要在已 source Qt ARM SDK 的终端执行。
if ! command -v qmake >/dev/null 2>&1; then
  echo '找不到 qmake：先 source /opt/fsl-imx-x11/4.1.15-2.1.0/environment-setup-cortexa7hf-neon-poky-linux-gnueabi' >&2
  exit 1
fi
qmake hmi.pro
make -j2
file edge_hmi_v4_control
