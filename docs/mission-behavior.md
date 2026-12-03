# Mission behavior profiles

[简体中文](mission-behavior.zh-CN.md) · [Back to the feature index](../README.md)

Mission behavior profiles let a server owner switch both the game client and every Battle channel in a server group between two paired mission behaviors from one page:

- **`OC（默认）`** (OC — default): restores verified historical OC Boss AI bindings and older mission NPC spawn differences while keeping current missions and rewards intact.
- **`G改（现有）`** (GCO / current G改 behavior): keeps the current client and server mission data unchanged.

| Component | Installed on | Role |
|---|---|---|
| `mission_behavior` | Every participating client | Applies the selected profile's client M1 AI bindings |
| `mission_behavior_server` | Every Battle channel in the group | Applies the selected profile's mission NPC-row differences |

- **Server owner configures:** target client + Battle server group, `profile.bin` import, profile selection, and player package export under **`服主工具`** (Owner tools) → **`任务行为`** (Mission behavior).
- **Players do:** close the game, import the owner's configuration ZIP via **`导入功能扩展包`** (Import Feature Pack), and restart normally (or receive the same files through the server owner's client package or update).

## Profile scope

### `OC（默认）` (Default)

Restores only the verified historical differences supported by the paired reference:

- **12 M1 client Boss AI bindings** in **`燃烧的新都市`** (M1), restoring HP-driven map-special AI selection outside Very Easy (Very Easy keeps its current binding).
- **1,198 mission NPC-row differences** across 18 difficulty modes in five mission groups: **`危机的时间限制`** (G2), **`决战月面要塞`** (G5), **`荣光的扎夫特`** (G7), **`宇宙要塞阿巴瓦·空`** (G15), and **`高达捕获作战`** (G17).

Original Boss HP thresholds and special limits remain unchanged; no unlimited-SP rule is added. Missions outside this scope keep current G改 data, all 39 missions stay installed, and rewards, reward multipliers, and unit stats are unchanged.

### `G改（现有）` (Current)

Keeps the shipped client and server mission data and M1 bindings as-is without modifying game archives or databases. Use this when you prefer current mission behavior or have not imported an OC `profile.bin` bundle.

## Configure a server group in Mod Manager

Always configure the entire group on **`服主工具`** (Owner tools) → **`任务行为`** (Mission behavior) rather than editing individual Battle channels separately:

1. Ensure matching `mission_behavior` (client) and `mission_behavior_server` (every Battle channel) components are installed and enabled.
2. Open **`服主工具`** (Owner tools) → **`任务行为`** (Mission behavior).
3. Under **`同步目标`** (Sync targets), select your **`客户端`** (Client) and the **`服务端组`** (Server group) containing every participating Battle channel.
4. If **`配置状态`** (Configuration status) shows no ready OC bundle, browse for your matching `profile.bin` under **`服主任务配置`** (Owner mission config) and click **`导入服主任务配置`** (Import owner mission config).
5. Under **`选择行为`** (Choose behavior) / **`行为版本`** (Behavior profile), pick **`OC（默认）`** or **`G改（现有）`**.
6. **Stop the selected client and all Battle channels in the group**, then click **`应用到客户端和全部战斗频道`** (Apply to client and all battle channels). Manager blocks partial groups, disabled components, stale edits, or running processes, and rolls back touched files if a write fails.
7. Restart the client and every Battle channel in the group.

## Distribute the configuration to players

Generic framework releases do not include an owner's `profile.bin`. Once the client and every Battle channel in the group match:

1. On the same **`任务行为`** (Mission behavior) page, click **`导出玩家配置包`** (Export player config package) to download `SDGO-mission-behavior-client.zip` (containing the selected `config.ini`, validated client `profile.bin` when needed, and `mission_behavior`).
2. Players close the game, open Mod Manager on **`游戏功能`** (Game features), click **`导入功能扩展包`** (Import Feature Pack) to install the ZIP, and launch the game normally.

## Example: Training Server OC rollout

1. A server owner builds `training-profile.bin` from their Training Server's paired native client and server mission data.
2. In Mod Manager under **`服主工具`** (Owner tools) → **`任务行为`** (Mission behavior), they select the Training Server client under **`客户端`** and all Battle channels under **`服务端组`**.
3. They choose `training-profile.bin` and click **`导入服主任务配置`**, select **`OC（默认）`**, stop the client and every Battle channel, and click **`应用到客户端和全部战斗频道`**.
4. After restarting the Battle channels and testing the client, they click **`导出玩家配置包`** and send `SDGO-mission-behavior-client.zip` to players, who install it with **`导入功能扩展包`** (Import Feature Pack) (sending a raw `.bin` alone does not install the matching client configuration).

> Note: [Map and mission import](map-import.md) adds new custom maps and missions, whereas **`任务行为`** switches between OC and current behavior on existing missions.

## Troubleshooting

- **OC shows unavailable or missing bundle:** Import the matching `profile.bin` under **`服主任务配置`** (`G改（现有）` remains usable without a bundle).
- **Baseline mismatch error:** Generate a fresh `profile.bin` from your current client and server mission data rather than reusing a bundle from another server or data build.
- **`导出玩家配置包` refuses to export:** Select the complete **`服务端组`** and click **`应用到客户端和全部战斗频道`** again so the client and every Battle channel report the same profile and bundle hash.
- **No change in-game:** Confirm players imported the latest ZIP via **`导入功能扩展包`** (Import Feature Pack) and restarted both the client and all Battle channels.

## Technical details

- **Process-local patches:** Both `mission_behavior` and `mission_behavior_server` patch process-local native mission records at startup without writing SQL or modifying game archives.
- **M1 & opcode scope:** The 12 M1 client bindings consist of 10 `Boss001` bindings and 2 `Boss002` bindings. Unverified historical `Clear` opcodes keep their current values and are never overwritten.
- **Bundle validation:** `profile.bin` carries bounded plain mission-row differences and SHA-256/baseline integrity metadata (no account data, database credentials, or local paths). Filenames are ignored—codec layout, integrity, and target baseline are verified on import.
- **Preserved config files:** Both `config.ini` and `profile.bin` are declared `configuration_files`, so framework updates and uninstalls preserve existing target-side bytes while importing a newer owner package intentionally replaces them.
