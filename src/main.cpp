// ============================================================================
//  main.cpp —— 程序入口（启动流程见需求文档 2.2 登录流程 / 2.5 登录态保持）
//  启动顺序（需求文档 2.2 登录流程 / 2.5 登录态保持）：
//    ① 应用现代浅色主题；
//    ② 自动连接 MySQL（失败时弹出数据库登录对话框补救，不闪退）；
//    ③ 显示登录窗口 → 校验通过进入主界面 → 主界面「退出登录」则回到登录窗口。
// ============================================================================
#include <QApplication>

#include "databasemanager.h"
#include "dblogindialog.h"
#include "logon.h"
#include "mainwindow.h"
#include "theme.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("人脸识别考勤系统"));
    // 应用级图标（任务栏/弹窗共用）：取资源库中的 exe 图标，与界面各处品牌位同一份资源
    app.setWindowIcon(Theme::appIcon());

    // ① 现代浅色主题：统一字体、调色板与 QSS 样式表
    Theme::applyModernStyle(app);

    // ② 在所有功能启动前，先用上次保存的参数（无则用内置预设）自动连接数据库
    DbLoginDialog::loadSavedParams();
    QString err;
    if (!DatabaseManager::instance().connect(err)) {
        // 自动连接失败 → 弹出数据库登录对话框（模态）让用户修改参数后重试；
        // 用户直接关闭也不影响程序启动，主窗口底部会显示未连接状态。
        DbLoginDialog dlg;
        dlg.exec();
    }

    // ③ 登录 ↔ 主界面循环：退出登录后重新回到登录窗口
    for (;;) {
        logon lg;
        if (lg.exec() != QDialog::Accepted)
            return 0;   // 直接关闭登录窗口视为放弃登录，退出程序

        MainWindow w(lg.session());
        w.show();
        app.exec();     // 进入事件循环，直到主窗口关闭

        if (!w.logoutRequested())
            return 0;   // 正常关闭程序

        // 退出登录：循环回到登录窗口（程序重启后需重新登录）
    }
}
