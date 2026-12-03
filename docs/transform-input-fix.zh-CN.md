# 缺失动画的变形卡死修复

[English](transform-input-fix.md) · [返回功能目录](../README.zh-CN.md)

修复阿普萨拉斯 III 及已登记导入形态链在缺少过渡动画时变形卡死、导致无法移动和攻击的问题。

| mod | 运行在 | 负责 |
|---|---|---|
| `transform_input_fix` | 客户端 | 整个功能 |

## 修复了什么问题

阿普萨拉斯 III（`24787/24788`）或复用模型的导入多形态机体在切换形态时，如果目标形态缺少过渡动画（`change_ma` 或 `change_ms`），未修复的客户端会一直等待动画结束，导致机体锁定在原地无法移动或开火。

启用本修复后，缺少过渡动画的变形会通过游戏原生的等待与变形退出流程正常收尾，及时解除控制锁定。正常变形、机库数据、等级、强化与涂装均保持原样。

## 安装与生效

本修复随客户端框架自动安装（或通过服主提供的客户端包或更新获取），重启客户端后生效。在 SDGO Mod Manager 的**「修复归档」**中显示为**「缺失动画的变形卡死修复」**，状态为**「自动生效」**，没有需要玩家调整的参数。

支持客户端 `GOnline-54BE1568-00C97000`。排查问题需要临时关闭时，点击**「显示开发信息」**关闭其开关并重启客户端。

## 日志与排错

查看 `sdgo\logs\sdgo.log`：

- `missing-animation transform input recovery active`：表示修复已启用。
- `null transform animation: queued native WAIT and TransformRelease`：表示该次变形触发了空动画恢复。

若仍遇到卡死，请附上出击形态、变形方向、对战模式及客户端版本。回归测试见[原生 GameTest](game-test.zh-CN.md)。

## 技术细节

部分出击形态会先切换模型再请求缺失的 `change_ma`（反向请求缺失的 `change_ms`），动画接口返回空句柄而旧动画事件仍在到达，使更新函数无限等待。

Mod 仅在变形模式为 3、请求句柄为空、旧动画事件仍存在且已锁定目标时介入（覆盖 `24787/24788` 两形态，并通过 `unit_catalog` 的只读接口 `SdgoIsImportedTransformRecoveryV1` 放行归该目录所有、存活且已提交的导入形态链），调用原生空事件 `WAIT` 与 `TransformRelease` 收尾；不添加动画、不用超时强行放行、不重发已接受请求，也不绕过服务端形态图权威。原生函数位置见[英文技术细节](transform-input-fix.md#native-behavior)。
