// videoprotocol.h - 更新版本，支持文件传输和直播分离
#ifndef VIDEOPROTOCOL_H
#define VIDEOPROTOCOL_H

#include <QString>
#include <QQueue>
#include <QElapsedTimer>
// TCP服务器端口
const int TCP_PORT = 45678;

// 直播传输协议标识
const QString LIVE_FRAME = "LIVE_FRAME:";
const QString LIVE_STREAM_START = "LIVE_STREAM_START:";
const QString LIVE_STREAM_STOP = "LIVE_STREAM_STOP:";
const QString LIVE_STREAM_REQUEST = "LIVE_STREAM_REQUEST:";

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
//  流控制相关变量
static const qint64 CHUNK_SIZE  = 64 * 1024; // 64KB块大小
static const qint64 MAX_BUFFER_SIZE  = 2 * 1024 * 1024; // 2MB缓冲区限制
static const int TRANSFER_INTERVAL = 10; // 增加间隔到20ms



#endif // VIDEOPROTOCOL_H
