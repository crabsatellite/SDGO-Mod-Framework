# Floating damage numbers

[简体中文](damage-numbers.zh-CN.md) · [Back to the feature index](../README.md)

Displays floating damage popups above mobile suits whenever their authoritative HP changes in battle, reusing the client's native `txrs\1535.txr` HUD digit atlas.

| Item | Details |
|---|---|
| Who configures it | Players (local client configuration only) |
| Where | Client (`damage_numbers`) |
| Channel | Stable (optional; off by default) |

## Features

- **Real HP tracking:** Reads live unit HP deltas each battle frame rather than faking damage values; respawn and form-swap `maxHp` resets are filtered out so transitions never emit bogus numbers.
- **Visual distinction:**
  - Ordinary hits against enemies: crisp white popups with drop shadow.
  - Heavy / critical hits (`>= 2500` damage or `>= 15%` max HP): enlarged gold popups.
  - Self damage (`ShowSelfDamage=1`): red popups.
  - Optional ally hits (`ShowAllyDamage`) and HP recovery (`ShowHealNumbers`).
- **Rapid-hit coalescing (`CombineRapidMs`):** Optional window (0–300 ms) that sums multi-hit beam/machine-gun ticks into one cleaner counter.

## Configuration

Enable **`战斗飘血真实伤害数值`** in **SDGO Mod Manager** -> **`游戏功能`**, adjust `Scale` (50–200%), `DurationMs` (300–2500 ms), `ShowSelfDamage`, `ShowAllyDamage`, `ShowHealNumbers`, and `CombineRapidMs`, save, and restart the client.

## Attribution

Floating HP damage number presentation inspired by Bilibili creator **[孤独的厨二](https://space.bilibili.com/17327084)** and reimplemented natively in C++ for `SDGO-Mod-Framework`.
