"""Build a local-only scene lighting index from the installed terrain definitions."""
from __future__ import annotations

import hashlib
import math
import stat
from pathlib import Path
import struct

from . import storage, environment_rules as env

MAGIC = b'SDGOENV6'
INDEX_REVISION = 6
MAX_SCENES = 1024
MAX_LIGHTS = 1024
MAX_PLANES = 512


def _emitting_parts(model):
    """Find compact emissive surfaces in stationary, flattened map props."""
    from owner.maps import mod_format as mdl
    if model.is_skinned or model.animations:
        return
    for node in model.nodes:
        if not node.mesh or node.world_tm != mdl.IDENTITY or not node.mesh.groups:
            continue
        # The import compiler emits one material per mesh. A mixed-material
        # bounding box could place the light in the middle of a whole building.
        materials = {group.material for group in node.mesh.groups}
        if len(materials) != 1:
            continue
        key = next(iter(materials))
        if not 0 <= key < len(model.materials):
            continue
        colour = model.materials[key].emissive[:3]
        if not all(math.isfinite(v) and v >= 0. for v in colour) or max(colour) < .1:
            continue
        bounds = tuple(zip(node.bbox_min, node.bbox_max))
        if not all(math.isfinite(a+b) and a <= b for a,b in bounds):
            continue
        yield tuple((a+b)*.5 for a,b in bounds), tuple(b-a for a,b in bounds), colour


def _prop_lights(terrain, read_parts, registered):
    # Estimate diffuse spill from visible emitter size. This is separate
    # from the author's baked ground-light radius, which only the source
    # package has. Native point lights always take priority.
    found = []
    limit = min(256, MAX_LIGHTS - len(registered))
    if limit <= 0:
        return found
    for prop in terrain.static_blocks:
        pose = prop.transform
        if prop.path or pose.up[1] < .999 or abs(pose.forward[1]) > .001:
            continue
        dx, _, dz = pose.forward
        if abs(math.hypot(dx,dz)-1.) > .001:
            continue
        for centre, dimensions, colour in read_parts(prop.model_name):
            width = max(abs(k*v) for k,v in zip(pose.scale, dimensions))
            if not .25 <= width <= 64:
                continue
            x,y,z = (v*k for v,k in zip(centre, pose.scale))
            a,b,c = pose.position
            point = (a+x*dz-z*dx, b+y, c-x*dx-z*dz)
            if not all(math.isfinite(v) for v in point):
                continue
            if any(math.dist(light[:3], point) < 30 for light in registered):
                continue
            # Lens, filament and decorative rings frequently share one bulb.
            # Keep the broadest part of a fixture, independent of node order.
            radius = min(450., max(36., 60.*width))
            candidate = (*point, radius, *(min(v, 1.)*.88 for v in colour), 1.)
            duplicate = next((i for i, old in enumerate(found) if math.dist(old[:3], point) < 30), None)
            if duplicate is not None:
                if radius > found[duplicate][3]:
                    found[duplicate] = candidate
            elif len(found) < limit:
                found.append(candidate)
            if len(found) >= limit:
                return found
    return found


def _properties(t, read_parts=None):
    w, h = t.sections_x*t.tiles_x, t.sections_z*t.tiles_z
    if not (1 <= w <= 4096 and 1 <= h <= 4096 and len(t.heights) == (w+1)*(h+1)):
        raise ValueError('invalid terrain dimensions')
    # Samples distinguish similarly lit maps. Do not write height grids, meshes or textures.
    probes = [t.heights[(j*h//8)*(w+1)+i*w//8] for j in range(1, 8, 2) for i in range(1, 8, 2)]
    water = []
    for plane in t.waters:
        pose = plane.transform
        if abs(pose.up[1]) < .96:
            continue
        x, y, z = pose.position
        dx, _, dz = pose.forward
        sx, _, sz = pose.scale
        size = math.hypot(dx, dz)
        if size > 1e-5 and 0 < abs(sx) <= 1e6 and 0 < abs(sz) <= 1e6:
            water.append((x, y, z, abs(sx)/2, abs(sz)/2, dx/size, dz/size))
    lights = [(*m.position, m.range, *m.diffuse[:3], 1.) for m in t.dynamic_lights
              if m.type == 1 and .1 < m.range <= 1e6 and any(c > 0. for c in m.diffuse[:3])]
    if read_parts:
        lights.extend(_prop_lights(t, read_parts, lights))
    if len(lights) > MAX_LIGHTS or len(water) > MAX_PLANES:
        raise ValueError('oversize environment record')
    weather = (t.props.weather_effect or b'').decode('utf-16-le').split('\0')[0].lower()
    # Numeric references identify native weather systems, never package their assets.
    weather_id = {'fxrs\\0092.zfx': 4, 'fxrs\\0368.zfx': 6, 'fxrs\\0507.zfx': 7}.get(weather, 0)
    if t.props.terrain_render:
        weather_id |= 0x100
    flags = 0
    if t.attributes:
        nx, nz = round(w*t.scale[0]/32), round(h*t.scale[2]/32)
        if nx*nz == len(t.attributes):
            flags = sum(t.attributes[(j*nz//16)*nx+i*nx//16] for j in range(1,16,2) for i in range(1,16,2)) & 0xffffffff
    scene = (*t.scale[::2], *t.light_vector, *probes)
    if not all(math.isfinite(v) for group in [scene, *lights, *water] for v in group):
        raise ValueError('non-finite terrain lighting')
    return (struct.pack('<8I21f', w, h, t.fog_color, t.light_diffuse, flags, weather_id, len(lights), len(water), *scene)
            + b''.join(struct.pack('<8f', *row) for row in lights)
            + b''.join(struct.pack('<7f', *row) for row in water))


def build(client: Path, *, catalogue=None, legacy_only=False):
    from owner.collection_capsule.client import ArchiveReader
    from owner.maps import trn_format
    from owner.native_archive import OverlayReader
    from contextlib import ExitStack
    with ExitStack() as stack:
        base = ArchiveReader(client/'GPackData.zdx', client/'GPackData.zpk', loose_root=client)
        from owner.units.assets import Baseline
        # Referenced terrains take priority over unused prototypes with
        # identical height/lighting but unrelated prop and lamp placement.
        records = Baseline(client)._records('gdrs/0254.gdt', 844)
        lookup=env.labels(records)
        imported=env.imported(client)
        shared,player=env.documents(client) if not legacy_only else (env.policy({}),env.policy({}))
        legacy={}
        mod=client/'sdgo/mods/native_display/mod.ini'
        if mod.is_file():
            cfg=storage.ini_values(mod.read_bytes())
            for field,source,values in [('hour','TimeOfDay',env.HOURS),('weather','Weather',env.WEATHERS)]:
                value=cfg.get('settings',source,fallback='auto')
                if value!='auto' and value in values:legacy[field]=value
        active = {raw[0xd1:0x135].decode('utf-16-le').split(chr(0))[0].replace(chr(92), '/').lower()
                  for raw in records.values()}
        resources = {name: base for name in active if name.startswith('trns/') and name.endswith('.trn') and base.has(name)}
        maps = None
        folder = client/'sdgo/mods/map_catalog'
        if (folder/'resources.zdx').is_file() and (folder/'resource-overlay.ini').is_file():
            cfg = storage.ini_values((folder/'resource-overlay.ini').read_bytes())['runtime']
            maps = stack.enter_context(OverlayReader((folder/'resources.zdx').read_bytes(),
                                                     folder/'resources.zpk', cfg.getint('parts', 1),
                                                     cfg.getint('part_chunks', 0)))
            resources.update((name, maps) for name in maps.names() if name.startswith('trns/') and name.endswith('.trn'))
        if len(resources) > MAX_SCENES:
            raise ValueError('oversize terrain list')
        rows, errors = [], []
        from owner.maps import mod_format as mdl
        parts = {}

        def read_parts(name):
            path = name.replace(chr(92), '/').lower()
            if (maps and path not in parts and len(parts) < 4096 and path.startswith('mdrs/')
                    and path.endswith('.mod') and maps.has(path)):
                try:
                    model = mdl.parse(maps.read(path))
                    parts[path] = list(_emitting_parts(model))
                except (ValueError, OSError, UnicodeError, struct.error, OverflowError) as exc:
                    parts[path] = []
                    errors.append({'model': path, 'reason': type(exc).__name__})
            return parts.get(path, ())


        identities={}
        for name, archive in sorted(resources.items()):
            try:
                terrain=trn_format.parse(archive.read(name))
                info=env.metadata(name,terrain,lookup,imported)
                resolved,image=env.resolve(info['key'],info['kind'],info['author'],shared,player,legacy)
                raw=_properties(terrain,read_parts if archive is not base else None)
                # Native aliases can share the exact same terrain, lights
                # and probes. Expose one control for these indistinguishable
                # variants instead of silently selecting the last override.
                signature=hashlib.sha256(raw).digest()
                previous=identities.get(signature)
                if previous is not None:
                    previous['aliases']=sorted(set(previous['aliases']+info['aliases']))
                    previous.setdefault('variants',[]).append(info['name'])
                    continue
                identities[signature]=info
                rows.append(raw if legacy_only else raw+env.encode(info,resolved,image))
                if catalogue is not None:
                    catalogue.append(info)
            except (ValueError, OSError, UnicodeError, struct.error, OverflowError) as exc:
                errors.append({'terrain': name, 'reason': type(exc).__name__})
    return (b'SDGOENV5' if legacy_only else MAGIC) + struct.pack('<I', len(rows)) + b''.join(rows), errors


def prepare(client: Path, *, force=False, inspect=False):
    """Refresh before launch, once per installed pack revision. Fail back to native scene inputs."""
    directory = client/'sdgo/local-state/lighting'
    record = directory/'index.json'
    target = directory/'environment.bin'
    try:
        for path in (client/'sdgo', directory.parent, directory, record, target):
            try:
                info = path.lstat()
            except FileNotFoundError:
                continue
            if stat.S_ISLNK(info.st_mode) or getattr(info, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
                return
        if not directory.resolve().is_relative_to(client.resolve()):
            return
        cfg = env.checked(client,'sdgo/mods/native_display/mod.ini')
        legacy_only=False
        if cfg.is_file():
            ini = storage.ini_values(cfg.read_bytes())
            legacy_only = bool(ini.get('mod','version',fallback='')) and ini.get('mod','environment_api',fallback='')!='1'
        if not force and not inspect:
            if not cfg.is_file():
                return
            if not ini.getboolean('mod', 'enabled', fallback=False) or ini.get('settings', 'Lighting', fallback='off').lower() == 'off':
                return
    except Exception as error:
        return {'build_error': type(error).__name__}
    try:
        entries = [client/'GPackData.zdx', client/'GPackData.zpk', client/'gdrs/0254.gdt']
        entries.extend(sorted(client.glob('GPackData*.zpk*')))
        mod = client/'sdgo/mods/map_catalog'
        entries.extend(env.checked(client,folder+'/'+name) for folder in [env.LOCAL,env.SHARED]
                       for name in ['environment.json','sky.png'])
        entries.extend([cfg,mod/'definitions.json',mod/'catalog.bin'])
        entries.extend([mod/'resources.zdx', mod/'resource-overlay.ini', *sorted(mod.glob('resources.zpk*'))])
        entries.extend(sorted((client/'trns').glob('*.trn')))
        stamp = [[p.relative_to(client).as_posix(), p.stat().st_size, p.stat().st_mtime_ns]
                 for p in entries if p.is_file()]
        magic=b'SDGOENV5' if legacy_only else MAGIC
        try:
            state = storage.read_json(record, {}) if record.is_file() and record.stat().st_size <= 2*1024**2 else {}
        except (ValueError, UnicodeError):
            state = {}
        if (not force and isinstance(state, dict) and state.get('format') == magic.decode() and
                state.get('revision') == INDEX_REVISION and
                state.get('inputs') == stamp and target.is_file() and target.stat().st_size <= 16*1024**2 and
                hashlib.sha256(target.read_bytes()).hexdigest() == state.get('sha256')):
            return state
        catalogue=[]
        raw, errors = build(client,catalogue=catalogue,legacy_only=legacy_only)
        result = {'format': magic.decode(), 'revision': INDEX_REVISION, 'inputs': stamp, 'sha256': hashlib.sha256(raw).hexdigest(),
                  'scenes': struct.unpack_from('<I',raw,8)[0], 'errors': errors, 'catalogue':catalogue}
        storage.atomic(target, raw)
        storage.atomic(record, storage.json_bytes(result))
        return result
    except Exception as error:
        # A cache problem must never block a launch or serve another map's old lighting.
        try:
            storage.atomic(target, MAGIC + bytes(4))
            storage.atomic(record, storage.json_bytes({'build_error': type(error).__name__}))
        except OSError:
            pass
        return {'build_error': type(error).__name__}
