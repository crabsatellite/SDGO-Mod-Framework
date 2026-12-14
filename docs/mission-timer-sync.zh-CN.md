# 任务界面计时同步

[English](mission-timer-sync.md) · [返回功能目录](../README.zh-CN.md)

当游戏更新次数积欠时，右上角任务计时可能落后；同时原版任务脚本计时器（`SetCheckTime` / `AddCheckTime` / `GetCheckTime` / `LaterCheckTime`）按 `分 * 60 + 秒` 计算耗时，跨 `:59:59 → :00:00` 整点时会回绕为负数导致阶段或刷怪计时卡住。修复后，右上角和中央红字都按原生任务截止时间显示，任务脚本计时器改为单调秒表计算，任务按游戏原有流程结算。

本修复随 SDGO Mod 框架 1.16.74+（脚本跨整点修复自 1.16.97 加入）或服主提供的客户端更新自动安装在兼容客户端上，重启游戏后生效。在 SDGO Mod Manager 的**「内置修复」**中显示为**「任务界面计时同步」**，无需调整参数。

任务打到时限时可同时观察两处读数。中央红字显示 9 时，右上角应显示 00:09，任务到达时限时应显示 00:00。[问题 #46](https://github.com/crabsatellite/SDGO-Mod-Framework/issues/46)

## 致谢

任务脚本 `LaterCheckTime` 跨整点回绕卡阶段问题的线索参考自 B 站作者 **[孤独的厨二](https://space.bilibili.com/17327084)** 的实践，并已在 2015 客户端 `GOnline-54BE1568` 上独立复核并以单调秒表重写。
