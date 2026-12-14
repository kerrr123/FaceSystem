QT       += core gui widgets

TARGET   = FaceSystem
TEMPLATE = app
# Qt 6 与 QXlsx(Excel 导出) 都要求 C++17 及以上
CONFIG   += c++17

# OpenCV(参考项目自带的 64 位 MinGW 4.5.2 构建，含 face 模块)
OPENCV_ROOT = $$PWD/third_party/opencv452

# 把 favicon.ico 嵌入 exe 文件本身（Windows 下 exe/任务栏图标）
RC_ICONS = res/images/favicon.ico

INCLUDEPATH += $$OPENCV_ROOT/include
# 源码统一放在 src/ 目录，跨文件 #include "xxx.h" 靠这一行
INCLUDEPATH += $$PWD/src

LIBS += -L$$OPENCV_ROOT/x64/mingw/lib \
    -lopencv_core452 \
    -lopencv_imgproc452 \
    -lopencv_imgcodecs452 \
    -lopencv_videoio452 \
    -lopencv_objdetect452 \
    -lopencv_ml452 \
    -lopencv_face452

# MySQL Server C API
INCLUDEPATH += $$quote(C:/Program Files/MySQL/MySQL Server 8.0/include)
LIBS += -L$$quote(C:/Program Files/MySQL/MySQL Server 8.0/lib) -llibmysql

# 输出到项目 bin 目录，运行所需 DLL 也放在该目录
DESTDIR     = $$PWD/bin
OBJECTS_DIR = build/obj
MOC_DIR     = build/moc
RCC_DIR     = build/rcc

SOURCES += \
    src/logon.cpp \
    src/changepwdialog.cpp \
    src/dblogindialog.cpp \
    src/main.cpp \
    src/mainwindow.cpp \
    src/cameraworker.cpp \
    src/databasemanager.cpp \
    src/databasemanageraccount.cpp \
    src/databasemanagerdata.cpp \
    src/databasemanagerleave.cpp \
    src/excelexporter.cpp \
    src/facerecognizer.cpp \
    src/passwordhasher.cpp \
    src/piechartwidget.cpp \
    src/statcard.cpp \
    src/theme.cpp

HEADERS += \
    src/logon.h \
    src/changepwdialog.h \
    src/dblogindialog.h \
    src/mainwindow.h \
    src/cameraworker.h \
    src/databasemanager.h \
    src/excelexporter.h \
    src/facerecognizer.h \
    src/passwordhasher.h \
    src/piechartwidget.h \
    src/session.h \
    src/statcard.h \
    src/theme.h

FORMS += \
    src/logon.ui \
    src/changepwdialog.ui \
    src/dblogindialog.ui \
    src/mainwindow.ui

RESOURCES += \
    res/images.qrc

# ====== QXlsx（Excel 导出 F05 必需，第三方库，源码内置在 third_party/QXlsx）======
include($$PWD/third_party/QXlsx/QXlsx.pri)
