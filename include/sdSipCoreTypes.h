/**
 * @file sdSipCoreTypes.h
 * @brief sdsipcore 公开类型、命令和事件。
 *
 * 调用方只包含 sdSipCore.h。streamId、playId、bridgeId 是不透明正整数，过期后返回 SIPCORE_ERR_SESSION_NOT_FOUND。
 * 命令和事件正文是 UTF-8 JSON。口令不进入事件。
 *
 * @author <support@bjsdwlkj.cn>
 * @version 0.8.26
 * @date 2026-11-19
 */
/* Copyright (C) 2018-2026, SDWL Inc.
 * All right reserved
 */

#ifndef SD_SIP_CORE_TYPES_H
#define SD_SIP_CORE_TYPES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 编码缓冲容量，含结尾 NUL。 */
#define SIPCORE_ID_CAP 32
/** IP 或主机名缓冲容量，含结尾 NUL。 */
#define SIPCORE_IP_CAP 64
/** 名称缓冲容量，含结尾 NUL。 */
#define SIPCORE_NAME_CAP 128
/** 口令缓冲容量，含结尾 NUL。 */
#define SIPCORE_PASSWORD_CAP 128
/** 一般文本缓冲容量，含结尾 NUL。 */
#define SIPCORE_TEXT_CAP 256
/** 算法标识缓冲容量，含结尾 NUL。 */
#define SIPCORE_ALGORITHM_CAP 128
/** 对端 SIP 原因短语缓冲容量，含结尾 NUL。 */
#define SIPCORE_REASON_CAP 64
/** 目录应答正文容量，含结尾 NUL。 */
#define SIPCORE_EVENT_BODY_CAP 8192

/** 不透明句柄。Server 与 Client 共用，由创建时的角色区分。 */
typedef struct SSdSipCore *HSIPCORE;

/** @brief 句柄角色。Create 时选定，之后不能改。 */
typedef enum {
  SIP_CORE_ROLE_SERVER = 1, /**< 下级设备接入 */
  SIP_CORE_ROLE_CLIENT = 2  /**< 上级平台注册与点播 */
} ESipCoreRole;

/**
 * @brief 控制面命令。
 *
 * Client 为 1～31，Server 为 32～63。发给错误角色返回 SIPCORE_ERR_WRONG_STATE。
 * 保留项返回 SIPCORE_ERR_NOT_SUPPORTED。
 */
typedef enum {
  SIPCORE_CMD_CLIENT_REGISTER = 1,                 /**< Client。发起注册。 */
  SIPCORE_CMD_CLIENT_UNREGISTER = 2,               /**< 保留。未实现。 */
  SIPCORE_CMD_CLIENT_UPDATE_CATALOG = 3,           /**< Client。提交目录快照。 */
  SIPCORE_CMD_CLIENT_ANSWER_QUERY = 4,             /**< 保留。未实现。 */
  SIPCORE_CMD_CLIENT_REGISTER_CONFIRM = 5,         /**< 保留。未实现。 */
  SIPCORE_CMD_CLIENT_SECURITY_CONTROL_RESPOND = 6, /**< 保留。未实现。 */
  SIPCORE_CMD_CLIENT_PLAY_PREPARE = 7,             /**< 保留。未实现。 */
  SIPCORE_CMD_CLIENT_PLAY_ACCEPT = 8,              /**< Client。接受点播并回 200。 */
  SIPCORE_CMD_CLIENT_PLAY_REJECT = 9,              /**< Client。拒绝点播。 */
  SIPCORE_CMD_CLIENT_PLAY_CLOSE = 10,              /**< Client。关闭点播会话。 */
  SIPCORE_CMD_CLIENT_SET_PLATFORM = 11,            /**< Client。设置平台、打开并注册。 */
  SIPCORE_CMD_CLIENT_SET_ROUTES = 12,              /**< Client。整份替换点播映射。 */
  SIPCORE_CMD_CLIENT_UPSERT_ROUTE = 13,            /**< Client。{"routes":[...]} 点播映射，按 channelId 增加或替换。 */
  SIPCORE_CMD_CLIENT_REMOVE_ROUTE = 14,            /**< Client。{"routes":[...]} 点播映射，按 channelId 删除。 */
  SIPCORE_CMD_SERVER_SET_ADMISSION = 32,           /**< Server。运行中整份替换准入名单。 */
  SIPCORE_CMD_SERVER_QUERY_CATALOG = 33,           /**< Server。向一台下级要目录。 */
  SIPCORE_CMD_SERVER_OPEN_STREAM = 34,             /**< Server。打开或复用一路下级流。channelId 省略时等于 deviceId。 */
  SIPCORE_CMD_SERVER_CLOSE_STREAM = 35,            /**< Server。释放一路流。 */
  SIPCORE_CMD_SERVER_OPEN_BRIDGE = 36,             /**< Server。为一路流打开透明桥出口。 */
  SIPCORE_CMD_SERVER_CLOSE_BRIDGE = 37,            /**< Server。关闭一条透明桥出口。 */
  SIPCORE_CMD_SERVER_UPSERT_UAC = 38,              /**< Server。增加或更新准入名单里的设备。 */
  SIPCORE_CMD_SERVER_REMOVE_UAC = 39               /**< Server。按 deviceId 移出准入名单里的设备。 */
} ESipCoreCommand;

/** @brief 事件回调的 id。info 是本次回调内有效的 UTF-8 JSON。保留项当前不发出。 */
typedef enum {
  SIPCORE_EVENT_SERVER_DEVICE = 1,            /**< 下级设备注册状态。 */
  SIPCORE_EVENT_SERVER_CATALOG = 2,           /**< 下级目录正文。 */
  SIPCORE_EVENT_STREAM_STATE = 3,             /**< 一路流的状态。 */
  SIPCORE_EVENT_CLIENT_REGISTER_STATE = 20,   /**< 上级注册状态。 */
  SIPCORE_EVENT_CLIENT_REGISTER_CHALLENGE = 21, /**< 保留。当前不发出。 */
  SIPCORE_EVENT_CLIENT_LINK_STATE = 22,       /**< 上级链路状态。 */
  SIPCORE_EVENT_CLIENT_CATALOG_UPDATED = 23,  /**< 上级目录已更新。 */
  SIPCORE_EVENT_CLIENT_QUERY = 24,            /**< 保留。当前不发出。 */
  SIPCORE_EVENT_PLAY_REQUEST = 25,            /**< 保留。当前不发出。结果走 PLAY_STATE。 */
  SIPCORE_EVENT_PLAY_STATE = 26,              /**< 一路上级点播的状态。 */
  SIPCORE_EVENT_PLAY_NEED_KEYFRAME = 27,      /**< 保留。当前不发出。 */
  SIPCORE_EVENT_SECURITY_STATE = 28,          /**< 保留。当前不发出。 */
  SIPCORE_EVENT_SECURITY_CONTROL_REQUEST = 29, /**< 保留。当前不发出。 */
  SIPCORE_EVENT_SECURITY_MEDIA_ERROR = 30,    /**< 保留。当前不发出。 */
  SIPCORE_EVENT_CORE_OVERFLOW = 100           /**< 保留。当前不发出。回调返回非 0 只累计 overflow。 */
} ESipCoreEvent;

/**
 * @brief 控制面事件回调。
 *
 * info 只在本次调用内有效。返回非 0 计入 GetInfo 的 overflow。
 * 回调内 Close 或 Destroy 返回 SIPCORE_ERR_REENTRANT。
 *
 * @param[in] userData Create 时传入的值。
 * @param[in] id ESipCoreEvent。
 * @param[in] info UTF-8 JSON。
 * @param[in] infoSize JSON 字节数，不含 NUL。
 * @return 0 表示已接收。非 0 计入 overflow。
 */
typedef int (*SipCoreEventCallback)(size_t userData, size_t id, const void *info, size_t infoSize);

#define SIPCORE_MEDIA_FLAG_KEYFRAME 0x1u
/** 关键帧。可与 GOP_END 按位组合。FRAME 提交时映射到 mux 关键帧。RTP 单元为 0。 */
/** 一个 GOP 的结束。可与 KEYFRAME 按位组合。这次只接收，不参与打包。RTP 单元为 0。 */
#define SIPCORE_MEDIA_FLAG_GOP_END 0x2u

/**
 * 媒体单元种类。
 *
 * Server Open 省略 mediaKind 或写 rtp 时，收流回调交完整 RTP。
 * 写成 es 时，库把下级 PS over RTP 解成明文 ES，收流回调交 FRAME，并带上 codec 和 KEYFRAME。
 * FRAME 可以是 H264、H265、SVAC2 或 SVAC3。本轮不交音频帧。ps 仍拒绝。
 * SubmitMedia 接受 RTP 或 FRAME。FRAME 由库打成 PS/RTP 后发给上级。
 * 提交 FRAME 时，90 kHz 时间戳由库按 25 fps 推进，首帧为 0，之后每帧加 3600。
 */
typedef enum {
  SIPCORE_MEDIA_UNIT_FRAME = 1, /* 一帧 ES。收流回调在 mediaKind=es 时交出；SubmitMedia 时由库打包成 PS/RTP */
  SIPCORE_MEDIA_UNIT_RTP = 2    /* 完整 RTP。收流回调默认交出这一种 */
} ESipCoreMediaUnitType;

/**
 * @brief 码流编码。
 *
 * RTP 单元的编码由 RTP 头内的 payload type 表示，codec 固定为 SIPCORE_CODEC_NONE。
 * FRAME 单元必须填写 data 的实际编码。SVAC2、SVAC3、H264、H265 可提交；AAC、G711A 返回 NOT_SUPPORTED。
 * SVAC2 与 SVAC3 是不同取值。PS 里 SVAC2 的 stream_type 为 0x80，SVAC3 为 0x70。
 */
typedef enum {
  SIPCORE_CODEC_NONE = 0,  /**< RTP 单元使用，表示不由媒体单元指定编码 */
  SIPCORE_CODEC_SVAC2 = 1, /**< SVAC 2.0 视频 */
  SIPCORE_CODEC_SVAC3 = 2, /**< SVAC 3.0 视频 */
  SIPCORE_CODEC_H264 = 3,  /**< H.264 视频 */
  SIPCORE_CODEC_H265 = 4,  /**< H.265 视频 */
  SIPCORE_CODEC_AAC = 5,   /**< AAC 音频 */
  SIPCORE_CODEC_G711A = 6  /**< G.711 A-law 音频 */
} ESipCoreCodec;

/**
 * @brief 媒体单元。data 只在本次回调或本次 SubmitMedia 调用内有效。
 */
struct SSipCoreMediaUnit {
  ESipCoreMediaUnitType unitType; /**< RTP 或 FRAME */
  ESipCoreCodec codec;    /**< RTP 为 SIPCORE_CODEC_NONE；FRAME 为数据实际编码 */
  uint32_t flags;         /**< FRAME 可用 KEYFRAME、GOP_END。收流回调在 I 帧上带 KEYFRAME。RTP 为 0 */
  const uint8_t *data;    /**< 媒体字节 */
  uint32_t dataSize;      /**< data 的字节数 */
};

/**
 * @brief 一路流收进来的媒体。unit 只在本次调用内有效。
 *
 * @param[in] userData Create 时传入的值。
 * @param[in] streamId 流 ID。
 * @param[in] unit 媒体单元，不可为 NULL。
 */
typedef void (*SipCoreStreamCallback)(size_t userData, size_t streamId, const struct SSipCoreMediaUnit *unit);

#ifdef __cplusplus
}
#endif

#endif
