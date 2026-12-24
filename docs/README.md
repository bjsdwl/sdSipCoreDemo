# sdsipcore 最简调用说明

本目录是调用 `sdsipcore` 公开接口的示例，不是库源码。公开头文件在 `include/`。Windows、Linux、HI3511C 的 Release 库分别在 `windows/`、`linux/`、`hi3511c/`。业务代码只包含 `include/sdSipCore.h`。字段以该头文件、`sdSipCoreTypes.h`、`sdSipCoreError.h` 为准。常量上面的注释与下面各表一致。

---

## 1. 目录与依赖

```
sdSipCoreDemo/
├── build.bat
├── build.sh
├── include/sdSipCore.h
├── include/sdSipCoreTypes.h
├── include/sdSipCoreError.h
├── windows/lib/sdsipcore.lib
├── windows/lib/sd_os.lib
├── windows/bin/sdSipCoreDemo.exe
├── linux/lib/
├── linux/bin/sdSipCoreDemo
├── hi3511c/lib/
├── hi3511c/bin/sdSipCoreDemo
├── sample/sipCoreSample.c
├── sample/sd_os.h
├── docs/README.md
└── docs/CHANGELOG.md
```

| 产物 | 位置 | 说明 |
|------|------|------|
| 头文件 | `include/sdSipCore.h` | 业务代码只包含这一个。`sdSipCoreTypes.h`、`sdSipCoreError.h` 由它带入，须在同一目录 |
| 导入库 | `windows/lib/sdsipcore.lib` | Windows x64 调用方链接这一个，另有 `sd_os.lib` |
| 动态库 | `windows/bin/` | Windows x64 Release。`sdsipcore.dll` 和依赖 dll 与示例可执行文件在同一目录 |
| Linux 库 | `linux/lib/` | `libsdsipcore.so`、`libsd_os.so` 等。示例为 `linux/bin/sdSipCoreDemo` |
| HI3511C 库 | `hi3511c/lib/` | so 与 `linux/lib` 同名。示例为 `hi3511c/bin/sdSipCoreDemo` |

运行时 dll：`sdsipcore`、`sd_mux`、`sd_demux`、`sd_rtp`、`sd_os`、`sd_crypto`、`sd_osip`、`sd_siptrans`、`sd_util`、`sd_base`、`pthreadVC3`。都在 `windows/bin/`。Linux 的 so 在 `linux/lib/`，HI3511C 的 so 在 `hi3511c/lib/`。库不读配置文件，日志字段直接写在 JSON 里。

---

## 2. 编译

Windows 在 Visual Studio 命令行里执行 `build.bat`，里面是一条 `cl`。Linux 执行 `./build.sh`，HI3511C 执行 `./build.sh hi3511c`。三条都直接调用编译器，链接包内的 Release 库，不重新编译库源码。

---

## 3. 公开调用

进程：`sdSipCoreInit()` → 创建并销毁一个或多个 `HSIPCORE` → `sdSipCoreDeinit()`。  
Server：`sdSipCoreCreate()` → `sdSipCoreOpen()` → 命令 → `sdSipCoreDestroy()`（库内会先 Close）。  
Client：`sdSipCoreCreate()` → `sdSipCoreOpen()`（发 REGISTER，`routes` 写入通道1）→ `CLIENT_UPSERT_ROUTE` 追加通道2 → `sdSipCoreDestroy()`。

`include/sdSipCore.h`：

```c
int32_t sdSipCoreInit(const char *envJson);
int32_t sdSipCoreDeinit(void);
int32_t sdSipCoreCreate(HSIPCORE *handle, ESipCoreRole role, SipCoreEventCallback onEvent,
                        SipCoreStreamCallback onStream, size_t userData);
int32_t sdSipCoreOpen(HSIPCORE handle, const char *json);
int32_t sdSipCoreClose(HSIPCORE handle);
int32_t sdSipCoreDestroy(HSIPCORE *handle);
int32_t sdSipCoreSendCommand(HSIPCORE handle, ESipCoreCommand command, const char *json,
                             char *respJson, int32_t respCap);
int32_t sdSipCoreGetInfo(HSIPCORE handle, const char *reqJson, char *respJson, int32_t respCap);
int32_t sdSipCoreSubmitMedia(HSIPCORE handle, uint64_t playId, const struct SSipCoreMediaUnit *mediaUnit);
const char *sdSipCoreErrorText(int32_t code);
```

句柄和角色在 `include/sdSipCoreTypes.h`。`Create` 时选定角色，之后不能改。

```c
/** 不透明句柄。Server 与 Client 共用，由创建时的角色区分。 */
typedef struct SSdSipCore *HSIPCORE;

typedef enum {
  SIP_CORE_ROLE_SERVER = 1, /**< 下级设备接入 */
  SIP_CORE_ROLE_CLIENT = 2  /**< 上级平台注册与点播 */
} ESipCoreRole;
```

| 函数 | 说明 |
|------|------|
| `sdSipCoreInit` / `sdSipCoreDeinit` | 初始化 / 退出整个库。不产生句柄 |
| `sdSipCoreCreate` / `sdSipCoreDestroy` | 创建 / 销毁一个 Server 或 Client。`Create` 不接收 JSON |
| `sdSipCoreOpen` / `sdSipCoreClose` | 打开 / 结束这一轮。配置只在 Open 的 JSON 里。Server 和 Client 都调用 Open |
| `sdSipCoreSendCommand` | 发命令。命令号和 JSON 见 `ESipCoreCommand` |
| `sdSipCoreGetInfo` | 读快照。本示例不调用。状态变化以事件为准 |
| `sdSipCoreSubmitMedia` | 向一路 gateway 点播提交媒体。`unitType` 为 `SIPCORE_MEDIA_UNIT_RTP` 或 `SIPCORE_MEDIA_UNIT_FRAME`。媒体单元见第 5 节 |
| `sdSipCoreErrorText` | 错误码说明。返回的字符串不要释放 |

`sdSipCoreInit` 的 `envJson` 可以为 NULL 或空白，下层按 `{}` 处理。第一次返回 `SD_SIP_CORE_OK` 之后，再调用返回 `SIPCORE_ERR_ALREADY_INITED`，环境 JSON 仍是第一次那份。`Deinit` 前必须已经 `Destroy` 全部句柄。成功退出之后可以再 `Init`。

`sdSipCoreCreate` 只登记角色和回调，不绑定端口。`onEvent` 不能为 NULL。句柄数上限为 4。尚未 `Init` 时返回 `SIPCORE_ERR_NOT_INITED`。

错误码由 `sdSipCoreErrorText` 给出。下层对不上的错误成为 `SIPCORE_ERR_INTERNAL`。定义在 `include/sdSipCoreError.h`：

```c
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
```

| 枚举值 | 值 | 说明 |
|--------|-----|------|
| `SD_SIP_CORE_OK` | 0 | 成功 |
| `SIPCORE_ERR_INVALID_HANDLE` | 8001 | 句柄无效 |
| `SIPCORE_ERR_INVALID_PARAM` | 8002 | 参数指针非法，或 JSON 无法解析 |
| `SIPCORE_ERR_BUFFER_SMALL` | 8003 | 调用方缓冲装不下结果，不写入半截内容 |
| `SIPCORE_ERR_NOT_SUPPORTED` | 8004 | 命令、角色或能力当前未实现 |
| `SIPCORE_ERR_MISSING_FIELD` | 8005 | 缺少必填字段。Open 传入 NULL、空串或空对象也是这个码 |
| `SIPCORE_ERR_INVALID_FIELD` | 8006 | 字段重复、类型不符或不在允许取值内 |
| `SIPCORE_ERR_NOT_INITED` | 8101 | 尚未 `sdSipCoreInit` |
| `SIPCORE_ERR_ALREADY_INITED` | 8102 | 已经 `sdSipCoreInit` |
| `SIPCORE_ERR_WRONG_STATE` | 8103 | 角色不符、尚未打开、重复打开，或仍有句柄时退出 |
| `SIPCORE_ERR_REENTRANT` | 8104 | 回调里不能 Close 或 Destroy |
| `SIPCORE_ERR_SESSION_NOT_FOUND` | 8301 | 流、点播或桥不存在，或 ID 已过期 |
| `SIPCORE_ERR_SESSION_CLOSED` | 8302 | 会话已关闭。当前实现尚未返回此码 |
| `SIPCORE_ERR_QUEUE_FULL` | 8401 | 下层队列已满 |
| `SIPCORE_ERR_NO_RESOURCE` | 8402 | 句柄、流、桥、端口或线程已达上限 |
| `SIPCORE_ERR_SECURITY` | 8501 | 安全错误。当前实现尚未返回此码 |
| `SIPCORE_ERR_NO_MEMORY` | 8601 | 内存不足 |
| `SIPCORE_ERR_INTERNAL` | 8602 | 内部错误，或下层错误未能对应 |

---

## 4. JSON 字段

程序不读配置文件。打开和命令都把 `sample/sipCoreSample.c` 里的常量交给库。字符串本身不含注释。要改地址或口令，改这些常量后重新编译。

不加参数时 Server 和 Client 一起运行，收流回调交 RTP，demo 按 RTP 透传。`--server`、`--client` 只开对应一侧。`--frame` 时 Server Open 写 `mediaKind=es`，库交 H264、H265、SVAC2、SVAC3 FRAME，demo 再按 FRAME 交回。本路见到 I 帧之前不送 P 帧。`--frame` 需要 Server 和 Client。

```text
windows\bin\sdSipCoreDemo.exe
windows\bin\sdSipCoreDemo.exe --server
windows\bin\sdSipCoreDemo.exe --client
windows\bin\sdSipCoreDemo.exe --frame
linux/bin/sdSipCoreDemo
linux/bin/sdSipCoreDemo --server
linux/bin/sdSipCoreDemo --client
linux/bin/sdSipCoreDemo --frame
hi3511c/bin/sdSipCoreDemo
hi3511c/bin/sdSipCoreDemo --server
hi3511c/bin/sdSipCoreDemo --client
hi3511c/bin/sdSipCoreDemo --frame
```

### 4.1 Init

```c
int32_t sdSipCoreInit(const char *envJson);
```

顶层必须是对象，可以是 `{}`。NULL 或空白也行。

| 字段 | 必填 | 说明 |
|------|------|------|
| `log` | 否 | 省略则用下层默认 |
| `log.level` | 否 | `trace` / `debug` / `info` / `warn` / `error`。默认 `info` |
| `log.file` | 否 | 默认 true。false 只打到控制台，不写 `logs/` |
| `log.retainDays`、`log.maxFiles` | 否 | 本示例不写 |

示例取现场 `[log]`：`level` 为 `info`，`file` 为 true。

### 4.2 Server Open

```c
int32_t sdSipCoreOpen(HSIPCORE handle, const char *json);
```

只用于 Server。NULL、`""`、`"{}"` 都失败。`local.ip` 必填，没有默认监听地址。

| 字段 | 必填 | 说明 |
|------|------|------|
| `serverId` | 是 | 本级 20 位编码 |
| `realm` | 是 | Digest 域 |
| `local.ip` | 是 | 监听地址 |
| `local.port` | 是 | 1～65535 |
| `transport` | 否 | 可写。库不读，固定 UDP |
| `expires` | 否 | 默认 3600。1～604800 秒 |
| `heartbeat` | 否 | 默认 60。1～86400 秒 |
| `heartbeatRetry` | 否 | 默认 3。1～30 |
| `authenticate` | 否 | 默认 false。白名单内不发 401。true 时未带 `Authorization` 回 401 |
| `password` | 否 | 默认 `sdwl@2018`。库取走，不进事件。设备没写口令时用它 |
| `sipIp` | 否 | 信令通告地址。现场为空，示例不写 |
| `mediaKind` | 否 | 省略或 `rtp` 时收流回调交完整 RTP。`--frame` 写 `es`，库交 FRAME。`ps` 打开失败 |
| `uacs` | 否 | 配置里有下级才写。没有这个字段时名单为空。最多 64 条，`deviceId` 不可重复 |
| `uacs[].deviceId` | 写了 `uacs` 则必填 | 下级编码 |
| `uacs[].enable` | 写了 `uacs` 则必填 | false 不准入 |
| `uacs[].password` | 否 | 没写用 Open 的 `password`。写了则以这台为准 |

### 4.3 SET_ADMISSION

```c
int32_t sdSipCoreSendCommand(HSIPCORE handle, ESipCoreCommand command, const char *json,
                             char *respJson, int32_t respCap);
```

`command` 为 `SIPCORE_CMD_SERVER_SET_ADMISSION`。运行中整份替换准入。启动时配置里已有的名单写在 Open 的 `uacs`，不发这条命令。口令不进事件和日志。Server 口令在 Open 的 `password`，不在这里。

| 字段 | 必填 | 说明 |
|------|------|------|
| `uacs` | 是 | 最多 64 条，`deviceId` 不可重复 |
| `uacs[].deviceId` | 是 | 下级编码 |
| `uacs[].enable` | 是 | false 不准入 |
| `uacs[].password` | 否 | 没写用 Open 的共享密钥。写了则以这台为准 |
| `securityLevel`、`algorithm`、`keyVersion` | 否 | 库会保存，当前不参与准入 |

### 4.4 Client Open

```c
int32_t sdSipCoreOpen(HSIPCORE handle, const char *json);
```

句柄已 `Create`、尚未打开。成功表示已经打开，并且 REGISTER 已发出。JSON 里的 `routes` 在打开时写入点播映射。NULL、空串、`{}` 都返回 `SIPCORE_ERR_MISSING_FIELD`。上级是否注册成功看 `SIPCORE_EVENT_CLIENT_REGISTER_STATE`。打开已完成但 REGISTER 没发出时，返回发送错误，句柄保持打开，可再发 `SIPCORE_CMD_CLIENT_REGISTER`。

| 字段 | 必填 | 说明 |
|------|------|------|
| `deviceId` | 是 | 本级向上注册的编码 |
| `id` | 是 | 这一路 Client 的名字，事件里的 `platformId`。没有通道也不能省 |
| `platform.id` | 是 | 上级编码 |
| `platform.ip` | 是 | 上级地址。空则库拒绝 |
| `platform.port` | 否 | 默认 5060 |
| `local.ip` | 否 | 可写可不写，由调用方决定。写出则绑定，报文也用它。省略时系统只按去上级的路由选一次，多网卡、同网卡多地址或默认路由不在上级网段时可能选错，选完不再重选 |
| `local.port` | 写了 `local.ip` 则必填 | `0` 表示系统分配。没写 `local` 时用同一次选出的临时端口，重启会变 |
| `name` | 否 | 目录第一项名称。空则用 `deviceId` |
| `manufacturer`、`model` | 否 | 目录第一项厂商、型号 |
| `password` | 否 | 向上注册应写。省略时为空口令。库取走，不进事件 |
| `userAgent` | 否 | 省略时库填 `sdsipsignal`。本示例写出 `sdSipCoreDemo`，发出去的就是这个 |
| `realm` | 否 | 省略时取 `platform.id` 前 10 位 |
| `expires`、`heartbeat`、`heartbeatRetry` | 否 | 默认 3600、60、3 |
| `routes` | 否 | 没有通道时省略或 `[]` |
| `routes[].channelId` | 写了 routes 则必填 | 上级点播和目录里的通道编码。不可重复，一路最多 63 条 |
| `routes[].deviceId` | 写了 routes 则必填 | 下级注册编码 |
| `routes[].sourceChannelId` | 否 | 默认等于该项 `deviceId`。向下 INVITE 的通道 |
| `routes[].name` | 否 | 空则目录名称用 `channelId` |
| `routes[].mode` | 否 | 省略时为 `gateway`。写出来只能是 `gateway` 或 `transparent` |
| `routes[].manufacturer`、`routes[].model` | 否 | 没有时用本平台已保存的值 |

### 4.5 OPEN_STREAM

```c
int32_t sdSipCoreSendCommand(HSIPCORE handle, ESipCoreCommand command, const char *json,
                             char *respJson, int32_t respCap);
```

`command` 为 `SIPCORE_CMD_SERVER_OPEN_STREAM`。同一 `deviceId` + `channelId` 已有流时复用，不再发 INVITE。`channelId` 用源通道。实际收流端口在应答的 `mediaPort` 里。

| 字段 | 必填 | 说明 |
|------|------|------|
| `deviceId` | 是 | 下级编码 |
| `channelId` | 否 | 向下 INVITE 的通道。省略时等于 `deviceId`。两个都写则分别使用 |

成功应答：`streamId`、`state`、`refs`、`mediaIp`、`mediaPort`。`state` 为 `opening`、`sip_answered`、`rtp_flowing`、`failed`、`closed`。

### 4.6 现场取值

对应 `sdSecureGateway.cfg` 里启用的 `[log]`、`[server]`、`[uac0]`、`[uac1]`、`[platform0]`、`[catalogItem0]`、`[catalogItem1]`、`[info]`。未启用的 `[platform1]`、`[uac2]`、`[uac3]`、`[catalogItem2]`、`[catalogItem3]` 不写入。

| 常量 | 用途 | 现场值 |
|------|------|--------|
| `g_initJson` | `sdSipCoreInit` | `level=info`，`file=true` |
| `g_serverOpenJson` | Server Open | `192.168.10.170:5060`，编码 `35080000002000000001`，域 `3508000000`，`authenticate` true，口令 `*******`。`uacs` 只有 `35080000001320000191` |
| `g_serverUpsertUacJson` | `UPSERT_UAC` | 打开后追加 `35080000001320000010`。不删除 Open 里已有的设备，没有单独口令 |
| `g_clientOpenJson` | Client Open | 本机 `192.168.4.170:21234`，上级 `192.168.4.40:5060`，本级 `13020000001180000011`。`routes` 只有通道1 |
| `g_clientUpsertRouteJson` | `UPSERT_ROUTE` | 打开后追加通道2：`13020000001310000002`，下级 `35080000001320000010` |
| 拉流 JSON | `OPEN_STREAM` | 在回调里按注册设备拼。两路源通道与设备编码相同 |

上报通道：`13020000001310000001`（通道1）写在 Client Open。`13020000001310000002`（通道2）在 Open 之后用 `CLIENT_UPSERT_ROUTE` 追加。

---

## 5. 事件和命令

当前实现没有 `sdSipCoreWaitEvent`。事件通过 `Create` 时登记的 `SipCoreEventCallback` 送达。`info` 只在本次调用内有效。回调里发命令可以。`sdSipCoreClose` / `sdSipCoreDestroy` 返回 `SIPCORE_ERR_REENTRANT`。

`include/sdSipCoreTypes.h`：

```c
typedef int (*SipCoreEventCallback)(size_t userData, size_t id, const void *info, size_t infoSize);

typedef enum {
  SIPCORE_EVENT_SERVER_DEVICE = 1,             /**< 下级设备注册状态。 */
  SIPCORE_EVENT_SERVER_CATALOG = 2,            /**< 下级目录正文。 */
  SIPCORE_EVENT_STREAM_STATE = 3,              /**< 一路流的状态。 */
  SIPCORE_EVENT_CLIENT_REGISTER_STATE = 20,    /**< 上级注册状态。 */
  SIPCORE_EVENT_CLIENT_REGISTER_CHALLENGE = 21, /**< 保留。当前不发出。 */
  SIPCORE_EVENT_CLIENT_LINK_STATE = 22,        /**< 上级链路状态。 */
  SIPCORE_EVENT_CLIENT_CATALOG_UPDATED = 23,   /**< 上级目录已更新。 */
  SIPCORE_EVENT_CLIENT_QUERY = 24,             /**< 保留。当前不发出。 */
  SIPCORE_EVENT_PLAY_REQUEST = 25,             /**< 保留。当前不发出。结果走 PLAY_STATE。 */
  SIPCORE_EVENT_PLAY_STATE = 26,               /**< 一路上级点播的状态。 */
  SIPCORE_EVENT_PLAY_NEED_KEYFRAME = 27,       /**< 保留。当前不发出。 */
  SIPCORE_EVENT_SECURITY_STATE = 28,           /**< 保留。当前不发出。 */
  SIPCORE_EVENT_SECURITY_CONTROL_REQUEST = 29, /**< 保留。当前不发出。 */
  SIPCORE_EVENT_SECURITY_MEDIA_ERROR = 30,     /**< 保留。当前不发出。 */
  SIPCORE_EVENT_CORE_OVERFLOW = 100            /**< 保留。当前不发出。回调返回非 0 只累计 overflow。 */
} ESipCoreEvent;
```

本示例打印时，回调以 `[回调]` 开头并带事件名，命令以 `[命令]` 开头并带命令名。

| 事件 | 角色 | 本示例做什么 |
|------|------|----------------|
| `SIPCORE_EVENT_SERVER_DEVICE` | Server | `regState` 为 2 时发一次 `QUERY_CATALOG`。0 idle、1 registering、3 rejected、4 expired 不查目录 |
| `SIPCORE_EVENT_SERVER_CATALOG` | Server | `DeviceList` 里有手填的源通道时发 `OPEN_STREAM`。没有则只打印，不拉流 |
| `SIPCORE_EVENT_STREAM_STATE` | Server | 只打印。`state` 为 opening、sip_answered、rtp_flowing、failed、closed。同一路重试仍用 `OPEN_STREAM` 返回的 `streamId` |
| `SIPCORE_EVENT_CLIENT_REGISTER_STATE` | Client | 上级有了结果或超时才进入。`registered` 打印上连成功和有效秒数。`rejected`、`expired` 打印 `code`、`sipStatus`、`reason` |
| `SIPCORE_EVENT_CLIENT_LINK_STATE` | Client | 只打印。`state` 为 online 或 offline |
| `SIPCORE_EVENT_CLIENT_CATALOG_UPDATED` | Client | 只打印 |
| `SIPCORE_EVENT_PLAY_STATE` | Client | `accepted` 或 `streaming` 时，按上级 `channelId` 把 `playId` 绑到对应下级流。`closed`、`failed` 只解开这一路。默认收包回调按 `streamId` 进入这一路自己的队列，发送线程轮流取包再按 RTP `SubmitMedia`。`--frame` 时收 FRAME，见到 I 帧后再按 FRAME 交回 |

命令号在 `include/sdSipCoreTypes.h`。Client 为 1～31，Server 为 32～63。发给错误角色返回 `SIPCORE_ERR_WRONG_STATE`。保留项返回 `SIPCORE_ERR_NOT_SUPPORTED`。

```c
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
  SIPCORE_CMD_SERVER_OPEN_STREAM = 34,             /**< Server。打开或复用一路下级流。 */
  SIPCORE_CMD_SERVER_CLOSE_STREAM = 35,            /**< Server。释放一路流。 */
  SIPCORE_CMD_SERVER_OPEN_BRIDGE = 36,             /**< Server。为一路流打开透明桥出口。 */
  SIPCORE_CMD_SERVER_CLOSE_BRIDGE = 37,            /**< Server。关闭一条透明桥出口。 */
  SIPCORE_CMD_SERVER_UPSERT_UAC = 38,              /**< Server。增加或更新准入名单里的设备。 */
  SIPCORE_CMD_SERVER_REMOVE_UAC = 39               /**< Server。按 deviceId 移出准入名单里的设备。 */
} ESipCoreCommand;
```

本示例演示的命令：

| 命令 | 时机 |
|------|------|
| `SIPCORE_CMD_SERVER_UPSERT_UAC` | Server Open 之后。`g_serverUpsertUacJson` 追加 `35080000001320000010`，不替换整份名单 |
| `SIPCORE_CMD_CLIENT_UPSERT_ROUTE` | Client Open 之后。`{"routes":[...]}` 按 `channelId` 追加通道2。已有同号则替换 |
| `SIPCORE_CMD_SERVER_QUERY_CATALOG` | 准入设备的 `regState` 变为 2 时 |
| `SIPCORE_CMD_SERVER_OPEN_STREAM` | `SERVER_CATALOG` 的 `DeviceList` 里有手填源通道时 |

Client 的 REGISTER 由 Open 发出，本示例不再单独发 `CLIENT_REGISTER`。不演示 `SET_ADMISSION`、`OPEN_BRIDGE`、`PLAY_ACCEPT`、`SET_ROUTES`、`REMOVE_ROUTE`、`CLOSE_STREAM` 和 `sdSipCoreGetInfo`。

收流回调和媒体单元在 `include/sdSipCoreTypes.h`。`data` 只在本次回调或本次 `sdSipCoreSubmitMedia` 调用内有效。默认收流回调交 RTP，提交也用 RTP。`--frame` 时收流回调交 FRAME，提交也用 `SIPCORE_MEDIA_UNIT_FRAME`。

```c
typedef void (*SipCoreStreamCallback)(size_t userData, size_t streamId, const struct SSipCoreMediaUnit *unit);

#define SIPCORE_MEDIA_FLAG_KEYFRAME 0x1u /**< 关键帧。可与 GOP_END 按位组合。FRAME 提交时映射到 mux 关键帧。RTP 单元为 0。 */
#define SIPCORE_MEDIA_FLAG_GOP_END 0x2u  /**< 一个 GOP 的结束。可与 KEYFRAME 按位组合。这次只接收，不参与打包。RTP 单元为 0。 */

typedef enum {
  SIPCORE_MEDIA_UNIT_FRAME = 1, /* 一帧 ES。mediaKind=es 时收流回调交出；SubmitMedia 时由库打包成 PS/RTP */
  SIPCORE_MEDIA_UNIT_RTP = 2    /* 完整 RTP。收流回调默认交出这一种 */
} ESipCoreMediaUnitType;

typedef enum {
  SIPCORE_CODEC_NONE = 0,  /* RTP 单元使用 */
  SIPCORE_CODEC_SVAC2 = 1,
  SIPCORE_CODEC_SVAC3 = 2,
  SIPCORE_CODEC_H264 = 3,
  SIPCORE_CODEC_H265 = 4,
  SIPCORE_CODEC_AAC = 5,
  SIPCORE_CODEC_G711A = 6
} ESipCoreCodec;

struct SSipCoreMediaUnit {
  ESipCoreMediaUnitType unitType; /**< RTP 或 FRAME */
  ESipCoreCodec codec;            /**< RTP 为 NONE；FRAME 为数据实际编码 */
  uint32_t flags;                 /**< FRAME 可用 KEYFRAME、GOP_END。收流回调在 I 帧上带 KEYFRAME。RTP 为 0 */
  const uint8_t *data;            /**< 媒体字节 */
  uint32_t dataSize;              /**< data 的字节数 */
};
```

RTP 单元已经包含 RTP 头，不需要额外指定编码，`codec` 固定为 `SIPCORE_CODEC_NONE`。
FRAME 单元提交带起始码的一帧 ES。`codec` 须为 `SIPCORE_CODEC_H264`、`SIPCORE_CODEC_H265`、`SIPCORE_CODEC_SVAC2` 或 `SIPCORE_CODEC_SVAC3`。时间戳由库按该路时钟生成。同一路后续 FRAME 的编码必须与首次相同。AAC、G711A 的 FRAME 返回 `SIPCORE_ERR_NOT_SUPPORTED`。
`--frame` 时库从下级 PS 里解出 H264、H265、SVAC2 或 SVAC3，I 帧带 `SIPCORE_MEDIA_FLAG_KEYFRAME`。SVAC2 的 PSM `stream_type` 为 `0x80`，SVAC3 为 `0x70`。demo 原样把 `codec` 和 `flags` 交回。本路还没见到 I 帧时丢掉 P 帧。`GOP_END` 现在不用填。以后转码时，网关把收到的 H.26x FRAME 送给编码器，再把 SVAC FRAME 交回。

提交函数在 `include/sdSipCore.h`：

```c
int32_t sdSipCoreSubmitMedia(HSIPCORE handle, uint64_t playId, const struct SSipCoreMediaUnit *mediaUnit);
```

---

## 6. 常见问题

**Q：**`sdSipCoreInit` **可以多调几次，用最后一次吗？**  
A：不可以。第一次成功的环境 JSON 继续有效。后面的调用返回 `SIPCORE_ERR_ALREADY_INITED`。先 `Destroy` 全部句柄，再 `Deinit`，然后才能用新的 JSON 再 `Init`。

**Q：可以先** `Create`**，稍后再给配置吗？**  
A：可以。`Create` 不接收 JSON，也不监听。Server 和 Client 都是之后再 `Open`。Client 的 Open 会发 REGISTER。

**Q：Server 或 Client 的 Open 能传空吗？**  
A：不能。NULL、空串、空对象都返回 `SIPCORE_ERR_MISSING_FIELD`。`Init` 的环境 JSON 才可以为 NULL 或 `{}`。`CLIENT_REGISTER` 的 json 才可以为空。

**Q：Client Open 成功了，是不是已经向上级注册？**  
A：成功表示 REGISTER 已经发出。上级是否接受看 `SIPCORE_EVENT_CLIENT_REGISTER_STATE`。下级是否注册看 `SIPCORE_EVENT_SERVER_DEVICE`。

**Q：下级一注册就拉流？**  
A：库不会自己 INVITE。`regState` 变成 2 时先发 `QUERY_CATALOG`。目录里有手填的源通道才发 `OPEN_STREAM`。

**Q：事件里的** `regState` **为什么不是** `"registered"`**？**  
A：库写成数字。2 才是已注册。0 为 idle，1 为 registering，3 为 rejected，4 为 expired。

**Q：头文件和库在哪？**  
A：头文件在 `include/`。Windows 导入库在 `windows/lib/`，动态库在 `windows/bin/`。Linux 的 so 在 `linux/lib/`，HI3511C 的 so 在 `hi3511c/lib/`。业务代码只包含 `sdSipCore.h`。

**Q：编译时报找不到** `sdsipcore.lib`**？**  
A：确认 `windows/lib/sdsipcore.lib` 和 `windows/lib/sd_os.lib` 还在包内，并且是在本目录下执行 `build.bat`。
