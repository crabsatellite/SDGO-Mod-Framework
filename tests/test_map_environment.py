"""Check layer ownership, per-field overrides, local assets and compatibility."""
import base64
import io
import json
import struct
import tempfile
import unittest
from contextlib import nullcontext
from pathlib import Path
from unittest.mock import patch

from PIL import Image

from manager import environment_rules as env, lighting_cache, storage
from manager.environment import MapEnvironment, _image
from owner.maps.environment import policy, validate


class EnvironmentSettings(unittest.TestCase):
    def test_precedence_and_fixed_layout(self):
        a = dict(weather='snow', hour='dusk', sun=70, height=110)
        owner = policy({'global': {'sun': 120}, 'maps': {'test': {'weather': 'fog', 'sky': 'custom'}}})
        personal = policy({'global': {'weather': 'clear'}, 'maps': {'test': {'weather': 'rain', 'waves': 50}}})
        values, image = env.resolve('test', 'outdoor', a, owner, personal)
        self.assertEqual((values['weather'], values['hour'], values['sun'], values['height'], image),
                         ('rain', 'dusk', 120, 110, 2))
        data = env.encode({'number': 15, 'nativeSky': False, 'nativeWeather': False}, values, image)
        self.assertEqual(len(data), 84)
        row = struct.unpack('<10I11f', data)
        self.assertEqual(row[:5], (15, 0, 3, 3, 3))
        self.assertEqual(row[9], 6)
        self.assertAlmostEqual(row[10], 1.2)
        self.assertAlmostEqual(row[16], .5)
        self.assertEqual(env.resolve('test', 'outdoor', a, owner, policy({}))[0]['weather'], 'fog')
        self.assertEqual(env.resolve('test', 'outdoor', a, policy({}), policy({}))[0]['weather'], 'snow')

    def test_safe_zones_and_clouds(self):
        user = policy({'global': {'sky': 'custom', 'weather': 'rain','dynamic':'on'}})
        for zone in ('space', 'indoor', 'submerged'):
            values, image = env.resolve('test', zone, {}, policy({}), user)
            self.assertEqual((values['sky'],values['weather'],values['dynamic'],image), ('native','native','off',0))
        self.assertEqual(env.resolve('test','space',{'kind':'outdoor'},policy({}),user)[0]['kind'],'space')
        for v in ({'sun': True}, {'height': 0}, {'dynamic': 'sometimes'}, {'sky':'../bad'},
                  {'chance': 101}, {'interval': 2}, {'fog': 13}, {'rainVolume': -1}):
            with self.assertRaises(ValueError):
                validate(v)
        with self.assertRaises(ValueError):
            validate({'sky': 'custom'}, author=True)
        with self.assertRaises(ValueError):
            policy({'maps':{'../name':{}}})

    def test_panorama_limits(self):
        buf=io.BytesIO()
        Image.new('RGB',(256,128)).save(buf,format='PNG')
        self.assertTrue(_image(buf.getvalue()).startswith(b'\x89PNG'))
        bad=io.BytesIO()
        Image.new('RGB',(256,256)).save(bad,format='PNG')
        for invalid in (bad.getvalue(),b'fake',b'PNG'):
            with self.assertRaises(ValueError):
                _image(invalid)

    def test_changes_only_one_scope_and_rejects_stale_or_player_shared_write(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp)
            mod=root/env.SHARED
            mod.mkdir(parents=True)
            (mod/'mod.ini').write_text('[mod]\nenvironment_api=1\nenabled=1\n[settings]\nLighting=cinematic-high\n')
            client={'id':'test','role':'client','name':'test','path':temp,'runtime_mode':'player'}
            class Workspace:
                settings={'hosts':[client]}
                def host(self,_):return client
                def _change_lease(self):return nullcontext()
            service=MapEnvironment(Workspace())
            def req(method,**body):
                return service.request(method,'/api/environment',body,{})
            scene={'key':'map','kind':'outdoor','author':{}}
            with patch.object(lighting_cache,'prepare',return_value={'catalogue':[scene],'scenes':1}):
                original=req('GET')
                params=dict(host='test',revision=original['revision'],policy={'maps':{'map':{'weather':'rain'}}})
                with self.assertRaises(ValueError):
                    req('POST',scope='owner',**params)
                new=req('POST',scope='personal',**params)
                self.assertNotEqual(new['revision'],original['revision'])
                self.assertFalse((mod/'environment.json').exists())
                self.assertEqual(new['maps'][0]['effective']['weather'],'rain')
                with self.assertRaises(storage.Conflict):
                    req('POST',scope='personal',**params)
                prior=(root/env.LOCAL/'environment.json').read_bytes()
                with patch.object(lighting_cache,'prepare',side_effect=[{'catalogue':[scene]},{'build_error':'invalid'},{}]):
                    with self.assertRaises(ValueError):
                        req('POST',host='test',scope='personal',revision=new['revision'],policy={})
                self.assertEqual((root/env.LOCAL/'environment.json').read_bytes(),prior)
