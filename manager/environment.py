"""Per-terrain lighting and weather panel for installed clients."""
from __future__ import annotations
import base64
import io
import json
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

from . import environment_rules as env, lighting_cache, storage
from .owner_channel import mode
from .providers import Provider, Binary


def _raw(path, limit):
    if not path.exists():
        return b''
    if not path.is_file() or path.stat().st_size>limit:
        raise ValueError('环境配置大小或类型异常')
    return storage.read_bytes(path)


def _image(raw):
    from PIL import Image
    if len(raw)>env.MAX_IMAGE or not raw.startswith(b'\x89PNG\r\n\x1a\n'):
        raise ValueError('请选择大小不超过 10 MB 的 PNG 全景图')
    try:
        with Image.open(io.BytesIO(raw)) as im:
            if im.format!='PNG' or im.width!=2*im.height or not 256<=im.width<=4096 or im.is_animated:
                raise ValueError('请使用宽高比 2:1 的静态全景图，宽度 256–4096 像素')
            im.load()
            out=io.BytesIO()
            im.convert('RGB').save(out,format='PNG')
            pixels=out.getvalue()
            if len(pixels)>env.MAX_IMAGE:
                raise ValueError('全景图解码后过大，请降低分辨率')
            return pixels
    except (OSError,Image.DecompressionBombError) as exc:
        raise ValueError('无法读取全景图') from exc


def _stored(doc):
    return {'version':1,'global':doc['global_settings'],'maps':doc['maps']}


class MapEnvironment(Provider):
    id,title,nav_group='environment','光影与地图环境','game'

    def describe(self):
        return {**super().describe(),'configured':True,'embedded_configuration':True,
                'panel_without_configuration':True,'nav_group':self.nav_group}

    def _hosts(self):
        return [dict(id=h['id'],name=h['name'],owner=mode(h)=='owner') for h in self.workspace.settings['hosts']
                if h.get('role')=='client' and (Path(h['path'])/env.SHARED/'mod.ini').is_file()]

    def _files(self,root):
        return {name:env.checked(root,name) for name in
                [env.SHARED+'/mod.ini','sdgo/sdgo.ini',*[folder+'/'+name for folder in
                 (env.SHARED,env.LOCAL) for name in ('environment.json','sky.png')]]}

    def _revision(self,files):
        return storage.revision(storage.json_bytes({k:storage.revision(_raw(v,env.MAX_IMAGE)) for k,v in files.items()}))

    def _state(self,host):
        root=Path(host['path'])
        files=self._files(root)
        ini=storage.ini_values(files[env.SHARED+'/mod.ini'].read_bytes())
        shared,player=env.documents(root)
        legacy={}
        for src,key,choices in [('TimeOfDay','hour',env.HOURS),('Weather','weather',env.WEATHERS)]:
            pick=ini.get('settings',src,fallback='auto')
            if pick in choices and pick!='auto':legacy[key]=pick
        state=lighting_cache.prepare(root,force=False,inspect=True) or {}
        entries=state.get('catalogue',[])
        for row in entries:
            values,image=env.resolve(row['key'],row['kind'],row['author'],shared,player,legacy)
            row.update(effective=values,customSource=image)
        global_ini=storage.ini_values(_raw(files['sdgo/sdgo.ini'],1024**2))
        enabled=(ini.getboolean('mod','enabled',fallback=False)
                 and global_ini.getboolean('mods','native_display',fallback=True)
                 and global_ini.getboolean('categories','gameplay',fallback=True)
                 and ini.get('settings','Lighting',fallback='off')=='cinematic-high'
                 and ini.getint('settings','LightingIntensity',fallback=100)>0)
        return dict(host=host['id'],hosts=self._hosts(),enabled=enabled,revision=self._revision(files),
                    maps=entries,defaults=env.DEFAULTS,legacy=legacy,personal=_stored(player),owner=_stored(shared),
                    personalSky=files[env.LOCAL+'/sky.png'].is_file(),ownerSky=files[env.SHARED+'/sky.png'].is_file(),
                    master=ini.getint('settings','EnvironmentVolume',fallback=60),
                    available=ini.get('mod','environment_api',fallback='')=='1',
                    errors=len(state.get('errors',[])),error=state.get('build_error',''))

    def request(self,method,path,body,headers):
        url=urlsplit(path)
        hosts=self._hosts()
        if not hosts:
            if method=='GET' and url.path=='/api/environment':return {'hosts':[]}
            raise ValueError('请先添加安装了原生无边框显示的客户端')
        selected=(parse_qs(url.query).get('host') or [body.get('host') if isinstance(body,dict) else None])[0]
        if selected is None and method=='GET':selected=hosts[0]['id']
        if selected not in [h['id'] for h in hosts]:raise ValueError('未找到所选客户端')
        host=self.workspace.host(selected)
        root=Path(host['path'])
        if method=='GET' and url.path=='/api/environment':
            return self._state(host)
        if method=='GET' and url.path=='/api/sky':
            scope=(parse_qs(url.query).get('scope') or ['personal'])[0]
            file=env.checked(root,(env.SHARED if scope=='owner' else env.LOCAL)+'/sky.png')
            return Binary(_image(_raw(file,env.MAX_IMAGE)),'image/png')
        if method=='GET' and url.path=='/api/sample':
            track=(parse_qs(url.query).get('track') or [''])[0]
            if track not in ('rain','wind','water'):raise ValueError('未知环境声')
            return Binary(_raw(env.checked(root,env.SHARED+'/packs/cinematic-high/sounds/'+track+'.wav'),
                               6*1024**2),'audio/wav')
        if method!='POST' or url.path!='/api/environment' or not isinstance(body,dict):
            raise ValueError('未知环境操作')
        scope=body.get('scope')
        if scope not in ('personal','owner') or scope=='owner' and mode(host)!='owner':
            raise ValueError('只有服主目录可以修改共享环境')
        with self.workspace._change_lease(), storage.LOCK:
            files=self._files(root)
            if self._revision(files)!=body.get('revision'):
                raise storage.Conflict('环境设置已改变，请刷新后再保存')
            ini=storage.ini_values(files[env.SHARED+'/mod.ini'].read_bytes())
            if ini.get('mod','environment_api',fallback='')!='1':
                raise ValueError('请先更新客户端的原生无边框显示')
            doc=env.policy(body.get('policy'))
            folder=env.SHARED if scope=='owner' else env.LOCAL
            path=files[folder+'/environment.json']
            image=files[folder+'/sky.png']
            old=env.policy(storage.read_json(path,{}))
            known={r['key'] for r in (lighting_cache.prepare(root,inspect=True) or {}).get('catalogue',[])}
            for key,value in doc['maps'].items():
                if key not in known and old['maps'].get(key)!=value:
                    raise ValueError('地图已变更，请刷新后再配置')
            changes={}
            if 'png' in body:
                try:blob=base64.b64decode(body['png'],validate=True)
                except (ValueError,TypeError) as exc:raise ValueError('全景图数据无效') from exc
                changes[image]=_image(blob)
            if any(x.get('sky')=='custom' for x in [doc['global_settings'],*doc['maps'].values()]):
                if image not in changes and not image.is_file():raise ValueError('请先导入一张 2:1 PNG 全景图')
            changes[path]=storage.json_bytes(_stored(doc))
            if len(changes[path])>1024**2:raise ValueError('环境配置过大')
            prior={p:storage.read_bytes(p) if p.exists() else None for p in changes}
            written=[]
            try:
                for p,raw in changes.items():
                    storage.atomic(p,raw)
                    written.append(p)
                state=lighting_cache.prepare(root,force=True)
                if not state or state.get('build_error') or not state['scenes']:
                    raise ValueError('无法生成环境索引，已撤回设置。请检查地图文件')
            except Exception:
                for p in reversed(written):
                    if prior[p] is None:storage.remove(p)
                    else:storage.atomic(p,prior[p])
                lighting_cache.prepare(root,force=True)
                raise
            return {**self._state(host),'saved':True,'activation':'restart_required'}
