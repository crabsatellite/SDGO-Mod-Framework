# 自定义技能：记录、图标和两端导入

[English](unit-skill-import.md) · [机体导入](unit-import.zh-CN.md) · [完整协议](unit-import-protocol.zh-CN.md)

完整机体协议包可以携带目标客户端原本没有的自定义技能。只要提供经冲突检查的编号、完整客户端记录与图标资源以及对应的服务端定义，原生消费者就会直接解释这些数据——新增技能编号不需要另写技能 Mod、替换成原版编号或删除技能。

本页以虚构的**「训练测试机」**与**「训练护甲」**技能（`ID 74001`、所有者 `example-training`、`Defense=5`）演示完整文件组织和编译步骤；编号与资源名仅为示例占位，实际记录与素材由作者提供。

## 选对入口

| 输入与入口 | 用途 |
|---|---|
| 单机体 RAR/ZIP 编辑器 | 编辑机体与武器；直接确认会检查服务器现有技能目录。 |
| 制作项目 `native_content` /「配套原生资料」 | 在草稿项目中保存、编辑和交换技能记录、资源与服务端定义（不会直接编译为运行包）。 |
| 完整发布目录 /「批量阵容服务端应用（Beta）：整批机体发布包与含新技能机体部署」 | 导入已编译的客户端目录、资源与共享技能服务端定义（单个机体族也可走此入口）。 |

导入新技能时请走**完整发布目录 / 批量应用入口**，不要为了通过单机体确认而清空技能（`pending_skill_ids` 仅用于单族编辑器跟踪依赖账本，不会阻止批量应用）。

## 1. 准备一个完整的原生技能记录

先选择**符合普通槽分类且未占用的编号**：客户端把 `1–75000`（及部件区间 `3220001–3225000`、`3473001–3478000`、`3558001–3559000`、`3613002–3615999`）划入普通技能槽，新普通技能通常在 `70001–75000` 分配空位；其余正编号会落入额外技能槽且无法通过 `SkillNumber_1/2` 触发。使用 `74001` 前需在客户端与服务端检查全局冲突。

提供完整的 kind `13`、1132 字节记录，同步更新显示文字与数值：
- 名称位于字节 `5`（50 个 UTF-16LE 单元，含 NUL）
- 说明位于字节 `531`／`0x213`（原生机体详情读取的首段为 `100` 个 UTF-16LE 单元含 NUL；含后续子段 `+731` 的完整说明槽位校验跨度为 `300` 个 UTF-16LE 单元）
- 图标帧号为字节 `426` 处的小端 `u16`
- 共享字段须与下方服务端行一致（`Activate=0`、`ActivateValue=0`、`Defense=5`、`Feature=0`、`UseTarget=0`、图标帧 `0`）。
- **Kind 79 技能效果参数**：若 `+284` 处小端 `u32` 非零，则引用一条 kind `79`、89 字节参数记录（`native-type79-89-v1`，或配套客户端字节完全一致的原版）。多形态客户端按变形状态读取六槽武器参数的前三槽或后三槽，作者须核对两端绑定后再给出完整六槽载荷（例如形态 0 `[0,200,0]` 与形态 1 `[300,300,0]` 组合为 `[0,200,0,300,300,0]`）。

制作附件目录结构如下（属于制作输入，非直接安装的玩家包）：

```text
training-skill/
  manifest.json
  records/training-guard.bin
  sprs/example_training_guard.spr
  txrs/example_training_guard.txr
  skill-atlases.json
  server-skills.json
```

## 2. 提供图标，并绑定到这条技能

将作者纹理按支持的格式编码为 `txrs/example_training_guard.txr`，在 `sprs/example_training_guard.spr` 第 `0` 帧引用该 TXR，并用 [`sdgo.unit-skill-atlases/1`](unit-skill-atlases.schema.json) 声明绑定（确保技能记录 `+426` 帧号小于 SPR 总帧数，且使用独立 SPR 路径而非覆盖原版全局图集）。校验前把 `<...>` 替换为实际字节的小写 SHA-256：

```json
{
  "schema": "sdgo.unit-skill-atlases/1",
  "owner": "example-training",
  "revision": "<atlas-revision-sha256>",
  "sprites": [{
    "path": "sprs/example_training_guard.spr",
    "sha256": "<spr-sha256>",
    "textures": [{
      "path": "txrs/example_training_guard.txr",
      "sha256": "<txr-sha256>"
    }]
  }],
  "skills": [{
    "id": 74001,
    "record_sha256": "<complete-1132-byte-record-sha256>",
    "sprite": "sprs/example_training_guard.spr"
  }]
}
```

运行时 `unit_catalog` 按已登记记录选用该图集，`skill-atlases.bin` 会绑定最终 `catalog.bin`、资源索引与归档摘要；修改记录或图片后必须重新编译。

## 3. 提供完整的服务端定义

使用 [`sdgo.unit-server-dependencies/1`](unit-server-dependencies.schema.json)（可选哈希固定的原版模板，或显式填写完整 `tbl_SkillRev` 行；服务端 `BattleMode` 与客户端末尾调度字节互相独立）：

```json
{
  "schema": "sdgo.unit-server-dependencies/1",
  "owner": "example-training",
  "revision": "<server-skills-revision-sha256>",
  "skills": [{
    "id": 74001,
    "client_sha256": "<complete-1132-byte-record-sha256>",
    "definition": {
      "kind": "explicit",
      "origin": "authored",
      "values": {
        "SkillID": 74001,
        "SkillName": "Training Guard",
        "Activate": 0,
        "ActivateValue": 0,
        "MoveLv": 0,
        "DashLv": 0,
        "QuickLv": 0,
        "MotiveLv": 0,
        "BoostIncreaseRate": 0.0,
        "BoostPower": 0,
        "Attack": 0,
        "Defense": 5,
        "RadarRadius": 0,
        "SpIncreaseRate": 0,
        "Scale": 1.0,
        "AutoBulletChargeRate": 0.0,
        "BulletChargeRate": 0.0,
        "AtkSpdRate": 0.0,
        "ActiveResult": 0,
        "Feature": 0,
        "UseTarget": 0,
        "BattleMode": 0,
        "PartSpLevel": 0
      }
    }
  }]
}
```

`client_sha256` 须与图集的 `record_sha256` 指向同一最终记录；换号时同步更新全部引用与摘要。

## 4. 将制作资料连起来

附件根目录 `manifest.json` 使用 [`sdgo.unit-native-content/1`](unit-native-content.schema.json)：

```json
{
  "schema": "sdgo.unit-native-content/1",
  "owner": "example-training",
  "revision": "<native-content-revision-sha256>",
  "records": [{
    "kind": 13,
    "id": 74001,
    "profile": "native-type13-1132-v1",
    "member": "records/training-guard.bin",
    "sha256": "<complete-1132-byte-record-sha256>"
  }, {
    "kind": 79,
    "id": 8000789,
    "profile": "native-type79-89-v1",
    "member": "records/training-guard-parameters.bin",
    "sha256": "<complete-89-byte-record-sha256>"
  }],
  "resources": [{
    "path": "sprs/example_training_guard.spr",
    "member": "sprs/example_training_guard.spr",
    "sha256": "<spr-sha256>"
  }, {
    "path": "txrs/example_training_guard.txr",
    "member": "txrs/example_training_guard.txr",
    "sha256": "<txr-sha256>"
  }],
  "server_skills": {
    "manifest_path": "server-skills.json",
    "manifest_sha256": "<complete-server-skills-json-sha256>"
  },
  "skill_atlases": {
    "manifest_path": "skill-atlases.json",
    "manifest_sha256": "<complete-skill-atlases-json-sha256>"
  }
}
```

在机体记录和服务端定义的 `SkillNumber_1` 或 `SkillNumber_2` 引用 `74001`（并在 `records/training-guard.bin` 偏移 `+284` 写入 `8000789`）。

## 5. 编译完整发布目录

先确定记录与资源，再编译 `catalog.bin` 与资源归档，最后将 `skill-atlases.bin` 绑定到最终摘要：

```python
from hashlib import sha256
from owner.units.skill_atlases import compile_bundle

skill_atlases = compile_bundle(
    [atlas_manifest],
    sha256(final_catalog).hexdigest(),
    sha256(overlay_index).hexdigest(),
    sha256(overlay_archive).hexdigest(),
    {74001: skill_record},
    {
        "sprs/example_training_guard.spr": sprite_bytes,
        "txrs/example_training_guard.txr": texture_bytes,
    },
)
```

分片归档使用归档编译器返回的完整流摘要 `archive_sha256`。发布目录结构如下：

```text
publication/
  server-plan.json
  form-graph-requests.json                 # 有形态图请求时提供
  package/
    manifest.json
    client/sdgo/mods/unit_catalog/
      catalog.bin
      definitions.json
      resource-overlay.ini
      resources.zdx
      resources.zpk
      skill-atlases.bin
      ...
```

`server-plan.json` 使用 `sdgo.unit-roster-server-plan/1`（含 `owner`、`revision`、`families`、`skills`、`funnels`、`affiliations`；无浮游时 `funnels` 仍保留 `sdgo.unit-server-funnels/1` 结构与空数组 `[]`）。

## 6. 在 Manager 应用两端

在「机体导入」配置服务组的 `WorldServer INI`，于「批量阵容服务端应用（Beta）」选择 `publication/`，依次执行**「1. 写入前检查」**、停止服务组、**「2. 写入服务端（需先停服）」**与**「3. 核对服务端数据」**。玩家安装匹配的客户端包后重启服务组，进游戏检查实际技能名称、说明、图标、触发与解除效果。

## 特殊武器与变形后的攻击

变形后的“特殊技能”往往是武器回调而非 kind 13 被动技能，需从对应形态的 `WeaponNumber_1/2/3/FatalAttack`（1871 字节记录）检查：

| 用法 | 必须配套的内容 |
|---|---|
| 普通射击脚本 | `+1569` 函数名、`role=ranged` 绑定、原生 Lua 函数及脚本读取的资源 |
| 特殊射击脚本 | `+1669` 函数名、`role=special_ranged` 绑定及完整依赖 |
| 导弹等初始化回调 | `+1771` 函数名、`role=initializer` 绑定及完整依赖 |
| 武器 `SpecialFeature` | 完整 kind 12／1559 字节记录（`native-type12-1559-v1`）及效果依赖 |
| 浮游／獠牙 | kind 11、服务端定义、模型动作及发射／命中／返回／销毁流程 |
| 原生固定资源／编号分支 | 对应消费端专项绑定；参考[资源绑定](resource-bindings.md)与[技能身份](skill-identity.md) |

由于 Lua 脚本函数体内部可能直接引用 `fxrs/*.zfx`、贴图或模型路径，`owner.units.native_programs.literal_resource_references(program_bytes)` 与 `validate_resource_dependencies(...)` 会在批量预检和应用前扫描并核对资源闭包，务必将全部特效、贴图与模型一同打入同一次发布归档。

## 技术细节

### 公开编译与校验 API

| API | 作用 |
|---|---|
| `owner.units.native_content.validate_project_bindings` | 校验附件成员、记录、摘要与配套声明 |
| `owner.units.server_dependencies.prepare` | 校验完整服务端定义、共享字段、冲突与归属（不写 SQL） |
| `owner.units.compiler.native_catalog` | 将最终机体、武器、技能（`13`）与参数（`79`）编译为 `catalog.bin` |
| `owner.units.skill_parameters.validate_publication` | 在写 SQL 前解析并核对每条技能 `+284` 引用的 kind 79 记录 |
| `owner.native_archive.build_archive` / `build_archive_file` | 将声明资源编译为原生覆盖索引与归档 |
| `owner.units.skill_atlases.compile_bundle` | 绑定图集声明与最终目录／索引／归档摘要生成 `skill-atlases.bin` |
| `owner.units.batch_server.load_publication` | 校验发布目录的服务端计划、客户端目录与形态图请求 |

### 多目标武器与额外技能槽重编号

- **命中多个目标的光束**：客户端共享 12 槽伤害／消息区，配套[原生数据保护](native-data-guard.zh-CN.md)在第二轮排序写入前执行容量校验；验收时应覆盖普通／变形形态下的多目标与场景命中。
- **将额外槽技能迁入普通槽**：使用 `owner.units.skill_slots.ordinary(id)` 检查可用普通编号，复制 1132 字节记录并仅修改首 `u32` 编号与可选字节 `354` 关联技能编号（更换普通编号时通常保留 `+284` 不变），必要时保留旧编号作为兼容别名，并在停服单事务内同步重编目录、图集、形态图与数据库：

```python
import struct
from owner.units.skill_slots import ordinary

assert len(original_record) == 1132 and ordinary(allocated_id)
clone = bytearray(original_record)
struct.pack_into("<I", clone, 0, allocated_id)
linked = struct.unpack_from("<I", clone, 354)[0]
if linked in linked_id_map:
    struct.pack_into("<I", clone, 354, linked_id_map[linked])
ordinary_record = bytes(clone)
```
