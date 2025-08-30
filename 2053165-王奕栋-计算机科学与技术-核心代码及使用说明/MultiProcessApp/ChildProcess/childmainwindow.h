#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QFile>
#include <QDebug>

#include "livestreamplayer.h"
#include "topbar.h"
#include "traininfo.h"
#include "noticeinfo.h"
#include "stationinfo.h"

class MainWindow : public QWidget {
    Q_OBJECT
public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

    // 视频控制接口
    void setCurrentVideoFile(const QString &filePath);
    void playVideo();
    void pauseVideo();
    void stopVideo();
    void resumeVideo();
    void nextVideo();
    void previousVideo();

    // 直播播放控制接口
    void startLiveStreamPlayback(const QString &streamUrl);
    void stopLiveStreamPlayback();

    // 新增：视频比例控制接口
    void setVideoAspectRatioMode(Qt::AspectRatioMode mode);
    Qt::AspectRatioMode getVideoAspectRatioMode() const;

    // 状态查询接口
    bool isPlayingLiveStream() const;
    QString getCurrentPlayingSource() const;

private:
    void parseLayout(const QJsonObject &layoutConfig, QBoxLayout *parentLayout);
    QFrame* createFrame(const QJsonObject &frameConfig);

    // 视频管理相关
    QString currentVideoFile;           // 当前播放的视频文件
    QList<QString> videoPlaylist;       // 视频播放列表
    int currentVideoIndex;              // 当前播放索引
    LiveStreamPlayer *currentPlayer;    // 当前的播放器实例
    QBoxLayout *playerContainer;        // 播放器容器布局

    void updateVideoPlayer();           // 更新视频播放器
    void loadVideoPlaylist();           // 加载视频播放列表
};

#endif // MAINWINDOW_H
