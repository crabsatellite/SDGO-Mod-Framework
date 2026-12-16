#define DBINITCONSTANTS
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <string>

#include "multipull_db.h"
#include "sdgo/capsule_multipull_protocol.h"
#include "sdgo/friend_unit_gift_protocol.h"
#include "sdgo/sdgo_api.h"

namespace {

using namespace sdgo::capsule_multipull;
using namespace sdgo::capsule_multipull::server;
using sdgo::friend_unit_gift::WireStatus;

constexpr const char* kWorldHost = "WorldServer-548A86E3-0010C000";

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
ServerSettings g_settings{};
std::wstring g_game_db;
std::wstring g_billing_db;

void Log(int level, const char* fmt, ...) {
    if (!g_api || !g_api->Log) return;
    char buf[384];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    g_api->Log(g_mod, level, "%s", buf);
}

bool ValidSqlIdent(const wchar_t* s) noexcept {
    if (!s || !*s) return false;
    for (const wchar_t* p = s; *p; ++p) {
        if (!(iswalnum(*p) || *p == L'_')) return false;
    }
    return true;
}

bool ReadDatabaseNames() noexcept {
    wchar_t exe[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
    if (!len || len >= std::size(exe)) return false;
    std::wstring ini(exe, exe + len);
    const auto slash = ini.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return false;
    ini.resize(slash + 1);
    ini += L"WorldServer.ini";
    wchar_t game[128] = {};
    wchar_t billing[128] = {};
    const DWORD gLen = GetPrivateProfileStringW(L"DB Game", L"DBName", L"", game,
                                                static_cast<DWORD>(std::size(game)), ini.c_str());
    const DWORD bLen = GetPrivateProfileStringW(L"DB StoreBilling", L"DBName", L"", billing,
                                                static_cast<DWORD>(std::size(billing)), ini.c_str());
    if (!gLen || gLen >= std::size(game) - 1 || !bLen || bLen >= std::size(billing) - 1) {
        return false;
    }
    if (!ValidSqlIdent(game) || !ValidSqlIdent(billing)) return false;
    g_game_db = game;
    g_billing_db = billing;
    return true;
}

std::int32_t HandleCapability(
    std::uint32_t actor, std::uint32_t machine,
    void* game_database,
    std::uint8_t* reply,
    std::uint32_t reply_capacity,
    std::uint32_t* produced) noexcept {
    CapabilityReply cap{};
    cap.schema_version = kSchemaVersion;
    cap.enabled = g_settings.enabled ? 1 : 0;
    cap.max_pull_count = g_settings.max_pull_count;
    cap.max_dropbox_pending = g_settings.max_dropbox_pending;
    cap.allowed_mask = 0;

    if (g_settings.enabled && game_database) {
        MultipullSession session(15);
        if (!session.Open(game_database)) {
            return static_cast<std::int32_t>(WireStatus::database_unavailable);
        }
        cap.allowed_mask = BuildCapabilityMask(session, g_settings);
        if (machine && (cap.allowed_mask & kCapabilityCollection) &&
            !ReadQuota(session, actor, machine, &cap.reserved))
            return static_cast<std::int32_t>(WireStatus::database_unavailable);
    }

    if (!wire::EncodeCapabilityReply(cap, reply, reply_capacity, produced)) {
        return static_cast<std::int32_t>(WireStatus::transport_invalid);
    }
    return static_cast<std::int32_t>(WireStatus::success);
}

std::int32_t HandleDraw(
    std::uint32_t actor,
    const std::uint8_t* payload,
    std::uint32_t payload_bytes,
    void* game_database,
    std::uint8_t* reply,
    std::uint32_t reply_capacity,
    std::uint32_t* produced) noexcept {
    DrawRequest req{};
    if (!wire::DecodeDrawRequest(payload, payload_bytes, &req)) {
        return static_cast<std::int32_t>(WireStatus::invalid_argument);
    }
    if (!g_settings.enabled) {
        const DrawReply denied = MakeErrorReply(req, MultipullResult::disabled);
        if (!wire::EncodeDrawReply(denied, reply, reply_capacity, produced)) {
            return static_cast<std::int32_t>(WireStatus::transport_invalid);
        }
        return static_cast<std::int32_t>(WireStatus::success);
    }
    const char* failStage = nullptr;
    const DrawReply result = ExecuteDrawTransaction(
        game_database, g_billing_db, g_settings, actor, req, &failStage);
    if (!wire::EncodeDrawReply(result, reply, reply_capacity, produced)) {
        return static_cast<std::int32_t>(WireStatus::transport_invalid);
    }
    if (result.result_code != MultipullResult::ok) {
        Log(SDGO_LOG_WARN,
            "multipull declined: account=%u kind=%u machine=%u count=%u code=%u stage=%s",
            actor, static_cast<unsigned>(req.machine_kind), req.machine_id,
            static_cast<unsigned>(req.count), static_cast<unsigned>(result.result_code),
            failStage ? failStage : "-");
    } else {
        Log(SDGO_LOG_INFO,
            "multipull %s: account=%u kind=%u machine=%u count=%u total_cost=%u gp=%u coin=%u bonus_gp=%u",
            (result.flags & kFlagReplay) ? "replayed" : "completed",
            actor, static_cast<unsigned>(result.machine_kind), result.machine_id,
            static_cast<unsigned>(result.count), result.total_cost,
            result.remaining_gp, result.remaining_coin, result.bonus_gp_granted);
    }
    return static_cast<std::int32_t>(WireStatus::success);
}

std::int32_t __cdecl ExtensionHandler(
    void*,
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
        reply_capacity < kMaxDrawReplyBytes) {
        return static_cast<std::int32_t>(WireStatus::transport_invalid);
    }
    *reply_bytes = 0;
    if (command == kCommandCapability) {
        if (payload_bytes && (!payload || payload_bytes != 4))
            return static_cast<std::int32_t>(WireStatus::invalid_argument);
        const auto machine = payload_bytes ? wire::Read32(payload) : 0u;
        return HandleCapability(authenticated_actor, machine, game_database,
                                reply_payload, reply_capacity, reply_bytes);
    }
    if (command == kCommandDraw) {
        return HandleDraw(authenticated_actor, payload, payload_bytes, game_database,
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

    g_settings.enabled = api->SettingInt(mod, "Enabled", 1) != 0;
    const int maxPull = api->SettingInt(mod, "MaxPullCount", static_cast<int>(kMaxPullCount));
    const int maxDrop = api->SettingInt(mod, "MaxDropBoxPending", 5000);
    if (maxPull < 1 || maxPull > static_cast<int>(kMaxPullCount) || maxDrop < 10 || maxDrop > 20000) {
        Log(SDGO_LOG_ERROR, "invalid multipull settings: MaxPullCount=%d MaxDropBoxPending=%d",
            maxPull, maxDrop);
        return 0;
    }
    g_settings.max_pull_count = static_cast<std::uint8_t>(maxPull);
    g_settings.allow_activity = api->SettingInt(mod, "AllowActivity", 1) != 0;
    g_settings.allow_ordinary = api->SettingInt(mod, "AllowOrdinary", 1) != 0;
    g_settings.allow_coin = api->SettingInt(mod, "AllowCoin", 1) != 0;
    g_settings.max_dropbox_pending = static_cast<std::uint16_t>(maxDrop);

    if (!g_settings.enabled) {
        Log(SDGO_LOG_INFO, "capsule multipull server disabled by configuration");
        return 0;
    }
    if (!ReadDatabaseNames()) {
        Log(SDGO_LOG_ERROR,
            "WorldServer.ini [DB Game]/[DB StoreBilling] DBName missing or invalid; multipull failed to initialize");
        return 0;
    }

    HMODULE gift = GetModuleHandleW(L"friend_unit_gift_server.dll");
    if (!gift) {
        Log(SDGO_LOG_ERROR,
            "friend_unit_gift_server.dll is required for multipull extension registration");
        return 0;
    }
    const auto reg = reinterpret_cast<sdgo::friend_unit_gift::RegisterExtensionFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_REGISTER_EXTENSION_EXPORT));
    if (!reg || !reg(kFirstCommand, kLastCommand, &ExtensionHandler, nullptr)) {
        Log(SDGO_LOG_ERROR,
            "failed to register capsule multipull extension commands 0x%X..0x%X",
            static_cast<unsigned>(kFirstCommand), static_cast<unsigned>(kLastCommand));
        return 0;
    }

    Log(SDGO_LOG_INFO,
        "ready: capsule multipull extension 0x%X..0x%X registered (activity=%d ordinary=%d coin=%d max_pull=%u)",
        static_cast<unsigned>(kFirstCommand), static_cast<unsigned>(kLastCommand),
        g_settings.allow_activity ? 1 : 0, g_settings.allow_ordinary ? 1 : 0,
        g_settings.allow_coin ? 1 : 0, static_cast<unsigned>(g_settings.max_pull_count));
    return 1;
}
