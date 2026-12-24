"""Mod providers run behind the Manager's mode, session and revision checks."""
from __future__ import annotations
import base64
from dataclasses import dataclass
import json
from pathlib import Path
import re
import threading
from urllib.parse import parse_qs, urlsplit
from . import distribution, storage


class Binary:
    def __init__(self, data, mime='application/octet-stream', filename=None):
        distribution.require_redistributable_payload(filename or "Manager export", data)
        self.data, self.mime, self.filename = data, mime, filename


@dataclass(frozen=True)
class ZipDownload:
    path: Path
    filename: str


class Provider:
    fields = {}
    developer_fields = {'demo','module_binary','snapshot','symbol_fragment','client_gdrs','db_export','previous','framework_stage','rules','runtime'}
    def __init__(self, workspace):
        self.workspace = workspace
        self.engine = None
        self.lock = threading.RLock()

    @property
    def config(self):
        return self.workspace.settings.get('modules', {}).get(self.id, {})

    def configure(self, values, *, extra_allowed=()):
        allowed=self.fields if self.workspace.mode=='developer' else {k:v for k,v in self.fields.items() if k not in self.developer_fields or k in extra_allowed}
        if not isinstance(values, dict) or set(values) - allowed.keys():
            raise ValueError('包含此模块未登记的工作区参数')
        if any(not isinstance(value, str) or '\0' in value or '\n' in value for value in values.values()):
            raise ValueError('工作区参数无效')
        with self.lock:
            if self.engine is not None and hasattr(self.engine, 'close'):
                self.engine.close()
            candidate=dict(self.config)
            for key,value in values.items():
                if value:candidate[key]=value
                else:candidate.pop(key,None)
            self.workspace.settings.setdefault('modules', {})[self.id] = candidate
            self.workspace.save_workspace()
            self.engine = None
        return self.describe()

    def describe(self):
        fields=self.fields if self.workspace.mode=='developer' else {k:v for k,v in self.fields.items() if k not in self.developer_fields}
        return {'id': self.id, 'title': self.title, 'fields': fields, 'config': self.config,
                'configured': bool(self.config), 'audience': 'user'}


_REWARD_TEXT_PATTERNS = (
    (re.compile(r'^unsupported BattleServer build (\S+) sha256=([0-9a-fA-F]+)$'),
     r'不支持当前 BattleServer.exe 版本（\1，SHA-256=\2），请确认对战服务端程序与框架包版本匹配'),
    (re.compile(r'^a BattleServer\.exe process has no readable path; apply will require exclusive file access$'),
     '检测到运行中的 BattleServer.exe 进程但无法读取其路径；安装时需要独占目标文件，请先确认对应对战服已关闭'),
    (re.compile(r'^BattleServer\.exe started after planning; stop the exact target process \(PID ([^)]+)\)$'),
     r'检查计划后检测到 BattleServer.exe 已启动（PID \1），请先停止该对战服进程后重试'),
    (re.compile(r'^target files are in use; stop the exact BattleServer first:\s*(.+)$'),
     r'目标文件正在被占用，请先关闭对应的 BattleServer.exe：\1'),
    (re.compile(r'^BattleServer\.exe changed after planning; create a new plan$'),
     '检查计划后 BattleServer.exe 发生了变化，请重新执行「检查安装 / 更新」'),
    (re.compile(r'^target files changed after planning; create a new plan$'),
     '检查计划后目标目录文件发生了变化，请重新执行「检查安装 / 更新」'),
    (re.compile(r'^owner server INI changed after planning; create a new plan$'),
     '检查计划后服务器 INI 配置发生了变化，请重新执行「检查安装 / 更新」'),
    (re.compile(r'^package changed after planning; create a new plan$'),
     '检查计划后框架包内容发生了变化，请重新执行「检查安装 / 更新」'),
    (re.compile(r'^package DLL/core versions changed after planning$'),
     '检查计划后框架包 DLL 版本发生了变化，请重新执行「检查安装 / 更新」'),
    (re.compile(r'^Battle Rewards manifest changed after planning$'),
     '检查计划后战斗奖励模块清单发生了变化，请重新执行「检查安装 / 更新」'),
    (re.compile(r'^installed symbol definitions changed after planning$'),
     '检查计划后目标符号定义发生了变化，请重新执行「检查安装 / 更新」'),
    (re.compile(r'^install source changed after planning; create a new plan$'),
     '检查计划后安装源文件发生了变化，请重新执行「检查安装 / 更新」'),
    (re.compile(r'^installed sdgo\.ini could not be read; verify gameplay gates$'),
     '无法读取目标目录的 sdgo.ini，请检查「全部游戏扩展」与战斗奖励开关设置'),
    (re.compile(r'^sdgo\.ini disables category gameplay; Battle Rewards will stay inactive$'),
     'sdgo.ini 已关闭「全部游戏扩展」(gameplay) 分类总开关，安装后战斗奖励不会生效'),
    (re.compile(r'^sdgo\.ini disables feature battle-rewards; remove that explicit gate$'),
     'sdgo.ini 已禁用 battle-rewards 功能开关，请先移除或开启该开关'),
    (re.compile(r'^sdgo\.ini disables mod battle_rewards; remove that explicit gate$'),
     'sdgo.ini 已禁用 battle_rewards 模组，请先在「游戏功能」中开启'),
    (re.compile(r'^installed symbol \[([^\]]+)\] conflicts with the package$'),
     r'目标目录已有的符号 [\1] 与当前框架包冲突，请核对符号文件'),
    (re.compile(r'^(.+) contains duplicate \[([^\]]+)\] sections$'),
     r'配置文件 \1 存在重复的 [\2] 区段'),
    (re.compile(r'^(.+) contains duplicate key (.+) in \[([^\]]+)\]$'),
     r'配置文件 \1 的 [\3] 区段存在重复键 \2'),
    (re.compile(r'^duplicate symbol section \[([^\]]+)\] in (.+)$'),
     r'符号文件存在重复区段 [\1]（\2）'),
    (re.compile(r'^duplicate symbol key (.+) in \[([^\]]+)\] from (.+)$'),
     r'符号区段 [\2] 存在重复键 \1（\3）'),
    (re.compile(r'^invalid symbol row in \[([^\]]+)\] from (.+)$'),
     r'符号区段 [\1] 存在无效配置行（\2）'),
    (re.compile(r'^no INI sections in (.+)$'),
     r'未找到任何 INI 区段（\1）'),
    (re.compile(r'^package symbol file lacks required definitions:\s*(.+)$'),
     r'框架包符号文件缺少必要定义：\1'),
    (re.compile(r'^Battle Rewards package manifest does not support (\S+)$'),
     r'当前战斗奖励安装包不支持此服务端版本（\1）'),
    (re.compile(r'^package checksum mismatch:\s*(.+)$'),
     r'框架包文件校验和不一致：\1'),
    (re.compile(r'^checksummed package file is missing:\s*(.+)$'),
     r'框架包缺少受校验文件：\1'),
    (re.compile(r'^unable to read package SHA256\.json:\s*(.+)$'),
     r'无法读取框架包校验清单 SHA256.json：\1'),
    (re.compile(r'^SHA256\.json must be a nonempty flat mapping$'),
     '框架包 SHA256.json 必须是非空平面映射'),
    (re.compile(r'^invalid SHA-256 for package file (.+)$'),
     r'框架包文件校验值格式无效：\1'),
    (re.compile(r'^SHA256\.json omits immutable package files:\s*(.+)$'),
     r'框架包 SHA256.json 缺少固定文件条目：\1'),
    (re.compile(r'^SHA256\.json omits immutable installer files:\s*(.+)$'),
     r'框架包 SHA256.json 缺少必要安装程序条目：\1'),
    (re.compile(r'^SHA256\.json omits immutable symbol file:\s*(.+)$'),
     r'框架包 SHA256.json 缺少必要符号文件条目：\1'),
    (re.compile(r'^package DLL/core versions disagree with VERSION ([^:]+):\s*(.+)$'),
     r'框架包 DLL 版本与 VERSION 文件声明（\1）不一致：\2'),
    (re.compile(r'^unsafe Battle Rewards payload path:\s*(.+)$'),
     r'战斗奖励安装包包含不安全的文件路径：\1'),
    (re.compile(r'^unsafe SHA256\.json path:\s*(.+)$'),
     r'SHA256.json 包含不安全的文件路径：\1'),
    (re.compile(r'^invalid Battle Rewards manifest:\s*(.+)$'),
     r'战斗奖励模块清单（mod.ini）无效：\1'),
    (re.compile(r'^package contains the wrong Battle Rewards manifest$'),
     '安装包内的战斗奖励模块清单（mod.ini）不匹配'),
    (re.compile(r'^Battle Rewards manifest has no native requirements$'),
     '战斗奖励模块清单缺少必要依赖声明'),
    (re.compile(r'^Battle Rewards manifest has no supported hosts$'),
     '战斗奖励模块清单未声明支持的服务器版本'),
    (re.compile(r'^(.+) is not a Windows PE executable$'),
     r'\1 不是有效的 Windows PE 可执行文件'),
    (re.compile(r'^(.+) has an invalid PE header$'),
     r'\1 的 PE 文件头无效'),
    (re.compile(r'^(.+) has invalid host metadata$'),
     r'\1 的可执行程序标识信息无效'),
    (re.compile(r'^PE file-version verification requires Windows$'),
     '校验 DLL 文件版本需要在 Windows 环境下运行'),
    (re.compile(r'^package DLL has no version resource:\s*(.+)$'),
     r'框架包 DLL 缺少版本信息：\1'),
    (re.compile(r'^unable to read package DLL version:\s*(.+)$'),
     r'无法读取框架包 DLL 版本信息：\1'),
    (re.compile(r'^package DLL version is malformed:\s*(.+)$'),
     r'框架包 DLL 版本信息格式异常：\1'),
    (re.compile(r'^package DLL version signature is invalid:\s*(.+)$'),
     r'框架包 DLL 版本签名无效：\1'),
    (re.compile(r'^unable to read package VERSION:\s*(.+)$'),
     r'无法读取框架包 VERSION 文件：\1'),
    (re.compile(r'^package VERSION must be major\.minor\.patch$'),
     '框架包 VERSION 格式必须为 major.minor.patch'),
    (re.compile(r'^install_server\.ps1 failed:\s*(.+)$'),
     r'执行服务端安装脚本 install_server.ps1 失败：\1'),
    (re.compile(r'^install_server\.ps1 failed$'),
     '执行服务端安装脚本 install_server.ps1 失败'),
    (re.compile(r'^Battle Rewards deployment failed during (.+)$'),
     r'战斗奖励安装未完成（失败阶段：\1）'),
    (re.compile(r'^installed file readback mismatch:\s*(.+)$'),
     r'安装后文件回读校验不一致：\1'),
    (re.compile(r'^Battle Rewards runtime config is not UTF-16LE with BOM$'),
     '战斗奖励配置文件编码不是带 BOM 的 UTF-16LE'),
    (re.compile(r'^Battle Rewards runtime config readback failed$'),
     '战斗奖励配置文件回读校验失败'),
    (re.compile(r'^Battle Rewards was not explicitly enabled$'),
     '战斗奖励模组未被成功启用'),
    (re.compile(r'^Battle Rewards payload escapes package:\s*(.+)$'),
     r'战斗奖励安装包文件路径越界：\1'),
    (re.compile(r'^unable to derive a safe Battle Rewards instance id$'),
     '无法为目标目录生成有效的战斗奖励实例标识'),
    (re.compile(r'^unable to read editable INI (.+)$'),
     r'无法读取 INI 配置文件：\1'),
)


def _translate_reward_part(text):
    for pattern, replacement in _REWARD_TEXT_PATTERNS:
        translated, count = pattern.subn(replacement, text)
        if count:
            return translated
    return text


def _translate_reward_text(text):
    value = str(text).strip()
    if '; ' in value:
        parts = [_translate_reward_part(part.strip()) for part in value.split('; ')]
        if any(p != orig for p, orig in zip(parts, (part.strip() for part in value.split('; ')))):
            return '；'.join(parts)
    return _translate_reward_part(value)


class Rewards(Provider):
    id, title = 'rewards', '战斗奖励'
    fields = {'workspace': '奖励配置工作区目录（首次使用请填一个空文件夹）', 'server_ini': '对战服配置文件（BattleServer.ini）', 'battle_target':'要安装或更新的对战服务器目录',
              'package':'已解压的官方框架包目录（安装／更新时使用）', 'runtime': '奖励运行目录（留空使用工作区/runtime）'}

    def __init__(self, workspace):
        super().__init__(workspace)
        from .services import WalletService
        controller = WalletService()
        workspace.services.register('rewards.wallet', '奖励钱包服务', controller,
            lambda: controller.start(self.config.get('server_ini'), str(self.get_engine().runtime.root)))
        self.install_plan=None;self.install_review=None

    def configure(self,values):
        if self.workspace.services.describe('rewards.wallet')['running'] or self.workspace.services.desired('rewards.wallet'):raise ValueError('更换配置目录或服务器前，请先停止钱包服务；倍率仍可在面板中直接修改，保存后下一局生效')
        result=super().configure(values);self.install_plan=None;self.install_review=None
        return result

    def get_engine(self):
        if self.engine is None:
            if not self.config.get('workspace'):
                raise ValueError('请先设置奖励配置工作区目录')
            from owner.rewards.workspace import Workspace
            from owner.rewards.runtime_control import RuntimeControl
            self.engine = Workspace(self.config['workspace'], RuntimeControl(self.config['workspace'], self.config.get('runtime')))
        return self.engine

    def request(self, method, path, body, headers):
        if method=='POST' and path in ('/api/rewards/install-plan','/api/rewards/install'):
            from owner.rewards.deployment import build_plan,apply_plan,DeploymentApplyError,DeploymentError
            if path.endswith('install-plan'):
                c=self.config
                if not all(c.get(k) for k in ('workspace','server_ini','battle_target','package')):raise ValueError('请先填写奖励配置工作区、BattleServer.ini、对战服务器目录和框架包目录')
                try:self.install_plan=build_plan(battle_dir=Path(c['battle_target']),workspace=Path(c['workspace']),package_root=Path(c['package']),server_ini=Path(c['server_ini']))
                except DeploymentError as error:raise ValueError(_translate_reward_text(str(error))) from None
                self.install_review=__import__('uuid').uuid4().hex
                public_plan=self.install_plan.public()
                public_plan['blockers']=[_translate_reward_text(item) for item in public_plan.get('blockers',())]
                public_plan['warnings']=[_translate_reward_text(item) for item in public_plan.get('warnings',())]
                return {'plan':public_plan,'review_id':self.install_review}
            if self.install_plan is None or body.get('review_id')!=self.install_review:raise ValueError('请先检查本次安装计划')
            plan=self.install_plan;self.install_plan=None;self.install_review=None
            try:return {'result':apply_plan(plan),'status':'completed'}
            except DeploymentApplyError as error:
                writes='已写入部分文件，可按恢复记录核对' if error.writes_performed else '未修改目标文件'
                raise ValueError(f'{_translate_reward_text(str(error))}（{writes}；恢复记录：{error.receipt}）') from None
            except DeploymentError as error:raise ValueError(_translate_reward_text(str(error))) from None
        engine = self.get_engine()
        if method == 'GET' and path == '/api/rewards':
            return engine.public()
        expected = headers.get('X-Reward-Revision', '')
        if method == 'POST':
            if path == '/api/rewards/preview': return engine.preview(body)
            if path == '/api/rewards/multiplier': return engine.multiplier(body['base_multiplier'], expected)
            if path == '/api/rewards/policy': return engine.save(body['policy'], expected)
            if path == '/api/rewards/solo-preset': return engine.solo_preset(expected)
            if path == '/api/rewards/progression': return engine.save_progression(body['progression'], expected)
            if path == '/api/rewards/social-rules':return engine.save_social_rules(body['rules'],expected)
        raise ValueError('奖励操作未登记')


class Operators(Provider):
    id, title = 'operators', '副官与能力'
    fields = {'workspace': '副官工作区目录（留空则自动新建）', 'client': '配套客户端目录（含 GOnline.exe）', 'snapshot': '副官快照目录（开发用）',
              'module_binary': '副官客户端 DLL（用于导出）', 'server_ini': '服务器 INI（如 WorldServer.ini；首次导入必填）',
              'server_root':'服务端根目录（含 ServerStartUp，可选）',
              'package_root':'已解压的配套框架包目录（可选，用于安装副官能力）'}

    def describe(self):
        result=super().describe()
        if self.workspace.mode=='developer':
            from .engines.operators.protocol import describe
            result['developer_protocol']=describe()
        return result

    def get_engine(self):
        if self.engine is None:
            from .engines.operators.workspace import Workspace
            c = self.config
            if c.get('client') and c.get('server_ini') and not c.get('snapshot'):
                from .engines.operators.snapshot import export
                c.setdefault('workspace',str(self.workspace.root/'data/operators'))
                snapshot=Path(c['workspace'])/'source'
                if not snapshot.exists():export(c['server_ini'],snapshot)
                c['snapshot']=str(snapshot)
                self.workspace.save_workspace()
            if c.get('client') and not c.get('module_binary'):
                dll=Path(c['client'])/'sdgo/mods/operator_catalog/operator_catalog.dll'
                if dll.is_file():c['module_binary']=str(dll)
            if not all(c.get(key) for key in ('workspace', 'client', 'snapshot')):
                raise ValueError('请先设置配套客户端目录和服务器 INI（已有工作区快照时可只填工作区与客户端）')
            self.engine = Workspace(c['workspace'], c['client'], c['snapshot'], c.get('module_binary'), c.get('server_ini'),c.get('server_root'),c.get('package_root'))
        return self.engine

    def request(self, method, path, body, headers):
        from .engines.operators import model
        if method=='GET' and path=='/api/operators/protocol':
            from .engines.operators.protocol import describe
            return describe()
        engine = self.get_engine()
        with model.LOCK:
            if method == 'GET':
                if path == '/api/operators': return engine.public()
                if path == '/api/operators/runtime-plan': return engine.runtime_plan()
                if path == '/api/operators/runtime-status': return engine.runtime_status()
                if path == '/api/operators/package': return Binary(engine.package(), 'application/zip', 'SDGO-operator-client.zip')
                if path == '/api/operators/registrations':
                    return Binary(storage.json_bytes(model.registrations(engine.read())), 'application/json', 'operator-registrations.json')
                if re.fullmatch('/api/operators/portrait/[0-9]+', path):
                    identity = int(path.rsplit('/', 1)[1])
                    if identity not in engine.baseline['native_operator_ids']: raise ValueError('头像不存在')
                    return Binary(engine.assets.portrait(identity), 'image/png')
                match = re.fullmatch('/api/operators/upload/([0-9a-f]{64})', path)
                if match and match[1] in engine.read()['uploaded_assets']:
                    return Binary((engine.root / 'uploads' / (match[1] + '.png')).read_bytes(), 'image/png')
                match=re.fullmatch('/api/operators/packs/([0-9a-f]{64})/portrait',path)
                if match:return Binary(engine.pack(match[1]).portrait(),'image/png')
                match=re.fullmatch('/api/operators/([0-9]+)/share',path)
                if match:return Binary(engine.share(int(match[1])),'application/zip','operator-'+match[1]+'.opack')
            expected = headers.get('X-Catalog-Revision', '')
            catalog = engine.check(expected)
            if method=='POST' and path=='/api/operators/import-preview':
                if 'path' in body:
                    source=Path(body['path']).expanduser().resolve()
                    if not source.is_file() or source.stat().st_size>128*1024*1024:raise ValueError('副官包文件不存在或过大')
                    raw=source.read_bytes();filename=source.name
                else:
                    raw=base64.b64decode(body['zip'],validate=True);filename=body.get('filename','')
                return engine.preview_pack(raw,filename,expected)
            if method=='POST' and path=='/api/operators/import':
                return engine.import_pack(body['sha256'],expected,name=body.get('name'),template_id=body.get('template_id'),source_template=body.get('source_template'))
            if method == 'POST' and path == '/api/operators/new':
                updated, identity = model.create_operator(catalog, int(body['template_id']))
                return {**engine.commit(updated), 'selected_id': identity}
            if method == 'POST' and path == '/api/operators/avatar':
                return engine.upload(base64.b64decode(body['png'], validate=True), expected)
            if method == 'POST' and path == '/api/operators/apply': return {'applied': engine.apply(expected)}
            if method == 'POST' and path == '/api/operators/install-runtime': return engine.install_runtime(expected)
            if method == 'POST' and path == '/api/operators/update-client':
                from .packages import import_client
                client=Path(self.config['client']).resolve()
                self.workspace.add_host(client)
                host=next(h for h in self.workspace.settings['hosts'] if Path(h['path']).resolve()==client and h['role']=='client')
                return import_client(self.workspace,host['id'],base64.b64encode(engine.package()).decode('ascii'))
            if re.fullmatch('/api/operators/[0-9]+', path) and method in ('PUT', 'DELETE'):
                value = body if method == 'PUT' else {'enabled': False}
                return engine.commit(model.update_operator(catalog, int(path.rsplit('/', 1)[1]), value))
        raise ValueError('副官操作未登记')


class Capsules(Provider):
    id, title = 'capsules', '扭蛋机'
    developer_fields = Provider.developer_fields | {'patterns', 'assets', 'lookup'}
    fields = {'catalog': '现有扭蛋配置 JSON（首次安装请留空）', 'patterns': '概率模板 JSON（可选）', 'assets': '预览图片目录（可选）',
              'bundle_output': '导出／生成目录（可选）', 'snapshot': '初始化来源快照目录（可选）', 'client': '配套客户端目录（含 GOnline.exe）',
              'lookup': '其他机体图片映射 JSON（可选）', 'install_client': '同步写入的客户端目录（可选；填写后发布时自动同步）',
              'server_ini': '服务器 INI（如 WorldServer.ini；首次安装必填）', 'framework_stage': '已构建框架目录（安装用）', 'symbol_fragment': '符号片段（可选）'}

    def describe(self):
        return {**super().describe(), 'setup_notice':
                '首次安装：填写「配套客户端目录」和「服务器 INI」，「现有扭蛋配置 JSON」留空直接保存，系统会自动加入 35 台补齐机并安装到服务端和客户端。操作前请先关闭对应的游戏和服务端程序；已有奖池请选择原配置 JSON，不会覆盖原有奖池。'}

    def configure(self, values):
        # Saving explicit installation targets is the first-install action.
        # Ordinary GET/bootstrap requests never connect to or write SQL.
        candidate = {**self.config, **values} if isinstance(values, dict) else {}
        fresh = not candidate.get('catalog') and candidate.get('client') and candidate.get('server_ini')
        result = super().configure(values, extra_allowed=('lookup',))
        if fresh:
            from .engines.capsules.capsule_setup import prepare
            from .engines.capsules.capsule_catalog import digest
            with self.lock:
                prepared = prepare(self.workspace.root, self.config['client'], self.config['server_ini'])
                self.workspace.settings['modules'][self.id].update(prepared)
                self.workspace.save_workspace()
                engine = self.get_engine()
                installation = engine.store.apply(digest(engine.store.read()[0]))
            return {**self.describe(), 'installation': installation}
        return result

    def get_engine(self):
        if self.engine is None:
            from .engines.capsules.capsule_ui import CatalogStore, CapsuleApplication
            c = self.config
            if not c.get('catalog'): raise ValueError('请先选择现有的扭蛋配置 JSON（首次安装请留空并填写客户端目录与服务器 INI 后保存）')
            callback = None
            if c.get('install_client'):
                from .engines.capsules.capsule_deployment import DeploymentTarget
                callback = DeploymentTarget(client_target=c['install_client'], server_ini=c.get('server_ini'),
                    framework_stage=c.get('framework_stage') or c.get('client') or c['install_client'],
                    symbol_fragment=c.get('symbol_fragment') or
                        Path(__file__).resolve().parents[1]/'mods/capsule_catalog/symbol-proposal.ini').apply
            collection = self.workspace.providers.get('collection_capsule')
            hints = None
            if collection is not None and collection.config.get('server_ini'):
                hints = lambda client: collection.sync_hints(client)
            store = CatalogStore(c['catalog'], patterns_path=c.get('patterns'), assets_path=c.get('assets'),
                bundle_path=c.get('bundle_output'), snapshot_path=c.get('snapshot'), client_path=c.get('client'),
                lookup_path=c.get('lookup'), apply_callback=callback, before_compile=hints)
            self.engine = CapsuleApplication(store)
        return self.engine

    def request(self, method, uri, body, headers):
        if method=='GET' and urlsplit(uri).path=='/api/projects':
            return self.workspace.providers['units'].project_library()
        if method=='GET' and urlsplit(uri).path=='/api/projects/activity':
            from .unit_activity import activity_state
            return activity_state(self)
        if method=='GET' and urlsplit(uri).path=='/api/projects/activity-items':
            from .unit_activity import activity_items
            return activity_items(self,parse_qs(urlsplit(uri).query).get('q',[''])[0])
        if method=='POST' and urlsplit(uri).path=='/api/projects/activity':
            from .unit_activity import save_activity
            return save_activity(self,body)
        if method=='POST' and urlsplit(uri).path=='/api/projects/activity-number':
            from .unit_activity import renumber_activity
            return renumber_activity(self,body)
        if method=='POST' and urlsplit(uri).path=='/api/projects/activity-preset':
            from .unit_activity import preview_activity_pattern
            return preview_activity_pattern(self,body)
        if method=='POST' and urlsplit(uri).path=='/api/projects/activity-preferences':
            from .unit_activity import save_activity_preferences
            return save_activity_preferences(self,body)
        if method=='POST' and urlsplit(uri).path=='/api/projects/media':
            from .units import import_project_media
            return import_project_media(self,body)
        if method=='POST' and urlsplit(uri).path=='/api/projects/activity-draft':
            from .units import create_project_activity_draft
            return create_project_activity_draft(self,body)
        if method=='POST' and urlsplit(uri).path=='/api/projects/activity-poster':
            from .units import store_activity_poster
            return store_activity_poster(self,body)
        if method=='GET' and urlsplit(uri).path=='/api/projects/batch-units':
            from .unit_activity import batch_units
            return batch_units(self)
        engine = self.get_engine()
        parsed = urlsplit(uri); path = parsed.path; query = parse_qs(parsed.query)
        one = lambda name, default='': query.get(name, [default])[0]
        if method == 'POST' and path == '/api/units/import':
            from .units import sync_capsule_units
            return sync_capsule_units(self, body.get('expected_revision'), body.get('unit_ids'))
        if method == 'GET':
            if path == '/api/bootstrap': return self.imported_previews(engine.bootstrap())
            if path == '/api/machine': return engine.machine(one('kind'), int(one('id')))
            if path == '/api/units': return self.imported_previews(engine.units(one('q'), int(one('limit', '100'))))
            if path == '/api/portraits': return engine.store.portrait_get(int(one('unit_id')), int(one('variant', '0')))
            if path == '/api/catalog/download': return Binary(storage.json_bytes(engine.store.read()[0]), 'application/json', 'capsule-catalog.json')
            match = re.fullmatch(r'/assets/unit/([0-9]+)\.png', path)
            if match:
                from .engines.capsules.capsule_assets import Assets,imported_art
                catalog, _ = engine.store.read()
                unit = next((u for u in catalog['units'] if u['id'] == int(match[1])), {})
                if unit.get('unit_import'):
                    import io
                    art=(Assets(engine.store.client_path,engine.store.lookup_path or {},catalog).card(unit['id'])
                         if unit['rank']<=3 else imported_art(unit))
                    out = io.BytesIO(); art.save(out, 'PNG')
                    return Binary(out.getvalue(), 'image/png')
                return Binary(engine.store.asset(int(match[1])).read_bytes(), 'image/png')
        if method == 'POST': return self.imported_previews(engine.dispatch_post(path, body))
        raise ValueError('扭蛋机操作未登记')

    def imported_previews(self, result):
        if not isinstance(result, dict) or 'units' not in result: return result
        catalog, _ = self.get_engine().store.read()
        imported = {u['id'] for u in catalog['units'] if u.get('unit_import')}
        for unit in result['units']:
            if unit['id'] in imported: unit['has_asset'] = True
        return result


class Frp(Provider):
    id, title = 'frp', 'FRP 配置与分发'
    fields = {'profile': 'FRP 配置文件保存路径（.json，首次使用直接填写想新建的文件路径即可）',
              'output': '玩家联机包本地导出目录（可选，留空保存到默认导出文件夹）'}

    def describe(self):
        return {**super().describe(), 'setup_notice':
                '首次配置请直接在上方填写一个新的 .json 文件路径（例如 D:\\SDGO\\frp-profile.json）并保存位置设置，之后即可在下方填写 Sakura FRP 隧道并导出玩家联机包。'}

    def request(self, method, path, body, headers):
        from tools.make_frp_profile import export_profile, configurations
        file = self.config.get('profile')
        if not file: raise ValueError('请先在上方填写并保存 FRP 配置文件路径（.json）')
        file = Path(file)
        if method == 'GET':
            raw = file.read_bytes() if file.exists() else b''
            return {'profile': json.loads(raw) if raw else None, 'revision': storage.revision(raw)}
        if path == '/api/profile' and method == 'POST':
            profile = body['profile'];configurations(profile)
            with storage.LOCK:
                raw = file.read_bytes() if file.exists() else b''
                if body.get('revision') != storage.revision(raw): raise storage.Conflict('FRP 配置已改变')
                storage.atomic(file, storage.json_bytes(profile))
            return self.request('GET', '', {}, {})
        if path == '/api/export' and method == 'POST':
            profile = json.loads(file.read_text(encoding='utf-8-sig'))
            output = Path(self.config.get('output') or self.workspace.root / 'exports/frp')
            output = output / __import__('uuid').uuid4().hex[:12]
            result = export_profile(profile, output)
            return Binary(Path(result).read_bytes(), 'application/zip', 'SDGO-player-connection.zip')
        raise ValueError('FRP 操作未登记')


def attach(workspace):
    from .shop import Shop
    from .ai_catalog import AiCatalog
    from .collection_capsule import CollectionCapsule
    from .mission_behavior import MissionBehavior
    from .mission_lives import MissionLives
    from .units import Units
    from .hangar import Hangar
    from .calendar_gifts import CalendarGifts
    from .announcements import Announcements
    from .login_showcase import LoginShowcase
    from .ai_dialogue import AiDialogue
    from .maps import Maps
    from .newcomer_protection import NewcomerProtection
    from .engines.stickers import Stickers
    from .encyclopedia import Encyclopedia
    from .pilots import Pilots
    from .quest_gifts import QuestGifts
    from .environment import MapEnvironment
    for cls in (Rewards, Operators, Capsules, Shop, Frp, AiCatalog, MissionBehavior, MissionLives,
                CollectionCapsule, Hangar, Units, CalendarGifts, Announcements,
                LoginShowcase, AiDialogue, Maps, NewcomerProtection, Stickers, Encyclopedia, Pilots, QuestGifts, MapEnvironment):
        provider = cls(workspace)
        workspace.providers[provider.id] = provider
