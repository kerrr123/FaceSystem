#ifndef EXCELEXPORTER_H
#define EXCELEXPORTER_H

#include <QString>
#include <QVector>
#include <QDate>

#include "databasemanager.h"

// ============================================================================
//  ExcelExporter —— 考勤记录 / 统计报表导出为 .xlsx（F05，需求文档 6.3 导出格式）
//  技术实现：QXlsx（third_party/QXlsx，源码内置，随工程一起编译）
//  设计要点：
//    · 数据源 = 当前查询结果集（与界面表格完全一致，不重新查库，文档 6.5 第 2 条）；
//    · 表头区域 3 行（标题/导出信息/查询条件）+ 数据表头 1 行 + 数据行 + 汇总行；
//    · 样式：蓝色表头、隔行浅蓝、状态列绿/红底、全表细边框（文档 6.3.3）；
//    · 导出上限 500 条（与查询上限一致），文件被占用时给出文档指定文案。
// ============================================================================
namespace ExcelExporter {

// 导出考勤记录（管理员：全员列；普通用户：仅本人列）
// records      : 当前查询结果（按界面顺序）
// isAdmin      : true=管理员导出（序号/工号/姓名/部门/日期/打卡时间/状态）
//                false=普通用户导出（序号/日期/打卡时间/状态）
// operatorText : 导出人描述，如“管理员：admin”或“用户：张三(1101)”
// conditionText: 查询条件描述，如“查询范围：2026-09-09 全部员工”
// filePath     : 目标 .xlsx 路径
// error        : 失败原因（文件被占用时返回“文件被占用，请关闭后重试”）
bool exportAttendance(const QVector<AttendanceRecord> &records, bool isAdmin,
                      const QString &operatorText, const QString &conditionText,
                      const QString &filePath, QString &error);

// 导出考勤统计报表（管理员专属，需求文档 6.6）
// day/stat  : 统计日期与应到/实到/迟到/缺勤
// absent    : 当天缺勤人员明细
// exceptions : 当天请假与缺勤明细（每项带状态标记：请假粉底 / 缺勤红底）
bool exportDayStat(const QDate &day, const DayStat &stat,
                   const QVector<DayException> &exceptions, const QString &operatorText,
                   const QString &filePath, QString &error);

} // namespace ExcelExporter

#endif // EXCELEXPORTER_H
