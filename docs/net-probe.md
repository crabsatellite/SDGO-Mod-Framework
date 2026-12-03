# Packet logger (development)

[简体中文](net-probe.zh-CN.md) · [Back to the feature index](../README.md)

Logs the client's outgoing TCP and UDP packets for protocol analysis while developing mods. Disabled by default.

| mod | host | part |
|---|---|---|
| `net_probe` | client | the whole feature |

## Installation and settings

In SDGO Mod Manager, click **`显示开发信息`** (Show developer info), open **`游戏功能`** (Game features), enable **`网络诊断`**, and restart the client. Keep it switched off while using [FRP connectivity](frp-distribution.md): both mods hook `sendto`.

To adjust how much is logged, open **`网络诊断`** -> **`设置`** (Settings), edit the fields below, click **`保存设置`** (Save settings), and restart the client:

| Manager label | key | default | range | meaning |
|---|---|---|---|---|
| **`每个消息最大日志数`** | `MaxPerOpcode` | `60` | `0`–`100000` | maximum packets logged per opcode |
| **`每条日志记录字节数`** | `DumpBytes` | `64` | `0`–`65535` | maximum hex-dumped bytes per packet |

## Sample output

Packets are written to `sdgo\logs\sdgo.log`:

```text
net_probe: probing TCP on, UDP on; first 60 packets per opcode
net_probe: T op 0931 size 12 #1: 31090000 01000000 00000000
net_probe: U op 0012 size 48 #1: 12000000 ...
```

`T` marks TCP sends (`net.send_packet`); `U` marks UDP sends (`sendto`). Each line includes the 16-bit opcode, total byte size, per-opcode sequence number, and truncated hex payload (`...` when `size > DumpBytes`).

## Technical details

`net_probe` installs a `HookCode` detour on `net.send_packet` (capturing plain TCP payloads before transport framing) and a `HookImport` detour on `ws2_32.dll!sendto` (capturing outgoing UDP battle packets). Packets shorter than 2 bytes are ignored; otherwise the little-endian 16-bit opcode is read from the first two bytes, counted per `(channel, opcode)` under a critical section, and formatted in 4-byte hex groups up to `MaxPerOpcode` entries per opcode.
