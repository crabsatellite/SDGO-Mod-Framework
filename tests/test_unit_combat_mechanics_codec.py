import unittest

from owner.units import combat_mechanics


class CombatMechanicsCodecTest(unittest.TestCase):
    def test_roundtrip_and_guards(self):
        raw = combat_mechanics.encode(
            0x12345678,
            hold_charge_rules=[
                {
                    "unit_id": 15001,
                    "slot_index": 2,
                    "base_weapon_id": 40001,
                    "charged_weapon_id": 40002,
                    "required_hold_updates": 70,
                    "single_cartridge_burst": True,
                    "charged_beam_pierce_percent": 100,
                    "charged_pierce_shield": True,
                    "charge_effect_scale": 1.25,
                    "mount_node_name": "beamrifle",
                    "charging_effect_path": "fxrs\\ag01.zfx",
                    "ready_effect_path": "fxrs\\ag02.zfx",
                    "charge_sound_path": "sdrs\\charge.zsd",
                    "ready_sound_path": "sdrs\\ready.zsd",
                }
            ],
            fang_volley_rules=[
                {
                    "unit_id": 15001,
                    "weapon_id": 55001,
                    "volley_count": 2,
                    "block_relaunch_while_active": True,
                    "feature39_hijackable": True,
                }
            ],
            abc_mantle_rules=[
                {
                    "unit_id": 15003,
                    "max_capacity": 5000,
                    "beam_damage_factor": 0.0,
                    "cloak_node_name": "MANTLE_NODE_A",
                },
                {
                    "unit_id": 15003,
                    "max_capacity": 5000,
                    "beam_damage_factor": 0.0,
                    "cloak_node_name": "MANTLE_NODE_B",
                },
            ],
            hp_form_lock_rules=[
                {
                    "root_unit_id": 15004,
                    "low_hp_form_unit_id": 15005,
                    "return_form_unit_id": 15004,
                    "threshold_percent": 30,
                    "lock_per_life": True,
                }
            ],
            skill_weapon_scale_rules=[
                {
                    "unit_id": 15006,
                    "skill_id": 74001,
                    "slot_index": 2,
                    "weapon_id": 40020,
                    "min_hp_percent": 50,
                    "bonus_damage": 180,
                    "bonus_ammo": 1,
                }
            ],
        )
        decoded = combat_mechanics.decode(raw, 0x12345678)
        self.assertEqual(decoded["catalog_hash"], 0x12345678)
        self.assertEqual(len(decoded["hold_charge_rules"]), 1)
        self.assertEqual(decoded["hold_charge_rules"][0]["charged_beam_pierce_percent"], 100)
        self.assertTrue(decoded["hold_charge_rules"][0]["charged_pierce_shield"])
        self.assertAlmostEqual(decoded["hold_charge_rules"][0]["charge_effect_scale"], 1.25)
        self.assertEqual(decoded["hold_charge_rules"][0]["mount_node_name"], "beamrifle")
        self.assertEqual(decoded["hold_charge_rules"][0]["charging_effect_path"], "fxrs\\ag01.zfx")
        self.assertEqual(decoded["hold_charge_rules"][0]["ready_effect_path"], "fxrs\\ag02.zfx")
        self.assertEqual(decoded["hold_charge_rules"][0]["charge_sound_path"], "sdrs\\charge.zsd")
        self.assertEqual(decoded["hold_charge_rules"][0]["ready_sound_path"], "sdrs\\ready.zsd")
        self.assertEqual(decoded["fang_volley_rules"][0]["volley_count"], 2)
        self.assertEqual(decoded["abc_mantle_rules"][0]["cloak_node_name"], "MANTLE_NODE_A")
        self.assertEqual(decoded["abc_mantle_rules"][1]["cloak_node_name"], "MANTLE_NODE_B")
        self.assertEqual(decoded["hp_form_lock_rules"][0]["threshold_percent"], 30)
        self.assertEqual(decoded["skill_weapon_scale_rules"][0]["bonus_damage"], 180)

        with self.assertRaises(ValueError):
            combat_mechanics.encode(
                1,
                abc_mantle_rules=[
                    {"unit_id": 15003, "max_capacity": 5000, "beam_damage_factor": 0.0, "cloak_node_name": "N1"},
                    {"unit_id": 15003, "max_capacity": 5000, "beam_damage_factor": 0.0, "cloak_node_name": "N1"},
                ],
            )
        with self.assertRaises(ValueError):
            combat_mechanics.encode(
                1,
                abc_mantle_rules=[
                    {"unit_id": 15003, "max_capacity": 5000, "beam_damage_factor": 0.0, "cloak_node_name": "N1"},
                    {"unit_id": 15003, "max_capacity": 4000, "beam_damage_factor": 0.0, "cloak_node_name": "N2"},
                ],
            )

        with self.assertRaises(ValueError):
            combat_mechanics.decode(raw, 0x99999999)
        tampered = bytearray(raw)
        tampered[-1] ^= 0xFF
        with self.assertRaises(ValueError):
            combat_mechanics.decode(bytes(tampered), 0x12345678)

        # decode() rejects non-ASCII or traversal paths loudly via ValueError (never raw UnicodeDecodeError)
        bad_payload = bytearray(raw[combat_mechanics.HEADER_STRUCT.size:])
        # Overwrite mount_node_name (offset 36 in HOLD_CHARGE_STRUCT) with invalid non-ASCII byte
        bad_payload[36] = 0x80
        rehashed = combat_mechanics.HEADER_STRUCT.pack(
            combat_mechanics.FORMAT_MAGIC,
            combat_mechanics.FORMAT_VERSION,
            0x12345678,
            1, 1, 2, 1, 1,
            combat_mechanics.hash_bytes(bytes(bad_payload)),
        ) + bytes(bad_payload)
        with self.assertRaises(ValueError):
            combat_mechanics.decode(rehashed, 0x12345678)

        bad_path_payload = bytearray(raw[combat_mechanics.HEADER_STRUCT.size:])
        # Overwrite charging_effect_path (offset 36 + 32 = 68 in HOLD_CHARGE_STRUCT) with "../evil.zfx"
        bad_path_payload[68 : 68 + 12] = b"../evil.zfx\x00"
        rehashed2 = combat_mechanics.HEADER_STRUCT.pack(
            combat_mechanics.FORMAT_MAGIC,
            combat_mechanics.FORMAT_VERSION,
            0x12345678,
            1, 1, 2, 1, 1,
            combat_mechanics.hash_bytes(bytes(bad_path_payload)),
        ) + bytes(bad_path_payload)
        with self.assertRaises(ValueError):
            combat_mechanics.decode(rehashed2, 0x12345678)


if __name__ == "__main__":
    unittest.main()
