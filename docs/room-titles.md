# Extended room titles

[简体中文](room-titles.zh-CN.md) · [Back to the feature index](../README.md)

Create and rename mission and PvP rooms with titles up to **128 characters (at most 512 UTF-8 bytes)** using the game's normal dialogs — with no extra ports, database changes, FRP rules or special launchers. Extended titles also let combined commands such as `!ai e2 a1 lv4 !rand` work past the native 20-byte limit.

| Host | Manager label | Mod ID | Default |
|---|---|---|---|
| Every participating client | **`长房名 · 客户端`** | `room_titles` | Off |
| Every serving Agent | **`长房名 · Agent`** | `room_titles_agent` | Off |
| Every serving Battle server | **`长房名 · 对战服务端`** | `room_titles_server` | Off |

## Owner deployment (4 steps)

All three components (Client, Agent, Battle) must be installed and switched on for long room titles to work:

1. Install the framework onto your client, Agent (`install_server.ps1 -Role Agent`), and Battle server directories using the [standard installers](setup.md).
2. Stop the client, Agent, and Battle server processes.
3. Open **SDGO Mod Manager** and switch on **`长房名 · 客户端`** (on the client), **`长房名 · Agent`** (on every Agent), and **`长房名 · 对战服务端`** (on every enabled Battle server) under **`游戏功能`** (Game features).
4. Start the servers and distribute the enabled client package to players.

## Player usage

- **Create a room:** Normal, AI, team and mission creation dialogs accept full long titles both on first open and after cancel/reopen (even when the title input box is already focused). Text wider than the visual edit box is kept rather than cut off.
- **Rename inside a waiting room:**
  - The inline waiting-room editor confirms on `Enter` and cancels on `Esc` (canceling restores the last server-confirmed full title).
  - Or click the room-title button to edit in the native settings dialog.
  - **Mode 10 (automatic mission creation):** Mode 10 creates an automatic initial title with no creation input box; once inside its waiting room, use the normal title dialog to set a long title.
- **View long titles:** Hover over selected room details in the lobby or mission rows to read overflowing text in full.
- **Combined room commands (`!ai`, `!rand`, etc.):** Updated `coop_ai`, `pvp_ai` and `room_random` read the confirmed full title, so commands like `!ai e2 a1 lv4 !rand` work anywhere in the 128-character title (see [combined commands](room-commands.md)). Plain prose in a title does not create new rules; if you select only `room-titles` in a publisher filter, remember to include the AI/random Mods separately if you use them.

## Compatibility & troubleshooting

- **Server confirmation before battle:** The client blocks starting a battle while a title edit is still awaiting server confirmation, preventing a mismatch between displayed rules and server-executed rules. If a submission fails, your edited text stays intact so you can retry.
- **Legacy clients & servers:** Clients without `room_titles` see a character-safe short title (`<= 20` bytes). An unextended server still accepts short titles that fit natively, while rejecting extended titles with an explanation instead of silently truncating commands.
- **Multi-channel Agent switching:** Switching channels to another Battle server behind the same Agent automatically negotiates capability on fresh room creation without manual resets.
- **In-memory lifetime:** Extended titles live in server memory only and clear when BattleServer restarts; disabling the three Mods returns immediately to native behavior.

## Technical details

- **Shared metadata & RTMD trailer:** `mods/room_metadata/common` provides the shared state and trailer framing (`0x444D5452` / `"RTMD"`). `room_titles_agent` strips a validated RTMD trailer before native dispatch (letting the native handler stamp the authenticated pilot) and restores it when forwarding.
- **CP874 short projection & Mode 10 ACK:** The client computes a character-safe native short projection via code page `874` (`20`-byte limit) alongside the UTF-8 trailer, and negotiates capability directly on Mode 10 auto-create ACK (`0x0640` / `0x0525`, plus lobby list packets `0x07FB` / `0x0A08` and settings/rename `0x09ED` / `0x050F` / `0x089E`).
- **Room identity & lifecycle:** Metadata keys combine server-instance epoch, room domain (Mission Team vs. Battle pool), creation generation and revision so native room storage is never resized; host transfers retain the title, stale updates are rejected, deletion clears the entry, and team-to-battle conversion copies metadata only from the verified source host.
- **Consumer C ABI:** Gameplay Mods (`coop_ai`, `pvp_ai`, `room_random`) query confirmed full titles through `include/sdgo/room_titles.h` without cross-DLL allocations. Native 20-byte addresses and architecture notes are documented in [developer notes (Chinese)](room-title-extension.zh-CN.md) and [native UI notes](investigations/room-title-native-ui.md).
