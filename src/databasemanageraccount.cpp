// ============================================================================
//  databasemanageraccount.cpp —— 登录认证与密码管理（F01 用户登录 / F07 密码管理）
//  放什么：管理员登录、员工登录、修改本人密码、管理员重置员工密码、首登改密标记查询。
//  对应需求文档：2.2 登录流程 / 2.4 密码安全 / 验收用例 T01–T03、T05、T12
//  约定：账号或密码错误时返回 false 且 error 保持为空串，
//        由界面统一提示“账号或密码错误，请重试”；error 非空表示真正的数据库故障。
// ============================================================================
#include "databasemanager.h"
#include "passwordhasher.h"

#include <mysql.h>
#include <QMutexLocker>

// ============ 管理员登录（需求文档 2.2 登录流程）============
// 登录成功时连 is_super 一起带出：三级权限由此判定
//   超级管理员（is_super=1）> 管理员（is_super=0）> 普通用户
bool DatabaseManager::loginAdmin(const QString &username, const QString &password,
                                 AdminAccount &out, QString &error)
{
    QMutexLocker lock(&m_mutex);
    out = AdminAccount();
    error.clear();

    const QString user = username.trimmed();
    if (user.isEmpty() || password.isEmpty())
        return false;   // 空输入由界面先做非空校验，这里直接判失败

    // 只取哈希与盐，明文密码永远不落库（需求文档 2.4 第 1 条）
    QByteArray sql("SELECT id, password_hash, salt, is_super, created_at FROM admin"
                   " WHERE username=");
    sql += quote(user);
    if (!exec(sql, error))
        return false;

    bool ok = false;
    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        if (MYSQL_ROW row = mysql_fetch_row(res)) {
            const QString hash = row[1] ? QString::fromUtf8(row[1]) : QString();
            const QString salt = row[2] ? QString::fromUtf8(row[2]) : QString();
            // SHA256(输入密码 + 盐) 与库中哈希比对
            if (PasswordHasher::verifyPassword(password, salt, hash)) {
                out.id = row[0] ? atoi(row[0]) : 0;
                out.username = user;
                out.isSuper = row[3] && atoi(row[3]) != 0;
                if (row[4])
                    out.createdAt = QDateTime::fromString(
                        QString::fromUtf8(row[4]), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
                ok = true;
            }
        }
        mysql_free_result(res);
    }
    return ok;
}

// ============ 普通用户登录（工号 + 密码）============
bool DatabaseManager::loginEmployee(const QString &empNo, const QString &password,
                                    Employee &out, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    out = Employee();

    const QString no = empNo.trimmed();
    if (no.isEmpty() || password.isEmpty())
        return false;

    // 员工公共列 + 密码哈希与盐（后两列由本函数单独解析）
    QByteArray sql("SELECT ");
    sql += employeeColumns();
    sql += ", password_hash, salt FROM employee WHERE emp_no=";
    sql += quote(no);
    if (!exec(sql, error))
        return false;

    bool ok = false;
    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        if (MYSQL_ROW row = mysql_fetch_row(res)) {
            const QString hash = row[8] ? QString::fromUtf8(row[8]) : QString();
            const QString salt = row[9] ? QString::fromUtf8(row[9]) : QString();
            // password_hash 为 NULL 表示该账号尚未设置密码 → 不可登录（需求文档 2.6）
            if (PasswordHasher::verifyPassword(password, salt, hash)) {
                out = rowToEmployee(row);
                ok = true;
            }
        }
        mysql_free_result(res);
    }
    return ok;
}

// ============ 修改管理员密码（F07）============
bool DatabaseManager::changeAdminPassword(int adminId, const QString &oldPwd,
                                          const QString &newPwd, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    if (newPwd.isEmpty()) {
        error = QStringLiteral("新密码不能为空");
        return false;
    }

    // ① 先取出当前盐与哈希，校验旧密码
    QByteArray q("SELECT password_hash, salt FROM admin WHERE id=");
    q += QByteArray::number(adminId);
    if (!exec(q, error))
        return false;

    QString oldSalt, oldHash;
    bool found = false;
    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        if (MYSQL_ROW row = mysql_fetch_row(res)) {
            oldHash = row[0] ? QString::fromUtf8(row[0]) : QString();
            oldSalt = row[1] ? QString::fromUtf8(row[1]) : QString();
            found = true;
        }
        mysql_free_result(res);
    }
    if (!found) {
        error = QStringLiteral("管理员账号不存在");
        return false;
    }
    if (!PasswordHasher::verifyPassword(oldPwd, oldSalt, oldHash)) {
        error = QStringLiteral("原密码不正确");
        return false;
    }

    // ② 换新盐重新计算哈希后写回
    const QString newSalt = PasswordHasher::makeSalt();
    const QString newHash = PasswordHasher::hashPassword(newPwd, newSalt);

    QByteArray up("UPDATE admin SET password_hash=");
    up += quote(newHash);
    up += ", salt=";
    up += quote(newSalt);
    up += " WHERE id=";
    up += QByteArray::number(adminId);
    return exec(up, error);
}

// ============ 修改员工本人密码（F07；员工首次登录强制改密 T05）============
bool DatabaseManager::changeEmployeePassword(const QString &empNo, const QString &oldPwd,
                                             const QString &newPwd, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    if (newPwd.isEmpty()) {
        error = QStringLiteral("新密码不能为空");
        return false;
    }

    // ① 校验旧密码
    QByteArray q("SELECT password_hash, salt FROM employee WHERE emp_no=");
    q += quote(empNo.trimmed());
    if (!exec(q, error))
        return false;

    QString oldSalt, oldHash;
    bool found = false;
    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        if (MYSQL_ROW row = mysql_fetch_row(res)) {
            oldHash = row[0] ? QString::fromUtf8(row[0]) : QString();
            oldSalt = row[1] ? QString::fromUtf8(row[1]) : QString();
            found = true;
        }
        mysql_free_result(res);
    }
    if (!found) {
        error = QStringLiteral("员工不存在");
        return false;
    }
    if (!PasswordHasher::verifyPassword(oldPwd, oldSalt, oldHash)) {
        error = QStringLiteral("原密码不正确");
        return false;
    }

    // ② 写入新盐/新哈希，并清除“首次登录须改密”标记
    const QString newSalt = PasswordHasher::makeSalt();
    const QString newHash = PasswordHasher::hashPassword(newPwd, newSalt);

    QByteArray up("UPDATE employee SET password_hash=");
    up += quote(newHash);
    up += ", salt=";
    up += quote(newSalt);
    up += ", must_change_pwd=0 WHERE emp_no=";
    up += quote(empNo.trimmed());
    return exec(up, error);
}

// ============ 管理员重置员工密码（T12）============
// 重置后 must_change_pwd=1：员工下次登录会被要求修改密码
bool DatabaseManager::resetEmployeePassword(const QString &empNo, const QString &newPwd,
                                            QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();

    const QString salt = PasswordHasher::makeSalt();
    const QString hash = PasswordHasher::hashPassword(newPwd, salt);

    QByteArray up("UPDATE employee SET password_hash=");
    up += quote(hash);
    up += ", salt=";
    up += quote(salt);
    up += ", must_change_pwd=1 WHERE emp_no=";
    up += quote(empNo.trimmed());
    if (!exec(up, error))
        return false;

    // 影响行数为 0 说明工号不存在
    if (mysql_affected_rows(static_cast<MYSQL *>(m_conn)) == 0) {
        error = QStringLiteral("员工不存在：%1").arg(empNo);
        return false;
    }
    return true;
}

// ============ 查询是否仍需首次改密（T05）============
bool DatabaseManager::needChangePassword(const QString &empNo, bool &need, QString &error)
{
    QMutexLocker lock(&m_mutex);
    need = false;

    QByteArray q("SELECT must_change_pwd FROM employee WHERE emp_no=");
    q += quote(empNo.trimmed());
    if (!exec(q, error))
        return false;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        if (MYSQL_ROW row = mysql_fetch_row(res))
            need = row[0] && atoi(row[0]) != 0;
        mysql_free_result(res);
    }
    return true;
}

// ============================================================================
//  管理员账号管理（三级权限：超级管理员 > 管理员 > 普通用户）
//  说明：这几项只应由超级管理员调用，界面侧通过页签可见性做第一层限制，
//        数据层在这里再做一次自我保护（例如不允许删掉最后一个超级管理员）。
// ============================================================================

// 管理员列表（超级管理员排在最前，便于识别）
QVector<AdminAccount> DatabaseManager::listAdmins(QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    QVector<AdminAccount> out;

    if (!exec("SELECT id, username, is_super, created_at FROM admin"
              " ORDER BY is_super DESC, id", error))
        return out;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        while (MYSQL_ROW row = mysql_fetch_row(res)) {
            AdminAccount a;
            a.id = row[0] ? atoi(row[0]) : 0;
            a.username = row[1] ? QString::fromUtf8(row[1]) : QString();
            a.isSuper = row[2] && atoi(row[2]) != 0;
            if (row[3])
                a.createdAt = QDateTime::fromString(QString::fromUtf8(row[3]),
                                                   QStringLiteral("yyyy-MM-dd HH:mm:ss"));
            out.push_back(a);
        }
        mysql_free_result(res);
    }
    return out;
}

// 新增管理员账号：账号名唯一、密码同样走加盐哈希；新建账号一律是普通管理员（is_super=0）
bool DatabaseManager::addAdmin(const QString &username, const QString &password, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();

    const QString user = username.trimmed();
    if (user.isEmpty()) {
        error = QStringLiteral("请输入管理员账号");
        return false;
    }
    if (password.length() < 6) {
        error = QStringLiteral("密码长度至少 6 位");
        return false;
    }

    // 账号唯一性检查
    {
        QByteArray q("SELECT COUNT(*) FROM admin WHERE username=");
        q += quote(user);
        int n = 0;
        if (!scalarInt(q, &n, error))
            return false;
        if (n > 0) {
            error = QStringLiteral("该账号已存在：%1").arg(user);
            return false;
        }
    }

    const QString salt = PasswordHasher::makeSalt();
    const QString hash = PasswordHasher::hashPassword(password, salt);

    QByteArray sql("INSERT INTO admin (username, password_hash, salt, is_super) VALUES (");
    sql += quote(user);
    sql += ", ";
    sql += quote(hash);
    sql += ", ";
    sql += quote(salt);
    sql += ", 0)";   // 新建的均为普通管理员，需管理其他管理员时由超级管理员操作
    return exec(sql, error);
}

// 删除管理员账号：禁止删除超级管理员（含自己），也禁止把超级管理员删到一个不剩
bool DatabaseManager::deleteAdmin(int adminId, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();

    // 先确认目标账号存在并读取其角色
    bool targetIsSuper = false;
    {
        QByteArray q("SELECT is_super FROM admin WHERE id=");
        q += QByteArray::number(adminId);
        if (!exec(q, error))
            return false;
        bool found = false;
        if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
            if (MYSQL_ROW row = mysql_fetch_row(res)) {
                found = true;
                targetIsSuper = row[0] && atoi(row[0]) != 0;
            }
            mysql_free_result(res);
        }
        if (!found) {
            error = QStringLiteral("管理员账号不存在");
            return false;
        }
    }
    if (targetIsSuper) {
        error = QStringLiteral("超级管理员账号不可删除");
        return false;
    }

    QByteArray sql("DELETE FROM admin WHERE id=");
    sql += QByteArray::number(adminId);
    if (!exec(sql, error))
        return false;
    if (mysql_affected_rows(static_cast<MYSQL *>(m_conn)) == 0) {
        error = QStringLiteral("管理员账号不存在");
        return false;
    }
    return true;
}

// 重置指定管理员的密码（超级管理员操作）：换新盐、写新哈希
bool DatabaseManager::resetAdminPassword(int adminId, const QString &newPassword,
                                         QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();

    if (newPassword.length() < 6) {
        error = QStringLiteral("密码长度至少 6 位");
        return false;
    }

    const QString salt = PasswordHasher::makeSalt();
    const QString hash = PasswordHasher::hashPassword(newPassword, salt);

    QByteArray sql("UPDATE admin SET password_hash=");
    sql += quote(hash);
    sql += ", salt=";
    sql += quote(salt);
    sql += " WHERE id=";
    sql += QByteArray::number(adminId);
    if (!exec(sql, error))
        return false;
    if (mysql_affected_rows(static_cast<MYSQL *>(m_conn)) == 0) {
        error = QStringLiteral("管理员账号不存在");
        return false;
    }
    return true;
}

// 管理员账号总数（「注册管理员账户」页签列表标题用）
int DatabaseManager::adminCount(QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    int n = 0;
    if (!scalarInt("SELECT COUNT(*) FROM admin", &n, error))
        return 0;
    return n;
}
