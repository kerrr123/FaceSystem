// ============================================================================
//  databasemanager.cpp —— 数据库连接与表结构（需求文档 8.1 / 8.3，验收用例 T32、T33）
//  放什么：连接 MySQL、自动建库建表、老库缺列自动补齐、默认管理员、老员工补默认密码、
//          清空业务数据与演示数据生成、运行参数（默认密码 / 上班时间）持久化，
//          以及底层 exec / quote / quoteBytes 工具。
//  分工：账号密码校验与管理员账号在 databasemanageraccount.cpp、业务查询与统计在
//        databasemanagerdata.cpp、请假流程在 databasemanagerleave.cpp，
//        四者共享 databasemanager.h 中的同一个类声明。
// ============================================================================
#include "databasemanager.h"
#include "passwordhasher.h"

#include <mysql.h>
#include <QMutexLocker>
#include <QStringList>

// ============ 全局常量定义（声明见 databasemanager.h）============
// 标准上班时间的默认值：09:00:00（可在「演示与维护 → 修改上班时间」调整，运行时以配置为准）
const char kWorkStartTime[] = "09:00:00";
// 员工初始密码默认值（可在「演示与维护 → 修改默认密码」调整，运行时以配置为准）
const char kDefaultEmployeePassword[] = "123456";
// 默认管理员账号 / 密码（需求文档 2.4 第 3 条）
const char kDefaultAdminUser[] = "admin";
const char kDefaultAdminPassword[] = "admin123";

namespace {

// 员工查询的统一列顺序：rowToEmployee() 依赖该顺序，改动时必须同步修改解析代码
const char kEmployeeColumns[] =
    "id, emp_no, name, gender, birth_date, hire_date, department, must_change_pwd";

// 兼容老库：性别列在老库里存的是 '男'/'女' 字符串，新结构是 TINYINT(0=女,1=男)
// 这里统一按“能解析成数字就用数字，否则按中文转换”的方式解析
int parseGender(const char *value)
{
    if (!value)
        return 1;   // 默认男
    const QString s = QString::fromUtf8(value).trimmed();
    if (s == QStringLiteral("女"))
        return 0;
    if (s == QStringLiteral("男"))
        return 1;
    bool ok = false;
    const int n = s.toInt(&ok);
    if (ok)
        return n == 0 ? 0 : 1;
    return 1;
}

// 解析 DATE 列文本：NULL 与 '0000-00-00' 都视为无效日期（界面显示“—”）
QDate parseDate(const char *value)
{
    if (!value)
        return QDate();
    const QString s = QString::fromUtf8(value).trimmed();
    if (s.isEmpty() || s.startsWith(QLatin1Char('0')))
        return QDate();
    return QDate::fromString(s, QStringLiteral("yyyy-MM-dd"));
}

} // namespace

// ============ 派生值计算（需求文档 3.1.2 年龄与司龄）============

// 年龄：当前日期 − 出生日期（未过生日则减 1 岁）
int calcAge(const QDate &birthDate)
{
    if (!birthDate.isValid())
        return -1;   // -1 表示未录入出生日期
    const QDate today = QDate::currentDate();
    int age = today.year() - birthDate.year();
    // 今年的生日还没到 → 年龄减一
    if (today.month() < birthDate.month()
        || (today.month() == birthDate.month() && today.day() < birthDate.day()))
        --age;
    return age < 0 ? 0 : age;
}

// 司龄：当前日期 − 入职日期，显示为“X 年 Y 个月”
QString calcServiceText(const QDate &hireDate)
{
    if (!hireDate.isValid())
        return QStringLiteral("—");
    const QDate today = QDate::currentDate();
    if (hireDate > today)   // 入职日期在未来属于异常数据，不计算
        return QStringLiteral("—");

    int years = today.year() - hireDate.year();
    int months = today.month() - hireDate.month();
    // 当月的入职日还没到 → 本月不算满，月数减一
    if (today.day() < hireDate.day())
        --months;
    if (months < 0) {           // 借位：例如 1 年 -2 个月 → 0 年 10 个月
        --years;
        months += 12;
    }
    if (years < 0) {
        years = 0;
        months = 0;
    }
    return QStringLiteral("%1 年 %2 个月").arg(years).arg(months);
}

// 迟到判定：晚于上班时间即迟到；等于或早于为正常（09:00:00 整不算迟到）
// 单参数版本按"当前配置的上班时间"判定（可在界面里改，见 setWorkStartTime）
bool isLateAt(const QTime &checkTime)
{
    return isLateAt(checkTime, DatabaseManager::instance().workStartTime());
}

// 显式指定基准时间的版本：自测程序用它验证"改了上班时间，判定随之变化"
bool isLateAt(const QTime &checkTime, const QTime &workStart)
{
    if (!checkTime.isValid() || !workStart.isValid())   // 无效时刻不判迟到（防御性处理）
        return false;
    return checkTime > workStart;
}

// ============ 单例 / 生命周期 ============

DatabaseManager::DatabaseManager()
{
    // m_params 使用 DbParams 的默认值：127.0.0.1:3306 / root / 123456 / face_attendance
    // 运行参数初值 = 代码默认值；连接成功后由 loadSettings() 覆盖为 app_setting 表里的配置
    m_workStartTime = QTime::fromString(QString::fromLatin1(kWorkStartTime),
                                        QStringLiteral("HH:mm:ss"));
    m_defaultEmployeePassword = QString::fromLatin1(kDefaultEmployeePassword);
}

DatabaseManager &DatabaseManager::instance()
{
    static DatabaseManager s;
    return s;
}

DatabaseManager::~DatabaseManager()
{
    if (m_conn) {
        mysql_close(static_cast<MYSQL *>(m_conn));
        m_conn = nullptr;
    }
}

// ============ 底层执行工具 ============

// 原始字节执行 SQL（不经过 QString，避免中文/二进制被二次编码）
bool DatabaseManager::exec(const QByteArray &sql, QString &error)
{
    if (!m_conn) {   // 未连接时安全返回，避免空指针崩溃
        error = QStringLiteral("尚未连接数据库，请先连接 MySQL");
        return false;
    }
    if (mysql_real_query(static_cast<MYSQL *>(m_conn), sql.constData(),
                         static_cast<unsigned long>(sql.size())) != 0) {
        error = QString::fromUtf8(mysql_error(static_cast<MYSQL *>(m_conn)));
        return false;
    }
    return true;
}

bool DatabaseManager::exec(const char *sql, QString &error)
{
    return exec(QByteArray(sql), error);
}

// 二进制安全：对原始字节转义后加引号，全程不经过 QString
QByteArray DatabaseManager::quoteBytes(const QByteArray &raw)
{
    if (!m_conn)
        return QByteArray("''");
    QByteArray buf(raw.size() * 2 + 1, '\0');
    const unsigned long n = mysql_real_escape_string(
        static_cast<MYSQL *>(m_conn), buf.data(), raw.constData(),
        static_cast<unsigned long>(raw.size()));
    QByteArray out;
    out.reserve(static_cast<int>(n) + 2);
    out.append('\'');
    out.append(buf.constData(), static_cast<int>(n));
    out.append('\'');
    return out;
}

QByteArray DatabaseManager::quote(const QString &s)
{
    return quoteBytes(s.toUtf8());
}

// 取单个整数结果（COUNT/SUM 等聚合查询）
bool DatabaseManager::scalarInt(const QByteArray &sql, int *out, QString &error)
{
    if (out)
        *out = 0;
    if (!exec(sql, error))
        return false;
    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        if (MYSQL_ROW row = mysql_fetch_row(res)) {
            if (out && row[0])
                *out = atoi(row[0]);
        }
        mysql_free_result(res);
    }
    return true;
}

// 员工查询的公共列清单：所有“按员工列”查询的 SQL 都拼这段，保证列顺序与解析一致
// prefix 非空时给每列加上表别名（如 "e."），供 JOIN 查询使用
QByteArray DatabaseManager::employeeColumns(const char *prefix)
{
    const QByteArray cols(kEmployeeColumns);
    if (!prefix || !*prefix)
        return cols;

    QStringList parts = QString::fromLatin1(cols).split(QStringLiteral(", "));
    for (QString &p : parts)
        p = QString::fromLatin1(prefix) + p;
    return parts.join(QStringLiteral(", ")).toLatin1();
}

// 按固定列顺序把结果行解析成 Employee（列顺序见 kEmployeeColumns）
Employee DatabaseManager::rowToEmployee(char **row){
    Employee e;
    if (!row)
        return e;
    e.id = row[0] ? atoi(row[0]) : 0;
    e.empNo = row[1] ? QString::fromUtf8(row[1]) : QString();
    e.name = row[2] ? QString::fromUtf8(row[2]) : QString();
    e.gender = parseGender(row[3]);
    e.birthDate = parseDate(row[4]);
    e.hireDate = parseDate(row[5]);
    e.department = row[6] ? QString::fromUtf8(row[6]) : QString();
    e.mustChangePwd = row[7] && atoi(row[7]) != 0;
    return e;
}

// ============ 连接与初始化 ============

// 连接 MySQL：自动建库 → 建表 → 兼容老库补列 → 写入默认管理员
bool DatabaseManager::connect(QString &error)
{
    QMutexLocker lock(&m_mutex);

    // 支持重连：先关闭可能存在的旧连接
    if (m_conn) {
        mysql_close(static_cast<MYSQL *>(m_conn));
        m_conn = nullptr;
    }

    MYSQL *c = mysql_init(nullptr);
    if (!c) {
        error = QStringLiteral("初始化 MySQL 失败");
        return false;
    }
    m_conn = c;

    // 短连接超时：主机不可达时快速失败，避免界面长时间假死
    const unsigned int timeout = 3;
    mysql_options(c, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);

    const QByteArray host = m_params.host.toUtf8();
    const QByteArray user = m_params.user.toUtf8();
    const QByteArray pwd  = m_params.password.toUtf8();
    const QByteArray db   = m_params.database.toUtf8();

    // 先不指定库连接，成功后自动建库
    if (!mysql_real_connect(c, host.constData(), user.constData(), pwd.constData(),
                            nullptr, m_params.port, nullptr, 0)) {
        error = QStringLiteral("连接 MySQL 失败(%1:%2): %3")
                    .arg(m_params.host).arg(m_params.port)
                    .arg(QString::fromUtf8(mysql_error(c)));
        mysql_close(c);
        m_conn = nullptr;
        return false;
    }

    const QByteArray createDb =
        QString("CREATE DATABASE IF NOT EXISTS %1 "
                "DEFAULT CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci")
            .arg(m_params.database).toUtf8();
    if (!exec(createDb.constData(), error))
        return false;

    if (mysql_select_db(c, db.constData()) != 0) {
        error = QString::fromUtf8(mysql_error(c));
        return false;
    }

    if (!exec("SET NAMES utf8mb4", error))
        return false;

    // 建表 + 老库补列 + 默认数据
    if (!ensureSchema(error))
        return false;

    // 读出运行参数（默认密码 / 上班时间，见 app_setting 表）到内存副本
    return loadSettings(error);
}

// 仅测试连接参数是否可用（供“测试连接”按钮使用，不影响当前连接）
bool DatabaseManager::testConnect(const DbParams &p, QString &error)
{
    MYSQL *c = mysql_init(nullptr);
    if (!c) {
        error = QStringLiteral("初始化 MySQL 失败");
        return false;
    }

    const unsigned int timeout = 3;
    mysql_options(c, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);

    const QByteArray host = p.host.toUtf8();
    const QByteArray user = p.user.toUtf8();
    const QByteArray pwd  = p.password.toUtf8();

    if (!mysql_real_connect(c, host.constData(), user.constData(), pwd.constData(),
                            nullptr, p.port, nullptr, 0)) {
        error = QStringLiteral("连接失败(%1:%2): %3")
                    .arg(p.host).arg(p.port)
                    .arg(QString::fromUtf8(mysql_error(c)));
        mysql_close(c);
        return false;
    }
    mysql_close(c);
    return true;
}

// 查信息库判断某列是否存在（MySQL 8 不支持 ADD COLUMN IF NOT EXISTS）
bool DatabaseManager::columnExists(const char *table, const char *column,
                                   bool &exists, QString &error)
{
    exists = false;
    QByteArray q("SELECT COUNT(*) FROM information_schema.COLUMNS "
                 "WHERE TABLE_SCHEMA=");
    q += quote(m_params.database);
    q += " AND TABLE_NAME=";
    q += quote(QString::fromLatin1(table));
    q += " AND COLUMN_NAME=";
    q += quote(QString::fromLatin1(column));

    int n = 0;
    if (!scalarInt(q, &n, error))
        return false;
    exists = n > 0;
    return true;
}

// 老库升级：列不存在时自动 ALTER TABLE 补列
bool DatabaseManager::ensureColumn(const char *table, const char *column,
                                   const char *definition, QString &error)
{
    bool exists = false;
    if (!columnExists(table, column, exists, error))
        return false;
    if (exists)
        return true;   // 列已存在（新库或已升级过的库）→ 无需改动

    QByteArray alt("ALTER TABLE ");
    alt += table;
    alt += " ADD COLUMN ";
    alt += column;
    alt += ' ';
    alt += definition;
    return exec(alt, error);
}

// 建表 + 老库补列 + 默认管理员 + 老员工默认密码（需求文档 8.3）
bool DatabaseManager::ensureSchema(QString &error)
{
    // ---------- ① 按文档 8.1 建表（已存在则跳过）----------
    const char *tables[] = {
        // admin 表：管理员账号（密码加盐哈希，不存明文）
        // is_super 区分三级权限的最上层：1=超级管理员（默认 admin），0=普通管理员
        "CREATE TABLE IF NOT EXISTS admin ("
        "  id INT AUTO_INCREMENT PRIMARY KEY,"
        "  username VARCHAR(32) NOT NULL UNIQUE,"
        "  password_hash VARCHAR(128) NOT NULL,"
        "  salt VARCHAR(32) NOT NULL,"
        "  is_super TINYINT NOT NULL DEFAULT 0,"
        "  created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4",

        // employee 表：工号 + 生日/入职日期（年龄司龄动态算）+ 登录密码列
        "CREATE TABLE IF NOT EXISTS employee ("
        "  id INT AUTO_INCREMENT PRIMARY KEY,"
        "  emp_no VARCHAR(4) NOT NULL UNIQUE,"
        "  name VARCHAR(32) NOT NULL,"
        "  gender TINYINT NOT NULL DEFAULT 1,"
        "  birth_date DATE NULL,"
        "  hire_date DATE NULL,"
        "  department VARCHAR(64) NULL,"
        "  password_hash VARCHAR(128) NULL,"
        "  salt VARCHAR(32) NULL,"
        "  must_change_pwd TINYINT NOT NULL DEFAULT 0,"
        "  created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4",

        // face_sample 表：人脸样本（序列化图像字节流）
        "CREATE TABLE IF NOT EXISTS face_sample ("
        "  id INT AUTO_INCREMENT PRIMARY KEY,"
        "  emp_no VARCHAR(4) NOT NULL,"
        "  sample_data LONGBLOB NOT NULL,"
        "  created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "  CONSTRAINT fk_face_emp FOREIGN KEY (emp_no)"
        "    REFERENCES employee(emp_no) ON DELETE CASCADE"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4",

        // attendance 表：打卡流水（is_late 0=正常 1=迟到，缺勤由统计得出）
        "CREATE TABLE IF NOT EXISTS attendance ("
        "  id INT AUTO_INCREMENT PRIMARY KEY,"
        "  emp_no VARCHAR(4) NOT NULL,"
        "  check_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "  is_late TINYINT NOT NULL DEFAULT 0,"
        "  created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "  KEY idx_att_time (check_time),"
        "  CONSTRAINT fk_att_emp FOREIGN KEY (emp_no)"
        "    REFERENCES employee(emp_no) ON DELETE CASCADE"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4",

        // leave_request 表：请假申请与审批（status 0=待审批 1=已通过 2=已驳回）
        // 说明：emp_no 用 VARCHAR(32) 以兼容老库 employee 列宽；不建外键（新老库列宽不一致），
        //       删除员工时由 deleteEmployee() 在应用层一并清理请假记录。
        "CREATE TABLE IF NOT EXISTS leave_request ("
        "  id INT AUTO_INCREMENT PRIMARY KEY,"
        "  emp_no VARCHAR(32) NOT NULL,"
        "  leave_type VARCHAR(16) NOT NULL DEFAULT '事假',"
        "  start_date DATE NOT NULL,"
        "  end_date DATE NOT NULL,"
        "  days INT NOT NULL DEFAULT 1,"
        "  reason VARCHAR(255) NOT NULL DEFAULT '',"
        "  status TINYINT NOT NULL DEFAULT 0,"
        "  apply_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "  reviewer VARCHAR(32) NULL,"
        "  review_time DATETIME NULL,"
        "  review_remark VARCHAR(255) NULL,"
        "  KEY idx_leave_emp (emp_no),"
        "  KEY idx_leave_range (start_date, end_date),"
        "  KEY idx_leave_status (status)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4",
    };
    for (const char *sql : tables) {
        if (!exec(sql, error))
            return false;
    }

    // ---------- ② 老库补列（T32：employee 缺 密码/性别/日期 列）----------
    // 说明：老库里 gender 已存在但类型是 VARCHAR('男'/'女')，补列逻辑会自动跳过，
    //       读取时由 parseGender() 兼容两种存法，因此无需改老列类型，保证数据零丢失。
    if (!ensureColumn("employee", "gender", "TINYINT NOT NULL DEFAULT 1", error)
        || !ensureColumn("employee", "birth_date", "DATE NULL", error)
        || !ensureColumn("employee", "hire_date", "DATE NULL", error)
        || !ensureColumn("employee", "department", "VARCHAR(64) NULL", error)
        || !ensureColumn("employee", "password_hash", "VARCHAR(128) NULL", error)
        || !ensureColumn("employee", "salt", "VARCHAR(32) NULL", error)
        || !ensureColumn("employee", "must_change_pwd", "TINYINT NOT NULL DEFAULT 0", error))
        return false;

    // T33：attendance 缺 is_late 列 → 补列，历史记录默认 0（正常）
    if (!ensureColumn("attendance", "is_late", "TINYINT NOT NULL DEFAULT 0", error)
        || !ensureColumn("attendance", "created_at",
                         "DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP", error))
        return false;

    // 老库 admin 表缺 is_super 列 → 补列（默认 0 = 普通管理员），
    // 具体哪个账号成为超级管理员由后续 ensureSuperAdmin() 决定
    if (!ensureColumn("admin", "is_super", "TINYINT NOT NULL DEFAULT 0", error))
        return false;

    // ---------- ③ 人脸样本表：老库用 image 列，新结构用 sample_data ----------
    if (!ensureColumn("face_sample", "sample_data", "LONGBLOB NULL", error))
        return false;
    if (!columnExists("face_sample", "image", m_faceSampleHasLegacyImage, error))
        return false;
    if (m_faceSampleHasLegacyImage) {
        // 老样本搬到新列（不删老列，保证可回退且不丢数据）
        if (!exec("UPDATE face_sample SET sample_data=image WHERE sample_data IS NULL", error))
            return false;
    }

    // ---------- ④ 默认管理员 admin / admin123（首个账号即超级管理员）----------
    if (!ensureDefaultAdmin(error))
        return false;

    // ---------- ⑤ 保证 admin 表里至少有一个超级管理员（老库升级时补）----------
    if (!ensureSuperAdmin(error))
        return false;

    // ---------- ⑥ 老库员工补默认密码（默认 123456，首次登录须改密）----------
    if (!fillLegacyEmployeePasswords(error))
        return false;

    // ---------- ⑦ 运行参数表 app_setting（默认密码 / 上班时间，F10）----------
    return ensureSettingTable(error);
}

// admin 表为空时插入默认管理员：admin / admin123（SHA-256 加盐，直接置为超级管理员）
bool DatabaseManager::ensureDefaultAdmin(QString &error)
{
    int n = 0;
    if (!scalarInt("SELECT COUNT(*) FROM admin", &n, error))
        return false;
    if (n > 0)
        return true;

    const QString salt = PasswordHasher::makeSalt();
    const QString hash = PasswordHasher::hashPassword(
        QString::fromLatin1(kDefaultAdminPassword), salt);

    QByteArray sql("INSERT INTO admin (username, password_hash, salt, is_super) VALUES (");
    sql += quote(QString::fromLatin1(kDefaultAdminUser));
    sql += ", ";
    sql += quote(hash);
    sql += ", ";
    sql += quote(salt);
    sql += ", 1)";
    return exec(sql, error);
}

// 保证 admin 表中至少存在一个超级管理员（三级权限的最上层）：
//   ① 已有 is_super=1 的账号 → 直接返回；
//   ② 否则优先把默认账号 admin 提升为超级管理员；
//   ③ 若默认账号不存在（账号被改名），则把最早创建的管理员提升为超级管理员。
bool DatabaseManager::ensureSuperAdmin(QString &error)
{
    int n = 0;
    if (!scalarInt("SELECT COUNT(*) FROM admin WHERE is_super=1", &n, error))
        return false;
    if (n > 0)
        return true;

    QByteArray promote("UPDATE admin SET is_super=1 WHERE username=");
    promote += quote(QString::fromLatin1(kDefaultAdminUser));
    if (!exec(promote, error))
        return false;
    if (mysql_affected_rows(static_cast<MYSQL *>(m_conn)) > 0)
        return true;

    // 兜底：把 id 最小的管理员提升为超级管理员
    return exec("UPDATE admin SET is_super=1 ORDER BY id LIMIT 1", error);
}

// 老库兼容：尚未设置密码的老员工统一写入默认密码 123456，并标记首次登录需改密
bool DatabaseManager::fillLegacyEmployeePasswords(QString &error)
{
    if (!exec("SELECT emp_no FROM employee "
              "WHERE password_hash IS NULL OR password_hash=''", error))
        return false;

    QStringList pending;   // 待补密码的工号（先收集再逐条更新，避免边查边写）
    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        while (MYSQL_ROW row = mysql_fetch_row(res)) {
            if (row[0])
                pending << QString::fromUtf8(row[0]);
        }
        mysql_free_result(res);
    }

    // 每个员工使用各自独立的盐（需求文档 2.4 第 2 条）
    for (const QString &empNo : pending) {
        const QString salt = PasswordHasher::makeSalt();
        const QString hash = PasswordHasher::hashPassword(
            QString::fromLatin1(kDefaultEmployeePassword), salt);

        QByteArray sql("UPDATE employee SET password_hash=");
        sql += quote(hash);
        sql += ", salt=";
        sql += quote(salt);
        sql += ", must_change_pwd=1 WHERE emp_no=";
        sql += quote(empNo);
        if (!exec(sql, error))
            return false;
    }
    return true;
}

// ============ 运行参数（app_setting 表，F10 演示与维护）============

// 建 app_setting 表并写入两条默认运行参数（幂等：已存在则不覆盖用户改过的值）
bool DatabaseManager::ensureSettingTable(QString &error)
{
    if (!exec("CREATE TABLE IF NOT EXISTS app_setting ("
              " k VARCHAR(64) NOT NULL PRIMARY KEY,"
              " v VARCHAR(255) NOT NULL,"
              " updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP"
              " ON UPDATE CURRENT_TIMESTAMP"
              ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4", error))
        return false;

    // INSERT IGNORE：只补默认值，已经存在的键保持原值（老库升级/重复启动都安全）
    QByteArray sql("INSERT IGNORE INTO app_setting (k, v) VALUES ('work_start_time', ");
    sql += quote(QString::fromLatin1(kWorkStartTime));
    sql += "), ('default_employee_password', ";
    sql += quote(QString::fromLatin1(kDefaultEmployeePassword));
    sql += ')';
    if (!exec(sql, error))
        return false;

    // 内存副本先落到代码默认值，随后由 connect() 调用 loadSettings() 覆盖为库中配置
    m_workStartTime = QTime::fromString(QString::fromLatin1(kWorkStartTime),
                                        QStringLiteral("HH:mm:ss"));
    m_defaultEmployeePassword = QString::fromLatin1(kDefaultEmployeePassword);
    return true;
}

// 从 app_setting 读出运行参数（缺失或非法值保留默认值，保证界面永远有可用值）
bool DatabaseManager::loadSettings(QString &error)
{
    if (!exec("SELECT k, v FROM app_setting", error))
        return false;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        while (MYSQL_ROW row = mysql_fetch_row(res)) {
            if (!row[0] || !row[1])
                continue;
            const QString key = QString::fromUtf8(row[0]);
            const QString val = QString::fromUtf8(row[1]);
            if (key == QStringLiteral("work_start_time")) {
                const QTime t = QTime::fromString(val, QStringLiteral("HH:mm:ss"));
                if (t.isValid())
                    m_workStartTime = t;
            } else if (key == QStringLiteral("default_employee_password")) {
                if (val.length() >= 6)   // 长度不足的脏数据直接忽略
                    m_defaultEmployeePassword = val;
            }
        }
        mysql_free_result(res);
    }
    return true;
}

// 写入单个运行参数（UPSERT：不存在则插入、存在则更新）
bool DatabaseManager::saveSetting(const QString &key, const QString &value, QString &error)
{
    QByteArray sql("INSERT INTO app_setting (k, v) VALUES (");
    sql += quote(key);
    sql += ", ";
    sql += quote(value);
    sql += ") ON DUPLICATE KEY UPDATE v=VALUES(v)";
    return exec(sql, error);
}

// 当前上班时间（未连接数据库时回退到代码默认值 09:00:00）
// 说明：只读一个 QTime 值拷贝，不加锁，供 isLateAt() 等高频调用使用
QTime DatabaseManager::workStartTime() const
{
    return m_workStartTime.isValid()
               ? m_workStartTime
               : QTime::fromString(QString::fromLatin1(kWorkStartTime),
                                   QStringLiteral("HH:mm:ss"));
}

// 当前员工初始密码默认值（为空时回退到代码默认值 123456）
QString DatabaseManager::defaultEmployeePassword() const
{
    return m_defaultEmployeePassword.isEmpty()
               ? QString::fromLatin1(kDefaultEmployeePassword)
               : m_defaultEmployeePassword;
}

// 修改上班时间：校验 → 写库 → 更新内存副本（立刻对后续打卡判定生效）
bool DatabaseManager::setWorkStartTime(const QTime &time, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    if (!time.isValid()) {
        error = QStringLiteral("请输入有效的时间，格式如 08:30 或 08:30:00");
        return false;
    }
    if (!saveSetting(QStringLiteral("work_start_time"),
                     time.toString(QStringLiteral("HH:mm:ss")), error))
        return false;
    m_workStartTime = time;
    return true;
}

// 修改员工初始密码默认值：至少 6 位 → 写库 → 更新内存副本
bool DatabaseManager::setDefaultEmployeePassword(const QString &password, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    const QString pwd = password.trimmed();
    if (pwd.length() < 6) {
        error = QStringLiteral("初始密码长度至少 6 位");
        return false;
    }
    if (!saveSetting(QStringLiteral("default_employee_password"), pwd, error))
        return false;
    m_defaultEmployeePassword = pwd;
    return true;
}

// ============ 演示 / 维护功能 ============

// 演示员工工号规则：1~2 位纯数字（真实员工用 4 位工号），用于"清空演示数据"精确识别
bool DatabaseManager::isDemoEmployeeNo(const QString &empNo)
{
    const QString t = empNo.trimmed();
    if (t.isEmpty() || t.length() > 2)
        return false;
    for (const QChar &c : t) {
        if (!c.isDigit())
            return false;
    }
    return true;
}

// 只清空"演示员工"（工号 1~2 位数字，即 initDemoData 生成的 1~20），
// 真实员工（4 位工号）及其考勤、请假记录完全不受影响；removed 回传删除的员工数
bool DatabaseManager::clearDemoData(int &removed, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    removed = 0;

    // 演示员工的判定条件与 isDemoEmployeeNo() 同口径：工号长度 ≤ 2
    const QByteArray cond = "CHAR_LENGTH(emp_no) <= 2";
    if (!scalarInt(QByteArray("SELECT COUNT(*) FROM employee WHERE ") + cond,
                   &removed, error))
        return false;

    // 先清子表再清员工表：face_sample / attendance 由外键级联其实也会清，
    // 但显式删除更直观；leave_request 未建外键，必须显式清理（与 deleteEmployee 同一策略）
    const char *children[] = { "face_sample", "attendance", "leave_request" };
    for (const char *table : children) {
        QByteArray sql("DELETE FROM ");
        sql += table;
        sql += " WHERE emp_no IN (SELECT emp_no FROM employee WHERE ";
        sql += cond;
        sql += ')';
        if (!exec(sql, error))
            return false;
    }

    QByteArray del("DELETE FROM employee WHERE ");
    del += cond;
    return exec(del, error);
}

// 一键清空业务数据（员工/人脸样本/考勤）
bool DatabaseManager::clearAllData(QString &error)
{
    QMutexLocker lock(&m_mutex);
    // 先清子表再清员工表（外键安全），最后让自增 id 从 1 重新开始
    if (!exec("DELETE FROM face_sample", error))
        return false;
    if (!exec("DELETE FROM attendance", error))
        return false;
    if (!exec("DELETE FROM leave_request", error))   // 请假表未建外键，应用层显式清理
        return false;
    if (!exec("DELETE FROM employee", error))
        return false;
    if (!exec("ALTER TABLE employee AUTO_INCREMENT = 1", error))
        return false;
    return true;
}

// 演示数据：生成 20 名虚拟员工（工号 1~20）+ 今天的正常/迟到/缺勤/请假混合考勤
// 分布：前 9 人正常（上班时间前打卡）、中间 6 人迟到（上班时间后打卡）、
//       第 16~17 人今天请假（写入“已批准”的请假申请，不写打卡记录）、其余 3 人缺勤
// 工号规则：**1 位或 2 位数字**（1~20），而真实员工统一是 4 位工号 ——
//           于是"清空演示数据"（clearDemoData）可以只删演示员工、不碰真实数据
bool DatabaseManager::initDemoData(int *outNormal, int *outLate, int *outAbsent,
                                   int *outOnLeave, QString &error)
{
    QMutexLocker lock(&m_mutex);
    if (outNormal)  *outNormal = 0;
    if (outLate)    *outLate = 0;
    if (outAbsent)  *outAbsent = 0;
    if (outOnLeave) *outOnLeave = 0;

    static const char *names[20] = {
        "张伟", "王芳", "李娜", "刘洋", "陈静", "杨帆", "赵磊", "黄敏",
        "周杰", "吴雪", "徐强", "孙丽", "马超", "朱婷", "胡军", "郭涛",
        "何平", "高翔", "林悦", "罗刚"
    };
    static const char *depts[6] = {
        "研发部", "人事部", "财务部", "市场部", "行政部", "客服部"
    };

    const QDate today = QDate::currentDate();
    // 打卡时间以"当前配置的上班时间"为基准偏移（可在演示与维护里修改）
    const QTime start = workStartTime();
    int normalCnt = 0, lateCnt = 0, absentCnt = 0, leaveCnt = 0;

    for (int i = 0; i < 20; ++i) {
        const QString no = QString::number(i + 1);   // 工号 1~20：1 位或 2 位数字

        // 先删除可能残留的同号员工（级联清掉旧样本/考勤），保证可重复初始化
        QByteArray del("DELETE FROM employee WHERE emp_no=");
        del += quote(no);
        if (!exec(del, error))
            return false;

        // 请假表没有外键（见建表说明），这里显式清掉该工号的历史请假，同样保证可重复执行
        QByteArray delLeave("DELETE FROM leave_request WHERE emp_no=");
        delLeave += quote(no);
        if (!exec(delLeave, error))
            return false;

        // 生日 / 入职日期：用于验证“年龄、司龄动态计算”（需求文档 3.1.2）
        const QDate birth = today.addYears(-(23 + (i * 3) % 16))
                                 .addDays(-((i * 11) % 300));
        const QDate hire  = today.addYears(-((i * 2) % 9))
                                 .addMonths(-((i * 5) % 12));

        // 演示员工密码取"当前配置的初始密码默认值"（must_change_pwd=0，便于演示直接登录）
        const QString salt = PasswordHasher::makeSalt();
        const QString hash = PasswordHasher::hashPassword(defaultEmployeePassword(), salt);

        QByteArray ins("INSERT INTO employee "
                       "(emp_no, name, gender, birth_date, hire_date, department,"
                       " password_hash, salt, must_change_pwd) VALUES (");
        ins += quote(no);
        ins += ", ";
        ins += quote(QString::fromUtf8(names[i]));
        ins += ", ";
        ins += QByteArray::number(i % 2 == 0 ? 1 : 0);   // 性别：1=男 0=女
        ins += ", ";
        ins += quote(birth.toString(QStringLiteral("yyyy-MM-dd")));
        ins += ", ";
        ins += quote(hire.toString(QStringLiteral("yyyy-MM-dd")));
        ins += ", ";
        ins += quote(QString::fromUtf8(depts[i % 6]));
        ins += ", ";
        ins += quote(hash);
        ins += ", ";
        ins += quote(salt);
        ins += ", 0)";
        if (!exec(ins, error))
            return false;

        // 考勤状态：0=正常 1=迟到 2=缺勤 3=请假（已批准，不写打卡记录）
        // 分布：前 9 人正常、中间 6 人迟到、第 16~17 人今天请假、其余 3 人缺勤
        int status;
        if (i < 9)       status = 0;
        else if (i < 15) status = 1;
        else if (i < 17) status = 3;
        else             status = 2;

        if (status == 2) {
            ++absentCnt;
            continue;
        }

        // 请假样例：写一条覆盖今天的“已通过”请假申请，
        // 用于演示「请假申请 → 审批 → 统计口径」整条链路
        if (status == 3) {
            ++leaveCnt;
            QByteArray lv("INSERT INTO leave_request (emp_no, leave_type, start_date, end_date,"
                          " days, reason, status, apply_time, reviewer, review_time,"
                          " review_remark) VALUES (");
            lv += quote(no);
            lv += ", ";
            lv += quote(QStringLiteral("事假"));
            lv += ", ";
            lv += quote(today.toString(QStringLiteral("yyyy-MM-dd")));
            lv += ", ";
            lv += quote(today.toString(QStringLiteral("yyyy-MM-dd")));
            lv += ", 1, ";
            lv += quote(QStringLiteral("演示数据：家中有事，请假一天"));
            lv += ", 1, NOW(), ";
            lv += quote(QString::fromLatin1(kDefaultAdminUser));
            lv += ", NOW(), ";
            lv += quote(QStringLiteral("已同意"));
            lv += ')';
            if (!exec(lv, error))
                return false;
            continue;
        }

        // 正常：期限前 5~19 分钟；迟到：期限后 5~24 分钟
        const QDateTime punchTime =
            (status == 0) ? QDateTime(today, start.addSecs(-(5 + (i % 15)) * 60))
                          : QDateTime(today, start.addSecs(+(5 + (i % 20)) * 60));
        if (status == 0) ++normalCnt; else ++lateCnt;

        QByteArray att("INSERT INTO attendance (emp_no, check_time, is_late) VALUES (");
        att += quote(no);
        att += ", ";
        att += quote(punchTime.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
        att += ", ";
        att += QByteArray::number(status == 1 ? 1 : 0);
        att += ')';
        if (!exec(att, error))
            return false;
    }

    if (outNormal) *outNormal = normalCnt;
    if (outLate)   *outLate = lateCnt;
    if (outAbsent) *outAbsent = absentCnt;
    if (outOnLeave) *outOnLeave = leaveCnt;
    return true;
}
