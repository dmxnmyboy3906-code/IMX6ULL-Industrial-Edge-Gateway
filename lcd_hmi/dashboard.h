#ifndef DASHBOARD_H
#define DASHBOARD_H

#include <QWidget>
#include <QColor>
#include <QVector>

class QLabel;
class QUdpSocket;
class QTimer;

/* 单条实时曲线：维护最近 60 个数值，用 QPainter 绘制。 */
class TrendWidget : public QWidget {
public:
    explicit TrendWidget(double ceiling, const QColor &lineColor,
                         QWidget *parent = nullptr);
    void addValue(double value);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QVector<double> values_;
    double ceiling_;
    QColor color_;
};

/* Qt 只接收网关发来的数据，不读取串口，也不连接 MQTT。 */
class Dashboard : public QWidget {
public:
    explicit Dashboard(QWidget *parent = nullptr);

private:
    void receiveTelemetry();
    void refreshConnectionStatus();

    QLabel *temperature_;
    QLabel *humidity_;
    QLabel *connection_;
    QLabel *alarm_;
    QLabel *details_;
    TrendWidget *temperatureTrend_;
    TrendWidget *humidityTrend_;
    QUdpSocket *receiver_;
    qint64 lastReceivedMs_ = 0;
    int sampleCount_ = 0;
};

#endif
