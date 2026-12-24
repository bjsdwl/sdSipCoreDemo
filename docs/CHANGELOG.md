# 变更记录

格式基于 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)。

## [1.0.2] - 2026-12-24

### 新增

- Server Open 省略 `mediaKind` 或写 `rtp` 时，收流回调交出完整 RTP。写 `es` 时交出 H264、H265、SVAC2、SVAC3 FRAME
- `SubmitMedia` 可提交 RTP 或 FRAME。RTP 由库改写 SSRC 后发给上级。FRAME 由库打成 PS/RTP 后发给上级
- 示例默认按 RTP 透传。`--frame` 时按 FRAME 交回，本路见到 I 帧之前不送 P 帧

### 变更

- `OPEN_STREAM` 的 `channelId` 可省略，省略时等于 `deviceId`
- 使用说明改为 `docs/README.md`，并补充 FRAME 收流、提交、通道号规则和运行时 dll 说明
- 示例现场地址改为 Server `192.168.10.35`，Client `192.168.14.35` 向上级 `192.168.14.40`
- 更新 Windows Release 的 `sdsipcore.dll`，并补充 `sd_mux.dll`、`sd_demux.dll`、`sd_rtp.dll`

## [1.0.1] - 2026-12-10

### 变更

- 停止处理改为 `osInstallStopHandler`，并更新 Windows 与 Linux 的 Release `sd_os`
- 下级注册成功后先查目录，目录里有手填源通道再拉流
- `local` 可写可不写。省略时系统只按路由选一次，多网卡、同网卡多地址或默认路由不在上级网段时可能选错，端口是临时的，之后不再重选

## [1.0.0] - 2026-12-09

### 新增

- 提供 Windows、Linux、HI3511C 三平台调用示例，并附带对应的 Release 动态库
- Server 与 Client 按公开接口打开；下级注册并核对目录后拉流，上级点播按 routes(点播映射) 转发
- Windows 用 cl，Linux 用 gcc，HI3511C 用 arm-linux-musleabi-gcc

### 变更

- Client 的 Open 打开后发出 REGISTER，并把 routes 写入点播映射
- 示例在 CLIENT_REGISTER_STATE 中打印上连成功或失败原因
- 更新 Windows、Linux、HI3511C 的 Release 库
