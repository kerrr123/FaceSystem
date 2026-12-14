#ifndef FACERECOGNIZER_H
#define FACERECOGNIZER_H

#include <QMap>
#include <QVector>
#include <opencv2/core.hpp>
#include <opencv2/face.hpp>

// ============================================================================
//  FaceRecognizer —— LBPH 人脸识别封装（F02 考勤打卡 / F03 人脸注册）
//  原理：基于 OpenCV 的 LBPHFaceRecognizer（局部二值模式直方图）；
//        label 直接使用数据库 employee.id，识别成功后据此反查员工信息。
//  接口：
//    · retrain(samples) —— 用全部样本重新训练（新增 / 删除样本后必须调用）
//    · predict(face, label, confidence) —— 识别单张人脸，返回是否可信
//    · normalizeFace() —— 训练与识别共用的预处理，避免两侧不一致导致精度下降
//  判定：置信距离小于阈值才算识别成功，阈值见实现文件顶部
//        （kRecognizeThreshold = 75，介于“同人 <50”与“不同人 >100”之间）。
// ============================================================================
class FaceRecognizer
{
public:
    FaceRecognizer();

    // 用全部人脸样本重新训练（key = 员工 id，value = 人脸灰度图）
    void retrain(const QMap<int, QVector<cv::Mat> > &samples);

    // 识别一张人脸灰度图；返回 true 表示置信距离小于阈值（即识别成功）
    bool predict(const cv::Mat &grayFace, int &label, double &confidence);

    bool isTrained() const { return m_sampleCount > 0; }
    int  sampleCount() const { return m_sampleCount; }

    // 统一预处理：缩放到固定尺寸 + 直方图均衡化（训练与识别保持一致）
    static cv::Mat normalizeFace(const cv::Mat &gray);

private:
    cv::Ptr<cv::face::LBPHFaceRecognizer> m_model;
    int m_sampleCount = 0;
};

#endif // FACERECOGNIZER_H
