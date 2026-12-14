"""Generic SDGS v1 binary encoder/decoder matching include/sdgo/unit_scripts_format.h."""
from __future__ import annotations

import json
from pathlib import Path
import re
import struct

FORMAT_MAGIC = 0x53474453  # "SDGS" little-endian
FORMAT_VERSION = 1
MAX_ENTRIES = 256
MAX_UNIT_IDS_PER_ENTRY = 16
MAX_AUX_WEAPONS_PER_ENTRY = 32
MAX_SCRIPT_ID_BYTES = 64
MAX_SCRIPT_BYTES = 64 * 1024
MAX_BUNDLE_BYTES = 2 * 1024 * 1024

SIDE_CLIENT = 0x01
SIDE_SERVER = 0x02
SIDE_BOTH = SIDE_CLIENT | SIDE_SERVER

SIDE_NAMES = {
    "client": SIDE_CLIENT,
    "server": SIDE_SERVER,
    "both": SIDE_BOTH,
}
SIDE_FROM_MASK = {v: k for k, v in SIDE_NAMES.items()}

HEADER_STRUCT = struct.Struct("<6I")
ENTRY_HEADER_STRUCT = struct.Struct("<HBBHHII")
SCRIPT_ID_RE = re.compile(r"^[a-z0-9_.-]{1,64}\Z")


def hash_bytes(data: bytes) -> int:
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


def _normalize_side(value) -> int:
    if isinstance(value, str):
        mask = SIDE_NAMES.get(value.strip().lower())
        if mask is None:
            raise ValueError(f"unsupported script side: {value!r}")
        return mask
    if isinstance(value, int) and value in (SIDE_CLIENT, SIDE_SERVER, SIDE_BOTH):
        return value
    raise ValueError(f"unsupported script side: {value!r}")


def _normalize_ids(values, *, label: str, allow_empty: bool, limit: int) -> list[int]:
    if values is None:
        items: list[int] = []
    else:
        items = [int(v) for v in values]
    if not allow_empty and not items:
        raise ValueError(f"{label} must not be empty")
    if len(items) > limit:
        raise ValueError(f"{label} exceeds limit {limit}")
    unique = sorted(set(items))
    if len(unique) != len(items) or any(v <= 0 or v > 0xFFFFFFFF for v in unique):
        raise ValueError(f"{label} must contain unique positive 32-bit integers")
    return unique


def encode(entries: list[dict] | tuple[dict, ...], *, catalog_hash: int = 0) -> bytes:
    """Encode generic unit scripts into a payloadHash-verified SDGS v1 bundle."""
    if len(entries) > MAX_ENTRIES:
        raise ValueError("unit scripts entry count exceeds MAX_ENTRIES")

    seen_ids: set[str] = set()
    client_units: set[int] = set()
    server_units: set[int] = set()
    chunks: list[bytes] = []

    for entry in entries:
        script_id = str(entry["script_id"])
        if not SCRIPT_ID_RE.match(script_id):
            raise ValueError(f"invalid script_id: {script_id!r}")
        if script_id in seen_ids:
            raise ValueError(f"duplicate script_id: {script_id!r}")
        seen_ids.add(script_id)

        side_mask = _normalize_side(entry.get("side", "both"))
        unit_ids = _normalize_ids(
            entry.get("unit_ids"),
            label="unit_ids",
            allow_empty=False,
            limit=MAX_UNIT_IDS_PER_ENTRY,
        )
        aux_weapons = _normalize_ids(
            entry.get("aux_weapon_ids", ()),
            label="aux_weapon_ids",
            allow_empty=True,
            limit=MAX_AUX_WEAPONS_PER_ENTRY,
        )
        source_text = entry["source"]
        if not isinstance(source_text, str):
            raise ValueError("script source must be a UTF-8 string")
        if "\x00" in source_text:
            raise ValueError("script source must not contain NUL bytes")
        source_bytes = source_text.encode("utf-8")
        if not source_bytes or len(source_bytes) > MAX_SCRIPT_BYTES:
            raise ValueError("script source length is out of bounds")

        for uid in unit_ids:
            if side_mask & SIDE_CLIENT:
                if uid in client_units:
                    raise ValueError(f"multiple client scripts attached to unit_id {uid}")
                client_units.add(uid)
            if side_mask & SIDE_SERVER:
                if uid in server_units:
                    raise ValueError(f"multiple server scripts attached to unit_id {uid}")
                server_units.add(uid)

        id_bytes = script_id.encode("ascii")
        chunks.append(
            ENTRY_HEADER_STRUCT.pack(
                len(id_bytes),
                side_mask,
                0,
                len(unit_ids),
                len(aux_weapons),
                len(source_bytes),
                0,
            )
        )
        chunks.append(id_bytes)
        chunks.append(struct.pack(f"<{len(unit_ids)}I", *unit_ids))
        if aux_weapons:
            chunks.append(struct.pack(f"<{len(aux_weapons)}I", *aux_weapons))
        chunks.append(source_bytes)

    payload = b"".join(chunks)
    out = (
        HEADER_STRUCT.pack(
            FORMAT_MAGIC,
            FORMAT_VERSION,
            int(catalog_hash) & 0xFFFFFFFF,
            len(entries),
            len(payload),
            hash_bytes(payload),
        )
        + payload
    )
    if len(out) > MAX_BUNDLE_BYTES:
        raise ValueError("encoded unit-scripts bundle exceeds MAX_BUNDLE_BYTES")
    return out


def decode(raw: bytes, *, expected_catalog_hash: int = 0) -> dict:
    """Decode and validate an SDGS v1 binary bundle."""
    if len(raw) < HEADER_STRUCT.size or len(raw) > MAX_BUNDLE_BYTES:
        raise ValueError("unit-scripts bundle size is out of bounds")
    magic, version, catalog_hash, entry_count, payload_bytes, payload_hash = HEADER_STRUCT.unpack_from(raw, 0)
    if magic != FORMAT_MAGIC or version != FORMAT_VERSION:
        raise ValueError("unsupported unit-scripts bundle magic or version")
    if expected_catalog_hash and catalog_hash and catalog_hash != (expected_catalog_hash & 0xFFFFFFFF):
        raise ValueError("unit-scripts bundle catalog_hash mismatch")
    if entry_count > MAX_ENTRIES:
        raise ValueError("unit-scripts bundle entry count exceeds bound")
    if len(raw) - HEADER_STRUCT.size != payload_bytes:
        raise ValueError("unit-scripts bundle payload size mismatch")
    payload = raw[HEADER_STRUCT.size :]
    if hash_bytes(payload) != payload_hash:
        raise ValueError("unit-scripts bundle payload hash mismatch")

    offset = 0
    seen_ids: set[str] = set()
    client_units: set[int] = set()
    server_units: set[int] = set()
    entries: list[dict] = []

    for _ in range(entry_count):
        if payload_bytes - offset < ENTRY_HEADER_STRUCT.size:
            raise ValueError("unit-scripts entry header truncated")
        id_len, side_mask, reserved, unit_count, aux_count, src_len, flags = ENTRY_HEADER_STRUCT.unpack_from(
            payload, offset
        )
        offset += ENTRY_HEADER_STRUCT.size
        if (
            not 1 <= id_len <= MAX_SCRIPT_ID_BYTES
            or side_mask not in (SIDE_CLIENT, SIDE_SERVER, SIDE_BOTH)
            or reserved != 0
            or flags != 0
            or not 1 <= unit_count <= MAX_UNIT_IDS_PER_ENTRY
            or aux_count > MAX_AUX_WEAPONS_PER_ENTRY
            or not 1 <= src_len <= MAX_SCRIPT_BYTES
        ):
            raise ValueError("invalid unit-scripts entry header")
        need = id_len + unit_count * 4 + aux_count * 4 + src_len
        if payload_bytes - offset < need:
            raise ValueError("unit-scripts entry payload truncated")

        script_id = payload[offset : offset + id_len].decode("ascii")
        offset += id_len
        if not SCRIPT_ID_RE.match(script_id) or script_id in seen_ids:
            raise ValueError("invalid or duplicate script_id")
        seen_ids.add(script_id)

        unit_ids = list(struct.unpack_from(f"<{unit_count}I", payload, offset))
        offset += unit_count * 4
        if any(unit_ids[i] == 0 or (i > 0 and unit_ids[i] <= unit_ids[i - 1]) for i in range(unit_count)):
            raise ValueError("unit_ids must be strictly increasing positive integers")

        aux_weapons = list(struct.unpack_from(f"<{aux_count}I", payload, offset)) if aux_count else []
        offset += aux_count * 4
        if any(aux_weapons[i] == 0 or (i > 0 and aux_weapons[i] <= aux_weapons[i - 1]) for i in range(aux_count)):
            raise ValueError("aux_weapon_ids must be strictly increasing positive integers")

        source_raw = payload[offset : offset + src_len]
        offset += src_len
        if b"\x00" in source_raw:
            raise ValueError("script source contains NUL byte")
        source = source_raw.decode("utf-8")

        for uid in unit_ids:
            if side_mask & SIDE_CLIENT:
                if uid in client_units:
                    raise ValueError(f"duplicate client unit_id {uid}")
                client_units.add(uid)
            if side_mask & SIDE_SERVER:
                if uid in server_units:
                    raise ValueError(f"duplicate server unit_id {uid}")
                server_units.add(uid)

        entries.append(
            {
                "script_id": script_id,
                "side": SIDE_FROM_MASK[side_mask],
                "side_flags": side_mask,
                "unit_ids": unit_ids,
                "aux_weapon_ids": aux_weapons,
                "source": source,
            }
        )

    if offset != payload_bytes:
        raise ValueError("unit-scripts bundle has trailing bytes")

    return {
        "version": version,
        "catalog_hash": catalog_hash,
        "payload_hash": payload_hash,
        "entries": entries,
    }


def load_manifest(manifest_path: str | Path) -> list[dict]:
    """Load script definitions from a JSON manifest referencing local .lua files."""
    path = Path(manifest_path).resolve()
    data = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or not isinstance(data.get("scripts"), list):
        raise ValueError("unit script manifest must contain a 'scripts' list")
    entries: list[dict] = []
    for item in data["scripts"]:
        if "source" in item:
            source = str(item["source"])
        elif "source_file" in item:
            src_path = (path.parent / item["source_file"]).resolve()
            if not src_path.is_relative_to(path.parent):
                raise ValueError(f"script source_file escapes manifest directory: {item['source_file']}")
            source = src_path.read_text(encoding="utf-8")
        else:
            raise ValueError("each script entry requires 'source' or 'source_file'")
        entries.append(
            {
                "script_id": item["script_id"],
                "side": item.get("side", "both"),
                "unit_ids": item["unit_ids"],
                "aux_weapon_ids": item.get("aux_weapon_ids", []),
                "source": source,
            }
        )
    return entries
