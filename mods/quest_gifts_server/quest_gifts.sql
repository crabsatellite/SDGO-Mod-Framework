-- Framework-owned procedures. The Manager binds the native member database
-- after checking that it shares this SQL instance. No predefined quest IDs.
SET NOCOUNT ON;
IF OBJECT_ID(N'dbo.sdgo_QuestGiftRoute', N'U') IS NULL
 CREATE TABLE dbo.sdgo_QuestGiftRoute(
  QuestID int NOT NULL PRIMARY KEY,
  CategoryID int NOT NULL CHECK(CategoryID>0),
  Amount int NOT NULL CHECK(Amount>0),
  RequiredCount int NOT NULL CHECK(RequiredCount>0),
  RepeatKind tinyint NOT NULL,
  ProductID int NOT NULL CHECK(ProductID>0),
  UpdatedUTC datetime2(0) NOT NULL DEFAULT SYSUTCDATETIME()
 );
IF OBJECT_ID(N'dbo.sdgo_QuestGiftReceipt', N'U') IS NULL
 CREATE TABLE dbo.sdgo_QuestGiftReceipt(
  GiftID bigint NOT NULL PRIMARY KEY,
  MailID int NOT NULL UNIQUE,
  AccountNumber int NOT NULL,
  QuestID int NOT NULL,
  CategoryID int NOT NULL,
  Amount int NOT NULL,
  ProductID int NOT NULL,
  CompletedAt smalldatetime NOT NULL,
  CreatedUTC datetime2(3) NOT NULL DEFAULT SYSUTCDATETIME()
 );
IF NOT EXISTS(SELECT 1 FROM sys.indexes WHERE object_id=OBJECT_ID(N'dbo.sdgo_QuestGiftReceipt')
 AND name=N'IX_sdgo_QuestGiftOwner')
 CREATE INDEX IX_sdgo_QuestGiftOwner ON dbo.sdgo_QuestGiftReceipt(AccountNumber,QuestID);
IF OBJECT_ID(N'dbo.sdgo_QuestGiftCheck',N'P') IS NULL
 EXEC(N'CREATE PROCEDURE dbo.sdgo_QuestGiftCheck AS RETURN 0');
IF OBJECT_ID(N'dbo.sdgo_QuestGiftGive',N'P') IS NULL
 EXEC(N'CREATE PROCEDURE dbo.sdgo_QuestGiftGive AS RETURN 0');
GO
ALTER PROCEDURE dbo.sdgo_QuestGiftCheck
 @Account int, @Quest int, @Result int OUTPUT
AS
BEGIN
 SET NOCOUNT ON;
 IF NOT EXISTS(SELECT 1 FROM dbo.sdgo_QuestGiftRoute WHERE QuestID=@Quest)
 BEGIN
  EXEC dbo.sp_CheckQuestRewardPossible @Account,@Quest,@Result OUTPUT;
  RETURN;
 END
 SET @Result=1000;
 DECLARE @Required int, @Progress int, @When smalldatetime, @Repeat tinyint;
 SELECT @Required=q.NeedCount,@Repeat=q.[Repeat]
 FROM dbo.sdgo_QuestGiftRoute r JOIN dbo.tbl_QuestInfo q WITH(HOLDLOCK) ON q.QuestID=r.QuestID
 JOIN dbo.tbl_ItemCategory i WITH(HOLDLOCK) ON i.CatalogueID=r.CategoryID
 WHERE r.QuestID=@Quest AND r.CategoryID<>1070001 AND q.Activation=1 AND q.RewardType=1
 AND q.Reward=r.CategoryID AND q.RewardCount=r.Amount AND q.NeedCount=r.RequiredCount
 AND q.[Repeat]=r.RepeatKind;
 IF @Required IS NULL RETURN;
 SELECT @Progress=Data1,@When=ClearedDate FROM dbo.tbl_UserQuestList
 WHERE AccountID=@Account AND QuestID=@Quest;
 IF @@ROWCOUNT<>1 BEGIN SET @Result=1003; RETURN; END
 IF @When IS NOT NULL OR (@Repeat=0 AND EXISTS(
     SELECT 1 FROM dbo.sdgo_QuestGiftReceipt WHERE AccountNumber=@Account AND QuestID=@Quest))
 BEGIN SET @Result=1001; RETURN; END
 IF @Progress IS NULL OR @Progress<>@Required BEGIN SET @Result=1002; RETURN; END
 SET @Result=0;
END
GO
ALTER PROCEDURE dbo.sdgo_QuestGiftGive
 @Account int, @Quest int, @Reward int OUTPUT, @Quantity int OUTPUT,
 @Cleared smalldatetime OUTPUT, @Previous tinyint OUTPUT, @Current tinyint OUTPUT,
 @UnitUID bigint OUTPUT, @Result int OUTPUT
AS
BEGIN
 SET NOCOUNT ON;
 -- In particular never fall back to a direct award on a gift delivery error.
 IF NOT EXISTS(SELECT 1 FROM dbo.sdgo_QuestGiftRoute WHERE QuestID=@Quest)
 BEGIN
  EXEC dbo.sp_GiveQuestReward @Account,@Quest,@Reward OUTPUT,@Quantity OUTPUT,@Cleared OUTPUT,
    @Previous OUTPUT,@Current OUTPUT,@UnitUID OUTPUT,@Result OUTPUT;
  RETURN;
 END
 DECLARE @Own bit=CASE WHEN @@TRANCOUNT=0 THEN 1 ELSE 0 END;
 DECLARE @Category int,@Amount int,@Product int,@Required int,@Gift bigint,@Mail int,
    @Pilot nvarchar(20),@Recipient int,@Status int,@Body varchar(100);
 -- The reply must not request a unit brief. The unit does not exist until
 -- sp_ApplyUserGift succeeds in the original mailbox flow.
 SELECT @Result=1004,@Reward=0,@Quantity=0,@UnitUID=0,@Cleared=NULL,@Previous=0,@Current=0;
 BEGIN TRY
  IF @Own=1 BEGIN TRANSACTION;
  ELSE SAVE TRANSACTION QuestGift;
  SELECT @Category=CategoryID,@Amount=Amount,@Product=ProductID,@Required=RequiredCount
    FROM dbo.sdgo_QuestGiftRoute WITH(HOLDLOCK) WHERE QuestID=@Quest;
  IF @Category IS NULL RAISERROR('Quest gift rule changed',16,1);
  DECLARE @Check int,@Progress int;
  SELECT @Progress=Data1 FROM dbo.tbl_UserQuestList WITH(UPDLOCK,HOLDLOCK)
    WHERE AccountID=@Account AND QuestID=@Quest;
  EXEC dbo.sdgo_QuestGiftCheck @Account,@Quest,@Check OUTPUT;
  IF ISNULL(@Check,1004)<>0
  BEGIN
   SET @Result=ISNULL(@Check,1004);
   IF @Own=1 ROLLBACK TRANSACTION;
   ELSE ROLLBACK TRANSACTION QuestGift;
   RETURN;
  END
  SELECT @Previous=AssistCheck,@Current=AssistCheck FROM dbo.tbl_Users WHERE AccountNumber=@Account;
  IF @@ROWCOUNT<>1 RAISERROR('Missing player',16,1);
  SELECT @Pilot=f_pilot FROM __MEMBER_DB__.dbo.tbl_Account_Pilot WHERE f_idx=@Account;
  IF @Pilot IS NULL RAISERROR('Missing native pilot',16,1);
  SET @Cleared=GETDATE();
  UPDATE u SET ClearedDate=@Cleared
    FROM dbo.tbl_UserQuestList u JOIN dbo.tbl_QuestInfo q WITH(HOLDLOCK) ON q.QuestID=u.QuestID
    WHERE u.AccountID=@Account AND u.QuestID=@Quest AND u.ClearedDate IS NULL AND u.Data1=@Required
     AND q.Activation=1 AND q.RewardType=1 AND q.Reward=@Category AND q.RewardCount=@Amount
     AND q.NeedCount=@Required;
  IF @@ROWCOUNT<>1 RAISERROR('Quest state changed',16,1);
  SET @Status=-1;
  EXEC dbo.sp_CreateUserGiftItem @Account,@Category,0,0,0,@Amount,0,0,0,0,0,0,0,'',@Gift OUTPUT,@Status OUTPUT;
  IF ISNULL(@Status,-1)<>0 OR ISNULL(@Gift,0)<=0 OR NOT EXISTS(
   SELECT 1 FROM dbo.tbl_UserGiftBox WHERE AccountNumber=@Account AND UserGiftIdx=@Gift
    AND ItemCategory1=@Category AND Amount1=@Amount AND Applied=0)
   RAISERROR('Native gift creation failed',16,1);
  SET @Body='Quest reward #'+CONVERT(varchar(12),@Quest);
  SET @Status=-1;
  EXEC __MEMBER_DB__.dbo.sp_SendMsgGame 0,N'System',@Account,@Pilot,@Body,'2',@Product,@Gift,
    @Category,0,0,0,@Amount,0,0,0,@Recipient OUTPUT,@Status OUTPUT;
  IF ISNULL(@Status,-1)<>0 OR ISNULL(@Recipient,0)<>@Account RAISERROR('Native gift mail rejected',16,1);
  SELECT @Mail=m.f_no FROM __MEMBER_DB__.dbo.tbl_TakeMsg m
    JOIN __MEMBER_DB__.dbo.tbl_TakeMsgGift g ON g.f_no=m.f_no
    WHERE m.f_toidx=@Account AND m.f_giftboxIdx=@Gift AND m.f_kind='2' AND m.f_giftOpen IS NULL
     AND g.f_categoryNumber1=@Category AND g.f_validity1=@Amount AND g.f_productid=@Product;
  IF @@ROWCOUNT<>1 RAISERROR('Gift mail receipt mismatch',16,1);
  INSERT dbo.sdgo_QuestGiftReceipt(GiftID,MailID,AccountNumber,QuestID,CategoryID,Amount,ProductID,CompletedAt)
    VALUES(@Gift,@Mail,@Account,@Quest,@Category,@Amount,@Product,@Cleared);
  IF NOT EXISTS(SELECT 1 FROM dbo.sdgo_QuestGiftReceipt WHERE GiftID=@Gift AND MailID=@Mail
     AND AccountNumber=@Account AND QuestID=@Quest AND CategoryID=@Category AND Amount=@Amount)
   RAISERROR('Claim receipt was not persisted',16,1);
  INSERT dbo.tblg_UserQuestRewardLog(AccountNumber,QuestID,Reward,RewardCount,UserItemNum)
    VALUES(@Account,@Quest,@Category,@Amount,0);
  IF @Own=1 COMMIT TRANSACTION;
  SET @Result=0;
 END TRY
 BEGIN CATCH
  IF @Own=1 AND XACT_STATE()<>0 ROLLBACK TRANSACTION;
  ELSE IF @Own=0 AND XACT_STATE()=1 ROLLBACK TRANSACTION QuestGift;
  SET @Result=1004;
  SET @Cleared=NULL;
  IF @Own=0 AND XACT_STATE()=-1 THROW;
 END CATCH
END
