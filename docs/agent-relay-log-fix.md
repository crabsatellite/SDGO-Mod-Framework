# Agent relay log fix

[简体中文](agent-relay-log-fix.zh-CN.md) · [Back to the feature index](../README.md)

Fixes an AgentServer crash/invalid-memory read caused by formatting an integer IP address as a string in a built-in relay log message.

| mod | host | part |
|---|---|---|
| `agent_relay_log_fix` | AgentServer | the whole feature |

## What it fixes

One of AgentServer's built-in relay log calls passes an integer IP address to a string format specifier (`%s`), causing the Agent to dereference an integer as a pointer and read invalid memory whenever relay traffic is logged.

With this fix active, the log format string is corrected before relay traffic begins so AgentServer logs cleanly without reading invalid memory.

## Installation and status

Install the server package on Agent hosts with `install_server.ps1 -Role Agent` (see [Setup](setup.md)) and restart AgentServer. In SDGO Mod Manager it appears under **`内置修复`** (Built-in Fixes) as **`中继日志修复`** with **`自动生效`** (Automatic) and no user settings.

For troubleshooting, click **`开发者选项`** (Developer Options), toggle it off, and restart AgentServer. Owner and player networking setup is covered in the [FRP guide](frp-distribution.md).

## Logs and troubleshooting

| log line | meaning |
|---|---|
| `corrected native relay printf IP ...` | fix applied |
| `native relay log already uses an integer IP specifier` | already correct; nothing changed |
| `native relay log format differs; no patch applied` | unexpected Agent build; nothing changed |
| `required symbol agent.relay_log_format ...` | unsupported Agent build; the mod stays off |

## Technical details

The mod resolves `agent.relay_log_format` from the verified AgentServer symbol profile, confirms the expected native printf format string before relay traffic starts, and replaces the string specifier with an integer IP specifier when present. Unmatched builds are left untouched.
