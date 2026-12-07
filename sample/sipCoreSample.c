#include "sdSipCore.h"
#include "sd_os.h"

#include <stdio.h>
#include <string.h>

/* 网关调用 sdsipcore 的最简顺序。只走 sdSipCore.h。
 *
 *   sdSipCoreInit
 *   Create Server → Open → 命令 SERVER_SET_ADMISSION
 *   Create Client → Open → 命令 CLIENT_REGISTER   Open 只打开，REGISTER 才向上级注册
 *   回调 SERVER_DEVICE 且 regState=2 后，命令 SERVER_OPEN_STREAM
 *   Ctrl+C → Destroy → Deinit
 *
 * 不加参数时 Server 和 Client 一起运行。--server、--client 只开对应一侧。
 * JSON 取值来自现场 sdSecureGateway.cfg 的 [log]、[server]、[uacN]、[platform0]、[catalogItemN]、[info]。
 * 未启用的 [platform1]、[uac2]、[uac3]、[catalogItem2]、[catalogItem3] 不写入。
 * 目录由库按 routes 生成。路由不写 mode，库按 gateway 把 RTP 交给本示例。
 * 本示例原样调用 SubmitMedia 发回上级。这里不查下级目录，不发 PLAY_ACCEPT，也不发 OPEN_BRIDGE。
 */

/* 现场启用的下级。注册后按 sourceChannelId 拉流。这两路的源通道与 deviceId 相同。 */
struct SDemoPull {
  const char *pDeviceId;
  const char *pChannelId;
  int opened;
};

static struct SDemoPull g_pulls[] = {
    {"35080000001320000191", "35080000001320000191", 0},
    {"35080000001320000010", "35080000001320000010", 0},
};

/* sdSipCoreInit。顶层必须是对象，可以是 {}。现场 [log] 是 level=info、file=1。
 * retainDays、maxFiles、ini 可省略，这里没写。
 * {
 *   "log": {                    // 可省略
 *     "level": "info",          // 可省略。trace / debug / info / warn / error。默认 info
 *     "file": true              // 可省略，默认 true。false 只打到控制台，不写 logs/
 *   }
 * }
 */
static const char *g_initJson =
    "{\n"
    "  \"log\": {\n"
    "    \"level\": \"info\",\n"
    "    \"file\": true\n"
    "  }\n"
    "}";

/* sdSipCoreOpen，只用于 Server。取值来自现场 [server]。
 * sipIp 可省略，现场为空，这里没写。media.ip 可省略，现场为空，省略时用 local.ip，只写入 SDP。
 * media 整个不写也收流，从 17000 起。写了 media 时 port 可省略，省略同样从 17000 起。
 * mediaStreams 现场未写，这里按缺省写 8。
 * {
 *   "serverId": "35080000002000000001", // 必填。本级 20 位编码
 *   "realm": "3508000000",              // 必填。Digest 域
 *   "local": {                          // 必填
 *     "ip": "192.168.10.170",           // 必填。监听地址
 *     "port": 5060                      // 必填。1～65535
 *   },
 *   "transport": "udp",                 // 可写。库不读，固定 UDP
 *   "expires": 3600,                    // 可省略，默认 3600。1～604800 秒
 *   "heartbeat": 60,                    // 可省略，默认 60。1～86400 秒
 *   "heartbeatRetry": 3,                // 可省略，默认 3。1～30
 *   "authenticate": false,              // 可省略，默认 true。false 时白名单内不发 401
 *   "activeInvite": false,              // 可省略，默认 false
 *                                       // false：调用者发 OPEN_STREAM
 *                                       // true：下级注册后库按 routes 的源通道自己 INVITE
 *   "mediaStreams": 8,                  // 可省略，默认 8。限制在 1～64
 *   "media": {                          // 可省略。不写时库仍从 17000 起收流
 *     "port": 17000                     // 可省略，默认 17000。0 由操作系统分配
 *                                       // 正数从该端口起到 port+1000
 *   }
 * }
 */
static const char *g_serverOpenJson =
    "{\n"
    "  \"serverId\": \"35080000002000000001\",\n"
    "  \"realm\": \"3508000000\",\n"
    "  \"local\": {\n"
    "    \"ip\": \"192.168.10.170\",\n"
    "    \"port\": 5060\n"
    "  },\n"
    "  \"transport\": \"udp\",\n"
    "  \"expires\": 3600,\n"
    "  \"heartbeat\": 60,\n"
    "  \"heartbeatRetry\": 3,\n"
    "  \"authenticate\": false,\n"
    "  \"activeInvite\": false,\n"
    "  \"mediaStreams\": 8,\n"
    "  \"media\": {\n"
    "    \"port\": 17000\n"
    "  }\n"
    "}";

/* SIPCORE_COMMAND_SERVER_SET_ADMISSION。整份替换准入。口令不进事件和日志。
 * 现场 [server].password，以及启用的 [uac0]、[uac1]。这两路 uac 没有单独口令，省略 password。
 * {
 *   "server": {                              // 必填
 *     "password": "*******"                // 可省略。设备没写 password 时用它
 *   },
 *   "uacs": [                                // 必填。最多 64 条，deviceId 不可重复
 *     {
 *       "deviceId": "35080000001320000191",  // 必填
 *       "enable": true                       // 必填。false 不准入
 *                                            // password 可省略。空则用 server.password
 *     },
 *     {
 *       "deviceId": "35080000001320000010",  // 必填。与上一项字段相同
 *       "enable": true                       // 必填
 *     }
 *   ]
 * }
 * securityLevel、algorithm、keyVersion 可省略。库会保存，当前不参与准入。
 */
static const char *g_admissionJson =
    "{\n"
    "  \"server\": {\n"
    "    \"password\": \"*******\"\n"
    "  },\n"
    "  \"uacs\": [\n"
    "    {\n"
    "      \"deviceId\": \"35080000001320000191\",\n"
    "      \"enable\": true\n"
    "    },\n"
    "    {\n"
    "      \"deviceId\": \"35080000001320000010\",\n"
    "      \"enable\": true\n"
    "    }\n"
    "  ]\n"
    "}";

/* Client 的 sdSipCoreOpen。句柄已 Create、尚未打开。成功只表示这一轮已打开，不发 REGISTER。
 * 取值来自现场 [platform0]、[info]、启用的 [catalogItem0]、[catalogItem1]。
 * userAgent 不在配置里，写 sdSipCoreDemo。
 * NULL、空串、{} 都不行。打开后再发 CLIENT_REGISTER，json 为 NULL。完成看 CLIENT_REGISTER_STATE。
 * {
 *   "deviceId": "13020000001180000011",      // 必填。本级向上注册的编码
 *   "name": "sdSipCoreDemo",                 // 可省略。目录第一项名称，空则用 deviceId
 *   "manufacturer": "SDWL",                  // 可省略。目录第一项厂商
 *   "model": "sdSipCoreDemo",                // 可省略。目录第一项型号
 *   "password": "*******",                 // 可省略。向上注册的口令。库取走，不进事件
 *   "userAgent": "sdSipCoreDemo",            // 可省略
 *   "id": "platform0",                       // 必填。这一路 Client 的名字，事件里的 platformId
 *   "platform": {                            // 必填
 *     "id": "13020000002000000101",          // 必填。上级编码
 *     "ip": "192.168.4.40",                  // 必填。上级地址。空则库拒绝
 *     "port": 5060                           // 可省略，默认 5060
 *   },
 *   "local": {                               // 本例写明。省略 local.ip 时不指定本机地址，由系统按对端选一次
 *     "ip": "192.168.4.170",                 // 可省略。写出则绑定这个地址，报文也用它
 *     "port": 21234                          // 写了 ip 时必填。0 表示系统分配
 *   },
 *   "realm": "1302000000",                   // 可省略。省略时取 platform.id 前 10 位
 *   "expires": 3600,                         // 可省略，默认 3600
 *   "heartbeat": 60,                         // 可省略，默认 60
 *   "heartbeatRetry": 3,                     // 可省略，默认 3
 *   "routes": [                              // 可省略。没有通道时省略或 []
 *     {
 *       "channelId": "13020000001310000001", // 必填。上级点播和目录里的通道编码
 *       "deviceId": "35080000001320000191",  // 必填。下级注册编码
 *       "sourceChannelId": "35080000001320000191", // 可省略，默认等于 deviceId。向下 INVITE 的通道
 *       "name": "通道1"                      // 可省略。空则目录名称用 channelId
 *                                            // mode 不写。省略时库按 gateway 把 RTP 交给调用方
 *     },
 *     {
 *       "channelId": "13020000001310000002", // 必填。与上一项字段相同
 *       "deviceId": "35080000001320000010",  // 必填
 *       "sourceChannelId": "35080000001320000010", // 可省略，默认等于 deviceId
 *       "name": "通道2"                      // 可省略。mode 同样不写
 *     }
 *   ]
 * }
 * 路由项上的 manufacturer、model 可省略。没有时用本平台已保存的值。
 */
static const char *g_platformJson =
    "{\n"
    "  \"deviceId\": \"13020000001180000011\",\n"
    "  \"name\": \"sdSipCoreDemo\",\n"
    "  \"manufacturer\": \"SDWL\",\n"
    "  \"model\": \"sdSipCoreDemo\",\n"
    "  \"password\": \"*******\",\n"
    "  \"userAgent\": \"sdSipCoreDemo\",\n"
    "  \"id\": \"platform0\",\n"
    "  \"platform\": {\n"
    "    \"id\": \"13020000002000000101\",\n"
    "    \"ip\": \"192.168.4.40\",\n"
    "    \"port\": 5060\n"
    "  },\n"
    "  \"local\": {\n"
    "    \"ip\": \"192.168.4.170\",\n"
    "    \"port\": 21234\n"
    "  },\n"
    "  \"realm\": \"1302000000\",\n"
    "  \"expires\": 3600,\n"
    "  \"heartbeat\": 60,\n"
    "  \"heartbeatRetry\": 3,\n"
    "  \"routes\": [\n"
    "    {\n"
    "      \"channelId\": \"13020000001310000001\",\n"
    "      \"deviceId\": \"35080000001320000191\",\n"
      "      \"sourceChannelId\": \"35080000001320000191\",\n"
    "      \"name\": \"通道1\"\n"
    "    },\n"
    "    {\n"
    "      \"channelId\": \"13020000001310000002\",\n"
    "      \"deviceId\": \"35080000001320000010\",\n"
    "      \"sourceChannelId\": \"35080000001320000010\",\n"
    "      \"name\": \"通道2\"\n"
    "    }\n"
    "  ]\n"
    "}";

struct SDemoApp {
  HSIPCORE hServer;
  HSIPCORE hClient;
};

static struct SDemoApp g_app;
static volatile int g_stop;
/* 演示只记住最近一路已经接受的点播。收到 RTP 就交给这一路。 */
static uint64_t g_playId;

static void setupConsole(void) {
  osSetConsoleOutputUtf8();
}

static void onStop(void) {
  g_stop = 1;
}

static void waitStop(void) {
  while (g_stop == 0) sdSleepMs(200);
}

static const char *findText(const char *pJson, size_t length, const char *pNeedle) {
  size_t needleLen;
  const char *pLimit;
  if (pJson == NULL || pNeedle == NULL || length == 0) return NULL;
  needleLen = strlen(pNeedle);
  if (needleLen == 0 || needleLen > length) return NULL;
  pLimit = pJson + length - needleLen;
  while (pJson <= pLimit) {
    if (memcmp(pJson, pNeedle, needleLen) == 0) return pJson;
    pJson++;
  }
  return NULL;
}

static int copyJsonString(const char *pJson, size_t length, const char *pKey, char *pOut, int capacity) {
  char pattern[80];
  const char *pAt;
  const char *pEnd;
  int written;
  int used = 0;
  if (pOut == NULL || capacity <= 0) return 0;
  pOut[0] = '\0';
  written = snprintf(pattern, sizeof(pattern), "\"%s\":\"", pKey);
  if (written <= 0 || written >= (int)sizeof(pattern)) return 0;
  pAt = findText(pJson, length, pattern);
  if (pAt == NULL) return 0;
  pAt += written;
  pEnd = pJson + length;
  while (pAt < pEnd && *pAt != '"' && used + 1 < capacity) pOut[used++] = *pAt++;
  pOut[used] = '\0';
  return 1;
}

static int jsonNumber(const char *pJson, size_t length, const char *pKey, int *pValue) {
  char pattern[80];
  const char *pAt;
  const char *pEnd;
  int written;
  int value = 0;
  int any = 0;
  if (pValue == NULL) return 0;
  written = snprintf(pattern, sizeof(pattern), "\"%s\":", pKey);
  if (written <= 0 || written >= (int)sizeof(pattern)) return 0;
  pAt = findText(pJson, length, pattern);
  if (pAt == NULL) return 0;
  pAt += written;
  pEnd = pJson + length;
  if (pAt < pEnd && *pAt == '-') pAt++;
  while (pAt < pEnd && *pAt >= '0' && *pAt <= '9') {
    value = value * 10 + (*pAt - '0');
    pAt++;
    any = 1;
  }
  if (!any) return 0;
  *pValue = value;
  return 1;
}

static const char *eventName(size_t id) {
  if (id == SIPCORE_EVENT_SERVER_DEVICE) return "SERVER_DEVICE";
  if (id == SIPCORE_EVENT_SERVER_CATALOG) return "SERVER_CATALOG";
  if (id == SIPCORE_EVENT_STREAM_STATE) return "STREAM_STATE";
  if (id == SIPCORE_EVENT_CLIENT_REGISTER_STATE) return "CLIENT_REGISTER_STATE";
  if (id == SIPCORE_EVENT_CLIENT_LINK_STATE) return "CLIENT_LINK_STATE";
  if (id == SIPCORE_EVENT_CLIENT_CATALOG_UPDATED) return "CLIENT_CATALOG_UPDATED";
  if (id == SIPCORE_EVENT_PLAY_STATE) return "PLAY_STATE";
  return "UNKNOWN";
}

static const char *commandName(ESipCoreCommand command) {
  if (command == SIPCORE_COMMAND_SERVER_SET_ADMISSION) return "SERVER_SET_ADMISSION";
  if (command == SIPCORE_COMMAND_SERVER_OPEN_STREAM) return "SERVER_OPEN_STREAM";
  if (command == SIPCORE_COMMAND_CLIENT_REGISTER) return "CLIENT_REGISTER";
  return "UNKNOWN";
}

/* 库把 SERVER_DEVICE.regState 写成数字，不是 "registered" 这种字符串。 */
static const char *regStateName(int state) {
  if (state == 0) return "idle";
  if (state == 1) return "registering";
  if (state == 2) return "registered";
  if (state == 3) return "rejected";
  if (state == 4) return "expired";
  return "unknown";
}

static void printEvent(const char *pRole, size_t id, const char *pJson, size_t infoSize) {
  char deviceId[40];
  char state[40];
  char channelId[40];
  int regState = 0;
  int hasDevice;
  int hasState;
  int hasChannel;
  int hasReg;
  hasDevice = copyJsonString(pJson, infoSize, "deviceId", deviceId, (int)sizeof(deviceId));
  hasState = copyJsonString(pJson, infoSize, "state", state, (int)sizeof(state));
  hasChannel = copyJsonString(pJson, infoSize, "channelId", channelId, (int)sizeof(channelId));
  hasReg = jsonNumber(pJson, infoSize, "regState", &regState);
  printf("[回调] %s 事件 %s", pRole, eventName(id));
  if (hasDevice && deviceId[0] != '\0') printf(" deviceId=%s", deviceId);
  if (hasChannel && channelId[0] != '\0') printf(" channelId=%s", channelId);
  if (hasState && state[0] != '\0') printf(" state=%s", state);
  if (hasReg) printf(" regState=%d(%s)", regState, regStateName(regState));
  printf("\n%.*s\n", (int)infoSize, pJson != NULL ? pJson : "");
  fflush(stdout);
}

static int32_t sendCommand(HSIPCORE handle, const char *pRole, ESipCoreCommand command, const char *pJson, char *pResp,
                           int32_t respCap) {
  int32_t code;
  printf("[命令] %s 命令 %s\n%s\n", pRole, commandName(command), pJson != NULL ? pJson : "");
  fflush(stdout);
  if (pResp != NULL && respCap > 0) pResp[0] = '\0';
  code = sdSipCoreSendCommand(handle, command, pJson, pResp, respCap);
  if (code == SD_SIP_CORE_OK) {
    printf("[命令] %s 命令 %s 完成", pRole, commandName(command));
    if (pResp != NULL && pResp[0] != '\0') printf(" resp=%s", pResp);
    printf("\n");
  } else {
    fprintf(stderr, "[命令] %s 命令 %s 失败 %d %s\n", pRole, commandName(command), code, sdSipCoreErrorText(code));
  }
  fflush(stdout);
  return code;
}

/* 库把下级 RTP 交到这里。演示只提交给最近一路已接受的点播。 */
static void onRtp(size_t userData, size_t streamId, const struct SSipCoreMediaUnit *unit) {
  struct SDemoApp *pApp = (struct SDemoApp *)(uintptr_t)userData;
  (void)streamId;
  if (pApp == NULL || pApp->hClient == NULL || g_playId == 0 || unit == NULL) return;
  if (unit->unitType != SIPCORE_MEDIA_UNIT_RTP || unit->data == NULL) return;
  sdSipCoreSubmitMedia(pApp->hClient, g_playId, unit);
}

/* SIPCORE_COMMAND_SERVER_OPEN_STREAM。同一 deviceId + channelId 已有流时复用，不再发 INVITE。
 * channelId 用源通道，等于 route 的 sourceChannelId。现场这两路与 deviceId 相同。
 * {
 *   "deviceId": "35080000001320000191",      // 必填
 *   "channelId": "35080000001320000191"      // 必填
 * }
 * 成功时 respJson：
 * {
 *   "streamId": 1,                           // 库内流编号
 *   "state": "opening",                      // opening / sip_answered / rtp_flowing / failed / closed
 *   "refs": 1,
 *   "mediaIp": "192.168.10.170",             // Open 未写 media.ip 时等于 local.ip
 *   "mediaPort": 17000                       // 写进向下 INVITE 的收流端口
 * }
 * 回调里可以发命令，不能 Close / Destroy。事件 JSON 只在本次回调内有效。
 *
 * SERVER_DEVICE：event、deviceId、regState、expiresIn、contactIp、contactPort
 *   regState 是数字：0 idle、1 registering、2 registered、3 rejected、4 expired
 * SERVER_CATALOG：event、deviceId、body、bodySize。本示例不查目录
 * STREAM_STATE：event、streamId、deviceId、channelId、state、code、refs、mediaIp、mediaPort
 *   state 为 opening、sip_answered、rtp_flowing、failed、closed
 * PLAY_STATE：event、platformId、playId、channelId、state、mode、code、reason
 */
static int openRegisteredStream(struct SDemoApp *pApp, const char *pJson, size_t infoSize) {
  char deviceId[40];
  char json[160];
  char resp[512];
  int regState = 0;
  int index;
  int count;
  int32_t code;
  if (pApp == NULL || pApp->hServer == NULL) return 0;
  if (!copyJsonString(pJson, infoSize, "deviceId", deviceId, (int)sizeof(deviceId))) return 0;
  if (!jsonNumber(pJson, infoSize, "regState", &regState)) return 0;
  count = (int)(sizeof(g_pulls) / sizeof(g_pulls[0]));
  for (index = 0; index < count; index++) {
    struct SDemoPull *pPull = &g_pulls[index];
    if (strcmp(deviceId, pPull->pDeviceId) != 0) continue;
    if (regState != 2) {
      pPull->opened = 0;
      return 0;
    }
    if (pPull->opened) return 0;
    snprintf(json, sizeof(json), "{\n  \"deviceId\": \"%s\",\n  \"channelId\": \"%s\"\n}", pPull->pDeviceId, pPull->pChannelId);
    code = sendCommand(pApp->hServer, "Server", SIPCORE_COMMAND_SERVER_OPEN_STREAM, json, resp, (int32_t)sizeof(resp));
    if (code == SD_SIP_CORE_OK) pPull->opened = 1;
    return 0;
  }
  return 0;
}

static int onServerEvent(size_t userData, size_t id, const void *info, size_t infoSize) {
  struct SDemoApp *pApp = (struct SDemoApp *)(uintptr_t)userData;
  const char *pJson = (const char *)info;
  printEvent("Server", id, pJson, infoSize);
  switch (id) {
  case SIPCORE_EVENT_SERVER_DEVICE:
    return openRegisteredStream(pApp, pJson, infoSize);
  case SIPCORE_EVENT_SERVER_CATALOG:
    return 0;
  case SIPCORE_EVENT_STREAM_STATE:
    return 0;
  case SIPCORE_EVENT_PLAY_STATE:
    return 0;
  default:
    return 0;
  }
}

/* CLIENT_REGISTER_STATE：event、state、code、expiresIn、algorithm、sipStatus、reason
 *   state 为 registering、registered、rejected、expired、idle
 * CLIENT_LINK_STATE：event、state、registerState、code。state 为 online 或 offline
 * CLIENT_CATALOG_UPDATED：event、channelCount、code
 * PLAY_STATE：event、platformId、playId、channelId、state、mode、code、reason
 */
static int onClientEvent(size_t userData, size_t id, const void *info, size_t infoSize) {
  const char *pJson = (const char *)info;
  (void)userData;
  printEvent("Client", id, pJson, infoSize);
  switch (id) {
  case SIPCORE_EVENT_CLIENT_REGISTER_STATE:
    return 0;
  case SIPCORE_EVENT_CLIENT_LINK_STATE:
    return 0;
  case SIPCORE_EVENT_CLIENT_CATALOG_UPDATED:
    return 0;
  case SIPCORE_EVENT_PLAY_STATE: {
    char state[40];
    int playId = 0;
    if (!jsonNumber(pJson, infoSize, "playId", &playId) || playId <= 0) return 0;
    if (!copyJsonString(pJson, infoSize, "state", state, (int)sizeof(state))) return 0;
    if (strcmp(state, "accepted") == 0 || strcmp(state, "streaming") == 0) g_playId = (uint64_t)playId;
    else if (strcmp(state, "closed") == 0 || strcmp(state, "failed") == 0) g_playId = 0;
    return 0;
  }
  default:
    return 0;
  }
}

static int openClient(struct SDemoApp *pApp) {
  int32_t code;
  code = sdSipCoreCreate(&pApp->hClient, SIP_CORE_ROLE_CLIENT, onClientEvent, NULL, (size_t)(uintptr_t)pApp);
  if (code != SD_SIP_CORE_OK) {
    fprintf(stderr, "创建上级客户端失败 %d %s\n", code, sdSipCoreErrorText(code));
    return 0;
  }
  printf("[打开] Client Open\n%s\n", g_platformJson);
  fflush(stdout);
  code = sdSipCoreOpen(pApp->hClient, g_platformJson);
  if (code != SD_SIP_CORE_OK) {
    fprintf(stderr, "[打开] Client Open 失败 %d %s\n", code, sdSipCoreErrorText(code));
    sdSipCoreDestroy(&pApp->hClient);
    return 0;
  }
  printf("[打开] Client Open 完成\n");
  fflush(stdout);
  sendCommand(pApp->hClient, "Client", SIPCORE_COMMAND_CLIENT_REGISTER, NULL, NULL, 0);
  return 1;
}

static void shutdownCore(struct SDemoApp *pApp, int inited) {
  if (pApp->hClient != NULL) sdSipCoreDestroy(&pApp->hClient);
  if (pApp->hServer != NULL) sdSipCoreDestroy(&pApp->hServer);
  if (inited) sdSipCoreDeinit();
}

static void printUsage(const char *pArgv0) {
  const char *pName = "sdSipCoreDemo";
  if (pArgv0 != NULL && pArgv0[0] != '\0') pName = pArgv0;
  fprintf(stderr,
          "用法: %s [--server] [--client]\n"
          "  不加参数时 Server 和 Client 一起运行。\n"
          "  --server  只监听 10.168.1.210:5060，并下发准入\n"
          "  --client  只从 10.168.1.210:21234 向 10.168.1.210:15060 注册\n"
          "JSON 取自现场 sdSecureGateway.cfg。Ctrl+C 结束。\n",
          pName);
}

int main(int argc, char **argv) {
  int32_t code;
  int inited = 0;
  int enableServer = 0;
  int enableClient = 0;
  int sawRole = 0;
  int i;

  setupConsole();
  for (i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--server") == 0) {
      enableServer = 1;
      sawRole = 1;
    } else if (strcmp(argv[i], "--client") == 0) {
      enableClient = 1;
      sawRole = 1;
    } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      printUsage(argv[0]);
      return 0;
    } else {
      fprintf(stderr, "未知参数: %s\n", argv[i]);
      printUsage(argv[0]);
      return 1;
    }
  }
  if (!sawRole) {
    enableServer = 1;
    enableClient = 1;
  }

  sdInstallStopHandler(onStop);

  memset(&g_app, 0, sizeof(g_app));
  if (enableServer) printf("Server 监听 10.168.1.210:5060。下级注册后按源通道拉流。\n");
  if (enableClient) printf("Client 本机 10.168.1.210:21234，向上级 10.168.1.210:15060 注册。\n");
  printf("Ctrl+C 结束。\n");
  fflush(stdout);

  code = sdSipCoreInit(g_initJson);
  if (code != SD_SIP_CORE_OK) {
    fprintf(stderr, "初始化失败 %d %s\n", code, sdSipCoreErrorText(code));
    shutdownCore(&g_app, 0);
    return 1;
  }
  inited = 1;

  if (enableServer) {
    code = sdSipCoreCreate(&g_app.hServer, SIP_CORE_ROLE_SERVER, onServerEvent, onRtp, (size_t)(uintptr_t)&g_app);
    if (code != SD_SIP_CORE_OK) {
      fprintf(stderr, "创建下行服务失败 %d %s\n", code, sdSipCoreErrorText(code));
      shutdownCore(&g_app, inited);
      return 1;
    }
    code = sdSipCoreOpen(g_app.hServer, g_serverOpenJson);
    if (code != SD_SIP_CORE_OK) {
      fprintf(stderr, "监听失败 %d %s\n", code, sdSipCoreErrorText(code));
      shutdownCore(&g_app, inited);
      return 1;
    }
    code = sendCommand(g_app.hServer, "Server", SIPCORE_COMMAND_SERVER_SET_ADMISSION, g_admissionJson, NULL, 0);
    if (code != SD_SIP_CORE_OK) {
      shutdownCore(&g_app, inited);
      return 1;
    }
  }

  if (enableClient) {
    if (!openClient(&g_app) && !enableServer) {
      shutdownCore(&g_app, inited);
      return 1;
    }
  }

  waitStop();
  shutdownCore(&g_app, inited);
  printf("已退出\n");
  fflush(stdout);
  return 0;
}
