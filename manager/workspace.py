"""One explicit local workspace, defaulting to the ordinary player view."""
from __future__ import annotations
import copy
import configparser
from pathlib import Path
import re
import uuid
from contextlib import ExitStack, contextmanager
from . import distribution, registry, storage
from owner import timezones

EXES = {'GOnline.exe': 'client', 'BattleServer.exe': 'battle', 'AgentServer.exe': 'agent', 'WorldServer.exe': 'world'}


class Workspace:
    def __init__(self, root, contracts):
        self.root = Path(root).resolve()
        self.path = self.root / 'manager.json'
        self.contracts = registry.load(Path(__file__).parent/'addons')
        self.contracts.update(registry.load(contracts))
        self.mode = 'standard'
        self.providers = {}
        self.settings = storage.read_json(self.path, {'schema_version': 1, 'hosts': [], 'modules': {}})
        if self.settings.get('schema_version') != 1 or not isinstance(self.settings.get('hosts'), list):
            raise ValueError('Manager 工作区版本无效')
        from .supervisor import ServiceRegistry
        self.services = ServiceRegistry(self)
        from .change_review import ChangeReviews
        self.change_reviews=ChangeReviews(self)

    def require_developer(self):
        if self.mode != 'developer':
            raise PermissionError('此信息仅在开启「开发者选项」后提供')

    def close(self):
        from .update_restart import pending
        if pending(self.root):self.services.prepare_restart()
        self.services.close()
        for provider in self.providers.values():
            with provider.lock:
                if provider.engine is not None and hasattr(provider.engine, 'close'):
                    provider.engine.close()
                provider.engine = None

    def save_workspace(self):
        storage.atomic(self.path, storage.json_bytes(self.settings))

    def set_mode(self, mode):
        if mode not in ('standard', 'developer'):
            raise ValueError('界面模式无效')
        self.mode = mode
        return self.public()

    def set_display_timezone(self, offset):
        self.settings['display_utc_offset_minutes']=timezones.validate_offset(offset)
        self.save_workspace()
        return self.public()

    def add_host(self, path):
        path = Path(path).resolve(strict=True)
        role = next((role for exe, role in EXES.items() if (path / exe).is_file()), None)
        if role is None and(path/'sdgo/client-source.json').is_file():
            from .client_runtime import installed_source
            if path==path.parent:raise ValueError('请选择独立的客户端文件夹')
            installed_source(path);role='client'
        if role is None:
            candidates=[child for child in path.iterdir() if child.is_dir() and not child.is_symlink()]
            for child in list(candidates):
                if child.name.casefold()=='server':candidates.extend(c for c in child.iterdir() if c.is_dir() and not c.is_symlink())
            found=[child for child in candidates if child.resolve().is_relative_to(path) and any((child/exe).is_file() for exe in EXES)]
            if not found:raise ValueError('这个目录中没有找到客户端或服务器，请选择单机版目录或具体服务器目录')
            for child in found:self.add_host(child)
            return self.public()
        for host in self.settings['hosts']:
            if Path(host['path']).resolve() == path:
                return self.public()
        # Mods alone do not imply DIY ownership. Owners explicitly take over;
        # copied player bindings continue to follow their publisher.
        from .owner_channel import default_mode
        runtime_mode=default_mode(path)
        self.settings['hosts'].append({'id': uuid.uuid4().hex[:12], 'path': str(path), 'name': path.name, 'role': role,
                                       'runtime_mode':runtime_mode})
        self.save_workspace()
        return self.public()

    def host(self, identity):
        for host in self.settings['hosts']:
            if host['id'] == identity:
                return host
        raise ValueError('找不到对应的游戏或服务器目录')

    def _mod_directory(self, host, identity):
        candidates = [storage.safe_child(host['path'], 'sdgo/'+tree+'/'+identity)
                      for tree in ('mods','owner-mods','local-mods')]
        installed = [path for path in candidates if (path/'mod.ini').is_file()]
        if len(installed)>1:raise ValueError('Mod 标识在共享目录与本地目录中重复：'+identity)
        return installed[0] if installed else candidates[0]

    def _installed(self, host, all_mods=False):
        result = []
        roots = [Path(host['path'])/'sdgo'/tree for tree in ('mods','owner-mods','local-mods')]
        folders = [folder for root in roots if root.is_dir() for folder in sorted(root.iterdir())]
        for folder in folders:
            root = folder.parent
            if not folder.is_dir() or not registry.ID.fullmatch(folder.name):
                continue
            ini = folder / 'mod.ini'
            if not ini.is_file():
                continue
            raw = ini.read_bytes()
            value = storage.ini_values(raw)
            if not value.has_section('mod') or value.get('mod', 'id', fallback=folder.name) != folder.name:
                continue
            contract = self.contracts.get(folder.name)
            # An addon can register its own contract in its installed directory.
            if contract is None and (folder / 'manager.json').is_file():
                contract = registry.load(root).get(folder.name)
            manager_raw = (folder / 'manager.json').read_bytes() if (folder / 'manager.json').is_file() else None
            scope = distribution.resolve(raw, manager_raw, allow_legacy_public=True)
            if root.name=='local-mods':scope=distribution.LOCAL_ONLY
            if root.name=='owner-mods' and scope!=distribution.OWNER:raise ValueError('本服 Mod 分发声明与安装目录不一致：'+folder.name)
            global_path = Path(host['path']) / 'sdgo/sdgo.ini'
            global_raw = global_path.read_bytes() if global_path.exists() else b''
            global_ini = storage.ini_values(global_raw)
            enabled = value.getint('mod', 'enabled', fallback=1) != 0
            category = value.get('mod', 'category', fallback=contract.get('category','other') if contract else 'other')
            if not all_mods and self.mode != 'developer' and category == 'development':
                continue
            feature = value.get('mod', 'feature', fallback=folder.name)
            blocked = []
            for section, key in [('categories', category), ('features', feature), ('mods', folder.name)]:
                if global_ini.get(section, key, fallback='1').strip() == '0':
                    blocked.append(section + '.' + key)
            title = contract['title'] if contract else value.get('mod', 'name', fallback=folder.name)
            runtime_enabled=enabled and not blocked
            if contract and contract.get('runtime_enabled_setting'):
                field=next(f for f in contract['settings']if f['id']==contract['runtime_enabled_setting'])
                cfg=value if field['file']=='mod.ini'else storage.ini_values((folder/field['file']).read_bytes()if(folder/field['file']).is_file()else b'')
                runtime_enabled=runtime_enabled and cfg.getboolean('settings',field['key'],fallback=field.get('default',True))
            result.append({'id': folder.name, 'title': title, 'category': category, 'feature': feature,
                           'description': contract.get('description', '') if contract else '此 Mod 未登记详细配置。',
                           'enabled': enabled and not blocked, 'manifest_enabled': enabled,'runtime_enabled':runtime_enabled,
                           'blocked_by': blocked, 'registered': contract is not None,
                           'distribution': scope, 'redistributable': scope == distribution.PUBLIC,
                           'version': value.get('mod', 'version', fallback=''),
                           'provider': contract.get('provider') if contract else None,
                           'revision': storage.revision(raw),
                           'archived': (contract.get('presentation')=='automatic_fix' if contract else category=='fixes'),
                           'configured': 'installed', 'runtime_status': 'unverified',
                           'settings_count': len([f for f in contract.get('settings',[]) if f['audience']=='user' or self.mode=='developer']) if contract else 0})
        return result

    @contextmanager
    def _change_lease(self):
        from .target_locks import lease
        with ExitStack()as stack:
            for path in sorted({str(Path(h['path']).resolve()).casefold()for h in self.settings['hosts']}):
                stack.enter_context(lease('host:'+path))
            yield

    def dependency_nodes(self):
        from .dependencies import with_content
        nodes=[]
        for host in self.settings['hosts']:
            roots={tree:Path(host['path'])/'sdgo'/tree for tree in ('mods','owner-mods','local-mods')}
            contracts={tree:registry.load(path)for tree,path in roots.items()}
            for mod in self._installed(host,True):
                root=self._mod_directory(host,mod['id']);contract=contracts[root.parent.name].get(mod['id'],{})
                if mod['id'] == 'map_catalog':
                    overlay = root/'resource-overlay.ini'
                    if overlay.is_file():
                        contract = with_content({'id': mod['id'], **contract}, overlay.read_bytes())
                values={};files={}
                for field in contract.get('settings',[]):
                    name=field['file']
                    if self._client_xml_field(field):
                        path=Path(host['path'])/name;value=storage.client_timer_fps(path.read_bytes())if path.exists()else field.get('default','')
                    else:
                        if name not in files:
                            path=root/name;files[name]=storage.ini_values(path.read_bytes()if path.exists()else b'')
                        value=files[name].get('settings',field['key'],fallback=None)
                        if value is None and name=='config.ini':value=storage.ini_values((root/'mod.ini').read_bytes()).get('settings',field['key'],fallback=None)
                        if value is None:value=field.get('default','')
                    if field['type']=='boolean':value=str(value).lower()in('1','true')
                    elif field['type']=='integer':value=int(value if str(value).strip() else field.get('default',0))
                    elif field['type']=='number':value=float(value if str(value).strip() else field.get('default',0))
                    values[field['id']]=value
                gate=contract.get('runtime_enabled_setting')
                nodes.append({**mod,'enabled':mod['enabled']and(not gate or bool(values.get(gate))),
                              'host':host['id'],'role':host['role'],'root':str(root),'contract':contract,'settings':values})
        return nodes

    def _check_transition(self,before,after):
        from .dependencies import enforce_transition
        enforce_transition(before,after)
        old={(n['host'],n['id']):n for n in before}
        for node in after:
            prior=old[(node['host'],node['id'])]
            if not prior['enabled']or node['enabled']:continue
            from .dependencies import content_files
            files=content_files({'id':node['id'],**node['contract']})
            if any((Path(node['root'])/name).is_file()and(Path(node['root'])/name).stat().st_size for name in files):
                raise ValueError(node['title']+'：已安装内容仍依赖此功能；请先处理相关内容或取消引用，现有玩家资产不会自动删除')

    def require_redistributable(self, host_id, mod_ids):
        installed = {item['id']: item for item in self._installed(self.host(host_id))}
        unknown = set(mod_ids) - installed.keys()
        if unknown:
            raise ValueError('Mod 未安装：' + '、'.join(sorted(unknown)))
        blocked = [identity for identity in mod_ids if not installed[identity]['redistributable']]
        if blocked:
            if all(installed[identity]['distribution']==distribution.OWNER for identity in blocked):
                raise ValueError('本服程序通过发布页分发，不进入公共导出包：'+'、'.join(blocked))
            raise ValueError('仅本地 Mod 禁止导出：' + '、'.join(blocked))

    def public(self):
        hosts = []
        for host in self.settings['hosts']:
            path = Path(host['path']) / 'sdgo/sdgo.ini'
            raw=path.read_bytes()if path.exists()else b'';inventory_error=''
            try:
                mods=self._installed(host);global_ini=storage.ini_values(raw)
            except(OSError,ValueError,KeyError,TypeError,configparser.Error):
                mods=[];global_ini=storage.ini_values(b'')
                inventory_error='已安装插件的清单不完整；先通过服主配置更新修复，原文件会保留在恢复目录'
            from .runtime_state import host_mod_states
            observed=host_mod_states(host,mods)
            for mod in mods:
                mod['runtime']=observed[mod['id']];mod['runtime_status']=mod['runtime']['status']
            hosts.append({**host,'inventory_error':inventory_error,'complete_runtime':host['role']=='client'and(Path(host['path'])/'sdgo/client-source.json').is_file(), 'mods': [m for m in mods if not m['archived']], 'archive':[m for m in mods if m['archived']], 'global_revision': storage.revision(raw),
                          'categories':{key:global_ini.get('categories',key,fallback='1')!='0' for key in ('gameplay','network')}})
        display_offset=self.settings.get('display_utc_offset_minutes')
        result = {'mode': self.mode, 'hosts': hosts, 'schema_version': 1,
                  'timezone':{'configured_offset_minutes':display_offset,
                              'effective_offset_minutes':timezones.effective_offset(display_offset)},
                  'panels':[{'id':key, 'title':provider.title,
                             **({'nav_group':'game'} if getattr(provider,'nav_group',None)=='game' else {})}
                            for key,provider in self.providers.items()]}
        return result

    def details(self, host_id, mod_id, *, internal=False):
        host = self.host(host_id)
        contract = self.contracts.get(mod_id)
        mod_dir = self._mod_directory(host, mod_id)
        if not (mod_dir / 'mod.ini').is_file():
            raise ValueError('当前目录未安装此功能')
        if contract is None:
            contract = registry.load(mod_dir.parent).get(mod_id)
        if contract is None:
            raise ValueError('此功能尚未登记详细配置')
        if host['role'] not in contract.get('hosts', []):
            raise ValueError('此功能不适用于当前目录（不属于所选宿主）')
        contract=copy.deepcopy(contract)
        overlay = mod_dir / 'resource-overlay.ini'
        if mod_id == 'map_catalog' and overlay.is_file():
            from .dependencies import with_content
            contract = with_content(contract, overlay.read_bytes())
        contract['settings']=[field for field in contract.get('settings',[]) if field['audience']=='user' or self.mode=='developer' or internal]
        files = {}
        values = {}
        for field in contract.get('settings', []):
            name = field['file']
            if name not in files:
                target = storage.safe_child(host['path'], name) if self._client_xml_field(field) else storage.safe_child(mod_dir, name)
                raw = target.read_bytes() if target.exists() else b''
                files[name] = {'raw': raw, 'revision': storage.revision(raw)}
                if not self._client_xml_field(field):
                    files[name]['values'] = storage.ini_values(raw)
            if self._client_xml_field(field):
                value = storage.client_timer_fps(files[name]['raw'])
            else:
                value = files[name]['values'].get('settings', field['key'], fallback=None)
            if value is None and name == 'config.ini':
                value = storage.ini_values((mod_dir / 'mod.ini').read_bytes()).get('settings', field['key'], fallback=None)
            if value is None:
                value = field.get('default', '')
            if field['type'] == 'boolean':
                value = str(value).lower() in ('1', 'true')
            elif field['type'] == 'integer':
                value = int(value) if str(value).strip() else 0
            elif field['type'] == 'number':
                value = float(value)
            values[field['id']] = value
        from .runtime_state import mod_state
        installed=next((m for m in self._installed(host)if m['id']==mod_id),{})
        return {'contract': contract, 'values': values, 'revisions': {name: entry['revision'] for name, entry in files.items()},
                'runtime':mod_state(host,mod_id,installed.get('runtime_enabled',installed.get('enabled',False)))}

    @staticmethod
    def _client_xml_field(field):
        return (field['file'], field.get('section', 'settings'), field['key']) == registry.CLIENT_XML_SETTING

    def configure(self, host_id, mod_id, values, revisions, *, internal=False):
        with self._change_lease(), storage.LOCK:
            # Only trusted Python providers can request hidden storage fields.
            # HTTP settings calls keep the default user/developer visibility.
            current = self.details(host_id, mod_id, internal=internal)
            fields = {field['id']: field for field in current['contract'].get('settings', [])}
            if not isinstance(values, dict) or set(values) - fields.keys():
                raise ValueError('请求包含未登记的配置项')
            updates = {}
            for key, value in values.items():
                field = fields[key]
                updates.setdefault(field['file'], []).append((field, registry.validate(field, value)))
            before=self.dependency_nodes();after=copy.deepcopy(before)
            next(n for n in after if n['host']==host_id and n['id']==mod_id)['settings'].update(values)
            for node in after:
                if node['host']==host_id and node['id']==mod_id:
                    gate=node['contract'].get('runtime_enabled_setting')
                    if gate:node['enabled']=node['manifest_enabled']and not node['blocked_by']and bool(node['settings'].get(gate))
            self._check_transition(before,after)
            host = self.host(host_id)
            root = self._mod_directory(host, mod_id)
            candidates = {}
            for name, changes in updates.items():
                xml = self._client_xml_field(changes[0][0])
                if any(self._client_xml_field(field) != xml for field, _ in changes):
                    raise ValueError('配置文件类型冲突')
                path = storage.safe_child(host['path'], name) if xml else storage.safe_child(root, name)
                raw = path.read_bytes() if path.exists() else b''
                if revisions.get(name) != storage.revision(raw):
                    raise storage.Conflict('配置已被其他工具改变，请刷新后重试')
                if xml:
                    if host['role'] != 'client' or name != 'config.xml' or len(changes) != 1:
                        raise ValueError('客户端 XML 配置目标无效')
                    new = storage.patch_client_timer_fps(raw, changes[0][1])
                else:
                    new = storage.patch_ini(raw, [('settings', field['key'], value) for field, value in changes])
                candidates[path] = (raw, new)
            written = []
            try:
                for path, (old, new) in candidates.items():
                    storage.atomic(path, new)
                    written.append(path)
            except OSError:
                for path in reversed(written):
                    storage.atomic(path, candidates[path][0])
                raise
            from .runtime_state import mod_state
            enabled=next(n for n in after if n['host']==host_id and n['id']==mod_id)['enabled']
            runtime=mod_state(host,mod_id,enabled)
            if mod_id == 'native_display' and enabled and 'lighting' in values:
                from .lighting_cache import prepare
                prepare(Path(host['path']))
            hot=bool(values)and all(fields[k].get('activation')=='hot_reload'for k in values)
            return {**self.details(host_id, mod_id, internal=internal), 'saved': True, 'activation':'hot_reload'if hot else'restart_required','runtime':runtime}

    def toggle(self, host_id, mod_id, enabled, expected):
        if type(enabled) is not bool or not registry.ID.fullmatch(mod_id):
            raise ValueError('Mod 开关无效')
        host = self.host(host_id)
        if mod_id not in {item['id'] for item in self._installed(host)}:
            raise ValueError('当前目录未安装此功能')
        path = storage.safe_child(host['path'],'sdgo/sdgo.ini')
        with self._change_lease(), storage.LOCK:
            raw = path.read_bytes() if path.exists() else b''
            manifest = self._mod_directory(host, mod_id)/'mod.ini'
            mod_raw = manifest.read_bytes()
            before=self.dependency_nodes();after=copy.deepcopy(before)
            node=next(n for n in after if n['host']==host_id and n['id']==mod_id)
            gate=node['contract'].get('runtime_enabled_setting')
            node['enabled']=enabled and not[b for b in node['blocked_by']if b!='mods.'+mod_id]and(not gate or bool(node['settings'].get(gate)))
            self._check_transition(before,after)
            if not isinstance(expected, dict) or expected.get('global') != storage.revision(raw) or expected.get('manifest') != storage.revision(mod_raw):
                raise storage.Conflict('全局配置已改变，请刷新后重试')
            storage.atomic(manifest, storage.patch_ini(mod_raw, [('mod', 'enabled', '1' if enabled else '0')]))
            try:
                storage.atomic(path, storage.patch_ini(raw, [('mods', mod_id, '1' if enabled else '0')]))
            except OSError:
                storage.atomic(manifest, mod_raw)
                raise
            if mod_id == 'native_display' and enabled:
                from .lighting_cache import prepare
                prepare(Path(host['path']))
        return {**self.public(), 'saved': True, 'activation': 'restart_required'}

    def category(self,host_id,key,enabled,expected):
        if key not in ('gameplay','network') or type(enabled) is not bool:raise ValueError('功能分类开关无效')
        host=self.host(host_id);path=storage.safe_child(host['path'],'sdgo/sdgo.ini')
        with self._change_lease(), storage.LOCK:
            raw=path.read_bytes() if path.exists() else b''
            before=self.dependency_nodes();after=copy.deepcopy(before)
            for node in after:
                if node['host']==host_id and node['category']==key:
                    node['enabled']=enabled and node['manifest_enabled']and not[b for b in node['blocked_by']if b!='categories.'+key]
                    gate=node['contract'].get('runtime_enabled_setting')
                    if gate:node['enabled']=node['enabled']and bool(node['settings'].get(gate))
            self._check_transition(before,after)
            if expected!=storage.revision(raw):raise storage.Conflict('配置已经改变，请刷新后重试')
            storage.atomic(path,storage.patch_ini(raw,[('categories',key,'1' if enabled else '0')]))
        return {**self.public(),'saved':True,'activation':'restart_required'}
