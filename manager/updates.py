"""Manager-owned stable release updates. Packages contain framework files only."""
from __future__ import annotations
import configparser
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import ssl
import stat
import sys
import threading
import time
import urllib.request
import zipfile
from urllib.parse import urlsplit
from . import distribution, storage

REPOSITORY = 'crabsatellite/SDGO-Mod-Framework'
LATEST = 'https://api.github.com/repos/' + REPOSITORY + '/releases/latest'
RELEASES = 'https://api.github.com/repos/' + REPOSITORY + '/releases?per_page=30'
MANAGER = 'SDGO Mod Manager.exe'
SERVICE = 'manager.updates'
BUNDLE_CERTIFICATE = '.verified-bundle.json'
STATE_CERTIFICATE = 'verified-state.json'
MAX_ARCHIVE = 128 * 1024 * 1024
MAX_EXPANDED = 512 * 1024 * 1024
EXES = {'client': 'GOnline.exe', 'battle': 'BattleServer.exe', 'agent': 'AgentServer.exe', 'world': 'WorldServer.exe'}


def repository(value):
    if not isinstance(value,str) or not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_.-]{0,99}/[A-Za-z0-9][A-Za-z0-9_.-]{0,99}',value):
        raise ValueError('上游仓库使用 GitHub 的 owner/repository 格式')
    return value


def version(value):
    if not isinstance(value, str) or not re.fullmatch(r'v?\d+\.\d+\.\d+(?:-beta\.\d+)?', value):
        raise ValueError('更新版本号无效')
    core,_,beta=value.lstrip('v').partition('-beta.')
    return tuple(int(n) for n in core.split('.')) + ((0,int(beta)) if beta else (1,0))


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def file_stamp(path):
    """Return [size, mtime_ns] for a regular non-link file, or None."""
    try:
        target = Path(path)
        if target.is_symlink():
            return None
        info = target.lstat()
        if not stat.S_ISREG(info.st_mode) or (getattr(info, 'st_file_attributes', 0) & 0x400):
            return None
        return [info.st_size, info.st_mtime_ns]
    except OSError:
        return None


def safe_name(name):
    if (not isinstance(name, str) or '\\' in name or not name or
            any(c in name for c in ':*?"<>|\x00') or any(ord(c)<32 for c in name) or
            any(p in ('', '.', '..') or p.endswith((' ', '.')) for p in name.split('/'))):
        raise ValueError('更新包路径无效')
    return name


def child(root, name):
    root = Path(root).resolve()
    name=safe_name(name)
    # Inspect the lexical path before safe_child resolves it. Otherwise a
    # symlink to another file inside the same host hides the link itself.
    path = root.joinpath(*name.split('/'))
    walk = path
    while True:
        if walk.is_symlink() or (walk.exists() and getattr(walk.lstat(), 'st_file_attributes', 0) & 0x400):
            raise ValueError('更新目标不能是目录链接')
        if walk == root: break
        if walk == walk.parent:raise ValueError('更新路径不属于目标目录')
        walk = walk.parent
    return storage.safe_child(root,name)


def read_ini(raw):
    result = configparser.ConfigParser(interpolation=None, strict=True)
    result.optionxform = str
    result.read_string(storage.decode_ini(raw)[0])
    return result


def serialize_ini(value):
    stream = io.StringIO(); value.write(stream, space_around_delimiters=False)
    # The native loader reads symbol files through GetPrivateProfileStringW.
    # A UTF-8 BOM hides the first [host] section from that Windows API.
    return stream.getvalue().encode('utf-8')


def tls_context():
    """Certificate checks by the Windows trust store itself.

    OpenSSL only sees roots already in the store. A fresh Windows downloads a trusted root the first time Windows
    itself builds a chain that needs it, so release downloads verify through Windows like the browser does.
    """
    try:
        import truststore
    except ImportError:
        if getattr(sys, 'frozen', False): raise
        return ssl.create_default_context()
    context=truststore.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    # Honor explicit additional roots without disabling the native chain and
    # hostname checks. This also permits private HTTPS publication endpoints.
    if os.environ.get('SSL_CERT_FILE') or os.environ.get('SSL_CERT_DIR'):
        context.load_verify_locations(cafile=os.environ.get('SSL_CERT_FILE'),capath=os.environ.get('SSL_CERT_DIR'))
    return context


def fetch(url, limit, stop=None):
    request = urllib.request.Request(url, headers={'User-Agent': 'SDGO-Mod-Manager', 'Accept': 'application/vnd.github+json'})
    with urllib.request.urlopen(request, timeout=20, context=tls_context()) as response:
        if urlsplit(response.geturl()).scheme!='https':raise ValueError('更新下载不能从 HTTPS 降级到不安全连接')
        if int(response.headers.get('Content-Length', '0')) > limit:
            raise ValueError('更新下载超过大小限制')
        chunks=[]; size=0
        while True:
            if stop and stop.is_set(): raise InterruptedError('Manager 已停止检查更新')
            block=response.read(256*1024)
            if not block: break
            size+=len(block)
            if size>limit: raise ValueError('更新下载超过大小限制')
            chunks.append(block)
        return b''.join(chunks)


def release_asset(data, channel='stable', source_repository=REPOSITORY):
    source_repository=repository(source_repository)
    if data.get('draft') or (data.get('prerelease') and channel!='beta'): raise ValueError('当前通道不接收测试 release')
    tag=data.get('tag_name'); version(tag)
    label=tag.lstrip('v'); name='SDGO-ModFramework-'+label+'.zip'
    if bool(data.get('prerelease'))!=('-beta.' in label):raise ValueError('release 通道标记不一致')
    assets=[a for a in data.get('assets',[]) if a.get('name')==name and a.get('state')=='uploaded']
    if len(assets)!=1: raise ValueError('此 release 没有可验证的 Manager 更新包')
    asset=assets[0]; expected='https://github.com/'+source_repository+'/releases/download/'+tag+'/'+name
    if asset.get('browser_download_url')!=expected or not re.fullmatch(r'sha256:[0-9a-f]{64}', asset.get('digest','')):
        raise ValueError('release 下载来源或 SHA-256 无效')
    size=asset.get('size')
    if type(size) is not int or not 0<size<=MAX_ARCHIVE: raise ValueError('release 大小无效')
    return {'version':label,'url':expected,'sha256':asset['digest'][7:],'bytes':size,
            'channel':'beta' if data.get('prerelease') else 'stable',
            'notes':str(data.get('body',''))[:16000], 'page':'https://github.com/'+source_repository+'/releases/tag/'+tag}


def unpack(raw, asset, destination, source_repository=REPOSITORY):
    source_repository=repository(source_repository)
    if len(raw)!=asset['bytes'] or digest(raw)!=asset['sha256']:
        raise ValueError('下载文件校验失败，未安装任何文件')
    with zipfile.ZipFile(io.BytesIO(raw)) as archive:
        entries=archive.infolist()
        if len(entries)>10000 or sum(e.file_size for e in entries)>MAX_EXPANDED:
            raise ValueError('更新包解压量无效')
        names=set(); folded=set()
        for entry in entries:
            name=safe_name(entry.filename)
            if entry.is_dir() or stat.S_ISLNK(entry.external_attr>>16): raise ValueError('更新包不能含链接或目录条目')
            if name.casefold() in folded or entry.file_size>64*1024*1024: raise ValueError('更新包文件重复或过大')
            names.add(name);folded.add(name.casefold())
        manifest=json.loads(archive.read('release.json'))
        version(manifest.get('version'))
        if (manifest.get('schema_version')!=1 or manifest.get('repository')!=source_repository or manifest.get('version')!=asset['version'] or
                manifest.get('channel')!=asset['channel']):
            raise ValueError('更新包身份与 release 不一致')
        if not re.fullmatch('[0-9a-f]{40}',manifest.get('source_commit','')): raise ValueError('更新包缺少源码提交')
        files=manifest.get('files')
        if not isinstance(files,dict) or names!=set(files)|{'release.json'} or MANAGER not in files:
            raise ValueError('更新包文件清单不完整')
        payload={}
        for name, expected in files.items():
            if name!=MANAGER and not name.startswith(('client/','server/')): raise ValueError('更新包含框架以外的文件')
            if any(x.lower() in ('gonline.exe','battleserver.exe','agentserver.exe','worldserver.exe') or
                   x.lower().endswith(('.mdf','.ldf','.bak','.zpk','.zdx')) for x in name.split('/')):
                raise ValueError('更新包不能包含原始游戏或数据库')
            data=archive.read(name)
            if len(data)!=expected.get('bytes') or digest(data)!=expected.get('sha256'):
                raise ValueError('更新包内文件校验失败：'+name)
            distribution.require_redistributable(name, data)
            payload[name]=data
        for tree in ('client','server'):
            catalog=json.loads(payload[tree+'/sdgo/catalog.json'])
            channels={'stable','beta'} if manifest['channel']=='beta' else {'stable'}
            legacy_public=version(manifest['version'])[:3] < (1,2,0)
            if any(m.get('channel') not in channels or m.get('category')=='development'
                   or m.get('distribution') != distribution.PUBLIC
                   and not (legacy_public and m.get('distribution') is None)
                   for m in catalog['mods']):
                raise ValueError('更新包包含当前通道以外的 Mod')
            for mod in catalog['mods']:
                if mod['target']!=tree: continue
                base=tree+'/sdgo/mods/'+mod['id']+'/'
                scope=distribution.resolve(
                    payload.get(base+'mod.ini', b''),
                    payload.get(base+'manager.json'),
                    allow_legacy_public=legacy_public,
                )
                if scope != distribution.PUBLIC:
                    raise ValueError('仅本地 Mod 不能进入更新包')
                for name in (mod['id']+'.dll','mod.ini','manager.json',*mod['files'],*mod.get('runtime_files',[])):
                    if base+name not in payload:raise ValueError('更新包缺少 Mod 文件')
        allowed={MANAGER}
        for tree,loader in (('client','d3d9.dll'),('server','winmm.dll')):
            allowed.update(tree+'/'+name for name in (loader,'sdgo/core.dll','sdgo/sdgo.ini','sdgo/catalog.json'))
            allowed.update(n for n in payload if re.fullmatch(tree+r'/sdgo/symbols/[A-Za-z]+-[0-9A-F]{8}-[0-9A-F]{8}\.ini',n))
            for mod in json.loads(payload[tree+'/sdgo/catalog.json'])['mods']:
                if mod['target']!=tree:continue
                if not re.fullmatch(r'[a-z][a-z0-9_]{0,63}',mod['id']):raise ValueError('更新包 Mod 标识无效')
                base=tree+'/sdgo/mods/'+mod['id']+'/'
                allowed.update(base+safe_name(n) for n in (mod['id']+'.dll','mod.ini','manager.json',*mod['files'],*mod.get('runtime_files',[])))
        if set(payload)!=allowed:raise ValueError('更新包包含未登记文件，或缺少框架文件')
        destination.mkdir(parents=True,exist_ok=True)
        for name,data in payload.items(): storage.atomic(child(destination,name),data)
        storage.atomic(destination/'release.json',storage.json_bytes(manifest))
        write_bundle_certificate(destination,manifest,asset,source_repository)
        return manifest


def write_bundle_certificate(destination, manifest, asset, source_repository=REPOSITORY, archive=None, include_manager=True):
    """Persist a size+mtime certificate tying an unpacked bundle to its verified archive."""
    destination=Path(destination)
    expected={n:e for n,e in manifest['files'].items() if include_manager or n!=MANAGER}
    cert={'schema_version':1,'kind':'sdgo-verified-framework-bundle','repository':repository(source_repository),
          'version':manifest['version'],'channel':manifest['channel'],'archive_sha256':asset.get('sha256',''),
          'archive_bytes':asset.get('bytes',0),'source_commit':manifest['source_commit'],
          'manifest_sha256':digest(child(destination,'release.json').read_bytes()),
          'manifest_stamp':file_stamp(child(destination,'release.json')),
          'archive_stamp':file_stamp(archive) if archive is not None else None,
          'files':{n:{'bytes':e['bytes'],'sha256':e['sha256'],'stamp':file_stamp(child(destination,n))}for n,e in expected.items()}}
    storage.atomic(destination/BUNDLE_CERTIFICATE,storage.json_bytes(cert))


def verified_bundle(destination, asset, source_repository=REPOSITORY, archive=None, include_manager=True):
    """Verify a cached framework bundle via its size+mtime certificate; return manifest or None."""
    try:
        destination=Path(destination)
        cert=storage.read_json(destination/BUNDLE_CERTIFICATE,None)
        expected_repo=repository(source_repository)
        if (not isinstance(cert,dict) or cert.get('schema_version')!=1
                or cert.get('kind')!='sdgo-verified-framework-bundle'
                or cert.get('repository')!=expected_repo
                or cert.get('version')!=asset.get('version')
                or cert.get('channel')!=asset.get('channel')):
            return None
        if asset.get('sha256') and cert.get('archive_sha256')!=asset['sha256']:
            return None
        if asset.get('bytes') and cert.get('archive_bytes')!=asset['bytes']:
            return None
        archive_changed=False
        if archive is not None:
            astamp=file_stamp(archive)
            if astamp is None or (asset.get('bytes') and astamp[0]!=asset['bytes']):
                return None
            if cert.get('archive_stamp')!=astamp:
                if asset.get('sha256') and digest(Path(archive).read_bytes())!=asset['sha256']:
                    return None
                archive_changed=True
        release_path=child(destination,'release.json')
        mstamp=file_stamp(release_path)
        if mstamp is None or mstamp!=cert.get('manifest_stamp'):
            return None
        raw_manifest=release_path.read_bytes()
        if digest(raw_manifest)!=cert.get('manifest_sha256'):
            return None
        manifest=json.loads(raw_manifest)
        if (not isinstance(manifest,dict) or manifest.get('version')!=asset.get('version')
                or manifest.get('channel')!=asset.get('channel') or manifest.get('repository')!=expected_repo
                or not isinstance(manifest.get('files'),dict)):
            return None
        expected_names={n for n in manifest['files'] if include_manager or n!=MANAGER}
        cert_files=cert.get('files')
        if not isinstance(cert_files,dict) or not expected_names<=set(cert_files):
            return None
        for name in expected_names:
            expected=manifest['files'][name];rec=cert_files.get(name)
            if (not isinstance(rec,dict) or rec.get('bytes')!=expected.get('bytes')
                    or rec.get('sha256')!=expected.get('sha256')):
                return None
            fstamp=file_stamp(child(destination,name))
            if fstamp is None or fstamp!=rec.get('stamp') or fstamp[0]!=expected.get('bytes'):
                return None
        if archive_changed:
            cert['archive_stamp']=file_stamp(archive)
            storage.atomic(destination/BUNDLE_CERTIFICATE,storage.json_bytes(cert))
        return manifest
    except (OSError,ValueError,TypeError,KeyError):
        return None


def ensure_bundle_copy(source_bundle, destination, asset, source_repository=REPOSITORY):
    """Expose a verified bundle under destination without re-unpacking unchanged files."""
    existing=verified_bundle(destination,asset,source_repository)
    if existing is not None:
        return existing
    source_bundle=Path(source_bundle);destination=Path(destination)
    manifest=verified_bundle(source_bundle,asset,source_repository)
    if manifest is None:
        raw_manifest=child(source_bundle,'release.json').read_bytes()
        manifest=json.loads(raw_manifest)
        for name,expected in manifest['files'].items():
            data=child(source_bundle,name).read_bytes()
            if len(data)!=expected['bytes'] or digest(data)!=expected['sha256']:
                raise ValueError('已缓存更新包文件校验失败：'+name)
    if source_bundle.resolve()==destination.resolve():
        write_bundle_certificate(destination,manifest,asset,source_repository)
        return manifest
    destination.mkdir(parents=True,exist_ok=True)
    for name in manifest['files']:
        src=child(source_bundle,name);dst=child(destination,name);dst.parent.mkdir(parents=True,exist_ok=True)
        dst.unlink(missing_ok=True)
        try:os.link(src,dst)
        except OSError:shutil.copy2(src,dst)
    storage.atomic(child(destination,'release.json'),storage.json_bytes(manifest))
    write_bundle_certificate(destination,manifest,asset,source_repository)
    return manifest


def running(executable):
    """Read only. An unreadable process with the same name defers installation."""
    if os.name!='nt': return False
    import ctypes
    from ctypes import wintypes as w
    class Entry(ctypes.Structure):
        _fields_=[('size',w.DWORD),('usage',w.DWORD),('pid',w.DWORD),('heap',ctypes.c_size_t),
                  ('module',w.DWORD),('threads',w.DWORD),('parent',w.DWORD),('priority',w.LONG),
                  ('flags',w.DWORD),('exe',w.WCHAR*260)]
    k=ctypes.WinDLL('kernel32',use_last_error=True)
    k.CreateToolhelp32Snapshot.restype=w.HANDLE
    k.Process32FirstW.argtypes=(w.HANDLE,ctypes.POINTER(Entry));k.Process32NextW.argtypes=k.Process32FirstW.argtypes
    k.OpenProcess.argtypes=(w.DWORD,w.BOOL,w.DWORD);k.OpenProcess.restype=w.HANDLE
    k.QueryFullProcessImageNameW.argtypes=(w.HANDLE,w.DWORD,w.LPWSTR,ctypes.POINTER(w.DWORD))
    k.CloseHandle.argtypes=(w.HANDLE,)
    snapshot=k.CreateToolhelp32Snapshot(2,0)
    if snapshot==ctypes.c_void_p(-1).value: raise ValueError('无法核对游戏进程，稍后重试')
    try:
        entry=Entry();entry.size=ctypes.sizeof(entry);found=k.Process32FirstW(snapshot,ctypes.byref(entry))
        while found:
            if entry.exe.casefold()==executable.name.casefold():
                process=k.OpenProcess(0x1000,False,entry.pid)
                if not process: return True
                try:
                    size=w.DWORD(32768);buffer=ctypes.create_unicode_buffer(size.value)
                    if not k.QueryFullProcessImageNameW(process,0,buffer,ctypes.byref(size)): return True
                    if Path(buffer.value).resolve()==executable.resolve(): return True
                finally:k.CloseHandle(process)
            found=k.Process32NextW(snapshot,ctypes.byref(entry))
    finally:k.CloseHandle(snapshot)
    return False


def host_key(executable):
    import struct
    with executable.open('rb') as stream:
        stream.seek(0x3c); offset=struct.unpack('<I',stream.read(4))[0]
        stream.seek(offset)
        if stream.read(4)!=b'PE\0\0':raise ValueError('目标游戏程序格式无效')
        stream.seek(offset+8);stamp=struct.unpack('<I',stream.read(4))[0]
        stream.seek(offset+24+56);size=struct.unpack('<I',stream.read(4))[0]
    return f'{executable.stem}-{stamp:08X}-{size:08X}'


def install_host(host, bundle, manifest, cache, is_running=None, mod_ids=None, framework=True):
    from .target_locks import lease
    with lease('host:'+str(Path(host['path']).resolve()).casefold()):
        return _install_host(host,bundle,manifest,cache,is_running,mod_ids,framework)


def _install_host(host,bundle,manifest,cache,is_running=None,mod_ids=None,framework=True):
    is_running=is_running or running
    root=Path(host['path']).resolve();role=host['role'];exe=root/EXES[role]
    from .operations import CORE_CONTRACT
    core=root/'sdgo/core.dll';incoming=Path(bundle)/('client'if role=='client'else'server')/'sdgo/core.dll'
    if framework and core.is_file()and incoming.is_file()and CORE_CONTRACT in core.read_bytes()and CORE_CONTRACT not in incoming.read_bytes():
        raise ValueError('这个上游框架缺少数据维护保护，保留当前版本')
    marker=root/'sdgo/release.json';prior=storage.read_json(marker,{})
    if prior.get('version') and prior.get('channel')==manifest['channel'] and version(prior['version'])>version(manifest['version']):
        return {'id':host['id'],'name':host['name'],'status':'newer','version':prior['version']}
    if is_running(exe):return {'id':host['id'],'name':host['name'],'status':'waiting','message':'关闭游戏或对应服务器后自动安装'}
    tree='client' if role=='client' else 'server';source=bundle/tree
    key=host_key(exe);symbols='sdgo/symbols/'+key+'.ini'
    if not (source/symbols).is_file():raise ValueError('此游戏程序版本暂不支持自动更新')
    catalog=json.loads((source/'sdgo/catalog.json').read_text(encoding='utf-8'))
    supported=[m for m in catalog['mods'] if m['target']==tree and key in m['hosts'] and (mod_ids is None or m['id'] in mod_ids)]
    selected=[];retained=[];protected_symbols=set()
    if mod_ids is not None:
        for ini in (root/'sdgo/mods').glob('*/mod.ini'):
            if ini.parent.name not in mod_ids:
                protected_symbols.update(x.strip() for x in read_ini(ini.read_bytes()).get('mod','requires',fallback='').split(',') if x.strip())
    for mod in supported:
        ini=child(root,'sdgo/mods/'+mod['id']+'/mod.ini')
        old=read_ini(ini.read_bytes()) if ini.exists() else None
        try:newer=old is not None and version(old['mod']['version'])>version(mod['version'])
        except (KeyError,ValueError):newer=False
        if newer:
            retained.append({**mod,'version':old['mod']['version'],'channel':old['mod'].get('channel',mod['channel'])})
            protected_symbols.update(n.strip() for n in old['mod'].get('requires','').split(',') if n.strip())
        else:selected.append(mod)
    loader='d3d9.dll' if role=='client' else 'winmm.dll'
    if (root/loader).exists() and not (root/'sdgo/core.dll').exists():
        raise ValueError('这个目录有其他图形/音频扩展，请先用框架安装器完成首次安装')
    names=[loader,'sdgo/core.dll','sdgo/sdgo.ini',symbols] if framework else [symbols]
    preserve=set()
    for mod in selected:
        base='sdgo/mods/'+mod['id']+'/'
        names.extend(base+n for n in (mod['id']+'.dll','mod.ini',*mod['files'],*mod.get('runtime_files',[])))
        preserve.update(base+n for n in mod['config_files'])
    changes={}
    with storage.LOCK:
        for name in dict.fromkeys(names):
            path=child(root,name)
            if path.exists() and (name=='sdgo/sdgo.ini' or name in preserve):continue
            data=(source/name).read_bytes()
            if path.exists() and name.endswith('/mod.ini'):
                old=read_ini(path.read_bytes());new=read_ini(data)
                patches=[]
                for section in old.sections():
                    for k,v in old[section].items():
                        if section.lower()=='settings' or (section.lower()=='mod' and k.lower()=='enabled'):
                            patches.append((section,k,v))
                data=storage.patch_ini(data,patches)
            if path.exists() and name==symbols:
                old=read_ini(path.read_bytes());new=read_ini(data)
                for section in old.sections():
                    if not new.has_section(section) or section in protected_symbols:new[section]=dict(old[section])
                data=serialize_ini(new)
            if not path.exists() or path.read_bytes()!=data:changes[path]=data
        from .consolidation import prepare
        # Include contracts even when their bytes have not changed.
        for mod in selected:
            base='sdgo/mods/'+mod['id']+'/'
            contract=source/base/'manager.json'
            if contract.is_file()and json.loads(contract.read_text('utf-8-sig')).get('consolidates'):
                for name in ('manager.json','mod.ini'):
                    path=child(root,base+name)
                    changes.setdefault(path,(source/base/name).read_bytes())
        retired=prepare(root,changes)
        retired_ids={p.parent.name for p in retired if p.name=='mod.ini'}
        catpath=child(root,'sdgo/catalog.json');current=storage.read_json(catpath,{'schema_version':1,'mods':[],'features':{},'categories':{}})
        ids={m['id'] for m in selected+retained};features={m['feature'] for m in selected}
        existing={m['id']:m for m in current['mods']}
        kept=[{**existing.get(m['id'],m),'version':m['version'],'channel':m['channel']} for m in retained]
        current['mods']=[m for m in current['mods'] if m['id'] not in ids|retired_ids]+selected+kept
        current.setdefault('features',{}).update({k:v for k,v in catalog['features'].items() if k in features})
        current.setdefault('categories',{}).update(catalog['categories'])
        catbytes=storage.json_bytes(current)
        if not catpath.exists() or catpath.read_bytes()!=catbytes:changes[catpath]=catbytes
        installed={'schema_version':1,'version':manifest['version'],'channel':manifest['channel'],'source_commit':manifest['source_commit'],
                   'mods':{**prior.get('mods',{}),**{m['id']:m['version'] for m in selected+retained}}}
        for identity in retired_ids:installed['mods'].pop(identity,None)
        mbytes=storage.json_bytes(installed)
        if not marker.exists() or marker.read_bytes()!=mbytes:changes[marker]=mbytes
        unit_plan=None
        if role=='client' and any(mod['id']=='unit_catalog' for mod in selected):
            from . import unit_receipts
            unit_plan=unit_receipts.prepare(root,source,manifest,changes,child,key,trusted_repository=manifest['repository'])
            if unit_plan is not None:changes[unit_plan['path']]=unit_plan['data']
        # Recheck immediately before touching runtime files. Locked files also
        # cause a transaction rollback; no game process is ever stopped.
        if is_running(exe):return {'id':host['id'],'name':host['name'],'status':'waiting','message':'等待对应游戏或服务器关闭'}
        from .dependencies import enforce_install
        enforce_install(root,{**{p.relative_to(root).as_posix():data for p,data in changes.items()if p.name=='manager.json'or p.suffix=='.ini'},**{p.relative_to(root).as_posix():None for p in retired if p.name=='manager.json'or p.suffix=='.ini'}},role)
        if unit_plan is not None:unit_receipts.verify_snapshot(unit_plan)
        previous={p:p.read_bytes() if p.exists() else None for p in changes};written=[]
        previous.update(retired)
        backup=cache/'backups'/manifest['version']/digest(str(root).encode())[:16]
        try:
            for path,data in changes.items():
                if previous[path] is not None:
                    saved=child(backup,path.relative_to(root).as_posix())
                    if not saved.exists():storage.atomic(saved,previous[path])
                storage.atomic(path,data);written.append(path)
            for path,data in retired.items():
                if not path.is_file()or path.read_bytes()!=data:raise storage.Conflict('旧 Mod 在安装期间发生变化')
                storage.atomic(child(backup,path.relative_to(root).as_posix()),data)
                path.unlink();written.append(path)
            if unit_plan is not None:unit_receipts.verify_installed(root,unit_plan,child)
        except Exception:
            for path in reversed(written):
                if previous[path] is None:path.unlink(missing_ok=True)
                else:storage.atomic(path,previous[path])
            raise
    return {'id':host['id'],'name':host['name'],'status':'installed','version':manifest['version'],'changed_files':len(changes),
            'preserved_newer_mods':[m['id'] for m in retained]}


def repair_unit_receipt(host,bundle,manifest,cache,is_running=None):
    """Reconcile only a legacy unit receipt against an already verified artifact.

    No runtime program, game data, release marker or global setting is replaced.
    """
    from . import unit_receipts
    if host['role']!='client':raise ValueError('机体程序检查只适用于客户端目录')
    root=Path(host['path']).resolve();exe=root/EXES['client'];is_running=is_running or running
    if is_running(exe):return {'status':'waiting','message':'关闭这个客户端后再核对机体程序'}
    with storage.LOCK:
        plan=unit_receipts.prepare(root,Path(bundle)/'client',manifest,{},child,host_key(exe),repair=True)
        if plan is None:return {'status':'current','changed_files':0}
        unit_receipts.verify_snapshot(plan)
        if is_running(exe):return {'status':'waiting','message':'等待对应客户端关闭'}
        previous=plan['path'].read_bytes()
        saved=child(Path(cache)/'backups'/manifest['version']/digest(str(root).encode())[:16],unit_receipts.RECEIPT)
        if not saved.exists():storage.atomic(saved,previous)
        try:
            storage.atomic(plan['path'],plan['data']);unit_receipts.verify_installed(root,plan,child)
        except Exception:
            storage.atomic(plan['path'],previous)
            raise
    return {'status':'reconciled','changed_files':1,'program_files_changed':False,'content_files_changed':False}


class Updates:
    def __init__(self,workspace,distribution,manager_exe=None,fetcher=fetch):
        self.workspace=workspace;self.distribution=Path(distribution).resolve()
        self.manager_exe=Path(manager_exe).resolve() if manager_exe else None
        self.fetcher=fetcher;self.cache=workspace.root/'updates';self.lock=threading.RLock()
        self.busy=threading.Lock();self.stop_event=threading.Event();self.wake=threading.Event();self.thread=None
        info=json.loads((Path(__file__).with_name('repository.json')).read_text(encoding='utf-8'))
        self.current=info['manager_version'];self.latest=None;self.bundle=None;self.manifest=None
        self.status={'phase':'idle','message':'等待检查更新','hosts':[],'error':'','checked_at':None,'manager_restart':False}
        self.install_requested=False

    def source_repository(self):
        return repository(self.workspace.settings.get('updates',{}).get('repository',REPOSITORY))

    def managed_by_client(self):
        if self.manager_exe is None:return False
        from .owner_channel import mode
        def portable(host):
            try:
                root=Path(host['path']);source=storage.read_json(root/'sdgo/client-source.json',{})
                owner=source.get('manager_policy')=='owner'or bool(storage.read_json(root/'sdgo/local-state/client-runtime.json',{}).get('owner_programme'))
                return source.get('schema_version')==3 and not owner
            except(ValueError,OSError):return False
        return any(h['role']=='client'and Path(h['path']).resolve()==self.manager_exe.parent and
                   (Path(h['path'])/'sdgo/client-source.json').is_file()and mode(h)!='owner'and
                   not portable(h)for h in self.workspace.settings['hosts'])

    def source(self,value):
        git_binding=None
        if isinstance(value,dict):
            from .framework_source import binding
            git_binding=binding(value);value=git_binding['repository']
        value=repository(value)
        if not self.busy.acquire(blocking=False):raise storage.Conflict('正在处理更新，请稍后切换上游')
        try:
            with storage.LOCK:
                self.workspace.settings.setdefault('updates',{})['repository']=value
                if git_binding:
                    self.workspace.settings['updates']['git_source']=git_binding
                    self.workspace.settings['updates']['channel']=git_binding['channel']
                else:self.workspace.settings['updates'].pop('git_source',None)
                self.workspace.save_workspace()
            self.latest=None;self.bundle=None;self.manifest=None
            (self.cache/STATE_CERTIFICATE).unlink(missing_ok=True)
            self.change(phase='idle',message='已更换官方框架来源；服主 DIY 与玩家配置绑定保持不变',hosts=[],error='',manager_restart=False)
        finally:self.busy.release()
        return self.state()

    def runtime_plan(self,host_id):
        from .owner_channel import mode
        host=self.workspace.host(host_id)
        if mode(host)!='owner':raise ValueError('仅「服主 DIY」目录可以手动挑选官方框架组件；联机玩家请跟随服主配置')
        if not self.manifest or not self.bundle:raise ValueError('请先点击上方「检查更新」获取官方版本')
        tree='client' if host['role']=='client' else 'server';root=Path(host['path']);key=host_key(root/EXES[host['role']])
        components={};snapshot={}
        catalog=json.loads((self.bundle/tree/'sdgo/catalog.json').read_text(encoding='utf-8'))
        mods={m['id']:m for m in catalog['mods'] if m['target']==tree and key in m['hosts']}
        for name,expected in self.manifest['files'].items():
            if not name.startswith(tree+'/'):continue
            relative=name[len(tree)+1:];parts=relative.split('/')
            identity=parts[2] if len(parts)>=4 and parts[:2]==['sdgo','mods'] else 'framework'
            if identity!='framework' and identity not in mods:continue
            path=child(root,relative);old=digest(path.read_bytes()) if path.is_file() else None
            snapshot[relative]=old
            if old!=expected['sha256']:
                title=self.workspace.contracts.get(identity,{}).get('title') or mods.get(identity,{}).get('name') or identity
                row=components.setdefault(identity,{'id':identity,'title':title if identity in mods else '框架程序与符号','files':[]})
                row['files'].append(relative)
        plan={'host':host_id,'repository':self.source_repository(),'git_source':self.workspace.settings.get('updates',{}).get('git_source'),'release_sha256':digest(storage.json_bytes(self.manifest)),
              'snapshot':snapshot,'components':list(components.values())}
        return {**plan,'digest':digest(storage.json_bytes(plan))}

    def adopt(self,host_id,components,expected):
        if not isinstance(components,list) or not components or len(set(components))!=len(components):raise ValueError('选择要采用的上游组件')
        if not self.busy.acquire(blocking=False):raise storage.Conflict('另一更新正在进行')
        try:
            with storage.LOCK:
                plan=self.runtime_plan(host_id)
                if expected!=plan['digest']:raise storage.Conflict('上游或本地文件已变化，请重新审阅')
                if not set(components)<=set(c['id'] for c in plan['components']):raise ValueError('所选组件不在审阅清单中')
                return install_host(self.workspace.host(host_id),self.bundle,self.manifest,self.cache,
                    mod_ids=set(components)-{'framework'},framework='framework' in components)
        finally:self.busy.release()

    def state(self):
        with self.lock:
            return {**self.status,'running':bool(self.thread and self.thread.is_alive()),'healthy':True,
                    'program_managed_by_client':self.managed_by_client(),
                    'manager_restart':self.status['manager_restart']and not self.managed_by_client(),
                    'automatic':self.workspace.services.desired(SERVICE),'current_version':self.current,
                    'channel':self.workspace.settings.get('updates',{}).get('channel','stable'),
                    'repository':self.source_repository(),'git_source':self.workspace.settings.get('updates',{}).get('git_source'),
                    'framework_source':self.workspace.settings.get('updates',{}).get('git_source')or{
                        'schema_version':1,'kind':'sdgo-framework-runtime','source_id':digest(('sdgo-framework-runtime:'+self.source_repository()).encode())[:32],
                        'repository':self.source_repository(),'channel':self.workspace.settings.get('updates',{}).get('channel','stable'),'transport':'github-releases','feeds':[]},
                    'latest_version':self.latest['version'] if self.latest else None,
                    'release_url':self.latest['page'] if self.latest else None,
                    'notes':self.latest['notes'] if self.latest else ''}

    def change(self,**values):
        with self.lock:self.status.update(values)

    def channel(self,value):
        if value not in ('stable','beta'):raise ValueError('更新通道无效')
        git_source=self.workspace.settings.get('updates',{}).get('git_source')
        if git_source and git_source.get('transport')!='github-releases'and git_source['channel']!=value:raise ValueError('这个 Git 来源固定通道；请同时修改来源通道和对应分支')
        if not self.busy.acquire(blocking=False):raise storage.Conflict('正在处理更新，请完成后切换通道')
        try:
            with storage.LOCK:
                self.workspace.settings.setdefault('updates',{})['channel']=value;self.workspace.save_workspace()
                if git_source and git_source.get('transport')=='github-releases':
                    git_source['channel']=value;self.workspace.save_workspace()
            self.latest=None;self.manifest=None;self.bundle=None
            (self.cache/STATE_CERTIFICATE).unlink(missing_ok=True)
            self.change(phase='idle',message='已切换到 '+value.title(),hosts=[],manager_restart=False,error='')
        finally:self.busy.release()
        return self.request()

    def start(self):
        if self.thread and self.thread.is_alive():return
        self.stop_event.clear()
        def loop():
            next_check=0
            while not self.stop_event.is_set():
                try:
                    if self.wake.is_set() or time.monotonic()>=next_check:
                        self.wake.clear();self.cycle(self.workspace.services.desired(SERVICE) or self.install_requested)
                        self.install_requested=False;next_check=time.monotonic()+3600
                    elif self.manifest and self.workspace.services.desired(SERVICE):
                        host_ids={h['id'] for h in self.workspace.settings['hosts']}
                        if self.status['phase']=='waiting' or host_ids!={h['id'] for h in self.status['hosts']}:self.apply()
                except InterruptedError:break
                except Exception as error:
                    self.change(phase='error',error=str(error),message='更新未完成，可稍后重试')
                    next_check=time.monotonic()+60
                self.stop_event.wait(5)
        self.thread=threading.Thread(target=loop,name='sdgo-release-updates',daemon=True);self.thread.start()

    def stop(self):
        self.stop_event.set()
        if self.thread:self.thread.join(timeout=25)

    def request(self,install=False):
        self.install_requested=install;self.wake.set()
        self.start()
        return self.state()

    def _host_certificate_entries(self):
        from .client_runtime import SOURCE
        from .owner_channel import mode
        entries=[]
        for host in self.workspace.settings['hosts']:
            root=Path(host['path']).resolve()
            entries.append({'id':host['id'],'role':host['role'],'path':str(root),'mode':mode(host),
                            'has_client_source':bool(host['role']=='client' and (root/SOURCE).is_file()),
                            'release_stamp':file_stamp(root/'sdgo/release.json'),
                            'core_stamp':file_stamp(root/'sdgo/core.dll')})
        return entries

    def _write_state_certificate(self, latest, selected_repository, channel, rows):
        try:
            payload={'schema_version':1,'kind':'sdgo-verified-update-state','repository':repository(selected_repository),
                     'channel':channel,'version':latest['version'],'archive_sha256':latest.get('sha256',''),
                     'current_version':self.current,'manager_exe':str(self.manager_exe) if self.manager_exe else None,
                     'manager_stamp':file_stamp(self.manager_exe) if self.manager_exe else None,
                     'rows':rows,'hosts':self._host_certificate_entries()}
            storage.atomic(self.cache/STATE_CERTIFICATE,storage.json_bytes(payload))
        except (OSError,ValueError,TypeError,KeyError):
            pass

    def _state_certificate_matches(self, latest, selected_repository, channel, owner_review, folder):
        try:
            cert=storage.read_json(self.cache/STATE_CERTIFICATE,None)
            if (not isinstance(cert,dict) or cert.get('schema_version')!=1
                    or cert.get('kind')!='sdgo-verified-update-state'
                    or cert.get('repository')!=repository(selected_repository)
                    or cert.get('channel')!=channel or cert.get('version')!=latest.get('version')
                    or cert.get('archive_sha256')!=latest.get('sha256','')
                    or cert.get('current_version')!=self.current):
                return None
            if version(latest['version'])!=version(self.current):
                return None
            exe=str(self.manager_exe) if self.manager_exe else None
            if cert.get('manager_exe')!=exe:
                return None
            if self.manager_exe is not None:
                if file_stamp(self.manager_exe)!=cert.get('manager_stamp') or cert.get('manager_stamp') is None:
                    return None
                target=self.manager_exe.parent/'framework'
                if target.exists() and verified_bundle(target,latest,selected_repository,include_manager=False) is None:
                    return None
            if cert.get('hosts')!=self._host_certificate_entries():
                return None
            rows=cert.get('rows')
            if not isinstance(rows,list) or any(r.get('status') in ('waiting','error') for r in rows):
                return None
            cached=verified_bundle(folder,latest,selected_repository)
            if owner_review and cached is None:
                return None
            return cert,cached
        except (OSError,ValueError,TypeError,KeyError):
            return None

    def _already_current_without_install(self, latest):
        if self.manifest is None or version(latest['version'])!=version(self.current):
            return None
        if self.manager_exe is not None:
            if not self.manager_exe.is_file() or digest(self.manager_exe.read_bytes())!=self.manifest['files'][MANAGER]['sha256']:
                return None
        from .client_runtime import installed_source
        from .owner_channel import mode
        rows=[]
        for host in self.workspace.settings['hosts']:
            selected_mode=mode(host);root=Path(host['path']).resolve()
            if host['role']=='client' and installed_source(host['path']) is not None:
                rows.append({'id':host['id'],'name':host['name'],'status':'client_runtime','message':'跟随服主联机配置同步，不会单独覆盖'})
            elif selected_mode!='starter':
                rows.append({'id':host['id'],'name':host['name'],'status':selected_mode,
                             'message':'服主 DIY 模式（不自动覆盖）' if selected_mode=='owner' else '已绑定服主，仅跟随服主配置更新'})
            else:
                prior=storage.read_json(root/'sdgo/release.json',{})
                if prior.get('version')!=self.manifest['version'] or prior.get('source_commit')!=self.manifest['source_commit']:
                    return None
                tree='client' if host['role']=='client' else 'server'
                loader='d3d9.dll' if host['role']=='client' else 'winmm.dll'
                for rel in (loader,'sdgo/core.dll'):
                    p=child(root,rel);expected=self.manifest['files'][tree+'/'+rel]
                    if not p.is_file() or p.stat().st_size!=expected['bytes'] or digest(p.read_bytes())!=expected['sha256']:
                        return None
                rows.append({'id':host['id'],'name':host['name'],'status':'installed','version':self.manifest['version'],'changed_files':0})
        return rows

    def cycle(self,install=False):
        if not self.busy.acquire(blocking=False):return
        try:
            if self.managed_by_client():
                self.change(phase='managed',message='管理器与游戏 Mod 文件均跟随服主联机配置统一更新',error='',manager_restart=False)
                return
            self.change(phase='checking',message='正在检查更新',error='')
            channel=self.workspace.settings.get('updates',{}).get('channel','stable')
            selected_repository=self.source_repository()
            git_binding=self.workspace.settings.get('updates',{}).get('git_source')
            if git_binding:
                from .framework_source import load
                release=load(self.workspace.client_runtime,git_binding)
                folder=self.cache/'releases'/(release['version']+'-'+release['sha256'][:12])
                archive_hint=Path(release['bundle']).parent/(Path(release['bundle']).name+'.zip')
                asset_meta={'version':release['version'],'channel':release['channel'],'sha256':release['sha256'],
                            'bytes':archive_hint.stat().st_size if archive_hint.is_file() else 0}
                manifest=ensure_bundle_copy(Path(release['bundle']),folder,asset_meta,selected_repository)
                self.bundle=folder;self.manifest=manifest
                latest={'version':release['version'],'channel':release['channel'],'sha256':release['sha256'],'commit':release['commit'],
                        'bytes':asset_meta['bytes'],
                        'page':'https://github.com/'+selected_repository+'/releases/tag/v'+release['version'],
                        'notes':'框架运行包通过已配置的 Git 来源校验下载'}
            else:
                endpoint='https://api.github.com/repos/'+selected_repository+('/releases?per_page=30' if channel=='beta' else '/releases/latest')
                data=json.loads(self.fetcher(endpoint,2*1024*1024,self.stop_event))
                if channel=='beta':
                    choices=[]
                    for row in data:
                        try:choices.append(release_asset(row,channel,selected_repository))
                        except (ValueError,TypeError,KeyError):continue
                    if not choices:raise ValueError('尚无可用的 Beta 或 Stable 更新包')
                    # Beta packages include additional Mods, so prefer that payload
                    # over Stable for the same core version. A newer core wins.
                    latest=max(choices,key=lambda r:(version(r['version'])[:3],r['channel']=='beta',version(r['version'])[-1]))
                else:latest=release_asset(data,channel,selected_repository)
            self.latest=latest;self.change(checked_at=time.time())
            from .owner_channel import mode
            owner_review=any(mode(h)=='owner' for h in self.workspace.settings['hosts'])
            folder=self.bundle if git_binding else self.cache/'releases'/(latest['version']+'-'+latest['sha256'][:12])
            matched=self._state_certificate_matches(latest,selected_repository,channel,owner_review,folder)
            if matched is not None:
                cert,cached=matched
                if cached is not None:
                    self.bundle=folder;self.manifest=cached
                self.change(phase='current',hosts=cert['rows'],manager_restart=False,message='所选来源与本地证书一致，当前已是最新版本')
                return
            if version(latest['version'])[:3]<version(self.current)[:3] and not owner_review:
                self.change(phase='current',message='当前版本已是最新');return
            if self.manifest is None or self.manifest['version']!=latest['version'] or self.bundle!=folder:
                cached=verified_bundle(folder,latest,selected_repository)
                if cached is not None:
                    self.manifest=cached;self.bundle=folder
                else:
                    self.change(phase='downloading',message='正在下载并校验正式版本')
                    raw=self.fetcher(latest['url'],MAX_ARCHIVE,self.stop_event)
                    self.manifest=unpack(raw,latest,folder,selected_repository);self.bundle=folder
            if install:
                self.change(phase='available',message='发现新版本，可安装')
                self._apply()
                return
            rows=self._already_current_without_install(latest)
            if rows is not None:
                if self.manager_exe is not None:
                    target=self.manager_exe.parent/'framework'
                    if verified_bundle(target,latest,selected_repository,include_manager=False) is None:
                        for name,expected in self.manifest['files'].items():
                            if name==MANAGER:continue
                            dest=child(target,name)
                            if not dest.exists() or digest(dest.read_bytes())!=expected['sha256']:
                                storage.atomic(dest,child(self.bundle,name).read_bytes())
                        storage.atomic(target/'release.json',storage.json_bytes(self.manifest))
                        write_bundle_certificate(target,self.manifest,latest,self.manifest['repository'],include_manager=False)
                self._write_state_certificate(latest,selected_repository,channel,rows)
                self.change(phase='current',hosts=rows,manager_restart=False,message='所选来源与本地证书一致，当前已是最新版本')
                return
            self.change(phase='available',message='发现新版本，可安装')
        finally:self.busy.release()

    def apply(self):
        if not self.busy.acquire(blocking=False):return
        try:self._apply()
        finally:self.busy.release()

    def _apply(self):
        if not self.manifest:return
        from .owner_channel import mode
        program_eligible=not self.managed_by_client()and version(self.manifest['version'])>=version(self.current)
        from .client_runtime import installed_source
        if self.manager_exe and program_eligible and any(h['role']=='client'and installed_source(h['path'])is not None for h in self.workspace.settings['hosts']):
            if self.manifest.get('capabilities',{}).get('client_runtime')!=1 or self.manifest.get('capabilities',{}).get('runtime_safety')!=1:
                raise ValueError('此 Manager 更新缺少完整客户端或数据维护协议，保留现有更新入口和配置')
            if any((installed_source(h['path'])or{}).get('schema_version')==2 for h in self.workspace.settings['hosts']if h['role']=='client')and self.manifest.get('capabilities',{}).get('runtime_layers')!=1:
                raise ValueError('此 Manager 更新不支持双源安装，保留当前程序与来源配置')
            if any((installed_source(h['path'])or{}).get('schema_version')==3 for h in self.workspace.settings['hosts']if h['role']=='client')and self.manifest.get('capabilities',{}).get('runtime_profiles')!=1:
                raise ValueError('此 Manager 更新不支持通用服主配置档，保留当前程序和内容绑定')
        if (self.manager_exe and program_eligible and any(mode(h)!='starter' for h in self.workspace.settings['hosts']) and
                self.manifest.get('capabilities',{}).get('owner_updates')!=1):
            raise ValueError('这个上游 Manager 未声明服主更新协议支持，保留当前 Manager 与维护边界')
        rows=[]
        # Always verify cached input again before an installation/retry.
        for name,expected in self.manifest['files'].items():
            raw=child(self.bundle,name).read_bytes()
            if digest(raw)!=expected['sha256'] or len(raw)!=expected['bytes']:raise ValueError('已下载的更新文件发生变化，请重新检查')
        self.change(phase='installing',message='正在安装已关闭目录中的更新')
        hosts=list(self.workspace.settings['hosts'])
        for host in hosts:
            try:
                from .client_runtime import installed_source
                from .owner_channel import mode
                selected_mode=mode(host)
                if host['role']=='client'and installed_source(host['path'])is not None:
                    rows.append({'id':host['id'],'name':host['name'],'status':'client_runtime',
                                 'message':'跟随服主联机配置同步，不会单独覆盖'})
                elif selected_mode!='starter':
                    rows.append({'id':host['id'],'name':host['name'],'status':selected_mode,
                                 'message':'服主 DIY 模式（不自动覆盖）' if selected_mode=='owner' else '已绑定服主，仅跟随服主配置更新'})
                else:rows.append(install_host(host,self.bundle,self.manifest,self.cache))
            except Exception as error:rows.append({'id':host['id'],'name':host['name'],'status':'error','message':str(error)})
        if self.manager_exe and program_eligible:
            target=self.manager_exe.parent/'framework'
            # The local distribution is a cache, not the user's writable host.
            # Keep private/custom additions and replace only declared payloads.
            asset_meta={'version':self.manifest['version'],'channel':self.manifest['channel'],
                        'sha256':self.latest.get('sha256','') if self.latest and self.latest.get('version')==self.manifest['version'] else '',
                        'bytes':self.latest.get('bytes',0) if self.latest and self.latest.get('version')==self.manifest['version'] else 0}
            if verified_bundle(target,asset_meta,self.manifest['repository'],include_manager=False) is None:
                for name,expected in self.manifest['files'].items():
                    if name==MANAGER:continue
                    dest=child(target,name);raw=child(self.bundle,name).read_bytes()
                    if not dest.exists() or digest(dest.read_bytes())!=expected['sha256']:storage.atomic(dest,raw)
                storage.atomic(target/'release.json',storage.json_bytes(self.manifest))
                write_bundle_certificate(target,self.manifest,asset_meta,self.manifest['repository'],include_manager=False)
        newer=version(self.manifest['version'])>version(self.current)
        restart=bool(self.manager_exe and program_eligible and (newer or digest(self.manager_exe.read_bytes())!=self.manifest['files'][MANAGER]['sha256']))
        waiting=any(r['status']=='waiting' for r in rows);errors=any(r['status']=='error' for r in rows)
        phase='error' if errors else 'waiting' if waiting else 'ready' if restart else 'available'if newer else 'current'
        if phase=='current' and self.latest and self.latest.get('version')==self.manifest['version']:
            self._write_state_certificate(self.latest,self.source_repository(),self.workspace.settings.get('updates',{}).get('channel','stable'),rows)
        self.change(phase=phase,hosts=rows,manager_restart=restart,
                    message='部分目录暂未安装，查看下方原因' if errors else '等待游戏或服务器关闭后自动安装' if waiting else
                            '更新文件已核对，重启管理器加载新版本' if restart else '发现较新版本，请使用打包版完成管理器更新'if newer else '所选来源的更新文件已核对，当前管理器版本无需升级')


def attach(workspace,distribution,manager_exe=None):
    # Unclassified installations follow the starter pack. Older automatic DIY
    # classifications had no maintainer marker; keep explicit choices intact.
    from .owner_channel import default_mode
    changed=False
    for host in workspace.settings['hosts']:
        root=Path(host['path'])
        if 'runtime_mode' not in host or (host['runtime_mode']=='owner' and
                host.get('runtime_mode_source')!='explicit' and not host.get('publication') and
                not (root/'sdgo/local-state/owner-maintainer.json').exists()):
            host['runtime_mode']=default_mode(root)
            changed=True
    if changed:workspace.save_workspace()
    controller=Updates(workspace,distribution,manager_exe)
    workspace.updates=controller
    workspace.services.register(SERVICE,'正式版本自动更新',controller,controller.start)
    from .owner_channel import attach as attach_owner
    attach_owner(workspace)
    from .client_runtime import attach as attach_client
    attach_client(workspace)
    with storage.LOCK:
        if SERVICE not in workspace.settings.get('services',{}):
            workspace.settings.setdefault('services',{})[SERVICE]={'enabled':True};workspace.save_workspace()
    return controller
