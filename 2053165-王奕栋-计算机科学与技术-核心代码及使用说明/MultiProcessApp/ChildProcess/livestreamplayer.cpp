#include "livestreamplayer.h"
#include <QFileInfo>
#include <QDebug>

LiveStreamPlayer::LiveStreamPlayer(const QString &streamUrl, QWidget *parent)
    : QWidget(parent), mediaPlayer(nullptr), videoWidget(nullptr), isLocalSource(false), errorLabel(nullptr)
{
    setupPlayer(streamUrl, false);
}

LiveStreamPlayer::LiveStreamPlayer(const QString &filePath, bool isLocalFile, QWidget *parent)
    : QWidget(parent), mediaPlayer(nullptr), videoWidget(nullptr), isLocalSource(isLocalFile), errorLabel(nullptr)
{
    setupPlayer(filePath, isLocalFile);
}

void LiveStreamPlayer::setupPlayer(const QString &source, bool isLocal)
{
    currentSource = source;
    isLocalSource = isLocal;

    // 清理之前的布局和组件
    if (layout()) {
        QLayoutItem *child;
        while ((child = layout()->takeAt(0)) != nullptr) {
            if (child->widget()) {
                child->widget()->deleteLater();
            }
            delete child;
        }
        delete layout();
    }

    // 重新创建媒体播放器和视频控件
    if (mediaPlayer) {
        mediaPlayer->stop();
        mediaPlayer->deleteLater();
    }
    if (videoWidget) {
        videoWidget->deleteLater();
    }
    if (errorLabel) {
        errorLabel->deleteLater();
        errorLabel = nullptr;
    }

    // 创建新的布局
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // 验证源的有效性
    bool sourceValid = false;
    if (isLocal && !source.isEmpty() && QFileInfo::exists(source)) {
        sourceValid = true;
    } else if (!isLocal && !source.isEmpty()) {
        sourceValid = true;
    }

    if (sourceValid) {
        // 创建视频播放组件
        videoWidget = new QVideoWidget(this);
        mediaPlayer = new QMediaPlayer(this);

        // 关键：设置视频控件属性以保持比例
        videoWidget->setMinimumSize(320, 240);
        videoWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

        // 保持原始比例的关键设置
        videoWidget->setAspectRatioMode(Qt::KeepAspectRatio);

        // 设置背景色
        videoWidget->setStyleSheet("background-color: #1a1a1a;");

        mediaPlayer->setVideoOutput(videoWidget);

        // Qt5兼容的信号连接
        connect(mediaPlayer, &QMediaPlayer::stateChanged, this, [this](QMediaPlayer::State state) {
            QString stateStr;
            switch(state) {
                case QMediaPlayer::PlayingState: stateStr = "Playing"; break;
                case QMediaPlayer::PausedState: stateStr = "Paused"; break;
                case QMediaPlayer::StoppedState: stateStr = "Stopped"; break;
            }
            qDebug() << "LiveStreamPlayer: State changed to:" << stateStr;
        });

        connect(mediaPlayer, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
            QString statusStr;
            switch(status) {
                case QMediaPlayer::LoadedMedia:
                    statusStr = "Loaded";
                    // 延迟获取视频信息，确保元数据已加载
                    QTimer::singleShot(500, this, [this]() {
                        checkVideoResolution();
                    });
                    break;
                case QMediaPlayer::BufferingMedia:
                    statusStr = "Buffering";
                    break;
                case QMediaPlayer::BufferedMedia:
                    statusStr = "Buffered";
                    break;
                case QMediaPlayer::LoadingMedia:
                    statusStr = "Loading";
                    break;
                case QMediaPlayer::InvalidMedia:
                    statusStr = "Invalid";
                    break;
                default:
                    statusStr = QString("Status %1").arg(status);
                    break;
            }
            qDebug() << "LiveStreamPlayer: Media status:" << statusStr;
        });

        // Qt5错误信号连接
        connect(mediaPlayer, static_cast<void(QMediaPlayer::*)(QMediaPlayer::Error)>(&QMediaPlayer::error),
                this, [this](QMediaPlayer::Error error) {
            qDebug() << "LiveStreamPlayer: Error:" << mediaPlayer->errorString();
            emit playbackError(mediaPlayer->errorString());
        });

        // 元数据可用时的处理
        connect(mediaPlayer, &QMediaPlayer::metaDataAvailableChanged, this, [this](bool available) {
            if (available) {
                QTimer::singleShot(100, this, [this]() {
                    checkVideoResolution();
                });
            }
        });

        // 设置媒体源
        if (isLocal) {
            mediaPlayer->setMedia(QUrl::fromLocalFile(source));
            qDebug() << "LiveStreamPlayer: Loading local file:" << source;
        } else {
            mediaPlayer->setMedia(QUrl(source));
            qDebug() << "LiveStreamPlayer: Loading stream:" << source;
        }

        layout->addWidget(videoWidget);

        // 自动播放
        mediaPlayer->play();

    } else {
        // 显示错误信息
        errorLabel = new QLabel(this);
        errorLabel->setText(QString("无法播放源：%1\n%2").arg(
            source.isEmpty() ? "源为空" : source,
            isLocal ? "文件不存在或格式不支持" : "网络源无效或无法访问"
        ));
        errorLabel->setAlignment(Qt::AlignCenter);
        errorLabel->setStyleSheet(
            "color: #ff6b6b; "
            "font-size: 14px; "
            "font-weight: bold; "
            "padding: 20px; "
            "background-color: #2a2a2a; "
            "border: 2px dashed #555; "
            "border-radius: 8px;"
        );
        errorLabel->setWordWrap(true);

        layout->addWidget(errorLabel);
        qDebug() << "LiveStreamPlayer: Cannot play source:" << source;
    }

    setLayout(layout);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    update();
    qDebug() << "LiveStreamPlayer: Setup completed - source:" << source << "valid:" << sourceValid;
}

void LiveStreamPlayer::checkVideoResolution()
{
    if (!mediaPlayer) return;

    // Qt5中获取视频分辨率的方法
    QStringList metaDataKeys = mediaPlayer->availableMetaData();

    // 尝试不同的键名来获取分辨率
    QStringList resolutionKeys = {"Resolution", "VideoResolution", "Size", "VideoSize"};

    for (const QString &key : resolutionKeys) {
        if (metaDataKeys.contains(key)) {
            QVariant resolutionData = mediaPlayer->metaData(key);
            if (!resolutionData.isNull()) {
                QSize videoSize = resolutionData.toSize();
                if (videoSize.isValid() && videoSize.width() > 0 && videoSize.height() > 0) {
                    qDebug() << "LiveStreamPlayer: Found video resolution:" << videoSize << "using key:" << key;
                    updateVideoLayout(videoSize);
                    emit videoResolutionChanged(videoSize);
                    return;
                }
            }
        }
    }

    // 如果无法获取分辨率，使用默认值
    qDebug() << "LiveStreamPlayer: Could not determine video resolution, using defaults";
    qDebug() << "Available metadata keys:" << metaDataKeys;
}

void LiveStreamPlayer::updateVideoLayout(const QSize &videoSize)
{
    if (!videoWidget || !videoSize.isValid()) return;

    qDebug() << "LiveStreamPlayer: Updating layout for video size:" << videoSize;

    // 确保videoWidget使用正确的比例模式
    videoWidget->setAspectRatioMode(Qt::KeepAspectRatio);

    // 计算合适的显示尺寸（保持比例）
    QSize containerSize = size();
    if (containerSize.isEmpty()) {
        containerSize = QSize(800, 600);
    }

    double aspectRatio = double(videoSize.width()) / videoSize.height();
    qDebug() << "LiveStreamPlayer: Video aspect ratio:" << aspectRatio
             << QString("(%1:%2)").arg(videoSize.width()).arg(videoSize.height());
}

void LiveStreamPlayer::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);

    // 当控件大小改变时，重新检查视频分辨率
    if (mediaPlayer) {
        QTimer::singleShot(100, this, [this]() {
            checkVideoResolution();
        });
    }
}

void LiveStreamPlayer::play()
{
    if (mediaPlayer) {
        mediaPlayer->play();
        qDebug() << "LiveStreamPlayer: Play command executed";
    } else {
        qDebug() << "LiveStreamPlayer: No media player available";
    }
}

void LiveStreamPlayer::pause()
{
    if (mediaPlayer) {
        mediaPlayer->pause();
        qDebug() << "LiveStreamPlayer: Pause";
    }
}

void LiveStreamPlayer::stop()
{
    if (mediaPlayer) {
        mediaPlayer->stop();
        qDebug() << "LiveStreamPlayer: Stop";
    }
}

void LiveStreamPlayer::resume()
{
    if (mediaPlayer && mediaPlayer->state() == QMediaPlayer::PausedState) {
        mediaPlayer->play();
        qDebug() << "LiveStreamPlayer: Resume";
    }
}

void LiveStreamPlayer::setSource(const QString &source, bool isLocal)
{
    qDebug() << "LiveStreamPlayer: Changing source to:" << source;

    // 停止当前播放
    if (mediaPlayer) {
        mediaPlayer->stop();
    }

    // 重新设置
    setupPlayer(source, isLocal);
}

void LiveStreamPlayer::setAspectRatioMode(Qt::AspectRatioMode mode)
{
    if (videoWidget) {
        videoWidget->setAspectRatioMode(mode);
        QString modeStr;
        switch(mode) {
            case Qt::KeepAspectRatio: modeStr = "KeepAspectRatio"; break;
            case Qt::KeepAspectRatioByExpanding: modeStr = "KeepAspectRatioByExpanding"; break;
            case Qt::IgnoreAspectRatio: modeStr = "IgnoreAspectRatio"; break;
        }
        qDebug() << "LiveStreamPlayer: Aspect ratio mode set to:" << modeStr;
    }
}

Qt::AspectRatioMode LiveStreamPlayer::getAspectRatioMode() const
{
    return videoWidget ? videoWidget->aspectRatioMode() : Qt::KeepAspectRatio;
}

bool LiveStreamPlayer::isPlaying() const
{
    return mediaPlayer && mediaPlayer->state() == QMediaPlayer::PlayingState;
}

bool LiveStreamPlayer::isPaused() const
{
    return mediaPlayer && mediaPlayer->state() == QMediaPlayer::PausedState;
}

QString LiveStreamPlayer::getCurrentSource() const
{
    return currentSource;
}

QSize LiveStreamPlayer::getVideoSize() const
{
    if (mediaPlayer) {
        QStringList metaDataKeys = mediaPlayer->availableMetaData();
        QStringList resolutionKeys = {"Resolution", "VideoResolution", "Size", "VideoSize"};

        for (const QString &key : resolutionKeys) {
            if (metaDataKeys.contains(key)) {
                QVariant resolutionData = mediaPlayer->metaData(key);
                if (!resolutionData.isNull()) {
                    QSize size = resolutionData.toSize();
                    if (size.isValid()) {
                        return size;
                    }
                }
            }
        }
    }
    return QSize();
}
