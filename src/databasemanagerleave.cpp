// ============================================================================
//  databasemanagerleave.cpp —— 请假申请与审批（F08 请假流程）
//  放什么：
//    · 请假申请提交（含日期合法性、区间重叠、单次跨度上限校验）；
//    · 审批列表（管理员视角，按状态筛选）与「我的请假」（普通用户视角）；
//    · 审批（通过 / 驳回，记录审批人、时间与意见）与撤回未审批的申请；
//    · 待审批数量（页签标题与列表标题提示用）。
//  状态定义：0=待审批 1=已通过 2=已驳回。
//  口径影响：只有「已通过」的请假才参与考勤统计 —— 统计页把它算作“请假”，
//            并从缺勤里剔除（见 databasemanagerdata.cpp 的 queryDayStat / listDayExceptions）。
//  约定：接口返回 bool 表示成败；校验类失败经 error 带出可直接展示的中文文案。
// ============================================================================
#include "databasemanager.h"

#include <mysql.h>
#include <QMutexLocker>

namespace {

// 单次请假的跨度上限（天）：超过则判为误操作，要求分次申请
const int kMaxLeaveDays = 30;

// 解析 DATE 列（NULL 视为无效日期）
QDate toDate(const char *value)
{
    if (!value)
        return QDate();
    return QDate::fromString(QString::fromUtf8(value), QStringLiteral("yyyy-MM-dd"));
}

// 解析 DATETIME 列（NULL 视为无效时间）
QDateTime toDateTime(const char *value)
{
    if (!value)
        return QDateTime();
    return QDateTime::fromString(QString::fromUtf8(value),
                                 QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

// 请假查询的统一列顺序（listLeaveRequests / listMyLeaves 共用）
const char *kLeaveColumns =
    "l.id, l.emp_no, IFNULL(e.name,''), IFNULL(e.department,''), l.leave_type,"
    " l.start_date, l.end_date, l.days, l.reason, l.status, l.apply_time,"
    " IFNULL(l.reviewer,''), l.review_time, IFNULL(l.review_remark,'')";

// 按上面固定的列顺序解析一行
LeaveRequest rowToLeave(char **row)
{
    LeaveRequest r;
    if (!row)
        return r;
    r.id = row[0] ? atoi(row[0]) : 0;
    r.empNo = row[1] ? QString::fromUtf8(row[1]) : QString();
    r.name = row[2] ? QString::fromUtf8(row[2]) : QString();
    r.department = row[3] ? QString::fromUtf8(row[3]) : QString();
    r.leaveType = row[4] ? QString::fromUtf8(row[4]) : QString();
    r.startDate = toDate(row[5]);
    r.endDate = toDate(row[6]);
    r.days = row[7] ? atoi(row[7]) : 0;
    r.reason = row[8] ? QString::fromUtf8(row[8]) : QString();
    r.status = row[9] ? atoi(row[9]) : 0;
    r.applyTime = toDateTime(row[10]);
    r.reviewer = row[11] ? QString::fromUtf8(row[11]) : QString();
    r.reviewTime = toDateTime(row[12]);
    r.reviewRemark = row[13] ? QString::fromUtf8(row[13]) : QString();
    return r;
}

} // namespace

// ============ 提交请假申请（普通用户）============
bool DatabaseManager::applyLeave(const QString &empNo, const QDate &start, const QDate &end,
                                 const QString &leaveType, const QString &reason, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();

    const QString no = empNo.trimmed();
    if (no.isEmpty()) {
        error = QStringLiteral("工号无效，无法提交申请");
        return false;
    }
    // ① 起止日期校验
    if (!start.isValid() || !end.isValid()) {
        error = QStringLiteral("请选择有效的开始与结束日期");
        return false;
    }
    if (end < start) {
        error = QStringLiteral("结束日期不能早于开始日期");
        return false;
    }
    const int days = static_cast<int>(start.daysTo(end)) + 1;   // 含首尾
    if (days > kMaxLeaveDays) {
        error = QStringLiteral("单次请假不能超过 %1 天，请分次申请").arg(kMaxLeaveDays);
        return false;
    }
    const QString type = leaveType.trimmed().isEmpty() ? QStringLiteral("事假")
                                                       : leaveType.trimmed();

    // ② 区间重叠校验：与本人「待审批 / 已通过」的申请不能有交集
    {
        QByteArray q("SELECT COUNT(*) FROM leave_request WHERE emp_no=");
        q += quote(no);
        q += " AND status IN (0,1) AND start_date <= ";
        q += quote(end.toString(QStringLiteral("yyyy-MM-dd")));
        q += " AND end_date >= ";
        q += quote(start.toString(QStringLiteral("yyyy-MM-dd")));
        int n = 0;
        if (!scalarInt(q, &n, error))
            return false;
        if (n > 0) {
            error = QStringLiteral("该时间段与已有申请重叠，请调整日期后重试");
            return false;
        }
    }

    // ③ 落库：新申请一律为“待审批”
    QByteArray sql("INSERT INTO leave_request (emp_no, leave_type, start_date, end_date,"
                   " days, reason, status) VALUES (");
    sql += quote(no);
    sql += ", ";
    sql += quote(type);
    sql += ", ";
    sql += quote(start.toString(QStringLiteral("yyyy-MM-dd")));
    sql += ", ";
    sql += quote(end.toString(QStringLiteral("yyyy-MM-dd")));
    sql += ", ";
    sql += QByteArray::number(days);
    sql += ", ";
    sql += quote(reason.trimmed());
    sql += ", 0)";
    return exec(sql, error);
}

// ============ 审批列表（管理员视角）============
// statusFilter = -1 全部 / 0 待审批 / 1 已通过 / 2 已驳回；待审批排在最前
QVector<LeaveRequest> DatabaseManager::listLeaveRequests(int statusFilter, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    QVector<LeaveRequest> out;

    QByteArray sql("SELECT ");
    sql += kLeaveColumns;
    sql += " FROM leave_request l LEFT JOIN employee e ON l.emp_no = e.emp_no";
    if (statusFilter >= 0) {
        sql += " WHERE l.status=";
        sql += QByteArray::number(statusFilter);
    }
    sql += " ORDER BY l.status, l.apply_time DESC LIMIT 500";

    if (!exec(sql, error))
        return out;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        while (MYSQL_ROW row = mysql_fetch_row(res))
            out.push_back(rowToLeave(row));
        mysql_free_result(res);
    }
    return out;
}

// ============ 我的请假（普通用户视角）============
QVector<LeaveRequest> DatabaseManager::listMyLeaves(const QString &empNo, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    QVector<LeaveRequest> out;

    QByteArray sql("SELECT ");
    sql += kLeaveColumns;
    sql += " FROM leave_request l LEFT JOIN employee e ON l.emp_no = e.emp_no"
           " WHERE l.emp_no=";
    sql += quote(empNo.trimmed());
    sql += " ORDER BY l.apply_time DESC LIMIT 200";

    if (!exec(sql, error))
        return out;

    if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
        while (MYSQL_ROW row = mysql_fetch_row(res))
            out.push_back(rowToLeave(row));
        mysql_free_result(res);
    }
    return out;
}

// ============ 审批（通过 / 驳回）============
// 只允许审批“待审批”的申请；审批人、时间与意见一并落库
bool DatabaseManager::reviewLeave(int leaveId, bool approve, const QString &reviewer,
                                  const QString &remark, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();

    // ① 先确认这条申请仍处于“待审批”，避免重复审批
    {
        QByteArray q("SELECT status FROM leave_request WHERE id=");
        q += QByteArray::number(leaveId);
        if (!exec(q, error))
            return false;
        bool found = false;
        int status = 0;
        if (MYSQL_RES *res = mysql_store_result(static_cast<MYSQL *>(m_conn))) {
            if (MYSQL_ROW row = mysql_fetch_row(res)) {
                found = true;
                status = row[0] ? atoi(row[0]) : 0;
            }
            mysql_free_result(res);
        }
        if (!found) {
            error = QStringLiteral("请假申请不存在");
            return false;
        }
        if (status != 0) {
            error = QStringLiteral("该申请已处理（当前状态：%1），不能重复审批")
                        .arg(status == 1 ? QStringLiteral("已通过") : QStringLiteral("已驳回"));
            return false;
        }
    }

    // ② 写入审批结果
    QByteArray sql("UPDATE leave_request SET status=");
    sql += QByteArray::number(approve ? 1 : 2);
    sql += ", reviewer=";
    sql += quote(reviewer.trimmed());
    sql += ", review_time=NOW(), review_remark=";
    sql += quote(remark.trimmed());
    sql += " WHERE id=";
    sql += QByteArray::number(leaveId);
    sql += " AND status=0";
    if (!exec(sql, error))
        return false;
    if (mysql_affected_rows(static_cast<MYSQL *>(m_conn)) == 0) {
        error = QStringLiteral("审批失败：申请状态已变化，请刷新后重试");
        return false;
    }
    return true;
}

// ============ 撤回本人未审批的申请 ============
bool DatabaseManager::cancelLeave(int leaveId, const QString &empNo, QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();

    // 只能撤回本人的、且仍处于待审批状态的申请
    QByteArray sql("DELETE FROM leave_request WHERE id=");
    sql += QByteArray::number(leaveId);
    sql += " AND emp_no=";
    sql += quote(empNo.trimmed());
    sql += " AND status=0";
    if (!exec(sql, error))
        return false;
    if (mysql_affected_rows(static_cast<MYSQL *>(m_conn)) == 0) {
        error = QStringLiteral("只能撤回本人尚未审批的申请");
        return false;
    }
    return true;
}

// ============ 待审批数量（页签/列表提示用）============
int DatabaseManager::pendingLeaveCount(QString &error)
{
    QMutexLocker lock(&m_mutex);
    error.clear();
    int n = 0;
    if (!scalarInt("SELECT COUNT(*) FROM leave_request WHERE status=0", &n, error))
        return 0;
    return n;
}
