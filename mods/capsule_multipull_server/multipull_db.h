#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <oledb.h>
#include <oledberr.h>
#include <transact.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <limits>
#include <string>
#include <vector>

#include "sdgo/capsule_multipull_protocol.h"

namespace sdgo::capsule_multipull::server {

struct ServerSettings {
    bool enabled = true;
    std::uint8_t max_pull_count = static_cast<std::uint8_t>(kMaxPullCount);
    bool allow_activity = true;
    bool allow_ordinary = true;
    bool allow_coin = true;
    std::uint16_t max_dropbox_pending = 5000;
};

template <class T>
class ComPtr {
public:
    ComPtr() = default;
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    ~ComPtr() { Reset(); }
    T* Get() const noexcept { return value_; }
    T* operator->() const noexcept { return value_; }
    T** Put() noexcept {
        Reset();
        return &value_;
    }
    void Attach(T* ptr) noexcept {
        Reset();
        value_ = ptr;
    }
    void Reset() noexcept {
        if (value_) value_->Release();
        value_ = nullptr;
    }

private:
    T* value_ = nullptr;
};

using TextRow = std::vector<std::wstring>;
using TextRows = std::vector<TextRow>;
using ResultSets = std::vector<TextRows>;

inline bool BorrowNativeCommand(void* connection, ICommandText** output) noexcept {
    if (!output) return false;
    *output = nullptr;
    __try {
        auto* bytes = static_cast<BYTE*>(connection);
        if (!bytes || *reinterpret_cast<const LONG*>(bytes + 0x240) != 0) return false;
        auto* cmd = *reinterpret_cast<ICommandText**>(bytes + 0x08);
        if (!cmd) return false;
        cmd->AddRef();
        *output = cmd;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *output = nullptr;
        return false;
    }
}

class OleDbTransaction {
public:
    explicit OleDbTransaction(ITransactionLocal* tx) noexcept : tx_(tx) {}
    OleDbTransaction(const OleDbTransaction&) = delete;
    OleDbTransaction& operator=(const OleDbTransaction&) = delete;
    ~OleDbTransaction() { Abort(); }

    bool Begin() noexcept {
        if (!tx_ || active_) return false;
        ULONG level = 0;
        if (FAILED(tx_->StartTransaction(ISOLATIONLEVEL_READCOMMITTED, 0, nullptr, &level))) {
            return false;
        }
        active_ = true;
        return level == 1;
    }

    bool Commit() noexcept {
        if (!active_) return false;
        const HRESULT hr = tx_->Commit(FALSE, 0, 0);
        active_ = false;
        return SUCCEEDED(hr);
    }

    void Abort() noexcept {
        if (!active_) return;
        active_ = false;
        tx_->Abort(nullptr, FALSE, FALSE);
    }

private:
    ITransactionLocal* tx_ = nullptr;
    bool active_ = false;
};

class MultipullSession {
public:
    explicit MultipullSession(unsigned timeout_seconds = 30) noexcept
        : timeout_seconds_(timeout_seconds) {}

    bool Open(void* connection) noexcept {
        ComPtr<ICommandText> native;
        if (!BorrowNativeCommand(connection, native.Put())) return false;
        ComPtr<IGetDataSource> owner;
        if (FAILED(native->GetDBSession(__uuidof(IGetDataSource),
                                        reinterpret_cast<IUnknown**>(owner.Put()))) ||
            !owner.Get()) {
            return false;
        }
        ComPtr<IDBCreateSession> sessions;
        if (FAILED(owner->GetDataSource(__uuidof(IDBCreateSession),
                                        reinterpret_cast<IUnknown**>(sessions.Put()))) ||
            !sessions.Get()) {
            return false;
        }
        if (FAILED(sessions->CreateSession(nullptr, __uuidof(IDBCreateCommand),
                                           reinterpret_cast<IUnknown**>(commands_.Put()))) ||
            !commands_.Get()) {
            return false;
        }
        return SUCCEEDED(commands_->QueryInterface(
                   __uuidof(ITransactionLocal),
                   reinterpret_cast<void**>(transactions_.Put()))) &&
               transactions_.Get() != nullptr;
    }

    ITransactionLocal* TransactionInterface() const noexcept { return transactions_.Get(); }

    bool Query(const std::wstring& sql, ResultSets* output) noexcept {
        if (!output) return false;
        output->clear();
        ComPtr<ICommandText> cmd;
        if (!Create(sql, cmd)) return false;
        ComPtr<IMultipleResults> results;
        DBROWCOUNT affected = 0;
        const HRESULT hr = cmd->Execute(
            nullptr, __uuidof(IMultipleResults), nullptr, &affected,
            reinterpret_cast<IUnknown**>(results.Put()));
        if (FAILED(hr) || !results.Get()) return false;
        for (;;) {
            ComPtr<IRowset> rows;
            const HRESULT next = results->GetResult(
                nullptr, DBRESULTFLAG_DEFAULT, __uuidof(IRowset), &affected,
                reinterpret_cast<IUnknown**>(rows.Put()));
            if (next == DB_S_NORESULT) return true;
            if (FAILED(next)) return false;
            if (rows.Get()) {
                TextRows decoded;
                if (!ReadRows<2600>(rows.Get(), &decoded)) return false;
                output->push_back(std::move(decoded));
            }
        }
    }

    bool Execute(const std::wstring& sql) noexcept {
        ResultSets ignored;
        return Query(sql, &ignored);
    }

private:
    template <std::size_t Characters>
    struct TextCell {
        DBSTATUS status = DBSTATUS_E_UNAVAILABLE;
        DBLENGTH length = 0;
        wchar_t value[Characters]{};
    };

    bool Create(const std::wstring& sql, ComPtr<ICommandText>& cmd) noexcept {
        if (!commands_.Get() || sql.empty()) return false;
        if (FAILED(commands_->CreateCommand(
                nullptr, __uuidof(ICommandText),
                reinterpret_cast<IUnknown**>(cmd.Put()))) ||
            !cmd.Get()) {
            return false;
        }
        ComPtr<ICommandProperties> props;
        if (FAILED(cmd->QueryInterface(__uuidof(ICommandProperties),
                                       reinterpret_cast<void**>(props.Put()))) ||
            !props.Get()) {
            return false;
        }
        DBPROP prop{};
        prop.dwPropertyID = DBPROP_COMMANDTIMEOUT;
        prop.dwOptions = DBPROPOPTIONS_REQUIRED;
        prop.colid = DB_NULLID;
        prop.vValue.vt = VT_I4;
        prop.vValue.lVal = static_cast<LONG>(timeout_seconds_);
        DBPROPSET set{&prop, 1, DBPROPSET_ROWSET};
        if (FAILED(props->SetProperties(1, &set)) || prop.dwStatus != DBPROPSTATUS_OK) {
            return false;
        }
        return SUCCEEDED(cmd->SetCommandText(DBGUID_DBSQL, sql.c_str()));
    }

    template <std::size_t Characters>
    static bool ReadRows(IRowset* rows, TextRows* output) noexcept {
        using Cell = TextCell<Characters>;
        ComPtr<IColumnsInfo> cols;
        if (FAILED(rows->QueryInterface(__uuidof(IColumnsInfo),
                                        reinterpret_cast<void**>(cols.Put()))) ||
            !cols.Get()) {
            return false;
        }
        DBORDINAL colCount = 0;
        DBCOLUMNINFO* info = nullptr;
        OLECHAR* names = nullptr;
        const HRESULT infoHr = cols->GetColumnInfo(&colCount, &info, &names);
        CoTaskMemFree(names);
        if (FAILED(infoHr) || !colCount || colCount > 64 || !info) {
            CoTaskMemFree(info);
            return colCount == 0 && SUCCEEDED(infoHr);
        }
        std::vector<DBBINDING> bindings(colCount);
        std::vector<DBBINDSTATUS> statuses(colCount);
        for (DBORDINAL i = 0; i < colCount; ++i) {
            auto& b = bindings[i];
            b.iOrdinal = info[i].iOrdinal;
            b.obStatus = i * sizeof(Cell) + offsetof(Cell, status);
            b.obLength = i * sizeof(Cell) + offsetof(Cell, length);
            b.obValue = i * sizeof(Cell) + offsetof(Cell, value);
            b.dwPart = DBPART_STATUS | DBPART_LENGTH | DBPART_VALUE;
            b.dwMemOwner = DBMEMOWNER_CLIENTOWNED;
            b.eParamIO = DBPARAMIO_NOTPARAM;
            b.cbMaxLen = static_cast<DBLENGTH>(Characters * sizeof(wchar_t));
            b.wType = DBTYPE_WSTR;
        }
        CoTaskMemFree(info);

        ComPtr<IAccessor> accessorOwner;
        if (FAILED(rows->QueryInterface(
                __uuidof(IAccessor),
                reinterpret_cast<void**>(accessorOwner.Put()))) ||
            !accessorOwner.Get()) {
            return false;
        }
        HACCESSOR accessor = DB_NULL_HACCESSOR;
        const HRESULT accHr = accessorOwner->CreateAccessor(
            DBACCESSOR_ROWDATA, colCount, bindings.data(),
            static_cast<DBLENGTH>(colCount * sizeof(Cell)), &accessor, statuses.data());
        if (FAILED(accHr) || accessor == DB_NULL_HACCESSOR) {
            if (accessor != DB_NULL_HACCESSOR) {
                accessorOwner->ReleaseAccessor(accessor, nullptr);
            }
            return false;
        }

        std::vector<Cell> rowBuffer(colCount);
        bool ok = true;
        for (;;) {
            DBCOUNTITEM fetched = 0;
            HROW* handles = nullptr;
            const HRESULT next = rows->GetNextRows(
                DB_NULL_HCHAPTER, 0, 1, &fetched, &handles);
            if (next == DB_S_ENDOFROWSET) {
                if (handles) CoTaskMemFree(handles);
                break;
            }
            if (FAILED(next) || !fetched || !handles) {
                if (handles) CoTaskMemFree(handles);
                ok = false;
                break;
            }
            std::fill(rowBuffer.begin(), rowBuffer.end(), Cell{});
            const HRESULT dataHr = rows->GetData(handles[0], accessor, rowBuffer.data());
            rows->ReleaseRows(fetched, handles, nullptr, nullptr, nullptr);
            CoTaskMemFree(handles);
            if (FAILED(dataHr)) {
                ok = false;
                break;
            }
            TextRow decoded;
            decoded.reserve(colCount);
            for (DBORDINAL i = 0; i < colCount; ++i) {
                auto& cell = rowBuffer[i];
                if (cell.status == DBSTATUS_S_ISNULL) {
                    decoded.emplace_back();
                } else if (cell.status == DBSTATUS_S_OK ||
                           cell.status == DBSTATUS_S_TRUNCATED) {
                    cell.value[Characters - 1] = L'\0';
                    decoded.emplace_back(cell.value);
                } else {
                    ok = false;
                    break;
                }
            }
            if (!ok) break;
            output->push_back(std::move(decoded));
        }
        accessorOwner->ReleaseAccessor(accessor, nullptr);
        return ok;
    }

    unsigned timeout_seconds_ = 30;
    ComPtr<IDBCreateCommand> commands_;
    ComPtr<ITransactionLocal> transactions_;
};

inline bool ParseI64(const std::wstring& s, std::int64_t* out) noexcept {
    if (!out || s.empty()) return false;
    wchar_t* end = nullptr;
    const long long parsed = std::wcstoll(s.c_str(), &end, 10);
    if (!end || *end != L'\0') return false;
    *out = parsed;
    return true;
}

inline std::wstring Num(std::int64_t value) {
    return std::to_wstring(value);
}

inline std::wstring HexLiteral(const std::uint8_t* bytes, std::size_t len) {
    static constexpr wchar_t kHex[] = L"0123456789ABCDEF";
    std::wstring out = L"0x";
    out.reserve(2 + len * 2);
    for (std::size_t i = 0; i < len; ++i) {
        out.push_back(kHex[(bytes[i] >> 4u) & 0xFu]);
        out.push_back(kHex[bytes[i] & 0xFu]);
    }
    return out;
}

inline bool DecodeHexString(const std::wstring& text, std::vector<std::uint8_t>* out) noexcept {
    if (!out) return false;
    out->clear();
    if (text.size() < 2) return false;
    std::size_t start = 0;
    if (text[0] == L'0' && (text[1] == L'x' || text[1] == L'X')) start = 2;
    if ((text.size() - start) % 2 != 0) return false;
    auto nibble = [](wchar_t c, std::uint8_t* v) -> bool {
        if (c >= L'0' && c <= L'9') {
            *v = static_cast<std::uint8_t>(c - L'0');
            return true;
        }
        if (c >= L'a' && c <= L'f') {
            *v = static_cast<std::uint8_t>(c - L'a' + 10);
            return true;
        }
        if (c >= L'A' && c <= L'F') {
            *v = static_cast<std::uint8_t>(c - L'A' + 10);
            return true;
        }
        return false;
    };
    out->reserve((text.size() - start) / 2);
    for (std::size_t i = start; i < text.size(); i += 2) {
        std::uint8_t hi = 0;
        std::uint8_t lo = 0;
        if (!nibble(text[i], &hi) || !nibble(text[i + 1], &lo)) {
            out->clear();
            return false;
        }
        out->push_back(static_cast<std::uint8_t>((hi << 4u) | lo));
    }
    return !out->empty();
}

inline void AssignUtf16Name(const std::wstring& src, DrawItem* dst) noexcept {
    if (!dst) return;
    dst->name.fill(u'\0');
    std::size_t count = 0;
    for (std::size_t i = 0; i < src.size() && count < kMaxNameCodeUnits; ++i) {
        const std::uint16_t ch = static_cast<std::uint16_t>(src[i]);
        if (ch == 0) break;
        if (ch >= 0xD800u && ch <= 0xDBFFu) {
            if (i + 1 >= src.size() || count + 2 > kMaxNameCodeUnits) break;
            const std::uint16_t low = static_cast<std::uint16_t>(src[i + 1]);
            if (low < 0xDC00u || low > 0xDFFFu) continue;
            dst->name[count++] = static_cast<char16_t>(ch);
            dst->name[count++] = static_cast<char16_t>(low);
            ++i;
            continue;
        }
        if (ch >= 0xDC00u && ch <= 0xDFFFu) continue;
        dst->name[count++] = static_cast<char16_t>(ch);
    }
    dst->name_code_units = static_cast<std::uint8_t>(count);
}

inline std::atomic<bool>& MultipullSchemaVerifiedFlag() noexcept {
    static std::atomic<bool> verified{false};
    return verified;
}

inline bool EnsureMultipullSchema(MultipullSession& session) noexcept {
    if (MultipullSchemaVerifiedFlag().load(std::memory_order_acquire)) {
        return true;
    }
    const std::wstring sql =
        L"SET NOCOUNT ON; SET XACT_ABORT ON; "
        L"DECLARE @lk int; "
        L"EXEC @lk = sys.sp_getapplock @Resource=N'sdgo.capsule_multipull.schema.v1',"
        L"@LockMode='Exclusive',@LockOwner='Transaction',@LockTimeout=5000; "
        L"IF @lk < 0 RAISERROR('Multipull schema lock busy', 16, 1); "
        L"IF SCHEMA_ID(N'sdgo_capsule_multipull') IS NULL "
        L"EXEC(N'CREATE SCHEMA sdgo_capsule_multipull AUTHORIZATION dbo;'); "
        L"IF OBJECT_ID(N'sdgo_capsule_multipull.Requests', N'U') IS NULL "
        L"CREATE TABLE sdgo_capsule_multipull.Requests("
        L"AccountNumber int NOT NULL,"
        L"RequestId varbinary(16) NOT NULL,"
        L"MachineKind tinyint NOT NULL,"
        L"MachineId int NOT NULL,"
        L"ExpectedUnitPrice int NOT NULL,"
        L"ExpectedCurrency tinyint NOT NULL,"
        L"PullCount tinyint NOT NULL,"
        L"ReplyPayload varbinary(1200) NOT NULL,"
        L"CreatedUtc datetime2 NOT NULL DEFAULT SYSUTCDATETIME(),"
        L"CONSTRAINT PK_CapsuleMultipullRequests PRIMARY KEY CLUSTERED(AccountNumber, RequestId));";
    return session.Execute(sql);
}

inline std::uint8_t BuildCapabilityMask(
    MultipullSession& session,
    const ServerSettings& settings) noexcept {
    std::uint8_t mask = 0;
    if (settings.allow_activity) mask |= kCapabilityActivity;
    if (settings.allow_ordinary) mask |= kCapabilityOrdinary;
    if (settings.allow_coin) mask |= kCapabilityCoin;
    ResultSets sets;
    if (settings.allow_activity &&
        session.Query(
            L"SET NOCOUNT ON; SELECT CASE WHEN OBJECT_ID(N'sdgo_collection_capsule.State', N'U') IS NOT NULL "
            L"AND OBJECT_ID(N'sdgo_collection_capsule.Draw', N'P') IS NOT NULL "
            L"AND EXISTS(SELECT 1 FROM sdgo_collection_capsule.State WHERE Singleton=1 AND SchemaVersion=3 AND Enabled=1) "
            L"THEN 1 ELSE 0 END;",
            &sets) &&
        !sets.empty() && !sets[0].empty() && !sets[0][0].empty()) {
        std::int64_t flag = 0;
        if (ParseI64(sets[0][0][0], &flag) && flag == 1) {
            mask |= kCapabilityCollection;
        }
    }
    return mask;
}

// Use the same local day/Monday boundaries as the native collection draw.
// The early check avoids debiting and evaluating a partial batch for a known
// shortage. Draw still locks and enforces the quota on each award.
inline bool ReadQuota(MultipullSession& session, std::uint32_t actor,
                      std::uint32_t machine, std::uint16_t* hint) {
    ResultSets sets;
    const std::wstring sql =
        L"SET NOCOUNT ON; DECLARE @period varchar(4),@limit int=0,@d date; "
        L"SELECT @period=LimitPeriod,@limit=DrawLimit,"
        L"@d=CONVERT(date,DATEADD(minute,UtcOffsetMinutes,GETUTCDATE())) "
        L"FROM sdgo_collection_capsule.State WHERE Singleton=1 AND SchemaVersion=3 "
        L"AND Enabled=1 AND MachineID=" + Num(machine) + L"; "
        L"IF @period='week' SET @d=DATEADD(day,-(DATEDIFF(day,CONVERT(date,'19000101'),@d)%7),@d); "
        L"SELECT CASE WHEN @period IN ('day','week') THEN @limit ELSE 0 END, "
        L"ISNULL((SELECT DrawCount FROM sdgo_collection_capsule.DrawQuota "
        L"WHERE AccountNumber=" + Num(actor) + L" AND MachineID=" + Num(machine) +
        L" AND PeriodKind=@period AND PeriodStart=@d),0);";
    std::int64_t limit = 0, used = 0;
    if (!session.Query(sql, &sets) || sets.size() != 1 || sets[0].size() != 1 ||
        sets[0][0].size() < 2 || !ParseI64(sets[0][0][0], &limit) ||
        !ParseI64(sets[0][0][1], &used) || limit < 0 || used < 0 ||
        limit > 100000 || used > INT32_MAX) return false;
    *hint = QuotaHint(static_cast<std::uint32_t>(limit), static_cast<std::uint32_t>(used));
    return true;
}

inline DrawReply MakeErrorReply(
    const DrawRequest& req,
    MultipullResult code) noexcept {
    DrawReply reply{};
    reply.schema_version = kSchemaVersion;
    reply.flags = 0;
    reply.result_code = code;
    reply.machine_kind = req.machine_kind;
    reply.currency_type = req.expected_currency;
    reply.count = 0;
    reply.machine_id = req.machine_id;
    reply.total_cost = 0;
    reply.remaining_gp = kUnknownBalance;
    reply.remaining_coin = kUnknownBalance;
    reply.bonus_gp_granted = 0;
    reply.request_id = req.request_id;
    return reply;
}

inline void QueryBalancesBestEffort(
    MultipullSession& session,
    const std::wstring& billing_db,
    std::uint32_t account,
    std::uint32_t* out_gp,
    std::uint32_t* out_coin) noexcept {
    if (!out_gp || !out_coin) return;
    ResultSets sets;
    const std::wstring sql =
        L"SET NOCOUNT ON; "
        L"SELECT ISNULL((SELECT TOP 1 CONVERT(bigint, f_GP) FROM " +
        billing_db + L".dbo.tbls_AccountPocket WHERE f_idx=" + Num(account) +
        L"), -1) AS gp, "
        L"ISNULL((SELECT TOP 1 CONVERT(bigint, RemainCount) FROM dbo.tbl_UserEtcItemView "
        L"WHERE AccountNumber=" + Num(account) + L" AND EtcItemNumber=3240025), 0) AS coin;";
    if (session.Query(sql, &sets) && !sets.empty() && !sets[0].empty() && sets[0][0].size() >= 2) {
        std::int64_t gp = -1;
        std::int64_t coin = -1;
        if (ParseI64(sets[0][0][0], &gp) && gp >= 0 && gp <= 0x7FFFFFFFLL) {
            *out_gp = static_cast<std::uint32_t>(gp);
        }
        if (ParseI64(sets[0][0][1], &coin) && coin >= 0 && coin <= 0x7FFFFFFFLL) {
            *out_coin = static_cast<std::uint32_t>(coin);
        }
    }
}

inline void EnrichDropItemMetadata(
    MultipullSession& session,
    std::uint32_t item_category,
    DrawItem* item) noexcept {
    if (!item || !item_category) return;
    ResultSets sets;
    const std::wstring sql =
        L"SET NOCOUNT ON; "
        L"SELECT TOP 1 ISNULL(c.RefIndex, 0) AS unit_id, "
        L"ISNULL(u.UnitGradeNumber, 0) AS rank, "
        L"CAST(c.Name AS nvarchar(64)) AS cat_name "
        L"FROM dbo.tbl_ItemCategory c "
        L"LEFT JOIN dbo.tbl_Units u ON u.UnitNumber = c.RefIndex AND c.CatalogueID / 100000 = 11 "
        L"WHERE c.CatalogueID = " + Num(item_category) + L";";
    if (session.Query(sql, &sets) && !sets.empty() && !sets[0].empty() && sets[0][0].size() >= 3) {
        std::int64_t unit_id = 0;
        std::int64_t rank = 0;
        ParseI64(sets[0][0][0], &unit_id);
        ParseI64(sets[0][0][1], &rank);
        if (item_category / 100000u == 11u && unit_id > 0) {
            item->unit_number = static_cast<std::uint32_t>(unit_id);
            item->rank = static_cast<std::uint8_t>(std::clamp<std::int64_t>(rank, 0, 255));
            if (item->rank >= 3) item->item_flags |= kItemFlagHighRank;
        }
        AssignUtf16Name(sets[0][0][2], item);
    }
}

inline void EnrichUnitMetadata(
    MultipullSession& session,
    std::uint32_t unit_id,
    DrawItem* item) noexcept {
    if (!item || !unit_id) return;
    item->unit_number = unit_id;
    ResultSets sets;
    const std::wstring sql =
        L"SET NOCOUNT ON; "
        L"SELECT TOP 1 ISNULL(UnitGradeNumber, 0) AS rank, "
        L"CAST(ISNULL(UnitModelName, '') AS nvarchar(64)) AS unit_name "
        L"FROM dbo.tbl_Units WHERE UnitNumber = " + Num(unit_id) + L";";
    if (session.Query(sql, &sets) && !sets.empty() && !sets[0].empty() && sets[0][0].size() >= 2) {
        std::int64_t rank = 0;
        ParseI64(sets[0][0][0], &rank);
        item->rank = static_cast<std::uint8_t>(std::clamp<std::int64_t>(rank, 0, 255));
        if (item->rank >= 3) item->item_flags |= kItemFlagHighRank;
        AssignUtf16Name(sets[0][0][1], item);
    }
}

inline DrawReply ExecuteDrawTransaction(
    void* game_database,
    const std::wstring& billing_db,
    const ServerSettings& settings,
    std::uint32_t account,
    const DrawRequest& req,
    const char** fail_stage = nullptr) noexcept {
    if (fail_stage) *fail_stage = nullptr;
    auto failDb = [&](const char* stage) noexcept {
        if (fail_stage) *fail_stage = stage;
        return MakeErrorReply(req, MultipullResult::db_error);
    };
    if (!settings.enabled) return MakeErrorReply(req, MultipullResult::disabled);
    if (!account || !req.machine_id || !req.count ||
        req.count > settings.max_pull_count || req.count > kMaxPullCount ||
        wire::EmptyRequestId(req.request_id)) {
        return MakeErrorReply(req, MultipullResult::invalid_request);
    }
    if ((req.machine_kind == MachineKind::activity && !settings.allow_activity) ||
        (req.machine_kind == MachineKind::ordinary && !settings.allow_ordinary) ||
        (req.machine_kind == MachineKind::coin && !settings.allow_coin)) {
        return MakeErrorReply(req, MultipullResult::disabled);
    }

    MultipullSession session(45);
    if (!session.Open(game_database)) return failDb("open");

    OleDbTransaction tx(session.TransactionInterface());
    if (!tx.Begin()) return failDb("tx_begin");

    // SQLOLEDB defers BEGIN TRANSACTION until a statement reads a table;
    // touch sys.objects first so @@TRANCOUNT == 1 before DDL/applock.
    if (!session.Execute(
            L"SET NOCOUNT ON; SET XACT_ABORT ON; "
            L"DECLARE @obj int; "
            L"SELECT @obj=object_id FROM sys.objects WHERE object_id=OBJECT_ID(N'dbo.tbl_Users', N'U'); "
            L"IF @obj IS NULL OR @@TRANCOUNT <> 1 "
            L"RAISERROR('Native database transaction unavailable', 16, 1);")) {
        return failDb("tx_materialize");
    }

    if (!EnsureMultipullSchema(session)) return failDb("ensure_schema");

    // Serialize per-account multipull requests & purchases.
    if (!session.Execute(
            L"SET NOCOUNT ON; DECLARE @al int; "
            L"EXEC @al = sys.sp_getapplock @Resource=N'sdgo.capsule_multipull.account." +
            Num(account) + L"',@LockMode='Exclusive',@LockOwner='Transaction',@LockTimeout=5000;"
            L"IF @al < 0 RAISERROR('Account multipull lock busy', 16, 1);")) {
        return failDb("applock");
    }

    const std::wstring reqIdHex = HexLiteral(req.request_id.data(), req.request_id.size());
    ResultSets sets;
    if (!session.Query(
            L"SET NOCOUNT ON; "
            L"SELECT MachineKind, MachineId, ExpectedUnitPrice, ExpectedCurrency, PullCount, "
            L"sys.fn_varbintohexstr(ReplyPayload) "
            L"FROM sdgo_capsule_multipull.Requests WITH(UPDLOCK, HOLDLOCK) "
            L"WHERE AccountNumber=" + Num(account) + L" AND RequestId=" + reqIdHex + L";",
            &sets)) {
        return failDb("replay_select");
    }
    if (!sets.empty() && !sets[0].empty()) {
        const auto& row = sets[0][0];
        if (row.size() < 6) return failDb("replay_parse");
        std::int64_t mk = 0, mid = 0, pr = 0, cur = 0, cnt = 0;
        if (!ParseI64(row[0], &mk) || !ParseI64(row[1], &mid) ||
            !ParseI64(row[2], &pr) || !ParseI64(row[3], &cur) || !ParseI64(row[4], &cnt)) {
            return failDb("replay_parse");
        }
        if (mk != static_cast<std::int64_t>(req.machine_kind) ||
            mid != static_cast<std::int64_t>(req.machine_id) ||
            pr != static_cast<std::int64_t>(req.expected_unit_price) ||
            cur != static_cast<std::int64_t>(req.expected_currency) ||
            cnt != static_cast<std::int64_t>(req.count)) {
            return MakeErrorReply(req, MultipullResult::replayed_conflict);
        }
        std::vector<std::uint8_t> savedBytes;
        DrawReply replayed{};
        if (!DecodeHexString(row[5], &savedBytes) ||
            !wire::DecodeDrawReply(savedBytes.data(), savedBytes.size(), &replayed)) {
            return failDb("replay_decode");
        }
        replayed.flags |= kFlagReplay;
        if (!tx.Commit()) return failDb("tx_commit");
        MultipullSchemaVerifiedFlag().store(true, std::memory_order_release);
        return replayed;
    }

    // Verify account exists and lock dropbox/hangar order matching native flow.
    sets.clear();
    const wchar_t* priceTable = req.machine_kind == MachineKind::activity ? L"dbo.tbl_ItemMachinePrice"
                            : req.machine_kind == MachineKind::ordinary ? L"dbo.tbl_MachinePrice"
                                                                        : L"dbo.tbl_CoinMachinePrice";
    const std::wstring precheckSql =
        L"SET NOCOUNT ON; "
        L"SELECT ExpandSlotCount FROM dbo.tbl_Users WITH(UPDLOCK, HOLDLOCK) WHERE AccountNumber=" + Num(account) + L"; "
        L"SELECT COUNT(*) FROM dbo.tbl_UserDropItemBox WITH(UPDLOCK, HOLDLOCK) WHERE AccountNumber=" + Num(account) + L"; "
        L"SELECT COUNT(*) FROM dbo.tbl_UserUnits WITH(UPDLOCK, HOLDLOCK) WHERE AccountNumber=" + Num(account) + L"; "
        L"SELECT TOP 1 Price, Type, Disable FROM " + std::wstring(priceTable) + L" WITH(HOLDLOCK) WHERE MachineID=" +
        Num(req.machine_id) + L"; "
        L"SELECT CASE WHEN OBJECT_ID(N'sdgo_collection_capsule.State', N'U') IS NOT NULL "
        L"AND OBJECT_ID(N'sdgo_collection_capsule.Draw', N'P') IS NOT NULL "
        L"AND EXISTS(SELECT 1 FROM sdgo_collection_capsule.State WITH(HOLDLOCK) "
        L"WHERE Singleton=1 AND SchemaVersion=3 AND Enabled=1 AND MachineID=" + Num(req.machine_id) +
        L" AND PriceGP BETWEEN 1 AND 1000000000) THEN 1 ELSE 0 END;";
    if (!session.Query(precheckSql, &sets) || sets.size() != 5 || sets[0].empty()) {
        return failDb("precheck");
    }
    if (sets[3].empty() || sets[3][0].size() < 3) {
        return MakeErrorReply(req, MultipullResult::machine_unavailable);
    }

    std::int64_t expandSlots = 0, dropboxCount = 0, unitCount = 0;
    std::int64_t dbPrice = 0, dbType = 0, dbDisable = 1, isCollection = 0;
    if (!ParseI64(sets[0][0][0], &expandSlots) ||
        !ParseI64(sets[1][0][0], &dropboxCount) ||
        !ParseI64(sets[2][0][0], &unitCount) ||
        !ParseI64(sets[3][0][0], &dbPrice) ||
        !ParseI64(sets[3][0][1], &dbType) ||
        !ParseI64(sets[3][0][2], &dbDisable) ||
        sets[4].empty() || !ParseI64(sets[4][0][0], &isCollection)) {
        return failDb("precheck");
    }

    if (dbDisable != 0 || dbPrice <= 0) {
        return MakeErrorReply(req, MultipullResult::machine_unavailable);
    }
    if (dbType != 0 && dbType != 2) {
        return MakeErrorReply(req, MultipullResult::currency_mismatch);
    }
    if (static_cast<std::uint8_t>(dbType) != static_cast<std::uint8_t>(req.expected_currency)) {
        return MakeErrorReply(req, MultipullResult::currency_mismatch);
    }
    if (dbPrice != static_cast<std::int64_t>(req.expected_unit_price)) {
        return MakeErrorReply(req, MultipullResult::price_mismatch);
    }

    const std::int64_t totalCost64 = dbPrice * static_cast<std::int64_t>(req.count);
    if (totalCost64 <= 0 || totalCost64 > 0x7FFFFFFFLL) {
        return MakeErrorReply(req, MultipullResult::invalid_request);
    }
    const std::uint32_t totalCost = static_cast<std::uint32_t>(totalCost64);

    if (req.machine_kind == MachineKind::activity) {
        if (dropboxCount + static_cast<std::int64_t>(req.count) > settings.max_dropbox_pending) {
            return MakeErrorReply(req, MultipullResult::dropbox_full);
        }
    } else {
        isCollection = 0;
        const std::int64_t maxSlots = 24 + expandSlots;
        if (unitCount + static_cast<std::int64_t>(req.count) > maxSlots) {
            return MakeErrorReply(req, MultipullResult::hangar_full);
        }
    }

    std::uint32_t remainingGp = kUnknownBalance;
    std::uint32_t remainingCoin = kUnknownBalance;

    if (isCollection) {
        std::uint16_t hint = 0;
        if (!ReadQuota(session, account, req.machine_id, &hint)) return failDb("collection_quota");
        if (!AllowsCount(hint, req.count)) return MakeErrorReply(req, MultipullResult::quota_exceeded);
    }

    // Deduct totalCost once inside the shared SQL transaction.
    if (dbType == 0) {
        const int reasonEtc = req.machine_kind == MachineKind::activity ? 0x2731 : 0x2715;
        sets.clear();
        if (!session.Query(
                L"SET NOCOUNT ON; DECLARE @r int=-1,@b int=0; "
                L"EXEC " + billing_db + L".dbo.sp_PocketGP_IO @type=3,@s_idx=" + Num(account) +
                L",@s_GP=" + Num(totalCost) + L",@s_from=2,@s_etc=" + Num(reasonEtc) +
                L",@retVal=@r OUTPUT,@retGP=@b OUTPUT; "
                L"SELECT @r AS rval,@b AS bal;",
                &sets) ||
            sets.empty() || sets[0].empty() || sets[0][0].size() < 2) {
            return failDb("gp_deduct");
        }
        std::int64_t rval = -1, bal = 0;
        if (!ParseI64(sets[0][0][0], &rval) || !ParseI64(sets[0][0][1], &bal)) {
            return failDb("gp_deduct");
        }
        if (rval == 3) return MakeErrorReply(req, MultipullResult::insufficient_gp);
        if (rval != 0) return failDb("gp_deduct");
        if (bal >= 0 && bal <= 0x7FFFFFFFLL) remainingGp = static_cast<std::uint32_t>(bal);
    } else {
        sets.clear();
        if (!session.Query(
                L"SET NOCOUNT ON; DECLARE @r int=-1,@b int=0; "
                L"EXEC dbo.sp_GameCoin_IO @v_type=3,@v_AccountNum=" + Num(account) +
                L",@v_Coin=" + Num(totalCost) + L",@v_etc=0,"
                L"@v_retVal=@r OUTPUT,@v_retCoin=@b OUTPUT; "
                L"SELECT @r AS rval,@b AS bal;",
                &sets) ||
            sets.empty() || sets[0].empty() || sets[0][0].size() < 2) {
            return failDb("coin_deduct");
        }
        std::int64_t rval = -1, bal = 0;
        if (!ParseI64(sets[0][0][0], &rval) || !ParseI64(sets[0][0][1], &bal)) {
            return failDb("coin_deduct");
        }
        if (rval == 1 || rval == 3) return MakeErrorReply(req, MultipullResult::insufficient_coin);
        if (rval != 0) return failDb("coin_deduct");
        if (bal >= 0 && bal <= 0x7FFFFFFFLL) remainingCoin = static_cast<std::uint32_t>(bal);
    }

    DrawReply reply{};
    reply.schema_version = kSchemaVersion;
    reply.flags = isCollection ? kFlagCollection : 0;
    reply.result_code = MultipullResult::ok;
    reply.machine_kind = req.machine_kind;
    reply.currency_type = req.expected_currency;
    reply.count = req.count;
    reply.machine_id = req.machine_id;
    reply.total_cost = totalCost;
    reply.remaining_gp = remainingGp;
    reply.remaining_coin = remainingCoin;
    reply.bonus_gp_granted = 0;
    reply.request_id = req.request_id;

    // Loop count times inside the same transaction so every failure rolls back all draws + payment.
    for (std::uint8_t i = 0; i < req.count; ++i) {
        DrawItem& item = reply.items[i];
        if (req.machine_kind == MachineKind::activity && isCollection) {
            sets.clear();
            if (!session.Query(
                    L"SET NOCOUNT ON; DECLARE @rc int=-1; "
                    L"EXEC @rc = sdgo_collection_capsule.Draw " + Num(account) + L"," + Num(req.machine_id) + L"; "
                    L"SELECT @rc AS rc;",
                    &sets) ||
                sets.empty()) {
                return failDb("draw_collection");
            }
            const auto& rcRows = sets.back();
            std::int64_t rc = -1;
            if (rcRows.empty() || rcRows[0].empty() || !ParseI64(rcRows[0][0], &rc)) {
                return failDb("draw_collection");
            }
            if (rc == 6006) return MakeErrorReply(req, MultipullResult::quota_exceeded);
            if (rc == 3) return MakeErrorReply(req, MultipullResult::pool_exhausted);
            if (rc != 0 || sets.size() < 2 || sets[0].empty() || sets[0][0].size() < 3) {
                return failDb("draw_collection");
            }
            std::int64_t serial = 0, cat = 0, amt = 0;
            if (!ParseI64(sets[0][0][0], &serial) ||
                !ParseI64(sets[0][0][1], &cat) ||
                !ParseI64(sets[0][0][2], &amt) ||
                serial <= 0 || cat <= 0 || amt <= 0) {
                return failDb("draw_collection");
            }
            item.serial = static_cast<std::uint64_t>(serial);
            item.item_category = static_cast<std::uint32_t>(cat);
            item.amount = static_cast<std::uint32_t>(amt);
            item.delivery_kind = DeliveryKind::dropbox;
            EnrichDropItemMetadata(session, item.item_category, &item);
        } else if (req.machine_kind == MachineKind::activity) {
            sets.clear();
            if (!session.Query(
                    L"SET NOCOUNT ON; DECLARE @rc int=-1,@serial bigint=0,@cat int=0,@amt int=0; "
                    L"EXEC @rc = dbo.sp_CreateMachineItem " + Num(account) + L"," + Num(req.machine_id) +
                    L",@serial OUTPUT,@cat OUTPUT,@amt OUTPUT; "
                    L"SELECT @rc AS rc,@serial AS serial,@cat AS cat,@amt AS amt;",
                    &sets) ||
                sets.empty() || sets[0].empty() || sets[0][0].size() < 4) {
                return failDb("draw_activity");
            }
            std::int64_t rc = -1, serial = 0, cat = 0, amt = 0;
            if (!ParseI64(sets[0][0][0], &rc) ||
                !ParseI64(sets[0][0][1], &serial) ||
                !ParseI64(sets[0][0][2], &cat) ||
                !ParseI64(sets[0][0][3], &amt)) {
                return failDb("draw_activity");
            }
            if (rc == 3 || rc == 1003 || rc == 1004 || rc == 9999) {
                return MakeErrorReply(req, MultipullResult::pool_exhausted);
            }
            if (rc != 0 || cat <= 0 || amt <= 0) {
                return failDb("draw_activity");
            }
            item.item_category = static_cast<std::uint32_t>(cat);
            item.amount = static_cast<std::uint32_t>(amt);
            if (item.item_category == kVoucherItemCategory) {
                sets.clear();
                if (!session.Query(
                        L"SET NOCOUNT ON; DECLARE @gr int=-1,@gb int=0; "
                        L"EXEC " + billing_db + L".dbo.sp_PocketGP_IO @type=2,@s_idx=" + Num(account) +
                        L",@s_GP=" + Num(amt) + L",@s_from=2,@s_etc=10028,"
                        L"@retVal=@gr OUTPUT,@retGP=@gb OUTPUT; SELECT @gr AS gr,@gb AS gb;",
                        &sets) ||
                    sets.empty() || sets[0].empty() || sets[0][0].size() < 2) {
                    return failDb("draw_activity");
                }
                std::int64_t gr = -1, gb = 0;
                if (!ParseI64(sets[0][0][0], &gr) || !ParseI64(sets[0][0][1], &gb) || gr != 0) {
                    return failDb("draw_activity");
                }
                if (gb >= 0 && gb <= 0x7FFFFFFFLL) reply.remaining_gp = static_cast<std::uint32_t>(gb);
                const std::uint64_t nextBonus =
                    static_cast<std::uint64_t>(reply.bonus_gp_granted) +
                    static_cast<std::uint64_t>(amt > 0 ? amt : 0);
                reply.bonus_gp_granted = static_cast<std::uint32_t>(
                    (std::min<std::uint64_t>)(nextBonus, (std::numeric_limits<std::uint32_t>::max)()));
                item.serial = 0;
                item.delivery_kind = DeliveryKind::direct_gp;
            } else {
                if (serial <= 0) return failDb("draw_activity");
                item.serial = static_cast<std::uint64_t>(serial);
                item.delivery_kind = DeliveryKind::dropbox;
            }
            EnrichDropItemMetadata(session, item.item_category, &item);
        } else {
            const wchar_t* procName =
                req.machine_kind == MachineKind::ordinary ? L"dbo.sp_CreateCapsule" : L"dbo.sp_CreateCoinCapsule";
            sets.clear();
            if (!session.Query(
                    L"SET NOCOUNT ON; DECLARE @rc int=-1; "
                    L"EXEC @rc = " + std::wstring(procName) + L" " + Num(account) + L"," + Num(req.machine_id) + L"; "
                    L"SELECT @rc AS rc;",
                    &sets) ||
                sets.empty()) {
                return failDb("draw_capsule");
            }
            const auto& rcRows = sets.back();
            std::int64_t rc = -1;
            if (rcRows.empty() || rcRows[0].empty() || !ParseI64(rcRows[0][0], &rc)) {
                return failDb("draw_capsule");
            }
            if (rc == 3) return MakeErrorReply(req, MultipullResult::hangar_full);
            if (rc == 1003 || rc == 1004 || rc == 9999) {
                return MakeErrorReply(req, MultipullResult::pool_exhausted);
            }
            if (rc != 0 || sets.size() < 2 || sets[0].empty() || sets[0][0].size() < 2) {
                return failDb("draw_capsule");
            }
            std::int64_t userUnitNum = 0, unitId = 0;
            if (!ParseI64(sets[0][0][0], &userUnitNum) ||
                !ParseI64(sets[0][0][1], &unitId) ||
                userUnitNum <= 0 || unitId <= 0) {
                return failDb("draw_capsule");
            }
            item.serial = static_cast<std::uint64_t>(userUnitNum);
            item.item_category = 0;
            item.amount = 1;
            item.delivery_kind = DeliveryKind::hangar;
            EnrichUnitMetadata(session, static_cast<std::uint32_t>(unitId), &item);
        }
    }

    QueryBalancesBestEffort(session, billing_db, account, &reply.remaining_gp, &reply.remaining_coin);

    std::array<std::uint8_t, kMaxDrawReplyBytes> encoded{};
    std::uint32_t encodedBytes = 0;
    if (!wire::EncodeDrawReply(reply, encoded.data(), encoded.size(), &encodedBytes) ||
        encodedBytes == 0 || encodedBytes > 1200) {
        return failDb("encode_reply");
    }

    const std::wstring payloadHex = HexLiteral(encoded.data(), encodedBytes);
    if (!session.Execute(
            L"SET NOCOUNT ON; INSERT sdgo_capsule_multipull.Requests("
            L"AccountNumber,RequestId,MachineKind,MachineId,ExpectedUnitPrice,ExpectedCurrency,PullCount,ReplyPayload) "
            L"VALUES(" + Num(account) + L"," + reqIdHex + L"," +
            Num(static_cast<std::int64_t>(req.machine_kind)) + L"," +
            Num(req.machine_id) + L"," +
            Num(req.expected_unit_price) + L"," +
            Num(static_cast<std::int64_t>(req.expected_currency)) + L"," +
            Num(req.count) + L"," + payloadHex + L");")) {
        return failDb("insert_receipt");
    }

    if (!tx.Commit()) return failDb("tx_commit");
    MultipullSchemaVerifiedFlag().store(true, std::memory_order_release);
    return reply;
}

} // namespace sdgo::capsule_multipull::server
