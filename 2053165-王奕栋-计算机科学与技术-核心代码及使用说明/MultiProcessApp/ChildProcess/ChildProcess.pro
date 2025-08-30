QT += core gui network multimedia multimediawidgets

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

TARGET = ChildProcess
TEMPLATE = app

CONFIG += c++11

unix:!macx {
    INCLUDEPATH += /usr/include/x86_64-linux-gnu
    LIBS += -L/usr/lib/x86_64-linux-gnu -lavcodec -lavformat -lavutil -lswscale -lswresample
}

# 源文件
SOURCES += \
    childmain.cpp \
    childmainwindow.cpp \
    childwindow.cpp \
    livestreamplayer.cpp \
    noticeinfo.cpp \
    stationinfo.cpp \
    topbar.cpp \
    traininfo.cpp \
    videodecoder.cpp \
    videowidget.cpp

# 头文件
HEADERS += \
    childmainwindow.h \
    childwindow.h \
    livestreamplayer.h \
    noticeinfo.h \
    stationinfo.h \
    topbar.h \
    traininfo.h \
    videodecoder.h \
    videoprotocol.h \
    videowidget.h

FORMS += \
    childmainwindow.ui

# 目标文件存放目录
DESTDIR = ../bin
OBJECTS_DIR = ../build/ChildProcess/obj
MOC_DIR = ../build/ChildProcess/moc
RCC_DIR = ../build/ChildProcess/rcc
UI_DIR = ../build/ChildProcess/ui

RESOURCES += \
    resources.qrc
