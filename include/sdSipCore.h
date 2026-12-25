/**
 * @file sdSipCore.h
 * @brief sdsipcore 对外入口。调用方只包含本文件。
 *
 * 进程：Init → 若干 HSIPCORE → Deinit。
 * 对象：Create → Open → Close → Destroy。配置只在 Open 的 JSON 里给出。
 * 类型见 sdSipCoreTypes.h，错误码见 sdSipCoreError.h。
 * 返回值除 sdSipCoreErrorText() 外都是 ESipCoreError。
 *
 * @author <support@bjsdwlkj.cn>
 * @version 0.8.26
 * @date 2026-11-19
 */
/* Copyright (C) 2018-2026, SDWL Inc.
 * All right reserved
 */

#ifndef SD_SIP_CORE_H
#define SD_SIP_CORE_H

#include "sdSipCoreError.h"
#include "sdSipCoreTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化整个库。只调用一次，不产生句柄。
 *
 * @param[in] envJson 环境 JSON。可以为 NULL。
 * @return SD_SIP_CORE_OK
 * @return SIPCORE_ERR_ALREADY_INITED 已经初始化
 * @return SIPCORE_ERR_NO_RESOURCE 定时线程创建失败
 * @return SIPCORE_ERR_INVALID_PARAM 环境 JSON 无法解析或字段非法
 * @return SIPCORE_ERR_INTERNAL 下层错误未能对应
 */
int32_t sdSipCoreInit(const char *envJson);

/**
 * @brief 退出整个库。
 *
 * 调用前须已销毁全部句柄。成功之后可以再次 Init。
 *
 * @return SD_SIP_CORE_OK
 * @return SIPCORE_ERR_NOT_INITED 尚未初始化
 * @return SIPCORE_ERR_WRONG_STATE 仍有未销毁的句柄
 * @return SIPCORE_ERR_INTERNAL 下层退出失败且未能对应
 */
int32_t sdSipCoreDeinit(void);

/**
 * @brief 创建一路对象。只登记角色和回调，不绑定端口。
 *
 * 成功时把句柄写到 *handle。失败且 handle 非空时先写成 NULL。
 *
 * @param[out] handle 接收句柄的地址，不可为 NULL。
 * @param[in] role ESipCoreRole。
 * @param[in] onEvent 事件回调，不可为 NULL。
 * @param[in] onStream 收流回调。不收流时为 NULL。Server 和 Client 都可传。
 *            默认交出完整 RTP。Server Open 写 mediaKind=es 时交出 FRAME，编码可以是 H264、H265、SVAC2 或 SVAC3。
 * @param[in] userData 原样交给 onEvent 和 onStream。须保持有效直到 Destroy 返回。
 * @return SD_SIP_CORE_OK
 * @return SIPCORE_ERR_INVALID_PARAM handle 为 NULL
 * @return SIPCORE_ERR_NOT_SUPPORTED onEvent 为 NULL，或 role 不是已知值
 * @return SIPCORE_ERR_NOT_INITED 尚未初始化
 * @return SIPCORE_ERR_NO_RESOURCE 句柄数已达上限
 * @return SIPCORE_ERR_NO_MEMORY
 */
int32_t sdSipCoreCreate(HSIPCORE *handle, ESipCoreRole role, SipCoreEventCallback onEvent,
                        SipCoreStreamCallback onStream, size_t userData);

/**
 * @brief 按角色解析 JSON 并启动传输。
 *
 * Server 成功只表示已经开始监听。mediaKind 省略或 rtp 时收流回调交 RTP；写成 es 时交 FRAME，编码可以是 H264、H265、SVAC2 或 SVAC3。ps 返回 INVALID_FIELD。
 * Client 成功表示已经打开，并且 REGISTER 已发出。JSON 里的 routes 在打开时写入点播映射。
 * Client 可写 dumpDir。省略或空串不存盘。相对路径相对可执行文件目录。
 * 写了 dumpDir 时，FRAME 打成 RTP 后按 2 字节大端长度加 RTP 写入该目录，文件名为 rtp-<通道编码>-<playId>-<年月日-时分秒毫秒>.bin。RTP 直通不写。
 * 上级是否注册成功看 CLIENT_REGISTER_STATE。打开已完成但 REGISTER 没发出时，返回发送错误，句柄保持打开。
 *
 * @param[in] handle Create 得到的句柄。
 * @param[in] json UTF-8 JSON 对象，不可为 NULL。
 * @return SD_SIP_CORE_OK
 * @return SIPCORE_ERR_INVALID_HANDLE
 * @return SIPCORE_ERR_WRONG_STATE 已经 Open，或正在 Close
 * @return SIPCORE_ERR_INVALID_PARAM JSON 无法解析
 * @return SIPCORE_ERR_MISSING_FIELD
 * @return SIPCORE_ERR_INVALID_FIELD
 * @return SIPCORE_ERR_NO_RESOURCE
 * @return SIPCORE_ERR_NO_MEMORY
 * @return SIPCORE_ERR_INTERNAL
 */
int32_t sdSipCoreOpen(HSIPCORE handle, const char *json);

/**
 * @brief 结束这一轮。句柄仍在，可再 Open。
 *
 * @param[in] handle Create 得到的句柄。
 * @return SD_SIP_CORE_OK 尚未 Open 时也返回成功
 * @return SIPCORE_ERR_INVALID_HANDLE
 * @return SIPCORE_ERR_REENTRANT 在本句柄的事件回调里调用
 */
int32_t sdSipCoreClose(HSIPCORE handle);

/**
 * @brief 销毁对象。先 Close，再把 *handle 写成 NULL。
 *
 * @param[in,out] handle 句柄地址，不可为 NULL。成功后写成 NULL。
 * @return SD_SIP_CORE_OK
 * @return SIPCORE_ERR_INVALID_PARAM handle 为 NULL
 * @return SIPCORE_ERR_INVALID_HANDLE *handle 为空或不是本库句柄
 * @return SIPCORE_ERR_REENTRANT 在本句柄的事件回调里调用，不释放对象
 */
int32_t sdSipCoreDestroy(HSIPCORE *handle);

/**
 * @brief 向句柄发一条命令。
 *
 * 返回值表示本次是否受理或执行完，异步结果另由事件送回。
 * respJson 为 NULL 或 respCap 小于等于 0 时不写应答，命令仍会执行。
 *
 * @param[in] handle 已 Create 的句柄。多数命令还要求已经 Open。
 * @param[in] command ESipCoreCommand。
 * @param[in] json 该命令的 UTF-8 JSON。无字段时可以为 NULL。
 * @param[out] respJson 受理应答。不需要时为 NULL。
 * @param[in] respCap respJson 的字节容量，含结尾 NUL。
 * @return SD_SIP_CORE_OK
 * @return SIPCORE_ERR_INVALID_HANDLE
 * @return SIPCORE_ERR_WRONG_STATE 角色不符或尚未 Open
 * @return SIPCORE_ERR_NOT_SUPPORTED 未知命令，或该命令尚未实现
 * @return SIPCORE_ERR_INVALID_PARAM JSON 无法解析
 * @return SIPCORE_ERR_MISSING_FIELD
 * @return SIPCORE_ERR_INVALID_FIELD
 * @return SIPCORE_ERR_BUFFER_SMALL respJson 装不下应答
 * @return SIPCORE_ERR_SESSION_NOT_FOUND
 * @return SIPCORE_ERR_NO_RESOURCE
 * @return SIPCORE_ERR_REENTRANT
 * @return SIPCORE_ERR_NO_MEMORY
 * @return SIPCORE_ERR_INTERNAL
 */
int32_t sdSipCoreSendCommand(HSIPCORE handle, ESipCoreCommand command, const char *json,
                             char *respJson, int32_t respCap);

/**
 * @brief 查询句柄快照。当前忽略 reqJson。
 *
 * @param[in] handle Create 得到的句柄。
 * @param[in] reqJson 可以为 NULL。
 * @param[out] respJson 结果缓冲。为 NULL 或 respCap 小于等于 0 时不写，仍返回成功。
 * @param[in] respCap respJson 的字节容量，含结尾 NUL。
 * @return SD_SIP_CORE_OK
 * @return SIPCORE_ERR_INVALID_HANDLE
 * @return SIPCORE_ERR_BUFFER_SMALL
 */
int32_t sdSipCoreGetInfo(HSIPCORE handle, const char *reqJson, char *respJson, int32_t respCap);

/**
 * @brief 向一路 gateway 点播提交媒体。
 *
 * unitType 为 SIPCORE_MEDIA_UNIT_RTP 时，codec 为 SIPCORE_CODEC_NONE。
 * data 指向完整 RTP，调用期间有效。库改写 SSRC 后发给上级。
 * unitType 为 SIPCORE_MEDIA_UNIT_FRAME 时，codec 须为 SIPCORE_CODEC_SVAC2、
 * SIPCORE_CODEC_SVAC3、SIPCORE_CODEC_H264 或 SIPCORE_CODEC_H265，dataSize 须大于 0。
 * 90 kHz 时间戳由库按 25 fps 推进，首帧为 0，之后每帧加 3600。
 * 库打成 PS 再打成 RTP，按包经 UDP 发给上级。
 * 同一路后续 FRAME 的 codec 必须与首次相同。AAC、G711A 的 FRAME 返回 NOT_SUPPORTED。
 *
 * @param[in] handle 已打开的 Client 句柄。
 * @param[in] playId 点播 ID。
 * @param[in] mediaUnit 媒体单元。
 * @return SD_SIP_CORE_OK
 * @return SIPCORE_ERR_INVALID_HANDLE 不是已打开的 Client
 * @return SIPCORE_ERR_INVALID_PARAM 单元、数据为空，RTP 长度不在 12～65535，FRAME 长度为 0，编码不支持或与该路已选编码不同
 * @return SIPCORE_ERR_NOT_SUPPORTED unitType 不是 RTP 或 FRAME，或 FRAME 编码为 AAC、G711A
 * @return SIPCORE_ERR_SESSION_NOT_FOUND 点播不存在、已结束或还没有发送口
 * @return SIPCORE_ERR_WRONG_STATE 不是 gateway，或还没有应答
 * @return SIPCORE_ERR_INTERNAL 打包或发送失败
 */
int32_t sdSipCoreSubmitMedia(HSIPCORE handle, uint64_t playId, const struct SSipCoreMediaUnit *mediaUnit);

/**
 * @brief 错误码的英文说明。
 *
 * @param[in] code ESipCoreError，或任意整数。
 * @return 以 NUL 结尾的说明，不会是 NULL。未知整数返回固定字符串。
 */
const char *sdSipCoreErrorText(int32_t code);

#ifdef __cplusplus
}
#endif

#endif
