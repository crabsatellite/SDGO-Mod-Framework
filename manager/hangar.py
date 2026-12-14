"""Owner hangar sort, GB batch recycle, and blueprint cleanup provider."""
from hashlib import sha256
import json
from pathlib import Path
from .providers import Provider
from .engines.hangar.server import Server
from . import storage


def _blueprint_digest(account_number, mode, keep_copies, instances):
    payload = [
        [int(row['user_mix_tree_item_number']), int(row['mix_tree_item_id']), int(row['repay_point'])]
        for row in instances
    ]
    raw = json.dumps(
        {'account': int(account_number), 'mode': str(mode), 'keep_copies': int(keep_copies), 'items': payload},
        separators=(',', ':'),
    ).encode('utf-8')
    return sha256(raw).hexdigest()


def _client_name_lookup(workspace):
    bp_names = {}
    unit_names = {}
    clients = [h for h in workspace.settings.get('hosts', []) if h.get('role') == 'client']
    if not clients:
        return bp_names, unit_names
    root = Path(clients[0]['path'])
    if not ((root / 'GPackData.zdx').is_file() and (root / 'GPackData.zpk').is_file()):
        return bp_names, unit_names
    try:
        from owner.units.assets import Baseline, UNIT_FILES, _decode_gdt
        from owner.units.codec import _tolerant_utf16
        from owner.units.blueprint_codec import decode as decode_blueprint
        from owner.units.indexes import catalog_records
        base = Baseline(root)
        for rel in UNIT_FILES:
            raw = base.read(rel)
            if raw:
                for row in _decode_gdt(raw):
                    if len(row) >= 105:
                        uid = int.from_bytes(row[:4], 'little')
                        if uid > 0 and row[4] == 0:
                            name = _tolerant_utf16(row[5:105]).strip()
                            if name:
                                unit_names[uid] = name
        bp_raw = base.read('gdrs/0029.gdt')
        if bp_raw:
            for row in _decode_gdt(bp_raw):
                if len(row) == 1197 and row[4] == 0:
                    rec = decode_blueprint(row)
                    if rec['id'] > 0 and rec['name']:
                        bp_names[rec['id']] = rec['name']
        for sub in ('sdgo/mods/unit_catalog/catalog.bin', 'sdgo/mods/unit_catalog/presets/catalog.bin'):
            cat = root / sub
            if cat.is_file():
                for rid, (kind, raw) in catalog_records(cat.read_bytes()).items():
                    if kind == 2 and len(raw) >= 105 and raw[4] == 0:
                        name = _tolerant_utf16(raw[5:105]).strip()
                        if name:
                            unit_names[rid] = name
                    elif kind == 33 and len(raw) == 1197 and raw[4] == 0:
                        rec = decode_blueprint(raw)
                        if rec['name']:
                            bp_names[rid] = rec['name']
    except Exception:
        return bp_names, unit_names
    return bp_names, unit_names


def _group_blueprint_instances(instances, bp_names, unit_names):
    grouped = {}
    for inst in instances:
        mix_id = int(inst['mix_tree_item_id'])
        out_uid = int(inst['out_unit_id'])
        repay = int(inst['repay_point'])
        item = grouped.get(mix_id)
        if item is None:
            item = {
                'mix_tree_item_id': mix_id,
                'blueprint_name': bp_names.get(mix_id, f'设计图 #{mix_id}'),
                'out_unit_id': out_uid,
                'target_unit_name': unit_names.get(out_uid, f'机体 #{out_uid}') if out_uid > 0 else '—',
                'owned_target': bool(inst['owned_target']),
                'total_copies': int(inst['total_copies']),
                'repay_point': repay,
                'delete_count': 0,
                'subtotal_gb': 0,
            }
            grouped[mix_id] = item
        item['delete_count'] += 1
        item['subtotal_gb'] += repay
    return sorted(grouped.values(), key=lambda r: (-r['subtotal_gb'], -r['delete_count'], r['mix_tree_item_id']))


class Hangar(Provider):
    id,title='hangar','机库整理与批量回收服务端'
    fields={'server_ini':'目标原生服务器 INI（需含 DB Game、DB Member、DB StoreBilling）'}

    def revision(self):return storage.revision(storage.json_bytes(self.config))

    @staticmethod
    def _run_server(fn,prefix,suffix=''):
        try:
            return fn()
        except Exception as error:
            import pyodbc
            if isinstance(error,pyodbc.Error):
                raise ValueError(prefix+'（SQLSTATE '+str(error.args[0])[:5]+'）'+suffix) from None
            raise

    def request(self,method,path,body,headers):
        revision=self.revision()
        if method=='GET' and path=='/api/state':
            state=self._run_server(lambda:Server(self.config['server_ini']).status(),'读取服务端状态未完成') if self.config.get('server_ini') else {'installed':False,'activation':'configure_server'}
            return {**state,'revision':revision}
        if method=='GET' and path=='/api/accounts':
            if not self.config.get('server_ini'):raise ValueError('请先选择原生服务器 INI')
            accounts=self._run_server(lambda:Server(self.config['server_ini']).list_accounts(),'读取账号设计图统计未完成')
            return {'accounts':accounts,'revision':revision}
        if method=='POST' and path=='/api/blueprints/preview':
            if body.get('revision')!=revision:raise storage.Conflict('机库服务端配置已改变，请刷新')
            if not self.config.get('server_ini'):raise ValueError('请先选择原生服务器 INI')
            account_number=int(body['account_number'])
            mode=str(body.get('mode','duplicates_keep1'))
            default_keep=0 if mode=='owned_unit' else 1
            keep_copies=int(body.get('keep_copies',default_keep))
            preview=self._run_server(lambda:Server(self.config['server_ini']).preview_blueprints(account_number,mode,keep_copies),'预览重复设计图未完成')
            bp_names,unit_names=_client_name_lookup(self.workspace)
            groups=_group_blueprint_instances(preview['instances'],bp_names,unit_names)
            digest_value=_blueprint_digest(preview['account_number'],preview['mode'],preview['keep_copies'],preview['instances'])
            return {
                'account_number':preview['account_number'],
                'mode':preview['mode'],
                'keep_copies':preview['keep_copies'],
                'expected_count':preview['expected_count'],
                'expected_gb':preview['expected_gb'],
                'groups':groups,
                'preview_digest':digest_value,
                'revision':revision,
            }
        if method=='POST' and path=='/api/blueprints/execute':
            if body.get('revision')!=revision:raise storage.Conflict('机库服务端配置已改变，请刷新')
            if not self.config.get('server_ini'):raise ValueError('请先选择原生服务器 INI')
            account_number=int(body['account_number'])
            mode=str(body.get('mode','duplicates_keep1'))
            default_keep=0 if mode=='owned_unit' else 1
            keep_copies=int(body.get('keep_copies',default_keep))
            expected_count=int(body['expected_count'])
            expected_gb=int(body['expected_gb'])
            expected_digest=str(body.get('preview_digest',''))
            if not expected_digest:raise ValueError('缺少预览摘要，请先预览清理清单')
            server=Server(self.config['server_ini'])
            preview=self._run_server(lambda:server.preview_blueprints(account_number,mode,keep_copies),'核对设计图清理清单未完成')
            live_digest=_blueprint_digest(preview['account_number'],preview['mode'],preview['keep_copies'],preview['instances'])
            if live_digest!=expected_digest or preview['expected_count']!=expected_count or preview['expected_gb']!=expected_gb:
                raise storage.Conflict('该账号的设计图或机体库存自预览后已发生变化，请重新预览确认')
            result=self._run_server(lambda:server.execute_blueprint_cleanup(account_number,mode,keep_copies,expected_count,expected_gb),'执行设计图批量清理未完成','，本次变更已全部回滚')
            return {**result,'revision':revision}
        if method=='POST' and path in ('/api/install','/api/remove'):
            if body.get('revision')!=revision:raise storage.Conflict('机库服务端配置已改变，请刷新')
            if not self.config.get('server_ini'):raise ValueError('请先选择原生服务器 INI')
            server=Server(self.config['server_ini'])
            installing=path.endswith('/install')
            result=self._run_server(lambda:server.install() if installing else server.remove(),
                                    '服务端排序安装未完成' if installing else '服务端通道卸载未完成','，本次更改已回退')
            return {**result,'revision':revision}
        raise ValueError('机库操作未登记')
