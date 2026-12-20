"""Explicit, one-use reviews for data-changing Manager provider operations."""
from __future__ import annotations
from contextlib import contextmanager
import hashlib
from pathlib import Path
import re
import secrets
import threading
import time
from . import operations, storage


class ReviewRequired(ValueError):
    def __init__(self,plan):super().__init__('请先确认本次修改的影响范围并关闭相关服务');self.plan=plan


def operation(provider,method,path):
    if method!='POST':return None
    if provider=='quest_gifts' and path=='/api/register':
        return {'title':'登记配套机体任务',
                'effects':['仅在服务器追加尚未使用的任务编号，不覆盖现有任务或修改进度',
                           '不会发奖。首次登记后沿用原生领取方式，可单独切换为礼物盒。'],
                'kind':'fixed_catalog'}
    if provider=='quest_gifts' and path in ('/api/install','/api/route'):
        return {'title':'安装任务礼物盒组件' if path=='/api/install' else '切换任务奖励领取方式',
                'effects':['只维护独立的发奖规则与过程，保留原生任务及发奖过程',
                           '保存配置不会发放奖励。已寄出的礼物与历史回执保持不变。'],
                'kind':'fixed_catalog'}
    if provider=='stickers'and path=='/api/stickers/native/apply-server':
        return {'title':'应用自定义贴纸定义','effects':['写入所选自定义贴纸的服务端定义（仅更新本项目添加的编号）','保留玩家已有纹章、商城、奖励与原版贴纸；重启服务端后生效'],'kind':'fixed_catalog'}
    if provider=='units'and re.fullmatch(r'/api/units/drafts/[0-9a-f]{32}/confirm',path):
        return {'title':'发布机体定义','effects':['写入新机体的服务端定义、武器及物品数据','保留现有玩家机体与库存；重启服务端后生效'],'kind':'fixed_catalog'}
    if provider=='units'and path=='/api/units/batch/apply':
        # The batch job enters the same server_change gate in its own thread.
        return {'title':'应用批量机体阵容','effects':['写入共享技能、浮游炮、势力及各机体的服务端定义',
                '为每个对战服 (BattleServer) 生成形态数据并同步服务端加载配置','不会发放机体，也不修改商城、扭蛋或玩家资产；重启服务端后生效'],
                'kind':'fixed_catalog','background':True}
    if provider=='capsules'and path=='/api/apply':
        return {'title':'发布扭蛋目录','effects':['同步客户端扭蛋资源与服务端扭蛋数据','保留现有玩家资产与抽奖记录；需先关闭相关服务端'],'kind':'fixed_catalog'}
    if provider=='operators'and path=='/api/operators/apply':
        return {'title':'发布副官目录','effects':['更新副官定义、数据库逻辑与掉落规则','若启用了默认副官规则，可能会调整玩家已有副官的默认名称与期限（原数据会自动备份）'],'kind':'player_migration'}
    if provider=='collection_capsule'and path=='/api/upgrade-catalog':
        return {'title':'升级收藏扭蛋数据规则','effects':['升级收藏扭蛋数据库逻辑并迁移旧历史表','旧历史会先备份到本地文件；玩家已获得的机体不会被清除'],'kind':'schema_migration'}
    if provider=='collection_capsule'and path=='/api/install-server':
        return {'title':'安装收藏扭蛋服务端','effects':['安装收藏扭蛋服务端模块与机台配置','保留现有玩家资产；需先关闭相关服务端'],'kind':'fixed_catalog'}
    return None


class ChangeReviews:
    def __init__(self,workspace):self.workspace=workspace;self.lock=threading.RLock();self.reviews={}
    def prepare(self,provider,method,path,body,headers):
        declaration=operation(provider.id,method,path)
        ini=provider.change_review_target(path,body) if hasattr(provider,'change_review_target') else provider.config.get('server_ini')
        if not declaration or not ini:return None
        operations.require_local_database(ini)
        group,nodes,consumers=operations.topology(ini)
        ports=operations.channel_ports(ini,consumers)
        revisions={key:headers.get(key,'')for key in ('X-Catalog-Revision','X-Shop-Revision','X-Reward-Revision')}
        digest=hashlib.sha256(storage.json_bytes({'provider':provider.id,'path':path,'body':body,
            'config':provider.config,'revisions':revisions,'target':operations.target_key(ini),'battle_ports':ports,'nodes':[str(n)for n in consumers]})).hexdigest()
        return {**declaration,'digest':digest,'nodes':[n.parent.name for n in consumers],
                'maintenance':'请先手动停止下方列出的服务端程序，确认后执行写入，完成后再重新启动这些服务。（管理器不会强制关闭游戏或服务端进程。）',
                'changes_player_assets':declaration['kind']=='player_migration'}
    @contextmanager
    def execute(self,provider,method,path,body,headers):
        if method=='POST'and((provider.id=='shop'and path.endswith('/publish'))or(provider.id=='capsules'and path=='/api/apply')):
            ini=provider.config.get('server_ini')or(str(Path(provider.config['world'])/'WorldServer.ini')if provider.config.get('world')else None)
            if ini and operations.pending(ini):raise ValueError('上次服务端数据更新后尚未重启加载完成，请先重启对应服务端，再发布新的商城或扭蛋获取途径')
        plan=self.prepare(provider,method,path,body,headers)
        if plan is None:
            yield;return
        with self.lock:
            self.reviews={k:v for k,v in self.reviews.items()if v['expires']>time.monotonic()}
            key=headers.get('X-Change-Review','');prior=self.reviews.get(key)
            if prior is None or prior['digest']!=plan['digest']:
                if len(self.reviews)>=128:self.reviews.pop(next(iter(self.reviews)))
                key=secrets.token_urlsafe(24);self.reviews[key]={'digest':plan['digest'],'expires':time.monotonic()+300}
                raise ReviewRequired({**plan,'review':key})
            del self.reviews[key]
        if plan.get('background'):
            # A background operation holds the gate for its whole run, not for this request.
            yield;return
        ini=provider.change_review_target(path,body) if hasattr(provider,'change_review_target') else provider.config['server_ini']
        with operations.server_change(ini,provider.id+':'+path,(plan['kind'],)):
            yield
    def state(self):
        groups={};rows=[]
        for provider in self.workspace.providers.values():
            ini=provider.config.get('server_ini')
            if not ini:continue
            try:
                group,_,_=operations.topology(ini)
                if group in groups:continue
                groups[group]=True
                for path in sorted((group/'sdgo/local-state/changes').glob('*.json'),key=lambda p:p.stat().st_mtime,reverse=True)[:30]:
                    value=storage.read_json(path)
                    state=operations.activation(ini,value['id'])
                    prefix=value['action'].split(':')[0].split('.')[0]
                    title={'units':'机体目录','unit_catalog':'机体目录','quest_gifts':'任务领取','operators':'副官目录','operator_catalog':'副官目录','capsules':'扭蛋目录','capsule_catalog':'扭蛋目录','collection_capsule':'收藏扭蛋规则'}.get(prefix,'服务端数据变更')
                    rows.append({'id':value['id'],'title':title,'status':state['status'],
                                 'message':state.get('message',''),'nodes':state.get('nodes',[]),'effects':value['effects']})
            except (OSError,ValueError,KeyError):continue
        return {'changes':rows,'upgrade_changes_player_data':False}
