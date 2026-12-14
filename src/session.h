#ifndef SESSION_H
#define SESSION_H

#include <QString>

// ============================================================================
//  UserSession —— 登录会话（需求文档 2.1 角色定义 / 2.3 权限矩阵 / 2.5 登录态保持）
//  三级权限：超级管理员（admin 账号，is_super=1）> 管理员（is_super=0）> 普通用户（员工）。
//  保存本次运行期间登录者的身份：角色、是否超级管理员、管理员 id 或员工工号与姓名、
//  首登改密标记。
//  生命周期：
//    程序启动为空（Role::None）→ 登录成功后由 logon 对话框填充并交给主窗口
//    → 主界面按角色裁剪页签与查询范围 → 「退出登录」时 clear() 并回到登录窗口。
//  派生能力：canManageAdmins() / canReviewLeave() / canApplyLeave() / canManageEmployees()
//            供页签与按钮的可见性判断，displayText() 提供标题栏文案。
//  说明：会话不持久化，程序重启后必须重新登录。
// ============================================================================
struct UserSession
{
    // 角色：未登录 / 管理员 / 普通用户
    enum Role { None = 0, Admin = 1, Employee = 2 };

    Role    role = None;
    int     adminId = 0;        // admin 表主键（管理员登录时有效）
    QString username;           // 管理员账号
    QString empNo;              // 员工工号（普通用户登录时有效）
    QString name;               // 员工姓名（用于界面显示）
    bool    mustChangePwd = false;   // 首次登录需强制修改密码（employee.must_change_pwd=1）
    bool    isSuperAdmin = false;    // 管理员登录时：true=超级管理员（可管理其他管理员账户）

    // ---- 三级权限判定：超级管理员 > 管理员 > 普通用户 ----
    bool isAdmin() const { return role == Admin; }
    bool isEmployee() const { return role == Employee; }
    bool isValid() const { return role == Admin || role == Employee; }
    // 「注册管理员账户」页签：仅超级管理员可见
    bool canManageAdmins() const { return role == Admin && isSuperAdmin; }
    // 「请假审批」页签：所有管理员（超级管理员 + 普通管理员）可见
    bool canReviewLeave() const { return role == Admin; }
    // 「请假申请」页签：普通用户（员工）提交申请
    bool canApplyLeave() const { return role == Employee; }
    // 员工管理 / 考勤统计页签：所有管理员可见
    bool canManageEmployees() const { return role == Admin; }

    // 主界面右上角显示文案：超级管理员：admin / 管理员：admin / 用户：张三(1101)
    QString displayText() const
    {
        if (role == Admin) {
            return isSuperAdmin ? QStringLiteral("超级管理员：%1").arg(username)
                                : QStringLiteral("管理员：%1").arg(username);
        }
        if (role == Employee)
            return QStringLiteral("用户：%1(%2)").arg(name, empNo);
        return QStringLiteral("未登录");
    }

    // 清空会话（退出登录时调用）
    void clear() { *this = UserSession(); }
};

#endif // SESSION_H
