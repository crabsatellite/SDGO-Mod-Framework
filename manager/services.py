"""Manager-owned background capabilities; never start or stop game processes."""
import logging
import threading
import re
from pathlib import Path

_LOG = logging.getLogger(__name__)

_WALLET_EXC_LABELS = {
    'OperationalError': '数据库连接异常',
    'ConnectionError': '数据库连接异常',
    'InterfaceError': '数据库驱动或连接异常',
    'BrokenPipeError': '数据库连接已断开',
    'ConnectionResetError': '数据库连接被重置',
    'TimeoutError': '数据库或运行时响应超时',
    'PermissionError': '工作目录或状态文件权限不足',
    'OSError': '运行目录读写异常',
    'FileNotFoundError': '缺少必要的运行文件',
    'ValueError': '任务数据或钱包配置校验未通过',
    'KeyError': '任务或钱包配置字段缺失',
    'DatabaseError': '数据库处理异常',
    'ProgrammingError': '数据库对象或权限异常',
    'IntegrityError': '数据库记录约束异常',
    'DataError': '数据库数值格式异常',
    'Error': '数据库处理异常',
}


def _describe_sqlstate(sqlstate):
    if not sqlstate:
        return ''
    if sqlstate.startswith('08'):
        return '数据库连接中断或不可达'
    if sqlstate in ('HYT00', 'HYT01'):
        return '数据库响应超时'
    if sqlstate == '28000':
        return '数据库账号或认证失败'
    if sqlstate.startswith('42'):
        return '数据库对象或权限异常'
    if sqlstate == '40001':
        return '数据库事务冲突'
    return '数据库异常（代码 ' + sqlstate + '）'


def _describe_wallet_worker_error(raw):
    raw = str(raw or '').strip()
    if not raw:
        return '钱包暂未就绪，请稍候'
    if raw == 'wallet_worker_stopped':
        return '钱包暂未就绪：钱包服务已停止'
    if raw.startswith('wallet_job_failed:'):
        parts = raw.split(':')
        exc_name = parts[1] if len(parts) > 1 else ''
        sqlstate = parts[2] if len(parts) > 2 else ''
        _LOG.warning('wallet worker reported %s (exc=%s, sqlstate=%s)', raw, exc_name, sqlstate)
        detail = _describe_sqlstate(sqlstate) or _WALLET_EXC_LABELS.get(exc_name, '任务处理异常')
        if sqlstate and sqlstate not in detail:
            detail += '（代码 ' + sqlstate + '）'
        return '钱包暂未就绪：' + detail
    if re.fullmatch(r'[\x20-\x7E]+', raw):
        _LOG.warning('wallet worker reported raw error: %s', raw)
        return '钱包暂未就绪：请检查数据库连接与钱包配置'
    return '钱包暂未就绪：' + raw


def _describe_wallet_reconnect_error(error, sqlstate):
    exc_name = type(error).__name__
    _LOG.warning('wallet worker reconnecting after %s%s', exc_name, ' (' + sqlstate + ')' if sqlstate else '')
    detail = _describe_sqlstate(sqlstate) or _WALLET_EXC_LABELS.get(exc_name, '运行时连接异常')
    if sqlstate and sqlstate not in detail:
        detail += '，代码 ' + sqlstate
    return '钱包连接或运行时暂不可用，正在自动重连（' + detail + '）'


class WalletService:
    def __init__(self):
        self.thread = None
        self.stop_event = threading.Event()
        self.error = ''
        self.healthy = False
        self.recovering = False
        self.reconnects = 0
        self.restart_handoff = threading.Event()

    def state(self):
        return {'running': bool(self.thread and self.thread.is_alive()), 'healthy': bool(self.thread and self.thread.is_alive() and self.healthy), 'error': self.error,
                'recovering':bool(self.thread and self.thread.is_alive() and self.recovering),
                'reconnects':self.reconnects,'ownership': 'manager_process', 'delivery': 'native_MB_ledger'}

    def prepare_restart(self):
        self.restart_handoff.set()

    def start(self, ini, runtime):
        if self.thread and self.thread.is_alive(): return self.state()
        if not ini or not Path(ini).is_file(): raise ValueError('请先选择包含 DB StoreBilling 的原生服务器 INI')
        runtime = Path(runtime)
        if runtime.is_symlink(): raise ValueError('运行目录不能是目录链接')
        # A recent heartbeat is a bounded readiness lease, not proof of a live
        # owner. The OS lock excludes simultaneous workers and allows a verified
        # update successor to resume immediately after the old owner releases it.
        runtime.mkdir(parents=True,exist_ok=True)
        lease=(runtime/'.manager-wallet.lock').open('a+b')
        try:
            import msvcrt
            lease.seek(0,2)
            if not lease.tell(): lease.write(b'\0');lease.flush()
            lease.seek(0)
            msvcrt.locking(lease.fileno(),msvcrt.LK_NBLCK,1)
        except Exception:
            lease.close()
            raise ValueError('另一个 Manager 或奖励入口拥有此工作区') from None
        self.stop_event.clear(); self.error = ''; self.healthy = False
        self.restart_handoff.clear();self.recovering=False;self.reconnects=0
        ready = threading.Event()
        def run():
            connection = worker = None
            scope=None;delay=1
            try:
                from .database import connect
                from owner.rewards.sql_repository import RewardWalletRepository
                from owner.rewards.worker import WalletWorker
                from owner.rewards.wallet_binding import publish
                while not self.stop_event.is_set():
                    try:
                        connection=connect(ini,'DB StoreBilling')
                        worker=WalletWorker(runtime,RewardWalletRepository(connection))
                        if scope is not None and worker.scope!=scope:
                            raise ValueError('重连期间钱包范围发生变化，已中断')
                        publish(runtime,worker.scope);scope=worker.scope
                        self.recovering=False
                        while not self.stop_event.is_set():
                            self.healthy=worker.poll()
                            self.error='' if self.healthy else _describe_wallet_worker_error(worker.last_error)
                            ready.set()
                            if not self.healthy and re.search(r':(?:08[A-Z0-9]{3}|HYT0[01])(?:$|:)',worker.last_error):
                                raise ConnectionError(worker.last_error)
                            if self.healthy:delay=1
                            if self.stop_event.wait(1):break
                    except Exception as error:
                        self.healthy=False;self.recovering=True
                        code=re.search(r'\b(?:08[A-Z0-9]{3}|HYT0[01]|28000|42[0-9A-Z]{3})\b',str(error))
                        self.error=_describe_wallet_reconnect_error(error, code.group(0) if code else '')
                        ready.set();self.reconnects+=1
                    finally:
                        if connection:
                            try:connection.close()
                            except Exception:pass
                            connection=None
                    if self.stop_event.is_set():break
                    if self.stop_event.wait(delay):break
                    delay=min(delay*2,15)
            finally:
                was_healthy=self.healthy
                self.healthy = False
                self.recovering=False;ready.set()
                try:
                    if worker and not (self.restart_handoff.is_set() and was_healthy):
                        worker.last_error = 'wallet_worker_stopped'
                        worker.heartbeat(False)
                finally:
                    lease.close()
        self.thread = threading.Thread(target=run, name='sdgo-wallet', daemon=True)
        self.thread.start(); ready.wait(20)
        return self.state()

    def stop(self):
        self.stop_event.set()
        if self.thread: self.thread.join(timeout=20)
        return self.state()
