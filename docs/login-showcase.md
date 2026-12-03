# Login unit showcase

[简体中文](login-showcase.zh-CN.md) · [Back to the feature index](../README.md)

Choose which units appear on the game's login screen using the visual **`登录页面机体展示`** (Login unit showcase) panel in **SDGO Mod Manager**. Configuration changes take effect the next time you start the game, without granting units or changing battle stats.

| Item | Details |
|---|---|
| Who configures it | Players (or owners when building a client package) |
| Where | Client (`login_showcase`) via **`登录页面机体展示`** panel |
| Requires | **`startup_crash_fix`** enabled on the client |

## How to configure

1. Open **SDGO Mod Manager**.
2. Open the **`登录页面机体展示`** (Login unit showcase) panel (either from the left navigation, or via **`游戏功能`** -> **`登录页面机体展示`** -> **`设置`** -> **`打开详细配置：登录页面机体展示`**).
3. Under **`配置目标`** (Target), select your client from the **`客户端`** dropdown.
4. Make sure **`启用登录页面机体选择`** (Enable login page unit selection) is switched on.
5. Under **`登录机体来源`** (Login unit source), choose one of the four modes:
   - **`按等级选择`** (By grade, default): check one or more exact grades (defaults to **`SS, SR, SU`**; ordinary **`S`** is a separate checkbox).
   - **`所有机体`** (All units): includes every displayable initial-form unit registered in the client's installed catalog.
   - **`最近注册`** (Recently registered): enter how many of the newest units to include (`1–20000`, default `10`), ordered by client catalog registration order (not unit ID or file modification time).
   - **`指定机体`** (Specific units): search by unit name, ID or grade and check up to `2048` specific units (`1–2048`).
6. Check the live **`当前候选池`** (Current candidate pool) preview below to see how many units match (and preview the first 24 entries).
7. Click **`保存登录展示配置`** (Save login showcase settings) and restart the game.

## How the login screen displays units

- **No repeats per cycle:** Within a game session, the candidate pool is shuffled so units do not repeat until every unit in the pool has been shown. If the pool is empty or unavailable, the game falls back to its original login selection.
- **Oversized units fitted automatically:** Oversized replacement units are scaled down when needed to fit the original login close-up; smaller units are never enlarged. Because the original camera stays unchanged, wide wings or outer weapons may still touch the edge of the close-up.
- **Content pack updates:** Imported units become eligible once their paired client content is installed and active. If you remove a content pack, remove unavailable units from your **`指定机体`** list or switch modes; full client updates preserve your chosen mode and list.

## Technical details

- **Chooser registration:** `login_showcase` registers its selection callback with `startup_crash_fix.dll` via `SdgoRegisterLoginShowcaseChooserV1` (the startup crash fix retains ownership of the native model-loading hook). If optional model-fitting symbols are missing, the expanded showcase stays off while original missing-unit protection keeps running.
- **Bounding-box scaling (`ReplacementScale`):** When a selected replacement unit exceeds the reference bounds (`26 × 26 × 30` around `kTemplateScale = 20.0`), `startup_crash_fix` downscales `fitted_scale` proportionally (`std::min(native_scale, bounded)`), validating finite non-zero coordinates first and never enlarging smaller units.
- **INI keys (`mod.ini`):** `Enabled`, `Mode` (`grades|all|recent|units`), `Grades` (`SS,SR,SU`), `RecentCount` (`1–20000`, default `10`), `UnitIDs` (comma-separated, up to `2048` entries / `22528` chars).
