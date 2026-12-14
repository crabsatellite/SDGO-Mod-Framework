# Mission HUD timer synchronization

[简体中文](mission-timer-sync.zh-CN.md) · [Back to the feature index](../README.md)

The upper-right mission timer can lag when game updates fall behind, and mission Lua script timers (`SetCheckTime` / `AddCheckTime` / `GetCheckTime` / `LaterCheckTime`) compute elapsed time from `minute * 60 + second`, which wraps negative across the `:59:59 -> :00:00` top of the hour and can stall stage or spawn timers. This fix displays the remaining HUD time from the same mission deadline that drives the central red countdown, and backs mission script timers with a monotonic seconds clock. The game continues to handle mission results through its normal settlement flow.

The fix installs automatically on supported clients with SDGO Mod Framework 1.16.74+ (script-timer rollover fix added in 1.16.97) or the server owner's client update. Restart the game to apply it. SDGO Mod Manager lists **任务界面计时同步** under **Built-in Fixes** with no player settings.

To check the fix in a mission that reaches its time limit, watch both counters. When the central red number reaches 9, the upper-right timer should show 00:09. When the mission reaches its deadline, the timer should show 00:00. [Issue #46](https://github.com/crabsatellite/SDGO-Mod-Framework/issues/46)

## Acknowledgements

The mission script `LaterCheckTime` hour-boundary rollover diagnosis was informed by findings shared by community creator **孤独的厨二** ([Bilibili](https://space.bilibili.com/17327084)), independently audited and reimplemented with a monotonic seconds clock for `GOnline-54BE1568`.
