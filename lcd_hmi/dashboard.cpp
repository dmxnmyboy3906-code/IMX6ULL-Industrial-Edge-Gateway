#include "dashboard.h"

#include <QColor>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QTimer>
#include <QUdpSocket>
#include <QVBoxLayout>
#include <QtGlobal>

/* ---------- 1. 曲线控件：只保留最近 60 个采样点 ---------- */
TrendWidget::TrendWidget(double ceiling, const QColor &lineColor, QWidget *parent)
    : QWidget(parent), ceiling_(ceiling), color_(lineColor)
{
    setMinimumHeight(155);
}

void TrendWidget::addValue(double value)
{
    values_.append(value);
    if (values_.size() > 60)
        values_.remove(0);     // 防止运行久了内存持续增加
    update();                  // 请求 Qt 稍后触发 paintEvent 重绘
}

void TrendWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    QRectF area = rect().adjusted(10, 10, -10, -12);
    painter.fillRect(area, QColor("#142235"));

    painter.setPen(QPen(QColor("#334155"), 1));
    for (int i = 1; i <= 3; ++i) {
        double y = area.top() + area.height() * i / 4.0;
        painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
    }

    if (values_.isEmpty())
        return;

    // 将温度/湿度映射为折线图中的坐标。
    // 温度图按 0~50℃，湿度图按 0~100%RH 显示。
    QPainterPath path;
    for (int i = 0; i < values_.size(); ++i) {
        double x = area.left() + area.width() * i / 59.0;
        double fraction = qBound(0.0, values_[i] / ceiling_, 1.0);
        double y = area.bottom() - fraction * area.height();
        if (i == 0) path.moveTo(x, y);
        else path.lineTo(x, y);
    }
    painter.setPen(QPen(color_, 3));
    painter.drawPath(path);
}

/* ---------- 2. 构造 Qt 监控界面 ---------- */
Dashboard::Dashboard(QWidget *parent) : QWidget(parent)
{
    setStyleSheet(
        "QWidget { background:#0b1320; color:#ecf2f9; }"
        "QFrame#panel { background:#152337; border:1px solid #2a3b51;"
        "border-radius:14px; }"
        "QLabel#heading { font-size:28px; font-weight:bold; color:#f8fafc; }"
        "QLabel#caption { font-size:15px; color:#9db1c8; }"
        "QLabel#value { font-size:47px; font-weight:bold; color:#f8fafc; }"
        "QLabel#status { font-size:19px; font-weight:bold; }"
    );

    QVBoxLayout *root = new QVBoxLayout(this);
    root->setContentsMargins(26, 19, 26, 18);
    root->setSpacing(14);

    // 顶部：项目名称、采集状态
    QHBoxLayout *header = new QHBoxLayout;
    QLabel *title = new QLabel("INDUSTRIAL EDGE GATEWAY");
    title->setObjectName("heading");
    connection_ = new QLabel("WAITING FOR SENSOR DATA");
    connection_->setObjectName("status");
    connection_->setStyleSheet("color:#eab308;");
    header->addWidget(title);
    header->addStretch();
    header->addWidget(connection_);
    root->addLayout(header);

    QHBoxLayout *cards = new QHBoxLayout;
    cards->setSpacing(16);

    // 做一个温度卡片和一个湿度卡片，避免重复写 UI 布局代码。
    auto makeCard = [this](const QString &name, QLabel *&value) {
        QFrame *card = new QFrame(this);
        card->setObjectName("panel");
        QVBoxLayout *layout = new QVBoxLayout(card);
        layout->setContentsMargins(22, 16, 22, 15);
        QLabel *caption = new QLabel(name);
        caption->setObjectName("caption");
        value = new QLabel("--.-");
        value->setObjectName("value");
        layout->addWidget(caption);
        layout->addWidget(value);
        return card;
    };

    cards->addWidget(makeCard("TEMPERATURE / C", temperature_));
    cards->addWidget(makeCard("HUMIDITY / %RH", humidity_));
    root->addLayout(cards);

    QHBoxLayout *charts = new QHBoxLayout;
    charts->setSpacing(16);
    auto makeChart = [this, charts](const QString &name, TrendWidget *&trend,
                                    double maxValue, const QColor &color) {
        QFrame *panel = new QFrame(this);
        panel->setObjectName("panel");
        QVBoxLayout *layout = new QVBoxLayout(panel);
        layout->setContentsMargins(14, 10, 14, 12);
        QLabel *caption = new QLabel(name);
        caption->setObjectName("caption");
        trend = new TrendWidget(maxValue, color);
        layout->addWidget(caption);
        layout->addWidget(trend);
        charts->addWidget(panel);
    };
    makeChart("TEMPERATURE TREND  (0 - 50 C)", temperatureTrend_,
              50.0, QColor("#fb923c"));
    makeChart("HUMIDITY TREND  (0 - 100 %RH)", humidityTrend_,
              100.0, QColor("#38bdf8"));
    root->addLayout(charts, 1);

    // 底部：报警状态和采集次数
    QFrame *footer = new QFrame(this);
    footer->setObjectName("panel");
    QHBoxLayout *footerRow = new QHBoxLayout(footer);
    footerRow->setContentsMargins(18, 10, 18, 10);
    alarm_ = new QLabel("ALARM: NONE");
    details_ = new QLabel("UDP 127.0.0.1:5678  |  Samples: 0");
    footerRow->addWidget(alarm_);
    footerRow->addStretch();
    footerRow->addWidget(details_);
    root->addWidget(footer);

    // Qt 本地监听 UDP，网关每 2 秒给此端口发送 JSON。
    receiver_ = new QUdpSocket(this);
    bool bound = receiver_->bind(QHostAddress::LocalHost, 5678);
    if (!bound)
        connection_->setText("UDP BIND FAILED");

    connect(receiver_, &QUdpSocket::readyRead,
            this, [this]() { receiveTelemetry(); });

    // 每秒检查一次“最后一条消息到达时间”，判断设备是否离线。
    QTimer *watchdog = new QTimer(this);
    connect(watchdog, &QTimer::timeout,
            this, [this]() { refreshConnectionStatus(); });
    watchdog->start(1000);
}

/* ---------- 3. 接收网关消息、解析 JSON、更新界面 ---------- */
void Dashboard::receiveTelemetry()
{
    while (receiver_->hasPendingDatagrams()) {
        QByteArray packet;
        packet.resize(int(receiver_->pendingDatagramSize()));
        if (receiver_->readDatagram(packet.data(), packet.size()) < 0)
            continue;

        QJsonParseError error;
        QJsonDocument doc = QJsonDocument::fromJson(packet, &error);
        if (error.error != QJsonParseError::NoError || !doc.isObject())
            continue;

        QJsonObject obj = doc.object();
        if (!obj.value("temperature").isDouble() ||
            !obj.value("humidity").isDouble())
            continue;

        double temp = obj.value("temperature").toDouble();
        double hum = obj.value("humidity").toDouble();

        // 更新数字、最近 60 个采样点及最后收到消息的时间。
        temperature_->setText(QString::number(temp, 'f', 1));
        humidity_->setText(QString::number(hum, 'f', 1));
        temperatureTrend_->addValue(temp);
        humidityTrend_->addValue(hum);
        lastReceivedMs_ = QDateTime::currentMSecsSinceEpoch();
        ++sampleCount_;
        details_->setText(QString("UDP 127.0.0.1:5678  |  Samples: %1  |  Seq: %2")
             .arg(sampleCount_).arg(obj.value("seq").toVariant().toString()));

        // 阈值仅用于实验：温度 >= 30℃ 或湿度 >= 75%RH 时提示报警。
        if (temp >= 30.0 || hum >= 75.0) {
            alarm_->setText("ALARM: THRESHOLD EXCEEDED");
            alarm_->setStyleSheet("color:#fb7185; font-weight:bold;");
        } else {
            alarm_->setText("ALARM: NONE");
            alarm_->setStyleSheet("color:#4ade80; font-weight:bold;");
        }
        refreshConnectionStatus();
    }
}

/* ---------- 4. 超过 6 秒没收到数据，就显示离线 ---------- */
void Dashboard::refreshConnectionStatus()
{
    // 如果 socket 绑定失败，也不能错误显示为在线。
    if (receiver_->state() != QAbstractSocket::BoundState) {
        connection_->setText("UDP BIND FAILED");
        connection_->setStyleSheet("color:#fb7185;");
        return;
    }

    qint64 elapsed = QDateTime::currentMSecsSinceEpoch() - lastReceivedMs_;
    if (lastReceivedMs_ != 0 && elapsed < 6000) {
        connection_->setText("SENSOR ONLINE");
        connection_->setStyleSheet("color:#4ade80;");
    } else {
        connection_->setText(lastReceivedMs_ == 0 ?
                             "WAITING FOR SENSOR DATA" : "SENSOR OFFLINE");
        connection_->setStyleSheet("color:#fbbf24;");
    }
}
