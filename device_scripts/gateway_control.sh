#!/bin/sh
# I.MX6ULL 采集服务控制脚本：只管理 edge_gateway_v32
# 使用方法: sh /home/project/gateway_control.sh start|stop|restart|status

HOME_DIR=/home/project
APP="$HOME_DIR/edge_gateway_v32"
CONF="$HOME_DIR/gateway.conf"
LOG=/tmp/edge_gateway_v32.log

# 精确判断进程：读取 /proc/PID/exe 链接，避免 ps|grep 匹配到无关进程。
find_gateway_pids() {
    for entry in /proc/[0-9]*; do
        [ -d "$entry" ] || continue
        realexe=$(readlink "$entry/exe" 2>/dev/null) || continue
        case "$realexe" in
            "$APP"|"$APP (deleted)") echo "${entry##*/}" ;;
        esac
    done
}

start_gateway() {
    if [ -n "$(find_gateway_pids)" ]; then
        echo '采集服务已经在运行，不重复启动'
        return 0
    fi
    [ -x "$APP" ] || { echo "找不到可执行程序：$APP"; return 1; }
    [ -f "$CONF" ] || { echo "找不到配置文件：$CONF"; return 1; }
    cd "$HOME_DIR" || return 1
    # 脱离终端标准输入，标准输出和错误重定向到日志。
    "$APP" "$CONF" >> "$LOG" 2>&1 </dev/null &
    pid=$!
    sleep 1
    if kill -0 "$pid" 2>/dev/null; then
        echo "采集服务已启动，PID=$pid"
        return 0
    fi
    echo '采集服务启动失败，请查看 /tmp/edge_gateway_v32.log'
    return 1
}

stop_gateway() {
    pids=$(find_gateway_pids)
    if [ -z "$pids" ]; then
        echo '采集服务本来就已停止'
        return 0
    fi
    # 正常发送 SIGTERM，让网关有机会关闭串口和 SQLite。
    for pid in $pids; do
        kill -TERM "$pid" 2>/dev/null || true
    done
    n=0
    while [ "$n" -lt 5 ]; do
        [ -z "$(find_gateway_pids)" ] && { echo '采集服务已停止'; return 0; }
        sleep 1
        n=$((n + 1))
    done
    echo '采集服务未能正常退出；请通过 MobaXterm 检查，暂不强制杀死'
    return 1
}

case "$1" in
    start) start_gateway ;;
    stop) stop_gateway ;;
    restart) stop_gateway && start_gateway ;;
    status) if [ -n "$(find_gateway_pids)" ]; then echo running; else echo stopped; fi ;;
    *) echo '用法: gateway_control.sh start|stop|restart|status'; exit 2 ;;
esac
