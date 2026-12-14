# 3D motion afterimages

[简体中文](motion-echo.zh-CN.md) · [Back to the feature index](../README.md)

Captures live animated 3D rigid mesh snapshots and world matrices during iconic overdrive/stealth states and renders smooth translucent motion trails at the end of the 3D battle scene pass.

| Item | Details |
|---|---|
| Who configures it | Players (local client configuration only) |
| Where | Client (`motion_echo`) |
| Channel | Stable (optional; off by default) |

## Supported afterimage modes

- **Trans-Am (`EnableTransAm`):** Crimson additive afterimages triggered by active Trans-Am passive skills.
- **MEPE (`EnableMepe`):** Cool pale-blue silhouettes when F91 units switch into alternate mode (`10050`, `21033`, `26054`, `11295`).
- **Hyper Mode / Clear Mirror Still Water (`EnableHyperMode`):** Warm gold additive afterimages when eligible G-Gundam units activate their Hyper Mode passive skills.
- **Wings of Light (`EnableWingsOfLight`):** Azure additive trails for Destiny units in alternate form (`16028`, `11285`, `26058`, `26091`, `15248`, `15299`).
- **Local-only Stealth (`EnableLocalStealth`):** Violet translucent trails triggered **strictly for your own local unit** — remote enemy stealth units NEVER generate afterimages, preserving competitive stealth invisibility in multiplayer.

## Attribution

Motion afterimage rules and visual styling inspired by Bilibili creator **[孤独的厨二](https://space.bilibili.com/17327084)** and reimplemented natively in C++ with multiplayer stealth-fairness guarantees.
