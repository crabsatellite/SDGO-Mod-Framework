"""Orchestrate the local pre-release basic gameplay gate across GameTest suites.

This runner drives one owned build-directory client copy through every
required basic gameplay check using native GameTest execution:
  1. Every configured capsule machine type (fixed, coin, custom, activity,
     collection draw, and 10-pull multipull variants).
  2. One-shot real shop purchase (preflight, confirm, wallet debit).
  3. Mission smoke play.
  4. Multi-mode PvP battle sequence with AI bots.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

REPO = Path(__file__).resolve().parents[1]
if str(REPO) not in sys.path:
    sys.path.insert(0, str(REPO))

from tools import game_test
from tools import game_test_capsule_matrix as capsule_matrices

REQUIRED_CAPSULE_MODES = frozenset({'fixed', 'coin', 'custom', 'activity'})


class ReleaseGateError(RuntimeError):
    """Raised when the release-gate configuration or execution fails."""


def _resolve_relative(base: Path, raw: str, label: str) -> Path:
    if not isinstance(raw, str) or not raw:
        raise ReleaseGateError(f'{label} must be a non-empty path string')
    path = Path(raw)
    if not path.is_absolute():
        path = base / path
    resolved = path.resolve()
    if not resolved.is_file():
        raise ReleaseGateError(f'{label} does not exist: {resolved}')
    return resolved


def load_gate_config(config_path: Path) -> dict:
    path = config_path.expanduser().resolve()
    if not path.is_file() or path.stat().st_size > 262_144:
        raise ReleaseGateError(f'release gate config is missing or oversized: {path}')
    try:
        raw = json.loads(path.read_text(encoding='utf-8-sig'))
    except (OSError, json.JSONDecodeError) as error:
        raise ReleaseGateError(f'invalid JSON in release gate config: {error}') from error
    if not isinstance(raw, dict):
        raise ReleaseGateError('release gate config must be a JSON object')
    expected = {'schema', 'capsules', 'shop', 'mission', 'pvp'}
    extra = set(raw) - expected - {'play_unit_uid'}
    if extra:
        raise ReleaseGateError('release gate config has unknown fields: ' + ','.join(sorted(extra)))
    if not expected.issubset(raw):
        raise ReleaseGateError('release gate config missing required sections: ' + ','.join(sorted(expected - set(raw))))
    if type(raw.get('schema')) is not int or raw['schema'] != 1:
        raise ReleaseGateError('unsupported release gate config schema')

    base = path.parent
    play_unit_uid = raw.get('play_unit_uid')
    if play_unit_uid is not None:
        try:
            play_unit_uid = game_test.validate_play_unit_uid(play_unit_uid)
        except game_test.GameTestError as error:
            raise ReleaseGateError(str(error)) from error

    capsules_raw = raw['capsules']
    if not isinstance(capsules_raw, list) or not capsules_raw:
        raise ReleaseGateError('capsules list must be a non-empty JSON array')
    capsules: list[dict] = []
    seen_names: set[str] = set()
    seen_modes: set[str] = set()
    has_collection = False
    has_multipull = False
    for entry in capsules_raw:
        if not isinstance(entry, dict):
            raise ReleaseGateError('each capsule step must be an object')
        name = entry.get('name')
        if not isinstance(name, str) or not re.fullmatch(r'[a-z0-9_]{1,64}', name):
            raise ReleaseGateError('capsule step name must match [a-z0-9_]{1,64}')
        if name in seen_names:
            raise ReleaseGateError(f'duplicate capsule step name: {name}')
        seen_names.add(name)
        is_collection = entry.get('collection_draw', False)
        if type(is_collection) is not bool:
            raise ReleaseGateError(f'capsule step {name} collection_draw must be boolean')
        if is_collection:
            if set(entry) - {'name', 'collection_draw', 'timeout'}:
                raise ReleaseGateError(f'collection step {name} cannot specify a capsule spec')
            has_collection = True
            capsules.append({
                'name': name,
                'kind': 'collection',
                'timeout': float(entry.get('timeout', 300.0)),
            })
            continue
        if 'spec' not in entry or set(entry) - {'name', 'spec', 'timeout'}:
            raise ReleaseGateError(f'capsule step {name} requires a spec path')
        spec_path = _resolve_relative(base, entry['spec'], f'capsule[{name}].spec')
        try:
            spec = capsule_matrices.load(spec_path)
        except (OSError, ValueError) as error:
            raise ReleaseGateError(f'invalid capsule spec for {name}: {error}') from error
        mode = spec['mode']
        seen_modes.add(mode)
        if mode.startswith('multipull_'):
            has_multipull = True
        capsules.append({
            'name': name,
            'kind': 'capsule',
            'mode': mode,
            'spec_path': str(spec_path),
            'timeout': float(entry.get('timeout', 300.0)),
        })

    if not REQUIRED_CAPSULE_MODES.issubset(seen_modes):
        missing = sorted(REQUIRED_CAPSULE_MODES - seen_modes)
        raise ReleaseGateError('release gate capsules must cover all machine types; missing: ' + ','.join(missing))
    if not has_collection:
        raise ReleaseGateError('release gate capsules must include a collection_draw step')
    if not has_multipull:
        raise ReleaseGateError('release gate capsules must include at least one multipull step')

    shop_raw = raw['shop']
    if not isinstance(shop_raw, dict) or set(shop_raw) - {'assertions', 'display', 'timeout'}:
        raise ReleaseGateError('invalid shop section in release gate config')
    assertions_path = _resolve_relative(base, shop_raw.get('assertions', ''), 'shop.assertions')
    display_path = _resolve_relative(base, shop_raw.get('display', ''), 'shop.display')
    try:
        shop_meta = game_test.load_shop_test_inputs(assertions_path, display_path)
    except game_test.GameTestError as error:
        raise ReleaseGateError(f'invalid shop purchase inputs: {error}') from error
    if not shop_meta.get('shop_purchase'):
        raise ReleaseGateError('release gate shop assertions must use Scope=OwnerPurchaseAssertions')
    shop = {
        'name': 'shop_purchase',
        'kind': 'shop',
        'assertions': str(assertions_path),
        'display': str(display_path),
        'timeout': float(shop_raw.get('timeout', 300.0)),
    }

    mission_raw = raw['mission']
    if not isinstance(mission_raw, dict) or set(mission_raw) - {'mode', 'ai_count', 'game_mode_id', 'timeout'}:
        raise ReleaseGateError('invalid mission section in release gate config')
    mission_mode = mission_raw.get('mode')
    try:
        mission_mode = game_test.validate_mission_mode(mission_mode)
    except game_test.GameTestError as error:
        raise ReleaseGateError(f'invalid mission mode: {error}') from error
    if mission_mode is None:
        raise ReleaseGateError('mission.mode must be 5 or 8')
    mission_ai = mission_raw.get('ai_count', 3)
    if type(mission_ai) is not int or not 0 <= mission_ai <= 3:
        raise ReleaseGateError('mission.ai_count must be an integer in 0..3')
    game_mode_id = mission_raw.get('game_mode_id')
    if game_mode_id is not None and (type(game_mode_id) is not int or game_mode_id <= 0):
        raise ReleaseGateError('mission.game_mode_id must be a positive integer when set')
    mission = {
        'name': 'mission_play',
        'kind': 'mission',
        'mode': mission_mode,
        'ai_count': mission_ai,
        'game_mode_id': game_mode_id,
        'timeout': float(mission_raw.get('timeout', 600.0)),
    }

    pvp_raw = raw['pvp']
    if not isinstance(pvp_raw, dict) or set(pvp_raw) - {'mode_sequence', 'expected_ai', 'require_server_report', 'timeout'}:
        raise ReleaseGateError('invalid pvp section in release gate config')
    mode_seq_raw = str(pvp_raw.get('mode_sequence', ''))
    try:
        parsed_modes = game_test.parse_mode_sequence(mode_seq_raw)
    except game_test.GameTestError as error:
        raise ReleaseGateError(f'invalid pvp.mode_sequence: {error}') from error
    if len(parsed_modes) < 2:
        raise ReleaseGateError('pvp.mode_sequence must test multiple PvP modes')
    expected_ai = pvp_raw.get('expected_ai', 3)
    if type(expected_ai) is not int or not 0 <= expected_ai <= 7:
        raise ReleaseGateError('pvp.expected_ai must be an integer in 0..7')
    require_srv = pvp_raw.get('require_server_report', True)
    if type(require_srv) is not bool:
        raise ReleaseGateError('pvp.require_server_report must be boolean')
    pvp = {
        'name': 'pvp_modes',
        'kind': 'pvp',
        'mode_sequence': ','.join(str(m) for m in parsed_modes),
        'expected_ai': expected_ai,
        'require_server_report': require_srv,
        'timeout': float(pvp_raw.get('timeout', 2700.0)),
    }

    return {
        'schema': 1,
        'play_unit_uid': play_unit_uid,
        'capsules': capsules,
        'shop': shop,
        'mission': mission,
        'pvp': pvp,
    }


def build_steps(config: dict, *, play_unit_uid: int | None = None) -> list[dict]:
    uid = play_unit_uid if play_unit_uid is not None else config.get('play_unit_uid')
    steps: list[dict] = []

    def with_uid(args: list[str]) -> list[str]:
        if uid is not None:
            return [*args, '--play-unit-uid', str(uid)]
        return args

    for cap in config['capsules']:
        if cap['kind'] == 'collection':
            steps.append({
                'name': cap['name'],
                'kind': 'collection',
                'phase': 'pages',
                'prepare_args': with_uid(['--pages-only', '--collection-draw', '--network-policy', 'direct']),
                'timeout': cap['timeout'],
                'require_server_report': False,
            })
        else:
            steps.append({
                'name': cap['name'],
                'kind': 'capsule',
                'mode': cap['mode'],
                'phase': 'pages',
                'prepare_args': with_uid([
                    '--pages-only',
                    '--capsule-draw', cap['spec_path'],
                    '--network-policy', 'direct',
                ]),
                'timeout': cap['timeout'],
                'require_server_report': False,
            })

    shop = config['shop']
    steps.append({
        'name': shop['name'],
        'kind': 'shop',
        'phase': 'pages',
        'prepare_args': with_uid([
            '--pages-only',
            '--shop-assertions', shop['assertions'],
            '--shop-display', shop['display'],
            '--network-policy', 'direct',
        ]),
        'timeout': shop['timeout'],
        'require_server_report': False,
    })

    mission = config['mission']
    mission_args = [
        '--mission-mode', str(mission['mode']),
        '--mission-ai-count', str(mission['ai_count']),
        '--network-policy', 'direct',
    ]
    if mission.get('game_mode_id') is not None:
        mission_args.extend(['--mission-game-mode-id', str(mission['game_mode_id'])])
    steps.append({
        'name': mission['name'],
        'kind': 'mission',
        'phase': 'mission',
        'prepare_args': with_uid(mission_args),
        'timeout': mission['timeout'],
        'require_server_report': False,
    })

    pvp = config['pvp']
    steps.append({
        'name': pvp['name'],
        'kind': 'pvp',
        'phase': 'pvp',
        'prepare_args': with_uid([
            '--mode-sequence', pvp['mode_sequence'],
            '--expected-ai', str(pvp['expected_ai']),
            '--network-policy', 'direct',
        ]),
        'timeout': pvp['timeout'],
        'require_server_report': bool(pvp['require_server_report']),
    })
    return steps


def _run_tool(cmd: list[str]) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, cwd=str(REPO), capture_output=True, text=True, check=False)


def _validate_client_report(report_path: Path) -> dict:
    if not report_path.is_file():
        raise ReleaseGateError(f'missing GameTest report: {report_path}')
    try:
        report = json.loads(report_path.read_text(encoding='utf-8-sig'))
    except (OSError, json.JSONDecodeError) as error:
        raise ReleaseGateError(f'invalid JSON in {report_path}: {error}') from error
    if report.get('schema') != 2:
        raise ReleaseGateError(f'unsupported GameTest report schema ({report_path}): {report.get("schema")}')
    if report.get('status') != 'pass':
        raise ReleaseGateError(f'GameTest report failed ({report_path}): status={report.get("status")}')
    layers = report.get('layers')
    if not isinstance(layers, dict):
        raise ReleaseGateError(f'GameTest report missing layers ({report_path})')
    launch = layers.get('launch')
    native = layers.get('native')
    if not isinstance(launch, dict) or launch.get('status') != 'pass':
        raise ReleaseGateError(f'GameTest launch layer did not pass ({report_path})')
    if not isinstance(native, dict) or native.get('status') != 'pass':
        raise ReleaseGateError(f'GameTest native layer did not pass ({report_path})')
    cases = native.get('cases')
    if not isinstance(cases, dict) or not cases:
        raise ReleaseGateError(f'GameTest report has no executed cases: {report_path}')
    required = native.get('required_cases')
    if isinstance(required, list):
        missing = [name for name in required if name not in cases]
        if missing:
            raise ReleaseGateError(f'missing required cases in {report_path}: {", ".join(missing)}')
    for name, info in cases.items():
        if not isinstance(info, dict) or info.get('status') != 'pass':
            raise ReleaseGateError(f'case {name} did not pass in {report_path}')
    return report


def _is_idle_server_observer(entry: dict) -> bool:
    if entry.get('status') in ('waiting', None):
        return True
    return (
        entry.get('status') == 'running'
        and int(entry.get('phase') or 0) == 0
        and int(entry.get('events') or 0) == 0
        and int(entry.get('dropped') or 0) == 0
        and int(entry.get('damage_dropped') or 0) == 0
        and int(entry.get('ace_dropped') or 0) == 0
    )


def _validate_server_observers(step_name: str, server_matches: list[dict]) -> None:
    passed_servers = [
        s for s in server_matches
        if s.get('status') == 'pass'
        and int(s.get('dropped') or 0) == 0
        and int(s.get('damage_dropped') or 0) == 0
        and int(s.get('ace_dropped') or 0) == 0
    ]
    failed_servers = [
        s for s in server_matches
        if s.get('status') != 'pass' and not _is_idle_server_observer(s)
    ]
    corrupted_pass = [
        s for s in server_matches
        if s.get('status') == 'pass' and (
            int(s.get('dropped') or 0) > 0
            or int(s.get('damage_dropped') or 0) > 0
            or int(s.get('ace_dropped') or 0) > 0
        )
    ]
    if failed_servers or corrupted_pass or not passed_servers:
        raise ReleaseGateError(
            f'server observer verification failed for {step_name}: matches={server_matches}'
        )


def _collect_server_results(backend_work: Path, run_id: str) -> list[dict]:
    results = []
    server_root = backend_work / 'Server'
    if not server_root.is_dir():
        return results
    for path in sorted(server_root.glob('BattleServer*/sdgo/gametest/server-observer-result.json')):
        try:
            payload = json.loads(path.read_text(encoding='utf-8-sig'))
        except (OSError, json.JSONDecodeError):
            continue
        if payload.get('run_id') == run_id:
            payload = {**payload, '_path': str(path)}
            results.append(payload)
    return results


def _wait_backend_phase(backend_work: Path, want_phases: tuple[str, ...], proc: subprocess.Popen | None, timeout: float) -> dict:
    status_path = backend_work / 'status.json'
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if proc is not None and proc.poll() is not None:
            raise ReleaseGateError(f'backend controller exited unexpectedly with code {proc.returncode}')
        if status_path.is_file():
            try:
                state = json.loads(status_path.read_text(encoding='utf-8-sig'))
            except (OSError, json.JSONDecodeError):
                state = {}
            if state.get('phase') in want_phases and (proc is None or state.get('pid') == proc.pid):
                return state
        time.sleep(0.5)
    raise ReleaseGateError(f'timed out waiting for backend phase {want_phases}')


def _stop_backend(backend_work: Path, proc: subprocess.Popen | None) -> None:
    if proc is None:
        return
    if proc.poll() is None:
        subprocess.run(
            [sys.executable, str(REPO / 'tools' / 'game_test_backend.py'), 'stop', '--work', str(backend_work), '--reason', 'release gate phase complete'],
            cwd=str(REPO),
            capture_output=True,
            text=True,
            check=False,
        )
        try:
            proc.wait(timeout=60)
        except subprocess.TimeoutExpired:
            proc.terminate()
            proc.wait(timeout=15)


def run_gate(args: argparse.Namespace) -> dict:
    config = load_gate_config(args.gate_config)
    play_uid = args.play_unit_uid if args.play_unit_uid is not None else config.get('play_unit_uid')
    steps = build_steps(config, play_unit_uid=play_uid)

    run_dir = args.run_dir.resolve()
    owned_root = (REPO / 'build').resolve()
    if run_dir == owned_root or not game_test.is_relative_to(run_dir, owned_root):
        raise ReleaseGateError(f'--run-dir must be inside {owned_root} so --reuse-client is allowed: {run_dir}')
    if run_dir.exists():
        raise ReleaseGateError(f'--run-dir already exists; pass a fresh path: {run_dir}')

    summary_dir = args.summary_dir.resolve() if args.summary_dir else (run_dir.parent / (run_dir.name + '-summary')).resolve()
    summary_dir.mkdir(parents=True, exist_ok=True)
    receipts_dir = summary_dir / 'steps'
    receipts_dir.mkdir(parents=True, exist_ok=True)

    manage_backend = args.backend_work is not None
    if manage_backend and (args.startup_xml is None or args.server_stage is None or args.host_pilot_id is None):
        raise ReleaseGateError('--backend-work requires --startup-xml, --server-stage, and --host-pilot-id')

    backend_proc: subprocess.Popen | None = None
    backend_phase: str | None = None
    results: list[dict] = []
    started_at = time.monotonic()

    try:
        for index, step in enumerate(steps):
            step_started = time.monotonic()
            prep_cmd = [
                sys.executable, str(REPO / 'tools' / 'game_test.py'), 'prepare',
                '--client-template', str(args.client_template),
                '--stage', str(args.stage),
                '--run-dir', str(run_dir),
                '--target-host', args.target_host,
                '--login-port', str(args.login_port),
                '--account-profile', str(args.account_profile),
                '--retry-count', '1',
                '--no-expect-first-fail',
                *step['prepare_args'],
            ]
            if index > 0:
                prep_cmd.append('--reuse-client')
            if args.visible:
                prep_cmd.append('--visible')
            elif step.get('mode', '').startswith('multipull_'):
                prep_cmd.append('--capture-native-frames')
            prep_out = _run_tool(prep_cmd)
            if prep_out.returncode != 0:
                raise ReleaseGateError(
                    f"prepare failed for step {step['name']} (rc={prep_out.returncode}):\n{prep_out.stderr}\n{prep_out.stdout}"
                )
            run_meta = json.loads((run_dir / 'run.json').read_text(encoding='utf-8-sig'))
            run_id = str(run_meta['run_id'])

            if manage_backend:
                want_restart = (
                    backend_proc is None
                    or backend_proc.poll() is not None
                    or step['phase'] in ('mission', 'pvp')
                    or backend_phase != step['phase']
                )
                if want_restart:
                    if backend_proc is not None:
                        _stop_backend(args.backend_work, backend_proc)
                        backend_proc = None
                    serve_cmd = [
                        sys.executable, str(REPO / 'tools' / 'game_test_backend.py'), 'serve',
                        '--work', str(args.backend_work),
                        '--client-run', str(run_dir),
                        '--stage', str(args.server_stage),
                        '--startup-xml', str(args.startup_xml),
                        '--host-pilot-id', str(args.host_pilot_id),
                        '--lifetime', str(args.backend_lifetime),
                        '--startup-timeout', str(args.backend_startup_timeout),
                    ]
                    serve_log = receipts_dir / f"{step['name']}-backend.log"
                    log_fh = serve_log.open('w', encoding='utf-8')
                    backend_proc = subprocess.Popen(
                        serve_cmd, cwd=str(REPO), stdout=log_fh, stderr=subprocess.STDOUT, text=True
                    )
                    log_fh.close()
                    _wait_backend_phase(args.backend_work, ('ready',), backend_proc, float(args.backend_startup_timeout) + 60.0)
                    backend_phase = step['phase']

            run_cmd = [
                sys.executable, str(REPO / 'tools' / 'game_test.py'), 'run',
                '--run-dir', str(run_dir),
                '--timeout', str(step['timeout']),
            ]
            run_out = _run_tool(run_cmd)
            step_dir = receipts_dir / step['name']
            step_dir.mkdir(parents=True, exist_ok=True)
            report_src = run_dir / 'receipts' / 'report.json'
            junit_src = run_dir / 'receipts' / 'junit.xml'
            if report_src.is_file():
                shutil.copy2(report_src, step_dir / 'report.json')
            if junit_src.is_file():
                shutil.copy2(junit_src, step_dir / 'junit.xml')
            (step_dir / 'stdout.log').write_text(run_out.stdout, encoding='utf-8')
            (step_dir / 'stderr.log').write_text(run_out.stderr, encoding='utf-8')
            if run_out.returncode != 0:
                raise ReleaseGateError(
                    f"run failed for step {step['name']} (rc={run_out.returncode}):\n{run_out.stderr}\n{run_out.stdout}"
                )

            report = _validate_client_report(step_dir / 'report.json')
            if '--capture-native-frames' in prep_cmd:
                visual = run_dir / 'client' / 'sdgo' / 'gametest'
                for frame in ('purchase', 'confirm', 'results', 'closed'):
                    picture = visual / f'capsule-{frame}.bmp'
                    if not picture.is_file() or picture.stat().st_size < 54:
                        raise ReleaseGateError(f"{step['name']}: missing native frame {frame}")
                    shutil.copy2(picture, step_dir / picture.name)
            server_matches: list[dict] = []
            if manage_backend and step['phase'] in ('mission', 'pvp'):
                server_matches = _collect_server_results(args.backend_work, run_id)
                for idx_srv, srv in enumerate(server_matches):
                    shutil.copy2(Path(srv['_path']), step_dir / f'server-observer-result-{idx_srv}.json')
                if step.get('require_server_report'):
                    _validate_server_observers(step['name'], server_matches)

            results.append({
                'name': step['name'],
                'kind': step['kind'],
                'run_id': run_id,
                'status': 'pass',
                'cases': sorted(report['layers']['native']['cases'].keys()),
                'report': str(step_dir / 'report.json'),
                'junit': str(step_dir / 'junit.xml'),
                'server_results': [{'suite': s.get('suite'), 'status': s.get('status')} for s in server_matches],
                'elapsed_s': round(time.monotonic() - step_started, 3),
            })
    finally:
        if manage_backend:
            _stop_backend(args.backend_work, backend_proc)

    summary = {
        'schema': 1,
        'status': 'pass',
        'run_dir': str(run_dir),
        'step_count': len(results),
        'elapsed_s': round(time.monotonic() - started_at, 3),
        'steps': results,
    }
    (summary_dir / 'release-gate-summary.json').write_text(
        json.dumps(summary, indent=2, sort_keys=True), encoding='utf-8'
    )
    return summary


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--gate-config', type=Path, required=True)
    parser.add_argument('--client-template', type=Path, required=True)
    parser.add_argument('--stage', type=Path, required=True)
    parser.add_argument('--run-dir', type=Path, required=True)
    parser.add_argument('--summary-dir', type=Path, default=None)
    parser.add_argument('--account-profile', type=Path, required=True)
    parser.add_argument('--target-host', required=True)
    parser.add_argument('--login-port', type=int, default=5001)
    parser.add_argument('--play-unit-uid', type=int, default=None)
    parser.add_argument('--visible', action='store_true')
    parser.add_argument('--backend-work', type=Path, default=None)
    parser.add_argument('--server-stage', type=Path, default=None)
    parser.add_argument('--startup-xml', type=Path, default=None)
    parser.add_argument('--host-pilot-id', type=int, default=None)
    parser.add_argument('--backend-lifetime', type=int, default=3600)
    parser.add_argument('--backend-startup-timeout', type=int, default=240)
    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    try:
        summary = run_gate(args)
        print(json.dumps(summary, indent=2, sort_keys=True))
        return 0
    except ReleaseGateError as error:
        print(f'game_test_release_gate: {error}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
