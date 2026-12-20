"""Owner controls for routing native quest submissions to gift mail."""
from pathlib import Path
import re
import struct
import sys

from . import storage
from .database import connect
from .providers import Provider

DISPLAY_TAG = 0x5A000000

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
        supported = bool(active == 1 and kind == 1 and item and 0 < item <= 9999999 and item != 1070001 and label is not None
                         and amount and amount > 0 and count and count > 0 and repeat is not None)
        rows[uid] = dict(id=uid, name=str(title or "").strip(), category=item, amount=amount,
                         count=count, repeat=repeat, supported=supported,
                         reward=str(label or "").strip(), ref=ref, enabled=False,
                         product=DISPLAY_TAG + item if supported else 0, mismatch=False, issued=0)
    if installed:
        cur.execute("""SELECT QuestID,CategoryID,Amount,RequiredCount,RepeatKind,ProductID
                       FROM dbo.sdgo_QuestGiftRoute""")
        for uid, item, amount, count, repeat, product in cur.fetchall():
            row = rows.setdefault(uid, dict(id=uid, name="任务已移除", category=item, amount=amount,
                                  count=count, repeat=repeat, supported=False, reward="", ref=None, issued=0))
            stale = not row["supported"] or (row["category"],row["amount"],row["count"],row["repeat"]) != (
                item,amount,count,repeat)
            row.update(enabled=True, product=product, mismatch=stale or product != DISPLAY_TAG + item)
        cur.execute("SELECT QuestID,COUNT_BIG(*) FROM dbo.sdgo_QuestGiftReceipt GROUP BY QuestID")
        for uid, number in cur.fetchall():
            if uid in rows:
                rows[uid]["issued"] = int(number)
    return list(rows.values())


def paired_quests(client):
    """Use the installed primary and preset data. Never modify either catalog."""
    if not client:
        return {}
    from owner.units.compiler import CATALOG_PAYLOAD_LIMIT
    from owner.units.indexes import catalog_records
    from owner.units.unit_quests import decode, server_definition

    module = Path(client) / "sdgo/mods/unit_catalog"
    records = {}
    for file in (module / "catalog.bin", module / "presets/catalog.bin"):
        if not file.is_file():
            continue
        if file.stat().st_size > CATALOG_PAYLOAD_LIMIT + 32:
            raise ValueError("配套机体目录过大")
        data = catalog_records(file.read_bytes())
        if records.keys() & data.keys():
            raise ValueError("配套主目录和预设有重复编号，已停止导入")
        records.update(data)
    if not records:
        raise ValueError("配套客户端没有已安装的机体目录，请检查位置或留空")
    result = {}
    for uid, (kind, raw) in records.items():
        if kind != 51:
            continue
        quest = decode(raw)
        item = records.get(quest["category"])
        if not item or item[0] != 34:
            raise ValueError(f"任务 {uid} 的机体物品未配套登记")
        unit = struct.unpack_from("<I", item[1], 105)[0]
        if unit not in records or records[unit][0] != 2:
            raise ValueError(f"任务 {uid} 的机体记录不在配套目录中")
        title = records[unit][1][5:105].decode("utf-16-le").split(chr(0))[0].strip()
        result[uid] = dict(definition=server_definition(raw), unit=unit, title=title,
                           goal=quest["goal"], description=quest["description"])
    return result


def _pair_status(cur, rows, paired):
    by_id = {entry["id"]: entry for entry in rows}
    for uid, source in paired.items():
        definition = source["definition"]
        # All column names come from server_definition, never from an HTTP request.
        columns = ",".join("[" + k + "]" for k in definition)
        cur.execute("SELECT " + columns + " FROM dbo.tbl_QuestInfo WHERE QuestID=?", uid)
        existing = cur.fetchone()
        category = definition["Reward"]
        cur.execute("""SELECT COUNT(*) FROM dbo.tbl_ItemCategory i
                     JOIN dbo.tbl_Units u ON u.UnitNumber=i.RefIndex
                     WHERE i.CatalogueID=? AND i.RefIndex=?""", category, source["unit"])
        ready = cur.fetchone()[0] == 1
        if existing:
            state = "matched" if ready and tuple(existing) == tuple(definition.values()) else "conflict"
            row = by_id[uid]
            if state == "conflict":
                row.update(supported=False, mismatch=True)
        else:
            cur.execute("""SELECT CASE WHEN EXISTS(SELECT 1 FROM dbo.tbl_UserQuestList WHERE QuestID=?)
                         OR EXISTS(SELECT 1 FROM dbo.tblg_UserQuestRewardLog WHERE QuestID=?)
                         THEN 1 ELSE 0 END""", uid, uid)
            history = cur.fetchone()[0]
            state = "missing" if ready and not history and uid not in by_id else "conflict"
            row = by_id.get(uid)
            if row is None:
                row = dict(id=uid, name=definition["Name"], category=category, amount=1,
                           ref=source["unit"], count=definition["NeedCount"], repeat=0, reward="",
                           enabled=False, issued=0, supported=False, product=DISPLAY_TAG + category, mismatch=False)
                rows.append(row)
        row.update(pair=state, goal=source["goal"], description=source["description"])
        if state != "conflict":
            row["reward"] = source["title"] or row["reward"]


def register_quest(cur, rows, paired, uid):
    if type(uid) is not int or uid not in paired or not any(
            row["id"] == uid and row.get("pair") == "missing" for row in rows):
        raise ValueError("仅能登记已配套且未被占用的任务，不能替换现有任务")
    definition = paired[uid]["definition"]
    columns = ",".join("[" + k + "]" for k in definition)
    cur.execute("INSERT dbo.tbl_QuestInfo (" + columns + ") VALUES (" +
                ",".join("?" for _ in definition) + ")", *definition.values())


def inspect(cur, member, paired=None):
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
    if paired:
        _pair_status(cur, entries, paired)
    # Sending another gift must not invalidate an unrelated settings edit.
    snapshot = [{k:v for k,v in row.items() if k != 'issued'} for row in entries]
    revision = storage.revision(storage.json_bytes([member,bool(actual),snapshot,paired or {}]))
    return {"installed":bool(actual), "quests":entries, "revision":revision}


def configure_route(cur, rows, body):
    uid, enabled = body.get("quest"), body.get("enabled")
    if type(uid) is not int or uid <= 0 or type(enabled) is not bool:
        raise ValueError("请选择有效的任务和领取方式")
    row = next((r for r in rows if r["id"] == uid), None)
    if row is None:
        raise ValueError("任务不存在")
    if set(body) - {"revision", "quest", "enabled"}:
        raise ValueError("奖励和展示资料均来自配套任务，不能另行指定")
    if not enabled:
        cur.execute("DELETE FROM dbo.sdgo_QuestGiftRoute WHERE QuestID=?", uid)
        return
    if not row["supported"]:
        raise ValueError("仅支持已启用且有原生物品奖励的任务")
    product = DISPLAY_TAG + row["category"]
    cur.execute("""UPDATE dbo.sdgo_QuestGiftRoute SET CategoryID=?,Amount=?,RequiredCount=?,
                   RepeatKind=?,ProductID=?,UpdatedUTC=SYSUTCDATETIME() WHERE QuestID=?;
                   IF @@ROWCOUNT=0 INSERT dbo.sdgo_QuestGiftRoute
                   (CategoryID,Amount,RequiredCount,RepeatKind,ProductID,QuestID)
                   VALUES(?,?,?,?,?,?)""", *(tuple(row[k] for k in ("category","amount","count","repeat"))+(product,uid))*2)


class QuestGifts(Provider):
    id, title = "quest_gifts", "任务领取"
    fields = {"server_ini":"WorldServer.ini（含游戏库和会员库连接）",
              "client":"配套客户端目录（可选，用于登记新增机体任务）"}

    def request(self, method, path, body, headers):
        if (method,path) not in (("GET","/api/status"), ("POST","/api/install"), ("POST","/api/register"), ("POST","/api/route")):
            raise ValueError("未知任务领取操作")
        ini = self.config.get("server_ini")
        if not ini:
            raise ValueError("请先选择 WorldServer.ini")
        member = member_database(ini)
        paired = paired_quests(self.config.get("client"))
        cn = connect(ini, "DB Game")
        try:
            cur = cn.cursor()
            if method == "POST":
                cur.execute("SET TRANSACTION ISOLATION LEVEL SERIALIZABLE")
            result = inspect(cur, member, paired)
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
                if path == "/api/register":
                    register_quest(cur, result["quests"], paired, body.get("quest"))
                else:
                    configure_route(cur, result["quests"], body)
            current = inspect(cur, member, paired)
            if not current["installed"]:
                raise ValueError("没有读回安装结果")
            if path == "/api/register" and not any(
                    q["id"] == body["quest"] and q.get("pair") == "matched" for q in current["quests"]):
                raise ValueError("新任务定义读回与客户端不符，已取消登记")
            cn.commit()
            return current
        except Exception:
            cn.rollback()
            raise
        finally:
            cn.close()
