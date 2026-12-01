# V4.2 LCD 触摸控制 Linux C 采集进程（中文学习教程）

## 1. 要解决的问题

每次从 MobaXterm 输入 `./edge_gateway_v32 gateway.conf` 启动服务不方便。现在让 **Qt 界面持续运行**，屏幕左下角新增 `启动`、`停止`、`重启采集` 三个触摸按钮。按钮控制的是 **后台采集服务**，而不是 Qt 本身。

> 必须先启动一次 Qt LCD 应用才能点击。停止 Qt 自身后，无法通过已经停止的 Qt 再触摸重启。若要通电就自动出现 Qt 界面，应另行配置开机自启动服务，避免让 UI 负责重启自身。

## 2. 架构与工作原理

Qt 控制按钮 → `QProcess` 异步执行 `/bin/sh /home/project/gateway_control.sh <动作>` → 脚本只操作 `/home/project/edge_gateway_v32` → 网关继续从 RS485 采集 / SQLite 存储 / MQTT 上传 / UDP 给 Qt。

新增内容：
- `lcd_hmi/mainwindow.h`：声明运行状态和控制函数。
- `lcd_hmi/mainwindow.cpp`：三按钮、状态文字、异步 QProcess、定时检测 `/proc` 中是否存在网关。
- `device_scripts/gateway_control.sh`：只允许 start/stop/restart/status，不接收任意 shell 命令；正常发送 SIGTERM，不使用 `kill -9`。
- `hmi.pro`：无需修改，原来的 Qt Core/Widgets 已包含 QProcess。

为什么状态检查使用 `/proc/PID/exe` 而不是 `ps | grep`？因为 `grep` 本身也会出现在进程列表里，容易误判；只比较可执行文件的绝对路径更准确。

为什么使用 QProcess？Qt 的主线程必须持续响应触摸和刷新曲线。运行 shell 脚本需要一些时间，异步 QProcess 不会在等待脚本时卡住界面。

## 3. Ubuntu：编译

把 zip 解压到 Downloads，或者仅将修改的两个文件覆盖你现有的 V4 项目同名文件。

```bash
cd ~/Downloads/IMX6ULL-Industrial-Edge-Gateway/lcd_hmi
source /opt/fsl-imx-x11/4.1.15-2.1.0/environment-setup-cortexa7hf-neon-poky-linux-gnueabi
qmake hmi.pro
make -j2
file edge_hmi_v4_control
```

编译失败时优先看第一个 `error:`，注意新终端必须再次 `source` ARM Qt SDK。`file` 应当出现 ARM ELF。

## 4. Ubuntu：一次上传程序和脚本到开发板的 eMMC

确认两设备网络互通，Ubuntu 路径为新项目根目录：

```bash
cd ~/Downloads/IMX6ULL-Industrial-Edge-Gateway
scp -O -o HostKeyAlgorithms=+ssh-rsa lcd_hmi/edge_hmi_v4_control device_scripts/gateway_control.sh root@192.168.10.20:/home/project/
```

这只覆盖 新的 Qt 二进制（不覆盖原本的 edge_hmi_v4）并新增控制脚本，不删除原有 `edge_gateway_v32`、`gateway.conf`、`gateway.db`。

## 5. MobaXterm：开始测试

如果旧的 Qt `edge_hmi_v4` 仍在前台运行，先按 Ctrl+C 停止它；不能让两个 Qt 界面同时占用 framebuffer。然后在 MobaXterm：

```bash
cd /home/project
chmod +x edge_hmi_v4_control gateway_control.sh
sh /home/project/gateway_control.sh status
```

即使网关还没有启动，Qt 也可以显示 UI：

```bash
QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0 ./edge_hmi_v4_control
```

屏幕左下角：`采集：已停止`，`启动` 可以点击。点击后应变成 `采集：运行中`。点击 `停止` 后变成已停止，温湿度页面稍后显示离线；数据库历史记录不会删除。再次 `启动` 或 `重启采集` 就能恢复采集。CPU/内存和摄像头页面不需要停止。

备注：已经在运行的 `edge_gateway_v32` 若仍在运行，进入 Qt 后也能识别，防止重复启动；控制脚本支持停止已由 MobaXterm 运行的进程。

## 6. 排错

- `启动` 被置灰：界面检测到网关正在运行。可先用 `sh /home/project/gateway_control.sh status` 检查。
- 点击启动后报 `找不到可执行程序`：检查 `/home/project/edge_gateway_v32` 和执行权限。
- 点击停止未停止：检查是否存在多个旧网关进程和 `/tmp/edge_gateway_v32.log`；脚本不会强制 SIGKILL。
- 触摸无响应：确认 Qt 触摸设备输入节点仍正常，原来的 3 个菜单可点击。
- 重启后网关无法连 MQTT：检查 `eth0` 地址、Ubuntu 服务是否启动、板端时间校准。

### 权限与安全

Qt 目前在 MobaXterm root 会话启动，因此它能正常管理网关。不要把这个控制脚本扩展为能够执行任意输入命令的 Web 接口；生产系统推荐一个权限受限的服务管理器和受认证的控制 API。
