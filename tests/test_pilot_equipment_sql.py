"""Offline validation and optional live SQL Server checks for F05 pilot equipment."""
from __future__ import annotations

import os
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parent.parent
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from manager.pilots import (
    delete_catalog,
    grant_pilot,
    inspect_status,
    install_schema,
    list_accounts,
    load_schema_sql,
    revoke_pilot,
    upsert_catalog,
    validate_catalog_entry,
)


class PilotEquipmentOfflineTests(unittest.TestCase):
    def test_schema_is_pure_ascii_without_go_or_session_context(self):
        sql = load_schema_sql()
        sql.encode("ascii")
        self.assertNotIn("\nGO\n", sql.upper())
        self.assertNotIn("SESSION_CONTEXT", sql.upper())
        for expected in (
            "dbo.sdgo_mod_pilot_Catalog",
            "dbo.sdgo_mod_pilot_Ownership",
            "dbo.sdgo_mod_pilot_Assignment",
            "dbo.sdgo_mod_pilot_Receipt",
            "dbo.sdgo_mod_PilotKeepEquipped",
            "dbo.sdgo_mod_PilotDetachOnUnitDelete",
            "dbo.sdgo_mod_PilotDetachOnUnitTransfer",
            "PRIMARY KEY (AccountNumber, Token)",
            "0x5344474F50494C4F544F5031",
        ):
            self.assertIn(expected, sql)

    def test_catalog_entry_validation(self):
        good = validate_catalog_entry({
            "pilot_id": 1,
            "name": "测试机师",
            "native_skill_id": 12345,
            "awaken_voice_path": "sound\\test.wav",
            "cutin_texture_path": "txrs\\test.txr",
            "cutin_style": 2,
            "enabled": True,
        })
        self.assertEqual(good["pilot_id"], 1)
        self.assertEqual(good["native_skill_id"], 12345)
        for bad in (
            {"pilot_id": 0, "name": "x", "native_skill_id": 1},
            {"pilot_id": 1, "name": "", "native_skill_id": 1},
            {"pilot_id": 1, "name": "x", "native_skill_id": 0},
            {"pilot_id": 1, "name": "x", "native_skill_id": 1, "cutin_style": 300},
            {"pilot_id": 1, "name": "x", "native_skill_id": 1, "awaken_voice_path": "../evil.wav"},
            {"pilot_id": 1, "name": "x", "native_skill_id": 1, "awaken_voice_path": "C:\\evil.wav"},
            {"pilot_id": 1, "name": "x", "native_skill_id": 1, "awaken_voice_path": "sound\\bad.dll"},
            {"pilot_id": 1, "name": "x", "native_skill_id": 1, "awaken_voice_path": "a" * 49 + ".wav"},
            {"pilot_id": 1, "name": "x", "native_skill_id": 1, "cutin_texture_path": "\\\\host\\c.txr"},
            {"pilot_id": 1, "name": "x", "native_skill_id": 1, "cutin_texture_path": "txrs\\bad.exe"},
        ):
            with self.assertRaises(ValueError):
                validate_catalog_entry(bad)


def run_live_sql_suite(ini_path: str) -> None:
    import pyodbc
    from manager.database import connection_string as mgr_cs

    if not ini_path:
        raise ValueError("Provide --server-ini <path> or SDGO_LIVE_SQL_INI")
    conn_str = mgr_cs(ini_path, "DB Game")

    db_name = f"sdgo_pilot_fixture_{os.getpid()}"
    master = pyodbc.connect(conn_str, autocommit=True)
    mcur = master.cursor()
    mcur.execute(f"IF DB_ID(N'{db_name}') IS NOT NULL BEGIN ALTER DATABASE [{db_name}] SET SINGLE_USER WITH ROLLBACK IMMEDIATE; DROP DATABASE [{db_name}]; END")
    mcur.execute(f"CREATE DATABASE [{db_name}]")
    master.close()

    # Point connection string at our disposable database
    parts = [p for p in conn_str.split(";") if p and not p.upper().startswith("DATABASE=")]
    parts.append(f"DATABASE={db_name}")
    db_conn = pyodbc.connect(";".join(parts) + ";", autocommit=False)
    try:
        cur = db_conn.cursor()
        cur.execute(
            """
            CREATE TABLE dbo.tbl_Users(
                AccountNumber int NOT NULL PRIMARY KEY
            );
            CREATE TABLE dbo.tbl_UserUnits(
                UserUnitNumber bigint NOT NULL PRIMARY KEY,
                AccountNumber int NOT NULL,
                UnitNumber int NOT NULL,
                SkillPartID int NULL DEFAULT 0
            );
            INSERT dbo.tbl_Users(AccountNumber) VALUES (101);
            INSERT dbo.tbl_UserUnits(UserUnitNumber, AccountNumber, UnitNumber, SkillPartID)
            VALUES (10001, 101, 11001, 0), (10002, 101, 12002, 0);
            """
        )
        db_conn.commit()

        st = install_schema(db_conn)
        assert st["installed"], st
        upsert_catalog(db_conn, validate_catalog_entry({
            "pilot_id": 1,
            "name": "Alpha Pilot",
            "native_skill_id": 70055,
            "awaken_voice_path": "sound\\voice1.wav",
            "cutin_texture_path": "txrs\\cutin1.txr",
            "cutin_style": 0,
            "enabled": True,
        }))
        grant_pilot(db_conn, 101, 1)

        # Simulate equipping pilot #1 onto unit 10001 under CONTEXT_INFO
        cur.execute("SET CONTEXT_INFO 0x5344474F50494C4F544F5031")
        cur.execute("INSERT dbo.sdgo_mod_pilot_Assignment(UserUnitNumber, AccountNumber, PilotId) VALUES (10001, 101, 1)")
        cur.execute("UPDATE dbo.tbl_UserUnits SET SkillPartID = 70055 WHERE UserUnitNumber = 10001")
        cur.execute("SET CONTEXT_INFO 0x00")
        db_conn.commit()

        # Simulate battle settlement clearing SkillPartID WITHOUT context: trigger MUST restore 70055!
        cur.execute("UPDATE dbo.tbl_UserUnits SET SkillPartID = 0 WHERE UserUnitNumber = 10001")
        db_conn.commit()
        cur.execute("SELECT SkillPartID FROM dbo.tbl_UserUnits WHERE UserUnitNumber = 10001")
        restored = cur.fetchone()[0]
        assert restored == 70055, f"Expected SkillPartID=70055 restored by trigger, got {restored}"

        # Deleting unit 10001 must detach assignment cleanly while ownership persists!
        cur.execute("DELETE FROM dbo.tbl_UserUnits WHERE UserUnitNumber = 10001")
        db_conn.commit()
        cur.execute("SELECT COUNT(*) FROM dbo.sdgo_mod_pilot_Assignment WHERE UserUnitNumber = 10001")
        assert cur.fetchone()[0] == 0
        cur.execute("SELECT COUNT(*) FROM dbo.sdgo_mod_pilot_Ownership WHERE AccountNumber = 101 AND PilotId = 1")
        assert cur.fetchone()[0] == 1

        # Re-equip on unit 10002 then revoke via manager helper
        cur.execute("SET CONTEXT_INFO 0x5344474F50494C4F544F5031")
        cur.execute("INSERT dbo.sdgo_mod_pilot_Assignment(UserUnitNumber, AccountNumber, PilotId) VALUES (10002, 101, 1)")
        cur.execute("UPDATE dbo.tbl_UserUnits SET SkillPartID = 70055 WHERE UserUnitNumber = 10002")
        cur.execute("SET CONTEXT_INFO 0x00")
        db_conn.commit()

        accts = list_accounts(db_conn, "101")
        assert len(accts) == 1 and accts[0]["owned_pilots"][0]["assigned_unit_uid"] == 10002

        revoke_pilot(db_conn, 101, 1)
        cur.execute("SELECT SkillPartID FROM dbo.tbl_UserUnits WHERE UserUnitNumber = 10002")
        assert cur.fetchone()[0] == 0
        cur.execute("SELECT COUNT(*) FROM dbo.sdgo_mod_pilot_Ownership WHERE AccountNumber = 101")
        assert cur.fetchone()[0] == 0

        # Non-empty delete fails loudly without force
        upsert_catalog(db_conn, validate_catalog_entry({
            "pilot_id": 2, "name": "Beta", "native_skill_id": 70066
        }))
        grant_pilot(db_conn, 101, 2)
        cur.execute("SET CONTEXT_INFO 0x5344474F50494C4F544F5031")
        cur.execute("INSERT dbo.sdgo_mod_pilot_Assignment(UserUnitNumber, AccountNumber, PilotId) VALUES (10002, 101, 2)")
        cur.execute("UPDATE dbo.tbl_UserUnits SET SkillPartID = 70066 WHERE UserUnitNumber = 10002")
        cur.execute("SET CONTEXT_INFO 0x00")
        db_conn.commit()
        try:
            delete_catalog(db_conn, 2, force=False)
            raise AssertionError("Expected ValueError on deleting assigned pilot without force")
        except ValueError:
            pass
        delete_catalog(db_conn, 2, force=True)
        cur.execute("SELECT SkillPartID FROM dbo.tbl_UserUnits WHERE UserUnitNumber = 10002")
        assert cur.fetchone()[0] == 0

        # Unit transfer (UPDATE AccountNumber) MUST detach pilot & clear SkillPartID (no duplication!)
        cur.execute("INSERT dbo.tbl_Users(AccountNumber) VALUES (202)")
        upsert_catalog(db_conn, validate_catalog_entry({
            "pilot_id": 3, "name": "Gamma", "native_skill_id": 70077, "enabled": True
        }))
        grant_pilot(db_conn, 101, 3)
        cur.execute("SET CONTEXT_INFO 0x5344474F50494C4F544F5031")
        cur.execute("INSERT dbo.sdgo_mod_pilot_Assignment(UserUnitNumber, AccountNumber, PilotId) VALUES (10002, 101, 3)")
        cur.execute("UPDATE dbo.tbl_UserUnits SET SkillPartID = 70077 WHERE UserUnitNumber = 10002")
        cur.execute("SET CONTEXT_INFO 0x00")
        db_conn.commit()
        cur.execute("UPDATE dbo.tbl_UserUnits SET AccountNumber = 202 WHERE UserUnitNumber = 10002")
        db_conn.commit()
        cur.execute("SELECT SkillPartID, AccountNumber FROM dbo.tbl_UserUnits WHERE UserUnitNumber = 10002")
        transferred_skill, new_owner = cur.fetchone()
        assert new_owner == 202 and transferred_skill == 0, f"Transferred unit kept pilot skill: {transferred_skill}"
        cur.execute("SELECT COUNT(*) FROM dbo.sdgo_mod_pilot_Assignment WHERE UserUnitNumber = 10002")
        assert cur.fetchone()[0] == 0
        cur.execute("SELECT COUNT(*) FROM dbo.sdgo_mod_pilot_Ownership WHERE AccountNumber = 101 AND PilotId = 3")
        assert cur.fetchone()[0] == 1

        # Re-assign then disable pilot via upsert_catalog: must detach & clear SkillPartID
        cur.execute("UPDATE dbo.tbl_UserUnits SET AccountNumber = 101 WHERE UserUnitNumber = 10002")
        cur.execute("SET CONTEXT_INFO 0x5344474F50494C4F544F5031")
        cur.execute("INSERT dbo.sdgo_mod_pilot_Assignment(UserUnitNumber, AccountNumber, PilotId) VALUES (10002, 101, 3)")
        cur.execute("UPDATE dbo.tbl_UserUnits SET SkillPartID = 70077 WHERE UserUnitNumber = 10002")
        cur.execute("SET CONTEXT_INFO 0x00")
        db_conn.commit()
        upsert_catalog(db_conn, validate_catalog_entry({
            "pilot_id": 3, "name": "Gamma", "native_skill_id": 70077, "enabled": False
        }))
        cur.execute("SELECT SkillPartID FROM dbo.tbl_UserUnits WHERE UserUnitNumber = 10002")
        assert cur.fetchone()[0] == 0
        cur.execute("SELECT COUNT(*) FROM dbo.sdgo_mod_pilot_Assignment WHERE PilotId = 3")
        assert cur.fetchone()[0] == 0

        print("LIVE_PILOT_EQUIPMENT_SQL_OK")
    finally:
        db_conn.close()
        master = pyodbc.connect(conn_str, autocommit=True)
        mcur = master.cursor()
        mcur.execute(f"ALTER DATABASE [{db_name}] SET SINGLE_USER WITH ROLLBACK IMMEDIATE; DROP DATABASE [{db_name}];")
        master.close()


if __name__ == "__main__":
    if "--live" in sys.argv:
        import argparse
        parser = argparse.ArgumentParser()
        parser.add_argument("--live", action="store_true")
        parser.add_argument("--server-ini", default=os.environ.get("SDGO_LIVE_SQL_INI", ""))
        args = parser.parse_args()
        run_live_sql_suite(args.server_ini)
    else:
        unittest.main()
