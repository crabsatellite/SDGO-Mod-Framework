"""Compile a validated map package into native client resources, a map table row and server rows.

Output of `compile_map` (nothing is written to disk here):

* ``resources``  overlay resources keyed by lower-case virtual path (``trns/m143.trn``, ``mdrs/m143o00.mod``,
  ``txrs/m143t00.txr``, ``sprs/m143p.spr`` ...). Every name starts with the map's resource prefix
  (``m<MapNo>``), which never matches a shipped (numeric) resource name.
* ``loose``      files placed next to the client (package BGM).
* ``rows``       native grid records ``(kind, id, bytes)``: one 844-byte map row (kind 0x0F).
* ``server``     rows for tbl_MapFile, tbl_MapData and tbl_MapItemPath.

``launch_pads`` (map package v3) become the client's native forced-move volumes in the terrain. Touching one
makes the client send its ordinary forced-move request; the Battle host relays the notification to every
client, which moves the unit along the volume's forward axis by ``speed`` per logic update for ``updates``
updates. No server row is needed.

`variant` selects which objects are placed: ``pvp`` (objects without ``only`` or ``only: pvp``) or
``mission`` (objects without ``only`` or ``only: mission``). A mission variant produces a separate map row
with the MissionMode flag, because the client never lists a mission row in PvP room lists.
"""
from __future__ import annotations

import hashlib
import json
import io
import math
import struct
from dataclasses import dataclass, field
from typing import Callable

from PIL import Image, ImageDraw, ImageFilter

from . import block as block_protocol, gltf, map_tag, mod_format, trn_format, txr_format
from .package import GRID, LAUNCH_PAD_SPEED, LaunchPad, Package, MapPackageError, PointLight, Spawn

MAP_KIND = 0x0F
MAP_ROW_BYTES = 0x34C
MAP_ROW_FIRST_ID = 100001
MAP_NO_LIMIT = 255
FIRST_IMPORTED_MAP_NO = 143
TEXTURE_LIMIT = 2048          # D3D9-safe maximum (txr_format.MAX_DIMENSION)
TEXTURE_FORMATS = ('PNG', 'JPEG')   # model and terrain colour textures
PREVIEW_SIZE = (120, 83)
CAMERA_FADE_MAX_SPAN = 3000.0  # models wider than 30 m (or walkable ground) do not fade when blocking the camera
RADAR_SIZE = 256
LIGHTMAP_SIZE = 512
NATIVE_PATH_CHARS = 31

# 14 flag bytes at +0x1FD in tbl_MapFile column order of the client row
FLAG_COLUMNS = ('NormalMode', 'DeathMatchMode', 'GridMatch', 'TagMatch', 'MissionMode', 'LeaderMatch', 'AiMatch',
                'AiBattleShipMatch', 'HotRandomMap', 'FastMatchRandom', 'Server_Training', 'Server_Beginner',
                'Server_Expert', 'Server_Clan')
MODE_COLUMNS = {'normal': 'NormalMode', 'deathmatch': 'DeathMatchMode', 'grid': 'GridMatch', 'tag': 'TagMatch',
                'captain': 'LeaderMatch', 'ai': 'AiMatch', 'ai_battleship': 'AiBattleShipMatch'}
SERVER_COLUMNS = {'training': 'Server_Training', 'beginner': 'Server_Beginner', 'expert': 'Server_Expert',
                  'clan': 'Server_Clan'}


class MapCompileError(ValueError):
    pass


# Native forced move: the movement state applies direction * speed each logic update while the force lasts and
# the movement surface damps it by 0.9; the terminal update damps the last step once more. Travel along the
# direction is therefore speed * (0.9 * updates + 0.81). Shipped terrains use 10..300 updates.
LAUNCH_DAMPING = 0.9
LAUNCH_UPDATES = (10, 300)
LAUNCH_PATH_SAMPLES = 32


@dataclass(frozen=True)
class LaunchMotion:
    direction: tuple[float, float, float]
    up: tuple[float, float, float]
    speed: float
    updates: int
    distance: float


def launch_travel(speed: float, updates: int) -> float:
    return speed * (LAUNCH_DAMPING * updates + LAUNCH_DAMPING * LAUNCH_DAMPING)


def launch_motion(pad: LaunchPad) -> LaunchMotion:
    """Native direction, speed and duration that carry a unit from the pad centre to its target."""
    delta = tuple(pad.target[k] - pad.position[k] for k in range(3))
    distance = math.sqrt(sum(c * c for c in delta))
    lo, hi = LAUNCH_PAD_SPEED
    step = LAUNCH_DAMPING * LAUNCH_DAMPING
    if not launch_travel(lo, LAUNCH_UPDATES[0]) <= distance <= launch_travel(hi, LAUNCH_UPDATES[1]):
        raise MapCompileError(f'传送距离 {distance:.0f} 超出原生范围 '
                              f'{launch_travel(lo, LAUNCH_UPDATES[0]):.0f}..{launch_travel(hi, LAUNCH_UPDATES[1]):.0f}')
    updates = round((distance / pad.speed - step) / LAUNCH_DAMPING)
    updates = min(max(updates, LAUNCH_UPDATES[0]), LAUNCH_UPDATES[1])
    speed = distance / (LAUNCH_DAMPING * updates + step)
    if speed > hi:
        updates = math.ceil((distance / hi - step) / LAUNCH_DAMPING)
    elif speed < lo:
        updates = math.floor((distance / lo - step) / LAUNCH_DAMPING)
    updates = min(max(updates, LAUNCH_UPDATES[0]), LAUNCH_UPDATES[1])
    speed = distance / (LAUNCH_DAMPING * updates + step)
    if not lo - 1e-6 <= speed <= hi + 1e-6:
        raise MapCompileError(f'传送距离 {distance:.0f} 无法换算为原生速度')
    direction = tuple(c / distance for c in delta)
    # the volume's up axis must be perpendicular to its forward (push) axis
    reference = (0.0, 1.0, 0.0) if abs(direction[1]) < 0.99 else (0.0, 0.0, 1.0)
    dot = sum(reference[k] * direction[k] for k in range(3))
    up = tuple(reference[k] - dot * direction[k] for k in range(3))
    length = math.sqrt(sum(c * c for c in up))
    return LaunchMotion(direction, tuple(c / length for c in up), speed, updates, distance)


@dataclass
class CompiledMap:
    map_no: int
    map_id: int
    variant: str
    prefix: str
    resources: dict[str, bytes] = field(default_factory=dict)
    loose: dict[str, bytes] = field(default_factory=dict)
    rows: list[tuple[int, int, bytes]] = field(default_factory=list)
    server: dict[str, list[dict]] = field(default_factory=dict)
    report: dict = field(default_factory=dict)


# --------------------------------------------------------------------------- helpers
def _native(path: str) -> str:
    """Virtual overlay name -> native backslash path with the shipped capitalisation of the folder."""
    folder, _, rest = path.partition('/')
    return {'trns': 'Trns', 'mdrs': 'mdrs', 'txrs': 'Txrs', 'sprs': 'sprs', 'bgm': 'BGM'}.get(folder, folder) + '\\' + rest


def _d3dcolor(rgb, alpha: int = 255) -> int:
    r, g, b = (max(0, min(255, int(round(c * 255)))) for c in rgb)
    return (alpha << 24) | (r << 16) | (g << 8) | b


def _png(image: Image.Image) -> bytes:
    out = io.BytesIO()
    image.save(out, format='PNG', optimize=False)
    return out.getvalue()


def _open(raw: bytes, what: str, formats: tuple[str, ...] = ('PNG',)) -> Image.Image:
    """Decode a package image. Colour textures may also be JPEG (`formats`); masks, heights and UI art stay PNG."""
    names = '/'.join(formats)
    try:
        image = Image.open(io.BytesIO(raw))
        image.load()
    except Exception as error:  # Pillow raises many types for bad input
        raise MapCompileError(f'{what} 不是有效的 {names}：{error}') from None
    if image.format not in formats:
        raise MapCompileError(f'{what} 必须是 {names}')
    return image


def _pow2(value: int) -> int:
    size = 1
    while size < value and size < TEXTURE_LIMIT:
        size *= 2
    return size


def _texture_txr(image: Image.Image) -> bytes:
    rgba = image.convert('RGBA')
    width, height = _pow2(rgba.width), _pow2(rgba.height)
    if (width, height) != rgba.size:
        rgba = rgba.resize((width, height), Image.LANCZOS)
    if width * height >= 256 * 256 and rgba.getchannel('A').getextrema() == (255, 255):
        # opaque: JPEG like the client's own opaque textures (several times smaller than PNG)
        return txr_format.build_jpeg_txr(width, height, rgba.tobytes())
    return txr_format.build_txr(width, height, rgba.tobytes())


def _layer_weights(coverage: list) -> list:
    """Layer masks are coverage (each layer is painted over the ones below it). The terrain renderer adds
    the layers weighted by their per-vertex alpha, and every shipped map keeps those weights summing to
    255 at each vertex; a larger sum brightens the ground past 1.0, which the HDR bloom then blows out.
    Returns per-layer weights (a constant 255 or bytes per vertex) that composite like the coverage stack."""
    count = len(coverage)
    if count == 1:
        return [255]
    vertices = GRID * GRID
    columns = [bytearray(vertices) for _ in range(count)]
    for v in range(vertices):
        remaining = 255
        for i in range(count - 1, 0, -1):
            amount = coverage[i][v] if coverage[i] is not None else 1.0
            weight = min(remaining, int(amount * remaining + 0.5))
            columns[i][v] = weight
            remaining -= weight
        columns[0][v] = remaining
    return [bytes(c) for c in columns]


def _grid_image(image: Image.Image, what: str) -> list[float]:
    """257x257 grayscale image -> row-major values in 0..1 (row 0 = north)."""
    if image.size != (GRID, GRID):
        raise MapCompileError(f'{what} 必须是 {GRID}x{GRID} 像素')
    if image.mode in ('I;16', 'I;16B', 'I;16L', 'I'):
        values = list(image.getdata())
        scale = 65535.0 if max(values, default=0) <= 65535 else float(max(values))
        return [v / scale for v in values]
    gray = image.convert('L')
    return [v / 255.0 for v in gray.getdata()]


def spr_bytes(texture: str, width: int, height: int, texture_size: tuple[int, int]) -> bytes:
    """176-byte SPR v10000 showing the top-left width x height pixels of `texture`."""
    tw, th = texture_size
    out = bytearray(176)
    struct.pack_into('<5I4f', out, 0, 10000, 1, 20, height, width, 0.0, 0.0, width / tw, height / th)
    encoded = texture.encode('utf-16-le')
    if len(encoded) >= 132:
        raise MapCompileError('SPR texture path too long')
    out[44:44 + len(encoded)] = encoded
    return bytes(out)


def _put_wstr(row: bytearray, offset: int, size: int, text: str, what: str) -> None:
    encoded = text.encode('utf-16-le')
    if len(encoded) > size - 2:
        raise MapCompileError(f'{what} 过长（最多 {size // 2 - 1} 个字符）')
    row[offset:offset + size] = encoded.ljust(size, b'\0')


# --------------------------------------------------------------------------- terrain
class _Terrain:
    def __init__(self, package: Package):
        self.p = package
        span = package.height_max - package.height_min
        values = _grid_image(_open(package.read(package.height_image), 'terrain.height.image'), 'terrain.height.image')
        self.heights = [package.height_min + v * span for v in values]
        self.cell = 2 * package.half_extent / (GRID - 1)
        self.ground_vertices = 0
        for index, obj in enumerate(package.objects):
            if obj.ground:
                self._sample_ground(index, obj)

    def _sample_ground(self, index: int, obj) -> None:
        '''Replace the heights under a ground object with the top of its selected meshes (placed like the object).'''
        what = f'objects[{index}].ground'
        try:
            meshes = gltf.load(self.p.read(obj.model), self.p.resolver(obj.model))
        except gltf.GltfError as error:
            raise MapCompileError(f'{obj.model}: {error}') from None
        if obj.ground is not True:
            names = {mesh.node for mesh in meshes}
            missing = [name for name in obj.ground if name not in names]
            if missing:
                raise MapCompileError(f'{what} 引用的 glTF 节点不存在：' + '、'.join(missing))
            meshes = [mesh for mesh in meshes if mesh.node in obj.ground]
        angle = math.radians(obj.rotation_y)
        sin, cos = math.sin(angle), math.cos(angle)
        half, cell = self.p.half_extent, self.cell
        sampled: dict[int, float] = {}
        for mesh in meshes:
            # asset space (glTF -Z forward) -> object space (game +Z north) -> world, as the static block is placed
            world = []
            for x, y, z in mesh.positions:
                lx, ly, lz = x * obj.scale[0], y * obj.scale[1], -z * obj.scale[2]
                world.append((obj.position[0] + lx * cos + lz * sin, obj.position[1] + ly,
                              obj.position[2] - lx * sin + lz * cos))
            for a, b, c in mesh.triangles:
                A, B, C = world[a], world[b], world[c]
                det = (B[2] - C[2]) * (A[0] - C[0]) + (C[0] - B[0]) * (A[2] - C[2])
                if abs(det) < 1e-9:
                    continue                                    # vertical faces carry no walkable surface
                c0 = max(0, math.ceil((min(A[0], B[0], C[0]) + half) / cell))
                c1 = min(GRID - 1, math.floor((max(A[0], B[0], C[0]) + half) / cell))
                r0 = max(0, math.ceil((half - max(A[2], B[2], C[2])) / cell))
                r1 = min(GRID - 1, math.floor((half - min(A[2], B[2], C[2])) / cell))
                for r in range(r0, r1 + 1):
                    z = half - r * cell
                    for col in range(c0, c1 + 1):
                        x = -half + col * cell
                        l1 = ((B[2] - C[2]) * (x - C[0]) + (C[0] - B[0]) * (z - C[2])) / det
                        l2 = ((C[2] - A[2]) * (x - C[0]) + (A[0] - C[0]) * (z - C[2])) / det
                        l3 = 1.0 - l1 - l2
                        if l1 < -1e-7 or l2 < -1e-7 or l3 < -1e-7:
                            continue
                        y = l1 * A[1] + l2 * B[1] + l3 * C[1]
                        i = r * GRID + col
                        if i not in sampled or y > sampled[i]:
                            sampled[i] = y
        if not sampled:
            raise MapCompileError(f'{what} 选中的网格没有覆盖任何地形格点')
        for i, y in sampled.items():
            self.heights[i] = y
        self.ground_vertices += len(sampled)

    def at(self, x: float, z: float) -> float:
        half = self.p.half_extent
        fc = min(max((x + half) / self.cell, 0.0), GRID - 1.000001)
        fr = min(max((half - z) / self.cell, 0.0), GRID - 1.000001)
        c, r = int(fc), int(fr)
        tc, tr = fc - c, fr - r
        h = self.heights
        a = h[r * GRID + c] + (h[r * GRID + c + 1] - h[r * GRID + c]) * tc
        b = h[(r + 1) * GRID + c] + (h[(r + 1) * GRID + c + 1] - h[(r + 1) * GRID + c]) * tc
        return a + (b - a) * tr

    def lightmap(self, fixtures=()) -> tuple[int, int, bytes]:
        """Bake sun + ambient (+ terrain cast shadows) per height vertex, then resample to LIGHTMAP_SIZE."""
        p, h, cell = self.p, self.heights, self.cell
        sx, sy, sz = p.sun_direction
        length = math.sqrt(sx * sx + sy * sy + sz * sz)
        lx, ly, lz = -sx / length, -sy / length, -sz / length          # towards the sun
        horizontal = math.hypot(lx, lz)
        top = max(h)
        values = bytearray(GRID * GRID * 3)
        rows = [[] for _ in range(GRID)]
        for source in (*p.lights, *fixtures):
            centre = (p.half_extent - source.position[2]) / cell
            span = source.radius / cell
            for row in range(max(0, math.ceil(centre - span)), min(GRID, math.floor(centre + span) + 1)):
                rows[row].append(source)
        for r in range(GRID):
            for c in range(GRID):
                i = r * GRID + c
                hl = h[i - 1] if c > 0 else h[i]
                hr = h[i + 1] if c < GRID - 1 else h[i]
                hn = h[i - GRID] if r > 0 else h[i]                     # north neighbour (row - 1 = +Z)
                hs = h[i + GRID] if r < GRID - 1 else h[i]
                nx, ny, nz = (hl - hr) / (2 * cell), 1.0, (hs - hn) / (2 * cell)
                n = math.sqrt(nx * nx + ny * ny + nz * nz)
                lambert = max(0.0, (nx * lx + ny * ly + nz * lz) / n)
                shadow = 1.0
                if p.bake_shadows and lambert > 0 and horizontal > 1e-4:
                    x = -p.half_extent + c * cell
                    z = p.half_extent - r * cell
                    y = h[i] + 2.0
                    step = cell
                    rise = ly / horizontal * step
                    dx, dz = lx / horizontal * step, lz / horizontal * step
                    while True:
                        x += dx
                        z += dz
                        y += rise
                        if abs(x) >= p.half_extent or abs(z) >= p.half_extent or y > top:
                            break
                        if self.at(x, z) > y:
                            shadow = 0.35
                            break
                # shipped lightmaps span ~90..245: keep headroom so slopes and shadows stay visible
                light = [min(1.0, 0.7 * p.ambient[k] + 0.6 * p.sun_color[k] * lambert * shadow) for k in range(3)]
                # Terrain is prelit. Local falloff reaches zero at the finite range;
                # no author annotations means exactly the original bake.
                for source in rows[r]:
                    dx = source.position[0] - (c*cell - p.half_extent)
                    dy = source.position[1] - h[i]
                    dz = source.position[2] - (p.half_extent - r*cell)
                    d2 = dx*dx + dy*dy + dz*dz
                    u = d2 / (source.radius * source.radius)
                    if u < 1.0:
                        direct = max(0., (nx*dx + ny*dy + nz*dz) / (n * math.sqrt(max(d2, 1e-6))))
                        power = direct * (1.0 - u)**2 / (1.0 + 8.0*u)
                        for k in range(3):
                            light[k] = min(1., light[k] + source.colour[k] * power)
                # lightmap stores B, G, R
                values[i * 3:i * 3 + 3] = bytes((int(light[2] * 250), int(light[1] * 250), int(light[0] * 250)))
        image = Image.frombytes('RGB', (GRID, GRID), bytes(values))
        image = image.resize((LIGHTMAP_SIZE, LIGHTMAP_SIZE), Image.BICUBIC).filter(ImageFilter.GaussianBlur(1.2))
        return LIGHTMAP_SIZE, LIGHTMAP_SIZE, image.tobytes()


def _sky_textures(sky: dict) -> dict[str, bytes]:
    zenith, horizon, ground = sky['zenith'], sky['horizon'], sky['ground']

    def lerp(a, b, t):
        return tuple(int(255 * min(1.0, a[k] + (b[k] - a[k]) * t)) for k in range(3))
    side = Image.new('RGB', (256, 256))
    px = side.load()
    for y in range(256):
        if y < 128:
            colour = lerp(zenith, horizon, (y / 127.0) ** 1.8)
        else:
            colour = lerp(horizon, ground, min(1.0, (y - 128) / 48.0))
        for x in range(256):
            px[x, y] = colour
    top = Image.new('RGB', (64, 64), lerp(zenith, zenith, 0))
    bottom = Image.new('RGB', (64, 64), lerp(ground, ground, 0))
    return {'top': _texture_txr(top), 'side': _texture_txr(side), 'bottom': _texture_txr(bottom)}


# --------------------------------------------------------------------------- models
def _flat_normals(mesh: gltf.Mesh) -> list[tuple[float, float, float]]:
    normals = [[0.0, 0.0, 0.0] for _ in mesh.positions]
    for a, b, c in mesh.triangles:
        pa, pb, pc = mesh.positions[a], mesh.positions[b], mesh.positions[c]
        u = [pb[k] - pa[k] for k in range(3)]
        v = [pc[k] - pa[k] for k in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        for i in (a, b, c):
            for k in range(3):
                normals[i][k] += n[k]
    out = []
    for n in normals:
        length = math.sqrt(sum(x * x for x in n)) or 1.0
        out.append((n[0] / length, n[1] / length, n[2] / length))
    return out


def _emissive_surface(material: gltf.Material, label: str) -> Image.Image:
    """Bake glTF emission into the diffuse sampler for fixed-function map draws.

    The native model multiplies even the emissive term by the diffuse texel.
    A black fixture therefore needs its own emissive colour in that sampler.
    glTF factors are linear. Keep the alpha channel and the source asset intact.
    """
    surface = (_open(material.texture_png, label, TEXTURE_FORMATS).convert('RGBA')
               if material.texture_png else Image.new('RGBA', (4, 4), 'white'))
    def channel(v, tint, emission):
        x = v / 255.
        linear = x/12.92 if x <= .04045 else ((x+.055)/1.055)**2.4
        value = min(1., max(0., linear*tint + emission))
        srgb = value*12.92 if value <= .0031308 else 1.055*value**(1/2.4)-.055
        return round(255*srgb)
    rgb = [channel(v, material.color[i], material.emissive[i]) for i in range(3) for v in range(256)]
    return surface.point(rgb + list(range(256)))


class _ModelCompiler:
    def __init__(self, package: Package, prefix: str, resources: dict[str, bytes]):
        self.package = package
        self.prefix = prefix
        self.resources = resources
        self.textures: dict[str, str] = {}       # sha256 of source -> native path
        self.models: dict[tuple, str] = {}
        self.emitters: dict[str, list[PointLight]] = {}
        self.spans: dict[str, float] = {}         # native model path -> horizontal extent in model units
        self.stats = {'models': 0, 'triangles': 0, 'textures': 0, 'collision_boxes': 0}

    def texture(self, source: bytes, what: str) -> str:
        digest = hashlib.sha256(source).hexdigest()
        if digest not in self.textures:
            name = f'txrs/{self.prefix}t{len(self.textures):02d}.txr'
            self.resources[name] = _texture_txr(_open(source, what, TEXTURE_FORMATS))
            self.textures[digest] = _native(name)
            self.stats['textures'] += 1
        return self.textures[digest]

    def solid(self, colour, what: str) -> str:
        image = Image.new('RGBA', (4, 4), tuple(max(0, min(255, int(c * 255))) for c in colour))
        return self.texture(_png(image), what)

    def model(self, relative: str, collision) -> str:
        key = (relative, repr(collision))
        if key in self.models:
            return self.models[key]
        try:
            meshes = gltf.load(self.package.read(relative), self.package.resolver(relative))
        except gltf.GltfError as error:
            raise MapCompileError(f'{relative}: {error}') from None
        if not meshes:
            raise MapCompileError(f'{relative} 没有可用的三角形网格')
        materials: list[mod_format.BuildMaterial] = []
        material_index: dict[tuple, int] = {}
        build: list[mod_format.BuildMesh] = []
        boxes: list[mod_format.OBB] = []
        emitters = []
        for n, mesh in enumerate(meshes):
            if mesh.material.light_radius:
                lo, hi = gltf.bounds([mesh])
                centre = tuple((a+b)*.5 for a, b in zip(lo, hi))
                emitters.append(PointLight(centre, mesh.material.emissive, mesh.material.light_radius))
            if any(mesh.material.emissive):
                surface = _emissive_surface(mesh.material, relative)
                texture = self.texture(_png(surface), relative)
                diffuse = (1.0, 1.0, 1.0, mesh.material.color[3])
            elif mesh.material.texture_png:
                texture = self.texture(mesh.material.texture_png, f'{relative} 贴图')
                diffuse = tuple(mesh.material.color)
            else:
                texture = self.solid(mesh.material.color, f'{relative} 材质颜色')
                diffuse = (1.0, 1.0, 1.0, 1.0)
            material_key = (texture, diffuse, mesh.material.emissive)
            if material_key not in material_index:
                material_index[material_key] = len(materials)
                materials.append(mod_format.BuildMaterial(texture=texture, diffuse=diffuse,
                                                           emissive=(*mesh.material.emissive, 1.0)))
            normals = mesh.normals if len(mesh.normals) == len(mesh.positions) else _flat_normals(mesh)
            uvs = mesh.uvs if len(mesh.uvs) == len(mesh.positions) else [(0.0, 0.0)] * len(mesh.positions)
            # glTF is right handed (-Z forward); the game is left handed: mirror Z and swap the winding
            positions = [(x, y, -z) for x, y, z in mesh.positions]
            build.append(mod_format.BuildMesh(
                name=f'mesh{n:02d}', positions=positions, normals=[(x, y, -z) for x, y, z in normals],
                uvs=uvs, faces=[(a, c, b) for a, b, c in mesh.triangles],
                face_materials=material_index[material_key],
                flags=(mod_format.FLAG_TWO_SIDED if mesh.material.double_sided else 0) |
                      (mod_format.FLAG_SCREEN_ALPHA if mesh.material.alpha_blend else 0)))
            self.stats['triangles'] += len(mesh.triangles)
            if collision == 'auto':
                lo = [min(p[k] for p in positions) for k in range(3)]
                hi = [max(p[k] for p in positions) for k in range(3)]
                if all(hi[k] - lo[k] > 1.0 for k in range(3)):
                    boxes.append(mod_format.OBB.from_aabb(lo, hi))
        if isinstance(collision, list):
            for box in collision:
                angle = math.radians(box['rotation_y'])
                axes = ((math.cos(angle), 0.0, -math.sin(angle)), (0.0, 1.0, 0.0), (math.sin(angle), 0.0, math.cos(angle)))
                boxes.append(mod_format.OBB.from_axes(box['center'], axes, [2 * v for v in box['half_extents']]))
        try:
            raw = mod_format.build_static_mod(build, materials, boxes)
        except mod_format.ModFormatError as error:
            raise MapCompileError(f'{relative}: {error}') from None
        name = f'mdrs/{self.prefix}o{len(self.models):02d}.mod'
        self.resources[name] = raw
        self.models[key] = _native(name)
        self.emitters[self.models[key]] = emitters
        xs = [p[0] for mesh in build for p in mesh.positions]
        zs = [p[2] for mesh in build for p in mesh.positions]
        self.spans[self.models[key]] = max(max(xs) - min(xs), max(zs) - min(zs))
        self.stats['models'] += 1
        self.stats['collision_boxes'] += len(boxes)
        return self.models[key]


# --------------------------------------------------------------------------- map row and server rows
RADAR_BORDER = (214, 126, 38)      # the orange-yellow edge the shipped radar images draw around the play area


def radar_image(package: Package, minimap: Image.Image, areas=()) -> tuple[Image.Image, tuple[int, int, int, int]]:
    """Radar texture like the shipped ones: the play area keeps its aspect inside the square texture (black
    outside), framed by an orange-yellow border; `areas` ([left x, top z, right x, bottom z] world rects) get the
    same border. Returns the image and its play-area rectangle (x, y, width, height) for the map row."""
    hx, hz = package.play_half_x, package.play_half_z
    fx, fz = hx / package.half_extent, hz / package.half_extent
    box = (minimap.width * (1 - fx) / 2, minimap.height * (1 - fz) / 2,
           minimap.width * (1 + fx) / 2, minimap.height * (1 + fz) / 2)
    if hx >= hz:
        w, h = RADAR_SIZE, max(8, int(round(RADAR_SIZE * hz / hx)))
    else:
        w, h = max(8, int(round(RADAR_SIZE * hx / hz))), RADAR_SIZE
    x0, y0 = (RADAR_SIZE - w) // 2, (RADAR_SIZE - h) // 2
    image = Image.new('RGB', (RADAR_SIZE, RADAR_SIZE), (0, 0, 0))
    image.paste(minimap.crop(tuple(int(round(v)) for v in box)).resize((w, h), Image.LANCZOS), (x0, y0))
    draw = ImageDraw.Draw(image)

    def frame(left, top, right, bottom):
        draw.rectangle((left, top, right, bottom), outline=RADAR_BORDER, width=2)

    frame(x0, y0, x0 + w - 1, y0 + h - 1)
    for left, top, right, bottom in areas:
        u = lambda x: x0 + (max(-hx, min(hx, x)) + hx) / (2 * hx) * (w - 1)      # noqa: E731
        v = lambda z: y0 + (hz - max(-hz, min(hz, z))) / (2 * hz) * (h - 1)      # noqa: E731  row 0 = north
        frame(int(round(u(left))), int(round(v(top))), int(round(u(right))), int(round(v(bottom))))
    return image, (x0, y0, w, h)


def mission_areas(package: Package, *, markings: bool = False) -> list[tuple[float, float, float, float]]:
    """Every movable area the package's missions use (mission `area`, sector `rect`, phase `enter.area`)."""
    found = []
    for name in package.manifest.get('missions') or []:
        try:
            spec = json.loads(package.read(name).decode('utf-8'))
        except (ValueError, KeyError):
            continue                       # the mission compiler reports a broken mission with its field
        rects = [spec.get('area')] + [s.get('rect') for s in (spec.get('sectors') or {}).values() if isinstance(s, dict)]
        rects += [(p.get('enter') or {}).get('area') for p in spec.get('phases') or [] if isinstance(p, dict)]
        if markings and spec.get('boundary_markings') == 'initial':
            rects = [spec.get('area')]
        for rect in rects:
            if (isinstance(rect, list) and len(rect) == 4 and all(isinstance(v, (int, float)) for v in rect)
                    and tuple(rect) not in found):
                found.append(tuple(float(v) for v in rect))
    return found



# A mission respawns a dead pilot (player or AI wingman) of phase p at shared start point 2p-2 or 2p-1 (the
# server picks one of the pair at random; the client looks the point up by that index and fails without it).
# The shipped mission terrains carry 12 shared points for at most six phases; an imported mission's terrain gets
# one pair per phase, placed where that phase is played.
RESPAWN_MARGIN = 150.0
RESPAWN_LIFT = 50.0


def mission_respawns(package: Package, terrain=None) -> list[Spawn]:
    """Shared start points 0..2n-1 for the first mission with phases: phase 1 keeps spawns.shared[0..1]; a phase
    that enters a sector respawns at its warp points; a phase that sets a new area keeps the previous pair moved
    inside it; any other phase keeps the previous pair."""
    base = package.spawns['shared']
    for name in package.manifest.get('missions') or []:
        try:
            spec = json.loads(package.read(name).decode('utf-8'))
        except (ValueError, KeyError):
            continue
        phases = [p for p in spec.get('phases') or [] if isinstance(p, dict)]
        if not phases:
            continue
        sectors = spec.get('sectors') or {}
        pair = [base[0], base[1] if len(base) > 1 else base[0]]
        result = []

        def ground(x, z, y=None):
            low = terrain.at(x, z) + RESPAWN_LIFT if terrain is not None else 0.0
            return low if y is None else max(float(y), low)

        for index, phase in enumerate(phases):
            enter = phase.get('enter') or {}
            sector = sectors.get(enter.get('sector')) if enter.get('sector') else None
            if index and isinstance(sector, dict) and sector.get('warp'):
                warp = [w for w in sector['warp'] if isinstance(w, list) and len(w) == 3]
                facing = sector.get('facing', [0, 1])
                facing = (float(facing[0]), float(facing[1])) if isinstance(facing, list) and len(facing) == 2 else (0.0, 1.0)
                if warp:
                    picks = [warp[0], warp[1] if len(warp) > 1 else warp[0]]
                    pair = [Spawn((float(w[0]), ground(w[0], w[2], w[1]), float(w[2])), facing) for w in picks]
            area = enter.get('area')
            if index and isinstance(area, list) and len(area) == 4 and all(isinstance(v, (int, float)) for v in area):
                left, top, right, bottom = (float(v) for v in area)
                moved = []
                for s in pair:
                    x = min(max(s.position[0], min(left, right) + RESPAWN_MARGIN), max(left, right) - RESPAWN_MARGIN)
                    z = min(max(s.position[2], min(top, bottom) + RESPAWN_MARGIN), max(top, bottom) - RESPAWN_MARGIN)
                    moved.append(s if (x, z) == (s.position[0], s.position[2])
                                 else Spawn((x, ground(x, z), z), s.facing))
                pair = moved
            result += pair
        return result
    return []

# Boundary lines painted on the ground, as the shipped PvP maps do: terrain decals with the client's own
# boundary band (red outside -> yellow inside) centred on the edge. A decal's size is its transform scale times
# DECAL_UNIT; the shipped maps use segments of at most 1024 units, a band 1.2 units wide and one texture repeat
# per 64 units along the line, rotated so the yellow side faces the inside (west 0, south 90, east 180, north 270).
BOUNDARY_BAND = 'Txrs\\0806.txr'
DECAL_UNIT = 65.6
BOUNDARY_WIDTH = 1.2
BOUNDARY_SEGMENT = 1024.0
BOUNDARY_REPEAT = 64.0


def boundary_lines(rects) -> list[tuple[str, float, float, float, float]]:
    """Edges of the rects [left x, top z, right x, bottom z] as (axis, fixed, low, high, rotation); collinear
    edges facing the same way are merged so a shared border is painted once."""
    edges = []
    for left, top, right, bottom in rects:
        edges += [('x', top, left, right, 270.0), ('x', bottom, left, right, 90.0),
                  ('z', right, bottom, top, 180.0), ('z', left, bottom, top, 0.0)]
    merged: list[list] = []
    for axis, fixed, low, high, rotation in sorted(edges):
        last = merged[-1] if merged else None
        if last and (last[0], last[1], last[4]) == (axis, fixed, rotation) and low <= last[3]:
            last[3] = max(last[3], high)
        else:
            merged.append([axis, fixed, low, high, rotation])
    return [tuple(edge) for edge in merged]


def boundary_decals(rects) -> list[trn_format.Decal]:
    decals = []
    for axis, fixed, low, high, rotation in boundary_lines(rects):
        count = max(1, math.ceil((high - low) / BOUNDARY_SEGMENT - 1e-6))
        length = (high - low) / count
        for k in range(count):
            centre = low + length * (k + 0.5)
            if axis == 'x':
                position, scale = (centre, 0.0, fixed), (length / DECAL_UNIT, 1.0, BOUNDARY_WIDTH)
            else:
                position, scale = (fixed, 0.0, centre), (BOUNDARY_WIDTH, 1.0, length / DECAL_UNIT)
            decals.append(trn_format.Decal(
                texture=trn_format.wstr(BOUNDARY_BAND), alpha=255, receive_shadow=0, u_wrap=0, v_wrap=1,
                tex_scale=(1.0, length / BOUNDARY_REPEAT), tex_offset=(0.0, 0.0), tex_rotation=rotation,
                transform=trn_format.Transform(position=position, scale=scale)))
    return decals


def map_row(package: Package, map_no: int, variant: str, trn: str, preview: str, radar: str, bgm: str,
            radar_rect: tuple[int, int, int, int] = (0, 0, RADAR_SIZE, RADAR_SIZE)) -> bytes:
    row = bytearray(MAP_ROW_BYTES)
    struct.pack_into('<I', row, 0, MAP_ROW_FIRST_ID + map_no)
    struct.pack_into('<I', row, 5, map_no)
    _put_wstr(row, 0x09, 0x64, package.name['zh'], 'name.zh')
    _put_wstr(row, 0x6D, 0x64, preview, 'preview path')
    _put_wstr(row, 0xD1, 0x64, trn, 'terrain path')
    _put_wstr(row, 0x135, 0x64, bgm, 'BGM path')
    for i, column in enumerate(FLAG_COLUMNS):
        row[0x1FD + i] = flags(package, variant)[column]
    _put_wstr(row, 0x20B, 0xC8, package.description['zh'], 'description.zh')
    # The float following the description is the scene's bright-pass threshold.
    # Zero sends the entire scene into Bloom and can wash the map out to white.
    struct.pack_into('<f', row, 0x2D3, 0.85)
    _put_wstr(row, 0x2D7, 0x64, radar, 'radar path')
    struct.pack_into('<4i', row, 0x33B, *radar_rect)    # play area inside the radar texture (x, y, w, h)
    row[0x34B] = 1
    return bytes(row)


def flags(package: Package, variant: str) -> dict[str, int]:
    values = {column: 0 for column in FLAG_COLUMNS}
    if variant == 'mission':
        values['MissionMode'] = 1
    else:
        for mode in package.modes:
            values[MODE_COLUMNS[mode]] = 1
    for server in package.servers:
        values[SERVER_COLUMNS[server]] = 1
    return values


# --------------------------------------------------------------------------- entry point
def compile_map(package: Package, *, map_no: int, map_id: int, variant: str = 'pvp', prefix: str | None = None,
                native_exists: Callable[[str], bool] | None = None, shared: dict | None = None,
                block_templates: dict[int, block_protocol.Template] | None = None,
                block_object_first: int | None = None,
                native_read: Callable[[str], bytes] | None = None) -> CompiledMap:
    """Compile one map row variant. `shared` (a dict) lets a second variant reuse models/textures/images."""
    if variant not in ('pvp', 'mission'):
        raise MapCompileError('variant 只能是 pvp 或 mission')
    if not FIRST_IMPORTED_MAP_NO <= map_no <= MAP_NO_LIMIT:
        raise MapCompileError(f'MapNo 必须在 {FIRST_IMPORTED_MAP_NO}..{MAP_NO_LIMIT}')
    if not 1 <= map_id <= 65535:
        raise MapCompileError('MapID 必须在 1..65535')
    if variant == 'pvp' and not package.modes:
        raise MapCompileError('对战地图至少需要一个 modes')
    prefix = prefix or f'm{map_no}'
    shared = shared if shared is not None else {}
    out = CompiledMap(map_no=map_no, map_id=map_id, variant=variant, prefix=prefix)
    resources = shared.setdefault('resources', {})
    terrain = shared.get('terrain') or shared.setdefault('terrain', _Terrain(package))
    models = shared.get('models') or shared.setdefault('models', _ModelCompiler(package, prefix, resources))
    block_objects = [(i, obj) for i, obj in enumerate(package.objects) if obj.block is not None]
    if block_objects and (block_templates is None or block_object_first is None):
        raise MapCompileError('schema_version=2 的 block 物件需要目标客户端/服务端模板与编号游标')
    block_definitions = shared.setdefault('block_definitions', {})

    # -- terrain layers, sky, lightmap (shared between variants)
    if 'layers' not in shared:
        coverage = []
        textures = []
        for i, layer in enumerate(package.layers):
            textures.append(models.texture(package.read(layer.texture), f'terrain.layers[{i}].texture'))
            coverage.append(_grid_image(_open(package.read(layer.mask), f'terrain.layers[{i}].mask'),
                                        f'terrain.layers[{i}].mask') if layer.mask else None)
        weights = _layer_weights(coverage)
        shared['layers'] = [(texture, alpha, 2 * package.half_extent / layer.tiling)
                            for texture, alpha, layer in zip(textures, weights, package.layers)]
        sky = _sky_textures(package.sky)
        for part, raw in sky.items():
            resources[f'txrs/{prefix}s{part[0]}.txr'] = raw
        shared['sky'] = [_native(f'txrs/{prefix}st.txr'), _native(f'txrs/{prefix}sb.txr')] + \
            [_native(f'txrs/{prefix}ss.txr')] * 4

    builder = trn_format.TrnBuilder(scale=package.half_extent * 2 / (GRID - 1))
    builder.set_heights(terrain.heights)
    for texture, alpha, tile in shared['layers']:
        builder.add_layer(texture, alpha, tile_size=tile)
    fixtures = []
    builder.set_play_area(package.play_half_x / package.half_extent, package.play_half_z / package.half_extent,
                          height=package.ceiling, show=True)
    t = builder.trn
    t.props.terrain_render = 1 if package.terrain_render else 0
    view = max(package.fog_end + 1000.0, 9000.0)
    t.props.distance_levels = [(view, package.fog_end, package.fog_start)] * trn_format.DISTANCE_LEVELS
    t.props.skybox_render = 1
    t.skybox = [trn_format.wstr(name) for name in shared['sky']]
    t.light_ambient = _d3dcolor(package.ambient)
    t.light_diffuse = _d3dcolor(package.sun_color)
    t.light_specular = 0xFFFFFFFF
    sx, sy, sz = package.sun_direction
    length = math.sqrt(sx * sx + sy * sy + sz * sz)
    t.light_vector = (-sx / length, -sy / length, -sz / length)
    t.fog_color = _d3dcolor(package.fog_color)
    for source in package.lights:
        # Native D3DLIGHT_POINT. The same light reaches units and moving props.
        rgb = (*source.colour, 1.0)
        builder.add_dynamic_light(trn_format.DynamicLight(
            position=source.position, range=source.radius, diffuse=rgb, specular=rgb,
            attenuation0=1.0, attenuation2=8.0 / source.radius**2))

    # -- objects
    placed = 0
    opaque_objects: list[int] = []
    block_rows = []
    block_reports = []
    block_order = {index: order for order, (index, _obj) in enumerate(block_objects)}
    block_names = {obj.object_id: order for order, (_index, obj) in enumerate(block_objects)}
    for i, obj in enumerate(package.objects):
        if obj.only and obj.only != variant:
            continue
        model_raw = None
        if obj.native_model:
            if native_exists is not None and not native_exists(obj.native_model):
                raise MapCompileError(f'objects[{i}] 引用的原生模型在目标客户端中不存在：{obj.native_model}')
            path = obj.native_model
            if obj.block is not None:
                if native_read is None:
                    raise MapCompileError(f'objects[{i}].block 需要读取目标客户端的原生模型碰撞')
                try:
                    model_raw = native_read(path.replace('\\', '/').lower())
                except Exception as error:
                    raise MapCompileError(f'objects[{i}].block 无法读取原生模型：{error}') from None
        else:
            path = models.model(obj.model, obj.collision)
            if obj.block is not None:
                model_raw = resources[path.replace('\\', '/').lower()]
        if len(path) > NATIVE_PATH_CHARS:
            raise MapCompileError(f'objects[{i}] 模型路径超过 {NATIVE_PATH_CHARS} 个字符')
        angle = math.radians(obj.rotation_y)
        forward = (math.sin(angle), 0.0, math.cos(angle))
        if obj.block is None and not obj.native_model:
            # Static geometry only. A destroyed or hidden object must not
            # leave a permanent light behind. Apply the glTF handedness change
            # and the same scale and heading as the rendered model.
            for lamp in models.emitters[path]:
                x, y, z = (a*b for a, b in zip(lamp.position, obj.scale))
                at = (obj.position[0] + x*forward[2] - z*forward[0],
                      obj.position[1] + y,
                      obj.position[2] - x*forward[0] - z*forward[2])
                fixtures.append(PointLight(at, lamp.colour, lamp.radius))
                if len(fixtures) > 256:
                    raise MapCompileError('单张地图最多烘焙 256 处发光材质光源')
        if obj.block is None:
            # Shipped props fade while they block the camera (back_alpha). A model covering a large part of the
            # map (a stadium, a floor, a field of grass) would turn the whole scene see-through, so walkable
            # ground and anything wider than CAMERA_FADE_MAX_SPAN keeps its opacity unless the package says so.
            fade = obj.camera_fade
            if fade is None:
                span = 0.0 if obj.native_model else models.spans.get(path, 0.0) * max(abs(obj.scale[0]), abs(obj.scale[2]))
                fade = not obj.ground and span < CAMERA_FADE_MAX_SPAN
            if not fade:
                opaque_objects.append(i)
            builder.add_static_block(path, obj.position, forward, (0.0, 1.0, 0.0), obj.scale, back_alpha=int(fade))
        else:
            order = block_order[i]
            identity = block_object_first + order
            definition = block_definitions.get(obj.object_id)
            if definition is None:
                template = block_templates.get(obj.block.template)
                if template is None:
                    raise MapCompileError(f'objects[{i}].block.template {obj.block.template} 在目标客户端/服务端不存在')
                ruin = obj.block.ruin
                if ruin and ruin.lower().endswith('.mod'):
                    if native_exists is not None and not native_exists(ruin):
                        raise MapCompileError(f'objects[{i}].block.ruin 引用的原生模型在目标客户端中不存在：{ruin}')
                elif ruin:
                    ruin = models.model(ruin, 'auto')
                try:
                    native_row, server_object = block_protocol.build_definition(
                        template, identity=identity, name=obj.object_id, display_name=obj.block.name['zh'],
                        model=path, hp=obj.block.hp, ruin=ruin)
                    aabb = block_protocol.world_aabb(model_raw, obj.position, obj.rotation_y, obj.scale)
                except block_protocol.BlockProtocolError as error:
                    raise MapCompileError(f'objects[{i}].block：{error}') from None
                definition = {'identity': identity, 'native': native_row, 'server': server_object,
                              'model': path, 'aabb': aabb, 'template': obj.block.template}
                block_definitions[obj.object_id] = definition
            elif (definition['identity'] != identity or definition['model'] != path):
                raise MapCompileError(f'objects[{i}].block 在地图变体间定义不一致')
            placed_block = builder.add_destroyable_block(identity, obj.object_id, obj.position, forward,
                                                         (0.0, 1.0, 0.0), obj.scale)
            supports = tuple(block_names[key] for key in obj.block.supports)
            placed_block.links = block_protocol.terrain_links(supports)
            block_id = block_protocol.FIRST_BLOCK_ID + order
            block_rows.append(block_protocol.server_placement(map_id=map_id, block_id=block_id,
                                                               object_id=identity, aabb=definition['aabb'],
                                                               supports=supports))
            block_reports.append({
                'name': obj.object_id, 'display_name': obj.block.name,
                'definition_id': identity, 'block_id': block_id,
                'catalog_kind': block_protocol.CATALOG_KIND, 'scene_kind': 0x12,
                'template_id': definition['template'], 'model': path, 'hp': definition['server']['HP'],
                'initially_hidden': obj.initially_hidden,
                'supports': list(obj.block.supports),
                'position': list(obj.position), 'rotation_y': obj.rotation_y, 'scale': list(obj.scale),
                'aabb': {'min': list(definition['aabb'][:3]), 'max': list(definition['aabb'][3:])},
            })
        placed += 1

    # Share the bake only when both variants have the same placed emitters.
    light_key = ('lightmap', tuple(fixtures))
    if light_key not in shared:
        shared[light_key] = terrain.lightmap(fixtures)
    builder.set_lightmap(*shared[light_key])

    if block_objects and not shared.get('block_catalog_emitted'):
        out.rows.extend((block_protocol.CATALOG_KIND, definition['identity'], definition['native'])
                        for definition in sorted(block_definitions.values(), key=lambda item: item['identity']))
        shared['block_catalog_emitted'] = True

    # -- spawns (colour 1 = team A/red, 2 = team B/blue, 0 = shared, 3/4 = Grid respawns)
    def spawn(colour: int, index: int, s, what: str):
        ground = terrain.at(s.position[0], s.position[2])
        if s.position[1] < ground + 20:
            raise MapCompileError(f'{what} 低于地面（地面高度 {ground:.0f}）')
        builder.add_start_point(colour, index, s.position, (s.facing[0], 0.0, s.facing[1]))
    respawns = mission_respawns(package, terrain) if variant == 'mission' else []
    for colour, key in ((1, 'team_a'), (2, 'team_b'), (0, 'shared'), (3, 'grid_respawn_a'), (4, 'grid_respawn_b')):
        points = package.spawns[key]
        if key == 'shared' and respawns:
            # a mission terrain's shared points are its per-phase respawn pairs (then the package's remaining ones)
            points = respawns + points[len(respawns):]
        for index, s in enumerate(points):
            spawn(colour, index, s, f'spawns.{key}[{index}]' if index >= len(respawns) or key != 'shared'
                  else f'phase {index // 2 + 1} respawn point {index % 2 + 1}')

    # -- item patterns (item point type byte = its index, as in every shipped map)
    item_rows = []
    for team_id, team in ((1, 'red'), (2, 'blue')):
        for pattern_id, pattern in enumerate(package.item_patterns[team]):
            indices = []
            for order, position in enumerate(pattern):
                index = len(builder.trn.item_points)
                if index > 255:
                    raise MapCompileError('道具点超过 256 个')
                builder.add_item_point(index, position)
                indices.append(index)
                item_rows.append({'MapID': map_id, 'Team': team_id, 'PatternID': pattern_id, 'Orders': order,
                                  'Idx': index, 'PosX': position[0], 'PosY': position[1], 'PosZ': position[2]})
            builder.add_item_pattern(team, indices)

    # -- launch pads: native forced-move volumes (trigger cube oriented along the flight)
    pad_reports = []
    for i, pad in enumerate(package.launch_pads):
        if pad.only and pad.only != variant:
            continue
        what = f'launch_pads[{i}]'
        if pad.position[1] < terrain.at(pad.position[0], pad.position[2]) - pad.size / 2:
            raise MapCompileError(f'{what}.position 埋在地面以下')
        ground = terrain.at(pad.target[0], pad.target[2])
        if pad.target[1] < ground + 20:
            raise MapCompileError(f'{what}.target 低于地面（地面高度 {ground:.0f}）')
        try:
            motion = launch_motion(pad)
        except MapCompileError as error:
            raise MapCompileError(f'{what}：{error}') from None
        for k in range(1, LAUNCH_PATH_SAMPLES):
            f = k / LAUNCH_PATH_SAMPLES
            point = tuple(pad.position[c] + (pad.target[c] - pad.position[c]) * f for c in range(3))
            if point[1] < terrain.at(point[0], point[2]) - 5.0:
                raise MapCompileError(f'{what} 的飞行路线穿过地形（约 {point[0]:.0f}, {point[1]:.0f}, {point[2]:.0f}）')
        builder.add_force_move_pad(pad.position, pad.size / 2, motion.direction, speed=motion.speed,
                                   duration=float(motion.updates), up=motion.up)
        pad_reports.append({'index': i, 'position': list(pad.position), 'target': list(pad.target),
                            'size': pad.size, 'direction': [round(c, 6) for c in motion.direction],
                            'speed': round(motion.speed, 4), 'updates': motion.updates,
                            'distance': round(motion.distance, 1)})

    # -- boundary lines on the ground: the play area (PvP), or every movable area the missions use
    if package.boundary_lines:
        if native_exists is not None and not native_exists(BOUNDARY_BAND):
            raise MapCompileError(f'目标客户端中不存在边界线贴图：{BOUNDARY_BAND}')
        rects = mission_areas(package, markings=True) if variant == 'mission' else []
        if not rects:
            rects = [(-package.play_half_x, package.play_half_z, package.play_half_x, -package.play_half_z)]
        t.decals = boundary_decals(rects)

    trn_name = f'trns/{prefix}{"" if variant == "pvp" else "x"}.trn'
    resources[trn_name] = builder.to_bytes()

    # -- presentation (shared)
    if 'presentation' not in shared:
        # shipped layout: the English name as a glowing pixel tag over a 120x64 scene picture (map_tag)
        scene = _open(package.read(package.preview), 'presentation.preview')
        glyphs = map_tag.native_glyphs(native_read)
        sprite = map_tag.preview_sprite(scene, package.name.get('en') or package.map_key, glyphs)
        canvas = Image.new('RGBA', (128, 128), (*map_tag.KEY, 0))
        canvas.paste(sprite, (0, 0))
        resources[f'txrs/{prefix}p.txr'] = txr_format.build_txr(128, 128, canvas.tobytes())
        shared['preview_tag'] = {'text': (package.name.get('en') or package.map_key).upper(),
                                 'native_glyphs': len(glyphs)}
        resources[f'sprs/{prefix}p.spr'] = spr_bytes(_native(f'txrs/{prefix}p.txr'), PREVIEW_SIZE[0], PREVIEW_SIZE[1], (128, 128))
        minimap = _open(package.read(package.minimap), 'presentation.minimap').convert('RGB')
        radar, shared['radar_rect'] = radar_image(package, minimap)
        shared['minimap'] = minimap
        resources[f'txrs/{prefix}r.txr'] = txr_format.build_txr(RADAR_SIZE, RADAR_SIZE, radar.convert('RGBA').tobytes())
        if package.bgm_file:
            shared['bgm'] = f'BGM\\{prefix}.mp3'
            shared['loose'] = {f'BGM/{prefix}.mp3': package.read(package.bgm_file)}
        else:
            if native_exists is not None and not native_exists(package.bgm_native):
                raise MapCompileError(f'目标客户端中不存在 BGM：{package.bgm_native}')
            shared['bgm'] = package.bgm_native
            shared['loose'] = {}
        shared['presentation'] = True
    out.loose = dict(shared['loose'])
    radar_name = f'txrs/{prefix}r.txr'
    areas = mission_areas(package) if variant == 'mission' else []
    if areas:
        # the mission row gets its own radar with the border of every movable area its missions use
        radar_name = f'txrs/{prefix}rx.txr'
        radar, _ = radar_image(package, shared['minimap'], areas)
        resources[radar_name] = txr_format.build_txr(RADAR_SIZE, RADAR_SIZE, radar.convert('RGBA').tobytes())
    out.rows.append((MAP_KIND, MAP_ROW_FIRST_ID + map_no,
                     map_row(package, map_no, variant, _native(trn_name), _native(f'sprs/{prefix}p.spr'),
                             _native(radar_name), shared['bgm'], shared['radar_rect'])))

    for name in resources:
        if not name.split('/', 1)[1].startswith(prefix):
            raise MapCompileError(f'资源名不在本图前缀下：{name}')
        if native_exists is not None and native_exists(_native(name)):
            raise MapCompileError(f'资源名与目标客户端已有资源冲突：{name}')
    out.resources = resources

    half = int(package.half_extent)
    flag_values = flags(package, variant)
    out.server = {
        'tbl_MapFile': [{'MapNo': map_no, 'MapName': (package.name['en'] or package.map_key)[:100], 'MapID': map_id,
                         **flag_values, 'Disable': 0}],
        'tbl_MapData': [{'Version': 0, 'MapID': map_id, 'MinX': -half, 'MinZ': half, 'MaxX': half, 'MaxZ': -half,
                         'BlockCnt': len(block_rows), 'NumItemPatternRed': len(package.item_patterns['red']),
                         'NumItemPatternBlue': len(package.item_patterns['blue'])}],
        'tbl_MapItemPath': item_rows,
    }
    if block_rows:
        out.server['tbl_MapObjects'] = [dict(block_definitions[item['name']]['server']) for item in block_reports]
        out.server['tbl_MapBlocks'] = block_rows
    out.report = {'point_lights': len(package.lights), 'baked_emitters': len(fixtures),
                  'map_key': package.map_key, 'map_no': map_no, 'map_id': map_id, 'variant': variant,
                  'objects': placed, 'blocks': block_reports, 'launch_pads': pad_reports,
                  'camera_fade_off': opaque_objects, 'preview_tag': shared.get('preview_tag'),
                  'ground_vertices': terrain.ground_vertices, 'terrain_render': package.terrain_render,
                  'spawns': {k: len(v) for k, v in package.spawns.items()},
                  'item_patterns': {k: len(v) for k, v in package.item_patterns.items()},
                  'trn': _native(trn_name), 'trn_bytes': len(resources[trn_name]), **models.stats}
    if package.environment:
        out.report.update(environment=package.environment,environment_name=package.name['zh'])
    return out


def verify_trn(raw: bytes) -> trn_format.TrnFile:
    """Parse a compiled .trn back and require a byte-identical re-serialisation."""
    parsed = trn_format.parse(raw)
    if trn_format.serialize(parsed) != raw:
        raise MapCompileError('compiled .trn does not round-trip')
    return parsed


__all__ = ['CompiledMap', 'LaunchMotion', 'MapCompileError', 'MapPackageError', 'compile_map', 'launch_motion',
           'launch_travel', 'map_row', 'flags', 'spr_bytes', 'verify_trn', 'FIRST_IMPORTED_MAP_NO',
           'MAP_ROW_FIRST_ID', 'MAP_KIND']
