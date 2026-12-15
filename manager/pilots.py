"""Owner panel and service helpers for the reusable pilot equipment system."""
from __future__ import annotations

from pathlib import Path
import re
import sys
from urllib.parse import parse_qs, urlsplit

from .database import connect
from .providers import Provider
from . import storage

_CONTEXT_HEX = "0x5344474F50494C4F544F5031"
_REQUIRED_TABLES = (
    "sdgo_mod_pilot_Catalog",
    "sdgo_mod_pilot_Ownership",
    "sdgo_mod_pilot_Assignment",
    "sdgo_mod_pilot_Receipt",
)
_REQUIRED_TRIGGERS = (
    "sdgo_mod_PilotKeepEquipped",
    "sdgo_mod_PilotDetachOnUnitDelete",
    "sdgo_mod_PilotDetachOnUnitTransfer",
)


def _ident(name: str) -> str:
    if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]{0,127}", name):
        raise ValueError("数据库标识符无效")
    return "[" + name + "]"


def _schema_path() -> Path:
    here = Path(__file__).resolve()
    candidates = []
    if getattr(sys, "_MEIPASS", None):
        candidates.append(Path(sys._MEIPASS) / "mods/pilot_equipment_server/pilot_schema.sql")
    candidates.append(here.parent.parent / "mods/pilot_equipment_server/pilot_schema.sql")
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    raise FileNotFoundError("未找到 pilot_schema.sql")


def load_schema_sql() -> str:
    return _schema_path().read_text(encoding="ascii")


def _member_db_name(ini: str) -> str | None:
    try:
        parser = storage.ini_values(Path(ini).read_bytes())
    except OSError:
        return None
    for sec in parser.sections():
        if sec.replace(" ", "").casefold() == "dbmember":
            name = parser[sec].get("DBName", "").strip()
            if name and re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]{0,127}", name):
                return name
    return None


def validate_catalog_entry(body: dict) -> dict:
    try:
        pilot_id = int(body["pilot_id"])
        native_skill_id = int(body["native_skill_id"])
        cutin_style = int(body.get("cutin_style", 0))
    except (KeyError, TypeError, ValueError) as error:
        raise ValueError("机师编号、原生技能编号与样式必须为整数") from error
    if pilot_id <= 0 or pilot_id > 2_147_483_647:
        raise ValueError("机师编号必须为正整数")
    if native_skill_id <= 0 or native_skill_id > 2_147_483_647:
        raise ValueError("原生技能编号必须为正整数")
    if not 0 <= cutin_style <= 255:
        raise ValueError("切入样式必须在 0 到 255 之间")

    name = str(body.get("name", "")).strip()
    if not name or len(name) > 40:
        raise ValueError("机师名称不能为空且不能超过 40 个字")
    voice = str(body.get("awaken_voice_path", "")).strip()
    cutin = str(body.get("cutin_texture_path", "")).strip()
    for label, path_val, required_ext in (
        ("觉醒语音路径", voice, ".wav"),
        ("切入贴图路径", cutin, ".txr"),
    ):
        if not path_val:
            continue
        if len(path_val) > 48:
            raise ValueError(f"{label}不能超过 48 个字符")
        if any(ord(ch) < 0x20 or ord(ch) > 0x7E for ch in path_val):
            raise ValueError(f"{label}仅支持 ASCII 相对路径")
        if path_val.startswith(("/", "\\")) or ":" in path_val or ".." in path_val:
            raise ValueError(f"{label}必须为客户端内安全相对路径")
        if not path_val.lower().endswith(required_ext):
            raise ValueError(f"{label}必须为 {required_ext} 文件")
    enabled = bool(body.get("enabled", True))
    return {
        "pilot_id": pilot_id,
        "name": name,
        "native_skill_id": native_skill_id,
        "awaken_voice_path": voice,
        "cutin_texture_path": cutin,
        "cutin_style": cutin_style,
        "enabled": enabled,
    }


def inspect_status(conn) -> dict:
    cur = conn.cursor()
    missing: list[str] = []
    for table in _REQUIRED_TABLES:
        cur.execute("SELECT OBJECT_ID(?, 'U')", f"dbo.{table}")
        if not cur.fetchone()[0]:
            missing.append(table)
    for trigger in _REQUIRED_TRIGGERS:
        cur.execute("SELECT OBJECT_ID(?, 'TR')", f"dbo.{trigger}")
        if not cur.fetchone()[0]:
            missing.append(trigger)

    installed = len(missing) == 0
    catalog: list[dict] = []
    ownership_count = 0
    assignment_count = 0
    if "sdgo_mod_pilot_Catalog" not in missing:
        cur.execute(
            """
            SELECT c.PilotId, c.Name, c.NativeSkillId, c.AwakenVoicePath, c.CutinTexturePath,
                   c.CutinStyle, c.Enabled,
                   (SELECT COUNT(*) FROM dbo.sdgo_mod_pilot_Ownership o WHERE o.PilotId = c.PilotId) AS OwnerCnt,
                   (SELECT COUNT(*) FROM dbo.sdgo_mod_pilot_Assignment a WHERE a.PilotId = c.PilotId) AS AssignCnt
            FROM dbo.sdgo_mod_pilot_Catalog c
            ORDER BY c.PilotId ASC
            """
        )
        for row in cur.fetchall():
            catalog.append({
                "pilot_id": int(row[0]),
                "name": str(row[1]),
                "native_skill_id": int(row[2]),
                "awaken_voice_path": str(row[3] or ""),
                "cutin_texture_path": str(row[4] or ""),
                "cutin_style": int(row[5]),
                "enabled": bool(row[6]),
                "owner_count": int(row[7] or 0),
                "assigned_count": int(row[8] or 0),
            })
    if "sdgo_mod_pilot_Ownership" not in missing:
        cur.execute("SELECT COUNT(*) FROM dbo.sdgo_mod_pilot_Ownership")
        ownership_count = int(cur.fetchone()[0] or 0)
    if "sdgo_mod_pilot_Assignment" not in missing:
        cur.execute("SELECT COUNT(*) FROM dbo.sdgo_mod_pilot_Assignment")
        assignment_count = int(cur.fetchone()[0] or 0)

    return {
        "installed": installed,
        "missing_objects": missing,
        "catalog": catalog,
        "ownership_count": ownership_count,
        "assignment_count": assignment_count,
    }


def install_schema(conn) -> dict:
    sql = load_schema_sql()
    cur = conn.cursor()
    cur.execute(sql)
    conn.commit()
    return inspect_status(conn)


def upsert_catalog(conn, entry: dict) -> dict:
    cur = conn.cursor()
    cur.execute("SELECT NativeSkillId FROM dbo.sdgo_mod_pilot_Catalog WHERE PilotId = ?", entry["pilot_id"])
    row = cur.fetchone()
    exists = row is not None
    try:
        if exists:
            prev_skill_id = int(row[0])
            cur.execute(
                """
                UPDATE dbo.sdgo_mod_pilot_Catalog
                SET Name = ?, NativeSkillId = ?, AwakenVoicePath = ?, CutinTexturePath = ?,
                    CutinStyle = ?, Enabled = ?, UpdatedAt = SYSUTCDATETIME()
                WHERE PilotId = ?
                """,
                entry["name"],
                entry["native_skill_id"],
                entry["awaken_voice_path"],
                entry["cutin_texture_path"],
                entry["cutin_style"],
                1 if entry["enabled"] else 0,
                entry["pilot_id"],
            )
            if not entry["enabled"]:
                cur.execute(f"SET CONTEXT_INFO {_CONTEXT_HEX}")
                cur.execute(
                    """
                    UPDATE u SET SkillPartID = 0
                    FROM dbo.tbl_UserUnits u
                    JOIN dbo.sdgo_mod_pilot_Assignment a ON a.UserUnitNumber = u.UserUnitNumber
                    WHERE a.PilotId = ?
                    """,
                    entry["pilot_id"],
                )
                cur.execute("DELETE FROM dbo.sdgo_mod_pilot_Assignment WHERE PilotId = ?", entry["pilot_id"])
                cur.execute("SET CONTEXT_INFO 0x00")
            elif prev_skill_id != entry["native_skill_id"]:
                cur.execute(f"SET CONTEXT_INFO {_CONTEXT_HEX}")
                cur.execute(
                    """
                    UPDATE u SET SkillPartID = ?
                    FROM dbo.tbl_UserUnits u
                    JOIN dbo.sdgo_mod_pilot_Assignment a ON a.UserUnitNumber = u.UserUnitNumber
                    WHERE a.PilotId = ?
                    """,
                    entry["native_skill_id"],
                    entry["pilot_id"],
                )
                cur.execute("SET CONTEXT_INFO 0x00")
        else:
            cur.execute(
                """
                INSERT dbo.sdgo_mod_pilot_Catalog(
                    PilotId, Name, NativeSkillId, AwakenVoicePath, CutinTexturePath, CutinStyle, Enabled
                ) VALUES (?, ?, ?, ?, ?, ?, ?)
                """,
                entry["pilot_id"],
                entry["name"],
                entry["native_skill_id"],
                entry["awaken_voice_path"],
                entry["cutin_texture_path"],
                entry["cutin_style"],
                1 if entry["enabled"] else 0,
            )
        conn.commit()
    except Exception:
        try:
            cur.execute("SET CONTEXT_INFO 0x00")
        except Exception:
            pass
        conn.rollback()
        raise
    return inspect_status(conn)


def delete_catalog(conn, pilot_id: int, *, force: bool = False) -> dict:
    if pilot_id <= 0:
        raise ValueError("机师编号必须为正整数")
    cur = conn.cursor()
    cur.execute("SELECT COUNT(*) FROM dbo.sdgo_mod_pilot_Assignment WITH(UPDLOCK, HOLDLOCK) WHERE PilotId = ?", pilot_id)
    assigned = int(cur.fetchone()[0] or 0)
    if assigned > 0 and not force:
        raise ValueError("该机师仍有玩家机体正在装备中，请先解除装配或使用强制删除")

    try:
        if assigned > 0:
            cur.execute(f"SET CONTEXT_INFO {_CONTEXT_HEX}")
            cur.execute(
                """
                UPDATE u SET SkillPartID = 0
                FROM dbo.tbl_UserUnits u
                JOIN dbo.sdgo_mod_pilot_Assignment a ON a.UserUnitNumber = u.UserUnitNumber
                WHERE a.PilotId = ?
                """,
                pilot_id,
            )
            cur.execute("DELETE FROM dbo.sdgo_mod_pilot_Assignment WHERE PilotId = ?", pilot_id)
            cur.execute("SET CONTEXT_INFO 0x00")
        cur.execute("DELETE FROM dbo.sdgo_mod_pilot_Ownership WHERE PilotId = ?", pilot_id)
        cur.execute("DELETE FROM dbo.sdgo_mod_pilot_Catalog WHERE PilotId = ?", pilot_id)
        conn.commit()
    except Exception:
        try:
            cur.execute("SET CONTEXT_INFO 0x00")
        except Exception:
            pass
        conn.rollback()
        raise
    return inspect_status(conn)


def list_accounts(conn, query: str = "", *, member_db: str | None = None) -> list[dict]:
    cur = conn.cursor()
    q = (query or "").strip()
    if member_db:
        member_join = f"LEFT JOIN {_ident(member_db)}.dbo.tbl_Account_Pilot P ON P.f_idx = U.AccountNumber"
        pilot_expr = "COALESCE(P.f_pilot, N'')"
    else:
        member_join = ""
        pilot_expr = "N''"

    if q and q.isdigit():
        cur.execute(
            f"""
            SELECT TOP 30 U.AccountNumber, {pilot_expr} AS PilotName
            FROM dbo.tbl_Users U
            {member_join}
            WHERE U.AccountNumber = ?
            ORDER BY U.AccountNumber ASC
            """,
            int(q),
        )
    elif q and member_db:
        like = f"%{q}%"
        cur.execute(
            f"""
            SELECT TOP 30 U.AccountNumber, {pilot_expr} AS PilotName
            FROM dbo.tbl_Users U
            {member_join}
            WHERE P.f_pilot LIKE ?
            ORDER BY U.AccountNumber ASC
            """,
            like,
        )
    else:
        cur.execute(
            f"""
            SELECT TOP 30 U.AccountNumber, {pilot_expr} AS PilotName
            FROM dbo.tbl_Users U
            {member_join}
            ORDER BY U.AccountNumber ASC
            """
        )

    users = cur.fetchall()
    if not users:
        return []

    account_ids = [int(r[0]) for r in users]
    placeholders = ",".join("?" for _ in account_ids)
    cur.execute(
        f"""
        SELECT o.AccountNumber, o.PilotId, c.Name,
               a.UserUnitNumber, u.UnitNumber
        FROM dbo.sdgo_mod_pilot_Ownership o
        JOIN dbo.sdgo_mod_pilot_Catalog c ON c.PilotId = o.PilotId
        LEFT JOIN dbo.sdgo_mod_pilot_Assignment a
          ON a.AccountNumber = o.AccountNumber AND a.PilotId = o.PilotId
        LEFT JOIN dbo.tbl_UserUnits u ON u.UserUnitNumber = a.UserUnitNumber
        WHERE o.AccountNumber IN ({placeholders})
        ORDER BY o.AccountNumber ASC, o.PilotId ASC
        """,
        *account_ids,
    )
    by_account: dict[int, list[dict]] = {aid: [] for aid in account_ids}
    for row in cur.fetchall():
        by_account[int(row[0])].append({
            "pilot_id": int(row[1]),
            "name": str(row[2]),
            "assigned_unit_uid": int(row[3]) if row[3] is not None else None,
            "assigned_unit_id": int(row[4]) if row[4] is not None else None,
        })

    return [
        {
            "account_number": int(r[0]),
            "pilot_name": str(r[1] or f"#{r[0]}"),
            "owned_pilots": by_account.get(int(r[0]), []),
        }
        for r in users
    ]


def grant_pilot(conn, account_number: int, pilot_id: int) -> None:
    if account_number <= 0 or pilot_id <= 0:
        raise ValueError("账号与机师编号必须为正整数")
    cur = conn.cursor()
    cur.execute("SELECT 1 FROM dbo.tbl_Users WHERE AccountNumber = ?", account_number)
    if cur.fetchone() is None:
        raise ValueError(f"账号 #{account_number} 不存在")
    cur.execute("SELECT 1 FROM dbo.sdgo_mod_pilot_Catalog WHERE PilotId = ?", pilot_id)
    if cur.fetchone() is None:
        raise ValueError(f"机师 #{pilot_id} 未在目录中登记")
    cur.execute(
        "SELECT 1 FROM dbo.sdgo_mod_pilot_Ownership WHERE AccountNumber = ? AND PilotId = ?",
        account_number,
        pilot_id,
    )
    if cur.fetchone() is None:
        cur.execute(
            "INSERT dbo.sdgo_mod_pilot_Ownership(AccountNumber, PilotId) VALUES (?, ?)",
            account_number,
            pilot_id,
        )
        conn.commit()


def revoke_pilot(conn, account_number: int, pilot_id: int) -> None:
    if account_number <= 0 or pilot_id <= 0:
        raise ValueError("账号与机师编号必须为正整数")
    cur = conn.cursor()
    try:
        cur.execute(f"SET CONTEXT_INFO {_CONTEXT_HEX}")
        cur.execute(
            """
            UPDATE u SET SkillPartID = 0
            FROM dbo.tbl_UserUnits u
            JOIN dbo.sdgo_mod_pilot_Assignment a ON a.UserUnitNumber = u.UserUnitNumber
            WHERE a.AccountNumber = ? AND a.PilotId = ?
            """,
            account_number,
            pilot_id,
        )
        cur.execute(
            "DELETE FROM dbo.sdgo_mod_pilot_Assignment WHERE AccountNumber = ? AND PilotId = ?",
            account_number,
            pilot_id,
        )
        cur.execute("SET CONTEXT_INFO 0x00")
        cur.execute(
            "DELETE FROM dbo.sdgo_mod_pilot_Ownership WHERE AccountNumber = ? AND PilotId = ?",
            account_number,
            pilot_id,
        )
        conn.commit()
    except Exception:
        try:
            cur.execute("SET CONTEXT_INFO 0x00")
        except Exception:
            pass
        conn.rollback()
        raise


class Pilots(Provider):
    id, title = "pilots", "机师装备管理"
    fields = {"server_ini": "包含 [DB Game] 的原生服务端配置文件（WorldServer.ini）"}

    def revision(self):
        return storage.revision(storage.json_bytes(self.config))

    def _connect(self):
        ini = self.config.get("server_ini")
        if not ini:
            raise ValueError("请先在上方填写并保存原生服务器 INI 路径")
        return ini, connect(ini, "DB Game")

    def request(self, method, path, body, headers):
        parsed = urlsplit(path)
        route = parsed.path
        params = parse_qs(parsed.query)
        rev = self.revision()

        if method == "GET" and route == "/api/status":
            ini = self.config.get("server_ini")
            if not ini:
                return {"configured": False, "installed": False, "catalog": [], "revision": rev}
            conn = connect(ini, "DB Game")
            try:
                return {"configured": True, **inspect_status(conn), "revision": rev}
            finally:
                conn.close()

        if method == "POST" and route == "/api/install-schema":
            if body.get("revision") != rev:
                raise storage.Conflict("机师管理配置已变更，请刷新后重试")
            _, conn = self._connect()
            try:
                return {"configured": True, **install_schema(conn), "revision": rev}
            finally:
                conn.close()

        if method == "POST" and route == "/api/catalog/save":
            if body.get("revision") != rev:
                raise storage.Conflict("机师管理配置已变更，请刷新后重试")
            entry = validate_catalog_entry(body)
            _, conn = self._connect()
            try:
                return {"configured": True, **upsert_catalog(conn, entry), "revision": rev}
            finally:
                conn.close()

        if method == "POST" and route == "/api/catalog/delete":
            if body.get("revision") != rev:
                raise storage.Conflict("机师管理配置已变更，请刷新后重试")
            pilot_id = int(body["pilot_id"])
            force = bool(body.get("force", False))
            _, conn = self._connect()
            try:
                return {"configured": True, **delete_catalog(conn, pilot_id, force=force), "revision": rev}
            finally:
                conn.close()

        if method == "GET" and route == "/api/accounts":
            query = params.get("q", [""])[0]
            ini, conn = self._connect()
            try:
                accounts = list_accounts(conn, query, member_db=_member_db_name(ini))
                return {"accounts": accounts, "revision": rev}
            finally:
                conn.close()

        if method == "POST" and route == "/api/grant":
            if body.get("revision") != rev:
                raise storage.Conflict("机师管理配置已变更，请刷新后重试")
            _, conn = self._connect()
            try:
                grant_pilot(conn, int(body["account_number"]), int(body["pilot_id"]))
                return {"ok": True, "revision": rev}
            finally:
                conn.close()

        if method == "POST" and route == "/api/revoke":
            if body.get("revision") != rev:
                raise storage.Conflict("机师管理配置已变更，请刷新后重试")
            _, conn = self._connect()
            try:
                revoke_pilot(conn, int(body["account_number"]), int(body["pilot_id"]))
                return {"ok": True, "revision": rev}
            finally:
                conn.close()

        raise ValueError("未知的机师管理接口")
