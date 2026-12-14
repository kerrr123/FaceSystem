# ============================================================================
#  selftest.pro —— 验收自测程序（控制台），复用主工程的数据库与导出模块
#  构建：qmake selftest.pro && mingw32-make
#  产物：bin/SelfTest.exe（结果写到 bin/selftest_report.txt）
# ============================================================================
QT       += core gui
TEMPLATE = app
CONFIG   += console c++17
CONFIG   -= app_bundle
TARGET   = SelfTest

# 复用主工程源码（不在源码目录生成任何中间文件）
INCLUDEPATH += $$PWD/../src
SOURCES += \
    selftest.cpp \
    ../src/databasemanager.cpp \
    ../src/databasemanageraccount.cpp \
    ../src/databasemanagerdata.cpp \
    ../src/databasemanagerleave.cpp \
    ../src/passwordhasher.cpp \
    ../src/excelexporter.cpp

HEADERS += \
    ../src/databasemanager.h \
    ../src/excelexporter.h \
    ../src/passwordhasher.h

# MySQL Server C API（与主工程一致）
INCLUDEPATH += $$quote(C:/Program Files/MySQL/MySQL Server 8.0/include)
LIBS += -L$$quote(C:/Program Files/MySQL/MySQL Server 8.0/lib) -llibmysql

DESTDIR     = $$PWD/bin
OBJECTS_DIR = build/obj
MOC_DIR     = build/moc
RCC_DIR     = build/rcc

# QXlsx（Excel 导出）
include($$PWD/../third_party/QXlsx/QXlsx.pri)
