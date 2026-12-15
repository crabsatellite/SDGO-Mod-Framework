# Capsule 10-Pull (`capsule_multipull_client` & `capsule_multipull_server`)

[简体中文](capsule-multipull.zh-CN.md) · [Back to the feature index](../README.md)

Atomic, server-authoritative 10-pull gacha support for **Activity**, **Collection**, **Ordinary GP**, and **Coin** capsule machines.

> UX workflow inspired by community creator **[孤独的厨二](https://space.bilibili.com/17327084)** and reimplemented cleanly for native multiplayer client/server execution.

## Architecture

- **Authenticated Carrier Transport (`0x1040..0x1041`)**:
  - `capsule_multipull_server.dll` (`WorldServer`) registers commands `0x1040` (capability query) and `0x1041` (atomic multi-pull) via `SdgoFriendUnitGiftRegisterExtensionV1`.
  - `capsule_multipull_client.dll` (`GOnline`) sends requests over the authenticated `friend_unit_gift_client` carrier (`>= 0.1.14`) and uses `SdgoFriendUnitGiftClientQueueUnitSyncV1` to synchronize newly added hangar units immediately.
- **Single-Transaction Atomic Settlement**:
  - `WorldServer` verifies authoritative prices, currency type, and quotas (`tbl_ItemMachinePrice` / `tbl_MachinePrice` / `tbl_CoinMachinePrice`), locks the account under `sdgo.capsule_multipull.account.<id>`, deduplicates against `sdgo_capsule_multipull.Requests`, deducts `totalCost = 10 × unit_price` once (`sp_PocketGP_IO` or `sp_GameCoin_IO`), and executes 10 draws inside one `ITransactionLocal` transaction.
  - Collection capsule (`sdgo_collection_capsule.Draw`) sees all prior draws in the same transaction, preventing duplicate units within a 10-pull. Any failure (quota exceeded, pool exhausted, hangar full, dropbox full, DB error) aborts the entire transaction with zero partial charges or items.
- **Two-Step Safe Client UI & Results Panel**:
  - Adds a `十连抽取` button inside the native `f_buy_dlg` purchase dialog alongside `购买` and `取消`.
  - First click previews the `10 × unit_price` total and remainder (`确认十连`); second click dispatches `0x1041`.
  - Upon completion, updates local GP/Coin balances, closes `f_buy_dlg`, syncs new hangar units, and renders a 10-row in-UI summary panel with rank colors, destination notice, balance readback, and a `再来十连` button.

## Configuration

- **In SDGO Mod Manager (`游戏功能`):**
  - **WorldServer (`扭蛋一键十连抽 · World 服务端` -> `设置`):** Configure `Enabled`, `AllowActivity`, `AllowOrdinary`, `AllowCoin`, `MaxPullCount` (`1–10`, default `10`), and `MaxDropBoxPending` (`10–20000`, default `5000`).
  - **Client (`扭蛋一键十连抽 · 客户端` -> `设置`):** Enable or disable `Enabled`.
- **Underlying config files:** Server (`mods/capsule_multipull_server/mod.ini`) and Client (`mods/capsule_multipull_client/mod.ini`).
