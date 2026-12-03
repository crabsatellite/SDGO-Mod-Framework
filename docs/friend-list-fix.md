# Friend list fix

[简体中文](friend-list-fix.zh-CN.md) · [Back to the feature index](../README.md)

Fixes offline friends disappearing, outdated pilot names, broken offline friend conversations, and the missing chat input box in the native friend list and messenger.

| mod | host | part |
|---|---|---|
| `friend_list_fix` | WorldServer | returns the complete list with current pilot names and fills missing member ranks from game profiles |
| `friend_list_client_fix` | client | restores the messenger layout, preserves complete cached names, localizes the home context menu, and opens accepted offline conversations |

## What it fixes

In the unpatched game, a single offline friend or incomplete record truncates the friend list, pilot names go stale or turn into question marks, opening chat with an offline friend is blocked, and the messenger loads a parts-exchange screen without a chat input box.

With both parts active, all friends remain visible with up-to-date names and ranks, accepted offline friends can open the conversation window, the messenger loads the proper chat layout, and the home screen's top-right **USER LIST** shows Chinese context-menu actions (including [friend unit gifts](friend-unit-gift.md) if enabled).

**Offline whisper delivery is not added:** sending a message to an offline friend still returns the native error `0x1407` (`0x1406` for an unknown name); use in-game mail for offline messages.

## Installation and status

Both parts are automatic fixes listed under **`修复归档`** (Fix archive) in SDGO Mod Manager with **`自动生效`** (Automatic) and no user settings (`friend_list_fix` as **`好友列表修复`** on WorldServer; `friend_list_client_fix` as **`好友列表与聊天界面修复`** on the client). After installing, restart WorldServer and log in again with the updated client (the friend list is fetched once per login).

Database requirements for WorldServer:

- The WorldServer database account needs permission to create a schema and procedures and read metadata, plus read access to `[DB Game] DBName` to fill missing member ranks (existing member ranks take precedence; if game-rank lookup is unavailable, the friend list still works from the member database).
- The pilot-name column supports `nvarchar(20)` through `nvarchar(4000)` (including `nvarchar(50)`); columns shorter than 20 characters, other types, and `nvarchar(max)` remain unsupported.

For troubleshooting, click **`显示开发信息`** (Show developer info) to temporarily toggle either part off and restart the corresponding host.

## Logs and troubleshooting

| log line | meaning |
|---|---|
| `friend list fix registered; owned SQL query initializes on the first list request ...` | server part loaded; initializes on the first friend-list request |
| `friend list policy unavailable; native database failure returned, retry is allowed` | initialization failed; native failure returned and next request may retry |
| `accepted offline friends may open the native conversation UI ...` | client part loaded |

## Technical details

On the client, the messenger normally requests `uirs/1364.uir` (a parts-exchange layout without a chat box). `friend_list_client_fix` redirects only the two verified messenger call sites to the archive's `uirs/0553.uir` while keeping `1364` for parts exchange, preserves complete cached names when lossy status updates arrive with question marks, admits only complete accepted offline friends, and localizes both the home community and messenger context menus.

On WorldServer, the stock `LEFT JOIN` query sends SQL `NULL`s to an OLE DB binding without status buffers, stopping the row reader on the first incomplete row. `friend_list_fix` borrows the authenticated `[DB Member] DBName` session, derives the pilot-name column's collation and code page so mixed Thai/Chinese Unicode columns encode cleanly, fills missing rank fields from `[DB Game] DBName` without altering player records, and creates an ownership-marked query copy inside `sdgo_friend_list_fix` on first request (leaving `dbo.sp_FriendsList` and the five-parameter / 17-column contract intact). Evidence: [client](investigations/friend-list-client.md), [server](investigations/friend-list-server.md).

## Developer tests

```powershell
cmake --build build --config Release --target friend_list_fix friend_list_client_fix friend_list_fix_test friend_list_client_fix_test friend_list_db_test
ctest --test-dir build -C Release -R friend_list --output-on-failure
```

For an existing native server, the metadata-only check uses its WorldServer INI for authentication without installing queries, modifying tables, or querying player records:

```powershell
.\build\Release\friend_list_db_test.exe --name-layout-only <path-to-WorldServer.ini>
```

Run without `--name-layout-only` only against the disposable fixture database expected by the full policy test.
