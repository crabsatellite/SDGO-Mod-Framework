"""Offline unit tests for duplicate blueprint cleanup grouping, digests, and Manager HTTP routes."""
from __future__ import annotations

import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock

from manager import workspace as ws_mod
from manager.engines.hangar import server as hangar_server
from manager.hangar import Hangar, _blueprint_digest, _group_blueprint_instances
from manager.storage import Conflict


class BlueprintCleanupUnitTests(unittest.TestCase):
    def test_validate_args_and_digest_and_grouping(self):
        self.assertEqual(
            hangar_server._blueprint_validate_args(12, "duplicates_keep1", 1),
            (12, "duplicates_keep1", 1),
        )
        self.assertEqual(
            hangar_server._blueprint_validate_args(12, "owned_unit", 0),
            (12, "owned_unit", 0),
        )
        with self.assertRaises(ValueError):
            hangar_server._blueprint_validate_args(0, "duplicates_keep1", 1)
        with self.assertRaises(ValueError):
            hangar_server._blueprint_validate_args(12, "bad_mode", 1)
        with self.assertRaises(ValueError):
            hangar_server._blueprint_validate_args(12, "owned_unit", 1)
        with self.assertRaises(ValueError):
            hangar_server._blueprint_validate_args(12, "duplicates_keep1", 0)

        instances = [
            {
                "user_mix_tree_item_number": 50001,
                "mix_tree_item_id": 200001,
                "out_unit_id": 10001,
                "repay_point": 500,
                "owned_target": True,
                "total_copies": 3,
            },
            {
                "user_mix_tree_item_number": 50002,
                "mix_tree_item_id": 200001,
                "out_unit_id": 10001,
                "repay_point": 500,
                "owned_target": True,
                "total_copies": 3,
            },
            {
                "user_mix_tree_item_number": 50003,
                "mix_tree_item_id": 200002,
                "out_unit_id": 10002,
                "repay_point": 1200,
                "owned_target": False,
                "total_copies": 2,
            },
        ]
        groups = _group_blueprint_instances(
            instances,
            {200001: "配方A", 200002: "配方B"},
            {10001: "机体A", 10002: "机体B"},
        )
        self.assertEqual([g["mix_tree_item_id"] for g in groups], [200002, 200001])
        self.assertEqual(groups[0]["subtotal_gb"], 1200)
        self.assertEqual(groups[1]["delete_count"], 2)
        self.assertEqual(groups[1]["subtotal_gb"], 1000)

        d1 = _blueprint_digest(1, "both", 1, instances)
        d2 = _blueprint_digest(1, "both", 1, list(reversed(instances)))
        self.assertNotEqual(d1, d2)

    def test_provider_preview_and_execute_guards(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            contracts = root / "contracts"
            contracts.mkdir()
            ws = ws_mod.Workspace(root, contracts)
            provider = Hangar(ws)
            ini_path = root / "WorldServer.ini"
            ini_path.write_text("[DB Game]\nDBName=GOnlineGame\n", encoding="utf-8")
            provider.configure({"server_ini": str(ini_path)})
            rev = provider.revision()

            sample_preview = {
                "account_number": 7,
                "mode": "duplicates_keep1",
                "keep_copies": 1,
                "expected_count": 2,
                "expected_gb": 1000,
                "instances": [
                    {
                        "user_mix_tree_item_number": 101,
                        "mix_tree_item_id": 200100,
                        "out_unit_id": 10010,
                        "repay_point": 500,
                        "owned_target": False,
                        "total_copies": 3,
                    },
                    {
                        "user_mix_tree_item_number": 102,
                        "mix_tree_item_id": 200100,
                        "out_unit_id": 10010,
                        "repay_point": 500,
                        "owned_target": False,
                        "total_copies": 3,
                    },
                ],
            }

            class FakeServer:
                def __init__(self, _ini):
                    pass

                def list_accounts(self):
                    return [{"account_number": 7, "pilot": "Tester", "blueprint_count": 3}]

                def preview_blueprints(self, account_number, mode, keep_copies):
                    return sample_preview

                def execute_blueprint_cleanup(self, account_number, mode, keep_copies, expected_count, expected_gb):
                    return {
                        "account_number": account_number,
                        "request_id": "00000000-0000-0000-0000-000000000001",
                        "deleted_count": expected_count,
                        "granted_gb": expected_gb,
                        "new_gp": 11000,
                    }

            with mock.patch("manager.hangar.Server", FakeServer):
                accts = provider.request("GET", "/api/accounts", {}, {})
                self.assertEqual(accts["accounts"][0]["pilot"], "Tester")

                preview = provider.request(
                    "POST",
                    "/api/blueprints/preview",
                    {"account_number": 7, "mode": "duplicates_keep1", "keep_copies": 1, "revision": rev},
                    {},
                )
                self.assertEqual(preview["expected_count"], 2)
                self.assertEqual(preview["expected_gb"], 1000)
                self.assertEqual(len(preview["groups"]), 1)

                with self.assertRaises(Conflict):
                    provider.request(
                        "POST",
                        "/api/blueprints/execute",
                        {
                            "account_number": 7,
                            "mode": "duplicates_keep1",
                            "keep_copies": 1,
                            "expected_count": 2,
                            "expected_gb": 1000,
                            "preview_digest": "stale-digest",
                            "revision": rev,
                        },
                        {},
                    )

                executed = provider.request(
                    "POST",
                    "/api/blueprints/execute",
                    {
                        "account_number": 7,
                        "mode": "duplicates_keep1",
                        "keep_copies": 1,
                        "expected_count": 2,
                        "expected_gb": 1000,
                        "preview_digest": preview["preview_digest"],
                        "revision": rev,
                    },
                    {},
                )
                self.assertEqual(executed["deleted_count"], 2)
                self.assertEqual(executed["granted_gb"], 1000)
                self.assertEqual(executed["new_gp"], 11000)


if __name__ == "__main__":
    unittest.main()
