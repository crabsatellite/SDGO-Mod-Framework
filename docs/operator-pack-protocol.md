# Operator pack and ability extension protocol

[简体中文](operator-pack-protocol.zh-CN.md) · [Operator feature guide](operator-assistant.md)

`sdgo.operator-pack` version 1 (usually stored as `.opack`) lets server owners exchange operator client resources, ability drafts, acquisition rules, and shop draft defaults. Pack data never executes itself and never applies server or shop changes directly.

Voice, artwork, and other game assets are **client content**: deliver them only through the server owner's client package or update, never inside the Manager executable, public framework releases, source repository, or generic server packages.

## Assemble a neutral sharing package

The fictional “Training Operator” uses only the author's own `training.png` (1–2048 px), inherited native dialogue/voices (`native_fallback`), a `5%` general GP bonus, and no drops (`60001` is an illustrative template ID that must exist on the target client/server; Manager allocates the new operator's actual ID):

```python
from pathlib import Path
from manager.engines.operators.assets import validate_png, sprite_binary
from manager.engines.operators.legacy_pack import package

image = Path("training.png").read_bytes()
width, height = validate_png(image)
files = {
    "txrs/9001.txr": image,
    "sprs/9001.spr": sprite_binary("txrs/9001.txr", width, height),
}
abilities = {
    "schema_version": 1, "mode": "custom",
    "general": {"gp_percent": 5, "unit_exp_percent": 0, "energy_save_percent": 0},
    "victory": {"gp_percent": 0, "unit_exp_percent": 0, "energy_save_percent": 0},
    "defeat": {"gp_percent": 0, "unit_exp_percent": 0, "energy_save_percent": 0},
    "timed": [], "pilot_exp_percent": 0, "mission_parts": None, "extensions": {},
}
raw = package(
    files,
    {"dialogue": "", "sprites": ["sprs/9001.spr"] * 7, "intro_voice": ""},
    pack_id="example.training.operator", name="训练副官", source_template=60001,
    resources_metadata={"voice_policy": "native_fallback"},
    abilities=abilities,
    acquisition={"delivery": "product", "drops": []},
    storefront={"name": "训练副官", "label": "永久副官", "price": 1000,
                "currency": "GB", "validity": 1},
)
with Path("training-operator.opack").open("xb") as output:
    output.write(raw)
```

To replace voices too, supply the dialogue GDT, intro ZSD, and both voice fields' ZSD dependencies and set `"voice_policy": "provided_only"`.

1. In **`副官与能力`**, set target client/server paths, click **`导入副官分享包`** to preview `training-operator.opack`, and click **`创建独立副官草稿`**. (API callers pass `pack_sha256` from `import-preview` as `sha256` in `import`, not the raw file hash.)
2. Click **`保存配置草稿`**, then separately run **`应用到服务端`** and **`生成客户端更新包`** / **`一键写入上方本机客户端（免手动导包）`** (One-click write to local client above, no manual import). (`.opack` is for author exchange, not the runtime ZIP accepted by **`导入功能扩展包`** (Import Feature Pack).)
3. If selling it, open **`商城商品`**, create an unlisted draft from **`副官商品草稿`**, review, and **`应用到游戏`**.

## Four protocol layers

| Layer | Version 1 purpose | State after import |
| --- | --- | --- |
| `resources` | Dialogue table, seven sprite roles, sortie voice, and dependencies | Compiled into the new operator's client namespace |
| `abilities` | Native numeric bonuses, mission parts, pilot EXP, and extension payloads | Saved as a draft; applied separately to server and runtime |
| `acquisition` | `all_players` / `product` registration and mutually exclusive drops | Saved in the catalog; applied separately to the server |
| `storefront` | Name, label, price, currency, and validity prefill | Used only to create a disabled shop draft |

`layers` must equal `{"resources": 1, "abilities": 1, "acquisition": 1, "storefront": 1}`, and `required_features` must be `[]`.

## ZIP structure and complete `operator-pack.json` example

The ZIP root contains `operator-pack.json`. Native resources are accepted only under `gdrs/<digits>.gdt`, `sprs/<digits>.spr`, `txrs/<digits>.txr`, and `sdrs/<digits>.zsd` (case-insensitive; limits: `128 MiB` compressed, `256 MiB` expanded, `64 MiB` per file, `4096` entries; symlinks, traversal, encrypted entries, and non-resource executables are rejected/ignored). `pack_id` must match `[a-z0-9][a-z0-9_.-]{0,95}`, `name` is `1–48` UTF-16 chars, and `distribution` must be `{"scope": "client-content", "bundle_with_manager": false}`.

Replace placeholders in `<...>` with real integer byte counts and 64-character lowercase SHA-256 digests:

```json
{
  "format": "sdgo.operator-pack",
  "format_version": 1,
  "pack_id": "example.operator",
  "name": "自定义副官",
  "layers": {
    "resources": 1,
    "abilities": 1,
    "acquisition": 1,
    "storefront": 1
  },
  "required_features": [],
  "source_template": 60001,
  "distribution": {
    "scope": "client-content",
    "bundle_with_manager": false
  },
  "resources": {
    "profile": {
      "dialogue": "gdrs/1.gdt",
      "sprites": [
        "sprs/1.spr",
        "sprs/1.spr",
        "sprs/1.spr",
        "sprs/1.spr",
        "sprs/1.spr",
        "sprs/1.spr",
        "sprs/1.spr"
      ],
      "intro_voice": "sdrs/1.zsd"
    },
    "locale": "zh-HK",
    "voice_policy": "provided_only"
  },
  "files": {
    "gdrs/1.gdt": {"bytes": "<integer>", "sha256": "<64-hex-sha256>"},
    "sprs/1.spr": {"bytes": "<integer>", "sha256": "<64-hex-sha256>"},
    "txrs/1.txr": {"bytes": "<integer>", "sha256": "<64-hex-sha256>"},
    "sdrs/1.zsd": {"bytes": "<integer>", "sha256": "<64-hex-sha256>"}
  },
  "abilities": {
    "schema_version": 1,
    "mode": "inherit",
    "general": {"gp_percent": 0, "unit_exp_percent": 0, "energy_save_percent": 0},
    "victory": {"gp_percent": 0, "unit_exp_percent": 0, "energy_save_percent": 0},
    "defeat": {"gp_percent": 0, "unit_exp_percent": 0, "energy_save_percent": 0},
    "timed": [],
    "pilot_exp_percent": 0,
    "mission_parts": null,
    "extensions": {}
  },
  "acquisition": {
    "delivery": "product",
    "drops": []
  },
  "storefront": {
    "name": "自定义副官",
    "label": "永久副官",
    "price": 1000,
    "currency": "GB",
    "validity": 1
  }
}
```

## Resource layer

- `resources.profile` holds `dialogue` (710-byte records), seven `sprites` slots, and `intro_voice` (empty strings inherit from `source_template`; `template_id` independently controls skills/actions).
- **SPR & TXR**: SPR v10000/v11000, kind `20`, `1–1024` frames; texture references have a 32-wchar field (max 31 UTF-16 units + NUL). Compiled textures get private virtual aliases `sdgo/optex/<operator_id>/<numeric_index>.txr` inside per-operator `resources.zdx`/`resources.zpk` + `resource-overlay.ini`.
- **Dialogue (710 bytes) & voices**: `+0` (50 wchar `event`), `+100` (200 wchar caption), `+502` & `+602` (two 50-wchar voice references). ZSD stores playable MP3, WAVE, or MPEG sync streams. `voice_policy` is `provided_only` (default when `locale` is set; clears unbundled voice refs) or `native_fallback` (keeps target client refs).

## Ability, acquisition, and storefront layers

Omitting `abilities` (or setting `null`) inherits the template. An explicit `abilities` object must contain all nine keys (`schema_version`, `mode` [`inherit`/`custom`], `general`, `victory`, `defeat`, `timed`, `pilot_exp_percent`, `mission_parts`, `extensions`):

```json
{
  "schema_version": 1,
  "mode": "custom",
  "general": {"gp_percent": 10, "unit_exp_percent": 0, "energy_save_percent": 0},
  "victory": {"gp_percent": 20, "unit_exp_percent": 10, "energy_save_percent": 0},
  "defeat": {"gp_percent": 0, "unit_exp_percent": 5, "energy_save_percent": 0},
  "timed": [
    {"start": "18:00", "end": "22:00", "gp_percent": 20, "unit_exp_percent": 20, "energy_save_percent": 0}
  ],
  "pilot_exp_percent": 10,
  "mission_parts": true,
  "extensions": {}
}
```

- `gp_percent`, `unit_exp_percent`, `energy_save_percent`: `0..100` integers (never booleans), mapped to `PointAdd`, `UnitExpAdd`, `EnergySave` under `BattleResult` / `TeamWin` / `TeamLose`. `pilot_exp_percent` uses the separate BattleServer runtime capability.
- `timed`: up to 4 entries sorted by `start` (`HH:MM`, inclusive bounds, no midnight crossing; first match in `AddOn1..AddOn4` wins). `mission_parts`: `null`, `true`, or `false`.
- `acquisition`: `delivery` is `all_players` or `product`; each drop rule specifies `category_id`, `chance_bps` (`0..10000`, sum `<= 10000`), `min_amount` / `max_amount` (`1..65535`), and optional catalog `pool`.
- `storefront`: `name`, `label`, positive integer `price`, `currency` (`GB` or `MB`), and positive integer `validity` (used only as defaults for an unlisted shop draft).

## Technical details

### Namespaced extension SDK & ABI

`abilities.extensions` maps `[a-z][a-z0-9_.-]{0,63}` namespaces (pre-registered in `catalog.registered_ability_extensions` with a matching trusted native handler loaded on BattleServer) to finite JSON payloads (max `16384` decoded `ExtensionsHex` bytes). Missing any required handler causes the whole operator profile to return `NO_CHANGE`. See [`include/sdgo/operator_effects.h`](../include/sdgo/operator_effects.h) (`SdgoOperatorEffectsRegisterExtensionHandlerV1`, `cdecl` register / `stdcall` callback, writable targets: pilot EXP, unit EXP, GP) and [`include/sdgo/operator_reward_filter.h`](../include/sdgo/operator_reward_filter.h).

### Manager API (`/api/providers/operators`)

| Method | Route | Purpose |
| --- | --- | --- |
| `GET` | `/api/operators/protocol` | Read protocol schema and examples |
| `GET` | `/api/operators` | Read catalog, revision, extension registry, and imported packs |
| `POST` | `/api/operators/import-preview` | Normalize/cache pack (`{"zip","filename"}` or `{"path"}`), returns `pack_sha256` |
| `POST` | `/api/operators/import` | Create operator draft (`{"sha256","name","template_id","source_template"}`) |
| `GET` | `/api/operators/packs/{sha256}/portrait` | Read pack portrait preview |
| `GET` | `/api/operators/{id}/share` | Export package-backed operator as `.opack` |
| `PUT` | `/api/operators/{id}` | Save operator draft (requires `X-Catalog-Revision`) |

### Activation states

Independent verification states: (1) `.opack` previewed/validated -> (2) draft saved -> (3) server catalog & ability rows applied -> (4) client resources installed -> (5) BattleServer runtime installed -> (6) BattleServer restarted with new startup config -> (7) live status matches PID, version, catalog revision, profile count, and hook mode.
