# I.MX6ULL 工业物联网边缘网关

[中文](README.md) | [English](README_EN.md)

这个项目是我用 **正点原子 I.MX6ULL 开发板**做的一套温湿度采集与远程监控系统。最初只是想把 RS485 传感器的数据读出来，后来逐步加上了本地存储、断网补传、Qt 触摸屏和 Web 页面。现在可以在开发板上操作采集服务，也能在 Windows 浏览器里查看 Ubuntu 服务器保存的历史数据。

它是一个**已经进行过开发板与局域网联调的学习项目**，不是可直接部署到公网的商业网关。

## 实现了哪些功能

- **RS485 / Modbus RTU 采集**：Linux C 通过 `/dev/ttymxc2` 读取温湿度，默认约每 2 秒一次。
- **本地 SQLite**：采集后先存到开发板 eMMC；断网时仍保留数据。
- **MQTT 可靠补传**：恢复连接后补传未确认记录；Ubuntu MySQL 成功提交后返回应用层 ACK，板端才标记 `uploaded=1`。
- **Qt 5.12.9 LCD（V4.2）**：温湿度和趋势曲线、CPU/内存/运行状态、OV5640 摄像头本地预览与 BMP 抓拍，支持触摸**启动 / 停止 / 重启采集**。
- **MySQL + Flask Web**：Windows 浏览器查看最新温湿度、历史曲线、数据量和采集记录；页面约每 3 秒更新一次。

> 我没有配置开机自启：**在开发板终端手动启动 Qt**，再通过 LCD 按钮控制采集进程。Web 目前只提供查看，左侧“设备管理 / 报警记录 / 远程控制”仍为待开发入口。

## 整体数据流

```text
RS485 温湿度传感器
        │  Modbus RTU / 9600 8N1
        ▼
I.MX6ULL: edge_gateway_v32 (Linux C)
        ├── SQLite /home/project/data/gateway.db （先落库，断网保留）
        ├── 本地 UDP 127.0.0.1:5678 ──► Qt LCD V4.2（三页面 + 触摸启停）
        └── MQTT telemetry ────────────► Ubuntu Mosquitto
                                               │
                                        mqtt_ingest.py
                                               │ COMMIT
                                               ▼
                                          MySQL readings
                                               │
                           MQTT stored ACK ◄────┘
                                   │
                           板端标记 uploaded=1

Windows 浏览器 ◄── HTTP ── Flask web_app.py ◄── 查询 MySQL
```

为什么要分成两个板端程序？采集程序单独管理串口、SQLite 和网络；Qt 只负责显示和调用固定的进程控制脚本，切换页面不会影响传感器采集。

## 项目目录

| 目录 | 内容 |
| --- | --- |
| [`board_gateway/`](board_gateway/) | Linux C 采集、Modbus RTU、SQLite、MQTT 与 ACK 补传 |
| [`lcd_hmi/`](lcd_hmi/) | Qt V4.2 LCD：监控、设备状态、摄像头、触摸启停 |
| [`device_scripts/`](device_scripts/) | `gateway_control.sh`，管理采集进程 |
| [`ubuntu_server/`](ubuntu_server/) | MQTT 接收、MySQL 存储、Flask Web、前端页面 |
| [`docs/`](docs/) | 部署步骤、测试清单和开发笔记 |

## 使用的硬件与软件

| 开发板端 | Ubuntu 服务器端 |
| --- | --- |
| 正点原子 I.MX6ULL eMMC、7 英寸 1024×600 LCD | Ubuntu（本项目使用 VMware 虚拟机） |
| RS485 温湿度传感器（Modbus RTU、从站地址 1） | Mosquitto、MySQL |
| OV5640 摄像头（设备节点按板卡实际情况确认） | Python 3、Paho MQTT、Flask |
| Linux C、SQLite、Qt 5.12.9、V4L2 | Windows Chrome / Edge 浏览器作为客户端 |

源代码使用的默认设备节点为 `/dev/ttymxc2` 和 `/dev/video1`。不同开发板或镜像可能不同。Qt 需要匹配开发板系统的 ARM/Poky Qt SDK；仓库里**不包含交叉工具链、板卡动态库和已编译可执行程序**。

## 最短启动顺序

以下示例以板端 `192.168.10.20`、Ubuntu `192.168.10.30` 为例；请按实际网络修改。

**首次部署**请先阅读 [中文部署说明](docs/DEPLOY_CN.md)，准备 MySQL、Mosquitto、Python 依赖、板端配置，并完成 ARM 交叉编译与 SCP 上传。

1. Ubuntu 启动 MySQL 和 Mosquitto：

   ```bash
   sudo systemctl start mysql mosquitto
   ```

2. Ubuntu **终端 A** 启动 MQTT → MySQL 入库：

   ```bash
   cd ubuntu_server
   source .venv/bin/activate
   python mqtt_ingest.py
   ```

3. Ubuntu **终端 B** 启动 Web：

   ```bash
   cd ubuntu_server
   source .venv/bin/activate
   python web_app.py --lan
   ```

4. MobaXterm **开发板终端**手动启动 Qt，不配置开机自启：

   ```bash
   cd /home/project
   QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0 ./edge_hmi_v4_control
   ```

   在 LCD 上点击 **「启动」** 后，`edge_gateway_v32` 才开始采集。想保留终端输入能力可在最后加 `> /tmp/qt_v42.log 2>&1 &`。

5. Windows 浏览器访问 `http://192.168.10.30:5000`（需能访问 Ubuntu 虚拟机的 IP）。

**只看历史数据？** 不启动板端也可以打开 Web。MySQL 查询示例：

```sql
SELECT seq,
       DATE_ADD(sampled_at_utc, INTERVAL 8 HOUR) AS beijing_time,
       temperature, humidity
FROM edge_gateway.readings
ORDER BY seq DESC LIMIT 10;
```

## 我怎么验证这套系统

- 在 LCD 上进行「启动 → 停止 → 再启动」，确认后台进程和传感器状态随之变化。
- 开发板 SQLite `uploaded` 标记从 `0` 更新为 `1`，Ubuntu MySQL 收到对应 `device_id + seq` 的数据。
- 拔掉开发板网线时本地继续保存；网络恢复后尝试补传，MySQL 主键避免重复入库。
- 对照 LCD 与 Web 温湿度，允许网络入库和浏览器刷新造成几秒延迟。

更多检查命令见 [联调清单](docs/ACCEPTANCE.md)。**采集时间必须正确**：开发板时钟若重启后偏移，SQLite/MySQL 会保留错误的历史时间戳。数据库统一保存 UTC，Web 转成北京时间显示。

## 运行截图

以下图片均来自 I.MX6ULL 开发板及项目实际运行环境。

### 1. Qt LCD 温湿度实时监控

通过 RS485 读取温湿度传感器数据，在 LCD 上显示实时数值、变化曲线及传感器状态。

![LCD 温湿度监控](docs/images/monitor_show.webp)

### 2. Qt LCD 系统状态监控

查看开发板的 CPU 使用率、内存占用及系统运行信息。

![LCD 系统状态监控](docs/images/information_show.webp)

### 3. Qt LCD 摄像头实时预览

通过 V4L2 读取摄像头画面，并在 Qt 触摸界面中进行实时预览。

![LCD 摄像头预览](docs/images/camera_show.webp)

### 4. Web 远程监控平台

开发板通过 MQTT 上传传感器数据，Ubuntu 服务器将数据保存到 MySQL，Windows 浏览器可以查看实时温湿度、历史曲线和采集记录。

![Web 远程监控](docs/images/web_show.webp)


## 当前边界

- **局域网演示**：板端 MQTT 为明文 TCP；Flask 为开发服务器且 Web 没有登录认证。不要直接开放 `1883/5000/3306` 到公网。
- Web 只读，不支持从网页远程启动蜂鸣器、抓拍摄像头或控制采集进程。
- 摄像头本地预览依赖板卡 V4L2 驱动支持的格式；其他硬件需适配。
- 网关采用简化的单线程循环，联网失败时可能影响采集周期，并非硬实时系统。

项目重点是把 **传感器、Linux 应用、离线存储、网络通信与上位机可视化** 串成一条完整链路。更细的触摸控制说明见 [TOUCH_CONTROL_GUIDE.md](TOUCH_CONTROL_GUIDE.md)。
