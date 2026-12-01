# V4.2 联调检查清单

测试以实际设备为准，不要求每个人的传感器设备节点、IP 或相机格式都和示例一样。

## 启动前

- [ ] 开发板 `eth0` 与 Ubuntu 网络连通，双方时间已校准。
- [ ] RS485 传感器接线、地址 1、9600-8N1 与实际设备一致。
- [ ] 旧网关进程已停止，避免两个程序抢占 `/dev/ttymxc2`。
- [ ] 旧 Qt 界面和原厂摄像头预览已停止，避免竞争 framebuffer / `/dev/video1`。
- [ ] Ubuntu MySQL、Mosquitto 已运行；新 `mqtt_ingest.py` 与旧 `server.py` **不能同时发 ACK**。

> 开发板的 `ps` 有可能截断长进程名，`edge_gateway_v32` 会显示为 `edge_gateway_v3`。用 `ps | grep edge` 或 `sh /home/project/gateway_control.sh status` 检查，不要只用完整名称 grep。

## LCD 触摸控制

1. MobaXterm 手动运行 `QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0 ./edge_hmi_v4_control`，界面能正常响应触摸。
2. 初始没有网关时显示「已停止」，「启动」可点击。
3. 点击启动后，板端 SQLite 最新 ID 增加，LCD 温湿度更新。
4. 点击停止后，网关退出，SQLite 不再增加新采集记录；LCD 的 CPU/相机页面仍可用。
5. 点击重启采集，能够正常恢复；**停止状态下重启键为灰色是预期按钮逻辑**。

## 本地存储与远程入库

板端执行：

```bash
sh /home/project/gateway_control.sh status
sqlite3 /home/project/data/gateway.db "SELECT MAX(id) FROM sensor_data;"
sqlite3 /home/project/data/gateway.db "SELECT uploaded,COUNT(*) FROM sensor_data GROUP BY uploaded;"
```

Ubuntu 执行：

```bash
sudo mysql -e "SELECT COUNT(*) AS total,MAX(seq) AS latest_seq FROM edge_gateway.readings;"
```

- [ ] 采集持续运行时板端 `MAX(id)` 增加。
- [ ] 网络正常且入库进程工作时，MySQL 新记录持续增加。
- [ ] 断网时板端 SQLite 继续保存，`uploaded=0` 增多；恢复后逐步补传并确认。
- [ ] `(device_id,seq)` 不重复入库，且 UTC 采集时间在页面被正确转成北京时间。

## 摄像头与网页

- [ ] 摄像头节点 `/dev/video1` 能以驱动支持的格式预览，离开摄像头页能释放设备；拍照写入板端 `/home/project/photos/`。
- [ ] Ubuntu 本机 `http://127.0.0.1:5000` 能访问，Windows 能打开 Ubuntu IP 对应的 5000 端口。
- [ ] 网页的实时值和 LCD 大致一致，允许几秒延迟。
- [ ] 设备在线状态只是根据最近入库时间**推断**，不等于独立心跳检测。

## 常见问题

- **Qt 启动后终端不能输入命令**：它在前台运行；可用 `QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0 ./edge_hmi_v4_control > /tmp/qt_v42.log 2>&1 &` 让界面留在后台。
- **Web 打得开但数值不更新**：查询 MySQL `MAX(seq)`，检查 MQTT ingester 是否运行以及板端进程状态；浏览器每 3 秒轮询，不等于数据库每次都更新。
- **时间不是北京时间**：MySQL 原始字段为 UTC；用 `DATE_ADD(..., INTERVAL 8 HOUR)` 查询显示，别直接修改历史数据库来“调整时区”。
- **Qt 看不到摄像头**：先确认 V4L2 驱动支持的像素格式；代码请求 320×240 YUYV，硬件可能不支持，需按板端情况适配。
- **温湿度 OFFLINE**：检查采集进程、RS485 串口和本地 UDP `127.0.0.1:5678`。

不要将 MySQL、MQTT 或 Flask 端口直接暴露在公网。这个演示项目没有 Web 登录、TLS MQTT、OTA 或生产级自动恢复保证。
