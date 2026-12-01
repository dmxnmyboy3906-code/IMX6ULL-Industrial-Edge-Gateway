#ifndef SYSTEMPAGE_H
#define SYSTEMPAGE_H
#include <QWidget>
class QLabel;
class QProgressBar;
class QTimer;
class SystemPage : public QWidget {
    Q_OBJECT
public:
    explicit SystemPage(QWidget *parent=nullptr);
private:
    void updateStatus();
    bool readCpu(quint64 &idle, quint64 &total);
    QLabel *cpuValue_ = nullptr;
    QLabel *temperature_ = nullptr;
    QLabel *memValue_ = nullptr;
    QLabel *uptime_ = nullptr;
    QLabel *kernel_ = nullptr;
    QLabel *load_ = nullptr;
    QProgressBar *cpuBar_ = nullptr;
    QProgressBar *memBar_ = nullptr;
    quint64 lastIdle_ = 0, lastTotal_ = 0;
};
#endif
