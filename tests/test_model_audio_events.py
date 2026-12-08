"""Unit tests for native .mod CFrameEventSys sound protocol and ZSD validator."""
from __future__ import annotations

import io
import math
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest
import wave

from owner.maps import mod_format
from owner.units import model_audio_events as mae
from owner.units.assets import Baseline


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


if __name__ == "__main__":
    unittest.main()
