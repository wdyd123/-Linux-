#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QProcess>
#include <QList>
#include <QMap>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTextEdit>
#include <QLineEdit>
#include <QComboBox>
#include <QTabWidget>
#include <QTimer>
#include <QSpinBox>
#include <QSlider>
#include <QScrollArea>
#include <QFileDialog>
#include <QMessageBox>
#include <QDateTime>
#include <QListWidget>
#include <QProgressBar>
#include <QFile>
#include <QStandardItemModel>
#include <QStandardItem>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QQueue>
#include <QElapsedTimer>
#include <QMediaPlayer>
#include <QVideoWidget>
#include <QCheckBox>
#include <QGroupBox>
#include "videoencoder.h"

// 前向声明
class VideoEncoder;
class VideoDecoder;
class VideoWidget;

// 进程视频文件信息结构
struct ProcessVideoFileInfo {
    QString fileName;
    QString filePath;
    qint64 fileSize;
    QDateTime createdTime;
};

// 文件传输状态结构


// 直播传输状态结构
struct LiveStreamStatus {
    int targetId;
    QString streamUrl;
    QSize resolution;
    int fps;
    int bitrate;
    bool active;
    QLabel* statusLabel;

    LiveStreamStatus() : targetId(-1), resolution(640, 480), fps(30),
        bitrate(800000), active(false), statusLabel(nullptr) {}
};

struct VideoTransmissionParams {
    QSize resolution;
    int fps;
    int bitrate;
    VideoSourceType sourceType;
    QString sourcePath;

    VideoTransmissionParams()
        : resolution(640, 480), fps(30), bitrate(800000),
          sourceType(VideoSourceType::None), sourcePath("") {}
};

struct SimpleAdaptiveControl {
    int sendInterval = 10;          // 发送间隔(ms)
    int chunkSize = 8192;          // 当前块大小
    double speedMbps = 0.0;        // 当前速度(Mbps)

    // 历史统计
    QQueue<double> speedHistory;    // 速度历史(最近10次)
    qint64 lastAdjustTime = 0;     // 上次调整时间
    int stableCount = 0;           // 稳定传输计数

    // 参数范围
    const int MIN_INTERVAL = 3;
    const int MAX_INTERVAL = 50;
    const int MIN_CHUNK = 1024;
    const int MAX_CHUNK = 32768;
};

struct FileTransferStatus {
    int targetId;
    QString fileName;
    QString filePath;
    qint64 totalSize;
    qint64 transferredSize;
    qint64 totalChunks;
    qint64 currentChunk;
    QFile file;
    QQueue<QByteArray> queue;
    QElapsedTimer speedTimer;
    qint64 lastSpeedUpdate;
    qint64 bytesTransferredSinceLastUpdate;
    double currentSpeed;
    bool paused;
    QProgressBar* progressBar;
    QLabel* statusLabel;
    SimpleAdaptiveControl adaptive;  // 简单自适应控制
    FileTransferStatus() : targetId(-1), totalSize(0), transferredSize(0),
        totalChunks(0), currentChunk(0), lastSpeedUpdate(0),
        bytesTransferredSinceLastUpdate(0), currentSpeed(0.0),
        paused(false), progressBar(nullptr), statusLabel(nullptr), adaptive() {}
};

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

    QVariantMap getChildStatus(int childId) const;
    QMap<int, QVariantMap> getAllChildStatus() const;

private slots:
    void createNewProcess();
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void createStandbyProcess();
    void replaceDeadProcess(int deadId, int standbyId);
    void updateProcessSelector(int newId, int oldId);
    void onStandbyProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);

    // 备机替换相关槽函数
    void handleReplaceAck(QTcpSocket *socket, const QString &message);
    void handleReplaceFail(QTcpSocket *socket, const QString &message);
    void checkReplacementTimeout(int deadId, int standbyId);
    void safelyDeleteSocket(QTcpSocket* socket);

    // TCP相关槽函数
    void onNewConnection();
    void onSocketDisconnected();
    void onSocketReadyRead();
    void sendMessage();
    void broadcastMessage();
    void checkHeartbeat();

    // 多文件传输相关槽函数
    void browseTransferFile();
    void startMultiFileTransfer();
    void stopFileTransfer();
    void stopAllFileTransfers();
    void transferFileChunk();
    void selectAllFileTargets();
    void clearFileTargetSelection();
    //自适应控制
    bool checkAdaptiveFlowControl(FileTransferStatus* transfer, QTcpSocket* socket);
    bool sendAdaptiveChunk(FileTransferStatus* transfer, QTcpSocket* socket, int targetId);
    QByteArray getAdaptiveChunk(FileTransferStatus* transfer, int targetSize);
    void updateAdaptiveControl(FileTransferStatus* transfer);
    void analyzeAndAdjust(FileTransferStatus* transfer);
    void optimizeForStableNetwork(FileTransferStatus* transfer);
    void updateTransferStatus(FileTransferStatus* transfer, const QString& message);


    // 多直播传输相关槽函数
    void testLiveStreamConnection();
    void onPresetLiveStreamSelected(int index);
    void startMultiLiveStreaming();
    void stopLiveStreaming();
    void stopAllLiveStreaming();
    void pauseLiveStreaming();
    void resumeLiveStreaming();
    void updateLiveStreamParams();
    void onLiveFrameEncoded(const QByteArray &data);
    void onRawFrameReady(const QImage &frame);
    void selectAllLiveTargets();
    void clearLiveTargetSelection();

    // 视频编码器状态槽函数
    void onVideoSourceLoaded();
    void onVideoSourceFinished();

    // 进程视频管理槽函数
    void onProcessVideoSelectorChanged(int index);
    void refreshProcessVideoList();
    void refreshProcessVideoFiles(int processId);
    void playSelectedProcessVideo();
    void deleteSelectedProcessVideo();

    // 视频源选择相关槽函数
    void browseVideoFile();
    void testStreamConnection();

    // UI选择器管理相关方法
    void disableProcessInSelectors(int processId, const QString &reason);
    void enableProcessInSelectors(int processId, const QString &newStatus);
    void updateUIAfterSuccessfulReplacement(int processId);
    void markProcessAsDeadWithUICleanup(int processId);

    // 视频控制槽函数
    void sendVideoControlPlay();
    void sendVideoControlPause();
    void sendVideoControlStop();
    void sendVideoControlResume();
    void sendVideoControlNext();
    void sendVideoControlPrevious();

private:
    // 基本UI组件
    QWidget *centralWidget;
    QHBoxLayout *mainLayout;
    QPushButton *createButton;
    QLabel *statusLabel;

    // 进程管理
    QList<QProcess*> childProcesses;
    int processCount;

    // 备机相关成员
    QProcess* standbyProcess;
    bool isStandbyActive;
    int standbyId;
    VideoTransmissionParams pendingVideoParams;

    QSet<int> replacingProcesses;
    QMutex replacementMutex;
    QMap<QTcpSocket*, bool> socketPendingDelete;

    // TCP服务器和客户端管理
    QTcpServer *tcpServer;
    QMap<int, QTcpSocket*> clientSockets;
    QMap<QTcpSocket*, int> socketToId;
    QMap<int, qint64> lastHeartbeat;
    QTimer *heartbeatCheckTimer;

    // 通信UI组件
    QTabWidget *logTabWidget;
    QMap<int, QTextEdit*> processLogs;
    QTextEdit *systemLog;
    QLineEdit *messageInput;
    QComboBox *targetSelector;
    QPushButton *sendButton;
    QPushButton *broadcastButton;

    // 视频组件
    VideoEncoder *videoEncoder;
    VideoDecoder *videoDecoder;

    // 主视频选项卡
    QTabWidget *videoTabWidget;

    // 多文件传输标签页组件
    QWidget *fileTransferWidget;
    QLineEdit *transferFileLineEdit;
    QPushButton *browseTransferFileButton;
    QListWidget *fileTransferTargetsList;  // 改为列表选择
    QPushButton *selectAllFileTargetsButton;
    QPushButton *clearFileTargetSelectionButton;
    QPushButton *startMultiFileTransferButton;
    QPushButton *stopFileTransferButton;
    QPushButton *stopAllFileTransfersButton;
    QScrollArea *fileTransferStatusArea;
    QWidget *fileTransferStatusWidget;
    QVBoxLayout *fileTransferStatusLayout;

    // 多直播传输标签页组件
    QWidget *liveStreamWidget;
    QLineEdit *liveStreamUrlLineEdit;
    QPushButton *testLiveStreamButton;
    QComboBox *presetLiveStreamCombo;
    QListWidget *liveStreamTargetsList;  // 改为列表选择
    QPushButton *selectAllLiveTargetsButton;
    QPushButton *clearLiveTargetSelectionButton;
    QPushButton *startMultiLiveStreamButton;
    QPushButton *stopLiveStreamButton;
    QPushButton *stopAllLiveStreamButton;
    QPushButton *pauseLiveStreamButton;
    QPushButton *resumeLiveStreamButton;
    QSpinBox *liveBitrateSpinBox;
    QSpinBox *liveFpsSpinBox;
    QComboBox *liveResolutionCombo;
    VideoWidget *localLiveVideoWidget;
    QScrollArea *liveStreamStatusArea;
    QWidget *liveStreamStatusWidget;
    QVBoxLayout *liveStreamStatusLayout;

    // 进程视频管理标签页组件
    QWidget *processVideoWidget;
    QComboBox *processVideoSelector;
    QPushButton *refreshProcessVideoButton;
    QListWidget *processVideoFilesWidget;
    QPushButton *playSelectedVideoButton;
    QPushButton *deleteSelectedVideoButton;

    // 视频源选择组件
    QLineEdit *videoFileLineEdit;
    QPushButton *browseVideoFileButton;
    QLineEdit *streamUrlLineEdit;
    QPushButton *testStreamButton;
    QComboBox *presetStreamCombo;
    VideoWidget *localVideoWidget;

    // 多传输状态管理
    QMap<int, FileTransferStatus*> activeFileTransfers;  // 活跃的文件传输
    QMap<int, LiveStreamStatus*> activeLiveStreams;      // 活跃的直播流
    QTimer *multiTransferTimer;  // 多传输定时器

    // 传输状态
    bool hasActiveFileTransfers;
    bool hasActiveLiveStreams;

    // 文件传输优化相关
    QElapsedTimer transferSpeedTimer;
    qint64 lastSpeedUpdate;
    qint64 bytesTransferredSinceLastUpdate;
    double currentTransferSpeed;

    // 进程视频文件管理
    QMap<int, QList<ProcessVideoFileInfo>> processVideoFiles;

    // 子窗口状态存储
    QMap<int, QVariantMap> childStatusMap;

    // 视频控制相关变量
    bool positionSliderPressed;
    QMap<QTcpSocket*, QByteArray> socketBuffers;

    QMediaPlayer *localPreviewPlayer = nullptr;
    QVideoWidget *localPreviewVideoWidget = nullptr;

    // UI设置方法
    void setupLeftPanel();
    void setupVideoPanel();
    void setupMultiFileTransferTab();
    void setupMultiLiveStreamTab();
    void setupProcessVideoTab();
    void setupVideoComponents();
    void setupTcpServer();
    void setupCommunicationUI(QVBoxLayout *parentLayout);

    // 状态更新方法
    void updateFileTransferUIState(bool hasActiveTransfers);
    void updateLiveStreamUIState(bool hasActiveStreams);

    // 多文件传输方法
    void createFileTransferStatus(int targetId, const QString &filePath);
    void removeFileTransferStatus(int targetId);
    void updateFileTransferProgress(int targetId);
    void completeFileTransfer(int targetId);
    void prepareTransferChunks(FileTransferStatus* transfer);
    void adjustTransferInterval(QTcpSocket *socket, FileTransferStatus* transfer);
    void pauseFileTransfer(int targetId);
    void resumeFileTransfer(int targetId);

    // 多直播传输方法
    void createLiveStreamStatus(int targetId, const QString &streamUrl);
    void removeLiveStreamStatus(int targetId);
    void startLocalPreview(const QString &streamUrl);
    void stopLocalPreview();

    // 传输恢复方法
    void restoreFileTransfer(int targetId, const QString &filePath);
    void restoreLiveStream(int targetId, const QString &streamUrl);

    // 目标选择相关方法
    QList<int> getSelectedFileTargets();
    QList<int> getSelectedLiveTargets();
    void updateFileTargetsList();
    void updateLiveTargetsList();

    // 进程选择器管理方法
    void addProcessToSelectors(int processId);
    void removeProcessFromSelectors(int processId);
    QList<int> getAvailableProcessIds() const;
    QList<int> getBusyProcessIds() const;

    // 传输清理方法
    void cleanupProcessTransmissions(int processId);

    // 日志方法
    void logMessage(const QString &message, bool isSent = false, int processId = -1);
    void logSystemMessage(const QString &message, bool isSent = false);
    void logProcessMessage(int processId, const QString &message, bool isSent = false);

    // 标签页管理方法
    void createProcessTab(int processId);
    void removeProcessTab(int processId);
    void updateTabTitle(int processId, const QString &status = "");
    void updateProcessHeartbeatStatus(int processId, bool isNormal);
    void updateProcessOfflineStatus(int processId);

    // 备机替换私有方法
    void cleanupDeadProcess(int deadId);
    void markProcessAsDead(int processId);
    void cleanupDisconnectedProcess(int processId, QTcpSocket* socket);
    void updateProcessDisconnectedStatus(int processId);
    void cleanupTimeoutProcess(int processId);
    void updateUIAfterReplacement(int processId);

    // 数据处理方法
    void processStatusUpdate(int childId, const QVariantMap &status);
    void handleProcessVideoFileList(QTcpSocket *socket, const QJsonObject &message);

    // 直播请求处理方法
    void handleLiveStreamRequest(QTcpSocket *socket, const QString &message);
    void handleLiveStreamStopRequest(QTcpSocket *socket, const QString &message);

    // 处理函数声明
    void processSocketData(QTcpSocket *socket);
    bool processVideoFileDataPacket(QTcpSocket *socket, QByteArray &buffer);
    bool processLiveVideoFramePacket(QTcpSocket *socket, QByteArray &buffer);
    bool processTextMessage(QTcpSocket *socket, QByteArray &buffer);
    void handleJsonMessage(QTcpSocket *socket, const QString &jsonString);
    void handleSingleTextMessage(QTcpSocket *socket, const QString &message);
    int findJsonMessageEnd(const QByteArray &buffer);
    int findMessageEnd(const QByteArray &buffer);

    // 远程视频控件映射
    QMap<int, VideoWidget*> remoteVideoWidgets;

    // 视频控制辅助方法
    void sendVideoControlCommand(const QString &command, const QString &parameter = "");

    // 直播传输相关方法
    void testStreamAsync(const QString &streamUrl);
};

#endif // MAINWINDOW_H
