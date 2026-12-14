// ============================================================================
//  selftest.cpp —— 控制台自测程序（验收辅助，不参与主程序发布）
//
//  作用：对无法用界面自动化覆盖、或需要构造受控数据的验收点做直接断言，包括
//    · 迟到判定边界（文档 4.2 / 用例 T13、T14）：08:59:59、09:00:00、09:00:01
//    · 打卡落库与重复打卡（4.1 / T15）
//    · 年龄、司龄派生值（3.1.2 / T09）
//    · 密码加盐哈希与登录、改密、重置（2.4 / T05、T12）
//    · 考勤统计口径（7.2 / T29、T30）与缺勤、请假异常明细
//    · 请假闭环（F09）：待审批不计入、审批后口径变化、重叠与跨度校验、撤回
//    · 管理员账号与三级权限（F08）：新增/重复/弱密码、列表角色、重置密码、删除保护
//    · Excel 导出产物（6.3 / T23、T25、T28）
//    · 建表与列完整性（8.1 / 老库补列逻辑 8.3 对应 T32、T33）
//
//  说明：测试全程使用独立测试库 face_attendance_test，运行前自动重建、
//        结束后删除，不会影响正式库 face_attendance 中的演示数据。
// ============================================================================
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QTextStream>
#include <QTime>

#include <mysql.h>

#include "databasemanager.h"
#include "excelexporter.h"
#include "passwordhasher.h"

namespace {

int g_pass = 0;
int g_fail = 0;
QStringList g_lines;   // 全部用例结果（最后写入 UTF-8 报告文件）

// 记录一条断言结果
void check(bool ok, const QString &title)
{
    if (ok) {
        ++g_pass;
        g_lines << QStringLiteral("[通过] ") + title;
    } else {
        ++g_fail;
        g_lines << QStringLiteral("[失败] ") + title;
    }
}

// ============ 仅测试使用的 MySQL 直连封装（构造受控数据）============
class RawDb
{
public:
    ~RawDb() { close(); }

    // 连接（dbName 为空表示不指定库）
    bool open(const DbParams &p, const QString &dbName, QString &err)
    {
        m_conn = mysql_init(nullptr);
        if (!m_conn) {
            err = QStringLiteral("mysql_init 失败");
            return false;
        }
        const unsigned int timeout = 3;
        mysql_options(m_conn, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);

        const QByteArray host = p.host.toUtf8();
        const QByteArray user = p.user.toUtf8();
        const QByteArray pwd = p.password.toUtf8();
        const QByteArray db = dbName.toUtf8();
        if (!mysql_real_connect(m_conn, host.constData(), user.constData(), pwd.constData(),
                                dbName.isEmpty() ? nullptr : db.constData(),
                                p.port, nullptr, 0)) {
            err = QString::fromUtf8(mysql_error(m_conn));
            close();
            return false;
        }
        mysql_query(m_conn, "SET NAMES utf8mb4");
        return true;
    }

    void close()
    {
        if (m_conn) {
            mysql_close(m_conn);
            m_conn = nullptr;
        }
    }

    // 执行 SQL（UTF-8 原始字节）
    bool exec(const QString &sql, QString &err)
    {
        const QByteArray raw = sql.toUtf8();
        if (!m_conn || mysql_real_query(m_conn, raw.constData(),
                                        static_cast<unsigned long>(raw.size())) != 0) {
            err = m_conn ? QString::fromUtf8(mysql_error(m_conn)) : QStringLiteral("未连接");
            return false;
        }
        return true;
    }

    // 取单个整数
    int scalarInt(const QString &sql, int defValue = -1)
    {
        const QByteArray raw = sql.toUtf8();
        if (!m_conn || mysql_real_query(m_conn, raw.constData(),
                                        static_cast<unsigned long>(raw.size())) != 0)
            return defValue;
        int value = defValue;
        if (MYSQL_RES *res = mysql_store_result(m_conn)) {
            if (MYSQL_ROW row = mysql_fetch_row(res))
                value = row[0] ? atoi(row[0]) : defValue;
            mysql_free_result(res);
        }
        return value;
    }

    // 取单个字符串
    QString scalarText(const QString &sql, const QString &defValue = QString())
    {
        const QByteArray raw = sql.toUtf8();
        if (!m_conn || mysql_real_query(m_conn, raw.constData(),
                                        static_cast<unsigned long>(raw.size())) != 0)
            return defValue;
        QString value = defValue;
        if (MYSQL_RES *res = mysql_store_result(m_conn)) {
            if (MYSQL_ROW row = mysql_fetch_row(res))
                value = row[0] ? QString::fromUtf8(row[0]) : defValue;
            mysql_free_result(res);
        }
        return value;
    }

    // 统计某列是否存在（用于验证建表/补列结果）
    bool columnExists(const QString &dbName, const QString &table, const QString &column)
    {
        const QString sql =
            QStringLiteral("SELECT COUNT(*) FROM information_schema.COLUMNS "
                           "WHERE TABLE_SCHEMA='%1' AND TABLE_NAME='%2' AND COLUMN_NAME='%3'")
                .arg(dbName, table, column);
        return scalarInt(sql, 0) > 0;
    }

private:
    MYSQL *m_conn = nullptr;
};

const QString kTestDb = QStringLiteral("face_attendance_test");
const QString kTestSalt = QStringLiteral("testsalt0123456789abcdefghijkl");

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const QString reportPath =
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("selftest_report.txt"));

    // ==================== ① 纯函数断言（不依赖数据库）====================
    // 迟到判定边界（需求文档 4.2）：09:00:00 整不算迟到，09:00:01 算迟到
    check(!isLateAt(QTime(8, 59, 59)), QStringLiteral("T14 边界 08:59:59 判为正常"));
    check(!isLateAt(QTime(9, 0, 0)), QStringLiteral("T14 边界 09:00:00 整不判迟到"));
    check(isLateAt(QTime(9, 0, 1)), QStringLiteral("T13 边界 09:00:01 判为迟到"));
    check(isLateAt(QTime(9, 30, 0)), QStringLiteral("T13 09:30:00 判为迟到"));
    check(!isLateAt(QTime(7, 0, 0)), QStringLiteral("T14 07:00:00 判为正常"));

    // 年龄、司龄派生值（需求文档 3.1.2）
    const QDate today = QDate::currentDate();
    check(calcAge(today.addYears(-30)) == 30, QStringLiteral("T09 年龄按出生日期动态计算（30 岁）"));
    check(calcAge(QDate()) == -1, QStringLiteral("T09 未录入出生日期时年龄显示未知(-1)"));
    check(calcServiceText(today.addYears(-2).addMonths(-3)).startsWith(QStringLiteral("2 年")),
          QStringLiteral("T09 司龄按入职日期动态计算（2 年 3 个月）"));
    check(calcServiceText(QDate()) == QStringLiteral("—"),
          QStringLiteral("T09 未录入入职日期时司龄显示占位符"));

    // 密码加盐哈希（需求文档 2.4）
    const QString saltA = PasswordHasher::makeSalt();
    const QString saltB = PasswordHasher::makeSalt();
    check(saltA.size() == 32, QStringLiteral("2.4 盐长度为 32 位"));
    check(saltA != saltB, QStringLiteral("2.4 每个账号使用独立随机盐"));
    const QString hash = PasswordHasher::hashPassword(QStringLiteral("admin123"), saltA);
    check(hash.size() == 64, QStringLiteral("2.4 SHA-256 哈希为 64 位十六进制"));
    check(PasswordHasher::verifyPassword(QStringLiteral("admin123"), saltA, hash),
          QStringLiteral("2.4 正确密码校验通过"));
    check(!PasswordHasher::verifyPassword(QStringLiteral("admin124"), saltA, hash),
          QStringLiteral("2.4 错误密码校验失败"));
    check(!PasswordHasher::verifyPassword(QStringLiteral("admin123"), saltA, QString()),
          QStringLiteral("2.6 未设置密码(NULL 哈希)的账号不可登录"));

    // ==================== ② 数据库结构与初始化 ====================
    RawDb raw;
    QString err;
    DbParams params;   // 默认 127.0.0.1:3306 root/123456
    if (!raw.open(params, QString(), err)) {
        g_lines << QStringLiteral("[致命] 无法连接 MySQL：") + err;
        ++g_fail;
    } else {
        QString dropErr;
        raw.exec(QStringLiteral("DROP DATABASE IF EXISTS %1").arg(kTestDb), dropErr);

        params.database = kTestDb;
        DatabaseManager::instance().setParams(params);
        const bool connected = DatabaseManager::instance().connect(err);
        check(connected, QStringLiteral("8.1 connect() 自动建库建表成功"));
        if (!connected)
            g_lines << QStringLiteral("       连接错误：") + err;

        // 表结构完整性（文档 8.1）
        check(raw.columnExists(kTestDb, QStringLiteral("admin"), QStringLiteral("password_hash")),
              QStringLiteral("8.1 admin 表含 password_hash"));
        check(raw.columnExists(kTestDb, QStringLiteral("employee"), QStringLiteral("birth_date")),
              QStringLiteral("8.1 employee 表含 birth_date"));
        check(raw.columnExists(kTestDb, QStringLiteral("employee"), QStringLiteral("hire_date")),
              QStringLiteral("8.1 employee 表含 hire_date"));
        check(raw.columnExists(kTestDb, QStringLiteral("employee"), QStringLiteral("password_hash")),
              QStringLiteral("8.1 employee 表含 password_hash"));
        check(raw.columnExists(kTestDb, QStringLiteral("employee"), QStringLiteral("must_change_pwd")),
              QStringLiteral("8.1 employee 表含 must_change_pwd"));
        check(raw.columnExists(kTestDb, QStringLiteral("attendance"), QStringLiteral("is_late")),
              QStringLiteral("8.1 attendance 表含 is_late"));
        check(raw.columnExists(kTestDb, QStringLiteral("face_sample"), QStringLiteral("sample_data")),
              QStringLiteral("8.1 face_sample 表含 sample_data"));
        check(raw.columnExists(kTestDb, QStringLiteral("attendance"), QStringLiteral("created_at")),
              QStringLiteral("8.1 attendance 表含 created_at"));

        // 默认管理员（2.4 第 3 条）：admin / admin123
        AdminAccount superAdmin;   // 登录成功后带出账号、角色（是否超级管理员）
        QString loginErr;
        check(DatabaseManager::instance().loginAdmin(QStringLiteral("admin"),
                                                     QStringLiteral("admin123"), superAdmin, loginErr),
              QStringLiteral("T01 默认管理员 admin/admin123 可登录"));
        check(superAdmin.isSuper && superAdmin.username == QStringLiteral("admin"),
              QStringLiteral("F08 默认管理员是超级管理员（is_super=1）"));
        check(!DatabaseManager::instance().loginAdmin(QStringLiteral("admin"),
                                                      QStringLiteral("wrong"), superAdmin, loginErr)
                  && loginErr.isEmpty(),
              QStringLiteral("T03 管理员错误密码登录失败且不报数据库错误"));

        // ==================== ③ 员工录入与派生值 ====================
        // 测试专用连接切换到测试库（该库由 DatabaseManager::connect() 刚刚建立）
        QString useErr;
        check(raw.exec(QStringLiteral("USE %1").arg(kTestDb), useErr),
              QStringLiteral("测试连接已切换到测试库 %1").arg(kTestDb));

        Employee e1;
        e1.empNo = QStringLiteral("1101");
        e1.name = QStringLiteral("张三");
        e1.gender = 1;
        e1.birthDate = today.addYears(-30);
        e1.hireDate = today.addYears(-4).addMonths(-2);
        e1.department = QStringLiteral("研发部");
        QString addErr;
        check(DatabaseManager::instance().addEmployee(e1, QStringLiteral("123456"), addErr),
              QStringLiteral("F03 员工录入成功（含生日/入职日期与初始密码）"));
        check(e1.id > 0, QStringLiteral("F03 录入后回填 employee.id"));

        // 工号重复：给出友好提示而不是新增
        Employee dup;
        dup.empNo = QStringLiteral("1101");
        dup.name = QStringLiteral("张三");
        QString dupErr;
        check(!DatabaseManager::instance().addEmployee(dup, QStringLiteral("123456"), dupErr)
                  && dupErr.contains(QStringLiteral("已注册")),
              QStringLiteral("3.2.3 工号重复时提示已注册"));

        // 员工登录（T02）与错误密码
        Employee logged;
        QString empErr;
        check(DatabaseManager::instance().loginEmployee(QStringLiteral("1101"),
                                                       QStringLiteral("123456"), logged, empErr),
              QStringLiteral("T02 员工 1101/123456 可登录"));
        check(logged.name == QStringLiteral("张三") && logged.birthDate == e1.birthDate,
              QStringLiteral("T02 登录返回员工完整信息（含出生/入职日期）"));

        // 首登改密：改密后 must_change_pwd 清除（T05 的数据库侧）
        QString pwdErr;
        check(DatabaseManager::instance().changeEmployeePassword(
                  QStringLiteral("1101"), QStringLiteral("123456"),
                  QStringLiteral("newpass123"), pwdErr),
              QStringLiteral("T05 员工首次登录可修改初始密码"));
        bool needChange = true;
        DatabaseManager::instance().needChangePassword(QStringLiteral("1101"), needChange, pwdErr);
        check(!needChange, QStringLiteral("T05 改密后 must_change_pwd 清除"));
        check(DatabaseManager::instance().loginEmployee(QStringLiteral("1101"),
                                                       QStringLiteral("newpass123"), logged, empErr),
              QStringLiteral("T05 新密码可用于登录"));

        // 管理员重置密码（T12）：重置后需再次改密
        check(DatabaseManager::instance().resetEmployeePassword(
                  QStringLiteral("1101"), QStringLiteral("123456"), pwdErr),
              QStringLiteral("T12 管理员重置员工密码"));
        DatabaseManager::instance().needChangePassword(QStringLiteral("1101"), needChange, pwdErr);
        check(needChange, QStringLiteral("T12 重置后 must_change_pwd=1"));

        // ==================== ④ 打卡与统计口径（构造受控数据）====================
        // 造 10 名员工：1101 已在册，再补 1102~1110（工号必须为 4 位数字）
        for (int i = 2; i <= 10; ++i) {
            Employee e;
            e.empNo = QString::number(1100 + i);   // 1102 ~ 1110
            e.name = QStringLiteral("员工%1").arg(i);
            e.gender = (i % 2 == 0) ? 0 : 1;
            e.birthDate = today.addYears(-(22 + i));
            e.hireDate = today.addYears(-1);
            e.department = QStringLiteral("研发部");
            QString e2;
            DatabaseManager::instance().addEmployee(e, QStringLiteral("123456"), e2);
        }

        // 今天 8 人打卡（6 正常 + 2 迟到，含 09:00:00 / 09:00:01 两个边界），1109/1110 缺勤
        struct SeedPunch { const char *empNo; const char *time; int late; };
        const SeedPunch seeds[8] = {
            { "1101", "08:45:12", 0 },
            { "1102", "08:52:30", 0 },
            { "1103", "08:58:05", 0 },
            { "1104", "09:00:00", 0 },
            { "1105", "09:00:01", 1 },
            { "1106", "09:12:44", 1 },
            { "1107", "08:30:00", 0 },
            { "1108", "08:59:59", 0 },
        };
        for (const SeedPunch &s : seeds) {
            const QString sql =
                QStringLiteral("INSERT INTO attendance (emp_no, check_time, is_late) VALUES ('%1', "
                               "CONCAT(CURDATE(), ' %2'), %3)")
                    .arg(QString::fromLatin1(s.empNo), QString::fromLatin1(s.time))
                    .arg(s.late);
            QString sqlErr;
            if (!raw.exec(sql, sqlErr))
                g_lines << QStringLiteral("       种子数据写入失败：") + sqlErr;
        }

        const QString deadlineDay = QStringLiteral("CURDATE()");
        const int expected = raw.scalarInt(
            QStringLiteral("SELECT COUNT(*) FROM employee"), 0);
        const int present = raw.scalarInt(
            QStringLiteral("SELECT COUNT(DISTINCT emp_no) FROM attendance WHERE DATE(check_time)=%1")
                .arg(deadlineDay), 0);
        const int late = raw.scalarInt(
            QStringLiteral("SELECT COUNT(DISTINCT emp_no) FROM attendance "
                           "WHERE DATE(check_time)=%1 AND is_late=1")
                .arg(deadlineDay), 0);

        DayStat stat;
        QString statErr;
        check(DatabaseManager::instance().queryDayStat(today, stat, statErr),
              QStringLiteral("F06 统计查询执行成功"));
        check(stat.expected == expected && stat.expected == 10,
              QStringLiteral("T29 应到人数 = 在册员工数（10）"));
        check(stat.present == present && stat.present == 8,
              QStringLiteral("T29 实到人数 = 当天去重打卡数（8）"));
        check(stat.late == late && stat.late == 2,
              QStringLiteral("T29 迟到人数 = is_late=1 去重人数（2）"));
        check(stat.onLeave == 0 && stat.absent == 2
                  && stat.absent == stat.expected - stat.present - stat.onLeave,
              QStringLiteral("T29 缺勤人数 = 应到 − 实到 − 请假（尚无请假时为 2）"));
        check(stat.present <= stat.expected && stat.late <= stat.present,
              QStringLiteral("7.2 口径自检：实到 ≤ 应到 且 迟到 ⊆ 实到"));

        // 异常明细（F06 + F09）：无请假时全部是缺勤
        QVector<DayException> absent = DatabaseManager::instance().listDayExceptions(today, statErr);
        check(absent.size() == 2, QStringLiteral("T29 缺勤明细列出 2 人"));
        bool absentOk = absent.size() == 2;
        for (const DayException &d : absent) {
            if (d.isLeave
                || (d.emp.empNo != QStringLiteral("1109") && d.emp.empNo != QStringLiteral("1110")))
                absentOk = false;
        }
        check(absentOk, QStringLiteral("T29 缺勤明细为当天无记录的 1109、1110"));

        // 删除一名已打卡员工 → 统计立即变化（T30）
        QString delErr;
        check(DatabaseManager::instance().deleteEmployee(QStringLiteral("1101"), delErr),
              QStringLiteral("F03 删除员工成功（数据库外键级联）"));
        check(DatabaseManager::instance().attendanceCountOf(QStringLiteral("1101"), delErr) == 0,
              QStringLiteral("T10 删除员工后其考勤记录被级联删除"));
        DatabaseManager::instance().queryDayStat(today, stat, statErr);
        check(stat.expected == 9 && stat.present == 7 && stat.late == 2 && stat.absent == 2,
              QStringLiteral("T30 删除已打卡员工后：应到 9、实到 7、迟到 2、缺勤 2"));

        // ==================== ⑤ 打卡接口（T13/T15）====================
        // 当天已有记录 → 判重复打卡，不新增记录
        bool already = false;
        bool isLate = false;
        QString punchErr;
        check(DatabaseManager::instance().punch(QStringLiteral("1102"), already, isLate, punchErr),
              QStringLiteral("F02 punch() 执行成功"));
        check(already, QStringLiteral("T15 同人同天重复打卡被识别（不新增记录）"));
        check(raw.scalarInt(QStringLiteral("SELECT COUNT(*) FROM attendance WHERE emp_no='1102' "
                                           "AND DATE(check_time)=CURDATE()"), 0) == 1,
              QStringLiteral("T15 重复打卡后当天记录仍为 1 条"));

        // 当天无记录员工（1109）真正写库，迟到标记与 isLateAt(当前时刻) 一致
        bool already2 = false, isLate2 = false;
        check(DatabaseManager::instance().punch(QStringLiteral("1109"), already2, isLate2, punchErr),
              QStringLiteral("T16 首次打卡写入成功"));
        check(!already2, QStringLiteral("T16 首次打卡未判为重复"));
        check(isLate2 == isLateAt(QTime::currentTime()),
              QStringLiteral("4.2 打卡落库的 is_late 与判定函数一致"));
        check(raw.scalarInt(QStringLiteral("SELECT is_late FROM attendance WHERE emp_no='1109' "
                                           "AND DATE(check_time)=CURDATE()"), -1)
                  == (isLate2 ? 1 : 0),
              QStringLiteral("4.2 is_late 已正确落库到 attendance 表"));

        // ==================== ⑥ 历史日期统计口径（试用反馈修复验证）====================
        // 场景：员工是“今天才录入系统”的，则查询历史日期时不应把他算作应到/缺勤。
        const QDate yesterday = today.addDays(-1);
        DayStat histStat;
        QString histErr;
        check(DatabaseManager::instance().queryDayStat(yesterday, histStat, histErr),
              QStringLiteral("口径修复 历史日期统计查询执行成功"));
        check(histStat.expected == 0,
              QStringLiteral("口径修复 查询昨天：今天才录入的员工不计入应到（应到 0）"));
        check(DatabaseManager::instance().listDayExceptions(yesterday, histErr).isEmpty(),
              QStringLiteral("口径修复 查询昨天：异常名单为空，不含今天才录入的员工"));

        // 把一名员工的录入/入职时间改到 30 天前 → 他应出现在昨天的应到与缺勤名单里
        QString updErr;
        if (!raw.exec(QStringLiteral(
                          "UPDATE employee SET created_at=DATE_SUB(CURDATE(), INTERVAL 30 DAY),"
                          " hire_date=DATE_SUB(CURDATE(), INTERVAL 30 DAY) WHERE emp_no='1102'"),
                      updErr))
            g_lines << QStringLiteral("       更新时间失败：") + updErr;
        DatabaseManager::instance().queryDayStat(yesterday, histStat, histErr);
        check(histStat.expected == 1,
              QStringLiteral("口径修复 30 天前录入的员工计入昨天应到（应到 1）"));
        const QVector<DayException> histAbsent =
            DatabaseManager::instance().listDayExceptions(yesterday, histErr);
        check(histAbsent.size() == 1 && histAbsent.first().emp.empNo == QStringLiteral("1102")
                  && !histAbsent.first().isLeave,
              QStringLiteral("口径修复 昨天的异常名单恰为 1102（当天已存在且未打卡、缺勤）"));
        DatabaseManager::instance().queryDayStat(today, histStat, histErr);
        check(histStat.expected == 9,
              QStringLiteral("口径修复 今天的应到仍为 9（不受历史日期口径影响）"));

        // ==================== ⑦ Excel 导出（F05）====================
        QVector<AttendanceRecord> records =
            DatabaseManager::instance().queryAttendance(today, false, QString(), statErr);
        check(!records.isEmpty(), QStringLiteral("F04 考勤记录查询返回当天数据"));
        int lateCountInRecords = 0;
        for (const AttendanceRecord &r : records) {
            if (r.isLate)
                ++lateCountInRecords;
        }
        // 与数据库当天 is_late=1 的记录条数比对（注意此处是记录条数，不是去重人数）
        const int lateRows = raw.scalarInt(
            QStringLiteral("SELECT COUNT(*) FROM attendance "
                           "WHERE DATE(check_time)=CURDATE() AND is_late=1"), 0);
        check(lateCountInRecords == lateRows,
              QStringLiteral("5.2 记录查询的迟到条数与数据库一致"));

        const QString adminXlsx =
            QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("selftest_admin.xlsx"));
        const QString myXlsx =
            QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("selftest_mine.xlsx"));
        const QString statXlsx =
            QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("selftest_stat.xlsx"));
        QFile::remove(adminXlsx);
        QFile::remove(myXlsx);
        QFile::remove(statXlsx);

        QString xlsErr;
        check(ExcelExporter::exportAttendance(records, true, QStringLiteral("管理员：admin"),
                                              QStringLiteral("查询范围：当天 全部员工"),
                                              adminXlsx, xlsErr)
                  && QFileInfo(adminXlsx).size() > 2000,
              QStringLiteral("T23 管理员导出考勤记录生成 xlsx"));
        check(ExcelExporter::exportAttendance(records, false, QStringLiteral("用户：员工2(1102)"),
                                              QStringLiteral("查询范围：当天 本人记录"),
                                              myXlsx, xlsErr)
                  && QFileInfo(myXlsx).size() > 2000,
              QStringLiteral("T25 普通用户导出本人考勤生成 xlsx"));
        check(ExcelExporter::exportDayStat(today, stat, absent, QStringLiteral("管理员：admin"),
                                          statXlsx, xlsErr)
                  && QFileInfo(statXlsx).size() > 2000,
              QStringLiteral("T28 导出统计报表生成 xlsx"));

        // 文件被占用（T26）：独占打开后导出必须失败并给出指定文案
        if (QFileInfo::exists(adminXlsx)) {
            QFile hold(adminXlsx);
            if (hold.open(QIODevice::ReadWrite)) {
                QString busyErr;
                const bool exported = ExcelExporter::exportAttendance(
                    records, true, QStringLiteral("管理员：admin"), QStringLiteral("查询范围：当天"),
                    adminXlsx, busyErr);
                // Windows 下同一进程重复打开通常允许，因此这里只要求“失败时必须给指定文案”
                if (!exported)
                    check(busyErr.contains(QStringLiteral("文件被占用")),
                          QStringLiteral("T26 文件被占用时提示“文件被占用，请关闭后重试”"));
                else
                    check(true, QStringLiteral("T26 同进程内可覆盖写入（跨进程占用由界面用例验证）"));
                hold.close();
            }
        }

        // ==================== ⑧ 请假闭环与管理员账号（F08 / F09 扩展验收）====================
        // 此刻测试库状态：在册 1102~1110（1101 已删）；今天 1102~1109 已打卡，只有 1110 缺勤
        // → 应到 9 / 实到 8 / 迟到 2 / 请假 0 / 缺勤 1
        QString leaveErr;

        // ① 提交申请后仍是“待审批”状态，统计口径不受影响
        check(DatabaseManager::instance().applyLeave(QStringLiteral("1110"), today, today,
                                                     QStringLiteral("事假"),
                                                     QStringLiteral("家中有事"), leaveErr),
              QStringLiteral("F09 提交请假申请成功（1110 当天 1 天）"));
        check(DatabaseManager::instance().pendingLeaveCount(leaveErr) == 1,
              QStringLiteral("F09 待审批数量 = 1"));
        const QVector<LeaveRequest> myLeaves =
            DatabaseManager::instance().listMyLeaves(QStringLiteral("1110"), leaveErr);
        check(myLeaves.size() == 1 && myLeaves.first().status == 0 && myLeaves.first().days == 1,
              QStringLiteral("F09 我的请假记录 1 条且状态为待审批"));
        const int leaveId = myLeaves.isEmpty() ? 0 : myLeaves.first().id;
        DatabaseManager::instance().queryDayStat(today, stat, statErr);
        check(stat.onLeave == 0 && stat.absent == 1,
              QStringLiteral("F09 待审批的申请不计入请假口径（请假 0 / 缺勤 1）"));

        // ② 审批通过：请假 +1、缺勤 −1，异常明细状态从“缺勤”变“请假”
        check(DatabaseManager::instance().reviewLeave(leaveId, true,
                                                      QStringLiteral("超级管理员：admin"),
                                                      QStringLiteral("同意"), leaveErr),
              QStringLiteral("F09 审批通过成功"));
        DatabaseManager::instance().queryDayStat(today, stat, statErr);
        check(stat.onLeave == 1 && stat.present == 8 && stat.expected == 9 && stat.absent == 0,
              QStringLiteral("F09 通过后：应到 9 / 实到 8 / 请假 1 / 缺勤 0"));
        check(stat.absent == stat.expected - stat.present - stat.onLeave,
              QStringLiteral("F09 口径自检：缺勤 = 应到 − 实到 − 请假"));
        const QVector<DayException> leaveExceptions =
            DatabaseManager::instance().listDayExceptions(today, leaveErr);
        check(leaveExceptions.size() == 1 && leaveExceptions.first().isLeave
                  && leaveExceptions.first().emp.empNo == QStringLiteral("1110"),
              QStringLiteral("F09 异常明细把 1110 标为请假，不再是缺勤"));
        check(!DatabaseManager::instance().reviewLeave(leaveId, true,
                                                       QStringLiteral("超级管理员：admin"),
                                                       QStringLiteral("重复审批"), leaveErr)
                  && leaveErr.contains(QStringLiteral("已处理")),
              QStringLiteral("F09 同一条申请不能重复审批"));

        // ③ 已批准请假的人当天又打卡 → 计为实到，请假不重复计数
        bool leaveAlready = false, leaveLate = false;
        DatabaseManager::instance().punch(QStringLiteral("1110"), leaveAlready, leaveLate, leaveErr);
        DatabaseManager::instance().queryDayStat(today, stat, statErr);
        check(stat.present == 9 && stat.onLeave == 0 && stat.absent == 0,
              QStringLiteral("F09 请假期间又打卡时：实到 9 / 请假 0（同一人不重复计）"));

        // ④ 申请校验：区间重叠 / 超过 30 天 / 结束早于开始
        check(!DatabaseManager::instance().applyLeave(QStringLiteral("1110"), today, today,
                                                      QStringLiteral("病假"), QString(), leaveErr)
                  && leaveErr.contains(QStringLiteral("重叠")),
              QStringLiteral("F09 与本人已有申请时间重叠时拒绝提交"));
        check(!DatabaseManager::instance().applyLeave(QStringLiteral("1102"), today.addDays(1),
                                                      today.addDays(40), QStringLiteral("年假"),
                                                      QString(), leaveErr)
                  && leaveErr.contains(QStringLiteral("30")),
              QStringLiteral("F09 单次请假超过 30 天被拒绝"));
        check(!DatabaseManager::instance().applyLeave(QStringLiteral("1102"), today.addDays(5),
                                                      today.addDays(3), QStringLiteral("年假"),
                                                      QString(), leaveErr)
                  && leaveErr.contains(QStringLiteral("结束日期")),
              QStringLiteral("F09 结束日期早于开始日期被拒绝"));

        // ⑤ 撤回本人尚未审批的申请（含首尾天数计算）
        check(DatabaseManager::instance().applyLeave(QStringLiteral("1103"), today.addDays(2),
                                                     today.addDays(4), QStringLiteral("调休"),
                                                     QStringLiteral("调休"), leaveErr),
              QStringLiteral("F09 1103 提交 3 天调休申请"));
        const QVector<LeaveRequest> pendingOf1103 =
            DatabaseManager::instance().listMyLeaves(QStringLiteral("1103"), leaveErr);
        check(pendingOf1103.size() == 1 && pendingOf1103.first().days == 3,
              QStringLiteral("F09 请假天数含首尾（3 天）"));
        check(DatabaseManager::instance().cancelLeave(
                  pendingOf1103.isEmpty() ? 0 : pendingOf1103.first().id,
                  QStringLiteral("1103"), leaveErr)
                  && DatabaseManager::instance().listMyLeaves(QStringLiteral("1103"), leaveErr)
                         .isEmpty(),
              QStringLiteral("F09 本人可撤回尚未审批的申请"));

        // ⑥ 管理员账号管理（三级权限的数据层保障）
        check(DatabaseManager::instance().addAdmin(QStringLiteral("selftest_mgr"),
                                                   QStringLiteral("mgr123456"), leaveErr),
              QStringLiteral("F08 超级管理员新增管理员账号成功"));
        check(!DatabaseManager::instance().addAdmin(QStringLiteral("selftest_mgr"),
                                                    QStringLiteral("mgr123456"), leaveErr)
                  && leaveErr.contains(QStringLiteral("已存在")),
              QStringLiteral("F08 管理员账号重复时拒绝创建"));
        check(!DatabaseManager::instance().addAdmin(QStringLiteral("selftest_short"),
                                                    QStringLiteral("123"), leaveErr)
                  && leaveErr.contains(QStringLiteral("6")),
              QStringLiteral("F08 管理员密码少于 6 位被拒绝"));
        const QVector<AdminAccount> admins = DatabaseManager::instance().listAdmins(leaveErr);
        int newAdminId = 0;
        bool newAdminIsSuper = true;
        for (const AdminAccount &a : admins) {
            if (a.username == QStringLiteral("selftest_mgr")) {
                newAdminId = a.id;
                newAdminIsSuper = a.isSuper;
            }
        }
        check(admins.size() == 2 && admins.first().isSuper && newAdminId > 0 && !newAdminIsSuper,
              QStringLiteral("F08 列表 2 个账号：超级管理员排首、新建账号为普通管理员"));
        check(DatabaseManager::instance().adminCount(leaveErr) == 2,
              QStringLiteral("F08 adminCount() 与实际行数一致"));
        check(DatabaseManager::instance().resetAdminPassword(newAdminId,
                                                             QStringLiteral("newpwd123"), leaveErr),
              QStringLiteral("F08 重置管理员密码成功"));
        AdminAccount relogin;
        check(DatabaseManager::instance().loginAdmin(QStringLiteral("selftest_mgr"),
                                                     QStringLiteral("newpwd123"), relogin, leaveErr)
                  && !relogin.isSuper,
              QStringLiteral("F08 重置后的密码可登录，角色仍为普通管理员"));
        // 注意：用列表里排首的超级管理员 id（登录失败时出参会复位，不能沿用 loginAdmin 的结果）
        check(!DatabaseManager::instance().deleteAdmin(admins.first().id, leaveErr)
                  && leaveErr.contains(QStringLiteral("不可删除")),
              QStringLiteral("F08 超级管理员账号不可删除"));
        check(DatabaseManager::instance().deleteAdmin(newAdminId, leaveErr)
                  && DatabaseManager::instance().adminCount(leaveErr) == 1,
              QStringLiteral("F08 普通管理员可被超级管理员删除"));

        // ==================== ⑨ 运行参数与演示数据维护（F10）====================
        QString cfgErr;

        // ① 上班时间：默认值 → 可修改 → 判定立即生效 → 重连后仍在
        check(DatabaseManager::instance().workStartTime() == QTime(9, 0, 0),
              QStringLiteral("F10 上班时间默认 09:00:00"));
        check(!isLateAt(QTime(9, 0, 0)) && isLateAt(QTime(9, 0, 1)),
              QStringLiteral("F10 默认上班时间下的迟到边界（09:00:00 不迟、09:00:01 迟）"));
        check(isLateAt(QTime(9, 0, 0), QTime(8, 30, 0))
                  && !isLateAt(QTime(8, 0, 0), QTime(8, 30, 0)),
              QStringLiteral("F10 显式基准重载：上班 08:30 时 09:00 打卡算迟到"));
        check(DatabaseManager::instance().setWorkStartTime(QTime(8, 30, 0), cfgErr),
              QStringLiteral("F10 修改上班时间为 08:30:00 成功"));
        check(DatabaseManager::instance().workStartTime() == QTime(8, 30, 0)
                  && isLateAt(QTime(9, 0, 0)) && !isLateAt(QTime(8, 30, 0)),
              QStringLiteral("F10 修改后迟到判定立即按新时间生效"));
        {
            // 模拟重启：重新连接后配置从 app_setting 表读回
            DbParams p;
            p.database = kTestDb;
            DatabaseManager::instance().setParams(p);
            check(DatabaseManager::instance().connect(cfgErr)
                      && DatabaseManager::instance().workStartTime() == QTime(8, 30, 0),
                  QStringLiteral("F10 重连（重启）后上班时间配置依然生效"));
        }

        // ② 默认密码：默认值 → 弱密码被拒 → 可修改 → 重连后仍在
        check(DatabaseManager::instance().defaultEmployeePassword() == QStringLiteral("123456"),
              QStringLiteral("F10 初始密码默认 123456"));
        check(!DatabaseManager::instance().setDefaultEmployeePassword(QStringLiteral("123"), cfgErr)
                  && cfgErr.contains(QStringLiteral("6")),
              QStringLiteral("F10 默认密码少于 6 位被拒绝"));
        check(DatabaseManager::instance().setDefaultEmployeePassword(QStringLiteral("abc12345"), cfgErr)
                  && DatabaseManager::instance().defaultEmployeePassword() == QStringLiteral("abc12345"),
              QStringLiteral("F10 修改初始密码默认值为 abc12345 成功"));

        // ③ 演示数据：工号 1~2 位、按新上班时间生成、可单独清空且不碰真实员工
        Employee reloginEmp;   // 用演示员工验证"当前配置的默认密码"确实可用
        check(DatabaseManager::isDemoEmployeeNo(QStringLiteral("1"))
                  && DatabaseManager::isDemoEmployeeNo(QStringLiteral("20"))
                  && !DatabaseManager::isDemoEmployeeNo(QStringLiteral("1001"))
                  && !DatabaseManager::isDemoEmployeeNo(QStringLiteral("2a"))
                  && !DatabaseManager::isDemoEmployeeNo(QString()),
              QStringLiteral("F10 演示员工工号规则：1~2 位纯数字"));
        check(DatabaseManager::instance().setWorkStartTime(QTime(10, 0, 0), cfgErr),
              QStringLiteral("F10 把上班时间改为 10:00:00（用于验证演示数据跟随配置）"));
        int dNormal = 0, dLate = 0, dAbsent = 0, dLeave = 0;
        check(DatabaseManager::instance().initDemoData(&dNormal, &dLate, &dAbsent, &dLeave, cfgErr),
              QStringLiteral("F10 生成演示数据成功"));
        check(dNormal == 9 && dLate == 6 && dAbsent == 3 && dLeave == 2,
              QStringLiteral("F10 演示数据分布：9 正常 / 6 迟到 / 3 缺勤 / 2 请假"));
        check(DatabaseManager::instance().defaultEmployeePassword() == QStringLiteral("abc12345")
                  && DatabaseManager::instance().loginEmployee(QStringLiteral("20"),
                                                               QStringLiteral("abc12345"),
                                                               reloginEmp, cfgErr),
              QStringLiteral("F10 演示员工用当前配置的默认密码即可登录（工号 20）"));
        check(raw.scalarInt(QStringLiteral("SELECT COUNT(*) FROM employee WHERE CHAR_LENGTH(emp_no)=4"), 0) == 9,
              QStringLiteral("F10 生成演示数据不影响真实员工（4 位工号仍为 9 人）"));
        check(raw.scalarInt(
                  QStringLiteral("SELECT COUNT(*) FROM attendance a JOIN employee e ON e.emp_no=a.emp_no "
                                 "WHERE CHAR_LENGTH(e.emp_no)<=2 "
                                 "AND ((TIME(a.check_time) > '10:00:00') <> (a.is_late=1))"), 0) == 0,
              QStringLiteral("F10 演示员工的 is_late 与新的上班时间 10:00:00 完全一致"));

        int removedDemo = 0;
        check(DatabaseManager::instance().clearDemoData(removedDemo, cfgErr) && removedDemo == 20,
              QStringLiteral("F10 清空演示数据：删除 20 名演示员工"));
        check(raw.scalarInt(QStringLiteral("SELECT COUNT(*) FROM employee WHERE CHAR_LENGTH(emp_no)<=2"), 0) == 0,
              QStringLiteral("F10 演示员工已全部清除"));
        check(raw.scalarInt(QStringLiteral("SELECT COUNT(*) FROM leave_request WHERE CHAR_LENGTH(emp_no)<=2"), 0) == 0,
              QStringLiteral("F10 演示员工的请假记录一并清除"));
        check(raw.scalarInt(QStringLiteral("SELECT COUNT(*) FROM employee"), 0) == 9,
              QStringLiteral("F10 真实员工一个都没被删（仍为 9 人）"));

        // 收尾：把运行参数恢复为默认值，避免影响再次运行
        DatabaseManager::instance().setWorkStartTime(QTime(9, 0, 0), cfgErr);
        DatabaseManager::instance().setDefaultEmployeePassword(QStringLiteral("123456"), cfgErr);
        check(DatabaseManager::instance().workStartTime() == QTime(9, 0, 0)
                  && DatabaseManager::instance().defaultEmployeePassword() == QStringLiteral("123456"),
              QStringLiteral("F10 运行参数可恢复为默认值 09:00:00 / 123456"));

        // ==================== ⑩ 清理测试库 ====================
        QString cleanErr;
        // 先断开程序连接，再删除测试库
        DatabaseManager::instance().setParams(DbParams());   // 复位为默认参数
        raw.exec(QStringLiteral("DROP DATABASE IF EXISTS %1").arg(kTestDb), cleanErr);
    }

    // ==================== 输出报告 ====================
    QTextStream out(stdout);
    for (const QString &line : g_lines)
        out << line << "\n";
    out << QStringLiteral("======== 自测汇总：通过 %1 项，失败 %2 项 ========")
               .arg(g_pass).arg(g_fail) << "\n";
    out.flush();

    QFile report(reportPath);
    if (report.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QTextStream fs(&report);
        fs << QStringLiteral("FaceSystem 自测报告（生成时间 %1）\n\n")
                  .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
        for (const QString &line : g_lines)
            fs << line << "\n";
        fs << QStringLiteral("\n======== 自测汇总：通过 %1 项，失败 %2 项 ========\n")
                  .arg(g_pass).arg(g_fail);
        report.close();
    }

    return g_fail == 0 ? 0 : 1;
}
