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
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

#include "sdgo/pilot_equipment_protocol.h"

namespace sdgo::pilot_equipment::server {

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

class PilotSession {
public:
    explicit PilotSession(unsigned timeout_seconds = 15) noexcept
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
                if (!ReadRows<4096>(rows.Get(), &decoded)) return false;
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
        if (FAILED(infoHr) || !colCount || colCount > 32 || !info) {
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

    unsigned timeout_seconds_ = 15;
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

inline std::wstring UNum(std::uint64_t value) {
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
            *v = static_cast<std::uint8_t>(10 + (c - L'a'));
            return true;
        }
        if (c >= L'A' && c <= L'F') {
            *v = static_cast<std::uint8_t>(10 + (c - L'A'));
            return true;
        }
        return false;
    };
    out->reserve((text.size() - start) / 2);
    for (std::size_t i = start; i < text.size(); i += 2) {
        std::uint8_t hi = 0, lo = 0;
        if (!nibble(text[i], &hi) || !nibble(text[i + 1], &lo)) {
            out->clear();
            return false;
        }
        out->push_back(static_cast<std::uint8_t>((hi << 4u) | lo));
    }
    return true;
}

template <std::size_t Cap>
inline std::uint8_t CopyWideBounded(const std::wstring& text,
                                    std::array<char16_t, Cap>& dest) noexcept {
    dest.fill(u'\0');
    std::size_t count = std::min<std::size_t>(text.size(), Cap);
    if (count > 0 && count == Cap) {
        const auto last = static_cast<std::uint16_t>(text[count - 1]);
        if (last >= 0xD800u && last <= 0xDBFFu) {
            --count;
        }
    }
    std::size_t written = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto ch = static_cast<std::uint16_t>(text[i]);
        if (ch == 0) break;
        dest[written++] = static_cast<char16_t>(ch);
    }
    return static_cast<std::uint8_t>(written);
}

inline bool EnsurePilotSchema(PilotSession& session,
                              const std::wstring& schemaSql,
                              volatile LONG* schemaVerified) noexcept {
    if (schemaVerified && InterlockedCompareExchange(schemaVerified, 0, 0) == 1) {
        return true;
    }
    ResultSets check;
    if (!session.Query(
            L"SELECT CASE WHEN "
            L"OBJECT_ID(N'dbo.sdgo_mod_pilot_Catalog',N'U') IS NOT NULL AND "
            L"OBJECT_ID(N'dbo.sdgo_mod_pilot_Ownership',N'U') IS NOT NULL AND "
            L"OBJECT_ID(N'dbo.sdgo_mod_pilot_Assignment',N'U') IS NOT NULL AND "
            L"OBJECT_ID(N'dbo.sdgo_mod_pilot_Receipt',N'U') IS NOT NULL AND "
            L"OBJECT_ID(N'dbo.sdgo_mod_PilotKeepEquipped',N'TR') IS NOT NULL AND "
            L"OBJECT_ID(N'dbo.sdgo_mod_PilotDetachOnUnitDelete',N'TR') IS NOT NULL "
            L"THEN 1 ELSE 0 END;",
            &check)) {
        return false;
    }
    if (!check.empty() && !check[0].empty() && check[0][0][0] == L"1") {
        if (schemaVerified) InterlockedExchange(schemaVerified, 1);
        return true;
    }
    if (schemaSql.empty() || !session.Execute(schemaSql)) {
        return false;
    }
    if (schemaVerified) InterlockedExchange(schemaVerified, 1);
    return true;
}

} // namespace sdgo::pilot_equipment::server
