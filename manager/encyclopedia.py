"""Read-only client unit, weapon, skill, radar, multi-form, and acquisition encyclopedia."""
from __future__ import annotations

import configparser
import hashlib
import json

from . import storage
from pathlib import Path
import struct
import threading
from urllib.parse import parse_qs, urlsplit

from .providers import Binary, Provider

RANK_LABELS = {1: "C", 2: "B", 3: "A", 4: "S"}
SUBGRADE_LABELS = {1: "新兵", 2: "普通", 3: "S", 4: "R", 5: "U"}
ATTRIBUTE_LABELS = {0: "拳 (近战)", 1: "剪 (中距)", 2: "布 (远距)"}
RANGE_LABELS = {0: "特殊", 1: "近", 2: "中", 3: "远"}
HIT_TYPE_LABELS = {0: "必杀/特殊", 1: "近战", 2: "实弹", 3: "光束"}
RADAR_AXES = ("推进力", "耐久力", "攻击力", "防御力", "机动力", "必杀技威力")
RADAR_ROW_SIZE = 18


def _safe_mtime_ns(path: Path) -> int:
    try:
        return int(path.stat().st_mtime_ns) if path.is_file() else 0
    except OSError:
        return 0


def _decode_gdt_flexible(raw: bytes, expected_size: int | None = None) -> list[bytes]:
    from owner.units.assets import _decode_gdt

    if len(raw) >= 2 and raw[:2] == b"\xf9\xf8":
        return _decode_gdt(raw, expected_size=expected_size)
    if len(raw) < 12:
        raise ValueError("unsupported unencrypted GDT header")
    size, count, _ = struct.unpack_from("<iii", raw, 0)
    if expected_size is not None and size != expected_size:
        raise ValueError(f"unexpected unencrypted GDT record size: {size}")
    if size <= 0 or count < 0 or len(raw) != 12 + size * count:
        raise ValueError("truncated or invalid unencrypted GDT")
    return [raw[12 + i * size : 12 + (i + 1) * size] for i in range(count)]


def _parse_radar_scales(raw: bytes) -> dict[int, tuple[float, float, float]]:
    scales: dict[int, tuple[float, float, float]] = {}
    for row in _decode_gdt_flexible(raw, expected_size=RADAR_ROW_SIZE):
        if row[4] != 0:
            continue
        axis = int(row[5])
        bottom, top, step = struct.unpack_from("<3f", row, 6)
        if step > 0.0:
            scales[axis] = (float(bottom), float(top), float(step))
    return scales


def _score_radar(value: float, scale: tuple[float, float, float] | None) -> float | None:
    if scale is None:
        return None
    bottom, _top, step = scale
    score = 1.0 + (float(value) - bottom) / step
    return round(max(0.0, min(100.0, score)), 1)


def _decode_unit_record(raw: bytes, *, imported: bool = False) -> dict:
    from owner.units.codec import _tolerant_utf16

    uid = struct.unpack_from("<I", raw, 0)[0]
    grade = raw[308]
    subgrade = raw[309]
    attr = raw[310]
    weapons = list(struct.unpack_from("<4I", raw, 585))
    b_inc, b_dec, b_cap = struct.unpack_from("<3H", raw, 546)
    space, ground, underwater, desert, sky = struct.unpack_from("<5h", raw, 563)
    return {
        "id": uid,
        "imported": imported,
        "name": _tolerant_utf16(raw, 5, 100).strip(),
        "english": _tolerant_utf16(raw, 105, 100).strip(),
        "display_name": _tolerant_utf16(raw, 205, 100).strip(),
        "rank": grade,
        "rank_label": RANK_LABELS.get(grade, str(grade)),
        "subgrade": subgrade,
        "subgrade_label": SUBGRADE_LABELS.get(subgrade, str(subgrade)),
        "attribute": attr,
        "attribute_label": ATTRIBUTE_LABELS.get(attr, str(attr)),
        "battle_cost": struct.unpack_from("<H", raw, 311)[0],
        "star": raw[313],
        "transform_target": struct.unpack_from("<I", raw, 316)[0],
        "hp": struct.unpack_from("<I", raw, 321)[0],
        "shield": struct.unpack_from("<I", raw, 325)[0],
        "shield_type": raw[329],
        "shield_rate": struct.unpack_from("<I", raw, 330)[0],
        "move_level": raw[540],
        "dash_type": raw[541],
        "dash_level": raw[542],
        "quick_step": raw[543],
        "motive_power": raw[545],
        "booster_increase": b_inc,
        "booster_decrease": b_dec,
        "booster_cap": b_cap,
        "tracking": round(float(struct.unpack_from("<f", raw, 552)[0]), 3),
        "striking_power": struct.unpack_from("<H", raw, 556)[0],
        "defensive_power": struct.unpack_from("<H", raw, 558)[0],
        "terrain": {
            "space": space,
            "ground": ground,
            "underwater": underwater,
            "desert": desert,
            "sky": sky,
        },
        "sight": struct.unpack_from("<H", raw, 573)[0],
        "skill_ids": list(struct.unpack_from("<2I", raw, 575)),
        "weapon_ids": weapons,
        "portrait_shop": _tolerant_utf16(raw, 4654, 100).strip().replace("\\", "/"),
        "portrait_capsule": _tolerant_utf16(raw, 4754, 100).strip().replace("\\", "/"),
        "portrait_detail": _tolerant_utf16(raw, 4854, 100).strip().replace("\\", "/"),
        "_raw": raw,
    }


def _decode_weapon_record(raw: bytes) -> dict:
    from owner.units.codec import _tolerant_utf16

    wid = struct.unpack_from("<I", raw, 0)[0]
    range_type = raw[106]
    hit_type = raw[107]
    return {
        "id": wid,
        "name": _tolerant_utf16(raw, 5, 100).strip(),
        "attack_style": raw[105],
        "range_type": range_type,
        "range_label": RANGE_LABELS.get(range_type, str(range_type)),
        "hit_type": hit_type,
        "hit_label": HIT_TYPE_LABELS.get(hit_type, str(hit_type)),
        "damage": struct.unpack_from("<I", raw, 108)[0],
        "speed_rate": struct.unpack_from("<H", raw, 112)[0],
        "range": struct.unpack_from("<I", raw, 114)[0],
        "attack_speed": round(float(struct.unpack_from("<f", raw, 118)[0]), 3),
        "extra_attack_type": raw[122],
        "ammo": struct.unpack_from("<H", raw, 124)[0],
        "reload_time": struct.unpack_from("<H", raw, 126)[0],
        "push_dist": struct.unpack_from("<H", raw, 128)[0],
        "cool_time": struct.unpack_from("<H", raw, 130)[0],
        "special_feature": struct.unpack_from("<I", raw, 132)[0],
        "push_type": raw[136],
        "stun_base": struct.unpack_from("<H", raw, 137)[0],
        "stun_final": struct.unpack_from("<H", raw, 139)[0],
        "pierce": bool(raw[141]),
        "pierce_rate": raw[142],
        "moving_shot": bool(raw[143]),
        "max_combo": raw[612],
    }


def _decode_skill_record(raw: bytes) -> dict:
    from owner.units.codec import _tolerant_utf16

    sid = struct.unpack_from("<I", raw, 0)[0]
    condition = raw[155]
    hp_threshold = struct.unpack_from("<H", raw, 156)[0]
    return {
        "id": sid,
        "name": _tolerant_utf16(raw, 5, 100).strip(),
        "condition_type": condition,
        "hp_threshold": hp_threshold if condition == 2 and hp_threshold > 0 else None,
        "description": _tolerant_utf16(raw, 0x213, 600).strip(),
    }


def _read_sdgoas1_sources(path: Path, out: dict[int, list[str]], label: str) -> None:
    if not path.is_file():
        return
    raw = path.read_bytes()
    if len(raw) < 32 or raw[:8] != b"SDGOAS1\0":
        return
    count = struct.unpack_from("<I", raw, 16)[0]
    cursor = 32
    for _ in range(count):
        if cursor + 16 > len(raw):
            break
        subject, _recipe_id, key_len, text_units = struct.unpack_from("<4I", raw, cursor)
        cursor += 16 + key_len
        byte_len = text_units * 2
        if cursor + byte_len > len(raw):
            break
        text = raw[cursor : cursor + byte_len].decode("utf-16-le", errors="replace").strip("\0").strip()
        cursor += byte_len
        if subject > 0 and text:
            out.setdefault(subject, []).append(f"{label}: {text}")


def _read_capsule_acquisition(path: Path, out: dict[int, list[str]]) -> None:
    if not path.is_file():
        return
    raw = path.read_bytes()
    if len(raw) < 16 or raw[:8] != b"SDGOCAS1":
        return
    count = struct.unpack_from("<I", raw, 12)[0]
    cursor = 16
    for _ in range(count):
        if cursor + 16 > len(raw):
            break
        uid, d_units, f_units, s_units = struct.unpack_from("<4I", raw, cursor)
        cursor += 16
        total_bytes = (d_units + f_units + s_units) * 2
        if cursor + total_bytes > len(raw):
            break
        text = raw[cursor : cursor + d_units * 2].decode("utf-16-le", errors="replace").strip("\0").strip()
        cursor += total_bytes
        if uid > 0 and text:
            out.setdefault(uid, []).append(text)


def _read_collection_acquisition(path: Path, out: dict[int, list[str]]) -> None:
    if not path.is_file():
        return
    raw = path.read_bytes()
    if len(raw) < 20 or raw[:8] != b"SDGOACQ1":
        return
    count, full_units, short_units = struct.unpack_from("<3I", raw, 8)
    header_end = 20 + count * 4
    if header_end + (full_units + short_units) * 2 > len(raw):
        return
    uids = struct.unpack_from("<" + "I" * count, raw, 20) if count else ()
    text = raw[header_end : header_end + full_units * 2].decode("utf-16-le", errors="replace").strip("\0").strip()
    if text:
        for uid in uids:
            if uid > 0:
                out.setdefault(int(uid), []).append(text)


def _overlay_read(root: Path, virtual_path: str) -> bytes | None:
    from owner.native_archive import OverlayReader
    from owner.units.assets import MAX_INDEX_BYTES

    for sub in ("sdgo/mods/unit_catalog", "sdgo/mods/unit_catalog/presets"):
        folder = root / sub
        ini = folder / "resource-overlay.ini"
        if not ini.is_file():
            continue
        parser = configparser.ConfigParser(interpolation=None, strict=True)
        try:
            parser.read_string(ini.read_text("utf-8-sig"))
            sec = parser["runtime"]
            parts = sec.getint("parts", fallback=1)
            chunks = sec.getint("part_chunks", fallback=0)
            folder_resolved = folder.resolve()
            index_path = (folder / sec["index"]).resolve()
            archive_path = (folder / sec["archive"]).resolve()
            if not index_path.is_relative_to(folder_resolved) or not archive_path.is_relative_to(folder_resolved):
                continue
            if not index_path.is_file() or index_path.stat().st_size > MAX_INDEX_BYTES:
                continue
            with OverlayReader(index_path.read_bytes(), archive_path, parts, chunks) as reader:
                if reader.has(virtual_path):
                    return reader.read(virtual_path)
        except Exception:
            continue
    return None


def _pool_previews(folder: Path) -> dict[int, list[dict]]:
    """Only pair the compiled hints with the matching local capsule catalogue."""
    try:
        manifest = json.loads((folder / "manifest.json").read_bytes())
        positions = json.loads((folder / "placements.json").read_bytes())
        revision = manifest.get("catalog_revision")
        if not revision or positions.get("catalog_revision") != revision:
            return {}
        hints = "capsule-acquisition.bin"
        from .engines.capsules.capsule_acquisition import imported_catalog_digest
        if manifest["capsule_acquisition"].get("unit_catalog_sha256") != imported_catalog_digest(folder.parents[2]):
            return {}
        if hashlib.sha256((folder / hints).read_bytes()).hexdigest() != manifest["files"][hints]:
            return {}
        grouped: dict[int, list[dict]] = {}
        for pool in manifest["capsule_acquisition"].get("previews", []):
            if pool["kind"] not in ("fixed", "custom", "activity"):
                continue
            rows, total = pool["units"], pool["total"]
            if not isinstance(rows, list) or any(type(r["unit_id"]) is not int for r in rows):
                continue
            if pool["kind"] == "custom":
                if total is not None or any(r["count"] is not None for r in rows):
                    continue
            elif (type(total) is not int or total <= 0 or
                  any(type(r["count"]) is not int or r["count"] <= 0 for r in rows) or
                  sum(r["count"] for r in rows) > total):
                continue
            for row in rows:
                grouped.setdefault(row["unit_id"], []).append(pool)
        return grouped
    except (OSError, ValueError, TypeError, KeyError, AttributeError):
        return {}


def _add_quest_sources(out, quests, categories, units):
    """Match active quest rewards to their target units through item categories."""
    from owner.units.codec import _tolerant_utf16
    for qid, row in sorted(quests.items()):
        if (len(row) != 1756 or not qid or struct.unpack_from("<I", row)[0] != qid or
                row[4] or row[5] != 1 or row[146] != 1):
            continue
        count = struct.unpack_from("<I", row, 140)[0]
        category, amount = struct.unpack_from("<II", row, 147)
        unit = categories.get(category)
        if not count or not amount or category // 100000 != 11 or unit not in units:
            continue
        name = _tolerant_utf16(row, 10, 100).strip()
        if not name:
            continue
        goal = _tolerant_utf16(row, 156, 800).strip() or f"目标次数 {count}"
        location = "任务 > 对战" if row[113] == 1 and row[155] == 7 else "任务"
        out.setdefault(unit, []).append(f"{location}《{name}》 {' '.join(goal.split())}")


class _CatalogSnapshot:
    def __init__(self, root: Path):
        from owner.units.assets import Baseline, SKILL_FILES, UNIT_FILES, WEAPON_FILES, _decode_gdt
        from owner.units.blueprint_codec import decode as decode_blueprint
        from owner.units.codec import UNIT_SIZE, WEAPON_SIZE
        from owner.units.indexes import catalog_records

        self.root = root
        self.baseline = Baseline(root)
        base = self.baseline

        def read_gdt_overlaid(rel: str) -> bytes | None:
            name = Path(rel).name
            mod_override = root / "sdgo/mods/capsule_catalog/data" / name
            if mod_override.is_file():
                return mod_override.read_bytes()
            return base.read(rel) if base.exists(rel) else None

        radar_raw = base.read("gdrs/0093.gdt") if base.exists("gdrs/0093.gdt") else None
        self.radar_scales = _parse_radar_scales(radar_raw) if radar_raw is not None else {}

        units: dict[int, dict] = {}
        for fid in UNIT_FILES:
            rel = f"gdrs/{fid}.gdt"
            if not base.exists(rel):
                continue
            for row in _decode_gdt(base.read(rel), expected_size=UNIT_SIZE):
                if row[4] == 0:
                    rec = _decode_unit_record(row, imported=False)
                    if rec["id"] > 0:
                        units[rec["id"]] = rec

        weapons: dict[int, dict] = {}
        for fid in WEAPON_FILES:
            rel = f"gdrs/{fid}.gdt"
            if not base.exists(rel):
                continue
            for row in _decode_gdt(base.read(rel), expected_size=WEAPON_SIZE):
                if row[4] == 0:
                    rec = _decode_weapon_record(row)
                    if rec["id"] > 0:
                        weapons[rec["id"]] = rec

        # Load 0007 (legacy/EN) first so 0253 (localized ZH) overwrites overlapping IDs.
        skills: dict[int, dict] = {}
        for fid in SKILL_FILES:
            rel = f"gdrs/{fid}.gdt"
            if not base.exists(rel):
                continue
            for row in _decode_gdt(base.read(rel), expected_size=1132):
                if row[4] == 0:
                    rec = _decode_skill_record(row)
                    if rec["id"] > 0:
                        skills[rec["id"]] = rec

        blueprints: dict[int, dict] = {}
        if base.exists("gdrs/0029.gdt"):
            for row in _decode_gdt(base.read("gdrs/0029.gdt"), expected_size=1197):
                if row[4] == 0:
                    bp = decode_blueprint(row)
                    if bp["id"] > 0:
                        blueprints[bp["id"]] = bp

        root_units: list[int] = []
        root_seen: set[int] = set()
        if base.exists("gdrs/0220.gdt"):
            for row in _decode_gdt(base.read("gdrs/0220.gdt"), expected_size=614):
                if row[4] == 0 and row[5] == 1:
                    ruid = struct.unpack_from("<I", row, 6)[0]
                    if ruid > 0 and ruid not in root_seen:
                        root_seen.add(ruid)
                        root_units.append(ruid)

        quests, categories = {}, {}
        quest_raw = read_gdt_overlaid("gdrs/0088.gdt")
        if quest_raw:
            for row in _decode_gdt(quest_raw, expected_size=1756):
                quests[struct.unpack_from("<I", row)[0]] = row
        category_raw = read_gdt_overlaid("gdrs/0031.gdt")
        if category_raw:
            for row in _decode_gdt(category_raw, expected_size=614):
                if not row[4]:
                    categories[struct.unpack_from("<I", row)[0]] = struct.unpack_from("<I", row, 105)[0]

        for cat_rel in ("sdgo/mods/unit_catalog/presets/catalog.bin", "sdgo/mods/unit_catalog/catalog.bin"):
            cat_path = root / cat_rel
            if not cat_path.is_file():
                continue
            for rid, (kind, raw) in catalog_records(cat_path.read_bytes()).items():
                if kind == 2 and len(raw) == UNIT_SIZE and raw[4] == 0:
                    units[rid] = _decode_unit_record(raw, imported=True)
                elif kind == 10 and len(raw) == WEAPON_SIZE and raw[4] == 0:
                    weapons[rid] = _decode_weapon_record(raw)
                elif kind == 13 and len(raw) == 1132 and raw[4] == 0:
                    skills[rid] = _decode_skill_record(raw)
                elif kind == 33 and len(raw) == 1197 and raw[4] == 0:
                    blueprints[rid] = decode_blueprint(raw)
                elif kind == 34 and len(raw) == 614 and not raw[4]:
                    categories[rid] = struct.unpack_from("<I", raw, 105)[0]
                elif kind == 51 and len(raw) == 1756:
                    quests[rid] = raw
                elif kind == 85 and len(raw) == 614 and raw[4] == 0 and raw[5] == 1:
                    ruid = struct.unpack_from("<I", raw, 6)[0]
                    if ruid > 0 and ruid not in root_seen:
                        root_seen.add(ruid)
                        root_units.append(ruid)

        valid_roots = [ruid for ruid in root_units if ruid in units]
        if not valid_roots and units:
            valid_roots = sorted(units)
        routes_map: dict[int, list[int]] = {}
        for root_id in valid_roots:
            path: list[int] = []
            seen: set[int] = set()
            cursor = root_id
            while cursor in units and cursor not in seen and len(path) < 32:
                seen.add(cursor)
                path.append(cursor)
                cursor = units[cursor]["transform_target"]
            routes_map[root_id] = path

        # Build acquisition sources map per unit_id
        acq_map: dict[int, list[str]] = {}
        _add_quest_sources(acq_map, quests, categories, units)
        _read_capsule_acquisition(root / "sdgo/mods/capsule_catalog/capsule-acquisition.bin", acq_map)
        _read_collection_acquisition(root / "sdgo/mods/capsule_catalog/collection-acquisition.bin", acq_map)
        _read_sdgoas1_sources(root / "sdgo/mods/shop_localization/acquisition-sources.bin", acq_map, "商店")
        _read_sdgoas1_sources(root / "sdgo/mods/operator_catalog/acquisition-sources.bin", acq_map, "副官/任务")

        fixed_raw = read_gdt_overlaid("gdrs/0033.gdt")
        if fixed_raw:
            for row in _decode_gdt(fixed_raw, expected_size=1019):
                mid = struct.unpack_from("<I", row, 5)[0]
                slot_count = min(int(row[11]), 6)
                for idx in range(slot_count):
                    uid = struct.unpack_from("<I", row, 27 + 4 * idx)[0]
                    if uid > 0:
                        acq_map.setdefault(uid, []).append(f"普通扭蛋 #{mid}")

        cand_raw = read_gdt_overlaid("gdrs/0155.gdt")
        if cand_raw:
            for row in _decode_gdt(cand_raw, expected_size=18):
                mid = struct.unpack_from("<I", row, 5)[0]
                uid = struct.unpack_from("<I", row, 9)[0]
                if uid > 0:
                    acq_map.setdefault(uid, []).append(f"自定义扭蛋 #{mid}")

        # Group blueprint recipes by output_unit_id
        bp_by_target: dict[int, list[dict]] = {}
        for bp in blueprints.values():
            target = bp.get("output_unit_id", 0)
            if target <= 0:
                continue
            mats = []
            for mat in bp.get("materials", ()):
                mat_id = int(mat.get("unit_id", 0))
                req_lvl = int(mat.get("minimum_level", 1))
                if mat_id > 0:
                    mat_unit = units.get(mat_id)
                    mats.append({
                        "unit_id": mat_id,
                        "name": mat_unit["name"] if mat_unit else f"#{mat_id}",
                        "min_level": req_lvl,
                    })
            if mats:
                bp_by_target.setdefault(target, []).append({
                    "id": bp["id"],
                    "name": bp["name"] or f"设计图 #{bp['id']}",
                    "min_player_level": bp["minimum_player_level"],
                    "repay_point": bp["repay_point"],
                    "materials": mats,
                })
            acq_map.setdefault(target, []).append(f"设计图合成: {bp['name'] or '#' + str(bp['id'])}")

        # Deduplicate sources preserving order
        for uid, items in list(acq_map.items()):
            acq_map[uid] = list(dict.fromkeys(items))

        self.units = units
        self.weapons = weapons
        self.skills = skills
        self.blueprints_by_target = bp_by_target
        self.acquisition = acq_map
        self.routes = routes_map
        self.valid_roots = valid_roots
        self.root_lookup: dict[int, int] = {}
        for root_id, form_ids in self.routes.items():
            for fid in form_ids:
                self.root_lookup.setdefault(fid, root_id)

        self.pools = _pool_previews(root / "sdgo/mods/capsule_catalog")
        self.index_entries = []
        for root_id in valid_roots:
            unit = units[root_id]
            form_ids = self.routes.get(root_id, [root_id])
            all_names = [units[fid]["name"] for fid in form_ids if fid in units and units[fid]["name"]]
            all_en = [units[fid]["english"] for fid in form_ids if fid in units and units[fid]["english"]]
            sources: list[str] = []
            for fid in form_ids:
                for src in acq_map.get(fid, ()):
                    if src not in sources:
                        sources.append(src)
            has_bp = any(fid in bp_by_target for fid in form_ids)
            if unit["imported"]:
                sources = list(dict.fromkeys(["扩展机体包"] + sources))
            family_weapons = [weapons[wid] for fid in form_ids if fid in units
                              for wid in units[fid]["weapon_ids"] if wid in weapons]
            self.index_entries.append({
                "weapon_names": list(dict.fromkeys(w["name"] for w in family_weapons if w["name"])),
                "weapon_types": list(dict.fromkeys(label for w in family_weapons
                                                   for label in (w["hit_label"], w["range_label"] + ("程" if w["range_type"] in (1, 2, 3) else "")))),
                "id": root_id,
                "name": unit["name"] or f"#{root_id}",
                "english": unit["english"],
                "rank": unit["rank"],
                "rank_label": unit["rank_label"],
                "subgrade": unit["subgrade"],
                "subgrade_label": unit["subgrade_label"],
                "attribute": unit["attribute"],
                "attribute_label": unit["attribute_label"],
                "form_count": len(form_ids),
                "forms": form_ids,
                "form_names": all_names,
                "form_english": all_en,
                "imported": any(units[fid]["imported"] for fid in form_ids if fid in units),
                "has_blueprint": has_bp,
                "sources": sources,
            })

    def form_detail(self, unit_id: int) -> dict:
        unit = self.units[unit_id]
        weapons = []
        special_dmg = 0
        for idx, wid in enumerate(unit["weapon_ids"]):
            w = self.weapons.get(wid) if wid else None
            if idx == 3 and w:
                special_dmg = int(w["damage"])
            weapons.append({
                "slot": idx + 1,
                "slot_label": "必杀" if idx == 3 else f"武器 {idx + 1}",
                "id": wid,
                "data": w,
            })
        skills = []
        for idx, sid in enumerate(unit["skill_ids"]):
            sk = self.skills.get(sid) if sid else None
            skills.append({
                "slot": idx + 1,
                "slot_label": f"技能 {idx + 1} (SP{idx + 1})",
                "id": sid,
                "data": sk,
            })
        raw_stats = [
            ("推进力", unit["dash_level"], 0),
            ("耐久力", unit["hp"], 1),
            ("攻击力", unit["striking_power"], 2),
            ("防御力", unit["defensive_power"], 3),
            ("机动力", unit["motive_power"], 4),
            ("必杀技威力", special_dmg, 5),
        ]
        radar = [
            {
                "label": label,
                "raw": raw_val,
                "score": _score_radar(raw_val, self.radar_scales.get(axis)),
            }
            for label, raw_val, axis in raw_stats
        ]
        return {
            "id": unit["id"],
            "name": unit["name"] or f"#{unit['id']}",
            "english": unit["english"],
            "display_name": unit["display_name"],
            "rank": unit["rank"],
            "rank_label": unit["rank_label"],
            "subgrade": unit["subgrade"],
            "subgrade_label": unit["subgrade_label"],
            "attribute": unit["attribute"],
            "attribute_label": unit["attribute_label"],
            "imported": unit["imported"],
            "battle_cost": unit["battle_cost"],
            "star": unit["star"],
            "hp": unit["hp"],
            "shield": unit["shield"],
            "shield_type": unit["shield_type"],
            "shield_rate": unit["shield_rate"],
            "move_level": unit["move_level"],
            "dash_level": unit["dash_level"],
            "quick_step": unit["quick_step"],
            "motive_power": unit["motive_power"],
            "booster_increase": unit["booster_increase"],
            "booster_decrease": unit["booster_decrease"],
            "booster_cap": unit["booster_cap"],
            "tracking": unit["tracking"],
            "striking_power": unit["striking_power"],
            "defensive_power": unit["defensive_power"],
            "sight": unit["sight"],
            "terrain": unit["terrain"],
            "radar": radar,
            "weapons": weapons,
            "skills": skills,
        }

    def unit_family(self, unit_id: int) -> dict:
        if unit_id not in self.units:
            raise FileNotFoundError(f"未找到机体 #{unit_id}")
        root_id = self.root_lookup.get(unit_id, unit_id)
        form_ids = self.routes.get(root_id, [unit_id])
        if unit_id not in form_ids:
            form_ids = [unit_id]
        forms = [self.form_detail(fid) for fid in form_ids if fid in self.units]
        blueprints = []
        sources: list[str] = []
        for fid in form_ids:
            blueprints.extend(self.blueprints_by_target.get(fid, ()))
            for src in self.acquisition.get(fid, ()):
                if src not in sources:
                    sources.append(src)
        pools = []
        for fid in form_ids:
            for pool in self.pools.get(fid, ()):
                if pool not in pools:
                    pools.append(pool)
        return {
            "pools": pools,
            "root_id": root_id,
            "selected_id": unit_id,
            "forms": forms,
            "blueprints": blueprints,
            "sources": sources,
        }

    def render_portrait_png(self, unit_id: int) -> bytes:
        from owner.units.assets import render_portrait

        unit = self.units.get(unit_id)
        if unit is None:
            raise FileNotFoundError(f"未找到机体 #{unit_id}")
        candidates = [
            unit["portrait_detail"],
            unit["portrait_shop"],
            unit["portrait_capsule"],
        ]

        def read_virtual(vpath: str) -> bytes:
            ov = _overlay_read(self.root, vpath)
            if ov is not None:
                return ov
            return self.baseline.read(vpath)

        for vpath in candidates:
            if not vpath:
                continue
            try:
                return render_portrait(vpath, read_virtual)
            except Exception:
                continue
        raise FileNotFoundError(f"机体 #{unit_id} 没有可渲染的头像资源")


class Encyclopedia(Provider):
    id, title = "encyclopedia", "机体图鉴"
    nav_group = "game"
    fields = {}

    def __init__(self, workspace):
        super().__init__(workspace)
        self._cache: dict[str, tuple[tuple[int, ...], _CatalogSnapshot]] = {}
        self._portraits: dict[tuple[str, int], bytes] = {}
        self._cache_lock = threading.Lock()

    def describe(self):
        return {
            **super().describe(),
            "configured": True,
            "embedded_configuration": True,
            "panel_without_configuration": True,
            "nav_group": self.nav_group,
        }

    def _clients(self) -> list[dict]:
        out = []
        for h in self.workspace.settings.get("hosts", []):
            if h.get("role") != "client":
                continue
            raw_path = str(h.get("path") or "").strip()
            if not raw_path:
                continue
            root = Path(raw_path)
            if (root / "GPackData.zdx").is_file() and (root / "GPackData.zpk").is_file():
                out.append({"id": h["id"], "name": h["name"], "path": str(root)})
        return out

    def _client_root(self, host_id: str | None) -> Path:
        clients = self._clients()
        if host_id:
            for c in clients:
                if c["id"] == host_id:
                    return Path(c["path"])
            raise ValueError(f"未找到指定的客户端目录：{host_id}")
        if clients:
            return Path(clients[0]["path"])
        raise FileNotFoundError("请先添加一个包含 GPackData.zdx/zpk 的游戏客户端目录")

    def _snapshot(self, host_id: str | None) -> _CatalogSnapshot:
        root = self._client_root(host_id)
        key = str(root.resolve())
        sig = (
            _safe_mtime_ns(root / "GPackData.zdx"),
            _safe_mtime_ns(root / "GPackData.zpk"),
            _safe_mtime_ns(root / "sdgo/mods/unit_catalog/catalog.bin"),
            _safe_mtime_ns(root / "sdgo/mods/unit_catalog/presets/catalog.bin"),
            _safe_mtime_ns(root / "sdgo/mods/unit_catalog/resource-overlay.ini"),
            _safe_mtime_ns(root / "sdgo/mods/unit_catalog/presets/resource-overlay.ini"),
            _safe_mtime_ns(root / "sdgo/mods/capsule_catalog/manifest.json"),
            _safe_mtime_ns(root / "sdgo/mods/capsule_catalog/placements.json"),
            _safe_mtime_ns(root / "sdgo/mods/capsule_catalog/capsule-acquisition.bin"),
            _safe_mtime_ns(root / "sdgo/mods/capsule_catalog/collection-acquisition.bin"),
            _safe_mtime_ns(root / "sdgo/mods/shop_localization/acquisition-sources.bin"),
            _safe_mtime_ns(root / "sdgo/mods/operator_catalog/acquisition-sources.bin"),
            _safe_mtime_ns(root / "sdgo/mods/capsule_catalog/data/0031.gdt"),
            _safe_mtime_ns(root / "sdgo/mods/capsule_catalog/data/0088.gdt"),
            _safe_mtime_ns(root / "sdgo/mods/capsule_catalog/data/0033.gdt"),
            _safe_mtime_ns(root / "sdgo/mods/capsule_catalog/data/0155.gdt"),
        )
        with self._cache_lock:
            cached = self._cache.get(key)
            if cached and cached[0] == sig:
                return cached[1]
        snap = _CatalogSnapshot(root)
        with self._cache_lock:
            self._cache[key] = (sig, snap)
            self._portraits = {k: v for k, v in self._portraits.items() if k[0] != key}
        return snap

    def _optional_owned_accounts(self) -> tuple[list[dict], Path | None]:
        hangar_provider = self.workspace.providers.get("hangar")
        ini = hangar_provider.config.get("server_ini") if hangar_provider else None
        if not ini:
            return [], None
        ini_path = Path(ini)
        if not ini_path.is_file():
            return [], None
        try:
            from .database import connect
            from . import storage
            from .engines.hangar.server import ident

            cfg = storage.ini_values(ini_path.read_bytes())
            game = cfg["DB Game"]["DBName"]
            common = cfg["DB Member"]["DBName"]
            cn = connect(ini_path, "DB Member")
            try:
                cur = cn.cursor()
                cur.execute(
                    f"""SELECT U.AccountNumber, P.f_pilot
                        FROM {ident(game)}.dbo.tbl_Users U
                        LEFT JOIN {ident(common)}.dbo.tbl_Account_Pilot P ON P.f_idx=U.AccountNumber
                        ORDER BY U.AccountNumber ASC"""
                )
                return [
                    {"account_number": int(r[0]), "pilot": str(r[1] or f"#{r[0]}")}
                    for r in cur.fetchall()
                ], ini_path
            finally:
                cn.close()
        except Exception:
            return [], None

    def _owned_units_for_account(self, ini_path: Path | None, account_number: int) -> set[int]:
        if ini_path is None or account_number <= 0:
            return set()
        try:
            from .database import connect
            from . import storage
            from .engines.hangar.server import ident

            cfg = storage.ini_values(ini_path.read_bytes())
            game = cfg["DB Game"]["DBName"]
            cn = connect(ini_path, "DB Game")
            try:
                cur = cn.cursor()
                cur.execute(
                    f"""SELECT DISTINCT UnitNumber FROM {ident(game)}.dbo.tbl_UserUnits
                        WHERE AccountNumber=? AND TimeLimit=0 AND RunOut=0 AND Forbidden=0""",
                    account_number,
                )
                return {int(r[0]) for r in cur.fetchall()}
            finally:
                cn.close()
        except Exception:
            return set()

    def _favorites(self, snap, change=None):
        key = hashlib.sha256(str(snap.root.resolve()).casefold().encode("utf-8")).hexdigest()
        path = self.workspace.root / "data/encyclopedia" / (key + ".json")
        roots = {row["id"] for row in snap.index_entries}
        with storage.LOCK:
            ids = set(storage.read_json(path, []))
            if change is not None:
                uid, enabled = change.get("unit_id"), change.get("enabled")
                if type(uid) is not int or uid not in roots or type(enabled) is not bool:
                    raise ValueError("请选择当前图鉴中的机体及收藏状态")
                (ids.add if enabled else ids.discard)(uid)
                storage.atomic(path, storage.json_bytes(sorted(ids)))
            return sorted(ids & roots)

    def request(self, method, path, body, headers):
        split = urlsplit(path)
        route = split.path
        query = parse_qs(split.query)
        host_id = (query.get("host") or [None])[0]
        if method == "GET" and route == "/api/clients":
            accounts, _ = self._optional_owned_accounts()
            return {"clients": self._clients(), "accounts": accounts}
        if method == "POST" and route == "/api/favorite":
            if not isinstance(body, dict):
                raise ValueError("收藏请求无效")
            return {"favorites": self._favorites(self._snapshot(host_id), body)}
        if method == "GET" and route == "/api/index":
            snap = self._snapshot(host_id)
            account_raw = (query.get("account") or [None])[0]
            owned_ids: set[int] | None = None
            if account_raw and account_raw.isdigit():
                _, ini_path = self._optional_owned_accounts()
                owned_ids = self._owned_units_for_account(ini_path, int(account_raw))
            entries = []
            for row in snap.index_entries:
                if owned_ids is not None:
                    entries.append({**row, "owned": any(fid in owned_ids for fid in row["forms"])})
                else:
                    entries.append(row)
            return {
                "total_units": len(snap.units),
                "total_roots": len(snap.index_entries),
                "has_radar_scales": bool(snap.radar_scales),
                "ownership_checked": owned_ids is not None,
                "entries": entries,
                "favorites": self._favorites(snap),
            }
        if method == "GET" and route.startswith("/api/unit/"):
            raw_uid = route[len("/api/unit/") :]
            if not raw_uid.isdigit():
                raise ValueError("机体编号无效")
            snap = self._snapshot(host_id)
            return snap.unit_family(int(raw_uid))
        if method == "GET" and route.startswith("/api/portrait/"):
            raw_uid = route[len("/api/portrait/") :]
            if not raw_uid.isdigit():
                raise ValueError("机体编号无效")
            uid = int(raw_uid)
            snap = self._snapshot(host_id)
            key = (str(snap.root.resolve()), uid)
            with self._cache_lock:
                cached = self._portraits.get(key)
            if cached is None:
                cached = snap.render_portrait_png(uid)
                with self._cache_lock:
                    if len(self._portraits) >= 512:
                        self._portraits.pop(next(iter(self._portraits)))
                    self._portraits[key] = cached
            return Binary(cached, "image/png")
        raise ValueError("图鉴接口未登记")
