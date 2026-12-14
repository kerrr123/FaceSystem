#ifndef THEME_H
#define THEME_H

#include <QIcon>
#include <QPixmap>
#include <QString>

class QApplication;

// ============================================================================
//  Theme —— 全局「现代浅色」主题
//  职责：统一应用字体、调色板与 QSS 样式表（res/style.qss 已编译进 qrc），
//        并对外暴露配色常量，供自绘控件（统计卡片、饼图、状态文字）复用，
//        保证“界面视觉一致”。
//  说明：主题只影响外观，不改变任何控件名称、布局结构与功能文案，
//        因此需求文档的验收用例（T01~T33）不受影响。
// ============================================================================
namespace Theme {

// ---- 主色与语义色（与 res/style.qss 中的取值保持一致）----
extern const char *const kPrimary;        // 主色 #2563EB
extern const char *const kPrimaryDark;    // 主色深 #1D4ED8
extern const char *const kCanvas;         // 画布背景 #F1F5F9
extern const char *const kCard;           // 卡片背景 #FFFFFF
extern const char *const kBorder;         // 边框 #E2E8F0
extern const char *const kTextPrimary;    // 主文字 #0F172A
extern const char *const kTextMuted;      // 次文字 #64748B
extern const char *const kSuccess;        // 正常/成功 #16A34A
extern const char *const kWarning;        // 警告/迟到 #EA580C
extern const char *const kDanger;         // 错误/删除/缺勤 #DC2626
extern const char *const kLeave;          // 请假 #EC4899（粉色，记录 / 统计 / 审批统一使用）

// 应用现代主题：设置全局字体、调色板与 QSS 样式表
// app : QApplication 实例（须在创建任何窗口前调用）
void applyModernStyle(QApplication &app);

// 读取内置样式表文本（:/style.qss）
QString styleSheetText();

// ============ 应用图标（全站统一入口）============
// 图标资源：res/images/favicon.ico（即 exe 图标，同时编入 qrc 供界面使用）。
// 窗口图标、主窗口品牌位、登录窗徽标等所有位置都通过下面两个接口取图，
// 因此“换图标”只需要替换这一个资源文件，无需改动任何界面代码。
QIcon   appIcon();                       // 用于 setWindowIcon 等 QIcon 场景
QPixmap appIconPixmap(int logicalSize);   // 界面中按逻辑尺寸显示（自动适配高分屏缩放）

} // namespace Theme

#endif // THEME_H
