# 材质包格式

[English](material-packs.md)

材质包给游戏贴图配上更清晰的颜色、凹凸、粗糙度和金属度。它只在战斗光影重新打光时使用，不修改游戏贴图和资源包。删除材质包就恢复原样。

## 安装位置

每个材质包是一个文件夹，放在 `sdgo/mods/native_display/materials/` 下。多个材质包提供同一张贴图时，按文件夹名称排序，使用排在前面的那个。

```text
sdgo/mods/native_display/materials/
  my-pack/
    0123456789abcdef.color.dds
    0123456789abcdef.surface.dds
```

## 文件

文件名前 16 位是贴图指纹（小写十六进制）。两个文件都可以单独提供。

| 文件 | 格式 | 内容 |
|---|---|---|
| `指纹.color.dds` | BC1（DXT1）或 BC3（DXT5） | 更清晰的颜色图，UV 布局与原贴图一致 |
| `指纹.surface.dds` | BC3（DXT5） | A = 法线 X，G = 法线 Y（向下为正），R = 粗糙度，B = 金属度 |

- 宽高为 4 到 4096 之间的 2 的幂，可以大于原贴图。
- 请包含完整的 mipmap。单个文件不超过 24 MB。
- 颜色图的整体色调应与原贴图一致。镂空始终按原贴图的透明度处理。

## 查询贴图指纹

1. 在 Manager 中开启「战斗光影」和「精细材质」，把「战斗光影诊断截图张数」设为 1 以上。
2. 进入目标地图，日志会为看到的每张贴图写一行 `materials: texture 指纹 宽x高 format=格式`。末尾的 `unit` 表示用在机体上，`scene` 表示用在场景上，`refined` 表示已有匹配的材质。

指纹由贴图的宽、高、格式和最高一级像素内容计算，算法见 `mods/native_display/lighting/materials.cpp` 中的 `FingerprintPixels`。

损坏或格式不符的文件会被跳过，并在日志中列出。

请只分享你有权分发的素材。
