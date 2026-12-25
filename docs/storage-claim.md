# Storage claim all

[简体中文](storage-claim.zh-CN.md) · [Back to the feature index](../README.md)

`storage_claim` adds an **`一键领取`** (Claim all) button beside the two tabs in the game's native **`保管库`** (Storage), letting you collect every page of the selected tab with a single confirmation. No server Mod, database access or running **SDGO Mod Manager** in the background is needed.

Gift claims continue only after a matching gift or message ID is acknowledged. This includes [quest gifts](quest-gifts.md).

| Item | Details |
|---|---|
| Who configures it | Players (received via the owner's client package, or imported in Manager) |
| Where | Client (`storage_claim`) |
| Effect | Claims all pages on the current **`物品`** (Items) or **`礼物`** (Gifts) storage tab sequentially |

## How to use

1. Make sure **`保管库一键领取`** (Storage claim all) is enabled under **`游戏功能`** (Game features) in **SDGO Mod Manager** (included in Full packages, or import the dedicated overlay via **`导入功能扩展包`** (Import Feature Pack)).
2. In game, open **`保管库`** (Storage) and select either the **`物品`** (Items) or **`礼物`** (Gifts) tab.
3. Click **`一键领取`** (Claim all), then click **`确认领取`** (Confirm claim). Only one confirmation is needed for the whole tab. (Timed items may start their validity countdown upon claiming.)
4. The Mod claims every reward on the current page back to back, reloads the next page of 5 items, and continues until the tab finishes.
   - Click **`一键领取`** again while claiming to stop sending new requests (requests already sent still depend on the server's reply).
   - You can close the window and visit the shop, capsule machines or hangar. The rest is claimed in the background. Reopen Storage to see the progress or the result.
   - Server-refused rewards (such as a full hangar) are skipped and counted instead of popping up an error dialog per item.
   - Choice-required gift packs are skipped for manual selection with the native controls.

## Button status captions

Progress and results are shown directly on the **`一键领取`** button without adding extra UI text lines:

| Button caption | Meaning |
|---|---|
| **`一键领取`** | Ready to start on the current tab |
| **`确认领取`** | Waiting for your single confirmation to begin claiming |
| **`领取中 X/Y`** | Claiming in progress (`X` completed out of `Y` collected so far) |
| **`已领取 N 项`** | Finished cleanly with `N` rewards claimed |
| **`已领 N · 拒 K`** | Finished with `N` claimed and `K` refused by the server (e.g., hangar full) |
| **`已领 N · 待选 K`** | Finished with `N` claimed and `K` choice-required gifts left for manual selection |
| **`已领 N · 余 L`** | Finished with `N` claimed and `L` remaining (both refused and choice-required items) |
| **`已领 N · 达上限`** / **`已领 N · 页数过多`** | Stopped after reaching the per-batch limit or native page limit; click again for another round |
| **`先处理赠礼`** | Gift-prompt or recipient dialog must be resolved first |
| **`结果待确认`** | Connection/reply timed out; native tab switches, paging, manual claims, and closing remain unblocked, and fresh list replies or reopening Storage reconcile state automatically |
| **`回大厅领取`** | Return to the lobby before claiming |

## Installation & settings

Players receive `storage_claim` from the server owner's client package or update (or import its overlay via **`导入功能扩展包`** (Import Feature Pack) in Manager while the game is closed). You can turn **`保管库一键领取`** on or off under **`游戏功能`** and restart the client. Normal players do not need to change any parameters.

## Technical details

- **Native layout & skin reuse (`1396.uir`):** On the `450×540` native storage window (`1396.uir`), the Mod places a `124×23` host-skinned button at `(291, 64)` beside the native tabs (`y=64`), keeping all rows, pagination, expiration warnings and the close button unobstructed. During an active batch, row actions, page switches and tab switches are temporarily locked while the close button stays active.
- **Background claiming:** Closing the window during a batch hides the native Storage service instead of deleting it, and the game's own keep flag carries it across main pages. The original code still applies grants, refreshes the inventory and reloads the list, and the service is released natively at the end. After reopening, the hidden page takes its last reply before the new window continues, so each reward is applied once. Battles pause the batch until the menus return. Exiting or losing the connection stops it.
- **Other actions first:** While a background claim awaits its reply, a request made on another page waits for that reply, up to 2 seconds, then goes out before the next claim. The batch stays quiet for 0.6 seconds. If the server refuses a claim because another request of the account is in progress, the same reward is asked again and is not counted as refused.
- **Sequential protocol & pacing:** Each item or gift uses the original authenticated preflight and claim stored-procedure calls sequentially, keeping at most one request in flight per account because multi-threaded WorldServer handlers reject overlapping claims. After each grant (`0x777` -> `0x0593` / `0x04E6` and list reload), the Mod waits for the page reload and a `150 ms` quiet window plus the game's pending-request check before sending the next request, avoiding false refusals or blank error dialogs on slow connections.
- **Safety & limits:** Items are tracked by full instance ID and gift letters already claimed are skipped; unconfirmed claims are never retried automatically, and late cancelled preflight replies are consumed so native auto-claim does not trigger. Native pagination is capped at `255` pages (`items` re-scan in another round; `gifts` stop with `页数过多`). Supported client: `GOnline-54BE1568-00C97000`.
- **Developer settings (`mod.ini`, visible under `开发者选项`):** **`回应超时（毫秒）`** (`ReplyTimeoutMs`, default `10000`, `1000–60000`) and **`单批最多领取件数（件，1–100000）`** (`MaxClaims`, default `5000`, `1–100000`).
- **Verification:** The native GameTest `storage_gift` page group exercises single-confirmation multi-page claiming on a real client and server and verifies collected, granted, skipped and remaining counts. Adapter tests and real client runs cover closing the window, changing main pages and reopening it.
