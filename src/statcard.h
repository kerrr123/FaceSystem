#ifndef STATCARD_H
#define STATCARD_H

#include <QFrame>
#include <QString>

class QLabel;

// ============================================================================
//  StatCard —— 考勤统计页的指标卡片（需求文档 7.1：4 个指标卡片，大字号）
//  外观：白色圆角卡片 + 左侧彩色竖条 + 标题/数值/说明三段式排版，
//        数值使用主题语义色，便于一眼区分 应到(蓝)/实到(绿)/迟到(橙)/缺勤(红)。
//  用法：configure() 设定标题与强调色，setValue() 刷新数值。
// ============================================================================
class StatCard : public QFrame
{
    Q_OBJECT
public:
    explicit StatCard(QWidget *parent = nullptr);

    // 配置卡片：title=指标名（如“应到人数”），accent=强调色，caption=补充说明
    void configure(const QString &title, const QString &accent,
                   const QString &caption = QString());

    // 设置显示的数值（自动转成文本；负数按 0 显示，避免出现 -1 之类的异常值）
    void setValue(int value);

    // 只读取当前数值（供测试/汇总使用）
    int value() const { return m_value; }

private:
    QFrame *m_accentBar = nullptr;   // 左侧彩色竖条
    QLabel *m_titleLabel = nullptr;  // 指标名
    QLabel *m_valueLabel = nullptr;  // 数值（大字号）
    QLabel *m_captionLabel = nullptr;// 补充说明
    int     m_value = 0;             // 当前数值
};

#endif // STATCARD_H
