# Qt 界面交互“从哪改起”——初学者方法指南

> 适用读者：会 C++，会用 Qt Designer 画界面，但**看到 `.ui` 文件就不知道代码写在哪**、**不知道改哪个 `.h/.cpp`、哪个函数**的同学。
>
> 本文用**本工程（人脸考勤系统）**做例子，先讲透原理，再给一套“照着做”的流程，最后给一张“控件→函数”速查地图。

---

## 目录

1. [先搞懂：界面和代码是怎么连起来的](#1-先搞懂界面和代码是怎么连起来的)
2. [本工程的“文件地图”：哪个功能去哪个文件](#2-本工程的文件地图哪个功能去哪个文件)
3. [方法一：想“新增一个交互”，照着 6 步走](#3-方法一新增一个交互六步法)
4. [方法二：想“改已有功能”，反向定位 3 步](#4-方法二想改已有功能反向定位三连)
5. [方法三：这个按钮点了之后到底执行了谁？（实测确认）](#5-方法三这个按钮点了之后执行了谁实测确认)
6. [本工程控件→函数速查表](#6-本工程控件函数速查表)
7. [常见疑问 Q&A](#7-常见疑问-qa)
8. [新手自查清单](#8-新手自查清单)
9. [实战：把新加的 logon 登录页放到主窗口之前](#9-实战把新加的-logon-登录页放到主窗口之前)
10. [进阶：登录与数据库的正确顺序（两套账号别搞混）](#10-进阶登录与数据库的正确顺序两套账号别搞混)

---

## 1. 先搞懂：界面和代码是怎么连起来的

### 1.1 一条“看不见的流水线”

你在 Designer 里画的界面保存在 `mainwindow.ui`（XML 文本）。它**不是**直接被程序用的，而是被工具 `uic` 自动翻译成一份 C++ 头文件 `ui_mainwindow.h`：

```mermaid
flowchart LR
    A[mainwindow.ui<br/>你在Designer里画的界面] -->|uic 自动生成| B[ui_mainwindow.h<br/>生成: Ui::MainWindow 类 + ui->xxx 成员]
    B --> C[mainwindow.cpp<br/>通过 ui->按钮名 使用这些控件]
```

- **不要手改** `ui_mainwindow.h`——它是编译时自动重新生成的，你改了也会被覆盖；
- 你每次改 `.ui` 后重新编译，它就会自动更新。

### 1.2 关键：`ui->` 是什么？

编译后，`mainwindow.cpp` 里通过 `ui->xxx` 访问控件，`xxx` = 你在 Designer 里给控件起的 **objectName（对象名）**。

例如 Designer 里这个按钮的 objectName 是 `startBtn`：

```
MainWindow::MainWindow(...)
{
    ui->setupUi(this);          // 这一步把 .ui 里所有控件“挂”到 ui-> 上
    ui->startBtn->setEnabled(false);   // 你就能用 ui->startBtn 操作它了
}
```

> 所以：**在 Designer 里给控件改个好名字（objectName），等于给它在代码里的“门牌号”**。
> 找不到控件 → 先在 Designer 里看它的 objectName。

### 1.3 本工程的“主人”是同一个类

本工程所有页签（考勤打卡/员工管理/考勤记录/打卡统计/数据库连接）都放在**同一个主窗口类**里：

| 文件 | 作用 |
|------|------|
| `mainwindow.ui` | 界面长什么样（控件、布局） |
| `mainwindow.h` | **声明**：这个窗口有哪些槽函数、成员变量 |
| `mainwindow.cpp` | **实现**：每个槽函数具体干什么 |

所以本工程里 90% 的“点了控件要做什么”都写在 **`mainwindow.h`（声明）+ `mainwindow.cpp`（实现）**。

---

## 2. 本工程的文件地图：哪个功能去哪个文件

拿到一个需求，先问“它属于哪一层”，再去对应文件：

| 你想做的事 | 去哪个文件 |
|-----------|-----------|
| 加个按钮/输入框/表格列，调布局、改文字 | **`mainwindow.ui`**（回 Designer 改） |
| “点了按钮/改了输入框之后干什么” | **`mainwindow.h` + `mainwindow.cpp`** |
| 存取数据库（增删改查、连接参数） | **`databasemanager.h/.cpp`** |
| 摄像头采集、画面里画人脸框 | **`cameraworker.h/.cpp`** |
| 人脸识别算法（训练、识别、阈值） | **`facerecognizer.h/.cpp`** |
| 饼图怎么画 | **`piechartwidget.h/.cpp`** |

**一句话判断**：界面交互的“接线”都在主窗口（mainwindow）；“具体干活”（查库/采图/识别）才在别的类。主窗口只负责“收到按钮信号 → 调用别的类干活 → 把结果显示到界面”。

---

## 3. 方法一：新增一个交互（六步法）

> 例子：在“员工管理”页加一个按钮“显示提示”，点它弹一句话。

### 第 1 步：画界面、起名（改 `.ui`）

- 在 Designer 里拖一个 `QPushButton` 到“员工管理”页；
- **右键 → “改变对象名称 / change objectName”**，起名 `helloBtn`；
- 文字设为“显示提示”。保存。

### 第 2 步：想清楚“触发方式”

按钮最常见的触发是 **点击（clicked）**。处理点击有两种接线法，本工程主要用**手动 connect**（下面第 3~5 步）。

### 第 3 步：在 `mainwindow.h` 声明槽函数（改 `.h`）

找到类里的 `private slots:` 区域，加一行：

```cpp
private slots:
    // 员工管理
    void onCaptureFaces();
    ...
    void onHello();          // ← 新增：点“显示提示”按钮要执行的事
```

> 槽函数 = “某信号来了要执行的函数”。**先在这里声明，后面第 5 步在 .cpp 里写它干什么**。

### 第 4 步：在 `mainwindow.cpp` 构造函数里“接线”（connect）

打开 `mainwindow.cpp`，找到构造函数里其它按钮的 connect（都在那一堆 `connect(ui->..., &QPushButton::clicked, this, &MainWindow::...)` 附近），加一行同类代码：

```cpp
connect(ui->helloBtn, &QPushButton::clicked, this, &MainWindow::onHello);
```

这句读作：“**当 `helloBtn` 发出 `clicked` 信号时，调用 `this`(主窗口) 的 `onHello`**”。

### 第 5 步：在 `mainwindow.cpp` 里实现槽函数

在文件底部或同类函数旁边，加函数体：

```cpp
void MainWindow::onHello()
{
    QMessageBox::information(this, QStringLiteral("提示"),
                             QStringLiteral("你好，这里是主窗口！"));
}
```

### 第 6 步：编译 → 点按钮 → 验证

- 编译（改了 `.ui`，uic 会自动重新生成 `ui_mainwindow.h`）；
- 运行，点“显示提示”，看到弹窗即成功。

> **总结六步**：①.ui 加控件并命名 → ②判断信号 → ③.h 声明槽 → ④.cpp 构造里 connect → ⑤.cpp 写槽实现 → ⑥编译验证。
> 本质就一句：**“控件在 .ui 里，接线和逻辑在 mainwindow 里。”**

---

## 4. 方法二：想改已有功能（反向定位三连）

看到界面上一个功能，想知道它的代码在哪、在哪个函数——**永远从“名字”和“文字”出发**：

### 第 1 步：找控件名（搜 `.ui`）

在 Designer 里点一下那个控件，或直接搜它的显示文字，记下 `objectName`。
（如果它是按钮等，通常 mainwindow.cpp 里有 `connect(ui->该名字, ...)`。）

### 第 2 步：搜 connect（在 `mainwindow.cpp`）

在 `mainwindow.cpp` 里搜 `ui->控件名`，会看到一行 connect，它的最后一个参数就是处理函数：

```cpp
connect(ui->refreshBtn, &QPushButton::clicked, this, &MainWindow::onRefreshEmployees);
//                                            处理函数就是它 ↑
```

### 第 3 步：跳到那个函数看实现（或搜“界面上的文字”）

- 在 Qt Creator 里：光标放到 `onRefreshEmployees` 上，按 **F2**（或右键 → Follow Symbol / 转到实现）跳到函数体；
- 或者直接在 `mainwindow.cpp` 搜 `onRefreshEmployees`。

**动手示例（真·在本工程做一遍）**：
> 想改“今日已打卡 X 人”这个文字是怎么算的：
> 1. 搜界面文字 `今日已打卡` → 出现在 `refreshTodayLabel()`；
> 2. 看它 → 调用了 `attendanceCountToday()`；
> 3. 跳进去 → 在 `databasemanager.cpp`，发现是数据库里一条 `COUNT(DISTINCT emp_no)` 的 SQL。
> 于是你知道：想改“算几个人” → `databasemanager.cpp`；想改“显示成什么样” → `mainwindow.cpp` 的 `refreshTodayLabel()`。

---

## 5. 方法三：这个按钮点了之后执行了谁？（实测确认）

猜不准时，最快的确认办法：**在可疑函数开头加一行日志，点按钮看输出**。

```cpp
void MainWindow::onQueryAttendance()
{
    qDebug() << "onQueryAttendance 被调用了";   // 临时确认
    ...
}
```

- 在 Qt Creator **Debug 运行**，看下方“应用程序输出 / Application Output”面板；
- 点按钮时若打印了 → 说明就是它触发；
- 验证完删掉这行。

> 也可以直接在这个函数**第一行打断点**，F5 调试运行，点按钮看是否停在断点——更直观。

---

## 6. 本工程控件 → 函数速查表

以当前代码为准，常用交互对应关系（都写在 `mainwindow.cpp`）：

| 界面位置 | 控件 objectName | 点它/改它触发 | 处理函数 |
|---------|----------------|--------------|---------|
| 考勤打卡 | `startBtn` 开启摄像头 | clicked | `onStartCamera` |
| 考勤打卡 | `stopBtn` 关闭摄像头 | clicked | `onStopCamera` |
| 员工管理 | `captureBtn` 采集人脸 | clicked | `onCaptureFaces` |
| 员工管理 | `importBtn` 导入照片 | clicked | `onImportPhotos` |
| 员工管理 | `deleteBtn` 删除员工 | clicked | `onDeleteEmployee` |
| 员工管理 | `refreshBtn` 刷新列表 | clicked | `onRefreshEmployees` |
| 员工管理 | `clearAllBtn` 一键清库 | clicked | `onClearAllData` |
| 员工管理 | `demoBtn` 演示20名员工 | clicked | `onInitDemo` |
| 员工管理 | `deadlineEdit` 上班期限 | timeChanged | `onDeadlineChanged` |
| 员工管理 | `empNoEdit/nameEdit/...` | 注册时读取 | `ensureEmployee` 里 `ui->xxx->text()` |
| 考勤记录 | `queryBtn` 查询 | clicked | `onQueryAttendance` |
| 考勤记录 | `dateEdit` 改日期 | 自动触发 | `on_dateEdit_userDateChanged` |
| 打卡统计 | `statBtn` 统计 | clicked | `onStatQuery` |
| 数据库连接 | `testConnBtn` 测试连接 | clicked | `onTestConnection` |
| 数据库连接 | `saveConnBtn` 保存并连接 | clicked | `onSaveAndConnect` |

> 用法：想改哪个功能，从这表找到控件名 → 去 `mainwindow.cpp` 搜它 → 跳到对应函数改。

---

## 7. 常见疑问 Q&A

**Q1：改了 .ui 为什么有时候没生效？（比如我把某处“工号”改成了“工号1”，运行还是显示“工号”）**

先记住一个前提：**.ui 不是直接被程序用的**。它要先被工具 `uic` 翻译成 `ui_mainwindow.h`，再编译进 exe。所以“改没生效”=“改动没有走到你运行的那个 exe 里”。按下面顺序排查（绝大多数是 ① 或 ③）：

**① 没真正重新编译 / 运行的是旧 exe**
- 只保存了 .ui 但没点“构建”；或点了运行但 Qt Creator 没先构建；
- 或者你**双击了 bin 里一个旧 exe**（比如之前复制出去的副本），那当然不会变。
- 检查：看 `bin\FaceSystem.exe` 的“修改时间”是不是刚刚。
- 特别提醒：**程序正在运行时，Windows 会锁住 exe，导致编译失败**（链接报 Permission denied），此时你双击的还是旧版。关掉运行中的程序再编译。

**② 改了 Release 却在跑 Debug（或反之）**
- Debug / Release 是**两套独立产物**。你改了界面只重编了 Release，但双击/运行的是 Debug 那个 exe，就不会变。
- 统一：看清楚 Qt Creator 左下角当前是 Debug 还是 Release，改动后**用同一个配置重新构建并运行**。

**③ 界面文字被“代码”覆盖了（最容易忽略！）**
很多控件的文字不是来自 .ui，而是**程序运行到某行代码时被 `setText()` 重新赋值**，把你在 Designer 里改的值盖掉了。常见于：
- 窗口标题：`main.cpp` 里有 `w.setWindowTitle(...)`，所以你在 .ui 里改 `windowTitle` **永远不生效**；
- 很多标签在初始化/槽里会被 `setText(...)` 刷新（本工程里 `clockLabel`、`todayLabel`、`statusLabel`、统计页几个大数字、底部状态栏等都会被代码赋值）。
- 排查：在代码里搜那个文字或控件名，看有没有 `setText` / `setWindowTitle` 把它盖掉。

**④ 你看错控件了——同样文字出现多处**
“工号”在界面里可能不止一处（录入表单的“工号：”、员工列表的表头“工号”、考勤记录表头“工号”…）。你改了 A 处，眼睛却盯着 B 处，就会觉得“没生效”。
- 排查：在 `.ui` 里按 `Ctrl+F` 搜“工号”，看看一共有几处，确定你改的是不是你想看的那处。

**⑤ 增量构建没更新 `ui_mainwindow.h`（少见）**
正常情况下 .ui 一变，编译时 uic 会自动重新生成。如果还是老样子，试一次 **“构建 → 清除(Clean) / 重新构建(Rebuild)”**，强制全量再生成一次。

**快速自查“改动到底进没进 exe”：**
1. 用文本编辑器搜 `mainwindow.ui`，确认“工号1”确实保存进去了；
2. 搜编译产物 `ui_mainwindow.h`（在 build 目录里），若里面有“工号1”→ 界面代码已更新；若没有 → 说明 uic 还没重新生成（多半是没重编/构建失败）；
3. 重新构建成功后，再运行**最新时间的 `bin\FaceSystem.exe`**；
4. 若仍不变，回到 ③④ 检查：是不是被代码覆盖、是不是看错控件。

**Q2：可以在 `ui_mainwindow.h` 里直接加函数吗？**
不可以。它是自动生成的，别动。你的代码加在 `mainwindow.h/.cpp`。

**Q3：为什么既有 `connect(...)` 又有 `on_xxx` 这种自动槽？**
- 手动 `connect`：你自己控制，推荐、清晰（本工程按钮都用它）；
- `on_控件名_信号名()`：只要槽名写成这样，Qt 自动帮你连。**方便但要小心**：它会悄悄在任何时机被触发（本项目“启动必弹未连接”就是它挖的坑，详见《调试Bug入门指南》第八章）。新手上手建议都用**手动 connect**。

**Q4：为什么有的函数要写两处（.h 和 .cpp）？**
C++ 的规则：**.h 里声明“有这个函数”，.cpp 里写“这个函数干什么”**。忘了在 .h 声明、只在 .cpp 写，别的文件（moc/connect）就找不到它。

**Q5：逻辑太多全塞在 mainwindow.cpp 会不会乱？**
会。所以按“职责”拆：数据库 → `databasemanager`、摄像头 → `cameraworker`、识别 → `facerecognizer`、画图 → `piechartwidget`。**mainwindow 只当“调度员”**：接信号、调别人、更新界面。

**Q6：两个窗口/两个类之间怎么传东西？**
用 Qt 的**信号槽**（A 发信号，B 的槽接收）。本工程摄像头线程→界面就是用 `frameReady` 信号跨线程传帧。

---

## 8. 新手自查清单

- [ ] 我要加控件/改布局？ → 去 **`.ui`**（Designer），并给控件起好 **objectName**
- [ ] 我点了某控件要干事？ → ①判断信号（点击=clicked…）②在 **`mainwindow.h`** 声明槽 ③在 `mainwindow.cpp` 构造里 **connect** ④写槽实现
- [ ] 我要改已有功能？ → 搜控件名/界面文字 → 找 connect → **F2** 跳函数
- [ ] 不确定谁触发？ → 函数首行加 `qDebug()<<...` 或断点，运行验证后删除
- [ ] 功能属于数据库/摄像头/识别？ → 分别去 `databasemanager/cameraworker/facerecognizer`，别硬塞 mainwindow
- [ ] 改完 `.ui` → 重新编译 → 运行点一遍验证

---

## 9. 实战：把新加的 logon 登录页放到主窗口之前

### 9.1 先回答你的问题：`.ui` 到底在哪被“调用”？

**`.ui` 文件本身不会被调用**。调用链是：

```
logon.ui
  → uic 生成 ui_logon.h（里面是 Ui::logon 类）
  → logon.cpp 构造函数里：ui(new Ui::logon) + ui->setupUi(this)   ← “使用”发生在这里
  → 谁 new 了 logon? …
```

怎么在工程里亲手找到这条链（三步）：

1. 在 `logon.cpp` 里搜 `setupUi` → 找到 `ui->setupUi(this);`——这就是**.ui 被装载进窗口的那一刻**；
2. 看 `logon.cpp`/`logon.h` 的类名（这里是 `logon`，继承自 `QWidget`）；
3. 全工程搜 `logon` 或 `new logon` → 看**谁创建了它**。目前的结果是：**没有任何地方创建它**，只有 `main.cpp` 创建了 `MainWindow`——所以你写的登录页根本还没被显示出来。

> 记住：**决定“什么时候显示哪个界面”的，不是 .ui，而是“谁创建了这个类的对象、谁调用了 show()/exec()”。** 当前入口在 `main.cpp`。

### 9.2 目标：启动 → 先登录 → 成功才进主窗口

```mermaid
flowchart LR
    A[main: 创建 QApplication] --> B[创建并 exec 登录页]
    B -->|登录成功 Accepted| C[创建 MainWindow 并 show]
    B -->|取消/关闭| D[return 0 退出程序]
```

下面给两种做法。**推荐方案 A**（简单直观，登录页当模态对话框弹）。

### 9.3 方案 A（推荐）：把 logon 改成对话框，用 `exec()` 控制流程

#### 第 1 步：把 logon 的“根控件”从 QWidget 改成 QDialog

你现在 `logon.ui` 第 4 行是：

```xml
 <widget class="QWidget" name="logon">
```

改成：

```xml
 <widget class="QDialog" name="logon">
```

（可以在 Designer 里重建一个 Dialog 类型的界面代替，效果一样。）

#### 第 2 步：在 logon.ui 里放控件，并起好 objectName

比如：账号输入框 `userEdit`、密码输入框 `pwdEdit`、按钮 `loginBtn`（文字“登录”）、`cancelBtn`（文字“取消”）。
> 对应知识点：控件名 = 代码里 `ui->userEdit` 的“门牌号”。

#### 第 3 步：改 `logon.h`（基类 + 槽声明）

```cpp
#ifndef LOGON_H
#define LOGON_H

#include <QDialog>          // ① QWidget 改成 QDialog

namespace Ui {
class logon;
}

class logon : public QDialog    // ② 基类改成 QDialog
{
    Q_OBJECT
public:
    explicit logon(QWidget *parent = nullptr);
    ~logon();

private slots:
    void onLoginClicked();      // ③ 新增：处理“登录”按钮

private:
    Ui::logon *ui;
};

#endif // LOGON_H
```

#### 第 4 步：改 `logon.cpp`（接线 + 简单校验）

```cpp
#include "logon.h"
#include "ui_logon.h"
#include <QMessageBox>

logon::logon(QWidget *parent)
    : QDialog(parent)               // 基类同步改成 QDialog
    , ui(new Ui::logon)
{
    ui->setupUi(this);

    // “取消”直接 reject（exec() 返回 Rejected）；“登录”走自定义校验
    connect(ui->cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(ui->loginBtn,  &QPushButton::clicked, this, &logon::onLoginClicked);
}

logon::~logon()
{
    delete ui;
}

void logon::onLoginClicked()
{
    // 这里先做“演示级”校验；真实项目可改成查数据库
    if (ui->userEdit->text().trimmed().isEmpty()
        || ui->pwdEdit->text().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"),
                             QStringLiteral("请输入账号和密码"));
        return;
    }

    // 校验通过：accept() 会让 exec() 返回 QDialog::Accepted
    accept();
}
```

#### 第 5 步：改 `main.cpp`（改变程序入口的顺序）

```cpp
#include <QApplication>
#include <QIcon>
#include "logon.h"       // ① 新增
#include "mainwindow.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("人脸识别考勤系统"));
    app.setWindowIcon(QIcon(QStringLiteral(":/images/favicon.ico")));

    // ② 先弹登录页（模态）：只有登录成功才会往下走
    logon login;
    if (login.exec() != QDialog::Accepted)
        return 0;                    // 点取消/关闭 → 直接退出程序

    // ③ 登录通过，才创建并显示主窗口
    MainWindow w;
    w.setWindowTitle(QStringLiteral("人脸识别考勤系统"));
    w.resize(960, 720);
    w.show();

    return app.exec();
}
```

#### 第 6 步：改完 `.pro` 后务必重新 qmake

确认这三处都有你的新文件（你已经加好了，一般不用改）：

```
SOURCES  += logon.cpp
HEADERS  += logon.h
FORMS    += logon.ui
```

在 Qt Creator 里：**构建 → 执行 qmake**（或直接做一次“清除再构建”），否则新文件可能不参与编译。

### 9.4 方案 B（不想改基类）：用信号通知“登录成功”

保持 `logon` 继承 `QWidget`，在 `logon.h` 里加信号：

```cpp
signals:
    void loginSucceeded();
```

在登录按钮的槽里（校验通过后）：

```cpp
emit loginSucceeded();   // 发信号，代替 accept()
```

`main.cpp` 改成“先显示登录页，收到信号后再显示主窗口”：

```cpp
int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    logon login;
    MainWindow w;

    QObject::connect(&login, &logon::loginSucceeded, &w, [&]() {
        w.show();
        login.close();
    });

    login.show();
    return app.exec();
}
```

#### 为什么本工程更推荐方案 A？（对比表）

| 对比点 | 方案 A：QDialog + exec() | 方案 B：QWidget + 信号 |
|--------|--------------------------|------------------------|
| 代码阅读顺序 | **自上而下**：先 `exec()` 登录，成功后才有 `MainWindow w;`，一眼看懂 | 两个窗口都已创建，流程由信号回调决定，要跳着看 |
| 主窗口何时存在 | **登录成功后才被创建** | 程序一启动就已经创建（只是没 show） |
| 未登录时会不会“偷偷干活” | 不会——本工程 `MainWindow` 构造函数会连数据库、加载人脸模型、查询统计/图表；在 A 里这些都要等登录后 | **会**：这些初始化在登录前就执行了（浪费、甚至可能先弹错误框） |
| 退出逻辑 | 点“取消”→ `exec()` 返回 `Rejected` → `return 0` 结束，干净 | 要自己处理“关掉登录页但主窗口已存在”的状态，容易漏 |
| 防误操作 | `exec()` 是**模态**，登录时用户无法操作其它窗口 | 非模态，要自己管理窗口状态 |
| 需要的自定义代码 | 零：直接用 `QDialog::Accepted / Rejected` 现成约定 | 要自定义 `signals: loginSucceeded()`、写 lambda、维护状态 |
| 适合场景 | 启动式登录（本工程正是） | 非模态登录、登录后还可能回到登录页、多窗口切换、异步等待登录结果等 |

**一句话**：方案 A 把“登录”变成一道**闸门**——主窗口“根本没出生”直到闸门放行；方案 B 是“两个都出生了，只是先遮住一个”，状态更多、更容易出 bug。所以初学 + 启动登录，选 A。

> 什么时候用 B：如果以后要“非模态登录”“登录后可以退出登录再换账号”“主窗口必须提前存在（比如要在主窗口上叠加登录遮罩）”，再考虑 B 或 A/B 混合。

### 9.5 常见坑（新人必踩）

| 坑 | 说明 |
|----|------|
| `.ui` 改了但登录页根本不出现 | 因为**没有任何地方 new 它**——不是改 .ui 就能出现，必须在代码里创建它（本页第 5 步）|
| `QApplication` 只有一个 | 不要在任何类里再建 `QApplication`；它只在 `main.cpp` 里建一次 |
| 忘记 include | `main.cpp` 里要用 logon，必须 `#include "logon.h"` |
| 忘记改基类 | .ui 根是 `QDialog`，`.h/.cpp` 也要同步改成 `QDialog`（否则 `exec()` 用不了）|
| 忘记重新 qmake | 新增了 .cpp/.h/.ui 文件后，要在 Qt Creator 里“构建→执行 qmake”（或清除重建），否则链接会报 `undefined reference` |
| 登录成功后程序没反应 | 检查是否漏了 `accept()` / `emit loginSucceeded()`，以及 `main.cpp` 里是否真的在成功后创建了主窗口 |

### 9.6 验证步骤

1. 构建运行 → 应**先出现登录页**，主窗口不出现；
2. 直接点“取消” → 程序退出（不进入主窗口）；
3. 输入任意内容点“登录” → 登录页关闭，主窗口出现；
4. 回到本文 §1.1 的那条“流水线”，你现在已经能自己回答“这个 .ui 是在哪被调用的”了。

---

## 10. 进阶：登录与数据库的正确顺序（两套账号别搞混）

> 场景：你已经有一个「数据库连接」页（用来连 MySQL），又新加了 `logon` 登录页。到底谁先谁后？登录账号要不要存进 MySQL？存了会不会“逻辑反了”？

### 10.1 关键：这里有两套完全不同的“账号密码”

| | MySQL 连接账号 | 业务登录账号（logon） |
|---|---|---|
| 例子 | `root / 123456` | `admin / 123456` |
| 作用 | 连上数据库这个“仓库” | 登录这个“应用” |
| 存哪里 | **只能存本机**（`db_config.ini`）——没连上库之前读不到库里的任何东西 | 可以存 MySQL 表（如 `app_user`），但**必须先连上库才能查** |
| 谁负责 | 已有的「数据库连接」页 | 新增的 `logon` 登录页 |

**所以正确顺序是：先连库 → 再登录 → 最后进主窗口。**

```mermaid
flowchart LR
    A[启动] --> B[① 连 MySQL<br/>参数来自本机 ini] -->|失败| B2[弹“数据库连接”设置/兜底页]
    B -->|成功| C[② 登录<br/>查 app_user 表校验]
    C -->|取消/失败| D[退出程序]
    C -->|成功| E[③ 进主窗口]
```

> 登录页可以放在主窗口前面，但**不能放在“连库”前面**——否则它拿什么去校验账号？

### 10.2 发给别人学习时的两种选择

| 做法 | 优点 | 代价 |
|------|------|------|
| **A. 登录账号存 MySQL**（教学价值高） | 能讲“登录校验/权限/建表”一整套 | 必须建 `app_user` 表 + **首次插入默认管理员**，否则没人能登录；对方依然要先配好 MySQL |
| **B. 登录账号写死或存 ini**（最省事） | 登录不依赖数据库，演示方便 | 不涉及数据库校验，教学点少一些 |

如果选 A，可先用这段 SQL 建表并插入默认管理员（首次运行也可用代码自动执行）：

```sql
CREATE TABLE IF NOT EXISTS app_user (
  id INT AUTO_INCREMENT PRIMARY KEY,
  username VARCHAR(32) NOT NULL UNIQUE,
  password VARCHAR(64) NOT NULL,      -- 教学可明文；正式项目请存哈希
  role VARCHAR(16) NOT NULL DEFAULT 'staff'
);
INSERT IGNORE INTO app_user (username, password, role) VALUES ('admin','123456','admin');
```

### 10.3 方案 A 能不能实现“注册页”？

**能，而且很自然**：注册页就是一个**从登录页打开的新对话框**。

```
logon 页面 → 点“注册”按钮 → registerdlg.exec()（模态）
           → 注册成功（写入 app_user）→ 回到 logon，自动填入刚注册的账号
```

要点：
- 给 logon.ui 加一个 `registerBtn` 按钮，槽里 `registerdlg dlg(this); dlg.exec();`；
- 注册对话框里做“两次密码一致/用户名不重复”的校验，成功后 `accept()`；
- 注册成功后回来，可以 `ui->userEdit->setText(刚注册的用户名)` 提升体验。

### 10.4 “演示时要切换用户”，必须换成方案 B 吗？

**不必**。真正的判据是：**登录页和主窗口要不要同时存在**。

| 需求 | 推荐做法 |
|------|---------|
| 启动时登录一次，进主窗口 | **方案 A**（`main.cpp` 里 `exec()`） |
| 运行中还要“切换用户 / 注销后重新登录”（演示常用） | **方案 A′：可重复弹的模态登录** —— 把 `logon` 当普通对话框，在主窗口里**再弹一次**（复用同一个类） |
| 登录页要和主窗口**同时存在**（页面栈嵌入登录、无模态叠加层） | 才需要**方案 B**（信号并存） |

**A′ 示例（把登录做成可复用对话框）**：先在主窗口加一个“切换用户”按钮，槽里：

```cpp
void MainWindow::onSwitchUser()
{
    logon dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        // 登录成功：更新当前用户显示、按 role 刷新界面/权限等
        //（不需要重建主窗口）
    }
}
```

> 也就是说：**方案 A 并不是“只能登录一次”**。你会发现 `logon` 类在 `main.cpp` 用一次、在主窗口里再用一次，这就完成了“注销→重新登录”。

### 10.5 实现细节：连库逻辑现在在主窗口里，怎么办？

现状：连库发生在 `MainWindow::initDatabase()`（读 ini → `DatabaseManager::connect()`，失败自动跳「数据库连接」页）。如果登录要查库校验，就要把“连库”提前到 `main.cpp`：

```cpp
int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("人脸识别考勤系统"));

    // ① 先连库（参数来自本机 db_config.ini；失败可弹一个“连接设置”对话框重试）
    QString err;
    if (!DatabaseManager::instance().connect(err)) {
        QMessageBox::warning(nullptr, QStringLiteral("数据库未连接"), err);
        return 0;   // 或：先进主窗口兜底，让用户到「数据库连接」页配置
    }

    // ② 登录校验（查 app_user 表）
    logon login;
    if (login.exec() != QDialog::Accepted)
        return 0;   // 取消/关闭 → 直接退出

    // ③ 进主窗口
    MainWindow w;
    w.show();
    return app.exec();
}
```

注意事项：
- `main.cpp` 需要 `#include "databasemanager.h"`、`#include "logon.h"`、`#include <QMessageBox>`；
- 主窗口里已有自动连库的逻辑会再连一次，一般无害；也可改成“已连接就不再重复连”；
- 若不想重构，过渡方案是：登录页先只做本地校验（不查库），权限在进主窗口后再处理——但不建议长期这样做。

### 10.6 一句话总结

> **MySQL 连接账号存在本机（因为要先连上才能读库）；业务登录账号存在库里（因为要先连库才能查）。** 顺序永远是：连库 → 登录 → 主窗口。注册页 = 从登录页再开一个对话框（方案 A 完全能胜任）；切换用户 = 再弹一次登录对话框（方案 A′），只有“登录页与主窗口要同时存在”时才需要方案 B。

---

## 最后一句心法

> **“界面是 .ui 的，名字是 objectName，接线在构造函数的 connect，干活在槽函数，槽函数声明在 .h、实现在 .cpp。”**
>
> 你能在界面上看到的一切控件，最后都能在代码里用 **`ui->它的objectName`** 访问到；
> 你点它之后发生的一切，最后都在 **mainwindow.cpp 的某个槽函数**里。记住这两条，就不会再“无从下手”。
