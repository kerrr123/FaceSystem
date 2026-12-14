// ============================================================================
//  facerecognizer.cpp —— LBPH 人脸识别实现（F02 考勤打卡 / F03 人脸注册）
//  预处理：统一缩放到固定尺寸并做直方图均衡化，训练与预测共用 normalizeFace()，
//          避免两侧预处理不一致导致精度下降。
//  训练：把「员工 id → 多张人脸图」摊平成两个平行数组后 update()，重训即重建模型。
//  识别：predict() 输出 label 与置信距离，只有距离 ≤ kRecognizeThreshold 才视为成功；
//        界面侧还要求「连续两帧识别为同一人」再确认，双重抑制误识。
//  阈值与预处理尺寸定义在文件顶部的匿名命名空间中（含经验值说明）。
// ============================================================================
#include "facerecognizer.h"
#include <opencv2/imgproc.hpp>
#include <limits>

namespace {
// LBPH 判定阈值：置信距离(卡方距离)越小越像。
// 经验值：同人一般 < 50，不同人一般 > 100，取 75 折中。
const double kRecognizeThreshold = 75.0;
const int    kFaceSize = 100;
}

FaceRecognizer::FaceRecognizer()
{
    m_model = cv::face::LBPHFaceRecognizer::create(
        1, 8, 8, 8, std::numeric_limits<double>::max());
}

cv::Mat FaceRecognizer::normalizeFace(const cv::Mat &gray)
{
    cv::Mat r;
    if (gray.empty())
        return r;
    cv::resize(gray, r, cv::Size(kFaceSize, kFaceSize), 0, 0, cv::INTER_LINEAR);
    cv::equalizeHist(r, r);
    return r;
}

void FaceRecognizer::retrain(const QMap<int, QVector<cv::Mat> > &samples)
{
    std::vector<cv::Mat> imgs;
    std::vector<int> labels;
    int count = 0;

    for (auto it = samples.constBegin(); it != samples.constEnd(); ++it) {
        for (const cv::Mat &m : it.value()) {
            if (m.empty())
                continue;
            imgs.push_back(normalizeFace(m));
            labels.push_back(it.key());
            ++count;
        }
    }

    m_sampleCount = count;
    if (count > 0)
        m_model->train(imgs, labels);
}

bool FaceRecognizer::predict(const cv::Mat &grayFace, int &label, double &confidence)
{
    label = -1;
    confidence = 0.0;
    if (!isTrained() || grayFace.empty())
        return false;

    m_model->predict(normalizeFace(grayFace), label, confidence);
    return confidence <= kRecognizeThreshold;
}
