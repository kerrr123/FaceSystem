// ============================================================================
//  piechartwidget.cpp —— 出勤构成环形图实现（F06 考勤统计）
//  绘制流程（paintEvent）：
//    求和 → 过滤 0 值分类 → 按图例文字宽度反推扇区可用宽度 → 计算正方形扇区边长
//    → 从 12 点方向顺时针逐段 drawPie（1/16 度单位，跨度为负即顺时针）
//    → 环心留白并写「应到 N 人」 → 右侧绘制图例（色块 + 名称 + 人数 + 百分比）。
//  环心：用白色实心圆掏空中心（半径 = 0.56 倍扇区半径），数值用主色粗体、
//        小标题用次要灰，字号随环心半径自适应；环心过小时自动省略文字。
//  百分比：标注在 0.80 半径处（环的外侧），仅占比 ≥ 5% 的扇区才画，避免挤成一团。
//  兜底：无有效数据时显示「当日暂无打卡数据」，而不是画一个空心圆。
//  配色：颜色全部由调用方传入（统计页传 Theme 语义色），控件本身不写死颜色，
//        这样与同页指标卡天然一致。
// ============================================================================
#include "piechartwidget.h"
#include <QFontMetricsF>
#include <QPainter>
#include <QtMath>

PieChartWidget::PieChartWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(340, 220);
}

QSize PieChartWidget::sizeHint() const
{
    return QSize(480, 280);
}

void PieChartWidget::setData(const QVector<QString> &names,
                             const QVector<double> &values,
                             const QVector<QColor> &colors)
{
    m_names = names;
    m_values = values;
    m_colors = colors;

    // 没给颜色时使用默认配色（与主题语义色一致：正常绿 / 迟到橙 / 缺勤红 / 其他蓝）
    static const QColor defaults[] = {
        QColor(0x16, 0xA3, 0x4A), // 正常-绿（对应卡片“实到人数”）
        QColor(0xEA, 0x58, 0x0C), // 迟到-橙（对应卡片“迟到人数”）
        QColor(0xDC, 0x26, 0x26), // 缺勤-红（对应卡片“缺勤人数”）
        QColor(0x25, 0x63, 0xEB)  // 其他-蓝（对应卡片“应到人数”）
    };
    if (m_colors.isEmpty()) {
        const int n = qMin(m_values.size(), 4);
        for (int i = 0; i < n; ++i)
            m_colors.append(defaults[i]);
    }
    update();
}

// 设置环心文字：显示“应到 N 人”，颜色与指标卡片的主色保持一致
void PieChartWidget::setCenterText(const QString &title, const QString &value,
                                   const QColor &valueColor)
{
    m_centerTitle = title;
    m_centerValue = value;
    m_centerValueColor = valueColor;
    update();
}

void PieChartWidget::clearData()
{
    m_names.clear();
    m_values.clear();
    m_colors.clear();
    update();
}

void PieChartWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    // 求和；只统计正数
    double total = 0.0;
    for (double v : m_values)
        if (v > 0.0)
            total += v;

    if (m_values.isEmpty() || total <= 0.0) {
        p.setPen(QColor(0x99, 0x99, 0x99));
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("当日暂无打卡数据"));
        return;
    }

    const qreal margin = 16;
    const QRectF area = QRectF(rect()).adjusted(margin, margin, -margin, -margin);

    // 只保留值>0 的类别
    QVector<int> idx;
    for (int i = 0; i < m_values.size(); ++i)
        if (m_values[i] > 0.0)
            idx.append(i);

    // ---- 计算图例宽度（右侧）----
    QFontMetrics fm(p.font());
    qreal legendW = 0;
    for (int i : idx) {
        const QString s = QStringLiteral("%1：%2 人 (%3%)")
                              .arg(m_names.value(i))
                              .arg((int)m_values[i])
                              .arg(m_values[i] * 100.0 / total, 0, 'f', 0);
        legendW = qMax<qreal>(legendW, fm.horizontalAdvance(s));
    }
    legendW += 48; // 色块 + 间距
    legendW = qBound<qreal>(120, legendW, area.width() * 0.45);

    const qreal gap = 24;
    qreal side = qMin(area.height(), area.width() - legendW - gap);
    side = qMax<qreal>(side, 60);
    side = qMin(side, area.height());
    const QRectF pieRect(area.left(), area.center().y() - side / 2.0, side, side);

    // ---- 画扇形 ----
    const QFont baseFont = p.font();   // 保存基础字体，绘制结束后恢复
    p.setPen(Qt::white);
    int startAngle = 90 * 16;          // drawPie 用 1/16 度；从 12 点方向开始
    qreal topAngle = 0.0;              // 自 12 点起“顺时针”的角度（用于在扇内写字）
    const QPointF c = pieRect.center();
    const qreal radius = side / 2.0;
    for (int i : idx) {
        const double frac = m_values[i] / total;
        const int span = -int(frac * 5760.0); // 负值 = 顺时针
        const QColor col = (i < m_colors.size()) ? m_colors[i]
                                                 : QColor(0x88, 0x88, 0x88);
        p.setBrush(col);
        p.drawPie(pieRect, startAngle, span);

        // 比例足够大才在扇内标注百分比（画在环的外侧，避开环心文字）
        if (frac >= 0.05) {
            const double midRad = (topAngle + frac * 180.0) * M_PI / 180.0;
            const QPointF pos(c.x() + radius * 0.80 * qSin(midRad),
                              c.y() - radius * 0.80 * qCos(midRad));
            QFont f = baseFont;
            f.setBold(true);
            p.setFont(f);
            p.drawText(QRectF(pos.x() - 44, pos.y() - 11, 88, 22), Qt::AlignCenter,
                       QStringLiteral("%1%").arg(frac * 100.0, 0, 'f', 0));
            p.setFont(baseFont);
        }
        startAngle += span;
        topAngle += frac * 360.0;
    }

    // ---- 环心：留白并显示“应到 N 人”（与卡片“应到人数”同色，保证同一页配色统一）----
    if (!m_centerValue.isEmpty() && radius > 40) {
        const qreal innerR = radius * 0.56;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xFF, 0xFF, 0xFF));
        p.drawEllipse(c, innerR, innerR);

        // 数值：主色粗体，字号按环心大小自适应
        QFont valueFont = baseFont;
        valueFont.setBold(true);
        valueFont.setPointSizeF(qBound<qreal>(9.0, innerR * 0.32, 20.0));
        const qreal valueH = QFontMetricsF(valueFont).height();
        p.setFont(valueFont);
        p.setPen(m_centerValueColor);
        p.drawText(QRectF(c.x() - innerR, c.y() - valueH * 1.05, innerR * 2, valueH),
                   Qt::AlignCenter, m_centerValue);

        // 小标题：次要灰字
        QFont titleFont = baseFont;
        titleFont.setBold(false);
        titleFont.setPointSizeF(qBound<qreal>(7.5, innerR * 0.20, 11.0));
        const qreal titleH = QFontMetricsF(titleFont).height();
        p.setFont(titleFont);
        p.setPen(QColor(0x64, 0x74, 0x8B));
        p.drawText(QRectF(c.x() - innerR, c.y() + valueH * 0.08, innerR * 2, titleH),
                   Qt::AlignCenter, m_centerTitle);

        p.setFont(baseFont);
    }

    // ---- 画图例（右侧，垂直居中）----
    const qreal legendLeft = pieRect.right() + gap;
    const QRectF legendRect(legendLeft, area.top(),
                            area.right() - legendLeft, area.height());
    const int rows = idx.size();
    const qreal rowH = qMin<qreal>(24, legendRect.height() / rows);
    qreal y = legendRect.top() + (legendRect.height() - rowH * rows) / 2.0;
    for (int i : idx) {
        const QColor col = (i < m_colors.size()) ? m_colors[i]
                                                 : QColor(0x88, 0x88, 0x88);
        const QRectF box(legendRect.left(), y + (rowH - 14) / 2.0, 14, 14);
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        p.drawRoundedRect(box, 2, 2);

        const QString s = QStringLiteral("%1：%2 人 (%3%)")
                              .arg(m_names.value(i))
                              .arg((int)m_values[i])
                              .arg(m_values[i] * 100.0 / total, 0, 'f', 0);
        p.setPen(QColor(0x30, 0x30, 0x30));
        p.drawText(QRectF(box.right() + 8, y, legendRect.right() - box.right() - 8, rowH),
                   Qt::AlignVCenter | Qt::AlignLeft, s);
        y += rowH;
    }
}
