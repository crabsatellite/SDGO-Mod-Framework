# Custom Unit Scripts (`SDGS` v1)

[简体中文](unit-scripts.zh-CN.md) · [Back to the feature index](../README.md)

`unit_catalog` (`0.9.0+`) and `unit_catalog_server` (`0.3.0+`) provide a generic, sandboxed Lua 5.4 scripting runtime that unit packages can attach to specific unit IDs without hardcoding unit-specific behavior into the public framework.

## Sealed Sidecar Layout

- **Client**: `sdgo/mods/unit_catalog/unit-scripts.bin` (and optional `presets/unit-scripts.bin`), bound to `catalog.bin`'s `payloadHash` (`catalogHash`).
- **Server**: `sdgo/install-state/unit-scripts-authority.bin`, verified independently by `unit_catalog_server.dll`.
- **Format**: `SDGS` v1 (`include/sdgo/unit_scripts_format.h` and `owner/units/unit_scripts.py`) with FNV-32 payload hash verification, bounded script sizes, unique `script_id`, sorted `unit_ids`, and explicit `aux_weapon_ids` authorization.

## Sandbox and Safety Boundaries

- Embedded pure Lua 5.4.7 core (`base` safe subset, `math`, `table`, `string` without `string.dump`, `utf8`).
- No `io`, `os`, `package`, `debug`, `load`, `loadfile`, `dofile`, or native FFI exposure.
- Enforces a 2 MiB per-VM memory cap and a 50,000-instruction per-callback hook budget.
- Script errors and budget aborts never crash or hang the host; diagnostics are logged and exposed through `SdgoReadUnitScriptsStateV1`.

## Script Callbacks & Context API

Each script returns a Lua table with optional callbacks:

- `on_spawn(ctx)`
- `on_tick(ctx, dt_ms)`
- `on_weapon_fire(ctx, ev)` (`slot`, `weapon_id`, `ammo_before`, `ammo_after`)
- `on_hit_dealt(ctx, ev)` *(server)* (`target_pilot_id`, `target_unit_id`, `weapon_id`, `damage`, `hp_before`, `hp_after`, `lethal`)
- `on_damage_incoming(ctx, ev)` *(server)* — return a modified damage number or `{ damage = ..., cancel = bool }`
- `on_can_transform(ctx, ev)` — return `false` to block a transform request
- `on_form_change(ctx, ev)` (`from_unit_id`, `to_unit_id`)
- `on_client_signal(ctx, ev)` *(server)* (`signal_id`, `arg`, `target_pilot_id`)
- `on_death(ctx)`

Available `ctx` methods: `ctx.state`, `ctx:now_ms()`, `ctx:side()`, `ctx:log(msg)`, `ctx:get_unit()`, `ctx:has_skill(id)`, `ctx:get_enemies(radius)`, `ctx:get_allies(radius)`, `ctx:request_form(unit_id)`, server-only `ctx:set_hp(hp)`, `ctx:heal_percent(pct)`, `ctx:deal_damage(target_pilot, amount, weapon_id)`, `ctx:apply_effect(target_pilot, carrier_weapon_id)`, and client-only `ctx:set_slot_reload(slot, ammo, cooldown_ticks)`, `ctx:set_slot_blocked(slot, blocked)`, `ctx:set_node_visible(node, visible)`, `ctx:send_signal(signal_id, arg, target_pilot_id)`.

See [unit-script.example.lua](examples/unit-script.example.lua) for a neutral reference example.
