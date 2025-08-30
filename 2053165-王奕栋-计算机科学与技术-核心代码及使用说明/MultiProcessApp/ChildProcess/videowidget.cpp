#include "videowidget.h"
#include <QDateTime>
#include <QDebug>

VideoWidget::VideoWidget(QWidget *parent)
    : QWidget(parent)
    , videoLabel(nullptr)
    , titleLabel(nullptr)
    , statsLabel(nullptr)
    , playButton(nullptr)
    , pauseButton(nullptr)
    , stopButton(nullptr)
    , fullscreenButton(nullptr)
    , mainLayout(nullptr)
    , controlLayout(nullptr)
    , statsTimer(new QTimer(this))
    , frameCount(0)
    , lastStatsUpdate(0)
    , currentFPS(0.0)
    , showStats(true)
    , controlsVisible(true)
{
    setupUI();

    // 设置统计定时器
    connect(statsTimer, &QTimer::timeout, this, &VideoWidget::updateStats);
    statsTimer->start(1000); // 每秒更新一次统计信息

    lastStatsUpdate = QDateTime::currentMSecsSinceEpoch();
}

VideoWidget::~VideoWidget()
{
}

void VideoWidget::setupUI()
{
    setMinimumSize(320, 240);
    setStyleSheet("background-color: black;");

    mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(5, 5, 5, 5);

    // 标题标签
    titleLabel = new QLabel("视频流", this);
    titleLabel->setStyleSheet("color: white; font-weight: bold; padding: 5px;");
    titleLabel->setAlignment(Qt::AlignCenter);
    mainLayout->addWidget(titleLabel);

    // 视频显示区域
    videoLabel = new QLabel(this);
    videoLabel->setStyleSheet("border: 1px solid gray; background-color: #2a2a2a;");
    videoLabel->setAlignment(Qt::AlignCenter);
    videoLabel->setMinimumSize(300, 200);
    videoLabel->setText("等待视频流...");
    videoLabel->setStyleSheet("color: #888888; font-size: 14px;");
    mainLayout->addWidget(videoLabel, 1);

    // 统计信息标签
    statsLabel = new QLabel(this);
    statsLabel->setStyleSheet("color: #00ff00; font-family: monospace; font-size: 10px; padding: 2px;");
    statsLabel->setText("FPS: 0.0 | 帧数: 0");
    mainLayout->addWidget(statsLabel);

    // 控制按钮布局
    controlLayout = new QHBoxLayout();

    playButton = new QPushButton("播放", this);
    pauseButton = new QPushButton("暂停", this);
    stopButton = new QPushButton("停止", this);
    fullscreenButton = new QPushButton("全屏", this);

    // 设置按钮样式
    QString buttonStyle =
        "QPushButton {"
        "    background-color: #4a4a4a;"
        "    color: white;"
        "    border: 1px solid #666666;"
        "    padding: 5px 10px;"
        "    border-radius: 3px;"
        "}"
        "QPushButton:hover {"
        "    background-color: #5a5a5a;"
        "}"
        "QPushButton:pressed {"
        "    background-color: #3a3a3a;"
        "}";

    playButton->setStyleSheet(buttonStyle);
    pauseButton->setStyleSheet(buttonStyle);
    stopButton->setStyleSheet(buttonStyle);
    fullscreenButton->setStyleSheet(buttonStyle);

    controlLayout->addWidget(playButton);
    controlLayout->addWidget(pauseButton);
    controlLayout->addWidget(stopButton);
    controlLayout->addStretch();
    controlLayout->addWidget(fullscreenButton);

    mainLayout->addLayout(controlLayout);

    // 连接信号
    connect(playButton, &QPushButton::clicked, this, &VideoWidget::playClicked);
    connect(pauseButton, &QPushButton::clicked, this, &VideoWidget::pauseClicked);
    connect(stopButton, &QPushButton::clicked, this, &VideoWidget::stopClicked);
    connect(fullscreenButton, &QPushButton::clicked, this, &VideoWidget::fullscreenClicked);
}

void VideoWidget::displayFrame(const QImage &frame)
{
    if (frame.isNull()) {
        return;
    }

    currentFrame = frame;
    frameCount++;

    updateVideoDisplay();
}

void VideoWidget::updateVideoDisplay()
{
    if (currentFrame.isNull()) {
        return;
    }

    // 转换为Pixmap并缩放
    QPixmap pixmap = QPixmap::fromImage(currentFrame);
    scaledPixmap = scalePixmapToFit(pixmap, videoLabel->size());

    videoLabel->setPixmap(scaledPixmap);
}

QPixmap VideoWidget::scalePixmapToFit(const QPixmap &pixmap, const QSize &targetSize)
{
    if (pixmap.isNull() || targetSize.isEmpty()) {
        return pixmap;
    }

    return pixmap.scaled(targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

void VideoWidget::setControlsVisible(bool visible)
{
    controlsVisible = visible;

    playButton->setVisible(visible);
    pauseButton->setVisible(visible);
    stopButton->setVisible(visible);
    fullscreenButton->setVisible(visible);
}

void VideoWidget::setVideoTitle(const QString &title)
{
    titleLabel->setText(title);
}

QImage VideoWidget::getCurrentFrame() const
{
    return currentFrame;
}

void VideoWidget::setShowStats(bool show)
{
    showStats = show;
    statsLabel->setVisible(show);
}

void VideoWidget::updateStats()
{
    if (!showStats) {
        return;
    }

    qint64 currentTime = QDateTime::currentMSecsSinceEpoch();
    qint64 timeDiff = currentTime - lastStatsUpdate;

    if (timeDiff > 0) {
        // 计算每秒帧数（基于最近1秒的帧数）
        static int lastFrameCount = 0;
        int frameDiff = frameCount - lastFrameCount;
        currentFPS = (frameDiff * 1000.0) / timeDiff;
        lastFrameCount = frameCount;
    }

    lastStatsUpdate = currentTime;

    QString statsText = QString("FPS: %1 | 帧数: %2 | 分辨率: %3x%4")
                       .arg(currentFPS, 0, 'f', 1)
                       .arg(frameCount)
                       .arg(currentFrame.width())
                       .arg(currentFrame.height());

    statsLabel->setText(statsText);
}

void VideoWidget::paintEvent(QPaintEvent *event)
{
    QWidget::paintEvent(event);

    // 如果没有视频帧，绘制默认背景
    if (currentFrame.isNull()) {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(42, 42, 42));

        painter.setPen(QColor(136, 136, 136));
        painter.setFont(QFont("Arial", 12));
        painter.drawText(rect(), Qt::AlignCenter, "等待视频流...");
    }
}

void VideoWidget::mousePressEvent(QMouseEvent *event)
{
    Q_UNUSED(event);
    // 鼠标点击时切换控制按钮的可见性
    setControlsVisible(!controlsVisible);
}

void VideoWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    Q_UNUSED(event);
    // 双击全屏
    emit fullscreenClicked();
}

void VideoWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);

    // 重新缩放视频显示
    if (!currentFrame.isNull()) {
        updateVideoDisplay();
    }
}
