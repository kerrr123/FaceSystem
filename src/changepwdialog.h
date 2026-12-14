#ifndef CHANGEPWDIALOG_H
#define CHANGEPWDIALOG_H

#include <QDialog>

#include "session.h"

namespace Ui {
class ChangePwdDialog;
}

// ============================================================================
//  ChangePwdDialog —— 修改密码对话框（F07 密码管理 / 验收用例 T05）
//  两种使用场景：
//    · forceChange=false：用户主动修改密码（管理员改管理员密码，员工改本人密码）；
//    · forceChange=true ：员工首次登录（must_change_pwd=1）强制修改初始密码，
//      未修改成功则不能进入主界面（由 logon 对话框判定 passwordChanged()）。
//  校验规则：原密码非空、新密码 ≥6 位、两次输入一致、且不得与原密码相同；
//            通过后调用 DatabaseManager 更新盐与哈希（明文不落库）。
// ============================================================================
class ChangePwdDialog : public QDialog
{
    Q_OBJECT
public:
    // session : 当前登录会话（决定修改管理员密码还是员工密码）
    // forceChange : true = 首次登录强制改密（标题与说明文案随之变化）
    explicit ChangePwdDialog(const UserSession &session, bool forceChange,
                             QWidget *parent = nullptr);
    ~ChangePwdDialog() override;

    // 是否已成功修改密码（供 logon 判断能否进入主界面）
    bool passwordChanged() const { return m_changed; }

private slots:
    void onSubmit();   // 「确认修改」

private:
    // 显示提示：error=true 用红色，false 用绿色
    void showHint(const QString &text, bool error);

    Ui::ChangePwdDialog *ui = nullptr;
    UserSession m_session;          // 当前登录者
    bool        m_forceChange = false;
    bool        m_changed = false;  // 是否修改成功
};

#endif // CHANGEPWDIALOG_H
