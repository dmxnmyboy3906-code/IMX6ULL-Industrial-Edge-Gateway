#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QWidget>
#include <QString>
class QPushButton;
class QStackedWidget;
class CameraPage;
class QLabel;
class QProcess;

// 主窗口：左边三页导航 + 采集服务控制；不直接读取 RS485。
class MainWindow : public QWidget {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
private:
    void switchPage(int index);
    void refreshMenuStyle();
    bool gatewayRunning() const;     // 检查后台进程是否存在
    void refreshGatewayStatus();     // 更新运行状态和按钮
    void controlGateway(const QString &action); // start/stop/restart

    QPushButton *buttons_[3] = {nullptr, nullptr, nullptr};
    QStackedWidget *pages_ = nullptr;
    CameraPage *camera_ = nullptr;
    QLabel *currentPage_ = nullptr;

    QPushButton *startBtn_ = nullptr;
    QPushButton *stopBtn_ = nullptr;
    QPushButton *restartBtn_ = nullptr;
    QLabel *gatewayStatus_ = nullptr;
    QProcess *controller_ = nullptr;
};
#endif
