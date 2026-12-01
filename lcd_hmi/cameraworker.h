#ifndef CAMERAWORKER_H
#define CAMERAWORKER_H
#include <QThread>
#include <QImage>
#include <QString>
#include <atomic>

/* 专用工作线程：不能把阻塞摄像头采集放进 Qt 界面主线程。 */
class CameraWorker : public QThread {
    Q_OBJECT
public:
    explicit CameraWorker(const QString &device, QObject *parent=nullptr);
    void requestStop();
signals:
    void frameReady(const QImage &frame);
    void cameraError(const QString &detail);
protected:
    void run() override;
private:
    QString device_;
    std::atomic<bool> active_{true};
};
#endif
