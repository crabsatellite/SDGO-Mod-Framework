"""Observed native activation, separate from saved configuration and SQL commits."""
from __future__ import annotations
import hashlib
import os
from pathlib import Path
from . import storage


def process_state(executable):
    from .windows import native_processes
    expected=Path(executable).resolve()
    rows=native_processes(expected.name)
    if any(not p.get('path')for p in rows):raise ValueError('检测到运行中的游戏／服务进程但无法读取路径')
    return [p for p in rows if Path(p['path']).resolve()==expected]


def receipt(root,process):
    path=Path(root)/'sdgo/local-state/runtime'/(str(process['pid'])+'.json')
    try:
        if path.stat().st_size>2*1024*1024:return None
        value=storage.read_json(path)
        if(value.get('schema_version')!=1 or value.get('pid')!=process['pid'] or
           str(value.get('creation_ticks'))!=str(process['creation_ticks']) or
           Path(value['executable']).resolve()!=Path(process['path']).resolve()):return None
        return value
    except (OSError,ValueError,KeyError,TypeError):return None


def mod_state(host,identity,enabled):
    return host_mod_states(host,[{'id':identity,'enabled':enabled}])[identity]


def host_mod_states(host,mods):
    def all_states(status,message):return {m['id']:{'status':status,'message':message}for m in mods}
    try:
        processes=process_state(Path(host['path'])/{'client':'GOnline.exe','battle':'BattleServer.exe','agent':'AgentServer.exe','world':'WorldServer.exe'}[host['role']])
        if not processes:return all_states('stopped','游戏／服务器未运行，下次启动时将加载已保存的设置')
        values=[receipt(host['path'],p)for p in processes]
        if any(v is None for v in values):return all_states('unknown','游戏／服务器正在运行，但当前为旧版框架，无法确认是否已生效（设置已保存）')
        result={}
        for mod in mods:
            identity=mod['id'];enabled=mod.get('runtime_enabled',mod['enabled']);raw=Path(host['path'])/'sdgo/mods'/identity/'mod.ini'
            if not raw.exists():raw=Path(host['path'])/'sdgo/owner-mods'/identity/'mod.ini'
            if not raw.exists():raw=Path(host['path'])/'sdgo/local-mods'/identity/'mod.ini'
            from .configuration import files,fingerprint
            contract=storage.read_json(raw.parent/'manager.json',{})
            names=files(storage.ini_values(raw.read_bytes()),contract)
            digest=fingerprint(raw.parent,names)
            rows=[v.get('mods',{}).get(identity,{})for v in values]
            matching=all(bool(r.get('active'))==enabled and(not enabled or(r.get('configuration_sha256')==digest and sorted(r.get('configuration_files',[]))==names))for r in rows)
            result[identity]={'status':('active'if enabled else'disabled')if matching else'pending_restart',
                              'message':'运行中 · 已加载当前设置'if matching else'设置已保存，请重启对应的游戏或服务器使其生效'}
            if enabled and any(r.get('requested')and not r.get('active')for r in rows):
                result[identity]={'status':'failed','message':'游戏／服务器正在运行，但未能加载此功能，请检查日志'}
        return result
    except (OSError,ValueError,KeyError):return all_states('unknown','暂无法确认游戏／服务器运行状态（设置已保存）')


def native_activation(executable,change):
    result={'node':executable.parent.name,'ready':False}
    try:
        processes=process_state(executable)
        result.update(running=bool(processes),ports=sorted({port for p in processes for port in p.get('ports',[])}))
        if not processes or any(p['started_ns']<=change['committed_ns']for p in processes):
            return {**result,'reason':'需要重启对应服务后才会生效'}
        if not all(p['listening']for p in processes):return {**result,'reason':'服务端口尚未开始监听，请稍候'}
        if executable.name!='BattleServer.exe'and not all(p.get('tcp_listening',p['listening'])for p in processes):
            return {**result,'reason':'服务业务端口尚未就绪，请稍候'}
        if executable.name=='BattleServer.exe':
            found=False
            for log in(executable.parent/'LogData').glob('*.txt'):
                with log.open('rb')as stream:
                    offset=change.get('log_offsets',{}).get(str(log),0)
                    stream.seek(offset if log.stat().st_size>=offset else 0)
                    found=found or b'Table Download OK.. Time Procedure Ready..'in stream.read(32*1024*1024)
            if not found:return {**result,'reason':'BattleServer 正在启动，等待数据表加载完成'}
        # StoreServer has no proxy ABI. Its fresh process and native listener
        # participate in the barrier without inventing a Mod load receipt.
        if executable.name!='StoreServer.exe'and any(receipt(executable.parent,p)is None for p in processes):
            return {**result,'reason':'服务刚重启，等待框架完成初始化'}
        return {**result,'ready':True,'reason':'服务已重启并加载完成'}
    except (OSError,ValueError):return {**result,'reason':'暂无法确认服务状态，请确认服务已重启'}
