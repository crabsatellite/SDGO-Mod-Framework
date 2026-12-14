# Friend unit gifts (optional)

[简体中文](friend-unit-gift.zh-CN.md) · [Back to the feature index](../README.md) · [Friend list fix](friend-list-fix.md)

Offer an owned permanent unit to a mutually accepted friend. The gift transfers the exact unit instance—preserving its level, progression, skills, custom parts, appearance, and original acquisition date—without duplicating the unit.

- **Who configures it:** The server owner enables and configures eligibility in **SDGO Mod Manager** (off by default). Players send, receive, return, and inspect gifts entirely inside the game; no extra launcher or database setup is needed.

## Send and receive in game

### Sending a unit

1. Right-click an accepted friend in the home screen's top-right **`USER LIST`** or the messenger, and choose **`赠送机体`** (Gift unit). Both online and offline friends can receive offers.
2. Unit management opens. Use the page dots or left/right arrows (which also cross group boundaries) to browse, then **double-click** the owned unit you want to send.
3. The native unit-information card opens with the unit's model, weapons, skills, and level. Optionally enter a message in **`寄语（可选，最多 200 字）`** (Gift note (optional, up to 200 characters)).
4. Click **`服务器预检`** (Server preflight) to validate eligibility on the server, review the result, and click **`确认赠送`** (Confirm gift).
5. The unit moves into pending escrow storage and is temporarily unavailable to the sender until accepted or returned.

### Receiving, returning, or taking back a unit

1. The recipient opens **`保管库`** (Storage) and selects the unit-gift tab.
2. Click the unit icon to open the native information card showing the sender, timestamp, and gift note.
3. Click **`接受`** (Accept, requires a free hangar slot) or **`退还`** (Return).
4. If the unit is returned while the sender's hangar is full, it stays safely in escrow until the sender frees a slot and clicks **`取回`** (Take back).

Ordinary gift boxes and unit gifts are separate: **`一键领取`** (Claim All) never accepts or returns a friend unit gift, and deleting an ordinary gift note does not return a unit.

### Provenance in the encyclopedia

When selecting a unit in the encyclopedia (**`机体一览`**), units received and accepted as friend gifts display a yellow **`好友赠送`** (Friend gift) badge and `"来自 … · <date>"` in the lower-left corner, plus a **`查看寄语 >`** (View note >) link in the lower-right corner that opens the native information card with the full note and acceptance time. Ordinary units show nothing, and each unit's original acquisition date remains separate.

## Server owner setup in Manager

1. Ensure `friend_unit_gift_server` is installed on both **AgentServer** and **WorldServer**, and `friend_unit_gift_client` is included in the client package.
2. Open **SDGO Mod Manager** and select the **`好友机体赠送 · 服务端`** (Friend unit gifts · Server) card on **AgentServer** and **WorldServer**:
   - **`启用好友机体赠送`** (Enable friend unit gifts) — default **off** (`false`).
   - **`发件人最低对战数（场，0 = 不限制）`** (Sender minimum battles; `0` = no limit) — default `20`.
   - **`发件人最低玩家击坠数（次，0 = 不限制）`** (Sender minimum player kills; `0` = no limit) — default `1`.
   - **`须持有的等级类型组合数（0–12 组，0 = 不限制）`** (Required rank/type tier combinations out of 12: C, CS, CR, B, BS, BR, A, AS, AR, S, SS, SR; `0` = no limit) — default `12`.
   - **`每个组合须持有的不同机体数（台，1–1200）`** (Minimum distinct units per tier; `1–1200`) — default `2`.
3. Save settings and **restart both AgentServer and WorldServer**.

### Casual-server example (open gifting)

To let friends trade units freely without requiring a full 12-tier hangar or PvP kill requirements, set the thresholds in **`好友机体赠送 · 服务端`** to:

- **`启用好友机体赠送`**: On
- **`发件人最低对战数（场，0 = 不限制）`** (`MinBattles`): `0`
- **`发件人最低玩家击坠数（次，0 = 不限制）`** (`MinPlayerKills`): `0`
- **`须持有的等级类型组合数（0–12 组，0 = 不限制）`** (`RequiredTiers`): `0`

Save and restart both **AgentServer** and **WorldServer**.

## Eligibility and timeout rules

- **Mandatory checks:** Cannot gift to yourself; both players must be mutually accepted, unblocked friends; locked, active, assist, expired, forbidden, pending, or saved-fleet/leader units cannot be offered. Equipped skill parts and custom appearance remain attached.
- **Disabling later:** Turning **`启用好友机体赠送`** off and restarting blocks new offers while allowing existing pending accepts, returns, takebacks, and provenance lookups to finish. Resolve pending escrow items before uninstalling the server Mod.
- **Disconnects or timeouts:** If a confirmation times out and displays a pending confirmation notice, do **not** resend immediately. Reconnect, re-open the unit-gift view or Storage to check the authoritative result; accept and return each resolve to a single final outcome.

## Technical details

- **Carrier, 6000-slot hangar support & capability negotiation:** AgentServer validates and forwards extension commands after native login authentication; WorldServer stores escrowed units in its own SQL schema and supports expanded hangars up to `6000` slots alongside `hangar_capacity` (preserving slot allocation above `1200` on accept/takeback). Replies from other Mods sharing the carrier (such as OC or unit appearance) do not overwrite negotiated gift capabilities, and cached detail-read errors leave the friend-menu entry available while reopening an offer resumes failed read-only requests.
- **Discovery backoff:** When capability discovery receives no reply or fails to send, the client retries after **5 s, 15 s, and 60 s**, then at most once every **60 s**, starting with the compatible short native request before expanding to extended requests. Explicit protocol rejections or a disabled server policy stop retries; mutations (send, accept, return) never auto-retry.
- **UI lifecycle & bindings:** Closing or replacing the native information page or Storage retires cached control bindings so scene transitions never write to destroyed controls. The expanded friend menu reuses the native blue menu strip at the right-click coordinates and is not repositioned by background capability polling.
- **Native test runner:** `picker-pagination` (`--phase picker-pagination`) exercises page dots, adjacent arrows, group boundaries, later-page double-clicks, and cancellation via scoped virtual pointer input without confirming a gift; see [native testing](game-test.md).
