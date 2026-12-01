# 部署说明（V4.2）

这份文档按第一次从源码部署的顺序写。若你的开发板、MySQL 和 Web 已经运行成功，不用重复安装系统软件，只需要按实际情况重新编译、上传更新的程序。

## 1. 准备设备与网络

- I.MX6ULL eMMC、RS485 温湿度传感器、7 英寸 LCD，摄像头可选。
- 板端示例：`eth0=192.168.10.20/24`；Ubuntu 示例：`192.168.10.30/24`。IP 是示例，不是项目的强制要求。
- 开发板串口 `/dev/ttymxc2`、摄像头 `/dev/video1`；请通过设备节点和驱动实际检查。
- 传感器协议在 `board_gateway/src/sensor_modbus.c` 中固定为地址 1、波特率 9600、8N1，读保持寄存器 0~1（湿度、温度，除以 10）。不同传感器要修改协议。
- 先确保 Ubuntu 与板端能互相 ping，且**两边系统时间准确**。板端配置临时 IP 可用：

  ```bash
  ifconfig eth0 192.168.10.20 netmask 255.255.255.0 up
  ```

## 2. Ubuntu 服务端初始化（首次执行）

在 Ubuntu 系统终端：

```bash
sudo apt update
sudo apt install -y mysql-server mosquitto python3-venv
sudo systemctl enable --now mysql mosquitto
cd ubuntu_server
sudo mysql < schema.sql
```

创建数据库专用账号（密码自行替换，不要放到 GitHub）：

```bash
sudo mysql
```

```sql
CREATE USER IF NOT EXISTS 'edgeapp'@'localhost' IDENTIFIED BY '请换成你的数据库密码';
GRANT SELECT, INSERT, UPDATE ON edge_gateway.* TO 'edgeapp'@'localhost';
EXIT;
```

以上默认 MySQL 安装在 Ubuntu 本机。如果账号已经存在，可能需要先 `ALTER USER` 设置你自己的密码。

安装 Python 依赖：

```bash
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
cp config.ini.example config.ini
chmod 600 config.ini
```

编辑 `ubuntu_server/config.ini`，填入 MySQL 专用用户密码，以及已经在 **Mosquitto 中配置好的** MQTT 用户名/密码。这里的 `gateway` 用户不会因为 `apt install mosquitto` 而自动创建：需要先在 Mosquitto 的配置中启用相应 listener 和认证，监听地址也必须能由开发板访问；参照 Mosquitto 官方文档或你现有的服务器配置。

验证 MySQL 可连接：

```bash
python -c 'from common import load_config,mysql_connect; c=mysql_connect(load_config()); print("MySQL OK"); c.close()'
python -m unittest discover -s tests -v
```

> **重要：** 如果之前还在运行老版 `server.py`（将数据保存到 SQLite），先停止它。不要让旧 `server.py` 和新 `mqtt_ingest.py` 同时发送 ACK，否则板端可能把没有进入 MySQL 的数据标记为已上传。

## 3. Ubuntu 交叉编译 Linux C 网关

此工程使用与你板端系统匹配的 ARM/Poky SDK。打开**新的 Ubuntu 终端**，从仓库根目录进入网关目录：

```bash
cd board_gateway
source /opt/fsl-imx-x11/4.1.15-2.1.0/environment-setup-cortexa7hf-neon-poky-linux-gnueabi
```

按 `build_arm.sh` 要求，将**你自己开发板的 ARM SQLite 库**拷贝到 `arm-lib/`（如板上确实存在此文件）：

```bash
scp -O -o HostKeyAlgorithms=+ssh-rsa root@192.168.10.20:/usr/lib/libsqlite3.so.0.8.6 arm-lib/
./build_arm.sh
file edge_gateway_v32
```

`file` 应显示 ARM 目标程序。该库是链接依赖，仓库不收录。板卡 SDK 或库版本不同，需要先做适配，不要把 Ubuntu x86 的 `.so` 放到 ARM 工程里。

板端网关配置使用模板：

```bash
cp config/gateway.conf.example gateway.conf
```

编辑其中 MQTT 地址、用户名、密码、串口设备和数据库文件路径。**不要上传真实 `gateway.conf` 到仓库。**

## 4. Ubuntu 交叉编译 Qt HMI

在已经加载匹配 ARM SDK 的终端回到仓库根目录，再进入：

```bash
cd ../lcd_hmi
./build_qt.sh
file edge_hmi_v4_control
```

Qt 目标文件应为 ARM ELF。默认依赖 Qt 5.12.9 Widgets/Network、Linux framebuffer 和板端输入驱动；如果在另一个终端编译，重新 `source` SDK。

## 5. 上传到开发板

在 Ubuntu 仓库根目录执行（此时网关和 HMI 均已编译）：

```bash
scp -O -o HostKeyAlgorithms=+ssh-rsa \
  board_gateway/edge_gateway_v32 \
  board_gateway/gateway.conf \
  lcd_hmi/edge_hmi_v4_control \
  device_scripts/gateway_control.sh \
  root@192.168.10.20:/home/project/
```

上面是**首次部署**。如果板端已经存着你调试成功的 `gateway.conf`，后续更新程序时不要再上传配置覆盖它；**不要复制、覆盖或删除** `/home/project/data/gateway.db`。板端执行：

```bash
cd /home/project
chmod +x edge_gateway_v32 edge_hmi_v4_control gateway_control.sh
mkdir -p /home/project/data /home/project/photos
sh /home/project/gateway_control.sh status
```

停止旧 Qt 或原厂摄像头预览进程，避免争抢 `/dev/fb0`、`/dev/video1`。**不需要配置开机自启**；手动运行：

```bash
QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0 ./edge_hmi_v4_control
```

触摸左侧 **启动 / 停止 / 重启采集**，`gateway_control.sh` 负责管理 `/home/project/edge_gateway_v32`。如果要边使用 LCD 边操作串口终端，可以加日志重定向和 `&` 后台运行。

## 6. 启动 Ubuntu MySQL 入库和 Web

Ubuntu 的两个**不同终端**分别运行（每个新终端先进入项目目录、激活 `.venv`）：

```bash
# 终端 A：先 cd 到 ubuntu_server
source .venv/bin/activate
python mqtt_ingest.py
```

```bash
# 终端 B：先 cd 到 ubuntu_server
source .venv/bin/activate
python web_app.py --lan
```

Windows 浏览器访问 `http://192.168.10.30:5000`，前提是电脑能访问该 Ubuntu IP。`--lan` 会让 Flask 监听全部网卡接口，仅用于可信局域网演示。

## 7. 验证有没有真正保存数据

板端：

```bash
sh /home/project/gateway_control.sh status
sqlite3 -header -column /home/project/data/gateway.db "SELECT id,datetime(ts_utc,'+8 hours') AS beijing_time,temperature,humidity,uploaded FROM sensor_data ORDER BY id DESC LIMIT 5;"
```

Ubuntu：

```bash
sudo mysql -e "SELECT seq,DATE_ADD(sampled_at_utc, INTERVAL 8 HOUR) AS beijing_time,temperature,humidity FROM edge_gateway.readings ORDER BY seq DESC LIMIT 10;"
```

SQLite 中 `uploaded=1` 表示已经收到服务器 MySQL 入库后的应用层 ACK；`uploaded=0` 表示尚待确认。Web 能打开但不代表有新入库数据，必须结合数据库记录数判断。

## 8. 已知限制

- 当前 Web **只读**；导航中的设备管理、报警记录、远程控制还未实现。
- MQTT 为明文局域网通信；Flask 内置开发服务器没有登录鉴权。不要公网开放这些端口。
- 相机驱动格式、触摸输入节点以及 SDK 动态库因开发板镜像而异。
- 遇到异常请对照 [联调清单](ACCEPTANCE.md) 和 [触摸按钮说明](../TOUCH_CONTROL_GUIDE.md)。
