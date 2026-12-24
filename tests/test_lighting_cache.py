"""The renderer cache is derived locally and never alters an authored map."""
import json
import math
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from manager import lighting_cache
from owner.maps import trn_format as trn


class LightingCacheTest(unittest.TestCase):
    def test_preserve_native_height_water_weather_and_lamps(self):
        builder = trn.TrnBuilder()
        terrain = builder.trn
        terrain.heights = [float(i % 11) for i in range(257*257)]
        terrain.props.terrain_render = 1
        terrain.props.weather_effect = trn.wstr(r'Fxrs\0092.zfx')
        terrain.dynamic_lights = [trn.DynamicLight(type=3), trn.DynamicLight(position=(3., 8., 12.), range=530.)]
        terrain.waters = [trn.WaterPlane(transform=trn.Transform(
            position=(1, 2, 3), scale=(60, 0, 120), forward=(1, 0, 0)))]
        raw = lighting_cache._properties(terrain)
        header = struct.unpack_from('<8I21f', raw)
        self.assertEqual(header[:2], (256, 256))
        self.assertEqual(header[5:8], (260, 1, 1))
        self.assertEqual(header[-16], terrain.heights[32*257+32])
        self.assertEqual(struct.unpack_from('<8f',raw,116)[:4], (3., 8., 12., 530.))
        self.assertEqual(struct.unpack_from('<7f',raw,148), (1, 2, 3, 30, 60, 1, 0))
        terrain.heights[32*257+32] = math.inf
        with self.assertRaises(ValueError):
            lighting_cache._properties(terrain)

    def test_stationary_emissive_meshes_are_merged_transformed_and_bounded(self):
        from owner.maps import mod_format as mdl
        mesh = mdl.Mesh(vertex_count=3, groups=[mdl.MaterialGroup(0, 1, 0)])
        node = mdl.Node('bulb', mesh=mesh, bbox_min=(1., 2., 3.), bbox_max=(2., 3., 4.))
        model = mdl.ModFile(nodes=[node], materials=[mdl.Material(emissive=(1., .4, .02, 1.))])
        lamp, = lighting_cache._emitting_parts(model)
        terrain = trn.TrnBuilder().trn
        light = trn.StaticBlock(transform=trn.Transform(
            position=(100, 120, -100), forward=(1, 0, 0), scale=(2, 3, 4)))
        terrain.static_blocks = [light, light]
        points = lighting_cache._prop_lights(terrain, lambda name: [lamp], [])
        self.assertEqual(len(points), 1)
        self.assertEqual(points[0][:4], (86., 127.5, -103., 240.))
        self.assertFalse(lighting_cache._prop_lights(terrain, lambda name: [lamp], points))
        light.path = [(1., 2., 3.)]
        self.assertFalse(lighting_cache._prop_lights(terrain, lambda name: [lamp], []))
        model.animations = [object()]
        self.assertFalse(list(lighting_cache._emitting_parts(model)))
        model.animations = []
        mesh.groups.append(mdl.MaterialGroup(3, 1, 1))
        self.assertFalse(list(lighting_cache._emitting_parts(model)))

    def test_broken_preferences_do_not_abort_start_or_touch_external_targets(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            cfg = root/'sdgo/mods/native_display/mod.ini'
            cfg.parent.mkdir(parents=True)
            cfg.write_text('invalid')
            self.assertIn('build_error', lighting_cache.prepare(root))
            self.assertFalse((root/'sdgo/local-state').exists())
            with patch.object(lighting_cache, 'build') as build:
                with patch.object(lighting_cache.stat, 'S_ISLNK', return_value=True):
                    self.assertIsNone(lighting_cache.prepare(root, force=True))
                build.assert_not_called()

    def test_older_installation_keeps_its_cache_format(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp)
            file=root/'sdgo/mods/native_display/mod.ini'
            file.parent.mkdir(parents=True)
            file.write_text('[mod]\nenabled=1\nversion=0.5.2\n[settings]\nLighting=cinematic-high\n')
            with patch.object(lighting_cache,'build',return_value=(b'SDGOENV5'+bytes(4),[])) as build:
                result=lighting_cache.prepare(root)
                self.assertTrue(build.call_args.kwargs['legacy_only'])
                self.assertEqual(result['format'],'SDGOENV5')

    def test_cache_is_opt_in_and_bound_to_the_terrain_sources(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            config = root/'sdgo/mods/native_display/mod.ini'
            config.parent.mkdir(parents=True)
            config.write_text('[mod]\nenabled=1\n[settings]\nLighting=off\n')
            self.assertIsNone(lighting_cache.prepare(root))
            config.write_text('[mod]\nenabled=1\n[settings]\nLighting=cinematic-high\n')
            archive = root/'GPackData.zdx'
            archive.write_bytes(b'first')
            data = lighting_cache.MAGIC+bytes(4)
            with patch.object(lighting_cache,'build',return_value=(data,[])) as build:
                a=lighting_cache.prepare(root)
                self.assertEqual(a['scenes'],0)
                self.assertEqual(a,lighting_cache.prepare(root))
                self.assertEqual(build.call_count,1)
                archive.write_bytes(b'second')
                self.assertNotEqual(a,lighting_cache.prepare(root))
                target=root/'sdgo/local-state/lighting/environment.bin'
                target.write_bytes(b'corrupted')
                lighting_cache.prepare(root)
                self.assertEqual(target.read_bytes(),data)
                self.assertEqual(build.call_count,3)
                (target.parent/'index.json').write_text('{invalid')
                self.assertEqual(lighting_cache.prepare(root)['scenes'],0)
                self.assertEqual(build.call_count,4)
                build.side_effect=ValueError('invalid map')
                self.assertIn('build_error',lighting_cache.prepare(root,force=True))
                report=json.loads((target.parent/'index.json').read_text())
                self.assertEqual(report['build_error'],'ValueError')
                self.assertEqual(target.read_bytes(),data)

if __name__=='__main__':
    unittest.main()
