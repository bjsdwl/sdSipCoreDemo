/**
 * @file sdSipCoreError.h
 * @brief sdsipcore 错误码。
 *
 * 除 sdSipCoreErrorText() 外，公开函数的返回值都是这些整数。
 * 说明文字由 sdSipCoreErrorText() 给出。未知整数也接受。
 *
 * @author <support@bjsdwlkj.cn>
 * @version 0.8.26
 * @date 2026-11-19
 */
/* Copyright (C) 2018-2026, SDWL Inc.
 * All right reserved
 */

#ifndef SD_SIP_CORE_ERROR_H
#define SD_SIP_CORE_ERROR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 公开函数的返回码。
 */
typedef enum {
  SD_SIP_CORE_OK = 0, /**< 成功 */

  SIPCORE_ERR_INVALID_HANDLE = 8001, /**< 句柄无效 */
  SIPCORE_ERR_INVALID_PARAM = 8002,  /**< 参数指针非法，或 JSON 无法解析 */
  SIPCORE_ERR_BUFFER_SMALL = 8003,   /**< 调用方缓冲装不下结果，不写入半截内容 */
  SIPCORE_ERR_NOT_SUPPORTED = 8004,  /**< 命令、角色或能力当前未实现 */
  SIPCORE_ERR_MISSING_FIELD = 8005,  /**< 缺少必填字段 */
  SIPCORE_ERR_INVALID_FIELD = 8006,  /**< 字段重复、类型不符或不在允许取值内 */

  SIPCORE_ERR_NOT_INITED = 8101,     /**< 尚未 sdSipCoreInit() */
  SIPCORE_ERR_ALREADY_INITED = 8102, /**< 已经 sdSipCoreInit() */
  SIPCORE_ERR_WRONG_STATE = 8103,    /**< 角色不符、尚未 Open、重复 Open，或仍有句柄时 Deinit */
  SIPCORE_ERR_REENTRANT = 8104,      /**< 回调执行期间不能做的调用 */

  SIPCORE_ERR_SESSION_NOT_FOUND = 8301, /**< 流、点播或桥不存在，或 ID 已过期 */
  SIPCORE_ERR_SESSION_CLOSED = 8302,    /**< 会话已关闭。当前实现尚未返回此码 */

  SIPCORE_ERR_QUEUE_FULL = 8401,  /**< 下层队列已满 */
  SIPCORE_ERR_NO_RESOURCE = 8402, /**< 句柄、流、桥、端口或线程已达上限 */

  SIPCORE_ERR_SECURITY = 8501, /**< 安全错误。当前实现尚未返回此码 */

  SIPCORE_ERR_NO_MEMORY = 8601, /**< 内存不足 */
  SIPCORE_ERR_INTERNAL = 8602   /**< 内部错误，或下层错误未能对应到上述码 */
} ESipCoreError;

#ifdef __cplusplus
}
#endif

#endif
