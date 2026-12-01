#include "camerapage.h"
#include "cameraworker.h"
#include <QDateTime>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QPixmap>
#include <QVBoxLayout>
#include <QFrame>

CameraPage::CameraPage(QWidget *parent) : QWidget(parent)
{
    setStyleSheet("QWidget { background:#0b1320; color:#edf6ff; }"
                  "QLabel#image { background:#071019; border:1px solid #35506a; border-radius:12px; }"
                  "QPushButton { background:#176b8c; color:white; border:0;"
                  "  border-radius:10px; padding:12px 21px; font-size:18px; }"
                  "QPushButton:disabled { background:#344357; color:#8997a7; }");
    QVBoxLayout *root = new QVBoxLayout(this);
    root->setContentsMargins(13,8,13,13);
    root->setSpacing(10);
    QLabel *title = new QLabel("OV5640 实时画面 · 320×240 YUYV");
    title->setStyleSheet("font-size:17px;color:#b7c9de;");
    root->addWidget(title);

    preview_ = new QLabel("点击左侧【摄像头预览】后启动采集");
    preview_->setObjectName("image");
    preview_->setAlignment(Qt::AlignCenter);
    preview_->setMinimumSize(360,275);
    root->addWidget(preview_,1);
    QHBoxLayout *row = new QHBoxLayout;
    status_ = new QLabel("摄像头未启动");
    status_->setStyleSheet("font-size:15px;color:#a3bed5;");
    toggle_ = new QPushButton("停止预览");
    QPushButton *shot = new QPushButton("拍照保存 BMP");
    row->addWidget(status_,1);
    row->addWidget(toggle_);
    row->addWidget(shot);
    root->addLayout(row);
    connect(toggle_, &QPushButton::clicked, this, [this]() {
        if (worker_) stopCamera(); else startCamera();
    });
    connect(shot, &QPushButton::clicked, this, [this]() { savePhoto(); });
}

CameraPage::~CameraPage() { stopCamera(); }

void CameraPage::startCamera()
{
    if (worker_) return;
    status_->setText("正在打开 /dev/video1 ...");
    worker_ = new CameraWorker("/dev/video1", this);
    connect(worker_, &CameraWorker::frameReady, this,
            [this](const QImage &frame) { displayFrame(frame); });
    connect(worker_, &CameraWorker::cameraError, this,
            [this](const QString &detail) { status_->setText(detail); });
    connect(worker_, &QThread::finished, this,
            [this]() { status_->setText("摄像头已停止"); });
    worker_->start();
    toggle_->setText("停止预览");
}

void CameraPage::stopCamera()
{
    if (!worker_) return;
    worker_->requestStop();
    worker_->wait();  // select 每 250ms 返回，确保采集线程退出后释放资源。
    delete worker_;
    worker_=nullptr;
    toggle_->setText("开始预览");
    status_->setText("摄像头已停止");
    preview_->setText("摄像头已停止，重新进入此页可启动");
    lastFrame_ = QImage();
}

void CameraPage::displayFrame(const QImage &frame)
{
    lastFrame_=frame;
    QPixmap scaled=QPixmap::fromImage(frame).scaled(preview_->size(),
                                          Qt::KeepAspectRatio,Qt::FastTransformation);
    preview_->setPixmap(scaled);
    status_->setText("CAMERA ONLINE · 320×240");
}

void CameraPage::savePhoto()
{
    if (lastFrame_.isNull()) { status_->setText("暂无有效画面，无法拍照"); return; }
    QDir().mkpath("/home/project/photos");
    QString path="/home/project/photos/shot_"+
        QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz")+".bmp";
    if (lastFrame_.save(path, "BMP")) status_->setText("照片保存成功："+path);
    else status_->setText("保存失败：请检查 /home/project/photos 权限");
}
