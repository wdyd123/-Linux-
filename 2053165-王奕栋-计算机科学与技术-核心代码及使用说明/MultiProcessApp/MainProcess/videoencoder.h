// videoencoder.h
#ifndef VIDEOENCODER_H
#define VIDEOENCODER_H

#include <QObject>
#include <QMutex>
#include <QTimer>
#include <QThread>
#include <QUrl>
#include <QElapsedTimer>
#include <QQueue>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
#include <libavutil/opt.h>
}

enum class VideoSourceType {
    None,
    VideoFile,      // 本地视频文件
    StreamUrl       // 网络直播流
};

class VideoEncoder : public QObject {
    Q_OBJECT

public:
    explicit VideoEncoder(QObject *parent = nullptr);
    ~VideoEncoder();

    bool initialize(int width = 640, int height = 480, int fps = 30, int bitrate = 400000);
    void cleanup();

    bool setVideoFile(const QString &filePath);
    bool setStreamUrl(const QString &streamUrl);
    void clearVideoSource();

    void startEncoding();
    void stopEncoding();
    void pauseEncoding();
    void resumeEncoding();

    void seekTo(qint64 positionMs);
    qint64 getDuration() const;
    qint64 getCurrentPosition() const;
    void cleanupFramePool();

    void setBitrate(int bitrate);
    void setFPS(int fps);
    void setResolution(int width, int height);

    // 新增方法：获取已编码的帧数
    int getFrameCount() const { return frameCounter; }

    bool isEncodingActive() const { return isEncoding; }
    VideoSourceType getSourceType() const { return sourceType; }
    QString getCurrentSource() const { return currentSource; }

signals:
    void frameEncoded(const QByteArray &data);
    void rawFrameReady(const QImage &frame);
    void error(const QString &message);
    void positionChanged(qint64 position);
    void durationChanged(qint64 duration);
    void sourceLoaded();
    void sourceFinished();

private slots:
    void processNextFrame();

private:
    AVFormatContext *inputFormatContext;
    AVCodecContext *inputCodecContext;
    AVCodec *inputCodec;
    AVFrame *inputFrame;
    AVPacket *inputPacket;
    int videoStreamIndex;

    AVCodec *outputCodec;
    AVCodecContext *outputCodecContext;
    AVFrame *outputFrame;
    AVFrame *tempFrame;
    AVPacket *outputPacket;
    SwsContext *swsContext;

    int frameWidth;
    int frameHeight;
    int frameRate;
    int bitRate;

    bool isInitialized;
    bool isEncoding;
    bool isPaused;
    QMutex encodeMutex;

    VideoSourceType sourceType;
    QString currentSource;
    qint64 videoDuration;
    qint64 currentPosition;

    QTimer *frameTimer;
    double inputFPS;         // 输入源的帧率
    qint64 frameCounter;     // 已编码的帧数
    qint64 startTime;        // 编码开始时间

    QElapsedTimer *EframeTimer;
    qint64 lastFrameTime;
    qint64 targetFrameInterval;
    int droppedFrames;
    bool enableFrameDropping;
    QQueue<qint64> processingTimes;

    // 内存池相关
    QQueue<AVFrame*> framePool;
    QMutex poolMutex;

    // 性能监控
    void recordProcessingTime(qint64 time);
    bool shouldDropFrame();
    AVFrame* getPooledFrame();
    void returnPooledFrame(AVFrame* frame);

    bool setupInputSource(const QString &source);
    bool setupOutputEncoder();
    bool openInputStream(const QString &source);
    bool findVideoStream();
    bool setupInputDecoder();
    void cleanupInput();
    void cleanupOutput();

    bool decodeAndEncodeFrame();
    QImage convertAVFrameToQImage(AVFrame *frame);
    bool convertAndEncodeFrame(AVFrame *inputFrame);
    void initializeFramePool();

    void updatePosition();
    double getInputFrameRate();
};

#endif // VIDEOENCODER_H
