# Unit Encyclopedia

[简体中文](encyclopedia.zh-CN.md) · [Back to the feature index](../README.md)

The **Unit Encyclopedia** (**`机体图鉴`**) in **SDGO Mod Manager** reads directly from your selected client's `GPackData` tables (`0237.gdt`, `0067.gdt`, `0007.gdt`, `0253.gdt`, `0093.gdt`, `0029.gdt`, `0220.gdt`) and installed catalog sidecars without launching the game or touching any database.

Inspired by [孤独的厨二](https://space.bilibili.com/17327084).

## Features

- **Search & filters**: Search by unit ID, Chinese name, or English name; filter by rank (`S`/`SR`/`SS`/`A`/`AR`/`AS`/`B`/`BR`/`BS`/`C`/`CR`/`CS`/`M`) and property (`拳`/`剪`/`布`).
- **Multi-form tabs**: Switch between normal and transformed forms via the native linked unit chain and inspect each form's weapons, stats, and portrait (`txrs/`).
- **Hexagon radar chart**: Computes normalized six-axis scores (Attack, Defense, Agility, Speed, HP, Special) directly from `0093.gdt`.
- **Weapon, skill, blueprint & acquisition details**: Shows weapon range/cooldown/target flags/reload, overlapping `0007.gdt` + `0253.gdt` skill definitions, blueprint recipes (`0029.gdt`), and acquisition sources from `capsule_catalog` / `custom_shop` sidecars when present.
