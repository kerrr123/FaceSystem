#ifndef PIECHARTWIDGET_H
#define PIECHARTWIDGET_H

#include <QWidget>
#include <QVector>
#include <QString>
#include <QColor>

// ============================================================================
//  PieChartWidget —— 环形统计图控件（F06 考勤统计，QPainter 手绘、无 QtCharts 依赖）
//  配合考勤统计页的指标卡片使用：扇区颜色与卡片语义色保持一致
//  （正常=绿 / 迟到=橙 / 缺勤=红），环心用卡片“应到人数”的蓝色显示总量，
//  使同一页中的颜色与描述前后统一。
//  用法：
//     PieChartWidget *pie = new PieChartWidget(parent);
//     pie->setData({"正常","迟到","缺勤"}, {6,2,2},
//                  {QColor("#16A34A"), QColor("#EA580C"), QColor("#DC2626")});
//     pie->setCenterText("应到", "10 人", QColor("#2563EB"));
// ============================================================================
class PieChartWidget : public QWidget
{
    Q_OBJECT
public:
    explicit PieChartWidget(QWidget *parent = nullptr);

    // 设置数据并重绘；三个数组长度需一致
    void setData(const QVector<QString> &names,
                 const QVector<double> &values,
                 const QVector<QColor> &colors);

    // 设置环心文字（显示与指标卡片同色的“应到 N 人”）
    // title / value 传空串表示不显示环心文字（退化为实心饼图）
    void setCenterText(const QString &title, const QString &value, const QColor &valueColor);

    // 清空数据（显示“暂无数据”）
    void clearData();

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QVector<QString> m_names;
    QVector<double>  m_values;
    QVector<QColor>  m_colors;

    QString m_centerTitle;                        // 环心小标题（如“应到”）
    QString m_centerValue;                        // 环心数值（如“11 人”）
    QColor  m_centerValueColor = QColor(0x25, 0x63, 0xEB);  // 环心数值颜色（主色蓝）
};

#endif // PIECHARTWIDGET_H
