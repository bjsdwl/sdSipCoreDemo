# sdSipCoreDemo

按 `sdsipcore` 的调用顺序写的一份最简示例。Server 和 Client 都是先 `Create`，再 `Open`。Server 的 Open 带上配置里已有的准入，再发 `UPSERT_UAC` 追加另一台。Client 的 `Open` 只打开这一轮，只带通道1，接着发 `CLIENT_REGISTER` 才向上级注册，再用 `CLIENT_UPSERT_ROUTE` 追加通道2。下级 `regState` 为 2 后由示例发 `OPEN_STREAM`。点播的 RTP 在收包回调里按 `streamId` 进入这一路自己的队列，另一条线程轮流取包再 `SubmitMedia`。JSON 字段的必填和可省略写在 `sample/sipCoreSample.c` 每段常量上面。

公开头文件在 `include/`，Windows x64 Release 库在 `windows/`。业务代码只包含 `sdSipCore.h`。详细说明见 `docs/使用说明.md`。

## 目录说明

```
sdSipCoreDemo/
├── README.md                      # 本文件
├── CMakeLists.txt                 # 链接本目录自带的头文件和库
├── build.bat                      # Windows 构建，默认 Release
├── build.sh                       # Linux 构建
├── include/
│   ├── sdSipCore.h                # 只包含这一个
│   ├── sdSipCoreTypes.h
│   └── sdSipCoreError.h
├── windows/
│   ├── lib/sdsipcore.lib          # 导入库
│   └── bin/                       # sdsipcore.dll 及依赖 dll
├── sample/
│   ├── sipCoreSample.c            # 调用顺序，JSON 字段写在常量注释里
│   └── CMakeLists.txt
└── docs/
    └── 使用说明.md                # 字段、错误码和调用
```

## 调用顺序



```text
sdSipCoreInit(日志 JSON)          /* 第一次成功为准。NULL 或 {} 可以，再调返回已初始化 */
sdSipCoreCreate(&hServer, SIP_CORE_ROLE_SERVER, onServerEvent, onStream, ...)
sdSipCoreOpen(hServer, Server Open JSON)          /* NULL、""、{} 都不行。配置有 uacs 就写在这里 */
sdSipCoreSendCommand(hServer, SIPCORE_CMD_SERVER_UPSERT_UAC, 追加的准入 JSON)
sdSipCoreCreate(&hClient, SIP_CORE_ROLE_CLIENT, onClientEvent, onStream, ...)
sdSipCoreOpen(hClient, Client Open JSON)          /* 只打开，只带通道1，不发 REGISTER */
sdSipCoreSendCommand(hClient, SIPCORE_CMD_CLIENT_REGISTER, NULL)
sdSipCoreSendCommand(hClient, SIPCORE_CMD_CLIENT_UPSERT_ROUTE, 通道2 JSON)
onServerEvent：
  SERVER_DEVICE 且 regState 为 2 时，发 SIPCORE_CMD_SERVER_OPEN_STREAM
Ctrl+C
sdSipCoreDestroy(&hClient)
sdSipCoreDestroy(&hServer)
sdSipCoreDeinit()
```

`Create` 成功只表示句柄已登记。Server 的 `Open` 成功只表示已经监听。Client 的 `Open` 成功只表示这一轮已打开，注册是否发出看随后的 `CLIENT_REGISTER`，是否注册成功看 `CLIENT_REGISTER_STATE`。回调里不能再 `Close` / `Destroy`。事件 JSON 只在本次回调内有效。

目录由库按 `routes` 生成。本示例不查下级目录，不发 `PLAY_ACCEPT` 或 `OPEN_BRIDGE`。

## 示例

Windows 先加载 Visual Studio 开发环境，再执行 `build.bat`（默认 Release，与 `windows/` 里的库一致）。本包附带 Windows x64 Release 库。Linux 需自行准备 `linux/lib` 里的 so，再执行 `sh build.sh`。

脚本等价于：

```text
mkdir build
cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build . --config Release --target sipCoreSample
```

Windows 生成 `windows\bin\sdSipCoreDemo.exe`，和 `sdsipcore.dll`、`sd_os.dll`、`sd_crypto.dll` 等放在同一目录。Linux 生成 `linux/bin/sdSipCoreDemo`，运行时到 `linux/lib` 找 so。程序不读配置文件，现场取值写在源码常量里。

不加参数时 Server 和 Client 一起运行。`--server`、`--client` 只开对应一侧。

```text
windows\bin\sdSipCoreDemo.exe
linux/bin/sdSipCoreDemo
linux/bin/sdSipCoreDemo --server
linux/bin/sdSipCoreDemo --client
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

Ctrl+C 结束。详细说明见 `docs/使用说明.md`。
