#ifndef CAMERAWORKER_H
#define CAMERAWORKER_H

#include <QThread>
#include <QImage>
#include <QAtomicInt>

// ============================================================================
//  CameraWorker —— 摄像头抓帧线程（F02 考勤打卡 / 需求文档 4.1 打卡流程）
//  职责：在独立线程里循环「抓帧 → Haar 人脸检测 → 发信号」，
//        把耗时的取流与检测从界面主线程挪走，预览与识别都不卡界面。
//  信号：
//    · frameReady(annotated, faceGray, hasFace)
//        annotated：画了人脸框的整帧画面，用于界面预览
//        faceGray ：最大人脸的灰度裁剪图（无脸时为空图），用于识别与样本采集
//        hasFace  ：本帧是否检测到人脸
//    · cameraError(message)：设备打开失败等异常，界面据此给出友好提示
//  起停：startCamera(index) / stopCamera()，isCapturing() 供界面判断按钮状态。
//  附带工具：locateCascadeFile() 按候选路径查找 Haar 级联文件，避免硬编码绝对路径。
// ============================================================================
class CameraWorker : public QThread
{
    Q_OBJECT
public:
    explicit CameraWorker(QObject *parent = nullptr);

    void startCamera(int index = 0);
    void stopCamera();
    bool isCapturing() const { return m_running.loadAcquire() == 1; }

protected:
    void run() override;

signals:
    void frameReady(const QImage &annotated, const QImage &faceGray, bool hasFace);
    void cameraError(const QString &message);

private:
    QAtomicInt m_running;
    int m_index = 0;
};

// 在若干候选路径中查找 Haar 级联文件，找不到返回空串
QString locateCascadeFile();

#endif // CAMERAWORKER_H
