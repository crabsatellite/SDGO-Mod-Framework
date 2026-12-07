# Newcomer protection

[简体中文](newcomer-protection.zh-CN.md) · [Back to the feature index](../README.md)

Newcomer protection is an optional Battle-server Mod that lets a server owner boost **maximum/current HP** and **ordinary weapon damage** (`1`–`10`×, default `2`×) for selected players in both missions and PvP.

- **Server owner configures:** target players and multipliers per BattleServer under **`服主工具`** (Owner tools) → **`新手保护`** (Newcomer protection).
- **Players do:** nothing—the client companion **`新手保护 · 客户端`** (`newcomer_protection_client`) is enabled automatically via the server owner's client package or update to sync 32-bit server max HP with no per-player setting required.
- **Privacy & scope:** Protected rosters stay solely in each BattleServer's local `config.ini`, never in public releases or player packages. Other players, AI units, special attacks, defense, movement, and life counts stay on native rules.

## Configure in Mod Manager

Repeat these steps for every BattleServer process that should apply protection:

1. Open SDGO Mod Manager and make sure your BattleServer directories are added and have `newcomer_protection` installed.
2. Open **`服主工具`** (Owner tools) → **`新手保护`** (Newcomer protection).
3. On first use, expand **`第一步：设置配置文件与游戏／服务器路径`** (Step 1: Set config file & game/server paths; labeled **`工作目录与配置文件路径（点此修改）`** once configured), browse to **`本服 WorldServer.ini（读取玩家名称，不修改数据库）`** (Server `WorldServer.ini` — read-only for pilot names), and click **`保存位置设置`** (Save location settings).
4. Under **`对战服务进程`** (Battle service process), choose the BattleServer to configure.
5. Configure the policy:
   - **`启用新手保护`** (Enable newcomer protection): check to turn protection on for this BattleServer (off by default).
   - **`生命倍率（1=原版，2=两倍）`** (Health multiplier: 1 = native, 2 = double): `1`–`10` (default `2`, supports decimals; labeled **`生命倍率（1–10 倍，1 = 原版，2 = 两倍）`** in Game features settings).
   - **`普通武器伤害倍率（1=原版，2=两倍）`** (Ordinary weapon damage multiplier: 1 = native, 2 = double): `1`–`10` (default `2`, supports decimals; labeled **`普通武器伤害倍率（1–10 倍，1 = 原版，2 = 两倍）`** in Game features settings).
6. Under **`本服保护名单`** (Server protection roster), type a pilot name in the **`输入玩家名称后回车或点击查找`** (Enter player name and press Enter or click Find) box, click **`查找玩家`** (Find player), pick the matching account from the dropdown, and click **`加入保护名单`** (Add to protection roster). Use **`移除`** (Remove) next to any entry to drop it.
7. Click **`保存本服设置`** (Save server settings), then **restart that BattleServer process** for the changes to take effect.

## Walkthrough: onboarding and graduating a new friend

1. **Onboarding:** A friend joins your server for the first time. In **`服主工具`** → **`新手保护`**, pick Battle channel 1 under **`对战服务进程`**, tick **`启用新手保护`**, keep **`生命倍率（1=原版，2=两倍）`** and **`普通武器伤害倍率（1=原版，2=两倍）`** at `2`, search their pilot name with **`查找玩家`**, click **`加入保护名单`**, and click **`保存本服设置`**. Repeat for Battle channel 2 if your server has multiple channels, then restart those BattleServers.
2. **Graduating:** Once your friend is comfortable with the game, reopen **`新手保护`**, click **`移除`** next to their name (or uncheck **`启用新手保护`** if no one else needs it), click **`保存本服设置`**, and restart the affected BattleServers. Native HP and weapon damage return immediately with no database changes needed.

## How protection behaves in battle

- **HP multiplier:** Applied to native max and current HP after room enhancement and life-budget rules; `newcomer_protection_client` automatically synchronizes the server-advertised 32-bit maximum HP into mission, PvP, 4-unit deck, respawn, and internal form-switch records (beyond the native 16-bit cap) so HUD and roster HP gauges decrease smoothly with remaining HP.
- **Ordinary weapon damage multiplier:** Applied in the server's native damage handler after checking the original per-hit input cap, then passed through native shields, kills, deaths, and settlement.
- **Unchanged systems:** Special attacks, movement speed, defense, and number of lives keep native rules; inventory, unit definitions, and player database records are never modified.

## Troubleshooting

- **Panel says `请先在 Battle 服务端安装新手保护模组`:** Ensure the BattleServer folder has the `newcomer_protection` component installed in Manager.
- **Player search returns nothing:** Check that **`本服 WorldServer.ini（读取玩家名称，不修改数据库）`** under **`工作目录与配置文件路径（点此修改）`** points to a valid `WorldServer.ini` and click **`保存位置设置`**.
- **Protection did not apply in-game:** Remember to configure **each** BattleServer channel hosting rooms, click **`保存本服设置`**, and **restart** those BattleServer processes.

## Technical details

- **Configuration file:** Settings are stored per BattleServer in `sdgo/mods/newcomer_protection/config.ini` under `[settings]`:
  - `Enabled` (`false` by default)
  - `HealthMultiplier` (`2`, range `1`–`10`)
  - `AttackMultiplier` (`2`, range `1`–`10`)
  - `ProtectedAccounts` (comma-separated integer account IDs, max `256` valid accounts / `2047` chars; managed via the **`新手保护`** panel under **`开发者选项`** (Developer Options) if inspected directly)
- **Server-only execution:** `WorldServer.ini` is opened read-only purely to resolve pilot names to account IDs. Max/current HP scaling runs once after human unit construction, room enhancement, and life-budget calculation; respawns preserve the scaled max HP. Ordinary weapon damage scales server-side before shield/death/settlement checks while the special-attack branch is left unscaled.
