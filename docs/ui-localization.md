# Chinese native interface text

[简体中文](ui-localization.zh-CN.md) · [Back to the feature index](../README.md)

`ui_localization` displays reviewed Thai/Korean controls, stock event acquisition descriptions, and selected long English system messages from the original client in Simplified Chinese — without altering native fonts, colors, layouts, or original resource archives.

![Chinese text on native capsule controls](ui-localization-demo.webp)

![Chinese stock acquisition descriptions](ui-localization-acquisition.png)

| Item | Details |
|---|---|
| Who configures it | Players (or owners when distributing a client package) |
| Where | Client (`ui_localization`) |
| Effect | Translates verified static UI controls, system messages and stock acquisition descriptions |

## How to enable

1. Players receive `ui_localization` with the server owner's client package or update.
2. Open **SDGO Mod Manager**, select your client under **`当前目录`** (Current Directory), and go to **`游戏功能`** (Game features).
3. Switch **`原生界面中文汉化`** (Chinese native interface text) on or off as needed.
4. Restart the game for the change to take effect.

## What is translated vs. preserved

| Category | Examples | Behavior |
|---|---|---|
| **Static native controls** | Custom capsule buttons (**`抽取扭蛋`**, **`扭蛋机槽初始化`**, **`关闭`**, **`自动开始`**), Factory Over Custom **`重置`** | Translated when matched at verified layout callers |
| **Stock acquisition descriptions** | Historical web/capsule event descriptions in the unit encyclopedia | Translated with original event dates preserved; owner-appended acquisition lines stay untouched |
| **Long system messages** | Reviewed native prompt/dialog text | Translated when both record ID and source text match |
| **Shop names & descriptions** | Shop items, options, unit previews | Handled by [shop localization](shop-localization.md) |
| **Preserved text** | `EXIT`, `SEARCH`, `ALL`, model codes, player names, chat, room titles, custom unit content | Never altered by this Mod |

- Custom unit, weapon and skill names and descriptions are authored in their custom content packages rather than this stock dictionary.

## Technical details

- **Verified callers & safety guards:**
  - Static UI phrases (`201` reviewed entries) are replaced only when `ui_localization.control_item` is called from `ui_localization.control_item_layout_caller`, keeping dynamic input, chat and room titles untouched.
  - System messages (`43` reviewed rows) are checked through the `GridData` (`ui_localization.grid_find`) hook and require both the exact record ID and source text; capsule error dialogs from verified `ShowNetworkErrorDialog` call sites (`ui_localization.message_dialog_init`) replace cryptic error keys/unhelpful stock quota text (`ERR_PICK_ITEMMACHINE_TYPE_1..3`, `ERR_PICK_EVENT_CAPSULE_ALREADY_USE`, `ERR_PICK_CAPSULE_CREATE_UNIT1..3`, and the stock once-only message) with clear Chinese status & no-charge notices.
  - Stock acquisition descriptions (`148` reviewed rows) verify `GridData` (`ui_localization.grid_data` / `ui_localization.grid_find`) with matching stock record ID, unit ID and source prose before returning a copy to native display callers.
  - Records or strings owned by a loaded custom content package bypass the stock dictionary, and unresolved ownership conservatively preserves the original text.
- **Developer diagnostic setting (`mod.ini`, visible under `开发者选项`):** **`记录已知界面词条调用位置`** (`TraceKnownSources`, default `false`) logs matched phrase IDs and caller RVAs (`known UI phrase=... caller_rva=... static_scope=...`) to help diagnose UI callers; normal players should leave it off.
