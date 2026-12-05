# Mission HUD timer synchronization

[简体中文](mission-timer-sync.zh-CN.md) · [Back to the feature index](../README.md)

The upper-right mission timer can lag when game updates fall behind. This fix displays the remaining time from the same mission deadline that drives the central red countdown. The game continues to handle mission results through its normal settlement flow.

The fix installs automatically on supported clients with SDGO Mod Framework 1.16.74 or the server owner's client update. Restart the game to apply it. SDGO Mod Manager lists **任务界面计时同步** under **Built-in Fixes** with no player settings.

To check the fix in a mission that reaches its time limit, watch both counters. When the central red number reaches 9, the upper-right timer should show 00:09. When the mission reaches its deadline, the timer should show 00:00. [Issue #46](https://github.com/crabsatellite/SDGO-Mod-Framework/issues/46)
