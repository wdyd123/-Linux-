// livestreamplayer.h - 支持保持原始比例的版本

#ifndef LIVESTREAMPLAYER_H
#define LIVESTREAMPLAYER_H

#include <QWidget>
#include <QString>
#include <QMediaPlayer>
#include <QVideoWidget>
#include <QVBoxLayout>
#include <QFileDialog>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QSize>
#include <QResizeEvent>

class LiveStreamPlayer : public QWidget {
    Q_OBJECT

public:
    explicit LiveStreamPlayer(const QString &streamUrl = QString(), QWidget *parent = nullptr);
    LiveStreamPlayer(const QString &filePath, bool isLocalFile, QWidget *parent = nullptr);

    // 播放控制接口
    void play();
    void pause();
    void stop();
    void resume();
    void setSource(const QString &source, bool isLocalFile = true);

    // 状态查询
    bool isPlaying() const;
    bool isPaused() const;
    QString getCurrentSource() const;

    // 新增：比例控制
    void setAspectRatioMode(Qt::AspectRatioMode mode);
    Qt::AspectRatioMode getAspectRatioMode() const;
    QSize getVideoSize() const;

signals:
    // 新增信号
    void videoResolutionChanged(const QSize &size);
    void playbackError(const QString &error);

protected:
    void resizeEvent(QResizeEvent *event) override;

private slots:
    // 媒体事件处理槽

private:
    QMediaPlayer *mediaPlayer;
    QVideoWidget *videoWidget;
    QString currentSource;
    bool isLocalSource;
    QLabel *errorLabel;

    void setupPlayer(const QString &source, bool isLocal);
    void updateVideoLayout(const QSize &videoSize);
    void checkVideoResolution();  // 新增方法声明
};

#endif // LIVESTREAMPLAYER_H
