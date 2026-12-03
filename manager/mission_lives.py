"""Original mission life rules for a selected native Battle host."""
import re
from urllib.parse import urlsplit

from .providers import Provider


DIFFICULTIES = {1: "入门 (Very Easy)", 2: "简单 (Easy)", 3: "普通 (Normal)", 4: "困难 (Hard)", 5: "专家 (Expert)"}
MAX_LIVES = 99
MAX_RULE_TEXT = 2046


def mission_title(value):
    title = str(value).split("\x00", 1)[0].strip()
    if "?" not in title:
        return title
    code = re.search(r"\(([A-Z]+[0-9]+)\)$", title)
    return code.group(1) if code else ""


def rule_text(values, catalog):
    if not isinstance(values, list):
        raise ValueError("请提交任务生命次数列表")
    result = {}
    for row in values:
        if not isinstance(row, dict) or set(row) != {"mode_id", "lives"}:
            raise ValueError("任务生命次数记录缺少编号或数值")
        mode_id, lives = row["mode_id"], row["lives"]
        if type(mode_id) is not int or mode_id not in catalog or mode_id in result:
            raise ValueError("任务难度编号不存在、重复或不属于原任务")
        if type(lives) is not int or not 1 <= lives <= MAX_LIVES:
            raise ValueError("生命次数须为 1–99 的整数")
        result[mode_id] = lives
    text = ",".join(f"{id}:{lives}" for id, lives in sorted(result.items()))
    if len(text) > MAX_RULE_TEXT:
        raise ValueError("任务规则超过当前配置长度上限")
    return text


class MissionLives(Provider):
    id, title = "mission_lives", "原版任务生命次数"
    fields = {"server_ini": "本服 WorldServer.ini（只读取原版任务目录）"}

    def hosts(self):
        return [
            {"id": host["id"], "name": host["name"],
             "details": self.workspace.details(host["id"], self.id, internal=True)}
            for host in self.workspace.settings["hosts"]
            if host["role"] == "battle" and
            (self.workspace._mod_directory(host, self.id) / "mod.ini").is_file()
        ]

    def catalog(self):
        from .database import connect
        server_ini = self.config.get("server_ini")
        if not server_ini:
            raise ValueError("请选择本服 WorldServer.ini，读取可编辑的原版任务")
        db = connect(server_ini)
        try:
            cursor = db.cursor()
            has_ledger = cursor.execute(
                "SELECT OBJECT_ID(N'dbo.sdgo_MapImportRows',N'U')"
            ).fetchone()[0] is not None
            imported = set()
            if has_ledger:
                imported = {str(row[0]) for row in cursor.execute(
                    "SELECT RowKey FROM dbo.sdgo_MapImportRows WHERE TableName = N'tbl_MissionMode'"
                ).fetchall()}
            rows = cursor.execute(
                "SELECT GameModeID, ModeName, MissionGroupIndex, GameMap, DropConditionID, GameLife "
                "FROM dbo.tbl_MissionMode WHERE ModeType > 0 AND MissionGroupIndex > 0 AND GameLife > 0 "
                "ORDER BY MissionGroupIndex, GameMap, DropConditionID, GameModeID"
            ).fetchall()
        finally:
            db.close()
        return [
            {"mode_id": int(id), "title": mission_title(name),
             "group": int(group), "map": int(map_id), "stock_lives": int(lives),
             "difficulty": DIFFICULTIES.get(int(drop) - (1000000 + 1000 * int(group)), "")}
            for id, name, group, map_id, drop, lives in rows if str(id) not in imported
        ]

    def request(self, method, path, body, headers):
        path = urlsplit(path).path
        hosts = self.hosts()
        if method == "GET" and path == "/api/mission-lives":
            return {"hosts": hosts, "missions": self.catalog() if self.config.get("server_ini") else []}
        if method == "POST" and path == "/api/mission-lives/policy":
            if body.get("host") not in {host["id"] for host in hosts}:
                raise ValueError("请选择已安装任务生命次数 Mod 的 Battle 服务端")
            enabled = body.get("enabled")
            if type(enabled) is not bool:
                raise ValueError("启用状态无效")
            catalog = {row["mode_id"] for row in self.catalog()}
            rules = rule_text(body.get("rules"), catalog)
            return self.workspace.configure(
                body["host"], self.id, {"enabled": enabled, "rules": rules},
                body.get("revisions", {}), internal=True,
            )
        raise ValueError("任务生命次数操作未登记")
