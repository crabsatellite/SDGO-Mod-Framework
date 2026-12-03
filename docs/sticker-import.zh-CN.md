# 自定义贴纸导入

[English](sticker-import.md) · [返回功能目录](../README.zh-CN.md)

![原生纹章库、放置预览、服务端确认保存及重新进入](sticker-import-demo.webp)

在 **SDGO Mod Manager → 服主工具 → 自定义贴纸导入**（面板标题为「自定义贴纸」）中，可以把任意图片制作成游戏原生纹章。项目保存名称、透明图片和首次放置尺寸，并生成成对的客户端资源与服务端定义；原版纹章保持不变。

“原版贴纸名称中文汉化”为独立开关，见[汉化说明](sticker-localization.zh-CN.md)；自定义导入的名称由作者自行设定。

## 5 步快速上手（使用内置「大肥鱼」预设）

建议先用内置的「大肥鱼」公开预设走通一次完整流程：

1. **建立并保存项目**：在「贴纸项目」卡片点击「大肥鱼」旁的**「使用此预设」**，在右侧「项目信息」选择目标**「客户端」**和**「服务器」**，确认「首次放置尺寸」（`0.2–8.0`），然后点击**「保存项目」**。
2. **运行安装前检查**：在**「安装到游戏与生成玩家包」**点击**「1. 安装前检查（可选）」**，检查客户端版本、编号分配、资源路径及服务端归属。
3. **安装到客户端**：关闭所选客户端后，点击**「2. 安装到本机客户端」**（也可点击**「生成玩家分发包」**下载编译包用于分发）。
4. **应用到服务端**：停止目标服务组后，点击**「预览数据库 SQL（可选）」**与**「3. 写入服务端数据库」**并确认变更对话框。
5. **重启并在游戏内使用**：正常重启服务端与客户端，通过服主已有的库存、商城或奖励工具发放纹章，即可在工厂纹章库放置、预览并保存（默认消耗规则见[机体外观](unit-appearance.zh-CN.md)）。

导入器只登记定义，不自动发放物品、上架商品或设定价格；玩家通过**服主提供的客户端包或更新**取得内容，玩家端不运行数据库脚本。

## 导入自定义图片

点击**「新建空白项目」**，填写「名称」「说明」并选择「客户端」和「服务器」，再在「图片」卡片中选择图片（不超过 `16 MiB`）并点击**「导入所选图片」**：

- **支持格式**：「图片格式」卡片会列出本机已启用的解码器（常见支持 PNG、JPEG、BMP、GIF、WebP、TIFF、TGA、DDS、ICO、AVIF、HEIC/HEIF 及受限纯形状 SVG）。若导入动画 GIF/WebP，须勾选**「如果 GIF / WebP 是动画，确认只使用第 1 帧」**。
- **透明通道与画布**：原有透明底完整保留（不会按颜色自动抠除白底）；材质统一规范为 `512 × 512` 居中缩放并以透明区域补齐。
- **预览尺寸 vs 游戏内尺寸**：「制作预览尺寸」仅在**「灰底盾牌参考框与透明棋盘格预览」**中控制 Manager 预览舞台大小；**「首次放置尺寸」**（`0.2–8.0`）才是游戏内首次自由贴花的逻辑尺寸（玩家贴上后仍可继续微调）。

## 常见问题排查

- **按钮置灰**：检查**「安装到游戏与生成玩家包」**顶部状态提示是否缺少目标选择，或存在未保存的修改（每次运行原生操作前必须先点「保存项目」）。
- **删除项目的影响**：「删除项目」仅删除 Manager 工作区内的项目记录，不会撤销已安装的服务端定义或清除玩家库存；已安装项目再次应用时保留原编号。
- **查看调试回执**：打开左下角**「开发者选项」**后，原生操作输出框内会显示可展开的「开发者详情」JSON。

## 技术细节

### 中立图片包协议（`sdgo.owner-stickers/1`）

```python
from pathlib import Path
from owner.stickers import images, protocol

canonical = images.canonicalize_raster(
    Path("roundel.png").read_bytes(), source_name="roundel.png"
)
entry = protocol.make_sticker(
    "training-roundel", "训练队徽", canonical,
    settings={"default_width": 2.0, "default_height": 2.0},
)
manifest = protocol.make_manifest([entry])
protocol.validate_payloads(
    manifest, {entry["image"]["path"]: canonical["png"]}
)
Path("manifest.json").write_bytes(protocol.encode_manifest(manifest))
```

图片固定为 `images/<id>.png` 并声明字节数、宽高与 SHA-256（属于制作输入，不可直接复制到游戏目录）。Manager 原生项目使用 `sdgo.sticker-project/1`，附带 32 位十六进制项目身份与宿主选择；`owner.stickers.compiler.definition(project, image, native_id)` 校验原生定义（名称最多 49 个 BMP 字符）。

### 原生编译契约（`SDGOST1`）

| 产物 | 用途 |
| --- | --- |
| `catalog.bin` | `SDGOST1` v1 目录，包含 kind 38 的 409 字节纹章、配套 kind 34 的 614 字节物品类别及独立首次放置宽高 |
| `definitions.json` | 项目归属、纹章与物品类别编号、名称、源图片摘要及默认尺寸 |
| `resources.zdx` / `resources.zpk` | 经校验的缩略图和材质资源 |
| `resource-overlay.ini` | 绑定资源归档的 SHA-256 |
| `manifest.json` | 可随服主配置分发的内容摘要清单 |
| `server-plan.json` | 定义计划；不含凭据、库存或发放操作 |

- **配套类别与字节布局**：原生库存和发放流程需要配套的第 17 类物品类别（`RefIndex` 指向纹章）。普通纹章固定布局保留未限制等级、阵营与机体字段及 `StickerType=1`：名称位于 `+5`、SPR 路径位于 `+109`、材质路径位于 `+209`，`+205` 四字节保持为零（首次放置尺寸存在目录扩展中）。
- **资源代理与服务端事务**：资源路径限定为 `sprs/sdgo_stickers_<编号>.spr` 与 `txrs/sdgo_stickers_<编号>.txr`，由 `sticker_catalog` 域提供，不改写原版归档。服务端在一个事务内校验归属并更新固定定义（SQL 保留 ASCII 内部名，游戏显示客户端 UTF-16 名称）；客户端安装采用跨进程锁、摘要回执和持久恢复日志。
