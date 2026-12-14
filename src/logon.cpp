// ============================================================================
//  logon.cpp —— 登录对话框实现（F01 用户登录）
//  流程：角色选择 → 账号 / 工号实时校验 → 提交后按角色调用管理员或员工登录
//        → 失败累加次数（满 5 次锁定 60 秒）→ 员工首登强制改密 → accept() 进入主界面。
//  需求文档：2.2 登录流程 / 2.2.2 角色切换联动 / 2.4 密码安全 / 验收用例 T01~T06
// ============================================================================
#include "logon.h"
#include "ui_logon.h"

#include <QRegularExpression>
#include <QTimer>

#include "changepwdialog.h"
#include "databasemanager.h"
#include "theme.h"   // 统一取用资源库中的应用图标

namespace {
const int kMaxFailures = 5;      // 连续失败次数上限（需求文档 2.4 第 6 条）
const int kLockSeconds = 60;     // 锁定时间（秒）
} // namespace

logon::logon(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::logon)
{
    ui->setupUi(this);

    // 去掉标题栏的问号按钮，界面更干净
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);

    // 注意：槽名不是 Qt 自动连接的固定格式 on_<对象名>_<信号>()，因此全部手动连接
    connect(ui->loginButton, &QPushButton::clicked, this, &logon::on_loginButton);
    connect(ui->adminButton, &QRadioButton::toggled, this, &logon::onRoleChanged);
    connect(ui->staffButton, &QRadioButton::toggled, this, &logon::onRoleChanged);
    connect(ui->userEdit, &QLineEdit::textChanged, this, &logon::onUserTextChanged);
    connect(ui->pwdEdit, &QLineEdit::returnPressed, this, &logon::onPwdReturnPressed);

    // 品牌徽标：使用资源库中的应用图标（白色圆角托底保证在渐变面板上清晰可见）
    ui->brandBadge->setPixmap(Theme::appIconPixmap(64));

    // 底部提示里的员工初始密码取"当前配置值"（可在员工管理 → 演示与维护中修改）
    ui->loginHintLabel->setText(
        QStringLiteral("管理员：admin　·　员工：工号 / %1（初始密码，可在员工管理页修改）")
            .arg(DatabaseManager::instance().defaultEmployeePassword()));

    onRoleChanged();            // 初始化 placeholder 与提示状态
    ui->userEdit->setFocus();   // 打开即聚焦账号输入框
}

logon::~logon()
{
    delete ui;
}

// ==================== 角色联动（需求文档 2.2.2）====================

void logon::onRoleChanged()
{
    const bool isAdmin = ui->adminButton->isChecked();

    // 管理员：账号任意非空字符串；普通用户：工号（1~4 位数字，演示员工为 1~2 位）
    ui->userFieldLabel->setText(isAdmin ? QStringLiteral("管理员账号")
                                        : QStringLiteral("工号"));
    ui->userEdit->setPlaceholderText(isAdmin ? QStringLiteral("管理员账号")
                                             : QStringLiteral("工号（1~4位数字）"));
    clearError();
    onUserTextChanged(ui->userEdit->text());   // 切换角色后立即按新规则重新校验
}

// ==================== 工号实时校验（验收用例 T04）====================

// 校验工号：空 / 含非数字 / 位数不足或超出 三种提示（文档 3.2.3）
bool logon::validateEmpNo(const QString &text, QString &hint) const
{
    const QString t = text.trimmed();
    if (t.isEmpty()) {
        hint = QStringLiteral("请输入工号");
        return false;
    }
    // 正则 ^[0-9]{4}$ 拆成两步，便于给出更精确的提示
    static const QRegularExpression digitsOnly(QStringLiteral("^[0-9]+$"));
    if (!digitsOnly.match(t).hasMatch()) {
        hint = QStringLiteral("工号只能包含数字，您输入了非数字字符");
        return false;
    }
    if (t.length() > 4) {
        hint = QStringLiteral("工号最多 4 位数字，当前为 %1 位").arg(t.length());
        return false;
    }
    return true;
}

void logon::onUserTextChanged(const QString &text)
{
    // 管理员模式下账号无格式限制，不显示工号提示
    if (ui->adminButton->isChecked()) {
        setUserHint(QString());
        return;
    }
    if (text.trimmed().isEmpty()) {
        setUserHint(QString());   // 尚未输入时不显示红字，避免界面一打开就报错
        return;
    }
    QString hint;
    if (!validateEmpNo(text, hint))
        setUserHint(hint);
    else
        setUserHint(QString());
}

void logon::setUserHint(const QString &text)
{
    ui->userIdHintLabel->setText(text);
    ui->userIdHintLabel->setVisible(!text.isEmpty());
}

void logon::showError(const QString &text)
{
    ui->errorLabel->setText(text);
    ui->errorLabel->setVisible(!text.isEmpty());
}

void logon::clearError()
{
    ui->errorLabel->clear();
    ui->errorLabel->setVisible(false);
}

void logon::onPwdReturnPressed()
{
    on_loginButton();
}

// ==================== 登录（需求文档 2.2 登录流程）====================

void logon::on_loginButton()
{
    // ① 锁定检查：错误次数过多时，60 秒内禁止登录（需求文档 2.4 第 6 条）
    if (m_lockedUntil.isValid()) {
        const qint64 left = QDateTime::currentDateTime().secsTo(m_lockedUntil);
        if (left > 0) {
            showError(QStringLiteral("密码错误次数过多，账号已锁定，请 %1 秒后重试").arg(left));
            return;
        }
        // 锁定到期：解除锁定并清零计数
        m_lockedUntil = QDateTime();
        m_failureCount = 0;
    }

    const bool isAdmin = ui->adminButton->isChecked();
    const QString user = ui->userEdit->text().trimmed();
    const QString pwd = ui->pwdEdit->text();

    // ② 输入校验：非空 + （普通用户）工号格式
    if (user.isEmpty()) {
        showError(isAdmin ? QStringLiteral("请输入管理员账号")
                          : QStringLiteral("请输入工号"));
        return;
    }
    if (!isAdmin) {
        QString hint;
        if (!validateEmpNo(user, hint)) {
            showError(hint);
            return;
        }
    }
    if (pwd.isEmpty()) {
        showError(QStringLiteral("请输入密码"));
        return;
    }

    // ③ 按角色校验账号密码（密码为 SHA-256 加盐哈希比对，库中不存明文）
    QString err;
    if (isAdmin) {
        AdminAccount account;
        if (DatabaseManager::instance().loginAdmin(user, pwd, account, err)) {
            m_session = UserSession();
            m_session.role = UserSession::Admin;
            m_session.adminId = account.id;
            m_session.username = account.username;
            m_session.isSuperAdmin = account.isSuper;   // 三级权限：超级管理员 / 管理员
            m_failureCount = 0;
            m_lockedUntil = QDateTime();
            accept();   // 校验通过 → 进入主界面
            return;
        }
    } else {
        Employee emp;
        if (DatabaseManager::instance().loginEmployee(user, pwd, emp, err)) {
            m_session = UserSession();
            m_session.role = UserSession::Employee;
            m_session.empNo = emp.empNo;
            m_session.name = emp.name;
            m_session.mustChangePwd = emp.mustChangePwd;
            m_failureCount = 0;
            m_lockedUntil = QDateTime();

            // ④ 首次登录必须先修改初始密码（需求文档 2.6 / 验收用例 T05）
            if (emp.mustChangePwd) {
                ChangePwdDialog dlg(m_session, true, this);
                if (dlg.exec() != QDialog::Accepted || !dlg.passwordChanged()) {
                    m_session.clear();
                    showError(QStringLiteral("首次登录需修改初始密码，修改成功后方可进入主界面"));
                    return;
                }
                m_session.mustChangePwd = false;
            }
            accept();
            return;
        }
    }

    // ⑤ 失败处理：err 非空表示数据库故障，err 为空表示账号或密码错误
    if (!err.isEmpty()) {
        showError(QStringLiteral("登录失败：") + err);
        return;
    }
    // 记录失败次数；达到上限时 registerFailure() 已显示锁定提示，不再覆盖文案
    if (!registerFailure())
        showError(QStringLiteral("账号或密码错误，请重试"));   // 文档 2.2 指定文案
}

// 记录登录失败：连续 5 次后锁定 60 秒并禁用登录按钮
// 返回值：true = 本次已触发锁定（提示文案为锁定信息）；false = 尚未锁定
bool logon::registerFailure()
{
    ++m_failureCount;
    if (m_failureCount < kMaxFailures)
        return false;

    m_lockedUntil = QDateTime::currentDateTime().addSecs(kLockSeconds);
    ui->loginButton->setEnabled(false);
    showError(QStringLiteral("连续 %1 次密码错误，账号已锁定 %2 秒，请稍后重试")
                  .arg(kMaxFailures).arg(kLockSeconds));

    // 锁定结束后自动恢复登录按钮（用一次性定时器，避免界面卡死）
    QTimer::singleShot(kLockSeconds * 1000, this, [this]() {
        ui->loginButton->setEnabled(true);
        clearError();
        m_failureCount = 0;
        m_lockedUntil = QDateTime();
    });
    return true;
}
