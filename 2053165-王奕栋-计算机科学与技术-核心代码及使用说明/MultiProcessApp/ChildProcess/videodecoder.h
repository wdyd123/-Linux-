// videodecoder.h - 优化版本
#ifndef VIDEODECODER_H
#define VIDEODECODER_H

#include <QObject>
#include <QMutex>
#include <QImage>
#include <QTimer>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

class VideoDecoder : public QObject
{
    Q_OBJECT

public:
    explicit VideoDecoder(QObject *parent = nullptr);
    ~VideoDecoder();

    bool initialize();
    void cleanup();

    // 解码视频数据
    bool decodeFrame(const QByteArray &data);

    // 获取解码后的帧
    QImage getDecodedFrame();

    // 刷新解码器（处理流结束）
    void flushDecoder();

    // 重置解码器（清除缓冲区）
    void resetDecoder();

signals:
    void frameDecoded(const QImage &image);
    void error(const QString &message);

private:
    // FFmpeg相关
    AVCodec *codec;
    AVCodecContext *codecContext;
    AVFrame *frame;
    AVFrame *rgbFrame;
    AVPacket *packet;
    SwsContext *swsContext;

    // 状态管理
    bool isInitialized;
    QMutex decodeMutex;

    // 帧缓冲和尺寸跟踪
    QImage currentFrame;
    int frameWidth;
    int frameHeight;

    // 内部方法
    bool setupFFmpeg();
    bool receiveAndProcessFrames();
    QImage convertAVFrameToQImage(AVFrame *avFrame);
};

#endif // VIDEODECODER_H
