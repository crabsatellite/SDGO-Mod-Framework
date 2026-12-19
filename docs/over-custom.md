# Three enhancement systems, one client

[简体中文](over-custom.zh-CN.md) · [Back to the feature index](../README.md) · [Friend unit gifts](friend-unit-gift.md)

Run **OC (Over Custom), G改 1.0, and G改 2.0 (current custom parts)** inside one client. The server owner chooses one system for the whole server or lets each room select its own system.

![OC and G改 2.0 / G改 1.0 switching in the same client](room-systems-demo.webp)

- **Who configures it:** The server owner sets the server mode in **SDGO Mod Manager** (and optionally provides a G改 1.0 rule file or custom growth overrides). Players enhance units and pick room systems directly inside the game.
- **Data safety:** OC profiles, G改 1.0 loadouts, and G改 2.0 parts are stored in separate tables. Native G改 2.0 custom-parts tables are never overwritten, so switching modes or disabling the Mods preserves every system's data.

## Three systems overview

Each owned unit keeps its own OC profile (normal points for speed, HP, attack, defense, agility, and special; Over points from the OVER CUSTOM challenge; an optional EX ability; and GP-based resets) alongside its G改 1.0 and G改 2.0 slots.

| Mode (`生效的强化体系`) | What battles use | Owned-unit records sent to clients | OC profile status |
| --- | --- | --- | --- |
| `current` (default) | Current custom parts (G改 2.0, `UnitSkill_1..4`) | Native, unchanged | Stored, inactive |
| `oc` | OC allocation deltas & EX ability | OC payload in reserved area; four custom-skill slots hidden in World records | Active |
| `room` (per room) | `!oc` room → OC deltas & EX; `!g1` room → G改 1.0 slots; other / `!g2` rooms → G改 2.0 custom parts | Carries OC payload and G改 1.0 slots alongside native custom-skill slots | Active in `!oc` rooms |

## Server owner setup in Manager

1. **Install the carrier dependency:** OC requests ride the authenticated friend-gift channel. Ensure `friend_unit_gift_server` is installed on both **AgentServer** and **WorldServer**, and `friend_unit_gift_client` is included in the client package. The gift feature itself (**`启用好友机体赠送`**) can remain disabled.
2. **Configure WorldServer:** Open **SDGO Mod Manager** → **`OC 六维强化 · World 服务端`** (`oc_custom_server`):
   - Turn on **`启用 OC 六维强化`** (enable OC six-stat enhancement).
   - Set **`生效的强化体系`** (active enhancement system) to `oc` (whole server uses OC) or `room` (rooms choose between OC, G改 1.0, and G改 2.0).
   - Optionally adjust **`达到 OC EX 的奖励道具`** (EX reward item, default `3240013` — **`EX能力修改器`**; `0` disables the completion grant).
   - Save and restart all WorldServers. The database tables and unit growth mapping initialize automatically.
3. **Configure BattleServer:** On every BattleServer, open **`OC 六维强化 · 对战服务端`** (`oc_custom_battle`), confirm **`启用 OC 对战属性`** (enable OC battle stats) is on, save, and restart BattleServer.
4. **Optional G改 1.0 rules:** To offer G改 1.0 in `room` mode, place `g1_attributes.tsv` in the WorldServer Mod folder (`sdgo/mods/oc_custom_server/`) and restart WorldServer (see [The G改 1.0 rule file](#the-g改-10-rule-file)).
5. **Distribute client files:** Confirm **`OC 六维强化 · 客户端`** (`oc_custom_client`) has **`启用 OC 界面`** (enable OC UI) on (default), and distribute the server owner's client package or update. In `current` mode, the client factory stays completely native.

## Player factory and room walkthrough

### EXP transfer

Open **经验值转换** in the factory. The left panel shows the active unit's level and progress. Its two buttons separate spending full cans from filling empty ones. Single-can transfers remain available.

The two EXP-can actions slide in with the original side panel. You can close the editor with its close button or Esc, switch factory tabs, or use the upper-right return button directly. Leaving discards the current preview. The server settles requests that have already been submitted.

- **批量使用经验罐** lets you gain one level, target a specific level with the level controls or reach the normal cap of 12. Automatic selection minimizes excess EXP first and can count second. Remaining EXP carries into the new level. A shortfall appears if your inventory cannot cover the target.
- To combine sizes manually, enter counts for the 200, 1,000, 1,500 and 5,000 EXP rows or use their plus and minus buttons. Check the projected level, progress and quantities before confirming. Rentals and units already at the normal cap cannot use the batch action. EX follows the game's event rules.
- **填充空经验罐** fills whole cans at one GB per EXP. Two 200 cans and one 1,000 can cost 1,400 GB. Check the total and remaining balance before payment. Full cans go into inventory for any eligible unit. M currency, capsule coins and stored EXP remain untouched.
- Choose **返回修改** to edit a selection. The server rechecks ownership, balance, growth costs and stocks. If they change, review the updated values and select again.

![Selecting cans, reviewing costs and previewing a level increase](experience-cans-demo.webp)

Update WorldServer before clients and enable the OC and friend-gift transport modules on both sides. All three enhancement modes support this page. The new buttons stay hidden on older servers. The server's growth table supplies the thresholds.

### Factory **`终极强化`** (Over Custom) tab

Set the unit you want to enhance as your active unit and enter the factory (**`整备室`**). When the server runs `oc` or `room` mode, the factory becomes a dual-system factory with the **`终极强化`** tab right after **`特殊扩张`**. Every other native tab keeps its own layout and data.

![Normal and OC points remaining as attack points are spent](oc-remaining-points-demo.webp)

1. **Normal & Over point budget:** The top counter shows **`强化点数`** as `remaining normal + remaining Over` (for example `4+0`). Units gain 1 normal point per level from level 5 up to their normal maximum level (Lv 6–8 depending on unit). While below OC level 9, OC level follows the unit's native level.
2. **Allocate points:** Click a stat arrow next to **`推进力`** (speed), **`耐久力`** (HP), **`攻击力`** (attack), **`防御力`** (defense), **`机动力`** (agility), or **`必杀技`** (special) and confirm the prompt. The hexagon draws dark green (base stats), light green (with normal points), and yellow (with Over points). Once normal points are spent and OC level is 9 or higher, arrows allocate Over points.
3. **Place challenge items (**`强化道具`**):** Click **`强化道具`** on the right to browse owned challenge items (such as `成功率+100%` or `等级保护`). Click up to three different items to place them in the left **`道具`** slots, or click **`移除`** to take one off. Cancelling a challenge consumes nothing. Click **`六维图`** to return to the radar while keeping your item picks.
4. **OVER CUSTOM challenge (**`终极强化挑战`**):** When the unit reaches its normal maximum level with a full EXP bar, **`终极强化挑战`** glows. Click it to check the target level (`OVER CUSTOM1` through `OVER CUSTOM EX`), failure rules, and checked items, then click **`开始`** to roll. Success grants Over points; failure drops the OC level back to the normal maximum unless a level-protection item was used. Native level and EXP never change.
5. **Select EX ability (**`Ex`**):** After reaching `OVER CUSTOM EX`, pick one of the eight EX abilities—or click **`Ex`** on the allocation page for an existing EX unit. Both initial selection and switching consume one **`EX能力修改器`** (`EX ability modifier`), and the current ability cannot be reselected. Cancelling consumes nothing, and resetting points preserves your EX ability.
6. **Reset points:** Use the bottom button—**`基本强化点数还原`** below OC level 9 (resets normal points) or **`终极强化还原`** at level 9+ (resets Over points)—and confirm the GP cost.

![Native entry animation on the OC page](oc-page-entry-demo.webp)

![OC EX ability selection and equipped state](oc-ex-selection-demo.webp)

### **`强化部件`** tab (`G改 2.0` and `G改 1.0`)

When the server offers G改 1.0 in `room` mode, the native **`强化部件`** tab displays **`G改 2.0`** and **`G改 1.0`** switch buttons below the left panel (the active mode is marked `●`, and the header reads **`强化部件 · G改 2.0`** or **`强化部件 · G改 1.0`**):

![Switching parts categories between G改 2.0 and G改 1.0](oc-parts-switch-demo.webp)

- Click **`G改 1.0`** to edit that unit's separate 4-slot G改 1.0 loadout using the server's G改 1.0 skill categories.
- Double-click or drag skills into empty slots (all slots must share one category; no duplicate skills; slots 3–4 require `Normal_MaxLv` 3–4).
- Click **`设置保存`** to save, **`还原`** to discard unsaved picks, or **`强化槽初始化`** to reset all G改 1.0 slots (first reset is free; later resets cost GP unless an active operator skill waives it).
- G改 2.0 and G改 1.0 loadouts are completely independent and take effect immediately on your next battle.

### Unit information card (**`机体信息`**)

Opening **`机体信息`** on any owned unit or another player's active sortie unit expands the native popup into three columns: model/details/level on the left, weapons/basic skills/G改 1.0 parts in the middle, and the OC six-stat radar (with native `I`–`IV` normal-point indicators) plus G改 2.0 parts on the right.

![The same unit’s radar before and after one normal attack point](oc-inspection-radar-demo.webp)

![Full unit inspection card showing the unit, weapons, skills, radar and both sets of parts](oc-unit-information-demo.webp)

Both the owner and other players see the exact same server projection. Units without an OC profile show base stats and existing parts without creating a profile.

## Room systems

When **`生效的强化体系`** is set to `room`, each room's title decides which system applies in battle:

| Title command | System | What applies in battle |
| --- | --- | --- |
| (none) or `!g2` | G改 2.0 | Unit's current custom parts (`UnitSkill_1..4`); OC deltas and EX do not apply |
| `!oc` | OC | OC HP/attack/defense/EX on BattleServer, plus OC speed/agility/special/EX on the local client; custom parts do not apply |
| `!g1` | G改 1.0 | Unit's G改 1.0 slots replace custom parts; OC deltas and EX do not apply; units without G改 1.0 slots play with empty parts |

- **Create room **`体系`** row:** Ordinary PvP and AI battle create windows add a **`体系`** selector below the minimap. Clicking the arrows cycles **`G改 2.0`**, **`OC`**, and **`G改 1.0`** (only the first two if G改 1.0 is not configured) and automatically adds or removes `!oc` / `!g1` in the room title.
- **Room commands:** `!oc`, `!g1`, and `!g2` follow the shared [room command grammar](room-commands.md) and combine with commands like `!ai` or `!rand` (separated by spaces; if both `!oc` and `!g1` appear, `!oc` wins). With [long room titles](room-titles.md), commands work anywhere in the full title.
- **List marks & room badge:** The room list prefixes rooms with **`【OC】`**, **`【G改1】`**, or **`【G改2】`**. Inside a waiting room, a cyan-framed badge below the room name displays **`体系：OC`**, **`体系：G改 1.0`**, or **`体系：G改 2.0`** for both host and guests.

![Guest view of the room badge with random teams on and off](oc-room-badge-demo.webp)

## Owner rule files (copy-pasteable examples)

### The G改 1.0 rule file

Create `g1_attributes.tsv` in the WorldServer Mod folder (`sdgo/mods/oc_custom_server/g1_attributes.tsv`, UTF-8, tab-separated, `#` for comments), then restart WorldServer.

```tsv
# category	<type_index 0..11>	<name (max 14 chars)>
# skill	<skill_id 30001..31023>	<type_index>	<kind>	<unit_lv>	<user_lv>	<premium 0/1>	<reset_gp>
category	0	战斗型
category	1	机动型
skill	30001	0	0	1	1	0	1000
skill	30002	1	0	2	5	0	1500
```

- **Rules:** Category indices must start at `0` without gaps (up to 12 categories). Skill IDs (`30001`–`31023`) must exist in `tbl_UnitCustomSkill` and the client skill table; each skill may appear only once.
- **Updates & errors:** Changing the file updates `sdgo_mod_g1_Rule` on the next request without removing already-equipped G改 1.0 skills (changing them under new rules requires a reset). Invalid files log `g1_attributes.tsv rejected` with the line number and leave G改 1.0 unavailable while OC and G改 2.0 keep working.

### Unit growth rows

Each unit's per-point OC stat gain comes from a row in `tbl_CustomRev` (`1010001`–`1010012`). At every WorldServer startup, each unit is assigned a row in priority order:

1. Listed in `oc_growth_overrides.tsv` → uses the specified `CustomNumber`.
2. In the original OC catalog (472 units) → uses its original OC row.
3. All other units → uses the grade formula `1010000 + unit_grade (1..4)`.

Create `sdgo/mods/oc_custom_server/oc_growth_overrides.tsv` (UTF-8, tab-separated, `#` for comments, optional header) to customize specific units, then restart WorldServer:

```tsv
UnitNumber	CustomNumber
15100	1010008
15210	1010010
```

- Removing a unit (or deleting the file) restores its original or formula row at the next restart; existing allocated points stay and scale with the new row.
- Unknown unit IDs or missing `tbl_CustomRev` rows are skipped and counted as rejected; malformed lines (non-numbers, missing columns, duplicate units) reject the entire file with `oc_growth_overrides.tsv rejected` in the World log. Each startup logs an `oc growth:` summary line.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| No **`终极强化`** tab in the factory | Confirm World **`启用 OC 六维强化`** is on, **`生效的强化体系`** is `oc` or `room` (not `current`), and **both** `friend_unit_gift_server` (Agent & World) and `friend_unit_gift_client` are installed. Check the World log for `oc schema` and the client log for `oc original windows`. |
| Battle stats did not change | Check the BattleServer log for `oc applied uid=...` and `oc room system=...`, and the client log for `oc mobility applied` and `oc room view keeps`. |
| Wrong system in `room` mode | Commands must be separated by spaces (`!oc3` or `room!oc` are ignored). Check BattleServer `oc room system=... title="..."` and client `oc room view system=...`. |
| No **`G改 1.0`** option in create-room **`体系`** or **`强化部件`** | Check that `g1_attributes.tsv` is in `sdgo/mods/oc_custom_server/` and valid. Check the World log for `ready:` or `g1_attributes.tsv rejected`. |
| **`强化部件`** still shows G改 2.0 categories after clicking **`G改 1.0`** | Check `g1 native:` in the client log; switches wait until an active save, reset, or drag finishes. |
| **`OVER CUSTOM`** / **`终极强化挑战`** stays dim | The unit has not reached its normal maximum level or its EXP bar is not full, or it is already `OVER CUSTOM EX`. |
| **`道具`** slot shows a label without a 3D model | Check `oc item model slot` in the client log; the model files must exist in the client package. |
| Inspection card differs between viewers | Wait for loading to finish; use Manager's **`复制给 AI 配置 / 排查`** (Copy for AI setup / troubleshooting) or **`发现 Bug，复制报告`** (Found a bug, copy report) with client/World Mod versions, entry point, and anonymized screenshots of both views. |

## Technical details

### Native scope, damage, and EX math

- **Server vs. client split:** BattleServer adds OC HP (first form), attack, and defense per form after `FUN_004D6790` (`oc_custom.battle_set_unit_stat`, `__stdcall`, `RET 0x1C`) and clamps to `oc_custom.battle_grade_caps`. Because the attacking client computes special damage and movement, `oc_custom.client_unit_derive_call` and `oc_custom.client_add_player` add speed/agility deltas to `+0xB64`/`+0xB6A` (and restore copies `+0xD5C`/`+0xD5E`) before `FUN_00675850`, and three client hooks (`oc_custom.special_melee_damage_store`, `oc_custom.special_ranged_scaled_base`, `oc_custom.special_packet_bonus`) replace weapon damage (`+0x6C`) with `min(damage + delta, 7950)` for local-player attacks only (`BattleSpecial=0` disables).
- **EX abilities:** Attack and defense add `trunc(base_stat * 0.03f)` (float32) before caps. Client native EX calculation adds +3 levels to mobility/boost/movement, +7 levels to quickstep, +700 lock-on range, and +7 base boost recovery (+7/60 per frame). `ex_info`/`ex_set` lock ownership, profile, and inventory atomically and consume `3240013` (accepting item type 9 and legacy type 5). Carrier upper flags nibble passes EX to byte `+13` of the battle stat block (cleared by native mode 4).

### Wire protocol and record carrier

- **Unit record (`_UnitData`, 0x99 bytes):** Uses the 25-byte reserved gap at `+21..+45`. Version 1 stores `'O' 'C'`, flags (`1` = OC mode, `2` = profile present, `4` = `carrier_room_rule`), OC level, totals, six `int16` deltas, revision, and checksum; in `oc` mode the four custom-skill slots at `+138` are cleared in World sends (`oc_custom.world_send` patching `0x8F2`, `0x9B4`, `0x699`, `0x5C1`). Version 2 (`flag 8`, `carrier_g1_profile`) packs OC deltas plus 10-bit skill offsets from `30000`.
- **Battle-side sync:** After an OC/G1 save, `oc_custom.world_req_user_info` replays `0x5C1` to peers and `oc_custom.world_req_battle_end_user` patches `0x4A9` (`+0x2B`). On BattleServer, `oc_custom.battle_loadout_normal` and `oc_custom.battle_loadout_deck` (plus client `oc_custom.client_battle_loadout_copy`) select the room's four skills in battle-unit `+0x644` before skill construction without altering the account record.
- **Lobby extensions (`0x1000..0x10FF` via `SdgoFriendUnitGiftRegisterExtensionV1` / `SdgoFriendUnitGiftClientExtensionSendV1`):** `0x1000` mode (`kModeFlagRoomRule`, `kModeFlagG1`), `0x1001` profile, `0x1002` normal alloc, `0x1003` Over alloc, `0x1004` challenge, `0x1005` reset cost, `0x1006` reset, `0x1007` level-eligible challenge items (max 10), `0x1008` all owned OC items, `0x1009..0x100D` G改 1.0 rule page / categories / loadout / equip / reset (`sdgo_mod_g1_Rule`, `sdgo_mod_g1_UserUnitSkill`, `sdgo_mod_g1_Set`, `sdgo_mod_g1_GetResetCost`), `0x1010` read-only `information` (`sdgo_mod_oc_UnitProfile` SELECT without `EnsureProfile`), plus `ex_info`/`ex_set`.

### Client layouts and hooks

- **OC UI layouts:** Reuses `uirs\0800.uir` (OC tab page), `uirs\0794.uir` (allocation, shifted 40 px up; `CustomIcon` draws 4 pre-transformed hexagons via `oc_custom.client_multi3d_draw` after `FUN_00C6DEA0`), `uirs\0792.uir` (item grid, `0xA02` selection, `gdrs\0117.gdt` fallback models `mdrs\2977.mod` / `mdrs\2952.mod`), `uirs\0813.uir` (challenge), `uirs\0819.uir` (confirmation), `sprs\8525-8528.spr` (`OverCustomBtn` at 37,250), `sprs\8997..9003` (lit levels), `sprs\8486` (NONE frame), and text IDs `126262..127192`.
- **Key client hooks:** `oc_custom.client_upgrade_init/update/callback/vtable`, `oc_custom.client_tab_menu_*` (`OverCustomRadio`, skin `8467`, 125 px spacing, +16 px selected lift), `oc_custom.client_header_*` (`uirs\0804.uir`, `0x2342`), `oc_custom.client_factory_*` (`uirs\0803.uir`), `oc_custom.client_inventory_update`, `oc_custom.client_room_list_update` (`CServiceRoomList`), `oc_custom.client_titlebar_update` (`OcRoomSystemStatic`, 133×27 at `y=59`, `sprs\11448.spr`), `oc_custom.client_make_room_event` / `oc_custom.client_make_room_ai_event` (`sprs\17915`–`17920`).
- **G改 1.0 client:** Reloads `CAttributeMgr` (`gdrs\0261.gdt` / `0263.gdt`, `uirs\1252..1254.uir`, skill text `gdrs\0234.gdt`) and redirects save (`0x591` → `0x100B`) and reset (`0x867` → `0x100C`).

### Automated verification

- Offline contracts: `game_test_room_switch_offline`, `oc_room_system_offline`.
- `tools\game_test.py prepare` flags: `--room-switch`, `--oc-allocate`, `--oc-panel`, `--oc-challenge`, `--oc-special`, `--oc-room`, `--g1-room`, and `SDGO_TEST_THREE_MODE_VALIDATION=1` (`[native_effects]` `g2`/`g1`/`oc` assertions).
