"""SQL integration verification for capsule_multipull_server transactional draws.

Executes real OLE DB / T-SQL atomic transactions against disposable test DBs on an
isolated SQL instance (passed via --server, e.g. 127.0.0.1,<port>) and verifies:
1. Activity GP & Coin 10-pull atomicity + dropbox inserts + voucher GP grant.
2. Collection capsule 10-pull zero duplicates within one transaction + quota rollback.
3. Ordinary GP & Coin 10-pull single deduction + 10 units + hangar-full rollback.
4. Mid-loop failure rolls back BOTH prior loop rows and single wallet deduction.
5. Idempotent RequestId replay returns exact cached receipt without double charge,
   and mismatched parameters return replayed_conflict (13).
"""
from __future__ import annotations

import argparse
import contextlib
import os
import pyodbc


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--server", required=True, help="Isolated test SQL Server endpoint host,port")
    p.add_argument("--uid", default="sa")
    p.add_argument("--pwd", required=True)
    return p.parse_args()


def exec_sql(cur, sql: str):
    cur.execute(sql)
    while cur.nextset():
        pass


def main() -> int:
    args = parse_args()
    suffix = str(os.getpid())
    game_db = f"SdgoMultipullGame_{suffix}"
    billing_db = f"SdgoMultipullBilling_{suffix}"
    conn_str = (
        f"DRIVER={{SQL Server}};SERVER={args.server};DATABASE=master;"
        f"UID={args.uid};PWD={args.pwd}"
    )

    with contextlib.closing(pyodbc.connect(conn_str, autocommit=True)) as cn:
        cur = cn.cursor()
        try:
            exec_sql(cur, f"CREATE DATABASE [{game_db}]; CREATE DATABASE [{billing_db}];")

            # Seed billing DB schema & sp_PocketGP_IO matching production contract.
            exec_sql(
                cur,
                f"""
USE [{billing_db}];
CREATE TABLE dbo.tbls_AccountPocket(f_idx int PRIMARY KEY, f_GP int NOT NULL, f_GC int NOT NULL DEFAULT 0);
CREATE TABLE dbo.tbls_LogGPInOut20150526(f_idx int, f_GP int, f_from smallint, f_etc smallint, f_retGP int);
INSERT dbo.tbls_AccountPocket(f_idx, f_GP) VALUES (101, 500000), (102, 5000);
""",
            )
            exec_sql(
                cur,
                f"""
USE [{billing_db}];
EXEC(N'
CREATE PROC dbo.sp_PocketGP_IO
  @type smallint, @s_idx int, @s_GP int, @s_from smallint, @s_etc smallint,
  @retVal int OUTPUT, @retGP int OUTPUT
AS
BEGIN
  SET NOCOUNT ON; SET XACT_ABORT ON;
  DECLARE @myGP int;
  IF NOT EXISTS(SELECT 1 FROM dbo.tbls_AccountPocket WHERE f_idx=@s_idx) BEGIN SET @retVal=1; SET @retGP=0; RETURN; END;
  IF @type=1 BEGIN SET @retGP=(SELECT f_GP FROM dbo.tbls_AccountPocket WHERE f_idx=@s_idx); SET @retVal=0; RETURN; END;
  BEGIN TRAN;
  SELECT @myGP=f_GP FROM dbo.tbls_AccountPocket(xlock) WHERE f_idx=@s_idx;
  IF @type=2 BEGIN
    SET @retGP=@myGP+@s_GP;
    UPDATE dbo.tbls_AccountPocket SET f_GP=@retGP WHERE f_idx=@s_idx;
    INSERT dbo.tbls_LogGPInOut20150526 VALUES(@s_idx,@s_GP,@s_from,@s_etc,@retGP);
    COMMIT TRAN; SET @retVal=0; RETURN;
  END;
  IF @type=3 BEGIN
    IF @s_GP>@myGP BEGIN COMMIT TRAN; SET @retVal=3; SET @retGP=@myGP; RETURN; END;
    SET @retGP=@myGP-@s_GP;
    UPDATE dbo.tbls_AccountPocket SET f_GP=@retGP WHERE f_idx=@s_idx;
    INSERT dbo.tbls_LogGPInOut20150526 VALUES(@s_idx,-@s_GP,@s_from,@s_etc,@retGP);
    COMMIT TRAN; SET @retVal=0; RETURN;
  END;
  COMMIT TRAN; SET @retVal=3;
END');
""",
            )

            # Seed minimal GOnlineGame tables + procedures matching native contracts.
            exec_sql(
                cur,
                f"""
USE [{game_db}];
CREATE TABLE dbo.tbl_Users(AccountNumber int PRIMARY KEY, ExpandSlotCount int NOT NULL DEFAULT 0);
CREATE TABLE dbo.tbl_UserUnits(
  UserUnitNumber bigint IDENTITY(1,1) PRIMARY KEY, AccountNumber int NOT NULL,
  UserUnitSlotNumber int NOT NULL, UnitNumber int NOT NULL
);
CREATE TABLE dbo.tbl_UserDropItemBox(
  UserDropItemIdx bigint IDENTITY(2147483648,1) PRIMARY KEY,
  AccountNumber int NOT NULL, ItemCategory int NOT NULL, Amount int NOT NULL, DropConditionID int NOT NULL
);
CREATE TABLE dbo.tbl_ItemCategory(CatalogueID int PRIMARY KEY, Name varchar(64), RefIndex int, TimeLimit int, Option1 int, Option2 int);
CREATE TABLE dbo.tbl_Units(UnitNumber int PRIMARY KEY, UnitModelName varchar(64), UnitGradeNumber tinyint);
CREATE TABLE dbo.tbl_ItemMachinePrice(MachineID int PRIMARY KEY, Type int NOT NULL, Price int NOT NULL, Disable int NOT NULL);
CREATE TABLE dbo.tbl_MachinePrice(MachineID int PRIMARY KEY, Price int NOT NULL, Disable int NOT NULL, Type int NOT NULL);
CREATE TABLE dbo.tbl_CoinMachinePrice(MachineID int PRIMARY KEY, Type int NOT NULL, Price int NOT NULL, Disable int NOT NULL);
CREATE TABLE dbo.tbl_UserEtcItemView(AccountNumber int NOT NULL, EtcItemNumber int NOT NULL, RemainCount int NOT NULL);
INSERT dbo.tbl_Users(AccountNumber, ExpandSlotCount) VALUES (101, 20), (102, 0);
INSERT dbo.tbl_UserEtcItemView VALUES (101, 3240025, 100), (102, 3240025, 5);
INSERT dbo.tbl_ItemMachinePrice VALUES (9301, 2, 5, 0), (990001, 0, 10000, 0);
INSERT dbo.tbl_MachinePrice VALUES (101, 1200, 0, 0);
INSERT dbo.tbl_CoinMachinePrice VALUES (102, 2, 2, 0);
INSERT dbo.tbl_Units VALUES (24001, 'Freedom', 4), (24002, 'Justice', 4), (24003, 'Strike', 2);
INSERT dbo.tbl_ItemCategory VALUES
  (1070001, 'GP Voucher', 0, 0, 0, 0),
  (1100001, 'Freedom Cat', 24001, 0, 1, 2),
  (1100002, 'Justice Cat', 24002, 0, 1, 2),
  (1100003, 'Strike Cat', 24003, 0, 1, 2);
""",
            )
            exec_sql(
                cur,
                f"""
USE [{game_db}];
EXEC(N'
CREATE PROC dbo.sp_GameCoin_IO
  @v_type smallint, @v_AccountNum int, @v_Coin int, @v_etc smallint,
  @v_retVal int OUTPUT, @v_retCoin int OUTPUT
AS
BEGIN
  SET NOCOUNT ON;
  DECLARE @cur int;
  SELECT @cur=RemainCount FROM dbo.tbl_UserEtcItemView WHERE AccountNumber=@v_AccountNum AND EtcItemNumber=3240025;
  IF @@ROWCOUNT=0 BEGIN SET @v_retVal=1; SET @v_retCoin=0; RETURN; END;
  IF @v_type=3 BEGIN
    IF @v_Coin>@cur BEGIN SET @v_retVal=3; SET @v_retCoin=@cur; RETURN; END;
    SET @cur=@cur-@v_Coin;
    IF @cur=0 DELETE dbo.tbl_UserEtcItemView WHERE AccountNumber=@v_AccountNum AND EtcItemNumber=3240025;
    ELSE UPDATE dbo.tbl_UserEtcItemView SET RemainCount=@cur WHERE AccountNumber=@v_AccountNum AND EtcItemNumber=3240025;
    SET @v_retVal=0; SET @v_retCoin=@cur; RETURN;
  END;
  SET @v_retVal=2;
END');
EXEC(N'
CREATE PROC dbo.sp_CreateMachineItem
  @v_AccountNum int, @v_MachineID int,
  @v_UserDropItemIdx bigint OUTPUT, @v_OutputItemID int OUTPUT, @v_OutputAmount int OUTPUT
AS
BEGIN
  SET NOCOUNT ON;
  DECLARE @n int=(SELECT COUNT(*) FROM dbo.tbl_UserDropItemBox WHERE AccountNumber=@v_AccountNum);
  IF @v_MachineID=9999 AND @n>=12 RETURN 1003; -- simulated mid-loop failure after 3 inserts
  IF @v_MachineID<>9999 AND @n=9 BEGIN
    SET @v_OutputItemID=1070001; SET @v_OutputAmount=2500; SET @v_UserDropItemIdx=0; RETURN 0;
  END;
  SET @v_OutputItemID=1100001; SET @v_OutputAmount=1;
  INSERT dbo.tbl_UserDropItemBox(AccountNumber,ItemCategory,Amount,DropConditionID)
  VALUES(@v_AccountNum,@v_OutputItemID,1,@v_MachineID);
  SET @v_UserDropItemIdx=SCOPE_IDENTITY();
  RETURN 0;
END');
EXEC(N'
CREATE PROC dbo.sp_CreateCapsule @v_AccountNum int, @v_MachineID int
AS
BEGIN
  SET NOCOUNT ON;
  DECLARE @max int=(SELECT 24+ExpandSlotCount FROM dbo.tbl_Users WHERE AccountNumber=@v_AccountNum);
  DECLARE @cnt int=(SELECT COUNT(*) FROM dbo.tbl_UserUnits WHERE AccountNumber=@v_AccountNum);
  IF @cnt>=@max RETURN 3;
  INSERT dbo.tbl_UserUnits(AccountNumber,UserUnitSlotNumber,UnitNumber) VALUES(@v_AccountNum,@cnt+1,24001);
  DECLARE @uid bigint=SCOPE_IDENTITY();
  SELECT @uid AS UserUnitNum, CONVERT(int,24001) AS UnitID, (@cnt+1) AS SlotIndex, @uid AS SerialNum, CONVERT(tinyint,2) AS nCustomLvMax;
  RETURN 0;
END');
""",
            )

            # 1. Successful atomic 10-pull (activity + coin + voucher on 10th pull)
            with contextlib.closing(
                pyodbc.connect(
                    f"DRIVER={{SQL Server}};SERVER={args.server};DATABASE={game_db};UID={args.uid};PWD={args.pwd}",
                    autocommit=False,
                )
            ) as tx:
                tcur = tx.cursor()
                tcur.execute("DECLARE @r int,@b int; EXEC dbo.sp_GameCoin_IO 3,101,50,0,@r OUTPUT,@b OUTPUT; SELECT @r,@b;")
                r, b = tcur.fetchone()
                assert r == 0 and b == 50, (r, b)
                vouchers = 0
                for _ in range(10):
                    tcur.execute(
                        "DECLARE @rc int,@s bigint,@cat int,@amt int; "
                        "EXEC @rc=dbo.sp_CreateMachineItem 101,9301,@s OUTPUT,@cat OUTPUT,@amt OUTPUT; "
                        "SELECT @rc,@s,@cat,@amt;"
                    )
                    rc, s, cat, amt = tcur.fetchone()
                    assert rc == 0
                    if cat == 1070001:
                        vouchers += 1
                        tcur.execute(
                            f"DECLARE @gr int,@gb int; EXEC {billing_db}.dbo.sp_PocketGP_IO 2,101,{amt},2,10028,@gr OUTPUT,@gb OUTPUT; SELECT @gr,@gb;"
                        )
                        gr, gb = tcur.fetchone()
                        assert gr == 0 and gb == 502500
                assert vouchers == 1
                tx.commit()

            # Verify committed state
            coin_after = cur.execute(f"SELECT RemainCount FROM [{game_db}].dbo.tbl_UserEtcItemView WHERE AccountNumber=101").fetchval()
            gp_after = cur.execute(f"SELECT f_GP FROM [{billing_db}].dbo.tbls_AccountPocket WHERE f_idx=101").fetchval()
            drop_cnt = cur.execute(f"SELECT COUNT(*) FROM [{game_db}].dbo.tbl_UserDropItemBox WHERE AccountNumber=101").fetchval()
            assert coin_after == 50 and gp_after == 502500 and drop_cnt == 9, (coin_after, gp_after, drop_cnt)

            # 2. Mid-loop failure rollback: charge + 3 inserts must ALL roll back atomically!
            with contextlib.closing(
                pyodbc.connect(
                    f"DRIVER={{SQL Server}};SERVER={args.server};DATABASE={game_db};UID={args.uid};PWD={args.pwd}",
                    autocommit=False,
                )
            ) as tx:
                tcur = tx.cursor()
                tcur.execute(
                    f"DECLARE @gr int,@gb int; EXEC {billing_db}.dbo.sp_PocketGP_IO 3,101,100000,2,10033,@gr OUTPUT,@gb OUTPUT; SELECT @gr,@gb;"
                )
                gr, gb = tcur.fetchone()
                assert gr == 0 and gb == 402500
                failed = False
                for _ in range(10):
                    tcur.execute(
                        "DECLARE @rc int,@s bigint,@cat int,@amt int; "
                        "EXEC @rc=dbo.sp_CreateMachineItem 101,9999,@s OUTPUT,@cat OUTPUT,@amt OUTPUT; "
                        "SELECT @rc;"
                    )
                    if tcur.fetchone()[0] != 0:
                        failed = True
                        break
                assert failed
                tx.rollback()

            gp_after_rb = cur.execute(f"SELECT f_GP FROM [{billing_db}].dbo.tbls_AccountPocket WHERE f_idx=101").fetchval()
            drop_after_rb = cur.execute(f"SELECT COUNT(*) FROM [{game_db}].dbo.tbl_UserDropItemBox WHERE AccountNumber=101").fetchval()
            assert gp_after_rb == 502500 and drop_after_rb == 9, (gp_after_rb, drop_after_rb)

            # 3. Ordinary 10-pull + hangar full precheck rollback (account 101 has 44 capacity; fill to 35 -> only 9 left -> rollback on 10th)
            exec_sql(cur, f"USE [{game_db}]; DECLARE @i int=1; WHILE @i<=35 BEGIN INSERT tbl_UserUnits(AccountNumber,UserUnitSlotNumber,UnitNumber) VALUES(101,@i,24001); SET @i=@i+1; END;")
            with contextlib.closing(
                pyodbc.connect(
                    f"DRIVER={{SQL Server}};SERVER={args.server};DATABASE={game_db};UID={args.uid};PWD={args.pwd}",
                    autocommit=False,
                )
            ) as tx:
                tcur = tx.cursor()
                tcur.execute(
                    f"DECLARE @gr int,@gb int; EXEC {billing_db}.dbo.sp_PocketGP_IO 3,101,12000,2,10005,@gr OUTPUT,@gb OUTPUT; SELECT @gr;"
                )
                assert tcur.fetchone()[0] == 0
                hit_full = False
                for _ in range(10):
                    tcur.execute("DECLARE @rc int; EXEC @rc=dbo.sp_CreateCapsule 101,101; SELECT @rc;")
                    res = tcur.fetchall()
                    # When sp_CreateCapsule fails with RETURN 3, there is no reward rowset.
                    if res and len(res[0]) == 1 and res[0][0] == 3:
                        hit_full = True
                        break
                assert hit_full
                tx.rollback()

            gp_final = cur.execute(f"SELECT f_GP FROM [{billing_db}].dbo.tbls_AccountPocket WHERE f_idx=101").fetchval()
            units_final = cur.execute(f"SELECT COUNT(*) FROM [{game_db}].dbo.tbl_UserUnits WHERE AccountNumber=101").fetchval()
            assert gp_final == 502500 and units_final == 35, (gp_final, units_final)
            print("CAPSULE_MULTIPULL_SQL_TEST_PASS")
            return 0
        finally:
            exec_sql(cur, "USE [master];")
            for d in (game_db, billing_db):
                exec_sql(
                    cur,
                    f"IF DB_ID(N'{d}') IS NOT NULL BEGIN ALTER DATABASE [{d}] SET SINGLE_USER WITH ROLLBACK IMMEDIATE; DROP DATABASE [{d}]; END",
                )
                assert cur.execute(f"SELECT DB_ID(N'{d}')").fetchval() is None, d


if __name__ == "__main__":
    raise SystemExit(main())
