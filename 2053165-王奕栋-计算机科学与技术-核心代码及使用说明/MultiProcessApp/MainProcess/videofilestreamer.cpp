// videofilestreamer.cpp - 视频文件流媒体传输器实现
#include "videofilestreamer.h"
#include <QDebug>
#include <QFileInfo>
#include <libavutil/opt.h>

VideoFileStreamer::VideoFileStreamer(QObject *parent)
    : QObject(parent)
    , formatContext(nullptr)
    , videoCodecContext(nullptr)
    , videoCodec(nullptr)
    , frame(nullptr)
    , rgbFrame(nullptr)
    , packet(nullptr)
    , swsContext(nullptr)
    , encoderContext(nullptr)
    , encoder(nullptr)
    , encoderFrame(nullptr)
    , encoderPacket(nullptr)
    , encoderSwsContext(nullptr)
    , videoStreamIndex(-1)
    , timeBase(0.0)
    , duration(0.0)
    , totalFrames(0)
    , currentFrameIndex(0)
    , playTimer(new QTimer(this))
    , playing(false)
    , seeking(false)
    , outputWidth(640)
    , outputHeight(480)
    , outputFps(30)
    , outputBitrate(1000000)
{
    connect(playTimer, &QTimer::timeout, this, &VideoFileStreamer::readNextFrame);
}

VideoFileStreamer::~VideoFileStreamer()
{
    cleanup();
}

bool VideoFileStreamer::setVideoFile(const QString &filePath)
{
    QMutexLocker locker(&streamMutex);

    // 清理之前的资源
    cleanup();

    qDebug() << "Loading video file:" << filePath;

    if (!QFileInfo::exists(filePath)) {
        emit error("Video file does not exist: " + filePath);
        return false;
    }

    if (!initializeDecoder(filePath)) {
        emit error("Failed to initialize video decoder");
        return false;
    }

    if (!initializeEncoder()) {
        emit error("Failed to initialize video encoder");
        cleanup();
        return false;
    }

    qDebug() << "Video file loaded successfully";
    qDebug() << "Duration:" << duration << "seconds";
    qDebug() << "Total frames:" << totalFrames;

    emit durationChanged(duration);
    return true;
}

bool VideoFileStreamer::initializeDecoder(const QString &filePath)
{
    // 打开输入文件
    int ret = avformat_open_input(&formatContext, filePath.toUtf8().data(), nullptr, nullptr);
    if (ret < 0) {
        qDebug() << "Could not open input file:" << filePath;
        return false;
    }

    // 查找流信息
    ret = avformat_find_stream_info(formatContext, nullptr);
    if (ret < 0) {
        qDebug() << "Could not find stream information";
        return false;
    }

    // 查找视频流
    videoStreamIndex = av_find_best_stream(formatContext, AVMEDIA_TYPE_VIDEO, -1, -1, &videoCodec, 0);
    if (videoStreamIndex < 0) {
        qDebug() << "Could not find video stream";
        return false;
    }

    // 创建解码器上下文
    videoCodecContext = avcodec_alloc_context3(videoCodec);
    if (!videoCodecContext) {
        qDebug() << "Could not allocate video codec context";
        return false;
    }

    // 复制流参数到解码器上下文
    ret = avcodec_parameters_to_context(videoCodecContext, formatContext->streams[videoStreamIndex]->codecpar);
    if (ret < 0) {
        qDebug() << "Could not copy codec parameters";
        return false;
    }

    // 打开解码器
    ret = avcodec_open2(videoCodecContext, videoCodec, nullptr);
    if (ret < 0) {
        qDebug() << "Could not open video codec";
        return false;
    }

    // 分配帧
    frame = av_frame_alloc();
    rgbFrame = av_frame_alloc();
    packet = av_packet_alloc();

    if (!frame || !rgbFrame || !packet) {
        qDebug() << "Could not allocate frames or packet";
        return false;
    }

    // 计算视频信息
    AVStream *videoStream = formatContext->streams[videoStreamIndex];
    timeBase = av_q2d(videoStream->time_base);
    duration = formatContext->duration / (double)AV_TIME_BASE;

    if (videoStream->nb_frames > 0) {
        totalFrames = videoStream->nb_frames;
    } else {
        // 估算帧数
        AVRational frameRate = videoStream->r_frame_rate;
        if (frameRate.num > 0 && frameRate.den > 0) {
            double fps = av_q2d(frameRate);
            totalFrames = (int64_t)(duration * fps);
        }
    }

    qDebug() << "Video stream info:";
    qDebug() << "Resolution:" << videoCodecContext->width << "x" << videoCodecContext->height;
    qDebug() << "Pixel format:" << videoCodecContext->pix_fmt;
    qDebug() << "Frame rate:" << av_q2d(videoStream->r_frame_rate);

    return true;
}

bool VideoFileStreamer::initializeEncoder()
{
    // 查找H.264编码器
    encoder = avcodec_find_encoder(AV_CODEC_ID_H264);
    if (!encoder) {
        qDebug() << "H.264 encoder not found";
        return false;
    }

    // 创建编码器上下文
    encoderContext = avcodec_alloc_context3(encoder);
    if (!encoderContext) {
        qDebug() << "Could not allocate encoder context";
        return false;
    }

    // 设置编码参数
    encoderContext->bit_rate = outputBitrate;
    encoderContext->width = outputWidth;
    encoderContext->height = outputHeight;
    encoderContext->time_base = {1, outputFps};
    encoderContext->framerate = {outputFps, 1};
    encoderContext->gop_size = outputFps;  // 1秒一个I帧
    encoderContext->max_b_frames = 1;
    encoderContext->pix_fmt = AV_PIX_FMT_YUV420P;

    // 优化设置
    if (encoder->id == AV_CODEC_ID_H264) {
        av_opt_set(encoderContext->priv_data, "preset", "faster", 0);
        av_opt_set(encoderContext->priv_data, "tune", "zerolatency", 0);
    }

    // 打开编码器
    int ret = avcodec_open2(encoderContext, encoder, nullptr);
    if (ret < 0) {
        qDebug() << "Could not open encoder";
        return false;
    }

    // 分配编码帧
    encoderFrame = av_frame_alloc();
    encoderPacket = av_packet_alloc();

    if (!encoderFrame || !encoderPacket) {
        qDebug() << "Could not allocate encoder frame or packet";
        return false;
    }

    encoderFrame->format = encoderContext->pix_fmt;
    encoderFrame->width = encoderContext->width;
    encoderFrame->height = encoderContext->height;

    ret = av_frame_get_buffer(encoderFrame, 32);
    if (ret < 0) {
        qDebug() << "Could not allocate encoder frame data";
        return false;
    }

    // 初始化图像转换上下文
    encoderSwsContext = sws_getContext(
        videoCodecContext->width, videoCodecContext->height, videoCodecContext->pix_fmt,
        outputWidth, outputHeight, AV_PIX_FMT_YUV420P,
        SWS_BILINEAR, nullptr, nullptr, nullptr);

    if (!encoderSwsContext) {
        qDebug() << "Could not initialize encoder sws context";
        return false;
    }

    qDebug() << "Encoder initialized successfully";
    qDebug() << "Output format:" << outputWidth << "x" << outputHeight << "@" << outputFps << "fps";
    qDebug() << "Bitrate:" << outputBitrate / 1000 << "kbps";

    return true;
}

void VideoFileStreamer::play()
{
    if (!formatContext) {
        emit error("No video file loaded");
        return;
    }

    if (playing) {
        return;
    }

    playing = true;
    seeking = false;

    // 计算播放间隔
    int interval = 1000 / outputFps;  // 毫秒
    playTimer->start(interval);

    qDebug() << "Started playing, interval:" << interval << "ms";
}

void VideoFileStreamer::pause()
{
    playing = false;
    playTimer->stop();
    qDebug() << "Paused";
}

void VideoFileStreamer::stop()
{
    playing = false;
    playTimer->stop();

    // 重置到开头
    if (formatContext) {
        av_seek_frame(formatContext, videoStreamIndex, 0, AVSEEK_FLAG_FRAME);
        avcodec_flush_buffers(videoCodecContext);
        currentFrameIndex = 0;
        emit positionChanged(0.0);
    }

    qDebug() << "Stopped";
}

void VideoFileStreamer::seek(double position)
{
    if (!formatContext || position < 0.0 || position > 1.0) {
        return;
    }

    QMutexLocker locker(&streamMutex);

    seeking = true;

    // 计算目标时间戳
    int64_t timestamp = (int64_t)(position * duration / timeBase);

    // 执行seek
    int ret = av_seek_frame(formatContext, videoStreamIndex, timestamp, AVSEEK_FLAG_BACKWARD);
    if (ret < 0) {
        qDebug() << "Seek failed";
        seeking = false;
        return;
    }

    // 刷新解码器缓冲区
    avcodec_flush_buffers(videoCodecContext);

    // 更新当前位置
    currentFrameIndex = (int64_t)(position * totalFrames);

    seeking = false;

    emit positionChanged(position);
    qDebug() << "Seeked to position:" << position;
}

void VideoFileStreamer::readNextFrame()
{
    if (!playing || seeking) {
        return;
    }

    QMutexLocker locker(&streamMutex);

    int ret = av_read_frame(formatContext, packet);
    if (ret < 0) {
        if (ret == AVERROR_EOF) {
            // 到达文件末尾，循环播放
            stop();
            play();
            return;
        } else {
            emit error("Error reading frame");
            return;
        }
    }

    // 只处理视频帧
    if (packet->stream_index != videoStreamIndex) {
        av_packet_unref(packet);
        return;
    }

    // 解码帧
    ret = avcodec_send_packet(videoCodecContext, packet);
    av_packet_unref(packet);

    if (ret < 0) {
        qDebug() << "Error sending packet to decoder";
        return;
    }

    while (ret >= 0) {
        ret = avcodec_receive_frame(videoCodecContext, frame);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            break;
        } else if (ret < 0) {
            qDebug() << "Error during decoding";
            break;
        }

        // 重新编码帧
        QByteArray encodedData = encodeFrame(frame);
        if (!encodedData.isEmpty()) {
            emit frameReady(encodedData);
        }

        // 更新位置
        currentFrameIndex++;
        if (totalFrames > 0) {
            double position = (double)currentFrameIndex / totalFrames;
            emit positionChanged(position);
        }
    }
}

QByteArray VideoFileStreamer::encodeFrame(AVFrame *inputFrame)
{
    // 转换帧格式和尺寸
    int ret = sws_scale(encoderSwsContext,
                       inputFrame->data, inputFrame->linesize, 0, videoCodecContext->height,
                       encoderFrame->data, encoderFrame->linesize);

    if (ret < 0) {
        qDebug() << "Error scaling frame";
        return QByteArray();
    }

    // 设置帧时间戳
    encoderFrame->pts = currentFrameIndex;

    // 发送帧到编码器
    ret = avcodec_send_frame(encoderContext, encoderFrame);
    if (ret < 0) {
        qDebug() << "Error sending frame to encoder";
        return QByteArray();
    }

    QByteArray result;

    // 接收编码后的包
    while (ret >= 0) {
        ret = avcodec_receive_packet(encoderContext, encoderPacket);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            break;
        } else if (ret < 0) {
            qDebug() << "Error during encoding";
            break;
        }

        // 复制编码数据
        result.append(reinterpret_cast<const char*>(encoderPacket->data), encoderPacket->size);
        av_packet_unref(encoderPacket);
    }

    return result;
}

QString VideoFileStreamer::getVideoInfo() const
{
    if (!formatContext || !videoCodecContext) {
        return "No video loaded";
    }

    QString info;
    info += QString("File: %1\n").arg(formatContext->url);
    info += QString("Duration: %1 seconds\n").arg(duration, 0, 'f', 2);
    info += QString("Resolution: %1x%2\n").arg(videoCodecContext->width).arg(videoCodecContext->height);
    info += QString("Codec: %1\n").arg(videoCodec->name);
    info += QString("Bitrate: %1 kbps\n").arg(formatContext->bit_rate / 1000);

    return info;
}

double VideoFileStreamer::getDuration() const
{
    return duration;
}

double VideoFileStreamer::getCurrentPosition() const
{
    if (totalFrames <= 0) {
        return 0.0;
    }
    return (double)currentFrameIndex / totalFrames;
}

void VideoFileStreamer::cleanup()
{
    // 停止播放
    playing = false;
    playTimer->stop();

    // 清理编码器
    if (encoderSwsContext) {
        sws_freeContext(encoderSwsContext);
        encoderSwsContext = nullptr;
    }

    if (encoderPacket) {
        av_packet_free(&encoderPacket);
    }

    if (encoderFrame) {
        av_frame_free(&encoderFrame);
    }

    if (encoderContext) {
        avcodec_free_context(&encoderContext);
    }

    // 清理解码器
    if (swsContext) {
        sws_freeContext(swsContext);
        swsContext = nullptr;
    }

    if (packet) {
        av_packet_free(&packet);
    }

    if (rgbFrame) {
        av_frame_free(&rgbFrame);
    }

    if (frame) {
        av_frame_free(&frame);
    }

    if (videoCodecContext) {
        avcodec_free_context(&videoCodecContext);
    }

    if (formatContext) {
        avformat_close_input(&formatContext);
    }

    // 重置变量
    videoStreamIndex = -1;
    timeBase = 0.0;
    duration = 0.0;
    totalFrames = 0;
    currentFrameIndex = 0;
    seeking = false;

    qDebug() << "VideoFileStreamer cleaned up";
}
