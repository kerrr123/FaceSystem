# FaceSystem 人脸识别考勤系统

基于 **Qt 6 + OpenCV 4.5.2（LBPH）+ MySQL 8.0 + QXlsx** 的 Windows 单机版人脸识别考勤系统。
支持三级权限（超级管理员 / 管理员 / 普通用户）、员工与人脸样本管理、摄像头人脸打卡、
考勤记录查询与 Excel 导出、请假申请与审批、考勤统计、管理员账户管理和演示数据/运行参数维护。

![考勤统计（含请假）](shots/21_stat_leave.png)

![请假申请](shots/25_leave_apply.png)

> 仓库中的截图、导出样例和测试数据均为演示数据（如 “张伟”“王芳”“李二”），不代表真实员工信息。

## 一、功能

| 编号 | 功能 | 说明 |
| --- | --- | --- |
| F01 | 角色登录 | 超级管理员 / 管理员 / 普通员工三级；管理员按账号登录，员工按工号登录 |
| F02 | 人脸打卡 | 摄像头抓帧 → Haar 检测 → LBPH 识别 → 写入考勤；重复打卡提示、迟到判定 |
| F03 | 员工管理（增强） | 录入 / 更新 / 删除员工、采集或导入人脸样本、重置密码；点列表行回填表单，工号不可改 |
| F04 | 考勤记录查询 | 管理员查全员，普通用户仅本人；按日期、工号、姓名、部门等筛选；含请假记录展示 |
| F05 | 导出 Excel | 基于 QXlsx 导出记录与统计报表，权限与查询一致；记录含请假行及汇总 |
| F06 | 考勤统计 | 应到 / 实到 / 迟到 / 请假 / 缺勤 五项指标、明细与环形图 |
| F07 | 修改密码 | 管理员与员工均可改密；首次登录的员工强制改密 |
| F08 | 管理员账户与三级权限 | 超级管理员管理管理员账户；按角色裁剪页签与能力，超级管理员账号不可删除 |
| F09 | 请假申请与审批 | 员工提交与撤回、管理员审批；单次 ≤30 天、区间不可重叠；已通过请假进入统计口径 |
| F10 | 演示数据与运行参数 | 一键生成 / 清理演示数据；在线修改员工初始密码默认值与标准上班时间并持久化 |

### 三级权限与页签

| 角色 | 可见页签 | 说明 |
| --- | --- | --- |
| 超级管理员 | 考勤打卡、员工管理、考勤记录、考勤统计、请假审批、注册管理员账户、修改密码 | 默认账号 `admin`；可增删管理员、重置管理员密码 |
| 管理员 | 考勤打卡、员工管理、考勤记录、考勤统计、请假审批、修改密码 | 不能管理管理员账户 |
| 普通用户 | 考勤打卡、请假申请、我的考勤记录、修改密码 | 记录与导出仅本人；无员工管理、统计、审批权限 |

权限在 `UserSession` 中集中定义，界面用 `setTabVisible` **加** `setTabEnabled` 双重裁剪；
数据层对查询、导出、管理员删除等再做一次校验。

### 核心业务规则

- **工号**：1~4 位纯数字；真实员工建议 4 位，演示数据为 1~2 位（`1~20`），便于清理时区分。
- **标准上班时间**：默认 `09:00:00`，可在员工管理页“演示与维护”中修改；
  **晚于**该时刻的打卡记为迟到，等于时刻不算迟到；修改结果持久化到 `app_setting`。
- **人脸识别**：Haar 检测 + LBPH；人脸统一缩放 100×100 并做直方图均衡化，
  置信距离阈值 75；训练标签为 `employee.id`。
- **密码**：`SHA-256(密码 + salt)`，每个账号独立 32 位随机盐；管理员与员工初始口令均可在
  “演示与维护”中调整员工默认初始密码（≥6 位）。
- **请假**：新申请 `status=0`，审批后 `1=已通过 / 2=已驳回`；只有已通过的请假计入统计；
  单次 ≤30 天（含首尾），与本人待审批/已通过的区间不可重叠；待审批的申请可撤回；
  同一申请只能审批一次（数据层 `AND status=0` 防重复）。
- **统计口径**：应到 = 当日已存在员工总数；实到 = 当日有打卡记录的去重人数；
  请假 = 当日已批准且未打卡的去重人数；缺勤 = 应到 − 实到 − 请假。
  请假期间又打卡的按实到计，不重复计数。
- **查询/导出上限**：500 条（`kQueryLimit`）。

## 二、技术栈

| 组件 | 版本 | 用途 |
| --- | --- | --- |
| C++ / Qt Widgets | Qt 6.11.2（MinGW 64-bit） | 桌面界面、事件循环、摄像头线程、QSettings |
| MinGW / GCC | 13.1 | 构建工具链 |
| OpenCV | 4.5.2（含 `opencv_face`） | Haar 人脸检测、LBPH 人脸识别 |
| MySQL | 8.0（C API `libmysql`） | 管理员/员工/人脸样本/考勤/请假/配置存储 |
| QXlsx | 随仓库内置源码 | 导出 `.xlsx` |
| Windows UIAutomation | 系统自带 | 界面自动化验收（测试用） |

## 三、系统架构

```mermaid
flowchart LR
    subgraph UI["界面层（Qt Widgets）"]
        L[登录窗口]
        C[改密对话框]
        M[主窗口：打卡/员工/记录/统计/请假/管理员/改密]
        D[数据库连接对话框]
    end
    subgraph BIZ["业务与领域层"]
        S[UserSession 权限判定]
        DBM[DatabaseManager<br/>连接/账号/业务/请假]
        P[PasswordHasher]
        F[FaceRecognizer LBPH]
        CW[CameraWorker 采集线程]
        E[ExcelExporter]
    end
    subgraph DATA["数据层"]
        MY[(MySQL 8.0<br/>face_attendance)]
    end
    L --> DBM
    L --> S
    M --> DBM
    M --> CW
    CW --> F
    M --> E
    E --> DBM
    DBM --> MY
```

- 界面层不直接写 SQL，所有数据库操作集中在 `DatabaseManager`（按连接/账号/业务/请假拆为 4 个 `.cpp`）。
- 摄像头采集在独立 `QThread`（`CameraWorker`）执行，抓帧与 Haar 检测在后台线程，
  通过 Qt 信号把带框画面与人脸裁剪图送回主线程做显示和识别。
- `DatabaseManager` 单例内部用 `QMutex` 保护 MySQL C API 连接，接口可跨线程调用。
- `UserSession` 把“角色 → 能力”集中在一处；`MainWindow::applyPermissions()` 据此裁剪页签。
- 统计环形图、指标卡为自绘组件（`PieChartWidget`、`StatCard`），主题色集中在 `Theme`。

更详细的设计见：

- [源码导览](docs/源码导览.md)：每个文件放什么、函数地图、反向索引；
- [链路分析](docs/链路分析.md)：18 条端到端链路与跨链路契约；
- [技术亮点讲解](docs/技术亮点讲解.md)：可复用的技术点与验证方式；
- [架构与数据库](docs/数据库设计.md)：表结构、口径与升级逻辑。

## 四、目录结构

```text
FaceSystem/
├─ FaceSystem.pro              qmake 工程（Qt / OpenCV / MySQL / QXlsx 路径与源码清单）
├─ db_config.example.ini       数据库连接配置示例
├─ LICENSE                     MIT
├─ README.md
├─ src/                        全部源码（33 个文件，含 4 个 .ui）
├─ res/                        图标、图片资源、QSS 主题
├─ third_party/QXlsx/          QXlsx 源码（MIT，保留其 LICENSE）
├─ docs/                       源码导览、链路分析、技术亮点、需求/验收相关文档
├─ tools/                      控制台自测（selftest）与 GUI 自动化脚本
├─ shots/                      验收截图（README 与验收记录引用）
├─ exports/                    Excel 导出样例
├─ NSIS/                       安装包脚本（仅文本脚本入库）
└─ 以下不入库，按需生成：
   bin/                        可执行文件与运行库
   build/                      构建产物
   third_party/opencv452/      OpenCV 二进制（自行准备）
   tools/bin/*.exe、*.xlsx     测试可执行文件与导出产物
   tools/build/、tools/pptx/   测试中间产物与 PPT 生成素材
   FaceSystem_Setup.exe        安装包
```

当前文档还保留一次性评审材料 `人脸识别考勤系统_项目评审.pptx` 与根目录下的需求/验收文档。

## 五、快速开始

### 1. 环境要求

以下是本项目验证通过的组合；**不同版本的 Qt / MinGW 混用容易报 DLL 入口点错误**：

| 组件 | 版本 |
| --- | --- |
| 操作系统 | Windows 10/11 x64 |
| Qt | 6.11.2 MinGW 64-bit |
| 工具链 | MinGW GCC 13.1 |
| OpenCV | 4.5.2，含 `opencv_face` 模块，MinGW 64 位构建 |
| MySQL | 8.0（需要 C API 头文件与 `libmysql.dll`） |
| QXlsx | 已随仓库放在 `third_party/QXlsx` |

> `FaceSystem.pro` 与 `tools/selftest.pro` 中保留了验证时的本机 MySQL 路径
> （`C:/Program Files/MySQL/MySQL Server 8.0`）。你的安装位置不同时请同步修改。
> 构建时还需要把 Qt 与 MinGW 的 `bin` 放入 `PATH`。

### 2. 准备 OpenCV

仓库不包含 OpenCV 二进制。请准备含 `opencv_face` 的 OpenCV 4.5.2 MinGW 64 位构建，放到
`third_party/opencv452/`，目录至少包含：

```text
third_party/opencv452/
├─ include/                          OpenCV 与 opencv2/face 头文件
├─ x64/mingw/lib/                    导入库（libopencv_core452.dll.a 等）
├─ x64/mingw/bin/                    OpenCV DLL
└─ etc/haarcascades/haarcascade_frontalface_alt2.xml
```

如放在其它位置，修改 `FaceSystem.pro` 中的 `OPENCV_ROOT`。获取方式见
[第三方依赖与许可](docs/第三方依赖与许可.md)。

### 3. 准备 MySQL

1. 安装 MySQL 8.0，确认 `include/` 与 `lib/libmysql.dll` 存在；
2. 修改 `FaceSystem.pro` 与 `tools/selftest.pro` 中的 MySQL 路径；
3. 建议创建专用账号（首次运行需建库建表权限）：

```sql
CREATE USER 'face_app'@'localhost' IDENTIFIED BY '换成强口令';
GRANT ALL PRIVILEGES ON face_attendance.* TO 'face_app'@'localhost';
GRANT ALL PRIVILEGES ON face_attendance_test.* TO 'face_app'@'localhost';
FLUSH PRIVILEGES;
```

4. 复制配置示例并填写真实连接参数（**UTF-8 无 BOM**）：

```powershell
New-Item -ItemType Directory -Force bin | Out-Null
Copy-Item db_config.example.ini bin\db_config.ini
```

也可以在程序首次启动时通过“数据库连接”对话框填写。程序连接后会创建 `face_attendance`
库和全部表，并对老库自动补列、补默认管理员/超管、补老员工默认密码、补齐运行参数默认值。

### 4. 编译

```powershell
$env:PATH = "<Qt>\bin;<MinGW>\bin;" + $env:PATH
New-Item -ItemType Directory -Force build\release | Out-Null
Set-Location build\release
qmake ..\..\FaceSystem.pro
mingw32-make -j8
```

产物位于 `bin\FaceSystem.exe`。`FaceSystem.pro` 已把中间产物放到 `build/`、
输出目录放到 `bin/`。每次增删源文件或修改 `.pro` 后要重新执行 `qmake`。

### 5. 部署

编译后还需要补齐运行库；以下步骤与验收环境的部署产物一致：

1. `windeployqt bin\FaceSystem.exe` 部署 Qt 运行库与插件；
2. 把 `libmysql.dll` 复制到 `bin\`；
3. 把 OpenCV 的 `opencv_core/imgproc/imgcodecs/videoio/objdetect/ml/face 452` 等 DLL
   （以及 `libjpeg`、`libpng`、`libtiff`、`libwebp`、`zlib` 等间接依赖）复制到 `bin\`；
4. 把 `third_party/opencv452/etc/haarcascades/haarcascade_frontalface_alt2.xml`
   复制到 `bin\data\`；
5. 把 Qt 的 `translations\qtbase_zh_CN.qm` 复制到 `bin\translations\`（让标准按钮显示中文）；
6. 确认 `bin\db_config.ini` 存在（UTF-8 无 BOM）。

`FaceSystem_Setup.exe` 是此前用 NSIS 构建的安装包，不入库；需要时可按 `NSIS/Untitled02.nsi`
自行打包（脚本内为早期绝对路径，需按本机调整）。

### 6. 运行与初始账号

```powershell
cd bin
.\FaceSystem.exe
```

| 角色 | 账号 | 初始密码 | 说明 |
| --- | --- | --- | --- |
| 超级管理员 | `admin` | `admin123` | 首次启动且 `admin` 表为空时自动创建，`is_super=1` |
| 管理员 | 在“注册管理员账户”创建 | 创建时设置（≥6 位） | 验收演示账号 `manager01 / manager123`（可在界面删除） |
| 普通员工 | 1~4 位工号 | 默认 `123456`（可在“演示与维护”修改） | 管理员录入员工时写入；首次登录强制改密 |

**这些是演示用默认口令，正式使用前必须修改。**

## 六、测试与验收

最近一次验收（2026-09-15，详见 [验收记录](人脸识别考勤系统_验收记录.md)）：

| 测试 | 结果 |
| --- | --- |
| 控制台自测 `tools/selftest.cpp` | **114 项通过 / 0 失败**（原有 67 + F08 9 + F09 17 + F10 21） |
| 原有需求 F01~F07、T01~T33 | 全部通过（摄像头实拍环节用判定/落库逻辑替代验证） |
| 扩展 F03 增强 / F08 / F09 / F10 | 全部通过 |
| GUI 自动化 | `tools/ui_action.ps1` 等脚本驱动真实界面，截图见 `shots/` |
| 主程序 Release 构建 | 通过，无警告级错误 |

控制台自测（使用独立测试库 `face_attendance_test`，运行前重建、结束即删除，不影响正式库）：

```powershell
$env:PATH = "<Qt>\bin;<MinGW>\bin;<MySQL>\lib;" + $env:PATH
Set-Location tools
qmake selftest.pro
mingw32-make -j8
.\bin\SelfTest.exe
```

运行结果写入 `tools\bin\selftest_report.txt`（仓库内保留最近一次报告）。

> 界面自动化脚本 `tools/ui_action.ps1`、`ui_dump.ps1`、`ui_select_row.ps1`、`ui_shot.ps1`
> 依赖 Windows UIAutomation，按 `-ProcessId` / `-Target` 参数驱动当前运行的
> `FaceSystem.exe`；具体用法见脚本头部注释与 [验收记录](人脸识别考勤系统_验收记录.md)。

## 七、文档索引

| 文档 | 内容 |
| --- | --- |
| [需求文档](人脸识别考勤系统_需求文档.md) | 原始需求 F01~F07、权限、数据库设计、验收用例 T01~T33 |
| [验收记录](人脸识别考勤系统_验收记录.md) | 原有与扩展验收的逐条结果、截图索引、导出样例 |
| [源码导览](docs/源码导览.md) | 33 个源文件职责、`mainwindow.cpp` 函数地图、反向索引 |
| [链路分析](docs/链路分析.md) | 18 条端到端链路与跨链路契约 |
| [技术亮点讲解](docs/技术亮点讲解.md) | 环形图、历史口径、演示数据、请假闭环、运行参数等设计 |
| [数据库设计](docs/数据库设计.md) | 六张表的字段/索引、老库升级、统计口径、备份与隐私 |
| [第三方依赖与许可](docs/第三方依赖与许可.md) | Qt / OpenCV / QXlsx / MySQL 的来源与许可证 |
| [改动说明](docs/改动说明-性别司龄与迟到缺勤.md) | 后续需求变更说明 |
| [Qt 界面修改指南](docs/Qt界面交互从哪改起-初学者方法指南.md) | 开发笔记（非运行必需） |
| [项目评审 PPT](人脸识别考勤系统_项目评审.pptx) | 一次性评审材料（二进制） |

## 八、已知限制

- 仅支持 Windows x64 桌面端；构建配置与安装脚本含 Windows 路径，界面测试依赖 UIAutomation。
- 人脸识别为经典 Haar + LBPH 方案，对光照、遮挡、侧脸和年龄变化敏感，
  不具备活体检测/防照片攻击能力；阈值（75）是基于本机数据的经验值。
- 密码使用一次 SHA-256 加盐哈希，未使用慢哈希（bcrypt/Argon2），适合本机演示场景。
- 考勤规则只有一个可配置的标准上班时间；未实现班次、节假日调休、加班；
  请假一次为单个连续区间，单次 ≤30 天。
- 单机单进程、单个 MySQL 连接（互斥保护）；不支持多终端并发部署。
- 查询/导出单次上限 500 条；大数据量需分页或分批。
- 首次运行需要建库权限；生产环境应按 [数据库设计](docs/数据库设计.md) 创建最小权限账号。

## 九、安全与隐私

- 请勿把真实的 `db_config.ini`、`备份.sql` 或员工人脸/考勤数据提交到公开仓库。
- 人脸样本与员工个人信息属于敏感数据，实际部署需遵守所在地个人信息保护法规，
  取得授权、限制访问范围，并做好备份加密与访问审计。
- 仓库里的 `tools/seed_acceptance.sql`、`exports/` 与 `shots/` 仅用于演示/验收，
  数据为测试构造（登录口令为演示默认值），不要直接用于生产库。
- 升级或迁移到生产环境前，至少应：修改所有默认口令、使用最小权限数据库账号、
  关闭演示数据、评估慢哈希与活体检测方案。

## 十、许可证

本项目代码采用 [MIT License](LICENSE)。第三方组件遵循各自许可证，详见
[第三方依赖与许可](docs/第三方依赖与许可.md)。
