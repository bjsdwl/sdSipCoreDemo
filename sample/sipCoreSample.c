#include "sdSipCore.h"
#include "sd_os.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* SERVER_DEVICE 的 regState。 */
#define DEMO_REG_IDLE 0         /* 空闲 */
#define DEMO_REG_REGISTERING 1  /* 正在注册 */
#define DEMO_REG_REGISTERED 2   /* 已注册 */
#define DEMO_REG_REJECTED 3     /* 拒绝 */
#define DEMO_REG_EXPIRED 4      /* 超时离线 */

/* 调用顺序。只包含 sdSipCore.h。
 *
 *   Init
 *   Create Server → Open（已有 uacs 准入名单）→ UPSERT_UAC 追加 35080000001320000010
 *   Create Client → Open（发 REGISTER，routes 写入通道1）→ UPSERT_ROUTE 追加通道2
 *   SERVER_DEVICE 且 DEMO_REG_REGISTERED → QUERY_CATALOG
 *   SERVER_CATALOG 里有手填的源通道 → OPEN_STREAM
 *   Ctrl+C → Destroy → Deinit
 *
 * 默认从库里得到流后不经修改，原样返回给库（RTP）。收包只入队，另一线程 SubmitMedia。
 * --frame 时 Server Open 写 mediaKind=es，库交 FRAME。发送线程按 FRAME 交回。本路见到 I 帧之前丢掉 P 帧。
 * --dump 时 Client Open 写 dumpDir=logs/rtp。库把打包后的 RTP 存成 rtp-<通道编码>-<playId>-<时间>.bin。需要 --frame。
 */

/* 一路。一个上级通道、一台下级、一个源通道。 */
struct SDemoPull {
  const char *pCatalogChannelId;  /* 报给上级的通道。如 13020000001310000001 */
  const char *pDeviceId;          /* 下级设备号。如 35080000001320000191 */
  const char *pSourceChannelId;   /* 操作员手填的下级通道。编码类型位区分视频、音频。示例与设备号相同 */
  int         opened;             /* 1 表示已经拉流 */
  uint64_t    streamId;           /* 拉流编号。0 表示还没有 */
  uint64_t    playId;             /* 点播编号。0 表示还没有点播 */
  int         catalogSent;        /* 1 表示已向这台要目录。离线清掉 */
  int         seenKey;            /* --frame 时这一路是否已经交过 I 帧。点播结束清 0 */
};

/* 两台下级，每台一路。 */
static struct SDemoPull g_pulls[] = {
    {"13020000001310000001", "35080000001320000191", "35080000001320000191", 0, 0, 0, 0, 0},
    {"13020000001310000002", "35080000001320000010", "35080000001320000010", 0, 0, 0, 0, 0},
};

static osPthreadMutex g_pullLock;
static int g_pullLockReady;

/* 每路一条队列，下标与 g_pulls 相同。满了只丢这一路。 */
enum {
  demoRtpCap = 512,
  demoRtpBytes = 1600,
  demoFrameCap = 16,
  demoFrameBytes = 2 * 1024 * 1024,
  demoPullCount = (int)(sizeof(g_pulls) / sizeof(g_pulls[0]))
};

struct SDemoRtp {
  uint64_t playId;
  uint32_t length;
  uint8_t data[demoRtpBytes];
};

struct SDemoFrame {
  uint64_t playId;
  uint32_t length;
  uint32_t flags;
  ESipCoreCodec codec;
  uint8_t *data;
};

struct SDemoRtpLane {
  struct SDemoRtp slots[demoRtpCap];
  int readIndex;
  int writeIndex;
  int count;
};

struct SDemoFrameLane {
  struct SDemoFrame slots[demoFrameCap];
  int readIndex;
  int writeIndex;
  int count;
};

struct SDemoRtpQueue {
  struct SDemoRtpLane lanes[demoPullCount];
  struct SDemoFrameLane frameLanes[demoPullCount];
  int turn;
  int running;
  int started;
  osPthreadMutex lock;
  ssem_t ready;
  osPthread thread;
  HSIPCORE hClient;
};

static struct SDemoRtpQueue g_rtpQueue;
static int g_frameMode;
static int g_dumpMode;

static void freeFrameSlot(struct SDemoFrame *pSlot) {
  if (pSlot == NULL) return;
  free(pSlot->data);
  pSlot->data = NULL;
  pSlot->length = 0;
}

static int mediaQueued(void) {
  int index;
  int total = 0;
  for (index = 0; index < demoPullCount; index++) {
    total += g_frameMode ? g_rtpQueue.frameLanes[index].count : g_rtpQueue.lanes[index].count;
  }
  return total;
}

static void *sendRtpThread(void *arg) {
  (void)arg;
  for (;;) {
    struct SSipCoreMediaUnit unit;
    HSIPCORE hClient;
    int index;
    int lane;
    ssem_wait(&g_rtpQueue.ready);
    osThreadMutexLock(&g_rtpQueue.lock);
    if (!g_rtpQueue.running && mediaQueued() == 0) {
      osThreadMutexUnlock(&g_rtpQueue.lock);
      break;
    }
    lane = -1;
    for (index = 0; index < demoPullCount; index++) {
      int turn = g_rtpQueue.turn;
      g_rtpQueue.turn++;
      if (g_rtpQueue.turn >= demoPullCount) g_rtpQueue.turn = 0;
      if (g_frameMode) {
        if (g_rtpQueue.frameLanes[turn].count == 0) continue;
      } else if (g_rtpQueue.lanes[turn].count == 0) {
        continue;
      }
      lane = turn;
      break;
    }
    if (lane < 0) {
      osThreadMutexUnlock(&g_rtpQueue.lock);
      continue;
    }
    hClient = g_rtpQueue.hClient;
    memset(&unit, 0, sizeof(unit));
    if (g_frameMode) {
      struct SDemoFrameLane *pLane = &g_rtpQueue.frameLanes[lane];
      struct SDemoFrame packet = pLane->slots[pLane->readIndex];
      pLane->slots[pLane->readIndex].data = NULL;
      pLane->readIndex++;
      if (pLane->readIndex >= demoFrameCap) pLane->readIndex = 0;
      pLane->count--;
      osThreadMutexUnlock(&g_rtpQueue.lock);
      if (hClient != NULL && packet.data != NULL && packet.length > 0) {
        unit.unitType = SIPCORE_MEDIA_UNIT_FRAME;
        unit.codec = packet.codec;
        unit.flags = packet.flags;
        unit.data = packet.data;
        unit.dataSize = packet.length;
        sdSipCoreSubmitMedia(hClient, packet.playId, &unit);
      }
      freeFrameSlot(&packet);
      continue;
    }
    {
      struct SDemoRtpLane *pLane = &g_rtpQueue.lanes[lane];
      struct SDemoRtp packet = pLane->slots[pLane->readIndex];
      pLane->readIndex++;
      if (pLane->readIndex >= demoRtpCap) pLane->readIndex = 0;
      pLane->count--;
      osThreadMutexUnlock(&g_rtpQueue.lock);
      if (hClient == NULL || packet.length < 12) continue;
      unit.unitType = SIPCORE_MEDIA_UNIT_RTP;
      unit.data = packet.data;
      unit.dataSize = packet.length;
      sdSipCoreSubmitMedia(hClient, packet.playId, &unit);
    }
  }
  return NULL;
}

static int startRtpQueue(void) {
  memset(&g_rtpQueue, 0, sizeof(g_rtpQueue));
  if (osThreadMutexInit(&g_rtpQueue.lock, NULL) != 0) return 0;
  if (ssem_init(&g_rtpQueue.ready, 0, 0) != 0) {
    osThreadMutexDestroy(&g_rtpQueue.lock);
    return 0;
  }
  g_rtpQueue.running = 1;
  if (osThreadCreate(&g_rtpQueue.thread, NULL, sendRtpThread, NULL) != 0) {
    g_rtpQueue.running = 0;
    ssem_destroy(&g_rtpQueue.ready);
    osThreadMutexDestroy(&g_rtpQueue.lock);
    return 0;
  }
  g_rtpQueue.started = 1;
  return 1;
}

static void stopRtpQueue(void) {
  int index;
  if (!g_rtpQueue.started) return;
  osThreadMutexLock(&g_rtpQueue.lock);
  g_rtpQueue.running = 0;
  for (index = 0; index < demoPullCount; index++) {
    int slot;
    g_rtpQueue.lanes[index].count = 0;
    for (slot = 0; slot < demoFrameCap; slot++) freeFrameSlot(&g_rtpQueue.frameLanes[index].slots[slot]);
    g_rtpQueue.frameLanes[index].count = 0;
  }
  g_rtpQueue.hClient = NULL;
  osThreadMutexUnlock(&g_rtpQueue.lock);
  ssem_post(&g_rtpQueue.ready);
  osThreadJoin(g_rtpQueue.thread, NULL);
  g_rtpQueue.started = 0;
  ssem_destroy(&g_rtpQueue.ready);
  osThreadMutexDestroy(&g_rtpQueue.lock);
}

/* 按 streamId 找到这一路，并取出当前 playId。点播还没绑上时 playId 为 0。 */
static int findPullLane(size_t streamId, uint64_t *pPlayId, int *pSeenKey) {
  int index;
  if (pPlayId == NULL || !g_pullLockReady) return -1;
  *pPlayId = 0;
  if (pSeenKey != NULL) *pSeenKey = 0;
  osThreadMutexLock(&g_pullLock);
  for (index = 0; index < demoPullCount; index++) {
    if (g_pulls[index].streamId != (uint64_t)streamId) continue;
    *pPlayId = g_pulls[index].playId;
    if (pSeenKey != NULL) *pSeenKey = g_pulls[index].seenKey;
    osThreadMutexUnlock(&g_pullLock);
    return index;
  }
  osThreadMutexUnlock(&g_pullLock);
  return -1;
}

/* 按 streamId 拷进对应队列。这一路满了就丢。 */
static void enqueueRtp(size_t streamId, const struct SSipCoreMediaUnit *unit) {
  struct SDemoRtpLane *pLane;
  struct SDemoRtp *pSlot;
  uint64_t playId = 0;
  int lane;
  if (unit == NULL || unit->data == NULL || !g_rtpQueue.started) return;
  if (unit->unitType != SIPCORE_MEDIA_UNIT_RTP || unit->dataSize < 12 || unit->dataSize > demoRtpBytes) return;
  lane = findPullLane(streamId, &playId, NULL);
  if (playId == 0 || lane < 0) return;
  osThreadMutexLock(&g_rtpQueue.lock);
  pLane = &g_rtpQueue.lanes[lane];
  if (!g_rtpQueue.running || pLane->count >= demoRtpCap) {
    osThreadMutexUnlock(&g_rtpQueue.lock);
    return;
  }
  pSlot = &pLane->slots[pLane->writeIndex];
  pSlot->playId = playId;
  pSlot->length = unit->dataSize;
  memcpy(pSlot->data, unit->data, unit->dataSize);
  pLane->writeIndex++;
  if (pLane->writeIndex >= demoRtpCap) pLane->writeIndex = 0;
  pLane->count++;
  osThreadMutexUnlock(&g_rtpQueue.lock);
  ssem_post(&g_rtpQueue.ready);
}

/* --frame：拷 FRAME。点播未绑定，或本路还没见到 I 帧时丢掉 P 帧。 */
static void enqueueFrame(size_t streamId, const struct SSipCoreMediaUnit *unit) {
  struct SDemoFrameLane *pLane;
  struct SDemoFrame *pSlot;
  uint64_t playId = 0;
  uint8_t *pCopy;
  int seenKey = 0;
  int lane;
  int keyFrame;
  if (unit == NULL || unit->data == NULL || !g_rtpQueue.started) return;
  if (unit->unitType != SIPCORE_MEDIA_UNIT_FRAME || unit->dataSize == 0 || unit->dataSize > demoFrameBytes) return;
  if (unit->codec != SIPCORE_CODEC_H264 && unit->codec != SIPCORE_CODEC_H265 &&
      unit->codec != SIPCORE_CODEC_SVAC2 && unit->codec != SIPCORE_CODEC_SVAC3) {
    return;
  }
  lane = findPullLane(streamId, &playId, &seenKey);
  if (playId == 0 || lane < 0) return;
  keyFrame = (unit->flags & SIPCORE_MEDIA_FLAG_KEYFRAME) != 0;
  if (!seenKey && !keyFrame) return;
  pCopy = (uint8_t *)malloc(unit->dataSize);
  if (pCopy == NULL) return;
  memcpy(pCopy, unit->data, unit->dataSize);
  osThreadMutexLock(&g_rtpQueue.lock);
  pLane = &g_rtpQueue.frameLanes[lane];
  if (!g_rtpQueue.running || pLane->count >= demoFrameCap) {
    osThreadMutexUnlock(&g_rtpQueue.lock);
    free(pCopy);
    return;
  }
  pSlot = &pLane->slots[pLane->writeIndex];
  freeFrameSlot(pSlot);
  pSlot->playId = playId;
  pSlot->length = unit->dataSize;
  pSlot->flags = unit->flags;
  pSlot->codec = unit->codec;
  pSlot->data = pCopy;
  pLane->writeIndex++;
  if (pLane->writeIndex >= demoFrameCap) pLane->writeIndex = 0;
  pLane->count++;
  osThreadMutexUnlock(&g_rtpQueue.lock);
  if (keyFrame && g_pullLockReady) {
    osThreadMutexLock(&g_pullLock);
    if (g_pulls[lane].streamId == (uint64_t)streamId) g_pulls[lane].seenKey = 1;
    osThreadMutexUnlock(&g_pullLock);
  }
  ssem_post(&g_rtpQueue.ready);
}

/* Init。{} 可以。
 * {
 *   "log": {               // 可省略
 *     "level": "info",     // 可省略。fatal / error / warn / info / debug / trace / dump。默认 info
 *     "file": true         // 可省略。默认 true，写 logs/。false 只打到控制台，不写 logs/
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

/* Server Open。现场 [server]、[uac0]。[uac1] 打开后追加。
 * {
 *   "serverId": "35080000002000000001", // 必填。本级编码
 *   "realm": "3508000000",              // 必填。Digest 域
 *   "local": {                          // 必填
 *     "ip": "192.168.10.35",            // 必填。监听地址
 *     "port": 5060                      // 必填。1～65535
 *   },
 *   "transport": "udp",                 // 库不读，固定 UDP
 *   "expires": 3600,                    // 可省略。默认 3600。1～604800 秒
 *   "heartbeat": 60,                    // 可省略。默认 60。1～86400 秒
 *   "heartbeatRetry": 3,                // 可省略。默认 3。1～30
 *   "authenticate": true,               // 可省略。默认 false
 *   "password": "12345678a",            // 可省略。默认 sdwl@2018
 *   "uacs": [                           // 可省略。准入名单。没有下级就不写。最多 64 条
 *     {
 *       "deviceId": "35080000001320000191", // 必填
 *       "enable": true                      // 必填。false 不准入
 *     }
 *   ]
 * }
 * 设备 password 空则用上面的 password。securityLevel、algorithm、keyVersion 可省略。
 */
static const char *g_serverOpenJson =
    "{\n"
    "  \"serverId\": \"35080000002000000001\",\n"
    "  \"realm\": \"3508000000\",\n"
    "  \"local\": {\n"
    "    \"ip\": \"192.168.10.35\",\n"
    "    \"port\": 5060\n"
    "  },\n"
    "  \"transport\": \"udp\",\n"
    "  \"expires\": 3600,\n"
    "  \"heartbeat\": 60,\n"
    "  \"heartbeatRetry\": 3,\n"
    "  \"authenticate\": true,\n"
    "  \"password\": \"12345678a\",\n"
    "  \"uacs\": [\n"
    "    {\n"
    "      \"deviceId\": \"35080000001320000191\",\n"
    "      \"enable\": true\n"
    "    }\n"
    "  ]\n"
    "}";

/* --frame 时 Server Open。其余字段与 g_serverOpenJson 相同，只多 mediaKind=es。 */
static const char *g_serverOpenEsJson =
    "{\n"
    "  \"serverId\": \"35080000002000000001\",\n"
    "  \"realm\": \"3508000000\",\n"
    "  \"local\": {\n"
    "    \"ip\": \"192.168.10.35\",\n"
    "    \"port\": 5060\n"
    "  },\n"
    "  \"transport\": \"udp\",\n"
    "  \"expires\": 3600,\n"
    "  \"heartbeat\": 60,\n"
    "  \"heartbeatRetry\": 3,\n"
    "  \"authenticate\": true,\n"
    "  \"password\": \"12345678a\",\n"
    "  \"mediaKind\": \"es\",\n"
    "  \"uacs\": [\n"
    "    {\n"
    "      \"deviceId\": \"35080000001320000191\",\n"
    "      \"enable\": true\n"
    "    }\n"
    "  ]\n"
    "}";

/* UPSERT_UAC。打开后按 deviceId 追加准入名单，不删已有设备。
 * {
 *   "uacs": [                               // 必填。准入名单。最多 64 条
 *     {
 *       "deviceId": "35080000001320000010", // 必填
 *       "enable": true                      // 可省略。默认 true
 *     }
 *   ]
 * }
 */
static const char *g_serverUpsertUacJson =
    "{\n"
    "  \"uacs\": [\n"
    "    {\n"
    "      \"deviceId\": \"35080000001320000010\",\n"
    "      \"enable\": true\n"
    "    }\n"
    "  ]\n"
    "}";

/* Client Open。打开成功后发 REGISTER。routes 在打开时写入。通道2 打开后用 UPSERT_ROUTE 追加。
 * {
 *   "deviceId": "13020000001180000011", // 必填。本级编码
 *   "name": "sdSipCoreDemo",            // 可省略。空则用 deviceId
 *   "manufacturer": "SDWL",             // 可省略
 *   "model": "sdSipCoreDemo",           // 可省略
 *   "password": "12345678a",            // 可省略。空口令。
 *   "userAgent": "sdSipCoreDemo",       // 可省略。默认 sdsipsignal
 *   "id": "platform0",                  // 必填。事件里的 platformId
 *   "platform": {                       // 必填
 *     "id": "13020000002000000101",     // 必填。上级编码
 *     "ip": "192.168.14.40",            // 必填。空则拒绝
 *     "port": 5060                      // 可省略。默认 5060。1～65535
 *   },
 *   "local": {                          // 可写可不写，由调用方决定。省略时系统只按路由选一次，多网卡、同网卡多地址或默认路由不在上级网段时可能选错，端口是临时的，之后不再重选
 *     "ip": "192.168.14.35",            // 写出则绑定，报文也用它
 *     "port": 21234                     // 写了 ip 则必填。0～65535，0 为系统分配
 *   },
 *   "realm": "1302000000",              // 可省略。默认 platform.id 前 10 位
 *   "expires": 3600,                    // 可省略。默认 3600。1～604800 秒
 *   "heartbeat": 60,                    // 可省略。默认 60。1～86400 秒
 *   "heartbeatRetry": 3,                // 可省略。默认 3。1～30
 *   "dumpDir": "logs/rtp",              // 可省略。空则不存盘。相对路径相对可执行文件目录。FRAME 打包 RTP 写成 rtp-<通道编码>-<playId>-<时间>.bin
 *   "routes": [                         // 可省略。点播映射，打开时写入。最多 63 条。没有通道则省略或 []
 *     {
 *       "channelId": "13020000001310000001", // 必填。上级通道
 *       "deviceId": "35080000001320000191",  // 必填。下级编码
 *       "sourceChannelId": "35080000001320000191", // 可省略。默认 deviceId
 *       "name": "通道1"                   // 可省略。空则用 channelId
 *     }
 *   ]
 * }
 * 点播映射没写 manufacturer、model 时，报给上级的目录用本级 Open 的 SDWL、sdSipCoreDemo。这一路写了就用自己的。
 */
static const char *g_clientOpenJson =
    "{\n"
    "  \"deviceId\": \"13020000001180000011\",\n"
    "  \"name\": \"sdSipCoreDemo\",\n"
    "  \"manufacturer\": \"SDWL\",\n"
    "  \"model\": \"sdSipCoreDemo\",\n"
    "  \"password\": \"12345678a\",\n"
    "  \"userAgent\": \"sdSipCoreDemo\",\n"
    "  \"id\": \"platform0\",\n"
    "  \"platform\": {\n"
    "    \"id\": \"13020000002000000101\",\n"
    "    \"ip\": \"192.168.14.40\",\n"
    "    \"port\": 5060\n"
    "  },\n"
    "  \"local\": {\n"
    "    \"ip\": \"192.168.14.35\",\n"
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
    "    }\n"
    "  ]\n"
    "}";

/* --dump 时 Client Open。其余字段与 g_clientOpenJson 相同，只多 dumpDir=logs/rtp。
 * 相对路径相对可执行文件目录。库把 FRAME 打成的 RTP 存成 rtp-<通道编码>-<playId>-<时间>.bin。
 */
static const char *g_clientOpenFrameJson =
    "{\n"
    "  \"deviceId\": \"13020000001180000011\",\n"
    "  \"name\": \"sdSipCoreDemo\",\n"
    "  \"manufacturer\": \"SDWL\",\n"
    "  \"model\": \"sdSipCoreDemo\",\n"
    "  \"password\": \"12345678a\",\n"
    "  \"userAgent\": \"sdSipCoreDemo\",\n"
    "  \"id\": \"platform0\",\n"
    "  \"platform\": {\n"
    "    \"id\": \"13020000002000000101\",\n"
    "    \"ip\": \"192.168.14.40\",\n"
    "    \"port\": 5060\n"
    "  },\n"
    "  \"local\": {\n"
    "    \"ip\": \"192.168.14.35\",\n"
    "    \"port\": 21234\n"
    "  },\n"
    "  \"realm\": \"1302000000\",\n"
    "  \"expires\": 3600,\n"
    "  \"heartbeat\": 60,\n"
    "  \"heartbeatRetry\": 3,\n"
    "  \"dumpDir\": \"logs/rtp\",\n"
    "  \"routes\": [\n"
    "    {\n"
    "      \"channelId\": \"13020000001310000001\",\n"
    "      \"deviceId\": \"35080000001320000191\",\n"
    "      \"sourceChannelId\": \"35080000001320000191\",\n"
    "      \"name\": \"通道1\"\n"
    "    }\n"
    "  ]\n"
    "}";

/* UPSERT_ROUTE。打开后按 channelId 追加或替换点播映射，其它通道不动。
 * {
 *   "routes": [                              // 必填。点播映射
 *     {
 *       "channelId": "13020000001310000002", // 必填。上级通道
 *       "deviceId": "35080000001320000010",  // 必填。下级编码
 *       "sourceChannelId": "35080000001320000010", // 可省略。默认 deviceId
 *       "name": "通道2"                      // 可省略。空则用 channelId
 *     }
 *   ]
 * }
 */
static const char *g_clientUpsertRouteJson =
    "{\n"
    "  \"routes\": [\n"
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

static int jsonUint64(const char *pJson, size_t length, const char *pKey, uint64_t *pValue) {
  char pattern[80];
  const char *pAt;
  const char *pEnd;
  int written;
  uint64_t value = 0;
  int any = 0;
  if (pValue == NULL) return 0;
  written = snprintf(pattern, sizeof(pattern), "\"%s\":", pKey);
  if (written <= 0 || written >= (int)sizeof(pattern)) return 0;
  pAt = findText(pJson, length, pattern);
  if (pAt == NULL) return 0;
  pAt += written;
  pEnd = pJson + length;
  while (pAt < pEnd && (*pAt == ' ' || *pAt == '\t')) pAt++;
  while (pAt < pEnd && *pAt >= '0' && *pAt <= '9') {
    value = value * 10u + (uint64_t)(*pAt - '0');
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
  if (command == SIPCORE_CMD_SERVER_SET_ADMISSION) return "SERVER_SET_ADMISSION";
  if (command == SIPCORE_CMD_SERVER_UPSERT_UAC) return "SERVER_UPSERT_UAC";
  if (command == SIPCORE_CMD_SERVER_QUERY_CATALOG) return "SERVER_QUERY_CATALOG";
  if (command == SIPCORE_CMD_SERVER_OPEN_STREAM) return "SERVER_OPEN_STREAM";
  if (command == SIPCORE_CMD_CLIENT_UPSERT_ROUTE) return "CLIENT_UPSERT_ROUTE";
  return "UNKNOWN";
}

static const char *regStateName(int state) {
  if (state == DEMO_REG_IDLE) return "idle";
  if (state == DEMO_REG_REGISTERING) return "registering";
  if (state == DEMO_REG_REGISTERED) return "registered";
  if (state == DEMO_REG_REJECTED) return "rejected";
  if (state == DEMO_REG_EXPIRED) return "expired";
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

/* 收流回调。unit->data 只在这次回调内有效，马上拷走。
 * 默认交 RTP，原样 SubmitMedia。--frame 时库交 FRAME，再按 FRAME 交回。
 */
static void onStream(size_t userData, size_t streamId, const struct SSipCoreMediaUnit *unit) {
  (void)userData;
  if (g_frameMode) enqueueFrame(streamId, unit);
  else enqueueRtp(streamId, unit);
}

/* pJson 是 SIPCORE_EVENT_SERVER_DEVICE，只在本次回调内有效。
 * {
 *   "event": "SERVER_DEVICE",
 *   "deviceId": "35080000001320000191", // 下级编码。本函数用它对照 g_pulls
 *   "regState": 2,                      // 0 空闲，1 正在注册，2 已注册，3 拒绝，4 超时离线
 *   "expiresIn": 3600,                  // 注册有效秒数。本函数不读
 *   "contactIp": "192.168.10.20",       // 下级 Contact 地址。本函数不读
 *   "contactPort": 5060                 // 下级 Contact 端口。本函数不读
 * }
 * regState 为 2 才发 QUERY_CATALOG，JSON 只有 deviceId。其它状态清掉这一路已记下的拉流。
 * SERVER_CATALOG.body 是下级上传的目录原文。只在 DeviceList 里有手填的源通道时才拉流。
 * 程序不从目录里挑视频或音频。
 * OPEN_STREAM 应答。新流：
 * {
 *   "streamId": 65537,               // 拉流编号
 *   "state": "opening",              // 新流固定 opening。复用时是当前状态
 *   "refs": 1,                       // 新流为 1。复用时是当前引用
 *   "mediaIp": "192.168.10.35",      // 收流地址。没写 media.ip 时用 local.ip
 *   "mediaPort": 17000               // 实际绑到的端口。没写 media.port 时从 17000 起
 * }
 * STREAM_STATE.state：opening、sip_answered、rtp_flowing、failed、closed。
 */
static int queryRegisteredCatalog(struct SDemoApp *pApp, const char *pJson, size_t infoSize) {
  char deviceId[40];
  char json[160];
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
    if (regState != DEMO_REG_REGISTERED) {
      if (g_pullLockReady) osThreadMutexLock(&g_pullLock);
      pPull->opened = 0;
      pPull->streamId = 0;
      pPull->playId = 0;
      pPull->catalogSent = 0;
      pPull->seenKey = 0;
      if (g_pullLockReady) osThreadMutexUnlock(&g_pullLock);
      return 0;
    }
    if (pPull->opened || pPull->catalogSent) return 0;
    /* 默认按设备号直接拉流，channelId 省略时等于 deviceId。现不使用，先查目录。
    snprintf(json, sizeof(json), "{\n  \"deviceId\": \"%s\",\n  \"channelId\": \"%s\"\n}", pPull->pDeviceId,
             pPull->pSourceChannelId);
    code = sendCommand(pApp->hServer, "Server", SIPCORE_CMD_SERVER_OPEN_STREAM, json, resp, (int32_t)sizeof(resp));
    */
    snprintf(json, sizeof(json), "{\n  \"deviceId\": \"%s\"\n}", pPull->pDeviceId);
    code = sendCommand(pApp->hServer, "Server", SIPCORE_CMD_SERVER_QUERY_CATALOG, json, NULL, 0);
    if (code == SD_SIP_CORE_OK) {
      if (g_pullLockReady) osThreadMutexLock(&g_pullLock);
      pPull->catalogSent = 1;
      if (g_pullLockReady) osThreadMutexUnlock(&g_pullLock);
    }
    return 0;
  }
  return 0;
}

/* DeviceList 里是否有操作员手填的这一路。 */
static int catalogListsChannel(const char *pJson, size_t length, const char *pChannelId) {
  const char *pList;
  const char *pEndList;
  const char *pAt;
  if (pChannelId == NULL || pChannelId[0] == '\0') return 0;
  pList = findText(pJson, length, "<DeviceList");
  if (pList == NULL) return 0;
  pEndList = findText(pList, (size_t)((pJson + length) - pList), "</DeviceList>");
  if (pEndList == NULL) pEndList = pJson + length;
  pAt = pList;
  while (pAt < pEndList) {
    const char *pTag;
    const char *pClose;
    char id[40];
    int size;
    pTag = findText(pAt, (size_t)(pEndList - pAt), "<DeviceID>");
    if (pTag == NULL || pTag >= pEndList) break;
    pTag += (int)strlen("<DeviceID>");
    pClose = findText(pTag, (size_t)(pEndList - pTag), "</DeviceID>");
    if (pClose == NULL || pClose > pEndList) break;
    size = (int)(pClose - pTag);
    if (size <= 0 || size >= (int)sizeof(id)) {
      pAt = pClose + 11;
      continue;
    }
    memcpy(id, pTag, (size_t)size);
    id[size] = '\0';
    if (strcmp(id, pChannelId) == 0) return 1;
    pAt = pClose + 11;
  }
  return 0;
}

/* SERVER_CATALOG。QUERY_CATALOG 回来的目录。JSON 只在本次回调内有效。
 * {
 *   "event": "SERVER_CATALOG",
 *   "deviceId": "35080000001320000191", // 被查的下级
 *   "body": "<Response><CmdType>Catalog</CmdType><DeviceID>35080000001320000191</DeviceID><SumNum>1</SumNum><DeviceList Num=\"1\"><Item><DeviceID>35080000001320000191</DeviceID><Status>ON</Status></Item></DeviceList></Response>",
 *   "bodySize": 212                     // 上面这条 body 的字节数，不含结尾 NUL。超过 8192 截断
 * }
 * 拉流用手填的源通道，且这一路必须出现在 DeviceList 里。
 */
static int openCatalogStream(struct SDemoApp *pApp, const char *pJson, size_t infoSize) {
  char deviceId[40];
  char json[160];
  char resp[512];
  int index;
  int count;
  int32_t code;
  if (pApp == NULL || pApp->hServer == NULL) return 0;
  if (!copyJsonString(pJson, infoSize, "deviceId", deviceId, (int)sizeof(deviceId))) return 0;
  count = (int)(sizeof(g_pulls) / sizeof(g_pulls[0]));
  for (index = 0; index < count; index++) {
    struct SDemoPull *pPull = &g_pulls[index];
    uint64_t streamId = 0;
    if (strcmp(deviceId, pPull->pDeviceId) != 0) continue;
    if (!pPull->catalogSent || pPull->opened) return 0;
    if (!catalogListsChannel(pJson, infoSize, pPull->pSourceChannelId)) {
      printf("[目录] %s 未上传通道 %s，不拉流\n", deviceId, pPull->pSourceChannelId);
      fflush(stdout);
      return 0;
    }
    /* OPEN_STREAM。只写 deviceId 时 channelId 等于 deviceId。源通道与设备号不同时用下面这句。
    snprintf(json, sizeof(json), "{\n  \"deviceId\": \"%s\",\n  \"channelId\": \"%s\"\n}", pPull->pDeviceId,
             pPull->pSourceChannelId);
    */
    snprintf(json, sizeof(json), "{\n  \"deviceId\": \"%s\"\n}", pPull->pDeviceId);
    code = sendCommand(pApp->hServer, "Server", SIPCORE_CMD_SERVER_OPEN_STREAM, json, resp, (int32_t)sizeof(resp));
    if (code == SD_SIP_CORE_OK && jsonUint64(resp, strlen(resp), "streamId", &streamId) && streamId != 0) {
      if (g_pullLockReady) osThreadMutexLock(&g_pullLock);
      pPull->opened = 1;
      pPull->streamId = streamId;
      if (g_pullLockReady) osThreadMutexUnlock(&g_pullLock);
    }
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
    return queryRegisteredCatalog(pApp, pJson, infoSize);
  case SIPCORE_EVENT_SERVER_CATALOG:
    return openCatalogStream(pApp, pJson, infoSize);
  case SIPCORE_EVENT_STREAM_STATE:
    return 0;
  case SIPCORE_EVENT_PLAY_STATE:
    return 0;
  default:
    return 0;
  }
}

/* CLIENT_REGISTER_STATE。Open 发出 REGISTER 之后到这里。JSON 只在本次回调内有效。
 * {
 *   "event": "CLIENT_REGISTER_STATE",
 *   "state": "rejected",  // registering、registered、rejected、expired、idle
 *   "code": 8602,         // 0 为成功。其余交给 sdSipCoreErrorText
 *   "expiresIn": 0,       // registered 时为有效秒数
 *   "algorithm": "",
 *   "sipStatus": 403,     // 上级状态码。超时或没有应答时为 0
 *   "reason": "Forbidden" // 上级原因短语。没有则为空串
 * }
 * registered 表示上连成功。rejected、expired 表示这次没连上或已经掉线。
 * 库默认约 60 秒后再发 REGISTER。要立刻再注册，在失败分支调用
 * sdSipCoreSendCommand(hClient, SIPCORE_CMD_CLIENT_REGISTER, NULL, NULL, 0)。
 */
static int noteClientRegister(const char *pJson, size_t infoSize) {
  char state[40];
  char reason[128];
  int code = 0;
  int sipStatus = 0;
  int expiresIn = 0;
  if (!copyJsonString(pJson, infoSize, "state", state, (int)sizeof(state))) return 0;
  jsonNumber(pJson, infoSize, "code", &code);
  jsonNumber(pJson, infoSize, "sipStatus", &sipStatus);
  jsonNumber(pJson, infoSize, "expiresIn", &expiresIn);
  if (!copyJsonString(pJson, infoSize, "reason", reason, (int)sizeof(reason))) reason[0] = '\0';
  if (strcmp(state, "registered") == 0) {
    printf("[注册] 上连成功，有效 %d 秒\n", expiresIn);
    fflush(stdout);
    return 0;
  }
  if (strcmp(state, "rejected") == 0 || strcmp(state, "expired") == 0) {
    printf("[注册] 上连失败 state=%s code=%d %s sip=%d %s\n", state, code, sdSipCoreErrorText(code), sipStatus, reason);
    fflush(stdout);
    return 0;
  }
  if (strcmp(state, "registering") == 0) {
    printf("[注册] 正在向上级注册\n");
    fflush(stdout);
  }
  return 0;
}

/* LINK_STATE.state：online、offline。CATALOG_UPDATED 带 channelCount、code。 */
static int onClientEvent(size_t userData, size_t id, const void *info, size_t infoSize) {
  const char *pJson = (const char *)info;
  (void)userData;
  printEvent("Client", id, pJson, infoSize);
  switch (id) {
  case SIPCORE_EVENT_CLIENT_REGISTER_STATE:
    return noteClientRegister(pJson, infoSize);
  case SIPCORE_EVENT_CLIENT_LINK_STATE:
    return 0;
  case SIPCORE_EVENT_CLIENT_CATALOG_UPDATED:
    return 0;
  case SIPCORE_EVENT_PLAY_STATE: {
    /* PLAY_STATE。JSON 只在本次回调内有效。
     * {
     *   "event": "PLAY_STATE",
     *   "platformId": "platform0",           // Open 的 id
     *   "playId": 65537,                     // 算法同 streamId。第一路 65537，第二路 65538
     *   "channelId": "13020000001310000001", // 上级通道，对 pCatalogChannelId
     *   "state": "accepted",                 // 状态；见下方说明
     *   "code": 200,                         // accepted 为 200。失败可为 480。其余多为 0
     *   "reason": "",                        // 失败原因。空串也会写出
     * }
     * state 的完整取值和含义：
     *   incoming：收到播放请求，尚未开始处理。
     *   preparing：正在准备播放资源或建立连接。
     *   accepted：播放请求已被接受，通常 code 为 200；尚未表示媒体流已开始。
     *   streaming：媒体流已开始传输。
     *   closed：播放已正常关闭。
     *   failed：播放失败。
     * accepted、streaming 记下 playId。closed、failed 清掉。
     */
    char state[40];
    char channelId[40];
    uint64_t playId = 0;
    int index;
    int count;
    int bind;
    if (!jsonUint64(pJson, infoSize, "playId", &playId) || playId == 0) return 0;
    if (!copyJsonString(pJson, infoSize, "state", state, (int)sizeof(state))) return 0;
    if (!copyJsonString(pJson, infoSize, "channelId", channelId, (int)sizeof(channelId))) return 0;
    bind = strcmp(state, "accepted") == 0 || strcmp(state, "streaming") == 0;
    if (!bind && strcmp(state, "closed") != 0 && strcmp(state, "failed") != 0) return 0;
    if (!g_pullLockReady) return 0;
    osThreadMutexLock(&g_pullLock);
    count = (int)(sizeof(g_pulls) / sizeof(g_pulls[0]));
    for (index = 0; index < count; index++) {
      struct SDemoPull *pPull = &g_pulls[index];
      if (bind) {
        if (strcmp(channelId, pPull->pCatalogChannelId) != 0) continue;
        if (pPull->playId != playId) pPull->seenKey = 0;
        pPull->playId = playId;
        break;
      }
      if (pPull->playId == playId) {
        pPull->playId = 0;
        pPull->seenKey = 0;
        break;
      }
    }
    osThreadMutexUnlock(&g_pullLock);
    return 0;
  }
  default:
    return 0;
  }
}

static int openClient(struct SDemoApp *pApp) {
  int32_t code;
  const char *pOpenJson = g_dumpMode ? g_clientOpenFrameJson : g_clientOpenJson;
  code = sdSipCoreCreate(&pApp->hClient, SIP_CORE_ROLE_CLIENT, onClientEvent, NULL, (size_t)(uintptr_t)pApp);
  if (code != SD_SIP_CORE_OK) {
    fprintf(stderr, "创建上级客户端失败 %d %s\n", code, sdSipCoreErrorText(code));
    return 0;
  }
  if (g_rtpQueue.started) {
    osThreadMutexLock(&g_rtpQueue.lock);
    g_rtpQueue.hClient = pApp->hClient;
    osThreadMutexUnlock(&g_rtpQueue.lock);
  }
  printf("[打开] Client Open\n%s\n", pOpenJson);
  fflush(stdout);
  code = sdSipCoreOpen(pApp->hClient, pOpenJson);
  if (code != SD_SIP_CORE_OK) {
    fprintf(stderr, "[打开] Client Open 失败 %d %s\n", code, sdSipCoreErrorText(code));
    if (g_rtpQueue.started) {
      osThreadMutexLock(&g_rtpQueue.lock);
      g_rtpQueue.hClient = NULL;
      osThreadMutexUnlock(&g_rtpQueue.lock);
    }
    sdSipCoreDestroy(&pApp->hClient);
    return 0;
  }
  printf("[打开] Client Open 完成\n");
  fflush(stdout);
  code = sendCommand(pApp->hClient, "Client", SIPCORE_CMD_CLIENT_UPSERT_ROUTE, g_clientUpsertRouteJson, NULL, 0);
  return code == SD_SIP_CORE_OK;
}

static void shutdownCore(struct SDemoApp *pApp, int inited) {
  stopRtpQueue();
  if (pApp->hClient != NULL) sdSipCoreDestroy(&pApp->hClient);
  if (pApp->hServer != NULL) sdSipCoreDestroy(&pApp->hServer);
  if (inited) sdSipCoreDeinit();
  if (g_pullLockReady) {
    osThreadMutexDestroy(&g_pullLock);
    g_pullLockReady = 0;
  }
}

static void printUsage(const char *pArgv0) {
  const char *pName = "sdSipCoreDemo";
  if (pArgv0 != NULL && pArgv0[0] != '\0') pName = pArgv0;
  fprintf(stderr,
          "用法: %s [--server] [--client] [--frame] [--dump]\n"
          "  不加参数时 Server 和 Client 一起运行。\n"
          "  --server  只监听 192.168.10.35:5060。Open 带上一台，再追加 35080000001320000010\n"
          "  --client  只从 192.168.14.35:21234 向 192.168.14.40:5060 注册\n"
          "  --frame   Server 收 FRAME，点播后按 FRAME 交回。需要 Server 和 Client\n"
          "  --dump    Client 把打包 RTP 存到 logs/rtp。需要 --frame\n"
          "JSON 写在本文件的常量里。Ctrl+C 结束。\n",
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
    } else if (strcmp(argv[i], "--frame") == 0) {
      g_frameMode = 1;
    } else if (strcmp(argv[i], "--dump") == 0) {
      g_dumpMode = 1;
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
  if (g_frameMode && (!enableClient || !enableServer)) {
    fprintf(stderr, "--frame 需要 Server 和 Client。\n");
    printUsage(argv[0]);
    return 1;
  }
  if (g_dumpMode && !g_frameMode) {
    fprintf(stderr, "--dump 需要 --frame。\n");
    printUsage(argv[0]);
    return 1;
  }

  memset(&g_app, 0, sizeof(g_app));
  if (osThreadMutexInit(&g_pullLock, NULL) != 0) {
    fprintf(stderr, "创建拉流表锁失败\n");
    return 1;
  }
  g_pullLockReady = 1;
  if (!startRtpQueue()) {
    fprintf(stderr, "创建 RTP 发送队列失败\n");
    shutdownCore(&g_app, 0);
    return 1;
  }

  osInstallStopHandler(onStop);

  if (enableServer) printf("Server 监听 192.168.10.35:5060。下级注册后按源通道拉流。\n");
  if (enableClient) printf("Client 本机 192.168.14.35:21234，向上级 192.168.14.40:5060 注册。\n");
  if (g_frameMode) {
    printf("FRAME 模式：库交下级 H264/H265/SVAC2/SVAC3 ES，点播后按 FRAME 交回。见到 I 帧之前不送 P 帧。\n");
  }
  if (g_dumpMode) {
    printf("存盘：打包 RTP 写到 logs/rtp/rtp-<通道编码>-<playId>-<时间>.bin。\n");
  }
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
    code = sdSipCoreCreate(&g_app.hServer, SIP_CORE_ROLE_SERVER, onServerEvent, onStream, (size_t)(uintptr_t)&g_app);
    if (code != SD_SIP_CORE_OK) {
      fprintf(stderr, "创建下行服务失败 %d %s\n", code, sdSipCoreErrorText(code));
      shutdownCore(&g_app, inited);
      return 1;
    }
    code = sdSipCoreOpen(g_app.hServer, g_frameMode ? g_serverOpenEsJson : g_serverOpenJson);
    if (code != SD_SIP_CORE_OK) {
      fprintf(stderr, "监听失败 %d %s\n", code, sdSipCoreErrorText(code));
      shutdownCore(&g_app, inited);
      return 1;
    }
    /* 动态追加 35080000001320000010，不替换 Open 里已有的设备。 */
    code = sendCommand(g_app.hServer, "Server", SIPCORE_CMD_SERVER_UPSERT_UAC, g_serverUpsertUacJson, NULL, 0);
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
