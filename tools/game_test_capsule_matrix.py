"""Sealed inputs for capsule machine draw matrix GameTest cases."""
from __future__ import annotations

import configparser
import hashlib
import ipaddress
import json
from pathlib import Path
import re

INPUT = 'inputs/capsule-draw.ini'
INPUT_RELATIVE = 'sdgo/gametest/' + INPUT
MODES = (
    'fixed',
    'coin',
    'custom',
    'activity',
    'multipull_fixed',
    'multipull_coin',
    'multipull_activity',
)
COIN_MODES = ('coin', 'multipull_coin')
ALLOWED_KEYS = frozenset({'schema', 'mode', 'machine_id', 'coin_machine_id', 'expected_price', 'exercise', 'expected_count', 'expected_repeat_count'})
FORBIDDEN_PLAN_KEYS = (
    'collection_draw',
    'bootstrap_only',
    'battleship_only',
    'gift_requests_only',
    'deck_only',
    'friends_only',
    'room_titles_only',
    'mission_mode',
    'page_group',
    'shop_purchase',
    'shop_visual_only',
    'oc_panel',
    'oc_allocate',
    'unit_scenario',
    'mission_campaign',
    'operator_flow',
    'fps_cap',
)


def load(path: Path) -> dict:
    resolved = path.expanduser().resolve()
    if not resolved.is_file() or resolved.stat().st_size > 16384:
        raise ValueError('capsule draw specification must be a bounded JSON file')
    value = json.loads(resolved.read_text(encoding='utf-8-sig'))
    return _canonical_spec(value)


def _canonical_spec(value: dict) -> dict:
    if not isinstance(value, dict) or set(value) - ALLOWED_KEYS:
        raise ValueError('invalid capsule draw specification fields')
    if type(value.get('schema')) is not int or value['schema'] != 1:
        raise ValueError('unsupported capsule draw schema')
    mode = value.get('mode')
    if mode not in MODES:
        raise ValueError('unsupported capsule draw mode')
    machine_id = value.get('machine_id')
    if type(machine_id) is not int or not 1 <= machine_id <= 0x7FFFFFFF:
        raise ValueError('capsule draw machine_id must be a positive 32-bit integer')
    result: dict = {
        'schema': 1,
        'mode': mode,
        'machine_id': machine_id,
    }
    if mode in COIN_MODES:
        coin_id = value.get('coin_machine_id')
        if type(coin_id) is not int or not 1 <= coin_id <= 0x7FFFFFFF:
            raise ValueError('coin capsule draw requires a positive 32-bit coin_machine_id')
        result['coin_machine_id'] = coin_id
    elif 'coin_machine_id' in value and value['coin_machine_id'] is not None:
        raise ValueError('coin_machine_id is only allowed for coin or multipull_coin modes')
    expected_price = value.get('expected_price', 0)
    if type(expected_price) is not int or not 0 <= expected_price <= 0x7FFFFFFF:
        raise ValueError('capsule draw expected_price must be a non-negative 32-bit integer')
    if 'exercise' in value:
        if not mode.startswith('multipull_') or value['exercise'] not in ('repeat', 'blocked', 'preview'):
            raise ValueError('only multipull supports repeat, blocked or preview exercises')
        result['exercise'] = value['exercise']
    if 'expected_count' in value:
        if not mode.startswith('multipull_') or type(value['expected_count']) is not int or not 1 <= value['expected_count'] <= 10:
            raise ValueError('expected_count requires a multipull of 1 to 10')
        result['expected_count'] = value['expected_count']
    if 'expected_repeat_count' in value:
        count = value['expected_repeat_count']
        if result.get('exercise') != 'repeat' or type(count) is not int or not 1 <= count <= 10:
            raise ValueError('expected_repeat_count requires a repeat of 1 to 10')
        result['expected_repeat_count'] = count
    result['expected_price'] = expected_price
    return result


def validate(value: dict, plan: dict) -> dict:
    canonical = _canonical_spec(value)
    if not plan.get('pages_only') or plan.get('network_policy') != 'direct':
        raise ValueError('capsule draw requires --pages-only and --network-policy direct')
    host = plan.get('target_host', '')
    try:
        if not ipaddress.IPv4Address(host).is_loopback:
            raise ValueError('capsule draw requires a loopback target endpoint')
    except ipaddress.AddressValueError as error:
        raise ValueError('capsule draw requires a loopback target endpoint') from error
    if plan.get('retry_count') != 1 or plan.get('expect_first_fail') is not False:
        raise ValueError('capsule draw requires an existing account with one login attempt')
    if any(plan.get(k) for k in FORBIDDEN_PLAN_KEYS) or any(
        k.startswith(('shop_', 'operator_', 'mission_')) for k in plan
    ):
        raise ValueError('capsule draw cannot be combined with other specialized GameTest scopes')
    return canonical


def encoded(value: dict) -> bytes:
    canonical = _canonical_spec(value)
    lines = [
        '[capsule]',
        'schema=1',
        f"mode={canonical['mode']}",
        f"machine_id={canonical['machine_id']}",
        f"coin_machine_id={canonical.get('coin_machine_id', 0)}",
        f"expected_price={canonical['expected_price']}",
        '',
    ]
    if 'expected_count' in canonical:
        lines.insert(-1, 'expected_count=' + str(canonical['expected_count']))
    if 'expected_repeat_count' in canonical:
        lines.insert(-1, 'expected_repeat_count=' + str(canonical['expected_repeat_count']))
    if 'exercise' in canonical:
        lines.insert(-1, 'exercise=' + canonical['exercise'])
    return '\n'.join(lines).encode('utf-8')


def digest(value: dict) -> str:
    return hashlib.sha256(encoded(value)).hexdigest()


def cases(value: dict) -> tuple[str, ...]:
    canonical = _canonical_spec(value)
    return (f"pages.capsule.draw.{canonical['mode']}",)


def run_fields(value: dict, plan: dict) -> dict[str, str]:
    canonical = validate(value, plan)
    return {'capsule_draw_sha256': digest(canonical)}


def install(client_root: Path, value: dict, atomic_write) -> str:
    root = client_root.resolve()
    target = (root / INPUT_RELATIVE).resolve()
    try:
        target.relative_to(root)
    except ValueError as error:
        raise ValueError('capsule draw input escapes the isolated client') from error
    lexical = root / INPUT_RELATIVE
    if lexical.is_symlink() or lexical.exists():
        raise ValueError('fresh isolated client already contains capsule draw inputs')
    target.parent.mkdir(parents=True, exist_ok=True)
    payload = encoded(value)
    atomic_write(target, payload.decode('utf-8'))
    sha = hashlib.sha256(target.read_bytes()).hexdigest()
    expected = digest(value)
    if sha != expected:
        raise ValueError('capsule draw input hash mismatch after copy')
    return sha


def _check_safe_file(root: Path, relative: str) -> Path:
    resolved_root = root.resolve()
    lexical = resolved_root / relative
    resolved = lexical.resolve()
    try:
        resolved.relative_to(resolved_root)
    except ValueError as error:
        raise ValueError('capsule draw input escapes the copied client') from error
    parents: list[Path] = []
    cur = lexical.parent
    while cur != resolved_root and cur != cur.parent:
        parents.append(cur)
        cur = cur.parent
    if (
        lexical.is_symlink()
        or any(
            parent.is_symlink() or (hasattr(parent, 'is_junction') and parent.is_junction())
            for parent in parents
        )
        or not resolved.is_file()
        or resolved.stat().st_nlink != 1
    ):
        raise ValueError('capsule draw input must be a regular private file inside the copied client')
    return resolved


def parse_ini(path: Path) -> dict:
    parser = configparser.ConfigParser(interpolation=None, strict=True)
    parser.read_string(path.read_text(encoding='utf-8'))
    if parser.defaults() or list(parser.sections()) != ['capsule']:
        raise ValueError('invalid capsule draw INI sections')
    sec = parser['capsule']
    expected_keys = {'schema', 'mode', 'machine_id', 'coin_machine_id', 'expected_price'}
    if 'expected_count' in sec:
        expected_keys.add('expected_count')
    if 'expected_repeat_count' in sec:
        expected_keys.add('expected_repeat_count')
    if 'exercise' in sec:
        expected_keys.add('exercise')
    if set(sec) != expected_keys:
        raise ValueError('invalid capsule draw INI keys')
    raw = {
        'schema': int(sec['schema']),
        'mode': sec['mode'],
        'machine_id': int(sec['machine_id']),
        'expected_price': int(sec['expected_price']),
    }
    if 'expected_count' in sec:
        raw['expected_count'] = int(sec['expected_count'])
    if 'expected_repeat_count' in sec:
        raw['expected_repeat_count'] = int(sec['expected_repeat_count'])
    if 'exercise' in sec:
        raw['exercise'] = sec['exercise']
    coin_id = int(sec['coin_machine_id'])
    if coin_id:
        raw['coin_machine_id'] = coin_id
    return _canonical_spec(raw)


def read(root: Path, run: dict, plan: dict) -> dict | None:
    resolved_root = root.resolve()
    has_key = 'capsule_draw_sha256' in run
    lexical = resolved_root / INPUT_RELATIVE
    if not has_key:
        if lexical.exists() or lexical.is_symlink():
            raise ValueError('capsule draw INI is present without run.ini seal')
        return None
    sha = run['capsule_draw_sha256']
    if not re.fullmatch(r'[0-9a-f]{64}', sha):
        raise ValueError('invalid capsule_draw_sha256 in run.ini')
    target = _check_safe_file(resolved_root, INPUT_RELATIVE)
    actual = hashlib.sha256(target.read_bytes()).hexdigest()
    if actual != sha:
        raise ValueError('capsule draw INI hash disagrees with run.ini')
    spec = parse_ini(target)
    canonical = validate(spec, plan)
    if digest(canonical) != sha:
        raise ValueError('capsule draw INI digest mismatch')
    return {'capsule_draw': canonical, 'capsule_draw_sha256': sha}
