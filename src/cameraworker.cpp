// ============================================================================
//  cameraworker.cpp —— 摄像头抓帧线程实现（F02 考勤打卡 / 需求文档 4.1 打卡流程）
//  线程循环：打开摄像头 → 抓帧 → 转 QImage → Haar 检测最大人脸 → 画框
//            → 发 frameReady(整帧, 人脸灰度图, 是否有人脸)；
//            设备打开失败或连续读到空帧时发 cameraError 并结束循环。
//  停止方式：stopCamera() 把运行标志置 0，run() 在下一轮循环退出并释放摄像头，
//            因此界面切换页签或关窗时不会留下占用设备的线程。
//  级联文件路径不硬编码：由 locateCascadeFile() 按候选目录依次查找。
// ============================================================================
#include "cameraworker.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QStringList>
#include <opencv2/videoio.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/objdetect.hpp>

CameraWorker::CameraWorker(QObject *parent)
    : QThread(parent)
{
    m_running.storeRelease(0);
}

void CameraWorker::startCamera(int index)
{
    if (isRunning())
        return;
    m_index = index;
    m_running.storeRelease(1);
    start();
}

void CameraWorker::stopCamera()
{
    if (!isRunning())
        return;
    m_running.storeRelease(0);
    wait(3000);
}

namespace {

QImage matToQImage(const cv::Mat &bgr)
{
    if (bgr.empty())
        return QImage();
    cv::Mat rgb;
    cv::cvtColor(bgr, rgb, cv::COLOR_BGR2RGB);
    return QImage(rgb.data, rgb.cols, rgb.rows,
                  static_cast<int>(rgb.step), QImage::Format_RGB888).copy();
}

QImage grayToQImage(const cv::Mat &gray)
{
    if (gray.empty())
        return QImage();
    return QImage(gray.data, gray.cols, gray.rows,
                  static_cast<int>(gray.step), QImage::Format_Grayscale8).copy();
}

} // namespace

void CameraWorker::run()
{
    cv::VideoCapture cap(m_index);
    if (!cap.isOpened()) {
        m_running.storeRelease(0);
        emit cameraError(QStringLiteral("无法打开摄像头(%1)，请检查设备是否被占用").arg(m_index));
        return;
    }
    cap.set(cv::CAP_PROP_FRAME_WIDTH, 640);
    cap.set(cv::CAP_PROP_FRAME_HEIGHT, 480);

    cv::CascadeClassifier cascade;
    const QString cascadePath = locateCascadeFile();
    const bool cascadeOk = !cascadePath.isEmpty() && cascade.load(cascadePath.toLocal8Bit().toStdString());

    while (m_running.loadAcquire() == 1) {
        cv::Mat frame;
        if (!cap.read(frame) || frame.empty()) {
            msleep(30);
            continue;
        }

        cv::Mat gray;
        cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);

        // 将画面缩到宽约 480 再检测，提高帧率
        const double scale = 480.0 / static_cast<double>(qMax(frame.cols, 1));
        cv::Mat small;
        cv::resize(gray, small, cv::Size(), scale, scale, cv::INTER_LINEAR);

        std::vector<cv::Rect> faces;
        if (cascadeOk)
            cascade.detectMultiScale(small, faces, 1.15, 5, 0, cv::Size(48, 48));

        QImage faceGrayImg;
        bool hasFace = false;

        // 取最大的人脸作为识别目标
        int best = -1;
        double bestArea = 0;
        for (size_t i = 0; i < faces.size(); ++i) {
            const double area = faces[i].area();
            if (area > bestArea) { bestArea = area; best = static_cast<int>(i); }
        }

        if (best >= 0) {
            const cv::Rect &f = faces[best];
            // 映射回原图坐标
            cv::Rect full(static_cast<int>(f.x / scale),
                          static_cast<int>(f.y / scale),
                          static_cast<int>(f.width / scale),
                          static_cast<int>(f.height / scale));
            full &= cv::Rect(0, 0, frame.cols, frame.rows);

            // 画框
            cv::rectangle(frame, full, cv::Scalar(0, 220, 0), 2);
            hasFace = true;

            cv::Mat crop = gray(full).clone();
            faceGrayImg = grayToQImage(crop);
        }

        const QImage annotated = matToQImage(frame);
        emit frameReady(annotated, faceGrayImg, hasFace);
    }

    cap.release();
}

QString locateCascadeFile()
{
    const QString name = QStringLiteral("haarcascade_frontalface_alt2.xml");
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList dirs = {
        appDir + QStringLiteral("/data"),
        appDir,
        appDir + QStringLiteral("/../opencv452/etc/haarcascades"),
        appDir + QStringLiteral("/../../opencv452/etc/haarcascades"),
        appDir + QStringLiteral("/opencv452/etc/haarcascades"),
    };
    for (const QString &d : dirs) {
        const QFileInfo f(d + QLatin1Char('/') + name);
        if (f.isFile())
            return f.absoluteFilePath();
    }
    return QString();
}
