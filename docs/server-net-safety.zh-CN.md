# 服务端网络缓冲池与解包线程安全修复

[English](server-net-safety.md) · [返回功能目录](../README.zh-CN.md)

修复多玩家并发操作保管库、机库或其他高频封包时，服务端发送缓冲池竞争（堆破坏 `0xC0000374`）以及 AgentServer 工作线程共用解包缓冲导致互相串写/卡死的问题。

| Mod | 宿主 | 作用范围 |
|---|---|---|
| `server_net_safety` | `AgentServer`、`WorldServer` | 发送缓冲池加锁与 Agent 解包缓冲隔离 |

## 修复内容

- **全局发送缓冲池同步（`AgentServer`、`WorldServer`）：** 原版 `AllocSendBuffer` 与 `FreeSendBuffer` 在多线程环境下无锁访问/扩容全局池向量，并发收发大包易触发堆破坏；Mod 使用 `SRWLOCK` 对两个入口加锁保护。
- **Agent 工作线程解密缓冲隔离（`AgentServer`）：** 原版 `RecvClient` 处理 `0x65`/`0x66` 加密包时让所有工作线程共用同一块静态解包缓冲区，并发玩家会互相覆盖解码内容；Mod 自动将每个工作线程的解包目标切换到独立的 `thread_local` 缓冲区，杜绝跨玩家串写。
