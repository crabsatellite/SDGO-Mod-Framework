"""Offline contract tests for tools.game_test_release_gate and CI hygiene."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

from tools import game_test_release_gate as release_gate

ROOT = Path(__file__).resolve().parents[1]


def _write_shop_inis(root: Path, *, scope: str = 'OwnerPurchaseAssertions') -> tuple[Path, Path]:
    assertions = root / 'shop-assertions.ini'
    display = root / 'shop-display.ini'
    assertions.write_text(
        '\n'.join([
            '[shop]',
            'Schema=1',
            f'Scope={scope}',
            'CatalogId=test-catalog',
            'Revision=rev001',
            '[product:1079002]',
            'ProductId=1079002',
            'TemplateId=1070001',
            'ItemId=990002',
            'Category=2250019',
            'Price=400',
            'Currency=GB',
            'Validity=1',
            'Enabled=1',
            'Name=Test Consumable',
            'Label=Qty 1',
            '',
        ]),
        encoding='utf-8',
    )
    display.write_text(
        '\n'.join([
            '[shop]',
            'Revision=rev001',
            '[option:9557]',
            'Category=2250019',
            'Validity=1',
            'Payment=2',
            'Price=400',
            'Text=Qty 1',
            '',
        ]),
        encoding='utf-8',
    )
    return assertions, display


def _write_valid_gate_config(root: Path) -> Path:
    specs = {
        'fixed': {'schema': 1, 'mode': 'fixed', 'machine_id': 25301, 'expected_price': 1600},
        'coin': {'schema': 1, 'mode': 'coin', 'machine_id': 101, 'coin_machine_id': 102, 'expected_price': 2},
        'custom': {'schema': 1, 'mode': 'custom', 'machine_id': 1, 'expected_price': 2000},
        'activity': {'schema': 1, 'mode': 'activity', 'machine_id': 24801, 'expected_price': 10000},
        'multipull_fixed': {'schema': 1, 'mode': 'multipull_fixed', 'machine_id': 25301, 'expected_price': 1600},
        'multipull_activity': {'schema': 1, 'mode': 'multipull_activity', 'machine_id': 24801, 'expected_price': 10000},
        'multipull_coin': {'schema': 1, 'mode': 'multipull_coin', 'machine_id': 101, 'coin_machine_id': 102, 'expected_price': 2},
    }
    capsules = []
    for name, payload in specs.items():
        p = root / f'{name}.json'
        p.write_text(json.dumps(payload), encoding='utf-8')
        capsules.append({'name': f'capsule_{name}', 'spec': p.name})
    capsules.append({'name': 'capsule_collection', 'collection_draw': True})

    assertions, display = _write_shop_inis(root)
    config = {
        'schema': 1,
        'capsules': capsules,
        'shop': {'assertions': assertions.name, 'display': display.name},
        'mission': {'mode': 5, 'ai_count': 3},
        'pvp': {'mode_sequence': '1,3,6,7,9', 'expected_ai': 3, 'require_server_report': False},
    }
    cfg_path = root / 'release-gate.json'
    cfg_path.write_text(json.dumps(config, indent=2), encoding='utf-8')
    return cfg_path


class ReleaseGateTests(unittest.TestCase):
    def test_load_and_build_steps_covers_all_required_gameplay(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cfg_path = _write_valid_gate_config(Path(tmp))
            loaded = release_gate.load_gate_config(cfg_path)
            steps = release_gate.build_steps(loaded, play_unit_uid=42)
            self.assertEqual(len(steps), 11)
            self.assertEqual([s['kind'] for s in steps[-3:]], ['shop', 'mission', 'pvp'])
            self.assertIn('--play-unit-uid', steps[-1]['prepare_args'])
            self.assertIn('--mode-sequence', steps[-1]['prepare_args'])
            self.assertIn('1,3,6,7,9', steps[-1]['prepare_args'])
            parsed_cli = release_gate.build_parser().parse_args([
                '--gate-config', str(cfg_path),
                '--client-template', 'client',
                '--stage', 'stage',
                '--run-dir', 'build/run',
                '--account-profile', 'account.ini',
                '--target-host', '127.0.0.1',
            ])
            self.assertEqual(parsed_cli.login_port, 5001)

    def test_rejects_incomplete_capsule_coverage_or_non_purchase_shop(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_dir = Path(tmp)
            cfg_path = _write_valid_gate_config(tmp_dir)
            raw = json.loads(cfg_path.read_text(encoding='utf-8'))
            raw['capsules'] = [c for c in raw['capsules'] if c['name'] != 'capsule_custom']
            cfg_path.write_text(json.dumps(raw), encoding='utf-8')
            with self.assertRaises(release_gate.ReleaseGateError):
                release_gate.load_gate_config(cfg_path)

            cfg_path = _write_valid_gate_config(tmp_dir)
            _write_shop_inis(tmp_dir, scope='StockVisualAssertions')
            with self.assertRaises(release_gate.ReleaseGateError):
                release_gate.load_gate_config(cfg_path)

    def test_run_gate_reuses_client_and_fails_loudly_on_step_failure(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_dir = Path(tmp)
            cfg_path = _write_valid_gate_config(tmp_dir)
            build_dir = ROOT / 'build'
            build_dir.mkdir(exist_ok=True)
            with tempfile.TemporaryDirectory(dir=build_dir) as owned_tmp:
                run_dir = Path(owned_tmp) / 'gate-client'
                summary_dir = Path(owned_tmp) / 'gate-summary'
                fake_calls: list[list[str]] = []

                def fake_run(cmd: list[str]) -> subprocess.CompletedProcess[str]:
                    fake_calls.append(cmd)
                    subcmd = cmd[2]
                    if subcmd == 'prepare':
                        run_dir.mkdir(parents=True, exist_ok=True)
                        (run_dir / 'receipts').mkdir(parents=True, exist_ok=True)
                        if '--capture-native-frames' in cmd:
                            visual = run_dir / 'client' / 'sdgo' / 'gametest'
                            visual.mkdir(parents=True, exist_ok=True)
                            for frame in ('purchase', 'confirm', 'results', 'closed'):
                                (visual / f'capsule-{frame}.bmp').write_bytes(b'BM' + bytes(52))
                        (run_dir / 'run.json').write_text(json.dumps({'run_id': f'run-{len(fake_calls)}'}), encoding='utf-8')
                    elif subcmd == 'run':
                        (run_dir / 'receipts' / 'report.json').write_text(
                            json.dumps({
                                'schema': 2,
                                'status': 'pass',
                                'layers': {
                                    'launch': {'status': 'pass'},
                                    'native': {
                                        'status': 'pass',
                                        'required_cases': ['framework.bootstrap', 'ok'],
                                        'cases': {
                                            'framework.bootstrap': {'status': 'pass', 'duration_ms': 100},
                                            'ok': {'status': 'pass', 'duration_ms': 200},
                                        },
                                    },
                                },
                            }),
                            encoding='utf-8',
                        )
                        (run_dir / 'receipts' / 'junit.xml').write_text('<testsuite/>', encoding='utf-8')
                    return subprocess.CompletedProcess(cmd, 0, stdout='ok\n', stderr='')

                args = argparse.Namespace(
                    gate_config=cfg_path,
                    client_template=tmp_dir / 'client',
                    stage=tmp_dir / 'stage',
                    run_dir=run_dir,
                    summary_dir=summary_dir,
                    account_profile=tmp_dir / 'account.ini',
                    target_host='127.0.0.1',
                    login_port=5001,
                    play_unit_uid=42,
                    visible=False,
                    backend_work=None,
                    server_stage=None,
                    startup_xml=None,
                    host_pilot_id=None,
                    backend_lifetime=3600,
                    backend_startup_timeout=240,
                )
                with mock.patch.object(release_gate, '_run_tool', side_effect=fake_run):
                    summary = release_gate.run_gate(args)
                self.assertEqual(summary['status'], 'pass')
                self.assertEqual(summary['step_count'], 11)
                self.assertTrue((summary_dir / 'release-gate-summary.json').is_file())
                prepare_calls = [c for c in fake_calls if c[2] == 'prepare']
                self.assertNotIn('--reuse-client', prepare_calls[0])
                for subsequent in prepare_calls[1:]:
                    self.assertIn('--reuse-client', subsequent)

                run_dir2 = Path(owned_tmp) / 'gate-client-fail'
                summary_dir2 = Path(owned_tmp) / 'gate-summary-fail'

                def fake_fail(cmd: list[str]) -> subprocess.CompletedProcess[str]:
                    if cmd[2] == 'prepare':
                        run_dir2.mkdir(parents=True, exist_ok=True)
                        (run_dir2 / 'receipts').mkdir(parents=True, exist_ok=True)
                        (run_dir2 / 'run.json').write_text(json.dumps({'run_id': 'run-fail'}), encoding='utf-8')
                        return subprocess.CompletedProcess(cmd, 0, stdout='', stderr='')
                    (run_dir2 / 'receipts' / 'report.json').write_text(
                        json.dumps({
                            'schema': 2,
                            'status': 'fail',
                            'layers': {
                                'launch': {'status': 'pass'},
                                'native': {
                                    'status': 'fail',
                                    'cases': {'bad': {'status': 'fail'}},
                                },
                            },
                        }),
                        encoding='utf-8',
                    )
                    return subprocess.CompletedProcess(cmd, 1, stdout='', stderr='failed step')

                args.run_dir = run_dir2
                args.summary_dir = summary_dir2
                with mock.patch.object(release_gate, '_run_tool', side_effect=fake_fail):
                    with self.assertRaises(release_gate.ReleaseGateError):
                        release_gate.run_gate(args)

    def test_validate_server_observers_accepts_idle_and_rejects_active_or_dropped(self) -> None:
        release_gate._validate_server_observers('pvp_modes', [
            {'status': 'pass', 'phase': 4, 'events': 4, 'dropped': 0, 'damage_dropped': 0, 'ace_dropped': 0},
            {'status': 'running', 'phase': 0, 'events': 0, 'dropped': 0, 'damage_dropped': 0, 'ace_dropped': 0},
            {'status': 'waiting', 'phase': 0, 'events': 0, 'dropped': 0, 'damage_dropped': 0, 'ace_dropped': 0},
        ])
        with self.assertRaises(release_gate.ReleaseGateError):
            release_gate._validate_server_observers('pvp_modes', [
                {'status': 'pass', 'phase': 4, 'events': 4, 'dropped': 0, 'damage_dropped': 0, 'ace_dropped': 0},
                {'status': 'running', 'phase': 2, 'events': 2, 'dropped': 0, 'damage_dropped': 0, 'ace_dropped': 0},
            ])
        with self.assertRaises(release_gate.ReleaseGateError):
            release_gate._validate_server_observers('pvp_modes', [
                {'status': 'pass', 'phase': 4, 'events': 4, 'dropped': 0, 'damage_dropped': 0, 'ace_dropped': 0},
                {'status': 'fail', 'phase': 0, 'events': 0, 'dropped': 0, 'damage_dropped': 0, 'ace_dropped': 0},
            ])
        with self.assertRaises(release_gate.ReleaseGateError):
            release_gate._validate_server_observers('pvp_modes', [
                {'status': 'pass', 'phase': 4, 'events': 4, 'dropped': 1, 'damage_dropped': 0, 'ace_dropped': 0},
            ])
        with self.assertRaises(release_gate.ReleaseGateError):
            release_gate._validate_server_observers('pvp_modes', [
                {'status': 'running', 'phase': 0, 'events': 0, 'dropped': 0, 'damage_dropped': 0, 'ace_dropped': 0},
            ])

    def test_remote_ci_workflows_contain_no_client_server_or_db_payloads(self) -> None:
        workflows = list((ROOT / '.github' / 'workflows').glob('*.yml'))
        self.assertTrue(workflows)
        forbidden = ('gonline.exe', 'worldserver', 'battleserver', 'agentserver', '.mdf', '.ldf', '.bak', 'sdgo-client', 'sdgo-server')
        for wf in workflows:
            lowered = wf.read_text(encoding='utf-8').casefold()
            for token in forbidden:
                self.assertNotIn(token, lowered, msg=f'{wf.name} must remain offline/binary-free ({token})')


if __name__ == '__main__':
    unittest.main()
