#ifndef CHILDWINDOW_H
#define CHILDWINDOW_H

#include <QMainWindow>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTimer>
#include <QTcpSocket>
#include <QTextEdit>
#include <QLineEdit>
#include <QGroupBox>
#include <QMessageBox>
#include <QDateTime>
#include <QTabWidget>
#include <QListWidget>
#include <QFile>
#include <QDesktopServices>
#include <QUrl>

// 前向声明
class VideoDecoder;
class VideoWidget;
class MainWindow; // 只保留前向声明

// 视频文件信息结构
struct VideoFileInfo {
    QString fileName;
    QString filePath;
    qint64 fileSize;
    QDateTime createdTime;
};

class ChildWindow : public QMainWindow
{
    Q_OBJECT

public:
    ChildWindow(int id, int serverPort, QWidget *parent = nullptr);
    ~ChildWindow();

    //  设置 MainWindow 实例
    void setMainWindowInstance(MainWindow *instance);

private slots:
    void closeWindow();
    void updateTime();
    QVariantMap getStatus() const;

    // TCP相关槽
    void connectToServer();
    void onConnected();
    void onDisconnected();
    void onSocketError(QAbstractSocket::SocketError socketError);
    void onReadyRead();
    void sendMessage();
    void sendStatusUpdate();
    void sendHeartbeat();

    // 视频相关槽函数
    void onVideoFrameDecoded(const QImage &image);
    void playLiveStream();
    void stopLiveStream();

    // 视频文件管理槽函数
    void deleteSelectedVideoFile();
    void openStorageDirectory();
    void loadVideoFileList();

    // 备机替换相关槽函数
    void handleReplaceRequest(int newProcessId);
    void confirmReplacement(int newProcessId);

private:

    enum ReceiveState {
        STATE_WAITING_MESSAGE,      // 等待新消息
        STATE_RECEIVING_VIDEO_DATA, // 正在接收视频数据
        STATE_RECEIVING_LIVE_FRAME  // 正在接收直播帧
    };

    // 基本UI组件
    QWidget *centralWidget;
    QVBoxLayout *mainLayout;
    QLabel *idLabel;
    QLabel *timeLabel;
    QLabel *connectionStatusLabel;
    QPushButton *closeButton;
    QTimer *timer;
    QTimer *heartbeatTimer;

    QByteArray dataBuffer;              // TCP数据缓冲区
    int totalChunks;                    // 文件传输总块数
    int receivedChunks;                 // 已接收的块数

    // 进程基本信息
    int processId;
    int elapsedSeconds;
    int serverPort;

    // 备机替换状态
    bool isStandbyMode;
    bool isBeingReplaced;
    int originalProcessId;

    // TCP相关
    QTcpSocket *socket;
    bool isConnected;

    // 通信UI组件
    QTextEdit *messageLog;
    QLineEdit *messageInput;
    QPushButton *sendButton;
    QPushButton *statusButton;

    // 视频相关组件
    QTabWidget *videoTabWidget;

    // 视频存储标签页组件
    QWidget *videoStorageWidget;
    QLabel *storageStatusLabel;
    QLabel *receivingStatusLabel;
    QListWidget *videoFileListWidget;
    QPushButton *refreshFileListButton;
    QPushButton *deleteSelectedFileButton;
    QPushButton *openStorageDirButton;

    // 直播播放标签页组件
    QWidget *liveStreamWidget;
    QPushButton *playLiveButton;
    QPushButton *stopLiveButton;
    QLabel *liveStatusLabel;
    VideoDecoder *videoDecoder;
    VideoWidget *videoWidget;

    // 视频状态
    bool isReceivingVideo;  // 是否正在接收视频文件
    bool isPlayingVideo;    // 是否正在播放直播

    // 视频存储相关
    QString videoStorageDir;
    QList<VideoFileInfo> videoFileList;

    // 视频文件接收相关
    QString currentReceivingFileName;
    QFile currentVideoFile;
    qint64 expectedFileSize;
    qint64 receivedFileSize;

    // 数据接收缓冲区相关
    QByteArray receiveBuffer;     // 接收缓冲区
    bool expectingVideoData;      // 是否正在期待视频数据
    int expectedDataLength;       // 期待的数据长度
    QString currentMessageType;   // 当前消息类型

    ReceiveState currentState;
    int expectedVideoDataSize;      // 期望的视频数据大小
    int expectedLiveFrameSize;      // 期望的直播帧大小
    int videoDataReceived;          // 已接收的视频数据大小
    int liveFrameReceived;          // 已接收的直播帧大小
    int currentVideoChunk;          // 当前视频块编号

    //  MainWindow 实例引用
    MainWindow *mainWindowInstance;

    // 直播帧缓冲区
    QByteArray currentLiveFrameBuffer;  // 当前直播帧缓冲区

    // Log Path
    QString LogStorageDir;

    // UI设置方法
    void setupInfoArea();
    void setupTcpClient();
    void setupCommunicationUI();
    void setupVideoComponents();
    void setupVideoStorageTab();
    void setupLiveStreamTab();

    // 视频存储方法
    void setupVideoStorage();
    void updateVideoFileListUI();
    void sendVideoFileListToMain();

    // 视频数据处理方法
    void handleLiveVideoFrame(const QByteArray &data);
    void handleVideoFileData(const QByteArray &data);
    bool processVideoFileDataPacket();
    bool processLiveVideoFramePacket();
    bool processTextMessage();
    void handleVideoFileDataChunk(const QByteArray &fileData, int chunkNumber);
    void handleLiveVideoFrameData(const QByteArray &videoData);
    void handleJsonMessage(const QString &jsonString);
    int findJsonMessageEnd();
    int findMessageEnd();

    // 备机替换相关方法
    void updateProcessId(int newId);
    void updateWindowTitle();
    void notifyReplacementComplete(int newId, bool success);
    void handleReplacementFailure(const QString &reason);
    void handleTextMessageOriginal(const QByteArray &data);
    bool processCompleteMessage();
    int findTextMessageEnd();
    bool handleCompleteVideoFrame();
    bool handleCompleteFileData();
    void protectProcessLifecycle();

    //  直播流控制相关方法
    void notifyMainWindowStartLiveStream(const QString &streamUrl);
    void notifyMainWindowStopLiveStream();

    //  视频控制相关方法
    void handleVideoControlCommand(const QString &command, const QString &parameter = "");
    void notifyMainWindowVideoControl(const QString &command, const QString &parameter = "");

    // 辅助方法
    void logMessage(const QString &message, bool isSent = false);
    void safeCleanup();
    void monitorConnectionState();

    // 通信方法
    bool processWaitingMessage();
    bool parseVideoFileHeader();
    bool processVideoDataState();
    bool parseLiveFrameHeader();
    bool processLiveFrameState();
    bool parseJsonMessage();
    bool parseTextMessage();
    void resetReceiveState();
    void handleSingleTextMessage(const QString &message);
};

#endif // CHILDWINDOW_H
