# 本地崩溃诊断包与详情窗口

[English](crash-reporting.md) · [返回功能目录](../README.zh-CN.md)

当游戏客户端或服务端发生未捕获原生异常退出前，`sdgo/core.dll` 会自动在本地生成离线崩溃诊断压缩包；交互式 `GOnline.exe` 客户端还会弹出原生 Win32 崩溃诊断详情窗口，方便玩家保存或把诊断包发给服主／开发者排查。

## 生成位置与打包内容

所有诊断文件**仅保存在本地，不作任何网络上传**：

- 保存路径：`sdgo\logs\crashes\crash-YYYYMMDD-HHMMSS-<host>-pid<pid>.zip`
- 压缩包内容：
  - `crash-summary.txt`：可读摘要，包含异常码／触发模块偏移、x86 寄存器、调用栈以及已加载模组清单（按 `official` 官方模组 `sdgo\mods`、`owner` 本服程序包 `sdgo\owner-mods`、`local` 本地模组 `sdgo\local-mods` 分层列出版本、启用状态与 DLL 校验）。
  - `crash-report.json`：结构化异常、寄存器、调用栈、各层模组版本号、配置哈希与模块基址 JSON（`network_upload: false`）。
  - `crash.dmp`：调用 `dbghelp.dll` 生成的 Windows 小型转储文件（MiniDump）。
  - `runtime-status.json`：当前进程的 `sdgo\local-state\runtime\<pid>.json` 运行清单（若存在）。
  - `recovered-errors.jsonl`：同一次会话内由 `native_data_guard` 记录的可恢复原生查询失败事件（若存在）。
  - `logs\sdgo.log` 与 `logs\sdgo.prev.log`：即时落盘刷新后的当次及前次核心日志。

## 隐私脱敏规则

写入报告文本、JSON 与压缩包内日志副本前，会自动遮罩以下敏感信息：

- 游戏根目录路径（`<GAME_DIR>`）与 Windows 用户目录路径（`<USERPROFILE>`）
- 非回环 IPv4 地址（`<IPv4>`）
- `password=`、`pwd=`、`passwd=`、`token=`、`secret=` 凭据值（`[REDACTED]`）

## 全局开关（`sdgo\sdgo.ini`）

```ini
[crash]
enabled=1
dialog=1
include_minidump=1
max_archives=20
```

- 服务端进程（`WorldServer`、`AgentServer`、`BattleServer`）与自动化 `GameTest` 运行只静默保存 `.zip` 诊断包并直接退出，不弹出阻塞窗口。
- 交互式客户端崩溃窗口支持**打开诊断目录**（在资源管理器中直接定位生成的 `.zip`）与**复制摘要**（复制脱敏后的报告文本到剪贴板）。
