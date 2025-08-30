// videoprotocol.h - 在现有协议基础上添加更完善的直播协议
#ifndef VIDEOPROTOCOL_H
#define VIDEOPROTOCOL_H

#include <QString>
#include <QQueue>
#include <QElapsedTimer>

// TCP服务器端口
const int TCP_PORT = 45678;

// 直播传输协议标识（完善版本）
const QString LIVE_FRAME = "LIVE_FRAME:";
const QString LIVE_STREAM_START = "LIVE_STREAM_START|";
const QString LIVE_STREAM_STOP = "LIVE_STREAM_STOP:";
const QString LIVE_STREAM_REQUEST = "LIVE_STREAM_REQUEST:";
const QString LIVE_STREAM_PAUSE = "LIVE_STREAM_PAUSE:";
const QString LIVE_STREAM_RESUME = "LIVE_STREAM_RESUME:";
const QString LIVE_STREAM_STATUS = "LIVE_STREAM_STATUS:";

// 直播流质量控制
const QString LIVE_QUALITY_CHANGE = "LIVE_QUALITY_CHANGE:";
const QString LIVE_BITRATE_ADJUST = "LIVE_BITRATE_ADJUST:";
const QString LIVE_FPS_ADJUST = "LIVE_FPS_ADJUST:";

// 文件传输协议标识
const QString VIDEO_FILE_TRANSFER_START = "VIDEO_FILE_TRANSFER_START:";
const QString VIDEO_FILE_TRANSFER_END = "VIDEO_FILE_TRANSFER_END:";
const QString VIDEO_FILE_DATA = "VIDEO_FILE_DATA:";
const QString VIDEO_TRANSFER = "VIDEO_TRANSFER:";

// 视频文件管理协议
const QString REQUEST_VIDEO_FILE_LIST = "REQUEST_VIDEO_FILE_LIST:";
const QString VIDEO_FILE_LIST = "VIDEO_FILE_LIST";
const QString PLAY_VIDEO_FILE = "PLAY_VIDEO_FILE:";
const QString DELETE_VIDEO_FILE = "DELETE_VIDEO_FILE:";

//  视频控制协议（完善版本）
const QString VIDEO_CONTROL = "VIDEO_CONTROL:";
const QString VIDEO_CONTROL_PLAY = "VIDEO_CONTROL:PLAY";
const QString VIDEO_CONTROL_PAUSE = "VIDEO_CONTROL:PAUSE";
const QString VIDEO_CONTROL_STOP = "VIDEO_CONTROL:STOP";
const QString VIDEO_CONTROL_RESUME = "VIDEO_CONTROL:RESUME";
const QString VIDEO_CONTROL_NEXT = "VIDEO_CONTROL:NEXT";
const QString VIDEO_CONTROL_PREVIOUS = "VIDEO_CONTROL:PREVIOUS";
const QString VIDEO_CONTROL_SET_FILE = "VIDEO_CONTROL:SET_FILE";
const QString VIDEO_CONTROL_SEEK = "VIDEO_CONTROL:SEEK";
const QString VIDEO_CONTROL_VOLUME = "VIDEO_CONTROL:VOLUME";

// 直播流控制协议
const QString LIVE_STREAM_CONTROL = "LIVE_STREAM_CONTROL:";
const QString LIVE_STREAM_CONTROL_START = "LIVE_STREAM_CONTROL:START";
const QString LIVE_STREAM_CONTROL_STOP = "LIVE_STREAM_CONTROL:STOP";
const QString LIVE_STREAM_CONTROL_PAUSE = "LIVE_STREAM_CONTROL:PAUSE";
const QString LIVE_STREAM_CONTROL_RESUME = "LIVE_STREAM_CONTROL:RESUME";

// 基本消息类型
const QString MSG_HEARTBEAT = "HEARTBEAT:";
const QString MSG_CLOSE = "CLOSE:";
const QString MSG_CLOSE_ACK = "CLOSE_ACK:";
const QString MSG_ID = "ID:";
const QString MSG_CMD = "CMD:";
const QString MSG_CONTENT = "MSG:";

// 备机替换相关消息
const QString MSG_REPLACE = "REPLACE:";           // 通知备机替换死亡进程
const QString MSG_REPLACE_ACK = "REPLACE_ACK:";   // 备机确认替换完成
const QString MSG_REPLACE_FAIL = "REPLACE_FAIL:"; // 备机替换失败

// 状态更新消息
const QString MSG_STATUS_UPDATE = "STATUS_UPDATE:";

// 错误处理协议
const QString ERROR_NETWORK_CONGESTION = "ERROR:NETWORK_CONGESTION";
const QString ERROR_STREAM_LOST = "ERROR:STREAM_LOST";
const QString ERROR_DECODE_FAILED = "ERROR:DECODE_FAILED";
const QString ERROR_SOURCE_UNAVAILABLE = "ERROR:SOURCE_UNAVAILABLE";

// 流控制相关变量
static const qint64 CHUNK_SIZE = 64 * 1024; // 64KB块大小
static const qint64 MAX_BUFFER_SIZE = 2 * 1024 * 1024; // 2MB缓冲区限制
static const int TRANSFER_INTERVAL = 100; // 传输间隔(毫秒)

// 直播流参数控制
static const int DEFAULT_LIVE_BITRATE = 800000;  // 默认码率 800kbps
static const int DEFAULT_LIVE_FPS = 30;          // 默认帧率 30fps
static const int MIN_LIVE_BITRATE = 100000;      // 最小码率 100kbps
static const int MAX_LIVE_BITRATE = 5000000;     // 最大码率 5Mbps
static const int MIN_LIVE_FPS = 1;               // 最小帧率 1fps
static const int MAX_LIVE_FPS = 60;              // 最大帧率 60fps

// 网络自适应参数
static const qint64 NETWORK_GOOD_THRESHOLD = 512 * 1024;     // 512KB - 网络良好阈值
static const qint64 NETWORK_CONGESTED_THRESHOLD = 2 * 1024 * 1024; // 2MB - 网络拥塞阈值
static const int FRAME_DROP_THRESHOLD = 5;                   // 连续丢帧阈值

#endif // VIDEOPROTOCOL_H
