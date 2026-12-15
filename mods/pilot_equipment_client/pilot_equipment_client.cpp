#include <windows.h>
#include <bcrypt.h>
#include <d3d9.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "pilot_ui_logic.h"
#include "sdgo/friend_unit_gift_protocol.h"
#include "sdgo/pilot_equipment_protocol.h"
#include "sdgo/sdgo_api.h"

namespace {

static_assert(sizeof(void*) == 4, "pilot_equipment_client requires x86 Win32 ABI");

using namespace sdgo::pilot_equipment;
using namespace sdgo::pilot_equipment::client;
using sdgo::friend_unit_gift::ClientExtensionCallbackFn;
using sdgo::friend_unit_gift::ClientExtensionSendFn;
using sdgo::friend_unit_gift::ClientExtensionStateFn;
using sdgo::friend_unit_gift::ClientExtensionTickFn;
using sdgo::friend_unit_gift::ClientQueueUnitSyncFn;
using sdgo::friend_unit_gift::ClientRegisterExtensionTickFn;
using sdgo::friend_unit_gift::ClientRegisterUnitDetailObserverFn;
using sdgo::friend_unit_gift::UnitDetailEventKind;
using sdgo::friend_unit_gift::WireStatus;

struct Msvc9Wstring {
    union {
        wchar_t inlineText[8];
        const wchar_t* pointer;
    } data{};
    std::uint32_t length = 0;
    std::uint32_t capacity = 7;
};
static_assert(sizeof(Msvc9Wstring) == 24, "native wstring ABI");

using SkillPostTickFn = void(__cdecl*)(
    void* skill, void* unit, std::uint32_t applyEffects,
    std::uint32_t showVfx, std::uint32_t forceCheck);
using RegisterSkillPostTickFn = int(__cdecl*)(SkillPostTickFn listener);

using AppFn = std::uint8_t*(__cdecl*)();
using AllocFn = void*(__cdecl*)(std::size_t);
using TexConstructFn = void*(__thiscall*)(void*);
using TexLoadFn = std::uint8_t(__thiscall*)(
    void*, const Msvc9Wstring*, std::uint32_t, std::uint32_t, std::uint32_t,
    std::int32_t, std::int32_t, std::uint32_t);
using TexDeleteFn = void(__thiscall*)(void*, std::uint8_t);
using SoundPlayDigitalFn = std::uint32_t(__thiscall*)(
    void* soundSys, const Msvc9Wstring* wpath, std::uint32_t handle,
    float vol, float pan, std::uint8_t isVoice);

using AddButtonFn = std::uint32_t(__thiscall*)(
    void*, const Msvc9Wstring*, int, int, int, int, std::uint32_t);
using FindControlFn = void*(__thiscall*)(void*, const Msvc9Wstring*, int);
using AddTextItemFn = void(__thiscall*)(
    void*, int, const Msvc9Wstring*, int, int, int, int,
    std::uint32_t, std::uint32_t, std::uint8_t, std::uint32_t, int);
using AddSkinFn = void(__thiscall*)(
    void*, const Msvc9Wstring*, std::uint8_t, std::uint32_t, std::uint32_t);
using AddEmptySkinFn = void(__thiscall*)(void*);
using StaticCaptionFn = void(__thiscall*)(void*, const Msvc9Wstring*);

constexpr DWORD kDefaultMxcsr = 0x1F80u;
constexpr std::uint32_t kBattleAppState = 22u;
constexpr std::size_t kMaxCachedTextures = 16;

constexpr std::uintptr_t kUnitObjectIdOffset = 0x04;
constexpr std::uintptr_t kUnitFourthSkillOffset = 0xAC8;
constexpr std::uintptr_t kUnitLocalFlagOffset = 0x31E9;
constexpr std::uintptr_t kSkillDefOffset = 0x08;
constexpr std::uintptr_t kSkillActiveOffset = 0x3C;

template <class T>
T ReadRaw(const void* ptr, std::size_t offset = 0) noexcept {
    T v{};
    std::memcpy(&v, static_cast<const std::uint8_t*>(ptr) + offset, sizeof(v));
    return v;
}

template <class T>
void WriteRaw(void* ptr, std::size_t offset, T value) noexcept {
    std::memcpy(static_cast<std::uint8_t*>(ptr) + offset, &value, sizeof(value));
}

bool SafeCopy(const void* src, void* dst, std::size_t bytes) noexcept {
    __try {
        if (!src || !dst) return false;
        std::memcpy(dst, src, bytes);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

Msvc9Wstring ViewW(std::wstring_view value) noexcept {
    Msvc9Wstring s{};
    s.length = static_cast<std::uint32_t>(value.size());
    if (value.size() < 8) {
        if (!value.empty()) {
            std::memcpy(s.data.inlineText, value.data(), value.size() * sizeof(wchar_t));
        }
        s.data.inlineText[value.size()] = L'\0';
        s.capacity = 7;
    } else {
        s.data.pointer = value.data();
        s.capacity = s.length;
    }
    return s;
}

std::wstring FromUtf16(const char16_t* ptr, std::uint8_t len) {
    std::wstring out;
    out.reserve(len);
    for (std::uint8_t i = 0; i < len; ++i) {
        out.push_back(static_cast<wchar_t>(ptr[i]));
    }
    return out;
}

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;

bool g_enabled = true;
bool g_showCutin = true;
bool g_playVoice = true;

AppFn g_app = nullptr;
AllocFn g_alloc = nullptr;
void** g_rendererSlot = nullptr;
void** g_documentSlot = nullptr;
TexConstructFn g_texConstruct = nullptr;
TexLoadFn g_texLoad = nullptr;
TexDeleteFn g_texDelete = nullptr;
void* g_texVtable = nullptr;
SoundPlayDigitalFn g_soundPlayDigital = nullptr;
void* g_hudCutinOrig = nullptr;

AddButtonFn g_uiAddButton = nullptr;
FindControlFn g_uiFindControl = nullptr;
AddTextItemFn g_uiTextItem = nullptr;
AddSkinFn g_uiAddSkin = nullptr;
AddEmptySkinFn g_uiAddEmptySkin = nullptr;
void* g_uiButtonVtable = nullptr;
void* g_uiStaticVtable = nullptr;
StaticCaptionFn g_uiStaticCaption = nullptr;

ClientExtensionStateFn g_extState = nullptr;
ClientExtensionSendFn g_extSend = nullptr;
ClientQueueUnitSyncFn g_queueUnitSync = nullptr;
ClientRegisterExtensionTickFn g_registerTick = nullptr;
ClientRegisterUnitDetailObserverFn g_registerDetailObserver = nullptr;

void Log(int level, const char* fmt, ...) {
    if (!g_api || !g_api->Log) return;
    char buf[384];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    g_api->Log(g_mod, level, "%s", buf);
}

struct PilotMediaInfo {
    std::uint32_t pilot_id = 0;
    std::uint32_t native_skill_id = 0;
    std::uint64_t assigned_unit_uid = 0;
    std::uint8_t cutin_style = 0;
    std::wstring name;
    std::wstring voice_path;
    std::wstring cutin_path;
};

struct CachedTexture {
    std::wstring path;
    void* obj = nullptr;
    IDirect3DTexture9* tex = nullptr;
    bool failed = false;
};

struct OverlayVertex {
    float x, y, z, rhw;
    DWORD color;
    float u, v;
};
constexpr DWORD kOverlayFvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;

std::mutex g_mediaMutex;
std::unordered_map<std::uint32_t, PilotMediaInfo> g_skillMedia; // key: native_skill_id
std::vector<PilotMediaInfo> g_ownedCatalog;
bool g_serverEnabled = false;
bool g_initialSyncDone = false;
bool g_stateDirty = true;
bool g_rpcInFlight = false;
std::uint16_t g_fetchNextPage = 1;
std::vector<PilotMediaInfo> g_fetchingPilots;

CutinBannerState g_cutinBanner;
SkillRisingEdgeTracker g_edgeTracker;
void* g_lastDocument = nullptr;
std::array<CachedTexture, kMaxCachedTextures> g_textures{};
std::size_t g_textureCount = 0;
IDirect3DDevice9* g_textureDevice = nullptr;

struct DetailUiState {
    void* service = nullptr;
    void* root = nullptr;
    std::uint64_t unit_uid = 0;
    std::uint64_t pending_list_unit_uid = 0;
    bool attached = false;
    bool modal_open = false;
    std::uint16_t modal_page = 1;
    std::uint16_t total_pages = 1;
    std::uint16_t total_owned = 0;
    std::uint32_t current_pilot_id = 0;
    std::wstring status_text;
    std::array<PilotMediaInfo, kMaxEntriesPerPage> page_entries{};
    std::size_t page_entry_count = 0;

    void* badge_ctrl = nullptr;
    void* toggle_btn = nullptr;
    void* modal_bg = nullptr;
    void* status_ctrl = nullptr;
    std::array<void*, kMaxEntriesPerPage> row_btns{};
    void* prev_btn = nullptr;
    void* page_lbl = nullptr;
    void* next_btn = nullptr;
    void* unequip_btn = nullptr;
    void* close_btn = nullptr;

    void Invalidate() noexcept {
        service = nullptr;
        root = nullptr;
        attached = false;
        modal_open = false;
        badge_ctrl = nullptr;
        toggle_btn = nullptr;
        modal_bg = nullptr;
        status_ctrl = nullptr;
        row_btns.fill(nullptr);
        prev_btn = nullptr;
        page_lbl = nullptr;
        next_btn = nullptr;
        unequip_btn = nullptr;
        close_btn = nullptr;
    }
};
DetailUiState g_detail;

bool GenerateRequestId(std::array<std::uint8_t, 16>* out) noexcept {
    if (!out) return false;
    return BCryptGenRandom(nullptr, out->data(), static_cast<ULONG>(out->size()),
                           BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0 &&
           !wire::EmptyRequestId(*out);
}

bool ChildOf(void* child, void* dialog) noexcept {
    return child && dialog && ReadRaw<void*>(child, 0x15C) == dialog;
}

void* FindNamed(void* container, const wchar_t* name, int kind) noexcept {
    if (!container || !name || !g_uiFindControl) return nullptr;
    __try {
        const auto key = ViewW(name);
        return g_uiFindControl(container, &key, kind);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void ApplyButtonSkins(void* ctrl, bool subtleNormal, bool interactive) noexcept {
    if (!ctrl || !g_uiAddSkin || !g_uiAddEmptySkin) return;
    auto** first = ReadRaw<std::uint8_t**>(ctrl, 0x1A4);
    auto** last = ReadRaw<std::uint8_t**>(ctrl, 0x1A8);
    if (first && last &&
        reinterpret_cast<std::uintptr_t>(last) >=
            reinterpret_cast<std::uintptr_t>(first) + (interactive ? 3u : 1u) * sizeof(void*)) {
        return;
    }
    const auto sNormal = ViewW(L"sprs\\17531.spr");
    const auto sHover = ViewW(L"sprs\\17532.spr");
    if (subtleNormal) {
        g_uiAddEmptySkin(ctrl);
    } else {
        g_uiAddSkin(ctrl, &sNormal, 0, 0, 0);
    }
    if (interactive) {
        g_uiAddSkin(ctrl, &sHover, 0, 0, 0);
        g_uiAddSkin(ctrl, &sHover, 0, 0, 0);
    }
}

void SetControlText(void* ctrl, std::wstring_view value,
                    std::uint32_t defaultColor, int align) noexcept {
    if (!ctrl || !g_uiTextItem) return;
    __try {
        if (g_uiStaticVtable && g_uiStaticCaption &&
            ReadRaw<void*>(ctrl) == g_uiStaticVtable) {
            const auto cap = ViewW(value);
            g_uiStaticCaption(ctrl, &cap);
            return;
        }
        std::uint32_t shadow = 0xFF000000u;
        std::uint32_t font = 1;
        auto** first = ReadRaw<std::uint8_t**>(ctrl, 0x190);
        auto** last = ReadRaw<std::uint8_t**>(ctrl, 0x194);
        const auto begin = reinterpret_cast<std::uintptr_t>(first);
        const auto end = reinterpret_cast<std::uintptr_t>(last);
        const std::size_t layers =
            first && last && end >= begin && end - begin <= 64 * sizeof(void*) &&
            (end - begin) % sizeof(void*) == 0
                ? (end - begin) / sizeof(void*)
                : 0;
        if (layers && *first) {
            shadow = ReadRaw<std::uint32_t>(*first, 0x5C);
            font = ReadRaw<std::uint32_t>(*first, 0x6C);
        }
        const auto empty = ViewW(L"");
        for (std::size_t i = 1; i < layers; ++i) {
            g_uiTextItem(ctrl, static_cast<int>(i), &empty, 0, 0, 1, 12,
                         defaultColor, shadow, 0, font, align);
        }
        const auto native = ViewW(value);
        g_uiTextItem(ctrl, 0, &native, 4, 2,
                     std::max(1, ReadRaw<int>(ctrl, 0x154) - 8),
                     std::max(12, ReadRaw<int>(ctrl, 0x158) - 4),
                     defaultColor, shadow, 0, font, align);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SetControlState(void* ctrl, bool visible, bool enabled) noexcept {
    if (!ctrl) return;
    __try {
        WriteRaw<std::uint8_t>(ctrl, 0x162, visible ? 1 : 0);
        WriteRaw<std::uint8_t>(ctrl, 0x167, enabled ? 1 : 0);
        if (!enabled && ReadRaw<void*>(ctrl) == g_uiButtonVtable) {
            WriteRaw<std::uint16_t>(ctrl, 0x21C, 0);
            WriteRaw<std::uint8_t>(ctrl, 0x164, 0);
            WriteRaw<std::uint32_t>(ctrl, 0x18C, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void* CreateControl(void* container,
                    const wchar_t* name,
                    int x,
                    int y,
                    int width,
                    int height,
                    bool subtleNormal,
                    bool interactive,
                    std::uint32_t color,
                    int align,
                    std::wstring_view caption) noexcept {
    if (!container || !name || !g_uiAddButton || !g_uiFindControl ||
        width <= 0 || height <= 0) {
        return nullptr;
    }
    __try {
        auto* ctrl = FindNamed(container, name, 4);
        if (!ctrl) {
            const auto key = ViewW(name);
            g_uiAddButton(container, &key, x, y, width, height, 0);
            ctrl = g_uiFindControl(container, &key, 4);
            if (!ctrl || ReadRaw<void*>(ctrl) != g_uiButtonVtable ||
                !ChildOf(ctrl, container)) {
                return nullptr;
            }
        }
        WriteRaw<float>(ctrl, 0x148, static_cast<float>(x));
        WriteRaw<float>(ctrl, 0x14C, static_cast<float>(y));
        WriteRaw<int>(ctrl, 0x154, width);
        WriteRaw<int>(ctrl, 0x158, height);
        RECT rc{x, y, x + width, y + height};
        WriteRaw<RECT>(ctrl, 0x138, rc);
        ApplyButtonSkins(ctrl, subtleNormal, interactive);
        SetControlText(ctrl, caption, color, align);
        SetControlState(ctrl, false, false);
        return ctrl;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void UpdateDetailWidgets() noexcept {
    if (!g_detail.attached || !g_detail.service) return;
    if (!g_detail.unit_uid) {
        SetControlState(g_detail.badge_ctrl, false, false);
        SetControlState(g_detail.toggle_btn, false, false);
        g_detail.modal_open = false;
    } else {
        std::wstring badge = L"机师: 未装备";
        {
            std::lock_guard<std::mutex> lock(g_mediaMutex);
            if (!g_initialSyncDone) {
                badge = L"机师: 同步中...";
            } else if (!g_serverEnabled) {
                badge = L"机师: 服务端未启用";
            } else {
                g_detail.current_pilot_id = 0;
                for (const auto& p : g_ownedCatalog) {
                    if (p.assigned_unit_uid == g_detail.unit_uid) {
                        g_detail.current_pilot_id = p.pilot_id;
                        badge = L"机师: " + p.name;
                        break;
                    }
                }
            }
        }
        SetControlText(g_detail.badge_ctrl, badge, 0xFFEBE100u, 1);
        SetControlState(g_detail.badge_ctrl, true, false);
        SetControlText(g_detail.toggle_btn,
                       g_detail.modal_open ? L"收起面板" : L"机师装备",
                       0xFFEDEFF2u, 2);
        SetControlState(g_detail.toggle_btn, true, !g_rpcInFlight);
    }

    const bool showModal = g_detail.modal_open && g_detail.unit_uid != 0;
    SetControlState(g_detail.modal_bg, showModal, false);
    SetControlState(g_detail.status_ctrl, showModal, false);
    if (!showModal) {
        for (void* btn : g_detail.row_btns) SetControlState(btn, false, false);
        SetControlState(g_detail.prev_btn, false, false);
        SetControlState(g_detail.page_lbl, false, false);
        SetControlState(g_detail.next_btn, false, false);
        SetControlState(g_detail.unequip_btn, false, false);
        SetControlState(g_detail.close_btn, false, false);
        return;
    }

    std::wstring status = g_detail.status_text;
    if (status.empty()) {
        status = g_serverEnabled
                     ? (g_detail.total_owned == 0
                            ? L"暂无已获得机师（由服主在后台授予）"
                            : L"点击机师即可装备或从他机一键调换")
                     : L"服务端未启用机师装备";
    }
    SetControlText(g_detail.status_ctrl, status, 0xFF7DC3EBu, 1);

    for (std::size_t i = 0; i < kMaxEntriesPerPage; ++i) {
        void* rowBtn = g_detail.row_btns[i];
        if (i < g_detail.page_entry_count) {
            const auto& entry = g_detail.page_entries[i];
            std::wstring label;
            std::uint32_t col = 0xFFEDEFF2u;
            if (entry.assigned_unit_uid == g_detail.unit_uid) {
                label = L"[已装备] " + entry.name + L" (技能#" +
                        std::to_wstring(entry.native_skill_id) + L")";
                col = 0xFF9DF2A8u;
            } else if (entry.assigned_unit_uid != 0) {
                label = L"[他机占用] " + entry.name + L" (技能#" +
                        std::to_wstring(entry.native_skill_id) + L")";
                col = 0xFFFFD479u;
            } else {
                label = L"[可装备] " + entry.name + L" (技能#" +
                        std::to_wstring(entry.native_skill_id) + L")";
            }
            SetControlText(rowBtn, label, col, 1);
            SetControlState(rowBtn, true, !g_rpcInFlight && g_serverEnabled);
        } else {
            SetControlState(rowBtn, false, false);
        }
    }

    const std::wstring pageText =
        std::to_wstring(g_detail.modal_page) + L" / " + std::to_wstring(g_detail.total_pages);
    SetControlText(g_detail.page_lbl, pageText, 0xFFEDEFF2u, 2);
    SetControlState(g_detail.prev_btn, true, !g_rpcInFlight && g_detail.modal_page > 1);
    SetControlState(g_detail.page_lbl, true, false);
    SetControlState(g_detail.next_btn, true,
                    !g_rpcInFlight && g_detail.modal_page < g_detail.total_pages);
    SetControlState(g_detail.unequip_btn, true,
                    !g_rpcInFlight && g_serverEnabled && g_detail.current_pilot_id != 0);
    SetControlState(g_detail.close_btn, true, true);
}

void RequestListPage(std::uint16_t page, bool isModalFetch);

void __cdecl OnListReply(void* user,
                         std::uint16_t command,
                         std::int32_t status,
                         const std::uint8_t* payload,
                         std::uint32_t payload_bytes) {
    const bool isModal = (user != nullptr);
    g_rpcInFlight = false;

    if (command != kCommandListState ||
        status != static_cast<std::int32_t>(WireStatus::success)) {
        g_detail.status_text = L"机师列表同步失败 (通道状态 " + std::to_wstring(status) + L")";
        if (!isModal) {
            g_initialSyncDone = true;
            g_stateDirty = false;
        }
        UpdateDetailWidgets();
        return;
    }

    ListStateReply rep{};
    if (!wire::DecodeListStateReply(payload, payload_bytes, &rep)) {
        g_detail.status_text = L"服务端返回的机师数据格式无效";
        UpdateDetailWidgets();
        return;
    }

    std::vector<PilotMediaInfo> parsed;
    parsed.reserve(rep.entry_count);
    for (std::uint8_t i = 0; i < rep.entry_count; ++i) {
        const auto& e = rep.entries[i];
        PilotMediaInfo info{};
        info.pilot_id = e.pilot_id;
        info.native_skill_id = e.native_skill_id;
        info.assigned_unit_uid = e.assigned_unit_uid;
        info.cutin_style = e.cutin_style;
        info.name = FromUtf16(e.name.data(), e.name_code_units);
        info.voice_path = FromUtf16(e.voice_path.data(), e.voice_code_units);
        info.cutin_path = FromUtf16(e.cutin_path.data(), e.cutin_code_units);
        parsed.push_back(std::move(info));
    }

    if (isModal) {
        if (g_detail.pending_list_unit_uid != g_detail.unit_uid) {
            return;
        }
        g_detail.modal_page = rep.page;
        g_detail.total_pages = rep.total_pages;
        g_detail.total_owned = rep.total_owned;
        g_detail.current_pilot_id = rep.current_unit_pilot_id;
        g_detail.page_entry_count = std::min<std::size_t>(parsed.size(), kMaxEntriesPerPage);
        for (std::size_t i = 0; i < g_detail.page_entry_count; ++i) {
            g_detail.page_entries[i] = parsed[i];
        }
        std::lock_guard<std::mutex> lock(g_mediaMutex);
        g_serverEnabled = rep.enabled != 0;
        for (const auto& info : parsed) {
            g_skillMedia[info.native_skill_id] = info;
        }
        UpdateDetailWidgets();
        return;
    }

    // Background full-catalog sync across pages 1..total_pages
    for (auto& p : parsed) {
        g_fetchingPilots.push_back(p);
    }
    if (rep.enabled != 0 && rep.page < rep.total_pages) {
        g_fetchNextPage = static_cast<std::uint16_t>(rep.page + 1);
        g_stateDirty = true;
    } else {
        {
            std::lock_guard<std::mutex> lock(g_mediaMutex);
            g_serverEnabled = rep.enabled != 0;
            g_ownedCatalog = std::move(g_fetchingPilots);
            g_fetchingPilots.clear();
            g_skillMedia.clear();
            for (const auto& info : g_ownedCatalog) {
                g_skillMedia[info.native_skill_id] = info;
            }
            g_initialSyncDone = true;
            g_detail.total_owned = rep.total_owned;
            g_detail.total_pages = rep.total_pages;
            g_detail.current_pilot_id = rep.current_unit_pilot_id;
        }
        g_fetchNextPage = 1;
        g_stateDirty = false;
        UpdateDetailWidgets();
    }
}

void RequestListPage(std::uint16_t page, bool isModalFetch) {
    if (!g_extSend || !g_extState || g_extState() != 1 || g_rpcInFlight) return;
    ListStateRequest req{};
    req.page = page == 0 ? 1 : page;
    req.target_unit_uid = g_detail.unit_uid;
    std::array<std::uint8_t, kListStateRequestBytes> buf{};
    std::uint32_t written = 0;
    if (!wire::EncodeListStateRequest(req, buf.data(), static_cast<std::uint32_t>(buf.size()),
                                      &written)) {
        return;
    }
    g_rpcInFlight = true;
    g_detail.pending_list_unit_uid = req.target_unit_uid;
    if (!g_extSend(kCommandListState, buf.data(), written, &OnListReply,
                   isModalFetch ? reinterpret_cast<void*>(1) : nullptr)) {
        g_rpcInFlight = false;
    }
}

void __cdecl OnEquipReply(void*,
                          std::uint16_t command,
                          std::int32_t status,
                          const std::uint8_t* payload,
                          std::uint32_t payload_bytes) {
    g_rpcInFlight = false;
    if (command != kCommandEquip ||
        status != static_cast<std::int32_t>(WireStatus::success)) {
        g_detail.status_text = L"机师装备失败 (状态 " + std::to_wstring(status) + L")";
        UpdateDetailWidgets();
        return;
    }
    EquipReply rep{};
    if (!wire::DecodeEquipReply(payload, payload_bytes, &rep)) {
        g_detail.status_text = L"装备响应格式无效";
        UpdateDetailWidgets();
        return;
    }
    if (rep.action != ActionResult::ok) {
        g_detail.status_text = L"无法装备 (错误码 " +
                               std::to_wstring(static_cast<unsigned>(rep.action)) + L")";
        UpdateDetailWidgets();
        return;
    }

    if (g_queueUnitSync && rep.unit_uid) {
        g_queueUnitSync(rep.unit_uid);
    }
    if (g_queueUnitSync && rep.moved_from_unit_uid) {
        g_queueUnitSync(rep.moved_from_unit_uid);
    }

    if (rep.unit_uid != 0 && rep.unit_uid == g_detail.unit_uid) {
        g_detail.current_pilot_id = rep.pilot_id;
        g_detail.status_text =
            rep.moved_from_unit_uid ? L"已从原机体调换并装备至当前机体" : L"机师装备成功";
    }
    {
        std::lock_guard<std::mutex> lock(g_mediaMutex);
        g_fetchingPilots.clear();
        g_fetchNextPage = 1;
        g_stateDirty = true;
    }
    if (g_detail.modal_open) {
        RequestListPage(g_detail.modal_page, true);
    }
    UpdateDetailWidgets();
}

void __cdecl OnUnequipReply(void*,
                            std::uint16_t command,
                            std::int32_t status,
                            const std::uint8_t* payload,
                            std::uint32_t payload_bytes) {
    g_rpcInFlight = false;
    if (command != kCommandUnequip ||
        status != static_cast<std::int32_t>(WireStatus::success)) {
        g_detail.status_text = L"卸下机师失败 (状态 " + std::to_wstring(status) + L")";
        UpdateDetailWidgets();
        return;
    }
    UnequipReply rep{};
    if (!wire::DecodeUnequipReply(payload, payload_bytes, &rep)) {
        g_detail.status_text = L"卸下响应格式无效";
        UpdateDetailWidgets();
        return;
    }
    if (rep.action != ActionResult::ok) {
        g_detail.status_text = L"未能卸下 (错误码 " +
                               std::to_wstring(static_cast<unsigned>(rep.action)) + L")";
        UpdateDetailWidgets();
        return;
    }
    if (g_queueUnitSync && rep.unit_uid) {
        g_queueUnitSync(rep.unit_uid);
    }
    if (rep.unit_uid != 0 && rep.unit_uid == g_detail.unit_uid) {
        g_detail.current_pilot_id = 0;
        g_detail.status_text = L"已卸下机师（所有权保留）";
    }
    {
        std::lock_guard<std::mutex> lock(g_mediaMutex);
        g_fetchingPilots.clear();
        g_fetchNextPage = 1;
        g_stateDirty = true;
    }
    if (g_detail.modal_open) {
        RequestListPage(g_detail.modal_page, true);
    }
    UpdateDetailWidgets();
}

void BeginEquip(std::uint32_t pilotId) {
    if (!g_extSend || !g_extState || g_extState() != 1 || g_rpcInFlight ||
        !g_detail.unit_uid || !pilotId) {
        return;
    }
    EquipRequest req{};
    if (!GenerateRequestId(&req.request_id)) return;
    req.unit_uid = g_detail.unit_uid;
    req.pilot_id = pilotId;
    std::array<std::uint8_t, kEquipRequestBytes> buf{};
    std::uint32_t n = 0;
    if (!wire::EncodeEquipRequest(req, buf.data(), static_cast<std::uint32_t>(buf.size()), &n)) {
        return;
    }
    g_rpcInFlight = true;
    g_detail.status_text = L"正在提交装备...";
    UpdateDetailWidgets();
    if (!g_extSend(kCommandEquip, buf.data(), n, &OnEquipReply, nullptr)) {
        g_rpcInFlight = false;
        g_detail.status_text = L"通道繁忙，请稍候重试";
        UpdateDetailWidgets();
    }
}

void BeginUnequip() {
    if (!g_extSend || !g_extState || g_extState() != 1 || g_rpcInFlight ||
        !g_detail.unit_uid) {
        return;
    }
    UnequipRequest req{};
    if (!GenerateRequestId(&req.request_id)) return;
    req.unit_uid = g_detail.unit_uid;
    std::array<std::uint8_t, kUnequipRequestBytes> buf{};
    std::uint32_t n = 0;
    if (!wire::EncodeUnequipRequest(req, buf.data(), static_cast<std::uint32_t>(buf.size()), &n)) {
        return;
    }
    g_rpcInFlight = true;
    g_detail.status_text = L"正在卸下机师...";
    UpdateDetailWidgets();
    if (!g_extSend(kCommandUnequip, buf.data(), n, &OnUnequipReply, nullptr)) {
        g_rpcInFlight = false;
        g_detail.status_text = L"通道繁忙，请稍候重试";
        UpdateDetailWidgets();
    }
}

void AttachDetailWidgets(void* service, void* root) noexcept {
    if (!service || !root) return;
    auto* render = ReadRaw<void*>(service, 0x4C);
    if (!ChildOf(render, root)) return;
    const int rx = static_cast<int>(ReadRaw<float>(render, 0x148));
    const int ry = static_cast<int>(ReadRaw<float>(render, 0x14C));
    const int rw = ReadRaw<int>(render, 0x154);
    const int rh = ReadRaw<int>(render, 0x158);
    if (rw < 220 || rh < 240) return;

    const int badgeW = std::max(110, rw - 104);
    const int panelW = rw - 16;
    const int panelX = rx + 8;
    const int panelY = ry + 32;
    const int panelH = 204;

    void* badge = CreateControl(root, L"ModPilotEquipBadge", rx + 8, ry + 8, badgeW, 20,
                                true, false, 0xFFEBE100u, 1, L"");
    void* toggle = CreateControl(root, L"ModPilotEquipOpenBtn", rx + rw - 92, ry + 6, 84, 22,
                                 false, true, 0xFFEDEFF2u, 2, L"机师装备");
    void* bg = CreateControl(root, L"ModPilotEquipBg", panelX, panelY, panelW, panelH,
                             false, false, 0xFFEDEFF2u, 1, L"");
    void* status = CreateControl(root, L"ModPilotEquipStatus", panelX + 6, panelY + 4,
                                 panelW - 12, 20, true, false, 0xFF7DC3EBu, 1, L"");
    if (!badge || !toggle || !bg || !status) return;

    std::array<void*, kMaxEntriesPerPage> rows{};
    for (std::size_t i = 0; i < kMaxEntriesPerPage; ++i) {
        const std::wstring rowName = L"ModPilotEquipRow" + std::to_wstring(i);
        rows[i] = CreateControl(root, rowName.c_str(), panelX + 6,
                                panelY + 26 + static_cast<int>(i) * 24,
                                panelW - 12, 22, true, true, 0xFFEDEFF2u, 1, L"");
        if (!rows[i]) return;
    }

    const int footY = panelY + 174;
    void* prevBtn = CreateControl(root, L"ModPilotEquipPrevBtn", panelX + 6, footY, 54, 22,
                                  false, true, 0xFFEDEFF2u, 2, L"上一页");
    void* pageLbl = CreateControl(root, L"ModPilotEquipPageLbl", panelX + 64, footY + 2, 48, 18,
                                  true, false, 0xFFEDEFF2u, 2, L"1 / 1");
    void* nextBtn = CreateControl(root, L"ModPilotEquipNextBtn", panelX + 116, footY, 54, 22,
                                  false, true, 0xFFEDEFF2u, 2, L"下一页");
    void* unequipBtn = CreateControl(root, L"ModPilotEquipUnequipBtn",
                                     panelX + panelW - 124, footY, 68, 22,
                                     false, true, 0xFFFFB4B4u, 2, L"卸下机师");
    void* closeBtn = CreateControl(root, L"ModPilotEquipCloseBtn",
                                   panelX + panelW - 52, footY, 46, 22,
                                   false, true, 0xFFEDEFF2u, 2, L"关闭");
    if (!prevBtn || !pageLbl || !nextBtn || !unequipBtn || !closeBtn) return;

    g_detail.service = service;
    g_detail.root = root;
    g_detail.attached = true;
    g_detail.badge_ctrl = badge;
    g_detail.toggle_btn = toggle;
    g_detail.modal_bg = bg;
    g_detail.status_ctrl = status;
    g_detail.row_btns = rows;
    g_detail.prev_btn = prevBtn;
    g_detail.page_lbl = pageLbl;
    g_detail.next_btn = nextBtn;
    g_detail.unequip_btn = unequipBtn;
    g_detail.close_btn = closeBtn;
}

void __cdecl OnUnitDetailEvent(void*,
                               std::uint8_t event_kind,
                               void* service,
                               void* root,
                               std::uint64_t unit_uid,
                               void* control) {
    if (!g_enabled) return;
    const auto kind = static_cast<UnitDetailEventKind>(event_kind);
    if (kind == UnitDetailEventKind::detached) {
        if (service == g_detail.service) g_detail.Invalidate();
        return;
    }
    if (kind == UnitDetailEventKind::attached) {
        g_detail.Invalidate();
        g_detail.unit_uid = unit_uid;
        AttachDetailWidgets(service, root);
        UpdateDetailWidgets();
        return;
    }
    if (kind == UnitDetailEventKind::refreshed) {
        if (!g_detail.attached || g_detail.service != service) {
            AttachDetailWidgets(service, root);
        }
        if (g_detail.unit_uid != unit_uid) {
            g_detail.unit_uid = unit_uid;
            g_detail.current_pilot_id = 0;
            g_detail.status_text.clear();
            if (g_detail.modal_open) {
                RequestListPage(g_detail.modal_page, true);
            }
        }
        UpdateDetailWidgets();
        return;
    }
    if (kind == UnitDetailEventKind::clicked && service == g_detail.service && control) {
        if (control == g_detail.toggle_btn) {
            g_detail.modal_open = !g_detail.modal_open;
            g_detail.status_text.clear();
            if (g_detail.modal_open) {
                RequestListPage(g_detail.modal_page, true);
            }
            UpdateDetailWidgets();
            return;
        }
        if (!g_detail.modal_open) return;
        if (control == g_detail.close_btn) {
            g_detail.modal_open = false;
            UpdateDetailWidgets();
            return;
        }
        if (control == g_detail.prev_btn && g_detail.modal_page > 1) {
            RequestListPage(static_cast<std::uint16_t>(g_detail.modal_page - 1), true);
            return;
        }
        if (control == g_detail.next_btn && g_detail.modal_page < g_detail.total_pages) {
            RequestListPage(static_cast<std::uint16_t>(g_detail.modal_page + 1), true);
            return;
        }
        if (control == g_detail.unequip_btn) {
            BeginUnequip();
            return;
        }
        for (std::size_t i = 0; i < g_detail.page_entry_count; ++i) {
            if (control == g_detail.row_btns[i]) {
                const auto& entry = g_detail.page_entries[i];
                if (entry.assigned_unit_uid == g_detail.unit_uid) {
                    BeginUnequip();
                } else {
                    BeginEquip(entry.pilot_id);
                }
                return;
            }
        }
    }
}

void __cdecl OnCarrierTick(void*) {
    if (!g_enabled || !g_extState || g_rpcInFlight) return;
    if (g_stateDirty && g_extState() == 1) {
        RequestListPage(g_fetchNextPage, false);
    }
}

void PlayVoicePathRaw(const Msvc9Wstring* wpath) noexcept {
    if (!wpath || !g_app || !g_soundPlayDigital) return;
    __try {
        auto* app = g_app();
        void* soundSys = app ? ReadRaw<void*>(app, 0x78) : nullptr;
        if (soundSys) {
            g_soundPlayDigital(soundSys, wpath, 0, 1.0f, 0.5f, 1);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void TriggerAwakeningFeedback(const PilotMediaInfo& info) {
    if (g_playVoice && !info.voice_path.empty() &&
        wire::ValidSafeAssetPath(reinterpret_cast<const char16_t*>(info.voice_path.data()),
                                 info.voice_path.size(), u".wav")) {
        const auto wpath = ViewW(info.voice_path);
        PlayVoicePathRaw(&wpath);
    }
    if (g_showCutin && !info.cutin_path.empty() &&
        wire::ValidSafeAssetPath(reinterpret_cast<const char16_t*>(info.cutin_path.data()),
                                 info.cutin_path.size(), u".txr")) {
        g_cutinBanner.Trigger(GetTickCount64(), info.pilot_id, info.native_skill_id,
                              info.cutin_style, info.cutin_path);
    }
}

bool ReadLocalFourthSkillEvent(void* skill,
                               void* unit,
                               void* document,
                               void** outFourthSkill,
                               std::uint32_t* outUnitObjectId,
                               std::uint8_t* outActive,
                               std::uint32_t* outSkillId) noexcept {
    __try {
        const std::uint8_t isLocal = ReadRaw<std::uint8_t>(unit, kUnitLocalFlagOffset);
        if (!isLocal) return false;
        void* fourthSkill = ReadRaw<void*>(unit, kUnitFourthSkillOffset);
        if (skill != fourthSkill) return false;
        const std::uint32_t unitObjectId = ReadRaw<std::uint32_t>(unit, kUnitObjectIdOffset);
        const std::uint8_t active = ReadRaw<std::uint8_t>(skill, kSkillActiveOffset);
        const void* def = ReadRaw<const void*>(skill, kSkillDefOffset);
        const std::uint32_t skillId = def ? ReadRaw<std::uint32_t>(def, 0) : 0;
        *outFourthSkill = fourthSkill;
        *outUnitObjectId = unitObjectId;
        *outActive = active;
        *outSkillId = skillId;
        return document != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __cdecl OnSkillPostTick(void* skill, void* unit, std::uint32_t, std::uint32_t, std::uint32_t) {
    if (!g_enabled || !skill || !unit || !g_documentSlot) return;
    void* document = *g_documentSlot;
    void* fourthSkill = nullptr;
    std::uint32_t unitObjectId = 0;
    std::uint8_t active = 0;
    std::uint32_t skillId = 0;
    if (!ReadLocalFourthSkillEvent(skill, unit, document, &fourthSkill,
                                   &unitObjectId, &active, &skillId)) {
        return;
    }
    if (!g_edgeTracker.Observe(document, skill, fourthSkill, unitObjectId, true, active != 0)) {
        return;
    }
    if (!skillId) return;

    PilotMediaInfo matched{};
    bool found = false;
    {
        std::lock_guard<std::mutex> lock(g_mediaMutex);
        const auto it = g_skillMedia.find(skillId);
        if (it != g_skillMedia.end()) {
            matched = it->second;
            found = true;
        }
    }
    if (found) {
        TriggerAwakeningFeedback(matched);
    }
}

bool TryConstructAndLoadTexture(const std::wstring& path,
                                void*& outObj,
                                IDirect3DTexture9*& outTex) noexcept {
    outObj = nullptr;
    outTex = nullptr;
    __try {
        void* mem = g_alloc(0x54);
        if (!mem) return false;
        void* obj = g_texConstruct(mem);
        void* vt = nullptr;
        if (!obj || !SafeCopy(obj, &vt, sizeof(vt)) || vt != g_texVtable) {
            if (obj) g_texDelete(obj, 1);
            return false;
        }
        const auto name = ViewW(path);
        if (!g_texLoad(obj, &name, 1, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, -1, -1, 0xFFFF00FFu)) {
            g_texDelete(obj, 1);
            return false;
        }
        IDirect3DTexture9* tex = nullptr;
        if (!SafeCopy(static_cast<std::uint8_t*>(obj) + 0x14, &tex, sizeof(tex)) || !tex) {
            g_texDelete(obj, 1);
            return false;
        }
        outObj = obj;
        outTex = tex;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outObj = nullptr;
        outTex = nullptr;
        return false;
    }
}

void ClearCachedTextures() noexcept {
    for (std::size_t i = 0; i < g_textureCount; ++i) {
        if (g_textures[i].obj && g_texDelete) {
            g_texDelete(g_textures[i].obj, 1);
        }
        g_textures[i] = {};
    }
    g_textureCount = 0;
    g_textureDevice = nullptr;
}

IDirect3DTexture9* ResolveCutinTexture(IDirect3DDevice9* device, const std::wstring& path) {
    if (!device || path.empty()) return nullptr;
    if (!wire::ValidSafeAssetPath(reinterpret_cast<const char16_t*>(path.data()), path.size(), u".txr")) {
        return nullptr;
    }
    if (g_textureDevice != device) {
        ClearCachedTextures();
        g_textureDevice = device;
    }
    for (std::size_t i = 0; i < g_textureCount; ++i) {
        if (g_textures[i].path == path) {
            return g_textures[i].failed ? nullptr : g_textures[i].tex;
        }
    }
    if (g_textureCount >= g_textures.size()) {
        auto& victim = g_textures[0];
        if (victim.obj && g_texDelete) g_texDelete(victim.obj, 1);
        for (std::size_t i = 1; i < g_textureCount; ++i) {
            g_textures[i - 1] = std::move(g_textures[i]);
        }
        --g_textureCount;
    }
    auto& slot = g_textures[g_textureCount++];
    slot = {};
    slot.path = path;
    if (!TryConstructAndLoadTexture(path, slot.obj, slot.tex)) {
        slot.failed = true;
        Log(SDGO_LOG_ERROR, "pilot_equipment_client: failed to load cut-in texture");
        return nullptr;
    }
    return slot.tex;
}

void DrawCutinQuad(IDirect3DDevice9* device,
                   IDirect3DTexture9* tex,
                   float x,
                   float y,
                   float w,
                   float h,
                   std::uint8_t alphaByte) {
    if (!device || !tex || alphaByte == 0) return;

    IDirect3DStateBlock9* state = nullptr;
    if (FAILED(device->CreateStateBlock(D3DSBT_ALL, &state)) || !state) return;
    IDirect3DVertexBuffer9* savedVb = nullptr;
    UINT savedOff = 0, savedStride = 0;
    const bool hasStream = SUCCEEDED(device->GetStreamSource(0, &savedVb, &savedOff, &savedStride));

    const DWORD color = (static_cast<DWORD>(alphaByte) << 24u) | 0x00FFFFFFu;
    const float x0 = x - 0.5f;
    const float y0 = y - 0.5f;
    const float x1 = x0 + w;
    const float y1 = y0 + h;
    const OverlayVertex verts[6] = {
        {x0, y0, 0.0f, 1.0f, color, 0.0f, 0.0f},
        {x1, y0, 0.0f, 1.0f, color, 1.0f, 0.0f},
        {x0, y1, 0.0f, 1.0f, color, 0.0f, 1.0f},
        {x1, y0, 0.0f, 1.0f, color, 1.0f, 0.0f},
        {x1, y1, 0.0f, 1.0f, color, 1.0f, 1.0f},
        {x0, y1, 0.0f, 1.0f, color, 0.0f, 1.0f},
    };

    device->SetVertexShader(nullptr);
    device->SetPixelShader(nullptr);
    device->SetFVF(kOverlayFvf);
    device->SetTexture(0, tex);
    device->SetRenderState(D3DRS_LIGHTING, FALSE);
    device->SetRenderState(D3DRS_FOGENABLE, FALSE);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
    device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0x0Fu);
    device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    device->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    device->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    device->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    device->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);

    device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, verts, sizeof(OverlayVertex));

    state->Apply();
    state->Release();
    if (hasStream) {
        device->SetStreamSource(0, savedVb, savedOff, savedStride);
        if (savedVb) savedVb->Release();
    }
}

void __stdcall RenderPilotCutinBanner() {
    const DWORD lastError = GetLastError();
    __try {
        std::uint8_t* app = g_app ? g_app() : nullptr;
        void* document = g_documentSlot ? *g_documentSlot : nullptr;
        if (!app || ReadRaw<std::uint32_t>(app, 0x4A0) != kBattleAppState || !document) {
            if (g_lastDocument != nullptr) {
                g_lastDocument = nullptr;
                g_edgeTracker.Reset();
                g_cutinBanner.Clear();
            }
            SetLastError(lastError);
            return;
        }
        if (document != g_lastDocument) {
            g_lastDocument = document;
            g_edgeTracker.Reset();
            g_cutinBanner.Clear();
        }
        const auto frame = g_cutinBanner.Evaluate(GetTickCount64());
        if (!frame.active) {
            SetLastError(lastError);
            return;
        }
        std::uint8_t* renderer = g_rendererSlot ? static_cast<std::uint8_t*>(*g_rendererSlot) : nullptr;
        IDirect3DDevice9* device = renderer ? ReadRaw<IDirect3DDevice9*>(renderer, 0x08) : nullptr;
        if (!device) {
            SetLastError(lastError);
            return;
        }
        IDirect3DTexture9* tex = ResolveCutinTexture(device, g_cutinBanner.texture_path());
        if (!tex) {
            SetLastError(lastError);
            return;
        }
        D3DVIEWPORT9 vp{};
        if (FAILED(device->GetViewport(&vp)) || vp.Width < 320 || vp.Height < 240) {
            SetLastError(lastError);
            return;
        }
        const float uiScale = static_cast<float>(vp.Height) / 720.0f;
        const float w = 360.0f * uiScale;
        const float h = 112.0f * uiScale;
        const float x = (-w) + (w + 24.0f * uiScale) * frame.slide_progress;
        const float y = static_cast<float>(vp.Height) * 0.22f;
        const auto alphaByte = static_cast<std::uint8_t>(std::clamp(frame.alpha * 245.0f, 0.0f, 255.0f));
        DrawCutinQuad(device, tex, x, y, w, h, alphaByte);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    SetLastError(lastError);
}

__declspec(naked) void BattleHudCutinSite() {
    __asm {
        pushfd
        pushad
        mov eax, esp
        sub esp, 0x210
        and esp, 0xFFFFFFF0
        mov [esp + 0x200], eax
        fxsave [esp]
        fninit
        ldmxcsr dword ptr [kDefaultMxcsr]
        cld
        call RenderPilotCutinBanner
        fxrstor [esp]
        mov esp, [esp + 0x200]
        popad
        popfd
        jmp dword ptr [g_hudCutinOrig]
    }
}

bool BindExports() noexcept {
    HMODULE gift = GetModuleHandleW(L"friend_unit_gift_client.dll");
    HMODULE skillFix = GetModuleHandleW(L"skill_lifecycle_fix.dll");
    if (!gift || !skillFix) return false;

    g_extState = reinterpret_cast<ClientExtensionStateFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_CLIENT_EXTENSION_STATE_EXPORT));
    g_extSend = reinterpret_cast<ClientExtensionSendFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_CLIENT_EXTENSION_SEND_EXPORT));
    g_queueUnitSync = reinterpret_cast<ClientQueueUnitSyncFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_CLIENT_QUEUE_UNIT_SYNC_EXPORT));
    g_registerTick = reinterpret_cast<ClientRegisterExtensionTickFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_CLIENT_REGISTER_EXTENSION_TICK_EXPORT));
    g_registerDetailObserver = reinterpret_cast<ClientRegisterUnitDetailObserverFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_CLIENT_REGISTER_UNIT_DETAIL_OBSERVER_EXPORT));

    auto regSkillTick = reinterpret_cast<RegisterSkillPostTickFn>(
        GetProcAddress(skillFix, "SdgoSkillLifecycleRegisterPostTickV1"));

    if (!g_extState || !g_extSend || !g_queueUnitSync ||
        !g_registerTick || !g_registerDetailObserver || !regSkillTick) {
        return false;
    }
    return g_registerTick(&OnCarrierTick, nullptr) != 0 &&
           g_registerDetailObserver(&OnUnitDetailEvent, nullptr) != 0 &&
           regSkillTick(&OnSkillPostTick) != 0;
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_DETACH && !reserved) {
        for (std::size_t i = 0; i < g_textureCount; ++i) {
            if (g_textures[i].obj && g_texDelete) {
                g_texDelete(g_textures[i].obj, 1);
            }
            g_textures[i] = {};
        }
        g_textureCount = 0;
    }
    return TRUE;
}

SDGO_MOD_ENTRY {
    if (!api || !mod || api->version != SDGO_API_VERSION ||
        api->size < offsetof(SdgoApi, HookSite) + sizeof(api->HookSite) ||
        !api->Symbol || !api->HookSite || !api->Log) {
        return 0;
    }

    g_api = api;
    g_mod = mod;
    g_enabled = api->SettingInt(mod, "Enabled", 1) != 0;
    if (!g_enabled) {
        Log(SDGO_LOG_INFO, "pilot_equipment_client disabled by configuration");
        return 0;
    }
    g_showCutin = api->SettingInt(mod, "ShowCutin", 1) != 0;
    g_playVoice = api->SettingInt(mod, "PlayVoice", 1) != 0;

    g_app = reinterpret_cast<AppFn>(api->Symbol(mod, "game.app"));
    g_alloc = reinterpret_cast<AllocFn>(api->Symbol(mod, "crt.operator_new"));
    g_rendererSlot = reinterpret_cast<void**>(api->Symbol(mod, "pilot_equipment.renderer"));
    g_documentSlot = reinterpret_cast<void**>(api->Symbol(mod, "pilot_equipment.document"));
    g_texConstruct = reinterpret_cast<TexConstructFn>(api->Symbol(mod, "pilot_equipment.texture_construct"));
    g_texLoad = reinterpret_cast<TexLoadFn>(api->Symbol(mod, "pilot_equipment.texture_load"));
    g_texDelete = reinterpret_cast<TexDeleteFn>(api->Symbol(mod, "pilot_equipment.texture_delete"));
    g_texVtable = api->Symbol(mod, "pilot_equipment.texture_vtable");
    g_soundPlayDigital = reinterpret_cast<SoundPlayDigitalFn>(api->Symbol(mod, "pilot_equipment.sound_play_digital"));

    g_uiAddButton = reinterpret_cast<AddButtonFn>(api->Symbol(mod, "friend_unit_gift.ui_add_button"));
    g_uiFindControl = reinterpret_cast<FindControlFn>(api->Symbol(mod, "friend_unit_gift.ui_find_control"));
    g_uiTextItem = reinterpret_cast<AddTextItemFn>(api->Symbol(mod, "friend_unit_gift.ui_text_item"));
    g_uiAddSkin = reinterpret_cast<AddSkinFn>(api->Symbol(mod, "friend_unit_gift.ui_add_skin"));
    g_uiAddEmptySkin = reinterpret_cast<AddEmptySkinFn>(api->Symbol(mod, "friend_unit_gift.ui_add_empty_skin"));
    g_uiButtonVtable = api->Symbol(mod, "friend_unit_gift.ui_button_vtable");
    g_uiStaticVtable = api->Symbol(mod, "friend_unit_gift.ui_static_vtable");
    g_uiStaticCaption = reinterpret_cast<StaticCaptionFn>(api->Symbol(mod, "friend_unit_gift.ui_static_caption"));

    if (!g_app || !g_alloc || !g_rendererSlot || !g_documentSlot ||
        !g_texConstruct || !g_texLoad || !g_texDelete || !g_texVtable ||
        !g_soundPlayDigital || !g_uiAddButton || !g_uiFindControl ||
        !g_uiTextItem || !g_uiAddSkin || !g_uiAddEmptySkin ||
        !g_uiButtonVtable) {
        Log(SDGO_LOG_ERROR, "pilot_equipment_client: missing required host symbols");
        return 0;
    }

    if (!api->HookSite(mod, "pilot_equipment.battle_hud_cutin_site",
                       reinterpret_cast<void*>(&BattleHudCutinSite), &g_hudCutinOrig)) {
        Log(SDGO_LOG_ERROR, "pilot_equipment_client: failed to hook battle_hud_cutin_site");
        return 0;
    }

    if (!BindExports()) {
        Log(SDGO_LOG_ERROR,
            "pilot_equipment_client: friend_unit_gift_client >= 0.1.15 and skill_lifecycle_fix >= 0.1.0 are required");
        return 0;
    }

    Log(SDGO_LOG_INFO,
        "pilot_equipment_client ready (cutin=%u voice=%u)",
        g_showCutin ? 1u : 0u, g_playVoice ? 1u : 0u);
    return 1;
}
