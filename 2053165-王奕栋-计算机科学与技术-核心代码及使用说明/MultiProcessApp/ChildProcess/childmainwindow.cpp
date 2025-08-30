#include "childmainwindow.h"
#include <QDir>
#include <QStandardPaths>
#include <QGuiApplication>
#include <QScreen>
MainWindow::MainWindow(QWidget *parent)
    : QWidget(parent)
    , currentVideoIndex(0)
    , currentPlayer(nullptr)
    , playerContainer(nullptr)
{
    // 打开 JSON 文件
    QFile configFile(":/config/config.json");
    if (!configFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "Failed to open config.json";
        return;
    }

    // 解析 JSON 数据
    QByteArray jsonData = configFile.readAll();
    QJsonDocument doc = QJsonDocument::fromJson(jsonData);
    QJsonObject root = doc.object();

    // 设置窗口属性
    QJsonObject windowConfig = root.value("window").toObject();
    setWindowTitle(windowConfig.value("title").toString("Default Title"));
    resize(windowConfig.value("width").toInt(1920), windowConfig.value("height").toInt(1080));

    // 设置主窗口背景色
    QJsonObject styleConfig = root.value("style").toObject().value("mainWindow").toObject();
    setStyleSheet(QString("background-color: %1;").arg(styleConfig.value("backgroundColor").toString("#ffffff")));

    // 主布局
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // 解析主布局
    QJsonObject layoutConfig = root.value("layout").toObject();
    parseLayout(layoutConfig, mainLayout);

    setLayout(mainLayout);

    // 加载视频播放列表
    loadVideoPlaylist();
}

void MainWindow::parseLayout(const QJsonObject &layoutConfig, QBoxLayout *parentLayout) {
    QString layoutType = layoutConfig.value("type").toString();

    // 创建布局
    QBoxLayout *boxLayout = nullptr;
    if (layoutType == "VBoxLayout") {
        boxLayout = new QVBoxLayout();
    } else if (layoutType == "HBoxLayout") {
        boxLayout = new QHBoxLayout();
    } else {
        qWarning() << "Unsupported layout type:" << layoutType;
        return;
    }

    // 设置布局的拉伸因子
    QJsonArray stretchArray = layoutConfig.value("stretch").toArray();
    for (int i = 0; i < stretchArray.size(); ++i) {
        boxLayout->setStretch(i, stretchArray[i].toInt(0));
    }

    // 解析子元素
    QJsonArray elements = layoutConfig.value("elements").toArray();
    for (const QJsonValue &value : elements) {
        QJsonObject element = value.toObject();
        QString type = element.value("type").toString();

        if (type == "VBoxLayout" || type == "HBoxLayout") {
            // 递归解析子布局
            QBoxLayout *subLayout = nullptr;
            if(type == "VBoxLayout"){
                subLayout = new QVBoxLayout();
            }
            else{
                subLayout = new QHBoxLayout();
            }
            parseLayout(element, subLayout);
            boxLayout->addLayout(subLayout);
        } else if (type == "Frame") {
            QFrame *frame = createFrame(element);
            boxLayout->addWidget(frame);
        } else if (type == "LiveStreamPlayer") {
            // 改进的 LiveStreamPlayer 创建
            QString defaultPath = "";
            QString videoPath = currentVideoFile.isEmpty() ? defaultPath : currentVideoFile;

            LiveStreamPlayer *player = new LiveStreamPlayer(videoPath, true, this);

            // 关键设置：保持视频原始比例
            player->setAspectRatioMode(Qt::KeepAspectRatio);
            player->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

            // 从JSON配置中读取最小尺寸（如果有的话）
            QJsonObject sizeConfig = element.value("minimumSize").toObject();
            if (!sizeConfig.isEmpty()) {
                int minWidth = sizeConfig.value("width").toInt(320);
                int minHeight = sizeConfig.value("height").toInt(240);
                player->setMinimumSize(minWidth, minHeight);
                qDebug() << "Set LiveStreamPlayer minimum size to:" << minWidth << "x" << minHeight;
            }

            currentPlayer = player;
            playerContainer = boxLayout;

            // 连接视频信息信号
            connect(player, &LiveStreamPlayer::videoResolutionChanged,
                    this, [this](const QSize &size) {
                qDebug() << "Video resolution changed to:" << size;
                QString aspectRatio = QString("%1:%2").arg(size.width()).arg(size.height());
                qDebug() << "Aspect ratio:" << aspectRatio;
            });

            boxLayout->addWidget(player);
            qDebug() << "Created LiveStreamPlayer with video:" << videoPath;

        } else if (type == "TopBar") {
            TopBar *topBar = new TopBar(this);
            topBar->setStyleSheet(element.value("styleSheet").toString());
            boxLayout->addWidget(topBar);
        } else if (type == "TrainInfo") {
            QString label = element.value("label").toString();
            QString destination = element.value("destination").toString();
            QString time = element.value("time").toString();
            TrainInfo *trainInfo = new TrainInfo(label, destination, time, this);
            trainInfo->setStyleSheet(element.value("styleSheet").toString());
            boxLayout->addWidget(trainInfo);
        } else if (type == "NoticeInfo") {
            NoticeInfo *noticeInfo = new NoticeInfo(this);
            boxLayout->addWidget(noticeInfo);
        } else if (type == "StationInfo") {
            StationInfo *stationInfo = new StationInfo(this);
            boxLayout->addWidget(stationInfo);
        }
    }

    parentLayout->addLayout(boxLayout);
}
void MainWindow::startLiveStreamPlayback(const QString &streamUrl)
{
    qDebug() << "=== MainWindow::startLiveStreamPlayback ===";
    qDebug() << "Stream URL:" << streamUrl;
    qDebug() << "Current player exists:" << (currentPlayer != nullptr);
    qDebug() << "Player container exists:" << (playerContainer != nullptr);

    if (!currentPlayer) {
        qDebug() << "Creating new LiveStreamPlayer for live stream";
        if (playerContainer) {
            currentPlayer = new LiveStreamPlayer(streamUrl, false, this);

            // 关键：设置播放器以保持比例
            currentPlayer->setAspectRatioMode(Qt::KeepAspectRatio);
            currentPlayer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

            // 连接信号以监控视频状态
            connect(currentPlayer, &LiveStreamPlayer::videoResolutionChanged,
                    this, [this](const QSize &size) {
                qDebug() << "Video resolution detected:" << size;
                // 可以在这里根据视频分辨率做进一步调整
            });

            connect(currentPlayer, &LiveStreamPlayer::playbackError,
                    this, [this](const QString &error) {
                qDebug() << "Playback error:" << error;
                // 可以在这里处理播放错误
            });

            playerContainer->addWidget(currentPlayer);
            qDebug() << "LiveStreamPlayer created and added to container";
        } else {
            qDebug() << "Error: playerContainer is null";
            return;
        }
    } else {
        qDebug() << "Using existing player, setting new source";
        currentPlayer->setSource(streamUrl, false);

        // 确保保持比例设置
        currentPlayer->setAspectRatioMode(Qt::KeepAspectRatio);
    }

    // 开始播放
    currentPlayer->play();
    qDebug() << "=== startLiveStreamPlayback completed ===";
}
void MainWindow::stopLiveStreamPlayback()
{
    qDebug() << "MainWindow::stopLiveStreamPlayback() called";

    if (currentPlayer) {
        qDebug() << "Stopping current player";
        currentPlayer->stop();
        qDebug() << "Live stream playback stopped";
    } else {
        qDebug() << "No current player to stop";
    }
}


QFrame* MainWindow::createFrame(const QJsonObject &frameConfig) {
    QFrame *frame = new QFrame(this);
    frame->setFrameShape(static_cast<QFrame::Shape>(frameConfig.value("frameShape").toInt(QFrame::Box)));
    frame->setLineWidth(frameConfig.value("lineWidth").toInt(2));
    frame->setStyleSheet(frameConfig.value("styleSheet").toString());

    // 在 createFrame 函数中添加
    if (frameConfig.contains("widthFraction")) {
        QString fractionStr = frameConfig.value("widthFraction").toString();
        QStringList parts = fractionStr.split("/");

        if (parts.size() == 2) {
            int numerator = parts[0].toInt();
            int denominator = parts[1].toInt();

            if (denominator > 0) {
                QScreen *screen = QGuiApplication::primaryScreen();
                QRect screenGeometry = screen->geometry();
                int targetWidth = screenGeometry.width() * numerator / denominator;

                frame->setFixedWidth(targetWidth);
                frame->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
                qDebug() << "Set Frame width to" << fractionStr << "of screen:" << targetWidth;
            }
        }
    }

    // 配置 Frame 的布局
    QJsonObject layoutConfig = frameConfig.value("layout").toObject();
    if (!layoutConfig.isEmpty()) {
        QBoxLayout *frameLayout = nullptr;
        QString layoutType = layoutConfig.value("type").toString();
        if (layoutType == "VBoxLayout") {
            frameLayout = new QVBoxLayout(frame);
        } else if (layoutType == "HBoxLayout") {
            frameLayout = new QHBoxLayout(frame);
        }

        if (frameLayout) {
            frameLayout->setContentsMargins(0, 0, 0, 0);
            frameLayout->setSpacing(0);
            parseLayout(layoutConfig, frameLayout);
            frame->setLayout(frameLayout);
        }
    }

    return frame;
}

//  设置当前播放的视频文件
void MainWindow::setCurrentVideoFile(const QString &filePath)
{
    currentVideoFile = filePath;
    qDebug() << "Setting current video file to:" << filePath;

    // 在播放列表中查找该文件的索引
    int index = videoPlaylist.indexOf(filePath);
    if (index != -1) {
        currentVideoIndex = index;
    }

    updateVideoPlayer();
}

// 播放视频
void MainWindow::playVideo()
{
    qDebug() << "MainWindow::playVideo() called";
    if (currentPlayer) {
        qDebug() << "Current player exists, calling play()";
        currentPlayer->play();
        qDebug() << "Play command sent to current player";
    } else {
        qDebug() << "No current player, creating new one with current video file";
        // 如果没有播放器且有当前视频文件，重新创建
        if (!currentVideoFile.isEmpty()) {
            updateVideoPlayer();
        } else {
            qDebug() << "No current video file set";
        }
    }
}


//  暂停视频
void MainWindow::pauseVideo()
{
    qDebug() << "MainWindow::pauseVideo() called";
    if (currentPlayer) {
        qDebug() << "Current player exists, calling pause()";
        currentPlayer->pause();
        qDebug() << "Pause command sent to current player";
    } else {
        qDebug() << "No current player available for pause";
    }
}

//  停止视频
void MainWindow::stopVideo()
{
    qDebug() << "MainWindow::stopVideo() called";
    if (currentPlayer) {
        qDebug() << "Current player exists, calling stop()";
        currentPlayer->stop();
        qDebug() << "Stop command sent to current player";
    } else {
        qDebug() << "No current player available for stop";
    }
}

//  恢复视频
void MainWindow::resumeVideo()
{
    qDebug() << "MainWindow::resumeVideo() called";
    if (currentPlayer) {
        qDebug() << "Current player exists, calling resume()";
        currentPlayer->resume();
        qDebug() << "Resume command sent to current player";
    } else {
        qDebug() << "No current player available for resume";
    }
}

//  下一个视频
void MainWindow::nextVideo()
{
    if (videoPlaylist.isEmpty()) {
        qDebug() << "Video playlist is empty";
        return;
    }

    currentVideoIndex = (currentVideoIndex + 1) % videoPlaylist.size();
    currentVideoFile = videoPlaylist[currentVideoIndex];

    qDebug() << "Next video:" << currentVideoFile;
    updateVideoPlayer();
}

//  上一个视频
void MainWindow::previousVideo()
{
    if (videoPlaylist.isEmpty()) {
        qDebug() << "Video playlist is empty";
        return;
    }

    currentVideoIndex = (currentVideoIndex - 1 + videoPlaylist.size()) % videoPlaylist.size();
    currentVideoFile = videoPlaylist[currentVideoIndex];

    qDebug() << "Previous video:" << currentVideoFile;
    updateVideoPlayer();
}

bool MainWindow::isPlayingLiveStream() const
{
    if (!currentPlayer) {
        return false;
    }

    QString source = currentPlayer->getCurrentSource();
    // 检查是否是网络流（RTSP、HTTP等）
    return source.startsWith("rtsp://") ||
            source.startsWith("http://") ||
            source.startsWith("https://") ||
            source.startsWith("rtp://");
}


// 获取当前播放的源信息
QString MainWindow::getCurrentPlayingSource() const
{
    if (currentPlayer) {
        return currentPlayer->getCurrentSource();
    }
    return QString();
}

//  更新视频播放器
void MainWindow::updateVideoPlayer()
{
    if (!playerContainer || currentVideoFile.isEmpty()) {
        return;
    }

    // 移除旧的播放器
    if (currentPlayer) {
        playerContainer->removeWidget(currentPlayer);
        currentPlayer->deleteLater();
        currentPlayer = nullptr;
    }

    // 创建新的播放器
    if (QFile::exists(currentVideoFile)) {
        currentPlayer = new LiveStreamPlayer(currentVideoFile, true, this);
        playerContainer->addWidget(currentPlayer);
        qDebug() << "Updated video player with:" << currentVideoFile;
    } else {
        qDebug() << "Video file does not exist:" << currentVideoFile;
    }
}

//  加载视频播放列表
void MainWindow::loadVideoPlaylist()
{
    // 获取进程视频目录中的所有视频文件
    // 这里假设视频存储在标准位置，你可以根据实际情况调整
    QString documentsPath = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);

    // 尝试多个可能的进程目录
    QStringList possibleDirs = {
        QDir(documentsPath).absoluteFilePath("ProcessVideos/Process_1"),
        QDir(documentsPath).absoluteFilePath("ProcessVideos/Process_2"),
        QDir(documentsPath).absoluteFilePath("ProcessVideos/Process_3"),
        "/home/wyd/Documents/ProcessVideos/Process_1",  // 备用路径
    };

    videoPlaylist.clear();

    QStringList videoExtensions = {"*.mp4", "*.avi", "*.mkv", "*.mov", "*.wmv", "*.flv"};

    for (const QString &dirPath : possibleDirs) {
        QDir dir(dirPath);
        if (dir.exists()) {
            QStringList files = dir.entryList(videoExtensions, QDir::Files, QDir::Time);
            for (const QString &file : files) {
                videoPlaylist.append(dir.absoluteFilePath(file));
            }
        }
    }

    qDebug() << "Loaded video playlist with" << videoPlaylist.size() << "videos:";
    for (const QString &video : videoPlaylist) {
        qDebug() << "  -" << video;
    }

    // 如果列表不为空，设置第一个为当前文件
    if (!videoPlaylist.isEmpty() && currentVideoFile.isEmpty()) {
        currentVideoFile = videoPlaylist.first();
        currentVideoIndex = 0;
    }
}

void MainWindow::setVideoAspectRatioMode(Qt::AspectRatioMode mode)
{
    if (currentPlayer) {
        currentPlayer->setAspectRatioMode(mode);

        QString modeStr;
        switch(mode) {
            case Qt::KeepAspectRatio:
                modeStr = "保持原始比例";
                break;
            case Qt::KeepAspectRatioByExpanding:
                modeStr = "保持比例（裁剪）";
                break;
            case Qt::IgnoreAspectRatio:
                modeStr = "拉伸填充";
                break;
        }
        qDebug() << "Video aspect ratio mode set to:" << modeStr;
    }
}

Qt::AspectRatioMode MainWindow::getVideoAspectRatioMode() const
{
    return currentPlayer ? currentPlayer->getAspectRatioMode() : Qt::KeepAspectRatio;
}

MainWindow::~MainWindow() {}
