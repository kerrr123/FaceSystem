#ifndef DBLOGINDIALOG_H
#define DBLOGINDIALOG_H

#include <QDialog>
#include "databasemanager.h"

namespace Ui {
class DbLoginDialog;
}

// ============================================================================
//  DbLoginDialog —— 数据库连接对话框（工程原有的降级入口）
//  用途：程序启动自动连库失败后弹出，让用户修改参数并重试；
//        主界面底部「数据库连接」按钮也可随时手动打开。
//  能力：
//    · 填写主机 / 端口 / 用户 / 密码 / 库名，点「测试连接」即时验证
//      （只验证参数，不影响当前已建立的连接）；
//    · 静态函数 loadSavedParams() / saveCurrentParams() 读写程序目录下的
//      db_config.ini，供 main.cpp 启动时“先按上次配置自动连一次”。
//  约定：对话框只负责参数，真正的连接由 DatabaseManager::instance().connect() 完成。
// ============================================================================
class DbLoginDialog : public QDialog
{
    Q_OBJECT
public:
    explicit DbLoginDialog(QWidget *parent = nullptr);
    ~DbLoginDialog();

    static void loadSavedParams();    // ini -> DatabaseManager 参数（无 ini 时用内置预设）
    static void saveCurrentParams();  // 当前 DatabaseManager 参数 -> ini

private slots:
    void onTestConnection();
    void onSaveAndConnect();

private:
    void fillForm();
    DbParams readFormParams() const;
    void setStatus(bool ok, const QString &msg);

    Ui::DbLoginDialog *ui;
};

#endif // DBLOGINDIALOG_H
