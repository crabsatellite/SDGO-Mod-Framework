#include <windows.h>
#include <bcrypt.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "sdgo/all_maps.h"
#include "sdgo/sdgo_api.h"
#include "sdgo/waitroom_random_map.h"

namespace {

static_assert(sizeof(void*) == 4, "waitroom_random_map requires x86 Win32 ABI");

using WaitRoomMessageFn = std::uint8_t(__thiscall*)(void*, HWND, UINT, WPARAM, LPARAM);
using RoomInfoFn = std::uint8_t*(__thiscall*)(std::uint8_t*);
using IsRoomMasterFn = std::uint8_t(__stdcall*)(void*);
using NetworkFn = std::uint8_t*(__cdecl*)();
using SendPacketFn = int(__thiscall*)(void*, int, const void*, int, int);
using MapServerTypeIndexFn = std::uint32_t(__stdcall*)(std::uint32_t);
using MapModeGroupIndexFn = std::uint32_t(__stdcall*)(std::uint32_t);
using GetMapCountFn = int(__thiscall*)(void*, std::uint32_t, std::uint32_t, std::uint32_t);
using GetMapRecordFn = std::uint8_t*(__thiscall*)(
    void*, std::uint32_t, std::uint32_t, std::uint32_t, int);

constexpr std::size_t kAppStateOffset = 0x4A0;
constexpr std::size_t kAppSceneOffset = 0x4A4;
constexpr std::uint32_t kWaitRoomSceneState = 18u;
constexpr std::size_t kRoomTypeOffset = 0x04;
constexpr std::size_t kRoomModeOffset = 0x05;
constexpr std::size_t kRoomMapIdOffset = 0x0A;
constexpr std::size_t kProfileServerTypeOffset = 0x5D4;
constexpr std::size_t kProfileMapFlagOffset = 0x2B5C;
constexpr std::size_t kProfileMapTableOffset = 0x3DDC;
constexpr std::size_t kInputFocusHwndOffset = 0x134;
constexpr std::size_t kNetConnOffset = 0x14;
constexpr std::size_t kNetPacketCountOffset = 0x58;
constexpr std::size_t kNetByteCountOffset = 0x5C;

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
WaitRoomMessageFn g_originalMessage = nullptr;
std::uint8_t** g_app = nullptr;
std::uint8_t** g_profile = nullptr;
const void* g_waitRoomVtable = nullptr;
RoomInfoFn g_roomInfo = nullptr;
const void* g_normalOwner = nullptr;
IsRoomMasterFn g_isRoomMaster = nullptr;
NetworkFn g_network = nullptr;
SendPacketFn g_sendPacket = nullptr;
std::uint8_t** g_uiInputContext = nullptr;
CRITICAL_SECTION* g_uiInputLock = nullptr;
MapServerTypeIndexFn g_mapServerTypeIndex = nullptr;
MapModeGroupIndexFn g_mapModeGroupIndex = nullptr;
GetMapCountFn g_getMapCount = nullptr;
GetMapRecordFn g_getMapRecord = nullptr;
std::uint64_t g_lastSentMs = 0;

template <class T>
T Read(const void* pointer, std::size_t offset = 0)
{
    T value{};
    std::memcpy(&value, static_cast<const std::uint8_t*>(pointer) + offset, sizeof(value));
    return value;
}

template <class T>
void Write(void* pointer, std::size_t offset, T value)
{
    std::memcpy(static_cast<std::uint8_t*>(pointer) + offset, &value, sizeof(value));
}

bool AnyEditBoxHasFocus()
{
    if (!g_uiInputContext || !g_uiInputLock)
        return false;
    bool focused = false;
    EnterCriticalSection(g_uiInputLock);
    __try {
        const auto* ctx = *g_uiInputContext;
        if (ctx) {
            const HWND editHwnd = Read<HWND>(ctx, kInputFocusHwndOffset);
            if (editHwnd && GetFocus() == editHwnd)
                focused = true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        focused = true;
    }
    LeaveCriticalSection(g_uiInputLock);
    return focused;
}

std::uint8_t* ResolvePvpWaitRoom()
{
    __try {
        const auto* app = g_app ? *g_app : nullptr;
        if (!app || Read<std::uint32_t>(app, kAppStateOffset) != kWaitRoomSceneState)
            return nullptr;
        auto* owner = Read<std::uint8_t*>(app, kAppSceneOffset);
        if (!owner || Read<const void*>(owner, 0) != g_waitRoomVtable)
            return nullptr;
        auto* manager = Read<std::uint8_t*>(owner, 4);
        auto* model = manager ? Read<std::uint8_t*>(manager, 0x38) : nullptr;
        auto* modelVtable = model ? Read<const std::uint8_t*>(model, 0) : nullptr;
        if (!modelVtable ||
            Read<RoomInfoFn>(modelVtable, 0x1C) != g_roomInfo ||
            Read<const void*>(modelVtable, 0x20) != g_normalOwner)
            return nullptr;
        return g_roomInfo(model);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool CollectClientMapIdsRaw(
    std::uint8_t modeId, std::uint32_t* buffer, std::size_t capacity,
    std::size_t* outCount)
{
    if (!buffer || !outCount || capacity == 0)
        return false;
    *outCount = 0;
    __try {
        auto* profile = g_profile ? *g_profile : nullptr;
        if (!profile)
            return false;
        const auto serverType = Read<std::uint32_t>(profile, kProfileServerTypeOffset);
        const std::uint32_t srvIdx = g_mapServerTypeIndex(serverType);
        const std::uint32_t mapFlag =
            Read<std::uint8_t>(profile, kProfileMapFlagOffset) == 1u ? 1u : 0u;
        const std::uint32_t modeGrp = g_mapModeGroupIndex(modeId);
        void* mapTable = profile + kProfileMapTableOffset;
        const int count = g_getMapCount(mapTable, srvIdx, mapFlag, modeGrp);
        if (count <= 0 || count > 512)
            return false;
        std::size_t written = 0;
        for (int i = 0; i < count && written < capacity; ++i) {
            const auto* record = g_getMapRecord(mapTable, srvIdx, mapFlag, modeGrp, i);
            if (!record)
                continue;
            buffer[written++] = Read<std::uint32_t>(record, 5);
        }
        *outCount = written;
        return written > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *outCount = 0;
        return false;
    }
}

bool ReadRoomHostState(
    std::uint8_t* room, std::uint8_t* roomType, std::uint8_t* modeId,
    std::uint8_t* currentMap, bool* isMaster)
{
    __try {
        *roomType = Read<std::uint8_t>(room, kRoomTypeOffset);
        *modeId = Read<std::uint8_t>(room, kRoomModeOffset);
        *currentMap = Read<std::uint8_t>(room, kRoomMapIdOffset);
        *isMaster = g_isRoomMaster && g_isRoomMaster(room) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool DrawUniformMap(const std::vector<std::uint8_t>& pool, std::uint8_t& chosen)
{
    if (pool.empty())
        return false;
    const auto size = static_cast<std::uint32_t>(pool.size());
    const std::uint32_t threshold = (std::uint32_t{0} - size) % size;
    std::uint32_t value = 0;
    do {
        if (BCryptGenRandom(
                nullptr, reinterpret_cast<PUCHAR>(&value), sizeof(value),
                BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
            return false;
    } while (value < threshold);
    chosen = pool[value % size];
    return true;
}

bool SendRandomMapRequest(std::uint8_t mapId)
{
    __try {
        auto* net = g_network ? g_network() : nullptr;
        if (!net || !g_sendPacket)
            return false;
        const auto packet = sdgo::waitroom_random_map::BuildFixedMapPacket(mapId);
        Write<std::uint32_t>(
            net, kNetPacketCountOffset,
            Read<std::uint32_t>(net, kNetPacketCountOffset) + 1u);
        Write<std::uint32_t>(
            net, kNetByteCountOffset,
            Read<std::uint32_t>(net, kNetByteCountOffset) +
                static_cast<std::uint32_t>(sizeof(packet)));
        const int conn = Read<int>(net, kNetConnOffset);
        g_sendPacket(net, conn, &packet, static_cast<int>(sizeof(packet)), 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryTriggerRandomMap()
{
    if (AnyEditBoxHasFocus())
        return false;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0 ||
        (GetKeyState(VK_MENU) & 0x8000) != 0 ||
        (GetKeyState(VK_SHIFT) & 0x8000) != 0)
        return false;

    auto* room = ResolvePvpWaitRoom();
    if (!room)
        return false;

    std::uint8_t roomType = 0;
    std::uint8_t modeId = 0;
    std::uint8_t currentMap = 0;
    bool isMaster = false;
    if (!ReadRoomHostState(room, &roomType, &modeId, &currentMap, &isMaster))
        return false;

    if (!isMaster || roomType == 4u || !sdgo::all_maps::PvpMode(modeId))
        return false;

    const std::uint64_t nowMs = GetTickCount64();
    if (!sdgo::waitroom_random_map::DebounceReady(nowMs, g_lastSentMs))
        return true;

    std::uint32_t rawBuf[512] = {};
    std::size_t rawCount = 0;
    if (!CollectClientMapIdsRaw(modeId, rawBuf, 512, &rawCount))
        return false;

    std::vector<std::uint32_t> rawIds(rawBuf, rawBuf + rawCount);
    const auto eligible =
        sdgo::waitroom_random_map::FilterEligibleMaps(rawIds, currentMap);
    std::uint8_t chosen = 0;
    if (!DrawUniformMap(eligible, chosen))
        return false;

    if (!SendRandomMapRequest(chosen))
        return false;

    g_lastSentMs = nowMs;
    if (g_api && g_api->Log) {
        g_api->Log(
            g_mod, SDGO_LOG_INFO,
            "waitroom host M-key switched PvP map: mode=%u prev=%u next=%u pool=%u",
            static_cast<unsigned>(modeId),
            static_cast<unsigned>(currentMap),
            static_cast<unsigned>(chosen),
            static_cast<unsigned>(eligible.size()));
    }
    return true;
}

std::uint8_t __fastcall WaitRoomMessage(
    void* service, void*, HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    const DWORD error = GetLastError();
    if (message == WM_KEYDOWN && wparam == 'M' && (lparam & 0x40000000L) == 0) {
        if (TryTriggerRandomMap()) {
            SetLastError(error);
            return 1;
        }
    }
    SetLastError(error);
    return g_originalMessage(service, window, message, wparam, lparam);
}

int __cdecl WaitRoomMessageBroker(
    void*, HWND, UINT message, WPARAM wparam, LPARAM lparam,
    std::uint8_t* handledResult)
{
    if (message == WM_KEYDOWN && wparam == 'M' && (lparam & 0x40000000L) == 0) {
        if (TryTriggerRandomMap()) {
            if (handledResult)
                *handledResult = 1;
            return 1;
        }
    }
    return 0;
}

bool g_attached = false;

bool AttachWaitRoomBroker()
{
    using RegisterFn = int(__cdecl*)(int(__cdecl*)(
        void*, HWND, UINT, WPARAM, LPARAM, std::uint8_t*));
    HMODULE module = GetModuleHandleW(L"waitroom_window_fix.dll");
    if (!module)
        return false;
    auto reg = reinterpret_cast<RegisterFn>(
        GetProcAddress(module, "SdgoWaitroomWindowRegisterListenerV1"));
    return reg && reg(&WaitRoomMessageBroker) != 0;
}

template <class T>
bool Bind(T& output, const SdgoApi* api, SdgoMod* mod, const char* name)
{
    output = reinterpret_cast<T>(api->Symbol(mod, name));
    return output != nullptr;
}

} // namespace

SDGO_MOD_ENTRY
{
    if (!api || !mod || api->version != SDGO_API_VERSION ||
        api->size < offsetof(SdgoApi, HookCode) + sizeof(api->HookCode) ||
        !api->Symbol || !api->HookCode || g_attached)
        return 0;

    g_api = api;
    g_mod = mod;
    if (!Bind(g_app, api, mod, "room_random.client_app") ||
        !Bind(g_profile, api, mod, "room_random.client_profile") ||
        !Bind(g_waitRoomVtable, api, mod, "flow.three_d_wait_room_vtable") ||
        !Bind(g_roomInfo, api, mod, "room_random.client_room_info") ||
        !Bind(g_normalOwner, api, mod, "room_random.client_normal_owner") ||
        !Bind(g_isRoomMaster, api, mod, "flow.is_room_master") ||
        !Bind(g_network, api, mod, "flow.network") ||
        !Bind(g_sendPacket, api, mod, "net.send_packet") ||
        !Bind(g_uiInputContext, api, mod, "waitroom_random_map.ui_input_context") ||
        !Bind(g_uiInputLock, api, mod, "waitroom_random_map.ui_input_lock") ||
        !Bind(g_mapServerTypeIndex, api, mod, "waitroom_random_map.server_type_index") ||
        !Bind(g_mapModeGroupIndex, api, mod, "waitroom_random_map.mode_group_index") ||
        !Bind(g_getMapCount, api, mod, "waitroom_random_map.map_count") ||
        !Bind(g_getMapRecord, api, mod, "waitroom_random_map.map_record"))
        return 0;

    const bool viaBroker = AttachWaitRoomBroker();
    if (!viaBroker &&
        !api->HookCode(
            mod, "window.waitroom_message",
            reinterpret_cast<void*>(&WaitRoomMessage),
            reinterpret_cast<void**>(&g_originalMessage)))
        return 0;
    g_attached = true;

    if (api->Log) {
        api->Log(
            mod, SDGO_LOG_INFO,
            "waitroom host M-key quick random PvP map selection ready (%s)",
            viaBroker ? "waitroom_window_fix broker" : "direct hook");
    }
    return 1;
}
