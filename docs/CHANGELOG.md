# 变更记录

## 1.0.0 — 2026-12-09

### yy

- 提供 Windows、Linux、HI3511C 三平台调用示例，并附带对应的 Release 动态库
- Server 与 Client 按公开接口打开；下级注册并核对目录后拉流，上级点播按 routes 转发
- Windows 用 cl，Linux 用 gcc，HI3511C 用 arm-linux-musleabi-gcc，不依赖 CMake，不引用网关目录里的文件
