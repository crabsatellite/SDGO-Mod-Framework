# Native borderless display

[简体中文](native-display.zh-CN.md) · [Back to the feature index](../README.md)

> [!NOTE]
> Disable **`原生无边框显示`** (Native borderless display) in Manager and restart the game at any time to return to the game's standard display options.

Play battles in a borderless window at your chosen render resolution and HUD scale, and optionally replace compatible static UI sprite sheets with upscaled local PNGs — all configured locally in **SDGO Mod Manager** without any server changes.

| Item | Details |
|---|---|
| Who configures it | Players (local client configuration only) |
| Where | Client (`native_display`) |
| Status | **Stable** |

![Result animation and reward panel in a borderless window](native-display-results.webp)

## Map environment

Open **光影与地图环境** in Manager, select a client and enable battle lighting. Public installations start with lighting off. Select all maps or search by name or number. A diamond marks an override. Save and restart the game. Restore inheritance to remove a map's overrides without changing its original files.

![Map weather, clouds and audio settings](native-display-environment.webp)

- **Sky and weather.** Keep the original background, render dynamic clouds or choose a panorama. Outdoor terrain without a native sky pass can render a background during the opaque stage. Roofs still occlude the sky. Indoor and submerged areas suppress added sky and precipitation by default. Space terrain retains its star field.
- **Custom sky.** Use a still 2:1 PNG between 256 and 4096 pixels wide, up to 10 MB. Each scope has one panorama shared across maps that select it. Personal artwork stays local. Only publish artwork you may distribute.
- **Automatic and random.** Auto uses fog colour, terrain type, existing weather and precipitation probability. Set a fixed time or weather or choose a random one each match. Polar terrain favours snow. Deserts default to dry conditions and support dust. Dynamic weather chooses a target every 150 seconds by default and blends for 12 seconds. Original weather effects remain active. Native mode adds no precipitation.
- **Light and clouds.** Adjust direct and ambient light, shadows, cloud coverage, height and speed. Cloud settings affect dynamic skies.
- **Water and audio.** Adjust reflections, ripples and puddles, then audition rain, wind and water separately. In battle the mix follows shoreline distance, camera motion and submersion, multiplied by the master ambience volume.
- **Precedence.** Explicit values win per field in this order — personal map, personal global, owner map, owner global, [map author](map-import.md#map-environment), automatic. Manual time and weather in the basic display panel are fallback personal global choices. Entries sharing one terrain use a single rule.
- **Server defaults.** In an owner client, edit the shared scope and publish through the existing profile workflow. Players keep their own preferences.

## Battle lighting

Enable Native borderless display in Manager, choose **高画质光影** under **战斗光影**, save and restart. Lighting is off by default. Start with both time and weather on Auto and MSAA off for full depth effects. Setting intensity to zero disables lighting.

![Time of day and weather in battle](native-display-lighting.webp)

- Distance fog uses the depth of each pixel. In clear weather the foreground keeps its contrast while distant terrain fades gradually. To reduce haze while keeping the lighting and time of day, select Clear under **光影天气**. A map may still have its own fog effects.
- On ground maps, Auto estimates time and cloud cover from fog colour, uses the map's main light and recognises supported native snowfall. You can also select dawn, day, dusk or night and clear, cloudy, rainy, snowy or foggy weather. Battle particles and map weather remain active. Use Auto if the map already has precipitation to avoid doubling it.
- Surfaces are relit from the original texture colour, with a clear difference between sunlit faces, shaded faces and cast shadows. Map buildings without usable normals are lit by the true direction of each face. Buildings that turn see-through in front of the camera stay see-through.
- Sunlight or moonlight casts shadows across the terrain and units. Look for reflected colour near [author-placed point lights](map-import.md#map-lighting), beams, thrusters and explosions. The renderer selects up to 20 local lights by brightness and distance. Some transparent particles retain only their original glow.
- Exposed flat ground gets wet in the rain. Water reflects buildings and clouds, and raindrops produce ripples. Overhead objects shelter surfaces from added precipitation. Underwater, distant objects fade and high frequencies soften, and crossing the surface plays a splash. Rain combines a distant curtain with close drops, wind carries slow gusts, and playback keeps moving through the recordings so no loop is audible. **环境音量** defaults to 60% and is independent of the game's effects level. Set it to zero to mute ambience separately. Turning effects off in the game, or setting them to zero, also mutes ambience. Save and restart after changing settings.
- Space maps keep their star fields and planets. Ground clouds, fog, precipitation, water and ambience are disabled. Open ground maps can fill a missing sky pass.
- Manager builds a local lighting index from installed maps. Launch through Manager after installing new maps to refresh it. Unrecognised terrain still uses the scene's geometry and lights. Existing maps need no edits. New maps can declare water surfaces and point lights.
- Compact emissive meshes on stationary imported props cast light on nearby units. Range is estimated from mesh size. Overlapping lamp parts merge, and explicit point lights take priority. Moving or destructible props leave no fixed lights.
- Buildings and units outside the view still cast shadows, so shadows hold still as the camera turns. Very distant objects cast none. Reflections prioritise the nearest main water plane, with screen sampling for other elevations. Mesh and texture detail depend on the original assets.
- Shader Model 3.0 and the system shader compiler are required. MSAA or missing native depth sampling can reduce contact shadows and edge accuracy. If compilation fails, native rendering continues and the log identifies the error. To improve performance, reduce the rendering resolution or turn off battle lighting.

### Refined materials, battle damage and collapsing buildings

All three are off by default. Refined materials needs battle lighting, battle damage needs refined materials, and collapsing buildings needs only battle lighting.

- **Refined materials** derives relief from the lines already drawn in each texture, adds fine surface grain up close, and reflects the sky on metal and paint. With a material pack installed, matching textures switch to a sharper version with its own relief, roughness and metalness. Textures without a match stay as they are.
- **Battle damage** marks the armour that was hit. Beam sabres leave a long molten cut that cools from white through orange to char. Beam weapons melt a pit. Rapid-fire weapons chip the paint down to metal. Heavy and special attacks leave dents and cracks. A successful guard leaves only light scuffs. Paint loss and soot grow as health drops. Wounds start to smoke once more than half the health is gone and throw sparks near destruction. A respawn restores clean armour. Destructible buildings also keep craters and scorch marks where they are hit.

![A cooling beam sabre cut and wear at low health](battle-damage.webp)

- **Collapsing buildings**: a destroyed building breaks into large pieces from the point of impact. They fall one after another, pile up in a cloud of dust and sink into the ground after several seconds. On space maps the pieces drift apart. Ruins, fires and sounds set by the map still appear. The map and the server still decide which buildings can be destroyed and how much damage they take.

![A street building and a tower coming down](building-collapse.webp)

Damage marks and debris are visual only. They do not affect damage, collision, hit detection or network data, and each player sees them only on their own screen. Units pass through the debris, and pieces between the camera and your unit turn see-through. The memory limit controls how much video memory a material pack may use. The least recently used materials are released first.

See [Material pack format](material-packs.md) to make your own pack.

## Display & battle HUD settings

### Step-by-step setup

1. Close the game and open **SDGO Mod Manager**.
2. Select your client under **`当前目录`** (Current Directory) and go to **`游戏功能`** (Game features).
3. Switch on **`原生无边框显示`** (Native borderless display), then click **`设置`** (Settings).
4. Choose **`无边框分辨率`** (Borderless resolution), **`战斗 HUD 大小`** (Battle HUD size), and optionally **`战斗画面多重采样抗锯齿（MSAA）`** (Battle MSAA).
5. Click **`保存设置`** (Save settings), then start the game normally.

### Settings reference

| Manager label | Options | Default | Behavior |
|---|---|---|---|
| **`无边框分辨率`** (Borderless resolution) | `desktop`, `1080p`, `1440p`, `2160p` | `desktop` | Battle render resolution (see below) |
| **`战斗 HUD 大小`** (Battle HUD size) | `auto`, `off`, `125%`, `150%` | `auto` | Scales fixed battle HUD elements independently of render resolution |
| **`战斗画面多重采样抗锯齿（MSAA）`** | `off`, `2x`, `4x` | `off` | Offscreen D3D9 MSAA (`2×` / `4×`) resolved before post-process bloom and `Present` |

- **How resolutions behave:**
  - `desktop`: fills the startup monitor. Beyond 3840×2160, the renderer fits the monitor aspect ratio within that limit while the window still fills the screen.
  - Smaller fixed preset (e.g., `1080p` on a `1440p` monitor): opens a centered borderless window at that exact pixel size.
  - Larger fixed preset (supersampling): renders at the larger size and scales the image to fit your monitor while keeping the aspect ratio. For example, selecting `2160p` on a `1440p` monitor renders a `3840×2160` battle frame first and fits it onto your `1440p` screen.
- **How battle HUD scaling behaves:**
  - `auto` sizes battle HUD elements and respawn prompts according to the render dimensions.
  - Choose `125%` or `150%` to force a fixed HUD scale, or `off` to keep native HUD sizing.
- **In-game options:** Choose the battle resolution and fullscreen, window or borderless mode on the display page of the game's own settings. The choice applies at once and is remembered on this PC. Window mode shows a title bar at the selected size. The Manager resolution is the default, and changing it later takes over again.
- **Login & lobby:** The login backdrop reaches both sides of a widescreen monitor, and text cursors scale with the interface. Menus fill the window horizontally and vertically. Pointer input follows the same mapping. This stretches legacy menus horizontally on widescreen monitors. Higher battle resolutions use more video memory and GPU time.

The borderless window keeps its size from login through the return to the room. The result unit uses a separate 3D viewport.

## Local HD image previews

Under **`游戏功能`** -> **`原生无边框显示`** -> **`设置`**, expand **`本地图片高清预览`** (Local HD image preview) to upscale static UI sprite sheets (icons, buttons, illustrations) locally.

1. Click **`原图 PNG`** (Original PNG) and select the full original PNG exported for your client version (keep its original transparent margins and tile layout; edge length `1–4096` px).
2. Choose **`预览倍率`** (Preview scale): **`放大 2 倍（适合 2K / 1440p 屏幕）`** (2× for 2K / 1440p) or **`放大 3 倍（适合 4K / 2160p 屏幕）`** (3× for 4K / 2160p). The enlarged width and height must also stay within `4096` px.
3. *(Optional)* To use an AI-upscaled image, generate a `2×` or `3×` image locally with a tool such as [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN), then select it in **`自备 AI 输出 PNG（可选）`** (Optional AI output PNG).
   If you prompt a local AI model, replace `N` with `2` or `3`:
   > Resize to N times the original width and height and export an sRGB PNG. Preserve the unit's colours, composition, silhouette, icons, text and borders. Enhance existing detail gently. Keep the full colour image and export to a separate file.
4. Click **`1. 生成对比预览`** (1. Generate comparison preview) to preview the result (and compare conventional resize vs. AI output when provided; Manager restores original transparency automatically). You can optionally click **`保存 PNG`** (Save PNG) to save the generated file.
5. Click **`2. 应用到游戏`** (2. Apply to game; each PNG must be `<= 16 MiB`), then restart the client with **`原生无边框显示`** enabled.
   - Generating and applying a different scale for the same source image replaces its existing local entry.
   - To undo a replacement, expand **`本地游戏图片`** (Local game images), click **`恢复原图`** (Restore original) next to the entry, and restart the client.

- **Active budget & fallback:** Up to **24** replacement atlases and **96 MiB** of GPU texture memory can stay resident in game. If a sprite sheet does not match, exceeds the budget, or fails to load, the game falls back to the original texture. Live 3D unit models, stages, animations and battle effects improve automatically through the higher battle render resolution rather than PNG replacement.

## Technical details

- **Pixel-exact texture matching:** Uploaded PNGs are stored with width, height, and two SHA-256 digests (`<W>x<H>-<sha256_32bit>-<sha256_4bit>.png`): one over 32-bit BGRA pixels (`A8R8G8B8`/`X8R8G8B8`, with `X8` alpha forced opaque and fully transparent `A=0` pixels zeroed to `0x00000000`) and one over `A4R4G4B4` textures expanded to 32-bit BGRA (`* 17` per nibble). At runtime (`native_display.sprite_draw` / `native_display.atlas_bind`), the locked level-0 surface is hashed and matched against the stored digest.
- **UV & transform scaling:**
  - `ID3DXSprite` draws (`native_display.sprite_draw`) multiply the source `RECT`, `center`, and `position` by the integer scale `factor` (`2` or `3`) and divide the top two rows of the sprite `D3DMATRIX` (`m[0][0..3]`, `m[1][0..3]`) by `factor` so on-screen layout, hitboxes and sub-sprite crops stay identical.
  - Native `CSprite` draws (`native_display.atlas_render` / `native_display.atlas_bind`), which use normalized `[0..1]` UV coordinates in their vertex buffers, swap the stage-0 texture for that draw and restore the original texture immediately afterward.
  - Fixed battle HUD scaling (`hud_team`, `hud_deathmatch`, `hud_mission`, `hud_grid`, `hud_leader`, `hud_base`, `hud_observer`, `hud_deathmatch_observer`) applies `hudScale` around screen-band anchors (`top-left`, `top-center/right`, `bottom-center`, `center`).
- **Limits:** Preview encoder accepts PNGs up to `32 MiB` and `4096×4096` px; **`2. 应用到游戏`** enforces `<= 16 MiB` per PNG (`kMaxPngBytes`), `<= 2048` px source edge before `2×`/`3×` scaling (`<= 4096` px uploaded), `kMaxAtlases = 24`, and `kMaxTextureBytes = 96 MiB`.
- **Offscreen D3D9 MSAA (`off`, `2x`, `4x`):** When `2x` or `4x` (`D3DMULTISAMPLE_2_SAMPLES` / `D3DMULTISAMPLE_4_SAMPLES`) is enabled, battle frames render to multisampled offscreen color (`CreateRenderTarget`) and depth-stencil (`CreateDepthStencilSurface`) surfaces, resolve back to the render target via `StretchRect` prior to `postprocess_begin` and `Present`, and release all multisample surfaces cleanly before `IDirect3DDevice9::Reset` or `Release`.

Menu and result panels and text draw directly into the selected render target. The 3D preview uses its own viewport and original animations. Available texture detail still depends on the source artwork.

## Attribution

[AmbientSounds](https://github.com/CreativeMD/AmbientSounds) inspired the layered ambience controls. The bundled rain, wind and water effects were independently generated with OpenAI Sound and edited for looping. Close drops, gusts and splashes are synthesised. No audio or code from that Mod is included.

Visual reference for the sky, clouds, aerial perspective and local glow came from **[Photon by SixthSurge](https://github.com/sixthsurge/photon)** running with [Iris](https://github.com/IrisShaders/Iris). This independent Direct3D 9 implementation uses procedural textures. No Photon or Iris code or assets are bundled.

Offscreen D3D9 MSAA render-target resolution approach inspired by Bilibili creator **[孤独的厨二](https://space.bilibili.com/17327084)** and reimplemented natively on `GOnline-54BE1568`.
