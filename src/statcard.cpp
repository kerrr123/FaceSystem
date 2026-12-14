// ============================================================================
//  statcard.cpp —— 统计指标卡片实现（F06 考勤统计 / 需求文档 7.1 四个指标卡片）
//  卡片结构：标题 / 大数值 / 说明三段式；强调色同时驱动左侧色条与数值颜色，
//            整卡带轻微投影，数值由 setValue() 刷新。
//  配色来源：强调色由统计页传入 Theme 语义色（应到蓝 / 实到绿 / 迟到橙 / 缺勤红），
//            与同页环形图保持同一套颜色语言。
// ============================================================================
#include "statcard.h"

#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

StatCard::StatCard(QWidget *parent)
    : QFrame(parent)
{
    // objectName 与 res/style.qss 中的 QFrame#statCard 对应（白色圆角卡片）
    setObjectName(QStringLiteral("statCard"));
    setMinimumHeight(104);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(14);

    // 左侧彩色竖条：用强调色区分指标类别
    m_accentBar = new QFrame(this);
    m_accentBar->setFixedWidth(5);
    m_accentBar->setMinimumHeight(56);
    m_accentBar->setStyleSheet(
        QStringLiteral("background:#2563EB;border-radius:3px;"));
    root->addWidget(m_accentBar);

    auto *textCol = new QVBoxLayout;
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(2);

    m_titleLabel = new QLabel(this);
    m_titleLabel->setStyleSheet(
        QStringLiteral("color:#64748B;font-size:9.5pt;"));

    m_valueLabel = new QLabel(QStringLiteral("0"), this);
    m_valueLabel->setStyleSheet(
        QStringLiteral("color:#0F172A;font-size:26pt;font-weight:700;"));

    m_captionLabel = new QLabel(this);
    m_captionLabel->setStyleSheet(
        QStringLiteral("color:#94A3B8;font-size:8.5pt;"));

    textCol->addWidget(m_titleLabel);
    textCol->addWidget(m_valueLabel);
    textCol->addWidget(m_captionLabel);
    root->addLayout(textCol, 1);

    // 轻微投影，让卡片从画布上“浮”起来（现代扁平风格常用手法）
    auto *shadow = new QGraphicsDropShadowEffect(this);
    shadow->setBlurRadius(18);
    shadow->setOffset(0, 3);
    shadow->setColor(QColor(15, 23, 42, 18));
    setGraphicsEffect(shadow);
}

// 配置指标名、强调色与说明文字
void StatCard::configure(const QString &title, const QString &accent,
                         const QString &caption)
{
    m_titleLabel->setText(title);
    m_captionLabel->setText(caption);
    m_accentBar->setStyleSheet(
        QStringLiteral("background:%1;border-radius:3px;").arg(accent));
    // 数值颜色跟随强调色，形成“指标类别 = 颜色”的直觉对应
    m_valueLabel->setStyleSheet(
        QStringLiteral("color:%1;font-size:26pt;font-weight:700;").arg(accent));
}

// 刷新数值
void StatCard::setValue(int value)
{
    m_value = value < 0 ? 0 : value;
    m_valueLabel->setText(QString::number(m_value));
}
