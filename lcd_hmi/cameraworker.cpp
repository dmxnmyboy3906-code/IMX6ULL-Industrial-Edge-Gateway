#include "cameraworker.h"
#include <linux/videodev2.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <QByteArray>
#include <QtGlobal>

struct CaptureBuffer { void *ptr; size_t length; };

static int xioctl(int fd, unsigned long code, void *arg)
{
    int ret;
    do { ret = ioctl(fd, code, arg); } while (ret < 0 && errno == EINTR);
    return ret;
}

static int clamp(int x) { return x<0 ? 0 : (x>255 ? 255 : x); }

/* OV5640 的 YUYV 是每两个像素共用 U/V：Y0 U Y1 V。 */
static QImage yuyvToRgb(const unsigned char *raw, unsigned stride, int w, int h)
{
    QImage out(w,h,QImage::Format_RGB888);
    if (out.isNull()) return out;
    for (int y=0; y<h; ++y) {
        const unsigned char *src = raw + y*stride;
        unsigned char *dst = out.scanLine(y);
        for (int x=0; x<w; x+=2) {
            int y0=src[0], u=src[1]-128, y1=src[2], v=src[3]-128;
            int ys[2]={y0,y1};
            for (int k=0; k<2; ++k) {
                int c=ys[k]-16;
                dst[0] = clamp((298*c+409*v+128)>>8);
                dst[1] = clamp((298*c-100*u-208*v+128)>>8);
                dst[2] = clamp((298*c+516*u+128)>>8);
                dst+=3;
            }
            src+=4;
        }
    }
    return out;
}

CameraWorker::CameraWorker(const QString &device, QObject *parent)
    : QThread(parent), device_(device) {}
void CameraWorker::requestStop() { active_.store(false); }

void CameraWorker::run()
{
    const int width=320, height=240;
    CaptureBuffer buffers[3]={{nullptr,0},{nullptr,0},{nullptr,0}};
    int fd=-1, mapped=0, queued=0;
    bool streamOn=false;
    QByteArray path=device_.toLocal8Bit();
    fd=open(path.constData(),O_RDWR|O_NONBLOCK);
    if (fd<0) { emit cameraError(QString("打开 %1 失败：%2").arg(device_).arg(strerror(errno))); return; }

    // 最小兼容格式：320x240 YUYV，不做高分辨率推理以减少 Cortex-A7 负担。
    struct v4l2_format format={};
    format.type=V4L2_BUF_TYPE_VIDEO_CAPTURE;
    format.fmt.pix.width=width; format.fmt.pix.height=height;
    format.fmt.pix.pixelformat=V4L2_PIX_FMT_YUYV;
    format.fmt.pix.field=V4L2_FIELD_ANY;
    if (xioctl(fd,VIDIOC_S_FMT,&format)<0 || format.fmt.pix.width!=width ||
        format.fmt.pix.height!=height || format.fmt.pix.pixelformat!=V4L2_PIX_FMT_YUYV) {
        emit cameraError("摄像头不支持 320x240 YUYV；检查 V4L2 格式和驱动");
        goto cleanup;
    }
    {
        struct v4l2_requestbuffers req={};
        req.count=3; req.type=V4L2_BUF_TYPE_VIDEO_CAPTURE; req.memory=V4L2_MEMORY_MMAP;
        if (xioctl(fd,VIDIOC_REQBUFS,&req)<0 || req.count<2 || req.count>3) {
            emit cameraError("VIDIOC_REQBUFS 失败，驱动可能不支持 mmap"); goto cleanup;
        }
        for (unsigned int i=0; i<req.count; ++i) {
            struct v4l2_buffer b={};
            b.type=req.type; b.memory=req.memory; b.index=i;
            if (xioctl(fd,VIDIOC_QUERYBUF,&b)<0) {
                emit cameraError("VIDIOC_QUERYBUF 失败"); goto cleanup;
            }
            void *ptr=mmap(NULL,b.length,PROT_READ|PROT_WRITE,MAP_SHARED,fd,b.m.offset);
            if (ptr==MAP_FAILED) { emit cameraError("摄像头 mmap 失败"); goto cleanup; }
            buffers[i].ptr=ptr; buffers[i].length=b.length;
            mapped++;
            if (xioctl(fd,VIDIOC_QBUF,&b)<0) {
                emit cameraError("VIDIOC_QBUF 失败"); goto cleanup;
            }
            queued++;
        }
    }
    {
        enum v4l2_buf_type type=V4L2_BUF_TYPE_VIDEO_CAPTURE;
        if (xioctl(fd,VIDIOC_STREAMON,&type)<0) { emit cameraError("VIDIOC_STREAMON 失败"); goto cleanup; }
        streamOn=true;
    }
    while (active_.load()) {
        fd_set fds; FD_ZERO(&fds); FD_SET(fd,&fds);
        struct timeval tv={0,250000};
        int s=select(fd+1,&fds,nullptr,nullptr,&tv);
        if (s<0) { if (errno==EINTR) continue; emit cameraError("摄像头 select 失败"); break; }
        if (s==0) continue;
        struct v4l2_buffer b={};
        b.type=V4L2_BUF_TYPE_VIDEO_CAPTURE;
        b.memory=V4L2_MEMORY_MMAP;
        if (xioctl(fd,VIDIOC_DQBUF,&b)<0) {
            if (errno==EAGAIN) continue;
            emit cameraError("VIDIOC_DQBUF 失败"); break;
        }
        unsigned stride=format.fmt.pix.bytesperline ? format.fmt.pix.bytesperline : width*2;
        size_t needed=(size_t)(height-1)*stride+width*2;
        if (b.index<(unsigned)mapped && b.bytesused>=needed && buffers[b.index].length>=needed) {
            // QImage 深拷贝出 mmap 缓冲区后，缓冲区才能重新交还给驱动。
            QImage rgb=yuyvToRgb((const unsigned char*)buffers[b.index].ptr,stride,width,height);
            if (!rgb.isNull()) emit frameReady(rgb);
        }
        if (xioctl(fd,VIDIOC_QBUF,&b)<0) { emit cameraError("重新入队失败"); break; }
        // 限制到约 10 FPS，让小板子的 CPU 留给 MQTT、Qt 和 RS485。
        QThread::msleep(100);
    }
cleanup:
    if (streamOn) {
        enum v4l2_buf_type type=V4L2_BUF_TYPE_VIDEO_CAPTURE;
        xioctl(fd,VIDIOC_STREAMOFF,&type);
    }
    for (int i=0; i<mapped; ++i) munmap(buffers[i].ptr,buffers[i].length);
    if (fd>=0) close(fd);
    (void)queued;
}
