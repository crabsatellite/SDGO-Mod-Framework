# FPS cap

[简体中文](fps-limit.zh-CN.md) · [Back to the feature index](../README.md)

Set your rendering frame-rate limit in **SDGO Mod Manager** without speeding up gameplay. For example, setting `144` or `160` lets the game render up to 144 or 160 FPS on a high-refresh monitor, while movement, physics and AI remain at the original 60 Hz.

![Save an FPS setting](mod-manager-demo.webp)

| Item | Details |
|---|---|
| Who configures it | Players (or server owners when preparing a client package) |
| Where | Client (`fps_limit`); no server Mod is needed |
| Effect | Raises or lowers the rendering ceiling while keeping 60 Hz game speed |

## How to set it

1. Close the game if it is running and open **SDGO Mod Manager**.
2. Choose your client under **`当前目录`** (Current Directory) and open **`游戏功能`** (Game features).
3. Make sure **`FPS 上限`** (FPS cap) is switched on, then click **`设置`** (Settings).
4. Set **`最高画面帧率（FPS，填 30–1000，推荐等于显示器刷新率）`** (Maximum frame rate in FPS; `30–1000` recommended to match your monitor refresh rate; integer `1`–`1000`, default `60`) — for example, `144` for a 144 Hz display or `160` for a 160 Hz display.
5. Click **`保存设置`** (Save settings), then start the game with its usual launcher. Restart the game whenever you change this number.

Manager updates your existing `config.xml` directly and keeps your other client settings intact.

## Settings

| Manager label | Default | Allowed values | Takes effect |
|---|---|---|---|
| **`最高画面帧率（FPS，填 30–1000，推荐等于显示器刷新率）`** | `60` | Integer `1`–`1000` (`30`–`1000` recommended) | After restarting the client |

- **Gameplay speed stays 60 Hz:** Whether you pick `30`, `60`, `120`, `144` or `160`, simulation updates, movement and AI remain at native 60 Hz. Resolution, aspect ratio and the native clock source do not change.
- **Smooth battle rendering:** In busy AI battles, if a slow logic update needs to catch up, rendering continues so the screen does not freeze for several seconds while battle logic keeps running.
- **Ceiling, not a guarantee:** The cap is an upper limit. Scene complexity, vertical sync (VSync) and your monitor's physical refresh rate can still keep the actual frame rate below the cap.

## Troubleshooting

Logs are written to `sdgo/logs/sdgo.log` in your client folder. With a cap of `160`, the startup log includes `effective FPS cap=160`.

| Symptom | What to check |
|---|---|
| Saved value has no effect | Make sure **`FPS 上限`** (FPS cap) is enabled in Manager and restart the game |
| `invalid value; using 60` | Enter a whole number from `1` to `1000` and click **`保存设置`** (Save settings) |
| Frame rate stays below the cap | Check scene/AI load, graphics-driver VSync and your display refresh rate |
| Required symbol check fails | Use a supported client (`GOnline-54BE1568-00C97000`) and matching framework files (see [setup](setup.md)) |

## Technical details

- **Configuration storage:** **`FPS 上限`** reads and writes `Framework/Timer@updatefps` directly in the client's `config.xml`; the Mod does not store a separate cap. Missing or invalid values fall back to `60`.
- **Rendering vs. simulation:** The Mod hooks `fps.device.present` to pace `Present` calls at the configured ceiling while keeping the native 60 Hz simulation timer and accumulated time unchanged across menus and battles.
- **Battle catch-up gate:** In native battle state `22`, rendering stays admitted while the simulation timer catches up after slow frames, avoiding multi-second stalls; loading and menu transitions keep their native render admission.
- **Developer FPS sampling:** Turn on **`开发者选项`** (Developer Options) in Manager, open **`FPS 上限`** -> **`设置`** -> **`帧率采样日志`** (`LogFps` in `mod.ini`), click **`保存设置`**, and restart the client. `sdgo/logs/sdgo.log` records `render FPS sample` every five seconds with the average rate of successful `Present` calls (occluded or failed submissions are counted separately). Turn it off again after testing.
- **Supported client & tests:** Targets `GOnline-54BE1568-00C97000`. Developers can reproduce parameter and pacing checks with the [native GameTest FPS suite](game-test.md#fps-cap-without-account-login).
