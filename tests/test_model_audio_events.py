"""Unit tests for native .mod CFrameEventSys sound protocol and ZSD validator."""
from __future__ import annotations

import hashlib
import io
import json
import math
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest
import wave
import zipfile

from owner.maps import mod_format
from owner.units import archive, codec, model_audio_events as mae, project
from owner.units.assets import Baseline
from owner.units.workspace import Workspace
from unit_import_support import Baseline as FixtureBaseline, Repository, png, publisher, unit, weapon


def _make_wav(channels: int = 1, rate: int = 44100, frames: int = 256, amplitude: int = 1200) -> bytes:
    buf = io.BytesIO()
    with wave.open(buf, "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(rate)
        data = b"".join(
            struct.pack("<h", int(amplitude * math.sin(2.0 * math.pi * i / 32.0)))
            for i in range(frames * channels)
        )
        w.writeframes(data)
    return buf.getvalue()


class ModelAudioEventsTests(unittest.TestCase):
    def test_validate_zsd_3d_wav_enforces_mono_44100_pcm16(self) -> None:
        info = mae.validate_zsd_3d_wav(_make_wav())
        self.assertEqual((info["channels"], info["rate"], info["width"]), (1, 44100, 2))
        self.assertGreater(info["peak"], 0)
        with self.assertRaisesRegex(ValueError, "mono 44100"):
            mae.validate_zsd_3d_wav(_make_wav(channels=2))
        with self.assertRaisesRegex(ValueError, "mono 44100"):
            mae.validate_zsd_3d_wav(_make_wav(rate=22050))
        with self.assertRaisesRegex(ValueError, "silent"):
            mae.validate_zsd_3d_wav(_make_wav(amplitude=0))

    def test_ensure_action_sound_events_creates_and_clamps_triggers(self) -> None:
        fe = mae.ensure_action_sound_events(None, "sdrs/sd2s_ready.zsd", [8, 99], num_frames=20)
        self.assertEqual(fe.resources[0][0], mae.SOUND_RESOURCE_TYPE)
        self.assertEqual(mod_format.decode_wstr(fe.resources[0][1])[0].lower(), "sdrs\\sd2s_ready.zsd")
        by_fr = dict(fe.frames)
        self.assertIn(-1, by_fr)
        self.assertIn(8, by_fr)
        self.assertIn(18, by_fr)  # clamped from 99 into [1, num_frames - 2]

        model = mod_format.ModFile(animations=[mod_format.Animation(name="choice_01", anim_file="anrs\\0001.ani", events=fe, events_flag=1)])
        parsed = mod_format.parse(mod_format.serialize(model))
        inspected = mae.inspect_mod_sound_events(parsed)
        self.assertEqual(inspected["choice_01"], [(8, "sdrs/sd2s_ready.zsd"), (18, "sdrs/sd2s_ready.zsd")])

    def test_baseline_record_supports_public_skill_lookup(self) -> None:
        size = 1132
        rows = []
        for sid, sec in ((70001, 0), (70002, 1)):
            rec = bytearray(size)
            struct.pack_into("<I", rec, 0, sid)
            rec[4] = sec
            rows.append(bytes(rec))
        count = len(rows)
        extra = 0
        key_size = (size + count + extra) % 65 + 192
        key = bytes(range(key_size))
        stride = ((size + key_size - 1) // key_size) * key_size
        mask = [key[(0x300 + idx * 3) % key_size] for idx in range(key_size)]
        payload = bytearray(struct.pack("<2siii", b"\xf9\xf8", size, count, extra)) + key
        for rec in rows:
            for offset in range(0, stride, key_size):
                block = bytearray(key_size)
                needed = min(key_size, size - offset)
                for idx in range(needed):
                    block[idx] = rec[offset + idx] ^ mask[idx]
                payload.extend(block)
        with TemporaryDirectory(prefix="sdgo-skill-baseline-") as tmp:
            root = Path(tmp)
            (root / "gdrs").mkdir()
            (root / "gdrs/0253.gdt").write_bytes(bytes(payload))
            baseline = Baseline(None, snapshot=root)
            self.assertEqual(baseline.record("skill", 70001), rows[0])
            self.assertIsNone(baseline.record("skill", 70002))
            self.assertIsNone(baseline.record("skill", 70099))

    def _build_v2_project_zip(
        self,
        *,
        zsd_bytes: bytes | None = None,
        mod_bytes: bytes | None = None,
        include_zsd: bool = True,
        include_fx: bool = True,
        schema_version: object = 2,
    ) -> bytes:
        fe = mae.ensure_action_sound_events(None, "sdrs/sd2s_ready.zsd", [4], num_frames=12)
        if mod_bytes is None:
            model = mod_format.ModFile(
                nodes=[mod_format.Node(name="NULL")],
                animations=[mod_format.Animation(name="choice_01", anim_file="anrs\\0001.ani", events=fe, events_flag=1)],
            )
            mod_bytes = mod_format.serialize(model)
        u_raw = codec.patch_unit(
            unit(90001),
            {
                "model_path": "mdrs/unit90001.mod",
                "portrait_shop": "txrs/shop90001.txr",
                "portrait_capsule": "txrs/cap90001.txr",
            },
        )
        w1 = codec.patch_weapon(
            weapon(90010),
            {
                "WeaponNo": 90010,
                "bullet_effect": "fxrs/sd2fx_test.zfx",
                "hit_effect": "fxrs/sd2fx_test.zfx",
                "hit_sound": "sdrs/sd2s_ready.zsd",
                "projectile_model": "mdrs/unit90001.mod",
                "fire_sound": "sdrs/sd2s_ready.zsd",
            },
        )
        w2 = codec.patch_weapon(weapon(90011), {"WeaponNo": 90011})
        shop_png = png("green")
        cap_png = png("blue")
        shop_sha = hashlib.sha256(shop_png).hexdigest()
        cap_sha = hashlib.sha256(cap_png).hexdigest()
        members: dict[str, bytes] = {
            "records/90001.bin": u_raw,
            "records/90010.bin": w1,
            "records/90011.bin": w2,
            "mdrs/unit90001.mod": mod_bytes,
            "anrs/0001.ani": b"ANI\0",
            "txrs/shop90001.txr": b"TXR0",
            "txrs/cap90001.txr": b"TXR0",
            f"assets/{shop_sha}.png": shop_png,
            f"assets/{cap_sha}.png": cap_png,
        }
        if include_zsd:
            members["sdrs/sd2s_ready.zsd"] = zsd_bytes if zsd_bytes is not None else _make_wav()
        if include_fx:
            members["fxrs/sd2fx_test.zfx"] = b"ZFX0"

        repo = Repository()
        form_row = {**repo.catalog["units"][10001], "UnitNumber": 90001, "UnitNumber_Transform": 0, "SallyReady": 1, "WeaponNumber_1": 90010, "WeaponNumber_2": 0, "WeaponNumber_3": 0, "WeaponNumber_FatalAttack": 90011}
        w1_row = {**repo.catalog["weapons"][41001], "WeaponNo": 90010}
        w2_row = {**repo.catalog["weapons"][41001], "WeaponNo": 90011}
        manifest = {
            "protocol": project.PROTOCOL,
            "schema_version": schema_version,
            "name": "Strict V2 Unit",
            "project_key": "strict_v2_unit",
            "metadata": project.normalize_metadata({}),
            "media": {},
            "presentation": {
                "shop": {"asset_sha": shop_sha, "caption": "shop"},
                "capsule": {"asset_sha": cap_sha, "caption": "capsule"},
            },
            "assets": [
                {"sha": shop_sha, "path": f"assets/{shop_sha}.png", "filename": "shop.png", "kind": "image", "source": "package-sprite"},
                {"sha": cap_sha, "path": f"assets/{cap_sha}.png", "filename": "capsule.png", "kind": "image", "source": "package-sprite"},
            ],
            "definitions": {
                "schema_version": 1,
                "root_unit_id": 90001,
                "behavior_profile": "native-single-form-v1",
                "item_template_id": 1110001,
                "units": [form_row],
                "weapons": [w1_row, w2_row],
                "blueprints": [],
            },
            "files": {name: hashlib.sha256(raw).hexdigest() for name, raw in sorted(members.items())},
            "runtime_installable": False,
            "contains_owner_content": True,
        }
        members["project.json"] = (json.dumps(manifest, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        out = io.BytesIO()
        with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as zf:
            for k, v in sorted(members.items()):
                zf.writestr(k, v)
        return out.getvalue()

    def test_v2_unit_project_round_trips_and_fails_closed(self) -> None:
        base = FixtureBaseline()
        valid_zip = self._build_v2_project_zip()
        inspected = archive.inspect_upload("strict_v2.sdunit.zip", valid_zip, base)
        self.assertEqual(inspected["project"]["schema_version"], 2)
        self.assertEqual(inspected["external_refs"], [])

        with TemporaryDirectory(prefix="sdgo-v2-ws-") as tmp:
            ws = Workspace(Path(tmp), baseline=base, repository=Repository(), publisher=publisher)
            try:
                state = ws.inspect("strict_v2.sdunit.zip", valid_zip, ws.public()["revision"])
                self.assertEqual(state["capabilities"]["projects"]["schema_version"], 2)
                self.assertTrue(state["draft"]["can_confirm"])
                self.assertEqual(state["draft"]["project_schema_version"], 2)
                re_exported = project.export_project(ws, state["draft"])
                with zipfile.ZipFile(io.BytesIO(re_exported)) as zf:
                    self.assertEqual(json.loads(zf.read("project.json"))["schema_version"], 2)
            finally:
                ws.close()

        # Unknown schema_version rejected
        with self.assertRaisesRegex(ValueError, "不支持的制作项目声明"):
            archive.inspect_upload("bad_ver.sdunit.zip", self._build_v2_project_zip(schema_version=99), base)
        with self.assertRaisesRegex(ValueError, "不支持的制作项目声明"):
            archive.inspect_upload("bool_ver.sdunit.zip", self._build_v2_project_zip(schema_version=True), base)

        # Stereo or silent ZSD rejected on inspect_upload
        with self.assertRaisesRegex(ValueError, "mono 44100"):
            archive.inspect_upload("stereo.sdunit.zip", self._build_v2_project_zip(zsd_bytes=_make_wav(channels=2)), base)
        with self.assertRaisesRegex(ValueError, "silent"):
            archive.inspect_upload("silent.sdunit.zip", self._build_v2_project_zip(zsd_bytes=_make_wav(amplitude=0)), base)

        # Missing ZSD or ZFX referenced dependency rejected fail-closed on inspect_upload
        with self.assertRaisesRegex(ValueError, "资源未闭合"):
            archive.inspect_upload("missing_zsd.sdunit.zip", self._build_v2_project_zip(include_zsd=False), base)
        with self.assertRaisesRegex(ValueError, "资源未闭合"):
            archive.inspect_upload("missing_fx.sdunit.zip", self._build_v2_project_zip(include_fx=False), base)

        # Broken .mod cmd=11 resource slot rejected fail-closed on inspect_upload
        bad_fe = mod_format.FrameEvents(
            resources=[(mae.SOUND_RESOURCE_TYPE, b"\0" * mod_format.RESOURCE_PATH_SIZE)],
            frames=[(4, [struct.pack("<iif8i", -1, mae.EVENT_PLAY_3D_SOUND, 5.0, 0, 0, 0, 0, 0, 0, 0, 0) + b"\0" * 128])],
        )
        bad_mod = mod_format.serialize(
            mod_format.ModFile(
                nodes=[mod_format.Node(name="NULL")],
                animations=[mod_format.Animation(name="choice_01", anim_file="anrs\\0001.ani", events=bad_fe, events_flag=1)],
            )
        )
        with self.assertRaisesRegex(ValueError, "invalid sound resource slot"):
            archive.inspect_upload("bad_mod.sdunit.zip", self._build_v2_project_zip(mod_bytes=bad_mod), base)


if __name__ == "__main__":
    unittest.main()
