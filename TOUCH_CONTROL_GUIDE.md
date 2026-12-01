# V4.2 LCD 触摸控制采集程序

## 1. 功能介绍

原来的 V4 版本需要在 MobaXterm 终端手动运行 `edge_gateway_v32`，才能开始采集温湿度数据。

V4.2 在原来的 Qt 界面中增加了三个按钮：

- **启动**：启动温湿度采集程序。
- **停止**：停止当前采集程序。
- **重启采集**：重新启动正在运行的采集程序。

Qt 界面和采集程序相互独立。停止采集后，LCD 界面仍然可以正常使用，CPU 信息和摄像头页面也不受影响。

## 2. 实现方式

这次主要修改了 Qt 界面，并增加了一个 Shell 脚本，没有改动原来的温湿度采集程序。

涉及的文件：

```text
lcd_hmi/
├── mainwindow.cpp
└── mainwindow.h

device_scripts/
└── gateway_control.sh
```

在 `mainwindow.cpp` 中增加三个触摸按钮，通过 Qt 的 `QProcess` 调用 `gateway_control.sh`。

脚本根据按钮传入的参数执行不同操作：

```bash
sh gateway_control.sh start
sh gateway_control.sh stop
sh gateway_control.sh restart
sh gateway_control.sh status
```

实际执行流程如下：

```text
LCD 点击按钮
     ↓
Qt 调用 QProcess
     ↓
执行 gateway_control.sh
     ↓
启动 / 停止 / 重启 edge_gateway_v32
     ↓
更新 LCD 上的采集状态
```

启动采集后，`edge_gateway_v32` 继续按照原来的流程运行：通过 RS485 读取温湿度，保存到 SQLite，再通过 MQTT 上传到 Ubuntu 服务器，同时向 Qt 发送本地显示数据。

Qt 会定时检查采集程序是否正在运行，并更新按钮状态。

## 3. Ubuntu 编译 Qt 程序

首先进入 Qt 工程目录：

```bash
cd ~/Downloads/IMX6ULL-Industrial-Edge-Gateway/lcd_hmi
```

加载 ARM 交叉编译环境：

```bash
source /opt/fsl-imx-x11/4.1.15-2.1.0/environment-setup-cortexa7hf-neon-poky-linux-gnueabi
```

编译程序：

```bash
qmake hmi.pro
make -j2
```

编译完成后，生成新的 Qt 可执行文件：

```text
edge_hmi_v4_control
```

可以执行下面的命令确认它是 ARM 程序：

```bash
file edge_hmi_v4_control
```

## 4. 上传到开发板

在 Ubuntu 终端进入项目根目录：

```bash
cd ~/Downloads/IMX6ULL-Industrial-Edge-Gateway
```

将新的 Qt 程序和控制脚本上传到开发板：

```bash
scp -O -o HostKeyAlgorithms=+ssh-rsa \
lcd_hmi/edge_hmi_v4_control \
device_scripts/gateway_control.sh \
root@192.168.10.20:/home/project/
```

上传完成后，开发板的 `/home/project/` 目录中需要有以下文件：

```text
/home/project/
├── edge_gateway_v32
├── gateway.conf
├── edge_hmi_v4_control
└── gateway_control.sh
```

其中 `edge_gateway_v32` 和 `gateway.conf` 是原来已经部署好的文件，不需要重新上传。

## 5. 开发板运行

使用 MobaXterm 连接开发板。

如果旧版 Qt 还在运行，先关闭旧界面，避免两个程序同时占用 LCD。

进入项目目录：

```bash
cd /home/project
```

添加执行权限：

```bash
chmod +x edge_hmi_v4_control gateway_control.sh
```

启动 Qt 界面：

```bash
QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0 ./edge_hmi_v4_control > /tmp/qt_v42.log 2>&1 &
```

这里使用 `&` 让 Qt 在后台运行，这样 LCD 界面可以一直显示，MobaXterm 终端也能继续输入命令。

Qt 启动后，在 LCD 上点击“启动”，采集程序就会开始运行，不需要再单独输入 `./edge_gateway_v32 gateway.conf`。

## 6. 功能测试

按照下面的顺序测试：

**第一次：启动采集**

打开 Qt 后，点击 LCD 上的“启动”。

温湿度页面开始更新数据，采集状态显示为运行中。

可以在 MobaXterm 中执行：

```bash
sh /home/project/gateway_control.sh status
```

如果输出：

```text
running
```

说明采集程序正在运行。

**第二次：停止采集**

点击 LCD 上的“停止”。

采集程序停止，温湿度不再更新，但 Qt 界面仍然正常运行。

再次检查：

```bash
sh /home/project/gateway_control.sh status
```

输出：

```text
stopped
```

说明采集程序已经停止。

此时“启动”按钮可以点击，“停止”和“重启采集”按钮变灰。

**第三次：重新启动**

点击“启动”，温湿度恢复采集。

当采集程序正在运行时，也可以点击“重启采集”，让程序先停止再重新启动。

**第四次：检查服务器数据**

Ubuntu 上的 Mosquitto、MySQL 和 `mqtt_ingest.py` 正常运行后，可以查询最新上传的数据：

```bash
sudo mysql -e "SELECT * FROM edge_gateway.readings ORDER BY seq DESC LIMIT 10;"
```

点击 LCD 的“启动”后，MySQL 会继续接收新的采集记录；点击“停止”后，开发板停止产生新数据，原来的历史记录仍然保留。

## 7. 最终使用方式

V4.2 不需要设置开机自启动。

每次开发板开机后，确认网络和系统时间正常，在 MobaXterm 中执行：

```bash
cd /home/project
QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0 ./edge_hmi_v4_control > /tmp/qt_v42.log 2>&1 &
```

接下来直接使用 LCD 上的三个按钮控制采集程序即可。

相比我原来写的版本，V4.2 不需要反复进入终端启动或停止采集程序，同时保留了原来的温湿度监控、系统信息、摄像头预览、SQLite 本地存储和 MQTT 上传功能。
