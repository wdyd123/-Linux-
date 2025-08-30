#include "mainwindow.h"
#include <QApplication>
#include <QFile>
#include <QDateTime>
#include <QMessageBox>

void messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    QString txt;
    switch (type) {
    case QtDebugMsg: txt = QString("Debug: %1").arg(msg); break;
    case QtInfoMsg: txt = QString("Info: %1").arg(msg); break;
    case QtWarningMsg: txt = QString("Warning: %1").arg(msg); break;
    case QtCriticalMsg: txt = QString("Critical: %1").arg(msg); break;
    case QtFatalMsg: txt = QString("Fatal: %1").arg(msg); break;
    }

    QFile outFile("crash.log");
    outFile.open(QIODevice::WriteOnly | QIODevice::Append);
    QTextStream ts(&outFile);
    ts << QDateTime::currentDateTime().toString() << " - " << txt << endl;

    if (type == QtFatalMsg) {
        QMessageBox::critical(nullptr, "Fatal Error", msg);
        abort();
    }
}

int main(int argc, char *argv[])
{
    qInstallMessageHandler(messageHandler);
    QApplication app(argc, argv);

    MainWindow mainWindow;
    mainWindow.show();

    return app.exec();
}
