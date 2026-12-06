"""Export owner-selected configuration and generated content, not game originals."""
from pathlib import Path
import hashlib,json,shutil,time,uuid,zipfile
from . import storage,updates,owner_channel,server_profiles,runtime_layers


def git_stage(controller,directory,manifest,zip_payload=False):
    directory=Path(directory)
    attributes=directory/'.gitattributes';prior=attributes.read_bytes()if attributes.is_file()else b''
    marker=b'# SDGO owner profile: preserve the declared bytes\n'
    if marker not in prior:
        rules=b'\n'+marker+b'.gitattributes -text\nserver-profile.json -text -filter -ident\nprofile-source.json -text -filter -ident\ncontent/** -text -filter -ident\nreleases/** -text -filter -ident\n'
        storage.atomic(attributes,prior+rules)
    paths=['.gitattributes','server-profile.json','profile-source.json','content']
    if zip_payload:paths.append('releases')
    controller.git(directory,['add','--',*paths])
    # Existing tracked files may still have stat records from an earlier text
    # conversion. Re-normalize after installing the narrow binary rules.
    controller.git(directory,['add','--renormalize','--','server-profile.json','profile-source.json','content'])
    indexed={}
    for row in controller.git(directory,['ls-files','--stage','-z']).split(b'\0'):
        if not row:continue
        header,name=row.split(b'\t',1);mode,oid,stage=header.split()
        if stage!=b'0':raise storage.Conflict('发布目录有未解决的 Git 冲突')
        indexed[name.decode('utf-8')]=oid.decode()
    expected={server_profiles.CONTENT_PREFIX+n:e['git_blob']for n,e in manifest['files'].items()}
    for name in('server-profile.json','profile-source.json'):
        raw=(directory/name).read_bytes();expected[name]=hashlib.sha1(('blob '+str(len(raw))+'\0').encode()+raw).hexdigest()
    if any(indexed.get(name)!=oid for name,oid in expected.items()):raise ValueError('Git 过滤规则改变了锁定内容的原始字节；拒绝发布')


def snapshot(host,source,framework,extras=(),personal_settings=(),previous=None,owner_programme=None):
    root=Path(host['path']).resolve();source=server_profiles.binding(source)
    # Existing providers already register their exact generated outputs and
    # receipts. Reuse that inventory instead of diffing an entire client tree.
    legacy={'publisher_id':source['source_id'],'label':source['label'],'feeds':[]}
    files,_,_=owner_channel.snapshot(host,legacy,list(extras),max_file_bytes=512*1024*1024,include_game_base=False,max_expanded_bytes=16*1024**3)
    official=runtime_layers.program_files(framework);catalog=storage.read_json(Path(framework['bundle'])/'client/sdgo/catalog.json')
    for name in('d3d9.dll','sdgo/core.dll'):
        if name not in official or not(root/name).is_file()or owner_channel.file_hash(root/name)!=official[name]['sha256']:raise ValueError('框架程序与所选发布包不同；先审阅并采用对应程序：'+name)
    programs={m['id']:m for m in catalog['mods']if m['target']=='client'}
    selected={};patches={};shared_files=[];content={}
    for identity,mod in programs.items():
        folder=root/'sdgo/mods'/identity
        if not(folder/'mod.ini').is_file():continue
        current=updates.read_ini((folder/'mod.ini').read_bytes())
        if current.get('mod','distribution',fallback='public')=='local_only':continue
        if current.get('mod','version',fallback='')!=mod['version']:raise ValueError('先采用所选框架中的 Mod 版本，再发布配置档：'+identity)
        binary='sdgo/mods/'+identity+'/'+identity+'.dll';expected=official.get(binary)
        if expected and owner_channel.file_hash(root/binary)!=expected['sha256']:raise ValueError('已安装 Mod 程序与所选发布包不同；先审阅并采用对应程序，不能仅凭版本号发布：'+identity)
        selected[identity]=mod['version'];rows=[]
        if current.has_section('settings'):rows.extend(['settings',key,value]for key,value in current['settings'].items())
        rows.append(['mod','enabled',current.get('mod','enabled',fallback='1')]);patches['sdgo/mods/'+identity+'/mod.ini']=rows
        registration=storage.read_json(Path(framework['bundle'])/'client/sdgo/mods'/identity/'manager.json')
        configs=set(mod.get('config_files',[]))|set(registration.get('configuration_files',[]))|set(current.get('mod','config_files',fallback='').split(','))
        for name in configs:
            relative='sdgo/mods/'+identity+'/'+name
            if name in('','mod.ini','manager.json','root:config.xml'):continue
            path=updates.child(root,relative)
            if relative not in files and path.is_file():
                before=path.stat();raw=path.read_bytes();after=path.stat()
                if(before.st_mtime_ns,before.st_size)!=(after.st_mtime_ns,after.st_size):raise storage.Conflict('共享配置正在变化：'+relative)
                if len(raw)>512*1024*1024:raise ValueError('共享配置超过文件限制：'+relative)
                owner_channel.public_file(relative,raw);files[relative]=raw
            if relative in files:shared_files.append(relative)
    # The accepted install receipt and the previous publication are registered
    # inventories too. A portable client has no private generator workspace.
    receipt=storage.read_json(root/'sdgo/local-state/client-runtime.json',{})
    known=set((previous or{}).get('files',{}))
    if receipt.get('profile'):known.update(receipt.get('files',{}))
    for name in sorted(known-set(files)):
        if name==server_profiles.SHARED:continue  # Rebuilt below from current settings and policy.
        try:server_profiles.content_name(name)
        except ValueError:continue  # Programme, binding and recovery records are not content.
        if name in official and name not in shared_files and name!='sdgo/sdgo.ini':continue
        path=updates.child(root,name)
        if not path.is_file():continue
        before=path.stat();raw=path.read_bytes();after=path.stat()
        if(before.st_mtime_ns,before.st_size)!=(after.st_mtime_ns,after.st_size):raise storage.Conflict('共享内容正在变化：'+name)
        if len(raw)>512*1024*1024:raise ValueError('共享内容超过文件限制：'+name)
        owner_channel.public_file(name,raw);files[name]=raw
    for name,raw in files.items():
        if name in(owner_channel.BINDING,owner_channel.RECEIPT):continue
        if name in official and name not in shared_files and name!='sdgo/sdgo.ini':continue
        if name.endswith(('/mod.ini','/manager.json'))or name.startswith('sdgo/symbols/'):continue
        server_profiles.content_name(name);content[name]=raw
    if 'sdgo/sdgo.ini'in content:shared_files.append('sdgo/sdgo.ini')
    map_root = 'sdgo/mods/map_catalog/'
    map_overlay = storage.ini_values(content.get(map_root + 'resource-overlay.ini', b''))
    if map_overlay.get('runtime', 'schema', fallback='1') == '2':
        from .dependencies import LIVE_MAP_BROKERS, enforce_install
        from owner.native_archive import MAX_PARTS, part_paths
        if not {'map_catalog', 'resource_worker'} <= selected.keys():
            raise ValueError('大地图发布需要随配置档选择地图导入与 64 位资源后台')
        count = map_overlay.getint('runtime', 'parts', fallback=1)
        if not 1 <= count <= MAX_PARTS:
            raise ValueError('大地图归档分段数无效')
        archive_files = {map_root + p.name for p in part_paths('resources.zpk', count)}
        archive_files.update(map_root + name for name in ('catalog.bin', 'resources.zdx'))
        if not archive_files <= content.keys():
            raise ValueError('发布清单缺少大地图归档分段或索引，请重新导入完整地图包')
        enforce_install(root, {}, 'client', strict_dependencies=('resource_worker', *LIVE_MAP_BROKERS))
    if owner_programme:
        from . import owner_programmes
        owner_programmes.binding(owner_programme,source['source_id'])
        for folder in (root/'sdgo/owner-mods').glob('*'):
            if folder.name not in owner_programme.get('mods',{}):continue
            if not(folder/'mod.ini').is_file():continue
            current=updates.read_ini((folder/'mod.ini').read_bytes())
            if current.get('mod','distribution',fallback='')!='owner':raise ValueError('本服 Mod 分发声明无效')
            rows=[['mod','enabled',current.get('mod','enabled',fallback='1')]]
            if current.has_section('settings'):rows.extend(['settings',key,value]for key,value in current['settings'].items())
            patches['sdgo/owner-mods/'+folder.name+'/mod.ini']=rows
    shared={'schema_version':1,'patches':patches,'personal_settings':list(personal_settings)}
    server_profiles.check_secrets(shared);content[server_profiles.SHARED]=storage.json_bytes(shared)
    manifest={'schema_version':1,'kind':server_profiles.KIND,'source_id':source['source_id'],'label':source['label'],
              'revision':1,'base':{'executable':'GOnline.exe','host_key':updates.host_key(root/'GOnline.exe')},
              'framework_source':source['framework'],
              'framework':{k:framework[k]for k in('version','sha256','commit')},'mods':selected,
              'shared_files':sorted(set(shared_files)),
              'files':{n:{'bytes':len(raw),'sha256':updates.digest(raw),'git_blob':hashlib.sha1(('blob '+str(len(raw))+'\0').encode()+raw).hexdigest()}for n,raw in content.items()}}
    if owner_programme:manifest.update(schema_version=2,channel=owner_programme['channel'],owner_programme=owner_programme)
    server_profiles.validate(manifest,source)
    return content,manifest


def publish(host,source,framework,directory,extras=(),personal_settings=(),zip_payload=False,owner_programme=None):
    root=Path(host['path']).resolve();directory=Path(directory).resolve()
    if directory==directory.parent or directory.is_relative_to(root)or root.is_relative_to(directory):raise ValueError('配置档发布目录须与客户端目录分开')
    source=server_profiles.binding(source);marker=directory/server_profiles.MANIFEST;prior=storage.read_json(marker,{})
    if prior and prior.get('source_id')!=source['source_id']:raise ValueError('发布目录属于另一服主')
    content,manifest=snapshot(host,source,framework,extras,personal_settings,prior,owner_programme)
    directory.mkdir(parents=True,exist_ok=True)
    old={k:v for k,v in prior.items()if k not in('revision','payload')};new={k:v for k,v in manifest.items()if k not in('revision','payload')}
    manifest['revision']=prior.get('revision',0)+(old!=new or not prior)
    for name,raw in content.items():storage.atomic(updates.child(directory,server_profiles.CONTENT_PREFIX+name),raw)
    if zip_payload:
        asset='releases/content-'+str(manifest['revision'])+'.zip';target=updates.child(directory,asset);target.parent.mkdir(parents=True,exist_ok=True)
        if target.exists()and old!=new:raise ValueError('已发布内容包不可覆盖')
        if not target.exists():
            with zipfile.ZipFile(target,'w',zipfile.ZIP_DEFLATED)as z:
                for name,raw in sorted(content.items()):z.writestr(name,raw)
        raw=target.read_bytes()
        if len(raw)>updates.MAX_ARCHIVE:raise ValueError('离线压缩包超过限制；请使用目录或 Git 内容源')
        manifest['payload']={'path':asset,'bytes':len(raw),'sha256':updates.digest(raw)}
    storage.atomic(marker,storage.json_bytes(manifest));storage.atomic(directory/'profile-source.json',storage.json_bytes(source))
    return {'revision':manifest['revision'],'files':len(content),'bytes':sum(map(len,content.values())),'manifest':str(marker),'framework':manifest['framework']['version']}
