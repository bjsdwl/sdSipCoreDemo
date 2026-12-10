# 变更记录

格式基于 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)。

## [1.0.2] - 2026-12-10

### 变更

- 停止处理改为 `osInstallStopHandler`，并更新 Windows 与 Linux 的 Release `sd_os`
- 下级注册成功后先查目录，目录里有手填源通道再拉流
- `local` 可写可不写。省略时系统只按路由选一次，多网卡、同网卡多地址或默认路由不在上级网段时可能选错，端口是临时的，之后不再重选
- 使用说明在相关介绍处补上头文件定义和函数原型

## [1.0.0] - 2026-12-09

### 新增

- 提供 Windows、Linux、HI3511C 三平台调用示例，并附带对应的 Release 动态库
- Server 与 Client 按公开接口打开；下级注册并核对目录后拉流，上级点播按 routes(点播映射) 转发
- Windows 用 cl，Linux 用 gcc，HI3511C 用 arm-linux-musleabi-gcc

### 变更

- Client 的 Open 打开后发出 REGISTER，并把 routes 写入点播映射
- 示例在 CLIENT_REGISTER_STATE 中打印上连成功或失败原因
- 更新 Windows、Linux、HI3511C 的 Release 库
