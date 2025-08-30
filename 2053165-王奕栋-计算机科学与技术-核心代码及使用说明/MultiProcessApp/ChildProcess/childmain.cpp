#include "childwindow.h"
#include "childmainwindow.h"
#include <QApplication>
#include <QDebug>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    // 获取进程ID参数
    int processId = 0;
    int serverPort = 45678; // 默认端口

    if (argc > 1) {
        processId = QString(argv[1]).toInt();
    }

    if (argc > 2) {
        serverPort = QString(argv[2]).toInt();
    }

    qDebug() << "Starting child process with ID:" << processId << "on port:" << serverPort;

    // 创建并显示子窗口
    ChildWindow *childWindow = new ChildWindow(processId, serverPort);
    childWindow->show();

    // 创建并显示 MainWindow
    MainWindow *mainWindow = new MainWindow();
    mainWindow->show();

    // **重要**：连接两个窗口，使 ChildWindow 能够控制 MainWindow 的视频播放
    childWindow->setMainWindowInstance(mainWindow);
    qDebug() << "Connected ChildWindow to MainWindow for video control";

    // 可选：设置窗口位置，避免重叠
    // ChildWindow 在前，MainWindow 在后
    QRect childGeometry = childWindow->geometry();
    mainWindow->move(childGeometry.x() + childGeometry.width() + 10, childGeometry.y());

    return app.exec();
}
