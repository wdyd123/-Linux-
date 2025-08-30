// videoencoder.cpp - 支持文件和流URL的实现
#include "videoencoder.h"
#include <QDebug>
#include <QFileInfo>
#include <QDateTime>
#include <QImage>

VideoEncoder::VideoEncoder(QObject *parent)
    : QObject(parent)
    , inputFormatContext(nullptr)
    , inputCodecContext(nullptr)
    , inputCodec(nullptr)
    , inputFrame(nullptr)
    , inputPacket(nullptr)
    , videoStreamIndex(-1)
    , outputCodec(nullptr)
    , outputCodecContext(nullptr)
    , outputFrame(nullptr)
    , tempFrame(nullptr)
    , outputPacket(nullptr)
    , swsContext(nullptr)
    , frameWidth(640)
    , frameHeight(480)
    , frameRate(30)
    , bitRate(400000)
    , isInitialized(false)
    , isEncoding(false)
    , isPaused(false)
    , sourceType(VideoSourceType::None)
    , videoDuration(0)
    , currentPosition(0)
    , frameTimer(new QTimer(this))
    , inputFPS(30.0)
    , frameCounter(0)
    , startTime(0)
    // 关键修复：正确初始化所有新添加的成员变量
    , EframeTimer(new QElapsedTimer())      // 分配内存
    , lastFrameTime(0)                      // 初始化为0
    , targetFrameInterval(33)               // 默认30fps，约33ms间隔
    , droppedFrames(0)                      // 初始化丢帧计数
    , enableFrameDropping(true)             // 启用丢帧优化
{
    connect(frameTimer, &QTimer::timeout, this, &VideoEncoder::processNextFrame);

    // 初始化FFmpeg（只需要调用一次）
    av_log_set_level(AV_LOG_WARNING);

    qDebug() << "VideoEncoder constructor completed - all members initialized";
}

VideoEncoder::~VideoEncoder()
{
    qDebug() << "VideoEncoder destructor called";

    // 确保停止所有活动
    if (isEncoding) {
        stopEncoding();
    }

    // 清理FFmpeg资源
    cleanup();

    // 清理内存池
    cleanupFramePool();

    // 清理精确定时器
    if (EframeTimer) {
        delete EframeTimer;
        EframeTimer = nullptr;
    }

    qDebug() << "VideoEncoder destructor completed";
}

void VideoEncoder::cleanupFramePool()
{
    QMutexLocker locker(&poolMutex);

    qDebug() << "Cleaning up frame pool, current size:" << framePool.size();

    while (!framePool.isEmpty()) {
        AVFrame* frame = framePool.dequeue();
        if (frame) {
            av_frame_free(&frame);
        }
    }

    qDebug() << "Frame pool cleanup completed";
}
bool VideoEncoder::initialize(int width, int height, int fps, int bitrate)
{
    QMutexLocker locker(&encodeMutex);

    if (isInitialized) {
        cleanup();
    }

    frameWidth = width;
    frameHeight = height;
    frameRate = fps;
    bitRate = bitrate;

    //  性能优化设置
    targetFrameInterval = 1000 / fps;
    enableFrameDropping = true;
    droppedFrames = 0;
    lastFrameTime = 0;

    // 初始化内存池
    initializeFramePool();

    if (!setupOutputEncoder()) {
        emit error("Failed to setup output encoder");
        return false;
    }

    isInitialized = true;
    return true;
}


bool VideoEncoder::setupOutputEncoder()
{
    qDebug() << "Setting up output encoder...";

    // 查找H.264编码器
    outputCodec = avcodec_find_encoder(AV_CODEC_ID_H264);
    if (!outputCodec) {
        qDebug() << "H.264 encoder not found";
        return false;
    }

    // 创建编码器上下文
    outputCodecContext = avcodec_alloc_context3(outputCodec);
    if (!outputCodecContext) {
        qDebug() << "Could not allocate output codec context";
        return false;
    }

    // 设置编码参数
    outputCodecContext->bit_rate = bitRate;
    outputCodecContext->width = frameWidth;
    outputCodecContext->height = frameHeight;
    outputCodecContext->time_base = {1, frameRate};
    outputCodecContext->framerate = {frameRate, 1};
    outputCodecContext->gop_size = frameRate * 2; // 增加GOP大小
    outputCodecContext->max_b_frames = 0;
    outputCodecContext->pix_fmt = AV_PIX_FMT_YUV420P;

    // 设置编码质量（实时优化）
    av_opt_set(outputCodecContext->priv_data, "preset", "ultrafast", 0);
    av_opt_set(outputCodecContext->priv_data, "tune", "zerolatency", 0);
    av_opt_set(outputCodecContext->priv_data, "profile", "baseline", 0);

    outputCodecContext->thread_count = 2; // 使用多线程
    outputCodecContext->thread_type = FF_THREAD_FRAME;
    av_opt_set(outputCodecContext->priv_data, "sliced-threads", "1", 0);

    // 打开编码器
    int ret = avcodec_open2(outputCodecContext, outputCodec, nullptr);
    if (ret < 0) {
        char errorStr[256];
        av_strerror(ret, errorStr, sizeof(errorStr));
        qDebug() << "Could not open output codec:" << errorStr;
        return false;
    }

    // 分配输出帧
    outputFrame = av_frame_alloc();
    if (!outputFrame) {
        qDebug() << "Could not allocate output frame";
        return false;
    }

    outputFrame->format = outputCodecContext->pix_fmt;
    outputFrame->width = outputCodecContext->width;
    outputFrame->height = outputCodecContext->height;

    ret = av_frame_get_buffer(outputFrame, 32);
    if (ret < 0) {
        qDebug() << "Could not allocate output frame data";
        return false;
    }

    // 分配临时帧（用于格式转换）
    tempFrame = av_frame_alloc();
    if (!tempFrame) {
        qDebug() << "Could not allocate temp frame";
        return false;
    }

    // 分配输出包
    outputPacket = av_packet_alloc();
    if (!outputPacket) {
        qDebug() << "Could not allocate output packet";
        return false;
    }

    qDebug() << "Output encoder setup completed";
    return true;
}

bool VideoEncoder::setVideoFile(const QString &filePath)
{
    qDebug() << "Setting video file:" << filePath;

    QFileInfo fileInfo(filePath);
    if (!fileInfo.exists()) {
        qDebug() << "Video file does not exist:" << filePath;
        emit error("Video file does not exist: " + filePath);
        return false;
    }

    if (!setupInputSource(filePath)) {
        return false;
    }

    sourceType = VideoSourceType::VideoFile;
    currentSource = filePath;

    emit sourceLoaded();
    qDebug() << "Video file loaded successfully";
    return true;
}

bool VideoEncoder::setStreamUrl(const QString &streamUrl)
{
    qDebug() << "Setting stream URL:" << streamUrl;

    if (!setupInputSource(streamUrl)) {
        return false;
    }

    sourceType = VideoSourceType::StreamUrl;
    currentSource = streamUrl;

    emit sourceLoaded();
    qDebug() << "Stream URL loaded successfully";
    return true;
}

bool VideoEncoder::setupInputSource(const QString &source)
{
    QMutexLocker locker(&encodeMutex);

    // 清理之前的输入源
    cleanupInput();

    if (!openInputStream(source)) {
        return false;
    }

    if (!findVideoStream()) {
        cleanupInput();
        return false;
    }

    if (!setupInputDecoder()) {
        cleanupInput();
        return false;
    }

    // 获取视频信息
    inputFPS = getInputFrameRate();
    if (inputFormatContext->duration != AV_NOPTS_VALUE) {
        videoDuration = inputFormatContext->duration * 1000 / AV_TIME_BASE;
        emit durationChanged(videoDuration);
    }

    qDebug() << "Input source setup completed - FPS:" << inputFPS << "Duration:" << videoDuration << "ms";
    return true;
}

bool VideoEncoder::openInputStream(const QString &source)
{
    qDebug() << "Opening input stream:" << source;

    inputFormatContext = avformat_alloc_context();
    if (!inputFormatContext) {
        qDebug() << "Could not allocate input format context";
        return false;
    }

    // 设置网络选项（用于直播流）
    AVDictionary *options = nullptr;
    av_dict_set(&options, "rtsp_transport", "tcp", 0);
    av_dict_set(&options, "max_delay", "500000", 0); // 0.5秒最大延迟
    av_dict_set(&options, "timeout", "10000000", 0); // 10秒超时

    int ret = avformat_open_input(&inputFormatContext, source.toUtf8().constData(), nullptr, &options);
    av_dict_free(&options);

    if (ret < 0) {
        char errorStr[256];
        av_strerror(ret, errorStr, sizeof(errorStr));
        qDebug() << "Could not open input:" << errorStr;
        emit error("Could not open input: " + QString(errorStr));
        return false;
    }

    // 获取流信息
    ret = avformat_find_stream_info(inputFormatContext, nullptr);
    if (ret < 0) {
        char errorStr[256];
        av_strerror(ret, errorStr, sizeof(errorStr));
        qDebug() << "Could not find stream info:" << errorStr;
        return false;
    }

    qDebug() << "Input stream opened successfully";
    return true;
}

bool VideoEncoder::findVideoStream()
{
    videoStreamIndex = -1;

    for (unsigned int i = 0; i < inputFormatContext->nb_streams; i++) {
        if (inputFormatContext->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            videoStreamIndex = i;
            break;
        }
    }

    if (videoStreamIndex == -1) {
        qDebug() << "No video stream found";
        emit error("No video stream found in input");
        return false;
    }

    qDebug() << "Found video stream at index:" << videoStreamIndex;
    return true;
}

bool VideoEncoder::setupInputDecoder()
{
    AVCodecParameters *codecpar = inputFormatContext->streams[videoStreamIndex]->codecpar;

    // 查找解码器
    inputCodec = avcodec_find_decoder(codecpar->codec_id);
    if (!inputCodec) {
        qDebug() << "Input codec not found";
        emit error("Input codec not found");
        return false;
    }

    // 创建解码器上下文
    inputCodecContext = avcodec_alloc_context3(inputCodec);
    if (!inputCodecContext) {
        qDebug() << "Could not allocate input codec context";
        return false;
    }

    // 复制参数
    int ret = avcodec_parameters_to_context(inputCodecContext, codecpar);
    if (ret < 0) {
        qDebug() << "Could not copy codec parameters";
        return false;
    }

    // 打开解码器
    ret = avcodec_open2(inputCodecContext, inputCodec, nullptr);
    if (ret < 0) {
        char errorStr[256];
        av_strerror(ret, errorStr, sizeof(errorStr));
        qDebug() << "Could not open input codec:" << errorStr;
        return false;
    }

    // 分配输入帧和包
    inputFrame = av_frame_alloc();
    inputPacket = av_packet_alloc();

    if (!inputFrame || !inputPacket) {
        qDebug() << "Could not allocate input frame or packet";
        return false;
    }

    qDebug() << "Input decoder setup completed";
    return true;
}

void VideoEncoder::startEncoding()
{
    if (!isInitialized || sourceType == VideoSourceType::None) {
        emit error("Encoder not initialized or no video source set");
        return;
    }

    isEncoding = true;
    isPaused = false;
    frameCounter = 0;
    currentPosition = 0;
    droppedFrames = 0;

    // 关键修改：使用精确定时器
    EframeTimer->start();
    lastFrameTime = 0;

    // 使用更短的间隔进行检查，但实际处理会根据性能调节
    int checkInterval = qMax(5LL, targetFrameInterval / 3);
    this->frameTimer->start(checkInterval);
}

void VideoEncoder::stopEncoding()
{
    qDebug() << "Stopping video encoding";

    isEncoding = false;
    isPaused = false;
    frameTimer->stop();

    // 重置到开始位置
    if (sourceType == VideoSourceType::VideoFile && inputFormatContext) {
        av_seek_frame(inputFormatContext, videoStreamIndex, 0, AVSEEK_FLAG_BACKWARD);
        currentPosition = 0;
        emit positionChanged(currentPosition);
    }

    qDebug() << "Video encoding stopped";
}

void VideoEncoder::pauseEncoding()
{
    if (isEncoding && !isPaused) {
        isPaused = true;
        frameTimer->stop();
        qDebug() << "Video encoding paused";
    }
}

void VideoEncoder::resumeEncoding()
{
    if (isEncoding && isPaused) {
        isPaused = false;
        int interval = static_cast<int>(1000.0 / inputFPS);
        frameTimer->start(interval);
        qDebug() << "Video encoding resumed";
    }
}

void VideoEncoder::processNextFrame()
{
    if (!isEncoding || isPaused) {
        return;
    }

    // 关键修改：检查是否应该跳帧
    qint64 currentTime = EframeTimer->elapsed();
    if (currentTime - lastFrameTime < targetFrameInterval) {
        return; // 还没到时间，跳过
    }

    // 性能检查：如果处理队列积压严重，跳帧
    if (shouldDropFrame()) {
        droppedFrames++;
        lastFrameTime = currentTime;
        return;
    }

    QElapsedTimer processTimer;
    processTimer.start();

    // 使用tryLock避免阻塞
    if (!encodeMutex.tryLock(5)) {
        return; // 编码器忙，跳过此帧
    }

    bool success = decodeAndEncodeFrame();
    encodeMutex.unlock();

    // 记录处理时间
    qint64 processTime = processTimer.elapsed();
    recordProcessingTime(processTime);

    if (!success) {
        if (sourceType == VideoSourceType::VideoFile) {
            av_seek_frame(inputFormatContext, videoStreamIndex, 0, AVSEEK_FLAG_BACKWARD);
            currentPosition = 0;
            emit positionChanged(currentPosition);
        } else {
            emit sourceFinished();
        }
    }

    lastFrameTime = currentTime;
}

bool VideoEncoder::shouldDropFrame()
{
    // 如果最近的平均处理时间超过帧间隔，则开始丢帧
    if (processingTimes.size() < 5) {
        return false;
    }

    qint64 avgTime = 0;
    for (qint64 time : processingTimes) {
        avgTime += time;
    }
    avgTime /= processingTimes.size();

    return avgTime > targetFrameInterval * 0.8; // 如果处理时间超过80%的帧间隔
}

void VideoEncoder::recordProcessingTime(qint64 time)
{
    processingTimes.enqueue(time);
    if (processingTimes.size() > 10) {
        processingTimes.dequeue();
    }
}

bool VideoEncoder::decodeAndEncodeFrame()
{
    int ret = av_read_frame(inputFormatContext, inputPacket);
    if (ret < 0) {
        return false; // 文件结束或错误
    }

    if (inputPacket->stream_index != videoStreamIndex) {
        av_packet_unref(inputPacket);
        return true; // 不是视频包，继续
    }

    // 解码
    ret = avcodec_send_packet(inputCodecContext, inputPacket);
    av_packet_unref(inputPacket);

    if (ret < 0) {
        return true; // 继续处理
    }

    while (ret >= 0) {
        ret = avcodec_receive_frame(inputCodecContext, inputFrame);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            break;
        }
        if (ret < 0) {
            return false;
        }

        // 转换并编码帧
        if (convertAndEncodeFrame(inputFrame)) {
            // 更新位置
            updatePosition();
        }
    }

    return true;
}

bool VideoEncoder::convertAndEncodeFrame(AVFrame *inputFrame)
{
    // 使用内存池获取临时frame
    AVFrame* tempFrame = getPooledFrame();
    if (!tempFrame) {
        return false;
    }

    // 设置参数
    tempFrame->format = AV_PIX_FMT_YUV420P;
    tempFrame->width = frameWidth;
    tempFrame->height = frameHeight;

    // 关键修改：检查是否需要重新分配buffer
    static int lastWidth = 0, lastHeight = 0;
    bool needRealloc = (lastWidth != frameWidth || lastHeight != frameHeight);

    if (needRealloc || !tempFrame->data[0]) {
        if (av_frame_get_buffer(tempFrame, 32) < 0) {
            returnPooledFrame(tempFrame);
            return false;
        }
        lastWidth = frameWidth;
        lastHeight = frameHeight;
    }

    // 初始化转换上下文 - 只在需要时重建
    if (!swsContext || needRealloc) {
        if (swsContext) {
            sws_freeContext(swsContext);
        }

        swsContext = sws_getContext(
            inputFrame->width, inputFrame->height, (AVPixelFormat)inputFrame->format,
            frameWidth, frameHeight, AV_PIX_FMT_YUV420P,
            SWS_FAST_BILINEAR, nullptr, nullptr, nullptr // 使用更快的缩放算法
        );

        if (!swsContext) {
            returnPooledFrame(tempFrame);
            return false;
        }
    }

    // 转换图像
    sws_scale(swsContext, inputFrame->data, inputFrame->linesize, 0, inputFrame->height,
              tempFrame->data, tempFrame->linesize);

    // 复制到输出帧
    av_frame_copy(outputFrame, tempFrame);
    outputFrame->pts = frameCounter++;

    // 编码
    int ret = avcodec_send_frame(outputCodecContext, outputFrame);
    if (ret < 0) {
        returnPooledFrame(tempFrame);
        return false;
    }

    bool encodedAny = false;
    while (ret >= 0) {
        ret = avcodec_receive_packet(outputCodecContext, outputPacket);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            break;
        }
        if (ret < 0) {
            break;
        }

        // 发送编码数据
        QByteArray encodedData(reinterpret_cast<const char*>(outputPacket->data), outputPacket->size);
        emit frameEncoded(encodedData);

        // 发送原始图像用于预览 - 降低频率
        static int previewCounter = 0;
        if (++previewCounter % 5 == 0) { // 每5帧发送一次预览
            QImage previewImage = convertAVFrameToQImage(inputFrame);
            if (!previewImage.isNull()) {
                emit rawFrameReady(previewImage);
            }
        }

        av_packet_unref(outputPacket);
        encodedAny = true;
    }

    // 返回临时frame到池中
    returnPooledFrame(tempFrame);
    return encodedAny;
}

QImage VideoEncoder::convertAVFrameToQImage(AVFrame *frame)
{
    if (!frame) return QImage();

    // 创建RGB转换上下文
    SwsContext *rgbContext = sws_getContext(
                frame->width, frame->height, (AVPixelFormat)frame->format,
                frame->width, frame->height, AV_PIX_FMT_RGB24,
                SWS_BILINEAR, nullptr, nullptr, nullptr
                );

    if (!rgbContext) return QImage();

    // 分配RGB帧
    AVFrame *rgbFrame = av_frame_alloc();
    rgbFrame->format = AV_PIX_FMT_RGB24;
    rgbFrame->width = frame->width;
    rgbFrame->height = frame->height;

    if (av_frame_get_buffer(rgbFrame, 32) < 0) {
        av_frame_free(&rgbFrame);
        sws_freeContext(rgbContext);
        return QImage();
    }

    // 转换到RGB
    sws_scale(rgbContext, frame->data, frame->linesize, 0, frame->height,
              rgbFrame->data, rgbFrame->linesize);

    // 创建QImage
    QImage image(rgbFrame->data[0], frame->width, frame->height, rgbFrame->linesize[0], QImage::Format_RGB888);
    QImage result = image.copy();

    // 清理
    av_frame_free(&rgbFrame);
    sws_freeContext(rgbContext);

    return result;
}

void VideoEncoder::updatePosition()
{
    if (sourceType == VideoSourceType::VideoFile && inputFormatContext) {
        AVStream *stream = inputFormatContext->streams[videoStreamIndex];
        if (stream->time_base.num > 0) {
            currentPosition = inputFrame->pts * av_q2d(stream->time_base) * 1000;
            emit positionChanged(currentPosition);
        }
    }
}

double VideoEncoder::getInputFrameRate()
{
    if (!inputFormatContext || videoStreamIndex < 0) {
        return 30.0;
    }

    AVStream *stream = inputFormatContext->streams[videoStreamIndex];
    if (stream->r_frame_rate.num > 0 && stream->r_frame_rate.den > 0) {
        return av_q2d(stream->r_frame_rate);
    }

    if (stream->avg_frame_rate.num > 0 && stream->avg_frame_rate.den > 0) {
        return av_q2d(stream->avg_frame_rate);
    }

    return 30.0; // 默认帧率
}

void VideoEncoder::seekTo(qint64 positionMs)
{
    if (sourceType != VideoSourceType::VideoFile || !inputFormatContext) {
        return;
    }

    QMutexLocker locker(&encodeMutex);

    qint64 timestamp = positionMs * AV_TIME_BASE / 1000;
    int ret = av_seek_frame(inputFormatContext, -1, timestamp, AVSEEK_FLAG_BACKWARD);

    if (ret >= 0) {
        currentPosition = positionMs;
        emit positionChanged(currentPosition);
        qDebug() << "Seeked to position:" << positionMs << "ms";
    }
}

qint64 VideoEncoder::getDuration() const
{
    return videoDuration;
}

qint64 VideoEncoder::getCurrentPosition() const
{
    return currentPosition;
}

void VideoEncoder::clearVideoSource()
{
    stopEncoding();
    cleanupInput();
    sourceType = VideoSourceType::None;
    currentSource.clear();
    videoDuration = 0;
    currentPosition = 0;
}

void VideoEncoder::setBitrate(int bitrate)
{
    bitRate = bitrate;
    if (outputCodecContext) {
        outputCodecContext->bit_rate = bitrate;
    }
}

void VideoEncoder::setFPS(int fps)
{
    frameRate = fps;
    if (outputCodecContext) {
        outputCodecContext->framerate = {fps, 1};
        outputCodecContext->time_base = {1, fps};
    }
}

void VideoEncoder::setResolution(int width, int height)
{
    frameWidth = width;
    frameHeight = height;

    // 需要重新初始化编码器
    if (isInitialized) {
        bool wasEncoding = isEncoding;
        if (wasEncoding) stopEncoding();

        cleanupOutput();
        setupOutputEncoder();

        if (wasEncoding) startEncoding();
    }
}

void VideoEncoder::cleanupInput()
{
    if (inputFrame) {
        av_frame_free(&inputFrame);
    }
    if (inputPacket) {
        av_packet_free(&inputPacket);
    }
    if (inputCodecContext) {
        avcodec_free_context(&inputCodecContext);
    }
    if (inputFormatContext) {
        avformat_close_input(&inputFormatContext);
    }

    videoStreamIndex = -1;
    inputCodec = nullptr;
}

void VideoEncoder::cleanupOutput()
{
    if (swsContext) {
        sws_freeContext(swsContext);
        swsContext = nullptr;
    }
    if (outputPacket) {
        av_packet_free(&outputPacket);
    }
    if (outputFrame) {
        av_frame_free(&outputFrame);
    }
    if (tempFrame) {
        av_frame_free(&tempFrame);
    }
    if (outputCodecContext) {
        avcodec_free_context(&outputCodecContext);
    }

    outputCodec = nullptr;
}

void VideoEncoder::cleanup()
{
    QMutexLocker locker(&encodeMutex);

    stopEncoding();
    cleanupInput();
    cleanupOutput();

    isInitialized = false;
    qDebug() << "VideoEncoder cleanup completed";
}

void VideoEncoder::initializeFramePool()
{
    QMutexLocker locker(&poolMutex);

    // 预分配10个frame
    for (int i = 0; i < 10; ++i) {
        AVFrame* frame = av_frame_alloc();
        if (frame) {
            framePool.enqueue(frame);
        }
    }
}

AVFrame* VideoEncoder::getPooledFrame()
{
    QMutexLocker locker(&poolMutex);

    if (!framePool.isEmpty()) {
        return framePool.dequeue();
    }

    // 池为空，创建新的
    return av_frame_alloc();
}

void VideoEncoder::returnPooledFrame(AVFrame* frame)
{
    if (!frame) return;

    QMutexLocker locker(&poolMutex);

    // 清理frame数据但保留结构
    av_frame_unref(frame);

    if (framePool.size() < 15) { // 限制池大小
        framePool.enqueue(frame);
    } else {
        av_frame_free(&frame);
    }
}


