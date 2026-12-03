# Original mission life limits

[简体中文](mission-lives.zh-CN.md) · [Back to Index](../README.md)

Lets server owners customize the per-match life count for each original co-op mission and difficulty separately (for example, 5 lives on Hard vs. 3 lives on Expert in Boss Rush), so different difficulties on the same map can use different values.

![Saving the life limit of one mission difficulty in Manager](mission-lives-manager.webp)

## Setup in Manager

1. Open **`原版任务生命次数`** (Original mission life limits), expand **`第一步：设置配置文件与游戏／服务器路径`** (Step 1: Set config file & game/server paths) / **`工作目录与配置文件路径（点此修改）`** (Working dir & config file paths — click to edit), set **`本服 WorldServer.ini（只读取原版任务目录）`** (This server's `WorldServer.ini`, read-only for stock mission list), and click **`保存位置设置`** (Save locations) so Manager loads the stock mission list and default life counts.
2. Select the target **`Battle 服务端`** (`BattleServer`) that has this Mod installed.
3. Enter a limit from `1` to `99` for each difficulty you want to override, or leave a field blank to keep the stock value.
4. Check **`启用生命次数覆盖`** (Enable life limit override) and click **`保存生命次数`** (Save life limits).
5. Restart that `BattleServer` so newly started missions use the updated counts. Other `BattleServer` channels keep their own independent settings.

## Manual `config.ini` example

To edit a `BattleServer`'s `sdgo/mods/mission_lives/config.ini` directly:

```ini
[settings]
Enabled=1
Rules=88018:5,3226025:6
```

- `Enabled=1` activates overrides (`0` restores stock life counts after restarting that `BattleServer`).
- `Rules` lists comma-separated `GameModeID:Lives` pairs (for example `88018:5,3226025:6`), with values from `1` to `99`.

## Technical details

- **Runtime override:** Each rule targets a specific difficulty by `GameModeID`. The Mod overrides the life count in memory when `BattleServer` loads the original mission registry, while life consumption, respawns, and mission failure remain handled by the native game flow.
- **Stock data preservation:** Original SQL rows and client archives are never modified. Disabling the override or clearing a difficulty and restarting `BattleServer` restores the stock database value.
- **Persistence:** Rules are saved in each `BattleServer`'s local `sdgo/mods/mission_lives/config.ini`, which is preserved across official programme updates.
- **Log verification & imported missions:** Check the log for `mission mode <id>: native lives <old> -> <new>` to confirm a difficulty was overridden on load. Imported missions continue to configure their life limits in [Map and mission import](map-import.md).
