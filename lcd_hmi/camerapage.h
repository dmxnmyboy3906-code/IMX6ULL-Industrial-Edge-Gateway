#ifndef CAMERAPAGE_H
#define CAMERAPAGE_H
#include <QWidget>
#include <QImage>
class QLabel;
class QPushButton;
class CameraWorker;

/* 只在进入相机页时启动采集，切到其他菜单时释放摄像头。 */
class CameraPage : public QWidget {
    Q_OBJECT
public:
    explicit CameraPage(QWidget *parent=nullptr);
    ~CameraPage() override;
    void startCamera();
    void stopCamera();
private:
    void displayFrame(const QImage &frame);
    void savePhoto();
    QLabel *preview_ = nullptr;
    QLabel *status_ = nullptr;
    QPushButton *toggle_ = nullptr;
    CameraWorker *worker_ = nullptr;
    QImage lastFrame_;
};
#endif
