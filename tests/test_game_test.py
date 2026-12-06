from pathlib import Path
import configparser
import copy
import contextlib
import importlib.util
import io
import json
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("game_test", ROOT / "tools/game_test.py")
game_test = importlib.util.module_from_spec(spec)
spec.loader.exec_module(game_test)
REAL_QUIET_RUNTIME=game_test.QuietRuntime


TEST_MANIFEST = """[mod]
id=game_test_client
category=development
feature=game-test
channel=experimental
activation=manual
name=fixture observer
version=0.1.0
api=1
dll=game_test_client.dll
enabled=0
order=1000
hosts=GOnline-54BE1568-00C97000
requires=game.app,test.client_init,test.client_update,test.client_set_state
"""

MATCH_MANIFEST = """[mod]
id=match_ai
category=gameplay
feature=pvp-ai
channel=beta
activation=room-title
name=normal match AI
version=0.1.0
api=1
dll=match_ai.dll
order=110
hosts=GOnline-54BE1568-00C97000
requires=game.app,match.runtime
"""

OTHER_MANIFEST = """[mod]
id=other_mod
category=gameplay
feature=other
name=preserved addon
version=1
api=1
dll=other_mod.dll
hosts=*
"""


class RoomTitlePlanTests(unittest.TestCase):
    def test_style_preview_is_bounded_to_one_native_create_and_capture(self):
        for mode in ('pvp', 'mission'):
            plan = {'room_titles_only': True, 'room_style_preview': mode, 'play_unit_uid': 123}
            self.assertEqual(game_test.required_cases_for_plan(plan), game_test.FLOW_CASES[:3] + (
                'setup.active_unit', f'room_titles.{mode}.create', f'room_style.{mode}.preview'))
            self.assertEqual(game_test.metadata_suite_for_plan(plan), 'native-room-style-preview')
        for mode in ('', 'team', '3d', True, 1):
            with self.assertRaises(game_test.GameTestError):
                game_test.required_flow_cases('1', room_titles_only=True, room_style_preview=mode)
        with self.assertRaises(game_test.GameTestError):
            game_test.required_flow_cases('1', room_style_preview='pvp')

    def test_standalone_entry_resolves_runtime_helpers_outside_the_checkout(self):
        with tempfile.TemporaryDirectory() as temporary:
            probe = "import runpy,sys;runpy.run_path(sys.argv[1],run_name='standalone_probe');import tools.game_test_environment;print('runtime helpers resolved')"
            result = game_test.subprocess.run(
                [game_test.sys.executable, '-I', '-c', probe, str(Path(game_test.__file__).resolve())],
                cwd=temporary, capture_output=True, text=True, timeout=60)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn('runtime helpers resolved', result.stdout)

    def test_room_title_scope_requires_every_surface_and_leave(self):
        cases=game_test.required_flow_cases('1',room_titles_only=True)
        self.assertEqual(cases,game_test.FLOW_CASES[:3]+tuple('room_titles.'+x for x in (
            'pvp.create','pvp.rename','pvp.leave','grid.create','grid.rename','grid.leave','mission.create','mission.rename','mission.leave','team.create','team.native_view','team.leave','start.create','start.rename','start')))
    def test_room_title_fixture_can_select_an_existing_owned_unit(self):
        normal=game_test.required_flow_cases('1',room_titles_only=True)
        selected=game_test.required_flow_cases('1',play_unit_uid=123,room_titles_only=True)
        self.assertEqual(selected,normal[:3]+('setup.active_unit',)+normal[3:])

    def test_disabled_retained_diagnostic_uses_native_manifest_encoding(self):
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/'mod.ini'
            path.write_text('[mod]\nenabled=0\nrequires=retired.probe\n',encoding='utf-16')
            self.assertFalse(game_test.manifest_enabled(path))
            path.write_text('[mod]\nenabled=1\n[settings]\nenabled=0\n[settings]\nlegacy=1\n',encoding='utf-8')
            self.assertTrue(game_test.manifest_enabled(path))

    def test_room_title_scope_cannot_be_combined_with_other_operations(self):
        with self.assertRaises(game_test.GameTestError):
            game_test.required_flow_cases('1',pages_only=True,room_titles_only=True)


class FakeProcess:
    next_pid = 5100

    def __init__(self, *_args, **_kwargs):
        self.pid = FakeProcess.next_pid
        FakeProcess.next_pid += 1
        self.killed = False
        self.returncode = None

    def poll(self):
        return -9 if self.killed else self.returncode

    def kill(self):
        self.killed = True
        self.returncode = -9

    def wait(self, timeout=None):
        return self.returncode if self.returncode is not None else 0


class OwnedProcessExitTests(unittest.TestCase):
    def test_pending_termination_is_confirmed_without_terminating_twice(self):
        process=mock.Mock();process.poll.side_effect=[None,1]
        process.wait.side_effect=[game_test.subprocess.TimeoutExpired('owned',30),1]
        self.assertEqual(game_test.stop_owned_entry_process(process),1)
        process.kill.assert_called_once_with()
        self.assertEqual(process.wait.call_args_list,[mock.call(timeout=30),mock.call(timeout=30)])

    def test_denied_repeated_termination_still_requires_confirmed_exit(self):
        process=mock.Mock();process.poll.side_effect=[None,1]
        process.kill.side_effect=PermissionError('termination already pending')
        process.wait.return_value=1
        self.assertEqual(game_test.stop_owned_entry_process(process),0)
        process.wait.assert_called_once_with(timeout=30)

    def test_exhausted_exit_budget_remains_a_cleanup_failure(self):
        process=mock.Mock();process.poll.return_value=None
        process.wait.side_effect=game_test.subprocess.TimeoutExpired('owned',30)
        with self.assertRaises(game_test.subprocess.TimeoutExpired):
            game_test.stop_owned_entry_process(process)
        self.assertEqual(process.wait.call_count,2)
        process.kill.assert_called_once_with()


class FakeStartupEvent:
    def __enter__(self):
        return self

    def __exit__(self, *_exc):
        return None


class FakeQuietRuntime:
    def __init__(self,metadata,receipt_dir):self.metadata=metadata
    def start(self):game_test.validate_muted_audio(Path(self.metadata['client']['root']))
    def spawn(self,arguments,**kwargs):return game_test.subprocess.Popen(arguments,**kwargs)
    def verify(self,pid):
        return {'verified':True,'foreground_safe':True,'pid':pid,'desktop':'offline-fixture',
                'audio_muted':True,'firewall_verified':True}
    def close(self):return {'status':'closed','cleanup':{'status':'removed'}}


class GameTestRunnerTests(unittest.TestCase):
    def test_retained_addon_uses_its_matching_fragment_and_skips_disabled_diagnostic(self):
        base=self.root/'symbols.ini';staged=self.root/'staged.ini'
        text='[host]\nimage=GOnline.exe\ntimestamp=0x54BE1568\nsize_of_image=0x00C97000\n'
        base.write_text(text);staged.write_text(text)
        addon=self.root/'addon';addon.mkdir()
        manifest=addon/'mod.ini';manifest.write_text('[mod]\nid=addon\nenabled=1\nrequires=addon.call\n')
        fragment=addon/'symbols.fragment.ini';fragment.write_text(text+'[addon.call]\nkind=code\nrva=0x1234\nexpect=55 8B EC 90 90\n')
        diagnostic=self.root/'diagnostic.ini';diagnostic.write_text('[mod]\nenabled=0\nrequires=missing.disabled\n')
        game_test.merge_retained_addon_symbols(staged,base,[manifest,diagnostic])
        self.assertNotIn('addon.call',game_test.read_ini(base))
        consumer=self.root/'consumer.ini';consumer.write_text('[mod]\nid=consumer\nrequires=addon.call\n')
        with self.assertRaisesRegex(game_test.GameTestError,'lack required sections: addon.call'):
            game_test.merge_retained_addon_symbols(staged,base,[manifest,consumer])
        base.write_text(text);fragment.write_text(text.replace('0x54BE1568','0x11111111')+'[addon.call]\nkind=data\nrva=0\n')
        with self.assertRaisesRegex(game_test.GameTestError,'does not match'):
            game_test.merge_retained_addon_symbols(staged,base,[manifest])

    def test_friends_scope_is_bound_to_native_session_and_exclusive(self):
        run_dir=self.prepare('friends-only',friends_only=True)
        meta=self.metadata(run_dir)
        expected=game_test.FLOW_CASES[:3]+('friends.session',)
        self.assertEqual(meta['suite'],'native-friends')
        self.assertEqual(game_test.required_flow_cases('1',friends_only=True),expected)
        self.assertEqual(game_test.read_ini(run_dir/'client/sdgo/gametest/run.ini')['run']['required_cases'],','.join(expected))
        self.assertEqual(game_test.validate_metadata(run_dir)['plan'],meta['plan'])
        meta['plan']['friends_only']=False
        (run_dir/'run.json').write_text(json.dumps(meta),encoding='utf-8')
        with self.assertRaises(game_test.GameTestError):game_test.validate_metadata(run_dir)
        with self.assertRaises(game_test.GameTestError):
            game_test.required_flow_cases('1',bootstrap_only=True,friends_only=True)
        for scope in ({'mission_mode':5},{'play_unit_uid':1},{'collection_draw':True},{'shop_catalog':True}):
            with self.subTest(scope=scope),self.assertRaises(game_test.GameTestError):
                game_test.required_flow_cases('1',friends_only=True,**scope)

    def test_mission_friend_scope_seals_zero_wingmen_import_and_rejects_tampering(self):
        profile = game_test.read_ini(self.account_profile)
        profile['registration']['state'] = 'existing_account'
        game_test.write_ini(self.account_profile, profile)
        staged = self.stage / 'client/sdgo/mods/room_titles'
        staged.mkdir()
        (staged / 'room_titles.dll').write_bytes(b'extended title fixture')
        (staged / 'mod.ini').write_text(
            '[mod]\nid=room_titles\ncategory=gameplay\nfeature=room-titles\n'
            f'version=0.2.4\ndll=room_titles.dll\nhosts={game_test.HOST_KEY}\nenabled=0\n',
            encoding='ascii',
        )
        run_dir = self.prepare(
            'mission-friends',
            mission_mode=5,
            mission_game_mode_id=88072,
            mission_ai_count=0,
            friends_only=True,
        )
        metadata = self.metadata(run_dir)
        public = game_test.read_public_plan(run_dir / 'client')
        expected = game_test.FLOW_CASES[:3] + ('friends.session',)
        sealed = game_test.read_ini(run_dir / 'client/sdgo/gametest/run.ini')['run']
        self.assertEqual(metadata['suite'], 'native-friends')
        self.assertEqual(public['friends_only'], True)
        self.assertEqual(public['mission_game_mode_id'], 88072)
        self.assertEqual(public['mission_ai_count'], 0)
        self.assertEqual(game_test.required_cases_for_plan(public), expected)
        self.assertEqual(sealed['required_cases'], ','.join(expected))
        self.assertEqual(sealed['friends_only'], '1')
        self.assertEqual(game_test.validate_metadata(run_dir)['plan'], metadata['plan'])

        config_path = run_dir / 'client/sdgo/gametest/run.ini'
        config = game_test.read_ini(config_path)
        config['run']['friends_only'] = '0'
        game_test.write_ini(config_path, config)
        with self.assertRaises(game_test.GameTestError):
            game_test.validate_metadata(run_dir)

        invalid = (
            ('wingmen', {'mission_mode': 5, 'mission_game_mode_id': 88072, 'friends_only': True}),
            ('no-id', {'mission_mode': 5, 'mission_ai_count': 0, 'friends_only': True}),
            ('owned-unit', {
                'mission_mode': 5, 'mission_game_mode_id': 88072, 'mission_ai_count': 0,
                'play_unit_uid': 1, 'friends_only': True,
            }),
        )
        for name, scope in invalid:
            with self.subTest(scope=name), self.assertRaises(game_test.GameTestError):
                self.prepare('mission-friends-' + name, **scope)

    def test_real_manifest_merges_the_optional_production_observer_profile_alias(self):
        # An older normal installation may have only flow.profile_pointer.
        # match_ai binds game.profile_pointer optionally, but the real test
        # needs it to identify the authenticated pilot and the local team.
        with tempfile.TemporaryDirectory() as directory:
            copied = Path(directory) / "symbols.ini"
            copied.write_text("[host]\nimage=GOnline.exe\n[flow.profile_pointer]\nkind=data\nrva=old\n")
            game_test.merge_required_symbols(
                ROOT / "symbols" / f"{game_test.HOST_KEY}.ini",
                copied,
                [ROOT / "mods/game_test_client/mod.ini", ROOT / "mods/match_ai/mod.ini"],
            )
            merged = game_test.read_ini(copied)
            self.assertIn("game.profile_pointer", merged)
            self.assertEqual(merged["game.profile_pointer"]["rva"], merged["flow.profile_pointer"]["rva"])

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        git_source_patch = mock.patch.object(
            game_test,
            "git_source_ref",
            return_value={"commit": "0" * 40, "dirty": False},
        )
        git_source_patch.start()
        self.addCleanup(git_source_patch.stop)
        quiet_patch=mock.patch.object(game_test,'QuietRuntime',FakeQuietRuntime)
        quiet_patch.start();self.addCleanup(quiet_patch.stop)
        self.template = self.root / "normal-client"
        self.stage = self.root / "stage"
        self.account_profile = self.root / "persistent" / "account.ini"
        self.template.mkdir()
        self.account_profile.parent.mkdir()
        self.account_profile.write_text(
            """[account]
username=ReuseA1234
password=ReusePass123

[registration]
state=auth_accepted
"""
        )
        self.make_normal_client()
        self.make_stage()

    def tearDown(self):
        self.temp.cleanup()

    def make_normal_client(self):
        (self.template / "GOnline.exe").write_bytes(b"normal-game")
        (self.template / "3_SD敢达快速启动.exe").write_bytes(b"normal-launcher")
        (self.template / "配置文件.ini").write_text("[server]\nhost=127.0.0.1\nport=5001\n")
        (self.template / "config.xml").write_text('<Config><Sound><BGMVolume Value="22" use="true"/>'
            '<EffectVolume Value="22" use="true"/><VoiceVolume Value="56" use="true"/></Sound></Config>')
        (self.template / "d3d9.dll").write_bytes(b"normal-loader")
        (self.template / "SDPlus.dll").write_bytes(b"normal-localization")
        (self.template / "GPackData.zpk").write_bytes(b"normal-assets")
        (self.template / "BGM").mkdir()
        (self.template / "BGM" / "theme.ogg").write_bytes(b"music")
        (self.template / "old.log").write_text("do not clone")

        sdgo = self.template / "sdgo"
        (sdgo / "mods" / "match_ai").mkdir(parents=True)
        (sdgo / "mods" / "match_ai" / "match_ai.dll").write_bytes(b"normal-match-ai")
        (sdgo / "mods" / "match_ai" / "mod.ini").write_text(MATCH_MANIFEST)
        (sdgo / "mods" / "other_mod").mkdir()
        (sdgo / "mods" / "other_mod" / "other_mod.dll").write_bytes(b"other-addon")
        (sdgo / "mods" / "other_mod" / "mod.ini").write_text(OTHER_MANIFEST)
        (sdgo / "symbols").mkdir()
        (sdgo / "symbols" / f"{game_test.HOST_KEY}.ini").write_text(
            """[host]
image=GOnline.exe
timestamp=old

[game.app]
kind=data
rva=old

[match.runtime]
kind=code
rva=old

[other.symbol]
kind=data
rva=kept
"""
        )
        (sdgo / "gametest" / "private").mkdir(parents=True)
        (sdgo / "gametest" / "events.jsonl").write_text("stale")
        (sdgo / "gametest" / "private" / "account.ini").write_text("stale-secret")
        (sdgo / "logs").mkdir()
        (sdgo / "logs" / "sdgo.log").write_text("stale log")
        (sdgo / "core.dll").write_bytes(b"normal-core")
        (sdgo / "sdgo.ini").write_text(
            """[core]
log_level=1
[categories]
gameplay=0
development=0
[features]
pvp-ai=0
game-test=0
[mods]
match_ai=0
other_mod=1
"""
        )

    def make_stage(self):
        client = self.stage / "client"
        observer = client / "sdgo" / "mods" / "game_test_client"
        observer.mkdir(parents=True)
        (client / "d3d9.dll").write_bytes(b"stage-loader")
        (client / "sdgo" / "core.dll").write_bytes(b"stage-core")
        (client / "sdgo" / "sdgo.ini").write_text("[core]\nlog_level=0\n")
        (observer / "game_test_client.dll").write_bytes(b"actual-observer")
        (observer / "mod.ini").write_text(TEST_MANIFEST)
        symbols = client / "sdgo" / "symbols"
        symbols.mkdir()
        (symbols / f"{game_test.HOST_KEY}.ini").write_text(
            """[host]
image=GOnline.exe
timestamp=new

[game.app]
kind=data
rva=new-app

[match.runtime]
kind=code
rva=new-match

[test.client_init]
kind=code
rva=init

[test.client_update]
kind=code
rva=update

[test.client_set_state]
kind=code
rva=state
"""
        )

    def prepare(self, name="run", **kwargs):
        path = self.root / name
        kwargs.setdefault("account_profile", self.account_profile)
        game_test.prepare(self.template, self.stage, path, **kwargs)
        return path

    def metadata(self, run_dir):
        return game_test.read_json(run_dir / "run.json")

    def test_unit_package_is_installed_before_runtime_hashes_are_sealed(self):
        package=self.root/'unit-candidate.zip';package.write_bytes(b'candidate package fixture')
        existing=self.template/'sdgo/mods/unit_catalog';existing.mkdir()
        old=b'[mod]\nid=unit_catalog\ncategory=gameplay\nfeature=unit-import\nversion=0.3.0\ndll=unit_catalog.dll\nhosts=*\nenabled=1\n'
        (existing/'mod.ini').write_bytes(old);(existing/'unit_catalog.dll').write_bytes(b'old unit program')
        staged=self.stage/'client/sdgo/mods/unit_catalog';staged.mkdir()
        (staged/'mod.ini').write_bytes(old.replace(b'0.3.0',b'0.4.0'));(staged/'unit_catalog.dll').write_bytes(b'new unit program')
        def install(client,raw):
            self.assertEqual(package.read_bytes(),raw)
            self.assertEqual(old,(client/'sdgo/mods/unit_catalog/mod.ini').read_bytes())
            self.assertEqual(b'old unit program',(client/'sdgo/mods/unit_catalog/unit_catalog.dll').read_bytes())
            target=client/'sdgo/mods/unit_catalog/catalog.bin'
            target.write_bytes(b'candidate native records')
            return {'receipt':{'revision':'fixture-revision'}}
        with mock.patch('owner.units.deployment.install_package',side_effect=install):
            run=self.prepare(unit_package=package)
        metadata=self.metadata(run);relative='sdgo/mods/unit_catalog/catalog.bin'
        self.assertEqual('fixture-revision',metadata['unit_package']['revision'])
        self.assertEqual(game_test.sha256(run/'client'/relative),metadata['client']['immutable_hashes'][relative])
        self.assertFalse((self.template/relative).exists())
        game_test.verify_hashes(metadata)
        (run/'client'/relative).write_bytes(b'changed after seal')
        with self.assertRaises(game_test.GameTestError):game_test.verify_hashes(metadata)

    def test_client_content_package_does_not_replace_selected_staged_programme(self):
        package=self.root/'map-content.zip';package.write_bytes(b'content package fixture')
        installed=self.template/'sdgo/mods/map_catalog';installed.mkdir()
        manifest=('[mod]\nid=map_catalog\ncategory=gameplay\nfeature=map-import\nversion=0.2.0\ndll=map_catalog.dll\n'
                  f'hosts={game_test.HOST_KEY}\nenabled=1\nconfig_files=catalog.bin\n').encode()
        (installed/'mod.ini').write_bytes(manifest)
        (installed/'map_catalog.dll').write_bytes(b'formal programme')
        staged=self.stage/'client/sdgo/mods/map_catalog';staged.mkdir()
        (staged/'mod.ini').write_bytes(manifest.replace(b'0.2.0',b'0.3.0'))
        (staged/'map_catalog.dll').write_bytes(b'selected candidate programme')
        (staged/'catalog.bin').write_bytes(b'stale staged authored records')
        (staged/'missions.lua').write_bytes(b'stale staged authored mission')
        (staged/'manager.json').write_text(json.dumps({'configuration_files': ['missions.lua']}))
        def import_content(workspace,host,_payload):
            target=Path(workspace.host(host)['path'])/'sdgo/mods/map_catalog'
            target.joinpath('map_catalog.dll').write_bytes(b'authoring programme')
            target.joinpath('definitions.json').write_bytes(b'authored map records')
            target.joinpath('catalog.bin').write_bytes(b'new package native records')
            target.joinpath('missions.lua').write_bytes(b'new package mission script')
        with mock.patch('manager.packages.import_client',side_effect=import_content):
            run=self.prepare(client_packages=(package,), extra_mods=('map_catalog',))
        target=run/'client/sdgo/mods/map_catalog'
        self.assertEqual(b'selected candidate programme',(target/'map_catalog.dll').read_bytes())
        self.assertEqual(b'authored map records',(target/'definitions.json').read_bytes())
        self.assertEqual(b'new package native records',(target/'catalog.bin').read_bytes())
        self.assertEqual(b'new package mission script',(target/'missions.lua').read_bytes())
        self.assertEqual(
            game_test.sha256(target/'map_catalog.dll'),
            self.metadata(run)['client']['immutable_hashes']['sdgo/mods/map_catalog/map_catalog.dll'])

    def test_scoped_presets_follow_programme_staging_and_are_sealed_without_replacing_primary(self):
        installed=self.template/'sdgo/mods/unit_catalog';installed.mkdir()
        manifest=(f'[mod]\nid=unit_catalog\ndll=unit_catalog.dll\nhosts={game_test.HOST_KEY}\n'
                  'category=gameplay\nfeature=unit-import\nversion=0.6.0\nenabled=1\nconfig_files=catalog.bin\n').encode()
        (installed/'mod.ini').write_bytes(manifest);(installed/'unit_catalog.dll').write_bytes(b'old programme')
        (installed/'catalog.bin').write_bytes(b'primary owner content')
        staged=self.stage/'client/sdgo/mods/unit_catalog';staged.mkdir()
        (staged/'mod.ini').write_bytes(manifest);(staged/'unit_catalog.dll').write_bytes(b'new programme')
        publication=self.root/'preset-publication';(publication/'package').mkdir(parents=True)
        (publication/'package/manifest.json').write_bytes(b'fixture hash-bound publication')
        loaded=SimpleNamespace(root=publication,revision='preset-r2')
        def install(client,folder,fingerprint):
            self.assertEqual(publication,folder)
            self.assertEqual(game_test.sha256(publication/'package/manifest.json'),fingerprint)
            module=client/'sdgo/mods/unit_catalog'
            self.assertEqual(b'new programme',(module/'unit_catalog.dll').read_bytes())
            self.assertEqual(b'primary owner content',(module/'catalog.bin').read_bytes())
            scope=module/'presets';scope.mkdir();(scope/'catalog.bin').write_bytes(b'new scoped records')
            return {'installed':True,'revision':'preset-r2'}
        with mock.patch('owner.units.batch_server.load_publication',return_value=loaded), \
             mock.patch('owner.units.preset_install.install',side_effect=install):
            run=self.prepare(unit_presets=publication,extra_mods=('unit_catalog',))
        metadata=self.metadata(run);relative='sdgo/mods/unit_catalog/presets/catalog.bin'
        self.assertEqual('preset-r2',metadata['unit_presets']['revision'])
        self.assertEqual(game_test.sha256(run/'client'/relative),metadata['client']['immutable_hashes'][relative])
        self.assertFalse((installed/'presets').exists())
        game_test.verify_hashes(metadata)
        (run/'client'/relative).write_bytes(b'changed scoped data after seal')
        with self.assertRaises(game_test.GameTestError):game_test.verify_hashes(metadata)

    def test_missing_unit_candidate_is_rejected_before_client_copy(self):
        with self.assertRaises(game_test.GameTestError):self.prepare(unit_package=self.root/'missing.zip')
        self.assertFalse((self.root/'run').exists())

    def test_sealed_unit_package_is_not_preceded_by_an_unowned_staged_manifest(self):
        package=self.root/'units.zip';package.write_bytes(b'unit package fixture')
        staged=self.stage/'client/sdgo/mods/unit_catalog';staged.mkdir()
        manifest=('[mod]\nid=unit_catalog\ncategory=gameplay\nfeature=unit-import\nversion=1\n'
                  f'dll=unit_catalog.dll\nhosts={game_test.HOST_KEY}\nenabled=1\n').encode()
        (staged/'mod.ini').write_bytes(manifest);(staged/'unit_catalog.dll').write_bytes(b'staged programme')
        def install(client,payload):
            self.assertEqual(package.read_bytes(),payload)
            target=client/'sdgo/mods/unit_catalog'
            self.assertFalse((target/'mod.ini').exists())
            target.mkdir(parents=True,exist_ok=True)
            (target/'mod.ini').write_bytes(manifest+b'files=catalog.bin\n')
            (target/'unit_catalog.dll').write_bytes(b'sealed programme')
            (target/'catalog.bin').write_bytes(b'authored catalog')
            return {'receipt':{'revision':'fixture'}}
        with mock.patch('owner.units.deployment.install_package',side_effect=install):
            run=self.prepare(unit_package=package,extra_mods=('unit_catalog',))
        target=run/'client/sdgo/mods/unit_catalog'
        self.assertEqual(b'sealed programme',(target/'unit_catalog.dll').read_bytes())
        self.assertEqual('1',game_test.read_ini(run/'client/sdgo/sdgo.ini')['mods']['unit_catalog'])

    def test_zero_wingmen_import_requires_the_client_extended_title_provider(self):
        profile = game_test.read_ini(self.account_profile)
        profile['registration']['state'] = 'existing_account'
        game_test.write_ini(self.account_profile, profile)
        settings = game_test.read_ini(self.template / 'sdgo/sdgo.ini')
        settings['features']['room-titles'] = '0'
        game_test.write_ini(self.template / 'sdgo/sdgo.ini', settings)
        staged = self.stage / 'client/sdgo/mods/room_titles'
        staged.mkdir()
        (staged / 'room_titles.dll').write_bytes(b'extended title fixture')
        (staged / 'mod.ini').write_text(
            '[mod]\nid=room_titles\ncategory=gameplay\nfeature=room-titles\n'
            f'version=0.2.4\ndll=room_titles.dll\nhosts={game_test.HOST_KEY}\nenabled=0\n', encoding='ascii')
        run = self.prepare(mission_mode=5, mission_game_mode_id=88072, mission_ai_count=0)
        mod = game_test.read_ini(run / 'client/sdgo/mods/room_titles/mod.ini')
        gates = game_test.read_ini(run / 'client/sdgo/sdgo.ini')
        self.assertEqual(mod['mod']['enabled'], '1')
        self.assertEqual(gates['mods']['room_titles'], '1')
        self.assertEqual(gates['features']['room-titles'], '1')
        with self.assertRaisesRegex(game_test.GameTestError, 'room_titles'):
            self.prepare('disabled-provider', mission_mode=5, mission_game_mode_id=88072,
                         mission_ai_count=0, disabled_mods=('room_titles',))
        self.assertFalse((self.root / 'disabled-provider').exists())

    def test_room_style_preview_roundtrips_through_the_sealed_job(self):
        for mode in ('pvp', 'mission'):
            run_dir = self.prepare('style-' + mode, room_titles_only=True, room_style_preview=mode)
            metadata = self.metadata(run_dir)
            public = game_test.read_public_plan(run_dir / 'client')
            self.assertEqual(public['room_style_preview'], mode)
            self.assertEqual(metadata['plan']['room_style_preview'], mode)
            self.assertEqual(metadata['suite'], 'native-room-style-preview')
            self.assertEqual(game_test.required_cases_for_plan(public)[-1], f'room_style.{mode}.preview')

    def private_account(self, run_dir):
        parser = configparser.ConfigParser()
        parser.read(run_dir / "client" / "sdgo" / "gametest" / "private" / "account.ini")
        return parser

    def event(self, metadata, event, case="", status="running", message="", pid=5100):
        return {
            "run_id": metadata["run_id"],
            "role": "client",
            "event": event,
            "case": case,
            "status": status,
            "message": message,
            "host_key": game_test.HOST_KEY,
            "pid": pid,
            "image_path": metadata["client"]["game"],
            "duration_ms": 1,
        }

    def write_events(
        self,
        run_dir,
        cases=(),
        *,
        include_end=False,
        pid=5100,
        end_status="pass",
        selection=None,
    ):
        metadata = self.metadata(run_dir)
        events = [self.event(metadata, "run_begin", pid=pid)]
        if selection is not None:
            observation = self.event(
                metadata,
                "observation",
                status="info",
                message="native automatic server/channel selection observed",
                pid=pid,
            )
            observation.update(selection)
            events.append(observation)
        for case_id in cases:
            events.append(self.event(metadata, "case_end", case_id, "pass", pid=pid))
        if include_end:
            events.append(self.event(metadata, "run_end", status=end_status, pid=pid))
        Path(metadata["client"]["events"]).write_text(
            "".join(json.dumps(event) + "\n" for event in events),
            encoding="utf-8",
        )

    def set_execution(self, run_dir, pid=5100, status="completed"):
        metadata = self.metadata(run_dir)
        metadata["execution"] = {
            "started_utc": "start",
            "finished_utc": "finish",
            "entry_pid": pid,
            "game_pid": pid,
            "game_image_path": metadata["client"]["game"],
            "status": status,
            "timed_out": False,
            "error": None,
            "network_verified": {"verified":True,"pid":pid,"remote_ipv4":metadata['plan']['target_host'],
                                 "remote_port":metadata['plan']['login_port']},
            "quiet_verified":{'verified':True,'foreground_safe':True,'pid':pid,'audio_muted':True,'firewall_verified':True},
            "quiet_cleanup":{'status':'closed','cleanup':{'status':'removed'}},
        }
        game_test.atomic_write(run_dir / "run.json", json.dumps(metadata))

    def test_prepare_clones_normal_client_and_only_overlays_observer(self):
        run_dir = self.prepare()
        client = run_dir / "client"
        self.assertEqual((client / "GOnline.exe").read_bytes(), b"normal-game")
        self.assertFalse((client / "3_SD敢达快速启动.exe").exists())
        self.assertEqual((self.template / "3_SD敢达快速启动.exe").read_bytes(), b"normal-launcher")
        self.assertTrue((client / "配置文件.ini").is_file())
        self.assertEqual((client / "BGM" / "theme.ogg").read_bytes(), b"music")
        self.assertFalse((client / "old.log").exists())
        self.assertEqual((client / "d3d9.dll").read_bytes(), b"normal-loader")
        self.assertEqual((client / "sdgo" / "core.dll").read_bytes(), b"stage-core")
        self.assertEqual((self.template / "sdgo" / "core.dll").read_bytes(), b"normal-core")
        self.assertEqual(
            (client / "sdgo" / "mods" / "match_ai" / "match_ai.dll").read_bytes(),
            b"normal-match-ai",
        )
        self.assertEqual(
            (client / "sdgo" / "mods" / "other_mod" / "other_mod.dll").read_bytes(),
            b"other-addon",
        )
        self.assertEqual(
            (client / "sdgo" / "mods" / "game_test_client" / "game_test_client.dll").read_bytes(),
            b"actual-observer",
        )
        self.assertFalse((client / "sdgo" / "gametest" / "events.jsonl").exists())
        self.assertEqual((self.template / "sdgo" / "gametest" / "events.jsonl").read_text(), "stale")

    def test_prepare_binds_the_staged_loader_only_when_explicitly_requested(self):
        run_dir = self.prepare("staged-loader", bind_staged_loader=True)
        copied = run_dir / "client" / "d3d9.dll"
        self.assertEqual(copied.read_bytes(), b"stage-loader")
        self.assertEqual((self.template / "d3d9.dll").read_bytes(), b"normal-loader")
        metadata = self.metadata(run_dir)
        self.assertEqual(
            metadata["client"]["immutable_hashes"]["d3d9.dll"],
            game_test.sha256(self.stage / "client" / "d3d9.dll"),
        )
        game_test.verify_hashes(metadata)

    def test_prepare_disables_an_installed_mod_without_mutating_the_template(self):
        source_manifest = self.template / "sdgo" / "mods" / "other_mod" / "mod.ini"
        source_settings = self.template / "sdgo" / "sdgo.ini"
        manifest_before = source_manifest.read_bytes()
        settings_before = source_settings.read_bytes()

        run_dir = self.prepare("disabled-mod", disabled_mods=("other_mod",))
        client = run_dir / "client"
        copied_manifest = client / "sdgo" / "mods" / "other_mod" / "mod.ini"
        copied_settings = client / "sdgo" / "sdgo.ini"
        self.assertEqual(
            game_test.read_ini(copied_manifest).get("mod", "enabled"),
            "0",
        )
        self.assertEqual(
            game_test.read_ini(copied_settings).get("mods", "other_mod"),
            "0",
        )
        self.assertEqual(source_manifest.read_bytes(), manifest_before)
        self.assertEqual(source_settings.read_bytes(), settings_before)

        metadata = self.metadata(run_dir)
        game_test.verify_hashes(metadata)
        copied_manifest.write_text(OTHER_MANIFEST, encoding="utf-8")
        with self.assertRaisesRegex(game_test.GameTestError, "changed"):
            game_test.verify_hashes(metadata)

    def test_prepare_merges_required_symbols_and_enables_needed_switches(self):
        run_dir = self.prepare("symbols")
        symbols = game_test.read_ini(
            run_dir / "client" / "sdgo" / "symbols" / f"{game_test.HOST_KEY}.ini"
        )
        self.assertEqual(symbols["test.client_init"]["rva"], "init")
        self.assertEqual(symbols["match.runtime"]["rva"], "new-match")
        self.assertEqual(symbols["other.symbol"]["rva"], "kept")
        settings = game_test.read_ini(run_dir / "client" / "sdgo" / "sdgo.ini")
        self.assertEqual(settings["mods"]["game_test_client"], "1")
        self.assertEqual(settings["mods"]["match_ai"], "1")
        self.assertEqual(settings["mods"]["other_mod"], "1")
        self.assertEqual(settings["features"]["pvp-ai"], "1")
        observer = game_test.read_ini(
            run_dir / "client" / "sdgo" / "mods" / "game_test_client" / "mod.ini"
        )
        self.assertEqual(observer["mod"]["enabled"], "1")

    def test_staged_production_match_ai_dll_replaces_only_owned_copy(self):
        staged = self.stage / "client" / "sdgo" / "mods" / "match_ai"
        staged.mkdir()
        (staged / "match_ai.dll").write_bytes(b"current-production-match-ai")
        (staged/'mod.ini').write_text(MATCH_MANIFEST.replace('version=0.1.0','version=0.2.0').replace('requires=game.app,match.runtime','requires=game.app,match.runtime,match.additional')+'\n[settings]\nLogLuaErrors=1\nNewSetting=1\n')
        with (self.stage/'client/sdgo/symbols'/f'{game_test.HOST_KEY}.ini').open('a') as stream:
            stream.write('\n[match.additional]\nkind=code\nrva=additional\n')
        with (self.template/'sdgo/mods/match_ai/mod.ini').open('a') as stream:
            stream.write('\n[settings]\nLogLuaErrors=0\n')
        original_manifest = (
            self.template / "sdgo" / "mods" / "match_ai" / "mod.ini"
        ).read_bytes()

        run_dir = self.prepare("staged-target")
        copied = run_dir / "client" / "sdgo" / "mods" / "match_ai"
        self.assertEqual(
            (copied / "match_ai.dll").read_bytes(),
            b"current-production-match-ai",
        )
        updated_manifest=game_test.read_ini(copied/'mod.ini')
        self.assertEqual(updated_manifest['mod']['version'],'0.2.0')
        self.assertEqual(updated_manifest['settings']['LogLuaErrors'],'0')
        self.assertEqual(updated_manifest['settings']['NewSetting'],'1')
        self.assertEqual((self.template/'sdgo/mods/match_ai/mod.ini').read_bytes(),original_manifest)
        merged=game_test.read_ini(run_dir/'client/sdgo/symbols'/f'{game_test.HOST_KEY}.ini')
        self.assertEqual(merged['match.additional']['rva'],'additional')
        self.assertEqual(
            (self.template / "sdgo" / "mods" / "match_ai" / "match_ai.dll").read_bytes(),
            b"normal-match-ai",
        )
        hashes = self.metadata(run_dir)["client"]["immutable_hashes"]
        self.assertEqual(
            hashes["sdgo/mods/match_ai/match_ai.dll"],
            game_test.sha256(copied / "match_ai.dll"),
        )

    def test_preparation_uses_current_installed_mod_dll_lua_and_keeps_private_settings(self):
        staged=self.stage/'client/sdgo/mods/other_mod';staged.mkdir()
        (staged/'mod.ini').write_text(OTHER_MANIFEST+'\n[settings]\nStrength=2\n')
        (staged/'other_mod.dll').write_bytes(b'current-master-addon')
        (staged/'policy.lua').write_text('return "current-master-policy"')
        original=self.template/'sdgo/mods/other_mod/mod.ini'
        with original.open('a') as stream:stream.write('\n[settings]\nStrength=4\n')
        run_dir=self.prepare('all-current-installed-mods');copied=run_dir/'client/sdgo/mods/other_mod'
        self.assertEqual((copied/'other_mod.dll').read_bytes(),b'current-master-addon')
        self.assertEqual((copied/'policy.lua').read_text(),'return "current-master-policy"')
        self.assertEqual(game_test.read_ini(copied/'mod.ini')['settings']['Strength'],'4')
        self.assertEqual((self.template/'sdgo/mods/other_mod/other_mod.dll').read_bytes(),b'other-addon')

    def test_two_prepares_reuse_persistent_account_without_public_credentials(self):
        first = self.prepare("private-first")
        second = self.prepare("private-second")
        first_account = self.private_account(first)
        second_account = self.private_account(second)
        username = first_account["account"]["username"]
        password = first_account["account"]["password"]
        self.assertEqual(username, "ReuseA1234")
        self.assertEqual(password, "ReusePass123")
        self.assertEqual(second_account["account"]["username"], username)
        self.assertEqual(second_account["account"]["password"], password)
        for run_dir in (first, second):
            account = self.private_account(run_dir)
            self.assertEqual(account["registration"]["retry_count"], "1")
            self.assertEqual(account["registration"]["expect_first_fail"], "0")
            public = (run_dir / "run.json").read_text()
            run_ini = (run_dir / "client" / "sdgo" / "gametest" / "run.ini").read_text()
            self.assertNotIn(username, public)
            self.assertNotIn(password, public)
            self.assertNotIn(username, run_ini)
            self.assertNotIn(password, run_ini)
            self.assertIn("account_path=private/account.ini", run_ini)

    def test_bootstrap_only_plan_does_not_claim_battle_cases(self):
        run_dir = self.prepare('bootstrap-only', bootstrap_only=True)
        meta = self.metadata(run_dir)
        self.assertEqual(meta['suite'], 'account-bootstrap')
        self.assertTrue(meta['plan']['bootstrap_only'])
        job = game_test.read_ini(Path(meta['client']['root'])/'sdgo/gametest/run.ini')
        self.assertEqual(job['run']['required_cases'], ','.join(game_test.FLOW_CASES[:3]))
        self.assertEqual(game_test.validate_metadata(run_dir)['plan'], meta['plan'])

    def test_quiet_default_mutes_only_the_copy_and_binds_the_policy(self):
        source=(self.template/'config.xml').read_bytes()
        run_dir=self.prepare('quiet-default')
        meta=self.metadata(run_dir)
        self.assertIs(meta['plan']['quiet'],True)
        game_test.validate_muted_audio(run_dir/'client')
        self.assertEqual((self.template/'config.xml').read_bytes(),source)
        self.assertEqual(game_test.read_ini(run_dir/'client/sdgo/gametest/run.ini')['run']['quiet'],'1')
        meta['plan']['quiet']=False
        game_test.atomic_write(run_dir/'run.json',json.dumps(meta))
        with self.assertRaises(game_test.GameTestError):game_test.validate_metadata(run_dir)

    def test_random_loadout_retains_native_title_limit_and_immutable_plan(self):
        run_dir=self.prepare('random-loadout',random_loadout=True)
        meta=self.metadata(run_dir)
        self.assertEqual(len(meta['plan']['room_title'].encode('ascii')),20)
        self.assertEqual(meta['plan']['room_title'],f"{meta['plan']['title_nonce']} !ai e2 a1 !rand")
        self.assertTrue(game_test.validate_metadata(run_dir)['plan']['random_loadout'])
        meta['plan']['random_loadout']=False
        game_test.atomic_write(run_dir/'run.json',json.dumps(meta))
        with self.assertRaises(game_test.GameTestError):game_test.validate_metadata(run_dir)
        with self.assertRaises(game_test.GameTestError):self.prepare('random-pages',pages_only=True,random_loadout=True)

    def test_coordinated_actor_random_title_round_trips_without_claiming_battle_acceptance(self):
        run_dir=self.prepare('coordinated-random',friends_only=True,random_loadout=True,
                             expected_ai=4,ai_allies=2,mode_sequence='3')
        meta=game_test.validate_metadata(run_dir)
        self.assertEqual(meta['suite'],'native-friends')
        self.assertTrue(meta['plan']['friends_only'])
        self.assertTrue(meta['plan']['random_loadout'])
        self.assertTrue(meta['plan']['room_title'].endswith(' !rand'))
        self.assertEqual(game_test.read_public_plan(run_dir/'client'),meta['plan'])
        self.assertEqual(game_test.required_flow_cases('3',friends_only=True),
                         game_test.FLOW_CASES[:3]+('friends.session',))
        meta['plan']['random_loadout']=False
        game_test.atomic_write(run_dir/'run.json',json.dumps(meta))
        with self.assertRaises(game_test.GameTestError):game_test.validate_metadata(run_dir)

    def test_random_hard_reuses_exact_server_session_with_a_distinct_twenty_byte_title(self):
        binding={'run_id':'00000000-0000-0000-0000-000000000004','nonce':'cafe','pids':[1234],'room_suffix':'b'}
        run_dir=self.prepare('random-hard-server-session',expected_ai=7,ai_difficulty='Hard',random_loadout=True,server_session=binding)
        meta=game_test.validate_metadata(run_dir)
        self.assertEqual(meta['plan']['room_title'],'cafeb !ai hard !rand')
        self.assertEqual(len(meta['plan']['room_title'].encode('ascii')),20)
        self.assertEqual(meta['plan']['title_nonce'],'cafeb')
        self.assertEqual(meta['server_session'],binding)
        for invalid in ['', 'bb', 'G']:
            with self.subTest(suffix=invalid),self.assertRaises(game_test.GameTestError):
                self.prepare('bad-random-server-'+str(len(invalid))+invalid,expected_ai=7,ai_difficulty='Hard',random_loadout=True,server_session={**binding,'room_suffix':invalid})

    def test_ai_pool_level_uses_compact_sealed_one_ai_title(self):
        run_dir = self.prepare('ai-pool-level', expected_ai=1, ai_pool_level=4)
        meta = self.metadata(run_dir)
        plan = meta['plan']
        self.assertEqual(plan['ai_pool_level'], 4)
        self.assertRegex(plan['room_title'], r'^gt[0-9a-f]{4} !ai1 lv4$')
        run = game_test.read_ini(
            run_dir/'client/sdgo/gametest/run.ini'
        )['run']
        self.assertEqual(run['ai_pool_level'], '4')
        self.assertEqual(game_test.validate_metadata(run_dir)['plan'], plan)

        reused = self.prepare(
            'ai-pool-level-reused',
            expected_ai=1,
            ai_pool_level=4,
            server_session={
                'run_id': '00000000-0000-0000-0000-000000000001',
                'nonce': 'gtbeef',
                'pids': [1234],
            },
        )
        reused_plan = self.metadata(reused)['plan']
        self.assertRegex(
            reused_plan['room_title'],
            r'^gtbeef[0-9a-f]{4} !ai1 lv4$',
        )
        self.assertEqual(len(reused_plan['room_title'].encode('ascii')), 19)
        game_test.validate_metadata(reused)

        meta['plan']['ai_pool_level'] = True
        game_test.atomic_write(run_dir/'run.json', json.dumps(meta))
        with self.assertRaises(game_test.GameTestError):
            game_test.validate_metadata(run_dir)
        meta['plan']['ai_pool_level'] = 4
        game_test.atomic_write(run_dir/'run.json', json.dumps(meta))
        run_path = run_dir/'client/sdgo/gametest/run.ini'
        tampered_run = game_test.read_ini(run_path)
        tampered_run['run']['ai_pool_level'] = '04'
        game_test.write_ini(run_path, tampered_run)
        with self.assertRaises(game_test.GameTestError):
            game_test.validate_metadata(run_dir)

        reused_path = reused/'client/sdgo/gametest/run.ini'
        tampered_reused = game_test.read_ini(reused_path)
        tampered_reused['run']['room_title'] = (
            tampered_reused['run']['room_title'].replace('!ai1', '!ai2')
        )
        game_test.write_ini(reused_path, tampered_reused)
        with self.assertRaises(game_test.GameTestError):
            game_test.validate_metadata(reused)

    def test_ai_pool_level_rejects_noncanonical_values_and_other_scopes(self):
        for invalid in (0, 6, True, '4'):
            with self.subTest(ai_pool_level=invalid), self.assertRaises(game_test.GameTestError):
                game_test.make_plan(
                    '127.0.0.1', 5001, '1', '1', '1', 1, False, 1, None,
                    ai_pool_level=invalid,
                )
        with self.assertRaisesRegex(game_test.GameTestError, 'expected_ai=1'):
            game_test.make_plan(
                '127.0.0.1', 5001, '1', '1', '1', 1, False, 2, None,
                ai_pool_level=4,
            )
        with self.assertRaisesRegex(game_test.GameTestError, 'ordinary PvP'):
            game_test.make_plan(
                '127.0.0.1', 5001, '1', '1', '1', 1, False, 3, None,
                mission_mode=5,
                ai_pool_level=4,
            )
        with self.assertRaisesRegex(game_test.GameTestError, 'ordinary PvP'):
            self.prepare(
                'ai-pool-pages',
                expected_ai=1,
                ai_pool_level=4,
                pages_only=True,
            )
        with self.assertRaisesRegex(game_test.GameTestError, 'ordinary PvP'):
            self.prepare(
                'ai-pool-random',
                expected_ai=1,
                ai_pool_level=4,
                random_loadout=True,
            )

        baseline = self.prepare('ai-pool-none')
        baseline_meta = self.metadata(baseline)
        baseline_run = game_test.read_ini(
            baseline/'client/sdgo/gametest/run.ini'
        )['run']
        self.assertNotIn('ai_pool_level', baseline_meta['plan'])
        self.assertNotIn('ai_pool_level', baseline_run)
        self.assertNotIn('ai_difficulty', baseline_meta['plan'])
        self.assertNotIn('ai_difficulty', baseline_run)
        self.assertNotIn('ai_layout', baseline_meta['plan'])
        self.assertNotIn('ai_layout', baseline_run)

    def test_plain_mission_ai_difficulty_is_sealed_and_tamper_checked(self):
        self.account_profile.write_text('[account]\nusername=ReuseA1234\npassword=ReusePass123\n[registration]\nstate=existing_account\n')
        run = self.prepare('mission-hard-ace', mission_mode=5, mission_ai_difficulty='Hard',
                           capture_native_frames=True)
        metadata = self.metadata(run)
        self.assertEqual('Hard', metadata['plan']['mission_ai_difficulty'])
        self.assertEqual(metadata['plan']['title_nonce']+' !ai hard', metadata['plan']['room_title'])
        self.assertEqual('Hard', game_test.read_public_plan(run/'client')['mission_ai_difficulty'])
        self.assertEqual('1', game_test.read_ini(run/'client/sdgo/mods/game_test_client/mod.ini')['settings']['CaptureNativeFrames'])
        game_test.validate_metadata(run)
        config = game_test.read_ini(run/'client/sdgo/gametest/run.ini')
        config['run']['mission_ai_difficulty'] = 'Easy'
        game_test.write_ini(run/'client/sdgo/gametest/run.ini', config)
        with self.assertRaises(game_test.GameTestError):
            game_test.validate_metadata(run)

    def test_mission_ai_difficulty_rejects_other_scopes_and_preserves_default_title(self):
        with self.assertRaisesRegex(game_test.GameTestError, 'requires --mission-mode'):
            game_test.make_plan('127.0.0.1', 5001, '1', '1', '1', 1, False, 3, None,
                                mission_ai_difficulty='Hard')
        self.assertEqual('abc !ai3 lv2', game_test.mission_room_title('abc'))
        self.assertEqual('abc !ai hard inf', game_test.mission_room_title('abc','infinite','Hard'))
        with self.assertRaisesRegex(game_test.GameTestError, 'twenty-byte'):
            game_test.mission_room_title('x'*15, difficulty='Medium')

    def test_ai_difficulty_seals_native_full_room_command(self):
        for difficulty in ('Easy', 'Medium', 'Hard'):
            with self.subTest(ai_difficulty=difficulty):
                plan = game_test.make_plan(
                    '127.0.0.1', 5001, '1', '1', '1', 1, False, 7, None,
                    ai_difficulty=difficulty,
                )
                self.assertRegex(
                    plan['room_title'],
                    rf'^gt[0-9a-f]{{4}} !ai {difficulty.lower()}$',
                )
                self.assertEqual(plan['ai_difficulty'], difficulty)

        run_dir = self.prepare(
            'ai-difficulty-hard',
            expected_ai=7,
            ai_difficulty='Hard',
        )
        meta = self.metadata(run_dir)
        run_path = run_dir/'client/sdgo/gametest/run.ini'
        run = game_test.read_ini(run_path)['run']
        self.assertEqual(run['ai_difficulty'], 'Hard')
        self.assertRegex(meta['plan']['room_title'], r'^gt[0-9a-f]{4} !ai hard$')
        self.assertEqual(game_test.validate_metadata(run_dir)['plan'], meta['plan'])

        reused = self.prepare(
            'ai-difficulty-hard-reused',
            expected_ai=7,
            ai_difficulty='Hard',
            server_session={
                'run_id': '00000000-0000-0000-0000-000000000002',
                'nonce': 'gtcafe',
                'pids': [1234],
            },
        )
        reused_plan = self.metadata(reused)['plan']
        self.assertRegex(
            reused_plan['room_title'],
            r'^gtcafe[0-9a-f]{4} !ai hard$',
        )
        self.assertEqual(len(reused_plan['room_title'].encode('ascii')), 19)
        game_test.validate_metadata(reused)
        with self.assertRaisesRegex(game_test.GameTestError, 'exceeds twenty bytes'):
            self.prepare(
                'ai-difficulty-medium-reused',
                expected_ai=7,
                ai_difficulty='Medium',
                server_session={
                    'run_id': '00000000-0000-0000-0000-000000000003',
                    'nonce': 'gtface',
                    'pids': [1234],
                },
            )

        meta['plan']['ai_difficulty'] = True
        game_test.atomic_write(run_dir/'run.json', json.dumps(meta))
        with self.assertRaises(game_test.GameTestError):
            game_test.validate_metadata(run_dir)
        meta['plan']['ai_difficulty'] = 'Hard'
        game_test.atomic_write(run_dir/'run.json', json.dumps(meta))
        tampered = game_test.read_ini(run_path)
        tampered['run']['ai_difficulty'] = 'hard'
        game_test.write_ini(run_path, tampered)
        with self.assertRaises(game_test.GameTestError):
            game_test.validate_metadata(run_dir)

    def test_ai_difficulty_rejects_wrong_count_types_and_scopes(self):
        for invalid in ('hard', 'HARD', '', 4, True):
            with self.subTest(ai_difficulty=invalid), self.assertRaises(game_test.GameTestError):
                game_test.make_plan(
                    '127.0.0.1', 5001, '1', '1', '1', 1, False, 5, None,
                    ai_difficulty=invalid,
                )
        with self.assertRaisesRegex(game_test.GameTestError, 'expected_ai=7'):
            game_test.make_plan(
                '127.0.0.1', 5001, '1', '1', '1', 1, False, 6, None,
                ai_difficulty='Hard',
            )
        with self.assertRaisesRegex(game_test.GameTestError, 'cannot be combined'):
            game_test.make_plan(
                '127.0.0.1', 5001, '1', '1', '1', 1, False, 5, None,
                ai_pool_level=4,
                ai_difficulty='Hard',
            )
        with self.assertRaisesRegex(game_test.GameTestError, 'ordinary PvP'):
            self.prepare(
                'ai-difficulty-pages',
                expected_ai=7,
                ai_difficulty='Hard',
                pages_only=True,
            )
        randomized = self.prepare(
            'ai-difficulty-random', expected_ai=7,
            ai_difficulty='Hard', random_loadout=True,
        )
        plan = game_test.validate_metadata(randomized)['plan']
        self.assertEqual(plan['ai_difficulty'], 'Hard')
        self.assertTrue(plan['random_loadout'])
        self.assertEqual(plan['room_title'], f"{plan['title_nonce']} !ai hard !rand")
        self.assertEqual(len(plan['room_title'].encode('ascii')), 19)
        with self.assertRaisesRegex(game_test.GameTestError, 'twenty bytes'):
            self.prepare('ai-medium-random-too-long', expected_ai=7,
                         ai_difficulty='Medium', random_loadout=True)

    def test_ai_allied_layout_seals_fresh_hard_six_ai_room(self):
        plan = game_test.make_plan(
            '127.0.0.1', 5001, '1', '1', '1', 1, False, 6, None,
            ai_difficulty='Hard',
            ai_layout='allied',
        )
        self.assertEqual(plan['expected_ai'], 6)
        self.assertEqual(plan['ai_difficulty'], 'Hard')
        self.assertEqual(plan['ai_layout'], 'allied')
        self.assertRegex(plan['room_title'], r'^gt[0-9a-f]{4} !ai1 a5 hard$')
        self.assertEqual(len(plan['room_title'].encode('ascii')), 19)

        run_dir = self.prepare(
            'ai-allied-hard-six',
            expected_ai=6,
            ai_difficulty='Hard',
            ai_layout='allied',
        )
        meta = self.metadata(run_dir)
        run_path = run_dir/'client/sdgo/gametest/run.ini'
        public = game_test.read_ini(run_path)['run']
        self.assertEqual(public['expected_ai'], '6')
        self.assertEqual(public['ai_difficulty'], 'Hard')
        self.assertEqual(public['ai_layout'], 'allied')
        self.assertRegex(public['room_title'], r'^gt[0-9a-f]{4} !ai1 a5 hard$')
        self.assertEqual(game_test.validate_metadata(run_dir)['plan'], meta['plan'])

        with self.assertRaisesRegex(game_test.GameTestError, 'exceeds twenty bytes'):
            self.prepare(
                'ai-allied-hard-six-reused',
                expected_ai=6,
                ai_difficulty='Hard',
                ai_layout='allied',
                server_session={
                    'run_id': '00000000-0000-0000-0000-000000000004',
                    'nonce': 'gtcafe',
                    'pids': [1234],
                },
            )

        meta['plan']['ai_layout'] = True
        game_test.atomic_write(run_dir/'run.json', json.dumps(meta))
        with self.assertRaises(game_test.GameTestError):
            game_test.validate_metadata(run_dir)
        meta['plan']['ai_layout'] = 'allied'
        game_test.atomic_write(run_dir/'run.json', json.dumps(meta))
        tampered = game_test.read_ini(run_path)
        tampered['run']['ai_layout'] = 'Allied'
        game_test.write_ini(run_path, tampered)
        with self.assertRaises(game_test.GameTestError):
            game_test.validate_metadata(run_dir)

    def test_ai_allied_layout_rejects_other_values_counts_and_scopes(self):
        for invalid in ('Allied', '', True, 6):
            with self.subTest(ai_layout=invalid), self.assertRaises(game_test.GameTestError):
                game_test.make_plan(
                    '127.0.0.1', 5001, '1', '1', '1', 1, False, 6, None,
                    ai_difficulty='Hard',
                    ai_layout=invalid,
                )
        for expected_ai, difficulty in (
            (5, 'Hard'),
            (7, 'Hard'),
            (6, None),
            (6, 'Easy'),
            (6, 'Medium'),
        ):
            with (
                self.subTest(expected_ai=expected_ai, difficulty=difficulty),
                self.assertRaisesRegex(game_test.GameTestError, 'ai_layout=allied'),
            ):
                game_test.make_plan(
                    '127.0.0.1', 5001, '1', '1', '1', 1, False, expected_ai, None,
                    ai_difficulty=difficulty,
                    ai_layout='allied',
                )
        with self.assertRaisesRegex(game_test.GameTestError, 'ai_pool_level and ai_difficulty'):
            game_test.make_plan(
                '127.0.0.1', 5001, '1', '1', '1', 1, False, 6, None,
                ai_pool_level=4,
                ai_difficulty='Hard',
                ai_layout='allied',
            )
        with self.assertRaisesRegex(game_test.GameTestError, 'ordinary PvP'):
            game_test.make_plan(
                '127.0.0.1', 5001, '1', '1', '1', 1, False, 3, None,
                mission_mode=5,
                ai_difficulty='Hard',
                ai_layout='allied',
            )
        for name, scope in (
            ('pages', {'pages_only': True}),
            ('random', {'random_loadout': True}),
            ('fps-gameplay', {'fps_gameplay_cap': 120}),
        ):
            with (
                self.subTest(scope=name),
                self.assertRaisesRegex(game_test.GameTestError, 'ordinary PvP'),
            ):
                self.prepare(
                    'ai-allied-'+name,
                    expected_ai=6,
                    ai_difficulty='Hard',
                    ai_layout='allied',
                    **scope,
                )
        with self.assertRaises(game_test.GameTestError):
            game_test.prepare(
                self.template,
                self.stage,
                self.root/'ai-allied-fps-only',
                account_profile=None,
                fps_cap=120,
                ai_layout='allied',
            )

    def test_collection_draw_is_explicit_and_bound_to_the_same_plan(self):
        with self.assertRaises(game_test.GameTestError):
            game_test.required_flow_cases('1',collection_draw=True)
        base=game_test.required_flow_cases('1',pages_only=True)
        run_dir=self.prepare('collection-draw',pages_only=True,collection_draw=True)
        meta=self.metadata(run_dir)
        self.assertEqual(game_test.required_flow_cases('1',pages_only=True,collection_draw=True),
                         base+('pages.collection.preview','pages.collection.draw','pages.collection.delivery'))
        self.assertTrue(game_test.validate_metadata(run_dir)['plan']['collection_draw'])
        meta['plan']['collection_draw']=False
        game_test.atomic_write(run_dir/'run.json',json.dumps(meta))
        with self.assertRaises(game_test.GameTestError):game_test.validate_metadata(run_dir)

    def test_pages_plan_binds_its_own_cases_and_cannot_claim_battle_acceptance(self):
        run_dir=self.prepare('pages-only',pages_only=True)
        meta=self.metadata(run_dir)
        expected=game_test.FLOW_CASES[:3]+('pages.hangar.read','pages.hangar.preview','pages.hangar.cancel','catalog.operator','catalog.ai','pages.storage.read','pages.storage.claim','catalog.capsule','pages.capsule.currency')
        self.assertEqual(meta['suite'],'native-pages')
        self.assertEqual(game_test.required_flow_cases('1',pages_only=True),expected)
        self.assertEqual(game_test.read_ini(run_dir/'client/sdgo/gametest/run.ini')['run']['required_cases'],','.join(expected))
        self.assertEqual(game_test.validate_metadata(run_dir)['plan'],meta['plan'])
        meta['plan']['pages_only']=False
        (run_dir/'run.json').write_text(json.dumps(meta),encoding='utf-8')
        with self.assertRaises(game_test.GameTestError):game_test.validate_metadata(run_dir)
        with self.assertRaises(game_test.GameTestError):
            game_test.required_flow_cases('1',bootstrap_only=True,pages_only=True)

    def test_false_enable_does_not_hide_a_nonzero_native_postfx_level(self):
        run_dir=self.prepare('nonzero-postfx-level')
        path=run_dir/'client/config.xml'
        tree=ET.parse(path)
        tree.getroot().find('Video/PostEffect/Bloom').set('BloomLevel','1')
        tree.write(path)
        with self.assertRaises(game_test.GameTestError):game_test.validate_muted_audio(run_dir/'client')

    def test_prepare_excludes_the_normal_updaters_private_git_cache(self):
        cache=self.template/'.sdgo-updater/repository.git/objects'
        cache.mkdir(parents=True);(cache/'private-cache').write_bytes(b'preserve-source')
        run_dir=self.prepare('without-updater-cache')
        self.assertFalse((run_dir/'client/.sdgo-updater').exists())
        self.assertEqual((cache/'private-cache').read_bytes(),b'preserve-source')

    def test_only_passed_owned_archives_can_be_shared_readonly_without_linking_player_files(self):
        (self.template/'GPackData.zdx').write_bytes(b'normal-index')
        baseline=self.prepare('owned-asset-baseline')
        self.set_execution(baseline);self.write_events(baseline,game_test.FLOW_CASES,include_end=True)
        self.assertEqual(game_test.build_report(baseline)['status'],'pass')
        with mock.patch.object(game_test,'OWNED_BUILD_ROOT',self.root),mock.patch.object(game_test,'process_image_path',return_value=None):
            linked=self.prepare('linked-assets',asset_baseline=baseline)
        for name in ('GPackData.zpk','GPackData.zdx'):
            self.assertTrue((linked/'client'/name).samefile(baseline/'client'/name))
            self.assertFalse((linked/'client'/name).samefile(self.template/name))
            self.assertEqual(game_test.sha256(linked/'client'/name),game_test.sha256(self.template/name))
        self.assertEqual(self.metadata(linked)['assets']['mode'],'owned_readonly_hardlinks')
        with self.assertRaises(game_test.GameTestError):self.prepare('outside-owned-baseline',asset_baseline=baseline)

    def test_disabled_retained_probe_does_not_require_retired_symbols(self):
        folder=self.template/'sdgo/mods/retired_probe'
        folder.mkdir()
        (folder/'mod.ini').write_text('[mod]\nid=retired_probe\nenabled=0\nrequires=retired.native.symbol\n',encoding='utf-16')
        (folder/'retired_probe.dll').write_bytes(b'disabled diagnostic')
        run_dir=self.prepare('disabled-retained-probe')
        self.assertTrue((run_dir/'client/sdgo/mods/retired_probe/mod.ini').is_file())

    def test_native_installer_utf16_manifest_is_read_without_changing_the_source(self):
        manifest=self.template/'sdgo/mods/other_mod/mod.ini'
        encoded=OTHER_MANIFEST.encode('utf-16');manifest.write_bytes(encoded)
        run_dir=self.prepare('native-unicode-manifest')
        self.assertEqual(game_test.read_ini(run_dir/'client/sdgo/mods/other_mod/mod.ini')['mod']['id'],'other_mod')
        self.assertEqual(manifest.read_bytes(),encoded)

    def test_runtime_lua_policy_is_bound_to_the_same_receipt_as_its_dll(self):
        source=self.template/'sdgo/mods/other_mod/policy.lua'
        source.write_text('return { policy = "original" }',encoding='utf-8')
        run_dir=self.prepare('lua-identity')
        copied=run_dir/'client/sdgo/mods/other_mod/policy.lua'
        self.assertIn('sdgo/mods/other_mod/policy.lua',self.metadata(run_dir)['client']['immutable_hashes'])
        copied.write_text('return { policy = "different" }',encoding='utf-8')
        with self.assertRaises(game_test.GameTestError):game_test.verify_hashes(self.metadata(run_dir))
        self.assertEqual(source.read_text(encoding='utf-8'),'return { policy = "original" }')

    def test_native_catalog_and_mod_resource_bytes_are_bound_to_the_test_payload(self):
        for suffix in ('.bin','.gdt','.zsd','.spr','.txr','.uir','.zpk','.zdx'):
            with self.subTest(suffix=suffix):
                source=self.template/'sdgo/mods/other_mod/assets'/('catalog'+suffix)
                source.parent.mkdir(exist_ok=True)
                source.write_bytes(b'original native content')
                run_dir=self.prepare('native-content-'+suffix[1:])
                copied=run_dir/'client/sdgo/mods/other_mod/assets'/source.name
                self.assertIn('sdgo/mods/other_mod/assets/'+source.name,self.metadata(run_dir)['client']['immutable_hashes'])
                copied.write_bytes(b'different native content')
                with self.assertRaises(game_test.GameTestError):game_test.verify_hashes(self.metadata(run_dir))
                self.assertEqual(source.read_bytes(),b'original native content')

    def test_quiet_audio_tampering_fails_without_launching_a_window(self):
        run_dir=self.prepare('audible-copy')
        path=run_dir/'client/config.xml'
        tree=ET.parse(path);tree.getroot().find('Sound/EffectVolume').set('Value','1');tree.write(path)
        with mock.patch.object(game_test.subprocess,'Popen') as launch:
            report=game_test.run_prepared(run_dir,timeout=0,launch_timeout=0)
        launch.assert_not_called()
        self.assertEqual(report['status'],'fail')

    def test_quiet_copy_cannot_request_fullscreen_or_change_the_owners_video_mode(self):
        path=self.template/'config.xml'
        tree=ET.parse(path);video=ET.SubElement(tree.getroot(),'Video')
        ET.SubElement(video,'ScreenMode',{'mode':'full','windowFull':'1','width':'1920','height':'1080','bpp':'32'})
        tree.write(path);original=path.read_bytes()
        run_dir=self.prepare('quiet-windowed');copy=run_dir/'client/config.xml'
        screen=ET.parse(copy).getroot().find('Video/ScreenMode')
        self.assertEqual((screen.get('mode'),screen.get('windowFull')),('window','0'))
        for key,level in (('MotionBlur','MotionBlurLevel'),('HeatHaze','HeatHazeLevel'),
                          ('Bloom','BloomLevel'),('EdgeLine','EdgeLineType'),('DOF','DOFLevel')):
            self.assertEqual(ET.parse(copy).getroot().find('Video/PostEffect/'+key).get('Enable'),'false')
            self.assertEqual(ET.parse(copy).getroot().find('Video/PostEffect/'+key).get(level),'0')
        self.assertEqual(path.read_bytes(),original)
        tree=ET.parse(copy);tree.getroot().find('Video/ScreenMode').set('mode','full');tree.write(copy)
        with mock.patch.object(game_test.subprocess,'Popen') as launch:
            self.assertEqual(game_test.run_prepared(run_dir,timeout=0,launch_timeout=0)['status'],'fail')
        launch.assert_not_called()

    def test_completed_quiet_run_requires_background_and_cleanup_proof(self):
        run_dir=self.prepare('quiet-proof')
        self.set_execution(run_dir);self.write_events(run_dir,game_test.FLOW_CASES,include_end=True)
        self.assertEqual(game_test.build_report(run_dir)['status'],'pass')
        for field in ('quiet_verified','quiet_cleanup'):
            meta=self.metadata(run_dir);original=meta['execution'].pop(field)
            game_test.atomic_write(run_dir/'run.json',json.dumps(meta))
            self.assertEqual(game_test.build_report(run_dir)['status'],'fail')
            meta['execution'][field]=original
            game_test.atomic_write(run_dir/'run.json',json.dumps(meta))

    def test_quiet_loopback_proof_rejects_wrong_run_and_public_udp(self):
        run_dir=self.prepare('loopback-proof')
        meta=self.metadata(run_dir);receipt=run_dir/'receipts';receipt.mkdir(exist_ok=True)
        runtime=REAL_QUIET_RUNTIME(meta,receipt)
        runtime.firewall={'status':'loopback_only','system_policy_changed':False}
        runtime.process=mock.Mock()
        runtime.process.read_replaceable_receipt=game_test.Path.read_bytes
        runtime.process.verify_background.return_value={'verified':True,'foreground_safe':True,'desktop':'offline-fixture'}
        marker=run_dir/'client/sdgo/gametest/quiet-sockets.ini'
        def write_marker(run_id,escaped):
            marker.write_text(f'[run]\nid={run_id}\n[policy]\npid=1234\nactive=1\nloopback_only=1\n[sockets]\nescaped={escaped}\n[audio]\nactive=1\nopened=1\nmuted=1\nfailed=0\n[graphics]\nactive=1\nworker_ready=1\ncreated_devices=1\ndispatch_failures=0\nproxy_hwnd=456\n')
        self.assertIsNone(runtime.verify(1234))
        write_marker('different-run',0);self.assertIsNone(runtime.verify(1234))
        write_marker(meta['run_id'],1)
        with self.assertRaises(game_test.GameTestError):runtime.verify(1234)
        write_marker(meta['run_id'],0)
        with mock.patch.object(game_test,'owned_udp_endpoints',return_value=[{'local_ipv4':'0.0.0.0','local_port':4000}]):
            with self.assertRaises(game_test.GameTestError):runtime.verify(1234)
        with mock.patch.object(game_test,'owned_udp_endpoints',return_value=[{'local_ipv4':'127.0.0.1','local_port':4000}]):
            with mock.patch.object(game_test,'write_ini',wraps=game_test.write_ini) as write:
                self.assertTrue(runtime.verify(1234)['firewall_verified'])
                self.assertTrue(runtime.verify(1234)['firewall_verified'])
                self.assertEqual(write.call_count,1,'the sealed login proof must not race repeated native INI reads')
            runtime.process.verify_background.return_value={
                'verified':True,'foreground_safe':True,'isolation_safe':True,
                'isolation_mode':'private_desktop_with_hidden_default_proxy',
                'input_desktop_unchanged':None,'input_desktop_safe':None,
                'input_desktop_error':'PermissionError: OpenInputDesktop access denied',
                'named_desktop_target_window_count':1}
            proof=runtime.verify(1234)
            self.assertTrue(proof['audio_muted'])
            self.assertTrue(proof['firewall_verified'])
            self.assertIsNone(proof['input_desktop_unchanged'])
            self.assertIn('access denied',proof['input_desktop_error'])

    @unittest.skipUnless(game_test.os.name=='nt','Windows process-owned UDP table')
    def test_actual_windows_udp_table_finds_the_owned_loopback_socket(self):
        import socket,os
        with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as probe:
            probe.bind(('127.0.0.1',0))
            self.assertIn({'local_ipv4':'127.0.0.1','local_port':probe.getsockname()[1]},game_test.owned_udp_endpoints(os.getpid()))
            self.assertEqual(game_test.owned_udp_endpoints(0xFFFFFFFF),[])

    def test_live_quiet_receipt_sharing_race_retries_but_keeps_foreground_checks_and_a_deadline(self):
        run_dir=self.prepare('quiet-sharing-race');receipt=run_dir/'receipts';receipt.mkdir(exist_ok=True)
        runtime=REAL_QUIET_RUNTIME(self.metadata(run_dir),receipt)
        runtime.process=mock.Mock()
        runtime.process.verify_background.return_value={'verified':True,'foreground_safe':True}
        runtime.proof_file_written=True;runtime.guard_proxy=456
        (run_dir/'client/sdgo/gametest/quiet-sockets.ini').write_text('[run]\nid=fixture\n')
        locked=game_test.GameTestError('sharing race');locked.__cause__=PermissionError(13,'delete pending')
        with mock.patch.object(game_test,'read_ini',side_effect=locked),mock.patch.object(game_test.time,'monotonic',side_effect=[10,12.1]):
            self.assertIsNone(runtime.verify(1234))
            runtime.process.verify_background.assert_called_with(1234,allowed_input_windows=(456,))
            with self.assertRaisesRegex(game_test.GameTestError,'two seconds'):runtime.verify(1234)
        runtime.process.verify_background.return_value={'verified':False,'foreground_safe':False}
        with mock.patch.object(game_test,'read_ini',side_effect=locked):
            with self.assertRaisesRegex(game_test.GameTestError,'foreground'):runtime.verify(1234)
        malformed=game_test.GameTestError('malformed');malformed.__cause__=ValueError('bad schema')
        with mock.patch.object(game_test,'read_ini',side_effect=malformed):
            with self.assertRaisesRegex(game_test.GameTestError,'malformed'):runtime.verify(1234)

    def test_live_quiet_desktop_violation_cannot_keep_a_stale_bootstrap_pass(self):
        run_dir=self.prepare('quiet-window-escape');receipt=run_dir/'receipts';receipt.mkdir(exist_ok=True)
        runtime=REAL_QUIET_RUNTIME(self.metadata(run_dir),receipt);runtime.process=mock.Mock()
        runtime.process.read_replaceable_receipt=game_test.Path.read_bytes
        runtime.proof_file_written=True
        runtime.process.verify_background.return_value={'verified':False,'foreground_safe':True,
            'input_desktop_safe':False,'input_desktop_unchanged':True,'unexpected_input_window_count':1}
        with self.assertRaisesRegex(game_test.GameTestError,'private-desktop'):runtime.verify(1234)

    def test_unreadable_input_desktop_stops_without_claiming_foreground_theft(self):
        run_dir=self.prepare('quiet-desktop-access-denied');receipt=run_dir/'receipts';receipt.mkdir(exist_ok=True)
        runtime=REAL_QUIET_RUNTIME(self.metadata(run_dir),receipt);runtime.process=mock.Mock()
        runtime.process.read_replaceable_receipt=game_test.Path.read_bytes
        proof={'verified':False,'foreground_safe':False,'input_desktop_safe':False,
               'input_desktop_unchanged':False,'error':'OSError: [Errno 5] OpenInputDesktop failed: access denied'}
        runtime.process.verify_background.return_value=proof
        for bootstrapped in (False,True):
            with self.subTest(bootstrapped=bootstrapped):
                runtime.proof_file_written=bootstrapped
                with self.assertRaisesRegex(game_test.GameTestError,'quiet desktop observation unavailable') as raised:
                    runtime.verify(1234)
                self.assertNotIn('attempted to take',str(raised.exception))
                self.assertEqual(game_test.read_json(receipt/'quiet-runtime.json')['desktop_probe'],proof)
                self.assertFalse((run_dir/'client/sdgo/gametest/quiet-verified.ini').exists())
        runtime.process.verify_background.return_value={**proof,'error':None}
        with self.assertRaisesRegex(game_test.GameTestError,'attempted to take the user foreground'):
            runtime.verify(1234)

    def test_named_proxy_scope_includes_only_local_direct_pvp_and_fps(self):
        run_dir=self.prepare('named-pvp-scope');meta=self.metadata(run_dir)
        self.assertTrue(game_test.allow_named_desktop_fallback(meta))
        for field,value in (('target_host','203.0.113.5'),('target_host','invalid'),
                            ('network_policy','preserve'),('network_policy','routed_loopback'),
                            ('quiet',False)):
            changed=copy.deepcopy(meta);changed['plan'][field]=value
            with self.subTest(field=field,value=value):
                self.assertFalse(game_test.allow_named_desktop_fallback(changed))
        for suite in ('native-mission-smoke','unknown'):
            changed=copy.deepcopy(meta);changed['suite']=suite
            self.assertFalse(game_test.allow_named_desktop_fallback(changed))
        self.assertTrue(game_test.allow_named_desktop_fallback({'suite':game_test.FPS_SUITE}))

    def test_coordinated_native_sessions_share_the_same_named_desktop_admission(self):
        run_dir=self.prepare('named-cohort-scope');meta=self.metadata(run_dir)
        meta['suite']='native-friends';meta['plan']['friends_only']=True
        self.assertTrue(game_test.allow_named_desktop_fallback(meta))
        for field,value in (('friends_only',False),('target_host','203.0.113.5'),
                            ('network_policy','preserve'),('quiet',False)):
            changed=copy.deepcopy(meta);changed['plan'][field]=value
            with self.subTest(field=field):
                self.assertFalse(game_test.allow_named_desktop_fallback(changed))

    def test_owned_exit_wait_accepts_delayed_signal_but_not_a_still_live_process(self):
        process=mock.Mock();process.poll.side_effect=[None,1]
        process.wait.side_effect=[game_test.subprocess.TimeoutExpired(['owned-game'],10),1]
        self.assertTrue(game_test.stop_owned_entry(process))
        process.kill.assert_called_once()
        self.assertEqual(process.wait.call_args_list,[mock.call(timeout=10),mock.call(timeout=30)])
        process=mock.Mock();process.poll.return_value=None
        process.wait.side_effect=game_test.subprocess.TimeoutExpired(['owned-game'],30)
        with self.assertRaises(game_test.subprocess.TimeoutExpired):game_test.stop_owned_entry(process)
        process=mock.Mock();process.poll.return_value=1
        self.assertFalse(game_test.stop_owned_entry(process));process.kill.assert_not_called()

    def test_ai_controls_do_not_leak_into_room_ui_scenarios(self):
        controls=(
            {'expected_ai':1,'ai_pool_level':4},
            {'expected_ai':5,'ai_difficulty':'Hard'},
            {'expected_ai':6,'ai_difficulty':'Hard','ai_layout':'allied'},
        )
        for index,options in enumerate(controls):
            for preview in (None,'pvp'):
                with self.subTest(options=options,preview=preview),self.assertRaises(game_test.GameTestError):
                    self.prepare(f'ai-room-ui-{index}-{preview}',room_titles_only=True,
                                 room_style_preview=preview,**options)

    def test_local_pvp_named_proxy_still_requires_native_receipts_and_loopback(self):
        run_dir=self.prepare('named-pvp-proof');meta=self.metadata(run_dir)
        receipt=run_dir/'receipts';receipt.mkdir(exist_ok=True)
        runtime=REAL_QUIET_RUNTIME(meta,receipt);runtime.process=mock.Mock()
        runtime.process.read_replaceable_receipt=game_test.Path.read_bytes
        runtime.firewall={'status':'loopback_only','system_policy_changed':False}
        runtime.process.verify_background.return_value={
            'verified':True,'isolation_safe':True,'foreground_safe':True,
            'isolation_mode':'private_desktop_with_hidden_default_proxy',
            'input_desktop_name':None,'input_desktop_unchanged':None,
            'input_desktop_safe':None,'error':None}
        self.assertIsNone(runtime.verify(1234))
        marker=run_dir/'client/sdgo/gametest/quiet-sockets.ini'
        marker.write_text(f'[run]\nid={meta["run_id"]}\n[policy]\npid=1234\nactive=1\nloopback_only=1\n[sockets]\nescaped=0\n[audio]\nactive=1\nopened=1\nmuted=1\nfailed=0\n[graphics]\nactive=1\nworker_ready=1\ncreated_devices=1\ndispatch_failures=0\nproxy_hwnd=456\n')
        with mock.patch.object(game_test,'owned_udp_endpoints',return_value=[]):
            proof=runtime.verify(1234)
            self.assertTrue(proof['firewall_verified'] and proof['audio_muted'])
            self.assertIsNone(proof['input_desktop_name'])
        with mock.patch.object(game_test,'owned_udp_endpoints',return_value=[{'local_ipv4':'0.0.0.0','local_port':4000}]):
            with self.assertRaisesRegex(game_test.GameTestError,'non-loopback'):runtime.verify(1234)
        runtime.metadata=copy.deepcopy(meta);runtime.metadata['plan']['network_policy']='preserve'
        with self.assertRaisesRegex(game_test.GameTestError,'local direct PvP'):runtime.verify(1234)

    def test_disappearing_windows_are_not_misreported_as_public_desktop_escape(self):
        run_dir=self.prepare('quiet-window-disappearance');receipt=run_dir/'receipts';receipt.mkdir(exist_ok=True)
        runtime=REAL_QUIET_RUNTIME(self.metadata(run_dir),receipt);runtime.process=mock.Mock();runtime.proof_file_written=True
        runtime.process.read_replaceable_receipt=game_test.Path.read_bytes
        runtime.process.verify_background.return_value={'verified':False,'foreground_safe':True,'input_desktop_safe':False,
            'input_desktop_unchanged':True,'input_target_window_count':0,'unexpected_input_window_count':0}
        with mock.patch.object(game_test.time,'monotonic',side_effect=[10,10,12.1,12.1]):
            self.assertIsNone(runtime.verify(1234))
            with self.assertRaises(game_test.GameTestError):runtime.verify(1234)

    def test_deck_setup_keeps_private_units_and_cannot_downgrade_its_scope(self):
        with self.account_profile.open('a',encoding='utf-8') as stream:
            stream.write('\n[deck]\nunit_uid0=101\nunit_uid1=102\nunit_uid2=103\nunit_uid3=104\n')
        run_dir=self.prepare('deck-only',deck_only=True)
        meta=self.metadata(run_dir)
        self.assertEqual(meta['suite'],'battleship-deck')
        job=game_test.read_ini(run_dir/'client/sdgo/gametest/run.ini')
        self.assertEqual(job['run']['required_cases'],','.join(game_test.FLOW_CASES[:3]+('flow.battleship','setup.deck')))
        self.assertNotIn('unit_uid',json.dumps(meta))
        self.assertNotIn('unit_uid',str(dict(job['run'])))
        self.assertEqual(game_test.validate_metadata(run_dir)['plan'],meta['plan'])
        meta['plan'].pop('deck_only')
        (run_dir/'run.json').write_text(json.dumps(meta),encoding='utf-8')
        with self.assertRaises(game_test.GameTestError):game_test.validate_metadata(run_dir)

    def test_deck_setup_requires_distinct_real_uid_configuration(self):
        for values in (['1','2','3','3'],['1','2','3','0'],['1','2','3',str(2**64)],['1','2','3','-4'],['1','2','3','4x']):
            profile=game_test.ini_parser();profile['deck']={f'unit_uid{i}':v for i,v in enumerate(values)}
            with self.subTest(values=values),self.assertRaises(game_test.GameTestError):game_test.validate_deck_profile(profile)
        with self.assertRaises(game_test.GameTestError):game_test.required_flow_cases('1',bootstrap_only=True,deck_only=True)

    def test_direct_network_disables_only_the_copied_route_override(self):
        route=self.template/'sdgo/mods/net_route'
        route.mkdir()
        source=b'[mod]\nid=net_route\nenabled=1\n'
        (route/'mod.ini').write_bytes(source)
        (route/'config.ini').write_text('[settings]\nLoginIPv4=127.0.0.1\nLoginPort=5001\n')
        run_dir=self.prepare('direct-network')
        copied=run_dir/'client/sdgo/mods/net_route/mod.ini'
        self.assertEqual(game_test.read_ini(copied)['mod']['enabled'],'0')
        self.assertEqual(game_test.read_ini(run_dir/'client/sdgo/sdgo.ini')['mods']['net_route'],'0')
        self.assertEqual((route/'mod.ini').read_bytes(),source)
        self.assertEqual(self.metadata(run_dir)['plan']['network_policy'],'direct')

    def test_preserve_network_routes_requires_an_explicit_plan(self):
        route=self.template/'sdgo/mods/net_route';route.mkdir()
        (route/'mod.ini').write_text('[mod]\nid=net_route\nenabled=1\n')
        run_dir=self.prepare('preserve-routes',network_policy='preserve')
        self.assertEqual(game_test.read_ini(run_dir/'client/sdgo/mods/net_route/mod.ini')['mod']['enabled'],'1')
        self.assertEqual(self.metadata(run_dir)['plan']['network_policy'],'preserve')

    def test_wrong_tcp_endpoint_never_opens_the_native_login_gate(self):
        run_dir=self.prepare('wrong-physical-peer')
        metadata=self.metadata(run_dir)
        with mock.patch.object(game_test,'owned_tcp_peers',return_value=[
                {'remote_ipv4':'127.0.0.2','remote_port':5001},
                {'remote_ipv4':'127.0.0.1','remote_port':65011}]):
            self.assertIsNone(game_test.verify_direct_peer(metadata,1234))
        self.assertFalse((run_dir/'client/sdgo/gametest/network-verified.ini').exists())

    def test_native_pass_without_actual_tcp_peer_evidence_fails(self):
        run_dir=self.prepare('missing-physical-peer')
        self.set_execution(run_dir)
        metadata=self.metadata(run_dir);metadata['execution'].pop('network_verified')
        game_test.atomic_write(run_dir/'run.json',json.dumps(metadata))
        self.write_events(run_dir,game_test.FLOW_CASES,include_end=True)
        report=game_test.build_report(run_dir)
        self.assertEqual(report['status'],'fail')
        self.assertIn('actual native login TCP peer',' '.join(report['layers']['launch']['errors']))

    @unittest.skipUnless(game_test.os.name=='nt','Windows process-owned TCP table')
    def test_actual_windows_tcp_table_finds_only_the_owned_loopback_connection(self):
        with game_test.socket.socket() as server, game_test.socket.socket() as client:
            server.bind(('127.0.0.1',0));server.listen()
            client.connect(server.getsockname())
            peer,_=server.accept()
            with peer:
                connections=game_test.owned_tcp_peers(game_test.os.getpid())
                self.assertTrue(any(p['remote_ipv4']=='127.0.0.1' and p['remote_port']==server.getsockname()[1]
                                    for p in connections))

    def test_public_metadata_cannot_downgrade_battle_run_to_bootstrap(self):
        run_dir = self.prepare('cannot-downgrade-battle')
        meta = self.metadata(run_dir)
        meta['plan']['bootstrap_only'] = True
        game_test.atomic_write(run_dir/'run.json', json.dumps(meta))
        with self.assertRaisesRegex(game_test.GameTestError, 'cannot change.*scope'):
            game_test.validate_metadata(run_dir)

    def test_existing_digest_profile_is_private_and_cannot_register(self):
        digest = '0123456789abcdef0123456789abcdef'
        imported = self.root/'existing-account.ini'
        imported.write_text('[account]\nusername=gm_fixture\npassword='+digest+
                            '\npassword_format=md5\n[registration]\nstate=existing_account\n')
        run_dir = self.prepare('existing-credential', account_profile=imported, bootstrap_only=True)
        self.assertEqual(self.private_account(run_dir)['account']['password'], digest)
        public = (run_dir/'run.json').read_text() + (run_dir/'client/sdgo/gametest/run.ini').read_text()
        self.assertNotIn(digest, public)
        self.assertNotIn('gm_fixture', public)
        with self.assertRaisesRegex(game_test.GameTestError, 'cannot use registration retries'):
            self.prepare('existing-cannot-register', account_profile=imported, retry_count=2)

    def test_same_persistent_account_blocks_concurrent_runs_across_run_directories(self):
        first = self.prepare("account-lock-first")
        second = self.prepare("account-lock-second")
        first_metadata = self.metadata(first)
        second_metadata = self.metadata(second)
        first_root = Path(first_metadata["client"]["root"])
        second_root = Path(second_metadata["client"]["root"])
        first_lock = game_test.validate_private_account(first_root, first_metadata["plan"])
        second_lock = game_test.validate_private_account(second_root, second_metadata["plan"])
        self.assertEqual(first_lock, second_lock)

        lock, token = game_test.acquire_account_lock(first_root, first_metadata["plan"])
        try:
            with mock.patch.object(game_test.subprocess, "Popen") as popen:
                with self.assertRaisesRegex(game_test.GameTestError, "persistent account lock"):
                    game_test.run_prepared(second, timeout=0, launch_timeout=0)
            popen.assert_not_called()
            self.assertFalse((second / ".run.lock").exists())
            self.assertTrue(lock.is_file())
        finally:
            game_test.release_owned_lock(lock, token)
        self.assertFalse(lock.exists())

    def test_missing_profile_blocks_without_silent_account_generation(self):
        missing = self.root / "missing-profile" / "account.ini"
        run_dir = self.root / "missing-profile-run"
        with self.assertRaisesRegex(game_test.GameTestError, "profile is missing"):
            game_test.prepare(
                self.template,
                self.stage,
                run_dir,
                account_profile=missing,
            )
        self.assertFalse(missing.exists())
        self.assertFalse(run_dir.exists())

    def test_existing_pending_first_login_profile_reuses_identity_with_safe_retry(self):
        profile = self.root / "pending-profile" / "account.ini"
        profile.parent.mkdir()
        profile.write_text(
            """[account]
username=Pending123
password=PendingPass1

[registration]
state=pending_first_login
"""
        )
        first = self.root / "pending-retry-first"
        second = self.root / "pending-retry-second"
        with mock.patch.object(
            game_test,
            "random_account",
            side_effect=AssertionError("existing pending profile must never generate a new identity"),
        ):
            game_test.prepare(
                self.template,
                self.stage,
                first,
                account_profile=profile,
            )
            game_test.prepare(
                self.template,
                self.stage,
                second,
                account_profile=profile,
            )

        for run_dir in (first, second):
            account = self.private_account(run_dir)
            metadata = self.metadata(run_dir)
            self.assertEqual(account["account"]["username"], "Pending123")
            self.assertEqual(account["account"]["password"], "PendingPass1")
            self.assertEqual(account["registration"]["retry_count"], "2")
            self.assertEqual(account["registration"]["expect_first_fail"], "0")
            self.assertEqual(metadata["plan"]["retry_count"], 2)
            self.assertFalse(metadata["plan"]["expect_first_fail"])
        persistent = game_test.load_account_profile(profile)
        self.assertEqual(persistent["account"]["username"], "Pending123")
        self.assertEqual(persistent["account"]["password"], "PendingPass1")

    def test_explicit_first_creation_is_the_only_generation_path(self):
        profile = self.root / "first-create" / "account.ini"
        run_dir = self.root / "first-create-run"
        game_test.prepare(
            self.template,
            self.stage,
            run_dir,
            account_profile=profile,
            create_test_account=True,
        )
        self.assertTrue(profile.is_file())
        persistent = game_test.load_account_profile(profile)
        owned = self.private_account(run_dir)
        self.assertEqual(owned["account"]["username"], persistent["account"]["username"])
        self.assertEqual(owned["account"]["password"], persistent["account"]["password"])
        self.assertEqual(owned["registration"]["retry_count"], "2")
        self.assertEqual(owned["registration"]["expect_first_fail"], "1")
        with self.assertRaisesRegex(game_test.GameTestError, "refusing to overwrite"):
            game_test.prepare(
                self.template,
                self.stage,
                self.root / "first-create-again",
                account_profile=profile,
                create_test_account=True,
            )

    def test_prepare_records_real_normal_flow_without_server_fixture(self):
        run_dir = self.prepare("plan")
        metadata = self.metadata(run_dir)
        self.assertEqual(metadata["plan"]["target_host"], "127.0.0.1")
        self.assertEqual(metadata["plan"]["login_port"], 5001)
        self.assertEqual(metadata["plan"]["mode_sequence"], "1")
        self.assertEqual(metadata["plan"]["server_channel_selection"], "native_automatic")
        self.assertFalse((run_dir / "server").exists())
        run_ini = game_test.read_ini(run_dir / "client" / "sdgo" / "gametest" / "run.ini")
        self.assertEqual(run_ini["run"]["normal_flow"], "1")
        self.assertEqual(run_ini["run"]["server_channel_selection"], "native_automatic")
        self.assertEqual(run_ini["run"]["required_cases"], ",".join(game_test.FLOW_CASES))
        self.assertEqual(run_ini["run"]["process_entry"], "GOnline.exe")
        self.assertRegex(run_ini["run"]["title_nonce"], r"^gt[0-9a-f]{4}$")
        self.assertEqual(
            run_ini["run"]["room_title"],
            f"{run_ini['run']['title_nonce']} !ai e2 a1",
        )
        self.assertEqual(run_ini["run"]["expected_ai"], "3")
        self.assertEqual(run_ini["run"]["auto_nickname"], "account_name")
        self.assertEqual(run_ini["run"]["exit_tutorial"], "1")
        self.assertEqual(run_ini["run"]["first_unit_draw"], "1")
        self.assertEqual(run_ini["run"]["acknowledge_game_windows"], "1")
        self.assertEqual(
            game_test.FLOW_CASES[:3],
            ("framework.bootstrap", "flow.login", "flow.onboarding"),
        )
        self.assertLessEqual(len(run_ini["run"]["room_title"].encode("ascii")), 20)
        self.assertRegex(metadata["source"]["runner_sha256"], r"^[0-9a-f]{64}$")

    def test_deprecated_selection_values_are_record_only_and_reports_use_native_events(self):
        help_output = io.StringIO()
        with contextlib.redirect_stdout(help_output), self.assertRaises(SystemExit) as stopped:
            game_test.parse_args(["prepare", "--help"])
        self.assertEqual(stopped.exception.code, 0)
        help_text = " ".join(help_output.getvalue().split())
        self.assertIn("deprecated compatibility value, recorded only", help_text)
        self.assertIn("native automatic server selection", help_text)
        self.assertIn("native automatic channel selection", help_text)

        run_dir = self.prepare(
            "native-selection",
            target_server="recorded-server",
            target_channel="recorded-channel",
        )
        metadata = self.metadata(run_dir)
        self.assertEqual(metadata["plan"]["target_server"], "recorded-server")
        self.assertEqual(metadata["plan"]["target_channel"], "recorded-channel")
        self.assertEqual(metadata["plan"]["server_channel_selection"], "native_automatic")
        self.set_execution(run_dir)

        self.write_events(run_dir, game_test.FLOW_CASES, include_end=True)
        unobserved = game_test.build_report(run_dir)["layers"]["native"][
            "server_channel_selection"
        ]
        self.assertEqual(unobserved["policy"], "native_automatic")
        self.assertEqual(unobserved["source"], "native_events")
        self.assertEqual(unobserved["status"], "unobserved")
        self.assertIsNone(unobserved["observed_server_id"])
        self.assertIsNone(unobserved["observed_channel_id"])
        self.assertNotIn("recorded-server", json.dumps(unobserved))
        self.assertNotIn("recorded-channel", json.dumps(unobserved))

        self.write_events(
            run_dir,
            game_test.FLOW_CASES,
            include_end=True,
            selection={"server_id": 4, "channel_id": 7},
        )
        observed = game_test.build_report(run_dir)["layers"]["native"][
            "server_channel_selection"
        ]
        self.assertEqual(observed["status"], "observed")
        self.assertEqual(observed["observed_server_id"], 4)
        self.assertEqual(observed["observed_channel_id"], 7)
        self.assertEqual(observed["observation_event_count"], 1)

    def test_mode_matrix_contract_and_ai_count_validation(self):
        self.assertEqual(game_test.required_flow_cases("3"), game_test.FLOW_CASES)
        multi = game_test.required_flow_cases("1,3,6")
        self.assertEqual(multi[:3], game_test.FLOW_CASES[:3])
        self.assertEqual(multi[3],'flow.battleship')
        self.assertEqual(
            multi[4:],
            tuple(
                f"pvp.mode{mode}.{step}"
                for mode in (1, 3, 6)
                for step in game_test.MODE_FLOW_STEPS
            ),
        )
        for invalid in ("", "1, 3", "2", "01", "10", "1,1", "1,"):
            with self.subTest(mode_sequence=invalid):
                with self.assertRaises(game_test.GameTestError):
                    game_test.required_flow_cases(invalid)

        one = game_test.make_plan("127.0.0.1", 5001, "1", "1", "1", 1, False, 1, None)
        seven = game_test.make_plan("127.0.0.1", 5001, "1", "1", "9", 1, False, 7, None)
        self.assertRegex(one["room_title"], r"^gt[0-9a-f]{4} !ai e1 a0$")
        self.assertRegex(seven["room_title"], r"^gt[0-9a-f]{4} !ai e4 a3$")
        for invalid in (0, 8):
            with self.subTest(expected_ai=invalid):
                with self.assertRaisesRegex(game_test.GameTestError, "between 1 and 7"):
                    game_test.make_plan(
                        "127.0.0.1", 5001, "1", "1", "1", 1, False, invalid, None
                    )

    def test_multimode_receipt_requires_each_modes_complete_sequence(self):
        run_dir = self.prepare("multi-mode", mode_sequence="1,3", expected_ai=7)
        metadata = self.metadata(run_dir)
        required = game_test.required_flow_cases("1,3")
        run_ini = game_test.read_ini(
            run_dir / "client" / "sdgo" / "gametest" / "run.ini"
        )
        self.assertEqual(run_ini["run"]["required_cases"], ",".join(required))
        self.assertRegex(metadata["plan"]["room_title"], r"^gt[0-9a-f]{4} !ai e4 a3$")

        self.set_execution(run_dir, status="running")
        self.write_events(run_dir, required[:-1], include_end=False)
        pending = game_test.build_report(run_dir)
        self.assertEqual(pending["status"], "pending")
        self.assertIn(required[-1], " ".join(pending["layers"]["native"]["pending"]))

        self.write_events(run_dir, required, include_end=True)
        self.set_execution(run_dir)
        complete = game_test.build_report(run_dir)
        self.assertEqual(complete["status"], "pass")
        junit = ET.parse(run_dir / "receipts" / "junit.xml").getroot().find("testsuite")
        self.assertIsNotNone(junit)
        self.assertEqual(junit.get("tests"), str(len(required)))
        self.assertEqual(
            [case.get("name") for case in junit.findall("testcase")],
            list(required),
        )

    def test_prepare_refuses_existing_destination_and_preserves_original(self):
        destination = self.root / "existing"
        destination.mkdir()
        marker = destination / "keep.txt"
        marker.write_text("keep")
        original_core = (self.template / "sdgo" / "core.dll").read_bytes()
        with self.assertRaises(game_test.GameTestError):
            game_test.prepare(
                self.template,
                self.stage,
                destination,
                account_profile=self.account_profile,
            )
        self.assertEqual(marker.read_text(), "keep")
        self.assertEqual((self.template / "sdgo" / "core.dll").read_bytes(), original_core)

    def test_hashes_bind_game_core_symbols_mods_and_assets_but_not_writable_config(self):
        run_dir = self.prepare("hashes")
        hashes = self.metadata(run_dir)["client"]["immutable_hashes"]
        self.assertIn("GOnline.exe", hashes)
        self.assertIn("d3d9.dll", hashes)
        self.assertIn("GPackData.zpk", hashes)
        self.assertIn("sdgo/core.dll", hashes)
        self.assertIn(f"sdgo/symbols/{game_test.HOST_KEY}.ini", hashes)
        self.assertIn("sdgo/mods/game_test_client/game_test_client.dll", hashes)
        self.assertIn("sdgo/mods/match_ai/match_ai.dll", hashes)
        self.assertNotIn("config.xml", hashes)
        self.assertNotIn("配置文件.ini", hashes)
        (run_dir / "client" / "config.xml").write_text("<changed/>")
        game_test.verify_hashes(self.metadata(run_dir))

    def test_tampered_immutable_payloads_fail_before_process_launch(self):
        targets = (
            Path("client/GOnline.exe"),
            Path("client/sdgo/core.dll"),
            Path("client/sdgo/symbols") / f"{game_test.HOST_KEY}.ini",
            Path("client/sdgo/gametest/run.ini"),
        )
        for index, target in enumerate(targets):
            with self.subTest(target=target):
                run_dir = self.prepare(f"tamper-{index}")
                (run_dir / target).write_bytes(b"tampered")
                with mock.patch.object(game_test.subprocess, "Popen") as popen:
                    with self.assertRaises(game_test.GameTestError):
                        game_test.run_prepared(run_dir, timeout=0, launch_timeout=0)
                popen.assert_not_called()

    def test_run_rejects_public_plan_metadata_weakening(self):
        run_dir = self.prepare("plan-tamper")
        metadata = self.metadata(run_dir)
        metadata["plan"]["retry_count"] = 2
        game_test.atomic_write(run_dir / "run.json", json.dumps(metadata))
        with mock.patch.object(game_test.subprocess, "Popen") as popen:
            with self.assertRaisesRegex(game_test.GameTestError, "disagrees"):
                game_test.run_prepared(run_dir, timeout=0, launch_timeout=0)
        popen.assert_not_called()

    def test_default_run_starts_copied_gonline_with_normal_endpoint_and_private_env(self):
        run_dir = self.prepare("direct")
        metadata = self.metadata(run_dir)
        captured = {}
        process = FakeProcess()

        def launch(arguments, **kwargs):
            captured["arguments"] = arguments
            captured["kwargs"] = kwargs
            return process

        def finish_immediately(path):
            if not getattr(finish_immediately,'checked',False):
                finish_immediately.checked=True
                return False
            self.write_events(run_dir, game_test.FLOW_CASES, include_end=True, pid=process.pid)
            return True

        with mock.patch.object(game_test.subprocess, "Popen", side_effect=launch), mock.patch.object(
            game_test, "NamedStartupEvent", FakeStartupEvent
        ), mock.patch.object(game_test, "has_run_end", side_effect=finish_immediately), mock.patch.object(
            game_test,'owned_tcp_peers',return_value=[{'remote_ipv4':'127.0.0.1','remote_port':5001}]), mock.patch.object(
            game_test,'process_image_path',return_value=metadata['client']['game']):
            report = game_test.run_prepared(run_dir, timeout=1, launch_timeout=0)

        self.assertEqual(
            captured["arguments"],
            [metadata["client"]["game"], "127.0.0.1", "5001"],
        )
        environment = captured["kwargs"]["env"]
        self.assertEqual(environment["__COMPAT_LAYER"], "RunAsInvoker")
        self.assertEqual(environment["SDGO_GAME_TEST_RUN"], metadata["run_id"])
        self.assertEqual(captured["kwargs"]["startupinfo"].wShowWindow, 0)
        self.assertTrue(environment["SDGO_GAME_TEST_ACCOUNT"].endswith("private\\account.ini"))
        self.assertNotIn(self.private_account(run_dir)["account"]["password"], str(captured))
        self.assertTrue(process.killed)
        self.assertEqual(report["status"], "pass")

    def test_optional_launcher_accepts_only_owned_descendant_at_exact_capsule_path(self):
        run_dir = self.prepare("launcher", launcher_path="3_SD敢达快速启动.exe")
        metadata = self.metadata(run_dir)
        entry_pid = 7000
        rows = [
            {"pid": 47616, "parent_pid": 1, "image_path": metadata["client"]["game"]},
            {"pid": 7001, "parent_pid": entry_pid, "image_path": r"E:\other\GOnline.exe"},
            {"pid": 7002, "parent_pid": entry_pid, "image_path": metadata["client"]["game"]},
        ]
        selected = game_test.select_owned_game_process(
            rows,
            entry_pid,
            Path(metadata["client"]["game"]),
        )
        self.assertEqual(selected["pid"], 7002)
        self.assertNotEqual(selected["pid"], 47616)

    def test_termination_failure_still_closes_quiet_runtime_but_retains_live_account_locks(self):
        run_dir=self.prepare('cleanup-failure');meta=self.metadata(run_dir);process=FakeProcess()
        process.kill=mock.Mock(side_effect=OSError(5,'synthetic access denied'))
        closed=[]
        class Runtime(FakeQuietRuntime):
            def close(self):closed.append(True);return super().close()
        self.write_events(run_dir,game_test.FLOW_CASES,include_end=True,pid=process.pid)
        # Events are written at native completion, never left stale at entry.
        events=Path(meta['client']['events']);saved=events.read_bytes();events.unlink()
        def complete(path):events.write_bytes(saved);return True
        with mock.patch.object(game_test,'QuietRuntime',Runtime),mock.patch.object(
            game_test.subprocess,'Popen',return_value=process),mock.patch.object(
            game_test,'NamedStartupEvent',FakeStartupEvent),mock.patch.object(
            game_test,'has_run_end',side_effect=complete),mock.patch.object(
            game_test,'process_image_path',return_value=meta['client']['game']):
            report=game_test.run_prepared(run_dir,timeout=1,launch_timeout=0)
        self.assertEqual(report['status'],'fail')
        self.assertEqual(report['layers']['launch']['execution']['status'],'cleanup_error')
        self.assertIn('synthetic access denied',' '.join(report['layers']['launch']['execution']['cleanup_errors']))
        self.assertEqual(closed,[True])
        self.assertTrue((run_dir/'.run.lock').exists())
        self.assertTrue(game_test.account_profile_lock_path(self.account_profile).exists())

    def test_exit_race_is_accepted_only_after_the_owned_handle_confirms_termination(self):
        run_dir=self.prepare('termination-race');meta=self.metadata(run_dir);process=FakeProcess()
        process.kill=mock.Mock(side_effect=OSError(5,'already terminating'))
        def wait(timeout=None):process.returncode=1;return 1
        process.wait=mock.Mock(side_effect=wait)
        calls=[]
        def completed(path):
            calls.append(True)
            if len(calls)==1:return False
            self.write_events(run_dir,game_test.FLOW_CASES,include_end=True,pid=process.pid);return True
        with mock.patch.object(game_test.subprocess,'Popen',return_value=process),mock.patch.object(
            game_test,'NamedStartupEvent',FakeStartupEvent),mock.patch.object(
            game_test,'has_run_end',side_effect=completed),mock.patch.object(
            game_test,'owned_tcp_peers',return_value=[{'remote_ipv4':'127.0.0.1','remote_port':5001}]),mock.patch.object(
            game_test,'process_image_path',return_value=meta['client']['game']):
            report=game_test.run_prepared(run_dir,timeout=1,launch_timeout=0)
        self.assertEqual(report['status'],'pass')
        process.kill.assert_called_once();process.wait.assert_called_once_with(timeout=game_test.OWNED_PROCESS_EXIT_TIMEOUT)
        self.assertFalse((run_dir/'.run.lock').exists())
        self.assertFalse(game_test.account_profile_lock_path(self.account_profile).exists())

    def test_report_is_pending_until_real_flow_completes(self):
        run_dir = self.prepare("pending")
        report = game_test.build_report(run_dir)
        self.assertEqual(report["status"], "pending")
        self.set_execution(run_dir, status="running")
        self.write_events(run_dir, game_test.FLOW_CASES[:3], include_end=False)
        report = game_test.build_report(run_dir)
        self.assertEqual(report["status"], "pending")
        self.assertIn("missing cases", " ".join(report["layers"]["native"]["pending"]))

    def test_unexpected_exit_with_partial_native_evidence_is_a_failure(self):
        run_dir = self.prepare("unexpected-exit")
        completed_cases = game_test.FLOW_CASES[:4]
        self.set_execution(run_dir, status="game_exited")
        self.write_events(run_dir, completed_cases, include_end=False)

        report = game_test.build_report(run_dir)
        self.assertEqual(report["status"], "fail")
        self.assertEqual(report["layers"]["launch"]["status"], "fail")
        self.assertIn(
            "exited before GameTest completed",
            " ".join(report["layers"]["launch"]["errors"]),
        )
        self.assertEqual(report["layers"]["native"]["status"], "pending")
        self.assertEqual(
            list(report["layers"]["native"]["cases"]),
            list(completed_cases),
        )
        self.assertIn(
            game_test.FLOW_CASES[-1],
            " ".join(report["layers"]["native"]["pending"]),
        )
        suite = ET.parse(run_dir / "receipts" / "junit.xml").getroot().find("testsuite")
        self.assertEqual(suite.get("tests"), str(len(game_test.FLOW_CASES) + 1))
        self.assertEqual(suite.get("failures"), "1")
        framework = suite.findall("testcase")[-1]
        self.assertEqual(framework.get("name"), "framework.infrastructure")
        self.assertIn(
            "exited before GameTest completed",
            framework.find("failure").get("message"),
        )

    def test_only_not_started_or_running_execution_remains_pending(self):
        running = self.prepare("still-running")
        self.set_execution(running, status="running")
        running_report = game_test.build_report(running)
        self.assertEqual(running_report["status"], "pending")
        self.assertEqual(running_report["layers"]["launch"]["status"], "pending")

        for status in ("completed", "timeout", "launch_error", "launch_timeout"):
            with self.subTest(status=status):
                run_dir = self.prepare(f"terminal-{status}")
                self.set_execution(run_dir, status=status)
                metadata = self.metadata(run_dir)
                metadata["execution"]["error"] = f"fixture {status}"
                if status in {"launch_error", "launch_timeout"}:
                    metadata["execution"]["game_pid"] = None
                    metadata["execution"]["game_image_path"] = None
                game_test.atomic_write(run_dir / "run.json", json.dumps(metadata))
                report = game_test.build_report(run_dir)
                self.assertEqual(report["status"], "fail")
                self.assertEqual(report["layers"]["launch"]["status"], "fail")
                if status == "completed":
                    self.assertIn(
                        "completed without the required native GameTest evidence",
                        " ".join(report["layers"]["launch"]["errors"]),
                    )
                else:
                    self.assertIn(f"fixture {status}", report["layers"]["launch"]["errors"])

    def test_junit_fails_for_source_and_terminal_evidence_errors_without_native_case_failure(self):
        source_failure = self.prepare("junit-source-failure")
        self.set_execution(source_failure)
        self.write_events(source_failure, game_test.FLOW_CASES, include_end=True)
        (source_failure / "client" / "sdgo" / "core.dll").write_bytes(b"tampered")
        source_report = game_test.build_report(source_failure)
        self.assertEqual(source_report["status"], "fail")
        self.assertEqual(source_report["layers"]["native"]["status"], "pass")
        source_suite = ET.parse(
            source_failure / "receipts" / "junit.xml"
        ).getroot().find("testsuite")
        self.assertEqual(source_suite.get("failures"), "1")
        self.assertEqual(source_suite.get("tests"), str(len(game_test.FLOW_CASES) + 1))
        self.assertEqual(
            source_suite.findall("testcase")[-1].get("name"),
            "framework.infrastructure",
        )
        self.assertIn(
            "source:",
            source_suite.findall("testcase")[-1].find("failure").get("message"),
        )

        missing_end = self.prepare("junit-missing-run-end")
        self.set_execution(missing_end)
        self.write_events(missing_end, game_test.FLOW_CASES, include_end=False)
        missing_end_report = game_test.build_report(missing_end)
        self.assertEqual(missing_end_report["status"], "fail")
        self.assertEqual(missing_end_report["layers"]["native"]["status"], "pending")
        missing_suite = ET.parse(
            missing_end / "receipts" / "junit.xml"
        ).getroot().find("testsuite")
        self.assertEqual(missing_suite.get("failures"), "1")
        self.assertEqual(missing_suite.get("tests"), str(len(game_test.FLOW_CASES) + 1))
        self.assertIn(
            "completed without the required native GameTest evidence",
            missing_suite.findall("testcase")[-1].find("failure").get("message"),
        )

    def test_junit_native_case_failure_keeps_existing_case_count(self):
        run_dir = self.prepare("junit-native-case-failure")
        self.set_execution(run_dir)
        self.write_events(
            run_dir,
            game_test.FLOW_CASES,
            include_end=True,
            end_status="fail",
        )
        events_path = Path(self.metadata(run_dir)["client"]["events"])
        events = [
            json.loads(line)
            for line in events_path.read_text(encoding="utf-8").splitlines()
        ]
        failed_case = next(event for event in events if event["event"] == "case_end")
        failed_case["status"] = "fail"
        failed_case["message"] = "fixture native case failure"
        events_path.write_text(
            "".join(json.dumps(event) + "\n" for event in events),
            encoding="utf-8",
        )

        report = game_test.build_report(run_dir)
        self.assertEqual(report["status"], "fail")
        suite = ET.parse(run_dir / "receipts" / "junit.xml").getroot().find("testsuite")
        self.assertEqual(suite.get("tests"), str(len(game_test.FLOW_CASES)))
        self.assertEqual(suite.get("failures"), "1")
        self.assertNotIn(
            "framework.infrastructure",
            [case.get("name") for case in suite.findall("testcase")],
        )

    def test_complete_real_flow_receipt_passes(self):
        run_dir = self.prepare("pass")
        self.set_execution(run_dir)
        self.write_events(run_dir, game_test.FLOW_CASES, include_end=True)
        report = game_test.build_report(run_dir)
        self.assertEqual(report["status"], "pass")
        self.assertEqual(report["layers"]["source"]["status"], "bound")
        self.assertTrue((run_dir / "receipts" / "report.json").is_file())
        self.assertTrue((run_dir / "receipts" / "junit.xml").is_file())
        suite = ET.parse(run_dir / "receipts" / "junit.xml").getroot().find("testsuite")
        self.assertEqual(suite.get("tests"), str(len(game_test.FLOW_CASES)))
        self.assertEqual(suite.get("failures"), "0")
        self.assertNotIn(
            "framework.infrastructure",
            [case.get("name") for case in suite.findall("testcase")],
        )

    def test_native_battle_ai_policy_reload_error_fails_receipt(self):
        run_dir = self.prepare("battle-ai-policy-reload-error")
        self.set_execution(run_dir)
        self.write_events(run_dir, game_test.FLOW_CASES, include_end=True)
        log = run_dir / "client/sdgo/logs/sdgo.log"
        log.parent.mkdir(parents=True, exist_ok=True)
        log.write_text(
            "[error] battle_ai: Lua reload rejected; previous policy retained: too many upvalues\n",
            encoding="utf-8",
        )

        report = game_test.build_report(run_dir)
        native = report["layers"]["native"]
        self.assertEqual(report["status"], "fail")
        self.assertEqual(native["status"], "fail")
        self.assertEqual(native["battle_ai_policy_reload"]["count"], 1)
        self.assertIn("rejected 1 native Lua policy reload", " ".join(native["errors"]))

    def test_native_battle_ai_policy_reload_ignores_prelaunch_log_bytes(self):
        run_dir = self.prepare("battle-ai-prelaunch-log")
        self.set_execution(run_dir)
        self.write_events(run_dir, game_test.FLOW_CASES, include_end=True)
        log = run_dir / "client/sdgo/logs/sdgo.log"
        log.parent.mkdir(parents=True, exist_ok=True)
        stale = "[error] battle_ai: Lua reload rejected; previous policy retained: stale\n"
        log.write_text(stale + "[info] battle_ai: policies loaded\n", encoding="utf-8")
        metadata = self.metadata(run_dir)
        log_stat = log.stat()
        metadata["execution"]["native_log_start"] = len(stale.encode("utf-8"))
        metadata["execution"]["native_log_identity"] = {
            "device": log_stat.st_dev,
            "inode": log_stat.st_ino,
        }
        game_test.atomic_write(run_dir / "run.json", json.dumps(metadata))

        report = game_test.build_report(run_dir)
        self.assertEqual(report["status"], "pass")
        self.assertNotIn("battle_ai_policy_reload", report["layers"]["native"])

    def test_native_battle_ai_policy_reload_reads_rotated_log_from_start(self):
        run_dir = self.prepare("battle-ai-rotated-log")
        self.set_execution(run_dir)
        self.write_events(run_dir, game_test.FLOW_CASES, include_end=True)
        log = run_dir / "client/sdgo/logs/sdgo.log"
        log.parent.mkdir(parents=True, exist_ok=True)
        stale = "[info] previous session log bytes that must be skipped\n"
        log.write_text(stale, encoding="utf-8")
        old_stat = log.stat()
        metadata = self.metadata(run_dir)
        metadata["execution"]["native_log_start"] = len(stale.encode("utf-8"))
        metadata["execution"]["native_log_identity"] = {
            "device": old_stat.st_dev,
            "inode": old_stat.st_ino,
        }
        game_test.atomic_write(run_dir / "run.json", json.dumps(metadata))

        log.unlink()
        rejection = (
            "[error] battle_ai: Lua reload rejected; previous policy retained: rotated\n"
        )
        log.write_text(rejection + ("[info] new session padding\n" * 4), encoding="utf-8")
        self.assertGreater(log.stat().st_size, len(stale.encode("utf-8")))

        report = game_test.build_report(run_dir)
        native = report["layers"]["native"]
        self.assertEqual(report["status"], "fail")
        self.assertEqual(native["battle_ai_policy_reload"]["messages"], [rejection.strip()])

    def test_wrong_pid_image_malformed_and_premature_pass_fail(self):
        scenarios = ("pid", "image", "malformed", "premature")
        for scenario in scenarios:
            with self.subTest(scenario=scenario):
                run_dir = self.prepare(f"bad-{scenario}")
                self.set_execution(run_dir)
                metadata = self.metadata(run_dir)
                path = Path(metadata["client"]["events"])
                if scenario == "malformed":
                    path.write_bytes(b'{"run_id":')
                elif scenario == "premature":
                    self.write_events(run_dir, game_test.FLOW_CASES[:2], include_end=True)
                else:
                    event = self.event(metadata, "run_begin")
                    if scenario == "pid":
                        event["pid"] = 9999
                    else:
                        event["image_path"] = str(self.root / "foreign" / "GOnline.exe")
                    path.write_text(json.dumps(event) + "\n")
                report = game_test.build_report(run_dir)
                self.assertEqual(report["status"], "fail")

    def test_run_refuses_stale_events_execution_and_existing_lock(self):
        for kind in ("events", "execution", "lock"):
            with self.subTest(kind=kind):
                run_dir = self.prepare(f"stale-{kind}")
                metadata = self.metadata(run_dir)
                if kind == "events":
                    Path(metadata["client"]["events"]).write_bytes(b"")
                elif kind == "execution":
                    metadata["execution"] = {"status": "failed"}
                    game_test.atomic_write(run_dir / "run.json", json.dumps(metadata))
                else:
                    (run_dir / ".run.lock").write_text('{"token":"other","pid":47616}')
                with mock.patch.object(game_test.subprocess, "Popen") as popen:
                    with self.assertRaises(game_test.GameTestError):
                        game_test.run_prepared(run_dir, timeout=0, launch_timeout=0)
                popen.assert_not_called()
                if kind == "lock":
                    self.assertEqual(
                        json.loads((run_dir / ".run.lock").read_text())["token"],
                        "other",
                    )


class RecordingAudioSettingsTests(unittest.TestCase):
    def test_review_footage_keeps_post_effects_and_plays_at_1080p(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            path = root / 'config.xml'
            path.write_text('<Config><Video><ScreenMode width="1024" height="768" bpp="32" mode="window" windowFull="0"/>'
                            '<GameScreenRes level="13"/><PostEffect>'
                            '<Bloom Enable="true" BloomLevel="1"/><DOF Enable="true" DOFLevel="1"/>'
                            '</PostEffect></Video><Sound><BGMVolume Value="22" use="true"/>'
                            '<EffectVolume Value="22" use="true"/><VoiceVolume Value="56" use="true"/></Sound></Config>')
            game_test.configure_muted_audio(root, review_footage=True)
            tree = ET.parse(path)
            self.assertEqual(tree.find('Video/GameScreenRes').get('level'), '12')
            self.assertEqual(tree.find('Video/PostEffect/Bloom').attrib, {'Enable': 'true', 'BloomLevel': '1'})
            self.assertEqual(tree.find('Sound/BGMVolume').get('Value'), '0')
            with self.assertRaises(game_test.GameTestError):
                game_test.validate_muted_audio(root)
            game_test.validate_muted_audio(root, review_footage=True)
            game_test.configure_muted_audio(root)
            self.assertEqual(ET.parse(path).find('Video/PostEffect/Bloom').get('BloomLevel'), '0')
            game_test.validate_muted_audio(root)

    def test_sfx_only_disables_music_and_preserves_other_settings(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            path = root / "config.xml"
            path.write_text('<Config><Video Value="keep"/><Sound>'
                            '<BGMVolume Value="22" use="true"/>'
                            '<EffectVolume Value="22" use="false"/>'
                            '<VoiceVolume Value="56" use="true"/>'
                            '</Sound></Config>')
            receipt = game_test.configure_sfx_only(root)
            tree = ET.parse(path)
            self.assertEqual(tree.find('Sound/BGMVolume').attrib, {'Value': '0', 'use': 'false'})
            self.assertEqual(tree.find('Sound/EffectVolume').attrib, {'Value': '22', 'use': 'true'})
            self.assertEqual(tree.find('Sound/VoiceVolume').get('Value'), '56')
            self.assertEqual(tree.find('Video').get('Value'), 'keep')
            self.assertEqual(receipt['audio'], 'sfx_only')

    def test_muted_effects_get_an_audible_default(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root/'config.xml').write_text('<Config><Sound><BGMVolume Value="1"/>'
                                          '<EffectVolume Value="0" use="false"/></Sound></Config>')
            self.assertEqual(game_test.configure_sfx_only(root)['effect_volume'], 40)

    def test_missing_audio_settings_fail_without_changing_the_file(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            path = root/'config.xml'
            original = b'<Config><Sound><EffectVolume Value="22"/></Sound></Config>'
            path.write_bytes(original)
            with self.assertRaises(game_test.GameTestError):
                game_test.configure_sfx_only(root)
            self.assertEqual(path.read_bytes(), original)


class RecordingLifecycleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location('game_test_record', ROOT/'tools/game_test_record.py')
        cls.recorder = importlib.util.module_from_spec(spec)
        with mock.patch.dict(sys.modules, {'game_test': game_test}):
            spec.loader.exec_module(cls.recorder)

    def test_wrong_process_is_rejected_before_any_capture_starts(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            metadata = {'client': {'game': str(root/'GOnline.exe')}}
            with mock.patch.object(game_test, 'process_image_path', return_value=str(root/'other.exe')), \
                    mock.patch.object(self.recorder.subprocess, 'Popen') as popen:
                result = self.recorder.capture(metadata, {'case':'pvp.ai_spawn','pid':99}, root, 25, root/'helper.exe')
            self.assertEqual(result['status'], 'discarded')
            self.assertIn('no longer owns', result['reason'])
            popen.assert_not_called()
            self.assertFalse(list(root.glob('*.mp4')))

    def test_failed_native_run_deletes_only_its_pending_clip(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            pending = root/'pvp.pending.mp4'
            pending.write_bytes(b'failed video')
            other = root/'user-video.mp4'
            other.write_bytes(b'preserve')
            record = {'status':'pending_validation','path':str(pending)}
            self.recorder.finalize_clip(record, False)
            self.assertEqual(record['status'], 'discarded')
            self.assertFalse(pending.exists())
            self.assertEqual(other.read_bytes(), b'preserve')

    def test_silent_or_black_candidates_are_deleted(self):
        for output in ('RMS level dB: -inf',
                       'RMS level dB: -20.0\nblack_start:0 black_end:25 black_duration:25'):
            with self.subTest(output=output), tempfile.TemporaryDirectory() as temporary:
                pending = Path(temporary)/'scene.pending.mp4'
                pending.write_bytes(b'invalid video')
                record = {'status':'pending_validation','path':str(pending),'duration_limit_seconds':25}
                completed = game_test.subprocess.CompletedProcess([], 0, b'', output.encode())
                with mock.patch.object(self.recorder.shutil, 'which', return_value='ffmpeg'), \
                        mock.patch.object(self.recorder.subprocess, 'run', return_value=completed), \
                        mock.patch.object(self.recorder.subprocess, 'CREATE_NO_WINDOW', 0, create=True):
                    self.recorder.finalize_clip(record, True)
                self.assertEqual(record['status'], 'discarded')
                self.assertFalse(pending.exists())

    def test_recording_refuses_changed_music_setting(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root/'config.xml').write_text('<Config><Sound><BGMVolume Value="1" use="true"/>'
                                          '<EffectVolume Value="22" use="true"/></Sound></Config>')
            with self.assertRaisesRegex(game_test.GameTestError, 'policy changed'):
                self.recorder.validate_audio_policy({'client':{'root':str(root)}, 'recording':{'audio':'sfx_only'}})

    def test_failed_media_validator_deletes_candidate(self):
        with tempfile.TemporaryDirectory() as temporary:
            pending = Path(temporary)/'scene.pending.mp4'
            pending.write_bytes(b'candidate')
            record = {'status':'pending_validation','path':str(pending),'duration_limit_seconds':25}
            with mock.patch.object(self.recorder.shutil, 'which', return_value='ffmpeg'), \
                    mock.patch.object(self.recorder.subprocess, 'run', side_effect=FileNotFoundError), \
                    mock.patch.object(self.recorder.subprocess, 'CREATE_NO_WINDOW', 0, create=True):
                self.recorder.finalize_clip(record, True)
            self.assertEqual(record['status'], 'discarded')
            self.assertFalse(pending.exists())

    def test_native_pass_without_any_footage_is_not_recording_success(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            helper = root/'helper.exe'
            helper.write_bytes(b'fixture')
            metadata = {'run_id':'fixture', 'plan':{'mode_sequence':'1,3'},
                        'client':{'events':str(root/'events.jsonl')}}
            with mock.patch.object(game_test, 'validate_metadata', return_value=metadata), \
                    mock.patch.object(self.recorder, 'validate_audio_policy'), \
                    mock.patch.object(game_test, 'run_prepared', return_value={'status':'pass'}):
                result = self.recorder.run_and_record(root/'run', root/'videos', helper)
            self.assertEqual(result['test_status'], 'pass')
            self.assertEqual(result['recording_status'], 'failed')
            self.assertEqual(result['clips'], [])


class ExistingCredentialProfileTests(unittest.TestCase):
    def profile(self, *, state='existing_account', username='gm_fixture', password='0123456789abcdef0123456789abcdef', password_format='md5'):
        p = configparser.ConfigParser(interpolation=None)
        p['account'] = {'username':username,'password':password,'password_format':password_format}
        p['registration'] = {'state':state}
        return p

    def test_explicit_existing_import_accepts_native_md5_credential_without_registration(self):
        with tempfile.TemporaryDirectory() as temporary:
            path=Path(temporary)/'existing.ini'
            game_test.write_ini(path,self.profile())
            profile=game_test.load_account_profile(path)
            self.assertEqual(profile['account']['password_format'],'md5')
            self.assertEqual(profile['registration']['state'],'existing_account')

    def test_imported_hash_rejects_invalid_shape_and_unknown_format(self):
        for password,fmt in [('short','md5'),('z'*32,'md5'),('a'*32,'unknown')]:
            with self.subTest(password=password,fmt=fmt):
                p=self.profile(password=password,password_format=fmt)
                with self.assertRaises(game_test.GameTestError):
                    game_test.validate_account_credentials(p,p['account']['username'],password)

    def test_hash_import_cannot_masquerade_as_first_registration(self):
        for state in ('pending_first_login','registered','auth_accepted'):
            with self.subTest(state=state):
                p=self.profile(state=state)
                with self.assertRaises(game_test.GameTestError):
                    game_test.validate_account_credentials(p,p['account']['username'],p['account']['password'])

    def test_existing_plain_password_uses_native_account_limits(self):
        p=self.profile(username='existing',password='short1',password_format='plain')
        game_test.validate_account_credentials(p,'existing','short1')
        for username,password in [('x'*15,'short1'),('existing','bad\nvalue'),('existing','')]:
            with self.assertRaises(game_test.GameTestError):
                game_test.validate_account_credentials(p,username,password)


class GitSourceRefTests(unittest.TestCase):
    def test_status_timeout_keeps_verified_commit_and_unknown_cleanliness(self):
        commit = "a" * 40
        with mock.patch.object(game_test.subprocess, "run", side_effect=[
            game_test.subprocess.CompletedProcess([], 0, stdout=commit + "\n"),
            game_test.subprocess.TimeoutExpired(["git", "status"], 30),
        ]) as run:
            self.assertEqual(game_test.git_source_ref(ROOT), {"commit": commit, "dirty": None})
        if game_test.os.name == "nt":
            self.assertTrue(all(call.kwargs["creationflags"] == game_test.subprocess.ABOVE_NORMAL_PRIORITY_CLASS
                                for call in run.call_args_list))

    def test_failed_head_does_not_invent_a_commit_or_clean_state(self):
        with mock.patch.object(game_test.subprocess, "run", side_effect=FileNotFoundError):
            self.assertEqual(game_test.git_source_ref(ROOT), {"commit": None, "dirty": None})


if __name__ == "__main__":
    unittest.main()
