#ifndef LOGON_H
#define LOGON_H

#include <QDialog>
#include <QDateTime>

#include "session.h"

namespace Ui {
class logon;
}

// ============================================================================
//  logon —— 登录对话框（F01，需求文档 2.2 登录流程）
//  功能：
//    · 角色选择（管理员 / 普通用户 Radio，默认管理员）；
//    · 管理员：账号 + 密码；普通用户：1~4 位数字工号 + 密码（演示员工为 1~2 位）；
//    · 角色切换时账号输入框的 placeholder 与校验规则自动联动（2.2.2）；
//    · 连续 5 次密码错误锁定 60 秒，期间禁止登录（2.4 第 6 条 / 验收用例 T03）；
//    · 员工首次登录（must_change_pwd=1）强制修改初始密码后才进入主界面（T05）。
// ============================================================================
class logon : public QDialog
{
    Q_OBJECT
public:
    explicit logon(QWidget *parent = nullptr);
    ~logon() override;

    // 登录成功后的会话信息（main.cpp 据此创建主窗口并控制页签权限）
    const UserSession &session() const { return m_session; }

private slots:
    void on_loginButton();                       // 「登录」按钮
    void onRoleChanged();                        // 角色切换：联动 placeholder 与校验规则
    void onUserTextChanged(const QString &text); // 工号实时校验（验收用例 T04）
    void onPwdReturnPressed();                   // 密码框回车 = 点击登录

private:
    // 显示错误提示（红色文字，文档 2.2.1 错误提示控件）
    void showError(const QString &text);
    // 隐藏错误提示
    void clearError();
    // 显示/隐藏工号实时校验提示
    void setUserHint(const QString &text);
    // 校验工号格式：合法返回 true；否则 hint 带出友好提示文案（文档 3.2.3）
    bool validateEmpNo(const QString &text, QString &hint) const;
    // 记录一次登录失败，连续 5 次则锁定 60 秒
    // 返回值：true = 本次已触发锁定（界面已提示锁定信息）
    bool registerFailure();

    Ui::logon *ui = nullptr;

    UserSession m_session;          // 登录成功后的会话
    int         m_failureCount = 0; // 连续失败次数
    QDateTime   m_lockedUntil;      // 锁定截止时间（无效=未处于锁定状态）
};

#endif // LOGON_H
