// ============================================================================
//  theme.cpp —— 现代浅色主题实现（需求文档九、界面设计）
//  放什么：语义色常量的定义、全局字体与调色板、QSS 样式表加载（:/style.qss），
//          以及应用图标的统一入口 appIcon() / appIconPixmap()。
//  约定：主题只影响外观，不改动任何控件名与功能文案；色彩取值与 res/style.qss 保持一致。
// ============================================================================
#include "theme.h"

#include <QApplication>
#include <QFile>
#include <QFont>
#include <QPalette>

namespace Theme {

// 与 res/style.qss 保持一致的配色常量
const char *const kPrimary     = "#2563EB";
const char *const kPrimaryDark = "#1D4ED8";
const char *const kCanvas      = "#F1F5F9";
const char *const kCard        = "#FFFFFF";
const char *const kBorder      = "#E2E8F0";
const char *const kTextPrimary = "#0F172A";
const char *const kTextMuted   = "#64748B";
const char *const kSuccess     = "#16A34A";
const char *const kWarning     = "#EA580C";
const char *const kDanger      = "#DC2626";
const char *const kLeave       = "#EC4899";   // 请假：粉色（记录页状态、统计卡片、环形图统一使用）

// 读取 qrc 中的样式表；失败时返回空串（界面退化为系统默认外观，不影响功能）
QString styleSheetText()
{
    QFile f(QStringLiteral(":/style.qss"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    return QString::fromUtf8(f.readAll());
}

// 应用图标（exe 图标）：资源路径集中在这里，替换图标只需替换 res/images/favicon.ico
QIcon appIcon()
{
    return QIcon(QStringLiteral(":/images/favicon.ico"));
}

// 按逻辑尺寸取图标位图：按屏幕缩放比取样，保证 175% 等高缩放环境下不发虚
QPixmap appIconPixmap(int logicalSize)
{
    const QIcon icon = appIcon();
    if (icon.isNull() || logicalSize <= 0)
        return QPixmap();

    const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
    QPixmap pm = icon.pixmap(QSize(logicalSize, logicalSize), dpr);
    if (pm.isNull())   // 兜底：个别平台不返回时按 1:1 取样
        pm = icon.pixmap(QSize(logicalSize, logicalSize));
    return pm;
}

// 应用主题：字体（中文字体优先，保证 175% 缩放下依然清晰）+ 调色板 + QSS
void applyModernStyle(QApplication &app)
{
    // ① 全局字体：Windows 优先微软雅黑 UI；若缺失则回退到系统默认
    QFont font(QStringLiteral("Microsoft YaHei UI"), 10);
    font.setStyleStrategy(QFont::PreferAntialias);
    app.setFont(font);

    // ② 调色板：主要影响 QSS 未覆盖的控件（如消息框内部、原生下拉列表）
    QPalette pal = app.palette();
    pal.setColor(QPalette::Window, QColor(kCanvas));
    pal.setColor(QPalette::Base, QColor(kCard));
    pal.setColor(QPalette::Text, QColor(kTextPrimary));
    pal.setColor(QPalette::WindowText, QColor(kTextPrimary));
    pal.setColor(QPalette::Highlight, QColor(kPrimary));
    pal.setColor(QPalette::HighlightedText, QColor("#FFFFFF"));
    pal.setColor(QPalette::PlaceholderText, QColor("#94A3B8"));
    app.setPalette(pal);

    // ③ 全局样式表（卡片、按钮、页签、表格等全部外观在此定义）
    app.setStyleSheet(styleSheetText());
}

} // namespace Theme
