// ============================================================================
//  excelexporter.cpp —— 使用 QXlsx 生成 .xlsx 文件（F05 考勤导出）
//  需求文档 6.3.2（内容结构）、6.3.3（样式要求）、6.4（导出流程）、6.6（统计报表）
// ============================================================================
#include "excelexporter.h"

#include <QColor>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>

#include "xlsxdocument.h"

namespace {

// ---- 样式常量（与需求文档 6.3.3 一一对应，请假为扩展状态）----
const char *const kHeaderBg   = "#4472C4";   // 表头蓝底
const char *const kStripeBg   = "#D9E1F2";   // 数据行隔行浅蓝
const char *const kNormalBg   = "#C6EFCE";   // 状态列“正常”绿底
const char *const kLateBg     = "#FFC7CE";   // 状态列“迟到”红底
const char *const kLeaveBg    = "#F8C8DC";   // 状态列“请假”粉底（与界面粉色语义一致）
const char *const kAbsentBg   = "#FFC7CE";   // 状态列“缺勤”红底（与迟到同色系）
const char *const kInfoColor  = "#666666";   // 信息行灰字

// 字体统一使用微软雅黑，确保 Excel 中的中文观感一致
QString excelFont() { return QStringLiteral("Microsoft YaHei"); }

// 标题行格式：加粗 16 号、居中
QXlsx::Format titleFormat()
{
    QXlsx::Format f;
    f.setFontName(excelFont());
    f.setFontBold(true);
    f.setFontSize(16);
    f.setHorizontalAlignment(QXlsx::Format::AlignHCenter);
    f.setVerticalAlignment(QXlsx::Format::AlignVCenter);
    return f;
}

// 信息行格式：灰色 10 号、居中
QXlsx::Format infoFormat()
{
    QXlsx::Format f;
    f.setFontName(excelFont());
    f.setFontSize(10);
    f.setFontColor(QColor(kInfoColor));
    f.setHorizontalAlignment(QXlsx::Format::AlignHCenter);
    f.setVerticalAlignment(QXlsx::Format::AlignVCenter);
    return f;
}

// 表头行格式：加粗、白字、蓝底、居中、细边框
QXlsx::Format headerFormat()
{
    QXlsx::Format f;
    f.setFontName(excelFont());
    f.setFontBold(true);
    f.setFontSize(11);
    f.setFontColor(QColor(Qt::white));
    f.setPatternBackgroundColor(QColor(kHeaderBg));
    f.setHorizontalAlignment(QXlsx::Format::AlignHCenter);
    f.setVerticalAlignment(QXlsx::Format::AlignVCenter);
    f.setBorderStyle(QXlsx::Format::BorderThin);
    return f;
}

// 数据行格式：11 号、细边框；stripe=true 时使用隔行浅蓝底
QXlsx::Format dataFormat(bool stripe)
{
    QXlsx::Format f;
    f.setFontName(excelFont());
    f.setFontSize(11);
    f.setVerticalAlignment(QXlsx::Format::AlignVCenter);
    f.setBorderStyle(QXlsx::Format::BorderThin);
    if (stripe)
        f.setPatternBackgroundColor(QColor(kStripeBg));
    return f;
}

// 汇总行格式：加粗 11 号
QXlsx::Format summaryFormat()
{
    QXlsx::Format f;
    f.setFontName(excelFont());
    f.setFontBold(true);
    f.setFontSize(11);
    f.setHorizontalAlignment(QXlsx::Format::AlignHCenter);
    f.setVerticalAlignment(QXlsx::Format::AlignVCenter);
    return f;
}

// 文件占用检测：目标文件已存在且无法以读写方式打开，说明被 Excel 等程序独占
bool fileIsWritable(const QString &filePath, QString &error)
{
    if (!QFile::exists(filePath))
        return true;
    QFile probe(filePath);
    if (!probe.open(QIODevice::ReadWrite)) {
        error = QStringLiteral("文件被占用，请关闭后重试");
        return false;
    }
    probe.close();
    return true;
}

} // namespace

// ==================== 考勤记录导出（F05）====================
bool ExcelExporter::exportAttendance(const QVector<AttendanceRecord> &records, bool isAdmin,
                                     const QString &operatorText, const QString &conditionText,
                                     const QString &filePath, QString &error)
{
    error.clear();

    // ① 可写性检查（对应验收用例 T26：文件被占用）
    if (filePath.isEmpty()) {
        error = QStringLiteral("未指定保存路径");
        return false;
    }
    if (!fileIsWritable(filePath, error))
        return false;

    // ② 建立工作簿并设置工作表名（QXlsx 默认工作表名为 Sheet1）
    QXlsx::Document xlsx;
    xlsx.renameSheet(QStringLiteral("Sheet1"), QStringLiteral("考勤记录"));

    // 列数：管理员 7 列（序号/工号/姓名/部门/日期/打卡时间/状态），普通用户 4 列
    const int cols = isAdmin ? 7 : 4;

    // ③ 表头区域（第 1~3 行）
    const QXlsx::Format titleFmt = titleFormat();
    xlsx.mergeCells(QXlsx::CellRange(1, 1, 1, cols), titleFmt);
    xlsx.write(1, 1, QStringLiteral("人脸识别考勤系统 — 考勤记录"), titleFmt);
    xlsx.setRowHeight(1, 30);

    const QXlsx::Format infoFmt = infoFormat();
    xlsx.mergeCells(QXlsx::CellRange(2, 1, 2, cols), infoFmt);
    xlsx.write(2, 1,
               QStringLiteral("导出人：%1  导出时间：%2")
                   .arg(operatorText,
                        QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))),
               infoFmt);

    xlsx.mergeCells(QXlsx::CellRange(3, 1, 3, cols), infoFmt);
    xlsx.write(3, 1, conditionText, infoFmt);

    // ④ 数据表头（第 4 行）
    const QXlsx::Format headFmt = headerFormat();
    QStringList headers;
    if (isAdmin)
        headers << QStringLiteral("序号") << QStringLiteral("工号") << QStringLiteral("姓名")
                << QStringLiteral("部门") << QStringLiteral("日期") << QStringLiteral("打卡时间")
                << QStringLiteral("状态");
    else
        headers << QStringLiteral("序号") << QStringLiteral("日期") << QStringLiteral("打卡时间")
                << QStringLiteral("状态");
    for (int c = 0; c < headers.size(); ++c)
        xlsx.write(4, c + 1, headers.at(c), headFmt);

    // ⑤ 数据行（第 5 行起）：正常/迟到/请假分别统计，供汇总行使用
    //    注意：请假行不参与迟到判定，也不能并入"正常"，否则汇总口径失真
    int normalCount = 0, lateCount = 0, leaveCount = 0;
    int row = 5;
    for (int i = 0; i < records.size(); ++i, ++row) {
        const AttendanceRecord &r = records.at(i);
        const bool stripe = (i % 2 == 1);              // 隔行浅蓝（文档 6.3.3）
        const QXlsx::Format fmt = dataFormat(stripe);
        const QString dateText = r.checkTime.isValid()
                                     ? r.checkTime.date().toString(QStringLiteral("yyyy-MM-dd"))
                                     : QString();
        const QString timeText = r.checkTime.isValid()
                                     ? r.checkTime.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                                     : QString();
        const QString statusText = r.statusText();
        if (r.isLeave) ++leaveCount;
        else if (r.isLate) ++lateCount;
        else ++normalCount;

        int col = 1;
        xlsx.write(row, col++, i + 1, fmt);            // 序号从 1 递增
        if (isAdmin) {
            xlsx.write(row, col++, r.empNo, fmt);
            xlsx.write(row, col++, r.name, fmt);
            xlsx.write(row, col++, r.department, fmt);
        }
        xlsx.write(row, col++, dateText, fmt);
        xlsx.write(row, col++, timeText, fmt);

        // 状态列单独着色：正常绿底、迟到红底、请假粉底
        QXlsx::Format statusFmt = fmt;
        statusFmt.setPatternBackgroundColor(
            QColor(r.isLeave ? kLeaveBg : (r.isLate ? kLateBg : kNormalBg)));
        statusFmt.setHorizontalAlignment(QXlsx::Format::AlignHCenter);
        xlsx.write(row, col, statusText, statusFmt);
    }

    // ⑥ 汇总行（数据行末尾 + 1 行）：存在请假记录时追加"请假"口径，与界面提示保持一致
    const QXlsx::Format sumFmt = summaryFormat();
    QString summary = QStringLiteral("共 %1 条记录，正常 %2 条，迟到 %3 条")
                          .arg(records.size()).arg(normalCount).arg(lateCount);
    if (leaveCount > 0)
        summary += QStringLiteral("，请假 %1 条").arg(leaveCount);
    xlsx.mergeCells(QXlsx::CellRange(row, 1, row, cols), sumFmt);
    xlsx.write(row, 1, summary, sumFmt);

    // ⑦ 列宽（预设合理固定宽度，避免中文列宽过窄）
    int col = 1;
    xlsx.setColumnWidth(col++, 6);    // 序号
    if (isAdmin) {
        xlsx.setColumnWidth(col++, 10);   // 工号
        xlsx.setColumnWidth(col++, 12);   // 姓名
        xlsx.setColumnWidth(col++, 16);   // 部门
    }
    xlsx.setColumnWidth(col++, 14);   // 日期
    xlsx.setColumnWidth(col++, 22);   // 打卡时间
    xlsx.setColumnWidth(col, 10);     // 状态

    // ⑧ 保存
    if (!xlsx.saveAs(filePath)) {
        error = QStringLiteral("文件写入失败（路径不可写或磁盘空间不足）");
        return false;
    }
    return true;
}

// ==================== 统计报表导出（管理员专属，文档 6.6 + 请假扩展）====================
bool ExcelExporter::exportDayStat(const QDate &day, const DayStat &stat,
                                  const QVector<DayException> &exceptions,
                                  const QString &operatorText,
                                  const QString &filePath, QString &error)
{
    error.clear();

    if (filePath.isEmpty()) {
        error = QStringLiteral("未指定保存路径");
        return false;
    }
    if (!fileIsWritable(filePath, error))
        return false;

    QXlsx::Document xlsx;
    xlsx.renameSheet(QStringLiteral("Sheet1"), QStringLiteral("考勤统计"));

    // ① 标题行
    const QXlsx::Format titleFmt = titleFormat();
    xlsx.mergeCells(QXlsx::CellRange(1, 1, 1, 4), titleFmt);
    xlsx.write(1, 1,
               QStringLiteral("考勤统计报表 — %1")
                   .arg(day.toString(QStringLiteral("yyyy-MM-dd"))),
               titleFmt);
    xlsx.setRowHeight(1, 30);

    // ② 导出信息行
    const QXlsx::Format infoFmt = infoFormat();
    xlsx.mergeCells(QXlsx::CellRange(2, 1, 2, 4), infoFmt);
    xlsx.write(2, 1,
               QStringLiteral("导出人：%1  导出时间：%2")
                   .arg(operatorText,
                        QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))),
               infoFmt);

    // ③ 指标区（应到 / 实到 / 迟到 / 请假 / 缺勤）
    const QXlsx::Format headFmt = headerFormat();
    xlsx.write(3, 1, QStringLiteral("统计指标"), headFmt);
    xlsx.write(3, 2, QStringLiteral("人数"), headFmt);

    struct Item { const char *name; int value; };
    const Item items[5] = {
        { "应到人数", stat.expected },
        { "实到人数", stat.present },
        { "迟到人数", stat.late },
        { "请假人数", stat.onLeave },
        { "缺勤人数", stat.absent },
    };
    int row = 4;
    for (const Item &it : items) {
        const QXlsx::Format fmt = dataFormat((row - 4) % 2 == 1);
        xlsx.write(row, 1, QString::fromUtf8(it.name), fmt);
        xlsx.write(row, 2, it.value, fmt);
        ++row;
    }

    // ④ 请假 / 缺勤明细（工号 / 姓名 / 部门 / 状态）
    ++row;   // 空一行
    const QXlsx::Format detailTitle = titleFormat();
    xlsx.mergeCells(QXlsx::CellRange(row, 1, row, 4), detailTitle);
    xlsx.write(row, 1, QStringLiteral("请假与缺勤明细"), detailTitle);
    ++row;

    xlsx.write(row, 1, QStringLiteral("工号"), headFmt);
    xlsx.write(row, 2, QStringLiteral("姓名"), headFmt);
    xlsx.write(row, 3, QStringLiteral("部门"), headFmt);
    xlsx.write(row, 4, QStringLiteral("状态"), headFmt);
    ++row;

    for (int i = 0; i < exceptions.size(); ++i, ++row) {
        const DayException &ex = exceptions.at(i);
        const QXlsx::Format fmt = dataFormat(i % 2 == 1);
        xlsx.write(row, 1, ex.emp.empNo, fmt);
        xlsx.write(row, 2, ex.emp.name, fmt);
        xlsx.write(row, 3, ex.emp.department, fmt);
        // 状态列单独着色：请假粉底 / 缺勤红底（与界面语义色一致）
        QXlsx::Format statusFmt = fmt;
        statusFmt.setPatternBackgroundColor(
            QColor(ex.isLeave ? kLeaveBg : kAbsentBg));
        statusFmt.setHorizontalAlignment(QXlsx::Format::AlignHCenter);
        xlsx.write(row, 4, ex.statusText(), statusFmt);
    }
    if (exceptions.isEmpty()) {
        const QXlsx::Format fmt = dataFormat(false);
        xlsx.write(row, 1, QStringLiteral("（当天无请假与缺勤）"), fmt);
        xlsx.mergeCells(QXlsx::CellRange(row, 1, row, 4), fmt);
    }

    // ⑤ 列宽
    xlsx.setColumnWidth(1, 14);
    xlsx.setColumnWidth(2, 14);
    xlsx.setColumnWidth(3, 18);
    xlsx.setColumnWidth(4, 10);

    if (!xlsx.saveAs(filePath)) {
        error = QStringLiteral("文件写入失败（路径不可写或磁盘空间不足）");
        return false;
    }
    return true;
}
