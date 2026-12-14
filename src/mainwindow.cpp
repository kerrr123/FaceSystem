// ============================================================================
//  mainwindow.cpp —— 主窗口实现（F02–F07 全部界面逻辑）
//  覆盖需求：F02 考勤打卡 / F03 员工管理 / F04 考勤记录查询 / F05 导出 Excel /
//            F06 考勤统计 / F07 修改密码，以及 2.3 权限矩阵、2.5 登录态保持。
//  说明：摄像头抓帧、Haar 检测、LBPH 识别等既有链路保持不变，
//        本文件只在其上扩展角色权限、员工表单、导出与统计口径。
// ============================================================================
#include "mainwindow.h"
#include "ui_mainwindow.h"

#include <QAbstractItemView>
#include <QBrush>
#include <QCloseEvent>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QGraphicsDropShadowEffect>
#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include "cameraworker.h"
#include "dblogindialog.h"
#include "excelexporter.h"
#include "piechartwidget.h"
#include "statcard.h"
#include "theme.h"

namespace {
const int kSampleCountPerEmployee = 10;   // 每位员工采集的人脸样本数（需求文档 3.4）
const int kSampleSkipFrames = 6;          // 采集时每隔几帧取一张，拉开样本差异

// 打卡状态提示配色（需求文档 4.3 打卡成功提示）
const char *const kColorNormal    = "#16A34A";   // 正常打卡：绿
const char *const kColorLate      = "#EA580C";   // 迟到打卡：橙红
const char *const kColorDuplicate = "#CA8A04";   // 重复打卡：黄
const char *const kColorError     = "#DC2626";   // 未识别 / 错误：红
const char *const kColorInfo      = "#2563EB";   // 进行中提示：主色蓝
const char *const kColorMuted     = "#64748B";   // 中性提示：灰

// QImage → OpenCV 灰度图（识别与采集共用）
cv::Mat qImageToGrayMat(const QImage &img)
{
    if (img.isNull())
        return cv::Mat();
    const QImage g = img.convertToFormat(QImage::Format_Grayscale8);
    cv::Mat m(g.height(), g.width(), CV_8UC1,
              const_cast<uchar *>(g.constBits()),
              static_cast<size_t>(g.bytesPerLine()));
    return m.clone();
}

// 弹出“保存 Excel”对话框并返回用户选择的完整路径（取消时返回空串）
// 说明：这里显式使用 Qt 自带文件对话框（DontUseNativeDialog），
//       一是与整体浅色主题风格统一，二是控件可被自动化测试脚本定位。
QString askSaveExcelPath(QWidget *parent, const QString &title,
                         const QString &dirPath, const QString &defaultName)
{
    QFileDialog dlg(parent, title, dirPath);
    dlg.setAcceptMode(QFileDialog::AcceptSave);
    dlg.setNameFilter(QStringLiteral("Excel 文件 (*.xlsx)"));
    dlg.setDefaultSuffix(QStringLiteral("xlsx"));
    dlg.selectFile(defaultName);
    dlg.setOption(QFileDialog::DontUseNativeDialog, true);
    if (dlg.exec() != QDialog::Accepted)
        return QString();

    const QStringList files = dlg.selectedFiles();
    return files.isEmpty() ? QString() : files.first();
}

// 设置某一列的单元格与表头对齐方式（表头与内容保持一致，表格更整齐）
void setColumnAlignment(QTableWidget *table, int column, Qt::Alignment align)
{
    if (!table || column < 0 || column >= table->columnCount())
        return;
    if (QTableWidgetItem *header = table->horizontalHeaderItem(column))
        header->setTextAlignment(align);
    for (int row = 0; row < table->rowCount(); ++row) {
        if (QTableWidgetItem *item = table->item(row, column))
            item->setTextAlignment(align);
    }
}

// 按列对齐规则批量设置：数字/状态列居中，文本列左对齐（避免宽列里文字“贴左”显得歪斜）
void applyTableAlignment(QTableWidget *table, const QVector<Qt::Alignment> &aligns)
{
    if (!table)
        return;
    for (int col = 0; col < aligns.size() && col < table->columnCount(); ++col)
        setColumnAlignment(table, col, aligns.at(col));
}

const Qt::Alignment kAlignCenter = Qt::AlignHCenter | Qt::AlignVCenter;   // 数字/状态列
const Qt::Alignment kAlignLeft = Qt::AlignLeft | Qt::AlignVCenter;        // 文本列
} // namespace

// ============================ 构造与初始化 ============================

MainWindow::MainWindow(const UserSession &session, QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::MainWindow)
    , m_session(session)
{
    ui->setupUi(this);
    m_captureTarget = kSampleCountPerEmployee;
    ui->captureBtn->setText(QStringLiteral("采集人脸(%1张)").arg(m_captureTarget));

    setupTables();
    setupStatCards();
    setupCardShadows();
    applyPermissions();   // 按角色控制页签与列（权限矩阵 2.3）
    refreshRuntimeConfig();   // 上班时间 / 初始密码默认值（F10 运行参数）

    // 品牌位图标：与窗口图标、登录窗徽标共用资源库里同一个图标（换图标只需改资源文件）
    ui->appLogo->setPixmap(Theme::appIconPixmap(48));
    ui->appLogo->setToolTip(QStringLiteral("人脸识别考勤系统"));

    // 日期类控件默认值：查询/统计默认今天，入职日期默认今天，请假起止默认今天
    ui->dateEdit->setDate(QDate::currentDate());
    ui->statDateEdit->setDate(QDate::currentDate());
    ui->hireDateEdit->setDate(QDate::currentDate());
    ui->leaveStartEdit->setDate(QDate::currentDate());
    ui->leaveEndEdit->setDate(QDate::currentDate());

    // ---- 摄像头抓帧线程（既有链路，保持不变）----
    m_worker = new CameraWorker(this);
    connect(m_worker, &CameraWorker::frameReady, this, &MainWindow::onFrame);
    connect(m_worker, &CameraWorker::cameraError, this, &MainWindow::onCameraError);

    // ---- 打卡页 ----
    connect(ui->startBtn, &QPushButton::clicked, this, &MainWindow::onStartCamera);
    connect(ui->stopBtn, &QPushButton::clicked, this, &MainWindow::onStopCamera);

    // ---- 员工管理页 ----
    connect(ui->empNoEdit, &QLineEdit::textChanged, this, &MainWindow::onEmpNoChanged);
    connect(ui->captureBtn, &QPushButton::clicked, this, &MainWindow::onCaptureFaces);
    connect(ui->importBtn, &QPushButton::clicked, this, &MainWindow::onImportPhotos);
    connect(ui->employeeUpdateBtn, &QPushButton::clicked, this, &MainWindow::onUpdateEmployee);
    connect(ui->deleteBtn, &QPushButton::clicked, this, &MainWindow::onDeleteEmployee);
    connect(ui->refreshBtn, &QPushButton::clicked, this, &MainWindow::onRefreshEmployees);
    connect(ui->clearAllBtn, &QPushButton::clicked, this, &MainWindow::onClearAllData);
    connect(ui->demoBtn, &QPushButton::clicked, this, &MainWindow::onInitDemo);
    connect(ui->clearDemoBtn, &QPushButton::clicked, this, &MainWindow::onClearDemoData);
    connect(ui->setDefaultPwdBtn, &QPushButton::clicked, this, &MainWindow::onSetDefaultPassword);
    connect(ui->setWorkTimeBtn, &QPushButton::clicked, this, &MainWindow::onSetWorkStartTime);
    // 选中员工列表某一行 → 自动回填左侧表单，便于查看与更新员工信息
    connect(ui->empTable, &QTableWidget::itemSelectionChanged,
            this, &MainWindow::onEmployeeSelected);

    // ---- 请假申请页（普通用户）----
    connect(ui->leaveSubmitBtn, &QPushButton::clicked, this, &MainWindow::onApplyLeave);
    connect(ui->leaveResetBtn, &QPushButton::clicked, this, &MainWindow::onResetLeaveForm);
    connect(ui->leaveRefreshBtn, &QPushButton::clicked, this, &MainWindow::onRefreshMyLeaves);
    connect(ui->leaveCancelBtn, &QPushButton::clicked, this, &MainWindow::onCancelLeave);

    // ---- 请假审批页（所有管理员）----
    connect(ui->leaveQueryBtn, &QPushButton::clicked, this, &MainWindow::onQueryLeaves);
    connect(ui->leaveReviewRefreshBtn, &QPushButton::clicked, this, &MainWindow::onQueryLeaves);
    connect(ui->leaveApproveBtn, &QPushButton::clicked, this, &MainWindow::onApproveLeave);
    connect(ui->leaveRejectBtn, &QPushButton::clicked, this, &MainWindow::onRejectLeave);

    // ---- 注册管理员账户页（仅超级管理员）----
    connect(ui->adminCreateBtn, &QPushButton::clicked, this, &MainWindow::onCreateAdmin);
    connect(ui->adminFormResetBtn, &QPushButton::clicked, this, &MainWindow::onResetAdminForm);
    connect(ui->adminRefreshBtn, &QPushButton::clicked, this, &MainWindow::onRefreshAdmins);
    connect(ui->adminDeleteBtn, &QPushButton::clicked, this, &MainWindow::onDeleteAdmin);
    connect(ui->adminResetPwdBtn, &QPushButton::clicked, this, &MainWindow::onResetAdminPwd);

    // ---- 考勤记录页 ----
    connect(ui->queryBtn, &QPushButton::clicked, this, &MainWindow::onQueryAttendance);
    connect(ui->exportBtn, &QPushButton::clicked, this, &MainWindow::onExportExcel);
    connect(ui->allRadio, &QRadioButton::toggled, this, [this](bool checked) {
        // 切换查询范围后立即刷新（未连接数据库时由 onQueryAttendance 内部守卫）
        if (checked) onQueryAttendance();
    });
    connect(ui->dayRadio, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked) onQueryAttendance();
    });
    connect(ui->dateEdit, &QDateEdit::dateChanged, this, [this](const QDate &) {
        // 按日期模式下改日期即重新查询；启动早期未连接数据库时不查询（坑位清单第 7 条）
        if (ui->dayRadio->isChecked() && DatabaseManager::instance().isConnected())
            onQueryAttendance();
    });

    // ---- 考勤统计页 ----
    connect(ui->statBtn, &QPushButton::clicked, this, &MainWindow::onStatQuery);
    connect(ui->exportStatBtn, &QPushButton::clicked, this, &MainWindow::onExportStatReport);
    // 统计日期改变即自动重新统计，避免“日期框显示的日期”与“表格里的数据”不是同一天
    connect(ui->statDateEdit, &QDateEdit::dateChanged, this, [this](const QDate &) {
        if (DatabaseManager::instance().isConnected())
            onStatQuery();
    });
    // 每次切换到「考勤记录」「考勤统计」「请假审批」「我的请假」页都自动刷新一次，
    // 避免停留在旧查询结果上（例如打卡 / 新建员工 / 审批后回看，数据仍是上一次查询的）
    connect(ui->tabWidget, &QTabWidget::currentChanged, this, [this](int index) {
        if (!DatabaseManager::instance().isConnected())
            return;
        if (index == ui->tabWidget->indexOf(ui->tabStat))
            onStatQuery();
        else if (index == ui->tabWidget->indexOf(ui->tabRecord))
            onQueryAttendance();
        else if (index == ui->tabWidget->indexOf(ui->tabLeaveReview))
            onQueryLeaves();
        else if (index == ui->tabWidget->indexOf(ui->tabLeaveApply))
            refreshMyLeaves();
        else if (index == ui->tabWidget->indexOf(ui->tabAdminAccount))
            refreshAdmins();
    });

    // ---- 修改密码页 ----
    connect(ui->changePwdBtn, &QPushButton::clicked, this, &MainWindow::onChangePassword);

    // ---- 顶部时钟与退出登录 / 底部数据库连接 ----
    m_clockTimer = new QTimer(this);
    connect(m_clockTimer, &QTimer::timeout, this, &MainWindow::refreshClock);
    m_clockTimer->start(1000);
    refreshClock();
    connect(ui->logoutBtn, &QPushButton::clicked, this, &MainWindow::onLogout);
    connect(ui->dbLoginBtn, &QPushButton::clicked, this, &MainWindow::onDbLogin);

    // ---- 统计页饼图（自绘控件放在 .ui 预留的容器里）----
    auto *chartLayout = new QVBoxLayout(ui->statChartArea);
    chartLayout->setContentsMargins(0, 0, 0, 0);
    m_pie = new PieChartWidget(ui->statChartArea);
    chartLayout->addWidget(m_pie);

    // ---- Haar 人脸检测器（照片导入人脸检测用；文件路径不硬编码）----
    m_cascadeOk = false;
    const QString cascadePath = locateCascadeFile();
    if (!cascadePath.isEmpty())
        m_cascadeOk = m_cascade.load(cascadePath.toLocal8Bit().toStdString());

    // ---- 初始按钮状态：未开摄像头、工号未填 ----
    ui->stopBtn->setEnabled(false);
    ui->captureBtn->setEnabled(false);
    ui->importBtn->setEnabled(false);

    // ---- 数据库：启动阶段（main.cpp）已自动连接，连上则初始化数据 ----
    if (DatabaseManager::instance().isConnected()) {
        afterConnected();
    } else {
        ui->dbStatusLabel->setText(
            QStringLiteral("数据库未连接（点击右下角「数据库连接」进行连接）"));
        setPunchStatus(QStringLiteral("数据库未连接：请先在底部完成数据库连接"), kColorError);
    }
}

MainWindow::~MainWindow()
{
    if (m_worker)
        m_worker->stopCamera();
    delete ui;
}

// 关闭窗口前停止摄像头线程，避免后台线程访问已析构对象
void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_worker)
        m_worker->stopCamera();
    QWidget::closeEvent(event);
}

// ============================ 界面初始化辅助 ============================

// 表格统一外观：整行选择、只读、无网格线、隐藏行号、列宽自适应
void MainWindow::setupTables()
{
    const auto setupOne = [](QTableWidget *table) {
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setShowGrid(false);
        table->setFrameShape(QFrame::NoFrame);
        table->setWordWrap(false);
        table->setAlternatingRowColors(true);
        table->setFocusPolicy(Qt::NoFocus);
        table->verticalHeader()->setVisible(false);
        table->verticalHeader()->setDefaultSectionSize(38);
        table->horizontalHeader()->setHighlightSections(false);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    };
    setupOne(ui->empTable);
    setupOne(ui->recordTable);
    setupOne(ui->absentTable);
    setupOne(ui->leaveTable);       // 请假审批列表
    setupOne(ui->myLeaveTable);     // 我的请假记录
    setupOne(ui->adminTable);       // 管理员账户列表

    // 员工表最后一列是「重置密码」按钮：固定列宽，避免按钮被裁切
    // （ResizeToContents 只统计单元格文本宽度，不会考虑单元格内控件的尺寸）
    ui->empTable->horizontalHeader()->setSectionResizeMode(7, QHeaderView::Fixed);
    ui->empTable->setColumnWidth(7, 130);
}

// 统计卡片配色（应到蓝 / 实到绿 / 迟到橙 / 请假粉 / 缺勤红）
void MainWindow::setupStatCards(){
    ui->statExpectedCard->configure(QStringLiteral("应到人数"), Theme::kPrimary,
                                    QStringLiteral("当天在册员工总数"));
    ui->statPresentCard->configure(QStringLiteral("实到人数"), Theme::kSuccess,
                                   QStringLiteral("当天有打卡记录的人数"));
    ui->statLateCard->configure(QStringLiteral("迟到人数"), Theme::kWarning,
                                QStringLiteral("晚于 09:00:00 打卡"));
    ui->statLeaveCard->configure(QStringLiteral("请假人数"), Theme::kLeave,
                                 QStringLiteral("当天已批准请假且未打卡"));
    ui->statAbsentCard->configure(QStringLiteral("缺勤人数"), Theme::kDanger,
                                  QStringLiteral("当天无打卡且未请假"));
}

// 给主要卡片加轻微投影，让内容区从画布上“浮”起来（现代扁平风格常用手法）
// 说明：含表格滚动的卡片不加阴影，避免 QGraphicsEffect 与滚动视口叠加产生残影。
void MainWindow::setupCardShadows()
{
    const QVector<QFrame *> cards = {
        ui->videoCard, ui->statusCard, ui->formCard,
        ui->recordFilterCard, ui->statFilterCard, ui->pwdCard
    };
    for (QFrame *card : cards) {
        auto *shadow = new QGraphicsDropShadowEffect(card);
        shadow->setBlurRadius(20);
        shadow->setOffset(0, 4);
        shadow->setColor(QColor(15, 23, 42, 16));
        card->setGraphicsEffect(shadow);
    }
}

// 按三级权限应用页签可见性：超级管理员 > 管理员 > 普通用户
//   超级管理员：打卡 / 员工管理 / 考勤记录 / 考勤统计 / 请假审批 / 注册管理员账户 / 改密
//   管理员    ：打卡 / 员工管理 / 考勤记录 / 考勤统计 / 请假审批 / 改密
//   普通用户  ：打卡 / 请假申请 / 我的考勤记录 / 改密
void MainWindow::applyPermissions()
{
    ui->userLabel->setText(m_session.displayText());

    const int employeeTab = ui->tabWidget->indexOf(ui->tabEmployee);
    const int statTab = ui->tabWidget->indexOf(ui->tabStat);
    const int recordTab = ui->tabWidget->indexOf(ui->tabRecord);
    const int reviewTab = ui->tabWidget->indexOf(ui->tabLeaveReview);
    const int adminTab = ui->tabWidget->indexOf(ui->tabAdminAccount);
    const int applyTab = ui->tabWidget->indexOf(ui->tabLeaveApply);

    if (m_session.isAdmin()) {
        // 管理员视图：全员记录（工号 | 姓名 | 部门 | 日期 | 打卡时间 | 状态）
        if (recordTab >= 0)
            ui->tabWidget->setTabText(recordTab, QStringLiteral("考勤记录"));
        ui->recordTitleLabel->setText(QStringLiteral("考勤记录"));
        ui->exportBtn->setText(QStringLiteral("导出 Excel"));
        if (ui->recordTable->columnCount() != 6) {
            ui->recordTable->setColumnCount(6);
            ui->recordTable->setHorizontalHeaderLabels(
                { QStringLiteral("工号"), QStringLiteral("姓名"), QStringLiteral("部门"),
                  QStringLiteral("日期"), QStringLiteral("打卡时间"), QStringLiteral("状态") });
        }
        // 请假申请页签仅普通用户使用；注册管理员账户页签仅超级管理员可见
        // 说明：可见性与可选择性同时设置（隐藏 + 禁用双保险），避免任何途径切到无权限页面
        if (applyTab >= 0) {
            ui->tabWidget->setTabVisible(applyTab, false);
            ui->tabWidget->setTabEnabled(applyTab, false);
        }
        if (adminTab >= 0) {
            ui->tabWidget->setTabVisible(adminTab, m_session.canManageAdmins());
            ui->tabWidget->setTabEnabled(adminTab, m_session.canManageAdmins());
        }
        if (reviewTab >= 0) {
            ui->tabWidget->setTabVisible(reviewTab, m_session.canReviewLeave());
            ui->tabWidget->setTabEnabled(reviewTab, m_session.canReviewLeave());
        }
    } else {
        // 普通用户：员工管理 / 考勤统计 / 请假审批 / 注册管理员账户 均不可见且不可选
        const int hiddenTabs[4] = { employeeTab, statTab, reviewTab, adminTab };
        for (int idx : hiddenTabs) {
            if (idx >= 0) {
                ui->tabWidget->setTabVisible(idx, false);
                ui->tabWidget->setTabEnabled(idx, false);
            }
        }

        // 本人视图：页签与标题改为“我的考勤记录”，列只保留 日期 | 打卡时间 | 状态（文档 9.3/5.1.2）
        if (recordTab >= 0)
            ui->tabWidget->setTabText(recordTab, QStringLiteral("我的考勤记录"));
        ui->recordTitleLabel->setText(QStringLiteral("我的考勤记录"));
        ui->exportBtn->setText(QStringLiteral("导出我的考勤"));
        ui->recordTable->setColumnCount(3);
        ui->recordTable->setHorizontalHeaderLabels(
            { QStringLiteral("日期"), QStringLiteral("打卡时间"), QStringLiteral("状态") });

        if (applyTab >= 0)
            ui->tabWidget->setTabVisible(applyTab, m_session.canApplyLeave());
    }

    // 修改密码页说明：显示当前账号与角色
    ui->pwdSubtitleLabel->setText(
        m_session.isAdmin()
            ? QStringLiteral("当前登录：%1").arg(m_session.displayText())
            : QStringLiteral("当前登录：%1(%2)").arg(m_session.name, m_session.empNo));
}

// 数据库连接成功后的统一初始化（启动自动连接、或手动连接成功后都复用）
void MainWindow::afterConnected()
{
    refreshEmployees();
    loadModel();
    refreshTodayLabel();
    onQueryAttendance();
    onStatQuery();
    // 请假相关：管理员刷新审批列表，普通用户刷新我的请假；超级管理员再刷新账户列表
    if (m_session.canReviewLeave())
        onQueryLeaves();
    else
        refreshMyLeaves();
    if (m_session.canManageAdmins())
        refreshAdmins();
}

// 底部「数据库连接」按钮：弹出连接对话框，成功后刷新全部数据界面
void MainWindow::onDbLogin()
{
    DbLoginDialog dlg(this);
    dlg.exec();

    if (DatabaseManager::instance().isConnected()) {
        afterConnected();
    } else {
        ui->dbStatusLabel->setText(
            QStringLiteral("数据库未连接（点击右下角「数据库连接」进行连接）"));
    }
}

// ============================ 顶部时钟 ============================

void MainWindow::refreshClock()
{
    ui->clockLabel->setText(
        QDateTime::currentDateTime().toString(QStringLiteral("yyyy年MM月dd日 HH:mm:ss dddd")));
}

// ============================ 人脸模型与员工列表 ============================

// 从数据库加载全部样本并重新训练 LBPH（员工变化后必须调用，否则识别结果不更新）
void MainWindow::loadModel()
{
    QMap<int, QVector<QByteArray> > raw;
    QString err;
    if (!DatabaseManager::instance().loadAllSamples(raw, err)) {
        ui->dbStatusLabel->setText(QStringLiteral("加载人脸样本失败：") + err);
        return;
    }

    QMap<int, QVector<cv::Mat> > samples;
    int total = 0;
    for (auto it = raw.constBegin(); it != raw.constEnd(); ++it) {
        for (const QByteArray &ba : it.value()) {
            cv::Mat data(1, ba.size(), CV_8UC1, const_cast<char *>(ba.constData()));
            cv::Mat img = cv::imdecode(data, cv::IMREAD_GRAYSCALE);
            if (!img.empty()) {
                samples[it.key()].push_back(img);
                ++total;
            }
        }
    }
    m_recognizer.retrain(samples);
    m_punchedToday.clear();   // 模型重训后清空“本次会话已提示”缓存

    ui->dbStatusLabel->setText(
        QStringLiteral("MySQL 已连接 | 人脸模型：%1 名员工 / %2 张样本")
            .arg(samples.size()).arg(total));
}

// 刷新员工列表：年龄、司龄为动态计算列（文档 3.3），操作列提供「重置密码」
void MainWindow::refreshEmployees()
{
    if (!DatabaseManager::instance().isConnected())
        return;

    QString err;
    const QVector<Employee> list = DatabaseManager::instance().listEmployees(err);
    if (!err.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("错误"), err);
        return;
    }

    m_empById.clear();
    ui->empTable->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const Employee &e = list.at(i);
        m_empById[e.id] = e;   // label(employee.id) -> 员工，识别成功后反查

        ui->empTable->setItem(i, 0, new QTableWidgetItem(e.empNo));
        ui->empTable->setItem(i, 1, new QTableWidgetItem(e.name));
        ui->empTable->setItem(i, 2, new QTableWidgetItem(e.genderText()));
        ui->empTable->setItem(i, 3, new QTableWidgetItem(e.ageText()));       // 动态年龄
        ui->empTable->setItem(i, 4, new QTableWidgetItem(e.serviceText()));   // 动态司龄
        ui->empTable->setItem(i, 5, new QTableWidgetItem(e.department));
        ui->empTable->setItem(i, 6, new QTableWidgetItem(QString::number(e.sampleCount)));

        // 操作列：重置密码（仅员工管理页可见，该页对普通用户隐藏）
        auto *resetBtn = new QPushButton(QStringLiteral("重置密码"), ui->empTable);
        resetBtn->setObjectName(QStringLiteral("rowButton"));
        resetBtn->setCursor(Qt::PointingHandCursor);
        connect(resetBtn, &QPushButton::clicked, this, [this, i]() { resetEmployeePassword(i); });
        ui->empTable->setCellWidget(i, 7, resetBtn);
    }

    ui->empListTitle->setText(QStringLiteral("员工列表（%1 人）").arg(list.size()));

    // 列对齐：工号/性别/年龄/司龄/样本数居中显示，姓名与部门左对齐
    applyTableAlignment(ui->empTable,
                        { kAlignCenter, kAlignLeft, kAlignCenter, kAlignCenter,
                          kAlignCenter, kAlignLeft, kAlignCenter, kAlignCenter });
}

// 刷新“今日已打卡 N 人”
void MainWindow::refreshTodayLabel()
{
    if (!DatabaseManager::instance().isConnected())
        return;
    QString err;
    const int n = DatabaseManager::instance().attendanceCountToday(err);
    ui->todayLabel->setText(QStringLiteral("今日已打卡 %1 人").arg(n));
}

// ============================ 考勤打卡（F02）============================

void MainWindow::onStartCamera()
{
    setPunchStatus(QStringLiteral("摄像头启动中，请稍候…"), kColorInfo);
    m_worker->startCamera(0);
    ui->startBtn->setEnabled(false);
    ui->stopBtn->setEnabled(true);
}

void MainWindow::onStopCamera()
{
    m_worker->stopCamera();
    ui->startBtn->setEnabled(true);
    ui->stopBtn->setEnabled(false);
    ui->videoLabel->clear();
    ui->videoLabel->setText(QStringLiteral("点击下方「开启考勤」按钮开始使用摄像头"));
    setPunchStatus(QStringLiteral("摄像头已关闭"), kColorMuted);

    if (m_capturing) {   // 采集中途关闭摄像头 → 取消本次采集
        m_capturing = false;
        m_captureSamples.clear();
        QString hint;
        ui->captureBtn->setEnabled(validateEmpNoInput(ui->empNoEdit->text(), hint));
    }
}

// 摄像头异常（无摄像头 / 被占用）：给出友好提示，不崩溃（边界约束）
void MainWindow::onCameraError(const QString &message)
{
    ui->startBtn->setEnabled(true);
    ui->stopBtn->setEnabled(false);
    ui->videoLabel->clear();
    ui->videoLabel->setText(QStringLiteral("摄像头不可用：点击「开启考勤」可重试，或检查设备占用情况"));
    setPunchStatus(message, kColorError);
}

// 打卡状态提示（文字 + 颜色，需求文档 4.3）
void MainWindow::setPunchStatus(const QString &text, const QString &color)
{
    ui->statusLabel->setText(text);
    ui->statusLabel->setStyleSheet(
        QStringLiteral("color:%1;font-size:11.5pt;font-weight:600;").arg(color));
}

// 每帧回调：画面上屏 + 采集进度处理 + 人脸识别与打卡
void MainWindow::onFrame(const QImage &annotated, const QImage &faceGray, bool hasFace)
{
    if (!annotated.isNull()) {
        ui->videoLabel->setPixmap(QPixmap::fromImage(annotated).scaled(
            ui->videoLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }

    // ---- 采集模式：连续取若干帧作为人脸样本 ----
    if (m_capturing) {
        if (!hasFace) {
            setPunchStatus(QStringLiteral("未检测到人脸，请正视摄像头（已采集 %1/%2）")
                               .arg(m_captureCount).arg(m_captureTarget), kColorInfo);
            return;
        }
        if (++m_captureSkip % kSampleSkipFrames != 0)
            return;
        m_captureSamples.push_back(qImageToGrayMat(faceGray));
        ++m_captureCount;
        setPunchStatus(QStringLiteral("采集中 %1/%2，请稍微变换表情与角度")
                           .arg(m_captureCount).arg(m_captureTarget), kColorInfo);
        if (m_captureCount >= m_captureTarget)
            finishRegister();
        return;
    }

    // ---- 识别模式 ----
    if (!hasFace) {
        m_lastLabel = -1;
        m_stableCount = 0;
        setPunchStatus(QStringLiteral("未检测到人脸，请正对摄像头"), kColorMuted);
        return;
    }

    if (!m_recognizer.isTrained()) {
        setPunchStatus(QStringLiteral("人脸库为空，请先在「员工管理」页录入员工并采集人脸样本"), kColorLate);
        return;
    }

    int label = -1;
    double conf = 0.0;
    const bool ok = m_recognizer.predict(qImageToGrayMat(faceGray), label, conf);
    if (!ok) {
        m_lastLabel = -1;
        m_stableCount = 0;
        setPunchStatus(QStringLiteral("未识别到已注册人员，请联系管理员注册"), kColorError);
        return;
    }

    // 连续两帧识别为同一人才确认，避免误识（需求文档 4.1）
    if (label == m_lastLabel) {
        ++m_stableCount;
    } else {
        m_lastLabel = label;
        m_stableCount = 1;
    }
    if (m_stableCount < 2)
        return;

    if (!m_empById.contains(label)) {
        setPunchStatus(QStringLiteral("未识别到已注册人员，请联系管理员注册"), kColorError);
        return;
    }
    handlePunch(m_empById.value(label));
}

// 打卡处理：查重 → 判定迟到 → 落库 → 提示（需求文档 4.1/4.2/4.3）
void MainWindow::handlePunch(const Employee &emp)
{
    // 本次会话已处理过（含已打卡）：只刷新提示，避免每帧重复查库
    if (m_punchedToday.contains(emp.id)) {
        setPunchStatus(QStringLiteral("%1 · 今日已打卡，请勿重复签到").arg(emp.name),
                       kColorDuplicate);
        return;
    }

    bool alreadyPunched = false;
    bool isLate = false;
    QString err;
    if (!DatabaseManager::instance().punch(emp.empNo, alreadyPunched, isLate, err)) {
        setPunchStatus(QStringLiteral("打卡失败：") + err, kColorError);
        return;
    }
    m_punchedToday.insert(emp.id);
    refreshTodayLabel();

    if (alreadyPunched) {
        // T15：同人同天重复打卡
        setPunchStatus(QStringLiteral("%1 · 今日已打卡，请勿重复签到").arg(emp.name),
                       kColorDuplicate);
        return;
    }

    // T13/T14：迟到橙红、正常绿色
    if (isLate)
        setPunchStatus(QStringLiteral("%1 · 打卡成功（迟到）").arg(emp.name), kColorLate);
    else
        setPunchStatus(QStringLiteral("%1 · 打卡成功！").arg(emp.name), kColorNormal);

    // 打卡成功后同步刷新记录页与统计页（仅当界面查看的是当天数据，
    // 若用户正在回看历史日期则保留其视图不动）
    if (!m_recordDay.isValid() || m_recordDay == QDate::currentDate())
        onQueryAttendance();
    if (ui->statDateEdit->date() == QDate::currentDate())
        onStatQuery();
}

// ============================ 员工管理（F03）============================

// 显示/隐藏工号实时校验提示（T07/T08）
void MainWindow::setEmpNoHint(const QString &text)
{
    ui->empNoHintLabel->setText(text);
    ui->empNoHintLabel->setStyleSheet(QStringLiteral("color:#DC2626;font-size:9pt;"));
    ui->empNoHintLabel->setVisible(!text.isEmpty());
}

// 表单提示（成功绿、失败红）
void MainWindow::setFormMessage(const QString &text, bool error)
{
    ui->formMsgLabel->setText(text);
    ui->formMsgLabel->setStyleSheet(
        error ? QStringLiteral("color:#DC2626;font-size:9pt;")
              : QStringLiteral("color:#15803D;font-size:9pt;"));
    ui->formMsgLabel->setVisible(!text.isEmpty());
}

// 工号格式校验（文档 3.2.3 友好提示文案）
bool MainWindow::validateEmpNoInput(const QString &text, QString &hint) const
{
    const QString t = text.trimmed();
    if (t.isEmpty()) {
        hint = QStringLiteral("请输入工号");
        return false;
    }
    static const QRegularExpression digitsOnly(QStringLiteral("^[0-9]+$"));
    if (!digitsOnly.match(t).hasMatch()) {
        hint = QStringLiteral("工号只能包含数字，您输入了非数字字符");
        return false;
    }
    // 工号长度 1~4 位：真实员工约定用 4 位工号，
    // 演示员工（"生成演示数据"生成）用 1~2 位工号以便与真实数据区分
    if (t.length() > 4) {
        hint = QStringLiteral("工号最多 4 位数字，当前为 %1 位").arg(t.length());
        return false;
    }
    return true;
}

// 工号输入变化：实时校验 + 联动采集/导入按钮可用性（文档 3.2.2）
void MainWindow::onEmpNoChanged(const QString &text)
{
    QString hint;
    const bool valid = validateEmpNoInput(text, hint);
    setEmpNoHint(valid ? QString() : (text.trimmed().isEmpty() ? QString() : hint));

    ui->captureBtn->setEnabled(valid && !m_capturing);
    ui->importBtn->setEnabled(valid);

    // 非法时输入框描红（QSS 中 QLineEdit[invalid="true"]）
    ui->empNoEdit->setProperty("invalid", !valid && !text.trimmed().isEmpty());
    ui->empNoEdit->style()->unpolish(ui->empNoEdit);
    ui->empNoEdit->style()->polish(ui->empNoEdit);
}

// 采集/导入前准备员工记录：校验表单 + 已存在则复用（文档 3.2.3）
int MainWindow::prepareEmployee(QString &error)
{
    error.clear();

    const QString empNo = ui->empNoEdit->text().trimmed();
    const QString name = ui->nameEdit->text().trimmed();

    QString hint;
    if (!validateEmpNoInput(empNo, hint)) {
        error = hint;
        return -1;
    }
    if (name.isEmpty()) {
        error = QStringLiteral("请输入员工姓名");
        return -1;
    }
    if (name.length() > 32) {
        error = QStringLiteral("姓名长度不能超过 32 个字符");
        return -1;
    }

    // 出生日期：必须早于今天，年龄需在 16~80 岁之间（文档 3.1.1）
    const QDate birth = ui->birthDateEdit->date();
    const QDate hire = ui->hireDateEdit->date();
    const QDate today = QDate::currentDate();

    if (birth >= today) {
        error = QStringLiteral("出生日期必须早于今天");
        return -1;
    }
    const int age = calcAge(birth);
    if (age < 16 || age > 80) {
        error = QStringLiteral("年龄需在 16~80 岁之间（按出生日期计算为 %1 岁）").arg(age);
        return -1;
    }
    // 入职日期：不能晚于今天，也不能早于出生日期 + 16 年（文档 3.1.1）
    if (hire > today) {
        error = QStringLiteral("入职日期不能晚于今天");
        return -1;
    }
    if (hire < birth.addYears(16)) {
        error = QStringLiteral("入职日期不能早于出生日期后 16 年");
        return -1;
    }

    // 工号已存在 → 按文档提示并直接复用该员工（追加人脸样本）
    Employee exist;
    QString err;
    if (DatabaseManager::instance().findEmployee(empNo, exist, err)) {
        setFormMessage(QStringLiteral("该工号已注册（姓名：%1），将直接为其追加人脸样本")
                           .arg(exist.name), false);
        return exist.id;
    }
    if (!err.isEmpty()) {
        error = err;
        return -1;
    }

    // 新员工入库（含初始密码的加盐哈希）
    Employee e;
    e.empNo = empNo;
    e.name = name;
    e.gender = (ui->genderCombo->currentIndex() == 0) ? 1 : 0;   // 0=女，1=男
    e.birthDate = birth;
    e.hireDate = hire;
    e.department = ui->deptEdit->text().trimmed();

    QString initPwd = ui->initPwdEdit->text().trimmed();
    if (initPwd.isEmpty())
        initPwd = DatabaseManager::instance().defaultEmployeePassword();
    if (initPwd.length() < 6) {
        error = QStringLiteral("初始密码长度至少 6 位");
        return -1;
    }

    if (!DatabaseManager::instance().addEmployee(e, initPwd, err)) {
        error = err.isEmpty() ? QStringLiteral("员工录入失败") : err;
        return -1;
    }

    setFormMessage(QStringLiteral("员工 %1(%2) 已创建，初始密码：%3")
                       .arg(e.name, e.empNo, initPwd), false);
    refreshEmployees();
    // 在册人数变化会影响“应到”口径：统计页若正在看当天数据则同步刷新
    if (ui->statDateEdit->date() == QDate::currentDate())
        onStatQuery();
    return e.id;
}

// 摄像头采集人脸样本（10 张）
void MainWindow::onCaptureFaces()
{
    QString err;
    const int id = prepareEmployee(err);
    if (id < 0) {
        QMessageBox::warning(this, QStringLiteral("提示"), err);
        return;
    }
    if (!m_worker->isCapturing()) {
        QMessageBox::warning(this, QStringLiteral("提示"),
                             QStringLiteral("请先在「考勤打卡」页点击「开启考勤」打开摄像头，"
                                            "再回来采集人脸样本"));
        return;
    }

    m_captureEmpNo = ui->empNoEdit->text().trimmed();
    m_captureSamples.clear();
    m_captureCount = 0;
    m_captureSkip = 0;
    m_capturing = true;
    ui->captureBtn->setEnabled(false);
    ui->tabWidget->setCurrentWidget(ui->tabAttendance);   // 切到打卡页便于观察采集画面
    setPunchStatus(QStringLiteral("采集中 0/%1，请正视摄像头并缓慢变换角度")
                       .arg(m_captureTarget), kColorInfo);
}

// 从照片导入人脸样本
void MainWindow::onImportPhotos()
{
    QString err;
    const int id = prepareEmployee(err);
    if (id < 0) {
        QMessageBox::warning(this, QStringLiteral("提示"), err);
        return;
    }
    if (!m_cascadeOk) {
        QMessageBox::warning(this, QStringLiteral("错误"),
                             QStringLiteral("人脸检测器不可用（缺少级联模型文件 "
                                            "data/haarcascade_frontalface_alt2.xml）"));
        return;
    }

    const QStringList files = QFileDialog::getOpenFileNames(
        this, QStringLiteral("选择人脸照片"), QString(),
        QStringLiteral("图片 (*.jpg *.jpeg *.png *.bmp)"));
    if (files.isEmpty())
        return;

    m_captureEmpNo = ui->empNoEdit->text().trimmed();
    m_captureSamples.clear();
    int failed = 0;
    for (const QString &path : files) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            ++failed;
            continue;
        }
        const QByteArray bytes = f.readAll();
        cv::Mat data(1, bytes.size(), CV_8UC1, const_cast<char *>(bytes.constData()));
        cv::Mat gray = cv::imdecode(data, cv::IMREAD_GRAYSCALE);
        cv::Mat face;
        if (gray.empty() || !detectSingleFace(gray, face)) {
            ++failed;
            continue;
        }
        m_captureSamples.push_back(face);
    }

    if (m_captureSamples.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("失败"),
                             QStringLiteral("没有照片中检测到唯一人脸，请换正面清晰的照片"));
        return;
    }

    m_captureCount = m_captureSamples.size();
    finishRegister();
    if (failed > 0) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("有 %1 张照片未检测到唯一人脸，已跳过").arg(failed));
    }
}

// 单张照片只允许检测到一张人脸
bool MainWindow::detectSingleFace(const cv::Mat &gray, cv::Mat &faceOut)
{
    std::vector<cv::Rect> faces;
    m_cascade.detectMultiScale(gray, faces, 1.15, 5, 0, cv::Size(48, 48));
    if (faces.size() != 1)
        return false;
    faceOut = gray(faces[0]).clone();
    return true;
}

// 采集/导入结束：样本入库 + 模型重训 + 界面刷新（文档 3.4 第 3 条）
void MainWindow::finishRegister()
{
    m_capturing = false;

    QString hint;
    ui->captureBtn->setEnabled(validateEmpNoInput(ui->empNoEdit->text(), hint));

    QString err;
    std::vector<uchar> png;
    int saved = 0;
    for (const cv::Mat &m : m_captureSamples) {
        png.clear();
        if (!cv::imencode(".png", m, png))
            continue;
        // PNG 为二进制，必须用 QByteArray 原样传递（坑位清单第 3 条）
        const QByteArray bytes(reinterpret_cast<const char *>(png.data()),
                               static_cast<int>(png.size()));
        if (DatabaseManager::instance().addFaceSample(m_captureEmpNo, bytes, err))
            ++saved;
    }
    m_captureSamples.clear();

    loadModel();          // 重新训练（删除/新增样本后必须重训）
    refreshEmployees();

    if (saved > 0) {
        QMessageBox::information(
            this, QStringLiteral("完成"),
            QStringLiteral("员工 %1 人脸注册成功，共保存 %2 张样本，识别模型已重新训练")
                .arg(m_captureEmpNo).arg(saved));
        setPunchStatus(QStringLiteral("人脸样本已保存（%1 张），识别模型已更新").arg(saved),
                       kColorNormal);
        setFormMessage(QStringLiteral("已为 %1 保存 %2 张人脸样本").arg(m_captureEmpNo).arg(saved),
                       false);
    } else {
        QMessageBox::warning(this, QStringLiteral("失败"),
                             QStringLiteral("样本保存失败：") + err);
    }
}

// 删除员工：确认框 → 级联删除 → 收尾刷新（文档 3.5 / 验收用例 T10、T11）
void MainWindow::onDeleteEmployee()
{
    const int row = ui->empTable->currentRow();
    if (row < 0) {
        QMessageBox::warning(this, QStringLiteral("提示"),
                             QStringLiteral("请先在列表中选中员工"));
        return;
    }
    const QString empNo = ui->empTable->item(row, 0)->text();
    const QString name = ui->empTable->item(row, 1)->text();

    QString err;
    const int sampleCnt = DatabaseManager::instance().sampleCountOf(empNo, err);
    const int attendCnt = DatabaseManager::instance().attendanceCountOf(empNo, err);

    // T11 指定文案：含样本数与考勤记录数
    const QString text =
        QStringLiteral("%1(%2) 将被删除，同时删除 %3 张人脸样本、%4 条考勤记录，此操作不可恢复")
            .arg(name, empNo).arg(sampleCnt).arg(attendCnt);
    if (QMessageBox::question(this, QStringLiteral("确认删除"), text,
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        != QMessageBox::Yes)
        return;

    if (!DatabaseManager::instance().deleteEmployee(empNo, err)) {
        QMessageBox::warning(this, QStringLiteral("错误"), err);
        return;
    }

    // 收尾刷新：重训模型 + 员工列表 + 今日人数 + 记录页 + 统计页 + 请假列表（文档 3.5.1）
    loadModel();
    refreshEmployees();
    refreshTodayLabel();
    onQueryAttendance();
    onStatQuery();
    if (m_session.canReviewLeave())
        onQueryLeaves();     // 该员工的请假申请已随删除一并清理
    // 被删除的正是表单里正在编辑的人 → 顺带清空表单，避免误改
    if (m_editingEmployee && ui->empNoEdit->text().trimmed() == empNo)
        clearEmployeeForm();
    setFormMessage(QStringLiteral("已删除员工 %1(%2)，人脸样本、考勤记录与请假申请已一并删除")
                       .arg(name, empNo), false);
}

void MainWindow::onRefreshEmployees()
{
    refreshEmployees();
    setFormMessage(QStringLiteral("员工列表已刷新"), false);
}

// 员工列表「重置密码」：重置后 must_change_pwd=1（验收用例 T12）
void MainWindow::resetEmployeePassword(int row)
{
    if (row < 0 || row >= ui->empTable->rowCount())
        return;
    const QString empNo = ui->empTable->item(row, 0)->text();
    const QString name = ui->empTable->item(row, 1)->text();

    bool ok = false;
    const QString pwd = QInputDialog::getText(
        this, QStringLiteral("重置密码"),
        QStringLiteral("为 %1(%2) 设置新的初始密码（重置后该员工首次登录需修改密码）：")
            .arg(name, empNo),
        QLineEdit::Normal, DatabaseManager::instance().defaultEmployeePassword(), &ok);
    if (!ok)
        return;
    if (pwd.trimmed().length() < 6) {
        QMessageBox::warning(this, QStringLiteral("提示"),
                             QStringLiteral("密码长度至少 6 位"));
        return;
    }

    QString err;
    if (!DatabaseManager::instance().resetEmployeePassword(empNo, pwd.trimmed(), err)) {
        QMessageBox::warning(this, QStringLiteral("错误"), err);
        return;
    }
    QMessageBox::information(this, QStringLiteral("完成"),
                             QStringLiteral("%1(%2) 的密码已重置，该员工下次登录需修改密码")
                                 .arg(name, empNo));
    refreshEmployees();
}

// 演示：清空业务数据
void MainWindow::onClearAllData()
{
    if (QMessageBox::question(
            this, QStringLiteral("确认清空"),
            QStringLiteral("将清空所有员工、人脸样本和考勤记录，且不可恢复！确定继续吗？"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    QString err;
    if (!DatabaseManager::instance().clearAllData(err)) {
        QMessageBox::warning(this, QStringLiteral("错误"),
                             QStringLiteral("清空失败：") + err);
        return;
    }
    m_punchedToday.clear();
    refreshEmployees();
    loadModel();
    refreshTodayLabel();
    onQueryAttendance();
    onStatQuery();
    setFormMessage(QStringLiteral("已清空全部业务数据"), false);
}

// 演示：生成 20 名虚拟员工（工号 1~20）+ 今天的混合考勤与请假样例（含请假审批链路）
void MainWindow::onInitDemo()
{
    const QString demoPwd = DatabaseManager::instance().defaultEmployeePassword();
    if (QMessageBox::question(
            this, QStringLiteral("确认生成演示数据"),
            QStringLiteral("将生成 20 名虚拟员工（工号 1~20，初始密码 %1），"
                           "并为“今天”写入正常/迟到/请假/缺勤混合的考勤记录，"
                           "其中 2 人带一条已批准的请假申请。\n"
                           "演示员工工号为 1~2 位数字，可用「清空演示数据」单独清理。\n"
                           "（会覆盖同工号员工的旧数据）确定继续吗？").arg(demoPwd),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    int normal = 0, late = 0, absent = 0, onLeave = 0;
    QString err;
    if (!DatabaseManager::instance().initDemoData(&normal, &late, &absent, &onLeave, err)) {
        QMessageBox::warning(this, QStringLiteral("错误"),
                             QStringLiteral("演示数据生成失败：") + err);
        return;
    }
    m_punchedToday.clear();
    refreshEmployees();
    loadModel();
    refreshTodayLabel();
    onQueryAttendance();
    onStatQuery();
    if (m_session.canReviewLeave())
        onQueryLeaves();
    else
        refreshMyLeaves();

    QMessageBox::information(
        this, QStringLiteral("完成"),
        QStringLiteral("已生成 20 名虚拟员工（工号 1~20，初始密码 %1）。\n"
                       "今日考勤：正常 %2 人 / 迟到 %3 人 / 请假 %4 人 / 缺勤 %5 人。\n"
                       "可到「考勤记录」「考勤统计」「请假审批」查看结果，"
                       "或点「清空演示数据」只清理这批虚拟员工。")
            .arg(demoPwd).arg(normal).arg(late).arg(onLeave).arg(absent));
}

// 演示：只清空演示员工（工号 1~2 位数字，由「生成演示数据」创建）
void MainWindow::onClearDemoData()
{
    QString err;
    const QVector<Employee> all = DatabaseManager::instance().listEmployees(err);
    int demoCount = 0;
    for (const Employee &e : all) {
        if (DatabaseManager::isDemoEmployeeNo(e.empNo))
            ++demoCount;
    }
    if (demoCount == 0) {
        QMessageBox::information(
            this, QStringLiteral("提示"),
            QStringLiteral("当前没有演示员工（演示员工工号为 1~2 位数字，如 1、20），无需清理"));
        return;
    }
    if (QMessageBox::question(
            this, QStringLiteral("确认清空演示数据"),
            QStringLiteral("将删除 %1 名演示员工（工号 1~2 位数字），"
                           "连同他们的人脸样本、考勤与请假记录一起清除。\n"
                           "真实员工（4 位工号）及其数据不受影响。确定继续吗？").arg(demoCount),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    int removed = 0;
    if (!DatabaseManager::instance().clearDemoData(removed, err)) {
        QMessageBox::warning(this, QStringLiteral("错误"),
                             QStringLiteral("清空演示数据失败：") + err);
        return;
    }
    m_punchedToday.clear();
    refreshEmployees();
    loadModel();
    refreshTodayLabel();
    onQueryAttendance();
    onStatQuery();
    if (m_session.canReviewLeave())
        onQueryLeaves();
    else
        refreshMyLeaves();
    setFormMessage(QStringLiteral("已清空 %1 名演示员工，真实员工数据未受影响").arg(removed),
                   false);
}

// 解析用户输入的上班时间：兼容 HH:mm:ss / HH:mm / H:mm 三种写法（非法时返回无效 QTime）
static QTime parseWorkStartInput(const QString &text)
{
    const QString t = text.trimmed();
    const char *formats[] = { "HH:mm:ss", "HH:mm", "H:mm" };
    for (const char *f : formats) {
        const QTime time = QTime::fromString(t, QString::fromLatin1(f));
        if (time.isValid())
            return time;
    }
    return QTime();
}

// 维护：修改「员工初始密码」默认值（影响新增员工表单、重置密码默认值与演示员工）
void MainWindow::onSetDefaultPassword()
{
    bool ok = false;
    const QString input = QInputDialog::getText(
        this, QStringLiteral("修改默认密码"),
        QStringLiteral("员工初始密码默认值（至少 6 位）：\n"
                       "作用范围：新增员工表单的默认值、重置员工密码的默认值、"
                       "以及生成演示员工时的密码。"),
        QLineEdit::Normal, DatabaseManager::instance().defaultEmployeePassword(), &ok);
    if (!ok)
        return;

    QString err;
    if (!DatabaseManager::instance().setDefaultEmployeePassword(input, err)) {
        QMessageBox::warning(this, QStringLiteral("修改失败"), err);
        return;
    }
    refreshRuntimeConfig();
    setFormMessage(QStringLiteral("初始密码默认值已更新为 %1")
                       .arg(DatabaseManager::instance().defaultEmployeePassword()), false);
}

// 维护：修改标准上班时间（影响迟到判定、打卡页提示与演示数据的打卡时间基准）
void MainWindow::onSetWorkStartTime()
{
    const QString current = DatabaseManager::instance().workStartTime()
                                .toString(QStringLiteral("HH:mm:ss"));
    bool ok = false;
    const QString input = QInputDialog::getText(
        this, QStringLiteral("修改上班时间"),
        QStringLiteral("标准上班时间（格式 HH:mm 或 HH:mm:ss）：\n"
                       "晚于该时间的打卡记为迟到；已经落库的历史记录不会重新计算。"),
        QLineEdit::Normal, current, &ok);
    if (!ok)
        return;

    const QTime time = parseWorkStartInput(input);
    if (!time.isValid()) {
        QMessageBox::warning(
            this, QStringLiteral("格式错误"),
            QStringLiteral("时间格式不正确，请按 HH:mm 或 HH:mm:ss 输入，例如 08:30 或 08:30:00"));
        return;
    }
    QString err;
    if (!DatabaseManager::instance().setWorkStartTime(time, err)) {
        QMessageBox::warning(this, QStringLiteral("修改失败"), err);
        return;
    }
    refreshRuntimeConfig();
    setFormMessage(QStringLiteral("标准上班时间已改为 %1，之后的打卡按新时间判定迟到")
                       .arg(time.toString(QStringLiteral("HH:mm:ss"))), false);
}

// 运行参数变化后刷新界面：打卡页提示、迟到指标卡描述、录入表单的初始密码默认值
void MainWindow::refreshRuntimeConfig()
{
    const QString workStart = DatabaseManager::instance().workStartTime()
                                  .toString(QStringLiteral("HH:mm:ss"));
    ui->workTimeLabel->setText(
        QStringLiteral("标准上班时间 %1，之后打卡记为迟到").arg(workStart));
    ui->statLateCard->configure(QStringLiteral("迟到人数"), Theme::kWarning,
                                QStringLiteral("晚于 %1 打卡").arg(workStart));
    // 仅在"新增员工"状态下同步默认密码，避免覆盖正在编辑的表单内容
    if (!m_editingEmployee)
        ui->initPwdEdit->setText(DatabaseManager::instance().defaultEmployeePassword());
}

// ============================ 考勤记录查询（F04）============================

// 导出用的查询条件描述（需求文档 6.3.2 第 3 行）
QString MainWindow::currentRangeText() const
{
    const QString scope = m_session.isAdmin() ? QStringLiteral("全部员工")
                                              : QStringLiteral("本人记录");
    if (m_recordDay.isValid())
        return QStringLiteral("查询范围：%1 %2")
            .arg(m_recordDay.toString(QStringLiteral("yyyy-MM-dd")), scope);
    return QStringLiteral("查询范围：全部记录 %1").arg(scope);
}

// 查询考勤记录：管理员查全员，普通用户自动附加本人工号条件（文档 5.2/5.3）
void MainWindow::onQueryAttendance()
{
    // setupUi 期间与未连接数据库时都会走到这里，必须先守卫（坑位清单第 7 条）
    if (!DatabaseManager::instance().isConnected())
        return;

    const bool byDay = ui->dayRadio->isChecked();
    const QDate day = byDay ? ui->dateEdit->date() : QDate();

    // 日期合法性：不能查询未来日期（文档 5.3 规则 2 / 验收用例 T20）
    if (byDay && day > QDate::currentDate()) {
        m_records.clear();
        m_recordDay = QDate();
        refreshRecordViews();
        ui->summaryLabel->setText(QStringLiteral("共 0 条，迟到 0 条"));
        ui->recordEmptyLabel->setText(QStringLiteral("不能查询未来日期"));
        ui->recordEmptyLabel->setStyleSheet(QStringLiteral("color:#DC2626;font-size:9pt;"));
        ui->recordEmptyLabel->setVisible(true);
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("不能查询未来日期"));
        return;
    }

    QString err;
    m_records = DatabaseManager::instance().queryAttendance(
        day, !m_session.isAdmin(), m_session.empNo, err);
    if (!err.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("错误"), err);
        return;
    }
    m_recordDay = day;
    refreshRecordViews();
}

// 渲染记录表：状态列着色（正常绿、迟到红），底部汇总行（文档 5.1、5.3）
void MainWindow::refreshRecordViews()
{
    const bool isAdmin = m_session.isAdmin();
    int lateCount = 0;
    int leaveCount = 0;

    ui->recordTable->setRowCount(m_records.size());
    for (int i = 0; i < m_records.size(); ++i) {
        const AttendanceRecord &r = m_records.at(i);
        if (r.isLeave)
            ++leaveCount;
        else if (r.isLate)
            ++lateCount;

        // 日期优先取记录自带的 day（请假行按天展开，没有 check_time）
        const QDate day = r.day.isValid() ? r.day
                                          : (r.checkTime.isValid() ? r.checkTime.date() : QDate());
        const QString dateText = day.isValid() ? day.toString(QStringLiteral("yyyy-MM-dd"))
                                               : QString();
        // 请假行没有打卡时刻，用“—”占位；打卡行显示完整时间
        const QString timeText = r.isLeave
                                     ? QStringLiteral("—")
                                     : (r.checkTime.isValid()
                                            ? r.checkTime.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                                            : QString());

        int col = 0;
        if (isAdmin) {
            ui->recordTable->setItem(i, col++, new QTableWidgetItem(r.empNo));
            ui->recordTable->setItem(i, col++, new QTableWidgetItem(r.name));
            ui->recordTable->setItem(i, col++, new QTableWidgetItem(r.department));
        }
        ui->recordTable->setItem(i, col++, new QTableWidgetItem(dateText));
        ui->recordTable->setItem(i, col++, new QTableWidgetItem(timeText));

        // 状态列着色：正常绿 / 迟到红 / 请假粉（颜色语义与统计页一致）
        auto *statusItem = new QTableWidgetItem(r.statusText());
        statusItem->setForeground(QBrush(QColor(r.statusColorName())));
        QFont f = statusItem->font();
        f.setBold(true);
        statusItem->setFont(f);
        ui->recordTable->setItem(i, col, statusItem);
    }

    // 汇总行：共 X 条，迟到 Y 条（T22）；出现请假时再补一句，不改变原有用例文案
    QString summary = QStringLiteral("共 %1 条，迟到 %2 条").arg(m_records.size()).arg(lateCount);
    if (leaveCount > 0)
        summary += QStringLiteral("，请假 %1 条").arg(leaveCount);
    ui->summaryLabel->setText(summary);

    // 空结果提示（T21）
    ui->recordEmptyLabel->setText(m_recordDay.isValid()
                                      ? QStringLiteral("当天暂无考勤记录")
                                      : QStringLiteral("暂无考勤记录"));
    ui->recordEmptyLabel->setStyleSheet(QStringLiteral("color:#64748B;font-size:9pt;"));
    ui->recordEmptyLabel->setVisible(m_records.isEmpty());

    // 列对齐：工号/日期/打卡时间/状态居中，姓名与部门左对齐（普通用户视图三列全部居中）
    if (isAdmin) {
        applyTableAlignment(ui->recordTable,
                            { kAlignCenter, kAlignLeft, kAlignLeft,
                              kAlignCenter, kAlignCenter, kAlignCenter });
    } else {
        applyTableAlignment(ui->recordTable,
                            { kAlignCenter, kAlignCenter, kAlignCenter });
    }
}

// 导出 Excel（F05）：使用当前查询结果，不重新查库（文档 6.5 第 2 条）
void MainWindow::onExportExcel()
{
    if (m_records.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("当前没有可导出的考勤记录，请先查询"));
        return;
    }

    // 默认文件名（文档 6.4）：管理员 考勤记录_2026-09-09.xlsx；普通用户 我的考勤_张三_2026-09-09.xlsx
    const QString dayText = (m_recordDay.isValid() ? m_recordDay : QDate::currentDate())
                                .toString(QStringLiteral("yyyy-MM-dd"));
    const QString defaultName =
        m_session.isAdmin() ? QStringLiteral("考勤记录_%1.xlsx").arg(dayText)
                            : QStringLiteral("我的考勤_%1_%2.xlsx").arg(m_session.name, dayText);

    QString dir = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    if (dir.isEmpty())
        dir = QDir::homePath();

    const QString filePath = askSaveExcelPath(this, QStringLiteral("导出考勤记录"),
                                              dir, defaultName);
    if (filePath.isEmpty())
        return;

    QString err;
    if (!ExcelExporter::exportAttendance(m_records, m_session.isAdmin(),
                                         m_session.displayText(), currentRangeText(),
                                         filePath, err)) {
        QMessageBox::warning(this, QStringLiteral("导出失败"),
                             QStringLiteral("导出失败：") + err);
        return;
    }
    QMessageBox::information(
        this, QStringLiteral("导出成功"),
        QStringLiteral("导出成功！文件已保存至：\n%1")
            .arg(QFileInfo(filePath).absoluteFilePath()));
}

// ============================ 考勤统计（F06）============================

// 统计查询：指标全部由 SQL 聚合得出（文档 7.2 第 4 条）
void MainWindow::onStatQuery()
{
    if (!DatabaseManager::instance().isConnected())
        return;

    const QDate day = ui->statDateEdit->date();
    QString err;
    DayStat st;
    if (!DatabaseManager::instance().queryDayStat(day, st, err)) {
        QMessageBox::warning(this, QStringLiteral("错误"), err);
        return;
    }
    m_stat = st;
    m_statDay = day;
    // 明细 = 已批准请假（不算缺勤）+ 未打卡且未请假的缺勤
    m_exceptionList = DatabaseManager::instance().listDayExceptions(day, err);
    refreshStatViews();
}

// 刷新指标卡片、请假/缺勤明细表与环形图
void MainWindow::refreshStatViews()
{
    ui->statExpectedCard->setValue(m_stat.expected);
    ui->statPresentCard->setValue(m_stat.present);
    ui->statLateCard->setValue(m_stat.late);
    ui->statLeaveCard->setValue(m_stat.onLeave);
    ui->statAbsentCard->setValue(m_stat.absent);

    // 明细表：请假（粉）与缺勤（红）合并展示，便于一眼区分两种未出勤原因
    ui->absentTable->setRowCount(m_exceptionList.size());
    for (int i = 0; i < m_exceptionList.size(); ++i) {
        const DayException &ex = m_exceptionList.at(i);
        ui->absentTable->setItem(i, 0, new QTableWidgetItem(ex.emp.empNo));
        ui->absentTable->setItem(i, 1, new QTableWidgetItem(ex.emp.name));
        ui->absentTable->setItem(i, 2, new QTableWidgetItem(ex.emp.department));
        auto *statusItem = new QTableWidgetItem(ex.statusText());
        statusItem->setForeground(QBrush(QColor(ex.statusColorName())));
        QFont f = statusItem->font();
        f.setBold(true);
        statusItem->setFont(f);
        ui->absentTable->setItem(i, 3, statusItem);
    }
    // 标题带上统计日期，避免把历史日期的名单误当成当天结果
    const QString dayText = m_statDay.isValid()
                                ? m_statDay.toString(QStringLiteral("yyyy-MM-dd"))
                                : QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
    ui->absentTitleLabel->setText(
        QStringLiteral("请假 / 缺勤明细（%1 · 共 %2 人）").arg(dayText).arg(m_exceptionList.size()));

    // 列对齐：工号与状态居中，姓名与部门左对齐
    applyTableAlignment(ui->absentTable,
                        { kAlignCenter, kAlignLeft, kAlignLeft, kAlignCenter });

    // 环形图：正常 / 迟到 / 请假 / 缺勤（正常 = 实到 − 迟到，四者之和 = 应到）
    // 颜色与上方指标卡片严格对应：绿=实到（其中正常）/ 橙=迟到 / 粉=请假 / 红=缺勤，
    // 环心用“应到人数”卡片的蓝色显示总数，使同一页的颜色与描述统一。
    int normal = m_stat.present - m_stat.late;
    if (normal < 0)
        normal = 0;

    QVector<QString> names;
    names << QStringLiteral("正常") << QStringLiteral("迟到")
          << QStringLiteral("请假") << QStringLiteral("缺勤");
    QVector<double> values;
    values << normal << static_cast<double>(m_stat.late)
           << static_cast<double>(m_stat.onLeave) << static_cast<double>(m_stat.absent);
    QVector<QColor> colors;
    colors << QColor(Theme::kSuccess)   // 正常：与卡片“实到人数”同为绿色
           << QColor(Theme::kWarning)   // 迟到：与卡片“迟到人数”同为橙色
           << QColor(Theme::kLeave)     // 请假：与卡片“请假人数”同为粉色
           << QColor(Theme::kDanger);   // 缺勤：与卡片“缺勤人数”同为红色
    if (m_pie) {
        m_pie->setData(names, values, colors);
        m_pie->setCenterText(QStringLiteral("应到"),
                             QStringLiteral("%1 人").arg(m_stat.expected),
                             QColor(Theme::kPrimary));   // 与卡片“应到人数”同为蓝色
    }

    // 图表卡片标题同样带上应到人数，与卡片口径一致
    ui->chartTitleLabel->setText(
        QStringLiteral("当日出勤构成（应到 %1 人）").arg(m_stat.expected));
}

// 导出统计报表（文档 6.6，管理员专属）
void MainWindow::onExportStatReport()
{
    const QDate day = m_statDay.isValid() ? m_statDay : QDate::currentDate();
    const QString dayText = day.toString(QStringLiteral("yyyy-MM-dd"));

    QString dir = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    if (dir.isEmpty())
        dir = QDir::homePath();

    const QString filePath = askSaveExcelPath(
        this, QStringLiteral("导出统计报表"), dir,
        QStringLiteral("考勤统计报表_%1.xlsx").arg(dayText));
    if (filePath.isEmpty())
        return;

    QString err;
    if (!ExcelExporter::exportDayStat(day, m_stat, m_exceptionList, m_session.displayText(),
                                      filePath, err)) {
        QMessageBox::warning(this, QStringLiteral("导出失败"),
                             QStringLiteral("导出失败：") + err);
        return;
    }
    QMessageBox::information(
        this, QStringLiteral("导出成功"),
        QStringLiteral("导出成功！文件已保存至：\n%1")
            .arg(QFileInfo(filePath).absoluteFilePath()));
}

// ============================ 修改密码（F07）============================

// 修改密码页提示
void MainWindow::setPwdHint(const QString &text, bool error)
{
    ui->pwdHintLabel->setText(text);
    ui->pwdHintLabel->setStyleSheet(
        error ? QStringLiteral("color:#DC2626;font-size:9pt;")
              : QStringLiteral("color:#15803D;font-size:9pt;"));
    ui->pwdHintLabel->setVisible(!text.isEmpty());
}

// 修改密码：验证原密码后更新（管理员改管理员密码，员工改本人密码）
void MainWindow::onChangePassword()
{
    const QString oldPwd = ui->oldPwdEdit->text();
    const QString newPwd = ui->newPwdEdit->text();
    const QString confirm = ui->confirmPwdEdit->text();

    if (oldPwd.isEmpty()) {
        setPwdHint(QStringLiteral("请输入原密码"), true);
        return;
    }
    if (newPwd.isEmpty()) {
        setPwdHint(QStringLiteral("请输入新密码"), true);
        return;
    }
    if (newPwd.length() < 6) {
        setPwdHint(QStringLiteral("新密码长度至少 6 位"), true);
        return;
    }
    if (newPwd == oldPwd) {
        setPwdHint(QStringLiteral("新密码不能与原密码相同"), true);
        return;
    }
    if (newPwd != confirm) {
        setPwdHint(QStringLiteral("两次输入的新密码不一致"), true);
        return;
    }

    QString err;
    const bool ok = m_session.isAdmin()
                        ? DatabaseManager::instance().changeAdminPassword(
                              m_session.adminId, oldPwd, newPwd, err)
                        : DatabaseManager::instance().changeEmployeePassword(
                              m_session.empNo, oldPwd, newPwd, err);
    if (!ok) {
        setPwdHint(err.isEmpty() ? QStringLiteral("原密码不正确") : err, true);
        return;
    }

    setPwdHint(QStringLiteral("密码修改成功"), false);
    ui->oldPwdEdit->clear();
    ui->newPwdEdit->clear();
    ui->confirmPwdEdit->clear();
    QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("密码修改成功！"));
}

// ============================ 退出登录（2.5 登录态保持）============================

void MainWindow::onLogout()
{
    if (QMessageBox::question(this, QStringLiteral("退出登录"),
                              QStringLiteral("确定要退出当前账号并返回登录界面吗？"),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        != QMessageBox::Yes)
        return;

    m_logoutRequested = true;
    if (m_worker)
        m_worker->stopCamera();
    close();   // main.cpp 检测到 logoutRequested() 后重新弹出登录窗口
}

// ============================ 员工表单：回填 / 更新（F03 扩展）============================

// 选中员工列表某一行 → 自动把该员工信息回填到左侧「员工信息录入」表单，
// 便于查看与更新；回填后进入“编辑既有员工”状态：工号锁定（唯一标识不可改）
void MainWindow::onEmployeeSelected()
{
    const int row = ui->empTable->currentRow();
    if (row < 0 || row >= ui->empTable->rowCount())
        return;
    const QString empNo = ui->empTable->item(row, 0)->text();

    Employee emp;
    QString err;
    if (!DatabaseManager::instance().findEmployee(empNo, emp, err)) {
        if (!err.isEmpty())
            setFormMessage(err, true);
        return;
    }
    fillEmployeeForm(emp);
}

// 回填表单（屏蔽信号，避免触发实时校验与自动保存）
void MainWindow::fillEmployeeForm(const Employee &emp)
{
    ui->empNoEdit->blockSignals(true);
    ui->nameEdit->blockSignals(true);
    ui->empNoEdit->setText(emp.empNo);
    ui->nameEdit->setText(emp.name);
    ui->empNoEdit->blockSignals(false);
    ui->nameEdit->blockSignals(false);

    ui->genderCombo->setCurrentIndex(emp.gender == 0 ? 1 : 0);   // 下拉顺序：0=男 1=女
    if (emp.birthDate.isValid())
        ui->birthDateEdit->setDate(emp.birthDate);
    if (emp.hireDate.isValid())
        ui->hireDateEdit->setDate(emp.hireDate);
    ui->deptEdit->setText(emp.department);

    m_editingEmployee = true;
    ui->empNoEdit->setEnabled(false);            // 工号是唯一标识，编辑态下不可改
    ui->empNoEdit->setProperty("invalid", false);
    ui->empNoEdit->style()->unpolish(ui->empNoEdit);
    ui->empNoEdit->style()->polish(ui->empNoEdit);
    ui->captureBtn->setEnabled(true);            // 可直接为这名员工追加人脸样本
    ui->importBtn->setEnabled(true);
    setEmpNoHint(QStringLiteral("正在编辑 %1(%2)：工号不可修改，改完点「更新员工信息」")
                     .arg(emp.name, emp.empNo));
    setFormMessage(QString(), false);
}

// 清空表单并退出编辑态（新建员工的初始状态）
void MainWindow::clearEmployeeForm()
{
    m_editingEmployee = false;
    ui->empNoEdit->setEnabled(true);
    ui->empNoEdit->clear();
    ui->nameEdit->clear();
    ui->genderCombo->setCurrentIndex(0);
    ui->hireDateEdit->setDate(QDate::currentDate());
    ui->deptEdit->clear();
    ui->initPwdEdit->setText(DatabaseManager::instance().defaultEmployeePassword());
    setEmpNoHint(QString());
    setFormMessage(QString(), false);
    ui->captureBtn->setEnabled(false);
    ui->importBtn->setEnabled(false);
}

// 保存对已存在员工的修改（工号不变）
void MainWindow::onUpdateEmployee()
{
    if (!DatabaseManager::instance().isConnected())
        return;
    if (!m_editingEmployee) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("请先在右侧员工列表中选中要修改的员工"));
        return;
    }

    const QString empNo = ui->empNoEdit->text().trimmed();
    const QString name = ui->nameEdit->text().trimmed();
    if (name.isEmpty()) {
        setFormMessage(QStringLiteral("请输入员工姓名"), true);
        return;
    }

    // 与新建员工相同的日期校验（文档 3.1.1）
    const QDate birth = ui->birthDateEdit->date();
    const QDate hire = ui->hireDateEdit->date();
    const QDate today = QDate::currentDate();
    if (birth >= today) {
        setFormMessage(QStringLiteral("出生日期必须早于今天"), true);
        return;
    }
    const int age = calcAge(birth);
    if (age < 16 || age > 80) {
        setFormMessage(QStringLiteral("年龄需在 16~80 岁之间（按出生日期计算为 %1 岁）").arg(age), true);
        return;
    }
    if (hire > today) {
        setFormMessage(QStringLiteral("入职日期不能晚于今天"), true);
        return;
    }
    if (hire < birth.addYears(16)) {
        setFormMessage(QStringLiteral("入职日期不能早于出生日期后 16 年"), true);
        return;
    }

    Employee emp;
    emp.empNo = empNo;
    emp.name = name;
    emp.gender = (ui->genderCombo->currentIndex() == 0) ? 1 : 0;
    emp.birthDate = birth;
    emp.hireDate = hire;
    emp.department = ui->deptEdit->text().trimmed();

    QString err;
    if (!DatabaseManager::instance().updateEmployee(emp, err)) {
        setFormMessage(err.isEmpty() ? QStringLiteral("更新失败") : err, true);
        return;
    }
    refreshEmployees();
    setFormMessage(QStringLiteral("员工 %1(%2) 的信息已更新").arg(name, empNo), false);
}

// ============================ 请假申请页（F08，普通用户）============================

// 请假申请表单提示
void MainWindow::setLeaveMsg(const QString &text, bool error)
{
    ui->leaveMsgLabel->setText(text);
    ui->leaveMsgLabel->setStyleSheet(
        error ? QStringLiteral("color:#DC2626;font-size:9pt;")
              : QStringLiteral("color:#15803D;font-size:9pt;"));
    ui->leaveMsgLabel->setVisible(!text.isEmpty());
}

// 提交请假申请：起止日期 + 类型 + 事由 → 数据层做区间重叠校验
void MainWindow::onApplyLeave()
{
    if (!DatabaseManager::instance().isConnected())
        return;

    const QDate start = ui->leaveStartEdit->date();
    const QDate end = ui->leaveEndEdit->date();
    const QString type = ui->leaveTypeCombo->currentText();
    const QString reason = ui->leaveReasonEdit->text().trimmed();

    if (end < start) {
        setLeaveMsg(QStringLiteral("结束日期不能早于开始日期"), true);
        return;
    }

    QString err;
    if (!DatabaseManager::instance().applyLeave(m_session.empNo, start, end, type, reason, err)) {
        setLeaveMsg(err.isEmpty() ? QStringLiteral("提交失败，请检查日期") : err, true);
        return;
    }
    setLeaveMsg(QStringLiteral("已提交请假申请（%1 至 %2，共 %3 天），等待管理员审批")
                    .arg(start.toString(QStringLiteral("yyyy-MM-dd")),
                         end.toString(QStringLiteral("yyyy-MM-dd")))
                    .arg(static_cast<int>(start.daysTo(end)) + 1),
                false);
    refreshMyLeaves();
}

// 重置申请表单
void MainWindow::onResetLeaveForm()
{
    ui->leaveStartEdit->setDate(QDate::currentDate());
    ui->leaveEndEdit->setDate(QDate::currentDate());
    ui->leaveTypeCombo->setCurrentIndex(0);
    ui->leaveReasonEdit->clear();
    setLeaveMsg(QString(), false);
}

void MainWindow::onRefreshMyLeaves()
{
    refreshMyLeaves();
    setLeaveMsg(QStringLiteral("已刷新"), false);
}

// 刷新「我的请假记录」表
void MainWindow::refreshMyLeaves()
{
    if (!DatabaseManager::instance().isConnected() || !m_session.isEmployee())
        return;

    QString err;
    m_myLeaves = DatabaseManager::instance().listMyLeaves(m_session.empNo, err);
    if (!err.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("错误"), err);
        return;
    }

    ui->myLeaveTable->setRowCount(m_myLeaves.size());
    int pending = 0;
    for (int i = 0; i < m_myLeaves.size(); ++i) {
        const LeaveRequest &r = m_myLeaves.at(i);
        if (r.status == 0)
            ++pending;
        ui->myLeaveTable->setItem(i, 0, new QTableWidgetItem(r.startDate.toString(QStringLiteral("yyyy-MM-dd"))));
        ui->myLeaveTable->setItem(i, 1, new QTableWidgetItem(r.endDate.toString(QStringLiteral("yyyy-MM-dd"))));
        ui->myLeaveTable->setItem(i, 2, new QTableWidgetItem(QString::number(r.days)));
        ui->myLeaveTable->setItem(i, 3, new QTableWidgetItem(r.leaveType));
        ui->myLeaveTable->setItem(i, 4, new QTableWidgetItem(r.reason));

        auto *statusItem = new QTableWidgetItem(r.statusText());
        statusItem->setForeground(QBrush(QColor(r.statusColorName())));
        QFont f = statusItem->font();
        f.setBold(true);
        statusItem->setFont(f);
        ui->myLeaveTable->setItem(i, 5, statusItem);

        ui->myLeaveTable->setItem(i, 6, new QTableWidgetItem(r.reviewer));
        ui->myLeaveTable->setItem(i, 7, new QTableWidgetItem(r.reviewRemark));
    }
    ui->myLeaveSummaryLabel->setText(
        QStringLiteral("共 %1 条，待审批 %2 条").arg(m_myLeaves.size()).arg(pending));
    applyTableAlignment(ui->myLeaveTable,
                        { kAlignCenter, kAlignCenter, kAlignCenter, kAlignCenter,
                          kAlignLeft, kAlignCenter, kAlignCenter, kAlignLeft });
}

// 撤回本人尚未审批的申请
void MainWindow::onCancelLeave()
{
    const int row = ui->myLeaveTable->currentRow();
    if (row < 0 || row >= m_myLeaves.size()) {
        setLeaveMsg(QStringLiteral("请先在列表里选中要撤回的申请"), true);
        return;
    }
    const LeaveRequest r = m_myLeaves.at(row);
    if (r.status != 0) {
        setLeaveMsg(QStringLiteral("只能撤回尚未审批的申请"), true);
        return;
    }
    if (QMessageBox::question(
            this, QStringLiteral("确认撤回"),
            QStringLiteral("确定撤回 %1 至 %2 的%3申请吗？")
                .arg(r.startDate.toString(QStringLiteral("yyyy-MM-dd")),
                     r.endDate.toString(QStringLiteral("yyyy-MM-dd")), r.leaveType),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    QString err;
    if (!DatabaseManager::instance().cancelLeave(r.id, m_session.empNo, err)) {
        setLeaveMsg(err.isEmpty() ? QStringLiteral("撤回失败") : err, true);
        return;
    }
    setLeaveMsg(QStringLiteral("申请已撤回"), false);
    refreshMyLeaves();
}

// ============================ 请假审批页（F08，管理员）============================

// 按状态筛选查询请假申请
void MainWindow::onQueryLeaves()
{
    if (!DatabaseManager::instance().isConnected() || !m_session.canReviewLeave())
        return;

    // 下拉顺序：全部 / 待审批 / 已通过 / 已驳回 → 过滤值 -1 / 0 / 1 / 2
    const int filter = ui->leaveStatusCombo->currentIndex() - 1;
    QString err;
    m_leaveList = DatabaseManager::instance().listLeaveRequests(filter, err);
    if (!err.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("错误"), err);
        return;
    }
    refreshLeaveTable();
}

// 刷新审批列表与汇总：状态列按“待审批橙 / 已通过绿 / 已驳回红”着色
void MainWindow::refreshLeaveTable()
{
    ui->leaveTable->setRowCount(m_leaveList.size());
    int pending = 0;
    for (int i = 0; i < m_leaveList.size(); ++i) {
        const LeaveRequest &r = m_leaveList.at(i);
        if (r.status == 0)
            ++pending;

        ui->leaveTable->setItem(i, 0, new QTableWidgetItem(r.empNo));
        ui->leaveTable->setItem(i, 1, new QTableWidgetItem(r.name));
        ui->leaveTable->setItem(i, 2, new QTableWidgetItem(r.department));
        ui->leaveTable->setItem(i, 3, new QTableWidgetItem(r.leaveType));
        ui->leaveTable->setItem(i, 4, new QTableWidgetItem(r.startDate.toString(QStringLiteral("yyyy-MM-dd"))));
        ui->leaveTable->setItem(i, 5, new QTableWidgetItem(r.endDate.toString(QStringLiteral("yyyy-MM-dd"))));
        ui->leaveTable->setItem(i, 6, new QTableWidgetItem(QString::number(r.days)));
        ui->leaveTable->setItem(i, 7, new QTableWidgetItem(r.reason));

        auto *statusItem = new QTableWidgetItem(r.statusText());
        statusItem->setForeground(QBrush(QColor(r.statusColorName())));
        QFont f = statusItem->font();
        f.setBold(true);
        statusItem->setFont(f);
        ui->leaveTable->setItem(i, 8, statusItem);

        ui->leaveTable->setItem(i, 9, new QTableWidgetItem(
            r.applyTime.isValid() ? r.applyTime.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                                  : QString()));
        ui->leaveTable->setItem(i, 10, new QTableWidgetItem(r.reviewer));
    }

    ui->leaveReviewSummaryLabel->setText(
        QStringLiteral("共 %1 条，待审批 %2 条").arg(m_leaveList.size()).arg(pending));
    applyTableAlignment(ui->leaveTable,
                        { kAlignCenter, kAlignLeft, kAlignLeft, kAlignCenter,
                          kAlignCenter, kAlignCenter, kAlignCenter, kAlignLeft,
                          kAlignCenter, kAlignCenter, kAlignCenter });
}

// 通过选中申请（可填写审批意见）
void MainWindow::onApproveLeave()
{
    const int row = ui->leaveTable->currentRow();
    if (row < 0 || row >= m_leaveList.size()) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("请先在列表里选中一条请假申请"));
        return;
    }
    const LeaveRequest r = m_leaveList.at(row);
    if (r.status != 0) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("该申请已处理（当前状态：%1），不能重复审批")
                                     .arg(r.statusText()));
        return;
    }

    bool ok = false;
    const QString remark = QInputDialog::getText(
        this, QStringLiteral("审批通过"),
        QStringLiteral("通过 %1(%2) %3 至 %4 的%5申请（%6 天）。\n可填写审批意见：")
            .arg(r.name, r.empNo)
            .arg(r.startDate.toString(QStringLiteral("yyyy-MM-dd")),
                 r.endDate.toString(QStringLiteral("yyyy-MM-dd")),
                 r.leaveType)
            .arg(r.days),
        QLineEdit::Normal, QStringLiteral("同意"), &ok);
    if (!ok)
        return;

    QString err;
    if (!DatabaseManager::instance().reviewLeave(r.id, true, m_session.displayText(), remark, err)) {
        QMessageBox::warning(this, QStringLiteral("审批失败"), err);
        return;
    }
    QMessageBox::information(this, QStringLiteral("完成"),
                             QStringLiteral("已通过 %1(%2) 的请假申请，统计口径已同步")
                                 .arg(r.name, r.empNo));
    onQueryLeaves();   // 刷新列表
    onStatQuery();     // 请假会影响当天统计，顺手刷新
}

// 驳回选中申请
void MainWindow::onRejectLeave()
{
    const int row = ui->leaveTable->currentRow();
    if (row < 0 || row >= m_leaveList.size()) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("请先在列表里选中一条请假申请"));
        return;
    }
    const LeaveRequest r = m_leaveList.at(row);
    if (r.status != 0) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("该申请已处理（当前状态：%1），不能重复审批")
                                     .arg(r.statusText()));
        return;
    }

    bool ok = false;
    const QString remark = QInputDialog::getText(
        this, QStringLiteral("驳回申请"),
        QStringLiteral("驳回 %1(%2) %3 至 %4 的%5申请。\n请填写驳回原因：")
            .arg(r.name, r.empNo)
            .arg(r.startDate.toString(QStringLiteral("yyyy-MM-dd")),
                 r.endDate.toString(QStringLiteral("yyyy-MM-dd")),
                 r.leaveType),
        QLineEdit::Normal, QStringLiteral("不同意"), &ok);
    if (!ok)
        return;

    QString err;
    if (!DatabaseManager::instance().reviewLeave(r.id, false, m_session.displayText(), remark, err)) {
        QMessageBox::warning(this, QStringLiteral("审批失败"), err);
        return;
    }
    QMessageBox::information(this, QStringLiteral("完成"),
                             QStringLiteral("已驳回 %1(%2) 的请假申请").arg(r.name, r.empNo));
    onQueryLeaves();
}

// ============================ 注册管理员账户页（仅超级管理员）============================

// 管理员创建表单提示
void MainWindow::setAdminMsg(const QString &text, bool error)
{
    ui->adminMsgLabel->setText(text);
    ui->adminMsgLabel->setStyleSheet(
        error ? QStringLiteral("color:#DC2626;font-size:9pt;")
              : QStringLiteral("color:#15803D;font-size:9pt;"));
    ui->adminMsgLabel->setVisible(!text.isEmpty());
}

// 创建管理员账号（新建的一律为普通管理员）
void MainWindow::onCreateAdmin()
{
    if (!m_session.canManageAdmins()) {
        QMessageBox::warning(this, QStringLiteral("权限不足"),
                             QStringLiteral("只有超级管理员可以注册管理员账户"));
        return;
    }

    const QString user = ui->adminNameEdit->text().trimmed();
    const QString pwd = ui->adminPwdEdit->text();
    const QString confirm = ui->adminPwdConfirmEdit->text();

    if (user.isEmpty()) {
        setAdminMsg(QStringLiteral("请输入管理员账号"), true);
        return;
    }
    if (user.length() < 3) {
        setAdminMsg(QStringLiteral("账号长度至少 3 位"), true);
        return;
    }
    if (pwd.length() < 6) {
        setAdminMsg(QStringLiteral("密码长度至少 6 位"), true);
        return;
    }
    if (pwd != confirm) {
        setAdminMsg(QStringLiteral("两次输入的密码不一致"), true);
        return;
    }

    QString err;
    if (!DatabaseManager::instance().addAdmin(user, pwd, err)) {
        setAdminMsg(err.isEmpty() ? QStringLiteral("创建失败") : err, true);
        return;
    }
    setAdminMsg(QStringLiteral("管理员账号 %1 已创建（普通管理员，可审批请假）").arg(user), false);
    ui->adminNameEdit->clear();
    refreshAdmins();
}

// 清空创建表单
void MainWindow::onResetAdminForm()
{
    ui->adminNameEdit->clear();
    ui->adminPwdEdit->setText(QString::fromLatin1(kDefaultAdminPassword));
    ui->adminPwdConfirmEdit->setText(QString::fromLatin1(kDefaultAdminPassword));
    setAdminMsg(QString(), false);
}

void MainWindow::onRefreshAdmins()
{
    refreshAdmins();
    setAdminMsg(QStringLiteral("已刷新"), false);
}

// 刷新管理员账户列表：超级管理员排最前，角色列着色区分
void MainWindow::refreshAdmins()
{
    if (!m_session.canManageAdmins())
        return;

    QString err;
    m_adminList = DatabaseManager::instance().listAdmins(err);
    if (!err.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("错误"), err);
        return;
    }

    ui->adminTable->setRowCount(m_adminList.size());
    int superCount = 0;
    for (int i = 0; i < m_adminList.size(); ++i) {
        const AdminAccount &a = m_adminList.at(i);
        if (a.isSuper)
            ++superCount;

        ui->adminTable->setItem(i, 0, new QTableWidgetItem(a.username));

        auto *roleItem = new QTableWidgetItem(a.roleText());
        roleItem->setForeground(QBrush(QColor(a.isSuper ? Theme::kPrimary
                                                        : Theme::kTextMuted)));
        QFont f = roleItem->font();
        f.setBold(true);
        roleItem->setFont(f);
        ui->adminTable->setItem(i, 1, roleItem);

        ui->adminTable->setItem(i, 2, new QTableWidgetItem(
            a.createdAt.isValid() ? a.createdAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                                  : QStringLiteral("—")));
    }
    ui->adminListSummaryLabel->setText(
        QStringLiteral("共 %1 个账号（超级管理员 %2 个）").arg(m_adminList.size()).arg(superCount));
    applyTableAlignment(ui->adminTable, { kAlignLeft, kAlignCenter, kAlignCenter });
}

// 删除管理员账号（超级管理员本人与最后一个超级管理员不可删）
void MainWindow::onDeleteAdmin()
{
    if (!m_session.canManageAdmins())
        return;

    const int row = ui->adminTable->currentRow();
    if (row < 0 || row >= m_adminList.size()) {
        setAdminMsg(QStringLiteral("请先在列表里选中一个账号"), true);
        return;
    }
    const AdminAccount a = m_adminList.at(row);
    if (a.isSuper) {
        setAdminMsg(QStringLiteral("超级管理员账号不可删除"), true);
        return;
    }
    if (a.id == m_session.adminId) {
        setAdminMsg(QStringLiteral("不能删除当前登录的账号"), true);
        return;
    }
    if (QMessageBox::question(
            this, QStringLiteral("确认删除"),
            QStringLiteral("确定删除管理员账号 %1 吗？该账号将无法再登录").arg(a.username),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    QString err;
    if (!DatabaseManager::instance().deleteAdmin(a.id, err)) {
        setAdminMsg(err.isEmpty() ? QStringLiteral("删除失败") : err, true);
        return;
    }
    setAdminMsg(QStringLiteral("管理员账号 %1 已删除").arg(a.username), false);
    refreshAdmins();
}

// 重置选中管理员的密码
void MainWindow::onResetAdminPwd()
{
    if (!m_session.canManageAdmins())
        return;

    const int row = ui->adminTable->currentRow();
    if (row < 0 || row >= m_adminList.size()) {
        setAdminMsg(QStringLiteral("请先在列表里选中一个账号"), true);
        return;
    }
    const AdminAccount a = m_adminList.at(row);

    bool ok = false;
    const QString pwd = QInputDialog::getText(
        this, QStringLiteral("重置管理员密码"),
        QStringLiteral("为 %1(%2) 设置新密码（至少 6 位）：").arg(a.username, a.roleText()),
        QLineEdit::Normal, QString::fromLatin1(kDefaultAdminPassword), &ok);
    if (!ok)
        return;
    if (pwd.trimmed().length() < 6) {
        setAdminMsg(QStringLiteral("密码长度至少 6 位"), true);
        return;
    }

    QString err;
    if (!DatabaseManager::instance().resetAdminPassword(a.id, pwd.trimmed(), err)) {
        setAdminMsg(err.isEmpty() ? QStringLiteral("重置失败") : err, true);
        return;
    }
    setAdminMsg(QStringLiteral("已重置 %1 的密码").arg(a.username), false);
}
