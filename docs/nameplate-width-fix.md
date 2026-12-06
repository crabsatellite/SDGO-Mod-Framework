# Overhead unit nameplate width fix

[简体中文](nameplate-width-fix.zh-CN.md) · [Back to the feature index](../README.md)

The client renders floating overhead unit nameplates in battle on fixed `256x32` text textures paired with `128x16` world-space billboards, clipping both ends of longer unit names. This fix measures the rendered single-line width with the caller's font, widens textures exceeding `256` pixels to the next supported power of two (`512`, `1024`, or `2048`), and scales the corresponding overhead billboard width proportionally so glyphs keep their native size, sharpness, and horizontal centering.

This fix installs automatically on supported clients with SDGO Mod Framework 1.16.75 or the server owner's client update and activates on restart. It is listed in SDGO Mod Manager under **Built-in Fixes** as **战斗头顶机体名称完整显示** with no user settings.

To verify in battle, spawn a unit or NPC with a long localized name such as `大魔骑兵（巨型火箭炮DR1复合式）` and inspect its floating overhead nameplate: every character including the prefix and closing parenthesis should remain visible above the unit without left/right clipping or distortion. [Issue #47](https://github.com/crabsatellite/SDGO-Mod-Framework/issues/47)
