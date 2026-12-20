"""Offline synthetic tests for Manager unit/weapon/multi-form encyclopedia."""
from __future__ import annotations

import json
from pathlib import Path
import struct
import tempfile
import unittest

from manager import workspace as ws_mod
from manager.encyclopedia import Encyclopedia
from owner.native_archive import build_archive
from owner.units.codec import UNIT_SIZE, WEAPON_SIZE


def _encrypt_gdt(rows: list[bytes], size: int, extra: int = 0) -> bytes:
    count = len(rows)
    key_size = (size + count + extra) % 65 + 192
    key = bytes(range(key_size))
    mask = [key[(0x300 + idx * 3) % key_size] for idx in range(key_size)]
    stride = ((size + key_size - 1) // key_size) * key_size
    out = bytearray(struct.pack("<2siii", b"\xf9\xf8", size, count, extra) + key)
    for row in rows:
        padded = row.ljust(stride, b"\0")
        block = bytearray(stride)
        for off in range(0, stride, key_size):
            for idx in range(key_size):
                block[off + key[idx]] = padded[off + idx] ^ mask[idx]
        out.extend(block)
    return bytes(out)


def _pack_u16_str(buf: bytearray, offset: int, limit: int, text: str) -> None:
    encoded = (text + "\0").encode("utf-16-le")
    buf[offset : offset + len(encoded[:limit])] = encoded[:limit]


def _make_unit(uid: int, name: str, en: str, rank: int, attr: int, hp: int, transform: int, wids: tuple[int, ...], sids: tuple[int, int]) -> bytes:
    row = bytearray(UNIT_SIZE)
    struct.pack_into("<I", row, 0, uid)
    row[4] = 0
    _pack_u16_str(row, 5, 100, name)
    _pack_u16_str(row, 105, 100, en)
    row[308] = rank
    row[309] = 2
    row[310] = attr
    struct.pack_into("<HB", row, 311, 200, 3)
    struct.pack_into("<I", row, 316, transform)
    struct.pack_into("<IIB", row, 321, hp, 1500, 1)
    row[540], row[542], row[543], row[545] = 20, 45, 30, 50
    struct.pack_into("<3HfHH", row, 546, 12, 10, 100, 1.5, 120, 110)
    struct.pack_into("<5hH", row, 563, 10, 20, 0, 0, 15, 2200)
    struct.pack_into("<2I", row, 575, *sids)
    struct.pack_into("<4I", row, 585, *wids)
    _pack_u16_str(row, 4854, 100, "txrs/test_icon.txr")
    return bytes(row)


def _make_weapon(wid: int, name: str, damage: int, rtype: int, htype: int) -> bytes:
    row = bytearray(WEAPON_SIZE)
    struct.pack_into("<I", row, 0, wid)
    row[4] = 0
    _pack_u16_str(row, 5, 100, name)
    row[105], row[106], row[107] = 1, rtype, htype
    struct.pack_into("<IHIf", row, 108, damage, 120, 2400, 1.25)
    struct.pack_into("<2B4HIB2H3B", row, 122, 0, 0, 8, 90, 0, 15, 0, 0, 200, 1000, 1, 50, 1)
    row[612] = 3
    return bytes(row)


def _make_skill(sid: int, name: str, cond: int, hp_pct: int, desc: str) -> bytes:
    row = bytearray(1132)
    struct.pack_into("<I", row, 0, sid)
    row[4] = 0
    _pack_u16_str(row, 5, 100, name)
    row[155] = cond
    struct.pack_into("<H", row, 156, hp_pct)
    _pack_u16_str(row, 0x213, 600, desc)
    return bytes(row)


class EncyclopediaTests(unittest.TestCase):
    def test_reads_unencrypted_0093_overlapping_skills_multiform_and_portrait(self):
        from PIL import Image
        import io

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            client = root / "client"
            client.mkdir()

            radar_raw = bytearray(struct.pack("<iii", 18, 6, 6))
            for axis, (bot, top, step) in enumerate([
                (1.0, 100.0, 1.0),
                (4000.0, 23800.0, 200.0),
                (70.0, 169.0, 1.0),
                (70.0, 169.0, 1.0),
                (1.0, 100.0, 1.0),
                (3000.0, 7950.0, 50.0),
            ]):
                radar_raw.extend(struct.pack("<IBB3f", axis + 1, 0, axis, bot, top, step))

            u1 = _make_unit(10001, "高达", "GUNDAM", 2, 0, 12000, 10002, (30001, 30002, 0, 30004), (70001, 70002))
            u2 = _make_unit(10002, "高达(格斗形态)", "GUNDAM MELEE", 2, 0, 12000, 10001, (30001, 0, 0, 30004), (70001, 70002))
            w1 = _make_weapon(30001, "光束步枪", 1200, 2, 3)
            w2 = _make_weapon(30002, "超级火箭炮", 1550, 3, 2)
            w4 = _make_weapon(30004, "全弹乱舞必杀", 5200, 0, 0)
            sk1_en = _make_skill(70001, "EN_SKILL", 0, 0, "English fallback")
            sk1_zh = _make_skill(70001, "精密狙击", 0, 0, "提升远距离精密射击威力")
            sk2_zh = _make_skill(70002, "白恶魔觉醒", 2, 50, "HP50%以下提升机动与装填")

            bp_row = bytearray(1197)
            struct.pack_into("<IB", bp_row, 0, 200001, 0)
            _pack_u16_str(bp_row, 5, 100, "高达设计图")
            struct.pack_into("<I", bp_row, 105, 3)
            struct.pack_into("<I", bp_row, 229, 10001)
            struct.pack_into("<3I", bp_row, 233, 10002, 10003, 10004)
            struct.pack_into("<3I", bp_row, 261, 4, 1, 1)
            struct.pack_into("<2I", bp_row, 1189, 5, 650)

            idx_row = bytearray(614)
            struct.pack_into("<IBBII", idx_row, 0, 3628001, 0, 1, 10001, 200001)

            from owner.units.unit_quests import encode as quest_record
            quest = quest_record(92001, 20019999, 3, 1100008, "挑战", "完成三局", "试炼")
            inactive = bytearray(quest)
            struct.pack_into("<I", inactive, 0, 92002)
            inactive[5] = 0
            _pack_u16_str(inactive, 10, 100, "停用")
            category = bytearray(614)
            struct.pack_into("<I", category, 0, 1100008)
            struct.pack_into("<I", category, 105, 10002)
            png_buf = io.BytesIO()
            Image.new("RGBA", (32, 32), (255, 0, 0, 255)).save(png_buf, format="PNG")
            zdx, zpk, _ = build_archive(
                {
                    "gdrs/0088.gdt": _encrypt_gdt([quest, bytes(inactive)], 1756),
                    "gdrs/0031.gdt": _encrypt_gdt([bytes(category)], 614),
                    "gdrs/0093.gdt": bytes(radar_raw),
                    "gdrs/0237.gdt": _encrypt_gdt([u1, u2], UNIT_SIZE),
                    "gdrs/0067.gdt": _encrypt_gdt([w1, w2, w4], WEAPON_SIZE),
                    "gdrs/0007.gdt": _encrypt_gdt([sk1_en], 1132),
                    "gdrs/0253.gdt": _encrypt_gdt([sk1_zh, sk2_zh], 1132),
                    "gdrs/0029.gdt": _encrypt_gdt([bytes(bp_row)], 1197),
                    "gdrs/0220.gdt": _encrypt_gdt([bytes(idx_row)], 614),
                    "txrs/test_icon.txr": b"ZOATEX1\0\0\0\0\0" + png_buf.getvalue(),
                },
                lambda _name: True,
            )
            (client / "GPackData.zdx").write_bytes(zdx)
            (client / "GPackData.zpk").write_bytes(zpk)

            # Synthetic acquisition hint sidecars
            cas_dir = client / "sdgo/mods/capsule_catalog"
            cas_dir.mkdir(parents=True)
            txt = "普通扭蛋机 1 号 (1600 GB)".encode("utf-16-le")
            (cas_dir / "capsule-acquisition.bin").write_bytes(
                struct.pack("<8sII4I", b"SDGOCAS1", 2, 1, 10001, len(txt) // 2, 0, 0) + txt
            )

            contracts = root / "contracts"
            contracts.mkdir()
            ws = ws_mod.Workspace(root, contracts)
            ws.settings["hosts"] = [{"id": "c1", "name": "TestClient", "role": "client", "path": str(client)}]
            enc = Encyclopedia(ws)
            ws.providers[enc.id] = enc
            self.assertEqual(next(p for p in ws.public()["panels"] if p["id"] == enc.id)["nav_group"], "game")

            cfg = enc.describe()
            self.assertEqual(cfg["nav_group"], "game")
            self.assertTrue(cfg["configured"])

            idx = enc.request("GET", "/api/index?host=c1", {}, {})
            self.assertEqual(idx["total_roots"], 1)
            self.assertEqual(idx["entries"][0]["form_count"], 2)
            self.assertTrue(idx["has_radar_scales"])
            self.assertIn("超级火箭炮", idx["entries"][0]["weapon_names"])
            self.assertIn("光束", idx["entries"][0]["weapon_types"])
            self.assertIn("远程", idx["entries"][0]["weapon_types"])
            favorite = {"unit_id":10001, "enabled":True}
            enc.request("POST", "/api/favorite?host=c1", favorite, {})
            self.assertEqual(enc.request("GET", "/api/index?host=c1", {}, {})["favorites"], [10001])
            with self.assertRaises(ValueError):
                enc.request("POST", "/api/favorite?host=c1", dict(favorite, unit_id=99999), {})
            self.assertEqual(enc.request("POST", "/api/favorite?host=c1", dict(favorite, enabled=False), {})["favorites"], [])

            detail = enc.request("GET", "/api/unit/10001?host=c1", {}, {})
            self.assertEqual(len(detail["forms"]), 2)
            f0 = detail["forms"][0]
            self.assertEqual(f0["name"], "高达")
            self.assertEqual(f0["skills"][0]["data"]["name"], "精密狙击")
            self.assertEqual(f0["skills"][1]["data"]["hp_threshold"], 50)
            self.assertEqual(f0["weapons"][0]["data"]["pierce_rate"], 50)
            self.assertEqual(f0["weapons"][1]["data"]["stun_final"], 1000)
            self.assertEqual([s for s in detail["sources"] if s.startswith("任务")],
                             ["任务 > 对战《挑战》 完成三局"])
            self.assertTrue(any("普通扭蛋机 1 号" in s for s in detail["sources"]))
            self.assertEqual(detail["blueprints"][0]["repay_point"], 650)

            portrait = enc.request("GET", "/api/portrait/10001?host=c1", {}, {})
            self.assertEqual(portrait.mime, "image/png")
            self.assertTrue(portrait.data.startswith(b"\x89PNG"))

            # Unknown explicit ?host= fails loudly instead of silently switching clients
            with self.assertRaises(ValueError):
                enc.request("GET", "/api/index?host=nonexistent", {}, {})

            # Portrait cache is invalidated when client catalog mtime changes
            enc._cache["ignored"] = ((0,), None)
            new_png = io.BytesIO()
            Image.new("RGBA", (32, 32), (0, 0, 255, 255)).save(new_png, format="PNG")
            zdx2, zpk2, _ = build_archive(
                {
                    "gdrs/0088.gdt": _encrypt_gdt([quest, bytes(inactive)], 1756),
                    "gdrs/0031.gdt": _encrypt_gdt([bytes(category)], 614),
                    "gdrs/0093.gdt": bytes(radar_raw),
                    "gdrs/0237.gdt": _encrypt_gdt([u1, u2], UNIT_SIZE),
                    "gdrs/0067.gdt": _encrypt_gdt([w1, w2, w4], WEAPON_SIZE),
                    "gdrs/0007.gdt": _encrypt_gdt([sk1_en], 1132),
                    "gdrs/0253.gdt": _encrypt_gdt([sk1_zh, sk2_zh], 1132),
                    "gdrs/0029.gdt": _encrypt_gdt([bytes(bp_row)], 1197),
                    "gdrs/0220.gdt": _encrypt_gdt([bytes(idx_row)], 614),
                    "txrs/test_icon.txr": b"ZOATEX1\0\0\0\0\0" + new_png.getvalue(),
                },
                lambda _name: True,
            )
            (client / "GPackData.zdx").write_bytes(zdx2)
            (client / "GPackData.zpk").write_bytes(zpk2)
            key_resolved = str(client.resolve())
            with enc._cache_lock:
                # Force a distinct mtime signature even within coarse filesystem timestamp resolution
                old_sig, old_snap = enc._cache[key_resolved]
                enc._cache[key_resolved] = ((old_sig[0] - 1,) + old_sig[1:], old_snap)
            portrait2 = enc.request("GET", "/api/portrait/10001?host=c1", {}, {})
            self.assertNotEqual(portrait2.data, portrait.data)


if __name__ == "__main__":
    unittest.main()
