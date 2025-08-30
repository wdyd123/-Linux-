// videofilestreamer.h - 视频文件流媒体传输器
#ifndef VIDEOFILESTREAMER_H
#define VIDEOFILESTREAMER_H

#include <QObject>
#include <QTimer>
#include <QMutex>
#include <QString>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

class VideoFileStreamer : public QObject
{
    Q_OBJECT

public:
    explicit VideoFileStreamer(QObject *parent = nullptr);
    ~VideoFileStreamer();

    // 设置视频文件路径
    bool setVideoFile(const QString &filePath);

    // 播放控制
    void play();
    void pause();
    void stop();
    void seek(double position); // 0.0-1.0

    // 获取视频信息
    QString getVideoInfo() const;
    double getDuration() const;
    double getCurrentPosition() const;

    // 状态查询
    bool isPlaying() const { return playing; }
    bool isLoaded() const { return formatContext != nullptr; }

signals:
    void frameReady(const QByteArray &encodedFrame);
    void positionChanged(double position);
    void durationChanged(double duration);
    void error(const QString &message);

private slots:
    void readNextFrame();

private:
    // FFmpeg组件
    AVFormatContext *formatContext;
    AVCodecContext *videoCodecContext;
    AVCodec *videoCodec;
    AVFrame *frame;
    AVFrame *rgbFrame;
    AVPacket *packet;
    SwsContext *swsContext;

    // 编码器组件（重新编码为H.264）
    AVCodecContext *encoderContext;
    AVCodec *encoder;
    AVFrame *encoderFrame;
    AVPacket *encoderPacket;
    SwsContext *encoderSwsContext;

    // 视频信息
    int videoStreamIndex;
    double timeBase;
    double duration;
    int64_t totalFrames;
    int64_t currentFrameIndex;

    // 播放控制
    QTimer *playTimer;
    bool playing;
    bool seeking;
    QMutex streamMutex;

    // 视频参数
    int outputWidth;
    int outputHeight;
    int outputFps;
    int outputBitrate;

    // 内部方法
    bool initializeDecoder(const QString &filePath);
    bool initializeEncoder();
    void cleanup();
    QByteArray encodeFrame(AVFrame *frame);
    bool convertFrame(AVFrame *src, AVFrame *dst, SwsContext *sws);
};

#endif // VIDEOFILESTREAMER_H
