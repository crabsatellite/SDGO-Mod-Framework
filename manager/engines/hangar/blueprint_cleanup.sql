ALTER PROCEDURE dbo.sdgo_mod_CleanupBlueprints
 @AccountNumber int,
 @RequestId uniqueidentifier,
 @Mode varchar(24),
 @KeepCopies int,
 @ExpectedCount int,
 @ExpectedGB bigint,
 @DryRun bit,
 @DeletedCount int OUTPUT,
 @GrantedGB bigint OUTPUT,
 @ResultCode int OUTPUT,
 @ErrorMessage nvarchar(200) OUTPUT
AS
BEGIN
 SET NOCOUNT ON;
 SET XACT_ABORT ON;
 SET @DeletedCount=0;
 SET @GrantedGB=0;
 SET @ResultCode=5;
 SET @ErrorMessage=N'';
 IF @AccountNumber<=0 OR @RequestId IS NULL OR @Mode NOT IN ('duplicates_keep1','owned_unit','both')
 BEGIN
   SET @ResultCode=2;
   SET @ErrorMessage=N'Invalid blueprint cleanup arguments';
   RETURN;
 END;
 IF (@Mode IN ('duplicates_keep1','both') AND (@KeepCopies<1 OR @KeepCopies>20))
    OR (@Mode='owned_unit' AND @KeepCopies<>0)
 BEGIN
   SET @ResultCode=2;
   SET @ErrorMessage=N'Invalid keep-copies value for selected mode';
   RETURN;
 END;
 IF @DryRun=0 AND (@ExpectedCount<=0 OR @ExpectedGB<0 OR @ExpectedGB>2147483647)
 BEGIN
   SET @ResultCode=2;
   SET @ErrorMessage=N'Invalid expected count or GB total';
   RETURN;
 END;

 DECLARE @FailReason nvarchar(200)=NULL;
 DECLARE @Own bit=CASE WHEN @@TRANCOUNT=0 THEN 1 ELSE 0 END;
 IF @Own=1 BEGIN TRANSACTION;
 ELSE SAVE TRANSACTION SDGO_BlueprintCleanup;

 BEGIN TRY
   DECLARE @Lock int,@Resource nvarchar(255)=N'SDGO.Hangar.Blueprint.'+CONVERT(nvarchar(20),@AccountNumber);
   EXEC @Lock=sys.sp_getapplock @Resource=@Resource,@LockMode='Exclusive',@LockOwner='Transaction',@LockTimeout=5000;
   IF @Lock<0 BEGIN SET @FailReason=N'Blueprint inventory busy'; GOTO BlueprintFail; END;

   IF NOT EXISTS(SELECT 1 FROM dbo.tbl_Users WITH(UPDLOCK,HOLDLOCK) WHERE AccountNumber=@AccountNumber)
   BEGIN SET @FailReason=N'Unknown account owner'; GOTO BlueprintFail; END;

   IF @DryRun=0
   BEGIN
     IF NOT EXISTS(SELECT 1 FROM dbo.sdgo_mod_HangarBlueprintJob WITH(UPDLOCK,HOLDLOCK)
                   WHERE AccountNumber=@AccountNumber AND RequestId=@RequestId)
       INSERT dbo.sdgo_mod_HangarBlueprintJob(AccountNumber,RequestId,Mode)
       VALUES(@AccountNumber,@RequestId,@Mode);
     DECLARE @JobState varchar(12),@PrevCount int,@PrevGB bigint;
     SELECT @JobState=State,@PrevCount=DeletedCount,@PrevGB=GrantedGB
       FROM dbo.sdgo_mod_HangarBlueprintJob
       WHERE AccountNumber=@AccountNumber AND RequestId=@RequestId;
     IF @JobState='done'
     BEGIN
       SET @DeletedCount=ISNULL(@PrevCount,0);
       SET @GrantedGB=ISNULL(@PrevGB,0);
       SET @ResultCode=0;
       IF @Own=1 COMMIT TRANSACTION;
       RETURN;
     END;
     IF @JobState='failed'
     BEGIN
       SET @ResultCode=5;
       IF @Own=1 COMMIT TRANSACTION;
       RETURN;
     END;
   END;

   SELECT
     B.UserMixTreeItemNumber,
     B.MixTreeItemID,
     ISNULL(M.OutUnitID,0) AS OutUnitID,
     CONVERT(bigint,ISNULL(M.RepayPoint,0)) AS RepayPoint,
     CASE WHEN M.OutUnitID IS NOT NULL AND EXISTS(
       SELECT 1 FROM dbo.tbl_UserUnits U WITH(HOLDLOCK)
       WHERE U.AccountNumber=@AccountNumber AND U.UnitNumber=M.OutUnitID
         AND U.TimeLimit=0 AND U.RunOut=0 AND U.Forbidden=0
     ) THEN CONVERT(bit,1) ELSE CONVERT(bit,0) END AS OwnedTarget,
     COUNT(*) OVER (PARTITION BY B.MixTreeItemID) AS TotalCopies,
     ROW_NUMBER() OVER (PARTITION BY B.MixTreeItemID ORDER BY B.UserMixTreeItemNumber ASC) AS CopyRank
   INTO #AllBlueprints
   FROM dbo.tbl_UserMixTreeItems B WITH(UPDLOCK,HOLDLOCK)
   JOIN dbo.tbl_MixTreeFile M ON M.Idx=B.MixTreeItemID
   WHERE B.AccountNumber=@AccountNumber;

   SELECT
     UserMixTreeItemNumber,
     MixTreeItemID,
     OutUnitID,
     RepayPoint,
     OwnedTarget,
     TotalCopies
   INTO #SelectedBlueprints
   FROM #AllBlueprints
   WHERE
     (@Mode='duplicates_keep1' AND CopyRank>@KeepCopies)
     OR (@Mode='owned_unit' AND OwnedTarget=1)
     OR (@Mode='both' AND (OwnedTarget=1 OR CopyRank>@KeepCopies));

   IF EXISTS(SELECT 1 FROM #SelectedBlueprints WHERE RepayPoint<0)
   BEGIN SET @FailReason=N'Negative blueprint refund refused'; GOTO BlueprintFail; END;

   DECLARE @ActualCount int,@ActualGB bigint;
   SELECT @ActualCount=COUNT(*),@ActualGB=ISNULL(SUM(RepayPoint),0) FROM #SelectedBlueprints;

   IF @DryRun=1
   BEGIN
     SET @DeletedCount=@ActualCount;
     SET @GrantedGB=@ActualGB;
     SET @ResultCode=0;
     SELECT UserMixTreeItemNumber,MixTreeItemID,OutUnitID,RepayPoint,OwnedTarget,TotalCopies
       FROM #SelectedBlueprints
       ORDER BY MixTreeItemID ASC,UserMixTreeItemNumber ASC;
     IF @Own=1 COMMIT TRANSACTION;
     RETURN;
   END;

   IF @ActualCount<>@ExpectedCount OR @ActualGB<>@ExpectedGB OR @ActualCount<=0
   BEGIN SET @FailReason=N'Blueprint inventory changed since preview'; GOTO BlueprintFail; END;

   IF @ActualGB>0 AND NOT EXISTS(
     SELECT 1 FROM __BILLING_DB__.dbo.tbls_AccountPocket WITH(UPDLOCK,HOLDLOCK)
     WHERE f_idx=@AccountNumber AND f_GP<=2147483647-@ActualGB
   )
   BEGIN SET @FailReason=N'GB wallet unavailable or overflow'; GOTO BlueprintFail; END;

   SELECT B.UserMixTreeItemNumber,B.MixTreeItemID
     INTO #UnselectedBefore
     FROM dbo.tbl_UserMixTreeItems B WITH(UPDLOCK,HOLDLOCK)
     WHERE B.AccountNumber=@AccountNumber
       AND B.UserMixTreeItemNumber NOT IN (SELECT UserMixTreeItemNumber FROM #SelectedBlueprints);

   DECLARE @Ses int=@@SPID;
   DECLARE @App nvarchar(128)=LEFT(ISNULL(APP_NAME(),N''),128);
   DECLARE @Host nvarchar(128)=LEFT(ISNULL(HOST_NAME(),N''),128);
   INSERT dbo.sdgo_mod_HangarBlueprintDeleteAudit
     (DeletedUtc,SessionId,ClientApplication,ClientHost,RequestId,AccountNumber,
      UserMixTreeItemNumber,MixTreeItemID,OutUnitID,RepayPoint)
   SELECT SYSUTCDATETIME(),@Ses,@App,@Host,@RequestId,@AccountNumber,
          UserMixTreeItemNumber,MixTreeItemID,OutUnitID,CONVERT(int,RepayPoint)
   FROM #SelectedBlueprints;

   DECLARE @Uid bigint,@MixId int,@ExpectedRowRepay bigint;
   DECLARE @Out1 int,@Out2 int,@OutRepay int,@Out4 smallint,@Ret int;
   DECLARE SelectedBps CURSOR LOCAL STATIC READ_ONLY FOR
     SELECT UserMixTreeItemNumber,MixTreeItemID,RepayPoint
     FROM #SelectedBlueprints
     ORDER BY UserMixTreeItemNumber;
   OPEN SelectedBps;
   FETCH NEXT FROM SelectedBps INTO @Uid,@MixId,@ExpectedRowRepay;
   WHILE @@FETCH_STATUS=0
   BEGIN
     SET @Ret=-1;
     SET @OutRepay=0;
     EXEC dbo.sp_DeleteUserMixTreeItem @AccountNumber,@Uid,0,
       @Out1 OUTPUT,@Out2 OUTPUT,@OutRepay OUTPUT,@Out4 OUTPUT,@Ret OUTPUT;
     IF @Ret<>0 OR ISNULL(@OutRepay,0)<>@ExpectedRowRepay
     BEGIN
       SET @FailReason=N'Native blueprint delete rejected batch';
       BREAK;
     END;
     FETCH NEXT FROM SelectedBps INTO @Uid,@MixId,@ExpectedRowRepay;
   END;
   CLOSE SelectedBps;
   DEALLOCATE SelectedBps;
   IF @FailReason IS NOT NULL GOTO BlueprintFail;

   IF EXISTS(
     SELECT 1 FROM dbo.tbl_UserMixTreeItems B JOIN #SelectedBlueprints S
       ON S.UserMixTreeItemNumber=B.UserMixTreeItemNumber
     WHERE B.AccountNumber=@AccountNumber
   )
   BEGIN SET @FailReason=N'Selected blueprint remained after delete'; GOTO BlueprintFail; END;

   IF EXISTS(
     SELECT UserMixTreeItemNumber,MixTreeItemID FROM #UnselectedBefore
     EXCEPT
     SELECT UserMixTreeItemNumber,MixTreeItemID FROM dbo.tbl_UserMixTreeItems WHERE AccountNumber=@AccountNumber
   ) OR EXISTS(
     SELECT UserMixTreeItemNumber,MixTreeItemID FROM dbo.tbl_UserMixTreeItems WHERE AccountNumber=@AccountNumber
     EXCEPT
     SELECT UserMixTreeItemNumber,MixTreeItemID FROM #UnselectedBefore
   )
   BEGIN SET @FailReason=N'Unselected blueprints changed unexpectedly'; GOTO BlueprintFail; END;

   IF @ActualGB>0
   BEGIN
     UPDATE __BILLING_DB__.dbo.tbls_AccountPocket WITH(UPDLOCK,HOLDLOCK)
       SET f_GP=f_GP+CONVERT(int,@ActualGB)
       WHERE f_idx=@AccountNumber AND f_GP<=2147483647-@ActualGB;
     IF @@ROWCOUNT<>1 BEGIN SET @FailReason=N'GB wallet credit failed'; GOTO BlueprintFail; END;
   END;

   UPDATE dbo.sdgo_mod_HangarBlueprintJob
     SET State='done',DeletedCount=@ActualCount,GrantedGB=@ActualGB,CompletedUtc=SYSUTCDATETIME()
     WHERE AccountNumber=@AccountNumber AND RequestId=@RequestId;

   SET @DeletedCount=@ActualCount;
   SET @GrantedGB=@ActualGB;
   SET @ResultCode=0;
   SET @ErrorMessage=N'';
   IF @Own=1 COMMIT TRANSACTION;
   RETURN;

 BlueprintFail:
   IF @Own=1 AND XACT_STATE()<>0 ROLLBACK TRANSACTION;
   ELSE IF @Own=0 AND XACT_STATE()=1 ROLLBACK TRANSACTION SDGO_BlueprintCleanup;
   IF @DryRun=0 AND XACT_STATE()<>-1
   BEGIN
     IF @Own=1 BEGIN TRANSACTION;
     IF EXISTS(SELECT 1 FROM dbo.sdgo_mod_HangarBlueprintJob WHERE AccountNumber=@AccountNumber AND RequestId=@RequestId AND State<>'done')
       UPDATE dbo.sdgo_mod_HangarBlueprintJob
         SET State='failed',LastError=@FailReason,CompletedUtc=SYSUTCDATETIME()
         WHERE AccountNumber=@AccountNumber AND RequestId=@RequestId;
     ELSE IF NOT EXISTS(SELECT 1 FROM dbo.sdgo_mod_HangarBlueprintJob WHERE AccountNumber=@AccountNumber AND RequestId=@RequestId)
       INSERT dbo.sdgo_mod_HangarBlueprintJob(AccountNumber,RequestId,Mode,State,LastError,CompletedUtc)
       VALUES(@AccountNumber,@RequestId,@Mode,'failed',@FailReason,SYSUTCDATETIME());
     IF @Own=1 AND @@TRANCOUNT>0 COMMIT TRANSACTION;
   END;
   SET @DeletedCount=0;
   SET @GrantedGB=0;
   SET @ResultCode=3;
   SET @ErrorMessage=ISNULL(@FailReason,N'Blueprint cleanup failed');
   RETURN;
 END TRY
 BEGIN CATCH
   DECLARE @Err nvarchar(200)=LEFT(ERROR_MESSAGE(),200);
   IF @Own=1 AND XACT_STATE()<>0 ROLLBACK TRANSACTION;
   ELSE IF @Own=0 AND XACT_STATE()=1 ROLLBACK TRANSACTION SDGO_BlueprintCleanup;
   IF @Own=0 AND XACT_STATE()=-1
   BEGIN
     RAISERROR(@Err,16,1);
     RETURN;
   END;
   IF @DryRun=0 AND XACT_STATE()<>-1
   BEGIN
     IF @Own=1 BEGIN TRANSACTION;
     IF EXISTS(SELECT 1 FROM dbo.sdgo_mod_HangarBlueprintJob WHERE AccountNumber=@AccountNumber AND RequestId=@RequestId AND State<>'done')
       UPDATE dbo.sdgo_mod_HangarBlueprintJob
         SET State='failed',LastError=@Err,CompletedUtc=SYSUTCDATETIME()
         WHERE AccountNumber=@AccountNumber AND RequestId=@RequestId;
     ELSE IF NOT EXISTS(SELECT 1 FROM dbo.sdgo_mod_HangarBlueprintJob WHERE AccountNumber=@AccountNumber AND RequestId=@RequestId)
       INSERT dbo.sdgo_mod_HangarBlueprintJob(AccountNumber,RequestId,Mode,State,LastError,CompletedUtc)
       VALUES(@AccountNumber,@RequestId,@Mode,'failed',@Err,SYSUTCDATETIME());
     IF @Own=1 AND @@TRANCOUNT>0 COMMIT TRANSACTION;
   END;
   SET @DeletedCount=0;
   SET @GrantedGB=0;
   SET @ResultCode=3;
   SET @ErrorMessage=@Err;
 END CATCH;
END;
