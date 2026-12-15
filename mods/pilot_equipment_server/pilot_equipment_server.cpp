#define DBINITCONSTANTS
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "pilot_db.h"
#include "sdgo/friend_unit_gift_protocol.h"
#include "sdgo/pilot_equipment_protocol.h"
#include "sdgo/sdgo_api.h"

namespace {

using namespace sdgo::pilot_equipment;
using namespace sdgo::pilot_equipment::server;
using sdgo::friend_unit_gift::WireStatus;

constexpr const char* kWorldHost = "WorldServer-548A86E3-0010C000";
constexpr const wchar_t* kPilotContextHex = L"0x5344474F50494C4F544F5031";

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
bool g_enabled = true;
std::wstring g_schema_sql;
volatile LONG g_schema_verified = 0;

void Log(int level, const char* fmt, ...) {
    if (!g_api || !g_api->Log) return;
    char buf[384];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    g_api->Log(g_mod, level, "%s", buf);
}

bool LoadSchemaSql(const SdgoApi* api, SdgoMod* mod) {
    if (!api || !mod || !api->ModDirectory) return false;
    std::wstring path = api->ModDirectory(mod);
    if (path.empty()) return false;
    if (path.back() != L'\\' && path.back() != L'/') path.push_back(L'\\');
    path += L"pilot_schema.sql";

    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    const std::string bytes((std::istreambuf_iterator<char>(file)), {});
    if (bytes.empty() || bytes.size() > 65536) return false;
    g_schema_sql.clear();
    g_schema_sql.reserve(bytes.size());
    for (unsigned char c : bytes) {
        if (c > 127) return false;
        g_schema_sql.push_back(static_cast<wchar_t>(c));
    }
    return true;
}

bool TryReplayReceipt(PilotSession& session,
                      const std::array<std::uint8_t, 16>& token,
                      std::uint32_t actor,
                      std::uint16_t command,
                      std::uint8_t* reply_payload,
                      std::uint32_t reply_capacity,
                      std::uint32_t* reply_bytes,
                      bool* found) noexcept {
    *found = false;
    ResultSets rs;
    const std::wstring sql =
        L"SELECT AccountNumber, Command, CONVERT(varchar(max), Reply, 2) "
        L"FROM dbo.sdgo_mod_pilot_Receipt WITH(UPDLOCK, HOLDLOCK) "
        L"WHERE AccountNumber=" +
        Num(actor) + L" AND Token=" + HexLiteral(token.data(), token.size()) + L";";
    if (!session.Query(sql, &rs)) return false;
    if (rs.empty() || rs[0].empty()) return true;

    *found = true;
    const auto& row = rs[0][0];
    std::int64_t recActor = 0;
    std::int64_t recCmd = 0;
    std::vector<std::uint8_t> rawReply;
    if (row.size() < 3 || !ParseI64(row[0], &recActor) || !ParseI64(row[1], &recCmd) ||
        recActor != static_cast<std::int64_t>(actor) ||
        recCmd != static_cast<std::int64_t>(command) ||
        !DecodeHexString(row[2], &rawReply) || rawReply.size() > reply_capacity) {
        return false;
    }
    std::memcpy(reply_payload, rawReply.data(), rawReply.size());
    if (rawReply.size() >= 3) {
        reply_payload[2] = 1; // replayed
    }
    *reply_bytes = static_cast<std::uint32_t>(rawReply.size());
    return true;
}

std::int32_t HandleListState(std::uint32_t actor,
                             const std::uint8_t* payload,
                             std::uint32_t payload_bytes,
                             void* game_database,
                             std::uint8_t* reply_payload,
                             std::uint32_t reply_capacity,
                             std::uint32_t* reply_bytes) noexcept {
    ListStateRequest req{};
    if (!wire::DecodeListStateRequest(payload, payload_bytes, &req)) {
        return static_cast<std::int32_t>(WireStatus::invalid_argument);
    }

    ListStateReply rep{};
    rep.schema_version = kSchemaVersion;
    rep.enabled = g_enabled ? 1 : 0;

    if (!g_enabled || !game_database) {
        if (!wire::EncodeListStateReply(rep, reply_payload, reply_capacity, reply_bytes)) {
            return static_cast<std::int32_t>(WireStatus::transport_invalid);
        }
        return static_cast<std::int32_t>(WireStatus::success);
    }

    PilotSession session(15);
    if (!session.Open(game_database) ||
        !EnsurePilotSchema(session, g_schema_sql, &g_schema_verified)) {
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }

    ResultSets countRs;
    const std::wstring countSql =
        L"SELECT COUNT(*) "
        L"FROM dbo.sdgo_mod_pilot_Ownership o "
        L"JOIN dbo.sdgo_mod_pilot_Catalog c ON c.PilotId = o.PilotId AND c.Enabled = 1 "
        L"WHERE o.AccountNumber=" +
        Num(actor) +
        L"; SELECT COALESCE((SELECT TOP 1 a.PilotId "
        L"FROM dbo.sdgo_mod_pilot_Assignment a "
        L"JOIN dbo.tbl_UserUnits u ON u.UserUnitNumber = a.UserUnitNumber AND u.AccountNumber=" +
        Num(actor) +
        L" JOIN dbo.sdgo_mod_pilot_Catalog c ON c.PilotId = a.PilotId AND c.Enabled = 1 "
        L"WHERE a.AccountNumber=" +
        Num(actor) + L" AND a.UserUnitNumber=" + UNum(req.target_unit_uid) + L"), 0);";
    if (!session.Query(countSql, &countRs) || countRs.size() < 2 || countRs[0].empty() ||
        countRs[1].empty()) {
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }

    std::int64_t totalOwned = 0;
    std::int64_t currentPilot = 0;
    if (!ParseI64(countRs[0][0][0], &totalOwned) ||
        !ParseI64(countRs[1][0][0], &currentPilot) || totalOwned < 0 || currentPilot < 0) {
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }

    const std::uint16_t clampedOwned =
        static_cast<std::uint16_t>((std::min<std::int64_t>)(totalOwned, 65535));
    const std::uint16_t totalPages =
        clampedOwned == 0
            ? 1
            : static_cast<std::uint16_t>((clampedOwned + kMaxEntriesPerPage - 1) / kMaxEntriesPerPage);
    const std::uint16_t page = (std::min)(req.page, totalPages);

    rep.total_owned = clampedOwned;
    rep.total_pages = totalPages;
    rep.page = page;
    rep.current_unit_pilot_id = static_cast<std::uint32_t>(currentPilot);

    if (clampedOwned > 0) {
        const std::int64_t startRow = static_cast<std::int64_t>(page - 1) * kMaxEntriesPerPage + 1;
        const std::int64_t endRow = startRow + static_cast<std::int64_t>(kMaxEntriesPerPage) - 1;
        const std::wstring listSql =
            L"WITH owned AS ("
            L"  SELECT ROW_NUMBER() OVER (ORDER BY c.PilotId ASC) AS rn,"
            L"         c.PilotId, c.Name, c.NativeSkillId, c.AwakenVoicePath,"
            L"         c.CutinTexturePath, c.CutinStyle,"
            L"         ISNULL(u.UserUnitNumber, CONVERT(bigint, 0)) AS AssignedUnitUid "
            L"  FROM dbo.sdgo_mod_pilot_Ownership o "
            L"  JOIN dbo.sdgo_mod_pilot_Catalog c ON c.PilotId = o.PilotId AND c.Enabled = 1 "
            L"  LEFT JOIN dbo.sdgo_mod_pilot_Assignment a "
            L"    ON a.AccountNumber = o.AccountNumber AND a.PilotId = o.PilotId "
            L"  LEFT JOIN dbo.tbl_UserUnits u "
            L"    ON u.UserUnitNumber = a.UserUnitNumber AND u.AccountNumber = o.AccountNumber "
            L"  WHERE o.AccountNumber=" +
            Num(actor) +
            L") "
            L"SELECT PilotId, Name, NativeSkillId, AwakenVoicePath, CutinTexturePath,"
            L"       CutinStyle, AssignedUnitUid "
            L"FROM owned WHERE rn BETWEEN " +
            Num(startRow) + L" AND " + Num(endRow) + L" ORDER BY rn ASC;";
        ResultSets rowsRs;
        if (!session.Query(listSql, &rowsRs) || rowsRs.empty()) {
            return static_cast<std::int32_t>(WireStatus::database_unavailable);
        }
        std::size_t idx = 0;
        for (const auto& row : rowsRs[0]) {
            if (idx >= kMaxEntriesPerPage || row.size() < 7) break;
            std::int64_t pid = 0, skillId = 0, style = 0, uid = 0;
            if (!ParseI64(row[0], &pid) || !ParseI64(row[2], &skillId) ||
                !ParseI64(row[5], &style) || !ParseI64(row[6], &uid) ||
                pid <= 0 || skillId <= 0 || uid < 0) {
                continue;
            }
            auto& entry = rep.entries[idx++];
            entry.pilot_id = static_cast<std::uint32_t>(pid);
            entry.native_skill_id = static_cast<std::uint32_t>(skillId);
            entry.assigned_unit_uid = static_cast<std::uint64_t>(uid);
            entry.cutin_style = static_cast<std::uint8_t>(style & 0xFF);
            entry.name_code_units = CopyWideBounded(row[1], entry.name);
            entry.voice_code_units = CopyWideBounded(row[3], entry.voice_path);
            entry.cutin_code_units = CopyWideBounded(row[4], entry.cutin_path);
        }
        rep.entry_count = static_cast<std::uint8_t>(idx);
    }

    if (!wire::EncodeListStateReply(rep, reply_payload, reply_capacity, reply_bytes)) {
        return static_cast<std::int32_t>(WireStatus::transport_invalid);
    }
    return static_cast<std::int32_t>(WireStatus::success);
}

std::int32_t HandleEquip(std::uint32_t actor,
                         const std::uint8_t* payload,
                         std::uint32_t payload_bytes,
                         void* game_database,
                         std::uint8_t* reply_payload,
                         std::uint32_t reply_capacity,
                         std::uint32_t* reply_bytes) noexcept {
    EquipRequest req{};
    if (!wire::DecodeEquipRequest(payload, payload_bytes, &req)) {
        return static_cast<std::int32_t>(WireStatus::invalid_argument);
    }

    auto finishReply = [&](ActionResult action, std::uint32_t skillId,
                           std::uint64_t movedFrom) noexcept -> std::int32_t {
        EquipReply rep{};
        rep.schema_version = kSchemaVersion;
        rep.action = action;
        rep.pilot_id = req.pilot_id;
        rep.native_skill_id = skillId;
        rep.unit_uid = req.unit_uid;
        rep.moved_from_unit_uid = movedFrom;
        if (!wire::EncodeEquipReply(rep, reply_payload, reply_capacity, reply_bytes)) {
            return static_cast<std::int32_t>(WireStatus::transport_invalid);
        }
        return static_cast<std::int32_t>(WireStatus::success);
    };

    if (!g_enabled) return finishReply(ActionResult::disabled, 0, 0);
    if (!game_database) return static_cast<std::int32_t>(WireStatus::database_unavailable);

    PilotSession session(15);
    if (!session.Open(game_database) ||
        !EnsurePilotSchema(session, g_schema_sql, &g_schema_verified)) {
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }

    OleDbTransaction tx(session.TransactionInterface());
    if (!tx.Begin()) return static_cast<std::int32_t>(WireStatus::database_unavailable);

    if (!session.Execute(
            L"SET NOCOUNT ON; SET XACT_ABORT ON; DECLARE @plk int; "
            L"EXEC @plk = sys.sp_getapplock @Resource=N'sdgo.pilot_equipment.account." +
            Num(actor) + L"',@LockMode='Exclusive',@LockOwner='Transaction',@LockTimeout=5000; "
            L"IF @plk < 0 RAISERROR('Pilot account lock busy', 16, 1);")) {
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }

    bool replayed = false;
    if (!TryReplayReceipt(session, req.request_id, actor, kCommandEquip,
                          reply_payload, reply_capacity, reply_bytes, &replayed)) {
        return static_cast<std::int32_t>(
            replayed ? WireStatus::request_conflict : WireStatus::database_unavailable);
    }
    if (replayed) {
        tx.Abort();
        return static_cast<std::int32_t>(WireStatus::success);
    }

    ResultSets checkRs;
    const std::wstring checkSql =
        L"SELECT COUNT(*) FROM dbo.tbl_UserUnits WITH(UPDLOCK, HOLDLOCK) "
        L"WHERE UserUnitNumber=" +
        UNum(req.unit_uid) + L" AND AccountNumber=" + Num(actor) +
        L"; SELECT c.NativeSkillId "
        L"FROM dbo.sdgo_mod_pilot_Ownership o WITH(HOLDLOCK) "
        L"JOIN dbo.sdgo_mod_pilot_Catalog c WITH(HOLDLOCK) ON c.PilotId = o.PilotId AND c.Enabled = 1 "
        L"WHERE o.AccountNumber=" +
        Num(actor) + L" AND o.PilotId=" + Num(req.pilot_id) +
        L"; SELECT ISNULL((SELECT TOP 1 UserUnitNumber FROM dbo.sdgo_mod_pilot_Assignment WITH(UPDLOCK, HOLDLOCK) "
        L"WHERE AccountNumber=" +
        Num(actor) + L" AND PilotId=" + Num(req.pilot_id) + L" AND UserUnitNumber <> " +
        UNum(req.unit_uid) + L"), CONVERT(bigint, 0));";
    if (!session.Query(checkSql, &checkRs) || checkRs.size() < 3 || checkRs[0].empty() ||
        checkRs[2].empty()) {
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }

    std::int64_t unitCount = 0;
    std::int64_t movedFrom = 0;
    if (!ParseI64(checkRs[0][0][0], &unitCount) || !ParseI64(checkRs[2][0][0], &movedFrom) ||
        movedFrom < 0) {
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }
    if (unitCount != 1) {
        tx.Abort();
        return finishReply(ActionResult::unit_unavailable, 0, 0);
    }
    if (checkRs[1].empty()) {
        tx.Abort();
        return finishReply(ActionResult::not_owned, 0, 0);
    }
    std::int64_t nativeSkillId = 0;
    if (!ParseI64(checkRs[1][0][0], &nativeSkillId) || nativeSkillId <= 0) {
        tx.Abort();
        return finishReply(ActionResult::pilot_unavailable, 0, 0);
    }

    const std::wstring mutateSql =
        L"DECLARE @prevUid bigint = " + Num(movedFrom) + L";\n"
        L"BEGIN TRY\n"
        L"  SET CONTEXT_INFO " +
        std::wstring(kPilotContextHex) + L";\n"
        L"  IF @prevUid > 0\n"
        L"  BEGIN\n"
        L"    DELETE FROM dbo.sdgo_mod_pilot_Assignment\n"
        L"    WHERE AccountNumber=" +
        Num(actor) + L" AND PilotId=" + Num(req.pilot_id) + L" AND UserUnitNumber=@prevUid;\n"
        L"    UPDATE dbo.tbl_UserUnits WITH(UPDLOCK, HOLDLOCK) SET SkillPartID=0\n"
        L"    WHERE UserUnitNumber=@prevUid AND AccountNumber=" +
        Num(actor) + L";\n"
        L"  END;\n"
        L"  DELETE FROM dbo.sdgo_mod_pilot_Assignment WHERE UserUnitNumber=" +
        UNum(req.unit_uid) + L";\n"
        L"  INSERT dbo.sdgo_mod_pilot_Assignment(UserUnitNumber, AccountNumber, PilotId)\n"
        L"  VALUES(" +
        UNum(req.unit_uid) + L", " + Num(actor) + L", " + Num(req.pilot_id) + L");\n"
        L"  UPDATE dbo.tbl_UserUnits SET SkillPartID=" +
        Num(nativeSkillId) + L" WHERE UserUnitNumber=" + UNum(req.unit_uid) +
        L" AND AccountNumber=" + Num(actor) + L";\n"
        L"  SET CONTEXT_INFO 0x00;\n"
        L"END TRY\n"
        L"BEGIN CATCH\n"
        L"  SET CONTEXT_INFO 0x00;\n"
        L"  RAISERROR('Pilot equip failed', 16, 1);\n"
        L"END CATCH;";
    if (!session.Execute(mutateSql)) {
        tx.Abort();
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }

    const std::int32_t status = finishReply(
        ActionResult::ok, static_cast<std::uint32_t>(nativeSkillId),
        static_cast<std::uint64_t>(movedFrom));
    if (status != static_cast<std::int32_t>(WireStatus::success)) {
        tx.Abort();
        return status;
    }

    const std::wstring receiptSql =
        L"INSERT dbo.sdgo_mod_pilot_Receipt(Token, AccountNumber, Command, Reply) VALUES(" +
        HexLiteral(req.request_id.data(), req.request_id.size()) + L", " + Num(actor) + L", " +
        Num(kCommandEquip) + L", " + HexLiteral(reply_payload, *reply_bytes) + L");";
    if (!session.Execute(receiptSql) || !tx.Commit()) {
        tx.Abort();
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }
    return static_cast<std::int32_t>(WireStatus::success);
}

std::int32_t HandleUnequip(std::uint32_t actor,
                           const std::uint8_t* payload,
                           std::uint32_t payload_bytes,
                           void* game_database,
                           std::uint8_t* reply_payload,
                           std::uint32_t reply_capacity,
                           std::uint32_t* reply_bytes) noexcept {
    UnequipRequest req{};
    if (!wire::DecodeUnequipRequest(payload, payload_bytes, &req)) {
        return static_cast<std::int32_t>(WireStatus::invalid_argument);
    }

    auto finishReply = [&](ActionResult action, std::uint32_t prevPilot) noexcept -> std::int32_t {
        UnequipReply rep{};
        rep.schema_version = kSchemaVersion;
        rep.action = action;
        rep.previous_pilot_id = prevPilot;
        rep.unit_uid = req.unit_uid;
        if (!wire::EncodeUnequipReply(rep, reply_payload, reply_capacity, reply_bytes)) {
            return static_cast<std::int32_t>(WireStatus::transport_invalid);
        }
        return static_cast<std::int32_t>(WireStatus::success);
    };

    if (!g_enabled) return finishReply(ActionResult::disabled, 0);
    if (!game_database) return static_cast<std::int32_t>(WireStatus::database_unavailable);

    PilotSession session(15);
    if (!session.Open(game_database) ||
        !EnsurePilotSchema(session, g_schema_sql, &g_schema_verified)) {
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }

    OleDbTransaction tx(session.TransactionInterface());
    if (!tx.Begin()) return static_cast<std::int32_t>(WireStatus::database_unavailable);

    if (!session.Execute(
            L"SET NOCOUNT ON; SET XACT_ABORT ON; DECLARE @plk int; "
            L"EXEC @plk = sys.sp_getapplock @Resource=N'sdgo.pilot_equipment.account." +
            Num(actor) + L"',@LockMode='Exclusive',@LockOwner='Transaction',@LockTimeout=5000; "
            L"IF @plk < 0 RAISERROR('Pilot account lock busy', 16, 1);")) {
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }

    bool replayed = false;
    if (!TryReplayReceipt(session, req.request_id, actor, kCommandUnequip,
                          reply_payload, reply_capacity, reply_bytes, &replayed)) {
        return static_cast<std::int32_t>(
            replayed ? WireStatus::request_conflict : WireStatus::database_unavailable);
    }
    if (replayed) {
        tx.Abort();
        return static_cast<std::int32_t>(WireStatus::success);
    }

    ResultSets checkRs;
    const std::wstring checkSql =
        L"SELECT COUNT(*) FROM dbo.tbl_UserUnits WITH(UPDLOCK, HOLDLOCK) "
        L"WHERE UserUnitNumber=" +
        UNum(req.unit_uid) + L" AND AccountNumber=" + Num(actor) +
        L"; SELECT ISNULL((SELECT TOP 1 PilotId FROM dbo.sdgo_mod_pilot_Assignment WITH(UPDLOCK, HOLDLOCK) "
        L"WHERE UserUnitNumber=" +
        UNum(req.unit_uid) + L" AND AccountNumber=" + Num(actor) + L"), 0);";
    if (!session.Query(checkSql, &checkRs) || checkRs.size() < 2 || checkRs[0].empty() ||
        checkRs[1].empty()) {
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }

    std::int64_t unitCount = 0;
    std::int64_t prevPilot = 0;
    if (!ParseI64(checkRs[0][0][0], &unitCount) || !ParseI64(checkRs[1][0][0], &prevPilot) ||
        prevPilot < 0) {
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }
    if (unitCount != 1) {
        tx.Abort();
        return finishReply(ActionResult::unit_unavailable, 0);
    }
    if (prevPilot == 0) {
        tx.Abort();
        return finishReply(ActionResult::not_assigned, 0);
    }

    const std::wstring mutateSql =
        L"BEGIN TRY\n"
        L"  SET CONTEXT_INFO " +
        std::wstring(kPilotContextHex) + L";\n"
        L"  DELETE FROM dbo.sdgo_mod_pilot_Assignment "
        L"  WHERE UserUnitNumber=" +
        UNum(req.unit_uid) + L" AND AccountNumber=" + Num(actor) + L";\n"
        L"  UPDATE dbo.tbl_UserUnits SET SkillPartID=0\n"
        L"  WHERE UserUnitNumber=" +
        UNum(req.unit_uid) + L" AND AccountNumber=" + Num(actor) + L";\n"
        L"  SET CONTEXT_INFO 0x00;\n"
        L"END TRY\n"
        L"BEGIN CATCH\n"
        L"  SET CONTEXT_INFO 0x00;\n"
        L"  RAISERROR('Pilot unequip failed', 16, 1);\n"
        L"END CATCH;";
    if (!session.Execute(mutateSql)) {
        tx.Abort();
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }

    const std::int32_t status =
        finishReply(ActionResult::ok, static_cast<std::uint32_t>(prevPilot));
    if (status != static_cast<std::int32_t>(WireStatus::success)) {
        tx.Abort();
        return status;
    }

    const std::wstring receiptSql =
        L"INSERT dbo.sdgo_mod_pilot_Receipt(Token, AccountNumber, Command, Reply) VALUES(" +
        HexLiteral(req.request_id.data(), req.request_id.size()) + L", " + Num(actor) + L", " +
        Num(kCommandUnequip) + L", " + HexLiteral(reply_payload, *reply_bytes) + L");";
    if (!session.Execute(receiptSql) || !tx.Commit()) {
        tx.Abort();
        return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }
    return static_cast<std::int32_t>(WireStatus::success);
}

std::int32_t __cdecl ExtensionHandler(void*,
                                      std::uint32_t authenticated_actor,
                                      std::uint16_t command,
                                      const std::uint8_t* payload,
                                      std::uint32_t payload_bytes,
                                      void*,
                                      void* game_database,
                                      std::uint8_t* reply_payload,
                                      std::uint32_t reply_capacity,
                                      std::uint32_t* reply_bytes) {
    if (!authenticated_actor || !reply_payload || !reply_bytes ||
        reply_capacity < kMaxListStateReplyBytes) {
        return static_cast<std::int32_t>(WireStatus::transport_invalid);
    }
    *reply_bytes = 0;
    if (command == kCommandListState) {
        return HandleListState(authenticated_actor, payload, payload_bytes, game_database,
                               reply_payload, reply_capacity, reply_bytes);
    }
    if (command == kCommandEquip) {
        return HandleEquip(authenticated_actor, payload, payload_bytes, game_database,
                           reply_payload, reply_capacity, reply_bytes);
    }
    if (command == kCommandUnequip) {
        return HandleUnequip(authenticated_actor, payload, payload_bytes, game_database,
                             reply_payload, reply_capacity, reply_bytes);
    }
    return static_cast<std::int32_t>(WireStatus::invalid_argument);
}

} // namespace

SDGO_MOD_ENTRY {
    if (!api || !mod || api->version != SDGO_API_VERSION || !api->host_key || !api->Log) {
        return 0;
    }
    g_api = api;
    g_mod = mod;
    if (std::strcmp(api->host_key, kWorldHost) != 0) return 0;

    g_enabled = api->SettingInt(mod, "Enabled", 1) != 0;
    if (!g_enabled) {
        Log(SDGO_LOG_INFO, "pilot equipment server disabled by configuration");
        return 0;
    }
    if (!LoadSchemaSql(api, mod)) {
        Log(SDGO_LOG_ERROR, "failed to load pilot_schema.sql from mod directory");
        return 0;
    }

    HMODULE gift = GetModuleHandleW(L"friend_unit_gift_server.dll");
    if (!gift) {
        Log(SDGO_LOG_ERROR,
            "friend_unit_gift_server.dll is required for pilot equipment extension registration");
        return 0;
    }
    const auto reg = reinterpret_cast<sdgo::friend_unit_gift::RegisterExtensionFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_REGISTER_EXTENSION_EXPORT));
    if (!reg || !reg(kFirstCommand, kLastCommand, &ExtensionHandler, nullptr)) {
        Log(SDGO_LOG_ERROR,
            "failed to register pilot equipment extension commands 0x%X..0x%X",
            static_cast<unsigned>(kFirstCommand), static_cast<unsigned>(kLastCommand));
        return 0;
    }

    Log(SDGO_LOG_INFO,
        "ready: pilot equipment server extension 0x%X..0x%X registered",
        static_cast<unsigned>(kFirstCommand), static_cast<unsigned>(kLastCommand));
    return 1;
}
