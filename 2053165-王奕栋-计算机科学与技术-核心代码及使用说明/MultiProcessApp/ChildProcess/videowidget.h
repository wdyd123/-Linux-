#ifndef VIDEOWIDGET_H
#define VIDEOWIDGET_H

#include <QWidget>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTimer>
#include <QPixmap>
#include <QPainter>
#include <QMouseEvent>

class VideoWidget : public QWidget
{
    Q_OBJECT

public:
    explicit VideoWidget(QWidget *parent = nullptr);
    ~VideoWidget();

    // 显示视频帧
    void displayFrame(const QImage &frame);

    // 控制按钮
    void setControlsVisible(bool visible);

    // 设置视频标题
    void setVideoTitle(const QString &title);

    // 获取当前帧
    QImage getCurrentFrame() const;

    // 设置是否显示统计信息
    void setShowStats(bool show);

signals:
    void playClicked();
    void pauseClicked();
    void stopClicked();
    void fullscreenClicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void updateStats();

private:
    // UI组件
    QLabel *videoLabel;
    QLabel *titleLabel;
    QLabel *statsLabel;
    QPushButton *playButton;
    QPushButton *pauseButton;
    QPushButton *stopButton;
    QPushButton *fullscreenButton;

    QVBoxLayout *mainLayout;
    QHBoxLayout *controlLayout;

    // 视频数据
    QImage currentFrame;
    QPixmap scaledPixmap;

    // 统计信息
    QTimer *statsTimer;
    int frameCount;
    qint64 lastStatsUpdate;
    double currentFPS;
    bool showStats;

    // 状态
    bool controlsVisible;

    // 内部方法
    void setupUI();
    void updateVideoDisplay();
    QPixmap scalePixmapToFit(const QPixmap &pixmap, const QSize &targetSize);
};

#endif // VIDEOWIDGET_H
