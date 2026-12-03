# 网络诊断（发包日志）

[English](net-probe.md) · [返回功能目录](../README.zh-CN.md)

开发诊断工具，用于记录客户端发出的 TCP 与 UDP 封包以便分析协议。默认关闭。

| mod | 运行在 | 负责 |
|---|---|---|
| `net_probe` | 客户端 | 整个功能 |

## 安装与设置

在 SDGO Mod Manager 中点击左下角**「显示开发信息」**，进入**「游戏功能」**开启**「网络诊断」**，重启客户端后生效。使用 [FRP 联机](frp-distribution.zh-CN.md)时请保持关闭，因为两者都会挂钩 `sendto`。

如需调整记录上限，可进入**「网络诊断」** → **「设置」**修改以下参数，点击**「保存设置」**并重启客户端：

| Manager 选项 | 键 | 默认值 | 范围 | 含义 |
|---|---|---|---|---|
| **每个消息最大日志数** | `MaxPerOpcode` | `60` | `0`–`100000` | 每种消息编号最多记录的封包数量 |
| **每条日志记录字节数** | `DumpBytes` | `64` | `0`–`65535` | 每条日志最多输出的十六进制字节数 |

## 日志示例

封包记录写入 `sdgo\logs\sdgo.log`：

```text
net_probe: probing TCP on, UDP on; first 60 packets per opcode
net_probe: T op 0931 size 12 #1: 31090000 01000000 00000000
net_probe: U op 0012 size 48 #1: 12000000 ...
```

`T` 表示 TCP 发包（`net.send_packet`），`U` 表示 UDP 发包（`sendto`）。日志依次显示 16 位消息号（opcode）、封包总字节数、该消息号的第几条计数以及截断后的十六进制内容（超过 `DumpBytes` 时末尾带 `...`）。

## 技术细节

`net_probe` 通过 `HookCode` 挂钩客户端的 `net.send_packet`（传输封装前的明文 TCP 负载），并通过 `HookImport` 挂钩 `ws2_32.dll!sendto`（发往进程的 UDP 对战流量）。少于 2 字节的数据忽略；其余读取前两字节作为小端 16 位 opcode，在临界区保护下按 `(channel, opcode)` 计数，并以每 4 字节一组输出十六进制转储，每种 opcode 最多记录 `MaxPerOpcode` 条。
