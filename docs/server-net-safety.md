# Server network pool & Agent decrypt safety fix

[简体中文](server-net-safety.zh-CN.md) · [Back to the feature index](../README.md)

Fixes server send-buffer pool heap corruption (`0xC0000374`) and AgentServer cross-client decrypt buffer races when multiple players concurrently open storage or hangar dialogs.

| mod | host | part |
|---|---|---|
| `server_net_safety` | `AgentServer`, `WorldServer` | send buffer pools + Agent decrypt isolation |

## What it fixes

- **Global send-buffer pool synchronization (`AgentServer`, `WorldServer`):** Native `AllocSendBuffer` and `FreeSendBuffer` share an unguarded global pool vector across worker threads, risking concurrent resize/use heap corruption under load. The Mod serializes both routines with an exclusive `SRWLOCK`.
- **Per-thread Agent packet decrypt isolation (`AgentServer`):** Native `RecvClient` (`0x65`/`0x66` encrypted frames) decrypts into a single shared static buffer across IOCP worker threads, causing concurrent clients to overwrite each other's decrypted packets. The Mod redirects the shared buffer destination cleanly into a thread-local buffer for every worker thread.
