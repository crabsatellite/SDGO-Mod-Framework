// Over-custom (OC) six-stat enhancement, World server side.
//
// The 2009 OC rules (normal points by level, over points through the OC
// challenge, per-unit growth rows, stat caps) are kept as stored procedures in
// the Mod's own tables (oc_schema.sql). The current custom-parts data in
// tbl_UserUnits is never written. Two runtime paths:
//   1. Lobby requests ride the friend-gift carrier as extension commands and
//      run the ported procedures with the request's own database session.
//   2. In "oc" mode every owned-unit record the World server sends (unit
//      pages, active-unit replies, unit info, user info, end-of-battle user
//      update) carries the allocation's stat deltas in its reserved gap, and
//      the four current custom-skill slots are blanked so only one rule set is
//      active. In "room" mode the records carry the deltas and keep their
//      custom skills; each room's title selects the system that its battles
//      use (oc_room_system.h), so both systems run on one server.
//   3. Battle servers keep a per-account copy of the user info (requested when
//      the player enters their channel) and build room pilots from it. After a
//      saved allocation, reset or challenge the native user-info handler is
//      replayed to every peer that holds that account's user info, which is the
//      native refresh path (outside a room it updates the cached user, inside a
//      room it updates the pilot and broadcasts it).
//   4. G改 1.0 ("room" mode with the server owner's g1_attributes.tsv): every
//      unit can keep a second, G改 1.0 attribute loadout (g1_schema.sql) next to
//      its current custom skills (G改 2.0). The loadout rides the record
//      carrier (version 2) and rooms with the !g1 command use it.
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "oc_session.h"
#include "experience.h"
#include "sdgo/oc_custom_protocol.h"
#include "sdgo/sdgo_api.h"

namespace {

using namespace sdgo::oc_custom;
using sdgo::oc_custom::server::Int64Or;
using sdgo::oc_custom::server::ResultSets;
using sdgo::oc_custom::server::Session;
using sdgo::oc_custom::server::TextRow;
using sdgo::friend_unit_gift::WireStatus;

constexpr char kWorldHost[] = "WorldServer-548A86E3-0010C000";
constexpr std::uint16_t kSchemaVersion = 4; // 4: retained OC challenge coupon definitions
// The server owner's optional growth file in the Mod directory (see SyncGrowthRows).
constexpr wchar_t kGrowthOverrideFile[] = L"oc_growth_overrides.tsv";

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;

struct Settings {
    bool enabled = false;
    bool oc_mode = false;
    bool room_mode = false; // both systems kept in the records; the room decides
    bool log_fill = false;
    std::int32_t reward_item = 3240013;
    bool g1 = false; // room mode with a G改 1.0 rule set
};
Settings g_settings;

// The G改 1.0 rule set from g1_attributes.tsv (loaded once at start).
std::vector<G1Rule> g_g1_rules;
std::vector<std::u16string> g_g1_categories;
std::wstring g_g1_digest;
std::atomic<int> g_g1_state{0}; // 0 unknown, 1 ready, 2 failed
std::mutex g_g1_gate;
std::wstring g_game_db;
std::wstring g_billing_db;
std::wstring g_mod_directory;

// 0 unknown, 1 ready, 2 failed (logged once).
std::atomic<int> g_schema_state{0};
std::mutex g_schema_gate;
std::mutex g_validated_gate;
std::array<void*, 32> g_validated{};
std::size_t g_validated_count = 0;
LONG g_fill_log_budget = 20;

// CRequest handlers run on native worker threads; the send hook needs that
// request's database session.
thread_local void* g_request = nullptr;

using Handler = int(__fastcall*)(void*, void*);
std::array<Handler, 5> g_handler_original{};
sdgo::friend_unit_gift::CurrentRequestFn g_current_request = nullptr;

// Peers (native connection ids) that received an account's user info (0x5C1).
struct UserInfoPeers {
    std::uint32_t account = 0;
    std::array<std::uint32_t, 4> peers{};
    std::uint64_t stamp = 0;
};
std::array<UserInfoPeers, 512> g_user_info_peers{};
SRWLOCK g_user_info_lock = SRWLOCK_INIT;
std::uint64_t g_user_info_clock = 0;
constexpr std::uint16_t kUserInfoReply = 0x05C1;
constexpr std::uint16_t kUserInfoRequest = 0x06B3;
constexpr int kUserInfoReplyBytes = 0x431;
LONG g_refresh_log_budget = 40;
using WorldSend = int(__thiscall*)(void*, std::uint32_t, const std::uint8_t*, int, std::uint32_t);
WorldSend g_send_original = nullptr;

template <class T>
bool ReadAt(const void* base, std::size_t offset, T* value) noexcept {
    __try {
        std::memcpy(value, static_cast<const std::uint8_t*>(base) + offset, sizeof(T));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CopyBytes(void* destination, const void* source, std::size_t size) noexcept {
    __try {
        std::memcpy(destination, source, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void Log(int level, const char* format, ...) {
    if (!g_api || !g_api->Log) return;
    char buffer[512];
    va_list args;
    va_start(args, format);
    _vsnprintf_s(buffer, sizeof(buffer), _TRUNCATE, format, args);
    va_end(args);
    const DWORD error = GetLastError();
    g_api->Log(g_mod, level, "%s", buffer);
    SetLastError(error);
}

// ---------------------------------------------------------------------------
// Files

bool ReadFileUtf8(const std::wstring& path, std::string* output) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart < (8 << 20);
    if (ok) {
        output->resize(static_cast<std::size_t>(size.QuadPart));
        DWORD read = 0;
        ok = ReadFile(file, output->data(), static_cast<DWORD>(output->size()), &read, nullptr) &&
             read == output->size();
    }
    CloseHandle(file);
    if (ok && output->size() >= 3 && static_cast<unsigned char>((*output)[0]) == 0xEF &&
        static_cast<unsigned char>((*output)[1]) == 0xBB &&
        static_cast<unsigned char>((*output)[2]) == 0xBF)
        output->erase(0, 3);
    return ok;
}

std::wstring Widen(const std::string& text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    std::wstring output(static_cast<std::size_t>(length > 0 ? length : 0), L'\0');
    if (length > 0)
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                            output.data(), length);
    return output;
}

std::vector<std::wstring> SplitBatches(const std::wstring& script) {
    std::vector<std::wstring> batches;
    std::wstring current;
    std::size_t start = 0;
    while (start <= script.size()) {
        const auto end = script.find(L'\n', start);
        std::wstring line = script.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
        while (!line.empty() && (line.back() == L'\r' || line.back() == L' ' || line.back() == L'\t'))
            line.pop_back();
        std::wstring trimmed = line;
        while (!trimmed.empty() && (trimmed.front() == L' ' || trimmed.front() == L'\t'))
            trimmed.erase(0, 1);
        if (_wcsicmp(trimmed.c_str(), L"GO") == 0) {
            if (current.find_first_not_of(L" \t\r\n") != std::wstring::npos) batches.push_back(current);
            current.clear();
        } else {
            current += line;
            current += L'\n';
        }
        if (end == std::wstring::npos) break;
        start = end + 1;
    }
    if (current.find_first_not_of(L" \t\r\n") != std::wstring::npos) batches.push_back(current);
    return batches;
}

struct UnitRevRow {
    std::int64_t unit = 0;
    std::int64_t custom = 0;
    int source = 2;
};

std::vector<UnitRevRow> ParseUnitRev(const std::string& text) {
    std::vector<UnitRevRow> rows;
    std::size_t start = 0;
    bool header_seen = false;
    while (start < text.size()) {
        auto end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (!header_seen) { header_seen = true; continue; }
        const auto first = line.find('\t');
        const auto second = first == std::string::npos ? std::string::npos : line.find('\t', first + 1);
        if (first == std::string::npos || second == std::string::npos) continue;
        UnitRevRow row;
        char* end_ptr = nullptr;
        row.unit = std::strtoll(line.substr(0, first).c_str(), &end_ptr, 10);
        row.custom = std::strtoll(line.substr(first + 1, second - first - 1).c_str(), &end_ptr, 10);
        row.source = line.compare(second + 1, std::string::npos, "original") == 0 ? 1 : 2;
        if (row.unit > 0 && row.custom > 0) rows.push_back(row);
    }
    return rows;
}

// g1_attributes.tsv (UTF-8, tab separated, # comments):
//   category <index> <name>
//   skill <skill id> <category> <type> <unit level> <user level> <premium> <reset cost>
// Skill ids lie in 30001..31023 (the record carrier's range); categories are
// numbered from 0 without gaps.
bool ParseG1Rules(const std::string& text, std::vector<G1Rule>* rules, std::vector<std::u16string>* categories,
                  std::string* error) {
    rules->clear();
    categories->clear();
    std::vector<std::pair<int, std::u16string>> named;
    std::size_t start = 0;
    unsigned line_number = 0;
    while (start < text.size()) {
        auto end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        ++line_number;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> fields;
        std::size_t field = 0;
        while (true) {
            const auto tab = line.find('\t', field);
            fields.push_back(line.substr(field, tab == std::string::npos ? std::string::npos : tab - field));
            if (tab == std::string::npos) break;
            field = tab + 1;
        }
        auto number = [](const std::string& value, long low, long high, long* out) {
            char* end_ptr = nullptr;
            const long parsed = std::strtol(value.c_str(), &end_ptr, 10);
            if (value.empty() || !end_ptr || *end_ptr || parsed < low || parsed > high) return false;
            *out = parsed;
            return true;
        };
        if (fields[0] == "category" && fields.size() == 3) {
            long index = 0;
            const std::wstring wide = Widen(fields[2]);
            if (!number(fields[1], 0, static_cast<long>(kG1CategoryMax) - 1, &index) || wide.empty() ||
                wide.size() >= kG1CategoryNameUnits) {
                *error = "line " + std::to_string(line_number) + ": bad category";
                return false;
            }
            named.emplace_back(static_cast<int>(index), std::u16string(wide.begin(), wide.end()));
            continue;
        }
        if (fields[0] == "skill" && fields.size() == 8) {
            long values[7] = {};
            const long limits[7][2] = {{kG1SkillBase + 1, kG1SkillBase + kG1SkillSpan}, {0, kG1CategoryMax - 1},
                                       {0, 255}, {0, 255}, {0, 255}, {0, 1}, {0, 32767}};
            for (std::size_t index = 0; index < 7; ++index)
                if (!number(fields[index + 1], limits[index][0], limits[index][1], &values[index])) {
                    *error = "line " + std::to_string(line_number) + ": bad skill field " + std::to_string(index + 1);
                    return false;
                }
            G1Rule rule;
            rule.skill = static_cast<std::uint16_t>(values[0]);
            rule.category = static_cast<std::uint8_t>(values[1]);
            rule.type = static_cast<std::uint8_t>(values[2]);
            rule.unit_level = static_cast<std::uint8_t>(values[3]);
            rule.user_level = static_cast<std::uint8_t>(values[4]);
            rule.premium = static_cast<std::uint8_t>(values[5]);
            rule.reset_cost = static_cast<std::uint16_t>(values[6]);
            for (const auto& existing : *rules)
                if (existing.skill == rule.skill) {
                    *error = "line " + std::to_string(line_number) + ": duplicate skill";
                    return false;
                }
            rules->push_back(rule);
            continue;
        }
        *error = "line " + std::to_string(line_number) + ": unknown row";
        return false;
    }
    std::sort(named.begin(), named.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (std::size_t index = 0; index < named.size(); ++index) {
        if (named[index].first != static_cast<int>(index)) {
            *error = "categories must be numbered 0.." + std::to_string(named.size() - 1);
            return false;
        }
        categories->push_back(named[index].second);
    }
    for (const auto& rule : *rules)
        if (rule.category >= categories->size()) {
            *error = "skill " + std::to_string(rule.skill) + " names an undefined category";
            return false;
        }
    if (rules->empty() || categories->empty()) {
        *error = "no skills or no categories";
        return false;
    }
    if (rules->size() > 0xFFFF) {
        *error = "too many skills";
        return false;
    }
    return true;
}

std::wstring Digest(const std::string& text) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (unsigned char c : text) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    wchar_t buffer[24];
    swprintf_s(buffer, L"%016llx", static_cast<unsigned long long>(hash));
    return buffer;
}

bool LoadG1Rules() {
    std::string text;
    if (!ReadFileUtf8(g_mod_directory + L"\\g1_attributes.tsv", &text)) return false;
    std::string error;
    if (!ParseG1Rules(text, &g_g1_rules, &g_g1_categories, &error)) {
        Log(SDGO_LOG_ERROR, "g1_attributes.tsv rejected (%s); G改 1.0 rooms stay unavailable", error.c_str());
        g_g1_rules.clear();
        g_g1_categories.clear();
        return false;
    }
    g_g1_digest = Digest(text);
    return true;
}

// ---------------------------------------------------------------------------
// Database

bool ValidatedConnection(void* connection) {
    std::lock_guard<std::mutex> lock(g_validated_gate);
    for (std::size_t index = 0; index < g_validated_count; ++index)
        if (g_validated[index] == connection) return true;
    return false;
}

bool ValidateConnection(void* connection, Session& session) {
    if (ValidatedConnection(connection)) return true;
    ResultSets sets;
    if (!session.Query(L"SELECT DB_NAME()", &sets) || sets.size() != 1 ||
        sets[0].size() != 1 || sets[0][0].size() != 1 ||
        _wcsicmp(sets[0][0][0].c_str(), g_game_db.c_str()) != 0)
        return false;
    std::lock_guard<std::mutex> lock(g_validated_gate);
    if (g_validated_count < g_validated.size()) g_validated[g_validated_count++] = connection;
    return true;
}

bool SchemaPresent(Session& session) {
    ResultSets sets;
    if (!session.Query(
            L"SET NOCOUNT ON; SELECT [Value] FROM dbo.sdgo_mod_oc_Meta WHERE [Key] = N'SchemaVersion'; "
            L"SELECT COUNT(*) FROM dbo.sdgo_mod_oc_UnitRev; "
            L"SELECT COUNT(*) FROM sys.objects WHERE type = 'P' AND name LIKE N'sdgo[_]mod[_]oc[_]%' "
            L"AND OBJECT_ID(N'dbo.sdgo_mod_oc_UnitProfile',N'V') IS NOT NULL "
            L"AND OBJECT_ID(N'dbo.sdgo_mod_oc_ChallengeItemDefinition',N'V') IS NOT NULL",
            &sets) ||
        sets.size() != 3 || sets[0].size() != 1 || sets[1].size() != 1 || sets[2].size() != 1)
        return false;
    return sets[0][0].size() == 1 && sets[0][0][0] == std::to_wstring(kSchemaVersion) &&
           Int64Or(sets[1][0], 0) > 0 && Int64Or(sets[2][0], 0) >= 8;
}

bool InstallSchema(Session& session) {
    std::string script;
    if (!ReadFileUtf8(g_mod_directory + L"\\oc_schema.sql", &script)) {
        Log(SDGO_LOG_ERROR, "oc_schema.sql is missing from the mod directory");
        return false;
    }
    const auto batches = SplitBatches(Widen(script));
    for (std::size_t index = 0; index < batches.size(); ++index) {
        if (!session.Execute(batches[index])) {
            Log(SDGO_LOG_ERROR, "oc schema batch %u of %u failed", static_cast<unsigned>(index + 1),
                static_cast<unsigned>(batches.size()));
            return false;
        }
    }
    std::string mapping;
    if (!ReadFileUtf8(g_mod_directory + L"\\oc_unit_rev.tsv", &mapping)) {
        Log(SDGO_LOG_ERROR, "oc_unit_rev.tsv is missing from the mod directory");
        return false;
    }
    const auto rows = ParseUnitRev(mapping);
    if (rows.empty()) {
        Log(SDGO_LOG_ERROR, "oc_unit_rev.tsv holds no unit rows");
        return false;
    }
    for (std::size_t start = 0; start < rows.size(); start += 200) {
        std::wstring sql =
            L"SET NOCOUNT ON; INSERT INTO dbo.sdgo_mod_oc_UnitRev (UnitNumber, CustomNumber, Source) "
            L"SELECT v.UnitNumber, v.CustomNumber, v.Source FROM (VALUES ";
        const auto end = (std::min)(rows.size(), start + 200);
        for (std::size_t index = start; index < end; ++index) {
            if (index != start) sql += L",";
            sql += L"(" + std::to_wstring(rows[index].unit) + L"," + std::to_wstring(rows[index].custom) +
                   L"," + std::to_wstring(rows[index].source) + L")";
        }
        sql += L") AS v(UnitNumber, CustomNumber, Source) WHERE NOT EXISTS "
               L"(SELECT 1 FROM dbo.sdgo_mod_oc_UnitRev r WHERE r.UnitNumber = v.UnitNumber)";
        if (!session.Execute(sql)) {
            Log(SDGO_LOG_ERROR, "oc unit mapping seed failed at row %u", static_cast<unsigned>(start));
            return false;
        }
    }
    const std::wstring version = std::to_wstring(kSchemaVersion);
    if (!session.Execute(
            L"SET NOCOUNT ON; MERGE dbo.sdgo_mod_oc_Meta AS t USING (SELECT N'SchemaVersion' AS [Key], N'" +
            version + L"' AS [Value]) AS s ON t.[Key] = s.[Key] "
            L"WHEN MATCHED THEN UPDATE SET [Value] = s.[Value], UpdatedAt = GETDATE() "
            L"WHEN NOT MATCHED THEN INSERT ([Key], [Value]) VALUES (s.[Key], s.[Value]);"))
        return false;
    Log(SDGO_LOG_INFO, "oc schema version %u installed in %ls with %u unit growth rows",
        static_cast<unsigned>(kSchemaVersion), g_game_db.c_str(), static_cast<unsigned>(rows.size()));
    return true;
}

// The server owner's growth file (optional, UTF-8, tab separated, # comments,
// an optional header line): UnitNumber, CustomNumber (a tbl_CustomRev row).
// Returns false when the file exists but cannot be used.
bool ReadGrowthOverrides(std::vector<UnitRevRow>* rows, bool* present, std::string* error) {
    rows->clear();
    const std::wstring path = g_mod_directory + L"\\" + std::wstring(kGrowthOverrideFile);
    *present = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    if (!*present) return true;
    std::string text;
    if (!ReadFileUtf8(path, &text)) {
        *error = "unreadable";
        return false;
    }
    std::set<std::int64_t> seen;
    std::size_t start = 0;
    unsigned line_number = 0;
    while (start < text.size()) {
        auto end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        ++line_number;
        if (line_number == 1 && line.size() >= 3 && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (line[0] < '0' || line[0] > '9') {
            if (rows->empty() && seen.empty()) continue; // header
            *error = "line " + std::to_string(line_number) + " is not a unit row";
            return false;
        }
        const auto tab = line.find('\t');
        if (tab == std::string::npos) {
            *error = "line " + std::to_string(line_number) + " has no CustomNumber column";
            return false;
        }
        const auto next = line.find('\t', tab + 1);
        const std::string unit = line.substr(0, tab);
        const std::string custom = line.substr(tab + 1, next == std::string::npos ? std::string::npos : next - tab - 1);
        char* unit_end = nullptr;
        char* custom_end = nullptr;
        UnitRevRow row;
        row.unit = std::strtoll(unit.c_str(), &unit_end, 10);
        row.custom = std::strtoll(custom.c_str(), &custom_end, 10);
        row.source = 3;
        if (unit.empty() || custom.empty() || *unit_end || *custom_end || row.unit <= 0 || row.unit > INT32_MAX ||
            row.custom <= 0 || row.custom > INT32_MAX) {
            *error = "line " + std::to_string(line_number) + " has an invalid number";
            return false;
        }
        if (!seen.insert(row.unit).second) {
            *error = "unit " + std::to_string(row.unit) + " is listed twice";
            return false;
        }
        rows->push_back(row);
    }
    return true;
}

// Every World start brings the growth table to its defined state for every unit
// in tbl_Units. The Mod's own rule is the original OC catalogue row, else the
// grade formula (CustomNumber 1010000 + grade 1..4); a unit the server owner
// lists in the growth file uses that row instead. A unit removed from the file
// returns to the Mod's rule. Rows for unknown units or naming a CustomNumber
// that tbl_CustomRev lacks are rejected; a growth file that cannot be read
// leaves the table as it is. sdgo_mod_oc_EnsureProfile applies the formula to a
// unit added while the World runs.
void SyncGrowthRows(Session& session) {
    std::vector<UnitRevRow> overrides;
    bool present = false;
    std::string error;
    if (!ReadGrowthOverrides(&overrides, &present, &error)) {
        Log(SDGO_LOG_ERROR, "%ls rejected (%s); the OC growth table is left unchanged",
            kGrowthOverrideFile, error.c_str());
        return;
    }
    std::vector<UnitRevRow> catalogue;
    std::string mapping;
    if (ReadFileUtf8(g_mod_directory + L"\\oc_unit_rev.tsv", &mapping))
        for (const auto& row : ParseUnitRev(mapping))
            if (row.source == 1) catalogue.push_back(row);
    std::wstring sql =
        L"SET NOCOUNT ON; SET XACT_ABORT ON; "
        L"DECLARE @o TABLE (UnitNumber INT PRIMARY KEY, CustomNumber INT NOT NULL); "
        L"DECLARE @c TABLE (UnitNumber INT PRIMARY KEY, CustomNumber INT NOT NULL); "
        L"DECLARE @changes TABLE (Act NVARCHAR(10)); ";
    const auto insert_rows = [&sql](const wchar_t* table, const std::vector<UnitRevRow>& rows) {
        for (std::size_t first = 0; first < rows.size(); first += 900) {
            sql += L"INSERT INTO ";
            sql += table;
            sql += L" (UnitNumber, CustomNumber) VALUES ";
            const auto last = (std::min)(rows.size(), first + 900);
            for (std::size_t index = first; index < last; ++index) {
                if (index != first) sql += L",";
                sql += L"(" + std::to_wstring(rows[index].unit) + L"," + std::to_wstring(rows[index].custom) + L")";
            }
            sql += L"; ";
        }
    };
    insert_rows(L"@o", overrides);
    insert_rows(L"@c", catalogue);
    sql +=
        L"DECLARE @listed INT = (SELECT COUNT(*) FROM @o); "
        L"DELETE v FROM @o v WHERE NOT EXISTS (SELECT 1 FROM dbo.tbl_Units U WHERE U.UnitNumber = v.UnitNumber) "
        L"OR NOT EXISTS (SELECT 1 FROM dbo.tbl_CustomRev C WHERE C.CustomNumber = v.CustomNumber); "
        L"DECLARE @rejected INT = @listed - (SELECT COUNT(*) FROM @o); "
        L"DELETE v FROM @c v WHERE NOT EXISTS (SELECT 1 FROM dbo.tbl_CustomRev C WHERE C.CustomNumber = v.CustomNumber); "
        L"DECLARE @replacing INT = (SELECT COUNT(*) FROM @o o JOIN @c c ON c.UnitNumber = o.UnitNumber); "
        L"BEGIN TRAN; "
        L"MERGE dbo.sdgo_mod_oc_UnitRev WITH (HOLDLOCK) AS t USING ("
        L"SELECT w.UnitNumber, w.CustomNumber, w.Source FROM (SELECT U.UnitNumber, "
        L"COALESCE(o.CustomNumber, c.CustomNumber, 1010000 + CASE WHEN U.UnitGradeNumber < 1 THEN 1 "
        L"WHEN U.UnitGradeNumber > 4 THEN 4 ELSE U.UnitGradeNumber END) AS CustomNumber, "
        L"CASE WHEN o.UnitNumber IS NOT NULL THEN 3 WHEN c.UnitNumber IS NOT NULL THEN 1 ELSE 2 END AS Source "
        L"FROM dbo.tbl_Units U LEFT JOIN @o o ON o.UnitNumber = U.UnitNumber LEFT JOIN @c c ON c.UnitNumber = U.UnitNumber "
        L"WHERE U.UnitGradeNumber IS NOT NULL) w "
        L"WHERE EXISTS (SELECT 1 FROM dbo.tbl_CustomRev C WHERE C.CustomNumber = w.CustomNumber)) AS s "
        L"ON t.UnitNumber = s.UnitNumber "
        L"WHEN MATCHED AND (t.CustomNumber <> s.CustomNumber OR t.Source <> s.Source) THEN "
        L"UPDATE SET CustomNumber = s.CustomNumber, Source = s.Source "
        L"WHEN NOT MATCHED THEN INSERT (UnitNumber, CustomNumber, Source) VALUES (s.UnitNumber, s.CustomNumber, s.Source) "
        L"OUTPUT $action INTO @changes; "
        L"COMMIT; "
        L"SELECT @rejected, @replacing, "
        L"(SELECT COUNT(*) FROM dbo.sdgo_mod_oc_UnitRev r JOIN dbo.tbl_Units U ON U.UnitNumber = r.UnitNumber WHERE r.Source = 3), "
        L"(SELECT COUNT(*) FROM dbo.sdgo_mod_oc_UnitRev r JOIN dbo.tbl_Units U ON U.UnitNumber = r.UnitNumber WHERE r.Source = 1), "
        L"(SELECT COUNT(*) FROM dbo.sdgo_mod_oc_UnitRev r JOIN dbo.tbl_Units U ON U.UnitNumber = r.UnitNumber WHERE r.Source = 2), "
        L"(SELECT COUNT(*) FROM @changes WHERE Act = N'INSERT'), (SELECT COUNT(*) FROM @changes WHERE Act = N'UPDATE'), "
        L"(SELECT COUNT(*) FROM dbo.tbl_Units U WHERE NOT EXISTS (SELECT 1 FROM dbo.sdgo_mod_oc_UnitRev r WHERE r.UnitNumber = U.UnitNumber));";
    ResultSets sets;
    if (!session.Query(sql, &sets) || sets.empty() || sets.back().size() != 1 || sets.back()[0].size() != 8) {
        Log(SDGO_LOG_ERROR, "oc growth table could not be synchronized");
        return;
    }
    const auto& row = sets.back()[0];
    const auto value = [&row](std::size_t column) { return static_cast<long long>(Int64Or(row, column)); };
    Log(SDGO_LOG_INFO,
        "oc growth: %lld from the original catalogue, %lld from %ls%s (%lld rejected, %lld replacing catalogue "
        "rows), %lld by the grade formula; %lld added, %lld changed, %lld without a growth row",
        value(3), value(2), kGrowthOverrideFile, present ? "" : " (no file)", value(0), value(1), value(4), value(5),
        value(6), value(7));
}

// Opens the request's game session, validates its database and makes sure the
// owned schema exists. Returns false when OC must stay inactive.
bool OpenGameSession(void* connection, Session& session) {
    if (!g_settings.enabled || !connection || !session.Open(connection)) return false;
    if (!ValidateConnection(connection, session)) {
        Log(SDGO_LOG_ERROR, "native game session is not bound to %ls; oc request ignored", g_game_db.c_str());
        return false;
    }
    if (g_schema_state.load(std::memory_order_acquire) == 1) return true;
    if (g_schema_state.load(std::memory_order_acquire) == 2) return false;
    std::lock_guard<std::mutex> lock(g_schema_gate);
    const int state = g_schema_state.load(std::memory_order_relaxed);
    if (state == 1) return true;
    if (state == 2) return false;
    Session installer(120);
    if (!installer.Open(connection)) return false;
    const bool ready = SchemaPresent(installer) || (InstallSchema(installer) && SchemaPresent(installer));
    if (ready) SyncGrowthRows(installer);
    g_schema_state.store(ready ? 1 : 2, std::memory_order_release);
    if (!ready) Log(SDGO_LOG_ERROR, "oc schema unavailable; over-custom stays inactive until restart");
    return ready;
}

bool SchemaReady() noexcept {
    return g_schema_state.load(std::memory_order_acquire) == 1;
}

bool G1SchemaPresent(Session& session) {
    ResultSets sets;
    if (!session.Query(
            L"SET NOCOUNT ON; SELECT [Value] FROM dbo.sdgo_mod_oc_Meta WHERE [Key] = N'G1Rules'; "
            L"SELECT COUNT(*) FROM sys.objects WHERE type = 'P' AND name LIKE N'sdgo[_]mod[_]g1[_]%'; "
            L"SELECT COUNT(*) FROM dbo.sdgo_mod_g1_Rule",
            &sets) ||
        sets.size() != 3 || sets[1].size() != 1 || sets[2].size() != 1)
        return false;
    return sets[0].size() == 1 && sets[0][0].size() == 1 && sets[0][0][0] == g_g1_digest &&
           Int64Or(sets[1][0], 0) >= 4 && Int64Or(sets[2][0], 0) == static_cast<std::int64_t>(g_g1_rules.size());
}

bool InstallG1Schema(Session& session) {
    std::string script;
    if (!ReadFileUtf8(g_mod_directory + L"\\g1_schema.sql", &script)) {
        Log(SDGO_LOG_ERROR, "g1_schema.sql is missing from the mod directory");
        return false;
    }
    const auto batches = SplitBatches(Widen(script));
    for (std::size_t index = 0; index < batches.size(); ++index)
        if (!session.Execute(batches[index])) {
            Log(SDGO_LOG_ERROR, "g1 schema batch %u of %u failed", static_cast<unsigned>(index + 1),
                static_cast<unsigned>(batches.size()));
            return false;
        }
    // The rule table mirrors the file: replaced whenever the file changes.
    if (!session.Execute(L"SET NOCOUNT ON; DELETE FROM dbo.sdgo_mod_g1_Rule;")) return false;
    for (std::size_t start = 0; start < g_g1_rules.size(); start += 200) {
        std::wstring sql = L"SET NOCOUNT ON; INSERT INTO dbo.sdgo_mod_g1_Rule (UnitSkillID, Category, SkillType, UseUnitLv, "
                           L"UseUserLv, Premium, ResetCost) VALUES ";
        const auto end = (std::min)(g_g1_rules.size(), start + 200);
        for (std::size_t index = start; index < end; ++index) {
            const auto& rule = g_g1_rules[index];
            if (index != start) sql += L",";
            sql += L"(" + std::to_wstring(rule.skill) + L"," + std::to_wstring(rule.category) + L"," +
                   std::to_wstring(rule.type) + L"," + std::to_wstring(rule.unit_level) + L"," +
                   std::to_wstring(rule.user_level) + L"," + std::to_wstring(rule.premium) + L"," +
                   std::to_wstring(rule.reset_cost) + L")";
        }
        if (!session.Execute(sql)) {
            Log(SDGO_LOG_ERROR, "g1 rule seed failed at row %u", static_cast<unsigned>(start));
            return false;
        }
    }
    if (!session.Execute(
            L"SET NOCOUNT ON; MERGE dbo.sdgo_mod_oc_Meta AS t USING (SELECT N'G1Rules' AS [Key], N'" + g_g1_digest +
            L"' AS [Value]) AS s ON t.[Key] = s.[Key] "
            L"WHEN MATCHED THEN UPDATE SET [Value] = s.[Value], UpdatedAt = GETDATE() "
            L"WHEN NOT MATCHED THEN INSERT ([Key], [Value]) VALUES (s.[Key], s.[Value]);"))
        return false;
    Log(SDGO_LOG_INFO, "g1 schema installed in %ls with %u rule(s) in %u categor(ies)", g_game_db.c_str(),
        static_cast<unsigned>(g_g1_rules.size()), static_cast<unsigned>(g_g1_categories.size()));
    return true;
}

// The G改 1.0 schema and rule table, installed once through a separate session
// after the OC schema is ready (the caller's open session is left alone).
bool EnsureG1Schema(void* connection) {
    if (!g_settings.g1 || !SchemaReady()) return false;
    if (g_g1_state.load(std::memory_order_acquire) == 1) return true;
    if (g_g1_state.load(std::memory_order_acquire) == 2) return false;
    std::lock_guard<std::mutex> lock(g_g1_gate);
    const int state = g_g1_state.load(std::memory_order_relaxed);
    if (state == 1) return true;
    if (state == 2) return false;
    Session installer(120);
    if (!installer.Open(connection)) return false;
    const bool ready = G1SchemaPresent(installer) || (InstallG1Schema(installer) && G1SchemaPresent(installer));
    g_g1_state.store(ready ? 1 : 2, std::memory_order_release);
    if (!ready) Log(SDGO_LOG_ERROR, "g1 schema unavailable; G改 1.0 loadouts stay inactive until restart");
    return ready;
}

bool OpenG1Session(void* connection, Session& session) {
    return g_settings.g1 && OpenGameSession(connection, session) && EnsureG1Schema(connection);
}

bool G1Ready() noexcept {
    return g_g1_state.load(std::memory_order_acquire) == 1;
}

// ---------------------------------------------------------------------------
// Outgoing owned-unit records

struct CarrierRow {
    std::uint64_t uid = 0;
    Carrier carrier{};
};

bool LoadCarriers(Session& session, const std::vector<std::uint64_t>& uids, std::vector<CarrierRow>* output) {
    output->clear();
    if (uids.empty()) return true;
    std::wstring list;
    for (std::size_t index = 0; index < uids.size(); ++index) {
        if (index) list += L",";
        list += std::to_wstring(uids[index]);
    }
    ResultSets sets;
    if (!session.Query(
            L"SET NOCOUNT ON; SELECT P.UserUnitNumber, P.OcLevel, P.Normal_CustomPnt, P.Over_CustomPnt, P.Revision, "
            L"P.Normal_Speed * TCR.Normal_Speed_Stat + P.Over_Speed * TCR.Over_Speed_Stat, "
            L"P.Normal_HP * TCR.Normal_HP_Stat + P.Over_HP * TCR.Over_HP_Stat, "
            L"P.Normal_Attack * TCR.Normal_Attack_Stat + P.Over_Attack * TCR.Over_Attack_Stat, "
            L"P.Normal_Defense * TCR.Normal_Defense_Stat + P.Over_Defense * TCR.Over_Defense_Stat, "
            L"P.Normal_Agility * TCR.Normal_Agility_Stat + P.Over_Agility * TCR.Over_Agility_Stat, "
            L"P.Normal_Special * TCR.Normal_Special_Stat + P.Over_Special * TCR.Over_Special_Stat, P.ExtraBonus "
            L"FROM dbo.sdgo_mod_oc_UserUnitCustom P "
            L"INNER JOIN dbo.tbl_UserUnits UU ON UU.UserUnitNumber = P.UserUnitNumber AND UU.UnitNumber = P.UnitNumber AND UU.AccountNumber = P.AccountNumber "
            L"INNER JOIN dbo.sdgo_mod_oc_UnitRev R ON R.UnitNumber = P.UnitNumber "
            L"INNER JOIN dbo.tbl_CustomRev TCR ON TCR.CustomNumber = R.CustomNumber "
            L"WHERE P.State = 0 AND P.UserUnitNumber IN (" + list + L")",
            &sets) ||
        sets.size() != 1)
        return false;
    for (const auto& row : sets[0]) {
        if (row.size() != 12) return false;
        CarrierRow entry;
        entry.uid = static_cast<std::uint64_t>(Int64Or(row, 0));
        entry.carrier.flags = static_cast<std::uint8_t>(
            (g_settings.room_mode ? carrier_room_rule : carrier_oc_mode) | carrier_profile);
        entry.carrier.oc_level = static_cast<std::uint8_t>(Int64Or(row, 1));
        entry.carrier.normal_points = static_cast<std::uint8_t>(Int64Or(row, 2));
        entry.carrier.over_points = static_cast<std::uint8_t>(Int64Or(row, 3));
        entry.carrier.revision = static_cast<std::uint32_t>(Int64Or(row, 4));
        const auto extra = Int64Or(row, 11);
        entry.carrier.extra_bonus = extra >= 0 && extra <= 8 ? static_cast<std::uint8_t>(extra) : 0;
        for (std::size_t stat = 0; stat < stat_count; ++stat) {
            auto value = Int64Or(row, 5 + stat);
            if (value > 32767) value = 32767;
            if (value < -32768) value = -32768;
            entry.carrier.delta[stat] = static_cast<std::int16_t>(value);
        }
        output->push_back(entry);
    }
    return true;
}

struct G1Row {
    std::uint64_t uid = 0;
    std::array<std::uint16_t, 4> skills{};
};

bool LoadG1Loadouts(Session& session, const std::vector<std::uint64_t>& uids, std::vector<G1Row>* output) {
    output->clear();
    if (uids.empty()) return true;
    std::wstring list;
    for (std::size_t index = 0; index < uids.size(); ++index) {
        if (index) list += L",";
        list += std::to_wstring(uids[index]);
    }
    ResultSets sets;
    if (!session.Query(
            L"SET NOCOUNT ON; SELECT G.UserUnitNumber, G.Skill_1, G.Skill_2, G.Skill_3, G.Skill_4 "
            L"FROM dbo.sdgo_mod_g1_UserUnitSkill G "
            L"INNER JOIN dbo.tbl_UserUnits UU ON UU.UserUnitNumber = G.UserUnitNumber AND UU.UnitNumber = G.UnitNumber AND UU.AccountNumber = G.AccountNumber "
            L"WHERE (G.Skill_1 <> 0 OR G.Skill_2 <> 0 OR G.Skill_3 <> 0 OR G.Skill_4 <> 0) AND G.UserUnitNumber IN (" + list + L")",
            &sets) ||
        sets.size() != 1)
        return false;
    for (const auto& row : sets[0]) {
        if (row.size() != 5) return false;
        G1Row entry;
        entry.uid = static_cast<std::uint64_t>(Int64Or(row, 0));
        for (std::size_t slot = 0; slot < 4; ++slot)
            entry.skills[slot] = static_cast<std::uint16_t>(Int64Or(row, 1 + slot));
        output->push_back(entry);
    }
    return true;
}

struct PacketLayout {
    std::uint16_t opcode;
    int fixed_size;      // -1: 7 + count * 0x99 with the count byte at +6
    std::size_t first;   // first record offset
    std::size_t maximum; // maximum record count
};
constexpr PacketLayout kLayouts[] = {
    {0x08F2, -1, 7, 6},       // CRequest::ReqUnitSlotPage
    {0x09B4, 0xA1, 8, 1},     // CRequest::ReqActiveWaitUnit
    {0x0699, 0xA7, 0x0E, 1},  // CRequest::ReqGetUserUnitInfo
    {0x05C1, 0x431, 0x51, 1}, // CRequest::ReqUserInfo (user info)
    {0x04A9, 0x134, 0x2B, 1}, // end-of-battle user update to the Battle server (request 0x68D)
};

void RememberUserInfoPeer(const std::uint8_t* packet, int size, std::uint32_t destination) {
    std::uint16_t opcode = 0;
    std::uint32_t account = 0;
    if (size != kUserInfoReplyBytes || !ReadAt(packet, 0, &opcode) || opcode != kUserInfoReply ||
        !ReadAt(packet, 2, &account) || !account)
        return;
    AcquireSRWLockExclusive(&g_user_info_lock);
    UserInfoPeers* slot = nullptr;
    UserInfoPeers* oldest = &g_user_info_peers[0];
    for (auto& entry : g_user_info_peers) {
        if (entry.account == account) { slot = &entry; break; }
        if (entry.stamp < oldest->stamp) oldest = &entry;
    }
    if (!slot) {
        slot = oldest;
        *slot = UserInfoPeers{};
        slot->account = account;
    }
    slot->stamp = ++g_user_info_clock;
    bool known = false;
    for (auto peer : slot->peers) known = known || peer == destination;
    if (!known) {
        // Newest first; the oldest peer falls off.
        for (std::size_t index = slot->peers.size() - 1; index > 0; --index) slot->peers[index] = slot->peers[index - 1];
        slot->peers[0] = destination;
    }
    ReleaseSRWLockExclusive(&g_user_info_lock);
}

void PatchPacket(std::uint8_t* packet, int size, std::uint32_t destination) {
    if (!packet || size < 7 || !g_request) return;
    std::uint16_t opcode = 0;
    if (!ReadAt(packet, 0, &opcode)) return;
    const PacketLayout* layout = nullptr;
    for (const auto& candidate : kLayouts)
        if (candidate.opcode == opcode) layout = &candidate;
    if (!layout) return;
    std::size_t count = layout->maximum;
    if (layout->fixed_size < 0) {
        std::uint8_t stored = 0;
        if (!ReadAt(packet, 6, &stored) || stored > layout->maximum ||
            size != static_cast<int>(7 + stored * kUnitRecordBytes))
            return;
        count = stored;
    } else if (size != layout->fixed_size) {
        return;
    }
    if (!count) return;
    void* connection = nullptr;
    if (!ReadAt(g_request, 0x14, &connection) || !connection) return;
    Session session(5);
    if (!OpenGameSession(connection, session)) return;

    std::vector<std::uint64_t> uids;
    for (std::size_t index = 0; index < count; ++index) {
        std::uint64_t uid = 0;
        if (ReadAt(packet, layout->first + index * kUnitRecordBytes + 8, &uid) && uid) uids.push_back(uid);
    }
    std::vector<CarrierRow> rows;
    if (!LoadCarriers(session, uids, &rows)) {
        Log(SDGO_LOG_WARN, "oc carrier query failed for opcode 0x%X; records sent unchanged", opcode);
        return;
    }
    std::vector<G1Row> g1_rows;
    if (g_settings.g1 && g_settings.room_mode && EnsureG1Schema(connection) && !LoadG1Loadouts(session, uids, &g1_rows))
        Log(SDGO_LOG_WARN, "g1 loadout query failed for opcode 0x%X; records carry no G改 1.0 loadout", opcode);
    unsigned filled = 0;
    std::uint64_t first_uid = 0;
    Carrier first{};
    for (std::size_t index = 0; index < count; ++index) {
        auto* record = packet + layout->first + index * kUnitRecordBytes;
        std::uint64_t uid = 0;
        if (!ReadAt(record, 8, &uid) || !uid) continue;
        Carrier carrier;
        carrier.flags = g_settings.room_mode ? carrier_room_rule : carrier_oc_mode;
        for (const auto& row : rows)
            if (row.uid == uid) carrier = row.carrier;
        for (const auto& row : g1_rows)
            if (row.uid == uid) {
                carrier.flags = static_cast<std::uint8_t>(carrier.flags | carrier_g1_profile);
                carrier.g1_skills = row.skills;
            }
        std::uint8_t copy[kUnitRecordBytes];
        if (!CopyBytes(copy, record, sizeof(copy))) continue;
        WriteCarrier(copy, carrier);
        // "room" mode keeps the custom skills: rooms of the current system use them.
        if (!g_settings.room_mode) ClearCustomSkills(copy);
        if (CopyBytes(record, copy, sizeof(copy))) {
            if (!filled) {
                first_uid = uid;
                first = carrier;
            }
            ++filled;
        }
    }
    if (g_settings.log_fill && filled && InterlockedDecrement(&g_fill_log_budget) >= 0)
        Log(SDGO_LOG_INFO,
            "oc carrier filled %u record(s) in opcode 0x%X (%u with a profile, %u with a G1 loadout) to 0x%X; first uid=%llu "
            "revision=%u hp=%d g1=%u/%u/%u/%u",
            filled, opcode, static_cast<unsigned>(rows.size()), static_cast<unsigned>(g1_rows.size()), destination,
            static_cast<unsigned long long>(first_uid), first.revision, first.delta[stat_hp], first.g1_skills[0],
            first.g1_skills[1], first.g1_skills[2], first.g1_skills[3]);
}

int __fastcall SendHook(void* network, void*, std::uint32_t destination, std::uint8_t* packet, int size,
                        std::uint32_t flags) {
    if (g_request && g_settings.enabled && (g_settings.oc_mode || g_settings.room_mode)) {
        const DWORD error = GetLastError();
        PatchPacket(packet, size, destination);
        __try {
            RememberUserInfoPeer(packet, size, destination);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        SetLastError(error);
    }
    return g_send_original(network, destination, packet, size, flags);
}

template <int Index>
int __fastcall HandlerHook(void* self, void* edx) {
    void* previous = g_request;
    g_request = self;
    const int result = g_handler_original[Index](self, edx);
    g_request = previous;
    return result;
}

// ---------------------------------------------------------------------------
// Lobby commands

bool ParseProfile(const TextRow& row, Profile* profile) {
    if (row.size() != 52) return false;
    Profile decoded;
    decoded.unit_uid = static_cast<std::uint64_t>(Int64Or(row, 0));
    decoded.unit_number = static_cast<std::uint32_t>(Int64Or(row, 2));
    decoded.oc_level = static_cast<std::uint8_t>(Int64Or(row, 3));
    decoded.normal_max_lv = static_cast<std::uint8_t>(Int64Or(row, 4));
    decoded.revision = static_cast<std::uint32_t>(Int64Or(row, 5));
    decoded.state = static_cast<std::uint8_t>(Int64Or(row, 6));
    decoded.extra_bonus = static_cast<std::uint8_t>(Int64Or(row, 7));
    decoded.normal_points = static_cast<std::uint8_t>(Int64Or(row, 8));
    for (std::size_t stat = 0; stat < stat_count; ++stat) {
        decoded.normal[stat] = static_cast<std::uint8_t>(Int64Or(row, 9 + stat));
        decoded.over[stat] = static_cast<std::uint8_t>(Int64Or(row, 16 + stat));
        decoded.base[stat] = static_cast<std::int32_t>(Int64Or(row, 27 + stat));
        decoded.normal_stat[stat] = static_cast<std::int32_t>(Int64Or(row, 33 + stat));
        decoded.over_stat[stat] = static_cast<std::int32_t>(Int64Or(row, 39 + stat));
    }
    decoded.over_points = static_cast<std::uint8_t>(Int64Or(row, 15));
    decoded.native_level = static_cast<std::uint8_t>(Int64Or(row, 22));
    decoded.lap_exp = static_cast<std::uint32_t>(Int64Or(row, 23));
    decoded.battles = static_cast<std::uint32_t>(Int64Or(row, 24));
    decoded.grade = static_cast<std::uint8_t>(Int64Or(row, 25));
    decoded.custom_number = static_cast<std::uint32_t>(Int64Or(row, 26));
    decoded.normal_budget = static_cast<std::uint8_t>(Int64Or(row, 45));
    decoded.over_budget = static_cast<std::uint8_t>(Int64Or(row, 46));
    decoded.next_level = static_cast<std::uint8_t>(Int64Or(row, 47));
    decoded.next_probability = static_cast<std::int32_t>(Int64Or(row, 48));
    decoded.next_give_point = static_cast<std::uint8_t>(Int64Or(row, 49));
    decoded.next_battle_cnt = static_cast<std::int32_t>(Int64Or(row, 50));
    decoded.level_max_exp = static_cast<std::int32_t>(Int64Or(row, 51));
    *profile = decoded;
    return true;
}

// Runs sdgo_mod_oc_GetProfile. Returns false on a database failure; ret_val
// carries the procedure's result.
bool QueryProfile(Session& session, std::uint32_t account, std::uint64_t uid, std::int32_t* ret_val,
                  Profile* profile) {
    ResultSets sets;
    if (!session.Query(L"SET NOCOUNT ON; DECLARE @r INT; EXEC dbo.sdgo_mod_oc_GetProfile " +
                           std::to_wstring(account) + L", " + std::to_wstring(uid) + L", @r OUTPUT; SELECT @r;",
                       &sets) ||
        sets.empty() || sets.back().size() != 1)
        return false;
    *ret_val = static_cast<std::int32_t>(Int64Or(sets.back()[0], 0, 2));
    *profile = {};
    if (*ret_val == 0) {
        if (sets.size() != 2 || sets[0].size() != 1 || !ParseProfile(sets[0][0], profile)) return false;
    }
    return true;
}

std::wstring Num(std::int64_t value) { return std::to_wstring(value); }

std::int32_t HandleGetProfile(Session& session, std::uint32_t account, const std::uint8_t* payload,
                              std::uint32_t bytes, std::uint8_t* reply, std::uint32_t* produced) {
    UnitRequest request;
    if (!ReadUnitRequest(payload, bytes, &request)) return static_cast<std::int32_t>(WireStatus::invalid_argument);
    std::int32_t ret_val = 0;
    Profile profile;
    if (!QueryProfile(session, account, request.unit_uid, &ret_val, &profile))
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    WriteProfileReply(reply, ret_val, profile);
    *produced = static_cast<std::uint32_t>(kProfileReplyBytes);
    return static_cast<std::int32_t>(WireStatus::success);
}

template<class Database>
std::int32_t HandleInformation(Database& session, std::uint32_t viewer, const std::uint8_t* payload,
                               std::uint32_t bytes, std::uint8_t* reply, std::uint32_t* produced) {
    UnitRequest request;
    if (!viewer || !ReadUnitRequest(payload, bytes, &request) || !request.unit_uid || request.unit_uid > INT64_MAX)
        return static_cast<std::int32_t>(WireStatus::invalid_argument);
    // The native player card exposes the pilot's selected unit. Applying the
    // same boundary here keeps other units in that pilot's hangar private.
    const bool g1 = g_settings.g1 && g_g1_state.load() == 1;
    std::wstring sql = L"SET NOCOUNT ON; SELECT P.*, UU.Normal_MaxLv, "
        L"ISNULL(UU.UnitSkill_1,0), ISNULL(UU.UnitSkill_2,0), ISNULL(UU.UnitSkill_3,0), ISNULL(UU.UnitSkill_4,0), ";
    sql += g1 ? L"ISNULL(G.Skill_1,0), ISNULL(G.Skill_2,0), ISNULL(G.Skill_3,0), ISNULL(G.Skill_4,0) "
              : L"0,0,0,0 ";
    sql += L"FROM dbo.sdgo_mod_oc_UnitProfile P INNER JOIN dbo.tbl_UserUnits UU "
           L"ON UU.UserUnitNumber=P.UserUnitNumber AND UU.AccountNumber=P.AccountNumber AND UU.UnitNumber=P.UnitNumber ";
    if (g1) sql += L"LEFT JOIN dbo.sdgo_mod_g1_UserUnitSkill G ON G.UserUnitNumber=UU.UserUnitNumber "
                   L"AND G.AccountNumber=UU.AccountNumber AND G.UnitNumber=UU.UnitNumber ";
    sql += L"WHERE P.State=0 AND P.UserUnitNumber=" + std::to_wstring(request.unit_uid) +
           L" AND (UU.AccountNumber=" + std::to_wstring(viewer) +
           L" OR EXISTS (SELECT 1 FROM dbo.tbl_Users U WHERE U.AccountNumber=UU.AccountNumber "
           L"AND U.GoUserUnitNum=UU.UserUnitNumber))";
    ResultSets sets;
    if (!session.Query(sql, &sets) || sets.size() != 1 || sets[0].size() > 1)
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    Information value;
    if (!sets[0].empty()) {
        const auto& row = sets[0][0];
        if (row.size() != 61 || !ParseProfile(TextRow(row.begin(), row.begin() + 52), &value.profile))
            return static_cast<std::int32_t>(WireStatus::database_unavailable);
        const auto slots = Int64Or(row, 52);
        if (slots < 0 || slots > 4) return static_cast<std::int32_t>(WireStatus::database_unavailable);
        value.g2_slots = static_cast<std::uint8_t>(slots);
        for (std::size_t i = 0; i < 4; ++i) {
            value.g2_skills[i] = static_cast<std::uint16_t>(Int64Or(row, 53 + i));
            value.g1_skills[i] = static_cast<std::uint16_t>(Int64Or(row, 57 + i));
        }
    }
    WriteInformationReply(reply, sets[0].empty() ? 1 : 0, value);
    *produced = static_cast<std::uint32_t>(kInformationReplyBytes);
    return static_cast<std::int32_t>(WireStatus::success);
}

std::int32_t HandleSet(Session& session, std::uint32_t account, bool over, const std::uint8_t* payload,
                       std::uint32_t bytes, std::uint8_t* reply, std::uint32_t* produced) {
    SetRequest request;
    if (!ReadSetRequest(payload, bytes, &request)) return static_cast<std::int32_t>(WireStatus::invalid_argument);
    std::wstring sql = L"SET NOCOUNT ON; DECLARE @r INT, @p TINYINT; EXEC dbo.";
    sql += over ? L"sdgo_mod_oc_SetOver " : L"sdgo_mod_oc_SetNormal ";
    sql += Num(account) + L", " + Num(static_cast<std::int64_t>(request.unit_uid));
    for (std::size_t stat = 0; stat < stat_count; ++stat) sql += L", " + Num(request.values[stat]);
    sql += L", " + Num(request.revision) + L", @p OUTPUT, @r OUTPUT; SELECT @r, ISNULL(@p, 0);";
    ResultSets sets;
    if (!session.Query(sql, &sets) || sets.size() != 1 || sets[0].size() != 1 || sets[0][0].size() != 2)
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    SetReply result;
    result.ret_val = static_cast<std::int32_t>(Int64Or(sets[0][0], 0, 1));
    result.remaining = static_cast<std::uint8_t>(Int64Or(sets[0][0], 1));
    std::int32_t profile_ret = 0;
    if (!QueryProfile(session, account, request.unit_uid, &profile_ret, &result.profile))
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    WriteSetReply(reply, result);
    *produced = static_cast<std::uint32_t>(kSetReplyBytes);
    return static_cast<std::int32_t>(WireStatus::success);
}

// EX uses the Mod profile and extension transport. Do not install or invoke
// the retired native sp_SetUserUnitExtraBonus or overwrite native unit levels.
std::int32_t HandleEx(Session& session, std::uint32_t account, bool setting,
                     const std::uint8_t* payload, std::uint32_t bytes,
                     std::uint8_t* reply, std::uint32_t* produced) {
    ExSetRequest request;
    if (setting) {
        if (!ReadExSetRequest(payload, bytes, &request)) return static_cast<std::int32_t>(WireStatus::invalid_argument);
    } else {
        UnitRequest unit;
        if (!ReadUnitRequest(payload, bytes, &unit)) return static_cast<std::int32_t>(WireStatus::invalid_argument);
        request.unit_uid = unit.unit_uid;
    }
    ExReply result;
    result.item = kExSettingItem;
    const auto uid = Num(static_cast<std::int64_t>(request.unit_uid));
    const auto owner = Num(account);
    if (setting) {
        // The retained EX modifier has type 9 in the supported current
        // catalogue. Accept only this item identity, not arbitrary type-9
        // coupons. The original type 5 is also understood for compatible data.
        const std::wstring sql =
            L"SET NOCOUNT ON; SET XACT_ABORT ON; DECLARE @r INT=0,@p INT=0,@old TINYINT,@lv TINYINT,"
            L"@rev INT,@template INT,@count SMALLINT,@left SMALLINT,@rc INT; BEGIN TRY BEGIN TRAN; "
            L"SELECT @template=UnitNumber FROM dbo.tbl_UserUnits WITH(UPDLOCK,HOLDLOCK) WHERE AccountNumber=" + owner +
            L" AND UserUnitNumber=" + uid + L"; IF @@ROWCOUNT<>1 SET @r=2; "
            L"IF @r=0 BEGIN EXEC dbo.sdgo_mod_oc_EnsureProfile " + owner + L"," + uid +
            L",@p OUTPUT; IF @p<>0 SET @r=2; END; "
            L"IF @r=0 BEGIN SELECT @old=ExtraBonus,@lv=OcLevel,@rev=Revision "
            L"FROM dbo.sdgo_mod_oc_UserUnitCustom WITH(UPDLOCK,HOLDLOCK) WHERE AccountNumber=" + owner +
            L" AND UserUnitNumber=" + uid + L" AND UnitNumber=@template AND State=0; "
            L"IF @@ROWCOUNT<>1 SET @r=2; ELSE IF @lv<15 SET @r=3; ELSE IF @rev<>" + Num(request.revision) +
            L" SET @r=8; ELSE IF @old=" + Num(request.ability) + L" SET @r=1; END; "
            L"IF @r=0 BEGIN SELECT @count=V.RemainCount FROM dbo.tbl_UserEtcItemView V WITH(UPDLOCK,HOLDLOCK) "
            L"INNER JOIN dbo.tbl_EtcItems I ON I.EtcItemNumber=V.EtcItemNumber AND I.Type=V.ItemType "
            L"WHERE V.AccountNumber=" + owner + L" AND V.EtcItemNumber=" + Num(kExSettingItem) +
            L" AND V.ItemType IN(5,9); IF @@ROWCOUNT<>1 SET @r=4; ELSE IF @count<1 SET @r=5; END; "
            L"IF @r=0 BEGIN EXEC @rc=dbo.sp_UseEtcItem " + owner + L"," + Num(kExSettingItem) +
            L",1,@left OUTPUT; IF @rc<>0 SET @r=6; END; "
            L"IF @r=0 BEGIN UPDATE dbo.sdgo_mod_oc_UserUnitCustom SET ExtraBonus=" + Num(request.ability) +
            L",Revision=Revision+1,UpdatedAt=GETDATE() WHERE AccountNumber=" + owner + L" AND UserUnitNumber=" + uid +
            L" AND UnitNumber=@template AND State=0 AND OcLevel>=15 AND Revision=@rev; IF @@ROWCOUNT<>1 SET @r=7; END; "
            L"IF @r=0 COMMIT TRAN ELSE ROLLBACK TRAN; END TRY BEGIN CATCH "
            L"IF @@TRANCOUNT>0 ROLLBACK TRAN; DECLARE @error NVARCHAR(4000)=ERROR_MESSAGE(); "
            L"RAISERROR(@error,16,1); RETURN; END CATCH; SELECT @r;";
        ResultSets sets;
        if (!session.Query(sql, &sets) || sets.size() != 1 || sets[0].size() != 1 || sets[0][0].size() != 1)
            return static_cast<std::int32_t>(WireStatus::database_unavailable);
        result.ret_val = static_cast<std::int32_t>(Int64Or(sets[0][0], 0, 7));
    }
    std::int32_t profile_ret = 0;
    if (!QueryProfile(session, account, request.unit_uid, &profile_ret, &result.profile))
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    if (profile_ret != 0) {
        result.ret_val = 2;
        result.profile.unit_uid = request.unit_uid;
    } else if (!setting && result.profile.oc_level < 15) {
        result.ret_val = 3;
    }
    ResultSets items;
    if (!session.Query(L"SET NOCOUNT ON; SELECT ISNULL(MAX(CONVERT(INT,V.RemainCount)),0) "
        L"FROM dbo.tbl_UserEtcItemView V INNER JOIN dbo.tbl_EtcItems I ON I.EtcItemNumber=V.EtcItemNumber AND I.Type=V.ItemType "
        L"WHERE V.AccountNumber=" + owner + L" AND V.EtcItemNumber=" + Num(kExSettingItem) + L" AND V.ItemType IN(5,9);", &items) ||
        items.size() != 1 || items[0].size() != 1)
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    result.remaining = static_cast<std::uint16_t>((std::clamp)(Int64Or(items[0][0], 0), std::int64_t{0}, std::int64_t{32767}));
    WriteExReply(reply, result);
    *produced = static_cast<std::uint32_t>(kExReplyBytes);
    return static_cast<std::int32_t>(WireStatus::success);
}

std::int32_t HandleUpgrade(Session& session, std::uint32_t account, const std::uint8_t* payload,
                           std::uint32_t bytes, std::uint8_t* reply, std::uint32_t* produced) {
    UpgradeRequest request;
    if (!ReadUpgradeRequest(payload, bytes, &request))
        return static_cast<std::int32_t>(WireStatus::invalid_argument);
    std::wstring sql =
        L"SET NOCOUNT ON; SET XACT_ABORT ON; DECLARE @r INT, @un INT, @lv TINYINT, @op TINYINT, "
        L"@c1 SMALLINT, @c2 SMALLINT, @c3 SMALLINT, @ok TINYINT, @prev TINYINT, @now TINYINT, @next TINYINT; "
        L"BEGIN TRAN; EXEC dbo.sdgo_mod_oc_Upgrade " +
        Num(account) + L", " + Num(static_cast<std::int64_t>(request.unit_uid)) + L", " + Num(request.item[0]) +
        L", " + Num(request.item[1]) + L", " + Num(request.item[2]) + L", " + Num(request.count[0]) + L", " +
        Num(request.count[1]) + L", " + Num(request.count[2]) + L", " + Num(g_settings.reward_item) +
        L", @un OUTPUT, @lv OUTPUT, @op OUTPUT, @c1 OUTPUT, @c2 OUTPUT, @c3 OUTPUT, @ok OUTPUT, @prev OUTPUT, "
        L"@now OUTPUT, @next OUTPUT, @r OUTPUT; IF @r = 0 COMMIT TRAN ELSE ROLLBACK TRAN; "
        L"SELECT @r, ISNULL(@ok,0), ISNULL(@prev,0), ISNULL(@now,0), ISNULL(@next,0), ISNULL(@lv,0), "
        L"ISNULL(@op,0), ISNULL(@c1,0), ISNULL(@c2,0), ISNULL(@c3,0);";
    ResultSets sets;
    if (!session.Query(sql, &sets) || sets.size() != 1 || sets[0].size() != 1 || sets[0][0].size() != 10)
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    const auto& row = sets[0][0];
    UpgradeReply result;
    result.ret_val = static_cast<std::int32_t>(Int64Or(row, 0, 8));
    result.success = static_cast<std::uint8_t>(Int64Or(row, 1));
    result.lv_prevention = static_cast<std::uint8_t>(Int64Or(row, 2));
    result.now_lv = static_cast<std::uint8_t>(Int64Or(row, 3));
    result.next_lv = static_cast<std::uint8_t>(Int64Or(row, 4));
    result.oc_level = static_cast<std::uint8_t>(Int64Or(row, 5));
    result.over_points = static_cast<std::uint8_t>(Int64Or(row, 6));
    for (std::size_t index = 0; index < 3; ++index)
        result.item_left[index] = static_cast<std::int16_t>(Int64Or(row, 7 + index));
    std::int32_t profile_ret = 0;
    if (!QueryProfile(session, account, request.unit_uid, &profile_ret, &result.profile))
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    WriteUpgradeReply(reply, result);
    *produced = static_cast<std::uint32_t>(kUpgradeReplyBytes);
    return static_cast<std::int32_t>(WireStatus::success);
}

std::int32_t HandleResetCost(Session& session, std::uint32_t account, const std::uint8_t* payload,
                             std::uint32_t bytes, std::uint8_t* reply, std::uint32_t* produced) {
    WorkRequest request;
    if (!ReadWorkRequest(payload, bytes, &request)) return static_cast<std::int32_t>(WireStatus::invalid_argument);
    ResultSets sets;
    if (!session.Query(L"SET NOCOUNT ON; DECLARE @r INT, @rank TINYINT, @gp INT; EXEC dbo.sdgo_mod_oc_GetResetGP " +
                           Num(account) + L", " + Num(static_cast<std::int64_t>(request.unit_uid)) + L", " +
                           Num(request.work) + L", @rank OUTPUT, @gp OUTPUT, @r OUTPUT; "
                           L"SELECT @r, ISNULL(@rank,0), ISNULL(@gp,0);",
                       &sets) ||
        sets.size() != 1 || sets[0].size() != 1 || sets[0][0].size() != 3)
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    ResetCostReply result;
    result.ret_val = static_cast<std::int32_t>(Int64Or(sets[0][0], 0, 1));
    result.unit_rank = static_cast<std::uint8_t>(Int64Or(sets[0][0], 1));
    result.reset_gp = static_cast<std::int32_t>(Int64Or(sets[0][0], 2));
    WriteResetCostReply(reply, result);
    *produced = static_cast<std::uint32_t>(kResetCostReplyBytes);
    return static_cast<std::int32_t>(WireStatus::success);
}

// The challenge and holdings lists use the same compatibility definition as
// sdgo_mod_oc_Upgrade, including the retained native OC coupons.
template <class Database>
std::int32_t HandleChallengeItems(Database& session, std::uint32_t account, const std::uint8_t* payload,
                                  std::uint32_t bytes, std::uint8_t* reply, std::uint32_t* produced) {
    UnitRequest request;
    if (!ReadUnitRequest(payload, bytes, &request)) return static_cast<std::int32_t>(WireStatus::invalid_argument);
    ResultSets sets;
    if (!session.Query(
            L"SET NOCOUNT ON; DECLARE @lv INT; SELECT @lv = P.OcLevel FROM dbo.sdgo_mod_oc_UserUnitCustom P "
            L"WHERE P.AccountNumber = " + Num(account) + L" AND P.UserUnitNumber = " +
                Num(static_cast<std::int64_t>(request.unit_uid)) +
                L"; SELECT TOP 10 TUEV.EtcItemNumber, TUEV.RemainCount, ISNULL(TE.ProbabilityPlus,0), "
                L"ISNULL(TE.LvPrevention,0), ISNULL(TE.UseMinLv,0), ISNULL(TE.UseMaxLv,0) "
                L"FROM dbo.tbl_UserEtcItemView TUEV INNER JOIN dbo.sdgo_mod_oc_ChallengeItemDefinition TE "
                L"ON TUEV.EtcItemNumber = TE.EtcItemNumber AND TUEV.ItemType = TE.ItemType "
                L"WHERE @lv IS NOT NULL AND TUEV.AccountNumber = " + Num(account) +
                L" AND TUEV.RemainCount > 0 "
                L"AND @lv BETWEEN ISNULL(TE.UseMinLv,0) AND ISNULL(TE.UseMaxLv,255) ORDER BY TUEV.EtcItemNumber;",
            &sets) ||
        sets.size() != 1)
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    ChallengeItemsReply result;
    for (const auto& row : sets[0]) {
        if (row.size() != 6 || result.count >= kChallengeItemMax) continue;
        auto& item = result.items[result.count];
        item.item = static_cast<std::int32_t>(Int64Or(row, 0));
        item.count = static_cast<std::int16_t>(std::min<std::int64_t>(Int64Or(row, 1), 32767));
        item.probability_plus = static_cast<std::int16_t>(std::min<std::int64_t>(Int64Or(row, 2), 32767));
        item.lv_prevention = static_cast<std::uint8_t>(Int64Or(row, 3) ? 1 : 0);
        item.min_level = static_cast<std::uint8_t>(std::clamp<std::int64_t>(Int64Or(row, 4), 0, 255));
        item.max_level = static_cast<std::uint8_t>(std::clamp<std::int64_t>(Int64Or(row, 5), 0, 255));
        if (item.item > 0 && item.count > 0) ++result.count;
    }
    WriteChallengeItemsReply(reply, result);
    *produced = static_cast<std::uint32_t>(kChallengeItemsReplyBytes);
    return static_cast<std::int32_t>(WireStatus::success);
}

// Every supported OC item the account holds, regardless of its usable level:
// the ITEM box of the OC tab.
template <class Database>
std::int32_t HandleOwnedItems(Database& session, std::uint32_t account, const std::uint8_t* payload,
                              std::uint32_t bytes, std::uint8_t* reply, std::uint32_t* produced) {
    UnitRequest request;
    if (!ReadUnitRequest(payload, bytes, &request)) return static_cast<std::int32_t>(WireStatus::invalid_argument);
    ResultSets sets;
    if (!session.Query(
            L"SET NOCOUNT ON; SELECT TOP 10 TUEV.EtcItemNumber, TUEV.RemainCount, ISNULL(TE.ProbabilityPlus,0), "
            L"ISNULL(TE.LvPrevention,0), ISNULL(TE.UseMinLv,0), ISNULL(TE.UseMaxLv,0) "
            L"FROM dbo.tbl_UserEtcItemView TUEV INNER JOIN dbo.sdgo_mod_oc_ChallengeItemDefinition TE "
            L"ON TUEV.EtcItemNumber = TE.EtcItemNumber AND TUEV.ItemType = TE.ItemType "
            L"WHERE TUEV.AccountNumber = " + Num(account) +
                L" AND TUEV.RemainCount > 0 "
                L"ORDER BY TUEV.EtcItemNumber;",
            &sets) ||
        sets.size() != 1)
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    ChallengeItemsReply result;
    for (const auto& row : sets[0]) {
        if (row.size() != 6 || result.count >= kChallengeItemMax) continue;
        auto& item = result.items[result.count];
        item.item = static_cast<std::int32_t>(Int64Or(row, 0));
        item.count = static_cast<std::int16_t>(std::min<std::int64_t>(Int64Or(row, 1), 32767));
        item.probability_plus = static_cast<std::int16_t>(std::min<std::int64_t>(Int64Or(row, 2), 32767));
        item.lv_prevention = static_cast<std::uint8_t>(Int64Or(row, 3) ? 1 : 0);
        item.min_level = static_cast<std::uint8_t>(std::clamp<std::int64_t>(Int64Or(row, 4), 0, 255));
        item.max_level = static_cast<std::uint8_t>(std::clamp<std::int64_t>(Int64Or(row, 5), 0, 255));
        if (item.item > 0 && item.count > 0) ++result.count;
    }
    WriteChallengeItemsReply(reply, result);
    *produced = static_cast<std::uint32_t>(kChallengeItemsReplyBytes);
    return static_cast<std::int32_t>(WireStatus::success);
}

std::int32_t HandleReset(Session& session, std::uint32_t account, const std::uint8_t* payload,
                         std::uint32_t bytes, std::uint8_t* reply, std::uint32_t* produced) {
    WorkRequest request;
    if (!ReadWorkRequest(payload, bytes, &request)) return static_cast<std::int32_t>(WireStatus::invalid_argument);
    const std::wstring billing = L"[" + g_billing_db + L"]";
    const std::wstring sql =
        L"SET NOCOUNT ON; SET XACT_ABORT ON; DECLARE @r INT, @rank TINYINT, @gp INT, @np TINYINT, @op TINYINT, "
        L"@charged INT; SET @charged = 0; EXEC dbo.sdgo_mod_oc_GetResetGP " +
        Num(account) + L", " + Num(static_cast<std::int64_t>(request.unit_uid)) + L", " + Num(request.work) +
        L", @rank OUTPUT, @gp OUTPUT, @r OUTPUT; IF @r = 0 BEGIN BEGIN TRAN; IF ISNULL(@gp, 0) > 0 BEGIN "
        L"UPDATE " + billing + L".dbo.tbls_AccountPocket SET f_GP = f_GP - @gp WHERE f_idx = " + Num(account) +
        L" AND f_GP >= @gp; IF @@ROWCOUNT <> 1 BEGIN ROLLBACK TRAN; SET @r = " + Num(reset_insufficient_gp) +
        L"; END ELSE SET @charged = @gp; END "
        L"IF @r = 0 BEGIN EXEC dbo.sdgo_mod_oc_Reset " + Num(account) + L", " +
        Num(static_cast<std::int64_t>(request.unit_uid)) + L", " + Num(request.work) +
        L", @np OUTPUT, @op OUTPUT, @r OUTPUT; IF @r = 0 COMMIT TRAN ELSE BEGIN ROLLBACK TRAN; SET @charged = 0; END END END "
        L"SELECT @r, ISNULL(@np,0), ISNULL(@op,0), @charged;";
    ResultSets sets;
    if (!session.Query(sql, &sets) || sets.size() != 1 || sets[0].size() != 1 || sets[0][0].size() != 4)
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    ResetReply result;
    result.ret_val = static_cast<std::int32_t>(Int64Or(sets[0][0], 0, 4));
    result.normal_points = static_cast<std::uint8_t>(Int64Or(sets[0][0], 1));
    result.over_points = static_cast<std::uint8_t>(Int64Or(sets[0][0], 2));
    result.charged_gp = static_cast<std::int32_t>(Int64Or(sets[0][0], 3));
    std::int32_t profile_ret = 0;
    if (!QueryProfile(session, account, request.unit_uid, &profile_ret, &result.profile))
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    WriteResetReply(reply, result);
    *produced = static_cast<std::uint32_t>(kResetReplyBytes);
    return static_cast<std::int32_t>(WireStatus::success);
}

// --- G改 1.0 commands ---------------------------------------------------------

std::int32_t HandleG1Rules(const std::uint8_t* payload, std::uint32_t bytes, std::uint8_t* reply,
                           std::uint32_t* produced) {
    G1RulesRequest request;
    if (!ReadG1RulesRequest(payload, bytes, &request)) return static_cast<std::int32_t>(WireStatus::invalid_argument);
    G1RulesReply result;
    result.ret_val = g_settings.g1 ? g1_ok : g1_unavailable;
    result.total = static_cast<std::uint16_t>(g_g1_rules.size());
    result.page = request.page;
    result.categories = static_cast<std::uint8_t>(g_g1_categories.size());
    const std::size_t first = static_cast<std::size_t>(request.page) * kG1RulesPerPage;
    for (std::size_t index = first; index < g_g1_rules.size() && result.count < kG1RulesPerPage; ++index)
        result.rules[result.count++] = g_g1_rules[index];
    WriteG1RulesReply(reply, result);
    *produced = static_cast<std::uint32_t>(kG1RulesReplyBytes);
    return static_cast<std::int32_t>(WireStatus::success);
}

std::int32_t HandleG1Categories(std::uint8_t* reply, std::uint32_t* produced) {
    G1CategoriesReply result;
    result.ret_val = g_settings.g1 ? g1_ok : g1_unavailable;
    for (const auto& name : g_g1_categories) {
        if (result.count >= kG1CategoryMax) break;
        auto& slot = result.names[result.count++];
        for (std::size_t c = 0; c < name.size() && c + 1 < kG1CategoryNameUnits; ++c) slot[c] = name[c];
    }
    WriteG1CategoriesReply(reply, result);
    *produced = static_cast<std::uint32_t>(kG1CategoriesReplyBytes);
    return static_cast<std::int32_t>(WireStatus::success);
}

// Runs sdgo_mod_g1_Get; false on a database failure.
bool QueryG1(Session& session, std::uint32_t account, std::uint64_t uid, std::int32_t* ret_val, G1Loadout* loadout) {
    ResultSets sets;
    if (!session.Query(L"SET NOCOUNT ON; DECLARE @r INT; EXEC dbo.sdgo_mod_g1_Get " + std::to_wstring(account) + L", " +
                           std::to_wstring(uid) + L", @r OUTPUT; SELECT @r;",
                       &sets) ||
        sets.empty() || sets.back().size() != 1)
        return false;
    *ret_val = static_cast<std::int32_t>(Int64Or(sets.back()[0], 0, g1_unit_missing));
    *loadout = {};
    loadout->unit_uid = uid;
    if (*ret_val != 0) return true;
    if (sets.size() != 2 || sets[0].size() != 1 || sets[0][0].size() != 12) return false;
    const auto& row = sets[0][0];
    for (std::size_t slot = 0; slot < 4; ++slot) loadout->skills[slot] = static_cast<std::uint16_t>(Int64Or(row, 1 + slot));
    loadout->reset_count = static_cast<std::uint16_t>(Int64Or(row, 5));
    loadout->normal_max = static_cast<std::uint8_t>(Int64Or(row, 6));
    loadout->unit_level = static_cast<std::uint8_t>(Int64Or(row, 7));
    loadout->user_level = static_cast<std::uint8_t>(Int64Or(row, 8));
    loadout->category = static_cast<std::uint8_t>(Int64Or(row, 9, 255));
    loadout->revision = static_cast<std::uint32_t>(Int64Or(row, 10));
    loadout->reset_cost = static_cast<std::int32_t>(Int64Or(row, 11, -1));
    return true;
}

std::int32_t FinishG1(Session& session, std::uint32_t account, std::uint64_t uid, G1Reply* result,
                      std::uint8_t* reply, std::uint32_t* produced) {
    std::int32_t get_ret = 0;
    if (!QueryG1(session, account, uid, &get_ret, &result->loadout))
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    if (result->ret_val == 0 && get_ret != 0) result->ret_val = get_ret;
    WriteG1Reply(reply, *result);
    *produced = static_cast<std::uint32_t>(kG1ReplyBytes);
    return static_cast<std::int32_t>(WireStatus::success);
}

std::int32_t HandleG1Get(Session& session, std::uint32_t account, const std::uint8_t* payload, std::uint32_t bytes,
                         std::uint8_t* reply, std::uint32_t* produced) {
    UnitRequest request;
    if (!ReadUnitRequest(payload, bytes, &request)) return static_cast<std::int32_t>(WireStatus::invalid_argument);
    G1Reply result;
    return FinishG1(session, account, request.unit_uid, &result, reply, produced);
}

std::int32_t HandleG1Set(Session& session, std::uint32_t account, const std::uint8_t* payload, std::uint32_t bytes,
                         std::uint8_t* reply, std::uint32_t* produced) {
    G1SetRequest request;
    if (!ReadG1SetRequest(payload, bytes, &request)) return static_cast<std::int32_t>(WireStatus::invalid_argument);
    std::wstring sql = L"SET NOCOUNT ON; DECLARE @r INT; EXEC dbo.sdgo_mod_g1_Set " + Num(account) + L", " +
                       Num(static_cast<std::int64_t>(request.unit_uid));
    for (auto skill : request.skills) sql += L", " + Num(skill);
    sql += L", " + Num(request.revision) + L", @r OUTPUT; SELECT @r;";
    ResultSets sets;
    if (!session.Query(sql, &sets) || sets.size() != 1 || sets[0].size() != 1 || sets[0][0].size() != 1)
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    G1Reply result;
    result.ret_val = static_cast<std::int32_t>(Int64Or(sets[0][0], 0, g1_unit_missing));
    return FinishG1(session, account, request.unit_uid, &result, reply, produced);
}

std::int32_t HandleG1Reset(Session& session, std::uint32_t account, const std::uint8_t* payload, std::uint32_t bytes,
                           std::uint8_t* reply, std::uint32_t* produced) {
    UnitRequest request;
    if (!ReadUnitRequest(payload, bytes, &request)) return static_cast<std::int32_t>(WireStatus::invalid_argument);
    const std::wstring billing = L"[" + g_billing_db + L"]";
    const std::wstring uid = Num(static_cast<std::int64_t>(request.unit_uid));
    const std::wstring sql =
        L"SET NOCOUNT ON; SET XACT_ABORT ON; DECLARE @r INT, @gp INT, @charged INT; SET @charged = 0; "
        L"EXEC dbo.sdgo_mod_g1_GetResetCost " + Num(account) + L", " + uid + L", @gp OUTPUT, @r OUTPUT; "
        L"IF @r = 101 SET @r = " + Num(g1_reset_unit_level) + L"; IF @r = 102 SET @r = " + Num(g1_nothing_to_reset) + L"; "
        L"IF @r = 0 BEGIN BEGIN TRAN; IF ISNULL(@gp, 0) > 0 BEGIN "
        L"UPDATE " + billing + L".dbo.tbls_AccountPocket SET f_GP = f_GP - @gp WHERE f_idx = " + Num(account) +
        L" AND f_GP >= @gp; IF @@ROWCOUNT <> 1 BEGIN ROLLBACK TRAN; SET @r = " + Num(reset_insufficient_gp) +
        L"; END ELSE SET @charged = @gp; END "
        L"IF @r = 0 BEGIN EXEC dbo.sdgo_mod_g1_Reset " + Num(account) + L", " + uid +
        L", @r OUTPUT; IF @r = 0 COMMIT TRAN ELSE BEGIN ROLLBACK TRAN; SET @charged = 0; END END END "
        L"SELECT @r, @charged;";
    ResultSets sets;
    if (!session.Query(sql, &sets) || sets.size() != 1 || sets[0].size() != 1 || sets[0][0].size() != 2)
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    G1Reply result;
    result.ret_val = static_cast<std::int32_t>(Int64Or(sets[0][0], 0, g1_unit_missing));
    result.charged_gp = static_cast<std::int32_t>(Int64Or(sets[0][0], 1));
    return FinishG1(session, account, request.unit_uid, &result, reply, produced);
}

std::int32_t HandleMode(std::uint8_t* reply, std::uint32_t* produced) {
    ModeReply mode;
    mode.enabled = g_settings.enabled ? 1 : 0;
    // "room" mode also reports oc_mode: the OC pages and requests are available,
    // and kModeFlagRoomRule tells newer clients that the room decides battles.
    mode.oc_mode = g_settings.enabled && (g_settings.oc_mode || g_settings.room_mode) ? 1 : 0;
    mode.schema_version = kSchemaVersion;
    // Mode is queried before OpenGameSession lazily initializes the schema.
    // Advertise implemented capabilities independently of that readiness state:
    // clients retain this reply, while EX requests still require a valid session.
    mode.flags = (SchemaReady() ? kModeFlagSchemaReady : 0u) |
                 (mode.enabled ? kModeFlagExperience : 0u) |
                 (mode.oc_mode ? kModeFlagEx : 0u) |
                 (g_settings.enabled && g_settings.room_mode ? kModeFlagRoomRule : 0u) |
                 (g_settings.enabled && g_settings.room_mode && g_settings.g1 ? kModeFlagG1 : 0u);
    WriteModeReply(reply, 0, mode);
    *produced = static_cast<std::uint32_t>(kModeReplyBytes);
    return static_cast<std::int32_t>(WireStatus::success);
}

// Replays the native user-info handler (CRequest::ReqUserInfo) for the
// account to every peer that already holds its user info, except the agent
// that carried this request. The copied request keeps the native database
// sessions (+0x14 game, +0x20 and +0x24 by the user-info builder); only the
// destination ([0]) and the packet buffer ([2]) change.
unsigned RefreshUserInfo(std::uint32_t account) {
    if (!g_current_request) return 0;
    void* request = g_current_request();
    if (!request) return 0;
    std::uint32_t origin = 0;
    if (!ReadAt(request, 0, &origin)) return 0;
    std::array<std::uint32_t, 4> peers{};
    AcquireSRWLockShared(&g_user_info_lock);
    for (const auto& entry : g_user_info_peers)
        if (entry.account == account) { peers = entry.peers; break; }
    ReleaseSRWLockShared(&g_user_info_lock);
    unsigned sent = 0;
    for (auto peer : peers) {
        if (!peer || peer == origin) continue;
        alignas(8) std::uint8_t fake[0x80] = {};
        alignas(8) std::uint8_t buffer[0x440] = {};
        bool copied = false;
        __try {
            std::memcpy(fake, request, sizeof(fake));
            copied = true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        if (!copied) break;
        std::memcpy(fake, &peer, sizeof(peer));
        void* buffer_pointer = buffer;
        std::memcpy(fake + 8, &buffer_pointer, sizeof(buffer_pointer));
        std::memcpy(buffer, &kUserInfoRequest, sizeof(kUserInfoRequest));
        std::memcpy(buffer + 2, &account, sizeof(account));
        __try {
            // Through the hook, so this send is filled like any other.
            if (HandlerHook<3>(fake, nullptr) == 0) ++sent;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    if (g_settings.log_fill && InterlockedDecrement(&g_refresh_log_budget) >= 0)
        Log(SDGO_LOG_INFO, "oc user info refreshed for account %u on %u peer(s)", account, sent);
    return sent;
}

std::int32_t __cdecl ExtensionHandler(void*, std::uint32_t actor, std::uint16_t command, const std::uint8_t* payload,
                                      std::uint32_t payload_bytes, void*, void* game_database,
                                      std::uint8_t* reply, std::uint32_t reply_capacity, std::uint32_t* produced) {
    if (!reply || !produced || reply_capacity < (std::max)(kUpgradeReplyBytes, kG1RulesReplyBytes) || !actor)
        return static_cast<std::int32_t>(WireStatus::transport_invalid);
    *produced = 0;
    const auto wrapped = static_cast<Command>(command);
    if (wrapped == Command::mode) return HandleMode(reply, produced);
    if (wrapped == Command::experience && g_settings.enabled) {
        xp::Request request;
        xp::Reply result;
        if (reply_capacity < xp::replyBytes || !xp::Read(payload, payload_bytes, request))
            return static_cast<std::int32_t>(WireStatus::invalid_argument);
        Session session(20);
        if (!game_database || !session.Open(game_database) || !ValidateConnection(game_database, session) ||
            !server::Experience(session, g_billing_db, actor, request, result)) {
            Log(SDGO_LOG_ERROR, "experience transaction unavailable action=%d unit=%llu",
                static_cast<int>(request.action), static_cast<unsigned long long>(request.before.uid));
            return static_cast<std::int32_t>(WireStatus::database_unavailable);
        }
        xp::Write(reply, result);
        *produced = static_cast<std::uint32_t>(xp::replyBytes);
        if (result.result == xp::Result::ok && request.action == xp::Action::apply) RefreshUserInfo(actor);
        return static_cast<std::int32_t>(WireStatus::success);
    }
    if (!g_settings.enabled || !(g_settings.oc_mode || g_settings.room_mode))
        return static_cast<std::int32_t>(WireStatus::disabled);
    if (wrapped == Command::g1_rules) return HandleG1Rules(payload, payload_bytes, reply, produced);
    if (wrapped == Command::g1_categories) return HandleG1Categories(reply, produced);
    std::int32_t status = static_cast<std::int32_t>(WireStatus::invalid_argument);
    if (wrapped == Command::g1_get || wrapped == Command::g1_set || wrapped == Command::g1_reset) {
        if (!g_settings.g1) {
            G1Reply result;
            result.ret_val = g1_unavailable;
            WriteG1Reply(reply, result);
            *produced = static_cast<std::uint32_t>(kG1ReplyBytes);
            return static_cast<std::int32_t>(WireStatus::success);
        }
        Session session(20);
        if (!OpenG1Session(game_database, session)) return static_cast<std::int32_t>(WireStatus::database_unavailable);
        if (wrapped == Command::g1_get) return HandleG1Get(session, actor, payload, payload_bytes, reply, produced);
        status = wrapped == Command::g1_set ? HandleG1Set(session, actor, payload, payload_bytes, reply, produced)
                                            : HandleG1Reset(session, actor, payload, payload_bytes, reply, produced);
    } else {
        Session session(20);
        if (!OpenGameSession(game_database, session))
            return static_cast<std::int32_t>(WireStatus::database_unavailable);
        switch (wrapped) {
        case Command::information:
            return HandleInformation(session, actor, payload, payload_bytes, reply, produced);
        case Command::get_profile:
            return HandleGetProfile(session, actor, payload, payload_bytes, reply, produced);
        case Command::ex_info:
            return HandleEx(session, actor, false, payload, payload_bytes, reply, produced);
        case Command::ex_set:
            status = HandleEx(session, actor, true, payload, payload_bytes, reply, produced);
            break;
        case Command::set_normal:
            status = HandleSet(session, actor, false, payload, payload_bytes, reply, produced);
            break;
        case Command::set_over:
            status = HandleSet(session, actor, true, payload, payload_bytes, reply, produced);
            break;
        case Command::upgrade:
            status = HandleUpgrade(session, actor, payload, payload_bytes, reply, produced);
            break;
        case Command::reset_cost:
            return HandleResetCost(session, actor, payload, payload_bytes, reply, produced);
        case Command::challenge_items:
            return HandleChallengeItems(session, actor, payload, payload_bytes, reply, produced);
        case Command::owned_items:
            return HandleOwnedItems(session, actor, payload, payload_bytes, reply, produced);
        case Command::reset:
            status = HandleReset(session, actor, payload, payload_bytes, reply, produced);
            break;
        default:
            return static_cast<std::int32_t>(WireStatus::invalid_argument);
        }
    }
    // A changed profile or loadout reaches the Battle servers through the native user info.
    std::int32_t ret_val = -1;
    if (status == static_cast<std::int32_t>(WireStatus::success) && *produced >= sizeof(ret_val))
        std::memcpy(&ret_val, reply, sizeof(ret_val));
    if (ret_val == 0) RefreshUserInfo(actor);
    return status;
}

// ---------------------------------------------------------------------------
// Load

bool ReadDatabaseNames() {
    wchar_t executable[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, executable, static_cast<DWORD>(std::size(executable)));
    if (!length || length >= std::size(executable)) return false;
    std::wstring ini(executable, executable + length);
    const auto slash = ini.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return false;
    ini.resize(slash + 1);
    ini += L"WorldServer.ini";
    wchar_t game[128] = {};
    wchar_t billing[128] = {};
    const DWORD game_length = GetPrivateProfileStringW(L"DB Game", L"DBName", L"", game,
                                                       static_cast<DWORD>(std::size(game)), ini.c_str());
    const DWORD billing_length = GetPrivateProfileStringW(L"DB StoreBilling", L"DBName", L"", billing,
                                                          static_cast<DWORD>(std::size(billing)), ini.c_str());
    if (!game_length || game_length >= std::size(game) - 1 || !billing_length ||
        billing_length >= std::size(billing) - 1)
        return false;
    for (const auto* name : {game, billing})
        for (const wchar_t* c = name; *c; ++c)
            if (!(iswalnum(*c) || *c == L'_')) return false;
    g_game_db = game;
    g_billing_db = billing;
    return true;
}

bool RegisterExtension() {
    HMODULE gift = GetModuleHandleW(L"friend_unit_gift_server.dll");
    if (!gift) return false;
    const auto register_fn = reinterpret_cast<sdgo::friend_unit_gift::RegisterExtensionFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_REGISTER_EXTENSION_EXPORT));
    g_current_request = reinterpret_cast<sdgo::friend_unit_gift::CurrentRequestFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_CURRENT_REQUEST_EXPORT));
    if (!g_current_request && g_api && g_api->Log)
        g_api->Log(g_mod, SDGO_LOG_WARN,
                   "friend_unit_gift_server has no current-request export; Battle servers refresh OC values on the "
                   "next channel entry");
    return register_fn && register_fn(kFirstCommand, kLastCommand, &ExtensionHandler, nullptr) != 0;
}

} // namespace

SDGO_MOD_ENTRY {
    if (!api || !mod || api->version != SDGO_API_VERSION || !api->host_key || !api->Symbol || !api->HookCode ||
        !api->Log || !api->ModDirectory)
        return 0;
    g_api = api;
    g_mod = mod;
    if (std::strcmp(api->host_key, kWorldHost) != 0) return 0;
    g_settings.enabled = api->SettingInt(mod, "Enabled", 0) != 0;
    char mode[32] = {};
    api->SettingString(mod, "Mode", "current", mode, sizeof(mode));
    g_settings.oc_mode = _stricmp(mode, "oc") == 0;
    g_settings.room_mode = _stricmp(mode, "room") == 0;
    g_settings.log_fill = api->SettingInt(mod, "LogFill", 1) != 0;
    g_settings.reward_item = api->SettingInt(mod, "RewardItem", 3240013);
    const wchar_t* directory = api->ModDirectory(mod);
    if (!directory) return 0;
    g_mod_directory = directory;
    if (g_settings.enabled && g_settings.room_mode) g_settings.g1 = LoadG1Rules();
    if (!g_settings.enabled) {
        api->Log(mod, SDGO_LOG_INFO, "over-custom disabled; records and lobby requests stay native");
        return 0;
    }
    if (!ReadDatabaseNames()) {
        api->Log(mod, SDGO_LOG_ERROR,
                 "WorldServer.ini [DB Game]/[DB StoreBilling] DBName are required; over-custom inactive");
        return 0;
    }
    const char* handlers[] = {
        "oc_custom.world_req_unit_slot_page",
        "oc_custom.world_req_active_wait_unit",
        "oc_custom.world_req_get_user_unit_info",
        "oc_custom.world_req_user_info",
        "oc_custom.world_req_battle_end_user",
    };
    void* detours[] = {
        reinterpret_cast<void*>(&HandlerHook<0>), reinterpret_cast<void*>(&HandlerHook<1>),
        reinterpret_cast<void*>(&HandlerHook<2>), reinterpret_cast<void*>(&HandlerHook<3>),
        reinterpret_cast<void*>(&HandlerHook<4>),
    };
    for (std::size_t index = 0; index < std::size(handlers); ++index) {
        if (!api->HookCode(mod, handlers[index], detours[index],
                           reinterpret_cast<void**>(&g_handler_original[index])))
            return 0;
    }
    if (!api->HookCode(mod, "oc_custom.world_send", reinterpret_cast<void*>(&SendHook),
                       reinterpret_cast<void**>(&g_send_original)))
        return 0;
    const bool lobby = RegisterExtension();
    if (!lobby)
        api->Log(mod, SDGO_LOG_WARN,
                 "friend_unit_gift_server is not loaded; OC lobby requests are unavailable (records still carry "
                 "existing allocations)");
    api->Log(mod, SDGO_LOG_INFO, "ready: mode=%s lobby=%s game=%ls g1=%u skill(s) in %u categor(ies)",
             g_settings.room_mode ? "room" : g_settings.oc_mode ? "oc" : "current",
             lobby ? "carrier" : "none", g_game_db.c_str(), static_cast<unsigned>(g_g1_rules.size()),
             static_cast<unsigned>(g_g1_categories.size()));
    return 1;
}
