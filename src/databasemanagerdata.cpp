// ============================================================================
//  databasemanagerdata.cpp —— 员工、人脸样本、考勤与统计（F02–F04 / F06）
//  放什么：员工增删查、人脸样本读写、打卡落库、考勤记录查询、当天统计与缺勤明细，
//          以及统计口径条件构造器 activeEmployeeWhere()（只统计“该日已存在”的员工）。
//  对应需求文档：F02 考勤打卡 / F03 员工管理 / F04 考勤记录查询 / F06 考勤统计
// ============================================================================
#include "databasemanager.h"
#include "passwordhasher.h"

#include <algorithm>

#include <mysql.h>
#include <QMutexLocker>

namespace {

// ============ 某一天“应到”员工的过滤条件（统计口径的关键）============
// 含义：某位员工只有在“那一天已经存在于系统里”时才应当被计入当天的应到人数，
//       否则历史日期会把之后才录入 / 之后才入职的员工统统算成缺勤。
// 判定为两个条件的交集（均以表别名 e 引用 employee）：
//   ① DATE(e.created_at) <= 该日  —— 员工记录在该日（含）之前已录入系统；
//   ② e.hire_date IS NULL OR e.hire_date <= 该日 —— 入职日期不晚于该日。
// dayLiteral：已转义并带引号的日期字面量，例如 '2026-09-10'
QByteArray activeEmployeeWhere(const QByteArray &dayLiteral)
{
    QByteArray cond("DATE(e.created_at) <= ");
    cond += dayLiteral;
    cond += " AND (e.hire_date IS NULL OR e.hire_date <= ";
    cond += dayLiteral;
    cond += ")";
    return cond;
}

} // namespace

// ==================== 员工管理（F03）====================

// 员工列表：拼上人脸样本数，年龄/司龄由界面根据生日、入职日期动态计算
QVector<Employee> DatabaseManager::listEmployees(QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    QVector<Employee> out;

    QByteArray sql("SELECT ");
    sql += employeeColumns("e.");             // e.id, e.emp_no, e.name, e.gender, ...
    sql += ", COUNT(s.id) FROM employee e "
           "LEFT JOIN face_sample s ON s.emp_no = e.emp_no "
           "GROUP BY e.id ORDER BY e.emp_no";
    if (!exec(sql, error))
        return out;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        while (MYSQL_ROW row = mysql_fetch_row(res)) {
            Employee e = rowToEmployee(row);
            e.sampleCount = row[8] ? atoi(row[8]) : 0;   // 第 9 列 = 样本数
            out.push_back(e);
        }
        mysql_free_result(res);
    }
    return out;
}

// 按工号查询单个员工；不存在时返回 false 且 error 为空（便于界面区分“查无此人”与故障）
bool DatabaseManager::findEmployee(const QString &empNo, Employee &out, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    out = Employee();

    QByteArray sql("SELECT ");
    sql += employeeColumns();
    sql += " FROM employee WHERE emp_no=";
    sql += quote(empNo.trimmed());
    if (!exec(sql, error))
        return false;

    bool found = false;
    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        if (MYSQL_ROW row = mysql_fetch_row(res)) {
            out = rowToEmployee(row);
            found = true;
        }
        mysql_free_result(res);
    }
    return found;
}

// 新增员工：写入生日/入职日期（年龄司龄动态算）与初始密码哈希
bool DatabaseManager::addEmployee(Employee &emp, const QString &initialPassword, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();

    // ① 工号唯一性检查（文档 3.2.3：工号已存在时给出友好提示）
    {
        QByteArray q("SELECT name FROM employee WHERE emp_no=");
        q += quote(emp.empNo);
        if (!exec(q, error))
            return false;
        if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
            bool exists = false;
            QString who;
            if (MYSQL_ROW row = mysql_fetch_row(res)) {
                exists = true;
                who = row[0] ? QString::fromUtf8(row[0]) : QString();
            }
            mysql_free_result(res);
            if (exists) {
                error = QStringLiteral("该工号已注册（姓名：%1），将直接为其追加人脸样本").arg(who);
                return false;
            }
        }
    }

    // ② 生成初始密码的盐与哈希（默认 123456，由调用方传入）
    const QString salt = PasswordHasher::makeSalt();
    const QString hash = PasswordHasher::hashPassword(initialPassword, salt);

    QByteArray sql("INSERT INTO employee (emp_no, name, gender, birth_date, hire_date,"
                   " department, password_hash, salt, must_change_pwd) VALUES (");
    sql += quote(emp.empNo);
    sql += ", ";
    sql += quote(emp.name);
    sql += ", ";
    sql += QByteArray::number(emp.gender == 0 ? 0 : 1);
    sql += ", ";
    sql += emp.birthDate.isValid() ? quote(emp.birthDate.toString(QStringLiteral("yyyy-MM-dd")))
                                   : QByteArray("NULL");
    sql += ", ";
    sql += emp.hireDate.isValid() ? quote(emp.hireDate.toString(QStringLiteral("yyyy-MM-dd")))
                                  : QByteArray("NULL");
    sql += ", ";
    sql += quote(emp.department);
    sql += ", ";
    sql += quote(hash);
    sql += ", ";
    sql += quote(salt);
    sql += ", 0)";   // 管理员录入时已设定初始密码，首次登录无需强制改密
    if (!exec(sql, error))
        return false;

    emp.id = static_cast<int>(mysql_insert_id(static_cast<MYSQL *>(m_conn)));
    return true;
}

// 更新员工信息：工号是唯一标识、不可修改，只更新姓名 / 性别 / 出生日期 / 入职日期 / 部门
// 用法：员工管理页选中列表某行后回填表单，改完点「更新员工信息」走到这里
bool DatabaseManager::updateEmployee(const Employee &emp, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();

    QByteArray sql("UPDATE employee SET name=");
    sql += quote(emp.name);
    sql += ", gender=";
    sql += QByteArray::number(emp.gender == 0 ? 0 : 1);
    sql += ", birth_date=";
    sql += emp.birthDate.isValid() ? quote(emp.birthDate.toString(QStringLiteral("yyyy-MM-dd")))
                                   : QByteArray("NULL");
    sql += ", hire_date=";
    sql += emp.hireDate.isValid() ? quote(emp.hireDate.toString(QStringLiteral("yyyy-MM-dd")))
                                  : QByteArray("NULL");
    sql += ", department=";
    sql += quote(emp.department);
    sql += " WHERE emp_no=";
    sql += quote(emp.empNo);
    if (!exec(sql, error))
        return false;

    // 注意：MySQL 在“各字段值都没有变化”时 affected_rows 同样为 0，
    //       因此这里再确认一次员工是否存在，避免把“无变化”误判为“不存在”
    if (mysql_affected_rows(static_cast<MYSQL *>(m_conn)) == 0) {
        QByteArray q("SELECT COUNT(*) FROM employee WHERE emp_no=");
        q += quote(emp.empNo);
        int n = 0;
        if (!scalarInt(q, &n, error))
            return false;
        if (n == 0) {
            error = QStringLiteral("员工不存在：%1").arg(emp.empNo);
            return false;
        }
    }
    return true;
}

// 删除员工：face_sample / attendance 的外键 ON DELETE CASCADE 会自动级联删除，
//          请假表没有外键，因此在这里显式清理该工号的请假申请
bool DatabaseManager::deleteEmployee(const QString &empNo, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();

    // ① 先清请假申请（无外键，需要应用层负责）
    QByteArray delLeave("DELETE FROM leave_request WHERE emp_no=");
    delLeave += quote(empNo);
    if (!exec(delLeave, error))
        return false;

    // ② 再删员工：样本与考勤由外键级联删除
    QByteArray sql("DELETE FROM employee WHERE emp_no=");
    sql += quote(empNo);
    if (!exec(sql, error))
        return false;

    if (mysql_affected_rows(static_cast<MYSQL *>(m_conn)) == 0) {
        error = QStringLiteral("员工不存在：%1").arg(empNo);
        return false;
    }
    return true;
}

// 某员工的人脸样本数（删除确认框文案：“同时删除 N 张人脸样本”）
int DatabaseManager::sampleCountOf(const QString &empNo, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    QByteArray sql("SELECT COUNT(*) FROM face_sample WHERE emp_no=");
    sql += quote(empNo);
    int n = 0;
    if (!scalarInt(sql, &n, error))
        return 0;
    return n;
}

// 某员工的考勤记录数（删除确认框文案：“同时删除 N 条考勤记录”）
int DatabaseManager::attendanceCountOf(const QString &empNo, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    QByteArray sql("SELECT COUNT(*) FROM attendance WHERE emp_no=");
    sql += quote(empNo);
    int n = 0;
    if (!scalarInt(sql, &n, error))
        return 0;
    return n;
}

// ==================== 人脸样本（F03 人脸注册）====================

// 追加一张人脸样本：PNG 字节流必须走 quoteBytes，避免二进制被破坏（坑位清单第 3 条）
bool DatabaseManager::addFaceSample(const QString &empNo, const QByteArray &png, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();

    QByteArray sql;
    if (m_faceSampleHasLegacyImage) {
        // 老库的 image 列是 NOT NULL 且无默认值：两列同时写入，兼容新老结构
        sql = "INSERT INTO face_sample (emp_no, image, sample_data) VALUES (";
        sql += quote(empNo);
        sql += ", ";
        sql += quoteBytes(png);
        sql += ", ";
        sql += quoteBytes(png);
        sql += ')';
    } else {
        sql = "INSERT INTO face_sample (emp_no, sample_data) VALUES (";
        sql += quote(empNo);
        sql += ", ";
        sql += quoteBytes(png);
        sql += ')';
    }
    return exec(sql, error);
}

// 加载全部样本用于 LBPH 训练：key = 员工 id（employee.id 即识别标签）
bool DatabaseManager::loadAllSamples(QMap<int, QVector<QByteArray> > &samples, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    samples.clear();

    QByteArray sql;
    if (m_faceSampleHasLegacyImage) {
        // 老库样本可能只存在于 image 列，用 COALESCE 兼顾
        sql = "SELECT COALESCE(s.sample_data, s.image), e.id FROM face_sample s "
              "JOIN employee e ON s.emp_no = e.emp_no ORDER BY s.id";
    } else {
        sql = "SELECT s.sample_data, e.id FROM face_sample s "
              "JOIN employee e ON s.emp_no = e.emp_no ORDER BY s.id";
    }
    if (!exec(sql, error))
        return false;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        while (MYSQL_ROW row = mysql_fetch_row(res)) {
            unsigned long *lens = mysql_fetch_lengths(res);
            if (!row[0] || !row[1] || !lens)
                continue;
            const int id = atoi(row[1]);
            samples[id].push_back(QByteArray(row[0], static_cast<int>(lens[0])));
        }
        mysql_free_result(res);
    }
    return true;
}

// 工号 -> 样本数（员工列表“样本数”列）
QMap<QString, int> DatabaseManager::sampleCounts(QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    QMap<QString, int> out;

    if (!exec("SELECT emp_no, COUNT(*) FROM face_sample GROUP BY emp_no", error))
        return out;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        while (MYSQL_ROW row = mysql_fetch_row(res)) {
            if (row[0] && row[1])
                out[QString::fromUtf8(row[0])] = atoi(row[1]);
        }
        mysql_free_result(res);
    }
    return out;
}

// ==================== 考勤打卡（F02、需求文档 4.1/4.2）====================

// 打卡流程：查当天是否已打卡 → 判定迟到 → 写入 attendance
bool DatabaseManager::punch(const QString &empNo, bool &alreadyPunched, bool &isLate,
                            QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    alreadyPunched = false;
    isLate = false;

    // ① 每人每天只记一条：当天已有记录则直接返回“已打卡”
    QByteArray check("SELECT id FROM attendance WHERE emp_no=");
    check += quote(empNo);
    check += " AND DATE(check_time)=CURDATE()";
    if (!exec(check, error))
        return false;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        const bool has = mysql_num_rows(res) > 0;
        mysql_free_result(res);
        if (has) {
            alreadyPunched = true;
            return true;
        }
    }

    // ② 迟到判定：晚于 09:00:00 即迟到（边界：09:00:00 不算迟到，09:00:01 算迟到）
    const QDateTime now = QDateTime::currentDateTime();
    isLate = isLateAt(now.time());

    // ③ 写入打卡流水：时间与迟到标记同时落库，保证与统计口径一致
    QByteArray sql("INSERT INTO attendance (emp_no, check_time, is_late) VALUES (");
    sql += quote(empNo);
    sql += ", ";
    sql += quote(now.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    sql += ", ";
    sql += QByteArray::number(isLate ? 1 : 0);
    sql += ')';
    return exec(sql, error);
}

// ==================== 考勤记录查询（F04、需求文档 5.2 查询逻辑）====================

// day 有效 = 按日期查询；无效 = 全部记录；onlySelf = 只查本人（普通用户，自动附加工号条件）
QVector<AttendanceRecord> DatabaseManager::queryAttendance(const QDate &day, bool onlySelf,
                                                           const QString &empNo, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    QVector<AttendanceRecord> out;

    QByteArray sql("SELECT a.id, a.emp_no, IFNULL(e.name,''), IFNULL(e.department,''),"
                   " a.check_time, a.is_late "
                   "FROM attendance a LEFT JOIN employee e ON a.emp_no = e.emp_no WHERE 1=1");
    if (day.isValid()) {
        sql += " AND DATE(a.check_time)=";
        sql += quote(day.toString(QStringLiteral("yyyy-MM-dd")));
    }
    if (onlySelf) {   // 权限过滤：普通用户只能看到自己的记录（需求文档 5.3 规则 5）
        sql += " AND a.emp_no=";
        sql += quote(empNo);
    }
    sql += " ORDER BY a.check_time DESC LIMIT 500";   // 上限 500 条（与导出上限一致）

    if (!exec(sql, error))
        return out;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        while (MYSQL_ROW row = mysql_fetch_row(res)) {
            AttendanceRecord r;
            r.id = row[0] ? atoi(row[0]) : 0;
            r.empNo = row[1] ? QString::fromUtf8(row[1]) : QString();
            r.name = row[2] ? QString::fromUtf8(row[2]) : QString();
            r.department = row[3] ? QString::fromUtf8(row[3]) : QString();
            if (row[4])
                r.checkTime = QDateTime::fromString(QString::fromUtf8(row[4]),
                                                    QStringLiteral("yyyy-MM-dd HH:mm:ss"));
            r.isLate = row[5] && atoi(row[5]) != 0;
            r.day = r.checkTime.isValid() ? r.checkTime.date() : QDate();
            out.push_back(r);
        }
        mysql_free_result(res);
    }

    // ---- ② 追加“请假”标记行：已批准的请假按天展开成一条记录（状态 = 请假，界面用粉色）----
    // 说明：请假不是打卡流水，但记录页需要看到这类日期，所以在这里合并成同一张表；
    //       按日期查询时只展开当天，全部查询时逐天展开并受 500 条上限约束。
    QByteArray sqlLeave("SELECT l.id, l.emp_no, IFNULL(e.name,''), IFNULL(e.department,''),"
                        " l.start_date, l.end_date"
                        " FROM leave_request l LEFT JOIN employee e ON l.emp_no = e.emp_no"
                        " WHERE l.status=1");
    if (onlySelf) {
        sqlLeave += " AND l.emp_no=";
        sqlLeave += quote(empNo);
    }
    if (!exec(sqlLeave, error))
        return out;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        while (MYSQL_ROW row = mysql_fetch_row(res)) {
            const QDate start = row[4]
                ? QDate::fromString(QString::fromUtf8(row[4]), QStringLiteral("yyyy-MM-dd"))
                : QDate();
            const QDate end = row[5]
                ? QDate::fromString(QString::fromUtf8(row[5]), QStringLiteral("yyyy-MM-dd"))
                : start;
            if (!start.isValid())
                continue;

            // 逐天展开请假区间
            for (QDate d = start; d.isValid() && d <= end; d = d.addDays(1)) {
                if (day.isValid() && d != day)
                    continue;                       // 按日期查询：只保留目标日期那一天
                if (!day.isValid() && out.size() >= 500)
                    break;                          // 全部查询：同样不超过 500 条
                AttendanceRecord r;
                r.id = row[0] ? atoi(row[0]) : 0;
                r.empNo = row[1] ? QString::fromUtf8(row[1]) : QString();
                r.name = row[2] ? QString::fromUtf8(row[2]) : QString();
                r.department = row[3] ? QString::fromUtf8(row[3]) : QString();
                r.isLeave = true;
                r.day = d;
                out.push_back(r);
            }
        }
        mysql_free_result(res);
    }

    // ---- ③ 统一排序：日期倒序 → 同一天打卡行在前（有时间）→ 时间倒序；最后按上限截断 ----
    std::sort(out.begin(), out.end(), [](const AttendanceRecord &a, const AttendanceRecord &b) {
        if (a.day != b.day)
            return a.day > b.day;
        if (a.isLeave != b.isLeave)
            return !a.isLeave;
        return a.checkTime > b.checkTime;
    });
    if (out.size() > 500)
        out.resize(500);
    return out;
}

// ==================== 考勤统计（F06、需求文档 7.2 统计口径）====================

// 应到 = 该日已在系统中的员工数；实到/迟到 = 当天 attendance 聚合；缺勤 = 应到 − 实到
// 注意：应到与实到都按 activeEmployeeWhere() 过滤，保证「某日之后才录入/入职的员工」
//       不会被算进历史日期的应到与缺勤名单，同时维持“实到 ≤ 应到”的口径不变量。
bool DatabaseManager::queryDayStat(const QDate &day, DayStat &stat, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    stat = DayStat();

    if (!day.isValid()) {
        error = QStringLiteral("统计日期无效");
        return false;
    }

    const QByteArray dayLiteral = quote(day.toString(QStringLiteral("yyyy-MM-dd")));

    // ① 应到：该日已经存在于系统的员工数（已录入 + 已入职）
    QByteArray sExpected("SELECT COUNT(*) FROM employee e WHERE ");
    sExpected += activeEmployeeWhere(dayLiteral);
    if (!scalarInt(sExpected, &stat.expected, error))
        return false;

    // ② 实到 / 迟到：当天打卡、且该员工当天已在系统中（与应到同一口径）
    QByteArray sql("SELECT COUNT(DISTINCT a.emp_no),"
                   " COUNT(DISTINCT CASE WHEN a.is_late=1 THEN a.emp_no END)"
                   " FROM attendance a JOIN employee e ON a.emp_no = e.emp_no"
                   " WHERE DATE(a.check_time)=");
    sql += dayLiteral;
    sql += " AND ";
    sql += activeEmployeeWhere(dayLiteral);
    if (!exec(sql, error))
        return false;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        if (MYSQL_ROW row = mysql_fetch_row(res)) {
            stat.present = row[0] ? atoi(row[0]) : 0;
            stat.late = row[1] ? atoi(row[1]) : 0;
        }
        mysql_free_result(res);
    }

    // ③ 请假：当天有“已通过”的请假、且当天没有打卡记录的去重人数
    //    口径说明：请假当天又打卡的人算“实到”，不再计为请假，
    //              因此始终满足 实到 + 请假 ≤ 应到
    QByteArray sLeave("SELECT COUNT(DISTINCT l.emp_no) FROM leave_request l"
                      " JOIN employee e ON l.emp_no = e.emp_no"
                      " WHERE l.status=1 AND ");
    sLeave += dayLiteral;
    sLeave += " BETWEEN l.start_date AND l.end_date AND ";
    sLeave += activeEmployeeWhere(dayLiteral);
    sLeave += " AND NOT EXISTS (SELECT 1 FROM attendance a WHERE a.emp_no=l.emp_no"
              " AND DATE(a.check_time)=";
    sLeave += dayLiteral;
    sLeave += ")";
    if (!scalarInt(sLeave, &stat.onLeave, error))
        return false;

    // ④ 缺勤 = 应到 − 实到 − 请假（请假已获批准的不算缺勤）
    stat.absent = stat.expected - stat.present - stat.onLeave;
    if (stat.absent < 0)   // 理论上不会出现，防御性处理
        stat.absent = 0;
    return true;
}

// 某天异常明细：请假（已批准且当天未打卡）+ 缺勤（当天既无打卡也无请假）
// 只列出“当天已经存在于系统”的员工，避免把之后才录入/入职的员工算成历史缺勤
QVector<DayException> DatabaseManager::listDayExceptions(const QDate &day, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    QVector<DayException> out;

    const QByteArray dayLiteral = quote(day.toString(QStringLiteral("yyyy-MM-dd")));

    // ① 请假：已批准、覆盖当天、当天未打卡
    QByteArray sqlLeave("SELECT ");
    sqlLeave += employeeColumns("e.");
    sqlLeave += " FROM leave_request l JOIN employee e ON l.emp_no = e.emp_no"
                " WHERE l.status=1 AND ";
    sqlLeave += dayLiteral;
    sqlLeave += " BETWEEN l.start_date AND l.end_date AND ";
    sqlLeave += activeEmployeeWhere(dayLiteral);
    sqlLeave += " AND NOT EXISTS (SELECT 1 FROM attendance a WHERE a.emp_no=l.emp_no"
                " AND DATE(a.check_time)=";
    sqlLeave += dayLiteral;
    sqlLeave += ") ORDER BY e.emp_no";
    if (!exec(sqlLeave, error))
        return out;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        while (MYSQL_ROW row = mysql_fetch_row(res)) {
            DayException ex;
            ex.emp = rowToEmployee(row);
            ex.isLeave = true;
            out.push_back(ex);
        }
        mysql_free_result(res);
    }

    // ② 缺勤：当天没有任何打卡记录，且没有已批准的请假
    QByteArray sqlAbsent("SELECT ");
    sqlAbsent += employeeColumns("e.");
    sqlAbsent += " FROM employee e LEFT JOIN attendance a"
                 " ON a.emp_no = e.emp_no AND DATE(a.check_time)=";
    sqlAbsent += dayLiteral;
    sqlAbsent += " WHERE a.id IS NULL AND ";
    sqlAbsent += activeEmployeeWhere(dayLiteral);
    sqlAbsent += " AND NOT EXISTS (SELECT 1 FROM leave_request l WHERE l.emp_no=e.emp_no"
                 " AND l.status=1 AND ";
    sqlAbsent += dayLiteral;
    sqlAbsent += " BETWEEN l.start_date AND l.end_date)"
                 " ORDER BY e.emp_no";
    if (!exec(sqlAbsent, error))
        return out;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        while (MYSQL_ROW row = mysql_fetch_row(res)) {
            DayException ex;
            ex.emp = rowToEmployee(row);
            ex.isLeave = false;
            out.push_back(ex);
        }
        mysql_free_result(res);
    }
    return out;
}

// 今天已打卡人数（打卡页“今日已打卡 N 人”）
int DatabaseManager::attendanceCountToday(QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    int n = 0;
    if (!scalarInt("SELECT COUNT(DISTINCT emp_no) FROM attendance "
                   "WHERE DATE(check_time)=CURDATE()", &n, error))
        return 0;
    return n;
}
