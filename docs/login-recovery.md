# Native login recovery

[简体中文](login-recovery.zh-CN.md) · [Back to the feature index](../README.md)

Recovers automatically from "already online" rejections and stalled login waits after a dropped connection.

| mod | host | part |
|---|---|---|
| `login_recovery` | WorldServer | notifies the old Agent connection and retries authentication once after clearing a stale session |
| `login_recovery_client` | client | retries stalled or disconnected logins up to three times and restores login inputs if recovery ends |

## What it fixes

After an unexpected disconnect, the server may still hold a stale session and reject your next login as "already online", or the client may hang indefinitely on the login wait screen.

- On WorldServer, `login_recovery` notifies the previous Agent connection to drop the old session and repeats authentication once within the same request once credentials have been verified.
- On the client, `login_recovery_client` detects stalled or dropped login waits and runs up to three automatic native reconnect retries (up to 15 seconds per phase, 1/2/4-second backoff, 90-second total budget). Nickname prompts and other interactive gates pause the timer; wrong passwords, bans, and explicit rejections stop retrying; pressing `Esc` cancels recovery. Once recovery ends, your original login inputs are restored so you can try again.

Normal logins, wrong passwords, bans, inventory, currencies, and unrelated network outages are unchanged. The client keeps the username and password digest only in process memory during the attempt, clears them on success, cancellation, or exit, and never writes them to disk or logs.

## Installation and status

Both parts are automatic fixes with no user settings, listed in SDGO Mod Manager under **`修复归档`** (Fix archive):

- **`login_recovery`** (**`异常断线登录恢复`**): install the matching framework server files on WorldServer and restart WorldServer.
- **`login_recovery_client`** (**`登录等待自动恢复`**): players receive it via the server owner's client package or update; restart the client to apply.

Both show **`自动生效`** (Automatic). For troubleshooting, click **`显示开发信息`** (Show developer info) to temporarily toggle either off and restart the corresponding host.

## Logs and troubleshooting

- **WorldServer:** `native authenticated old-session recovery active` confirms activation; `retrying authentication once in the same request` records a recovery attempt (not final login success). Passwords and login packets are never logged.
- **Client:** `native reconnect` and `native retry request` record recovery actions; `interactive native login page restored` confirms input controls returned; `native login completed into usable lobby/hangar` confirms login entered the lobby or hangar.
- If login still fails repeatedly, check the native login reply and Agent connectivity; incompatible host builds skip activation.

## Technical details

On `WorldServer-548A86E3-0010C000`, the server hook runs only after the duplicate-session branch authenticates the request and calls `ForceDisconnetUserDB`. It sends the original eight-byte `0x1F4B` Agent logout notice before repeating authentication (preventing a later account-keyed logout notice from dropping the newly admitted session), using a request-local single-retry guard and x86 `thiscall` with registers and FP/SIMD state preserved.

On the client, recovery invokes the native logout/reconnect command, discards stale queued replies, prevents duplicate submissions from replacing a waiting identity, and explicitly removes `REQ_LOCAL_LOGIN_USER` via the native request API before reopening input (because native timeouts only stamp time without clearing the request lock). Readiness requires the newly initialized Gate owner and genuine lobby/hangar entry rather than a bare authentication reply or transitioning controls; channel selection pauses the watchdog when ready VS, mission, or clan choices appear, and Gate/channel lifetimes stay separate.
