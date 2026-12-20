"""Owner controls for routing native quest submissions to gift mail."""
from pathlib import Path
import re
import sys

from . import storage
from .database import connect
from .providers import Provider

OBJECTS = ("sdgo_QuestGiftRoute", "sdgo_QuestGiftReceipt",
           "sdgo_QuestGiftCheck", "sdgo_QuestGiftGive")


def member_database(ini):
    settings = storage.ini_values(Path(ini).read_bytes())
    game, member = settings["DB Game"], settings["DB Member"]
    name = member["DBName"].strip()
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]{0,127}", name):
        raise ValueError("会员数据库名无效")
    if game["DBServerName"].strip().casefold() != member["DBServerName"].strip().casefold():
        raise ValueError("任务库和邮件库需要在同一 SQL 实例上")
    return name


def scripts(member):
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]{0,127}", member):
        raise ValueError("会员数据库名无效")
    folder = Path(getattr(sys, "_MEIPASS", Path(__file__).resolve().parents[1]))
    raw = (folder / "mods/quest_gifts_server/quest_gifts.sql").read_text(encoding="utf-8-sig")
    return [sql.replace("__MEMBER_DB__", "["+member+"]")
            for sql in re.split(r"(?im)^\s*GO\s*$", raw) if sql.strip()]


def _catalog(cur, installed):
    cur.execute("""SELECT q.QuestID,q.Name,q.Reward,q.RewardCount,q.NeedCount,q.[Repeat],
                   q.Activation,q.RewardType,i.Name,i.RefIndex
                   FROM dbo.tbl_QuestInfo q LEFT JOIN dbo.tbl_ItemCategory i ON i.CatalogueID=q.Reward
                   ORDER BY q.QuestID""")
    rows = {}
    for uid, title, item, amount, count, repeat, active, kind, label, ref in cur.fetchall():
        supported = bool(active == 1 and kind == 1 and item and item != 1070001 and label is not None
                         and amount and amount > 0 and count and count > 0 and repeat is not None)
        rows[uid] = dict(id=uid, name=str(title or "").strip(), category=item, amount=amount,
                         count=count, repeat=repeat, supported=supported,
                         reward=str(label or "").strip(), ref=ref, enabled=False,
                         product=item, mismatch=False, issued=0)
    if installed:
        cur.execute("""SELECT QuestID,CategoryID,Amount,RequiredCount,RepeatKind,ProductID
                       FROM dbo.sdgo_QuestGiftRoute""")
        for uid, item, amount, count, repeat, product in cur.fetchall():
            row = rows.setdefault(uid, dict(id=uid, name="任务已移除", category=item, amount=amount,
                                  count=count, repeat=repeat, supported=False, reward="", ref=None, issued=0))
            stale = not row["supported"] or (row["category"],row["amount"],row["count"],row["repeat"]) != (
                item,amount,count,repeat)
            row.update(enabled=True, product=product, mismatch=stale)
        cur.execute("SELECT QuestID,COUNT_BIG(*) FROM dbo.sdgo_QuestGiftReceipt GROUP BY QuestID")
        for uid, number in cur.fetchall():
            if uid in rows:
                rows[uid]["issued"] = int(number)
    return list(rows.values())


def inspect(cur, member):
    cur.execute("SELECT name,type FROM sys.objects WHERE schema_id=SCHEMA_ID('dbo') AND name IN (?,?,?,?)",
                *OBJECTS)
    actual = {k: t.strip() for k, t in cur.fetchall()}
    if actual and actual != dict(zip(OBJECTS, ("U","U","P","P"))):
        raise ValueError("任务领取组件不完整或对象名冲突，未写入任何配置")
    for target, n in (("dbo.sp_GiveQuestReward",9), ("dbo.sp_CheckQuestRewardPossible",3),
                      ("dbo.sp_CreateUserGiftItem",16), ("dbo.sp_ApplyUserGift",None),
                      (f"[{member}].dbo.sp_SendMsgGame",18)):
        prefix = f"[{member}]." if target.startswith("[") else ""
        cur.execute(f"SELECT COUNT(*) FROM {prefix}sys.parameters WHERE object_id=OBJECT_ID(?, 'P')", target)
        count = cur.fetchone()[0]
        if not count or (n and count != n):
            raise ValueError("当前服务器缺少兼容的原生任务或礼物邮件过程")
    if actual:
        for index, name in enumerate(OBJECTS[2:], 1):
            cur.execute("SELECT OBJECT_DEFINITION(OBJECT_ID(?))", "dbo."+name)
            text = cur.fetchone()[0] or ""
            # SQL Server persists ALTER PROCEDURE as CREATE PROCEDURE.
            actual_sql = text.strip().replace("\r\n", "\n")
            if actual_sql.startswith("CREATE PROCEDURE "):
                actual_sql = "ALTER PROCEDURE " + actual_sql[len("CREATE PROCEDURE "):]
            if actual_sql != scripts(member)[index].strip():
                raise ValueError("已安装的任务领取过程与当前版本不同，保留现有内容")
    entries = _catalog(cur, bool(actual))
    # Sending another gift must not invalidate an unrelated settings edit.
    snapshot = [{k:v for k,v in row.items() if k != 'issued'} for row in entries]
    revision = storage.revision(storage.json_bytes([member,bool(actual),snapshot]))
    return {"installed":bool(actual), "quests":entries, "revision":revision}


def configure_route(cur, rows, body):
    uid, enabled = body.get("quest"), body.get("enabled")
    if type(uid) is not int or uid <= 0 or type(enabled) is not bool:
        raise ValueError("请选择有效的任务和领取方式")
    row = next((r for r in rows if r["id"] == uid), None)
    if row is None:
        raise ValueError("任务不存在")
    if not enabled:
        cur.execute("DELETE FROM dbo.sdgo_QuestGiftRoute WHERE QuestID=?", uid)
        return
    if not row["supported"]:
        raise ValueError("仅支持已启用且有原生物品奖励的任务")
    product = body.get("product", row["category"])
    if type(product) is not int or not 1 <= product <= 2147483647:
        raise ValueError("礼物展示编号无效")
    cur.execute("""UPDATE dbo.sdgo_QuestGiftRoute SET CategoryID=?,Amount=?,RequiredCount=?,
                   RepeatKind=?,ProductID=?,UpdatedUTC=SYSUTCDATETIME() WHERE QuestID=?;
                   IF @@ROWCOUNT=0 INSERT dbo.sdgo_QuestGiftRoute
                   (CategoryID,Amount,RequiredCount,RepeatKind,ProductID,QuestID)
                   VALUES(?,?,?,?,?,?)""", *(tuple(row[k] for k in ("category","amount","count","repeat"))+(product,uid))*2)


class QuestGifts(Provider):
    id, title = "quest_gifts", "任务领取"
    fields = {"server_ini":"WorldServer.ini（含游戏库和会员库连接）"}

    def request(self, method, path, body, headers):
        if (method,path) not in (("GET","/api/status"), ("POST","/api/install"), ("POST","/api/route")):
            raise ValueError("未知任务领取操作")
        ini = self.config.get("server_ini")
        if not ini:
            raise ValueError("请先选择 WorldServer.ini")
        member = member_database(ini)
        cn = connect(ini, "DB Game")
        try:
            cur = cn.cursor()
            if method == "POST":
                cur.execute("SET TRANSACTION ISOLATION LEVEL SERIALIZABLE")
            result = inspect(cur, member)
            if method == "GET":
                return result
            if not isinstance(body,dict) or body.get("revision") != result["revision"]:
                raise storage.Conflict("任务定义已更新，请刷新后重试")
            if path == "/api/install":
                if not result["installed"]:
                    for sql in scripts(member):
                        cur.execute(sql)
            else:
                if not result["installed"]:
                    raise ValueError("请先安装任务领取组件")
                configure_route(cur, result["quests"], body)
            current = inspect(cur, member)
            if not current["installed"]:
                raise ValueError("没有读回安装结果")
            cn.commit()
            return current
        except Exception:
            cn.rollback()
            raise
        finally:
            cn.close()
