#pragma once
#include "oc_session.h"
#include "sdgo/experience.h"

namespace sdgo::oc_custom::server {

// A single native-session batch holds all locks until the currency, cans and
// unit are settled. Only validated database names and decimal integers enter it.
inline std::wstring ExperienceSql(const std::wstring& billing, unsigned actor, const xp::Request& r) {
    const auto& s = r.before;
    using std::to_wstring;
    std::wstring sql =
        L"SET NOCOUNT ON; SET XACT_ABORT ON; DECLARE @actor int=" + to_wstring(actor) +
        L", @uid bigint=" + to_wstring(s.uid) + L", @action int=" + to_wstring(static_cast<int>(r.action)) +
        L", @lv0 int=" + to_wstring(s.level) + L", @xp0 int=" + to_wstring(s.exp) +
        L", @gp0 int=" + to_wstring(s.gb) + L", @rental0 int=" + to_wstring(s.rental) +
        L"; DECLARE @p TABLE(i int PRIMARY KEY, size int, n int, wantFull int, wantEmpty int,"
        L" fullId int, emptyId int, stock int, blanks int); INSERT @p(i,size,n,wantFull,wantEmpty) VALUES ";
    for (int i = 0; i < 4; ++i) {
        if (i) sql += L",";
        sql += L"(" + to_wstring(i) + L"," + to_wstring(xp::sizes[i]) + L"," + to_wstring(r.counts[i]) +
               L"," + to_wstring(s.full[i]) + L"," + to_wstring(s.empty[i]) + L")";
    }
    sql += L"; DECLARE @t TABLE(lv int PRIMARY KEY, want int, cost int); INSERT @t(lv,want) VALUES ";
    for (int i = 0; i < xp::cap; ++i) {
        if (i) sql += L",";
        sql += L"(" + to_wstring(i+1) + L"," + to_wstring(s.costs[i]) + L")";
    }
    const auto pocket = L"[" + billing + L"].dbo.tbls_AccountPocket";
    sql += LR"sql(;
DECLARE @lv int, @xp int, @gp int, @rental int, @growth int, @d1 int, @d2 int, @rc int=0,
        @amount int, @min int, @cost int, @result int=0, @src int, @dst int, @n int, @i int=0,
        @left smallint, @item bigint, @expected int;
BEGIN TRY
 BEGIN TRAN;
 SELECT @lv=u.UnitLevelNumber,@xp=u.LapUnitExp,@rental=ISNULL(u.TimeLimit,1),
        @growth=b.UnitGrowIndex,@d1=g.DefaultSkill_1,@d2=g.DefaultSkill_2
 FROM dbo.tbl_UserUnits u WITH(UPDLOCK,HOLDLOCK)
 JOIN dbo.tbl_Units b WITH(HOLDLOCK) ON b.UnitNumber=u.UnitNumber
 LEFT JOIN dbo.tbl_UnitGraph g WITH(HOLDLOCK) ON g.GraphNumber=b.UnitGraph
 WHERE u.AccountNumber=@actor AND u.UserUnitNumber=@uid;
 IF @@ROWCOUNT<>1 OR @xp IS NULL OR @lv IS NULL GOTO invalid;
 SELECT @gp=f_GP FROM )sql" + pocket + LR"sql( WITH(UPDLOCK,HOLDLOCK) WHERE f_idx=@actor;
 IF @@ROWCOUNT<>1 OR @gp IS NULL OR @gp<0 GOTO invalid;
 UPDATE t SET cost=l.LapUnitExp FROM @t t JOIN dbo.tbl_UnitLevels l WITH(HOLDLOCK)
 ON l.UnitLevelIndex=@growth AND l.UnitLevelNumber=t.lv;
 IF EXISTS(SELECT 1 FROM @t WHERE cost IS NULL OR cost NOT BETWEEN 1 AND 10000000) GOTO invalid;

 -- Resolve the pair through the native catalogue, never an item id from the client.
 DECLARE @pairs TABLE(i int PRIMARY KEY, fullId int UNIQUE, emptyId int UNIQUE, allowed bit);
 INSERT @pairs
 SELECT p.i,f.EtcItemNumber,e.EtcItemNumber,
        CASE WHEN @lv BETWEEN f.UseMinLv AND f.UseMaxLv THEN 1 ELSE 0 END
 FROM @p p JOIN dbo.tbl_EtcItems e WITH(HOLDLOCK) ON e.Type=1 AND e.ExpSize=p.size
 JOIN dbo.tbl_EtcItems f WITH(HOLDLOCK) ON f.EtcItemNumber=e.LinkEtcItemNum AND f.Type=2 AND f.ExpSize=p.size;
 IF @@ROWCOUNT<>4 GOTO invalid;
 DECLARE @owned TABLE(id int PRIMARY KEY, kind int, qty int);
 INSERT @owned SELECT EtcItemNumber,ItemType,RemainCount FROM dbo.tbl_UserEtcItemView WITH(UPDLOCK,HOLDLOCK)
 WHERE AccountNumber=@actor AND EtcItemNumber IN(SELECT fullId FROM @pairs UNION ALL SELECT emptyId FROM @pairs);
 IF EXISTS(SELECT 1 FROM @owned WHERE qty IS NULL OR qty NOT BETWEEN 0 AND 9999) GOTO invalid;
 UPDATE p SET fullId=k.fullId,emptyId=k.emptyId,stock=ISNULL(f.qty,0),blanks=ISNULL(e.qty,0)
 FROM @p p JOIN @pairs k ON k.i=p.i
 LEFT JOIN @owned f ON f.id=k.fullId LEFT JOIN @owned e ON e.id=k.emptyId
 WHERE (f.id IS NULL OR f.kind=2) AND (e.id IS NULL OR e.kind=1);
 IF @@ROWCOUNT<>4 GOTO invalid;
 IF @action=0 GOTO finish;

 -- Reject stale confirmations, including a duplicate after a successful commit.
 IF @xp<>@xp0 OR @lv<>@lv0 OR @rental<>@rental0 OR @gp<>@gp0
 OR EXISTS(SELECT 1 FROM @p WHERE wantFull<>stock OR wantEmpty<>blanks)
 OR EXISTS(SELECT 1 FROM @t WHERE want<>cost)
 BEGIN SET @result=1; GOTO finish; END;
 SELECT @amount=SUM(n*size),@min=MIN(size) FROM @p WHERE n>0;
 IF ISNULL(@amount,0)<=0 OR @action NOT IN(1,2) OR EXISTS(SELECT 1 FROM @p WHERE n NOT BETWEEN 0 AND 9999) GOTO invalid;
 IF EXISTS(SELECT 1 FROM @p WHERE (@action=1 AND n>stock) OR (@action=2 AND (n>blanks OR stock+n>9999)))
 BEGIN SET @result=2; GOTO finish; END;
 IF @action=2
 BEGIN
   IF @gp<@amount BEGIN SET @result=3; GOTO finish; END;
   UPDATE )sql" + pocket + LR"sql( SET f_GP=f_GP-@amount WHERE f_idx=@actor AND f_GP=@gp AND f_GP>=@amount;
   IF @@ROWCOUNT<>1 GOTO invalid;
   SET @gp=@gp-@amount;
 END
 ELSE
 BEGIN
   IF @lv NOT BETWEEN 1 AND 11 OR @rental<>0 OR @xp<0 OR @xp>=(SELECT cost FROM @t WHERE lv=@lv)
      OR EXISTS(SELECT 1 FROM @p p JOIN @pairs k ON k.i=p.i WHERE p.n>0 AND k.allowed=0)
   BEGIN SET @result=4; GOTO finish; END;
   IF @xp+@amount-@min>=(SELECT SUM(cost) FROM @t WHERE lv BETWEEN @lv AND 11)
   BEGIN SET @result=5; GOTO finish; END;
   SET @xp=@xp+@amount;
   WHILE @lv<12
   BEGIN
     SELECT @cost=cost FROM @t WHERE lv=@lv;
     IF @xp<@cost BREAK;
     SET @xp=@xp-@cost;
     SET @lv=@lv+1;
   END;
   IF @lv=12 AND @xp>(SELECT cost FROM @t WHERE lv=12) GOTO invalid;
   IF @lv0=1 AND @lv>=2 AND (@d1 IS NULL OR @d2 IS NULL) GOTO invalid;
   UPDATE dbo.tbl_UserUnits SET UnitLevelNumber=@lv,LapUnitExp=@xp,
     UnitSkill_1=CASE WHEN @lv0=1 AND @lv>=2 AND ISNULL(UnitSkill_1,0)=0 THEN @d1 ELSE UnitSkill_1 END,
     UnitSkill_2=CASE WHEN @lv0=1 AND @lv>=2 AND ISNULL(UnitSkill_2,0)=0 THEN @d2 ELSE UnitSkill_2 END
   WHERE AccountNumber=@actor AND UserUnitNumber=@uid AND UnitLevelNumber=@lv0 AND LapUnitExp=@xp0;
   IF @@ROWCOUNT<>1 GOTO invalid;
 END;
 WHILE @i<4
 BEGIN
   SELECT @n=n,@src=CASE WHEN @action=2 THEN emptyId ELSE fullId END,@dst=fullId,
          @expected=CASE WHEN @action=2 THEN blanks ELSE stock END-n FROM @p WHERE i=@i;
   IF @n>0
   BEGIN
     EXEC @rc=dbo.sp_UseEtcItem @actor,@src,@n,@left OUTPUT;
     IF @rc<>0 OR ISNULL(@left,-1)<>@expected GOTO invalid;
     IF @action=2
     BEGIN
       SET @item=NULL;
       EXEC @rc=dbo.sp_CreateEtcItem @actor,@dst,@n,@item OUTPUT,@left OUTPUT;
       IF @rc<>0 OR ISNULL(@left,-1)<>(SELECT stock+n FROM @p WHERE i=@i) GOTO invalid;
     END;
   END;
   SET @i=@i+1;
 END;
 UPDATE @p SET stock=stock+CASE WHEN @action=2 THEN n ELSE -n END,
               blanks=blanks-CASE WHEN @action=2 THEN n ELSE 0 END;
 finish:
 COMMIT;
 SELECT @result,@lv,@xp,@gp,@rental;
 SELECT stock,blanks FROM @p ORDER BY i;
 SELECT cost FROM @t ORDER BY lv;
 RETURN;
 invalid:
 ROLLBACK;
 SELECT 6;
END TRY
BEGIN CATCH
 IF XACT_STATE()<>0 ROLLBACK;
 THROW;
END CATCH;
)sql";
    return sql;
}

inline bool Experience(Session& session, const std::wstring& billing, unsigned actor, const xp::Request& request,
                       xp::Reply& result) {
    ResultSets rows;
    if (!session.Query(ExperienceSql(billing, actor, request), &rows) ||
        rows.size() != 3 || rows[0].size() != 1 || rows[0][0].size() != 5 ||
        rows[1].size() != 4 || rows[2].size() != xp::cap) return false;
    auto& s = result.after;
    const auto& row = rows[0][0];
    s.uid = request.before.uid;
    result.result = static_cast<xp::Result>(Int64Or(row, 0, 6));
    s.level = static_cast<int>(Int64Or(row, 1));
    s.exp = static_cast<int>(Int64Or(row, 2, -1));
    s.gb = static_cast<int>(Int64Or(row, 3, -1));
    s.rental = static_cast<int>(Int64Or(row, 4, 1));
    for (int i = 0; i < 4; ++i) {
        s.full[i] = static_cast<int>(Int64Or(rows[1][i], 0, -1));
        s.empty[i] = static_cast<int>(Int64Or(rows[1][i], 1, -1));
    }
    for (int i = 0; i < xp::cap; ++i) s.costs[i] = static_cast<int>(Int64Or(rows[2][i], 0));
    return true;
}
} // namespace sdgo::oc_custom::server
