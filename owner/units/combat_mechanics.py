"""Generic SDGM v2 binary encoder/decoder matching include/sdgo/unit_combat_mechanics.h."""
from __future__ import annotations

import math
import struct

FORMAT_MAGIC = 0x4D474453  # "SDGM" little-endian
FORMAT_VERSION = 2
MAX_RULES_PER_TABLE = 512
MAX_BUNDLE_BYTES = 512 * 1024

HEADER_STRUCT = struct.Struct("<9I")
HOLD_CHARGE_STRUCT = struct.Struct("<5I4Bf32s48s48s48s48s")
FANG_VOLLEY_STRUCT = struct.Struct("<3IBBH")
ABC_MANTLE_STRUCT = struct.Struct("<2If32s")
HP_FORM_LOCK_STRUCT = struct.Struct("<4IB3s")
SKILL_WEAPON_SCALE_STRUCT = struct.Struct("<7I")


def hash_bytes(data: bytes) -> int:
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


def _encode_ascii_field(value: object, size: int, field: str, *, is_path: bool) -> bytes:
    raw = str(value or "").encode("ascii")
    if len(raw) >= size:
        raise ValueError(f"hold_charge {field} exceeds {size - 1} ASCII bytes")
    if any(b < 0x20 or b > 0x7E for b in raw):
        raise ValueError(f"hold_charge {field} contains unsupported characters")
    if is_path and raw:
        text = raw.decode("ascii")
        if text.startswith(("/", "\\")) or ":" in text or ".." in text:
            raise ValueError(f"hold_charge {field} must be a safe relative path")
    return raw + b"\x00" * (size - len(raw))


def _decode_ascii_field(raw: bytes, field: str = "field", *, is_path: bool = False) -> str:
    trimmed = raw.split(b"\x00", 1)[0]
    try:
        text = trimmed.decode("ascii")
    except UnicodeDecodeError as error:
        raise ValueError(f"combat mechanics {field} contains non-ASCII bytes") from error
    if any(b < 0x20 or b > 0x7E for b in trimmed):
        raise ValueError(f"combat mechanics {field} contains unsupported characters")
    if is_path and text and (text.startswith(("/", "\\")) or ":" in text or ".." in text):
        raise ValueError(f"combat mechanics {field} must be a safe relative path")
    return text


def encode(
    catalog_hash: int = 0,
    *,
    hold_charge_rules: list[dict] | tuple[dict, ...] = (),
    fang_volley_rules: list[dict] | tuple[dict, ...] = (),
    abc_mantle_rules: list[dict] | tuple[dict, ...] = (),
    hp_form_lock_rules: list[dict] | tuple[dict, ...] = (),
    skill_weapon_scale_rules: list[dict] | tuple[dict, ...] = (),
) -> bytes:
    """Encode generic combat mechanic rules into a payloadHash-verified SDGM v2 bundle."""
    tables = (
        hold_charge_rules,
        fang_volley_rules,
        abc_mantle_rules,
        hp_form_lock_rules,
        skill_weapon_scale_rules,
    )
    if any(len(table) > MAX_RULES_PER_TABLE for table in tables):
        raise ValueError("combat mechanics rule count exceeds MAX_RULES_PER_TABLE")

    chunks: list[bytes] = []

    seen_hold: set[tuple[int, int]] = set()
    for rule in hold_charge_rules:
        unit_id = int(rule["unit_id"])
        slot_index = int(rule["slot_index"])
        base_weapon_id = int(rule["base_weapon_id"])
        charged_weapon_id = int(rule["charged_weapon_id"])
        required_hold_updates = int(rule.get("required_hold_updates", 0))
        single_cartridge_burst = int(bool(rule.get("single_cartridge_burst", False)))
        pierce_percent = int(rule.get("charged_beam_pierce_percent", 0))
        pierce_shield = int(bool(rule.get("charged_pierce_shield", False)))
        effect_scale = float(rule.get("charge_effect_scale", 1.0))
        mount_node_raw = _encode_ascii_field(rule.get("mount_node_name", ""), 32, "mount_node_name", is_path=False)
        charging_fx_raw = _encode_ascii_field(rule.get("charging_effect_path", ""), 48, "charging_effect_path", is_path=True)
        ready_fx_raw = _encode_ascii_field(rule.get("ready_effect_path", ""), 48, "ready_effect_path", is_path=True)
        charge_sfx_raw = _encode_ascii_field(rule.get("charge_sound_path", ""), 48, "charge_sound_path", is_path=True)
        ready_sfx_raw = _encode_ascii_field(rule.get("ready_sound_path", ""), 48, "ready_sound_path", is_path=True)
        has_pierce = pierce_percent > 0 or pierce_shield != 0
        if unit_id <= 0 or not 0 <= slot_index <= 4 or base_weapon_id <= 0 or charged_weapon_id <= 0:
            raise ValueError("invalid hold_charge rule identifier or slot")
        if not 0 <= pierce_percent <= 100 or not math.isfinite(effect_scale) or not 0.0 < effect_scale <= 20.0:
            raise ValueError("invalid hold_charge pierce or effect scale")
        if (not charging_fx_raw.startswith(b"\x00") or not ready_fx_raw.startswith(b"\x00")) and mount_node_raw.startswith(b"\x00"):
            raise ValueError("hold_charge effect path requires mount_node_name")
        if required_hold_updates < 0 or required_hold_updates > 3600:
            raise ValueError("invalid hold_charge hold update bound")
        if required_hold_updates > 0 and base_weapon_id == charged_weapon_id:
            raise ValueError("hold_charge with hold updates requires distinct base/charged weapons")
        if required_hold_updates == 0 and single_cartridge_burst == 0 and not has_pierce:
            raise ValueError("hold_charge rule without hold updates requires single_cartridge_burst or pierce")
        key = (unit_id, slot_index)
        if key in seen_hold:
            raise ValueError("duplicate hold_charge rule")
        seen_hold.add(key)
        chunks.append(
            HOLD_CHARGE_STRUCT.pack(
                unit_id,
                slot_index,
                base_weapon_id,
                charged_weapon_id,
                required_hold_updates,
                single_cartridge_burst,
                pierce_percent,
                pierce_shield,
                0,
                effect_scale,
                mount_node_raw,
                charging_fx_raw,
                ready_fx_raw,
                charge_sfx_raw,
                ready_sfx_raw,
            )
        )

    seen_fang: set[tuple[int, int]] = set()
    for rule in fang_volley_rules:
        unit_id = int(rule.get("unit_id", 0))
        weapon_id = int(rule["weapon_id"])
        volley_count = int(rule.get("volley_count", 1))
        block_relaunch = int(bool(rule.get("block_relaunch_while_active", False)))
        hijackable = int(bool(rule.get("feature39_hijackable", False)))
        if unit_id < 0 or weapon_id <= 0 or not 1 <= volley_count <= 8:
            raise ValueError("invalid fang_volley rule")
        key = (unit_id, weapon_id)
        if key in seen_fang:
            raise ValueError("duplicate fang_volley rule")
        seen_fang.add(key)
        chunks.append(
            FANG_VOLLEY_STRUCT.pack(unit_id, weapon_id, volley_count, block_relaunch, hijackable, 0)
        )

    seen_abc: dict[tuple[int, bytes], tuple[int, float]] = {}
    unit_abc_params: dict[int, tuple[int, float]] = {}
    for rule in abc_mantle_rules:
        unit_id = int(rule["unit_id"])
        max_capacity = int(rule["max_capacity"])
        beam_factor = float(rule.get("beam_damage_factor", 0.0))
        node_raw = str(rule.get("cloak_node_name", "")).encode("ascii")
        if unit_id <= 0 or max_capacity <= 0 or not math.isfinite(beam_factor) or not 0.0 <= beam_factor <= 10.0:
            raise ValueError("invalid abc_mantle rule")
        if len(node_raw) >= 32:
            raise ValueError("abc_mantle cloak_node_name exceeds 31 ASCII bytes")
        if (unit_id, node_raw) in seen_abc:
            raise ValueError("duplicate abc_mantle rule")
        params = (max_capacity, beam_factor)
        if unit_id in unit_abc_params and unit_abc_params[unit_id] != params:
            raise ValueError("conflicting abc_mantle rule")
        unit_abc_params[unit_id] = params
        seen_abc[(unit_id, node_raw)] = params
        chunks.append(
            ABC_MANTLE_STRUCT.pack(
                unit_id, max_capacity, beam_factor, node_raw + b"\x00" * (32 - len(node_raw))
            )
        )

    seen_hp: set[int] = set()
    for rule in hp_form_lock_rules:
        root_unit_id = int(rule["root_unit_id"])
        low_hp_form = int(rule["low_hp_form_unit_id"])
        return_form = int(rule["return_form_unit_id"])
        threshold_percent = int(rule["threshold_percent"])
        lock_per_life = int(bool(rule.get("lock_per_life", False)))
        if root_unit_id <= 0 or low_hp_form <= 0 or return_form <= 0 or not 1 <= threshold_percent <= 99:
            raise ValueError("invalid hp_form_lock rule")
        if root_unit_id in seen_hp:
            raise ValueError("duplicate hp_form_lock rule")
        seen_hp.add(root_unit_id)
        chunks.append(
            HP_FORM_LOCK_STRUCT.pack(
                root_unit_id,
                low_hp_form,
                return_form,
                threshold_percent,
                lock_per_life,
                b"\x00\x00\x00",
            )
        )

    seen_scale: set[tuple[int, int, int]] = set()
    for rule in skill_weapon_scale_rules:
        unit_id = int(rule["unit_id"])
        skill_id = int(rule["skill_id"])
        slot_index = int(rule["slot_index"])
        weapon_id = int(rule["weapon_id"])
        min_hp_percent = int(rule.get("min_hp_percent", 0))
        bonus_damage = int(rule.get("bonus_damage", 0))
        bonus_ammo = int(rule.get("bonus_ammo", 0))
        if unit_id <= 0 or skill_id <= 0 or not 0 <= slot_index <= 4 or weapon_id <= 0 or not 0 <= min_hp_percent <= 100:
            raise ValueError("invalid skill_weapon_scale rule")
        key = (unit_id, slot_index, weapon_id)
        if key in seen_scale:
            raise ValueError("duplicate skill_weapon_scale rule")
        seen_scale.add(key)
        chunks.append(
            SKILL_WEAPON_SCALE_STRUCT.pack(
                unit_id, skill_id, slot_index, weapon_id, min_hp_percent, bonus_damage, bonus_ammo
            )
        )

    payload = b"".join(chunks)
    out = HEADER_STRUCT.pack(
        FORMAT_MAGIC,
        FORMAT_VERSION,
        int(catalog_hash) & 0xFFFFFFFF,
        len(hold_charge_rules),
        len(fang_volley_rules),
        len(abc_mantle_rules),
        len(hp_form_lock_rules),
        len(skill_weapon_scale_rules),
        hash_bytes(payload),
    ) + payload
    if len(out) > MAX_BUNDLE_BYTES:
        raise ValueError("encoded combat mechanics bundle exceeds MAX_BUNDLE_BYTES")
    return out


def decode(raw: bytes, expected_catalog_hash: int = 0) -> dict:
    """Decode and validate an SDGM v2 binary bundle."""
    if len(raw) < HEADER_STRUCT.size or len(raw) > MAX_BUNDLE_BYTES:
        raise ValueError("combat mechanics bundle size is outside bounds")
    (
        magic,
        version,
        catalog_hash,
        hold_count,
        fang_count,
        abc_count,
        hp_count,
        scale_count,
        payload_hash,
    ) = HEADER_STRUCT.unpack_from(raw, 0)
    if magic != FORMAT_MAGIC or version != FORMAT_VERSION:
        raise ValueError("unsupported combat mechanics magic or version")
    if expected_catalog_hash and catalog_hash and catalog_hash != (expected_catalog_hash & 0xFFFFFFFF):
        raise ValueError("combat mechanics catalog_hash mismatch")
    if max(hold_count, fang_count, abc_count, hp_count, scale_count) > MAX_RULES_PER_TABLE:
        raise ValueError("combat mechanics rule count exceeds bound")

    expected_len = (
        HEADER_STRUCT.size
        + hold_count * HOLD_CHARGE_STRUCT.size
        + fang_count * FANG_VOLLEY_STRUCT.size
        + abc_count * ABC_MANTLE_STRUCT.size
        + hp_count * HP_FORM_LOCK_STRUCT.size
        + scale_count * SKILL_WEAPON_SCALE_STRUCT.size
    )
    if len(raw) != expected_len:
        raise ValueError("combat mechanics byte length mismatch")
    payload = raw[HEADER_STRUCT.size :]
    if hash_bytes(payload) != payload_hash:
        raise ValueError("combat mechanics payload hash mismatch")

    offset = 0

    def take(st: struct.Struct, count: int) -> list[tuple]:
        nonlocal offset
        items = []
        for _ in range(count):
            items.append(st.unpack_from(payload, offset))
            offset += st.size
        return items

    hold_rows = [
        {
            "unit_id": u,
            "slot_index": s,
            "base_weapon_id": bw,
            "charged_weapon_id": cw,
            "required_hold_updates": h,
            "single_cartridge_burst": bool(b),
            "charged_beam_pierce_percent": pp,
            "charged_pierce_shield": bool(ps),
            "charge_effect_scale": scale,
            "mount_node_name": _decode_ascii_field(mnode, "mount_node_name", is_path=False),
            "charging_effect_path": _decode_ascii_field(cfx, "charging_effect_path", is_path=True),
            "ready_effect_path": _decode_ascii_field(rfx, "ready_effect_path", is_path=True),
            "charge_sound_path": _decode_ascii_field(csfx, "charge_sound_path", is_path=True),
            "ready_sound_path": _decode_ascii_field(rsfx, "ready_sound_path", is_path=True),
        }
        for (u, s, bw, cw, h, b, pp, ps, _res, scale, mnode, cfx, rfx, csfx, rsfx)
        in take(HOLD_CHARGE_STRUCT, hold_count)
    ]
    fang_rows = [
        {
            "unit_id": u,
            "weapon_id": w,
            "volley_count": v,
            "block_relaunch_while_active": bool(br),
            "feature39_hijackable": bool(hj),
        }
        for (u, w, v, br, hj, _) in take(FANG_VOLLEY_STRUCT, fang_count)
    ]
    abc_rows = [
        {
            "unit_id": u,
            "max_capacity": cap,
            "beam_damage_factor": factor,
            "cloak_node_name": _decode_ascii_field(raw_name, "cloak_node_name", is_path=False),
        }
        for (u, cap, factor, raw_name) in take(ABC_MANTLE_STRUCT, abc_count)
    ]
    hp_rows = [
        {
            "root_unit_id": r,
            "low_hp_form_unit_id": low,
            "return_form_unit_id": ret,
            "threshold_percent": pct,
            "lock_per_life": bool(lock),
        }
        for (r, low, ret, pct, lock, _) in take(HP_FORM_LOCK_STRUCT, hp_count)
    ]
    scale_rows = [
        {
            "unit_id": u,
            "skill_id": sk,
            "slot_index": sl,
            "weapon_id": w,
            "min_hp_percent": hp,
            "bonus_damage": bd,
            "bonus_ammo": ba,
        }
        for (u, sk, sl, w, hp, bd, ba) in take(SKILL_WEAPON_SCALE_STRUCT, scale_count)
    ]

    return {
        "catalog_hash": catalog_hash,
        "hold_charge_rules": hold_rows,
        "fang_volley_rules": fang_rows,
        "abc_mantle_rules": abc_rows,
        "hp_form_lock_rules": hp_rows,
        "skill_weapon_scale_rules": scale_rows,
    }
