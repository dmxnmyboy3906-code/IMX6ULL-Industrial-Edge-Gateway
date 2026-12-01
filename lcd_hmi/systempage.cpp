#include "systempage.h"
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QRegExp>
#include <QTimer>
#include <QVBoxLayout>
#include <QTextStream>
#include <QDir>
#include <sys/utsname.h>

static QString readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return QString();
    return QString::fromUtf8(file.readAll()).trimmed();
}

SystemPage::SystemPage(QWidget *parent) : QWidget(parent)
{
    setStyleSheet(
        "QWidget { background:#0b1320; color:#eff6ff; }"
        "QFrame#card { background:#15283e; border:1px solid #2b4562; border-radius:12px; }"
        "QLabel#caption { font-size:16px; color:#adc3dd; }"
        "QLabel#value { font-size:33px; font-weight:bold; color:#ffffff; }"
        "QProgressBar { border:0; background:#24374c; border-radius:5px; height:14px; }"
        "QProgressBar::chunk { background:#27b6c5; border-radius:5px; }"
    );
    QVBoxLayout *root = new QVBoxLayout(this);
    root->setContentsMargins(14,10,14,10);
    root->setSpacing(12);
    QLabel *hint = new QLabel("来自开发板 Linux /proc 和 /sys 的实时信息");
    hint->setStyleSheet("font-size:15px;color:#a5bad2;");
    root->addWidget(hint);

    QHBoxLayout *row = new QHBoxLayout;
    row->setSpacing(12);
    auto makeCard = [this, row](const QString &name, QLabel *&value, QProgressBar *&bar) {
        QFrame *frame = new QFrame(this);
        frame->setObjectName("card");
        QVBoxLayout *v = new QVBoxLayout(frame);
        v->setContentsMargins(17,17,17,17);
        QLabel *caption = new QLabel(name);
        caption->setObjectName("caption");
        value = new QLabel("--");
        value->setObjectName("value");
        bar = new QProgressBar;
        bar->setRange(0,100);
        bar->setValue(0);
        bar->setTextVisible(false);
        v->addWidget(caption);
        v->addWidget(value);
        v->addWidget(bar);
        row->addWidget(frame);
    };
    makeCard("CPU 使用率", cpuValue_, cpuBar_);
    makeCard("内存使用率", memValue_, memBar_);
    root->addLayout(row);

    QFrame *details = new QFrame(this);
    details->setObjectName("card");
    QVBoxLayout *v = new QVBoxLayout(details);
    v->setContentsMargins(19,14,19,13);
    QLabel *heading = new QLabel("设备信息");
    heading->setStyleSheet("font-size:20px;font-weight:bold;");
    v->addWidget(heading);
    temperature_ = new QLabel("CPU 温度：--");
    uptime_ = new QLabel("运行时间：--");
    kernel_ = new QLabel("内核版本：--");
    load_ = new QLabel("系统负载：--");
    for (QLabel *l : {temperature_, uptime_, kernel_, load_}) {
        l->setStyleSheet("font-size:17px;color:#d4e4f4;");
        v->addWidget(l);
    }
    root->addWidget(details);
    root->addStretch();

    // Linux /proc/stat 中 CPU 数值是累计时间片，必须做两次采样的差分。
    QTimer *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this]() { updateStatus(); });
    timer->start(1500);
    updateStatus();
}

bool SystemPage::readCpu(quint64 &idle, quint64 &total)
{
    QString first = readFile("/proc/stat").section('\n',0,0);
    QStringList fields = first.split(QRegExp("\\s+"), QString::SkipEmptyParts);
    if (fields.size() < 5 || fields.first() != "cpu") return false;
    total = 0;
    for (int i=1; i<fields.size(); ++i) total += fields[i].toULongLong();
    idle = fields[4].toULongLong();
    if (fields.size() > 5) idle += fields[5].toULongLong(); // iowait
    return true;
}

void SystemPage::updateStatus()
{
    quint64 idle=0,total=0;
    if (readCpu(idle,total)) {
        if (lastTotal_ && total>lastTotal_ && idle>=lastIdle_) {
            double pct = 100.0 * (1.0 - double(idle-lastIdle_)/double(total-lastTotal_));
            pct = qBound(0.0,pct,100.0);
            cpuValue_->setText(QString::number(pct,'f',1)+"%");
            cpuBar_->setValue(qRound(pct));
        }
        lastIdle_=idle; lastTotal_=total;
    }
    // MemAvailable 更接近 Linux 当前可供新程序使用的内存。
    QStringList lines = readFile("/proc/meminfo").split('\n');
    quint64 memTotal=0, memAvailable=0;
    for (const QString &line : lines) {
        if (line.startsWith("MemTotal:")) memTotal = line.section(':',1).section('k',0,0).trimmed().toULongLong();
        if (line.startsWith("MemAvailable:")) memAvailable = line.section(':',1).section('k',0,0).trimmed().toULongLong();
    }
    if (memTotal>0) {
        double pct = 100.0 * (1.0-double(memAvailable)/double(memTotal));
        memValue_->setText(QString("%1%\n%2 / %3 MB").arg(pct,0,'f',1)
            .arg((memTotal-memAvailable)/1024).arg(memTotal/1024));
        memBar_->setValue(qRound(pct));
    }
    // 温度一般以毫摄氏度（例如 45321）上报；若驱动未提供则不假装有值。
    QString thermal = readFile("/sys/class/thermal/thermal_zone0/temp");
    bool ok=false;
    double t = thermal.toDouble(&ok);
    if (ok) {
        if (t>1000.0) t/=1000.0;
        temperature_->setText(QString("CPU 温度：%1 ℃").arg(t,0,'f',1));
    } else temperature_->setText("CPU 温度：驱动未提供");

    QString uptime = readFile("/proc/uptime").section(' ',0,0);
    double sec = uptime.toDouble(&ok);
    if (ok) uptime_->setText(QString("运行时间：%1 天 %2 小时 %3 分钟")
        .arg(qint64(sec)/86400).arg((qint64(sec)%86400)/3600).arg((qint64(sec)%3600)/60));
    struct utsname u;
    if (uname(&u)==0) kernel_->setText(QString("内核版本：%1 (%2)").arg(u.release).arg(u.machine));
    load_->setText(QString("系统负载：%1").arg(readFile("/proc/loadavg").section(' ',0,2)));
}
