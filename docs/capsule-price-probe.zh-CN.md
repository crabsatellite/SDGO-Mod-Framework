# 扭蛋价格探针（Experimental）

[English](capsule-price-probe.md) · [返回功能目录](../README.zh-CN.md)

**Experimental** 只读开发诊断工具，用于记录固定扭蛋机列表页面刷新时八个槽位价格标签的赋值与可见状态。默认关闭。

| mod | 运行在 | 负责 |
|---|---|---|
| `capsule_price_probe` | 客户端 | 整个功能 |

## 安装与开关

日常游玩不要开启本探针。需要排查扭蛋价格标签显示时：

1. 在 SDGO Mod Manager 点击左下角**「显示开发信息」**。
2. 进入**「游戏功能」**，开启**「扭蛋价格探针」**（本工具没有需要填写的参数）。
3. 重启客户端，进入固定扭蛋机页面并翻页触发刷新。
4. 采集完成后关闭**「扭蛋价格探针」**并重启客户端。

正式的价格修复由 `capsule_catalog` 负责（只清除 `uirs/1161.uir` 中八个已知默认价格串，让原生文字缓存正常重建首条标签）。本探针仅采集只读日志证据，不修改文本、币种、SQL、资源文件或账号状态。

## 日志示例

每当扭蛋 UI 对象或从零开始的页码发生变化时，探针向 `sdgo\logs\sdgo.log` 输出记录（单次运行上限 64 次事件）：

```text
capsule_price_probe: capsule-price-probe event=1 ui=03A1B200 page_zero=0 page=1/5 slots=8 text_capture=guarded-static-text-setter
capsule_price_probe: capsule-price-probe slot=0 grid=101 machine=1 gp=1200 point_control=04102100 point_field=readable point_visible=1 pay_control=04102340 pay_field=readable pay_visible=1 text=1200
```

每条槽位日志包含格子 ID、机台 ID、原生 GP 数值、价格与币种控件指针及可见性（`1`/`0`），以及拦截到的价格文本（任一安全校验未通过时记录 `text=unknown`）。

## 技术细节

`capsule_price_probe` 挂钩 `capsule.fixed.refresh_slot_grid`（`CapsuleMachineUI::RefreshSlotGrid`）与 `ui.static_text.set_text`（`CUIStaticText::SetText`）。仅当当前线程处于 `RefreshSlotGrid` 调用栈内、目标控件属于该界面的八个 `PointStatic` 槽位且虚表匹配 `CUIStaticText`、并且返回地址精确落在价格赋值调用点（RVA `0x0039EA54`）时，才读取 32 位 MSVC `std::wstring` 参数。

所有对象、记录向量（`page_count * 8` 条、每条 `0x3FB` 字节，上限 4096 条）、控件、可见性与字符串读取均先经过 `VirtualQuery` 已提交可读范围检查及异常保护拷贝；文本仅允许 1–32 个 UTF-16 字符且仅含数字、逗号、ASCII 空白或 `GB`/`GP`。原生偏移、符号定义与独立逻辑测试见[英文探针契约](../mods/capsule_price_probe/README.md)。
