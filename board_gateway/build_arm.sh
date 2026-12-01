#!/bin/sh
# 先 source ARM SDK，再运行此脚本。
set -eu

if [ -z "${CC:-}" ]; then
    echo 'ERROR: 未检测到交叉编译器 CC。请先 source 正点原子 Qt/Poky SDK 环境。' >&2
    exit 1
fi
if [ ! -f arm-lib/libsqlite3.so.0.8.6 ]; then
    echo 'ERROR: 缺少 ARM SQLite 库。先从开发板 SCP /usr/lib/libsqlite3.so.0.8.6 到 arm-lib/' >&2
    exit 1
fi
ln -sfn libsqlite3.so.0.8.6 arm-lib/libsqlite3.so
make CC="$CC" CFLAGS="${CFLAGS:-}" LDFLAGS="${LDFLAGS:-}"
echo 'ARM build finished. Run: file edge_gateway_v32'
