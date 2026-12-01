# 开发板 Linux C 网关 / Board gateway

这是开发板上真正负责采集的程序，编译后的名字是 `edge_gateway_v32`。它与 Qt 界面独立运行；Qt 可以通过 `gateway_control.sh` 管理它，但不会代替它读取 RS485。

## 代码怎么分工

- `src/sensor_modbus.c`：9600-8N1 Modbus RTU，读取从站 1 的湿度/温度寄存器，做 CRC 校验。
- `src/storage_sqlite.c`：采集后写入 SQLite，维护 `uploaded=0/1` 与待补传记录。
- `src/mqtt_simple.c`：精简版 MQTT 3.1.1 客户端，负责连接、发布、订阅和消息读取。
- `src/local_udp.c`：将当前读数通过 `127.0.0.1:5678` 发送给 Qt。
- `src/main.c`：主流程、时间调度、失败重连与应用层 ACK。

数据顺序：**先 SQLite 入库，再本地 UDP 显示，最后 MQTT 上传**。服务器收到数据并成功写入 MySQL 后发送 `stored` ACK，板端再将记录标记为 `uploaded=1`。没有收到确认时会尝试重传，服务器 `(device_id, seq)` 主键负责去重。

## 编译依赖

- 适配 I.MX6ULL 的 ARM/Poky SDK；先 `source` SDK 环境。
- `include/sqlite3.h` 是 SQLite 公共头文件；`arm-lib/` 中需要你从自己板卡/SDK 获取 ARM 版 `libsqlite3.so.0.8.6`，此动态库不入库。
- 运行 `./build_arm.sh`，检查 `file edge_gateway_v32` 返回 ARM ELF。
- 用 `config/gateway.conf.example` 创建自己的 `gateway.conf`；**真实密码不要上传到 GitHub**。

板端测试：

```bash
cd /home/project
./edge_gateway_v32 gateway.conf
```

与 V4.2 LCD 配合时，可以不手动启动这一进程，而在 LCD 上点击 **启动**。停止网关不会删除本地 SQLite 的历史数据。

不需要板卡的 Ubuntu 基础测试（需要 gcc 和 sqlite3 开发库）：

```bash
make host-test
# 模拟 MQTT 测试需要先用 Ubuntu 本机 gcc 编译测试用网关
make CC=gcc CFLAGS='' LDFLAGS=''
python3 tests/test_mock_mqtt.py
# 回到开发板交叉编译之前先清理本机生成的可执行文件
make clean
```

> 这是一个教学用单线程实现，MQTT 采用局域网明文连接；在网络重连时采集周期可能有延迟。不要直接作为生产级安全网关使用。完整部署见 [docs/DEPLOY_CN.md](../docs/DEPLOY_CN.md)。
