# Capsule multi-draw

[简体中文](capsule-multipull.zh-CN.md) · [Back to the feature index](../README.md)

Open an ordinary GP, coin, activity or collection capsule. **Buy** draws once. **Multi-draw** shows how many draws are available.

![Preview the count and price, check reward cards and return to the machine](capsule-multipull.webp)

The batch and confirmation buttons use the purchase dialog’s native compact skin. The glow extends beyond the button on hover while its face and caption stay in place. Moving away restores the normal colors. Buy and Cancel retain the original localized captions and spacing.

## Buying and collecting rewards

1. The count is limited by the balance, unit price, server cap and remaining collection quota, up to 10. With 12 of 15 weekly draws used and enough GP, the button offers three draws.
2. Check the total cost and projected balance. **Confirm** submits that count. **Back** restores the single price and purchase controls. Wait for settlement before starting another batch.
3. Each reward has its own card. Ordinary and coin units go to the hangar. Activity and collection items go to storage. GP vouchers credit the wallet directly.
4. You can click **Draw again** while units from the previous batch are still syncing to the hangar. The button shows `即将抽取...` and submits one batch when the sync finishes, however many times you click. Closing the results before that cancels it. It waits up to 45 seconds. If the sync fails, sign in again to check your rewards before spending more. Only Close remains when the quota or funds run out.

Collection draws recheck catalog progress, owned units and pending rewards after each award. When fewer than ten draws remain, the button shows the smaller batch size.

## Server settings

Enable both components in SDGO Mod Manager. The server can enable ordinary, coin and activity machines separately. Collection follows the activity switch. The batch cap is 1–10 and defaults to 10. Leave enough free hangar or storage slots.

Update the server before clients. Collection quota display requires both capsule_multipull_server and capsule_multipull_client 0.1.3 or later. Batch draw client 0.1.5 needs friend_unit_gift_client 0.1.17 or later. The server checks the price and quota, charges the wallet and delivers rewards in one transaction with a receipt per request ID. If the connection drops before the receipt arrives, check your balance and rewards before buying again.

> UX workflow inspired by community creator **[孤独的厨二](https://space.bilibili.com/17327084)** and reimplemented cleanly for native multiplayer client/server execution.
