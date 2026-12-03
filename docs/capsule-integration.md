# Capsule interfaces for other Mods

[Back to capsule catalog editor](capsule-catalog.md) · [Developer notes (Chinese)](capsule-display-fix.zh-CN.md)

Other owner tools that need to read or add capsule machines should reuse the shared semantic catalog and compilation pipeline described here instead of writing duplicate file hooks or editing the same client tables independently. There is no capsule-specific state added to the core C ABI; all Python interfaces below run on the owner side.

## Catalog and edits

`manager/engines/capsules/capsule_catalog.py` owns schema version 1, validation, acquisition analysis, initialization, mutations, and semantic export (the `tools` modules are compatibility shims):

```python
from manager.engines.capsules.capsule_catalog import read_json, validate, mutate, digest, export_bundle

catalog = read_json(catalog_path)
validate(catalog)
updated = mutate(catalog, "fixed_machines", "update", machine_id,
                 {"price": owner_price})
revision = digest(updated)
export_bundle(updated, semantic_output)
```

- `mutate` returns a validated copy (`create`, `update`, `delete`; `delete` retires the machine and reserves its ID, and restoring uses a validated `update`).
- Keep `source_identity`, native machine metadata, and `custom_candidate_policy.native_candidate_unit_ids` intact; the UI rebinds imported configs to current source facts before accepting them.
- Fixed-machine slot weights are positive integers totaling `1000`, and `draw_policy` separates independent selection from a retained native sequence (editing label/price alone never switches a native pool).
- The native visible fixed-machine list is reversed relative to catalog order; use `placements.json` from the compiler for player-facing locations.
- `digest(catalog)` hashes canonical sorted-key UTF-8 JSON to produce the shared `catalog_revision` for client and server exports.

## Compile, preview, and apply

| Module | Contract |
|---|---|
| `capsule_client_compile.compile_catalog(catalog, client, lookup, output)` | Compile native overlay and write runtime hashes, placements, and asset manifest |
| `capsule_server_runtime` | Build install/verify/rollback SQL from the semantic server export |
| `capsule_ui.CatalogStore` | CRUD, import, template, and unit queries; expected-revision checks on writes; compile/apply callbacks |
| `capsule_deployment.DeploymentTarget` | Build a revision-aligned distributable package, back up, and apply configured targets |
| `tools/package.ps1` | Package Mod code and the unified Manager without owner state or game assets |

```python
from pathlib import Path
from manager.engines.capsules.capsule_deployment import DeploymentTarget

target = DeploymentTarget(
    client_target=Path(owner_game),
    server_ini=Path(owner_server_ini),  # None means client-only application
    framework_stage=Path(current_framework_client_stage),
    symbol_fragment=Path(capsule_symbol_fragment),
)
receipt = target.apply(updated, compiled_output, semantic_output)
```

Use a current framework stage so newer loaders, cores, and symbols from other Mods are preserved. The installer merges symbol sections, rejects conflicting non-owned symbols, and checks both target executable and mapped capsule DLL before replacement. On SQL Server 2014, the adapter runs inside the ODBC transaction and requires `@@TRANCOUNT = 0` after commit; verify persistence with a fresh connection.

Under `/api/providers/capsules`, Manager exposes `GET /api/bootstrap`, `/api/machine`, `/api/units`, and `/api/catalog/download`, plus revision-checked `POST` mutations (`/api/export`, `/api/compile`, `/api/apply`). Reuse `CatalogStore` when embedding UI flows.

## Resource and native boundaries

- **Overlay scope**: Runtime accepts only `0031`, `0033`, `0099`, `0101`, `0154`, and `0155` shared capsule GDT overlays, declared SPR/TXR resources, and `uirs/1161.uir`. The checksum bridge covers only those six GDT streams, and all declared bytes must match manifest hashes before hooks activate.
- **Sprite/texture ID allocation**: Generated SPR/TXR IDs use `60000–65535`. Other Mods must avoid this range or coordinate shared allocation; compilation fails rather than wrapping or overwriting IDs. Each compile regenerates cards cleanly while carrying over only reserved-range art referenced by `0099` extension rows (event posters and activity covers).
- **Price UI patch**: Accepts only a verified source `uirs/1161.uir` layout/hash, clears eight default UTF-16 first code units, and leaves geometry, fonts, and colors untouched.
- **Collection capsule coexistence**: The shared provider preserves `0031` item categories and `0099` activity machines installed by `collection_capsule` and includes their extension fingerprint in the compiler cache key.

## Uploaded PNG portraits

Optional `portrait_overrides` are keyed by decimal unit ID and `"0"` / `"1"` pose, storing embedded `png_base64`, `sha256`, and `crop: [x, y, width, height]` in source pixels (no local path dependencies). `capsule_portraits` normalizes RGBA and validates: up to `2048` px per side, `4 MiB` per PNG, `32 MiB` total, and finite in-bounds crops at the `163:64` aspect ratio. Only verified A/B/C frame families accept overrides; `Assets.card` composes the crop with native frame chrome and rarity treatment.

Manager exposes `GET /api/providers/capsules/api/portraits?unit_id=...&variant=...` and revision-checked `POST /api/portraits/preview`, `/save` (accepting `apply_to_both`), and `/reset` under standard loopback, origin, and CSRF protections.
