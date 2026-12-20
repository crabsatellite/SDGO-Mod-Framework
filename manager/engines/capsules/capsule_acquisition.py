"""Build encyclopedia acquisition hints from the published capsule catalog."""
from __future__ import annotations

from collections import defaultdict
import hashlib
from pathlib import Path
import struct

FILE = 'capsule-acquisition.bin'
MARKER = b'SDGO_CAPSULE_ACQUISITION_V1'
MAGIC = b'SDGOCAS1'
MAX_UNITS = 20000
MAX_TEXT_CHARACTERS = 2048
LABELS = {'activity': '活动扭蛋机', 'fixed': '普通扭蛋机',
          'coin': '代币扭蛋机', 'custom': '自定义扭蛋机'}


def _read_catalog_items(path):
    if path.stat().st_size > 65 * 1024 * 1024:
        raise ValueError('Imported unit catalog exceeds the protocol limit')
    raw = path.read_bytes()
    if len(raw) < 32 or raw[:8] != b'SDGOUN1\0':
        raise ValueError('Imported unit catalog header is invalid')
    count = struct.unpack_from('<I', raw, 16)[0]
    if not 0 < count <= 8192:
        raise ValueError('Imported unit catalog record count is invalid')
    cursor = 32
    records, items = [], []
    for _ in range(count):
        if len(raw) - cursor < 24:
            raise ValueError('Imported unit catalog record header is truncated')
        kind, identity, size, *_ = struct.unpack_from('<6I', raw, cursor)
        cursor += 24
        if size > len(raw) - cursor:
            raise ValueError('Imported unit catalog record is truncated')
        record = raw[cursor:cursor + size]
        cursor += size
        records.append((kind, identity, record))
        if kind == 34:
            items.append(record)
    from owner.units.compiler import native_catalog
    if cursor != len(raw) or native_catalog(records) != raw:
        raise ValueError('Imported unit catalog checksum or layout is invalid')
    return items, hashlib.sha256(raw).hexdigest()


def imported_catalog_digest(client):
    """Digest over installed primary and preset unit catalogs."""
    root = Path(client) / 'sdgo/mods/unit_catalog'
    parts = [p for p in (root / 'catalog.bin', root / 'presets/catalog.bin') if p.is_file()]
    if not parts:
        return None
    digests = [hashlib.sha256(p.read_bytes()).hexdigest() for p in parts]
    if len(digests) == 1:
        return digests[0]
    return hashlib.sha256(':'.join(digests).encode('ascii')).hexdigest()


def imported_item_rows(client):
    """Read the existing protocol catalogs; imported rewards need not be in GDT 0031."""
    root = Path(client) / 'sdgo/mods/unit_catalog'
    items, digests = [], []
    for path in (root / 'catalog.bin', root / 'presets/catalog.bin'):
        if not path.is_file():
            continue
        part_items, part_sha = _read_catalog_items(path)
        items.extend(part_items)
        digests.append(part_sha)
    if not digests:
        return [], None
    combined = digests[0] if len(digests) == 1 else hashlib.sha256(':'.join(digests).encode('ascii')).hexdigest()
    return items, combined


def display_number(machine_id, kind):
    """Native ordinary/activity IDs encode their visible number as N*100+1."""
    if type(machine_id) is not int or machine_id <= 0:
        return None
    if kind == 'custom':
        return machine_id
    if machine_id % 100 == 1 and (kind != 'activity' or 1 <= machine_id // 100 <= 9899):
        return machine_id // 100
    return None


def ordinary_activity_display_numbers(activity_rows):
    """Map compiled enabled ordinary activity machines to consecutive 1..N."""
    numbers = {}
    ordinal = 0
    for row in activity_rows or ():
        if len(row) != 179:
            raise ValueError('Activity catalog hints require native 179-byte rows')
        if row[4] != 0:
            continue
        mid = struct.unpack_from('<I', row, 5)[0]
        if display_number(mid, 'activity') is None:
            continue
        ordinal += 1
        numbers[mid] = ordinal
    return numbers


def _ranges(numbers):
    numbers = sorted(set(numbers))
    ranges = []
    for number in numbers:
        if ranges and number == ranges[-1][1] + 1:
            ranges[-1][1] = number
        else:
            ranges.append([number, number])
    return '、'.join(str(first) if first == last else f'{first}–{last}'
                    for first, last in ranges)


def _characters(text):
    return len(text.encode('utf-16-le')) // 2


def _source_text(values):
    parts = []
    for kind in LABELS:
        rows = [row for row in values if row['kind'] == kind]
        numbers = [row['display_number'] for row in rows if row['display_number'] is not None]
        if numbers:
            parts.append(LABELS[kind] + _ranges(numbers) + '号')
        parts.extend(LABELS[kind] + '：' + row['name']
                     for row in rows if row['display_number'] is None)
    first = next(row for kind in LABELS for row in values if row['kind'] == kind)
    brief = LABELS[first['kind']] + (str(first['display_number']) + '号'
            if first['display_number'] is not None else '：' + first['name'])
    return '；'.join(parts), brief


def encode(catalog, item_rows, *, activity_rows=None):
    """Use active pools, including every unit reward, without reading player state."""
    activity_numbers = (ordinary_activity_display_numbers(activity_rows)
                        if activity_rows is not None else None)
    categories = {}
    for row in item_rows:
        if len(row) != 614:
            raise ValueError('Acquisition hints require native 614-byte item records')
        category = struct.unpack_from('<I', row)[0]
        unit = struct.unpack_from('<I', row, 105)[0]
        if row[4] == 0 and category // 100000 == 11 and 0 < unit <= 9999999:
            if category in categories and categories[category] != unit:
                raise ValueError('A unit reward category has conflicting references')
            categories[category] = unit
    sources = defaultdict(dict)
    previews = []

    def preview(machine, kind, rewards):
        # Count sequence entries, including non-unit items in the denominator.
        # Custom-machine odds depend on choices and mileage, never infer them.
        counts = defaultdict(int)
        total = 0
        for uid, count in rewards:
            if type(count) is int and count > 0:
                total += count
                if uid:
                    counts[uid] += count
        if not counts:
            return
        mid = machine['id']
        number = (activity_numbers.get(mid) if kind == 'activity' and activity_numbers is not None
                  else display_number(mid, kind))
        previews.append({'kind': kind, 'machine_id': mid, 'display_number': number,
                         'name': str(machine.get('name', '')).strip(),
                         'total': total if kind != 'custom' else None,
                         'units': [{'unit_id': uid, 'count': n if kind != 'custom' else None}
                                   for uid, n in counts.items()]})

    for machine in catalog.get('fixed_machines', []):
        if machine.get('enabled') and not machine.get('retired'):
            preview(machine, 'fixed', ((s['unit_id'], s['weight']) for s in machine['slots']))

    def add(unit, kind, machine):
        if type(unit) is not int or not 0 < unit <= 9999999:
            raise ValueError('Capsule acquisition unit identity is invalid')
        mid = machine['id']
        number = (activity_numbers.get(mid) if kind == 'activity' and activity_numbers is not None
                  else display_number(mid, kind))
        name = str(machine.get('name', '')).strip()
        # Pinned/legacy IDs are identities, never player-facing machine numbers.
        if number is None and not name:
            return
        sources[unit][kind, mid] = {'kind': kind, 'machine_id': mid,
            'display_number': number, 'name': name}

    # The native panel already derives numbered ordinary-machine sources from
    # its native tables. Its custom-machine label is generic, so publish custom
    # identities here as the actual player-visible machine numbers.
    # +214 is its event-source section: supplement activities there rather than
    # duplicating ordinary sources as events.
    # Drafts are deliberately absent: only applied activity declarations belong
    # to the capsule publication, and the full pool can contain several units.
    for machine in catalog.get('activity_machines', []):
        if machine.get('retired', False) or machine.get('enabled') is False:
            continue
        preview(machine, 'activity', ((categories.get(r['category_id']), r.get('entries', 0))
                                      for r in machine['pool'] if r.get('amount', 0) > 0))
        for reward in machine['pool']:
            if reward.get('entries', 0) > 0 and reward.get('amount', 0) > 0:
                unit = categories.get(reward['category_id'])
                if unit is not None:
                    add(unit, 'activity', machine)
    for machine in catalog.get('custom_machines', []):
        if machine.get('retired', False) or machine.get('enabled') is False:
            continue
        preview(machine, 'custom', ((c.get('unit_id'), c.get('basic_weight', 0))
                                    for c in machine.get('candidates', [])))
        for candidate in machine.get('candidates', []):
            if candidate.get('basic_weight', 0) > 0:
                add(candidate.get('unit_id'), 'custom', machine)
    if len(sources) > MAX_UNITS:
        raise ValueError('Capsule acquisition hints exceed the unit limit')
    entries = []
    raw = bytearray(struct.pack('<8sII', MAGIC, 2, len(sources)))
    for unit, found in sorted(sources.items()):
        values = sorted(found.values(), key=lambda r: (list(LABELS).index(r['kind']), r['machine_id']))
        text, _ = _source_text(values)
        if _characters(text) > MAX_TEXT_CHARACTERS:
            raise ValueError('Capsule acquisition display text exceeds the protocol limit')
        # The record patch remains the activity-only compatibility path. The
        # native panel already contributes its generic custom label; concrete
        # custom numbers belong to the optional display consumer so they are
        # neither duplicated nor constrained by the 100-character GDT field.
        legacy_values = [row for row in values if row['kind'] == 'activity']
        if legacy_values:
            legacy_text, brief = _source_text(legacy_values)
            if _characters(brief) >= 100:
                raise ValueError('Capsule acquisition name exceeds the native text field')
            legacy = legacy_text if _characters(legacy_text) < 100 else brief
        else:
            legacy = brief = ''
        display = text.encode('utf-16-le')
        full, short = legacy.encode('utf-16-le'), brief.encode('utf-16-le')
        raw += struct.pack('<IIII', unit, len(display) // 2, len(full) // 2,
                           len(short) // 2) + display + full + short
        entries.append({'unit_id': unit, 'text': text, 'legacy_text': legacy, 'brief': brief,
                        'sources': sorted(values, key=lambda r: (r['kind'], r['machine_id']))})
    return bytes(raw), {'schema_version': 2, 'unit_count': len(entries), 'entries': entries, 'previews': previews,
                       'scope': 'completed-product capsule sources; existing sources and blueprint fields retained'}
