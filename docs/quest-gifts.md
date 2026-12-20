# Quest claims and gift mail

[简体中文](quest-gifts.zh-CN.md) · [Feature index](../README.md)

Server owners can route individual quest rewards to the native gift mailbox. Players accept, track and submit quests on the original quest page. A successful submission sends one system gift. The player opens the attachment to receive the item. Other quests keep their original delivery behavior.

> Quest submission and gift collection were inspired by community creator **[孤独的厨二](https://space.bilibili.com/17327084)** and independently implemented using native multiplayer quests and gift mail.

## Setup

1. In SDGO Mod Manager, open **任务领取** under owner tools and select the appropriate `WorldServer.ini`. The game and member databases must share a SQL instance.
2. Choose **安装任务领取组件**. Review the maintenance scope, stop the listed services and confirm. This installs separate tables and procedures while keeping the originals intact.
3. Find a quest by name, number or item. Check its objective, item and amount before choosing **改发礼物盒**. Saving a route sends no mail.
4. Enable **任务领取 · 礼物盒** on the World host and restart the service. Install the matching database component first.

The original game still determines participation, progress and completion. There is no retroactive payout. Changing the objective count, item, amount or repeat policy pauses delivery until the owner reviews and reselects the route.

## Delivery and recovery

- Active quests with an existing item category are eligible. Direct currency payouts and special unlocks keep their original handling. The owner supplies all unit and item definitions.
- Completion, the gift, its message and the claim receipt commit together. Failure rolls them back. Retrying a successful claim cannot create another gift. Repeatable quests still require fresh acceptance.
- **已寄出** counts committed gifts. Deleting mail does not reset a quest.
- **恢复原生** changes future submissions only. Restore routes before disabling the World module and restarting. Existing receipts and gift messages remain intact.
