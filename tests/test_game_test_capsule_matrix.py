"""Offline contract tests for tools.game_test_capsule_matrix."""
from __future__ import annotations

import ctypes
import os
from pathlib import Path
import tempfile
import unittest

from tools import game_test
from tools import game_test_capsule_matrix as capsule_matrices

ROOT = Path(__file__).resolve().parents[1]


def _base_plan(**overrides):
    plan = {
        'pages_only': True,
        'network_policy': 'direct',
        'target_host': '127.0.0.1',
        'retry_count': 1,
        'expect_first_fail': False,
    }
    plan.update(overrides)
    return plan


class CapsuleMatrixTests(unittest.TestCase):
    def test_repeat_count_is_checked_independently_when_the_quota_runs_out(self):
        base = dict(schema=1, machine_id=10, mode='multipull_activity',
                    expected_price=100, exercise='repeat', expected_count=10)
        with tempfile.TemporaryDirectory() as tmp:
            target = Path(tmp) / 'capsule.ini'
            for count in (1, 3, 5, 10):
                value = dict(base, expected_repeat_count=count)
                target.write_bytes(capsule_matrices.encoded(value))
                self.assertEqual(capsule_matrices.parse_ini(target), value)
                self.assertNotEqual(capsule_matrices.digest(value), capsule_matrices.digest(base))
        for bad in (0, 11, True, -1, '5'):
            with self.assertRaises(ValueError):
                capsule_matrices.validate(dict(base, expected_repeat_count=bad), _base_plan())
        with self.assertRaises(ValueError):
            capsule_matrices.validate(dict(base, exercise='preview', expected_repeat_count=3), _base_plan())

    def test_short_batches_and_optional_ui_exercises_remain_sealed(self):
        base = dict(schema=1, machine_id=10, mode='multipull_activity', expected_price=100)
        with tempfile.TemporaryDirectory() as tmp:
            target = Path(tmp)/'capsule.ini'
            for exercise in ('preview', 'repeat', 'blocked'):
                value = {**base, 'exercise': exercise, 'expected_count': 3}
                target.write_bytes(capsule_matrices.encoded(value))
                self.assertEqual(capsule_matrices.parse_ini(target), value)
                self.assertNotEqual(capsule_matrices.digest(value), capsule_matrices.digest(base))
        for bad in (0, 11, True, -1):
            with self.assertRaises(ValueError):
                capsule_matrices.validate({**base, 'expected_count': bad}, _base_plan())
        with self.assertRaises(ValueError):
            capsule_matrices.validate({**base, 'mode':'fixed', 'exercise':'repeat'}, _base_plan())

    def test_validates_all_supported_modes_and_cases(self) -> None:
        samples = (
            {'schema': 1, 'mode': 'fixed', 'machine_id': 25301, 'expected_price': 1600},
            {'schema': 1, 'mode': 'coin', 'machine_id': 101, 'coin_machine_id': 102, 'expected_price': 2},
            {'schema': 1, 'mode': 'custom', 'machine_id': 1, 'expected_price': 2000},
            {'schema': 1, 'mode': 'activity', 'machine_id': 24801, 'expected_price': 10000},
            {'schema': 1, 'mode': 'multipull_fixed', 'machine_id': 25301, 'expected_price': 1600},
            {'schema': 1, 'mode': 'multipull_coin', 'machine_id': 101, 'coin_machine_id': 102, 'expected_price': 2},
            {'schema': 1, 'mode': 'multipull_activity', 'machine_id': 24801, 'expected_price': 10000},
        )
        for sample in samples:
            canonical = capsule_matrices.validate(sample, _base_plan())
            self.assertEqual(canonical['mode'], sample['mode'])
            cases = capsule_matrices.cases(canonical)
            self.assertEqual(cases, (f"pages.capsule.draw.{sample['mode']}",))
            flow_cases = game_test.required_flow_cases('1', pages_only=True, capsule_draw=canonical)
            self.assertEqual(flow_cases[-1], f"pages.capsule.draw.{sample['mode']}")

    def test_rejects_coin_mode_misuse_and_unsafe_plan(self) -> None:
        with self.assertRaises(ValueError):
            capsule_matrices.validate({'schema': 1, 'mode': 'coin', 'machine_id': 25301}, _base_plan())
        with self.assertRaises(ValueError):
            capsule_matrices.validate(
                {'schema': 1, 'mode': 'fixed', 'machine_id': 25301, 'coin_machine_id': 102},
                _base_plan(),
            )
        with self.assertRaises(ValueError):
            capsule_matrices.validate(
                {'schema': 1, 'mode': 'fixed', 'machine_id': 25301},
                _base_plan(pages_only=False),
            )
        with self.assertRaises(ValueError):
            capsule_matrices.validate(
                {'schema': 1, 'mode': 'fixed', 'machine_id': 25301},
                _base_plan(target_host='8.8.8.8'),
            )
        with self.assertRaises(ValueError):
            capsule_matrices.validate(
                {'schema': 1, 'mode': 'fixed', 'machine_id': 25301},
                _base_plan(retry_count=2, expect_first_fail=True),
            )
        with self.assertRaises(ValueError):
            capsule_matrices.validate(
                {'schema': 1, 'mode': 'fixed', 'machine_id': 25301},
                _base_plan(shop_purchase=True),
            )

    def test_install_read_and_tamper_rejection(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            client = Path(tmp) / 'client'
            client.mkdir()
            spec = {'schema': 1, 'mode': 'multipull_coin', 'machine_id': 101, 'coin_machine_id': 102, 'expected_price': 2}
            plan = _base_plan()

            def _atomic(path: Path, content: str) -> None:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(content.encode('utf-8'))

            sha = capsule_matrices.install(client, spec, _atomic)
            run = {'capsule_draw_sha256': sha}
            loaded = capsule_matrices.read(client, run, plan)
            self.assertIsNotNone(loaded)
            self.assertEqual(loaded['capsule_draw_sha256'], sha)
            self.assertEqual(loaded['capsule_draw']['coin_machine_id'], 102)

            ini_file = client / capsule_matrices.INPUT_RELATIVE
            ini_file.write_text(ini_file.read_text(encoding='utf-8').replace('102', '999'), encoding='utf-8')
            with self.assertRaises(ValueError):
                capsule_matrices.read(client, run, plan)

    def test_rejects_unsealed_ini_without_run_key(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            client = Path(tmp) / 'client'
            ini_file = client / capsule_matrices.INPUT_RELATIVE
            ini_file.parent.mkdir(parents=True, exist_ok=True)
            ini_file.write_text('[capsule]\nschema=1\nmode=fixed\nmachine_id=101\ncoin_machine_id=0\nexpected_price=1200\n', encoding='utf-8')
            with self.assertRaises(ValueError):
                capsule_matrices.read(client, {}, _base_plan())

    def test_accepts_unnormalized_and_short_client_root_paths(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            client = Path(tmp) / 'long client directory name'
            client.mkdir()
            spec = {'schema': 1, 'mode': 'fixed', 'machine_id': 25301, 'expected_price': 1600}
            plan = _base_plan()

            def _atomic(path: Path, content: str) -> None:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(content.encode('utf-8'))

            sha = capsule_matrices.install(client, spec, _atomic)
            run = {'capsule_draw_sha256': sha}

            unnormalized = client / '..' / client.name
            loaded_unnormalized = capsule_matrices.read(unnormalized, run, plan)
            self.assertIsNotNone(loaded_unnormalized)
            self.assertEqual(loaded_unnormalized['capsule_draw_sha256'], sha)

            if os.name == 'nt':
                buf = ctypes.create_unicode_buffer(1024)
                n = ctypes.windll.kernel32.GetShortPathNameW(str(client), buf, len(buf))
                if n and Path(buf.value) != client:
                    loaded_short = capsule_matrices.read(Path(buf.value), run, plan)
                    self.assertIsNotNone(loaded_short)
                    self.assertEqual(loaded_short['capsule_draw_sha256'], sha)


if __name__ == '__main__':
    unittest.main()
