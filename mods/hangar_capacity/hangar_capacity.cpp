#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include "sdgo/sdgo_api.h"
#include "sdgo/mod_settings.h"
#include "capacity_policy.h"
#include "oledb_session.h"

namespace {
namespace capacity = sdgo::hangar_capacity;
#pragma pack(push, 1)
struct CountArgs {
    std::int32_t account;
    std::int16_t rawExtra;
    std::int32_t procedureResult;
};
static_assert(sizeof(CountArgs) == 10 && offsetof(CountArgs, rawExtra) == 4 &&
              offsetof(CountArgs, procedureResult) == 6, "native capacity ABI changed");

struct PageArgs {
    std::int32_t returnValue;
    std::int32_t accountNumber;
    std::int32_t pageIdx;
    std::int64_t goUserUnitNum;
    std::int32_t retRowCount;
};
static_assert(sizeof(PageArgs) == 0x18 && offsetof(PageArgs, accountNumber) == 4 &&
              offsetof(PageArgs, pageIdx) == 8 && offsetof(PageArgs, goUserUnitNum) == 12 &&
              offsetof(PageArgs, retRowCount) == 20, "native page args ABI changed");

struct UnitRow {
    std::int64_t userUnitNumber;
    std::int32_t userUnitSlotNumber;
    std::int32_t unitNumber;
    std::uint8_t unitLevelNumber;
    std::int32_t unitKill;
    char stateSaleIntention[2];
    DBTIMESTAMP dateGet;
    std::int16_t termValidityUse;
    float curEnergy;
    std::int16_t unitColor[6];
    std::int32_t unitDecal[3];
    std::int16_t cubeMapLevel;
    std::int32_t unitBattle;
    std::int32_t skillPartId;
    DBTIMESTAMP dateEnd;
    std::int32_t categoryNumber;
    std::uint8_t shopUnit;
    std::uint8_t runOut;
    std::uint8_t forbidden;
    std::uint8_t timeLimit;
    std::int32_t shopItemTblIdx;
    std::int16_t battleShipCount;
    std::int32_t lapUnitExp;
    std::uint8_t normalMaxLv;
    std::uint8_t lockState;
    std::int16_t unitSkill[4];
    std::int16_t resetCnt;
    std::uint8_t unitClass;
    std::uint8_t unitClassMark;
    std::uint8_t composeExp;
    std::uint8_t composeRepair;
    std::uint8_t composeSkillReset;
};
static_assert(sizeof(UnitRow) == 0x82, "native unit row ABI changed");

struct SlotMoveArgs {
    std::int32_t returnValue;
    std::int32_t accountNumber;
    std::int64_t uid1;
    std::int32_t toSlot1;
    std::int64_t uid2;
    std::int32_t toSlot2;
};
static_assert(sizeof(SlotMoveArgs) == 0x20 && offsetof(SlotMoveArgs, accountNumber) == 4 &&
              offsetof(SlotMoveArgs, uid1) == 8 && offsetof(SlotMoveArgs, toSlot1) == 16 &&
              offsetof(SlotMoveArgs, uid2) == 20 && offsetof(SlotMoveArgs, toSlot2) == 28,
              "native slot move args ABI changed");
#pragma pack(pop)
using GetCountFn = int(__thiscall*)(void*, void*, CountArgs*);
using GetPageFn = int(__thiscall*)(void*, void*, PageArgs*, UnitRow*, int, int*);
using ChgSlotFn = int(__thiscall*)(void*, void*, SlotMoveArgs*);
GetCountFn g_original = nullptr;
GetPageFn g_origGetPage = nullptr;
ChgSlotFn g_origChgSlot = nullptr;
const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
std::wstring g_database;
int g_lockTimeout = 1000;
unsigned g_queryTimeout = 3;
capacity::PolicyLimits g_limits{};
std::atomic<unsigned> g_errors{0};
std::atomic<bool> g_announced{false};

struct LastError {
    DWORD value = GetLastError();
    ~LastError() { SetLastError(value); }
    void BeforeNative() const { SetLastError(value); }
    void AfterNative() { value = GetLastError(); }
};
bool ReadAccount(const CountArgs* input, std::int32_t* account) {
    __try { if (!input) return false; std::memcpy(account, input, sizeof(*account)); return *account > 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool ReadExtra(const CountArgs* input, std::int16_t* extra) {
    __try { if (!input) return false; std::memcpy(extra, reinterpret_cast<const BYTE*>(input) + 4, sizeof(*extra)); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool EnsureNativeCapacity(
    void* connection,
    std::int32_t account,
    capacity::PolicyFailure* failure) {
    if (failure)
        *failure = {};
    const auto sql = capacity::MakeEnsureSql(g_database, account, g_lockTimeout, g_limits);
    if (!sql) {
        capacity::SetPolicyFailure(
            failure,
            capacity::PolicyPhase::kEnsure,
            capacity::PolicyStage::kPolicyBuild,
            E_INVALIDARG);
        return false;
    }
    capacity::PolicySession session(g_queryTimeout);
    if (!session.Open(connection) || !session.Ensure(*sql)) {
        if (failure)
            *failure = session.Failure();
        return false;
    }
    return true;
}
using EnsureFn = bool (*)(
    void*, std::int32_t, capacity::PolicyFailure*);
EnsureFn g_ensure = &EnsureNativeCapacity; // fixture injection; never exported
void Failed(capacity::PolicyFailure failure) noexcept {
    try {
        if (failure.stage == capacity::PolicyStage::kNone)
            failure = capacity::PolicyFailure{
                capacity::PolicyPhase::kEnsure,
                capacity::PolicyStage::kException,
                E_UNEXPECTED};
        if (g_errors.fetch_add(1) < 5 && g_api && g_api->Log)
            g_api->Log(
                g_mod,
                SDGO_LOG_ERROR,
                "hangar capacity policy unavailable phase=%s stage=%s hr=0x%08lX; native getter not called",
                capacity::PolicyPhaseName(failure.phase),
                capacity::PolicyStageName(failure.stage),
                static_cast<unsigned long>(
                    static_cast<std::uint32_t>(failure.hr)));
    } catch (...) {}
}
int __fastcall GetCount(void* self, void*, void* connection, CountArgs* args) {
    LastError error;
    std::int32_t account = 0;
    if (!ReadAccount(args, &account)) {
        Failed(capacity::PolicyFailure{
            capacity::PolicyPhase::kInput,
            capacity::PolicyStage::kAccount,
            E_INVALIDARG});
        return 1;
    }
    if (!connection) {
        Failed(capacity::PolicyFailure{
            capacity::PolicyPhase::kInput,
            capacity::PolicyStage::kConnection,
            E_POINTER});
        return 1;
    }
    bool ensured = false;
    capacity::PolicyFailure failure{};
    try {
        ensured = g_ensure(connection, account, &failure);
    } catch (...) {
        ensured = false;
        failure = capacity::PolicyFailure{
            capacity::PolicyPhase::kEnsure,
            capacity::PolicyStage::kException,
            E_UNEXPECTED};
    }
    if (!ensured) {
        Failed(failure);
        return 1;
    }
    error.BeforeNative();
    const int result = g_original(self, connection, args);
    error.AfterNative();
    if (result != 0) return result;
    std::int16_t extra = 0;
    const auto expectedExtra = static_cast<std::int16_t>(g_limits.minTotal - capacity::kBaseSlots);
    if (!ReadExtra(args, &extra) || extra < expectedExtra) {
        Failed(capacity::PolicyFailure{
            capacity::PolicyPhase::kNative,
            capacity::PolicyStage::kCapacityReadback,
            HRESULT_FROM_WIN32(ERROR_INVALID_DATA)});
        return 1;
    }
    try {
        if (!g_announced.exchange(true) && g_api && g_api->Log)
            g_api->Log(g_mod, SDGO_LOG_INFO, "capacity policy verified: %d..%d dynamic slots (headroom %d), original account data retained", g_limits.minTotal, g_limits.maxTotal, g_limits.headroom);
    } catch (...) {}
    return result;
}

template<class T>
bool SafeCopyOut(T* dst, const T& src) {
    __try {
        if (!dst) return false;
        std::memcpy(dst, &src, sizeof(T));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template<class T>
bool SafeCopyIn(const T* src, T* dst) {
    __try {
        if (!src) return false;
        std::memcpy(dst, src, sizeof(T));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool BindUnitRowAccessor(IAccessor* access, HACCESSOR& handle) {
    struct ColumnDesc { DBTYPE type; DBLENGTH size; DBLENGTH offset; };
    static constexpr ColumnDesc kCols[] = {
        {DBTYPE_I8, 8, offsetof(UnitRow, userUnitNumber)},
        {DBTYPE_I4, 4, offsetof(UnitRow, userUnitSlotNumber)},
        {DBTYPE_I4, 4, offsetof(UnitRow, unitNumber)},
        {DBTYPE_UI1, 1, offsetof(UnitRow, unitLevelNumber)},
        {DBTYPE_I4, 4, offsetof(UnitRow, unitKill)},
        {DBTYPE_STR, 2, offsetof(UnitRow, stateSaleIntention)},
        {DBTYPE_DBTIMESTAMP, 16, offsetof(UnitRow, dateGet)},
        {DBTYPE_I2, 2, offsetof(UnitRow, termValidityUse)},
        {DBTYPE_R4, 4, offsetof(UnitRow, curEnergy)},
        {DBTYPE_I2, 2, offsetof(UnitRow, unitColor[0])},
        {DBTYPE_I2, 2, offsetof(UnitRow, unitColor[1])},
        {DBTYPE_I2, 2, offsetof(UnitRow, unitColor[2])},
        {DBTYPE_I2, 2, offsetof(UnitRow, unitColor[3])},
        {DBTYPE_I2, 2, offsetof(UnitRow, unitColor[4])},
        {DBTYPE_I2, 2, offsetof(UnitRow, unitColor[5])},
        {DBTYPE_I4, 4, offsetof(UnitRow, unitDecal[0])},
        {DBTYPE_I4, 4, offsetof(UnitRow, unitDecal[1])},
        {DBTYPE_I4, 4, offsetof(UnitRow, unitDecal[2])},
        {DBTYPE_I2, 2, offsetof(UnitRow, cubeMapLevel)},
        {DBTYPE_I4, 4, offsetof(UnitRow, unitBattle)},
        {DBTYPE_I4, 4, offsetof(UnitRow, skillPartId)},
        {DBTYPE_DBTIMESTAMP, 16, offsetof(UnitRow, dateEnd)},
        {DBTYPE_I4, 4, offsetof(UnitRow, categoryNumber)},
        {DBTYPE_UI1, 1, offsetof(UnitRow, shopUnit)},
        {DBTYPE_UI1, 1, offsetof(UnitRow, runOut)},
        {DBTYPE_UI1, 1, offsetof(UnitRow, forbidden)},
        {DBTYPE_UI1, 1, offsetof(UnitRow, timeLimit)},
        {DBTYPE_I4, 4, offsetof(UnitRow, shopItemTblIdx)},
        {DBTYPE_I2, 2, offsetof(UnitRow, battleShipCount)},
        {DBTYPE_I4, 4, offsetof(UnitRow, lapUnitExp)},
        {DBTYPE_UI1, 1, offsetof(UnitRow, normalMaxLv)},
        {DBTYPE_UI1, 1, offsetof(UnitRow, lockState)},
        {DBTYPE_I2, 2, offsetof(UnitRow, unitSkill[0])},
        {DBTYPE_I2, 2, offsetof(UnitRow, unitSkill[1])},
        {DBTYPE_I2, 2, offsetof(UnitRow, unitSkill[2])},
        {DBTYPE_I2, 2, offsetof(UnitRow, unitSkill[3])},
        {DBTYPE_I2, 2, offsetof(UnitRow, resetCnt)},
        {DBTYPE_UI1, 1, offsetof(UnitRow, unitClass)},
        {DBTYPE_UI1, 1, offsetof(UnitRow, unitClassMark)},
        {DBTYPE_UI1, 1, offsetof(UnitRow, composeExp)},
        {DBTYPE_UI1, 1, offsetof(UnitRow, composeRepair)},
        {DBTYPE_UI1, 1, offsetof(UnitRow, composeSkillReset)},
    };
    static_assert(sizeof(kCols) / sizeof(kCols[0]) == 42, "column count mismatch");
    DBBINDING bindings[42]{};
    DBBINDSTATUS statuses[42]{};
    for (std::size_t i = 0; i < 42; ++i) {
        bindings[i].iOrdinal = static_cast<DBORDINAL>(i + 1);
        bindings[i].obValue = kCols[i].offset;
        bindings[i].dwPart = DBPART_VALUE;
        bindings[i].dwMemOwner = DBMEMOWNER_CLIENTOWNED;
        bindings[i].wType = kCols[i].type;
        bindings[i].cbMaxLen = kCols[i].size;
    }
    return SUCCEEDED(access->CreateAccessor(DBACCESSOR_ROWDATA, 42, bindings, sizeof(UnitRow), &handle, statuses));
}

bool ExecuteGetPageV2Sql(
    void* connection,
    PageArgs& args,
    UnitRow* outRows,
    int maxRows,
    int& fetchedRows,
    capacity::PolicyFailure* failure) {
    fetchedRows = 0;
    if (args.pageIdx < 0 || args.pageIdx * 6 >= g_limits.maxTotal || maxRows <= 0 || maxRows > 6) {
        args.returnValue = 1;
        return true;
    }
    const auto database = capacity::detail::SqlLiteral(g_database);
    if (!database) {
        capacity::SetPolicyFailure(failure, capacity::PolicyPhase::kApply, capacity::PolicyStage::kPolicyBuild, E_INVALIDARG);
        return false;
    }
    const int minSlot = args.pageIdx * 6;
    const int maxSlot = (args.pageIdx + 1) * 6;
    std::wstring sql =
        L"DECLARE @hc_saved_opt int=@@OPTIONS; SET NOCOUNT ON;\n"
        L"IF DB_ID()<=4 OR DB_ID(" + *database + L") IS NULL OR DB_ID()<>DB_ID(" + *database + L") "
        L"RAISERROR(N'hangar capacity database identity mismatch',16,1);\n"
        L"SELECT GoUserUnitNum FROM dbo.tbl_Users WHERE AccountNumber=" + std::to_wstring(args.accountNumber) + L";\n"
        L"IF OBJECT_ID(N'dbo.sp_CheckUserUnitTimeLimit',N'P') IS NOT NULL BEGIN "
        L"DECLARE @rc_t int,@rv_t int; EXEC dbo.sp_CheckUserUnitTimeLimit " + std::to_wstring(args.accountNumber) + L",@rc_t OUTPUT,@rv_t OUTPUT; END;\n"
        L"SELECT TOP " + std::to_wstring(maxRows) +
        L" UserUnitNumber,UserUnitSlotNumber,UnitNumber,ISNULL(UnitLevelNumber,1),ISNULL(UnitKill,0),"
        L"ISNULL(StateSaleIntention,'N'),CONVERT(datetime,ISNULL(DateGet,'19000101')),ISNULL(TermValidityUse,0),CONVERT(real,ISNULL(CurEnergy,0)),"
        L"ISNULL(UnitColorNumber_1,0),ISNULL(UnitColorNumber_2,0),ISNULL(UnitColorNumber_3,0),"
        L"ISNULL(UnitColorNumber_4,0),ISNULL(UnitColorNumber_5,0),ISNULL(UnitColorNumber_6,0),"
        L"ISNULL(UnitDecalNumber_1,0),ISNULL(UnitDecalNumber_2,0),ISNULL(UnitDecalNumber_3,0),"
        L"ISNULL(CubeMapLevel,0),ISNULL(UnitBattle,0),ISNULL(SkillPartID,0),CONVERT(datetime,ISNULL(DateEnd,'19000101')),"
        L"ISNULL(CategoryNumber,0),ISNULL(ShopUnit,0),ISNULL(RunOut,0),ISNULL(Forbidden,0),ISNULL(TimeLimit,0),"
        L"ISNULL(ShopItemtblidx,0),ISNULL(BattleShipCount,0),ISNULL(LapUnitExp,0),ISNULL(Normal_MaxLv,0),ISNULL(LockState,0),"
        L"ISNULL(UnitSkill_1,0),ISNULL(UnitSkill_2,0),ISNULL(UnitSkill_3,0),ISNULL(UnitSkill_4,0),ISNULL(ResetCnt,0),"
        L"ISNULL(UnitClass,0),ISNULL(UnitClassMark,0),ISNULL(ComposeExp,0),ISNULL(ComposeRepair,0),ISNULL(ComposeSkillReset,0) "
        L"FROM dbo.tbl_UserUnits WHERE AccountNumber=" + std::to_wstring(args.accountNumber) +
        L" AND UserUnitSlotNumber>" + std::to_wstring(minSlot) +
        L" AND UserUnitSlotNumber<=" + std::to_wstring(maxSlot) +
        L" ORDER BY UserUnitSlotNumber ASC;\n"
        L"IF (@hc_saved_opt & 512)=0 SET NOCOUNT OFF;";

    bool hasUser = false;
    capacity::PolicySession session(g_queryTimeout);
    if (!session.Open(connection)) {
        if (failure) *failure = session.Failure();
        return false;
    }
    const bool ok = session.RunQuery(sql, [&](std::size_t idx, IRowset* rows, capacity::PolicyFailure& f) {
        capacity::ComPtr<IAccessor> access;
        if (FAILED(rows->QueryInterface(__uuidof(IAccessor), reinterpret_cast<void**>(access.put())))) {
            f = {capacity::PolicyPhase::kApply, capacity::PolicyStage::kAccessor, E_NOINTERFACE};
            return false;
        }
        if (idx == 0) {
            struct UserCell { DBSTATUS status; std::int64_t val; } cell{};
            DBBINDING b{};
            b.iOrdinal = 1; b.obStatus = offsetof(UserCell, status); b.obValue = offsetof(UserCell, val);
            b.dwPart = DBPART_VALUE | DBPART_STATUS; b.dwMemOwner = DBMEMOWNER_CLIENTOWNED;
            b.wType = DBTYPE_I8; b.cbMaxLen = sizeof(cell.val);
            HACCESSOR h = DB_NULL_HACCESSOR; DBBINDSTATUS st = DBBINDSTATUS_BADBINDINFO;
            if (FAILED(access->CreateAccessor(DBACCESSOR_ROWDATA, 1, &b, sizeof(cell), &h, &st))) {
                f = {capacity::PolicyPhase::kApply, capacity::PolicyStage::kCreateAccessor, E_FAIL};
                return false;
            }
            DBCOUNTITEM count = 0; HROW* data = nullptr;
            if (SUCCEEDED(rows->GetNextRows(DB_NULL_HCHAPTER, 0, 1, &count, &data)) && count == 1 && data) {
                if (SUCCEEDED(rows->GetData(data[0], h, &cell)) && cell.status == DBSTATUS_S_OK) {
                    args.goUserUnitNum = cell.val;
                    hasUser = true;
                }
            }
            if (count && data) rows->ReleaseRows(count, data, nullptr, nullptr, nullptr);
            CoTaskMemFree(data); access->ReleaseAccessor(h, nullptr);
            return true;
        }
        if (idx == 1 && hasUser) {
            HACCESSOR h = DB_NULL_HACCESSOR;
            if (!BindUnitRowAccessor(access.get(), h)) {
                f = {capacity::PolicyPhase::kApply, capacity::PolicyStage::kCreateAccessor, DB_E_BADBINDINFO};
                return false;
            }
            while (fetchedRows < maxRows) {
                DBCOUNTITEM count = 0; HROW* data = nullptr;
                const HRESULT hr = rows->GetNextRows(DB_NULL_HCHAPTER, 0, 1, &count, &data);
                if (FAILED(hr) || count == 0 || !data) {
                    CoTaskMemFree(data);
                    break;
                }
                UnitRow row{};
                const HRESULT ghr = rows->GetData(data[0], h, &row);
                rows->ReleaseRows(count, data, nullptr, nullptr, nullptr);
                CoTaskMemFree(data);
                if (FAILED(ghr)) {
                    access->ReleaseAccessor(h, nullptr);
                    f = {capacity::PolicyPhase::kApply, capacity::PolicyStage::kGetData, ghr};
                    return false;
                }
                if (!SafeCopyOut(&outRows[fetchedRows], row)) {
                    access->ReleaseAccessor(h, nullptr);
                    f = {capacity::PolicyPhase::kApply, capacity::PolicyStage::kGetData, E_POINTER};
                    return false;
                }
                ++fetchedRows;
            }
            access->ReleaseAccessor(h, nullptr);
        }
        return true;
    });
    if (!ok) {
        if (failure) *failure = session.Failure();
        return false;
    }
    args.returnValue = hasUser ? 0 : 1;
    args.retRowCount = fetchedRows;
    return true;
}

int __fastcall GetUnitPageV2(
    void* self, void*, void* connection, PageArgs* args, UnitRow* outRows, int maxRows, int* outFetchedRows) {
    LastError error;
    PageArgs localArgs{};
    if (!SafeCopyIn(args, &localArgs)) return 1;
    if (localArgs.pageIdx < 200) {
        error.BeforeNative();
        const int r = g_origGetPage(self, connection, args, outRows, maxRows, outFetchedRows);
        error.AfterNative();
        return r;
    }
    if (!connection || !outRows || !outFetchedRows || localArgs.accountNumber <= 0) return 1;
    int fetched = 0;
    capacity::PolicyFailure failure{};
    if (!ExecuteGetPageV2Sql(connection, localArgs, outRows, maxRows, fetched, &failure)) {
        Failed(failure);
        return 1;
    }
    if (!SafeCopyOut(args, localArgs) || !SafeCopyOut(outFetchedRows, fetched)) return 1;
    return localArgs.returnValue ? 1 : 0;
}

bool ExecuteChgSlotV3Sql(void* connection, SlotMoveArgs& args, capacity::PolicyFailure* failure) {
    const auto database = capacity::detail::SqlLiteral(g_database);
    if (!database) {
        capacity::SetPolicyFailure(failure, capacity::PolicyPhase::kApply, capacity::PolicyStage::kPolicyBuild, E_INVALIDARG);
        return false;
    }
    const std::wstring maxSlotText = std::to_wstring(g_limits.maxTotal);
    const std::wstring acctText = std::to_wstring(args.accountNumber);
    const std::wstring u1Text = std::to_wstring(args.uid1);
    const std::wstring s1Text = std::to_wstring(args.toSlot1);
    const std::wstring u2Text = std::to_wstring(args.uid2);
    const std::wstring s2Text = std::to_wstring(args.toSlot2);
    std::wstring sql =
        L"DECLARE @opt int=@@OPTIONS,@own bit=0,@locked bit=0,@ret int=106;\n"
        L"IF DB_ID()<=4 OR DB_ID(" + *database + L") IS NULL OR DB_ID()<>DB_ID(" + *database + L") RAISERROR(N'db mismatch',16,1);\n"
        L"BEGIN TRY SET NOCOUNT ON; SET XACT_ABORT ON;\n"
        L"DECLARE @v_acc int=" + acctText + L",@u1 bigint=" + u1Text + L",@s1 int=" + s1Text + L",@u2 bigint=" + u2Text + L",@s2 int=" + s2Text + L",@maxSlot int=" + maxSlotText + L";\n"
        L"IF OBJECT_ID(N'dbo.sp_LockUserUnits',N'P') IS NOT NULL BEGIN DECLARE @lr int; EXEC dbo.sp_LockUserUnits @v_acc,@lr OUTPUT; IF @lr<>0 BEGIN SET @ret=205; GOTO hc_done; END; SET @locked=1; END;\n"
        L"DECLARE @go bigint=0,@cur1 int=0,@cur2 int=0,@occ1 bigint=0,@occ2 bigint=0,@lk1 tinyint=0,@lk2 tinyint=0;\n"
        L"SELECT @go=GoUserUnitNum FROM dbo.tbl_Users WHERE AccountNumber=@v_acc;\n"
        L"IF @@ROWCOUNT=0 BEGIN SET @ret=11; GOTO hc_done; END;\n"
        L"IF @u2>0 BEGIN IF @u1=@u2 BEGIN SET @ret=102; GOTO hc_done; END; IF @s1=@s2 BEGIN SET @ret=103; GOTO hc_done; END; END;\n"
        L"IF @s1<1 OR @s1>@maxSlot BEGIN SET @ret=101; GOTO hc_done; END;\n"
        L"IF @u1=@go BEGIN SET @ret=104; GOTO hc_done; END;\n"
        L"SELECT @cur1=UserUnitSlotNumber,@lk1=ISNULL(LockState,0) FROM dbo.tbl_UserUnits WHERE AccountNumber=@v_acc AND UserUnitNumber=@u1;\n"
        L"IF @@ROWCOUNT=0 BEGIN SET @ret=12; GOTO hc_done; END;\n"
        L"IF @cur1=@s1 BEGIN SET @ret=105; GOTO hc_done; END;\n"
        L"IF @lk1<>0 BEGIN SET @ret=106; GOTO hc_done; END;\n"
        L"SELECT @occ1=ISNULL(UserUnitNumber,0) FROM dbo.tbl_UserUnits WHERE AccountNumber=@v_acc AND UserUnitSlotNumber=@s1;\n"
        L"IF @u2>0 BEGIN\n"
        L"  IF @s2<1 OR @s2>@maxSlot BEGIN SET @ret=101; GOTO hc_done; END;\n"
        L"  IF @u2=@go BEGIN SET @ret=104; GOTO hc_done; END;\n"
        L"  SELECT @cur2=UserUnitSlotNumber,@lk2=ISNULL(LockState,0) FROM dbo.tbl_UserUnits WHERE AccountNumber=@v_acc AND UserUnitNumber=@u2;\n"
        L"  IF @@ROWCOUNT=0 BEGIN SET @ret=12; GOTO hc_done; END;\n"
        L"  IF @cur2=@s2 BEGIN SET @ret=105; GOTO hc_done; END;\n"
        L"  IF @lk2<>0 BEGIN SET @ret=106; GOTO hc_done; END;\n"
        L"  SELECT @occ2=ISNULL(UserUnitNumber,0) FROM dbo.tbl_UserUnits WHERE AccountNumber=@v_acc AND UserUnitSlotNumber=@s2;\n"
        L"END;\n"
        L"IF @u2<>@occ1 OR (@u2>0 AND @u1<>@occ2) BEGIN SET @ret=107; GOTO hc_done; END;\n"
        L"BEGIN TRANSACTION; SET @own=1;\n"
        L"IF @u2>0 BEGIN\n"
        L"  IF @cur2=@s1 OR @cur1=@s2 BEGIN\n"
        L"    DECLARE @tmp int=ISNULL((SELECT MAX(UserUnitSlotNumber) FROM dbo.tbl_UserUnits WHERE AccountNumber=@v_acc AND UserUnitSlotNumber>10000),10000)+1;\n"
        L"    UPDATE dbo.tbl_UserUnits SET UserUnitSlotNumber=@tmp WHERE AccountNumber=@v_acc AND UserUnitNumber=@u1 AND UserUnitSlotNumber=@cur1;\n"
        L"    IF @@ROWCOUNT<>1 RAISERROR(N'tmp move failed',16,1);\n"
        L"    SET @cur1=@tmp;\n"
        L"  END;\n"
        L"  UPDATE dbo.tbl_UserUnits SET UserUnitSlotNumber=@s2 WHERE AccountNumber=@v_acc AND UserUnitNumber=@u2 AND UserUnitSlotNumber=@cur2;\n"
        L"  IF @@ROWCOUNT<>1 RAISERROR(N'u2 move failed',16,1);\n"
        L"END;\n"
        L"UPDATE dbo.tbl_UserUnits SET UserUnitSlotNumber=@s1 WHERE AccountNumber=@v_acc AND UserUnitNumber=@u1 AND UserUnitSlotNumber=@cur1;\n"
        L"IF @@ROWCOUNT<>1 RAISERROR(N'u1 move failed',16,1);\n"
        L"COMMIT TRANSACTION; SET @own=0; SET @ret=0;\n"
        L"hc_done:\n"
        L"IF @locked=1 AND OBJECT_ID(N'dbo.sp_UnlockUserUnits',N'P') IS NOT NULL EXEC dbo.sp_UnlockUserUnits @v_acc;\n"
        L"IF (@opt & 16384)=0 SET XACT_ABORT OFF; IF (@opt & 512)=0 SET NOCOUNT OFF;\n"
        L"SELECT @ret;\n"
        L"END TRY BEGIN CATCH\n"
        L"IF @own=1 AND XACT_STATE()<>0 ROLLBACK TRANSACTION;\n"
        L"IF @locked=1 AND OBJECT_ID(N'dbo.sp_UnlockUserUnits',N'P') IS NOT NULL EXEC dbo.sp_UnlockUserUnits @v_acc;\n"
        L"IF (@opt & 16384)=0 SET XACT_ABORT OFF; IF (@opt & 512)=0 SET NOCOUNT OFF;\n"
        L"SELECT 1;\n"
        L"END CATCH;";

    std::int32_t spRet = 1;
    capacity::PolicySession session(g_queryTimeout);
    if (!session.Open(connection)) {
        if (failure) *failure = session.Failure();
        return false;
    }
    const bool ok = session.RunQuery(sql, [&](std::size_t idx, IRowset* rows, capacity::PolicyFailure&) {
        if (idx != 0) return true;
        capacity::ComPtr<IAccessor> access;
        if (FAILED(rows->QueryInterface(__uuidof(IAccessor), reinterpret_cast<void**>(access.put())))) return false;
        struct Cell { DBSTATUS st; std::int32_t v; } c{};
        DBBINDING b{};
        b.iOrdinal = 1; b.obStatus = offsetof(Cell, st); b.obValue = offsetof(Cell, v);
        b.dwPart = DBPART_VALUE | DBPART_STATUS; b.dwMemOwner = DBMEMOWNER_CLIENTOWNED;
        b.wType = DBTYPE_I4; b.cbMaxLen = sizeof(c.v);
        HACCESSOR h = DB_NULL_HACCESSOR; DBBINDSTATUS bs = DBBINDSTATUS_BADBINDINFO;
        if (FAILED(access->CreateAccessor(DBACCESSOR_ROWDATA, 1, &b, sizeof(c), &h, &bs))) return false;
        DBCOUNTITEM cnt = 0; HROW* data = nullptr;
        if (SUCCEEDED(rows->GetNextRows(DB_NULL_HCHAPTER, 0, 1, &cnt, &data)) && cnt == 1 && data) {
            if (SUCCEEDED(rows->GetData(data[0], h, &c)) && c.st == DBSTATUS_S_OK) spRet = c.v;
        }
        if (cnt && data) rows->ReleaseRows(cnt, data, nullptr, nullptr, nullptr);
        CoTaskMemFree(data); access->ReleaseAccessor(h, nullptr);
        return true;
    });
    if (!ok) {
        if (failure) *failure = session.Failure();
        return false;
    }
    args.returnValue = spRet;
    return true;
}

int __fastcall ChgUserUnitSlotV3(void* self, void*, void* connection, SlotMoveArgs* args) {
    LastError error;
    SlotMoveArgs localArgs{};
    if (!SafeCopyIn(args, &localArgs)) return 1;
    if (localArgs.toSlot1 <= capacity::kTargetTotal &&
        (localArgs.uid2 <= 0 || localArgs.toSlot2 <= capacity::kTargetTotal)) {
        error.BeforeNative();
        const int r = g_origChgSlot(self, connection, args);
        error.AfterNative();
        return r;
    }
    if (!connection || localArgs.accountNumber <= 0) return 1;
    capacity::PolicyFailure failure{};
    if (!ExecuteChgSlotV3Sql(connection, localArgs, &failure)) {
        Failed(failure);
        return 1;
    }
    if (!SafeCopyOut(args, localArgs)) return 1;
    if (localArgs.returnValue == 0) return 0;
    if (localArgs.returnValue == 2) return 0x3ef;
    if (localArgs.returnValue == 3) return 0x3f0;
    return 0x3e8;
}
bool ReadNumber(const sdgo::ModSettings& config, const char* key, const char* fallback,
                unsigned low, unsigned high, unsigned& result) {
    char text[24]{};
    const auto size = config.String(key, fallback, text, sizeof(text));
    if (!size || size >= sizeof(text) - 1) return false;
    unsigned value = 0;
    for (unsigned i = 0; i < size; ++i) {
        if (text[i] < '0' || text[i] > '9') return false;
        const auto digit = static_cast<unsigned>(text[i] - '0');
        if (value > high / 10 || (value == high / 10 && digit > high % 10)) return false;
        value = value * 10 + digit;
    }
    if (value < low) return false;
    result = value; return true;
}
} // namespace

SDGO_MOD_ENTRY {
    if (!api || api->version != SDGO_API_VERSION ||
        api->size < offsetof(SdgoApi, ModDirectory) + sizeof(api->ModDirectory) ||
        !api->Symbol || !api->HookCode || !api->Log || !api->ModDirectory || !api->SettingString) return 0;
    g_api = api; g_mod = mod;
    try {
        sdgo::ModSettings config(api, mod);
        unsigned lock = 0, query = 0, minTotal = 0, headroom = 0, maxTotal = 0;
        if (!ReadNumber(config, "LockTimeoutMs", "1000", 0, 5000, lock) ||
            !ReadNumber(config, "QueryTimeoutSeconds", "3", 1, 10, query) ||
            !ReadNumber(config, "MinTotalSlots", "1200", 1200, 6000, minTotal) ||
            !ReadNumber(config, "HeadroomSlots", "240", 0, 1200, headroom) ||
            !ReadNumber(config, "MaxTotalSlots", "3600", 1200, 6000, maxTotal) ||
            maxTotal < minTotal ||
            lock >= query * 1000) return 0;
        g_lockTimeout = static_cast<int>(lock); g_queryTimeout = query;
        g_limits = capacity::PolicyLimits{
            capacity::AlignSlotsUp(static_cast<int>(minTotal)),
            static_cast<int>(headroom),
            capacity::AlignSlotsUp(static_cast<int>(maxTotal))};
        if (g_limits.maxTotal > capacity::kMaxSupportedTotal)
            g_limits.maxTotal = capacity::kMaxSupportedTotal;
        if (g_limits.minTotal > g_limits.maxTotal)
            g_limits.minTotal = g_limits.maxTotal;
        wchar_t path[32768]{}, database[130]{};
        const DWORD pathLength = GetModuleFileNameW(nullptr, path, 32768);
        if (!pathLength || pathLength >= 32768) return 0;
        std::wstring ini(path);
        const auto dot = ini.find_last_of(L'.');
        if (dot == std::wstring::npos) return 0;
        ini.replace(dot, std::wstring::npos, L".ini");
        const auto count = GetPrivateProfileStringW(L"DB Game", L"DBName", L"", database, 130, ini.c_str());
        if (!count || count > 128) {
            api->Log(mod, SDGO_LOG_ERROR, "need [DB Game] DBName in the host INI; no database credentials are copied");
            return 0;
        }
        g_database.assign(database, count);
        if (!capacity::MakeEnsureSql(g_database, 1, g_lockTimeout, g_limits)) return 0;
        if (!api->Symbol(mod, "hangar.capacity.connection_command") ||
            !api->Symbol(mod, "hangar.capacity.args_layout") ||
            !api->Symbol(mod, "hangar.capacity.args_bindings") ||
            !api->Symbol(mod, "hangar.capacity.request_args")) return 0;
        if (!api->HookCode(mod, "hangar.capacity.get_count", reinterpret_cast<void*>(&GetCount),
                reinterpret_cast<void**>(&g_original))) return 0;
        if (api->Symbol(mod, "hangar.capacity.get_page_v2")) {
            if (!api->HookCode(mod, "hangar.capacity.get_page_v2", reinterpret_cast<void*>(&GetUnitPageV2),
                    reinterpret_cast<void**>(&g_origGetPage))) return 0;
        }
        if (api->Symbol(mod, "hangar.capacity.chg_slot_v3")) {
            if (!api->HookCode(mod, "hangar.capacity.chg_slot_v3", reinterpret_cast<void*>(&ChgUserUnitSlotV3),
                    reinterpret_cast<void**>(&g_origChgSlot))) return 0;
        }
        api->Log(mod, SDGO_LOG_INFO, "automatic expandable hangar policy registered (%d..%d slots, headroom %d)",
            g_limits.minTotal, g_limits.maxTotal, g_limits.headroom);
        return 1;
    } catch (...) { return 0; }
}
