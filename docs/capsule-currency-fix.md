# Activity capsule currency fix

[简体中文](capsule-currency-fix.zh-CN.md) · [Back to the feature index](../README.md)

Corrects activity capsule machine 9301 from **99 GP** to **99 coins** in both the machine list and purchase confirmation dialog.

| mod | host | part |
|---|---|---|
| `capsule_currency_fix` | client | the whole feature |

## What it fixes

The server already charges 99 coins (`tbl_ItemMachinePrice` `Type=2, Price=99`) for activity capsule machine 9301, yet the unpatched client's in-memory record marks it as GP and displays **99 GP** in both the list and confirmation prompt.

With this fix active, machine 93 (ID 9301) shows **99 coins** everywhere while other machines, prices, prize pools, and server charging remain unchanged. It works independently alongside shop labels and the optional capsule catalog.

## Installation and status

This fix installs automatically with the client framework (or via the server owner's client package or update) and takes effect after restarting the client. A client that only needs this fix can import `SDGO-CapsuleCurrencyFix-<version>.zip` using SDGO Mod Manager's **`导入功能扩展包`** (Import Feature Pack) while the game is closed, then start the client.

In SDGO Mod Manager it appears under **`内置修复`** (Built-in Fixes) as **`活动扭蛋币种显示修复`** with **`自动生效`** (Automatic) and no user settings. For troubleshooting, click **`开发者选项`** (Developer Options) to temporarily toggle it off and restart the client.

## Logs and troubleshooting

To verify the fix in game:

1. Open the activity capsule page: machine 93 (ID 9301) shows **99 coins**; other machines keep their original currency.
2. Open its purchase confirmation and cancel: currency, price, and current/after balance all use coins.
3. Check `sdgo\logs\sdgo.log` for `capsule_currency_fix: loaded ...` and a result line:

| log line | meaning |
|---|---|
| `activity machine 9301 display currency corrected from type 0 ...` | list copy and client registry record corrected |
| `... is already type 2 (token); no change made` | already correct; no change made |
| `activity machine 9301 display fix refused (<reason>)` | a validation check failed; nothing was changed |
| `required symbol capsule.activity.load_items ...` | unsupported client build; the mod stays off |

## Technical details

After the activity capsule list loads, the mod locates machine 9301, verifies that its price is still 99 and its record layout matches expectations, and updates the currency field to coins in the shared client-memory record read by both the list and purchase confirmation. If any check fails, nothing is written. Game files, server data, prices, prize pools, and billing logic remain untouched. Developer notes: [mods/capsule_currency_fix/README.md](../mods/capsule_currency_fix/README.md).
