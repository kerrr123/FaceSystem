#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QWidget>
#include <QSet>
#include <QMap>
#include <QDate>
#include <QVector>

#include <opencv2/core.hpp>
#include <opencv2/objdetect.hpp>

#include "databasemanager.h"
#include "facerecognizer.h"
#include "session.h"

class QLabel;
class QTableWidget;
class QCloseEvent;
class QTimer;
class CameraWorker;
class PieChartWidget;

namespace Ui {
class MainWindow;
}

// ============================================================================
//  MainWindow —— 系统主窗口（按三级权限展示页签）
//  角色层级：超级管理员（admin 账号）> 管理员 > 普通用户
//    · 超级管理员：考勤打卡 / 员工管理 / 考勤记录 / 考勤统计 / 请假审批 /
//                  注册管理员账户 / 修改密码
//    · 管理员    ：考勤打卡 / 员工管理 / 考勤记录 / 考勤统计 / 请假审批 / 修改密码
//    · 普通用户  ：考勤打卡 / 请假申请 / 我的考勤记录 / 修改密码
//  现有可工作链路（摄像头抓帧、Haar 检测、LBPH 识别、打卡入库）保持不变，
//  在其上扩展：三级权限、请假申请与审批、员工信息回填与更新、统计口径（含请假）。
// ============================================================================
class MainWindow : public QWidget
{
    Q_OBJECT
public:
    // session : 登录会话（由 logon 对话框成功后传入，决定页签权限与查询范围）
    explicit MainWindow(const UserSession &session, QWidget *parent = nullptr);
    ~MainWindow() override;

    // 用户点击「退出登录」后返回 true（main.cpp 据此回到登录窗口）
    bool logoutRequested() const { return m_logoutRequested; }

protected:
    void closeEvent(QCloseEvent *event) override;   // 关闭窗口前停止摄像头线程

private slots:
    // ==================== 考勤打卡页 ====================
    void onStartCamera();
    void onStopCamera();
    void onFrame(const QImage &annotated, const QImage &faceGray, bool hasFace);
    void onCameraError(const QString &message);
    void refreshClock();

    // ==================== 员工管理页 ====================
    void onEmpNoChanged(const QString &text);   // 工号实时校验（T07/T08）
    void onEmployeeSelected();                  // 选中列表行 → 回填左侧表单（便于更新）
    void onUpdateEmployee();                    // 保存对已存在员工的修改
    void onCaptureFaces();                      // 摄像头采集人脸样本
    void onImportPhotos();                      // 从照片导入人脸样本
    void onDeleteEmployee();                    // 删除选中员工（级联）
    void onRefreshEmployees();
    void onClearAllData();                      // 演示：清空业务数据
    void onClearDemoData();                     // 演示：只清空演示员工（工号 1~2 位）
    void onInitDemo();                          // 演示：生成虚拟员工与混合考勤
    void onSetDefaultPassword();                // 维护：修改员工初始密码默认值
    void onSetWorkStartTime();                  // 维护：修改标准上班时间
    void refreshRuntimeConfig();                // 运行参数变化后刷新界面提示与表单默认值

    // ==================== 考勤记录页 ====================
    void onQueryAttendance();
    void onExportExcel();

    // ==================== 考勤统计页 ====================
    void onStatQuery();
    void onExportStatReport();

    // ==================== 请假申请页（普通用户）====================
    void onApplyLeave();          // 提交请假申请
    void onResetLeaveForm();      // 重置申请表单
    void onRefreshMyLeaves();     // 刷新我的请假记录
    void onCancelLeave();         // 撤回选中申请

    // ==================== 请假审批页（所有管理员）====================
    void onQueryLeaves();         // 按状态筛选查询
    void onApproveLeave();        // 通过选中申请
    void onRejectLeave();         // 驳回选中申请

    // ==================== 注册管理员账户页（仅超级管理员）====================
    void onCreateAdmin();         // 创建管理员账号
    void onResetAdminForm();      // 清空创建表单
    void onRefreshAdmins();       // 刷新管理员列表
    void onDeleteAdmin();         // 删除选中管理员
    void onResetAdminPwd();       // 重置选中管理员密码

    // ==================== 修改密码页 ====================
    void onChangePassword();

    // ==================== 顶部 / 底部 ====================
    void onLogout();
    void onDbLogin();

private:
    void setupTables();          // 表格外观统一设置
    void setupStatCards();       // 统计指标卡片初始化
    void setupCardShadows();     // 给主要卡片加轻微投影（现代层次感）
    void applyPermissions();     // 按三级权限显示/隐藏页签、切换列与按钮文案
    void afterConnected();       // 数据库连接成功后的数据初始化
    void loadModel();            // 加载全部人脸样本并重新训练 LBPH
    void refreshEmployees();     // 刷新员工列表（含动态年龄/司龄/样本数）
    void refreshTodayLabel();    // 刷新“今日已打卡 N 人”
    void refreshStatViews();     // 刷新统计卡片 / 请假缺勤明细 / 环形图
    void refreshRecordViews();   // 按当前查询结果重绘记录表与汇总行
    void refreshMyLeaves();      // 刷新「我的请假记录」表
    void refreshLeaveTable();    // 刷新「请假审批」列表与汇总
    void refreshAdmins();        // 刷新「管理员账户列表」

    // 工号校验：合法返回 true；否则 hint 带出提示文案（文档 3.2.3）
    bool validateEmpNoInput(const QString &text, QString &hint) const;
    // 采集/导入前准备员工记录（已存在则复用），成功返回员工 id，失败返回 -1
    int  prepareEmployee(QString &error);
    bool detectSingleFace(const cv::Mat &gray, cv::Mat &faceOut);
    void finishRegister();                     // 采集/导入结束：入库 + 重训练
    void handlePunch(const Employee &emp);     // 识别到员工后的打卡处理
    void resetEmployeePassword(int row);       // 员工列表“重置密码”按钮

    // 员工表单：回填 / 清空 / 切换“编辑既有员工”状态（回填后工号锁定不可改）
    void fillEmployeeForm(const Employee &emp);
    void clearEmployeeForm();

    void setPunchStatus(const QString &text, const QString &color);  // 打卡状态提示
    void setFormMessage(const QString &text, bool error);            // 员工表单提示
    void setEmpNoHint(const QString &text);                          // 工号提示
    void setPwdHint(const QString &text, bool error);                // 改密提示
    void setLeaveMsg(const QString &text, bool error);               // 请假申请提示
    void setAdminMsg(const QString &text, bool error);               // 管理员创建提示
    QString currentRangeText() const;   // 导出用“查询范围：...”描述

    Ui::MainWindow *ui = nullptr;
    UserSession m_session;              // 当前登录会话（含是否超级管理员）

    CameraWorker  *m_worker = nullptr;  // 摄像头抓帧线程
    FaceRecognizer m_recognizer;        // LBPH 识别器
    cv::CascadeClassifier m_cascade;    // Haar 人脸检测器
    bool m_cascadeOk = false;           // 级联文件是否加载成功

    QMap<int, Employee> m_empById;      // label(employee.id) -> 员工信息
    QSet<int> m_punchedToday;           // 本次会话已处理过打卡的员工 id

    QTimer        *m_clockTimer = nullptr;   // 顶部实时时钟
    PieChartWidget *m_pie = nullptr;         // 统计页环形图（自绘）

    // 识别稳定判定：连续两帧识别为同一人才确认，避免误识
    int m_lastLabel = -1;
    int m_stableCount = 0;

    // 采集状态
    bool    m_capturing = false;
    int     m_captureTarget = 10;
    int     m_captureCount = 0;
    int     m_captureSkip = 0;
    QString m_captureEmpNo;
    QVector<cv::Mat> m_captureSamples;

    // 员工表单当前是否处于“编辑既有员工”状态（true 时工号只读、按钮变为保存）
    bool m_editingEmployee = false;

    // 当前查询结果（导出 Excel 时复用，不重新查库）
    QVector<AttendanceRecord> m_records;
    QDate m_recordDay;          // 本次查询使用的日期（无效 = 全部记录）

    // 当前统计结果（导出统计报表时复用）
    DayStat m_stat;
    QDate   m_statDay;
    QVector<DayException> m_exceptionList;   // 请假 / 缺勤明细

    // 当前请假相关结果
    QVector<LeaveRequest> m_leaveList;   // 请假审批页列表
    QVector<LeaveRequest> m_myLeaves;    // 我的请假列表
    QVector<AdminAccount> m_adminList;   // 管理员账户列表

    bool m_logoutRequested = false;   // 是否由「退出登录」关闭
};

#endif // MAINWINDOW_H
