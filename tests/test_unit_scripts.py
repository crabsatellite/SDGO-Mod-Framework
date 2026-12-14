"""Offline tests for the generic SDGS v1 unit script sidecar codec."""
from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

from owner.units import unit_scripts


class UnitScriptsCodecTest(unittest.TestCase):
    def test_round_trip_and_catalog_hash_binding(self) -> None:
        entries = [
            {
                "script_id": "demo.overdrive",
                "side": "both",
                "unit_ids": [99002, 99001],
                "aux_weapon_ids": [88002, 88001],
                "source": "return { on_spawn = function(ctx) ctx.state.ready = true end }\n",
            }
        ]
        raw = unit_scripts.encode(entries, catalog_hash=0x11223344)
        decoded = unit_scripts.decode(raw, expected_catalog_hash=0x11223344)
        self.assertEqual(decoded["version"], 1)
        self.assertEqual(decoded["catalog_hash"], 0x11223344)
        self.assertEqual(len(decoded["entries"]), 1)
        row = decoded["entries"][0]
        self.assertEqual(row["script_id"], "demo.overdrive")
        self.assertEqual(row["side"], "both")
        self.assertEqual(row["unit_ids"], [99001, 99002])
        self.assertEqual(row["aux_weapon_ids"], [88001, 88002])

        with self.assertRaises(ValueError):
            unit_scripts.decode(raw, expected_catalog_hash=0x55667788)

        tampered = bytearray(raw)
        tampered[-1] ^= 0xFF
        with self.assertRaises(ValueError):
            unit_scripts.decode(bytes(tampered))

    def test_rejects_overlapping_unit_ids_on_same_side(self) -> None:
        with self.assertRaises(ValueError):
            unit_scripts.encode(
                [
                    {"script_id": "a", "side": "server", "unit_ids": [99001], "source": "return {}"},
                    {"script_id": "b", "side": "both", "unit_ids": [99001], "source": "return {}"},
                ]
            )

        # Distinct client-only and server-only scripts on the same unit_id are allowed.
        raw = unit_scripts.encode(
            [
                {"script_id": "a.client", "side": "client", "unit_ids": [99001], "source": "return {}"},
                {"script_id": "a.server", "side": "server", "unit_ids": [99001], "source": "return {}"},
            ]
        )
        decoded = unit_scripts.decode(raw)
        self.assertEqual(len(decoded["entries"]), 2)

    def test_load_manifest_and_escape_guard(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "demo.lua").write_text("return { on_tick = function() end }\n", encoding="utf-8")
            manifest = root / "manifest.json"
            manifest.write_text(
                json.dumps(
                    {
                        "scripts": [
                            {
                                "script_id": "demo.example",
                                "side": "both",
                                "unit_ids": [99010],
                                "aux_weapon_ids": [88010],
                                "source_file": "demo.lua",
                            }
                        ]
                    }
                ),
                encoding="utf-8",
            )
            loaded = unit_scripts.load_manifest(manifest)
            self.assertEqual(len(loaded), 1)
            encoded = unit_scripts.encode(loaded)
            self.assertEqual(len(unit_scripts.decode(encoded)["entries"]), 1)

            bad_manifest = root / "bad.json"
            bad_manifest.write_text(
                json.dumps(
                    {
                        "scripts": [
                            {
                                "script_id": "bad.escape",
                                "side": "client",
                                "unit_ids": [99011],
                                "source_file": "../outside.lua",
                            }
                        ]
                    }
                ),
                encoding="utf-8",
            )
            with self.assertRaises(ValueError):
                unit_scripts.load_manifest(bad_manifest)


if __name__ == "__main__":
    unittest.main()
