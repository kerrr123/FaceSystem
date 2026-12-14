// ============================================================================
//  changepwdialog.cpp —— 修改密码对话框实现（F07 密码管理 / 验收用例 T05）
//  流程：输入原密码与新密码 → 本地校验（非空、≥6 位、两次一致、不与原密码相同）
//        → 调用 DatabaseManager 更新盐与哈希 → 提示成功后 accept()。
//  两种场景由 forceChange 区分：主动改密与「首次登录强制改密」——后者取消则不进入主界面。
// ============================================================================
#include "changepwdialog.h"
#include "ui_changepwdialog.h"

#include <QMessageBox>

#include "databasemanager.h"

ChangePwdDialog::ChangePwdDialog(const UserSession &session, bool forceChange, QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::ChangePwdDialog)
    , m_session(session)
    , m_forceChange(forceChange)
{
    ui->setupUi(this);
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);

    // 首次登录强制改密：文案强调“必须修改后才能进入主界面”
    if (m_forceChange) {
        setWindowTitle(QStringLiteral("首次登录 - 修改密码"));
        ui->titleLabel->setText(QStringLiteral("修改初始密码"));
        ui->subtitleLabel->setText(
            QStringLiteral("检测到您是首次登录，请先修改初始密码（默认 123456），"
                           "修改成功后方可进入主界面。"));
    }

    connect(ui->okButton, &QPushButton::clicked, this, &ChangePwdDialog::onSubmit);
    connect(ui->cancelButton, &QPushButton::clicked, this, &ChangePwdDialog::reject);

    ui->oldPwdEdit->setFocus();
}

ChangePwdDialog::~ChangePwdDialog()
{
    delete ui;
}

// 显示提示文字（error=true 红字，false 绿字）
void ChangePwdDialog::showHint(const QString &text, bool error)
{
    ui->hintLabel->setText(text);
    ui->hintLabel->setStyleSheet(
        error ? QStringLiteral("color:#DC2626;font-size:9pt;")
              : QStringLiteral("color:#15803D;font-size:9pt;"));
    ui->hintLabel->setVisible(!text.isEmpty());
}

// 提交修改：先做输入校验，再调用数据库层更新盐与哈希
void ChangePwdDialog::onSubmit()
{
    const QString oldPwd = ui->oldPwdEdit->text();
    const QString newPwd = ui->newPwdEdit->text();
    const QString confirm = ui->confirmPwdEdit->text();

    if (oldPwd.isEmpty()) {
        showHint(QStringLiteral("请输入原密码"), true);
        return;
    }
    if (newPwd.isEmpty()) {
        showHint(QStringLiteral("请输入新密码"), true);
        return;
    }
    if (newPwd.length() < 6) {
        showHint(QStringLiteral("新密码长度至少 6 位"), true);
        return;
    }
    if (newPwd == oldPwd) {
        showHint(QStringLiteral("新密码不能与原密码相同"), true);
        return;
    }
    if (newPwd != confirm) {
        showHint(QStringLiteral("两次输入的新密码不一致"), true);
        return;
    }

    // 管理员改管理员密码；普通用户改本人密码（改完会清除 must_change_pwd）
    QString err;
    const bool ok = m_session.isAdmin()
                        ? DatabaseManager::instance().changeAdminPassword(
                              m_session.adminId, oldPwd, newPwd, err)
                        : DatabaseManager::instance().changeEmployeePassword(
                              m_session.empNo, oldPwd, newPwd, err);
    if (!ok) {
        showHint(err.isEmpty() ? QStringLiteral("原密码不正确") : err, true);
        return;
    }

    m_changed = true;
    QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("密码修改成功！"));
    accept();
}
