-- Framework-owned reusable pilot equipment schema and native SkillPartID protection.
-- Pure ASCII for direct OLE DB execution on SQL Server 2008 R2 through 2022.
SET NOCOUNT ON;
SET XACT_ABORT ON;
BEGIN TRANSACTION;

DECLARE @lock int;
EXEC @lock = sys.sp_getapplock @Resource = N'sdgo_mod_pilot_schema',
    @LockMode = 'Exclusive', @LockOwner = 'Transaction', @LockTimeout = 5000;
IF @lock < 0
BEGIN
    ROLLBACK;
    RAISERROR('Pilot schema lock unavailable', 16, 1);
    RETURN;
END;

IF OBJECT_ID(N'dbo.sdgo_mod_pilot_Catalog', N'U') IS NULL
    CREATE TABLE dbo.sdgo_mod_pilot_Catalog (
        PilotId int NOT NULL PRIMARY KEY,
        Name nvarchar(40) NOT NULL,
        NativeSkillId int NOT NULL CHECK (NativeSkillId > 0),
        AwakenVoicePath nvarchar(120) NOT NULL DEFAULT N'',
        CutinTexturePath nvarchar(120) NOT NULL DEFAULT N'',
        CutinStyle tinyint NOT NULL DEFAULT 0,
        Enabled bit NOT NULL DEFAULT 1,
        UpdatedAt datetime2 NOT NULL DEFAULT SYSUTCDATETIME()
    );

IF OBJECT_ID(N'dbo.sdgo_mod_pilot_Ownership', N'U') IS NULL
    CREATE TABLE dbo.sdgo_mod_pilot_Ownership (
        AccountNumber int NOT NULL,
        PilotId int NOT NULL,
        GrantedAt datetime2 NOT NULL DEFAULT SYSUTCDATETIME(),
        CONSTRAINT PK_sdgo_mod_pilot_Ownership PRIMARY KEY (AccountNumber, PilotId)
    );

IF OBJECT_ID(N'dbo.sdgo_mod_pilot_Assignment', N'U') IS NULL
    CREATE TABLE dbo.sdgo_mod_pilot_Assignment (
        UserUnitNumber bigint NOT NULL PRIMARY KEY,
        AccountNumber int NOT NULL,
        PilotId int NOT NULL,
        AssignedAt datetime2 NOT NULL DEFAULT SYSUTCDATETIME(),
        CONSTRAINT UQ_sdgo_mod_pilot_Assignment_OwnerPilot UNIQUE (AccountNumber, PilotId)
    );

IF OBJECT_ID(N'dbo.sdgo_mod_pilot_Receipt', N'U') IS NULL
    CREATE TABLE dbo.sdgo_mod_pilot_Receipt (
        Token binary(16) NOT NULL,
        AccountNumber int NOT NULL,
        Command smallint NOT NULL,
        Reply varbinary(1898) NOT NULL,
        CreatedAt datetime2 NOT NULL DEFAULT SYSUTCDATETIME(),
        CONSTRAINT PK_sdgo_mod_pilot_Receipt PRIMARY KEY (AccountNumber, Token)
    );
ELSE IF NOT EXISTS (
    SELECT 1
    FROM sys.key_constraints kc
    JOIN sys.index_columns ic
      ON ic.object_id = kc.parent_object_id AND ic.index_id = kc.unique_index_id
    WHERE kc.parent_object_id = OBJECT_ID(N'dbo.sdgo_mod_pilot_Receipt', N'U')
      AND kc.type = 'PK'
      AND ic.key_ordinal = 2
)
BEGIN
    DECLARE @pkName sysname;
    SELECT @pkName = kc.name
    FROM sys.key_constraints kc
    WHERE kc.parent_object_id = OBJECT_ID(N'dbo.sdgo_mod_pilot_Receipt', N'U')
      AND kc.type = 'PK';
    IF @pkName IS NOT NULL
    BEGIN
        DECLARE @dropSql nvarchar(400) = N'ALTER TABLE dbo.sdgo_mod_pilot_Receipt DROP CONSTRAINT ' + QUOTENAME(@pkName) + N';';
        EXEC sys.sp_executesql @dropSql;
    END;
    ALTER TABLE dbo.sdgo_mod_pilot_Receipt
        ADD CONSTRAINT PK_sdgo_mod_pilot_Receipt PRIMARY KEY (AccountNumber, Token);
END;

IF OBJECT_ID(N'dbo.sdgo_mod_PilotKeepEquipped', N'TR') IS NOT NULL
    DROP TRIGGER dbo.sdgo_mod_PilotKeepEquipped;
EXEC sys.sp_executesql N'
CREATE TRIGGER dbo.sdgo_mod_PilotKeepEquipped ON dbo.tbl_UserUnits
AFTER UPDATE AS
BEGIN
    SET NOCOUNT ON;
    IF TRIGGER_NESTLEVEL(@@PROCID) > 1 RETURN;
    IF NOT UPDATE(SkillPartID) RETURN;
    IF ISNULL(SUBSTRING(CONTEXT_INFO(), 1, 12), 0x) = 0x5344474F50494C4F544F5031 RETURN;
    IF NOT EXISTS (
        SELECT 1
        FROM inserted i
        JOIN dbo.sdgo_mod_pilot_Assignment a
          ON a.UserUnitNumber = i.UserUnitNumber AND a.AccountNumber = i.AccountNumber
        JOIN dbo.sdgo_mod_pilot_Catalog c
          ON c.PilotId = a.PilotId AND c.Enabled = 1
        WHERE ISNULL(i.SkillPartID, 0) <> c.NativeSkillId
    ) RETURN;
    UPDATE u
    SET SkillPartID = c.NativeSkillId
    FROM dbo.tbl_UserUnits u
    JOIN inserted i ON i.UserUnitNumber = u.UserUnitNumber
    JOIN dbo.sdgo_mod_pilot_Assignment a
      ON a.UserUnitNumber = u.UserUnitNumber AND a.AccountNumber = u.AccountNumber
    JOIN dbo.sdgo_mod_pilot_Catalog c
      ON c.PilotId = a.PilotId AND c.Enabled = 1
    WHERE ISNULL(u.SkillPartID, 0) <> c.NativeSkillId;
END';

IF OBJECT_ID(N'dbo.sdgo_mod_PilotDetachOnUnitTransfer', N'TR') IS NOT NULL
    DROP TRIGGER dbo.sdgo_mod_PilotDetachOnUnitTransfer;
EXEC sys.sp_executesql N'
CREATE TRIGGER dbo.sdgo_mod_PilotDetachOnUnitTransfer ON dbo.tbl_UserUnits
AFTER UPDATE AS
BEGIN
    SET NOCOUNT ON;
    IF TRIGGER_NESTLEVEL(@@PROCID) > 1 RETURN;
    IF NOT UPDATE(AccountNumber) RETURN;
    IF NOT EXISTS (
        SELECT 1
        FROM inserted i
        JOIN deleted d ON d.UserUnitNumber = i.UserUnitNumber
        JOIN dbo.sdgo_mod_pilot_Assignment a
          ON a.UserUnitNumber = i.UserUnitNumber AND a.AccountNumber = d.AccountNumber
        WHERE i.AccountNumber <> d.AccountNumber
    ) RETURN;
    DECLARE @Detached TABLE (UserUnitNumber bigint PRIMARY KEY);
    DELETE a
    OUTPUT deleted.UserUnitNumber INTO @Detached(UserUnitNumber)
    FROM dbo.sdgo_mod_pilot_Assignment a
    JOIN inserted i ON i.UserUnitNumber = a.UserUnitNumber
    JOIN deleted d ON d.UserUnitNumber = i.UserUnitNumber
    WHERE a.AccountNumber = d.AccountNumber
      AND i.AccountNumber <> d.AccountNumber;
    IF EXISTS (SELECT 1 FROM @Detached)
        UPDATE u
        SET SkillPartID = 0
        FROM dbo.tbl_UserUnits u
        JOIN @Detached x ON x.UserUnitNumber = u.UserUnitNumber;
END';

IF OBJECT_ID(N'dbo.sdgo_mod_PilotDetachOnUnitDelete', N'TR') IS NOT NULL
    DROP TRIGGER dbo.sdgo_mod_PilotDetachOnUnitDelete;
EXEC sys.sp_executesql N'
CREATE TRIGGER dbo.sdgo_mod_PilotDetachOnUnitDelete ON dbo.tbl_UserUnits
AFTER DELETE AS
BEGIN
    SET NOCOUNT ON;
    DELETE a
    FROM dbo.sdgo_mod_pilot_Assignment a
    JOIN deleted d ON d.UserUnitNumber = a.UserUnitNumber;
END';

COMMIT;
