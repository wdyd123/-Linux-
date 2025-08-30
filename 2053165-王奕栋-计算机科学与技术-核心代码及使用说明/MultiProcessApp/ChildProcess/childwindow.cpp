#include "childwindow.h"
#include "videodecoder.h"
#include "videowidget.h"
#include "videoprotocol.h"
#include "childmainwindow.h"
#include <QDateTime>
#include <QProcessEnvironment>
#include <QSplitter>
#include <QMessageBox>
#include <QHostAddress>
#include <QEventLoop>
#include <QStandardPaths>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <fstream>

ChildWindow::ChildWindow(int id, int serverPort, QWidget *parent)
    : QMainWindow(parent),
      processId(id),
      elapsedSeconds(0),
      serverPort(serverPort),
      isConnected(false),
      isReceivingVideo(false),
      isPlayingVideo(false),
      isStandbyMode(false),
      isBeingReplaced(false),
      originalProcessId(id),
      videoDecoder(nullptr),
      videoWidget(nullptr),
      totalChunks(0),
      receivedChunks(0),
      expectedFileSize(0),
      receivedFileSize(0),
      currentState(STATE_WAITING_MESSAGE),
      expectedVideoDataSize(0),
      expectedLiveFrameSize(0),
      videoDataReceived(0),
      liveFrameReceived(0),
      currentVideoChunk(-1),
      mainWindowInstance(nullptr)
{
    // 检查是否是备机模式
    if (id == 0) {
        isStandbyMode = true;
        setWindowTitle("备机进程窗口 (待命中)");
    } else {
        setWindowTitle(QString("子进程窗口 - %1").arg(id));
    }

    resize(800, 600);
    QTimer *lifecycleTimer = new QTimer(this);
    connect(lifecycleTimer, &QTimer::timeout, this, &ChildWindow::protectProcessLifecycle);
    lifecycleTimer->start(1000); // 每秒检查一次
    // 计算窗口位置，让每个子进程窗口错开显示
    int x = (id % 5) * 50 + 100;
    int y = (id / 5) * 50 + 100;
    move(x, y);

    // 创建中央部件
    centralWidget = new QWidget(this);
    setCentralWidget(centralWidget);

    // 创建主布局
    mainLayout = new QVBoxLayout(centralWidget);

    // 创建顶部信息区域
    setupInfoArea();

    // 设置通信UI
    setupCommunicationUI();

    // 设置视频组件
    setupVideoComponents();

    // 创建视频存储目录
    setupVideoStorage();

    timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &ChildWindow::updateTime);
    timer->start(1000);

    heartbeatTimer = new QTimer(this);
    connect(heartbeatTimer, &QTimer::timeout, this, [this]() {
        sendHeartbeat();
        monitorConnectionState(); // 监控连接状态
    });
    heartbeatTimer->start(3000);

    // 设置TCP客户端
    setupTcpClient();

    QTimer::singleShot(800, this, &ChildWindow::connectToServer);
}

void ChildWindow::safeCleanup()
{
    logMessage("开始安全清理资源...");

    // 停止所有定时器
    if (timer && timer->isActive()) {
        timer->stop();
        logMessage("已停止主定时器");
    }

    if (heartbeatTimer && heartbeatTimer->isActive()) {
        heartbeatTimer->stop();
        logMessage("已停止心跳定时器");
    }

    // 关闭视频文件
    if (isReceivingVideo && currentVideoFile.isOpen()) {
        currentVideoFile.close();
        isReceivingVideo = false;
        logMessage("已关闭视频文件");
    }

    // 断开网络连接
    if (socket && socket->state() != QAbstractSocket::UnconnectedState) {
        socket->disconnectFromHost();
        if (!socket->waitForDisconnected(2000)) {
            socket->abort();
        }
        logMessage("已断开网络连接");
    }

    logMessage("资源清理完成");
}

ChildWindow::~ChildWindow()
{
    // 使用安全清理方法
    safeCleanup();

    // 清理视频资源
    if (videoDecoder) {
        videoDecoder->deleteLater();
        videoDecoder = nullptr;
    }

    if (videoWidget) {
        videoWidget->deleteLater();
        videoWidget = nullptr;
    }
}

void ChildWindow::setupVideoStorage()
{
    // 创建进程专用的视频存储目录
    QString documentsPath = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    videoStorageDir = QDir(documentsPath).absoluteFilePath(QString("ProcessVideos/Process_%1").arg(processId));

    QDir().mkpath(videoStorageDir);

    // 加载已有的视频文件列表
    loadVideoFileList();
}

void ChildWindow::loadVideoFileList()
{
    QDir dir(videoStorageDir);
    QStringList filters;
    filters << "*.mp4" << "*.avi" << "*.mkv" << "*.mov" << "*.wmv";

    QStringList files = dir.entryList(filters, QDir::Files, QDir::Time);

    videoFileList.clear();
    for (const QString &file : files) {
        VideoFileInfo info;
        info.fileName = file;
        info.filePath = dir.absoluteFilePath(file);
        info.fileSize = QFileInfo(info.filePath).size();
        info.createdTime = QFileInfo(info.filePath).birthTime();
        videoFileList.append(info);
    }

    updateVideoFileListUI();
    sendVideoFileListToMain();
}

void ChildWindow::updateVideoFileListUI()
{
    videoFileListWidget->clear();

    for (const VideoFileInfo &info : videoFileList) {
        QString displayText = QString("%1 (%2 MB) - %3")
                .arg(info.fileName)
                .arg(info.fileSize / (1024 * 1024))
                .arg(info.createdTime.toString("yyyy-MM-dd hh:mm"));

        QListWidgetItem *item = new QListWidgetItem(displayText);
        item->setData(Qt::UserRole, info.filePath);
        videoFileListWidget->addItem(item);
    }
}

void ChildWindow::sendVideoFileListToMain()
{
    if (!isConnected) return;

    QJsonObject message;
    message["type"] = "VIDEO_FILE_LIST";
    message["processId"] = processId;

    QJsonArray fileArray;
    for (const VideoFileInfo &info : videoFileList) {
        QJsonObject fileObj;
        fileObj["fileName"] = info.fileName;
        fileObj["filePath"] = info.filePath;
        fileObj["fileSize"] = static_cast<qint64>(info.fileSize);
        fileObj["createdTime"] = info.createdTime.toString(Qt::ISODate);
        fileArray.append(fileObj);
    }
    message["files"] = fileArray;

    QJsonDocument doc(message);
    socket->write(doc.toJson(QJsonDocument::Compact) + "\n");

    logMessage("发送视频文件列表到主进程", true);
}

void ChildWindow::setupInfoArea()
{
    QGroupBox *infoGroupBox = new QGroupBox("进程信息", this);
    QGridLayout *infoLayout = new QGridLayout(infoGroupBox);

    // 创建标签显示进程ID
    idLabel = new QLabel(QString("进程ID: %1").arg(processId), this);
    if (isStandbyMode) {
        idLabel->setText("进程ID: 0 (备机模式)");
        idLabel->setStyleSheet("color: blue; font-weight: bold;");
    }

    // 创建标签显示当前时间
    timeLabel = new QLabel("运行时间: 0 秒", this);

    // 创建标签显示连接状态
    connectionStatusLabel = new QLabel("连接状态: 未连接", this);
    connectionStatusLabel->setStyleSheet("color: red;");

    // 创建关闭按钮
    closeButton = new QPushButton("关闭窗口", this);
    connect(closeButton, &QPushButton::clicked, this, &ChildWindow::closeWindow);

    // 添加到信息布局
    infoLayout->addWidget(idLabel, 0, 0);
    infoLayout->addWidget(timeLabel, 0, 1);
    infoLayout->addWidget(connectionStatusLabel, 1, 0);
    infoLayout->addWidget(closeButton, 1, 1);

    // 添加到主布局
    mainLayout->addWidget(infoGroupBox);
}

void ChildWindow::setupTcpClient()
{
    socket = new QTcpSocket(this);

    // 连接信号槽
    connect(socket, &QTcpSocket::connected, this, &ChildWindow::onConnected);
    connect(socket, &QTcpSocket::disconnected, this, &ChildWindow::onDisconnected);
    connect(socket, QOverload<QAbstractSocket::SocketError>::of(&QAbstractSocket::error),
            this, &ChildWindow::onSocketError);
    connect(socket, &QTcpSocket::readyRead, this, &ChildWindow::onReadyRead);
}

void ChildWindow::setupCommunicationUI()
{
    // 创建通信日志组
    QGroupBox *logGroupBox = new QGroupBox("通信日志", this);
    QVBoxLayout *logLayout = new QVBoxLayout(logGroupBox);

    messageLog = new QTextEdit(this);
    messageLog->setReadOnly(true);
    logLayout->addWidget(messageLog);

    // 创建消息发送组
    QGroupBox *sendGroupBox = new QGroupBox("发送消息", this);
    QVBoxLayout *sendLayout = new QVBoxLayout(sendGroupBox);

    messageInput = new QLineEdit(this);

    QHBoxLayout *buttonLayout = new QHBoxLayout();
    sendButton = new QPushButton("发送消息", this);
    statusButton = new QPushButton("发送状态更新", this);

    connect(sendButton, &QPushButton::clicked, this, &ChildWindow::sendMessage);
    connect(statusButton, &QPushButton::clicked, this, &ChildWindow::sendStatusUpdate);

    buttonLayout->addWidget(sendButton);
    buttonLayout->addWidget(statusButton);

    sendLayout->addWidget(messageInput);
    sendLayout->addLayout(buttonLayout);

    // 创建垂直分割器，包含日志和发送区域
    QSplitter *splitter = new QSplitter(Qt::Vertical, this);
    splitter->addWidget(logGroupBox);
    splitter->addWidget(sendGroupBox);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);

    // 添加到主布局
    mainLayout->addWidget(splitter, 1);
}

void ChildWindow::setupVideoComponents()
{
    // 创建视频组
    QGroupBox *videoGroupBox = new QGroupBox("视频管理", this);
    QVBoxLayout *videoLayout = new QVBoxLayout(videoGroupBox);

    // 创建选项卡
    videoTabWidget = new QTabWidget(this);

    // 视频存储标签页
    setupVideoStorageTab();

    // 直播播放标签页
    setupLiveStreamTab();

    videoTabWidget->addTab(videoStorageWidget, "视频存储");
    videoTabWidget->addTab(liveStreamWidget, "直播播放");

    videoLayout->addWidget(videoTabWidget);
    mainLayout->addWidget(videoGroupBox);
}

void ChildWindow::setupVideoStorageTab()
{
    videoStorageWidget = new QWidget();
    QVBoxLayout *storageLayout = new QVBoxLayout(videoStorageWidget);

    // 存储状态显示
    storageStatusLabel = new QLabel("存储目录: " + videoStorageDir, this);
    storageStatusLabel->setWordWrap(true);
    storageLayout->addWidget(storageStatusLabel);

    // 当前接收状态
    receivingStatusLabel = new QLabel("接收状态: 空闲", this);
    storageLayout->addWidget(receivingStatusLabel);

    // 视频文件列表
    QLabel *fileListLabel = new QLabel("已存储的视频文件:", this);
    storageLayout->addWidget(fileListLabel);

    videoFileListWidget = new QListWidget(this);
    videoFileListWidget->setMaximumHeight(150);
    storageLayout->addWidget(videoFileListWidget);

    // 文件操作按钮
    QHBoxLayout *fileButtonLayout = new QHBoxLayout();

    refreshFileListButton = new QPushButton("刷新列表", this);
    deleteSelectedFileButton = new QPushButton("删除选中", this);
    openStorageDirButton = new QPushButton("打开目录", this);

    connect(refreshFileListButton, &QPushButton::clicked, this, &ChildWindow::loadVideoFileList);
    connect(deleteSelectedFileButton, &QPushButton::clicked, this, &ChildWindow::deleteSelectedVideoFile);
    connect(openStorageDirButton, &QPushButton::clicked, this, &ChildWindow::openStorageDirectory);

    fileButtonLayout->addWidget(refreshFileListButton);
    fileButtonLayout->addWidget(deleteSelectedFileButton);
    fileButtonLayout->addWidget(openStorageDirButton);
    fileButtonLayout->addStretch();

    storageLayout->addLayout(fileButtonLayout);
}

void ChildWindow::setupLiveStreamTab()
{
    liveStreamWidget = new QWidget();
    QVBoxLayout *liveLayout = new QVBoxLayout(liveStreamWidget);

    // 直播控制
    QHBoxLayout *liveControlLayout = new QHBoxLayout();

    playLiveButton = new QPushButton("播放直播", this);
    stopLiveButton = new QPushButton("停止直播", this);
    stopLiveButton->setEnabled(false);

    connect(playLiveButton, &QPushButton::clicked, this, &ChildWindow::playLiveStream);
    connect(stopLiveButton, &QPushButton::clicked, this, &ChildWindow::stopLiveStream);

    liveControlLayout->addWidget(playLiveButton);
    liveControlLayout->addWidget(stopLiveButton);
    liveControlLayout->addStretch();

    liveLayout->addLayout(liveControlLayout);

    // 初始化视频解码器和显示控件
    videoDecoder = new VideoDecoder(this);
    if (!videoDecoder->initialize()) {
        logMessage("警告: 视频解码器初始化失败");
    } else {
        logMessage("视频解码器初始化成功");
    }

    connect(videoDecoder, &VideoDecoder::frameDecoded, this, &ChildWindow::onVideoFrameDecoded);
    connect(videoDecoder, &VideoDecoder::error, this, [this](const QString &error) {
        logMessage(QString("视频解码错误: %1").arg(error));
    });

    // 创建视频显示控件
    videoWidget = new VideoWidget(this);
    videoWidget->setVideoTitle("直播流显示");
    videoWidget->setControlsVisible(false);
    videoWidget->setMinimumSize(400, 300);

    liveLayout->addWidget(videoWidget);

    // 直播状态显示
    liveStatusLabel = new QLabel("直播状态: 未连接", this);
    liveLayout->addWidget(liveStatusLabel);
}

void ChildWindow::deleteSelectedVideoFile()
{
    QListWidgetItem *currentItem = videoFileListWidget->currentItem();
    if (!currentItem) {
        QMessageBox::warning(this, "警告", "请先选择要删除的文件");
        return;
    }

    QString filePath = currentItem->data(Qt::UserRole).toString();
    QString fileName = QFileInfo(filePath).fileName();

    int ret = QMessageBox::question(this, "确认删除",
                                    QString("确定要删除文件 %1 吗？").arg(fileName),
                                    QMessageBox::Yes | QMessageBox::No);

    if (ret == QMessageBox::Yes) {
        if (QFile::remove(filePath)) {
            logMessage(QString("已删除文件: %1").arg(fileName));
            loadVideoFileList(); // 重新加载文件列表
        } else {
            QMessageBox::warning(this, "错误", "删除文件失败");
        }
    }
}

void ChildWindow::openStorageDirectory()
{
    QString url = QString("file:///%1").arg(videoStorageDir);
    QDesktopServices::openUrl(QUrl(url));
}

void ChildWindow::playLiveStream()
{
    if (!isConnected) {
        QMessageBox::warning(this, "警告", "未连接到服务器，无法播放直播");
        return;
    }

    QString request = QString("LIVE_STREAM_REQUEST:%1").arg(processId);
    socket->write(request.toUtf8());
    logMessage("请求直播流", true);
}

void ChildWindow::stopLiveStream()
{
    if (!isConnected) {
        return;
    }

    QString stopRequest = QString("LIVE_STREAM_STOP:%1").arg(processId);
    socket->write(stopRequest.toUtf8());
    logMessage("停止直播流请求", true);

    isPlayingVideo = false;
    playLiveButton->setEnabled(true);
    stopLiveButton->setEnabled(false);
    liveStatusLabel->setText("直播状态: 已停止");
}

void ChildWindow::closeWindow()
{
    logMessage("开始关闭窗口流程...");

    // 发送关闭通知给主进程
    if (isConnected && socket && socket->state() == QAbstractSocket::ConnectedState) {
        QString closeNotification = QString("CLOSE:%1:正常关闭\n").arg(processId);
        qint64 bytesWritten = socket->write(closeNotification.toUtf8());
        socket->flush();

        if (bytesWritten > 0) {
            logMessage("发送关闭通知到主进程", true);
        } else {
            logMessage("关闭通知发送失败");
        }

        // 等待确认或超时
        QEventLoop loop;
        QTimer::singleShot(1000, &loop, &QEventLoop::quit);
        loop.exec();
    }

    // 执行安全清理
    safeCleanup();

    logMessage("窗口即将关闭...");
    close();
}

void ChildWindow::updateTime()
{
    elapsedSeconds++;
    timeLabel->setText(QString("运行时间: %1 秒").arg(elapsedSeconds));

    if (isConnected && elapsedSeconds % 10 == 0 && !isBeingReplaced) {
        sendStatusUpdate();
    }

    if (!isConnected && elapsedSeconds % 5 == 0 && !isBeingReplaced) {
        connectToServer();
    }
}

void ChildWindow::protectProcessLifecycle()
{
    //  关键：确保进程在替换后不会意外退出
    if (isBeingReplaced) {
        logMessage("进程正在替换中，暂停生命周期检查");
        return;
    }

    // 检查是否有退出条件被意外触发
    if (!isStandbyMode && processId > 0) {
        // 这是一个正常的工作进程，应该继续运行
        static int lifecycleCheckCount = 0;
        lifecycleCheckCount++;

        if (lifecycleCheckCount % 30 == 0) { // 每30秒检查一次
            logMessage(QString("生命周期检查: 进程ID:%1 正常运行").arg(processId));
        }
    }
}

void ChildWindow::connectToServer()
{
    if (socket->state() != QAbstractSocket::UnconnectedState) {
        return;
    }

    logMessage("尝试连接到主进程服务器...");
    socket->connectToHost(QHostAddress::LocalHost, serverPort);
}

void ChildWindow::onConnected()
{
    isConnected = true;
    connectionStatusLabel->setText("连接状态: 已连接");
    connectionStatusLabel->setStyleSheet("color: green;");

    logMessage("已连接到主进程服务器");

    //  修复：延迟发送ID注册，确保连接稳定
    QTimer::singleShot(200, this, [this]() {
        if (socket && socket->state() == QAbstractSocket::ConnectedState) {
            if (isStandbyMode) {
                socket->write("ID:standby\n");
                logMessage("已注册为备机进程");
            } else {
                QString idMessage = QString("ID:%1\n").arg(processId);
                socket->write(idMessage.toUtf8());
                logMessage(QString("已注册进程ID: %1").arg(processId));
            }
            socket->flush();
        }
    });

    //  修复：连接成功后延迟发送视频文件列表
    QTimer::singleShot(1500, this, [this]() {
        if (isConnected && !isStandbyMode) {
            sendVideoFileListToMain();
        }
    });
}

void ChildWindow::onDisconnected()
{
    isConnected = false;
    connectionStatusLabel->setText("连接状态: 已断开");
    connectionStatusLabel->setStyleSheet("color: red;");

    logMessage("与主进程服务器的连接已断开");

    //  修复：断开连接后的状态重置
    if (isBeingReplaced) {
        logMessage("警告: 在替换过程中连接断开");
        isBeingReplaced = false;
    }

    //  修复：自动重连机制（除非是正常关闭）
    if (!isBeingReplaced) {
        QTimer::singleShot(3000, this, [this]() {
            if (!isConnected) {
                logMessage("尝试重新连接到主进程服务器...");
                connectToServer();
            }
        });
    }
}
void ChildWindow::onSocketError(QAbstractSocket::SocketError socketError)
{
    logMessage(QString("套接字错误: %1").arg(socket->errorString()));
}

void ChildWindow::onReadyRead()
{
    dataBuffer.append(socket->readAll());

    while (!dataBuffer.isEmpty()) {
        bool shouldContinue = false;

        switch (currentState) {
        case STATE_WAITING_MESSAGE:
            shouldContinue = processWaitingMessage();
            break;

        case STATE_RECEIVING_VIDEO_DATA:
            shouldContinue = processVideoDataState();
            break;

        case STATE_RECEIVING_LIVE_FRAME:
            shouldContinue = processLiveFrameState();
            break;
        }

        if (!shouldContinue) {
            break;
        }
    }

    // 防止缓冲区过大
    if (dataBuffer.size() > 50 * 1024 * 1024) { // 50MB限制
        logMessage("缓冲区过大，重置连接状态");
        resetReceiveState();
        dataBuffer.clear();
    }
}

bool ChildWindow::processWaitingMessage()
{
    // 优先检查视频文件数据协议头
    int videoHeaderPos = dataBuffer.indexOf("VIDEO_FILE_DATA:");
    if (videoHeaderPos >= 0) {
        // 移除协议头之前的垃圾数据
        if (videoHeaderPos > 0) {
            logMessage(QString("发现并移除 %1 字节的垃圾数据").arg(videoHeaderPos));
            dataBuffer.remove(0, videoHeaderPos);
        }
        return parseVideoFileHeader();
    }

    // 检查直播帧协议头
    int liveHeaderPos = dataBuffer.indexOf("LIVE_FRAME:");
    if (liveHeaderPos >= 0) {
        if (liveHeaderPos > 0) {
            dataBuffer.remove(0, liveHeaderPos);
        }
        return parseLiveFrameHeader();
    }

    // 检查JSON消息
    if (dataBuffer.startsWith("{")) {
        return parseJsonMessage();
    }

    // 处理其他文本消息
    return parseTextMessage();
}

// 解析视频文件协议头
bool ChildWindow::parseVideoFileHeader()
{
    // 查找完整的协议头: VIDEO_FILE_DATA:chunk:size:
    QByteArray header;
    int dataStartPos = -1;

    // 找到第三个冒号的位置
    int colonCount = 0;
    for (int i = 0; i < dataBuffer.size(); ++i) {
        if (dataBuffer[i] == ':') {
            colonCount++;
            if (colonCount == 3) {
                dataStartPos = i + 1;
                header = dataBuffer.left(dataStartPos);
                break;
            }
        }
    }

    if (dataStartPos == -1) {
        // 协议头不完整，等待更多数据
        return false;
    }

    // 解析协议头
    QString headerStr = QString::fromUtf8(header);
    QStringList parts = headerStr.split(':');

    if (parts.size() < 3 || parts[0] != "VIDEO_FILE_DATA") {
        logMessage("无效的视频文件协议头");
        dataBuffer.remove(0, dataStartPos);
        return true;
    }

    bool ok1, ok2;
    int chunkNumber = parts[1].toInt(&ok1);
    int dataSize = parts[2].toInt(&ok2);

    if (!ok1 || !ok2 || dataSize <= 0 || dataSize > 10 * 1024 * 1024) { // 10MB限制
        logMessage(QString("协议头数据无效: chunk=%1, size=%2").arg(parts[1]).arg(parts[2]));
        dataBuffer.remove(0, dataStartPos);
        return true;
    }

    // 设置接收状态
    currentState = STATE_RECEIVING_VIDEO_DATA;
    expectedVideoDataSize = dataSize;
    videoDataReceived = 0;
    currentVideoChunk = chunkNumber;

    // 移除协议头
    dataBuffer.remove(0, dataStartPos);

    logMessage(QString("开始接收视频块 %1，大小 %2 字节").arg(chunkNumber).arg(dataSize));
    receivedChunks++;
    return true;
}

// 处理视频数据接收状态
bool ChildWindow::processVideoDataState()
{
    int remainingData = expectedVideoDataSize - videoDataReceived;
    int availableData = dataBuffer.size();
    int dataToRead = qMin(remainingData, availableData);

    if (dataToRead <= 0) {
        return false; // 等待更多数据
    }

    // 提取视频数据
    QByteArray videoChunk = dataBuffer.left(dataToRead);

    // 写入文件
    if (isReceivingVideo && currentVideoFile.isOpen()) {
        qint64 bytesWritten = currentVideoFile.write(videoChunk);
        if (bytesWritten != dataToRead) {
            logMessage(QString("写入文件失败: 期望 %1，实际 %2").arg(dataToRead).arg(bytesWritten));
            resetReceiveState();
            return false;
        }

        receivedFileSize += bytesWritten;
        videoDataReceived += bytesWritten;

        // 更新进度
        double progress = (double)receivedFileSize / expectedFileSize * 100.0;
        receivingStatusLabel->setText(QString("正在接收: %1 (%.1f%%)").arg(currentReceivingFileName).arg(progress));
    } else {
        logMessage("未在接收文件状态，丢弃视频数据");
        videoDataReceived += dataToRead; // 仍然要标记为已接收，避免状态混乱
    }

    // 移除已处理的数据
    dataBuffer.remove(0, dataToRead);

    // 检查是否接收完成
    if (videoDataReceived >= expectedVideoDataSize) {
        logMessage(QString("视频块 %1 接收完成").arg(currentVideoChunk));
        resetReceiveState();
    }

    return true;
}

// 解析直播帧协议头（类似视频文件）
bool ChildWindow::parseLiveFrameHeader()
{
    // 查找: LIVE_FRAME:size:
    int colonCount = 0;
    int dataStartPos = -1;

    for (int i = 0; i < dataBuffer.size(); ++i) {
        if (dataBuffer[i] == ':') {
            colonCount++;
            if (colonCount == 2) {
                dataStartPos = i + 1;
                break;
            }
        }
    }

    if (dataStartPos == -1) {
        return false; // 协议头不完整
    }

    QString headerStr = QString::fromUtf8(dataBuffer.left(dataStartPos));
    QStringList parts = headerStr.split(':');

    if (parts.size() < 2 || parts[0] != "LIVE_FRAME") {
        logMessage("无效的直播帧协议头");
        dataBuffer.remove(0, dataStartPos);
        return true;
    }

    bool ok;
    int frameSize = parts[1].toInt(&ok);

    if (!ok || frameSize <= 0 || frameSize > 5 * 1024 * 1024) { // 5MB限制
        logMessage(QString("直播帧大小无效: %1").arg(parts[1]));
        dataBuffer.remove(0, dataStartPos);
        return true;
    }

    // 设置接收状态
    currentState = STATE_RECEIVING_LIVE_FRAME;
    expectedLiveFrameSize = frameSize;
    liveFrameReceived = 0;

    dataBuffer.remove(0, dataStartPos);
    return true;
}

// 处理直播帧接收状态
bool ChildWindow::processLiveFrameState()
{
    int remainingData = expectedLiveFrameSize - liveFrameReceived;
    int availableData = dataBuffer.size();
    int dataToRead = qMin(remainingData, availableData);

    if (dataToRead <= 0) {
        return false;
    }

    QByteArray frameData = dataBuffer.left(dataToRead);

    // 累积帧数据
    if (liveFrameReceived == 0) {
        currentLiveFrameBuffer.clear();
        currentLiveFrameBuffer.reserve(expectedLiveFrameSize);
    }

    currentLiveFrameBuffer.append(frameData);
    liveFrameReceived += dataToRead;
    dataBuffer.remove(0, dataToRead);

    // 如果帧接收完成，进行解码显示
    if (liveFrameReceived >= expectedLiveFrameSize) {
        if (isPlayingVideo && videoDecoder) {
            // 解码并在videoWidget中显示
            if (videoDecoder->decodeFrame(currentLiveFrameBuffer)) {
                // onVideoFrameDecoded会被自动调用来更新显示
            }
        }

        currentLiveFrameBuffer.clear();
        resetReceiveState();
    }

    return true;
}
// 解析JSON消息
bool ChildWindow::parseJsonMessage()
{
    int jsonEnd = findJsonMessageEnd();
    if (jsonEnd == -1) {
        return false; // JSON不完整
    }

    QByteArray jsonData = dataBuffer.left(jsonEnd + 1);
    QString jsonString = QString::fromUtf8(jsonData);

    // 处理JSON（这里可以添加具体的JSON处理逻辑）
    logMessage("收到JSON消息");

    dataBuffer.remove(0, jsonEnd + 1);
    return true;
}

// 解析文本消息
bool ChildWindow::parseTextMessage()
{
    // 查找换行符
    int newlinePos = dataBuffer.indexOf('\n');
    if (newlinePos == -1) {
        // 检查是否有已知的消息类型
        if (dataBuffer.size() > 1024) { // 如果缓冲区太大但没有换行符，可能是垃圾数据
            logMessage("检测到可能的垃圾数据，清理缓冲区");
            dataBuffer.clear();
            resetReceiveState();
            return false;
        }
        return false; // 等待更多数据
    }

    QByteArray messageData = dataBuffer.left(newlinePos);
    QString message = QString::fromUtf8(messageData).trimmed();

    if (!message.isEmpty()) {
        // 只处理明确的文本消息类型，避免处理二进制数据
        // 使用 videoprotocol.h 中定义的常量
        if (message.startsWith(VIDEO_FILE_TRANSFER_START) ||     // "VIDEO_FILE_TRANSFER_START:"
                message.startsWith(VIDEO_FILE_TRANSFER_END) ||   // "VIDEO_FILE_TRANSFER_END:"
                message.startsWith("VIDEO_FILE_TRANSFER_STOP:") || // 注意：这个在 videoprotocol.h 中没有定义
                message.startsWith(LIVE_STREAM_START) ||         // "LIVE_STREAM_START:"
                message.startsWith(LIVE_STREAM_STOP) ||          // "LIVE_STREAM_STOP:"
                message.startsWith(MSG_REPLACE) ||               // "REPLACE:"
                message.startsWith(MSG_REPLACE_ACK) ||           // "REPLACE_ACK:"
                message.startsWith(MSG_REPLACE_FAIL) ||          // "REPLACE_FAIL:"
                message.startsWith(MSG_CONTENT) ||               // "MSG:"
                message.startsWith(MSG_CMD) ||                   // "CMD:"
                message.startsWith(MSG_CLOSE) ||                 // "CLOSE:"
                message.startsWith(MSG_CLOSE_ACK) ||             // "CLOSE_ACK:"
                message.startsWith(MSG_HEARTBEAT) ||             // "HEARTBEAT:"
                message.startsWith(MSG_ID) ||                    // "ID:"
                message.startsWith(LIVE_STREAM_REQUEST) ||       // "LIVE_STREAM_REQUEST:"
                message.startsWith(PLAY_VIDEO_FILE) ||           // "PLAY_VIDEO_FILE:"
                message.startsWith(DELETE_VIDEO_FILE) ||         // "DELETE_VIDEO_FILE:"
                message.startsWith(REQUEST_VIDEO_FILE_LIST) ||         // "DELETE_VIDEO_FILE:"
                message.startsWith(VIDEO_CONTROL)
                ) {   // "REQUEST_VIDEO_FILE_LIST:"

            handleSingleTextMessage(message);
        } else {
            // 未知消息类型，记录但不处理
            logMessage(QString("收到未知消息类型: %1").arg(message.left(50)));
        }
    }

    dataBuffer.remove(0, newlinePos + 1);
    return true;
}





// 重置接收状态
void ChildWindow::resetReceiveState()
{
    currentState = STATE_WAITING_MESSAGE;
    expectedVideoDataSize = 0;
    expectedLiveFrameSize = 0;
    videoDataReceived = 0;
    liveFrameReceived = 0;
    currentVideoChunk = -1;
}

// JSON消息结束检测（保持原来的实现）
int ChildWindow::findJsonMessageEnd()
{
    int braceCount = 0;
    bool inString = false;
    bool escapeNext = false;

    for (int i = 0; i < dataBuffer.size(); ++i) {
        char c = dataBuffer[i];

        if (escapeNext) {
            escapeNext = false;
            continue;
        }

        if (c == '\\') {
            escapeNext = true;
            continue;
        }

        if (c == '"') {
            inString = !inString;
            continue;
        }

        if (!inString) {
            if (c == '{') {
                braceCount++;
            } else if (c == '}') {
                braceCount--;
                if (braceCount == 0) {
                    return i;
                }
            }
        }
    }

    return -1;
}


//消息处理函数
void ChildWindow::handleSingleTextMessage(const QString &message)
{
    if (message.isEmpty()) {
        return;
    }

    // 处理视频控制命令
    if (message.startsWith("VIDEO_CONTROL:")) {
        QString content = message.mid(14);
        QStringList parts = content.split(":");
        QString command = parts[0];
        QString parameter = parts.size() > 1 ? parts[1] : "";
        logMessage(QString("处理视频控制命令: %1 %2").arg(command).arg(parameter));
        handleVideoControlCommand(command, parameter);
        return;
    }

    // 处理直播开始命令 - 重要修改
    if (message.startsWith("LIVE_STREAM_START")) {  // 注意改为 |
        QStringList parts = message.split("|");      // 改用 | 分割
        if (parts.size() >= 2) {
            QString streamUrl = parts[1];
            int width = parts.size() > 2 ? parts[2].toInt() : 640;
            int height = parts.size() > 3 ? parts[3].toInt() : 480;
            int fps = parts.size() > 4 ? parts[4].toInt() : 30;

            isPlayingVideo = true;
            playLiveButton->setEnabled(false);
            stopLiveButton->setEnabled(true);
            liveStatusLabel->setText(QString("直播状态: 正在播放 (%1x%2 %3fps)").arg(width).arg(height).arg(fps));

            logMessage(QString("接收到直播流URL: %1 [%2x%3 %4fps]").arg(streamUrl).arg(width).arg(height).arg(fps));

            // 关键：通知MainWindow开始播放这个RTSP流
            if (mainWindowInstance) {
                notifyMainWindowStartLiveStream(streamUrl);
            } else {
                logMessage("警告: MainWindow实例不可用");
            }
        } else {
            logMessage("错误: 直播开始命令格式不正确");
        }
        return;
    }

    if (message.startsWith("LIVE_STREAM_STOP:")) {
        isPlayingVideo = false;
        playLiveButton->setEnabled(true);
        stopLiveButton->setEnabled(false);
        liveStatusLabel->setText("直播状态: 已停止");
        logMessage("直播流已停止");

        // 通知MainWindow停止播放
        if (mainWindowInstance) {
            notifyMainWindowStopLiveStream();
        }
        return;
    }

    // 处理视频控制命令
    if (message.startsWith("VIDEO_CONTROL:")) {
        qDebug() << "Detected VIDEO_CONTROL message";
        QString content = message.mid(14); // "VIDEO_CONTROL:".length() = 14
        QStringList parts = content.split(":");

        QString command = parts[0];
        QString parameter = parts.size() > 1 ? parts[1] : "";

        qDebug() << "Command:" << command << "Parameter:" << parameter;
        logMessage(QString("处理视频控制命令: %1 %2").arg(command).arg(parameter));

        handleVideoControlCommand(command, parameter);
        return; // 重要：处理完后立即返回
    }

    if (message.startsWith("PLAY_VIDEO_FILE:")) {
        QString filePath = message.mid(16);
        logMessage(QString("收到播放视频命令: %1").arg(QFileInfo(filePath).fileName()));

        // 通知 MainWindow 播放指定视频
        if (mainWindowInstance) {
            mainWindowInstance->setCurrentVideoFile(filePath);
            mainWindowInstance->playVideo();
        } else {
            logMessage("警告: MainWindow实例不可用");
        }
        return;
    }
    // 处理备机替换消息
    if (message.startsWith(MSG_REPLACE)) {
        QString content = message.mid(MSG_REPLACE.length());
        QStringList parts = content.split(":");
        if (parts.size() >= 1) {
            int newProcessId = parts[0].toInt();
            logMessage(QString("收到替换请求: 替换进程ID %1").arg(newProcessId));
            handleReplaceRequest(newProcessId);
        }
        return;
    }

    // 处理替换确认消息
    if (message.startsWith("REPLACE_ACK:")) {
        logMessage(QString("收到替换确认消息: %1").arg(message));
        return;
    }

    // 处理直播相关消息
    if (message.startsWith("LIVE_STREAM_START:")) {
        isPlayingVideo = true;
        playLiveButton->setEnabled(false);
        stopLiveButton->setEnabled(true);
        liveStatusLabel->setText("直播状态: 正在播放");
        logMessage("开始接收直播流");
        return;
    }

    if (message.startsWith("LIVE_STREAM_STOP:")) {
        isPlayingVideo = false;
        playLiveButton->setEnabled(true);
        stopLiveButton->setEnabled(false);
        liveStatusLabel->setText("直播状态: 已停止");
        logMessage("直播流已停止");
        return;
    }

    // 处理视频文件传输开始
    if (message.startsWith("VIDEO_FILE_TRANSFER_START:")) {
        QStringList parts = message.split(":");
        if (parts.size() >= 4) {
            currentReceivingFileName = parts[1];
            expectedFileSize = parts[2].toLongLong();
            totalChunks = parts[3].toInt();
            receivedFileSize = 0;
            receivedChunks = 0;

            QString filePath = QDir(videoStorageDir).absoluteFilePath(currentReceivingFileName);
            currentVideoFile.setFileName(filePath);

            if (currentVideoFile.open(QIODevice::WriteOnly)) {
                isReceivingVideo = true;
                receivingStatusLabel->setText(QString("正在接收: %1").arg(currentReceivingFileName));
                logMessage(QString("开始接收视频文件: %1 (大小: %2 字节, 总块数: %3)")
                           .arg(currentReceivingFileName).arg(expectedFileSize).arg(totalChunks));
            } else {
                logMessage("无法创建视频文件!");
            }
        }
        return;
    }

    // 处理视频文件传输结束
    if (message.startsWith("VIDEO_FILE_TRANSFER_END:")) {
        if (isReceivingVideo && currentVideoFile.isOpen()) {
            currentVideoFile.close();
            isReceivingVideo = false;
            receivingStatusLabel->setText("接收状态: 空闲");

            if (receivedFileSize == expectedFileSize) {
                logMessage(QString("视频文件接收完成: %1 (共 %2 块)").arg(currentReceivingFileName).arg(receivedChunks));
                loadVideoFileList();
                receivedChunks=0;
            } else {
                logMessage(QString("文件传输不完整: 期望 %1 字节，实际接收 %2 字节")
                           .arg(expectedFileSize).arg(receivedFileSize));
                QFile::remove(currentVideoFile.fileName());
            }
        }
        return;
    }

    // 处理视频文件传输停止
    if (message.startsWith("VIDEO_FILE_TRANSFER_STOP:")) {
        if (isReceivingVideo && currentVideoFile.isOpen()) {
            currentVideoFile.close();
            isReceivingVideo = false;
            receivingStatusLabel->setText("接收状态: 已停止");
            logMessage("文件传输已被停止");
            QFile::remove(currentVideoFile.fileName());
        }
        return;
    }

    // 处理播放视频文件命令
    if (message.startsWith("PLAY_VIDEO_FILE:")) {
        QString filePath = message.mid(16);
        logMessage(QString("收到播放视频命令: %1").arg(QFileInfo(filePath).fileName()));

        // 通知 MainWindow 播放指定视频
        if (mainWindowInstance) {
            mainWindowInstance->setCurrentVideoFile(filePath);
            mainWindowInstance->playVideo();
        }
        return;
    }

    // 处理删除视频文件命令
    if (message.startsWith("DELETE_VIDEO_FILE:")) {
        QString filePath = message.mid(18);
        QString fileName = QFileInfo(filePath).fileName();

        if (QFile::remove(filePath)) {
            logMessage(QString("已删除视频文件: %1").arg(fileName));
            loadVideoFileList(); // 刷新文件列表
        } else {
            logMessage(QString("删除视频文件失败: %1").arg(fileName));
        }
        return;
    }

    // 处理请求视频文件列表
    if (message.startsWith("REQUEST_VIDEO_FILE_LIST:")) {
        loadVideoFileList();
        sendVideoFileListToMain();
        logMessage("已刷新并发送视频文件列表");
        return;
    }

    // 处理其他消息类型
    if (message.startsWith(MSG_CONTENT)) {
        QString content = message.mid(4);
        logMessage(QString("收到消息: %1").arg(content));
    } else if (message.startsWith(MSG_CMD)) {
        QString command = message.mid(4);
        logMessage(QString("收到命令: %1").arg(command));

        if (command == "exit") {
            logMessage("收到退出命令，即将关闭窗口...");
            QTimer::singleShot(2000, this, &ChildWindow::closeWindow);
        }
    } else if (message.startsWith(MSG_CLOSE_ACK)) {
        QString content = message.mid(MSG_CLOSE_ACK.length());
        logMessage(QString("收到关闭确认: %1").arg(content));
    } else {
        logMessage(QString("收到未知类型消息: %1").arg(message));
    }
}


void ChildWindow::notifyMainWindowStartLiveStream(const QString &streamUrl)
{
    if (!mainWindowInstance) {
        logMessage("警告: MainWindow实例不可用，无法启动直播播放");
        return;
    }

    try {
        logMessage(QString("通知MainWindow播放直播流: %1").arg(streamUrl));

        // 调用MainWindow的方法来启动直播播放
        mainWindowInstance->startLiveStreamPlayback(streamUrl);

        logMessage("MainWindow直播播放启动成功");
    }
    catch (const std::exception& e) {
        logMessage(QString("启动直播播放异常: %1").arg(e.what()));
    }
    catch (...) {
        logMessage("启动直播播放发生未知异常");
    }
}

// 添加新的方法来通知MainWindow停止直播流
void ChildWindow::notifyMainWindowStopLiveStream()
{
    if (!mainWindowInstance) {
        logMessage("警告: MainWindow实例不可用，无法停止直播播放");
        return;
    }

    try {
        logMessage("通知MainWindow停止直播播放");

        // 调用MainWindow的方法来停止直播播放
        mainWindowInstance->stopLiveStreamPlayback();

        logMessage("MainWindow直播播放停止成功");
    }
    catch (const std::exception& e) {
        logMessage(QString("停止直播播放异常: %1").arg(e.what()));
    }
    catch (...) {
        logMessage("停止直播播放发生未知异常");
    }
}

//  设置 MainWindow 实例
void ChildWindow::setMainWindowInstance(MainWindow *instance)
{
    mainWindowInstance = instance;
    logMessage("MainWindow instance set for video control");
}

//  处理视频控制命令
void ChildWindow::handleVideoControlCommand(const QString &command, const QString &parameter)
{
    logMessage(QString("开始处理视频控制命令: %1, 参数: %2").arg(command).arg(parameter));

    if (!mainWindowInstance) {
        logMessage("错误: MainWindow实例为空，无法执行视频控制");
        return;
    }

    logMessage(QString("MainWindow实例可用，执行命令: %1").arg(command));

    try {
        if (command == "PLAY") {
            if (!parameter.isEmpty()) {
                logMessage(QString("设置播放文件: %1").arg(parameter));
                mainWindowInstance->setCurrentVideoFile(parameter);
            }
            logMessage("执行播放命令");
            mainWindowInstance->playVideo();
            logMessage("播放命令执行完成");
        }
        else if (command == "PAUSE") {
            logMessage("执行暂停命令");
            mainWindowInstance->pauseVideo();
            logMessage("暂停命令执行完成");
        }
        else if (command == "STOP") {
            logMessage("执行停止命令");
            mainWindowInstance->stopVideo();
            logMessage("停止命令执行完成");
        }
        else if (command == "RESUME") {
            logMessage("执行恢复命令");
            mainWindowInstance->resumeVideo();
            logMessage("恢复命令执行完成");
        }
        else if (command == "NEXT") {
            logMessage("执行下一个视频命令");
            mainWindowInstance->nextVideo();
            mainWindowInstance->playVideo();
            logMessage("下一个视频命令执行完成");
        }
        else if (command == "PREVIOUS" || command == "PREV") {
            logMessage("执行上一个视频命令");
            mainWindowInstance->previousVideo();
            mainWindowInstance->playVideo();
            logMessage("上一个视频命令执行完成");
        }
        else if (command == "SET_FILE") {
            if (!parameter.isEmpty()) {
                logMessage(QString("设置视频文件: %1").arg(parameter));
                mainWindowInstance->setCurrentVideoFile(parameter);
                logMessage("设置视频文件完成");
            } else {
                logMessage("错误: SET_FILE命令缺少参数");
            }
        }
        else {
            logMessage(QString("未知的视频控制命令: %1").arg(command));
        }
    }
    catch (const std::exception& e) {
        logMessage(QString("视频控制命令执行异常: %1").arg(e.what()));
    }
    catch (...) {
        logMessage("视频控制命令执行发生未知异常");
    }
}

int ChildWindow::findTextMessageEnd()
{
    // 对于不同类型的消息，有不同的结束条件
    QString bufferStart = QString::fromUtf8(receiveBuffer.left(qMin(receiveBuffer.size(), 200)));

    // 对于文件传输开始消息，需要特殊处理
    if (bufferStart.startsWith("VIDEO_FILE_TRANSFER_START:")) {
        // 格式：VIDEO_FILE_TRANSFER_START:文件名:文件大小:总块数
        int colonCount = 0;
        for (int i = 26; i < receiveBuffer.size(); i++) { // 26 = "VIDEO_FILE_TRANSFER_START:".length()
            if (receiveBuffer[i] == ':') {
                colonCount++;
                if (colonCount == 3) {
                    // 找到第三个冒号后，查找换行符或消息结束
                    for (int j = i + 1; j < receiveBuffer.size(); j++) {
                        if (receiveBuffer[j] == '\n' || receiveBuffer[j] == '\0') {
                            return j;
                        }
                        // 如果数字部分结束了，返回位置
                        if (receiveBuffer[j] < '0' || receiveBuffer[j] > '9') {
                            return j - 1;
                        }
                    }
                    // 如果到了缓冲区末尾但没找到结束符，可能消息还没完整
                    if (receiveBuffer.size() < i + 20) { // 给数字部分留足空间
                        return -1;
                    }
                    return receiveBuffer.size() - 1;
                }
            }
        }
        return -1; // 消息不完整
    }

    // 对于其他消息，查找换行符或空字符
    for (int i = 0; i < receiveBuffer.size(); i++) {
        if (receiveBuffer[i] == '\n' || receiveBuffer[i] == '\0') {
            return i;
        }
    }

    // 如果消息太长但没有结束符，可能是格式错误，强制截断
    if (receiveBuffer.size() > 1024) {
        logMessage("警告：收到超长消息，可能格式错误");
        return qMin(1024, receiveBuffer.size() - 1);
    }

    return -1; // 消息不完整
}

bool ChildWindow::handleCompleteVideoFrame()
{
    // 解析头部：LIVE_FRAME:数据长度:
    int firstColon = receiveBuffer.indexOf(':', 11); // 11 = "LIVE_FRAME:".length()
    if (firstColon == -1) return false;

    int secondColon = receiveBuffer.indexOf(':', firstColon + 1);
    if (secondColon == -1) return false;

    bool ok;
    int dataLength = receiveBuffer.mid(11, firstColon - 11).toInt(&ok);
    if (!ok || dataLength <= 0) {
        logMessage("无效的视频帧数据长度");
        receiveBuffer.remove(0, secondColon + 1);
        return true;
    }

    int totalLength = secondColon + 1 + dataLength;

    // 检查数据是否完整
    if (receiveBuffer.size() < totalLength) {
        return false; // 等待更多数据
    }

    // 提取完整的视频帧数据
    QByteArray completeFrame = receiveBuffer.left(totalLength);
    receiveBuffer.remove(0, totalLength);

    // 调用原有的处理方法
    handleLiveVideoFrame(completeFrame);
    return true;
}

bool ChildWindow::handleCompleteFileData()
{
    // 解析头部：VIDEO_FILE_DATA:块号:数据长度:
    QString header = QString::fromUtf8(receiveBuffer.left(qMin(100, receiveBuffer.size())));

    int firstColon = header.indexOf(':', 16); // 16 = "VIDEO_FILE_DATA:".length()
    if (firstColon == -1) return false;

    int secondColon = header.indexOf(':', firstColon + 1);
    if (secondColon == -1) return false;

    int thirdColon = header.indexOf(':', secondColon + 1);
    if (thirdColon == -1) return false;

    bool ok;
    int dataLength = header.mid(firstColon + 1, secondColon - firstColon - 1).toInt(&ok);
    if (!ok || dataLength <= 0) {
        logMessage("无效的文件数据长度");
        receiveBuffer.remove(0, thirdColon + 1);
        return true;
    }

    int totalLength = thirdColon + 1 + dataLength;

    // 检查数据是否完整
    if (receiveBuffer.size() < totalLength) {
        return false; // 等待更多数据
    }

    // 提取完整的文件数据
    QByteArray completeData = receiveBuffer.left(totalLength);
    receiveBuffer.remove(0, totalLength);

    // 调用原有的处理方法
    handleVideoFileData(completeData);
    return true;
}

// 新增方法：处理文本消息（保持原有逻辑）
void ChildWindow::handleTextMessageOriginal(const QByteArray &data)
{
    QString message = QString::fromUtf8(data);

    // === 以下是原有的消息处理逻辑，完全保持不变 ===

    // 处理备机替换消息
    if (message.startsWith(MSG_REPLACE)) {
        QString content = message.mid(MSG_REPLACE.length());
        QStringList parts = content.split(":");
        if (parts.size() >= 1) {
            int newProcessId = parts[0].toInt();
            logMessage(QString("收到替换请求: 替换进程ID %1").arg(newProcessId));
            handleReplaceRequest(newProcessId);
        }
        return;
    }

    // 处理直播相关消息
    if (message.startsWith("LIVE_STREAM_START:")) {
        isPlayingVideo = true;
        playLiveButton->setEnabled(false);
        stopLiveButton->setEnabled(true);
        liveStatusLabel->setText("直播状态: 正在播放");
        logMessage("开始接收直播流");
        return;
    }

    if (message.startsWith("LIVE_STREAM_STOP:")) {
        isPlayingVideo = false;
        playLiveButton->setEnabled(true);
        stopLiveButton->setEnabled(false);
        liveStatusLabel->setText("直播状态: 已停止");
        logMessage("直播流已停止");
        return;
    }

    // 处理视频文件传输开始
    if (message.startsWith("VIDEO_FILE_TRANSFER_START:")) {
        QStringList parts = message.split(":");
        if (parts.size() >= 3) {
            currentReceivingFileName = parts[1];
            expectedFileSize = parts[2].toLongLong();
            receivedFileSize = 0;

            QString filePath = QDir(videoStorageDir).absoluteFilePath(currentReceivingFileName);
            currentVideoFile.setFileName(filePath);

            if (currentVideoFile.open(QIODevice::WriteOnly)) {
                isReceivingVideo = true;
                receivingStatusLabel->setText(QString("正在接收: %1").arg(currentReceivingFileName));
                logMessage(QString("开始接收视频文件: %1 (大小: %2 字节)").arg(currentReceivingFileName).arg(expectedFileSize));
            } else {
                logMessage("无法创建视频文件!");
                return;
            }
        }
        return;
    }

    // 处理视频文件传输结束
    if (message.startsWith("VIDEO_FILE_TRANSFER_END:")) {
        if (isReceivingVideo && currentVideoFile.isOpen()) {
            currentVideoFile.close();
            isReceivingVideo = false;
            receivingStatusLabel->setText("接收状态: 空闲");

            if (receivedFileSize == expectedFileSize) {
                logMessage(QString("视频文件接收完成: %1").arg(currentReceivingFileName));
                loadVideoFileList(); // 刷新文件列表
            } else {
                logMessage(QString("文件传输不完整: 期望 %1 字节，实际接收 %2 字节").arg(expectedFileSize).arg(receivedFileSize));
                QFile::remove(currentVideoFile.fileName());
            }
        }
        return;
    }

    // 处理视频文件传输停止
    if (message.startsWith("VIDEO_FILE_TRANSFER_STOP:")) {
        if (isReceivingVideo && currentVideoFile.isOpen()) {
            currentVideoFile.close();
            isReceivingVideo = false;
            receivingStatusLabel->setText("接收状态: 传输已停止");
            logMessage("视频文件传输被停止");

            // 删除不完整的文件
            QFile::remove(currentVideoFile.fileName());
        }
        return;
    }

    // 处理播放视频文件命令
    if (message.startsWith("PLAY_VIDEO_FILE:")) {
        QString filePath = message.mid(16);
        logMessage(QString("收到播放视频命令: %1").arg(QFileInfo(filePath).fileName()));

        // 这里可以添加实际的播放逻辑
        return;
    }

    // 处理删除视频文件命令
    if (message.startsWith("DELETE_VIDEO_FILE:")) {
        QString filePath = message.mid(18);
        QString fileName = QFileInfo(filePath).fileName();

        if (QFile::remove(filePath)) {
            logMessage(QString("已删除视频文件: %1").arg(fileName));
            loadVideoFileList(); // 刷新文件列表
        } else {
            logMessage(QString("删除视频文件失败: %1").arg(fileName));
        }
        return;
    }

    // 处理请求视频文件列表
    if (message.startsWith("REQUEST_VIDEO_FILE_LIST:")) {
        loadVideoFileList();
        sendVideoFileListToMain();
        logMessage("已刷新并发送视频文件列表");
        return;
    }

    // 处理其他消息
    if (message.startsWith(MSG_CONTENT)) {
        QString content = message.mid(4);
        logMessage(QString("收到消息: %1").arg(content));
    } else if (message.startsWith(MSG_CMD)) {
        QString command = message.mid(4);
        logMessage(QString("收到命令: %1").arg(command));

        if (command == "exit") {
            logMessage("收到退出命令，即将关闭窗口...");
            QTimer::singleShot(2000, this, &ChildWindow::closeWindow);
        }
    } else if (message.startsWith(MSG_CLOSE_ACK)) {
        QString content = message.mid(MSG_CLOSE_ACK.length());
        logMessage(QString("收到关闭确认: %1").arg(content));
    } else if (!message.trimmed().isEmpty()) {
        logMessage(QString("收到未知类型消息: %1").arg(message));
    }
}

bool ChildWindow::processVideoFileDataPacket()
{
    // 查找协议头的结束位置：VIDEO_FILE_DATA:chunk:size:
    QByteArray header;
    int dataStartPos = -1;

    // 找到前三个冒号的位置
    int firstColon = dataBuffer.indexOf(':', 0);
    if (firstColon == -1) return false; // 协议头不完整

    int secondColon = dataBuffer.indexOf(':', firstColon + 1);
    if (secondColon == -1) return false; // 协议头不完整

    int thirdColon = dataBuffer.indexOf(':', secondColon + 1);
    if (thirdColon == -1) return false; // 协议头不完整

    dataStartPos = thirdColon + 1;

    // 解析头部信息
    QString protocolHeader = QString::fromUtf8(dataBuffer.left(dataStartPos));
    QStringList parts = protocolHeader.split(':');

    if (parts.size() < 3) {
        qDebug() << "Invalid video file data header";
        dataBuffer.remove(0, dataStartPos); // 移除错误的头部
        return true;
    }

    bool ok;
    int chunkNumber = parts[1].toInt(&ok);
    if (!ok) {
        qDebug() << "Invalid chunk number";
        dataBuffer.remove(0, dataStartPos);
        return true;
    }

    int dataSize = parts[2].toInt(&ok);
    if (!ok || dataSize <= 0) {
        qDebug() << "Invalid data size";
        dataBuffer.remove(0, dataStartPos);
        return true;
    }

    // 检查是否有足够的数据
    if (dataBuffer.size() < dataStartPos + dataSize) {
        return false; // 数据包不完整，等待更多数据
    }

    // 提取文件数据
    QByteArray fileData = dataBuffer.mid(dataStartPos, dataSize);

    // 处理文件数据
    handleVideoFileDataChunk(fileData, chunkNumber);

    // 从缓冲区移除已处理的数据
    dataBuffer.remove(0, dataStartPos + dataSize);

    return true;
}

// 处理直播视频帧数据包
bool ChildWindow::processLiveVideoFramePacket()
{
    // 查找协议头的结束位置：LIVE_FRAME:size:
    int firstColon = dataBuffer.indexOf(':', 0);
    if (firstColon == -1) return false;

    int secondColon = dataBuffer.indexOf(':', firstColon + 1);
    if (secondColon == -1) return false;

    int dataStartPos = secondColon + 1;

    // 解析头部
    QString header = QString::fromUtf8(dataBuffer.left(dataStartPos));
    QStringList parts = header.split(':');

    if (parts.size() < 2) {
        dataBuffer.remove(0, dataStartPos);
        return true;
    }

    bool ok;
    int dataSize = parts[1].toInt(&ok);
    if (!ok || dataSize <= 0) {
        dataBuffer.remove(0, dataStartPos);
        return true;
    }

    // 检查数据完整性
    if (dataBuffer.size() < dataStartPos + dataSize) {
        return false; // 等待更多数据
    }

    // 提取视频数据
    QByteArray videoData = dataBuffer.mid(dataStartPos, dataSize);

    // 处理直播视频帧
    handleLiveVideoFrameData(videoData);

    // 移除已处理的数据
    dataBuffer.remove(0, dataStartPos + dataSize);

    return true;
}


// 查找普通消息的结束位置
int ChildWindow::findMessageEnd()
{
    // 对于已知的消息类型，查找合理的结束点
    // 大多数情况下，这些消息应该是以空格、冒号或特定字符分隔的短消息

    // 查找下一个消息的开始（这通常意味着当前消息的结束）
    for (int i = 1; i < dataBuffer.size(); ++i) {
        // 检查是否是下一个消息的开始
        QByteArray remaining = dataBuffer.mid(i);
        if (remaining.startsWith("VIDEO_FILE_") ||
                remaining.startsWith("LIVE_STREAM_") ||
                remaining.startsWith("MSG:") ||
                remaining.startsWith("CMD:") ||
                remaining.startsWith("REPLACE_") ||
                remaining.startsWith("CLOSE_") ||
                remaining.startsWith("HEARTBEAT:") ||
                remaining.startsWith("{")) {
            return i - 1; // 当前消息在这里结束
        }
    }

    // 如果没有找到下一个消息的开始，假设当前缓冲区包含完整消息
    return dataBuffer.size() - 1;
}

//  处理JSON消息
void ChildWindow::handleJsonMessage(const QString &jsonString)
{
    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(jsonString.toUtf8(), &error);

    if (error.error != QJsonParseError::NoError) {
        logMessage(QString("JSON解析错误: %1").arg(error.errorString()));
        return;
    }

    QJsonObject obj = doc.object();
    QString type = obj["type"].toString();

    if (type == "VIDEO_FILE_LIST") {
        // 这是主窗口发送的视频文件列表请求的响应确认
        // 通常不需要特殊处理，只是记录日志
        logMessage("收到视频文件列表确认");
    } else {
        logMessage(QString("收到未知JSON消息类型: %1").arg(type));
    }
}

//  处理视频文件数据块
void ChildWindow::handleVideoFileDataChunk(const QByteArray &fileData, int chunkNumber)
{
    if (!isReceivingVideo || !currentVideoFile.isOpen()) {
        qDebug() << "Not receiving video or file not open";
        return;
    }

    // 写入文件
    qint64 bytesWritten = currentVideoFile.write(fileData);
    if (bytesWritten == fileData.size()) {
        receivedFileSize += bytesWritten;

        // 更新进度
        double progress = (double)receivedFileSize / expectedFileSize * 100.0;
        receivingStatusLabel->setText(QString("正在接收: %1 (%.1f%%)").arg(currentReceivingFileName).arg(progress));

        qDebug() << "Chunk" << chunkNumber << "written successfully, bytes:" << bytesWritten;
    } else {
        logMessage(QString("写入视频数据失败，块 %1").arg(chunkNumber));
    }
}

//  处理直播视频帧数据
void ChildWindow::handleLiveVideoFrameData(const QByteArray &videoData)
{
    if (!isPlayingVideo || !videoDecoder) {
        return;
    }

    // 解码并显示
    if (videoDecoder->decodeFrame(videoData)) {
        // 帧解码成功
    }
}



bool ChildWindow::processCompleteMessage()
{
    // 检查是否是直播视频帧数据
    if (receiveBuffer.startsWith("LIVE_FRAME:")) {
        return handleCompleteVideoFrame();
    }

    // 检查是否是视频文件数据
    if (receiveBuffer.startsWith("VIDEO_FILE_DATA:")) {
        return handleCompleteFileData();
    }

    // 处理文本消息 - 查找消息结束符
    int messageEnd = findTextMessageEnd();
    if (messageEnd == -1) {
        return false; // 消息不完整
    }

    // 提取完整的文本消息
    QByteArray messageData = receiveBuffer.left(messageEnd);
    receiveBuffer.remove(0, messageEnd + 1); // +1 跳过结束符

    // 调用原有的消息处理逻辑
    handleTextMessageOriginal(messageData);
    return true;
}

void ChildWindow::handleLiveVideoFrame(const QByteArray &data)
{
    if (!isPlayingVideo || !videoDecoder) {
        return;
    }

    // 解析直播帧数据
    QString dataStr = QString::fromUtf8(data.left(100));
    if (!dataStr.startsWith("LIVE_FRAME:")) {
        return;
    }

    int headerEnd = dataStr.indexOf(':', 11); // "LIVE_FRAME:" 长度为11
    if (headerEnd == -1) {
        return;
    }

    int dataLength = dataStr.mid(11, headerEnd - 11).toInt();
    int videoDataStart = headerEnd + 1;

    if (data.size() < videoDataStart + dataLength) {
        return;
    }

    QByteArray videoData = data.mid(videoDataStart, dataLength);

    // 解码并显示
    if (videoDecoder->decodeFrame(videoData)) {
        // 帧解码成功，onVideoFrameDecoded 会被调用
    }
}

void ChildWindow::handleVideoFileData(const QByteArray &data)
{
    if (!isReceivingVideo || !currentVideoFile.isOpen()) {
        return;
    }

    // 解析文件数据包
    QString header = QString::fromUtf8(data.left(50));
    if (!header.startsWith("VIDEO_FILE_DATA:")) {
        return;
    }

    int headerEnd = header.indexOf(':', 16); // "VIDEO_FILE_DATA:" 长度为16
    if (headerEnd == -1) {
        return;
    }

    int dataLength = header.mid(16, headerEnd - 16).toInt();
    int fileDataStart = headerEnd + 1;

    if (data.size() < fileDataStart + dataLength) {
        return;
    }

    QByteArray fileData = data.mid(fileDataStart, dataLength);

    // 写入文件
    qint64 bytesWritten = currentVideoFile.write(fileData);
    if (bytesWritten == dataLength) {
        receivedFileSize += bytesWritten;

        // 更新进度
        double progress = (double)receivedFileSize / expectedFileSize * 100.0;
        receivingStatusLabel->setText(QString("正在接收: %1 (%.1f%%)").arg(currentReceivingFileName).arg(progress));
    } else {
        logMessage("写入视频数据失败");
    }
}

void ChildWindow::onVideoFrameDecoded(const QImage &image)
{
    if (videoWidget && !image.isNull()) {
        videoWidget->displayFrame(image);
    }
}

void ChildWindow::handleReplaceRequest(int newProcessId)
{
    if (!isStandbyMode) {
        logMessage("错误: 只有备机才能处理替换请求");
        notifyReplacementComplete(newProcessId, false);
        return;
    }

    if (isBeingReplaced) {
        logMessage("错误: 已经在处理替换请求中");
        notifyReplacementComplete(newProcessId, false);
        return;
    }

    //  修复：检查网络连接状态
    if (!isConnected || !socket || socket->state() != QAbstractSocket::ConnectedState) {
        logMessage("错误: 网络连接不可用，无法进行替换");
        notifyReplacementComplete(newProcessId, false);
        return;
    }

    isBeingReplaced = true;
    logMessage(QString("开始替换进程ID %1...").arg(newProcessId));

    try {
        //  修复：暂停所有定时器，避免状态混乱
        bool timerWasActive = false;
        bool heartbeatWasActive = false;

        if (timer && timer->isActive()) {
            timer->stop();
            timerWasActive = true;
        }
        if (heartbeatTimer && heartbeatTimer->isActive()) {
            heartbeatTimer->stop();
            heartbeatWasActive = true;
        }

        // 执行替换
        updateProcessId(newProcessId);

        //  修复：恢复定时器状态
        if (timerWasActive && timer) {
            timer->start(1000);
        }
        if (heartbeatWasActive && heartbeatTimer) {
            heartbeatTimer->start(3000);
        }

        confirmReplacement(newProcessId);
        logMessage(QString("成功替换为进程ID %1").arg(newProcessId));

    } catch (const std::exception& e) {
        logMessage(QString("替换失败: %1").arg(e.what()));
        handleReplacementFailure(QString("替换过程中发生异常: %1").arg(e.what()));
    } catch (...) {
        logMessage("替换失败: 未知错误");
        handleReplacementFailure("替换过程中发生未知错误");
    }
}

void ChildWindow::updateProcessId(int newId)
{
    originalProcessId = processId;
    processId = newId;
    isStandbyMode = false;

    logMessage(QString("进程ID已更新: %1 -> %2").arg(originalProcessId).arg(newId));

    //  修复：安全地更新存储目录
    try {
        setupVideoStorage();
        logMessage(QString("视频存储目录已更新: %1").arg(videoStorageDir));
    } catch (const std::exception& e) {
        logMessage(QString("警告: 更新视频存储目录时发生错误: %1").arg(e.what()));
        // 继续执行，不中断替换过程
    } catch (...) {
        logMessage("警告: 更新视频存储目录时发生未知错误");
        // 继续执行，不中断替换过程
    }

    //  修复：安全地更新UI，使用队列机制避免竞争条件
    QTimer::singleShot(0, this, [this, newId]() {
        try {
            updateWindowTitle();
            if (idLabel) {
                idLabel->setText(QString("进程ID: %1 (从备机升级)").arg(newId));
                idLabel->setStyleSheet("color: green; font-weight: bold;");
            }
            logMessage(QString("UI已更新为进程ID: %1").arg(newId));
        } catch (const std::exception& e) {
            logMessage(QString("警告: 更新UI时发生错误: %1").arg(e.what()));
        } catch (...) {
            logMessage("警告: 更新UI时发生未知错误");
        }
    });
}

void ChildWindow::confirmReplacement(int newProcessId)
{
    if (isConnected && socket && socket->state() == QAbstractSocket::ConnectedState) {
        QString ackMessage = QString("%1%2:SUCCESS\n").arg(MSG_REPLACE_ACK).arg(newProcessId);

        qint64 bytesWritten = socket->write(ackMessage.toUtf8());
        socket->flush();

        if (bytesWritten > 0) {
            logMessage(QString("发送替换确认: 进程ID %1 替换成功").arg(newProcessId), true);
        } else {
            logMessage("警告: 替换确认消息发送失败");
        }

        QTimer::singleShot(100, this, [this, newProcessId]() {
            if (socket && socket->state() == QAbstractSocket::ConnectedState) {
                QString idMessage = QString("ID:%1\n").arg(newProcessId);
                socket->write(idMessage.toUtf8());
                socket->flush();
                logMessage(QString("重新注册为进程ID: %1").arg(newProcessId), true);
            }
        });

    } else {
        logMessage("警告: 无法发送替换确认，连接不可用");
    }

    isBeingReplaced = false;

    logMessage(QString("替换完成，现在作为进程ID:%1 继续运行").arg(newProcessId));

    QTimer::singleShot(2000, this, &ChildWindow::sendVideoFileListToMain);

    // notifyReplacementComplete(newProcessId, true);
}


void ChildWindow::notifyReplacementComplete(int newId, bool success)
{
    if (success) {
        logMessage(QString("进程替换完成: 现在运行为进程ID %1").arg(newId));
    } else {
        logMessage(QString("进程替换失败: 无法替换为进程ID %1").arg(newId));
        isBeingReplaced = false;
        if (isConnected && socket) {
            QString failMessage = QString("%1%2:FAILED\n").arg(MSG_REPLACE_FAIL).arg(newId);
            socket->write(failMessage.toUtf8());
        }
    }
}

void ChildWindow::handleReplacementFailure(const QString &reason)
{
    logMessage(QString("替换失败: %1").arg(reason));

    // 恢复原始状态
    processId = originalProcessId;
    isStandbyMode = (originalProcessId == 0);
    isBeingReplaced = false;

    updateWindowTitle();
    if (isStandbyMode) {
        idLabel->setText("进程ID: 0 (备机模式)");
        idLabel->setStyleSheet("color: blue; font-weight: bold;");
    } else {
        idLabel->setText(QString("进程ID: %1").arg(processId));
        idLabel->setStyleSheet("");
    }

    notifyReplacementComplete(processId, false);
}

void ChildWindow::updateWindowTitle()
{
    if (isStandbyMode) {
        setWindowTitle("备机进程窗口 (待命中)");
    } else if (isBeingReplaced) {
        setWindowTitle(QString("子进程窗口 - %1 (替换中)").arg(processId));
    } else {
        setWindowTitle(QString("子进程窗口 - %1").arg(processId));
    }
}

void ChildWindow::sendMessage()
{
    if (!isConnected) {
        QMessageBox::warning(this, "警告", "未连接到服务器，无法发送消息");
        return;
    }

    QString message = messageInput->text().trimmed();
    if (message.isEmpty()) {
        QMessageBox::warning(this, "警告", "请输入要发送的消息");
        return;
    }

    socket->write(QString("MSG:%1\n").arg(message).toUtf8());
    logMessage(message, true);
    messageInput->clear();
}

QVariantMap ChildWindow::getStatus() const
{
    QVariantMap status;
    status["processId"] = processId;
    status["originalProcessId"] = originalProcessId;
    status["isStandbyMode"] = isStandbyMode;
    status["isBeingReplaced"] = isBeingReplaced;
    status["elapsedSeconds"] = elapsedSeconds;
    status["serverPort"] = serverPort;
    status["isConnected"] = isConnected;
    status["isReceivingVideo"] = isReceivingVideo;
    status["isPlayingVideo"] = isPlayingVideo;
    status["videoStorageDir"] = videoStorageDir;
    status["videoFileCount"] = videoFileList.size();
    status["windowTitle"] = windowTitle();

    return status;
}

void ChildWindow::sendStatusUpdate()
{
    QVariantMap status = getStatus();
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream << status;

    if (socket && socket->state() == QAbstractSocket::ConnectedState) {
        socket->write(data+"\n");
        logMessage("Status update sent", true);
    }
}

void ChildWindow::logMessage(const QString &message, bool isSent)
{
    // 1. 生成日志内容
    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");
    QString prefix = isSent ? "发送" : "接收";
    QString logEntry = QString("[%1] %2: %3").arg(timestamp).arg(prefix).arg(message);

    // 2. 输出到界面（如果 messageLog 存在）
    if (messageLog) {
        messageLog->append(logEntry);
    }

    // 3. 输出到文件
    QString logDirPath = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/ProcessLogs";
    QDir logDir(logDirPath);

    // 确保日志目录存在
    if (!logDir.exists()) {
        logDir.mkpath(".");
    }

    // 创建日志文件路径
    QString logFilePath = QString("%1/childProcess_%2.log").arg(logDirPath).arg(processId);
    QFile logFile(logFilePath);

    // 以追加模式打开文件
    if (logFile.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        QTextStream out(&logFile);
        out << logEntry << "\n"; // 写入日志并换行
        logFile.close();
    } else {
        qWarning() << "无法打开日志文件：" << logFile.errorString();
    }
}

void ChildWindow::sendHeartbeat()
{
    if (!isConnected || !socket || socket->state() != QAbstractSocket::ConnectedState) {
        return;
    }

    //  修复：发送心跳时包含更多状态信息
    QString heartbeat = QString("HEARTBEAT:%1:%2:%3\n")
            .arg(processId)
            .arg(QDateTime::currentMSecsSinceEpoch())
            .arg(isBeingReplaced ? "REPLACING" : "NORMAL");

    qint64 bytesWritten = socket->write(heartbeat.toUtf8());

    //  调试：记录心跳发送状态
    static int heartbeatCount = 0;
    heartbeatCount++;
    if (heartbeatCount % 10 == 0) { // 每10个心跳记录一次
        logMessage(QString("心跳发送状态 #%1: %2 字节").arg(heartbeatCount).arg(bytesWritten));
    }
}
void ChildWindow::monitorConnectionState()
{
    if (!socket) return;

    QAbstractSocket::SocketState state = socket->state();
    QString stateStr;

    switch(state) {
    case QAbstractSocket::UnconnectedState: stateStr = "未连接"; break;
    case QAbstractSocket::HostLookupState: stateStr = "主机查找"; break;
    case QAbstractSocket::ConnectingState: stateStr = "连接中"; break;
    case QAbstractSocket::ConnectedState: stateStr = "已连接"; break;
    case QAbstractSocket::BoundState: stateStr = "已绑定"; break;
    case QAbstractSocket::ClosingState: stateStr = "关闭中"; break;
    default: stateStr = QString("未知状态(%1)").arg(state); break;
    }

    static QAbstractSocket::SocketState lastState = QAbstractSocket::UnconnectedState;
    if (state != lastState) {
        logMessage(QString("连接状态变更: %1").arg(stateStr));
        lastState = state;

        // 更新连接状态标签
        if (connectionStatusLabel) {
            if (state == QAbstractSocket::ConnectedState) {
                connectionStatusLabel->setText("连接状态: 已连接");
                connectionStatusLabel->setStyleSheet("color: green;");
                isConnected = true;
            } else {
                connectionStatusLabel->setText(QString("连接状态: %1").arg(stateStr));
                connectionStatusLabel->setStyleSheet("color: red;");
                isConnected = false;
            }
        }
    }
}
