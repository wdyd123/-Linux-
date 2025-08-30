// videodecoder.cpp - 优化版本
#include "videodecoder.h"
#include <QDebug>

VideoDecoder::VideoDecoder(QObject *parent)
    : QObject(parent)
    , codec(nullptr)
    , codecContext(nullptr)
    , frame(nullptr)
    , rgbFrame(nullptr)
    , packet(nullptr)
    , swsContext(nullptr)
    , isInitialized(false)
    , frameWidth(0)
    , frameHeight(0)
{
}

VideoDecoder::~VideoDecoder()
{
    cleanup();
}

bool VideoDecoder::initialize()
{
    QMutexLocker locker(&decodeMutex);

    if (isInitialized) {
        cleanup();
    }

    if (!setupFFmpeg()) {
        emit error("Failed to setup FFmpeg decoder");
        return false;
    }

    isInitialized = true;
    return true;
}

bool VideoDecoder::setupFFmpeg()
{
    // 查找H.264解码器
    codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    if (!codec) {
        qDebug() << "H.264 decoder not found";
        return false;
    }

    // 创建解码器上下文
    codecContext = avcodec_alloc_context3(codec);
    if (!codecContext) {
        qDebug() << "Could not allocate video codec context";
        return false;
    }

    // 设置解码器参数（针对实时流优化）
    codecContext->thread_count = 1; // 单线程解码以减少延迟
    codecContext->thread_type = FF_THREAD_SLICE;

    // 打开解码器
    int ret = avcodec_open2(codecContext, codec, nullptr);
    if (ret < 0) {
        char errorStr[256];
        av_strerror(ret, errorStr, sizeof(errorStr));
        qDebug() << "Could not open codec:" << errorStr;
        return false;
    }

    // 分配帧
    frame = av_frame_alloc();
    if (!frame) {
        qDebug() << "Could not allocate video frame";
        return false;
    }

    rgbFrame = av_frame_alloc();
    if (!rgbFrame) {
        qDebug() << "Could not allocate RGB frame";
        return false;
    }

    // 分配包
    packet = av_packet_alloc();
    if (!packet) {
        qDebug() << "Could not allocate packet";
        return false;
    }

    return true;
}

bool VideoDecoder::decodeFrame(const QByteArray &data)
{
    QMutexLocker locker(&decodeMutex);

    if (!isInitialized || !codecContext) {
        return false;
    }

    if (data.isEmpty()) {
        return false;
    }

    // 设置包数据
    packet->data = (uint8_t*)data.data();
    packet->size = data.size();

    // 发送包到解码器
    int ret = avcodec_send_packet(codecContext, packet);
    if (ret < 0) {
        if (ret == AVERROR(EAGAIN)) {
            // 解码器缓冲区满，尝试接收帧
            return receiveAndProcessFrames();
        } else {
            char errorStr[256];
            av_strerror(ret, errorStr, sizeof(errorStr));
            qDebug() << "Error sending packet to decoder:" << errorStr;
            return false;
        }
    }

    // 接收解码后的帧
    return receiveAndProcessFrames();
}

bool VideoDecoder::receiveAndProcessFrames()
{
    bool decodedAnyFrame = false;

    while (true) {
        int ret = avcodec_receive_frame(codecContext, frame);
        if (ret == AVERROR(EAGAIN)) {
            // 需要更多输入数据
            break;
        } else if (ret == AVERROR_EOF) {
            // 解码结束
            break;
        } else if (ret < 0) {
            char errorStr[256];
            av_strerror(ret, errorStr, sizeof(errorStr));
            qDebug() << "Error during decoding:" << errorStr;
            break;
        }

        // 成功解码一帧
        QImage image = convertAVFrameToQImage(frame);
        if (!image.isNull()) {
            currentFrame = image;
            emit frameDecoded(image);
            decodedAnyFrame = true;
        }
    }

    return decodedAnyFrame;
}

QImage VideoDecoder::convertAVFrameToQImage(AVFrame *avFrame)
{
    if (!avFrame || avFrame->width <= 0 || avFrame->height <= 0) {
        qDebug() << "convertAVFrameToQImage: invalid AVFrame";
        return QImage();
    }

    int width = avFrame->width;
    int height = avFrame->height;

    qDebug() << "Converting AVFrame:" << width << "x" << height << "format:" << avFrame->format;

    // 检查是否需要重新创建转换上下文
    if (!swsContext || frameWidth != width || frameHeight != height) {
        if (swsContext) {
            sws_freeContext(swsContext);
            swsContext = nullptr;
        }

        swsContext = sws_getContext(width, height, (AVPixelFormat)avFrame->format,
                                   width, height, AV_PIX_FMT_RGB24,
                                   SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!swsContext) {
            qDebug() << "Could not initialize conversion context";
            return QImage();
        }

        // 重新分配RGB帧
        if (rgbFrame->data[0]) {
            av_freep(&rgbFrame->data[0]);
        }

        rgbFrame->format = AV_PIX_FMT_RGB24;
        rgbFrame->width = width;
        rgbFrame->height = height;

        int ret = av_frame_get_buffer(rgbFrame, 32);
        if (ret < 0) {
            qDebug() << "Could not allocate RGB frame buffer";
            return QImage();
        }

        frameWidth = width;
        frameHeight = height;
    }

    // *** 关键调试：检查输入YUV数据 ***
    qDebug() << "Input YUV frame - linesize:" << avFrame->linesize[0] << avFrame->linesize[1] << avFrame->linesize[2];

    // 检查Y分量是否全为0（黑色）
    bool isYBlack = true;
    for (int i = 0; i < qMin(100, avFrame->linesize[0]); ++i) {
        if (avFrame->data[0][i] > 16) {  // YUV中Y>16表示不是纯黑
            isYBlack = false;
            break;
        }
    }
    qDebug() << "Input YUV Y component is black:" << isYBlack;

    // 转换YUV到RGB
    int ret = sws_scale(swsContext, avFrame->data, avFrame->linesize, 0, height,
                       rgbFrame->data, rgbFrame->linesize);
    if (ret < 0) {
        qDebug() << "Error in sws_scale";
        return QImage();
    }

    // *** 关键调试：检查转换后的RGB数据 ***
    bool isRGBBlack = true;
    for (int i = 0; i < qMin(300, rgbFrame->linesize[0]); i += 3) {  // RGB每像素3字节
        if (rgbFrame->data[0][i] > 10 || rgbFrame->data[0][i+1] > 10 || rgbFrame->data[0][i+2] > 10) {
            isRGBBlack = false;
            break;
        }
    }
    qDebug() << "Converted RGB data is black:" << isRGBBlack;

    // 创建QImage
    QImage image(rgbFrame->data[0], width, height, rgbFrame->linesize[0], QImage::Format_RGB888);

    // *** 调试：保存解码后的图像 ***
    static int decodeFrameCount = 0;
    if (decodeFrameCount < 5) {
        QString decodePath = QString("/tmp/debug_decoded_%1.png").arg(decodeFrameCount);
        if (image.save(decodePath)) {
            qDebug() << "Saved decoded frame to:" << decodePath;
        }
        decodeFrameCount++;
    }

    // 返回图像的深拷贝
    QImage result = image.copy();
    qDebug() << "Converted image size:" << result.size() << "format:" << result.format();

    return result;
}

QImage VideoDecoder::getDecodedFrame()
{
    QMutexLocker locker(&decodeMutex);
    return currentFrame;
}

void VideoDecoder::flushDecoder()
{
    QMutexLocker locker(&decodeMutex);

    if (!codecContext) {
        return;
    }

    // 发送空包来刷新解码器
    int ret = avcodec_send_packet(codecContext, nullptr);
    if (ret < 0) {
        return;
    }

    // 接收剩余的帧
    receiveAndProcessFrames();
}

void VideoDecoder::resetDecoder()
{
    QMutexLocker locker(&decodeMutex);

    if (codecContext) {
        avcodec_flush_buffers(codecContext);
    }
}

void VideoDecoder::cleanup()
{
    QMutexLocker locker(&decodeMutex);

    if (swsContext) {
        sws_freeContext(swsContext);
        swsContext = nullptr;
    }

    if (packet) {
        av_packet_free(&packet);
    }

    if (rgbFrame) {
        if (rgbFrame->data[0]) {
            av_freep(&rgbFrame->data[0]);
        }
        av_frame_free(&rgbFrame);
    }

    if (frame) {
        av_frame_free(&frame);
    }

    if (codecContext) {
        avcodec_free_context(&codecContext);
    }

    frameWidth = 0;
    frameHeight = 0;
    isInitialized = false;
}
