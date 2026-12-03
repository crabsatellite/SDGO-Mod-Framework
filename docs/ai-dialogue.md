# AI pilot battle dialogue

[简体中文](ai-dialogue.zh-CN.md) · [Back to the feature index](../README.md)

AI pilots can speak in-character lines during battle—taunting after defeating you, reacting when you shoot them down, or suggesting focus fire as your allied wingmen. The feature is **off by default** and uses your own DeepSeek API key through a running SDGO Mod Manager.

- **Players configure:** enable toggle, trigger frequency, visibility, local API key, prompt, and pilot profiles in **`AI 机师互动台词`** (AI pilot battle dialogue).
- **Requires:** `match_ai` (part of PvP AI) when enabled, plus an active DeepSeek API key and the Manager dialogue service running on your PC.

## 4-step player setup

1. Add your game client folder in SDGO Mod Manager (if `ai_dialogue` was just installed, restart the game client once so it loads).
2. Open **`AI 机师互动台词`** (AI pilot battle dialogue) from the sidebar (or via **`游戏功能`** → **`AI 机师互动台词`** → **`打开详细配置：AI 机师互动台词`**) and select your **`客户端`** (Client).
3. Under **`本机 API`** (Local API), paste your key into **`DeepSeek API 密钥（仅本机保存）`** (DeepSeek API key — saved locally only), click **`保存本机密钥`** (Save local key), and click **`启动台词服务`** (Start dialogue service).
4. Turn on **`启用 AI 互动台词`** (Enable AI battle dialogue), adjust trigger/visibility as desired, and click **`保存台词设置`** (Save dialogue settings).

All settings, `prompt.txt`, and `personas.json` reload automatically after clicking **`保存台词设置`**—you do not need to restart the game after editing them.

## Panel settings (`AI 机师互动台词`)

| Field in Manager | Default | Meaning |
|---|---|---|
| **`客户端`** | Current client | Target client installation to configure |
| **`启用 AI 互动台词`** | Off | Master switch; no API calls are made while off |
| **`触发方式`** | **`按概率触发`** | **`按概率触发`** (`probability`) or **`每次符合条件的事件`** (`always`) |
| **`每次事件触发概率（%）`** | `35` | Roll percentage (`0`–`100`) per eligible event |
| **`可见范围`** (Visibility) | **`仅自己可见`** | **`仅自己可见`** (`local`, private HUD only) or **`本局战斗频道（所有人可见）`** (`room`, battle chat) |
| **`发言最短间隔（秒，0 = 无冷却限制）`** | `8` | Minimum cooldown in seconds (`0`–`300`; `0` allows back-to-back events subject to concurrency/cap) |
| **`每局最多调用次数（含失败）`** (Mod settings label: **`每局最多调用次数（次，含失败，1–1000）`**) | `24` | Max calls per battle (`1`–`1000`, including failed calls to prevent runaway retries) |
| **`启用队友集火和掩护建议`** | On | Lets your assigned allied AI suggest focus-fire targets |
| **`DeepSeek API 地址`** | `https://api.deepseek.com` | API base URL (re-save your local key if you change this address) |
| **`快速模型名称`** | `deepseek-flash` | Fast model name (runs with thinking disabled) |
| **`台词语言`** | `简体中文` | Output language for generated lines |

Additional panel controls:
- **`本机 API`**: **`保存本机密钥`** / **`清除本机密钥`** (Save / Clear local key). Keys never leave your PC and are excluded from exported packages, owner content, and AI support summaries.
- **Background service**: **`启动台词服务`** / **`停止台词服务`** (Start / Stop dialogue service). Stopping the service immediately halts new API requests.
- **Editors**: **`角色与战况提示词`** (`prompt.txt`) and **`高级：机体与机师台词设定（JSON，选填）`** (`personas.json`).

## Scope & how dialogue appears

- **Only your interactions:** Opposing AI only react when you defeat them or they defeat you—unrelated kills between other players never spend your API quota. Autonomous allied focus-fire comments are deterministically assigned among human teammates so clients do not duplicate the same line.
- **Display format:** The battle text box shows `<Unit Name>: <line>` (for example, `Rick Dias: ...`). In **`本局战斗频道（所有人可见）`** mode, room broadcasts explicitly name the addressee resolved by the game. Compatible receiving clients display Chinese lines cleanly even if their own dialogue generation is off.
- **Battle context:** Prompts include the killer/victim, unit names, teams, alive roster, observed deaths, current life index, and elapsed battle time, while explicitly distinguishing observed selected weapons from confirmed fatal blows and keeping unconfirmed respawn rules unknown.

## Customizing `personas.json` and `prompt.txt`

Expand **`高级：机体与机师台词设定（JSON，选填）`** (`personas.json`) in the Manager panel to map specific unit IDs or name fragments to pilots, series, and personalities (`unit_ids` take priority over `name_patterns`; unmapped units fall back to an inferred series tone or generic soldier voice). Example based on the bundled `mods/ai_dialogue/personas.json`:

```json
{
  "schema_version": 1,
  "personas": [
    {
      "unit_ids": [],
      "name_patterns": ["强袭自由", "攻擊自由", "Strike Freedom", "Freedom Gundam"],
      "pilot": "基拉·大和",
      "series": "机动战士高达 SEED",
      "personality": "温和克制，珍惜生命；认可对手，不以杀人为乐，遇到围攻会冷静应对"
    },
    {
      "unit_ids": [10001],
      "name_patterns": [],
      "pilot": "测试驾驶员",
      "series": "自定义中队",
      "personality": "冷静沉着，重视团队配合"
    }
  ]
}
```

Edit **`角色与战况提示词`** (`prompt.txt`) to adjust tone, length, or style, then click **`保存台词设置`**.

## Troubleshooting

- **No lines appear:** Confirm **`启动台词服务`** shows running, a key is saved under **`本机 API`**, **`启用 AI 互动台词`** is checked, and the game client was restarted once after initial installation. Check probability, cooldown, and per-battle call cap.
- **HTTP 402 error:** Provider billing refusal—check your DeepSeek account balance.
- **Privacy notice:** While enabled, current match state fields are sent to the configured API endpoint; account passwords, API keys, database settings, and general chat logs are never sent.

## Technical details

- **DPAPI key protection:** API keys are encrypted with Windows current-user DPAPI in Manager's private workspace and bound to the saved `Endpoint` URL (changing `Endpoint` requires re-saving the key).
- **1-in-flight async bridge:** `match_ai` exposes read-only main-thread battle events via `sdgo/match_ai_events.h` (`battle.events.client`). Manager runs the asynchronous `battle.ai_dialogue` worker using the session-, battle-, sequence-, and deadline-bound disk bridge defined in `mods/ai_dialogue/protocol.h`. Only one request is in flight per client; busy, expired, scene-changed, or over-quota events are discarded cleanly without stalling the game.
- **80-byte room chat & Unicode recovery:** Native room chat is limited to 80 bytes; room broadcasts use a narrowly scoped UTF-8 marker to carry short lines. When `shop_labels` is installed, `ai_dialogue` reuses its `native.text_decoder` extension; otherwise it binds the same native conversion entry directly while leaving unrelated text untouched.
- **API adapter:** Requests target the [DeepSeek Chat Completions API](https://api-docs.deepseek.com/api/create-chat-completion/) with thinking disabled, HTTP redirects refused, bounded response sizes/deadlines, and provider error bodies/credentials excluded from diagnostics.
