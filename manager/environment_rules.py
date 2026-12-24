"""Resolve installed map, owner and player choices into renderer input."""
from __future__ import annotations
from pathlib import Path
import stat
import struct
from . import storage
from owner.maps.environment import DEFAULTS, SKIES, HOURS, WEATHERS, TYPES, policy, validate

LOCAL='sdgo/local-state/lighting'
SHARED='sdgo/mods/native_display'
MAX_IMAGE=10*1024**2


def checked(root, relative):
    root=Path(root).resolve()
    path=root
    for name in relative.split('/'):
        if name in ('','.','..') or ':' in name or '\\' in name:
            raise ValueError('环境配置路径无效')
        path=path/name
        try:
            info=path.lstat()
        except FileNotFoundError:
            continue
        if stat.S_ISLNK(info.st_mode) or getattr(info,'st_file_attributes',0)&stat.FILE_ATTRIBUTE_REPARSE_POINT:
            raise ValueError('环境配置不允许链接目录或文件')
    if not path.resolve().is_relative_to(root):
        raise ValueError('环境配置路径超出客户端目录')
    return path


def documents(client):
    result=[]
    for folder in (SHARED,LOCAL):
        file=checked(client,folder+'/environment.json')
        if file.is_file() and file.stat().st_size>1024**2:
            raise ValueError('环境配置过大')
        result.append(policy(storage.read_json(file,{})))
    return result


def scene_type(t, key):
    w,h=t.sections_x*t.tiles_x,t.sections_z*t.tiles_z
    nx,nz=round(w*t.scale[0]/32),round(h*t.scale[2]/32)
    flags=t.attributes
    if t.props.space_map or (flags and nx*nz==len(flags) and
            sum(bool(flags[(j*nz//16)*nx+i*nx//16]&0x400)
                for j in range(1,16,2) for i in range(1,16,2))>=32):
        return 'space'
    fx=(t.props.weather_effect or b'').decode('utf-16le').split(chr(0))[0].lower()
    if key=='0053':return 'submerged'
    if key in ('0004','0009','0013','0068','0090','0191','0222'):return 'indoor'
    if key in ('0064','0102','0116','0321','0374','0397','0398') or fx.endswith('0368.zfx'):return 'desert'
    if key in ('0032','0401') or fx.endswith('0092.zfx'):return 'polar'
    if key in ('0078','0193'):return 'city'
    return 'outdoor'


def resolve(key, native_kind, author, shared, player, legacy=None):
    values=dict(DEFAULTS,kind=native_kind)
    if native_kind=='city':values['hour']='night'
    if native_kind=='desert':values['chance']=0
    if native_kind=='polar':values['chance']=55
    image=0
    for layer,source in ((author,0),(shared['global_settings'],2),(shared['maps'].get(key,{}),2),
                         (legacy or {},1),(player['global_settings'],1),(player['maps'].get(key,{}),1)):
        values.update(layer)
        if 'sky' in layer:
            image=source if layer['sky']=='custom' else 0
    if native_kind=='space':
        values['kind']='space'
    if values['kind'] in ('indoor','space','submerged'):
        values.update(sky='native',weather='native',dynamic='off')
        image=0
    return values,image


def encode(scene, values, image):
    v=values
    selectors=(scene['number'],TYPES.index(v['kind']),SKIES.index(v['sky']),HOURS.index(v['hour']),
               WEATHERS.index(v['weather']),int(v['dynamic']=='on'),v['interval'],v['chance'],
               ('off','low','high').index(v['shadows']),
               image | (int(not scene['nativeSky'])<<2) | (int(scene['nativeWeather'])<<3))
    scales=(v[k]*.01 for k in ('sun','ambient','clouds','height','speed','reflection','waves',
                               'wet','rainVolume','windVolume','waterVolume'))
    return struct.pack('<10I11f',*selectors,*scales)


def labels(records):
    result={}
    for raw in records.values():
        name=raw[9:109].decode('utf-16-le',errors='replace').split(chr(0))[0].strip()
        trn=raw[209:309].decode('utf-16-le',errors='replace').split(chr(0))[0].replace(chr(92),'/').lower()
        number=struct.unpack_from('<I',raw,5)[0]
        if 0<number<=255 and trn.startswith('trns/') and trn.endswith('.trn'):
            result.setdefault(trn,[]).append((number,name))
    return result


def imported(client):
    path=checked(client,'sdgo/mods/map_catalog/definitions.json')
    if not path.is_file():return {}
    items=storage.read_json(path,{})
    result={item['trn'].replace(chr(92),'/').lower():item for item in items.get('maps',[])}
    # Existing imports may predate the environment declaration. Read their
    # display names from the validated map-package catalogue, never a server.
    catalog=checked(client,'sdgo/mods/map_catalog/catalog.bin')
    if catalog.is_file():
        with catalog.open('rb') as stream:
            header=stream.read(32)
            if len(header)==32 and header[:8]==b'SDGOMP1\0':
                count=struct.unpack_from('<I',header,16)[0]
                for _ in range(min(count,65536)):
                    block=stream.read(24)
                    if len(block)!=24:break
                    kind,_,length=struct.unpack_from('<3I',block)
                    if kind!=15 or length!=844:
                        stream.seek(length,1)
                        continue
                    raw=stream.read(length)
                    if len(raw)!=length:break
                    trn=raw[209:309].decode('utf-16le',errors='replace').split(chr(0))[0].replace(chr(92),'/').lower()
                    if trn in result:
                        title=raw[9:109].decode('utf-16le',errors='replace').split(chr(0))[0].strip()
                        if title:result[trn].setdefault('environment_name',title)
    return result


def metadata(name,t,lookup,custom):
    row=custom.get(name,{})
    key=Path(name).stem.lower()
    ids=sorted(lookup.get(name,[]))
    number=int(row['map_no']) if row else (ids[0][0] if ids else 0)
    if row:
        title=str(row.get('environment_name') or row.get('map_key') or key)
    else:
        title=next((s for _,s in ids if s and '?' not in s),key)
    designations={'0074':'阿拉斯加','0078':'燃烧的新都市','0032':'北极基地','0109':'地球轨道',
                  '0116':'沙漠基地','0081':'密林地带'}
    if not row:
        title=designations.get(key,title)
    if not 0<=number<=255:raise ValueError('地图编号越界')
    return dict(key=key,number=number,name=title,aliases=[i for i,_ in ids],
                imported=bool(row),kind=scene_type(t,key),nativeSky=bool(t.props.skybox_render),
                nativeWeather=bool((t.props.weather_effect or b'').decode('utf-16le').split(chr(0))[0]),
                water=len(t.waters),author=validate(row.get('environment',{}),author=True))
