"""Portable map environment declarations. No filenames or executable expressions."""
import re

SKIES = ('auto', 'native', 'dynamic', 'custom')
HOURS = ('auto', 'dawn', 'day', 'dusk', 'night', 'random')
WEATHERS = ('auto', 'clear', 'cloudy', 'rain', 'snow', 'fog', 'native', 'random', 'dust')
TYPES = ('outdoor', 'indoor', 'submerged', 'space', 'desert', 'polar', 'city')
CHOICES = dict(sky=SKIES, hour=HOURS, weather=WEATHERS, kind=TYPES,
               shadows=('off', 'low', 'high'), dynamic=('off', 'on'))
RANGES = {'chance': (0,100), 'interval': (30,900), 'sun': (0,200), 'ambient': (10,200),
          'clouds': (0,180), 'height': (40,250), 'speed': (0,300),
          'reflection': (0,150), 'waves': (0,200), 'wet': (0,150),
          'rainVolume': (0,100), 'windVolume': (0,100), 'waterVolume': (0,100)}
DEFAULTS = dict(sky='auto', hour='auto', weather='auto', kind='outdoor', shadows='high',
                dynamic='off', chance=25, interval=150, sun=100, ambient=100,
                clouds=100, height=100, speed=100, reflection=100, waves=100, wet=100,
                rainVolume=88, windVolume=47, waterVolume=86)


def validate(values, *, author=False, global_scope=False):
    if not isinstance(values, dict):
        raise ValueError('地图环境必须是对象')
    for key,value in values.items():
        if key in CHOICES:
            if not isinstance(value,str) or value not in CHOICES[key]:
                raise ValueError('无效的环境选项 '+key)
        elif key in RANGES:
            lo,hi=RANGES[key]
            if type(value) is not int or not lo <= value <= hi:
                raise ValueError(f'{key} 应为 {lo} 到 {hi} 之间的整数')
        else:
            raise ValueError('未登记的地图环境选项 '+str(key))
    if author and values.get('sky') == 'custom':
        raise ValueError('地图包不可引用玩家本地全景图')
    if global_scope and 'kind' in values:
        raise ValueError('场景类型只能逐图设置')
    return dict(values)


def policy(doc):
    if not isinstance(doc,dict) or set(doc)-{'global','maps','version'} or doc.get('version',1)!=1:
        raise ValueError('环境配置格式无效')
    maps=doc.get('maps',{})
    if not isinstance(maps,dict) or len(maps)>1024 or any(not re.fullmatch(r'[a-z0-9_-]{1,48}',k) for k in maps):
        raise ValueError('地图环境标识无效')
    return dict(version=1, global_settings=validate(doc.get('global',{}),global_scope=True),
                maps={k:validate(v) for k,v in maps.items() if v or not isinstance(v,dict)})
