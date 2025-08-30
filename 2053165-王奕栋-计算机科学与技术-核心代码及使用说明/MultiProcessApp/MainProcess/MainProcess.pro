QT += core gui network multimedia multimediawidgets

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

TARGET = MainProcess
TEMPLATE = app

CONFIG += c++11

unix:!macx {
    INCLUDEPATH += /usr/include/x86_64-linux-gnu
    LIBS += -L/usr/lib/x86_64-linux-gnu -lavcodec -lavformat -lavutil -lswscale -lswresample
}


# 源文件
SOURCES += \
    main.cpp \
    mainwindow.cpp \
    videodecoder.cpp \
    videoencoder.cpp \
    videowidget.cpp

# 头文件
HEADERS += \
    mainwindow.h \
    videodecoder.h \
    videoencoder.h \
    videowidget.h \
    videoprotocol.h

# 目标文件存放目录
DESTDIR = ../bin
OBJECTS_DIR = ../build/MainProcess/obj
MOC_DIR = ../build/MainProcess/moc
RCC_DIR = ../build/MainProcess/rcc
UI_DIR = ../build/MainProcess/ui

DISTFILES +=

FORMS +=
