# 机体自定义脚本接口（`SDGS` v1）

[English](unit-scripts.md) · [返回功能目录](../README.zh-CN.md)

`unit_catalog`（`0.9.0+`）与 `unit_catalog_server`（`0.3.0+`）提供通用的沙箱化 Lua 5.4 机体脚本运行时。内容包可按机体编号绑定自定义脚本，而无需向公共框架硬编码特定机体逻辑。

## 封装边车位置

- **客户端**：`sdgo/mods/unit_catalog/unit-scripts.bin`（及可选 `presets/unit-scripts.bin`），绑定对应 `catalog.bin` 的 `payloadHash`（`catalogHash`）。
- **对战服**：`sdgo/install-state/unit-scripts-authority.bin`，由 `unit_catalog_server.dll` 独立校验加载。
- **格式**：`SDGS` v1（`include/sdgo/unit_scripts_format.h` 与 `owner/units/unit_scripts.py`），包含 FNV-32 载荷校验、长度上限、唯一 `script_id`、排序后的 `unit_ids` 以及显式授权的 `aux_weapon_ids`。

## 沙箱与安全边界

- 内置纯 Lua 5.4.7 核心子集（仅开放安全版 `base`、`math`、`table`、去除 `string.dump` 的 `string` 与 `utf8`）。
- 完全移除 `io`、`os`、`package`、`debug`、`load`、`loadfile`、`dofile` 等外部访问接口。
- 每个虚拟机强制限制 2 MiB 内存上限，每次回调强制执行 50,000 条指令预算钩子。
- 脚本运行报错或超时不会导致客户端或服务端崩溃卡死，所有异常均记录至日志并可通过 `SdgoReadUnitScriptsStateV1` 查询。

## 回调与上下文接口

每个脚本返回一个包含可选回调函数的 Lua 表：

- `on_spawn(ctx)`：出生或重生时触发
- `on_tick(ctx, dt_ms)`：战斗周期更新
- `on_weapon_fire(ctx, ev)`：武器开火事件（`slot`、`weapon_id`、`ammo_before`、`ammo_after`）
- `on_hit_dealt(ctx, ev)`（仅服务端）：命中敌方造成伤害后触发（`target_pilot_id`、`target_unit_id`、`weapon_id`、`damage`、`hp_before`、`hp_after`、`lethal`）
- `on_damage_incoming(ctx, ev)`（仅服务端）：受到本体伤害前触发，可返回调整后的伤害值或 `{ damage = ..., cancel = bool }`
- `on_can_transform(ctx, ev)`：变形准入校验，返回 `false` 拦截本次变形
- `on_form_change(ctx, ev)`：形态切换提交后触发（`from_unit_id`、`to_unit_id`）
- `on_client_signal(ctx, ev)`（仅服务端）：接收客户端经校验的状态/空间信号（`signal_id`、`arg`、`target_pilot_id`）
- `on_death(ctx)`：击坠时触发

可用上下文方法：`ctx.state`、`ctx:now_ms()`、`ctx:side()`、`ctx:log(msg)`、`ctx:get_unit()`、`ctx:has_skill(id)`、`ctx:get_enemies(radius)`、`ctx:get_allies(radius)`、`ctx:request_form(unit_id)`；服务端专用 `ctx:set_hp(hp)`、`ctx:heal_percent(pct)`、`ctx:deal_damage(target_pilot, amount, weapon_id)`、`ctx:apply_effect(target_pilot, carrier_weapon_id)`；客户端专用 `ctx:set_slot_reload(slot, ammo, cooldown_ticks)`、`ctx:set_slot_blocked(slot, blocked)`、`ctx:set_node_visible(node, visible)`、`ctx:send_signal(signal_id, arg, target_pilot_id)`。

中性参考示例见 [unit-script.example.lua](examples/unit-script.example.lua)。
