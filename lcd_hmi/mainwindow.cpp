#include "mainwindow.h"
#include "dashboard.h"
#include "systempage.h"
#include "camerapage.h"
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>
#include <QDateTime>
#include <QTimer>
#include <QVariant>       // setProperty("active", bool) 需要完整 QVariant 定义
#include <QProcess>       // 通过后台 shell 管理采集服务；不阻塞界面
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QStringList>

static const char *kGatewayExe = "/home/project/edge_gateway_v32";
static const char *kControlScript = "/home/project/gateway_control.sh";

MainWindow::MainWindow(QWidget *parent) : QWidget(parent)
{
    setObjectName("rootWindow");
    setStyleSheet(
        "QWidget#rootWindow { background:#0b1320; }"
        "QFrame#sidebar { background:#102035; border-right:1px solid #243852; }"
        "QLabel#brand { color:#edf4fd; font-size:23px; font-weight:700; }"
        "QLabel#subtitle { color:#839bb6; font-size:12px; }"
        "QPushButton#menu { color:#b9d1eb; text-align:left; border:0;"
        "  background:#172a40; padding:8px; border-radius:9px; font-size:17px; }"
        "QPushButton#menu[active=\"true\"] { background:#156b8e; color:#fff; font-weight:700; }"
        "QLabel#pageTitle { font-size:21px; font-weight:bold; color:#eaf5ff; }"
        "QLabel#clock { font-size:13px; color:#b6c9dc; }"
        "QLabel#gatewayTitle { color:#91adc5; font-size:14px; }"
        "QLabel#gatewayState { color:#c3d5e6; font-size:14px; }"
        "QPushButton#control { color:#ecf6ff; background:#24435e; border:1px solid #346380;"
        "  border-radius:8px; font-size:15px; font-weight:600; }"
        "QPushButton#control:disabled { color:#64748b; background:#192b3e; }"
    );
    QHBoxLayout *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // 左边：原来的三页导航
    QFrame *sidebar = new QFrame(this);
    sidebar->setObjectName("sidebar");
    sidebar->setFixedWidth(214);
    QVBoxLayout *left = new QVBoxLayout(sidebar);
    left->setContentsMargins(14, 15, 14, 14);
    left->setSpacing(9);
    QLabel *brand = new QLabel("I.MX6ULL\n工业监控中心");
    brand->setObjectName("brand");
    brand->setWordWrap(true);
    left->addWidget(brand);
    QLabel *sub = new QLabel("EDGE HMI / V4.2");
    sub->setObjectName("subtitle");
    left->addWidget(sub);
    left->addSpacing(8);

    const char *names[3] = {"01  温湿度监控", "02  设备状态", "03  摄像头预览"};
    for (int i=0; i<3; ++i) {
        buttons_[i] = new QPushButton(QString::fromUtf8(names[i]), sidebar);
        buttons_[i]->setObjectName("menu");
        buttons_[i]->setMinimumHeight(55);
        buttons_[i]->setProperty("active", i == 0);
        left->addWidget(buttons_[i]);
        connect(buttons_[i], &QPushButton::clicked, this,
                [this, i]() { switchPage(i); });
    }
    left->addSpacing(8);

    // 新增：触摸屏上的采集服务控制按钮
    // 注意这里只管理 edge_gateway_v32，不停止 Qt 自身。
    QLabel *manageTitle = new QLabel("采集服务控制", sidebar);
    manageTitle->setObjectName("gatewayTitle");
    left->addWidget(manageTitle);

    QHBoxLayout *manageRow = new QHBoxLayout;
    manageRow->setSpacing(8);
    startBtn_ = new QPushButton("启动", sidebar);
    stopBtn_ = new QPushButton("停止", sidebar);
    startBtn_->setObjectName("control");
    stopBtn_->setObjectName("control");
    startBtn_->setMinimumHeight(43);
    stopBtn_->setMinimumHeight(43);
    manageRow->addWidget(startBtn_);
    manageRow->addWidget(stopBtn_);
    left->addLayout(manageRow);

    restartBtn_ = new QPushButton("重启采集", sidebar);
    restartBtn_->setObjectName("control");
    restartBtn_->setMinimumHeight(43);
    left->addWidget(restartBtn_);
    gatewayStatus_ = new QLabel("采集：检测中...", sidebar);
    gatewayStatus_->setObjectName("gatewayState");
    left->addWidget(gatewayStatus_);
    left->addStretch(1);
    QLabel *foot = new QLabel("RS485 · MQTT · SQLite\nQt5 · Linux · V4L2");
    foot->setObjectName("subtitle");
    left->addWidget(foot);
    root->addWidget(sidebar);

    // 操作需要一点时间，使用 QProcess 异步执行，避免点击后界面卡死。
    controller_ = new QProcess(this);
    controller_->setProcessChannelMode(QProcess::MergedChannels);
    connect(startBtn_, &QPushButton::clicked, this,
            [this]() { controlGateway("start"); });
    connect(stopBtn_, &QPushButton::clicked, this,
            [this]() { controlGateway("stop"); });
    connect(restartBtn_, &QPushButton::clicked, this,
            [this]() { controlGateway("restart"); });
    connect(controller_, QOverload<int,QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int code, QProcess::ExitStatus status) {
        QString output = QString::fromLocal8Bit(controller_->readAll()).trimmed();
        refreshGatewayStatus();
        if (status != QProcess::NormalExit || code != 0) {
            QMessageBox::warning(this, "采集服务操作失败",
                output.isEmpty() ? "操作失败：请检查脚本和网关日志" : output);
        }
    });
    connect(controller_, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            refreshGatewayStatus();
            QMessageBox::warning(this, "操作失败", "无法启动 /bin/sh");
        }
    });

    // 定时刷新服务状态：即使网关原先由 MobaXterm 启动，也能显示运行中。
    QTimer *gatewayTimer = new QTimer(this);
    connect(gatewayTimer, &QTimer::timeout,
            this, &MainWindow::refreshGatewayStatus);
    gatewayTimer->start(2000);
    refreshGatewayStatus();

    // 右侧沿用原来的三页，不修改传感器/摄像头工作流程。
    QWidget *right = new QWidget(this);
    QVBoxLayout *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(10, 10, 10, 7);
    rightLayout->setSpacing(4);
    QHBoxLayout *top = new QHBoxLayout;
    currentPage_ = new QLabel("实时环境监控");
    currentPage_->setObjectName("pageTitle");
    QLabel *clock = new QLabel;
    clock->setObjectName("clock");
    top->addWidget(currentPage_);
    top->addStretch();
    top->addWidget(clock);
    rightLayout->addLayout(top);

    QTimer *clockTimer = new QTimer(this);
    auto updateClock = [clock]() {
        clock->setText(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"));
    };
    connect(clockTimer, &QTimer::timeout, this, updateClock);
    clockTimer->start(1000);
    updateClock();

    pages_ = new QStackedWidget(right);
    pages_->addWidget(new Dashboard(pages_));
    pages_->addWidget(new SystemPage(pages_));
    camera_ = new CameraPage(pages_);
    pages_->addWidget(camera_);
    rightLayout->addWidget(pages_, 1);
    root->addWidget(right, 1);
}

// 根据 /proc/PID/exe 实际指向的程序路径判断是否运行，
// 不使用 ps|grep，避免把 grep 本身当成网关进程。
bool MainWindow::gatewayRunning() const
{
    QDir proc("/proc");
    const QStringList entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    const QString target = QString::fromLatin1(kGatewayExe);
    for (const QString &name : entries) {
        bool validPid = false;
        name.toLongLong(&validPid);
        if (!validPid) continue;
        const QString exe = QFileInfo("/proc/" + name + "/exe").symLinkTarget();
        if (exe == target || exe == target + " (deleted)") return true;
    }
    return false;
}

void MainWindow::refreshGatewayStatus()
{
    const bool busy = controller_ && controller_->state() != QProcess::NotRunning;
    if (busy) {
        gatewayStatus_->setText("采集：操作中...");
        startBtn_->setEnabled(false);
        stopBtn_->setEnabled(false);
        restartBtn_->setEnabled(false);
        return;
    }
    const bool running = gatewayRunning();
    gatewayStatus_->setText(running ? "● 采集：运行中" : "○ 采集：已停止");
    gatewayStatus_->setStyleSheet(
        running ? "color:#4ade80;font-size:14px;" : "color:#fbbf24;font-size:14px;");
    startBtn_->setEnabled(!running);
    stopBtn_->setEnabled(running);
    restartBtn_->setEnabled(running);
}

void MainWindow::controlGateway(const QString &action)
{
    if (controller_->state() != QProcess::NotRunning) return;
    // 只调用我们固定的控制脚本，不接受自由输入的 shell 命令。
    controller_->start("/bin/sh", QStringList()
                       << QString::fromLatin1(kControlScript) << action);
    refreshGatewayStatus();
}

void MainWindow::switchPage(int index)
{
    if (index < 0 || index >= pages_->count()) return;
    if (pages_->currentIndex() == 2 && index != 2) camera_->stopCamera();
    pages_->setCurrentIndex(index);
    const char *titles[] = {"实时环境监控", "开发板运行状态", "周围环境实时预览"};
    currentPage_->setText(QString::fromUtf8(titles[index]));
    refreshMenuStyle();
    if (index == 2) camera_->startCamera();
}

void MainWindow::refreshMenuStyle()
{
    for (int i=0; i<3; ++i) {
        buttons_[i]->setProperty("active", i == pages_->currentIndex());
        buttons_[i]->style()->unpolish(buttons_[i]);
        buttons_[i]->style()->polish(buttons_[i]);
        buttons_[i]->update();
    }
}
