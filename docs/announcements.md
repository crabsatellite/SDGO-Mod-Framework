# Scheduled announcements

[简体中文](announcements.zh-CN.md) · [Back to the feature index](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/README.md)

Display server-owner notices and a daily news digest on the login screen (in the native announcement drawer) and inside the game (in the native left-side GM text panel). By default, the daily news digest appears once at login and in-game notices are off.

## Panel layout and separate save buttons

Open **SDGO Mod Manager → 服主工具 → 公告与展示规则** (Announcements & display rules):

1. **Setup**: Expand **`第一步：设置配置文件与游戏／服务器路径`** (Step 1: Set config file & game/server paths) / **`工作目录与配置文件路径（点此修改）`** (Working dir & config file paths — click to edit), pick **`要配置的游戏客户端目录`** (Game client directory to configure), and click **`保存位置设置`** (Save locations).
2. **Two independent sections and save buttons**:
   - **Top card — `每天变化的资讯` (Daily dynamic news)**: Configure news settings and click **`保存资讯设置`** (Save news settings). Click **`立即获取并预览`** (Fetch now & preview) to warm the cache immediately, or **`启动 Manager 定时更新`** / **`停止 Manager 定时更新`** (Start/Stop Manager periodic refresh).
   - **Lower area — Manual notices**: Set the global **`时区（留空跟随服务器本地；中国时间填 480）`** (Timezone; leave empty for server-local, e.g., `480` for UTC+8), add or edit notices, and click **`保存全部公告规则`** (Save all notice rules) in the bottom save bar.
   - **Hot reload**: Once the announcements Mod is installed (a client restart is only needed on initial Mod install or upgrade), **saved rules and news settings reload automatically into the running client within ~1 second**—no client restart required.

## Quickstart: publish a maintenance notice (4 steps)

1. Scroll below the **`每天变化的资讯`** card and click **`新增公告`** (Add notice).
2. Expand the new rule, ensure **`启用此公告`** (Enable this notice) is checked, fill in **`标题`** (Title) and **`正文（最多 960 字，游戏内自动分行翻页）`** (Body; up to 960 chars), and choose **`展示位置`** (**`登录界面公告`** login screen and/or **`游戏内左侧公告`** in-game GM panel).
3. Select **`触发事件（任一满足）`** (Trigger events: enter location, timer, login, lobby, room, battle start, battle end), **`星期`** (Weekdays), daily time window (`00:00`–`00:00` = all day; cross-midnight counts under the start day's date/weekday), and display limits (`0` = unlimited).
4. Click **`保存全部公告规则`** (Save all notice rules) in the bottom bar. To share the saved configuration with other clients, click **`导出已保存的公告配置包`** (Export saved announcement package) to download `SDGO-announcements.zip`; players close the game and install it via **`导入功能扩展包`** (Import Feature Pack) under **`游戏功能`**.

## Dynamic news

The **`每天变化的资讯`** card fetches daily news (**`每日新闻`**), tech headlines (**`科技资讯`**), active Epic giveaways (**`游戏限免`**), and today in history (**`历史上的今天`**):

- **Default behavior**: Login briefing shows 3 news + 2 tech headlines once per day/launch for 25 seconds; in-game tips are off by default (and when enabled, **`仅在大厅显示资讯`** keeps prompts in the lobby). Manual notices always beat dynamic news at equal priority.
- **Caching & giveaway accuracy**: Clients fetch asynchronously on a bounded background thread (default every 6 hours, 48-hour max cache lifetime). Failed sources fall back to recent valid cache; expired news, mismatched history dates, and inactive/permanent-free giveaways are excluded. Giveaway validity is checked strictly against explicit start/end timestamps rather than trusting an upstream `is_free_now` flag, and offer deadlines stay separate from cache expiration.
- **API sources**: Expand **`资讯来源（免费公共实例／自建接口）`** to list up to three fallback root URLs compatible with the open-source [60s API](https://github.com/vikiboss/60s) (HTTPS without URL credentials/tokens, or literal loopback HTTP for local endpoints; pick public instances from the [public list](https://docs.60s-api.viki.moe/7306811m0) or self-host). No account, hangar, or battle data is ever uploaded.
- **Manager background refresh**: Stop the **`公告资讯更新`** service (**`停止 Manager 定时更新`**) before switching the configured client directory.

## Display rules, limits, and timezone

- **Priority & timing**: Higher **`优先级（0–100，越大越先）`** runs first (ties broken by editor order, and **`上移`** / **`复制`** / **`删除`** adjust order/clones). An already visible native notice finishes before the next starts; queued event notices expire if their time window closes while waiting.
- **Shared client-local counters**: Session, daily, and total limits are tracked per client installation (shared across login and in-game locations for the same rule). Editing text keeps counts; use **`复制`** for a fresh rule identity with independent counts.
- **Timezone**: Leaving **`时区`** empty uses the server-local timezone of the machine running Manager; entering a numeric UTC offset (e.g. `480` for UTC+8) overrides it explicitly and distributes that resolved offset to clients.

## Technical details

- **Files**: Shared authoring inputs live in `rules.json`, `runtime.ini`, `news-settings.json`, `news.ini`, and generated `pages/` under the Mod directory (preserved across framework updates). Local counters and fetched cache/pages stay under `sdgo/local-state` and are excluded from `SDGO-announcements.zip`.
- **Native integration**: Login notices embed Windows ATL/WebBrowser controls inside the native announcement drawer (plain text is HTML-escaped) and scale the page with the notice area at high resolutions; in-game notices queue into the native GM text renderer while leaving server-originated immediate GM broadcasts untouched. Supported client builds are verified via symbols, and saves use revision checks to prevent concurrent overwrites.
