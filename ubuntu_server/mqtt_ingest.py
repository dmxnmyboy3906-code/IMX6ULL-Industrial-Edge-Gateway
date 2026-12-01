#!/usr/bin/env python3
"""V4 MQTT 接收服务（替代旧 V3.2 的 server.py，不能两者同时运行）。"""
import json
import time
import paho.mqtt.client as mqtt
from common import load_config, mysql_connect
from mysql_store import store_payload


def main():
    cfg = load_config()
    # MySQL 在 Ubuntu 本机，MQTT 服务同样运行在 Ubuntu。
    conn = mysql_connect(cfg)

    def on_connect(client, userdata, flags, reason_code, properties):
        if reason_code.is_failure:
            print("[MQTT] 连接失败:", reason_code, flush=True)
            return
        client.subscribe(cfg["mqtt"]["data_topic"], qos=1)
        print("[MQTT] 订阅成功:", cfg["mqtt"]["data_topic"], flush=True)

    def on_message(client, userdata, message):
        nonlocal conn
        try:
            # 连接断开时 mysql-connector 可以重建连接。
            if not conn.is_connected():
                conn = mysql_connect(cfg)
            device, seq, inserted = store_payload(conn, message.payload)
        except Exception as exc:
            print("[未确认] MySQL 入库失败:", exc, flush=True)
            # 不 ACK；板端 SQLite 留存 uploaded=0，稍后重试。
            return

        # 只有 MySQL INSERT + COMMIT 成功（或已存在同内容记录）才发送 ACK。
        ack = json.dumps({"device_id": device, "seq": seq, "status": "stored"})
        result = client.publish(cfg["mqtt"]["ack_topic"], ack, qos=1)
        kind = "新入库" if inserted else "重复消息已去重"
        print(f"[MySQL] {device} seq={seq} {kind}，ACK发送请求 rc={result.rc}", flush=True)

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2,
                         client_id="ubuntu_mysql_v4_service", protocol=mqtt.MQTTv311)
    client.username_pw_set(cfg["mqtt"]["user"], cfg["mqtt"]["password"])
    client.on_connect = on_connect
    client.on_message = on_message
    client.reconnect_delay_set(min_delay=1, max_delay=30)
    try:
        print("[启动] MySQL 接收服务，Ctrl+C 停止", flush=True)
        client.connect(cfg["mqtt"]["host"], cfg["mqtt"].getint("port"), keepalive=60)
        client.loop_forever()
    except KeyboardInterrupt:
        print("\n服务停止")
    finally:
        client.disconnect()
        conn.close()


if __name__ == "__main__":
    main()
