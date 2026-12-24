# sdSipCoreDemo

按 `sdsipcore` 的调用顺序写的一份最简示例。Server 和 Client 都是先 `Create`，再 `Open`。Server 的 Open 带上配置里已有的准入，再发 `UPSERT_UAC` 追加另一台。Client 的 `Open` 打开后发 REGISTER，并把 JSON 里的通道1 写入点播映射，再用 `CLIENT_UPSERT_ROUTE` 追加通道2。下级 `regState` 为 2 后先查目录，目录里有手填的源通道再发 `OPEN_STREAM`。点播的 RTP 在收包回调里按 `streamId` 进入这一路自己的队列，另一条线程轮流取包再 `SubmitMedia`。`--frame` 时 Server Open 写 `mediaKind=es`，库把下级 PS over RTP 解成 FRAME，demo 再按 FRAME 交回。JSON 字段的必填和可省略写在 `sample/sipCoreSample.c` 每段常量上面。

公开头文件在 `include/`。Windows、Linux、HI3511C 的 Release 库分别在 `windows/`、`linux/`、`hi3511c/`。业务代码只包含 `sdSipCore.h`。详细说明见 `docs/README.md`，变更记录见 `docs/CHANGELOG.md`。

## 目录说明

```
sdSipCoreDemo/
├── README.md                      # 本文件
├── build.bat                      # Windows：cl
├── build.sh                       # Linux：gcc；HI3511C：arm-linux-musleabi-gcc
├── include/
│   ├── sdSipCore.h                # 只包含这一个
│   ├── sdSipCoreTypes.h
│   └── sdSipCoreError.h
├── windows/
│   ├── lib/sdsipcore.lib          # 导入库，另有 sd_os.lib
│   └── bin/                       # sdSipCoreDemo.exe、sdsipcore.dll 及依赖 dll
├── linux/
│   ├── lib/                       # libsdsipcore.so、libsd_os.so 等
│   └── bin/sdSipCoreDemo          # ./build.sh 生成
├── hi3511c/
│   ├── lib/                       # 板子用的 so，与 linux/lib 同名
│   └── bin/sdSipCoreDemo          # ./build.sh hi3511c 生成
├── sample/
│   ├── sipCoreSample.c            # 调用顺序，JSON 字段写在常量注释里
│   └── sd_os.h                    # 示例用到的系统调用声明
└── docs/
    ├── README.md                  # 字段、错误码和调用
    └── CHANGELOG.md               # 变更记录
```

## 调用顺序



```text
sdSipCoreInit(日志 JSON)          /* 第一次成功为准。NULL 或 {} 可以，再调返回已初始化 */
sdSipCoreCreate(&hServer, SIP_CORE_ROLE_SERVER, onServerEvent, onStream, ...)
sdSipCoreOpen(hServer, Server Open JSON)          /* NULL、""、{} 都不行。配置有 uacs 就写在这里 */
sdSipCoreSendCommand(hServer, SIPCORE_CMD_SERVER_UPSERT_UAC, 追加的准入 JSON)
sdSipCoreCreate(&hClient, SIP_CORE_ROLE_CLIENT, onClientEvent, onStream, ...)
sdSipCoreOpen(hClient, Client Open JSON)          /* 打开并发 REGISTER，routes 写入通道1 */
sdSipCoreSendCommand(hClient, SIPCORE_CMD_CLIENT_UPSERT_ROUTE, 通道2 JSON)
onServerEvent：
  SERVER_DEVICE 且 regState 为 2 时，发 SIPCORE_CMD_SERVER_QUERY_CATALOG
  SERVER_CATALOG 里有手填的源通道时，发 SIPCORE_CMD_SERVER_OPEN_STREAM
Ctrl+C
sdSipCoreDestroy(&hClient)
sdSipCoreDestroy(&hServer)
sdSipCoreDeinit()
```

`Create` 成功只表示句柄已登记。Server 的 `Open` 成功只表示已经监听。Client 的 `Open` 成功表示已经打开并且 REGISTER 已发出，是否注册成功看 `CLIENT_REGISTER_STATE`。回调里不能再 `Close` / `Destroy`。事件 JSON 只在本次回调内有效。

目录由库按 `routes` 生成。下级注册后先查目录，目录里有手填的源通道才拉流。不发 `PLAY_ACCEPT` 或 `OPEN_BRIDGE`。

## 示例

Windows 在 Visual Studio 命令行里执行 `build.bat`。Linux 执行 `./build.sh`，HI3511C 执行 `./build.sh hi3511c`。三条都是直接调用编译器，链接包内的 Release 库。

Windows 生成 `windows\bin\sdSipCoreDemo.exe`，和 `sdsipcore.dll`、`sd_os.dll`、`sd_crypto.dll` 等放在同一目录。Linux 生成 `linux/bin/sdSipCoreDemo`，运行时到 `linux/lib` 找 so。HI3511C 生成 `hi3511c/bin/sdSipCoreDemo`，运行时到 `hi3511c/lib` 找 so。程序不读配置文件，现场取值写在源码常量里。

不加参数时 Server 和 Client 一起运行，收流回调交 RTP，demo 按 RTP 透传。`--server`、`--client` 只开对应一侧。`--frame` 时库交 H264、H265、SVAC2、SVAC3 FRAME，demo 再按 FRAME 交回；本路见到 I 帧之前不送 P 帧。`--frame` 需要 Server 和 Client。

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

取值对应现场 `sdSecureGateway.cfg` 里启用的项：

| 项 | 值 |
|----|----|
| Server 监听 | `192.168.10.170:5060`，编码 `35080000002000000001`，域 `3508000000` |
| 鉴权 | `authenticate` 为 true，口令 `*******` 写在 Open |
| 允许设备 | Open 写 `35080000001320000191`。`35080000001320000010` 用 `UPSERT_UAC` 追加 |
| Client | 本机 `192.168.4.170:21234`，向上级 `192.168.4.40:5060` 注册 |
| 本级编码 | `13020000001180000011`，上级编码 `13020000002000000101` |
| 上报通道 | Open 写 `13020000001310000001`。`13020000001310000002` 用 `UPSERT_ROUTE` 追加 |

Ctrl+C 结束。详细说明见 `docs/README.md`。
