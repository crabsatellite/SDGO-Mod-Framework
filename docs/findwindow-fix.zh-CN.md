# 通用输入法修复（FindWindowW）

[English](findwindow-fix.md) · [返回功能目录](../README.zh-CN.md)

恢复游戏进程内外部 DLL 的正常窗口查找，防止讯飞等输入法让整合包客户端卡死或崩溃，同时保留游戏原有的多开能力。

| mod | 运行在 | 负责 |
|---|---|---|
| `findwindow_fix` | 客户端 | 整个功能 |

与 [`ime_fix`](ime-fix.zh-CN.md)（修正游戏读取已提交文字的长度）相互独立。

![游戏大厅中使用输入法](findwindow-fix-ime.png)

## 修复了什么问题

整合包的汉化插件 `SDPlus.dll` 把系统函数 `FindWindowW` 替换成了一段不会真正查找窗口的代码：它只应付游戏自己的单开检查（让客户端可以多开），其余调用方一律拿到假句柄；当类名为 `NULL` 或 atom 时还会直接崩溃。

输入法运行在游戏进程内部。需要查找后台窗口的输入法（例如查找 `iFlyPlatform.exe` 的讯飞输入法）会把初始化请求发给假句柄，随后在游戏界面线程上无限期等待，导致整个客户端卡死。不查找窗口的输入法（例如微软拼音）则不受影响。

启用本修复后，来自 `GOnline.exe` 和 `SDPlus.dll` 的调用保持原有行为（多开不受影响），而进程内其他所有代码（不区分具体输入法或 DLL）都恢复正常的顶层窗口查找。

## 安装与生效

本修复随客户端框架自动安装（需要配套版本的 `sdgo\core.dll` 提供 `HookSystemExport`），重启客户端后生效。在 SDGO Mod Manager 的**「修复归档」**中显示为**「输入法兼容修复」**，状态为**「自动生效」**，没有需要玩家调整的参数。

排查问题时，点击**「显示开发信息」**可临时关闭该修复（会在 `sdgo\sdgo.ini` 的 `[mods]` 下写入 `findwindow_fix=0`），也可在对应卡片的**「说明」**中开启开发者开关**「诊断日志」**（`Trace`：设为 1 时记录每次外部窗口查找返回的句柄而非仅第一次，不记录窗口名）；修改后重启客户端生效。

## 日志与排错

```text
findwindow_fix: hooked system export user32.dll!FindWindowW
findwindow_fix: ready: normal FindWindowW for every caller except GOnline.exe and SDPlus.dll
findwindow_fix: window lookup for an external caller: 000105DC
```

| 日志 | 含义 |
|---|---|
| `window lookup for an external caller: ...` | 游戏以外的 DLL 查找窗口并取得了真实句柄 |
| `core lacks HookSystemExport` | `sdgo\core.dll` 版本过旧，请重新安装完整客户端包 |
| `SDPlus.dll is not loaded; nothing to fix` | 当前目录没有 `SDPlus.dll`，窗口查找未被破坏，本 Mod 不启用 |
| `hook system export user32.dll!FindWindowW failed: ...` | 已有其他 Mod 占用了该钩子 |

本修复只处理窗口查找；如果某个输入法仍然导致卡死，说明原因另有他处。

## 技术细节

`SDPlus.dll` 由整合包的 `GOnline.exe` 导入，将 `user32!FindWindowW` 替换为 `SDPlus.dll+0x3020`：

- 类名 `_GONLINE_` 且标题 `Gundam Online` 时返回 `NULL`（表示“未运行”）。
- 其余查询返回 `-1` 或 `+1`（字符串比较符号），并非有效窗口句柄。
- 类名为 `NULL` 或 atom 时按字符串解引用导致崩溃。

`GOnline.exe` 只在 `0x004914F6` 调用一次 `FindWindowW` 执行单开检查。

`findwindow_fix` 通过核心的 `HookSystemExport`（MinHook）挂钩该导出，trampoline 将 `SDPlus.dll` 的补丁保留为上一层调用。加载时记录 `GOnline.exe` 和 `SDPlus.dll` 的地址范围，并按返回地址分派：

- 来自这两个模块的调用交给 `SDPlus.dll` 原逻辑。
- 其余调用（含后续加载的 DLL 与动态代码）改用 `FindWindowExW(GetDesktopWindow(), NULL, class, title)`，只查找顶层窗口，保留 `NULL`/atom 参数语义且不改动 `GetLastError()`。

`SDPlus.dll` 另修改了 `MultiByteToWideChar` 和 `WideCharToMultiByte`，仅用于重映射代码页 874（泰文），其余代码页原样透传，不影响输入法。

开发测试：构建后运行 `tests/findwindow_fix_test.ps1`，在独立桌面上用真实核心与 Mod 对照 `SDPlus.dll` 逻辑副本验证（模拟调用方 `SDPlus.dll` 与 `generic_input_method.dll`）。
