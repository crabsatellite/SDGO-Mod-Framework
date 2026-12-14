# Custom skills: records, icons and paired import

[简体中文](unit-skill-import.zh-CN.md) · [Unit import](unit-import.md) · [Full protocol reference (Chinese)](unit-import-protocol.zh-CN.md)

A complete unit publication can introduce skills that do not exist in the target client. Each skill pairs a conflict-checked ID, a native client record with icon resources, and a matching server definition so existing native consumers interpret it directly—a new ID alone does not require a separate skill Mod or deleting the skill.

The walkthrough below uses a fictional **“Training Test Unit”** and **“Training Guard”** skill (`ID 74001`, owner `example-training`, `Defense=5`) to show every file and step. All IDs and paths are illustrative placeholders; authors supply their own records and artwork.

## Choose the input route

| Route | Purpose |
| --- | --- |
| Single-family RAR/ZIP editor | Edits units and weapons; direct confirmation checks the server skill catalog. |
| Project `native_content` / **`配套原生资料`** | Stores and exchanges skill records, resources, and server definitions inside a draft project. |
| Complete publication / **`批量阵容服务端应用（Beta）：整批机体发布包与含新技能机体部署`** | Imports the compiled client catalog, resources, and shared server skill definitions (works for single-family packages too). |

When importing new skills, use the **complete publication / batch route** rather than clearing skills in the single-family editor (`pending_skill_ids` only tracks dependency-ledger state for single-family confirmation and never blocks batch apply).

## 1. Supply the complete native record

Pick an **unused ID in the ordinary skill slot range**: the client routes `1–75000` (plus native part-skill ranges `3220001–3225000`, `3473001–3478000`, `3558001–3559000`, `3613002–3615999`) to ordinary skill slots; new ordinary skills typically use `70001–75000`. IDs outside those ranges enter the extra-skill path and will not activate via `SkillNumber_1/2`. Check target client and server tables for collisions before selecting `74001`.

Provide a complete kind `13`, `1132`-byte record with matching displayed text and parameters:
- Name at byte `5` (`50` UTF-16LE units including NUL)
- Description at byte `531` / `0x213` (`100` UTF-16LE units including NUL for the primary text read by native unit details; the full validated description span up to `+731` covers `300` UTF-16LE units)
- Icon frame as little-endian `u16` at byte `426`
- Shared values matching the server row (`Activate=0`, `ActivateValue=0`, `Defense=5`, `Feature=0`, `UseTarget=0`, icon frame `0`).
- **Type-79 skill parameters**: If the little-endian `u32` at offset `+284` is nonzero, it references a kind `79`, `89`-byte parameter record (`native-type79-89-v1`, or an identical compatible original on the paired client). Multi-form clients select the first or last three entries of the six-slot weapon parameters by transformation state—verify both forms' bindings before authoring the full six-slot payload (e.g., `[0,200,0]` in form 0 + `[300,300,0]` in form 1 -> `[0,200,0,300,300,0]`).

Example authoring attachment layout (authoring input only, not an installable player package):

```text
training-skill/
  manifest.json
  records/training-guard.bin
  sprs/example_training_guard.spr
  txrs/example_training_guard.txr
  skill-atlases.json
  server-skills.json
```

## 2. Bind the icon to the skill

Encode your artwork as a supported texture in `txrs/example_training_guard.txr`, point frame `0` of `sprs/example_training_guard.spr` to it, and declare the binding with [`sdgo.unit-skill-atlases/1`](unit-skill-atlases.schema.json) (keeping skill record `+426` below the sprite frame count and using an independent sprite path). Replace every `<...>` placeholder with the lowercase SHA-256 of the actual bytes:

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

At runtime, `unit_catalog` loads the declared atlas for the registered record, binding `skill-atlases.bin` to the final `catalog.bin`, index, and archive hashes. Recompile after any record or artwork edit.

## 3. Supply the complete server definition

[`sdgo.unit-server-dependencies/1`](unit-server-dependencies.schema.json) accepts a hash-pinned stock template or an explicit full `tbl_SkillRev` row (`BattleMode` is independent of the client's final dispatch byte):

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

Ensure `client_sha256` matches the atlas `record_sha256`, and recompute all affected hashes and IDs if relocating.

## 4. Connect the authoring declarations

The attachment's root `manifest.json` uses [`sdgo.unit-native-content/1`](unit-native-content.schema.json):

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

Reference `74001` in the unit's `SkillNumber_1` or `SkillNumber_2` (and `8000789` at offset `+284` of `records/training-guard.bin`).

## 5. Compile a complete publication

Finalize records and resources, compile the catalog and resource overlay archive, then bind `skill-atlases.bin` to those final hashes:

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

For split archives, pass the ordered whole-stream `archive_sha256`. Output layout:

```text
publication/
  server-plan.json
  form-graph-requests.json                 # when form graph requests are needed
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

`server-plan.json` uses `sdgo.unit-roster-server-plan/1` (`owner`, `revision`, `families`, `skills`, `funnels`, `affiliations`; empty `funnels` still keeps `sdgo.unit-server-funnels/1` with `funnels: []`).

## 6. Apply both sides in Manager

In **`机体导入`**, configure your server group's `WorldServer INI`, select `publication/` under **`批量阵容服务端应用（Beta）`**, run **`1. 写入前检查`**, stop the server group, run **`2. 写入服务端（需先停服）`**, and verify with **`3. 核对服务端数据`**. Distribute `package/` to players, restart the server group, and verify skill name, description, icon, and in-game activation.

## Special weapons and attacks after transformation

A unit's "special attack" after transformation is often a weapon callback rather than a kind-13 passive skill. Check the transformed form's `WeaponNumber_1/2/3/FatalAttack` (1,871-byte record):

| Use | Required content |
| --- | --- |
| Ordinary ranged callback | Function at `+1569`, `ranged` binding, native Lua function, and its referenced resources |
| Special ranged callback | Function at `+1669`, `special_ranged` binding, and dependencies |
| Missile / initializer | Function at `+1771`, `initializer` binding, and dependencies |
| Weapon `SpecialFeature` | Complete kind-12 / 1,559-byte record (`native-type12-1559-v1`) and effect dependencies |
| Funnel / fang | Kind 11, paired server columns, models/animations, and launch/hit/return lifecycle |
| Fixed resources or IDs | Target consumer contract; see [resource bindings](resource-bindings.md) and [skill identities](skill-identity.md) |

Because Lua callback bodies reference ZFX/TXR/MOD paths directly inside compiled bytecode, `owner.units.native_programs.literal_resource_references(program_bytes)` and `validate_resource_dependencies(...)` scan and verify them during batch preflight/apply. Include all referenced effects, textures, and models in the same publication archive.

## Technical details

### Public compile & validation APIs

| API | Purpose |
| --- | --- |
| `owner.units.native_content.validate_project_bindings` | Validates attachment members, records, hashes, and declarations |
| `owner.units.server_dependencies.prepare` | Resolves server definitions, paired fields, conflicts, and ownership without SQL writes |
| `owner.units.compiler.native_catalog` | Compiles unit, weapon, skill (`13`), and parameter (`79`) records into `catalog.bin` |
| `owner.units.skill_parameters.validate_publication` | Resolves each skill `+284` kind-79 reference before SQL |
| `owner.native_archive.build_archive` / `build_archive_file` | Compiles declared resources into the overlay index and archive |
| `owner.units.skill_atlases.compile_bundle` | Binds atlas declarations to final catalog/index/archive hashes into `skill-atlases.bin` |
| `owner.units.batch_server.load_publication` | Validates `server-plan.json`, client catalog, and form-graph requests |

### Multi-target weapons & relocating extra-slot skills

- **Area beams hitting multiple targets**: The client shares a 12-entry damage/message bank; the paired [native data guard](native-data-guard.md) enforces capacity before the second sorted actor pass writes. Test multi-target + scene hits across normal and transformed forms.
- **Relocating an extra-slot skill to an ordinary slot**: Check `owner.units.skill_slots.ordinary(id)`, allocate an unused ordinary ID, clone the 1,132-byte record updating only the leading `u32` ID and optional byte-`354` linked-skill ID (preserving `+284` unless intentionally relocating the kind-79 parameter too), retain compatibility aliases if still referenced elsewhere, and regenerate catalog, atlases, form-graph authorities, and stopped-server SQL in one transaction:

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
