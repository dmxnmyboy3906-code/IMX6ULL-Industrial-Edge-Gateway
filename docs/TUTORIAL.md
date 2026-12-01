# V4 集成版学习笔记：先懂原理，再动手

## 1. 为什么使用 QStackedWidget？

三个按钮和三张页面应只创建一次，切换时只显示一张。这样更像工控 HMI 的“左侧导航栏 + 右侧工作区”，也方便独立维护页面代码。`mainwindow.cpp` 中的核心逻辑是：

```cpp
pages_->addWidget(new Dashboard(pages_)); // index 0: 环境
pages_->addWidget(new SystemPage(pages_)); // index 1: 资源
camera_ = new CameraPage(pages_);
pages_->addWidget(camera_);                // index 2: 摄像头

connect(buttons_[i], &QPushButton::clicked, this,
        [this, i]() { switchPage(i); });
```

**不是每次点击才重新创建新窗口**，否则会导致 UDP 重复绑定端口、CPU 过高等问题。

## 2. 为什么温湿度页不直接串口采集？

网关 `/home/project/edge_gateway_v32` 已经独占 `/dev/ttymxc2`，负责读取 Modbus RTU、写 SQLite、发 MQTT；同一时刻若 HMI 也读串口会发生竞争。V2 的 `Dashboard` 继续监听 `127.0.0.1:5678` UDP，网关采集程序不依赖 Qt 的运行状态。

## 3. CPU 使用率为什么要读两次 /proc/stat？

`/proc/stat` 中 CPU 数字是开机以来的累计时间，不是瞬时百分比。假设两次读取结果：

- 第一次：`total=10000`、`idle=7000`；
- 第二次：`total=10300`、`idle=7210`；

那么间隔中总共增加 300 个时间片，其中闲置增加 210，**CPU 使用率 = (300-210)/300=30%**。代码中的 `lastTotal_` 和 `lastIdle_` 用来保存上一次读取结果。

## 4. 为什么摄像头单独开 QThread？

摄像头的 `VIDIOC_DQBUF`、`select` 和颜色格式转换需要时间。如果直接在 Qt UI 线程里无限循环，触摸按钮会卡住。`CameraWorker::run()` 在独立线程中申请 mmap 缓冲区、获取 YUYV 帧并转成 `QImage::Format_RGB888`，再发 `frameReady` 信号给页面。Qt 在 UI 主线程接收信号后才调用 `QPixmap` 更新 QLabel。

内核 V4L2 streaming API 顺序：
`open -> VIDIOC_S_FMT -> REQBUFS -> QUERYBUF -> mmap -> QBUF -> STREAMON -> select -> DQBUF -> QBUF -> STREAMOFF -> munmap -> close`。

本版本只支持 320×240 YUYV。如果报格式错误，不应盲目修改为摄像头可能不支持的格式，先检查驱动支持列表。

## 5. 为什么退出相机页面立即停采集？

同一块开发板只有一套 OV5640 摄像头，且 Cortex-A7 性能有限。不需要预览时停掉线程，可以释放 `/dev/video1`，避免后台持续消耗 CPU 和内存；此时 RS485 网关不受影响。

## 6. 为什么 MySQL 和 Web 仍然运行在 Ubuntu？

旧版 I.MX6ULL 的资源有限，承载 Qt+MySQL+Web 不是好取舍。开发板做数据采集和本地显示，Ubuntu 处理 MySQL 数据库和 Flask Web。`mqtt_ingest.py` 在 MySQL commit 成功后向开发板回复 ACK，确保 `uploaded=1` 的含义清晰，不把“网络发送成功”误认为“服务器已成功入库”。

## 7. 主要源文件建议学习顺序

1. `lcd_hmi/mainwindow.cpp`：Qt 左侧菜单、右侧切页。
2. `lcd_hmi/systempage.cpp`：Linux 系统资源读取。
3. `lcd_hmi/cameraworker.cpp`：V4L2 mmap 采集及线程工作方式。
4. `lcd_hmi/camerapage.cpp`：QImage、QPixmap、BMP 抓拍。
5. `lcd_hmi/dashboard.cpp`：复用 UDP 实时数据显示。
6. `board_gateway/src/main.c`：Modbus -> SQLite -> UDP + MQTT ACK。
7. `ubuntu_server/mqtt_ingest.py`、`web_app.py`：服务器持久化与 Web。
