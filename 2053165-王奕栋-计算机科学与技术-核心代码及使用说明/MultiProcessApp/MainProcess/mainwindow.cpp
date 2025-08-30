#include "mainwindow.h"
#include "videoencoder.h"
#include "videodecoder.h"
#include "videowidget.h"
#include "videoprotocol.h"
#include <QDir>
#include <QMessageBox>
#include <QDateTime>
#include <QHostAddress>
#include <QGridLayout>
#include <QGroupBox>
#include <QSplitter>
#include <QTimer>
#include <QRegExp>
#include <QScrollArea>
#include <QCheckBox>
#include <QSlider>
#include <QSpinBox>
#include <QMediaPlayer>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , processCount(0)
    , videoEncoder(new VideoEncoder(this))
    , videoDecoder(new VideoDecoder(this))
    , hasActiveFileTransfers(false)  // 修改
    , hasActiveLiveStreams(false)    // 修改
    , standbyProcess(nullptr)
    , positionSliderPressed(false)
{
    setWindowTitle("视频/直播传输管理器 (支持多目标传输)");
    resize(1400, 900);

    centralWidget = new QWidget(this);
    setCentralWidget(centralWidget);

    mainLayout = new QHBoxLayout(centralWidget);

    setupLeftPanel();
    setupVideoPanel();
    setupTcpServer();

    heartbeatCheckTimer = new QTimer(this);
    connect(heartbeatCheckTimer, &QTimer::timeout, this, &MainWindow::checkHeartbeat);
    heartbeatCheckTimer->start(5000);

    setupVideoComponents();
    createStandbyProcess();

    // 创建多传输定时器
    multiTransferTimer = new QTimer(this);
    connect(multiTransferTimer, &QTimer::timeout, this, &MainWindow::transferFileChunk);
    multiTransferTimer->setInterval(50); // 50ms间隔以支持多个并发传输
}


MainWindow::~MainWindow()
{
    // 停止所有传输
    stopAllFileTransfers();
    stopAllLiveStreaming();

    if (heartbeatCheckTimer->isActive()) {
        heartbeatCheckTimer->stop();
    }

    if (multiTransferTimer && multiTransferTimer->isActive()) {
        multiTransferTimer->stop();
    }

    // 清理传输状态
    for (auto it = activeFileTransfers.begin(); it != activeFileTransfers.end(); ++it) {
        delete it.value();
    }
    activeFileTransfers.clear();

    for (auto it = activeLiveStreams.begin(); it != activeLiveStreams.end(); ++it) {
        delete it.value();
    }
    activeLiveStreams.clear();

    for (QTcpSocket* socket : clientSockets.values()) {
        socket->disconnectFromHost();
        if (socket->state() != QTcpSocket::UnconnectedState) {
            socket->waitForDisconnected(1000);
        }
        socket->deleteLater();
    }

    if (tcpServer->isListening()) {
        tcpServer->close();
    }

    for (QProcess* process : childProcesses) {
        if (process->state() != QProcess::NotRunning) {
            process->terminate();
            process->waitForFinished(3000);
            if (process->state() != QProcess::NotRunning) {
                process->kill();
            }
        }
        delete process;
    }
}

void MainWindow::setupLeftPanel()
{
    QWidget *leftPanel = new QWidget(this);
    leftPanel->setMaximumWidth(600);
    leftPanel->setMinimumWidth(400);

    QVBoxLayout *leftLayout = new QVBoxLayout(leftPanel);

    QGroupBox *processGroupBox = new QGroupBox("进程控制", this);
    QHBoxLayout *processLayout = new QHBoxLayout(processGroupBox);

    createButton = new QPushButton("创建新进程", this);
    connect(createButton, &QPushButton::clicked, this, &MainWindow::createNewProcess);

    statusLabel = new QLabel("当前进程数: 0", this);
    statusLabel->setAlignment(Qt::AlignCenter);

    processLayout->addWidget(createButton);
    processLayout->addWidget(statusLabel);

    setupCommunicationUI(leftLayout);
    leftLayout->insertWidget(0, processGroupBox);
    mainLayout->addWidget(leftPanel);
}

void MainWindow::setupVideoPanel()
{
    QWidget *videoPanel = new QWidget(this);
    videoPanel->setMinimumWidth(500);

    QVBoxLayout *videoPanelLayout = new QVBoxLayout(videoPanel);

    // 创建选项卡控件
    videoTabWidget = new QTabWidget(this);

    // 多文件传输标签页
    setupMultiFileTransferTab();

    // 多直播传输标签页
    setupMultiLiveStreamTab();

    // 进程视频管理标签页
    setupProcessVideoTab();

    videoTabWidget->addTab(fileTransferWidget, "多文件传输");
    videoTabWidget->addTab(liveStreamWidget, "多直播传输");
    videoTabWidget->addTab(processVideoWidget, "进程视频管理");

    videoPanelLayout->addWidget(videoTabWidget);
    mainLayout->addWidget(videoPanel);
}


void MainWindow::setupMultiFileTransferTab()
{
    fileTransferWidget = new QWidget();
    QVBoxLayout *transferLayout = new QVBoxLayout(fileTransferWidget);

    // 文件选择区域
    QGroupBox *fileGroup = new QGroupBox("文件选择", this);
    QVBoxLayout *fileLayout = new QVBoxLayout(fileGroup);

    QHBoxLayout *fileSelectLayout = new QHBoxLayout();
    QLabel *fileLabel = new QLabel("视频文件:", this);
    transferFileLineEdit = new QLineEdit(this);
    transferFileLineEdit->setPlaceholderText("选择要传输的视频文件...");
    browseTransferFileButton = new QPushButton("浏览文件", this);

    fileSelectLayout->addWidget(fileLabel);
    fileSelectLayout->addWidget(transferFileLineEdit);
    fileSelectLayout->addWidget(browseTransferFileButton);
    fileLayout->addLayout(fileSelectLayout);

    transferLayout->addWidget(fileGroup);

    // 目标进程选择区域
    QGroupBox *targetGroup = new QGroupBox("目标进程选择", this);
    QVBoxLayout *targetLayout = new QVBoxLayout(targetGroup);

    QLabel *targetLabel = new QLabel("选择目标进程 (可多选):", this);
    targetLayout->addWidget(targetLabel);

    fileTransferTargetsList = new QListWidget(this);
    fileTransferTargetsList->setSelectionMode(QAbstractItemView::MultiSelection);
    fileTransferTargetsList->setMaximumHeight(120);
    targetLayout->addWidget(fileTransferTargetsList);

    QHBoxLayout *targetButtonLayout = new QHBoxLayout();
    selectAllFileTargetsButton = new QPushButton("全选", this);
    clearFileTargetSelectionButton = new QPushButton("清除选择", this);
    targetButtonLayout->addWidget(selectAllFileTargetsButton);
    targetButtonLayout->addWidget(clearFileTargetSelectionButton);
    targetButtonLayout->addStretch();
    targetLayout->addLayout(targetButtonLayout);

    transferLayout->addWidget(targetGroup);

    // 传输控制区域
    QGroupBox *transferControlGroup = new QGroupBox("传输控制", this);
    QHBoxLayout *transferControlLayout = new QHBoxLayout(transferControlGroup);

    startMultiFileTransferButton = new QPushButton("开始多文件传输", this);
    stopFileTransferButton = new QPushButton("停止选中传输", this);
    stopAllFileTransfersButton = new QPushButton("停止所有传输", this);

    stopFileTransferButton->setEnabled(false);
    stopAllFileTransfersButton->setEnabled(false);

    transferControlLayout->addWidget(startMultiFileTransferButton);
    transferControlLayout->addWidget(stopFileTransferButton);
    transferControlLayout->addWidget(stopAllFileTransfersButton);
    transferControlLayout->addStretch();

    transferLayout->addWidget(transferControlGroup);

    // 传输状态显示区域
    QGroupBox *statusGroup = new QGroupBox("传输状态", this);
    QVBoxLayout *statusLayout = new QVBoxLayout(statusGroup);

    fileTransferStatusArea = new QScrollArea(this);
    fileTransferStatusWidget = new QWidget();
    fileTransferStatusLayout = new QVBoxLayout(fileTransferStatusWidget);
    fileTransferStatusLayout->setAlignment(Qt::AlignTop);

    fileTransferStatusArea->setWidget(fileTransferStatusWidget);
    fileTransferStatusArea->setWidgetResizable(true);
    fileTransferStatusArea->setMinimumHeight(200);

    statusLayout->addWidget(fileTransferStatusArea);
    transferLayout->addWidget(statusGroup);

    // 连接信号
    connect(browseTransferFileButton, &QPushButton::clicked, this, &MainWindow::browseTransferFile);
    connect(startMultiFileTransferButton, &QPushButton::clicked, this, &MainWindow::startMultiFileTransfer);
    connect(stopFileTransferButton, &QPushButton::clicked, this, &MainWindow::stopFileTransfer);
    connect(stopAllFileTransfersButton, &QPushButton::clicked, this, &MainWindow::stopAllFileTransfers);
    connect(selectAllFileTargetsButton, &QPushButton::clicked, this, &MainWindow::selectAllFileTargets);
    connect(clearFileTargetSelectionButton, &QPushButton::clicked, this, &MainWindow::clearFileTargetSelection);
}

void MainWindow::setupMultiLiveStreamTab()
{
    liveStreamWidget = new QWidget();
    QVBoxLayout *liveLayout = new QVBoxLayout(liveStreamWidget);

    // 直播源选择
    QGroupBox *liveSourceGroup = new QGroupBox("直播源选择", this);
    QVBoxLayout *liveSourceLayout = new QVBoxLayout(liveSourceGroup);

    // 流URL输入
    QHBoxLayout *streamLayout = new QHBoxLayout();
    QLabel *streamLabel = new QLabel("直播流URL:", this);
    liveStreamUrlLineEdit = new QLineEdit(this);
    liveStreamUrlLineEdit->setPlaceholderText("输入RTSP/HTTP直播流URL...");
    testLiveStreamButton = new QPushButton("测试连接", this);

    streamLayout->addWidget(streamLabel);
    streamLayout->addWidget(liveStreamUrlLineEdit);
    streamLayout->addWidget(testLiveStreamButton);

    // 预设流URL
    QHBoxLayout *presetLayout = new QHBoxLayout();
    QLabel *presetLabel = new QLabel("预设流:", this);
    presetLiveStreamCombo = new QComboBox(this);
    presetLiveStreamCombo->addItem("选择预设流...", "");
    presetLiveStreamCombo->addItem("Big Buck Bunny (MP4)", "http://commondatastorage.googleapis.com/gtv-videos-bucket/sample/BigBuckBunny.mp4");
    presetLiveStreamCombo->addItem("本地RTSP测试流", "rtsp://127.0.0.1:8554/webcam");

    presetLayout->addWidget(presetLabel);
    presetLayout->addWidget(presetLiveStreamCombo);

    liveSourceLayout->addLayout(streamLayout);
    liveSourceLayout->addLayout(presetLayout);
    liveLayout->addWidget(liveSourceGroup);

    // 目标进程选择区域
    QGroupBox *liveTargetGroup = new QGroupBox("目标进程选择", this);
    QVBoxLayout *liveTargetLayout = new QVBoxLayout(liveTargetGroup);

    QLabel *liveTargetLabel = new QLabel("选择目标进程 (可多选):", this);
    liveTargetLayout->addWidget(liveTargetLabel);

    liveStreamTargetsList = new QListWidget(this);
    liveStreamTargetsList->setSelectionMode(QAbstractItemView::MultiSelection);
    liveStreamTargetsList->setMaximumHeight(120);
    liveTargetLayout->addWidget(liveStreamTargetsList);

    QHBoxLayout *liveTargetButtonLayout = new QHBoxLayout();
    selectAllLiveTargetsButton = new QPushButton("全选", this);
    clearLiveTargetSelectionButton = new QPushButton("清除选择", this);
    liveTargetButtonLayout->addWidget(selectAllLiveTargetsButton);
    liveTargetButtonLayout->addWidget(clearLiveTargetSelectionButton);
    liveTargetButtonLayout->addStretch();
    liveTargetLayout->addLayout(liveTargetButtonLayout);

    liveLayout->addWidget(liveTargetGroup);

    // 直播传输控制
    QGroupBox *liveControlGroup = new QGroupBox("直播传输控制", this);
    QGridLayout *liveControlLayout = new QGridLayout(liveControlGroup);

    startMultiLiveStreamButton = new QPushButton("开始多直播", this);
    stopLiveStreamButton = new QPushButton("停止选中直播", this);
    stopAllLiveStreamButton = new QPushButton("停止所有直播", this);
    pauseLiveStreamButton = new QPushButton("暂停所有", this);
    resumeLiveStreamButton = new QPushButton("继续所有", this);

    stopLiveStreamButton->setEnabled(false);
    stopAllLiveStreamButton->setEnabled(false);
    pauseLiveStreamButton->setEnabled(false);
    resumeLiveStreamButton->setEnabled(false);

    // 编码参数控制
    QLabel *bitrateLabel = new QLabel("比特率 (kbps):", this);
    liveBitrateSpinBox = new QSpinBox(this);
    liveBitrateSpinBox->setRange(100, 5000);
    liveBitrateSpinBox->setValue(800);
    liveBitrateSpinBox->setSuffix(" kbps");

    QLabel *fpsLabel = new QLabel("输出帧率:", this);
    liveFpsSpinBox = new QSpinBox(this);
    liveFpsSpinBox->setRange(1, 60);
    liveFpsSpinBox->setValue(30);
    liveFpsSpinBox->setSuffix(" fps");

    QLabel *resolutionLabel = new QLabel("输出分辨率:", this);
    liveResolutionCombo = new QComboBox(this);
    liveResolutionCombo->addItem("640x480", QSize(640, 480));
    liveResolutionCombo->addItem("854x480", QSize(854, 480));
    liveResolutionCombo->addItem("1280x720", QSize(1280, 720));
    liveResolutionCombo->addItem("1920x1080", QSize(1920, 1080));
    liveResolutionCombo->setCurrentIndex(0);

    liveControlLayout->addWidget(startMultiLiveStreamButton, 0, 0);
    liveControlLayout->addWidget(stopLiveStreamButton, 0, 1);
    liveControlLayout->addWidget(stopAllLiveStreamButton, 0, 2);
    liveControlLayout->addWidget(pauseLiveStreamButton, 1, 0);
    liveControlLayout->addWidget(resumeLiveStreamButton, 1, 1);

    liveControlLayout->addWidget(bitrateLabel, 2, 0);
    liveControlLayout->addWidget(liveBitrateSpinBox, 2, 1);
    liveControlLayout->addWidget(fpsLabel, 2, 2);
    liveControlLayout->addWidget(liveFpsSpinBox, 2, 3);
    liveControlLayout->addWidget(resolutionLabel, 3, 0);
    liveControlLayout->addWidget(liveResolutionCombo, 3, 1, 1, 3);

    liveLayout->addWidget(liveControlGroup);

    // 本地预览
    QGroupBox *livePreviewGroup = new QGroupBox("直播预览", this);
    QVBoxLayout *livePreviewLayout = new QVBoxLayout(livePreviewGroup);

    localLiveVideoWidget = new VideoWidget(this);
    localLiveVideoWidget->setVideoTitle("直播源预览");
    localLiveVideoWidget->setControlsVisible(false);
    localLiveVideoWidget->setMinimumSize(400, 300);
    livePreviewLayout->addWidget(localLiveVideoWidget);

    liveLayout->addWidget(livePreviewGroup);

    // 直播状态显示区域
    QGroupBox *liveStatusGroup = new QGroupBox("直播状态", this);
    QVBoxLayout *liveStatusLayout = new QVBoxLayout(liveStatusGroup);

    liveStreamStatusArea = new QScrollArea(this);
    liveStreamStatusWidget = new QWidget();
    liveStreamStatusLayout = new QVBoxLayout(liveStreamStatusWidget);
    liveStreamStatusLayout->setAlignment(Qt::AlignTop);

    liveStreamStatusArea->setWidget(liveStreamStatusWidget);
    liveStreamStatusArea->setWidgetResizable(true);
    liveStreamStatusArea->setMinimumHeight(150);

    liveStatusLayout->addWidget(liveStreamStatusArea);
    liveLayout->addWidget(liveStatusGroup);

    // 连接信号
    connect(testLiveStreamButton, &QPushButton::clicked, this, &MainWindow::testLiveStreamConnection);
    connect(presetLiveStreamCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onPresetLiveStreamSelected);
    connect(startMultiLiveStreamButton, &QPushButton::clicked, this, &MainWindow::startMultiLiveStreaming);
    connect(stopLiveStreamButton, &QPushButton::clicked, this, &MainWindow::stopLiveStreaming);
    connect(stopAllLiveStreamButton, &QPushButton::clicked, this, &MainWindow::stopAllLiveStreaming);
    connect(pauseLiveStreamButton, &QPushButton::clicked, this, &MainWindow::pauseLiveStreaming);
    connect(resumeLiveStreamButton, &QPushButton::clicked, this, &MainWindow::resumeLiveStreaming);
    connect(selectAllLiveTargetsButton, &QPushButton::clicked, this, &MainWindow::selectAllLiveTargets);
    connect(clearLiveTargetSelectionButton, &QPushButton::clicked, this, &MainWindow::clearLiveTargetSelection);
}

void MainWindow::setupProcessVideoTab()
{
    processVideoWidget = new QWidget();
    QVBoxLayout *processLayout = new QVBoxLayout(processVideoWidget);

    // 进程选择区域
    QGroupBox *processSelectGroup = new QGroupBox("进程选择", this);
    QHBoxLayout *processSelectLayout = new QHBoxLayout(processSelectGroup);

    QLabel *processLabel = new QLabel("选择进程:", this);
    processVideoSelector = new QComboBox(this);
    processVideoSelector->addItem("选择进程...", -1);

    refreshProcessVideoButton = new QPushButton("刷新", this);

    processSelectLayout->addWidget(processLabel);
    processSelectLayout->addWidget(processVideoSelector);
    processSelectLayout->addWidget(refreshProcessVideoButton);

    processLayout->addWidget(processSelectGroup);

    // 进程视频文件列表
    QGroupBox *processFilesGroup = new QGroupBox("进程视频文件", this);
    QVBoxLayout *processFilesLayout = new QVBoxLayout(processFilesGroup);

    processVideoFilesWidget = new QListWidget(this);
    processVideoFilesWidget->setMaximumHeight(150);

    QHBoxLayout *fileControlLayout = new QHBoxLayout();
    playSelectedVideoButton = new QPushButton("播放选中视频", this);
    deleteSelectedVideoButton = new QPushButton("删除选中视频", this);

    fileControlLayout->addWidget(playSelectedVideoButton);
    fileControlLayout->addWidget(deleteSelectedVideoButton);
    fileControlLayout->addStretch();

    processFilesLayout->addWidget(processVideoFilesWidget);
    processFilesLayout->addLayout(fileControlLayout);

    processLayout->addWidget(processFilesGroup);

    //  视频播放控制区域
    QGroupBox *videoControlGroup = new QGroupBox("视频播放控制", this);
    QGridLayout *videoControlLayout = new QGridLayout(videoControlGroup);

    // 播放控制按钮
    QPushButton *playControlButton = new QPushButton("播放", this);
    QPushButton *pauseControlButton = new QPushButton("暂停", this);
    QPushButton *stopControlButton = new QPushButton("停止", this);
    QPushButton *resumeControlButton = new QPushButton("继续", this);

    // 导航控制按钮
    QPushButton *previousControlButton = new QPushButton("上一个", this);
    QPushButton *nextControlButton = new QPushButton("下一个", this);

    // 连接信号槽
    connect(playControlButton, &QPushButton::clicked, this, &MainWindow::sendVideoControlPlay);
    connect(pauseControlButton, &QPushButton::clicked, this, &MainWindow::sendVideoControlPause);
    connect(stopControlButton, &QPushButton::clicked, this, &MainWindow::sendVideoControlStop);
    connect(resumeControlButton, &QPushButton::clicked, this, &MainWindow::sendVideoControlResume);
    connect(previousControlButton, &QPushButton::clicked, this, &MainWindow::sendVideoControlPrevious);
    connect(nextControlButton, &QPushButton::clicked, this, &MainWindow::sendVideoControlNext);

    // 布局控制按钮
    videoControlLayout->addWidget(new QLabel("播放控制:", this), 0, 0);
    videoControlLayout->addWidget(playControlButton, 0, 1);
    videoControlLayout->addWidget(pauseControlButton, 0, 2);
    videoControlLayout->addWidget(stopControlButton, 0, 3);
    videoControlLayout->addWidget(resumeControlButton, 0, 4);

    videoControlLayout->addWidget(new QLabel("导航控制:", this), 1, 0);
    videoControlLayout->addWidget(previousControlButton, 1, 1);
    videoControlLayout->addWidget(nextControlButton, 1, 2);

    processLayout->addWidget(videoControlGroup);

    // 连接原有信号
    connect(processVideoSelector, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onProcessVideoSelectorChanged);
    connect(refreshProcessVideoButton, &QPushButton::clicked, this, &MainWindow::refreshProcessVideoList);
    connect(playSelectedVideoButton, &QPushButton::clicked, this, &MainWindow::playSelectedProcessVideo);
    connect(deleteSelectedVideoButton, &QPushButton::clicked, this, &MainWindow::deleteSelectedProcessVideo);
}


void MainWindow::sendVideoControlPlay()
{
    sendVideoControlCommand("PLAY");
    logSystemMessage("发送播放命令到子进程");
}

void MainWindow::sendVideoControlPause()
{
    sendVideoControlCommand("PAUSE");
    logSystemMessage("发送暂停命令到子进程");
}

void MainWindow::sendVideoControlStop()
{
    sendVideoControlCommand("STOP");
    logSystemMessage("发送停止命令到子进程");
}

void MainWindow::sendVideoControlResume()
{
    sendVideoControlCommand("RESUME");
    logSystemMessage("发送继续命令到子进程");
}

void MainWindow::sendVideoControlNext()
{
    sendVideoControlCommand("NEXT");
    logSystemMessage("发送下一个视频命令到子进程");
}

void MainWindow::sendVideoControlPrevious()
{
    sendVideoControlCommand("PREVIOUS");
    logSystemMessage("发送上一个视频命令到子进程");
}

void MainWindow::sendVideoControlCommand(const QString &command, const QString &parameter)
{
    int targetId = processVideoSelector->currentData().toInt();
    if (targetId == -1) {
        QMessageBox::warning(this, "警告", "请先选择目标进程");
        return;
    }

    if (!clientSockets.contains(targetId)) {
        QMessageBox::warning(this, "错误", QString("目标进程ID:%1 未连接").arg(targetId));
        return;
    }

    QTcpSocket *socket = clientSockets[targetId];
    QString controlMessage;

    if (parameter.isEmpty()) {
        controlMessage = QString("VIDEO_CONTROL:%1\n").arg(command);
    } else {
        controlMessage = QString("VIDEO_CONTROL:%1:%2\n").arg(command).arg(parameter);
    }

    socket->write(controlMessage.toUtf8());

    logProcessMessage(targetId, QString("视频控制命令: %1 %2").arg(command).arg(parameter), true);
}

// 视频源选择相关方法
void MainWindow::browseVideoFile()
{
    QString fileName = QFileDialog::getOpenFileName(this,
                                                    "选择视频文件", "",
                                                    "视频文件 (*.mp4 *.avi *.mkv *.mov *.wmv *.flv *.webm);;所有文件 (*)");

    if (!fileName.isEmpty()) {
        videoFileLineEdit->setText(fileName);
        streamUrlLineEdit->clear();
        presetStreamCombo->setCurrentIndex(0);
        logSystemMessage(QString("选择视频文件: %1").arg(fileName));
    }
}

void MainWindow::testStreamConnection()
{
    QString streamUrl = streamUrlLineEdit->text().trimmed();
    if (streamUrl.isEmpty()) {
        QMessageBox::warning(this, "警告", "请输入直播流URL");
        return;
    }

    logSystemMessage(QString("测试流连接: %1").arg(streamUrl));

    // 这里可以添加实际的连接测试逻辑
    // 暂时显示测试信息
    QMessageBox::information(this, "提示",
                             QString("正在测试连接到: %1\n\n注意：实际连接测试将在开始传输时进行").arg(streamUrl));
}

void MainWindow::onPresetLiveStreamSelected(int index)
{
    if (index <= 0) return;

    QString streamUrl = presetLiveStreamCombo->currentData().toString();
    if (!streamUrl.isEmpty()) {
        liveStreamUrlLineEdit->setText(streamUrl);
        logSystemMessage(QString("选择预设直播流: %1").arg(streamUrl));
    }
}


void MainWindow::startLocalPreview(const QString &streamUrl)
{
    if (!localLiveVideoWidget) {
        return;
    }

    if (!localPreviewPlayer) {
        localPreviewPlayer = new QMediaPlayer(this);
        localPreviewVideoWidget = new QVideoWidget(localLiveVideoWidget);
        localPreviewPlayer->setVideoOutput(localPreviewVideoWidget);

        QVBoxLayout *previewLayout = new QVBoxLayout(localLiveVideoWidget);
        previewLayout->addWidget(localPreviewVideoWidget);
        previewLayout->setContentsMargins(0, 0, 0, 0);
    }

    localPreviewPlayer->setMedia(QUrl(streamUrl));
    localPreviewPlayer->play();

    logSystemMessage("本地预览已启动");
}

void MainWindow::stopLiveStreaming()
{
    QList<int> selectedTargets = getSelectedLiveTargets();
    if (selectedTargets.isEmpty()) {
        QMessageBox::warning(this, "警告", "请选择要停止的直播目标");
        return;
    }

    int stopCount = 0;
    for (int targetId : selectedTargets) {
        if (!activeLiveStreams.contains(targetId)) {
            continue;
        }

        if (clientSockets.contains(targetId)) {
            QTcpSocket *socket = clientSockets[targetId];
            socket->write("LIVE_STREAM_STOP:\n");
            logProcessMessage(targetId, "停止直播流传输", true);
        }

        removeLiveStreamStatus(targetId);
        stopCount++;
        logSystemMessage(QString("停止向进程ID:%1 的直播传输").arg(targetId));
    }

    if (stopCount > 0) {
        logSystemMessage(QString("成功停止 %1 个直播传输").arg(stopCount));

        // 如果没有活跃的直播了，更新UI状态
        if (activeLiveStreams.isEmpty()) {
            hasActiveLiveStreams = false;
            updateLiveStreamUIState(false);
            stopLocalPreview();
        }
    }
}

void MainWindow::stopAllLiveStreaming()
{
    if (activeLiveStreams.isEmpty()) {
        return;
    }

    int stopCount = 0;
    QList<int> targetIds = activeLiveStreams.keys();

    for (int targetId : targetIds) {
        if (clientSockets.contains(targetId)) {
            QTcpSocket *socket = clientSockets[targetId];
            socket->write("LIVE_STREAM_STOP:\n");
            logProcessMessage(targetId, "停止直播流传输", true);
        }

        removeLiveStreamStatus(targetId);
        stopCount++;
        logSystemMessage(QString("停止向进程ID:%1 的直播传输").arg(targetId));
    }

    hasActiveLiveStreams = false;
    updateLiveStreamUIState(false);
    stopLocalPreview();

    logSystemMessage(QString("成功停止所有 %1 个直播传输").arg(stopCount));
}

void MainWindow::stopLocalPreview()
{
    if (localPreviewPlayer) {
        localPreviewPlayer->stop();
        logSystemMessage("本地预览已停止");
    }
}


void MainWindow::pauseLiveStreaming()
{
    if (localPreviewPlayer) {
        localPreviewPlayer->pause();
    }
    pauseLiveStreamButton->setEnabled(false);
    resumeLiveStreamButton->setEnabled(true);
    logSystemMessage("直播传输已暂停");
}

void MainWindow::resumeLiveStreaming()
{
    if (localPreviewPlayer) {
        localPreviewPlayer->play();
    }
    pauseLiveStreamButton->setEnabled(true);
    resumeLiveStreamButton->setEnabled(false);
    logSystemMessage("直播传输已继续");
}

void MainWindow::updateLiveStreamUIState(bool hasActiveStreams)
{
    startMultiLiveStreamButton->setEnabled(!hasActiveStreams);
    stopLiveStreamButton->setEnabled(hasActiveStreams);
    stopAllLiveStreamButton->setEnabled(hasActiveStreams);
    pauseLiveStreamButton->setEnabled(hasActiveStreams);
    testLiveStreamButton->setEnabled(!hasActiveStreams);
    presetLiveStreamCombo->setEnabled(!hasActiveStreams);
    selectAllLiveTargetsButton->setEnabled(true);
    clearLiveTargetSelectionButton->setEnabled(true);
    liveStreamTargetsList->setEnabled(true);
    liveStreamUrlLineEdit->setEnabled(!hasActiveStreams);  // 添加：直播时禁用URL输入

    if (!hasActiveStreams) {
        resumeLiveStreamButton->setEnabled(false);
    }
}

void MainWindow::updateLiveStreamParams()
{
    int bitrate = liveBitrateSpinBox->value() * 1000;
    int fps = liveFpsSpinBox->value();
    QSize resolution = liveResolutionCombo->currentData().toSize();

    videoEncoder->setBitrate(bitrate);
    videoEncoder->setFPS(fps);
    videoEncoder->setResolution(resolution.width(), resolution.height());

    logSystemMessage(QString("更新直播参数: %1x%2, %3kbps, %4fps")
                     .arg(resolution.width()).arg(resolution.height())
                     .arg(bitrate/1000).arg(fps));
}



void MainWindow::onProcessVideoSelectorChanged(int index)
{
    if (index <= 0) {
        processVideoFilesWidget->clear();
        return;
    }

    int processId = processVideoSelector->itemData(index).toInt();
    refreshProcessVideoFiles(processId);
}

void MainWindow::refreshProcessVideoList()
{
    // 请求所有进程更新其视频文件列表
    for (auto it = clientSockets.begin(); it != clientSockets.end(); ++it) {
        int processId = it.key();
        if (processId != 0) { // 不包括备机
            QTcpSocket *socket = it.value();
            socket->write("REQUEST_VIDEO_FILE_LIST:\n");
        }
    }
    logSystemMessage("已请求所有进程更新视频文件列表");
}

void MainWindow::refreshProcessVideoFiles(int processId)
{
    if (processVideoFiles.contains(processId)) {
        const QList<ProcessVideoFileInfo> &files = processVideoFiles[processId];

        processVideoFilesWidget->clear();
        for (const ProcessVideoFileInfo &file : files) {
            QString displayText = QString("%1 (%2 MB) - %3")
                    .arg(file.fileName)
                    .arg(file.fileSize / (1024 * 1024))
                    .arg(file.createdTime.toString("yyyy-MM-dd hh:mm"));

            QListWidgetItem *item = new QListWidgetItem(displayText);
            item->setData(Qt::UserRole, file.filePath);
            item->setData(Qt::UserRole + 1, processId);
            processVideoFilesWidget->addItem(item);
        }
    }
}

void MainWindow::playSelectedProcessVideo()
{
    QListWidgetItem *currentItem = processVideoFilesWidget->currentItem();
    if (!currentItem) {
        QMessageBox::warning(this, "警告", "请先选择要播放的视频文件");
        return;
    }

    QString filePath = currentItem->data(Qt::UserRole).toString();
    int processId = currentItem->data(Qt::UserRole + 1).toInt();

    // 发送播放命令给对应进程
    if (clientSockets.contains(processId)) {
        QTcpSocket *socket = clientSockets[processId];

        //        // 1. 发送传统的播放视频文件命令（保持兼容性）
        //        QString playCommand = QString("PLAY_VIDEO_FILE:%1\n").arg(filePath);
        //        socket->write(playCommand.toUtf8());

        // 2. 发送新的视频控制命令，设置文件并播放
        QString setFileCommand = QString("VIDEO_CONTROL:SET_FILE:%1\n").arg(filePath);
        socket->write(setFileCommand.toUtf8());

        QString playControlCommand = QString("VIDEO_CONTROL:PLAY\n");
        socket->write(playControlCommand.toUtf8());

        logSystemMessage(QString("要求进程ID:%1 播放视频: %2").arg(processId).arg(QFileInfo(filePath).fileName()));
        logProcessMessage(processId, QString("播放视频文件: %1").arg(QFileInfo(filePath).fileName()), true);
        logProcessMessage(processId, QString("设置视频文件并播放: %1").arg(QFileInfo(filePath).fileName()), true);
    }
}

void MainWindow::deleteSelectedProcessVideo()
{
    QListWidgetItem *currentItem = processVideoFilesWidget->currentItem();
    if (!currentItem) {
        QMessageBox::warning(this, "警告", "请先选择要删除的视频文件");
        return;
    }

    QString filePath = currentItem->data(Qt::UserRole).toString();
    int processId = currentItem->data(Qt::UserRole + 1).toInt();
    QString fileName = QFileInfo(filePath).fileName();

    int ret = QMessageBox::question(this, "确认删除",
                                    QString("确定要删除进程 %1 中的文件 %2 吗？").arg(processId).arg(fileName),
                                    QMessageBox::Yes | QMessageBox::No);

    if (ret == QMessageBox::Yes) {
        if (clientSockets.contains(processId)) {
            QTcpSocket *socket = clientSockets[processId];
            QString deleteCommand = QString("DELETE_VIDEO_FILE:%1\n").arg(filePath);
            socket->write(deleteCommand.toUtf8());

            logSystemMessage(QString("要求进程ID:%1 删除视频: %2").arg(processId).arg(fileName));
            logProcessMessage(processId, QString("删除视频文件: %1").arg(fileName), true);
        }
    }
}


void MainWindow::onLiveFrameEncoded(const QByteArray &data)
{
    if (activeLiveStreams.isEmpty()) {
        return;
    }

    // 向所有活跃的直播目标发送帧数据
    QList<int> failedTargets;

    for (auto it = activeLiveStreams.begin(); it != activeLiveStreams.end(); ++it) {
        int targetId = it.key();

        if (!clientSockets.contains(targetId)) {
            logSystemMessage(QString("直播目标进程ID:%1 已断开，停止直播").arg(targetId));
            failedTargets.append(targetId);
            continue;
        }

        QTcpSocket *socket = clientSockets[targetId];

        // 检查网络缓冲区状态，避免积压
        if (socket->bytesToWrite() > 2 * 1024 * 1024) { // 2MB缓冲区限制
            static QMap<int, int> dropCountMap;
            dropCountMap[targetId]++;
            if (dropCountMap[targetId] % 10 == 0) {
                logSystemMessage(QString("进程ID:%1 网络拥塞，已丢弃 %2 帧").arg(targetId).arg(dropCountMap[targetId]));
            }
            continue; // 丢帧而不是阻塞
        }

        // 构造直播帧数据包：LIVE_FRAME:size:data
        QString header = QString("LIVE_FRAME:%1:").arg(data.size());
        QByteArray packet;
        packet.reserve(header.size() + data.size());
        packet.append(header.toUtf8());
        packet.append(data);

        qint64 bytesWritten = socket->write(packet);
        if (bytesWritten == -1) {
            logSystemMessage(QString("向进程ID:%1 的直播数据发送失败").arg(targetId));
            failedTargets.append(targetId);
            continue;
        }
    }

    // 清理失败的目标
    for (int targetId : failedTargets) {
        removeLiveStreamStatus(targetId);
    }

    // 如果没有活跃的直播了，停止编码
    if (activeLiveStreams.isEmpty()) {
        hasActiveLiveStreams = false;
        updateLiveStreamUIState(false);
        stopLocalPreview();
    }
}


void MainWindow::onVideoSourceLoaded()
{
    QString source = videoEncoder->getCurrentSource();
    logSystemMessage(QString("直播源加载成功: %1").arg(source));
}

void MainWindow::onVideoSourceFinished()
{
    logSystemMessage("直播源播放结束或连接断开");

    if (hasActiveLiveStreams) {
        QMessageBox::warning(this, "连接断开", "直播流连接已断开");
        stopAllLiveStreaming();
    }
}


void MainWindow::setupVideoComponents()
{
    if (!videoEncoder->initialize(640, 480, 30, 800000)) {
        logSystemMessage("警告: 视频编码器初始化失败");
    } else {
        logSystemMessage("视频编码器初始化成功");
    }

    if (!videoDecoder->initialize()) {
        logSystemMessage("警告: 视频解码器初始化失败");
    } else {
        logSystemMessage("视频解码器初始化成功");
    }

    // 连接直播编码器信号
    connect(videoEncoder, &VideoEncoder::frameEncoded, this, &MainWindow::onLiveFrameEncoded, Qt::QueuedConnection);
    connect(videoEncoder, &VideoEncoder::rawFrameReady, this, &MainWindow::onRawFrameReady, Qt::QueuedConnection);
    connect(videoEncoder, &VideoEncoder::error, this, [this](const QString &error) {
        logSystemMessage(QString("视频编码错误: %1").arg(error));
        if (hasActiveLiveStreams) {
            QTimer::singleShot(0, this, [this]() {
                stopAllLiveStreaming();
            });
        }
    }, Qt::QueuedConnection);

    connect(videoEncoder, &VideoEncoder::sourceLoaded, this, &MainWindow::onVideoSourceLoaded, Qt::QueuedConnection);
    connect(videoEncoder, &VideoEncoder::sourceFinished, this, &MainWindow::onVideoSourceFinished, Qt::QueuedConnection);
}

void MainWindow::browseTransferFile()
{
    QString fileName = QFileDialog::getOpenFileName(this,
                                                    "选择要传输的视频文件", "",
                                                    "视频文件 (*.mp4 *.avi *.mkv *.mov *.wmv *.flv *.webm);;所有文件 (*)");

    if (!fileName.isEmpty()) {
        transferFileLineEdit->setText(fileName);
        logSystemMessage(QString("选择传输文件: %1").arg(fileName));
    }
}

void MainWindow::selectAllFileTargets()
{
    for (int i = 0; i < fileTransferTargetsList->count(); ++i) {
        fileTransferTargetsList->item(i)->setSelected(true);
    }
}

void MainWindow::clearFileTargetSelection()
{
    fileTransferTargetsList->clearSelection();
}

void MainWindow::updateFileTargetsList()
{
    if (!fileTransferTargetsList) {
        return;
    }

    // 保存当前选中的项目
    QList<int> selectedProcessIds;
    QList<QListWidgetItem*> selectedItems = fileTransferTargetsList->selectedItems();
    for (QListWidgetItem* item : selectedItems) {
        selectedProcessIds.append(item->data(Qt::UserRole).toInt());
    }

    // 清空并重新构建列表
    fileTransferTargetsList->clear();

    for (auto it = clientSockets.begin(); it != clientSockets.end(); ++it) {
        int processId = it.key();
        if (processId != 0) { // 不包括备机
            QListWidgetItem* item = new QListWidgetItem();
            item->setText(QString("进程 %1").arg(processId));
            item->setData(Qt::UserRole, processId);

            // 检查进程状态
            bool isConnected = (it.value() && it.value()->state() == QAbstractSocket::ConnectedState);
            bool hasActiveTransfer = activeFileTransfers.contains(processId);

            if (!isConnected) {
                // 连接断开状态 - 禁用选择
                item->setText(QString("进程 %1 (连接断开)").arg(processId));
                item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
                item->setForeground(QColor(128, 128, 128));
                item->setBackground(QColor(245, 245, 245));
            } else if (hasActiveTransfer) {
                //  正在传输状态 - 允许选择（用于停止传输）
                item->setText(QString("进程 %1 (传输中)").arg(processId));
                item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                item->setForeground(QColor(255, 140, 0)); // 橙色
                item->setBackground(QColor(255, 248, 220)); // 浅橙色背景

                // 传输中的项目可以被选中（用于停止操作）
                if (selectedProcessIds.contains(processId)) {
                    item->setSelected(true);
                }
            } else {
                // 正常可用状态
                item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);

                // 恢复之前的选中状态
                if (selectedProcessIds.contains(processId)) {
                    item->setSelected(true);
                }
            }

            fileTransferTargetsList->addItem(item);
        }
    }
}


void MainWindow::startMultiFileTransfer()
{
    QString filePath = transferFileLineEdit->text().trimmed();
    if (filePath.isEmpty()) {
        QMessageBox::warning(this, "警告", "请选择要传输的视频文件");
        return;
    }

    QFileInfo fileInfo(filePath);
    if (!fileInfo.exists()) {
        QMessageBox::warning(this, "警告", "文件不存在");
        return;
    }

    QList<int> selectedTargets = getSelectedFileTargets();
    if (selectedTargets.isEmpty()) {
        QMessageBox::warning(this, "警告", "请至少选择一个目标进程");
        return;
    }

    // 检查是否有目标正在传输
    QStringList busyTargets;
    for (int targetId : selectedTargets) {
        if (activeFileTransfers.contains(targetId)) {
            busyTargets.append(QString::number(targetId));
        }
    }

    if (!busyTargets.isEmpty()) {
        QMessageBox::warning(this, "警告",
                             QString("以下进程正在传输文件: %1\n请先停止这些传输或选择其他进程")
                             .arg(busyTargets.join(", ")));
        return;
    }

    // 开始多目标传输
    int successCount = 0;
    for (int targetId : selectedTargets) {
        if (!clientSockets.contains(targetId)) {
            logSystemMessage(QString("进程ID:%1 未连接，跳过传输").arg(targetId));
            continue;
        }

        QTcpSocket *socket = clientSockets[targetId];
        if (socket->state() != QAbstractSocket::ConnectedState) {
            logSystemMessage(QString("进程ID:%1 连接异常，跳过传输").arg(targetId));
            continue;
        }

        // 创建传输状态
        createFileTransferStatus(targetId, filePath);

        FileTransferStatus* transfer = activeFileTransfers[targetId];
        if (!transfer->file.open(QIODevice::ReadOnly)) {
            logSystemMessage(QString("无法打开文件进行传输到进程ID:%1").arg(targetId));
            removeFileTransferStatus(targetId);
            continue;
        }

        // 发送文件传输开始命令
        QString startCommand = QString("VIDEO_FILE_TRANSFER_START:%1:%2:%3\n")
                .arg(fileInfo.fileName())
                .arg(transfer->totalSize)
                .arg(transfer->totalChunks);

        socket->write(startCommand.toUtf8());

        // 预读数据块
        prepareTransferChunks(transfer);  // 修改：传递transfer参数

        successCount++;
        logSystemMessage(QString("开始向进程ID:%1 传输文件: %2").arg(targetId).arg(fileInfo.fileName()));
        logProcessMessage(targetId, "开始接收文件传输", true);
    }

    if (successCount > 0) {
        hasActiveFileTransfers = true;
        updateFileTransferUIState(true);

        // 启动传输定时器
        if (!multiTransferTimer->isActive()) {
            multiTransferTimer->start();
        }

        logSystemMessage(QString("成功启动 %1 个文件传输任务").arg(successCount));
    } else {
        QMessageBox::warning(this, "错误", "没有成功启动任何文件传输");
    }
}

void MainWindow::removeFileTransferStatus(int targetId)
{
    if (!activeFileTransfers.contains(targetId)) {
        return;
    }

    FileTransferStatus* transfer = activeFileTransfers[targetId];

    // 关闭文件
    if (transfer->file.isOpen()) {
        transfer->file.close();
    }

    // 移除UI元素
    if (transfer->progressBar && transfer->progressBar->parent()) {
        transfer->progressBar->parent()->deleteLater();
    }

    // 清理传输状态
    delete transfer;
    activeFileTransfers.remove(targetId);
}

void MainWindow::removeLiveStreamStatus(int targetId)
{
    if (!activeLiveStreams.contains(targetId)) {
        return;
    }

    LiveStreamStatus* liveStream = activeLiveStreams[targetId];

    // 移除UI元素
    if (liveStream->statusLabel && liveStream->statusLabel->parent()) {
        liveStream->statusLabel->parent()->deleteLater();
    }

    // 清理直播状态
    delete liveStream;
    activeLiveStreams.remove(targetId);
}

void MainWindow::createFileTransferStatus(int targetId, const QString &filePath)
{
    FileTransferStatus* transfer = new FileTransferStatus();
    transfer->targetId = targetId;
    transfer->filePath = filePath;

    QFileInfo fileInfo(filePath);
    transfer->fileName = fileInfo.fileName();
    transfer->totalSize = fileInfo.size();
    transfer->totalChunks = (transfer->totalSize + CHUNK_SIZE - 1) / CHUNK_SIZE;
    transfer->file.setFileName(filePath);
    transfer->speedTimer.start();

    // 创建UI元素
    QWidget* statusWidget = new QWidget();
    QVBoxLayout* statusLayout = new QVBoxLayout(statusWidget);
    statusLayout->setContentsMargins(5, 5, 5, 5);

    QLabel* titleLabel = new QLabel(QString("进程 %1: %2").arg(targetId).arg(transfer->fileName));
    titleLabel->setStyleSheet("font-weight: bold; color: #2e7d32;");

    transfer->progressBar = new QProgressBar();
    transfer->progressBar->setRange(0, 100);
    transfer->progressBar->setValue(0);

    transfer->statusLabel = new QLabel("准备传输...");
    transfer->statusLabel->setStyleSheet("font-size: 10px; color: #666;");

    statusLayout->addWidget(titleLabel);
    statusLayout->addWidget(transfer->progressBar);
    statusLayout->addWidget(transfer->statusLabel);

    fileTransferStatusLayout->addWidget(statusWidget);

    activeFileTransfers[targetId] = transfer;
}

QList<int> MainWindow::getSelectedFileTargets()
{
    QList<int> selectedTargets;
    QList<QListWidgetItem*> selectedItems = fileTransferTargetsList->selectedItems();

    for (QListWidgetItem* item : selectedItems) {
        int targetId = item->data(Qt::UserRole).toInt();
        selectedTargets.append(targetId);
    }

    return selectedTargets;
}

void MainWindow::selectAllLiveTargets()
{
    for (int i = 0; i < liveStreamTargetsList->count(); ++i) {
        liveStreamTargetsList->item(i)->setSelected(true);
    }
}

void MainWindow::clearLiveTargetSelection()
{
    liveStreamTargetsList->clearSelection();
}

QList<int> MainWindow::getSelectedLiveTargets()
{
    QList<int> selectedTargets;
    QList<QListWidgetItem*> selectedItems = liveStreamTargetsList->selectedItems();

    for (QListWidgetItem* item : selectedItems) {
        int targetId = item->data(Qt::UserRole).toInt();
        selectedTargets.append(targetId);
    }

    return selectedTargets;
}

void MainWindow::updateLiveTargetsList()
{
    if (!liveStreamTargetsList) {
        return;
    }

    // 保存当前选中的项目
    QList<int> selectedProcessIds;
    QList<QListWidgetItem*> selectedItems = liveStreamTargetsList->selectedItems();
    for (QListWidgetItem* item : selectedItems) {
        selectedProcessIds.append(item->data(Qt::UserRole).toInt());
    }

    // 清空并重新构建列表
    liveStreamTargetsList->clear();

    for (auto it = clientSockets.begin(); it != clientSockets.end(); ++it) {
        int processId = it.key();
        if (processId != 0) { // 不包括备机
            QListWidgetItem* item = new QListWidgetItem();
            item->setText(QString("进程 %1").arg(processId));
            item->setData(Qt::UserRole, processId);

            // 检查进程状态
            bool isConnected = (it.value() && it.value()->state() == QAbstractSocket::ConnectedState);
            bool hasActiveLiveStream = activeLiveStreams.contains(processId);

            if (!isConnected) {
                // 连接断开状态 - 禁用选择
                item->setText(QString("进程 %1 (连接断开)").arg(processId));
                item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
                item->setForeground(QColor(128, 128, 128));
                item->setBackground(QColor(245, 245, 245));
            } else if (hasActiveLiveStream) {
                //  正在直播状态 - 允许选择（用于停止直播）
                item->setText(QString("进程 %1 (直播中)").arg(processId));
                item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                item->setForeground(QColor(76, 175, 80)); // 绿色
                item->setBackground(QColor(232, 245, 233)); // 浅绿色背景

                // 直播中的项目可以被选中（用于停止操作）
                if (selectedProcessIds.contains(processId)) {
                    item->setSelected(true);
                }
            } else {
                // 正常可用状态
                item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);

                // 恢复之前的选中状态
                if (selectedProcessIds.contains(processId)) {
                    item->setSelected(true);
                }
            }

            liveStreamTargetsList->addItem(item);
        }
    }
}

QList<int> MainWindow::getAvailableProcessIds() const
{
    QList<int> availableIds;

    for (auto it = clientSockets.begin(); it != clientSockets.end(); ++it) {
        int processId = it.key();
        if (processId != 0) { // 不包括备机
            QTcpSocket* socket = it.value();
            if (socket && socket->state() == QAbstractSocket::ConnectedState) {
                availableIds.append(processId);
            }
        }
    }

    return availableIds;
}

QList<int> MainWindow::getBusyProcessIds() const
{
    QList<int> busyIds;

    // 添加正在文件传输的进程
    for (auto it = activeFileTransfers.begin(); it != activeFileTransfers.end(); ++it) {
        if (!busyIds.contains(it.key())) {
            busyIds.append(it.key());
        }
    }

    // 添加正在直播的进程
    for (auto it = activeLiveStreams.begin(); it != activeLiveStreams.end(); ++it) {
        if (!busyIds.contains(it.key())) {
            busyIds.append(it.key());
        }
    }

    return busyIds;
}

void MainWindow::startMultiLiveStreaming()
{
    QString streamUrl = liveStreamUrlLineEdit->text().trimmed();
    if (streamUrl.isEmpty()) {
        QMessageBox::warning(this, "警告", "请输入直播流URL");
        return;
    }

    QList<int> selectedTargets = getSelectedLiveTargets();
    if (selectedTargets.isEmpty()) {
        QMessageBox::warning(this, "警告", "请至少选择一个目标进程");
        return;
    }

    // 检查是否有目标正在直播
    QStringList busyTargets;
    for (int targetId : selectedTargets) {
        if (activeLiveStreams.contains(targetId)) {
            busyTargets.append(QString::number(targetId));
        }
    }

    if (!busyTargets.isEmpty()) {
        QMessageBox::warning(this, "警告",
                             QString("以下进程正在进行直播: %1\n请先停止这些直播或选择其他进程")
                             .arg(busyTargets.join(", ")));
        return;
    }

    // 开始多目标直播
    int successCount = 0;
    QSize currentResolution = liveResolutionCombo->currentData().toSize();
    int currentFps = liveFpsSpinBox->value();

    for (int targetId : selectedTargets) {
        if (!clientSockets.contains(targetId)) {
            logSystemMessage(QString("进程ID:%1 未连接，跳过直播").arg(targetId));
            continue;
        }

        QTcpSocket *socket = clientSockets[targetId];
        if (socket->state() != QAbstractSocket::ConnectedState) {
            logSystemMessage(QString("进程ID:%1 连接异常，跳过直播").arg(targetId));
            continue;
        }

        // 创建直播状态
        createLiveStreamStatus(targetId, streamUrl);

        // 发送直播开始命令
        QString startCommand = QString("LIVE_STREAM_START|%1|%2|%3|%4\n")
                .arg(streamUrl)
                .arg(currentResolution.width())
                .arg(currentResolution.height())
                .arg(currentFps);

        qint64 bytesWritten = socket->write(startCommand.toUtf8());
        if (bytesWritten == -1) {
            logSystemMessage(QString("向进程ID:%1 发送直播命令失败").arg(targetId));
            removeLiveStreamStatus(targetId);
            continue;
        }

        successCount++;
        logSystemMessage(QString("开始向进程ID:%1 转发直播流: %2").arg(targetId).arg(streamUrl));
        logProcessMessage(targetId, "开始接收直播流URL", true);
    }

    if (successCount > 0) {
        hasActiveLiveStreams = true;
        updateLiveStreamUIState(true);

        // 启动本地预览（只需要一次）
        startLocalPreview(streamUrl);

        logSystemMessage(QString("成功启动 %1 个直播传输任务").arg(successCount));
    } else {
        QMessageBox::warning(this, "错误", "没有成功启动任何直播传输");
    }
}

void MainWindow::createLiveStreamStatus(int targetId, const QString &streamUrl)
{
    LiveStreamStatus* liveStream = new LiveStreamStatus();
    liveStream->targetId = targetId;
    liveStream->streamUrl = streamUrl;
    liveStream->resolution = liveResolutionCombo->currentData().toSize();
    liveStream->fps = liveFpsSpinBox->value();
    liveStream->bitrate = liveBitrateSpinBox->value() * 1000;
    liveStream->active = true;

    // 创建UI元素
    QWidget* statusWidget = new QWidget();
    QHBoxLayout* statusLayout = new QHBoxLayout(statusWidget);
    statusLayout->setContentsMargins(5, 5, 5, 5);

    QLabel* titleLabel = new QLabel(QString("进程 %1").arg(targetId));
    titleLabel->setStyleSheet("font-weight: bold; color: #1976d2; min-width: 80px;");

    liveStream->statusLabel = new QLabel("直播中...");
    liveStream->statusLabel->setStyleSheet("color: #4caf50; font-weight: bold;");

    QLabel* urlLabel = new QLabel(streamUrl);
    urlLabel->setStyleSheet("font-size: 10px; color: #666;");
    urlLabel->setWordWrap(true);

    statusLayout->addWidget(titleLabel);
    statusLayout->addWidget(liveStream->statusLabel);
    statusLayout->addWidget(urlLabel, 1);

    liveStreamStatusLayout->addWidget(statusWidget);

    activeLiveStreams[targetId] = liveStream;
}




void MainWindow::prepareTransferChunks(FileTransferStatus* transfer)
{
    if (!transfer || !transfer->file.isOpen()) {
        return;
    }

    const int QUEUE_SIZE = 50; // 预读50个块

    while (transfer->queue.size() < QUEUE_SIZE && !transfer->file.atEnd()) {
        QByteArray chunk = transfer->file.read(CHUNK_SIZE);
        if (!chunk.isEmpty()) {
            transfer->queue.enqueue(chunk);
        }
    }

    qDebug() << QString("进程ID:%1 预读了 %2 个数据块到队列")
                .arg(transfer->targetId)
                .arg(transfer->queue.size());
}

void MainWindow::stopFileTransfer()
{
    QList<int> selectedTargets = getSelectedFileTargets();
    if (selectedTargets.isEmpty()) {
        QMessageBox::warning(this, "警告", "请选择要停止的传输目标");
        return;
    }

    int stopCount = 0;
    for (int targetId : selectedTargets) {
        if (!activeFileTransfers.contains(targetId)) {
            continue;
        }

        if (clientSockets.contains(targetId)) {
            QTcpSocket *socket = clientSockets[targetId];
            socket->write("VIDEO_FILE_TRANSFER_STOP:\n");
            logProcessMessage(targetId, "文件传输已停止", true);
        }

        removeFileTransferStatus(targetId);
        stopCount++;
        logSystemMessage(QString("停止向进程ID:%1 的文件传输").arg(targetId));
    }

    if (stopCount > 0) {
        logSystemMessage(QString("成功停止 %1 个文件传输").arg(stopCount));

        // 如果没有活跃的传输了，更新UI状态
        if (activeFileTransfers.isEmpty()) {
            hasActiveFileTransfers = false;
            updateFileTransferUIState(false);
            if (multiTransferTimer->isActive()) {
                multiTransferTimer->stop();
            }
        }
    }
}

void MainWindow::stopAllFileTransfers()
{
    if (activeFileTransfers.isEmpty()) {
        return;
    }

    int stopCount = 0;
    QList<int> targetIds = activeFileTransfers.keys();

    for (int targetId : targetIds) {
        if (clientSockets.contains(targetId)) {
            QTcpSocket *socket = clientSockets[targetId];
            socket->write("VIDEO_FILE_TRANSFER_STOP:\n");
            logProcessMessage(targetId, "文件传输已停止", true);
        }

        removeFileTransferStatus(targetId);
        stopCount++;
        logSystemMessage(QString("停止向进程ID:%1 的文件传输").arg(targetId));
    }

    hasActiveFileTransfers = false;
    updateFileTransferUIState(false);

    if (multiTransferTimer->isActive()) {
        multiTransferTimer->stop();
    }

    logSystemMessage(QString("成功停止所有 %1 个文件传输").arg(stopCount));
}

void MainWindow::resumeFileTransfer(int targetId)
{
    if (!activeFileTransfers.contains(targetId)) {
        logSystemMessage(QString("进程ID:%1 没有活跃的文件传输可恢复").arg(targetId));
        return;
    }

    FileTransferStatus* transfer = activeFileTransfers[targetId];
    if (!transfer->paused) {
        logSystemMessage(QString("进程ID:%1 的文件传输未暂停").arg(targetId));
        return;
    }

    transfer->paused = false;
    transfer->statusLabel->setText("恢复传输中...");

    logSystemMessage(QString("已恢复向进程ID:%1 的文件传输").arg(targetId));
}

void MainWindow::pauseFileTransfer(int targetId)
{
    if (!activeFileTransfers.contains(targetId)) {
        logSystemMessage(QString("进程ID:%1 没有活跃的文件传输可暂停").arg(targetId));
        return;
    }

    FileTransferStatus* transfer = activeFileTransfers[targetId];
    if (transfer->paused) {
        logSystemMessage(QString("进程ID:%1 的文件传输已经暂停").arg(targetId));
        return;
    }

    transfer->paused = true;
    transfer->statusLabel->setText("传输已暂停");

    logSystemMessage(QString("已暂停向进程ID:%1 的文件传输").arg(targetId));
}

void MainWindow::transferFileChunk()
{
    if (activeFileTransfers.isEmpty()) {
        return;
    }

    QList<int> completedTransfers;
    QList<int> failedTransfers;

    for (auto it = activeFileTransfers.begin(); it != activeFileTransfers.end(); ++it) {
        int targetId = it.key();
        FileTransferStatus* transfer = it.value();

        if (transfer->paused || !transfer->file.isOpen()) {
            continue;
        }

        if (!clientSockets.contains(targetId)) {
            logSystemMessage(QString("传输目标进程ID:%1 已断开连接，停止传输").arg(targetId));
            failedTransfers.append(targetId);
            continue;
        }

        QTcpSocket *socket = clientSockets[targetId];

        // 自适应流控检查
        if (!checkAdaptiveFlowControl(transfer, socket)) {
            continue;  // 跳过本次传输
        }

        // 发送数据
        if (!sendAdaptiveChunk(transfer, socket, targetId)) {
            failedTransfers.append(targetId);
            continue;
        }

        // 更新进度显示 - 每次发送后都更新
        updateFileTransferProgress(targetId);

        // 检查是否完成
        if (transfer->queue.isEmpty()) {
            prepareTransferChunks(transfer);
            if (transfer->queue.isEmpty()) {
                completedTransfers.append(targetId);
            }
        }

        // 更新自适应控制
        updateAdaptiveControl(transfer);
    }

    // 处理完成和失败的传输
    for (int targetId : completedTransfers) {
        completeFileTransfer(targetId);
    }
    for (int targetId : failedTransfers) {
        removeFileTransferStatus(targetId);
    }

    // 更新UI和定时器
    if (activeFileTransfers.isEmpty()) {
        hasActiveFileTransfers = false;
        updateFileTransferUIState(false);
        if (multiTransferTimer->isActive()) {
            multiTransferTimer->stop();
        }
    }
}


void MainWindow::updateFileTransferProgress(int targetId)
{
    if (!activeFileTransfers.contains(targetId)) {
        return;
    }

    FileTransferStatus* transfer = activeFileTransfers[targetId];
    SimpleAdaptiveControl &ac = transfer->adaptive;

    // 计算进度
    double progress = transfer->transferredSize > 0 ?
                     (double)transfer->transferredSize / transfer->totalSize * 100 : 0;

    if (transfer->progressBar) {
        transfer->progressBar->setValue(static_cast<int>(progress));
    }

    // 计算传输速度 - 使用总的传输时间
    qint64 totalElapsed = transfer->speedTimer.elapsed();
    double speed = 0;
    if (totalElapsed > 1000) {  // 至少1秒后才显示速度
        speed = (transfer->transferredSize * 1000.0) / totalElapsed;  // 字节/秒
    }

    // 更新自适应控制中的速度
    if (speed > 0) {
        ac.speedMbps = (speed * 8) / (1024 * 1024);  // 转换为Mbps
    }

    // 更新状态显示
    QString statusText = QString("传输中... %1% | %2 MB/s | 块大小:%3KB | 间隔:%4ms")
                        .arg(progress, 0, 'f', 1)
                        .arg(speed / (1024*1024), 0, 'f', 2)
                        .arg(ac.chunkSize / 1024.0, 0, 'f', 1)
                        .arg(ac.sendInterval);
    if (transfer->statusLabel) {
        transfer->statusLabel->setText(statusText);
    }

    // 重置单次传输计数
    transfer->bytesTransferredSinceLastUpdate = 0;
}


bool MainWindow::checkAdaptiveFlowControl(FileTransferStatus* transfer, QTcpSocket* socket)
{
    SimpleAdaptiveControl &ac = transfer->adaptive;
    qint64 bufferSize = socket->bytesToWrite();

    // 基本的缓冲区检查
    if (bufferSize > MAX_BUFFER_SIZE) {
        if (!transfer->paused) {
            transfer->paused = true;
            transfer->statusLabel->setText("网络拥塞，自适应调整中...");

            // 网络拥塞时的处理
            ac.sendInterval = std::min(ac.MAX_INTERVAL, ac.sendInterval * 2);  // 减慢发送
            ac.chunkSize = std::max(ac.MIN_CHUNK, ac.chunkSize / 2);          // 减小块大小
            ac.stableCount = 0;  // 重置稳定计数
        }
        return false;
    }

    // 网络恢复检查
    if (transfer->paused && bufferSize < MAX_BUFFER_SIZE / 4) {
        transfer->paused = false;
        transfer->statusLabel->setText("网络恢复，继续传输...");
    }

    return !transfer->paused;
}

bool MainWindow::sendAdaptiveChunk(FileTransferStatus* transfer, QTcpSocket* socket, int targetId)
{
    if (transfer->queue.isEmpty()) {
        prepareTransferChunks(transfer);
        if (transfer->queue.isEmpty()) {
            return true;  // 传输完成，不是错误
        }
    }

    SimpleAdaptiveControl &ac = transfer->adaptive;

    // 根据当前块大小获取数据
    QByteArray chunk = getAdaptiveChunk(transfer, ac.chunkSize);

    // 构建数据包
    QString header = QString("VIDEO_FILE_DATA:%1:%2:").arg(transfer->currentChunk).arg(chunk.size());
    QByteArray packet;
    packet.reserve(header.size() + chunk.size());
    packet.append(header.toUtf8());
    packet.append(chunk);

    // 发送数据
    qint64 bytesWritten = socket->write(packet);
    if (bytesWritten == -1) {
        logSystemMessage(QString("向进程ID:%1 网络写入错误").arg(targetId));
        return false;
    }

    // 更新传输统计
    transfer->transferredSize += chunk.size();
    transfer->bytesTransferredSinceLastUpdate += chunk.size();
    transfer->currentChunk++;

    // 继续预读数据
    if (transfer->queue.size() < 10) {
        prepareTransferChunks(transfer);
    }

    return true;
}

QByteArray MainWindow::getAdaptiveChunk(FileTransferStatus* transfer, int targetSize)
{
    if (transfer->queue.isEmpty()) {
        return QByteArray();
    }

    QByteArray chunk = transfer->queue.dequeue();

    // 如果块太大，分割它
    if (chunk.size() > targetSize) {
        QByteArray remaining = chunk.mid(targetSize);
        chunk = chunk.left(targetSize);
        transfer->queue.prepend(remaining);
    }
    // 如果块太小，尝试合并下一个块
    else if (chunk.size() < targetSize / 2 && !transfer->queue.isEmpty()) {
        QByteArray nextChunk = transfer->queue.dequeue();
        if (chunk.size() + nextChunk.size() <= targetSize) {
            chunk.append(nextChunk);
        } else {
            transfer->queue.prepend(nextChunk);
        }
    }

    return chunk;
}

void MainWindow::updateAdaptiveControl(FileTransferStatus* transfer)
{
    SimpleAdaptiveControl &ac = transfer->adaptive;
    qint64 currentTime = QDateTime::currentMSecsSinceEpoch();

    // 每500ms调整一次参数
    if (currentTime - ac.lastAdjustTime < 500) {
        return;
    }

    // 计算当前传输速度
    qint64 elapsed = transfer->speedTimer.elapsed();
    if (elapsed > 100 && transfer->bytesTransferredSinceLastUpdate > 0) {
        double speedBps = (transfer->bytesTransferredSinceLastUpdate * 1000.0) / elapsed;
        ac.speedMbps = (speedBps * 8) / (1024 * 1024);  // 转换为Mbps
    }

    // 记录速度历史
    ac.speedHistory.enqueue(ac.speedMbps);
    if (ac.speedHistory.size() > 10) {
        ac.speedHistory.dequeue();
    }

    // 分析网络状况并调整参数
    analyzeAndAdjust(transfer);

    ac.lastAdjustTime = currentTime;
}

void MainWindow::analyzeAndAdjust(FileTransferStatus* transfer)
{
    SimpleAdaptiveControl &ac = transfer->adaptive;

    if (ac.speedHistory.size() < 3) {
        return;  // 数据不足，不调整
    }

    // 计算平均速度和速度趋势
    double avgSpeed = 0;
    double recentSpeed = 0;

    for (int i = 0; i < ac.speedHistory.size(); i++) {
        avgSpeed += ac.speedHistory[i];
        if (i >= ac.speedHistory.size() - 3) {  // 最近3次的平均
            recentSpeed += ac.speedHistory[i];
        }
    }
    avgSpeed /= ac.speedHistory.size();
    recentSpeed /= 3;

    // 判断网络状况
    bool isSpeedStable = std::abs(recentSpeed - avgSpeed) < avgSpeed * 0.1;  // 10%波动内认为稳定
    bool isSpeedIncreasing = recentSpeed > avgSpeed * 1.1;
    bool isSpeedDecreasing = recentSpeed < avgSpeed * 0.9;

    if (isSpeedStable) {
        ac.stableCount++;
        // 网络稳定时，尝试优化参数
        if (ac.stableCount > 5) {  // 连续5次稳定
            optimizeForStableNetwork(transfer);
        }
    } else {
        ac.stableCount = 0;

        if (isSpeedDecreasing) {
            // 速度下降，保守调整
            ac.sendInterval = std::min(ac.MAX_INTERVAL, ac.sendInterval + 2);
            ac.chunkSize = std::max(ac.MIN_CHUNK, ac.chunkSize - 1024);

            updateTransferStatus(transfer, "网络波动，降低传输强度");
        } else if (isSpeedIncreasing) {
            // 速度上升，可以稍微激进一些
            ac.sendInterval = std::max(ac.MIN_INTERVAL, ac.sendInterval - 1);
            ac.chunkSize = std::min(ac.MAX_CHUNK, ac.chunkSize + 2048);

            updateTransferStatus(transfer, "网络改善，提高传输效率");
        }
    }

    // 更新定时器间隔
    if (multiTransferTimer->isActive()) {
        multiTransferTimer->setInterval(ac.sendInterval);
    }
}

void MainWindow::optimizeForStableNetwork(FileTransferStatus* transfer)
{
    SimpleAdaptiveControl &ac = transfer->adaptive;

    // 在稳定网络下，寻找最优参数
    if (ac.speedMbps > 10.0) {  // 高速网络
        ac.sendInterval = ac.MIN_INTERVAL;
        ac.chunkSize = ac.MAX_CHUNK;
        updateTransferStatus(transfer, "高速稳定网络，最大传输效率");
    } else if (ac.speedMbps > 1.0) {  // 中速网络
        ac.sendInterval = 5;
        ac.chunkSize = 16384;
        updateTransferStatus(transfer, "中速稳定网络，平衡模式");
    } else {  // 低速网络
        ac.sendInterval = 15;
        ac.chunkSize = 4096;
        updateTransferStatus(transfer, "低速稳定网络，保守传输");
    }
}

void MainWindow::updateTransferStatus(FileTransferStatus* transfer, const QString& message)
{
    if (transfer->statusLabel) {
        QString status = QString("%1 (%.2f Mbps)").arg(message).arg(transfer->adaptive.speedMbps);
        transfer->statusLabel->setText(status);
    }
}


void MainWindow::completeFileTransfer(int targetId)
{
    if (!activeFileTransfers.contains(targetId)) {
        return;
    }

    FileTransferStatus* transfer = activeFileTransfers[targetId];

    // 发送传输结束命令
    if (clientSockets.contains(targetId)) {
        QTcpSocket *socket = clientSockets[targetId];
        socket->write("VIDEO_FILE_TRANSFER_END:\n");
        socket->flush();
        logProcessMessage(targetId, "文件传输完成", true);
    }

    // 计算总传输时间和平均速度
    qint64 totalTime = transfer->speedTimer.elapsed();
    double avgSpeed = totalTime > 0 ? (double)transfer->totalSize / totalTime * 1000.0 / (1024.0 * 1024.0) : 0.0;

    QString completionMessage = QString("传输完成 - 平均速度: %1 MB/s - 总时间: %2秒")
            .arg(avgSpeed, 0, 'f', 2)
            .arg(totalTime / 1000.0, 0, 'f', 1);

    transfer->statusLabel->setText(completionMessage);
    transfer->statusLabel->setStyleSheet("font-size: 10px; color: #4caf50; font-weight: bold;");

    logSystemMessage(QString("向进程ID:%1 的文件传输完成: %2 (%3)")
                     .arg(targetId).arg(transfer->fileName).arg(completionMessage));

    // 3秒后移除状态显示
    QTimer::singleShot(3000, this, [this, targetId]() {
        removeFileTransferStatus(targetId);
    });
}





void MainWindow::updateFileTransferUIState(bool hasActiveTransfers)
{
    startMultiFileTransferButton->setEnabled(!hasActiveTransfers);
    stopFileTransferButton->setEnabled(hasActiveTransfers);
    stopAllFileTransfersButton->setEnabled(hasActiveTransfers);
    browseTransferFileButton->setEnabled(!hasActiveTransfers);
    selectAllFileTargetsButton->setEnabled(true);
    clearFileTargetSelectionButton->setEnabled(true);
    fileTransferTargetsList->setEnabled(true);
}


void MainWindow::testLiveStreamConnection()
{
    QString streamUrl = liveStreamUrlLineEdit->text().trimmed();
    if (streamUrl.isEmpty()) {
        QMessageBox::warning(this, "警告", "请输入直播流URL");
        return;
    }

    testLiveStreamButton->setEnabled(false);
    testLiveStreamButton->setText("测试中...");

    logSystemMessage(QString("测试直播流连接: %1").arg(streamUrl));

    QTimer::singleShot(100, this, [this, streamUrl]() {
        testStreamAsync(streamUrl);
    });
}


void MainWindow::testStreamAsync(const QString &streamUrl)
{
    QMediaPlayer *testPlayer = new QMediaPlayer(this);

    QTimer *timeoutTimer = new QTimer(this);
    timeoutTimer->setSingleShot(true);
    timeoutTimer->setInterval(10000);

    connect(timeoutTimer, &QTimer::timeout, this, [this, testPlayer, timeoutTimer]() {
        testPlayer->stop();
        testPlayer->deleteLater();
        timeoutTimer->deleteLater();

        testLiveStreamButton->setEnabled(true);
        testLiveStreamButton->setText("测试连接");

        QMessageBox::warning(this, "连接测试失败", "连接超时（10秒）");
        logSystemMessage("直播流连接测试超时");
    });

    connect(testPlayer, &QMediaPlayer::mediaStatusChanged, this,
            [this, streamUrl, testPlayer, timeoutTimer](QMediaPlayer::MediaStatus status) {
        if (status == QMediaPlayer::LoadedMedia || status == QMediaPlayer::BufferedMedia) {
            timeoutTimer->stop();
            testPlayer->stop();
            testPlayer->deleteLater();
            timeoutTimer->deleteLater();

            testLiveStreamButton->setEnabled(true);
            testLiveStreamButton->setText("测试连接");

            QMessageBox::information(this, "连接测试成功",
                                     QString("成功连接到直播流:\n%1").arg(streamUrl));
            logSystemMessage("直播流连接测试成功");
        }
    });

    connect(testPlayer, QOverload<QMediaPlayer::Error>::of(&QMediaPlayer::error),
            this, [this, streamUrl, testPlayer, timeoutTimer](QMediaPlayer::Error error) {
        timeoutTimer->stop();
        testPlayer->deleteLater();
        timeoutTimer->deleteLater();

        testLiveStreamButton->setEnabled(true);
        testLiveStreamButton->setText("测试连接");

        QMessageBox::warning(this, "连接测试失败",
                             QString("无法连接到直播流:\n%1\n\n错误: %2")
                             .arg(streamUrl).arg(testPlayer->errorString()));
        logSystemMessage(QString("直播流连接测试失败: %1").arg(testPlayer->errorString()));
    });

    timeoutTimer->start();
    testPlayer->setMedia(QUrl(streamUrl));
    testPlayer->play();
}

void MainWindow::createStandbyProcess()
{
    //  关键检查是否已有备机正在运行
    if (standbyProcess && standbyProcess->state() == QProcess::Running &&
            clientSockets.contains(0) && isStandbyActive) {
        logSystemMessage("备机已存在且正常运行，跳过创建");
        return;
    }

    //  检查是否有刚完成替换的进程，避免冲突
    bool hasRecentReplacement = false;
    qint64 currentTime = QDateTime::currentMSecsSinceEpoch();

    // 检查最近5秒内是否有替换完成
    for (auto it = clientSockets.begin(); it != clientSockets.end(); ++it) {
        int processId = it.key();
        if (processId != 0 && lastHeartbeat.contains(processId)) {
            qint64 lastTime = lastHeartbeat[processId];
            if (currentTime - lastTime < 5000) { // 5秒内有活动
                hasRecentReplacement = true;
                break;
            }
        }
    }

    if (hasRecentReplacement) {
        logSystemMessage("检测到最近有进程替换活动，延迟创建备机");
        QTimer::singleShot(3000, this, &MainWindow::createStandbyProcess);
        return;
    }

    //  清理旧的备机进程，但要确保不是已替换的进程
    if (standbyProcess) {
        if (standbyProcess->state() != QProcess::NotRunning) {
            // 只有在真正是备机进程时才终止
            if (standbyId == 0 || !isStandbyActive) {
                standbyProcess->terminate();
                standbyProcess->waitForFinished(3000);
                if (standbyProcess->state() != QProcess::NotRunning) {
                    standbyProcess->kill();
                }
            }
        }
        standbyProcess->deleteLater();
        standbyProcess = nullptr;
    }

    standbyProcess = new QProcess(this);
    standbyId = 0;

    connect(standbyProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &MainWindow::onStandbyProcessFinished);

    QString childProcessPath = QDir::currentPath() + "/ChildProcess";
    QStringList arguments;
    arguments << "standby" << QString::number(TCP_PORT);

    standbyProcess->start(childProcessPath, arguments);

    if (!standbyProcess->waitForStarted(3000)) {
        logSystemMessage("警告: 无法启动备机进程");
        delete standbyProcess;
        standbyProcess = nullptr;
        QTimer::singleShot(5000, this, &MainWindow::createStandbyProcess);
    } else {
        logSystemMessage("备机进程已启动，等待注册...");
        isStandbyActive = false; // 等待注册后再设为true
    }
}

void MainWindow::setupTcpServer()
{
    tcpServer = new QTcpServer(this);
    connect(tcpServer, &QTcpServer::newConnection, this, &MainWindow::onNewConnection);

    if (!tcpServer->listen(QHostAddress::Any, TCP_PORT)) {
        QMessageBox::critical(this, "错误",
                              QString("无法启动TCP服务器: %1").arg(tcpServer->errorString()));
    } else {
        logSystemMessage(QString("TCP服务器已启动，监听端口 %1").arg(TCP_PORT));
    }
}

void MainWindow::setupCommunicationUI(QVBoxLayout *parentLayout)
{
    QGroupBox *logGroupBox = new QGroupBox("通信日志", this);
    QVBoxLayout *logLayout = new QVBoxLayout(logGroupBox);

    logTabWidget = new QTabWidget(this);

    systemLog = new QTextEdit(this);
    systemLog->setReadOnly(true);
    logTabWidget->addTab(systemLog, "系统日志");

    logLayout->addWidget(logTabWidget);

    connect(logTabWidget, &QTabWidget::currentChanged, this, [this](int index) {
        if (index >= 0) {
            QString tabText = logTabWidget->tabText(index);
            if (tabText.contains(" *")) {
                tabText.remove(" *");
                logTabWidget->setTabText(index, tabText);
            }
        }
    });

    QGroupBox *sendGroupBox = new QGroupBox("发送消息", this);
    QGridLayout *sendLayout = new QGridLayout(sendGroupBox);

    QLabel *targetLabel = new QLabel("目标进程:", this);
    targetSelector = new QComboBox(this);
    targetSelector->addItem("选择进程...", -1);

    QLabel *messageLabel = new QLabel("消息内容:", this);
    messageInput = new QLineEdit(this);

    sendButton = new QPushButton("发送", this);
    broadcastButton = new QPushButton("广播给所有进程", this);

    connect(sendButton, &QPushButton::clicked, this, &MainWindow::sendMessage);
    connect(broadcastButton, &QPushButton::clicked, this, &MainWindow::broadcastMessage);

    sendLayout->addWidget(targetLabel, 0, 0);
    sendLayout->addWidget(targetSelector, 0, 1);
    sendLayout->addWidget(messageLabel, 1, 0);
    sendLayout->addWidget(messageInput, 1, 1);
    sendLayout->addWidget(sendButton, 2, 0);
    sendLayout->addWidget(broadcastButton, 2, 1);

    QSplitter *splitter = new QSplitter(Qt::Vertical, this);
    splitter->addWidget(logGroupBox);
    splitter->addWidget(sendGroupBox);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);

    parentLayout->addWidget(splitter, 1);
}






void MainWindow::onRawFrameReady(const QImage &frame)
{
    if (localLiveVideoWidget && !frame.isNull()) {
        localLiveVideoWidget->displayFrame(frame);
        qDebug() << "Raw frame displayed in local widget, size:" << frame.size();
    } else {
        qDebug() << "Cannot display raw frame - widget null or frame null";
    }
}



// 系统日志记录（用于系统级消息）
void MainWindow::logSystemMessage(const QString &message, bool isSent)
{
    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");
    QString prefix = isSent ? "发送" : "系统";
    QString logMessage = QString("[%1] %2: %3").arg(timestamp).arg(prefix).arg(message);

    // 输出到界面
    systemLog->append(logMessage);

    // 输出到文件
    QFile logFile("system_log.txt");
    if (logFile.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        QTextStream out(&logFile);
        out << logMessage << "\n";
        logFile.close();
    }

    // 如果当前不在系统日志标签页，给标签页添加未读标识
    if (logTabWidget->currentIndex() != 0) {
        QString currentTitle = logTabWidget->tabText(0);
        if (!currentTitle.contains("*")) {
            logTabWidget->setTabText(0, "系统日志 *");
        }
    }
}

void MainWindow::logProcessMessage(int processId, const QString &message, bool isSent)
{
    if (!processLogs.contains(processId)) {
        createProcessTab(processId);
    }

    QTextEdit *processLog = processLogs[processId];
    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");
    QString prefix = isSent ? "发送" : "接收";
    QString logMessage = QString("[%1] %2: %3").arg(timestamp).arg(prefix).arg(message);

    // 输出到界面
    processLog->append(logMessage);

    // 输出到文件
    QFile logFile(QString("process_%1_log.txt").arg(processId));
    if (logFile.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        QTextStream out(&logFile);
        out << logMessage << "\n";
        logFile.close();
    }

    // 如果当前不在该进程的标签页，给标签页添加未读标识
    int tabIndex = -1;
    for (int i = 0; i < logTabWidget->count(); ++i) {
        if (logTabWidget->widget(i) == processLog) {
            tabIndex = i;
            break;
        }
    }

    if (tabIndex != -1 && logTabWidget->currentIndex() != tabIndex) {
        QString currentTitle = logTabWidget->tabText(tabIndex);
        if (!currentTitle.contains("*")) {
            logTabWidget->setTabText(tabIndex, QString("进程 %1 *").arg(processId));
        }
    }
}

// 创建进程标签页
void MainWindow::createProcessTab(int processId)
{
    if (processLogs.contains(processId)) {
        return; // 已存在
    }

    QTextEdit *processLog = new QTextEdit(this);
    processLog->setReadOnly(true);
    processLogs[processId] = processLog;

    QString tabTitle = QString("进程 %1").arg(processId);
    logTabWidget->addTab(processLog, tabTitle);

    // 自动切换到新创建的标签页
    logTabWidget->setCurrentWidget(processLog);
}

// 移除进程标签页
void MainWindow::removeProcessTab(int processId)
{
    if (!processLogs.contains(processId)) {
        return;
    }

    QTextEdit *processLog = processLogs[processId];

    // 找到标签页索引并移除
    for (int i = 0; i < logTabWidget->count(); ++i) {
        if (logTabWidget->widget(i) == processLog) {
            logTabWidget->removeTab(i);
            break;
        }
    }

    // 清理映射和删除控件
    processLogs.remove(processId);
    processLog->deleteLater();
}

// 更新标签页标题
void MainWindow::updateTabTitle(int processId, const QString &status)
{
    if (!processLogs.contains(processId)) {
        return;
    }

    QTextEdit *processLog = processLogs[processId];

    // 找到标签页索引并更新标题
    for (int i = 0; i < logTabWidget->count(); ++i) {
        if (logTabWidget->widget(i) == processLog) {
            QString newTitle = QString("进程 %1").arg(processId);
            if (!status.isEmpty()) {
                newTitle += QString(" (%1)").arg(status);
            }
            logTabWidget->setTabText(i, newTitle);
            break;
        }
    }
}

// 更新进程心跳状态显示
void MainWindow::updateProcessHeartbeatStatus(int processId, bool isNormal)
{
    if (!processLogs.contains(processId)) {
        return;
    }

    QTextEdit *processLog = processLogs[processId];

    // 找到标签页索引并更新标题和样式
    for (int i = 0; i < logTabWidget->count(); ++i) {
        if (logTabWidget->widget(i) == processLog) {
            QString currentTitle = logTabWidget->tabText(i);

            // 移除之前的心跳状态标识
            currentTitle.remove(QRegExp("\\s*\\[.*\\]"));
            currentTitle.remove(" *"); // 同时移除未读标识，避免冲突

            // 检查是否是离线状态（通过检查是否还在连接映射中）
            bool isConnected = clientSockets.contains(processId);

            // 添加状态标识
            if (!isConnected) {
                currentTitle += " [离线]";
                logTabWidget->tabBar()->setTabTextColor(i, QColor(128, 128, 128)); // 灰色表示离线
            } else if (processId == 0) {
                // 备机显示特殊状态
                currentTitle += " [备机]";
                logTabWidget->tabBar()->setTabTextColor(i, QColor(0, 0, 255)); // 蓝色表示备机
            } else if (isNormal) {
                currentTitle += " [心跳正常]";
                logTabWidget->tabBar()->setTabTextColor(i, QColor(0, 128, 0)); // 绿色表示正常
            } else {
                currentTitle += " [心跳超时]";
                logTabWidget->tabBar()->setTabTextColor(i, QColor(255, 0, 0)); // 红色表示超时
            }

            logTabWidget->setTabText(i, currentTitle);
            break;
        }
    }
}

// 专门处理离线状态的函数
void MainWindow::updateProcessOfflineStatus(int processId)
{
    if (!processLogs.contains(processId)) {
        return;
    }

    QTextEdit *processLog = processLogs[processId];

    // 找到标签页索引并更新为离线状态
    for (int i = 0; i < logTabWidget->count(); ++i) {
        if (logTabWidget->widget(i) == processLog) {
            QString currentTitle = logTabWidget->tabText(i);

            // 移除之前的状态标识
            currentTitle.remove(QRegExp("\\s*\\[.*\\]"));
            currentTitle.remove(" *");

            // 添加离线状态
            currentTitle += " [离线]";
            logTabWidget->setTabText(i, currentTitle);
            logTabWidget->tabBar()->setTabTextColor(i, QColor(128, 128, 128)); // 灰色表示离线
            break;
        }
    }
}

// 修改后的创建新进程函数 - 进程ID从1开始
void MainWindow::createNewProcess()
{
    // 创建新的QProcess实例
    QProcess* process = new QProcess(this);

    // 连接信号槽
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &MainWindow::onProcessFinished);

    // 确定子进程可执行文件的路径
    QString childProcessPath = QDir::currentPath() + "/ChildProcess";

    // 计算进程ID（从1开始）
    int processId = processCount + 1;

    // 添加唯一标识符和TCP端口作为参数
    QStringList arguments;
    arguments << QString::number(processId) << QString::number(TCP_PORT);

    // 启动子进程
    process->start(childProcessPath, arguments);

    if (!process->waitForStarted(3000)) {
        QMessageBox::critical(this, "错误", "无法启动子进程。请检查可执行文件是否存在。");
        delete process;
        return;
    }

    // 将进程添加到列表中
    childProcesses.append(process);
    processCount++;

    // 更新状态标签
    statusLabel->setText(QString("当前进程数: %1").arg(childProcesses.count()));

    logSystemMessage(QString("已创建进程ID: %1").arg(processId));
}

//进程结束处理 - 修改为正确显示进程ID
void MainWindow::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    // 找到发送信号的进程
    QProcess* process = qobject_cast<QProcess*>(sender());
    if (process) {
        int index = childProcesses.indexOf(process);
        if (index >= 0) {
            // 计算实际的进程ID（index+1，因为进程ID从1开始）
            int processId = index + 1;
            logSystemMessage(QString("进程ID:%1 已退出，退出码: %2").arg(processId).arg(exitCode));
        }

        // 从列表中移除a
        childProcesses.removeOne(process);
        process->deleteLater();

        // 更新状态标签
        statusLabel->setText(QString("当前进程数: %1").arg(childProcesses.count()));
    }
}

void MainWindow::onNewConnection()
{
    QTcpSocket *clientSocket = tcpServer->nextPendingConnection();

    connect(clientSocket, &QTcpSocket::disconnected, this, &MainWindow::onSocketDisconnected);
    connect(clientSocket, &QTcpSocket::readyRead, this, &MainWindow::onSocketReadyRead);

    logSystemMessage(QString("新客户端连接: %1").arg(clientSocket->peerAddress().toString()));
}

void MainWindow::cleanupProcessTransmissions(int processId)
{
    bool hadFileTransfer = false;
    bool hadLiveStream = false;

    // 清理文件传输
    if (activeFileTransfers.contains(processId)) {
        logSystemMessage(QString("清理进程ID:%1 的文件传输任务").arg(processId));
        removeFileTransferStatus(processId);
        hadFileTransfer = true;
    }

    // 清理直播流
    if (activeLiveStreams.contains(processId)) {
        logSystemMessage(QString("清理进程ID:%1 的直播传输任务").arg(processId));
        removeLiveStreamStatus(processId);
        hadLiveStream = true;
    }

    // 更新UI状态
    if (hadFileTransfer && activeFileTransfers.isEmpty()) {
        hasActiveFileTransfers = false;
        updateFileTransferUIState(false);
        if (multiTransferTimer && multiTransferTimer->isActive()) {
            multiTransferTimer->stop();
        }
    }

    if (hadLiveStream && activeLiveStreams.isEmpty()) {
        hasActiveLiveStreams = false;
        updateLiveStreamUIState(false);
        stopLocalPreview();
    }

    if (hadFileTransfer || hadLiveStream) {
        logSystemMessage(QString("已清理进程ID:%1 的所有传输任务").arg(processId));
    }
}

// 修改断开连接处理，添加视频相关清理
void MainWindow::onSocketDisconnected()
{
    QTcpSocket *socket = qobject_cast<QTcpSocket*>(sender());
    if (!socket) {
        logSystemMessage("警告: 收到空套接字的断开连接信号");
        return;
    }

    socketBuffers.remove(socket);

    //  更安全的套接字ID查找
    int disconnectedId = -1;
    if (socketToId.contains(socket)) {
        disconnectedId = socketToId[socket];
    } else {
        // 尝试反向查找
        for (auto it = clientSockets.begin(); it != clientSockets.end(); ++it) {
            if (it.value() == socket) {
                disconnectedId = it.key();
                break;
            }
        }
    }

    if (disconnectedId != -1) {
        logSystemMessage(QString("进程ID:%1 连接断开").arg(disconnectedId));
        logProcessMessage(disconnectedId, "TCP连接已断开");

        if (disconnectedId == 0) {
            // 备机断开连接的处理
            logSystemMessage("备机进程连接断开，将重新创建备机");

            clientSockets.remove(disconnectedId);
            socketToId.remove(socket);
            lastHeartbeat.remove(disconnectedId);
            standbyId = -1;
            isStandbyActive = false;

            updateProcessOfflineStatus(disconnectedId);
            QTimer::singleShot(3000, this, &MainWindow::createStandbyProcess);
        } else {
            // 正常进程断开连接
            logSystemMessage(QString("进程ID:%1 连接断开，等待心跳超时确认后进行替换").arg(disconnectedId));

            // 先清理传输任务
            cleanupProcessTransmissions(disconnectedId);

            clientSockets.remove(disconnectedId);
            socketToId.remove(socket);

            updateProcessHeartbeatStatus(disconnectedId, false);
            updateProcessDisconnectedStatus(disconnectedId);
            disableProcessInSelectors(disconnectedId, "连接断开");

            // 更新多目标列表
            updateFileTargetsList();
            updateLiveTargetsList();
        }
    } else {
        logSystemMessage("收到未知套接字的断开连接信号（可能是已清理的套接字）");
    }

    //  延迟删除套接字，避免立即删除导致的问题
    QTimer::singleShot(1000, socket, &QTcpSocket::deleteLater);
}

//  禁用选择器中的进程项目而不是移除
void MainWindow::disableProcessInSelectors(int processId, const QString &reason)
{
    // 处理传统的下拉选择器
    QList<QComboBox*> comboSelectors = {
        targetSelector,
        processVideoSelector
    };

    for (QComboBox* selector : comboSelectors) {
        if (!selector) continue;

        for (int i = 0; i < selector->count(); ++i) {
            if (selector->itemData(i).toInt() == processId) {
                QString originalText = selector->itemText(i);
                // 移除之前的状态标记
                originalText = originalText.split(" (")[0]; // 保留基础文本
                selector->setItemText(i, QString("%1 (%2)").arg(originalText).arg(reason));

                // 禁用该项目
                QStandardItemModel* model = qobject_cast<QStandardItemModel*>(selector->model());
                if (model) {
                    QStandardItem* item = model->item(i);
                    if (item) {
                        item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
                        item->setData(QColor(128, 128, 128), Qt::ForegroundRole); // 灰色文本
                    }
                }
                break;
            }
        }
    }

    // 处理多选列表 - 使用一个循环处理两个列表
    QList<QListWidget*> listSelectors = {
        fileTransferTargetsList,
        liveStreamTargetsList
    };

    for (QListWidget* listWidget : listSelectors) {
        if (!listWidget) continue;

        for (int i = 0; i < listWidget->count(); ++i) {
            QListWidgetItem* item = listWidget->item(i);
            if (item && item->data(Qt::UserRole).toInt() == processId) {
                QString originalText = item->text();
                // 移除之前的状态标记
                originalText = originalText.split(" (")[0];
                item->setText(QString("%1 (%2)").arg(originalText).arg(reason));

                // 禁用该项目
                item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
                item->setForeground(QColor(128, 128, 128)); // 灰色文本
                item->setBackground(QColor(245, 245, 245)); // 浅灰色背景

                // 如果当前被选中，取消选择
                if (item->isSelected()) {
                    item->setSelected(false);
                }
                break;
            }
        }
    }

    logSystemMessage(QString("已禁用选择器中的进程ID:%1 (%2)").arg(processId).arg(reason));
}

void MainWindow::enableProcessInSelectors(int processId, const QString &newStatus)
{
    // 处理传统的下拉选择器
    QList<QComboBox*> comboSelectors = {
        targetSelector,
        processVideoSelector
    };

    for (QComboBox* selector : comboSelectors) {
        if (!selector) continue;

        for (int i = 0; i < selector->count(); ++i) {
            if (selector->itemData(i).toInt() == processId) {
                QString baseText = QString("进程 %1").arg(processId);
                if (!newStatus.isEmpty()) {
                    baseText += QString(" (%1)").arg(newStatus);
                }
                selector->setItemText(i, baseText);

                // 重新启用该项目
                QStandardItemModel* model = qobject_cast<QStandardItemModel*>(selector->model());
                if (model) {
                    QStandardItem* item = model->item(i);
                    if (item) {
                        item->setFlags(item->flags() | Qt::ItemIsEnabled);
                        item->setData(QVariant(), Qt::ForegroundRole); // 恢复默认颜色
                    }
                }
                break;
            }
        }
    }

    // 处理多选列表 - 使用一个循环处理两个列表
    QList<QListWidget*> listSelectors = {
        fileTransferTargetsList,
        liveStreamTargetsList
    };

    for (QListWidget* listWidget : listSelectors) {
        if (!listWidget) continue;

        for (int i = 0; i < listWidget->count(); ++i) {
            QListWidgetItem* item = listWidget->item(i);
            if (item && item->data(Qt::UserRole).toInt() == processId) {
                QString baseText = QString("进程 %1").arg(processId);
                if (!newStatus.isEmpty()) {
                    baseText += QString(" (%1)").arg(newStatus);
                }
                item->setText(baseText);

                // 重新启用该项目
                item->setFlags(item->flags() | Qt::ItemIsEnabled);
                item->setForeground(QBrush()); // 恢复默认前景色
                item->setBackground(QBrush()); // 恢复默认背景色
                break;
            }
        }
    }

    logSystemMessage(QString("已重新启用选择器中的进程ID:%1 (%2)").arg(processId).arg(newStatus));
}

void MainWindow::updateProcessDisconnectedStatus(int processId)
{
    if (!processLogs.contains(processId)) {
        return;
    }

    QTextEdit *processLog = processLogs[processId];

    // 找到标签页索引并更新为断开状态
    for (int i = 0; i < logTabWidget->count(); ++i) {
        if (logTabWidget->widget(i) == processLog) {
            QString currentTitle = logTabWidget->tabText(i);

            // 移除之前的状态标识
            currentTitle.remove(QRegExp("\\s*\\[.*\\]"));
            currentTitle.remove(" *");

            // 添加断开状态
            currentTitle += " [连接断开]";
            logTabWidget->setTabText(i, currentTitle);
            logTabWidget->tabBar()->setTabTextColor(i, QColor(255, 165, 0)); // 橙色表示断开
            break;
        }
    }
}


void MainWindow::addProcessToSelectors(int processId)
{
    if (processId == 0) {
        return; // 备机不添加到选择器
    }

    // 添加到传统下拉选择器
    bool existsInTargetSelector = false;
    for (int i = 0; i < targetSelector->count(); ++i) {
        if (targetSelector->itemData(i).toInt() == processId) {
            existsInTargetSelector = true;
            enableProcessInSelectors(processId, ""); // 确保是启用状态
            break;
        }
    }

    if (!existsInTargetSelector) {
        targetSelector->addItem(QString("进程 %1").arg(processId), processId);
        processVideoSelector->addItem(QString("进程 %1").arg(processId), processId);
        logSystemMessage(QString("已添加进程ID:%1 到下拉选择器").arg(processId));
    }

    // 更新多目标列表
    updateFileTargetsList();
    updateLiveTargetsList();
}

void MainWindow::removeProcessFromSelectors(int processId)
{
    // 从传统下拉选择器中移除
    QList<QComboBox*> comboSelectors = {
        targetSelector,
        processVideoSelector
    };

    for (QComboBox* selector : comboSelectors) {
        if (!selector) continue;

        for (int i = selector->count() - 1; i >= 0; --i) {
            if (selector->itemData(i).toInt() == processId) {
                selector->removeItem(i);
                break;
            }
        }
    }

    // 更新多目标列表（重新构建列表，自动排除已移除的进程）
    updateFileTargetsList();
    updateLiveTargetsList();

    logSystemMessage(QString("已从所有选择器中移除进程ID:%1").arg(processId));
}

// 原有的方法保持不变，只在TCP消息处理中添加视频相关逻辑
void MainWindow::onSocketReadyRead()
{
    QTcpSocket *socket = qobject_cast<QTcpSocket*>(sender());
    if (!socket) {
        qDebug() << "无效的套接字指针!";
        return;
    }

    // 将新接收的数据追加到对应socket的缓冲区
    if (!socketBuffers.contains(socket)) {
        socketBuffers[socket] = QByteArray();
    }

    socketBuffers[socket].append(socket->readAll());

    // 处理缓冲区中的数据
    processSocketData(socket);
}

// 这两个函数在MainWindow中通常不需要，但为了完整性保留
bool MainWindow::processVideoFileDataPacket(QTcpSocket *socket, QByteArray &buffer)
{
    // MainWindow通常不接收视频文件数据，这里只是占位
    // 如果收到了，记录日志并跳过
    int senderId = socketToId.value(socket, -1);
    logSystemMessage(QString("警告: 主窗口收到来自进程ID:%1 的视频文件数据，已忽略").arg(senderId));

    // 简单跳过这个包（这里需要根据实际协议来解析并跳过）
    buffer.clear(); // 暂时清空缓冲区，实际应用中应该正确解析并跳过
    return true;
}

bool MainWindow::processLiveVideoFramePacket(QTcpSocket *socket, QByteArray &buffer)
{
    // MainWindow通常不接收直播视频帧，这里只是占位
    int senderId = socketToId.value(socket, -1);
    logSystemMessage(QString("警告: 主窗口收到来自进程ID:%1 的直播视频帧，已忽略").arg(senderId));

    buffer.clear(); // 暂时清空缓冲区
    return true;
}

void MainWindow::processSocketData(QTcpSocket *socket)
{
    if (!socketBuffers.contains(socket)) {
        return;
    }

    QByteArray &buffer = socketBuffers[socket];

    // 循环处理缓冲区中的数据包
    while (!buffer.isEmpty()) {
        bool packetProcessed = false;

        // 1. 检查是否是视频文件数据包（这个在MainWindow中一般不会收到）
        if (buffer.startsWith("VIDEO_FILE_DATA:")) {
            packetProcessed = processVideoFileDataPacket(socket, buffer);
        }
        // 2. 检查是否是直播视频帧数据包（这个在MainWindow中一般不会收到）
        else if (buffer.startsWith("LIVE_FRAME:")) {
            packetProcessed = processLiveVideoFramePacket(socket, buffer);
        }
        // 3. 处理JSON消息
        else if (buffer.startsWith("{")) {
            int jsonEnd = findJsonMessageEnd(buffer);
            if (jsonEnd == -1) {
                break; // JSON消息不完整，等待更多数据
            }

            QByteArray jsonData = buffer.left(jsonEnd + 1);
            QString jsonString = QString::fromUtf8(jsonData);

            handleJsonMessage(socket, jsonString);
            buffer.remove(0, jsonEnd + 1);
            packetProcessed = true;
        }
        // 4. 处理其他文本消息
        else {
            packetProcessed = processTextMessage(socket, buffer);
        }

        // 如果没有完整的数据包，等待更多数据
        if (!packetProcessed) {
            break;
        }
    }

    // 防止缓冲区过大
    if (buffer.size() > 10240) { // 10KB
        qDebug() << "Buffer too large for socket, clearing";
        buffer.clear();
    }
}

bool MainWindow::processTextMessage(QTcpSocket *socket, QByteArray &buffer)
{
    while (!buffer.isEmpty()) {
        // 1. 处理以换行符结尾的文本消息
        int messageEnd = buffer.indexOf('\n');
        if (messageEnd != -1) {
            QByteArray messageData = buffer.left(messageEnd);
            QString message = QString::fromUtf8(messageData).trimmed();

            if (!message.isEmpty()) {
                handleSingleTextMessage(socket, message);
            }

            buffer.remove(0, messageEnd + 1);
            continue;
        }

        // 2. 处理没有换行符但是已知类型的消息
        if (buffer.startsWith("ID:") ||
                buffer.startsWith("HEARTBEAT:") ||
                buffer.startsWith("CLOSE:") ||
                buffer.startsWith("MSG:") ||
                buffer.startsWith("REPLACE_ACK:") ||
                buffer.startsWith("REPLACE_FAIL:") ||
                buffer.startsWith("LIVE_STREAM_REQUEST:") ||
                buffer.startsWith("LIVE_STREAM_STOP:")) {

            // 查找消息的自然结束点
            int messageEnd = findMessageEnd(buffer);
            if (messageEnd == -1) {
                return false; // 消息不完整
            }

            QByteArray messageData = buffer.left(messageEnd + 1);
            QString message = QString::fromUtf8(messageData).trimmed();

            handleSingleTextMessage(socket, message);
            buffer.remove(0, messageEnd + 1);
            continue;
        }

        // 3. 如果都不匹配，可能是损坏的数据，移除第一个字节
        qDebug() << "Unknown data in buffer, removing first byte:" << buffer.left(10);
        buffer.remove(0, 1);
    }

    return true;
}


int MainWindow::findJsonMessageEnd(const QByteArray &buffer)
{
    int braceCount = 0;
    bool inString = false;
    bool escapeNext = false;

    for (int i = 0; i < buffer.size(); ++i) {
        char c = buffer[i];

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
                    return i; // 找到JSON结束位置
                }
            }
        }
    }

    return -1; // JSON不完整
}

int MainWindow::findMessageEnd(const QByteArray &buffer)
{
    // 查找下一个消息的开始（这通常意味着当前消息的结束）
    for (int i = 1; i < buffer.size(); ++i) {
        QByteArray remaining = buffer.mid(i);
        if (remaining.startsWith("ID:") ||
                remaining.startsWith("HEARTBEAT:") ||
                remaining.startsWith("CLOSE:") ||
                remaining.startsWith("MSG:") ||
                remaining.startsWith("REPLACE_") ||
                remaining.startsWith("LIVE_STREAM_") ||
                remaining.startsWith("{")) {
            return i - 1; // 当前消息在这里结束
        }
    }

    // 如果没有找到下一个消息的开始，假设当前缓冲区包含完整消息
    return buffer.size() - 1;
}

// 处理JSON消息
void MainWindow::handleJsonMessage(QTcpSocket *socket, const QString &jsonString)
{
    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(jsonString.toUtf8(), &error);

    if (error.error != QJsonParseError::NoError) {
        logSystemMessage(QString("JSON解析错误: %1").arg(error.errorString()));
        return;
    }

    QJsonObject obj = doc.object();
    QString type = obj["type"].toString();

    if (type == "VIDEO_FILE_LIST") {
        // 处理视频文件列表
        handleProcessVideoFileList(socket, obj);
    } else {
        int senderId = socketToId.value(socket, -1);
        logSystemMessage(QString("收到来自进程ID:%1 的未知JSON消息类型: %2").arg(senderId).arg(type));
    }
}

// 处理单个文本消息
void MainWindow::handleSingleTextMessage(QTcpSocket *socket, const QString &message)
{
    // ... 其他代码保持不变 ...

    if (message.startsWith("ID:")) {
        QString idPart = message.mid(3);
        int id;

        if (idPart == "standby") {
            id = 0;
            standbyId = 0;
        } else {
            id = idPart.toInt();
        }

        bool isReplacement = false;
        if (id != 0 && socketToId.contains(socket)) {
            int oldId = socketToId[socket];
            if (oldId == 0) {
                isReplacement = true;
                logSystemMessage(QString("检测到备机替换：备机(ID:0) -> 进程ID:%1").arg(id));

                // 清理备机映射
                if (clientSockets.contains(0) && clientSockets[0] == socket) {
                    clientSockets.remove(0);
                    logSystemMessage("已清理旧的备机套接字映射");
                }

                if (lastHeartbeat.contains(0)) {
                    lastHeartbeat.remove(0);
                }

                standbyId = -1;
                isStandbyActive = false;
            }
        }

        try {
            if (clientSockets.contains(id) && clientSockets[id] != socket) {
                QTcpSocket* oldSocket = clientSockets[id];
                if (oldSocket && oldSocket != socket) {
                    socketToId.remove(oldSocket);
                }
            }

            socketToId[socket] = id;
            clientSockets[id] = socket;
            lastHeartbeat[id] = QDateTime::currentMSecsSinceEpoch();

            if (id != 0) {
                QTimer::singleShot(0, this, [this, id, isReplacement]() {
                    try {
                        bool existsInTargetSelector = false;

                        for (int i = 0; i < targetSelector->count(); ++i) {
                            if (targetSelector->itemData(i).toInt() == id) {
                                existsInTargetSelector = true;
                                enableProcessInSelectors(id, isReplacement ? "已替换" : "");
                                break;
                            }
                        }

                        if (!existsInTargetSelector) {
                            targetSelector->addItem(QString("进程 %1").arg(id), id);
                            processVideoSelector->addItem(QString("进程 %1").arg(id), id);
                            logSystemMessage(QString("已添加进程ID:%1 到选择器").arg(id));
                        }

                        updateFileTargetsList();
                        updateLiveTargetsList();
                    } catch (const std::exception& e) {
                        logSystemMessage(QString("更新选择器时异常: %1").arg(e.what()));
                    } catch (...) {
                        logSystemMessage("更新选择器时发生未知异常");
                    }
                });
            } else {
                //  备机注册时设置状态
                standbyId = 0;
                isStandbyActive = true;
                logSystemMessage("备机已注册并激活");
            }

            if (!isReplacement) {
                createProcessTab(id);
            }

            if (id == 0) {
                logSystemMessage("备机进程已注册 (ID: 0)");
            } else {
                logSystemMessage(QString("进程ID:%1 已注册%2").arg(id).arg(isReplacement ? " (替换完成)" : ""));

                //  重要：替换完成后的额外确认
                if (isReplacement) {
                    logSystemMessage(QString("进程ID:%1 替换和重新注册完成").arg(id));
                }
            }

            logProcessMessage(id, QString("进程已连接并注册%1").arg(isReplacement ? " (替换后)" : ""));

            QTimer::singleShot(0, this, [this, id]() {
                try {
                    updateProcessHeartbeatStatus(id, true);
                } catch (const std::exception& e) {
                    logSystemMessage(QString("更新心跳状态时异常: %1").arg(e.what()));
                } catch (...) {
                    logSystemMessage("更新心跳状态时发生未知异常");
                }
            });

        } catch (const std::exception& e) {
            logSystemMessage(QString("ID注册过程异常: %1").arg(e.what()));
        } catch (...) {
            logSystemMessage("ID注册过程发生未知异常");
        }

        return;
    }


    if (message.startsWith("LIVE_STREAM_REQUEST:")) {
        handleLiveStreamRequest(socket, message);
        return;
    }

    if (message.startsWith("LIVE_STREAM_STOP:")) {
        handleLiveStreamStopRequest(socket, message);
        return;
    }

    if (message.startsWith("HEARTBEAT:")) {
        QStringList parts = message.split(":");
        if (parts.size() >= 3) {
            int id = parts[1].toInt();
            lastHeartbeat[id] = QDateTime::currentMSecsSinceEpoch();

            //  安全更新心跳状态
            QTimer::singleShot(0, this, [this, id]() {
                try {
                    updateProcessHeartbeatStatus(id, true);
                } catch (...) {
                    // 忽略心跳更新异常，避免崩溃
                }
            });
        }
        return;
    }

    if (message.startsWith("CLOSE:")) {
        QStringList parts = message.split(":");
        if (parts.size() >= 3) {
            int id = parts[1].toInt();
            QString reason = parts[2];

            logSystemMessage(QString("进程ID:%1 发送关闭通知: %2").arg(id).arg(reason));
            logProcessMessage(id, QString("发送关闭通知: %1").arg(reason));

            if (clientSockets.contains(id)) {
                QTcpSocket *clientSocket = clientSockets[id];
                if (clientSocket && clientSocket->state() == QAbstractSocket::ConnectedState) {
                    clientSocket->write((MSG_CLOSE_ACK + "确认关闭\n").toUtf8());
                    logProcessMessage(id, "发送关闭确认", true);
                }
            }
        }
        return;
    }

    // 处理常规消息
    int senderId = socketToId.value(socket, -1);
    if (senderId != -1) {
        logProcessMessage(senderId, message);
    } else {
        logSystemMessage(QString("来自未知客户端的消息: %1").arg(message));
    }
}


void MainWindow::handleReplaceAck(QTcpSocket *socket, const QString &message)
{
    QString content = message.mid(MSG_REPLACE_ACK.length());
    QStringList parts = content.split(":");

    if (parts.size() >= 2) {
        int processId = parts[0].toInt();
        QString status = parts[1];

        QMutexLocker locker(&replacementMutex);

        if (status == "SUCCESS") {
            logSystemMessage(QString("备机替换成功: 进程ID %1 已激活").arg(processId));

            if (!socket) {
                logSystemMessage(QString("错误: 替换确认的socket为空"));
                return;
            }

            // 清理备机映射
            if (clientSockets.contains(0) && clientSockets[0] == socket) {
                clientSockets.remove(0);
                logSystemMessage("已从备机映射中移除套接字");
            }

            if (lastHeartbeat.contains(0)) {
                lastHeartbeat.remove(0);
                logSystemMessage("已清理备机心跳记录");
            }

            // 更新套接字映射
            if (!clientSockets.contains(processId)) {
                clientSockets[processId] = socket;
                socketToId[socket] = processId;
                logSystemMessage(QString("已重新映射套接字: 进程ID %1").arg(processId));
            } else {
                if (clientSockets[processId] != socket) {
                    QTcpSocket* oldSocket = clientSockets[processId];
                    if (oldSocket) {
                        oldSocket->disconnect();
                        socketToId.remove(oldSocket);
                    }
                    clientSockets[processId] = socket;
                    socketToId[socket] = processId;
                    logSystemMessage(QString("已更新套接字映射: 进程ID %1").arg(processId));
                }
            }

            // 立即更新心跳记录
            lastHeartbeat[processId] = QDateTime::currentMSecsSinceEpoch();
            logSystemMessage(QString("已更新进程ID:%1 的心跳记录").arg(processId));

            // 重置备机状态
            standbyId = -1;
            isStandbyActive = false;

            //  关键标记为等待重新注册状态
            QTimer::singleShot(0, this, [this, processId]() {
                try {
                    logSystemMessage(QString("等待进程ID:%1 的重新注册").arg(processId));
                    // 不立即更新UI，等待ID重新注册
                } catch (const std::exception& e) {
                    logSystemMessage(QString("等待重新注册时异常: %1").arg(e.what()));
                } catch (...) {
                    logSystemMessage("等待重新注册时发生未知异常");
                }
            });

            replacingProcesses.remove(processId);
            logProcessMessage(processId, "备机替换确认: 成功激活");

            //  重要延长创建新备机的时间，确保替换完全稳定
            QTimer::singleShot(5000, this, [this]() {
                // 再次确认没有备机在运行才创建
                if (!clientSockets.contains(0) && (!standbyProcess || standbyProcess->state() == QProcess::NotRunning)) {
                    createStandbyProcess();
                }
            });

        } else {
            // 替换失败的处理
            logSystemMessage(QString("备机替换失败: 进程ID %1").arg(processId));
            logProcessMessage(processId, "备机替换确认: 替换失败");

            QTimer::singleShot(0, this, [this, processId]() {
                try {
                    markProcessAsDeadWithUICleanup(processId);
                } catch (const std::exception& e) {
                    logSystemMessage(QString("处理替换失败时异常: %1").arg(e.what()));
                } catch (...) {
                    logSystemMessage("处理替换失败时发生未知异常");
                }
            });

            replacingProcesses.remove(processId);
            QTimer::singleShot(2000, this, &MainWindow::createStandbyProcess);
        }
    }
}




void MainWindow::updateUIAfterSuccessfulReplacement(int processId)
{
    // 重新启用选择器中的进程项目
    enableProcessInSelectors(processId, "从备机升级");

    // 更新标签页状态
    if (processLogs.contains(processId)) {
        QTextEdit *processLog = processLogs[processId];
        for (int i = 0; i < logTabWidget->count(); ++i) {
            if (logTabWidget->widget(i) == processLog) {
                QString newTitle = QString("进程 %1 [已替换]").arg(processId);
                logTabWidget->setTabText(i, newTitle);
                logTabWidget->tabBar()->setTabTextColor(i, QColor(0, 128, 0)); // 绿色表示替换成功
                break;
            }
        }
    }

    logSystemMessage(QString("已更新进程ID:%1 的UI状态为'从备机升级'").arg(processId));
}

void MainWindow::markProcessAsDeadWithUICleanup(int processId)
{
    logSystemMessage(QString("进程ID:%1 被标记为完全失效").arg(processId));

    // 停止相关的传输
    if (activeFileTransfers.contains(processId)) {
        logSystemMessage(QString("停止向失效进程ID:%1 的文件传输").arg(processId));
        removeFileTransferStatus(processId);
    }

    if (activeLiveStreams.contains(processId)) {
        logSystemMessage(QString("停止向失效进程ID:%1 的直播传输").arg(processId));
        removeLiveStreamStatus(processId);
    }

    // 从UI选择器中完全移除
    removeProcessFromSelectors(processId);

    // 更新进程状态显示
    updateProcessOfflineStatus(processId);

    // 清理心跳记录
    lastHeartbeat.remove(processId);

    logProcessMessage(processId, "进程已被标记为完全失效");

    // 延迟移除进程标签页（给用户时间查看最后的消息）
    QTimer::singleShot(30000, this, [this, processId]() {
        removeProcessTab(processId);
    });
}


void MainWindow::updateUIAfterReplacement(int processId)
{
    // 更新进程选择器
    int targetIndex = targetSelector->findData(processId);
    if (targetIndex == -1) {
        targetSelector->addItem(QString("进程 %1 (从备机升级)").arg(processId), processId);
    } else {
        targetSelector->setItemText(targetIndex, QString("进程 %1 (从备机升级)").arg(processId));
    }

    int videoIndex = targetSelector->findData(processId);
    if (videoIndex == -1) {
        targetSelector->addItem(QString("进程 %1 (从备机升级)").arg(processId), processId);
    } else {
        targetSelector->setItemText(videoIndex, QString("进程 %1 (从备机升级)").arg(processId));
    }

    // 更新标签页状态
    if (processLogs.contains(processId)) {
        QTextEdit *processLog = processLogs[processId];
        for (int i = 0; i < logTabWidget->count(); ++i) {
            if (logTabWidget->widget(i) == processLog) {
                QString newTitle = QString("进程 %1 [已替换]").arg(processId);
                logTabWidget->setTabText(i, newTitle);
                logTabWidget->tabBar()->setTabTextColor(i, QColor(0, 128, 0)); // 绿色表示替换成功
                break;
            }
        }
    }
}





void MainWindow::handleReplaceFail(QTcpSocket *socket, const QString &message)
{
    QString content = message.mid(MSG_REPLACE_FAIL.length());
    QStringList parts = content.split(":");

    if (parts.size() >= 1) {
        int processId = parts[0].toInt();
        QString reason = parts.size() > 1 ? parts[1] : "未知原因";

        logSystemMessage(QString("备机替换失败: 进程ID %1, 原因: %2").arg(processId).arg(reason));
        logProcessMessage(0, QString("替换失败: 无法替换进程ID %1 - %2").arg(processId).arg(reason));

        markProcessAsDead(processId);
    }
}



void MainWindow::replaceDeadProcess(int deadId, int standbyId)
{
    QMutexLocker locker(&replacementMutex);

    // 检查是否已经在替换过程中
    if (replacingProcesses.contains(deadId)) {
        logSystemMessage(QString("进程ID:%1 已在替换过程中，跳过重复替换").arg(deadId));
        return;
    }

    // 标记为正在替换
    replacingProcesses.insert(deadId);

    logSystemMessage(QString("开始替换死亡进程ID:%1，使用备机ID:%2").arg(deadId).arg(standbyId));

    // 1. 检查备机是否可用
    if (!clientSockets.contains(standbyId)) {
        logSystemMessage(QString("错误: 备机ID:%1 不在线，无法进行替换").arg(standbyId));
        markProcessAsDead(deadId);
        replacingProcesses.remove(deadId);
        return;
    }

    QTcpSocket* standbySocket = clientSockets[standbyId];
    if (!standbySocket || standbySocket->state() != QAbstractSocket::ConnectedState) {
        logSystemMessage(QString("错误: 备机ID:%1 连接状态异常，无法进行替换").arg(standbyId));
        markProcessAsDead(deadId);
        replacingProcesses.remove(deadId);
        return;
    }

    // 2. 保存当前状态
    bool hadFileTransfer = activeFileTransfers.contains(deadId);
    bool hadLiveStream = activeLiveStreams.contains(deadId);
    QString savedFilePath;
    QString savedStreamUrl;

    if (hadFileTransfer) {
        savedFilePath = activeFileTransfers[deadId]->filePath;
        logSystemMessage(QString("保存进程ID:%1 的文件传输状态: %2").arg(deadId).arg(savedFilePath));
    }

    if (hadLiveStream) {
        savedStreamUrl = activeLiveStreams[deadId]->streamUrl;
        logSystemMessage(QString("保存进程ID:%1 的直播状态: %2").arg(deadId).arg(savedStreamUrl));
    }

    // 3. 安全地处理死亡进程的套接字
    QTcpSocket* deadSocket = nullptr;
    if (clientSockets.contains(deadId)) {
        deadSocket = clientSockets[deadId];

        // 立即断开所有信号连接，防止后续事件
        deadSocket->disconnect();

        // 标记为待删除，但不立即删除
        socketPendingDelete[deadSocket] = true;

        // 从映射中移除，但保留socket对象
        clientSockets.remove(deadId);
        if (socketToId.contains(deadSocket)) {
            socketToId.remove(deadSocket);
        }
    }

    // 4. 清理死亡进程的传输任务
    if (hadFileTransfer) {
        removeFileTransferStatus(deadId);
    }
    if (hadLiveStream) {
        removeLiveStreamStatus(deadId);
    }

    // 5. 发送替换命令（不要重新映射套接字，等待进程确认后再映射）
    QString replaceCommand = QString("%1%2\n").arg(MSG_REPLACE).arg(deadId);
    qint64 bytesWritten = standbySocket->write(replaceCommand.toUtf8());

    if (bytesWritten == -1) {
        logSystemMessage(QString("错误: 无法发送替换命令到备机ID:%1").arg(standbyId));
        markProcessAsDead(deadId);
        replacingProcesses.remove(deadId);
        return;
    }

    // 6. 延迟清理死亡进程的套接字，避免立即删除
    if (deadSocket) {
        QTimer::singleShot(5000, this, [this, deadSocket]() {
            safelyDeleteSocket(deadSocket);
        });
    }

    // 7. 设置替换超时检查
    QTimer::singleShot(15000, this, [this, deadId, standbyId, savedFilePath, savedStreamUrl, hadFileTransfer, hadLiveStream]() {
        QMutexLocker locker(&replacementMutex);

        // 检查替换是否成功
        if (replacingProcesses.contains(deadId)) {
            logSystemMessage(QString("替换超时: 备机ID:%1 未能在15秒内完成替换进程ID:%2").arg(standbyId).arg(deadId));
            replacingProcesses.remove(deadId);
            markProcessAsDeadWithUICleanup(deadId);

            // 超时后创建新备机
            QTimer::singleShot(2000, this, &MainWindow::createStandbyProcess);
        } else {
            // 替换成功，尝试恢复传输任务
            if (clientSockets.contains(deadId)) {
                if (hadFileTransfer && !savedFilePath.isEmpty()) {
                    QTimer::singleShot(2000, this, [this, deadId, savedFilePath]() {
                        restoreFileTransfer(deadId, savedFilePath);
                    });
                }

                if (hadLiveStream && !savedStreamUrl.isEmpty()) {
                    QTimer::singleShot(2000, this, [this, deadId, savedStreamUrl]() {
                        restoreLiveStream(deadId, savedStreamUrl);
                    });
                }
            }
        }
    });

    logSystemMessage(QString("已发送替换命令，等待备机ID:%1 确认替换为进程ID:%2").arg(standbyId).arg(deadId));
    logProcessMessage(deadId, "等待备机替换确认...");

    // 8. 重置备机状态（但不立即创建新备机）
    this->standbyId = -1;
    isStandbyActive = false;
}

void MainWindow::restoreFileTransfer(int targetId, const QString &filePath)
{
    if (!clientSockets.contains(targetId)) {
        logSystemMessage(QString("无法恢复文件传输: 进程ID:%1 不在线").arg(targetId));
        return;
    }

    if (activeFileTransfers.contains(targetId)) {
        logSystemMessage(QString("进程ID:%1 已有活跃的文件传输，跳过恢复").arg(targetId));
        return;
    }

    QFileInfo fileInfo(filePath);
    if (!fileInfo.exists()) {
        logSystemMessage(QString("无法恢复文件传输: 文件不存在 %1").arg(filePath));
        return;
    }

    logSystemMessage(QString("尝试恢复向进程ID:%1 的文件传输: %2").arg(targetId).arg(fileInfo.fileName()));

    // 重新创建传输任务
    createFileTransferStatus(targetId, filePath);

    FileTransferStatus* transfer = activeFileTransfers[targetId];
    if (!transfer->file.open(QIODevice::ReadOnly)) {
        logSystemMessage(QString("恢复文件传输失败: 无法打开文件"));
        removeFileTransferStatus(targetId);
        return;
    }

    // 发送文件传输开始命令
    QTcpSocket *socket = clientSockets[targetId];
    QString startCommand = QString("VIDEO_FILE_TRANSFER_START:%1:%2:%3\n")
            .arg(fileInfo.fileName())
            .arg(transfer->totalSize)
            .arg(transfer->totalChunks);

    socket->write(startCommand.toUtf8());
    prepareTransferChunks(transfer);

    hasActiveFileTransfers = true;
    updateFileTransferUIState(true);

    if (!multiTransferTimer->isActive()) {
        multiTransferTimer->start();
    }

    logSystemMessage(QString("已恢复向进程ID:%1 的文件传输").arg(targetId));
}

void MainWindow::restoreLiveStream(int targetId, const QString &streamUrl)
{
    if (!clientSockets.contains(targetId)) {
        logSystemMessage(QString("无法恢复直播传输: 进程ID:%1 不在线").arg(targetId));
        return;
    }

    if (activeLiveStreams.contains(targetId)) {
        logSystemMessage(QString("进程ID:%1 已有活跃的直播流，跳过恢复").arg(targetId));
        return;
    }

    logSystemMessage(QString("尝试恢复向进程ID:%1 的直播传输: %2").arg(targetId).arg(streamUrl));

    // 重新创建直播状态
    createLiveStreamStatus(targetId, streamUrl);

    // 发送直播开始命令
    QTcpSocket *socket = clientSockets[targetId];
    QSize currentResolution = liveResolutionCombo->currentData().toSize();
    int currentFps = liveFpsSpinBox->value();

    QString startCommand = QString("LIVE_STREAM_START|%1|%2|%3|%4\n")
            .arg(streamUrl)
            .arg(currentResolution.width())
            .arg(currentResolution.height())
            .arg(currentFps);

    qint64 bytesWritten = socket->write(startCommand.toUtf8());
    if (bytesWritten == -1) {
        logSystemMessage(QString("恢复直播传输失败: 发送命令失败"));
        removeLiveStreamStatus(targetId);
        return;
    }

    hasActiveLiveStreams = true;
    updateLiveStreamUIState(true);

    // 如果本地预览没有运行，启动它
    if (!localPreviewPlayer || localPreviewPlayer->state() != QMediaPlayer::PlayingState) {
        startLocalPreview(streamUrl);
    }

    logSystemMessage(QString("已恢复向进程ID:%1 的直播传输").arg(targetId));
}

void MainWindow::safelyDeleteSocket(QTcpSocket* socket)
{
    if (!socket) return;

    // 检查是否还在待删除列表中
    if (!socketPendingDelete.contains(socket)) {
        return; // 可能已经被其他地方清理了
    }

    // 确保完全断开连接
    if (socket->state() != QAbstractSocket::UnconnectedState) {
        socket->blockSignals(true);
        socket->disconnectFromHost();
        if (!socket->waitForDisconnected(1000)) {
            socket->abort();
        }
    }

    // 从待删除列表中移除
    socketPendingDelete.remove(socket);

    // 安全删除
    socket->deleteLater();

    logSystemMessage("已安全删除死亡进程的Socket");
}




void MainWindow::cleanupDeadProcess(int deadId)
{
    // 检查当前deadId是否已经被重新映射（替换过程中）
    if (clientSockets.contains(deadId)) {
        QTcpSocket* currentSocket = clientSockets[deadId];
        int currentSocketId = socketToId.value(currentSocket, -1);

        // 如果套接字已经被重新映射到这个ID，说明替换正在进行，不要清理
        if (currentSocketId == deadId) {
            logSystemMessage(QString("跳过清理进程ID:%1，套接字已被替换流程重新映射").arg(deadId));
            return;
        }
    }

    // 清理传输任务
    bool hadTransfers = false;
    if (activeFileTransfers.contains(deadId)) {
        removeFileTransferStatus(deadId);
        hadTransfers = true;
        logSystemMessage(QString("清理进程ID:%1 的文件传输任务").arg(deadId));
    }

    if (activeLiveStreams.contains(deadId)) {
        removeLiveStreamStatus(deadId);
        hadTransfers = true;
        logSystemMessage(QString("清理进程ID:%1 的直播传输任务").arg(deadId));
    }

    // 只清理心跳记录和其他非套接字资源
    lastHeartbeat.remove(deadId);

    if (hadTransfers) {
        logSystemMessage(QString("已清理死亡进程ID:%1 的传输任务").arg(deadId));
    }

    logSystemMessage(QString("已清理死亡进程ID:%1 的资源").arg(deadId));
}

void MainWindow::checkReplacementTimeout(int deadId, int standbyId)
{
    // 检查是否已经收到替换确认
    if (clientSockets.contains(deadId)) {
        QTcpSocket* socket = clientSockets[deadId];
        int currentSocketId = socketToId.value(socket, -1);

        if (currentSocketId == deadId && socket && socket->state() == QAbstractSocket::ConnectedState) {
            // 替换成功，套接字正常工作
            logSystemMessage(QString("替换成功确认 - 进程ID:%1").arg(deadId));
            return;
        }
    }

    // 替换超时或失败
    logSystemMessage(QString("替换超时: 备机ID:%1 未能在10秒内完成替换进程ID:%2").arg(standbyId).arg(deadId));

    // 安全清理
    if (clientSockets.contains(deadId)) {
        QTcpSocket* socket = clientSockets[deadId];
        clientSockets.remove(deadId);
        if (socketToId.contains(socket)) {
            socketToId.remove(socket);
        }
        if (socket) {
            socket->blockSignals(true);
            socket->disconnectFromHost();
            socket->deleteLater();
        }
    }

    // 标记为完全失效
    markProcessAsDeadWithUICleanup(deadId);

    // 重新创建备机
    QTimer::singleShot(2000, this, &MainWindow::createStandbyProcess);
}

void MainWindow::markProcessAsDead(int processId)
{
    logSystemMessage(QString("进程ID:%1 被标记为完全失效").arg(processId));

    // 停止相关传输
    if (activeFileTransfers.contains(processId)) {
        removeFileTransferStatus(processId);
        logSystemMessage(QString("停止向失效进程ID:%1 的文件传输").arg(processId));
    }

    if (activeLiveStreams.contains(processId)) {
        removeLiveStreamStatus(processId);
        logSystemMessage(QString("停止向失效进程ID:%1 的直播传输").arg(processId));
    }

    // 从选择器中移除
    removeProcessFromSelectors(processId);

    updateProcessOfflineStatus(processId);
    lastHeartbeat.remove(processId);

    QTimer::singleShot(30000, this, [this, processId]() {
        removeProcessTab(processId);
    });
}

void MainWindow::cleanupDisconnectedProcess(int processId, QTcpSocket* socket)
{
    logSystemMessage(QString("清理断开连接的进程ID:%1 的资源").arg(processId));

    // 移除套接字映射
    if (socketToId.contains(socket)) {
        socketToId.remove(socket);
    }

    // 移除客户端套接字映射
    if (clientSockets.contains(processId)) {
        clientSockets.remove(processId);
    }

    // 保留lastHeartbeat记录用于替换过程中的跟踪
    // lastHeartbeat[processId] 暂不删除，等待替换完成或失败后再清理

    // 更新进程状态显示为离线
    updateProcessOfflineStatus(processId);
}



// 添加视频组件状态检查方法
//void MainWindow::checkVideoComponentsStatus()
//{
//    qDebug() << "=== Video Components Status ===";
//    qDebug() << "VideoEncoder initialized:" << videoEncoder->isInitializationComplete();
//    qDebug() << "VideoEncoder encoding:" << videoEncoder->isEncodingActive();
//    qDebug() << "VideoEncoder frame count:" << videoEncoder->getFrameCount();
//    qDebug() << "VideoDecoder initialized:" << (videoDecoder != nullptr);
//    qDebug() << "Is video streaming:" << isVideoStreaming;
//    qDebug() << "Video streaming target:" << videoStreamingTarget;
//    qDebug() << "Connected clients:" << clientSockets.size();

//    // 检查客户端连接状态
//    for (auto it = clientSockets.begin(); it != clientSockets.end(); ++it) {
//        int id = it.key();
//        QTcpSocket *socket = it.value();
//        qDebug() << "Client ID:" << id << "State:" << socket->state()
//                 << "Bytes available:" << socket->bytesAvailable();
//    }
//    qDebug() << "==============================";
//}

//// 添加定时检查（可在构造函数中启用）
//void MainWindow::setupVideoDebugging()
//{
//    // 创建调试定时器
//    QTimer *debugTimer = new QTimer(this);
//    connect(debugTimer, &QTimer::timeout, this, &MainWindow::checkVideoComponentsStatus);
//    debugTimer->start(5000); // 每5秒检查一次状态

//    qDebug() << "Video debugging timer started";
//}



// 修改后的发送消息函数
void MainWindow::sendMessage()
{
    int targetId = targetSelector->currentData().toInt();
    if (targetId == -1) {
        QMessageBox::warning(this, "警告", "请先选择目标进程");
        return;
    }

    QString message = messageInput->text().trimmed();
    if (message.isEmpty()) {
        QMessageBox::warning(this, "警告", "请输入要发送的消息");
        return;
    }

    if (clientSockets.contains(targetId)) {
        QTcpSocket *socket = clientSockets[targetId];
        socket->write(QString("MSG:%1\n").arg(message).toUtf8());

        // 在进程日志中记录发送的消息
        logProcessMessage(targetId, message, true);
        messageInput->clear();
    } else {
        QMessageBox::warning(this, "警告", QString("进程ID:%1 不在线").arg(targetId));
    }
}

// 修改后的广播消息函数
void MainWindow::broadcastMessage()
{
    QString message = messageInput->text().trimmed();
    if (message.isEmpty()) {
        QMessageBox::warning(this, "警告", "请输入要发送的消息");
        return;
    }

    if (clientSockets.isEmpty()) {
        QMessageBox::warning(this, "警告", "当前没有连接的子进程");
        return;
    }

    QByteArray data = QString("MSG:%1\n").arg(message).toUtf8();

    // 广播到所有客户端，并在每个进程的日志中记录
    for (auto it = clientSockets.begin(); it != clientSockets.end(); ++it) {
        int processId = it.key();
        QTcpSocket *socket = it.value();

        socket->write(data);
        logProcessMessage(processId, QString("(广播) %1").arg(message), true);
    }

    // 在系统日志中记录广播信息
    logSystemMessage(QString("广播消息到 %1 个进程: %2").arg(clientSockets.size()).arg(message), true);
    messageInput->clear();
}

void MainWindow::logMessage(const QString &message, bool isSent, int processId)
{
    if (processId == -1) {
        // 系统消息
        logSystemMessage(message, isSent);
    } else {
        // 进程消息
        logProcessMessage(processId, message, isSent);
    }
}

void MainWindow::onStandbyProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    Q_UNUSED(exitCode);
    Q_UNUSED(exitStatus);

    logSystemMessage("备机进程已退出");

    // 清理资源
    if (standbyProcess) {
        standbyProcess->deleteLater();
        standbyProcess = nullptr;
    }

    // 如果不是主动激活备机，则重新创建
    if (!isStandbyActive) {
        QTimer::singleShot(5000, this, &MainWindow::createStandbyProcess);
    }
}

//void MainWindow::updateHeartbeatStatus(bool isNormal, const QStringList& aliveProcesses)
//{
//    if (isNormal) {
//        heartbeatStatusLabel->setText(QString("心跳状态: 正常 (活跃进程: %1)").arg(aliveProcesses.size()));
//        heartbeatStatusLabel->setStyleSheet("color: green;");
//    } else {
//        heartbeatStatusLabel->setText(QString("心跳状态: 异常 (活跃进程: %1)").arg(aliveProcesses.size()));
//        heartbeatStatusLabel->setStyleSheet("color: red;");
//    }
//}

void MainWindow::checkHeartbeat()
{
    qint64 currentTime = QDateTime::currentMSecsSinceEpoch();
    const qint64 heartbeatTimeout = 10000;

    QStringList deadProcesses;
    QStringList aliveProcesses;
    QStringList disconnectedProcesses;

    for (auto it = clientSockets.begin(); it != clientSockets.end(); ++it) {
        int processId = it.key();

        {
            QMutexLocker locker(&replacementMutex);
            if (replacingProcesses.contains(processId)) {
                aliveProcesses.append(QString("进程%1(替换中)").arg(processId));
                continue;
            }
        }

        if (!lastHeartbeat.contains(processId)) {
            lastHeartbeat[processId] = currentTime;
            updateProcessHeartbeatStatus(processId, true);
            aliveProcesses.append(processId == 0 ? "备机" : QString::number(processId));
            continue;
        }

        qint64 lastTime = lastHeartbeat[processId];
        bool isNormal = (currentTime - lastTime <= heartbeatTimeout);

        updateProcessHeartbeatStatus(processId, isNormal);

        if (processId == 0) {
            if (isNormal) {
                aliveProcesses.append("备机");
            } else {
                //  更严格的备机检查
                if (clientSockets.contains(0) && isStandbyActive) {
                    logSystemMessage("警告: 备机进程心跳超时，将重新创建备机");
                    deadProcesses.append("备机");
                    cleanupTimeoutProcess(0);
                    isStandbyActive = false;
                    standbyId = -1;
                    QTimer::singleShot(1000, this, &MainWindow::createStandbyProcess);
                } else {
                    // 备机可能已经升级为正常进程，移除心跳记录
                    lastHeartbeat.remove(0);
                    logSystemMessage("清理已升级备机的心跳记录");
                }
            }
            continue;
        }

        if (!isNormal) {
            deadProcesses.append(QString::number(processId));
            logSystemMessage(QString("警告: 进程ID:%1 心跳超时，开始替换流程").arg(processId));

            // 清理该进程的传输任务
            if (activeFileTransfers.contains(processId)) {
                logSystemMessage(QString("清理进程ID:%1 的文件传输任务").arg(processId));
                removeFileTransferStatus(processId);
            }

            if (activeLiveStreams.contains(processId)) {
                logSystemMessage(QString("清理进程ID:%1 的直播传输任务").arg(processId));
                removeLiveStreamStatus(processId);
            }

            //  更严格的备机可用性检查
            if (standbyProcess && standbyProcess->state() == QProcess::Running &&
                    clientSockets.contains(0) && isStandbyActive && standbyId == 0) {

                logSystemMessage(QString("使用备机替换心跳超时的进程ID:%1").arg(processId));
                disableProcessInSelectors(processId, "正在替换");
                cleanupTimeoutProcess(processId);
                replaceDeadProcess(processId, 0);
            } else {
                logSystemMessage("错误: 无可用备机进行替换，标记进程为失效");
                cleanupTimeoutProcess(processId);
                markProcessAsDeadWithUICleanup(processId);
            }
        } else {
            aliveProcesses.append(QString::number(processId));
        }
    }

    //  检查已断开但仍在心跳记录中的进程
    QList<int> heartbeatIds = lastHeartbeat.keys();
    for (int processId : heartbeatIds) {
        if (!clientSockets.contains(processId) && processId != 0) {
            qint64 lastTime = lastHeartbeat[processId];
            qint64 timeSinceLastHeartbeat = currentTime - lastTime;

            if (timeSinceLastHeartbeat > heartbeatTimeout) {
                disconnectedProcesses.append(QString::number(processId));
                deadProcesses.append(QString::number(processId));
                logSystemMessage(QString("进程ID:%1 断开连接且心跳超时，开始替换流程").arg(processId));

                // 清理该进程的传输任务
                if (activeFileTransfers.contains(processId)) {
                    removeFileTransferStatus(processId);
                }
                if (activeLiveStreams.contains(processId)) {
                    removeLiveStreamStatus(processId);
                }

                if (standbyProcess && standbyProcess->state() == QProcess::Running &&
                        clientSockets.contains(0) && isStandbyActive && standbyId == 0) {

                    logSystemMessage(QString("使用备机替换断开超时的进程ID:%1").arg(processId));
                    disableProcessInSelectors(processId, "正在替换");
                    replaceDeadProcess(processId, 0);
                } else {
                    logSystemMessage("错误: 无可用备机进行替换，标记进程为失效");
                    markProcessAsDeadWithUICleanup(processId);
                }

                // 清理心跳记录
                lastHeartbeat.remove(processId);
            } else {
                disconnectedProcesses.append(QString::number(processId));
            }
        }
    }

    // 更新传输状态
    if (activeFileTransfers.isEmpty() && hasActiveFileTransfers) {
        hasActiveFileTransfers = false;
        updateFileTransferUIState(false);
        if (multiTransferTimer && multiTransferTimer->isActive()) {
            multiTransferTimer->stop();
        }
    }

    if (activeLiveStreams.isEmpty() && hasActiveLiveStreams) {
        hasActiveLiveStreams = false;
        updateLiveStreamUIState(false);
        stopLocalPreview();
    }

    // 在系统日志中记录整体状态
    QStringList statusParts;
    if (!aliveProcesses.isEmpty()) {
        statusParts.append(QString("正常: %1").arg(aliveProcesses.join(",")));
    }
    if (!disconnectedProcesses.isEmpty()) {
        statusParts.append(QString("断开: %1").arg(disconnectedProcesses.join(",")));
    }
    if (!deadProcesses.isEmpty()) {
        statusParts.append(QString("超时: %1").arg(deadProcesses.join(",")));
    }

    if (statusParts.isEmpty()) {
        logSystemMessage("系统状态: 无活跃进程");
    } else {
        logSystemMessage(QString("系统状态: %1 | 活跃传输: 文件:%2 直播:%3")
                         .arg(statusParts.join(" | "))
                         .arg(activeFileTransfers.size())
                         .arg(activeLiveStreams.size()));
    }
}


void MainWindow::cleanupTimeoutProcess(int processId)
{
    // 移除心跳记录
    lastHeartbeat.remove(processId);

    // 确保从连接映射中移除（可能已经在断开连接时移除了）
    if (clientSockets.contains(processId)) {
        QTcpSocket* socket = clientSockets[processId];
        clientSockets.remove(processId);
        socketToId.remove(socket);
        socket->disconnectFromHost();
        socket->deleteLater();
    }

    logSystemMessage(QString("已清理超时进程ID:%1 的资源").arg(processId));
}


void MainWindow::updateProcessSelector(int newId, int oldId)
{
    // 移除旧ID（如果是备机ID 0，则不会在选择器中）
    int index = targetSelector->findData(oldId);
    if (index != -1) {
        targetSelector->removeItem(index);
    }

    // 添加新ID（只有非备机ID才添加）
    if (newId != 0) {
        targetSelector->addItem(QString("进程 %1").arg(newId), newId);
    }
}

// 获取特定子窗口状态
QVariantMap MainWindow::getChildStatus(int childId) const
{
    return childStatusMap.value(childId);
}

// 获取所有子窗口状态
QMap<int, QVariantMap> MainWindow::getAllChildStatus() const
{
    return childStatusMap;
}

// 处理状态更新
void MainWindow::processStatusUpdate(int childId, const QVariantMap &status)
{
    childStatusMap[childId] = status;
    // 更新最后心跳时间
    lastHeartbeat[childId] = QDateTime::currentMSecsSinceEpoch();
}


void MainWindow::handleProcessVideoFileList(QTcpSocket *socket, const QJsonObject &message)
{
    int processId = message["processId"].toInt();
    QJsonArray fileArray = message["files"].toArray();

    QList<ProcessVideoFileInfo> fileList;
    for (const QJsonValue &value : fileArray) {
        QJsonObject fileObj = value.toObject();
        ProcessVideoFileInfo info;
        info.fileName = fileObj["fileName"].toString();
        info.filePath = fileObj["filePath"].toString();
        info.fileSize = fileObj["fileSize"].toVariant().toLongLong();  // 直接转为 qint64
        info.createdTime = QDateTime::fromString(fileObj["createdTime"].toString(), Qt::ISODate);
        fileList.append(info);
    }

    processVideoFiles[processId] = fileList;

    logSystemMessage(QString("收到进程ID:%1 的视频文件列表，共 %2 个文件").arg(processId).arg(fileList.size()));

    // 如果当前选中的就是这个进程，刷新显示
    int currentProcessId = processVideoSelector->currentData().toInt();
    if (currentProcessId == processId) {
        refreshProcessVideoFiles(processId);
    }
}

void MainWindow::handleLiveStreamRequest(QTcpSocket *socket, const QString &message)
{
    int senderId = socketToId.value(socket, -1);
    if (senderId == -1) {
        logSystemMessage("收到来自未知套接字的直播请求");
        return;
    }

    logProcessMessage(senderId, "请求直播流");

    // 检查是否已经有活跃的直播流发送给该进程
    if (activeLiveStreams.contains(senderId)) {
        logSystemMessage(QString("进程ID:%1 已经在接收直播流").arg(senderId));
        logProcessMessage(senderId, "已经在接收直播流，请求被忽略");
        return;
    }

    // 检查是否有其他进程在接收直播流
    if (!activeLiveStreams.isEmpty()) {
        QString activeTargets;
        QStringList targetList;
        for (auto it = activeLiveStreams.begin(); it != activeLiveStreams.end(); ++it) {
            targetList.append(QString::number(it.key()));
        }
        activeTargets = targetList.join(", ");

        logSystemMessage(QString("进程ID:%1 请求直播流，当前活跃直播目标: [%2]")
                         .arg(senderId).arg(activeTargets));

        // 可以选择自动添加到直播列表，或者提示用户
        QMessageBox::StandardButton reply = QMessageBox::question(this,
                                                                  "直播请求",
                                                                  QString("进程ID:%1 请求直播流。\n当前正在向以下进程直播: %2\n\n是否将此进程添加到直播列表？")
                                                                  .arg(senderId).arg(activeTargets),
                                                                  QMessageBox::Yes | QMessageBox::No);

        if (reply == QMessageBox::Yes) {
            // 获取当前直播流URL（从第一个活跃流中获取）
            QString currentStreamUrl;
            if (!activeLiveStreams.isEmpty()) {
                currentStreamUrl = activeLiveStreams.first()->streamUrl;
            }

            if (!currentStreamUrl.isEmpty()) {
                // 自动添加该进程到直播列表
                createLiveStreamStatus(senderId, currentStreamUrl);

                // 发送直播开始命令
                QSize currentResolution = liveResolutionCombo->currentData().toSize();
                int currentFps = liveFpsSpinBox->value();

                QString startCommand = QString("LIVE_STREAM_START|%1|%2|%3|%4\n")
                        .arg(currentStreamUrl)
                        .arg(currentResolution.width())
                        .arg(currentResolution.height())
                        .arg(currentFps);

                qint64 bytesWritten = socket->write(startCommand.toUtf8());
                if (bytesWritten != -1) {
                    logSystemMessage(QString("已自动添加进程ID:%1 到直播列表").arg(senderId));
                    logProcessMessage(senderId, "已添加到直播列表，开始接收直播流", true);

                    // 更新UI状态
                    if (!hasActiveLiveStreams) {
                        hasActiveLiveStreams = true;
                        updateLiveStreamUIState(true);
                    }
                } else {
                    logSystemMessage(QString("向进程ID:%1 发送直播命令失败").arg(senderId));
                    removeLiveStreamStatus(senderId);
                }
            }
        } else {
            logProcessMessage(senderId, "直播请求被用户拒绝");
        }
    } else {
        // 没有活跃的直播流，提示用户启动直播
        QMessageBox::information(this, "直播请求",
                                 QString("进程ID:%1 请求直播流，但当前没有活跃的直播。\n请在直播传输标签页中启动直播。").arg(senderId));
        logProcessMessage(senderId, "直播请求收到，但当前没有活跃的直播流");
    }
}
void MainWindow::handleLiveStreamStopRequest(QTcpSocket *socket, const QString &message)
{
    int senderId = socketToId.value(socket, -1);
    if (senderId == -1) {
        logSystemMessage("收到来自未知套接字的直播停止请求");
        return;
    }

    logProcessMessage(senderId, "请求停止直播流");
    logSystemMessage(QString("进程ID:%1 请求停止直播流").arg(senderId));

    // 检查该进程是否有活跃的直播流
    if (activeLiveStreams.contains(senderId)) {
        // 停止发送给该特定进程的直播流
        removeLiveStreamStatus(senderId);

        logSystemMessage(QString("已停止向进程ID:%1 的直播传输").arg(senderId));
        logProcessMessage(senderId, "直播流传输已停止");

        // 如果这是最后一个活跃的直播流，停止本地预览和更新UI
        if (activeLiveStreams.isEmpty()) {
            hasActiveLiveStreams = false;
            updateLiveStreamUIState(false);
            stopLocalPreview();

            logSystemMessage("所有直播流已停止，停止本地预览");
        } else {
            logSystemMessage(QString("剩余 %1 个活跃直播流继续运行").arg(activeLiveStreams.size()));
        }
    } else {
        // 该进程没有活跃的直播流
        logSystemMessage(QString("进程ID:%1 没有活跃的直播流，忽略停止请求").arg(senderId));
        logProcessMessage(senderId, "没有活跃的直播流，停止请求被忽略");
    }
}
