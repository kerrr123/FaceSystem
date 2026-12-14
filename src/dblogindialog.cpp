// ============================================================================
//  dblogindialog.cpp —— 数据库连接对话框实现（工程原有的降级入口）
//  流程：构造时回填当前参数 → 「测试连接」调用 DatabaseManager::testConnect()
//        （只验证参数，不动现有连接）→ 「确定」把参数写入可执行目录下的
//        db_config.ini，并交由主流程重新 connect()。
//  约定：配置文件以 UTF-8（无 BOM）写出，避免 QSettings 解析异常；
//        参数文件与 exe 同目录，整目录拷贝即可部署。
// ============================================================================
#include "dblogindialog.h"
#include "ui_dblogindialog.h"

#include <QSettings>
#include <QCoreApplication>

namespace {
// 连接参数保存文件：程序目录/db_config.ini
QString settingsPath()
{
    return QCoreApplication::applicationDirPath() + QStringLiteral("/db_config.ini");
}
} // namespace

DbLoginDialog::DbLoginDialog(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::DbLoginDialog)
{
    ui->setupUi(this);

    connect(ui->testConnBtn, &QPushButton::clicked, this, &DbLoginDialog::onTestConnection);
    connect(ui->saveConnBtn, &QPushButton::clicked, this, &DbLoginDialog::onSaveAndConnect);
    connect(ui->closeBtn, &QPushButton::clicked, this, &QDialog::reject);

    fillForm();
    if (DatabaseManager::instance().isConnected()) {
        const DbParams p = DatabaseManager::instance().params();
        setStatus(true, QStringLiteral("当前已连接：%1:%2 / %3（用户 %4）")
                            .arg(p.host).arg(p.port).arg(p.database).arg(p.user));
    }
}

DbLoginDialog::~DbLoginDialog()
{
    delete ui;
}

void DbLoginDialog::loadSavedParams()
{
    QSettings s(settingsPath(), QSettings::IniFormat);
    DbParams p = DatabaseManager::instance().params();   // 默认 = 代码内置预设
    p.host = s.value(QStringLiteral("host"), p.host).toString();
    p.port = s.value(QStringLiteral("port"), p.port).toInt();
    p.user = s.value(QStringLiteral("user"), p.user).toString();
    p.password = s.value(QStringLiteral("password"), p.password).toString();
    p.database = s.value(QStringLiteral("database"), p.database).toString();
    DatabaseManager::instance().setParams(p);
}

void DbLoginDialog::saveCurrentParams()
{
    const DbParams p = DatabaseManager::instance().params();
    QSettings s(settingsPath(), QSettings::IniFormat);
    s.setValue(QStringLiteral("host"), p.host);
    s.setValue(QStringLiteral("port"), p.port);
    s.setValue(QStringLiteral("user"), p.user);
    s.setValue(QStringLiteral("password"), p.password);
    s.setValue(QStringLiteral("database"), p.database);
    s.sync();
}

void DbLoginDialog::fillForm()
{
    const DbParams p = DatabaseManager::instance().params();
    ui->hostEdit->setText(p.host);
    ui->portSpin->setValue(p.port);
    ui->userEdit->setText(p.user);
    ui->passwordEdit->setText(p.password);
    ui->dbEdit->setText(p.database);
}

DbParams DbLoginDialog::readFormParams() const
{
    DbParams p;
    p.host = ui->hostEdit->text().trimmed();
    p.port = ui->portSpin->value();
    p.user = ui->userEdit->text().trimmed();
    p.password = ui->passwordEdit->text();
    p.database = ui->dbEdit->text().trimmed();
    if (p.database.isEmpty())
        p.database = QStringLiteral("face_attendance");
    return p;
}

void DbLoginDialog::setStatus(bool ok, const QString &msg)
{
    ui->dbConnStatusLabel->setTextFormat(Qt::RichText);
    ui->dbConnStatusLabel->setText(
        QStringLiteral("<span style='color:%1;'>%2</span>")
            .arg(ok ? QStringLiteral("#1a7f37") : QStringLiteral("#c02020"),
                 msg.toHtmlEscaped()));
}

void DbLoginDialog::onTestConnection()
{
    QString err;
    const DbParams p = readFormParams();
    if (DatabaseManager::instance().testConnect(p, err)) {
        setStatus(true, QStringLiteral("测试成功：可以连接到 %1:%2")
                            .arg(p.host).arg(p.port));
    } else {
        setStatus(false, err);
    }
}

void DbLoginDialog::onSaveAndConnect()
{
    DatabaseManager::instance().setParams(readFormParams());
    QString err;
    if (!DatabaseManager::instance().connect(err)) {
        setStatus(false, err);
        return;
    }
    saveCurrentParams();   // 记住本次成功参数，方便下次启动自动连接
    const DbParams p = DatabaseManager::instance().params();
    setStatus(true, QStringLiteral("已连接：%1:%2 / %3（用户 %4）")
                        .arg(p.host).arg(p.port).arg(p.database).arg(p.user));
}
