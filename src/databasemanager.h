#ifndef DATABASEMANAGER_H
#define DATABASEMANAGER_H

#include <QString>
#include <QByteArray>
#include <QStringList>
#include <QVector>
#include <QMap>
#include <QMutex>
#include <QDate>
#include <QDateTime>

// ============================================================================
//  databasemanager.h —— 数据层契约（连接 / 账号 / 员工 / 样本 / 考勤 / 统计 / 请假 / 配置）
//  本文件只放声明与数据结构，实现按职责拆成四个 .cpp：
//    · databasemanager.cpp        连接建库、建表、老库自动补列升级、演示数据与运行参数
//    · databasemanageraccount.cpp 登录认证、密码与管理员账号管理（F01 / F07 / F08）
//    · databasemanagerdata.cpp    员工、人脸样本、打卡、记录查询、统计（F02–F04 / F06）
//    · databasemanagerleave.cpp   请假申请、审批、撤回（F09）
//  数据结构：
//    · Employee         —— 员工；年龄与司龄是派生值，由生日 / 入职日期动态计算，不落库
//    · AttendanceRecord —— 一条打卡流水或一条"请假"行（缺勤由统计算出来，不落库）
//    · DayStat          —— 某天统计（应到 / 实到 / 迟到 / 请假 / 缺勤）
//    · LeaveRequest     —— 一条请假申请（0=待审批 1=已通过 2=已驳回）
//    · AdminAccount     —— 管理员账号（isSuper 区分超级管理员与普通管理员）
//    · DbParams         —— MySQL 连接参数（默认值即本机预设，可在连接对话框里改）
//  全局工具函数：isLateAt() 迟到判定、calcAge() 年龄、calcServiceText() 司龄文案。
//  约定：接口一律返回 bool 表示成败，错误经 QString &error 传出；
//        未连接数据库时安全返回而非崩溃；内部加锁，保证线程安全。
// ============================================================================

// ============ 考勤判定常量（需求文档 4.2 迟到判定）============
// 标准上班时间的**默认值** 09:00:00：打卡时间「晚于」该时刻记为迟到（is_late=1），
// 「等于或早于」记为正常；09:00:00 整不算迟到，09:00:01 算迟到。
// 该值可在「员工管理 → 演示与维护 → 修改上班时间」中调整，调整后持久化到 app_setting 表，
// 运行时以 DatabaseManager::workStartTime() 为准（本常量仅作首次启动的默认值与回退值）。
extern const char kWorkStartTime[];

// ============ 账号默认值（需求文档 2.4 密码安全）============
// 默认管理员：admin / admin123（首次启动自动创建）
extern const char kDefaultAdminUser[];
extern const char kDefaultAdminPassword[];
// 员工初始密码：123456（管理员录入员工时可自定义）
extern const char kDefaultEmployeePassword[];

// 年龄计算：当前日期 − 出生日期（周岁），出生日期无效时返回 -1 表示“未知”
int calcAge(const QDate &birthDate);
// 司龄文案：当前日期 − 入职日期，显示为“X 年 Y 个月”；入职日期无效时返回“—”
QString calcServiceText(const QDate &hireDate);

// 迟到判定（需求文档 4.2 迟到判定与边界）：
//   打卡时间晚于上班时间 → 迟到；等于或早于 → 正常（09:00:00 整不算迟到，09:00:01 算迟到）
// 抽成独立函数，便于自测程序逐条验证边界，并保证打卡写入与统计口径完全一致。
//   单参数版本：按当前配置的上班时间（DatabaseManager::workStartTime()）判定；
//   双参数版本：显式指定基准时间，供自测与"改上班时间后判定随之变化"的验证使用。
bool isLateAt(const QTime &checkTime);
bool isLateAt(const QTime &checkTime, const QTime &workStart);

// ============ 员工信息（需求文档 3.1）============
// 年龄/司龄是随时间变化的派生值：库里只存 birth_date / hire_date，展示时动态计算
struct Employee
{
    int     id = 0;                 // employee.id，同时作为 LBPH 训练标签
    QString empNo;                  // 工号（1~4 位数字，真实员工用 4 位、演示员工用 1~2 位）
    QString name;                   // 姓名
    int     gender = 1;             // 性别：0=女，1=男
    QDate   birthDate;              // 出生日期（动态计算年龄）
    QDate   hireDate;               // 入职日期（动态计算司龄）
    QString department;             // 部门（可空）
    bool    mustChangePwd = false;  // 1=首次登录需修改密码
    int     sampleCount = 0;        // 人脸样本数（列表展示用，非 employee 表字段）

    // 性别显示文案（0=女，1=男）
    QString genderText() const { return gender == 0 ? QStringLiteral("女")
                                                    : QStringLiteral("男"); }
    // 年龄显示文案（未录入出生日期时显示“—”）
    QString ageText() const
    {
        const int a = calcAge(birthDate);
        return a < 0 ? QStringLiteral("—") : QString::number(a);
    }
    // 司龄显示文案（未录入入职日期时显示“—”）
    QString serviceText() const { return calcServiceText(hireDate); }
};

// ============ 管理员账号（admin 表 —— 三级权限的最上层）============
// 角色层级：超级管理员（admin 账号，is_super=1）> 管理员（is_super=0）> 普通用户（employee）
//    · 超级管理员：全部功能 + 注册/管理其他管理员账户；
//    · 管理员    ：全部业务功能（含请假审批），但看不到「注册管理员账户」页签。
struct AdminAccount
{
    int       id = 0;
    QString   username;             // 登录账号
    bool      isSuper = false;      // true=超级管理员
    QDateTime createdAt;            // 创建时间（列表展示）

    // 角色文案：超级管理员 / 管理员
    QString roleText() const { return isSuper ? QStringLiteral("超级管理员")
                                              : QStringLiteral("管理员"); }
};

// ============ 考勤记录（一行 = 一条打卡流水，或一条“请假”标记行）============
// 注意：缺勤不是 attendance 的一种状态行，而是“当天没有任何打卡记录”，
//       由统计算出来（需求文档 7.2 口径 3），因此本结构只有 正常/迟到/请假 三种状态。
struct AttendanceRecord
{
    int       id = 0;
    QString   empNo;
    QString   name;
    QString   department;
    QDateTime checkTime;        // 打卡时间（请假行为空）
    bool      isLate = false;   // true=迟到，false=正常
    bool      isLeave = false;  // true=该行是“已批准的请假”（不是打卡流水）
    QDate     day;              // 所在日期：打卡行 = check_time 的日期，请假行 = 当天

    // 状态文案：正常 / 迟到 / 请假
    QString statusText() const
    {
        if (isLeave)
            return QStringLiteral("请假");
        return isLate ? QStringLiteral("迟到") : QStringLiteral("正常");
    }
    // 状态配色：正常绿 / 迟到红 / 请假粉（与统计页语义色一致）
    QString statusColorName() const
    {
        if (isLeave)
            return QStringLiteral("#EC4899");
        return isLate ? QStringLiteral("#DC2626") : QStringLiteral("#16A34A");
    }
};

// 某一天的考勤统计汇总（需求文档 7.1，扩展“请假”口径）
struct DayStat
{
    int expected = 0;   // 应到：该日已在系统中的员工数
    int present = 0;    // 实到：当天有打卡记录的去重人数
    int late = 0;       // 迟到：当天 is_late=1 的去重人数
    int onLeave = 0;    // 请假：当天有“已批准”请假且当天未打卡的去重人数
    int absent = 0;     // 缺勤：应到 − 实到 − 请假（打卡后不计缺勤，请假后亦不计缺勤）
};

// ============ 请假申请（F08 请假申请与审批）============
struct LeaveRequest
{
    int       id = 0;
    QString   empNo;
    QString   name;             // 关联查询带出（列表展示用）
    QString   department;
    QString   leaveType;        // 事假 / 病假 / 年假 / 调休
    QDate     startDate;
    QDate     endDate;
    int       days = 0;         // 请假天数（含首尾）
    QString   reason;
    int       status = 0;       // 0=待审批 1=已通过 2=已驳回
    QDateTime applyTime;
    QString   reviewer;         // 审批人账号 / 工号
    QDateTime reviewTime;
    QString   reviewRemark;     // 审批意见

    // 状态文案与配色（待审批橙 / 已通过绿 / 已驳回红）
    QString statusText() const
    {
        switch (status) {
        case 1:  return QStringLiteral("已通过");
        case 2:  return QStringLiteral("已驳回");
        default: return QStringLiteral("待审批");
        }
    }
    QString statusColorName() const
    {
        switch (status) {
        case 1:  return QStringLiteral("#16A34A");
        case 2:  return QStringLiteral("#DC2626");
        default: return QStringLiteral("#EA580C");
        }
    }
};

// 统计页“异常明细”一行：缺勤或请假（F06 + F08）
struct DayException
{
    Employee emp;
    bool     isLeave = false;   // true=请假，false=缺勤

    QString statusText() const { return isLeave ? QStringLiteral("请假")
                                                : QStringLiteral("缺勤"); }
    QString statusColorName() const { return isLeave ? QStringLiteral("#EC4899")
                                                     : QStringLiteral("#DC2626"); }
};

// MySQL 连接参数（默认值 = 项目原有预设，可在数据库登录弹窗中修改）
struct DbParams
{
    QString host = QStringLiteral("127.0.0.1");
    int     port = 3306;
    QString user = QStringLiteral("root");
    QString password = QStringLiteral("123456");
    QString database = QStringLiteral("face_attendance");
};

// ============ MySQL 直连封装（MySQL C API，接口内部加锁，线程安全）============
// 职责：
//   1) connect() 时自动建库建表（admin/employee/face_sample/attendance）并写入默认管理员；
//   2) 兼容老库：缺列自动 ALTER TABLE 补列（需求文档 8.3、验收用例 T32/T33）；
//   3) 提供登录认证、员工管理、人脸样本、考勤打卡与统计的全部 SQL 操作。
class DatabaseManager
{
public:
    static DatabaseManager &instance();

    // ---- 连接参数：读取/设置（改完需重新 connect 生效）----
    DbParams params() const { return m_params; }
    void setParams(const DbParams &p) { m_params = p; }
    bool isConnected() const { return m_conn != nullptr; }

    // 连接 MySQL 并自动建库/建表/补列；失败返回 false 并带出错误信息
    bool connect(QString &error);
    // 仅测试给定参数能否连通（不影响当前连接），供“测试连接”按钮使用
    bool testConnect(const DbParams &p, QString &error);

    // ==================== 登录与密码（F01 / F07）====================
    // 管理员登录：成功返回 true 并回填 out（含是否超级管理员）；
    // 账号密码错误时返回 false 且 error 为空串，由界面统一提示“账号或密码错误，请重试”
    // （以此区别真正的数据库故障）
    bool loginAdmin(const QString &username, const QString &password,
                    AdminAccount &out, QString &error);
    // 普通用户登录（工号 + 密码）：成功返回 true 并回填 out
    bool loginEmployee(const QString &empNo, const QString &password,
                       Employee &out, QString &error);
    // 修改管理员本人密码：先校验旧密码
    bool changeAdminPassword(int adminId, const QString &oldPwd,
                             const QString &newPwd, QString &error);
    // 修改员工本人密码：先校验旧密码，改完后清除 must_change_pwd 标记
    bool changeEmployeePassword(const QString &empNo, const QString &oldPwd,
                                const QString &newPwd, QString &error);
    // 管理员重置员工密码（重置后 must_change_pwd=1，员工下次登录需改密）
    bool resetEmployeePassword(const QString &empNo, const QString &newPwd,
                               QString &error);
    // 查询某员工是否仍需首次改密（must_change_pwd=1）
    bool needChangePassword(const QString &empNo, bool &need, QString &error);

    // ==================== 员工管理（F03）====================
    // 员工列表（含动态年龄/司龄与样本数）
    QVector<Employee> listEmployees(QString &error);
    // 按工号查询单个员工；不存在返回 false 且 error 为空串
    bool findEmployee(const QString &empNo, Employee &out, QString &error);
    // 新增员工：成功后回填 emp.id；工号重复时返回 false 并给出提示文案
    bool addEmployee(Employee &emp, const QString &initialPassword, QString &error);
    // 更新员工信息（姓名 / 性别 / 出生日期 / 入职日期 / 部门）：工号作为唯一标识不可修改
    bool updateEmployee(const Employee &emp, QString &error);
    // 删除员工：外键 ON DELETE CASCADE 级联删除人脸样本与考勤记录，
    //          并在应用层一并清理该员工的请假申请（请假表未建外键，见 8.1 说明）
    bool deleteEmployee(const QString &empNo, QString &error);
    // 某员工的人脸样本数（删除确认框文案用）
    int sampleCountOf(const QString &empNo, QString &error);
    // 某员工的考勤记录数（删除确认框文案用）
    int attendanceCountOf(const QString &empNo, QString &error);

    // ==================== 人脸样本（F03 人脸注册）====================
    // 追加一张人脸样本（PNG 字节流，二进制安全）
    bool addFaceSample(const QString &empNo, const QByteArray &png, QString &error);
    // 加载全部样本用于 LBPH 训练（key = 员工 id）
    bool loadAllSamples(QMap<int, QVector<QByteArray> > &samples, QString &error);
    // 工号 -> 样本数
    QMap<QString, int> sampleCounts(QString &error);

    // ==================== 考勤打卡与查询（F02 / F04 / F06）====================
    // 打卡：每人每天只记一条；alreadyPunched=true 表示当天已打过卡（不重复插入）；
    //       isLate 按 kWorkStartTime 判定并落库到 is_late
    bool punch(const QString &empNo, bool &alreadyPunched, bool &isLate, QString &error);
    // 考勤记录查询：day 有效=按日期查询，无效=全部记录；
    //             onlySelf=true 时只查本人（普通用户），empNo 为本人工号；上限 500 条
    QVector<AttendanceRecord> queryAttendance(const QDate &day, bool onlySelf,
                                              const QString &empNo, QString &error);
    // 某天统计：应到/实到/迟到/请假/缺勤（全部由 SQL 聚合得出）
    bool queryDayStat(const QDate &day, DayStat &stat, QString &error);
    // 某天异常明细：缺勤 + 请假（请假人不再计为缺勤），每项带状态标记
    QVector<DayException> listDayExceptions(const QDate &day, QString &error);
    // 今天已打卡人数（打卡页“今日已打卡 N 人”）
    int attendanceCountToday(QString &error);

    // ==================== 管理员账号管理（F08，仅超级管理员可用）====================
    // 管理员列表（含角色与创建时间），用于「注册管理员账户」页签的右侧列表
    QVector<AdminAccount> listAdmins(QString &error);
    // 新增管理员账号：账号重复时返回 false 并给出提示；初始密码同样加盐哈希存储
    bool addAdmin(const QString &username, const QString &password, QString &error);
    // 删除管理员账号：不允许删除超级管理员本人与最后一个超级管理员
    bool deleteAdmin(int adminId, QString &error);
    // 重置指定管理员的密码（超级管理员操作）
    bool resetAdminPassword(int adminId, const QString &newPassword, QString &error);
    // 管理员账号数量（列表标题展示用）
    int adminCount(QString &error);

    // ==================== 请假申请与审批（F09 请假流程）====================
    // 提交请假申请：起止日期校验（不早于今天之前、结束不早于开始、不跨已申请区间）后入库
    bool applyLeave(const QString &empNo, const QDate &start, const QDate &end,
                    const QString &leaveType, const QString &reason, QString &error);
    // 审批列表：statusFilter = -1 全部 / 0 待审批 / 1 已通过 / 2 已驳回
    QVector<LeaveRequest> listLeaveRequests(int statusFilter, QString &error);
    // 我的请假（普通用户视图）
    QVector<LeaveRequest> listMyLeaves(const QString &empNo, QString &error);
    // 审批：approve=true 通过 / false 驳回，记录审批人与意见
    bool reviewLeave(int leaveId, bool approve, const QString &reviewer,
                     const QString &remark, QString &error);
    // 待审批数量（页签与列表标题提示用）
    int pendingLeaveCount(QString &error);
    // 撤回本人尚未审批的申请
    bool cancelLeave(int leaveId, const QString &empNo, QString &error);

    // ==================== 演示 / 维护功能 ====================
    bool clearAllData(QString &error);   // 一键清空业务数据（员工/样本/考勤/请假）
    // 只清空"演示员工"（工号为 1~2 位数字，由 initDemoData 生成），真实员工不受影响；
    // removed 回传被删除的员工数，便于界面汇报"已清空 N 名演示员工"
    bool clearDemoData(int &removed, QString &error);
    // 生成 20 名虚拟员工（工号 1~20，即 1 位或 2 位数字，便于与真实工号区分）
    // + 今天的混合考勤：9 正常 / 6 迟到 / 2 请假(已批准) / 3 缺勤
    // 打卡时间以当前配置的上班时间为基准偏移，初始密码取当前配置的默认密码
    bool initDemoData(int *outNormal, int *outLate, int *outAbsent, int *outOnLeave,
                      QString &error);

    // ==================== 运行参数配置（F10 演示与维护）====================
    // 两项运行参数持久化在 app_setting 表（键值对），连接成功后自动加载：
    //   work_start_time           标准上班时间（默认 09:00:00）：迟到判定、打卡页提示、
    //                             演示数据打卡时间基准都用它；已落库的历史 is_late 不受影响
    //   default_employee_password 员工初始密码默认值（默认 123456）：录入表单默认值、
    //                             重置员工密码的默认值、演示员工密码都用它
    QTime   workStartTime() const;
    QString defaultEmployeePassword() const;
    bool setWorkStartTime(const QTime &time, QString &error);
    bool setDefaultEmployeePassword(const QString &password, QString &error);

    // 演示员工工号规则：非空且为 1~2 位纯数字（真实员工为 4 位工号）
    static bool isDemoEmployeeNo(const QString &empNo);

private:
    DatabaseManager();
    ~DatabaseManager();
    DatabaseManager(const DatabaseManager &) = delete;
    DatabaseManager &operator=(const DatabaseManager &) = delete;

    // ---- 底层执行 ----
    bool exec(const QByteArray &sql, QString &error);   // 原始字节安全执行
    bool exec(const char *sql, QString &error);
    QByteArray quote(const QString &s);                 // 转义(UTF-8 字节)并加引号
    QByteArray quoteBytes(const QByteArray &raw);       // 二进制安全转义并加引号
    // 取单个整数结果（COUNT 等）；查询失败返回 false
    bool scalarInt(const QByteArray &sql, int *out, QString &error);

    // ---- 表结构初始化与老库升级（需求文档 8.3）----
    bool ensureColumn(const char *table, const char *column,
                      const char *definition, QString &error);   // 列不存在则 ALTER TABLE 补列
    bool columnExists(const char *table, const char *column,
                      bool &exists, QString &error);             // 查 information_schema
    bool ensureSchema(QString &error);                 // 建表 + 兼容老库补列
    bool ensureDefaultAdmin(QString &error);           // admin 表为空时写入 admin/admin123
    bool ensureSuperAdmin(QString &error);             // 保证至少有一个超级管理员（老库升级用）
    bool fillLegacyEmployeePasswords(QString &error);  // 老库员工写入默认密码哈希
    bool ensureSettingTable(QString &error);           // 建 app_setting 表并写入默认运行参数
    bool loadSettings(QString &error);                 // 从 app_setting 读出运行参数到内存
    bool saveSetting(const QString &key, const QString &value,
                     QString &error);                  // 写入单个运行参数（UPSERT）

    // ---- 行读取辅助 ----
    static Employee rowToEmployee(char **row);   // 按固定列顺序解析员工行
    static QByteArray employeeColumns(const char *prefix = nullptr);  // 员工列清单（可加表前缀）

    DbParams m_params;          // 连接参数（默认 = 代码预设）
    void    *m_conn = nullptr;  // MYSQL*
    QMutex   m_mutex;

    // 运行参数（app_setting 表的内存副本；默认值见 kWorkStartTime / kDefaultEmployeePassword）
    QTime   m_workStartTime;               // 标准上班时间
    QString m_defaultEmployeePassword;     // 员工初始密码默认值

    // 老库 face_sample 表用的是 image 列（新结构为 sample_data）：
    // 为 true 时插入样本要同时写两列，读取时用 COALESCE 兼容
    bool m_faceSampleHasLegacyImage = false;
};

#endif // DATABASEMANAGER_H
