#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "multipull_ui.h"
#include "repeat_draw.h"
#include "sdgo/capsule_multipull_protocol.h"
#include "sdgo/friend_unit_gift_protocol.h"
#include "sdgo/sdgo_api.h"

namespace {

using namespace sdgo::capsule_multipull;
using namespace sdgo::capsule_multipull::client;
using sdgo::friend_unit_gift::ClientExtensionCallbackFn;
using sdgo::friend_unit_gift::ClientExtensionSendFn;
using sdgo::friend_unit_gift::ClientExtensionStateFn;
using sdgo::friend_unit_gift::ClientQueueUnitSyncFn;
using sdgo::friend_unit_gift::ClientRegisterExtensionTickFn;
using sdgo::friend_unit_gift::WireStatus;

template <class T>
T Read(const void* ptr, std::size_t offset = 0) noexcept {
    T v{};
    std::memcpy(&v, static_cast<const std::uint8_t*>(ptr) + offset, sizeof(v));
    return v;
}

template <class T>
void Write(void* ptr, std::size_t offset, T value) noexcept {
    std::memcpy(static_cast<std::uint8_t*>(ptr) + offset, &value, sizeof(value));
}

using DialogInitFn = void(__thiscall*)(void*, std::uint32_t);
using UiCallbackFn = std::uint32_t(__stdcall*)(void*, std::uint32_t, const void*, void*);
using LocalPlayerFn = void*(__cdecl*)();

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;

UiBindings g_ui{};
LocalPlayerFn g_local_player = nullptr;
DialogInitFn g_original_activity_init = nullptr;
DialogInitFn g_original_ordinary_init = nullptr;
UiCallbackFn g_original_activity_buy = nullptr;
UiCallbackFn g_original_ordinary_buy = nullptr;
UiCallbackFn g_original_machine_callback = nullptr;

ClientExtensionStateFn g_ext_state = nullptr;
ClientExtensionSendFn g_ext_send = nullptr;
ClientQueueUnitSyncFn g_queue_unit_sync = nullptr;
sdgo::friend_unit_gift::ClientUnitSyncStateFn g_unit_sync_state = nullptr;
std::array<std::uint64_t, kMaxPullCount> g_reward_sync{};
ULONGLONG g_reward_progress = 0;
bool g_reward_sync_failed = false;
ClientRegisterExtensionTickFn g_register_tick = nullptr;

bool g_enabled = true;
bool g_cap_probed = false;
bool g_cap_pending = false;
CapabilityReply g_cap{};
std::uint32_t g_quota_machine = 0;
std::uint32_t g_probing_machine = 0;
std::uint16_t g_quota_hint = 0;
bool g_quota_ready = false;

bool g_draw_busy = false;
bool g_armed = false;
std::uint8_t g_armed_count = 0;
std::array<std::uint8_t, 16> g_pending_request_id{};
ActiveDialogTarget g_last_draw_target{};
std::uint8_t g_last_draw_count = static_cast<std::uint8_t>(kMaxPullCount);

BuyDialogUi g_buy_ui{};
ResultsPanelUi g_results_ui{};
RepeatDraw g_repeat{};
SdgoCapsuleMultipullSnapshotV1 g_snapshot{};
bool g_observer_enabled = false;

void Log(int level, const char* fmt, ...) {
    if (!g_api || !g_api->Log) return;
    char buf[384];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    g_api->Log(g_mod, level, "%s", buf);
}

bool GenerateRequestId(std::array<std::uint8_t, 16>* out) noexcept {
    if (!out) return false;
    if (BCryptGenRandom(nullptr, out->data(), static_cast<ULONG>(out->size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0 &&
        !wire::EmptyRequestId(*out)) {
        return true;
    }
    return false;
}

bool ResolveWallet(std::uint32_t* gp, std::uint32_t* coin) noexcept {
    if (!gp || !coin || !g_local_player) return false;
    *gp = 0;
    *coin = 0;
    __try {
        void* player = g_local_player();
        if (!player) return false;
        *gp = Read<std::uint32_t>(player, 0x18F);
        *coin = Read<std::uint32_t>(player, 0x590);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::uint32_t WalletFor(CurrencyType currency) noexcept {
    std::uint32_t gp = 0, coin = 0;
    if (!ResolveWallet(&gp, &coin)) return 0;
    return currency == CurrencyType::coin ? coin : gp;
}

void ApplyWalletUpdates(const DrawReply& reply) noexcept {
    if (!g_local_player) return;
    __try {
        void* player = g_local_player();
        if (!player) return;
        if (reply.remaining_gp != kUnknownBalance) {
            Write<std::uint32_t>(player, 0x18F, reply.remaining_gp);
        }
        if (reply.remaining_coin != kUnknownBalance) {
            Write<std::uint32_t>(player, 0x590, reply.remaining_coin);
        }
        // The capsule sidebar owns a number control separate from the player
        // record and does not refresh until a normal page transition.
        auto* view = g_ui.ResolveService(L"unitview", g_ui.view_vtable);
        auto* root = g_ui.FindChildDialog(view, L"dlg");
        auto* point = g_ui.FindNamed(root, L"Point", 14);
        if (point && Read<void*>(point, 0x15C) == root && reply.remaining_gp != kUnknownBalance)
            g_ui.set_number(point, reply.remaining_gp);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool IsMachineKindAllowed(MachineKind kind) noexcept {
    if (!g_cap_probed || !g_cap.enabled || !g_cap.max_pull_count) return false;
    switch (kind) {
    case MachineKind::activity: return (g_cap.allowed_mask & kCapabilityActivity) != 0;
    case MachineKind::ordinary: return (g_cap.allowed_mask & kCapabilityOrdinary) != 0;
    case MachineKind::coin: return (g_cap.allowed_mask & kCapabilityCoin) != 0;
    default: return false;
    }
}

ActiveDialogTarget ReadActivityTargetUnsafe(void* dialog) {
    ActiveDialogTarget t{};
    if (!dialog) return t;
    const std::uint32_t type = Read<std::uint32_t>(dialog, 0x60);
    if (type != 3) return t;
    const std::uint32_t machineId = Read<std::uint32_t>(dialog, 0x50);
    const auto* record = Read<const std::uint8_t*>(dialog, 0x90);
    if (!machineId || !record) return t;
    if (Read<std::uint32_t>(record, 5) != machineId) return t;
    const std::uint8_t cur = Read<std::uint8_t>(record, 9);
    const std::uint32_t price = Read<std::uint32_t>(record, 15);
    if ((cur != 0 && cur != 2) || price == 0) return t;
    t.valid = true;
    t.machine_kind = MachineKind::activity;
    t.currency_type = cur == 2 ? CurrencyType::coin : CurrencyType::gp;
    t.machine_id = machineId;
    t.unit_price = price;
    return t;
}

ActiveDialogTarget ReadOrdinaryTargetUnsafe(void* dialog) {
    ActiveDialogTarget t{};
    if (!dialog) return t;
    const std::uint32_t mode = Read<std::uint32_t>(dialog, 0x60);
    if (mode == 2 || mode == 4) {
        const std::uint32_t machineId = Read<std::uint32_t>(dialog, 0x50);
        const auto* record = Read<const std::uint8_t*>(dialog, 0x58);
        if (!machineId || !record) return t;
        const std::uint32_t price = Read<std::uint32_t>(record, 15);
        if (price == 0) return t;
        t.valid = true;
        t.machine_kind = MachineKind::ordinary;
        t.currency_type = CurrencyType::gp;
        t.machine_id = machineId;
        t.unit_price = price;
    } else if (mode == 1 || mode == 3) {
        const auto* coinRec = Read<const std::uint8_t*>(dialog, 0x5C);
        if (!coinRec) return t;
        const std::uint32_t machineId = Read<std::uint32_t>(coinRec, 5);
        const std::uint32_t price = Read<std::uint32_t>(coinRec, 10);
        if (!machineId || price == 0) return t;
        t.valid = true;
        t.machine_kind = MachineKind::coin;
        t.currency_type = CurrencyType::coin;
        t.machine_id = machineId;
        t.unit_price = price;
    }
    return t;
}

ActiveDialogTarget ReadDialogTarget(void* dialog, bool is_activity) noexcept {
    __try {
        return is_activity ? ReadActivityTargetUnsafe(dialog)
                           : ReadOrdinaryTargetUnsafe(dialog);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {};
    }
}

void CloseBuyDialogViaCancel() noexcept {
    void* dialog = g_buy_ui.dialog();
    void* cancel = g_buy_ui.cancel_button();
    if (!dialog || !cancel || !g_buy_ui.ValidLive()) return;
    const bool isAct = g_buy_ui.is_activity();
    UiCallbackFn orig = isAct ? g_original_activity_buy : g_original_ordinary_buy;
    if (!orig) return;
    __try {
        const void* namePtr = static_cast<const std::uint8_t*>(cancel) + 0x118;
        orig(dialog, 0x101u, namePtr, cancel);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    g_buy_ui.Detach();
}

void UpdateObserverSnapshot() noexcept {
    if (!g_observer_enabled) return;
    g_snapshot.size = sizeof(g_snapshot);
    g_snapshot.version = kMultipullObserverVersion;
    g_snapshot.capability_ready = g_cap_probed ? 1 : 0;
    g_snapshot.server_enabled = g_cap.enabled;
    g_snapshot.allowed_mask = g_cap.allowed_mask;
    g_snapshot.busy = g_draw_busy ? 1 : 0;
    g_snapshot.dialog_attached = g_buy_ui.ValidLive() ? 1 : 0;
    g_snapshot.armed = g_armed ? 1 : 0;
    g_snapshot.results_visible = g_results_ui.Visible() ? 1 : 0;
    if (g_snapshot.dialog_attached) {
        const auto& t = g_buy_ui.target();
        g_snapshot.dialog_kind = static_cast<std::uint8_t>(t.machine_kind);
        g_snapshot.dialog_machine_id = t.machine_id;
        g_snapshot.dialog_unit_price = t.unit_price;
        g_snapshot.dialog_currency = static_cast<std::uint8_t>(t.currency_type);
    } else {
        g_snapshot.dialog_kind = 0;
        g_snapshot.dialog_machine_id = 0;
        g_snapshot.dialog_unit_price = 0;
        g_snapshot.dialog_currency = 0;
    }
}

std::uint8_t OfferedCount(const ActiveDialogTarget& target) {
    if (!target.valid || !IsMachineKindAllowed(target.machine_kind)) return 0;
    const bool activity = target.machine_kind == MachineKind::activity;
    if (activity && (!g_quota_ready || target.machine_id != g_quota_machine)) return 0;
    return AvailablePulls(target.unit_price, WalletFor(target.currency_type), g_cap.max_pull_count,
                          activity ? g_quota_hint : 0);
}

const wchar_t* BlockReason(const ActiveDialogTarget& target) {
    if (target.machine_kind == MachineKind::activity) {
        if (!g_quota_ready || target.machine_id != g_quota_machine) return L"查询次数中";
        if (g_quota_hint == 1) return L"次数已用完";
    }
    return target.currency_type == CurrencyType::coin ? L"代币不足" : L"G币不足";
}

void RefreshAvailability() {
    if (!g_buy_ui.ValidLive() || g_armed || g_draw_busy) return;
    const auto& target = g_buy_ui.target();
    g_buy_ui.UpdateAvailable(IsMachineKindAllowed(target.machine_kind));
    g_buy_ui.SetCount(OfferedCount(target), BlockReason(target));
}

void __cdecl OnCapabilityReply(
    void*,
    std::uint16_t,
    std::int32_t status,
    const std::uint8_t* payload,
    std::uint32_t payload_bytes) {
    g_cap_pending = false;
    if (status != static_cast<std::int32_t>(WireStatus::success)) {
        Log(SDGO_LOG_WARN, "multipull capability probe failed: wire_status=%d", status);
        UpdateObserverSnapshot();
        return;
    }
    CapabilityReply cap{};
    if (!wire::DecodeCapabilityReply(payload, payload_bytes, &cap)) {
        Log(SDGO_LOG_WARN, "multipull capability reply malformed (%u bytes)", payload_bytes);
        UpdateObserverSnapshot();
        return;
    }
    g_cap = cap;
    g_cap_probed = true;
    if (g_probing_machine && g_probing_machine == g_quota_machine) {
        g_quota_ready = true;
        g_quota_hint = cap.reserved;
    }
    RefreshAvailability();
    Log(SDGO_LOG_INFO,
        "multipull capability ready: enabled=%u mask=0x%02X max_pull=%u max_dropbox=%u",
        static_cast<unsigned>(cap.enabled), static_cast<unsigned>(cap.allowed_mask),
        static_cast<unsigned>(cap.max_pull_count), static_cast<unsigned>(cap.max_dropbox_pending));
    UpdateObserverSnapshot();
}

void StopRepeating() {
    g_results_ui.SetRepeat(ResultsPanelUi::Repeat::unavailable);
    g_results_ui.SetStatusBanner(L"抽取已结算，请关闭并重新登录核对机库");
}

void ShowPurchaseError(std::wstring_view message) {
    if (!g_buy_ui.ValidLive()) return;
    const auto& target = g_buy_ui.target();
    g_buy_ui.ApplyArmedPreview(1, WalletFor(target.currency_type), false, false);
    g_buy_ui.ShowErrorBanner(message);
    g_buy_ui.SetCount(OfferedCount(target), BlockReason(target));
}

void __cdecl OnDrawReply(
    void*,
    std::uint16_t,
    std::int32_t status,
    const std::uint8_t* payload,
    std::uint32_t payload_bytes) {
    g_draw_busy = false;
    g_armed = false;

    if (status != static_cast<std::int32_t>(WireStatus::success)) {
        Log(SDGO_LOG_WARN, "multipull draw transport failed: wire_status=%d", status);
        g_snapshot.draw_completed = 1;
        g_snapshot.last_result_code = static_cast<std::uint16_t>(MultipullResult::db_error);
        ++g_snapshot.draw_sequence;
        if (g_buy_ui.ValidLive()) {
            ShowPurchaseError(L"回执未到，请先核对奖励");
        }
        if (g_results_ui.Visible()) {
            g_results_ui.SetRepeat(ResultsPanelUi::Repeat::available);
            g_results_ui.SetStatusBanner(L"回执未到，请先核对奖励");
        }
        UpdateObserverSnapshot();
        return;
    }

    DrawReply reply{};
    if (!wire::DecodeDrawReply(payload, payload_bytes, &reply) ||
        reply.request_id != g_pending_request_id || reply.machine_id != g_last_draw_target.machine_id ||
        reply.machine_kind != g_last_draw_target.machine_kind ||
        reply.currency_type != g_last_draw_target.currency_type ||
        (reply.result_code == MultipullResult::ok &&
         (reply.count != g_last_draw_count ||
          reply.total_cost != static_cast<std::uint64_t>(g_last_draw_target.unit_price) * g_last_draw_count))) {
        Log(SDGO_LOG_WARN, "multipull draw reply malformed (%u bytes)", payload_bytes);
        g_snapshot.draw_completed = 1;
        g_snapshot.last_result_code = static_cast<std::uint16_t>(MultipullResult::db_error);
        ++g_snapshot.draw_sequence;
        if (g_buy_ui.ValidLive()) ShowPurchaseError(L"回执校验失败");
        if (g_results_ui.Visible()) {
            g_results_ui.SetRepeat(ResultsPanelUi::Repeat::available);
            g_results_ui.SetStatusBanner(L"回执校验失败");
        }
        UpdateObserverSnapshot();
        return;
    }

    g_snapshot.draw_completed = 1;
    g_snapshot.last_result_code = static_cast<std::uint16_t>(reply.result_code);
    g_snapshot.last_draw_machine_id = reply.machine_id;
    g_snapshot.last_total_cost = reply.total_cost;
    g_snapshot.last_remaining_gp = reply.remaining_gp;
    g_snapshot.last_remaining_coin = reply.remaining_coin;
    g_snapshot.last_bonus_gp = reply.bonus_gp_granted;
    g_snapshot.last_count = reply.count;
    g_snapshot.last_flags = reply.flags;
    ++g_snapshot.draw_sequence;

    if (reply.result_code != MultipullResult::ok) {
        const std::wstring msg = MultipullErrorMessage(reply.result_code);
        Log(SDGO_LOG_WARN, "multipull declined by server: code=%u machine=%u",
            static_cast<unsigned>(reply.result_code), reply.machine_id);
        if (g_buy_ui.ValidLive()) ShowPurchaseError(msg);
        if (g_results_ui.Visible()) {
            g_results_ui.SetRepeat(ResultsPanelUi::Repeat::available);
            g_results_ui.SetStatusBanner(msg);
        }
        UpdateObserverSnapshot();
        return;
    }

    ApplyWalletUpdates(reply);
    g_reward_sync.fill(0);
    g_reward_sync_failed = false;
    g_reward_progress = GetTickCount64();
    if (g_queue_unit_sync) {
        for (std::uint8_t i = 0; i < reply.count; ++i) {
            if (reply.items[i].delivery_kind == DeliveryKind::hangar &&
                reply.items[i].serial != 0) {
                if (g_queue_unit_sync(reply.items[i].serial))
                    g_reward_sync[i] = reply.items[i].serial;
                else
                    g_reward_sync_failed = true;
            }
        }
    }

    if (g_buy_ui.ValidLive()) CloseBuyDialogViaCancel();

    if (reply.machine_kind == MachineKind::activity && g_quota_machine == reply.machine_id)
        g_quota_hint = AfterDraw(g_quota_hint, reply.count);
    const auto nextCount = OfferedCount(g_last_draw_target);
    const bool shown = g_results_ui.Show(g_ui, reply, nextCount);
    if (!shown) {
        Log(SDGO_LOG_WARN, "multipull results panel failed to show for machine=%u", reply.machine_id);
    }
    g_repeat.Cancel();
    if (g_reward_sync_failed) StopRepeating();
    else if (!nextCount) g_results_ui.SetStatusBanner(std::wstring(BlockReason(g_last_draw_target)) + L"，无法继续连抽");

    Log(SDGO_LOG_INFO,
        "multipull success: kind=%u machine=%u count=%u total_cost=%u gp=%u coin=%u",
        static_cast<unsigned>(reply.machine_kind), reply.machine_id,
        static_cast<unsigned>(reply.count), reply.total_cost,
        reply.remaining_gp, reply.remaining_coin);
    UpdateObserverSnapshot();
}

bool IsNativeCapsuleBusy(LocalPlayerFn local_player) noexcept {
    if (!local_player) return false;
    __try {
        void* player = local_player();
        return player && Read<std::uint8_t>(player, 0x62E) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

bool BeginMultipull(const ActiveDialogTarget& target, std::uint8_t count) noexcept {
    if (!g_enabled || g_draw_busy || !target.valid || !g_ext_state || !g_ext_send) {
        Log(SDGO_LOG_WARN,
            "BeginMultipull rejected early: enabled=%d draw_busy=%d valid=%d ext_state_fn=%d ext_send_fn=%d",
            g_enabled ? 1 : 0, g_draw_busy ? 1 : 0, target.valid ? 1 : 0,
            g_ext_state != nullptr ? 1 : 0, g_ext_send != nullptr ? 1 : 0);
        return false;
    }
    const int extState = g_ext_state();
    const bool allowed = IsMachineKindAllowed(target.machine_kind);
    if (!allowed || count == 0 || count > g_cap.max_pull_count || extState != 1) {
        Log(SDGO_LOG_WARN,
            "BeginMultipull rejected state: allowed=%d kind=%u machine=%u count=%u max_pull=%u ext_state=%d",
            allowed ? 1 : 0, static_cast<unsigned>(target.machine_kind), target.machine_id,
            static_cast<unsigned>(count), static_cast<unsigned>(g_cap.max_pull_count), extState);
        return false;
    }
    if (IsNativeCapsuleBusy(g_local_player)) {
        Log(SDGO_LOG_WARN, "BeginMultipull rejected: native capsule busy kind=%u machine=%u",
            static_cast<unsigned>(target.machine_kind), target.machine_id);
        return false;
    }

    DrawRequest req{};
    req.schema_version = kSchemaVersion;
    req.machine_kind = target.machine_kind;
    req.count = count;
    req.expected_currency = target.currency_type;
    req.machine_id = target.machine_id;
    req.expected_unit_price = target.unit_price;
    if (!GenerateRequestId(&req.request_id)) {
        Log(SDGO_LOG_WARN, "BeginMultipull rejected: GenerateRequestId failed machine=%u", target.machine_id);
        return false;
    }

    std::array<std::uint8_t, kDrawRequestBytes> payload{};
    std::uint32_t bytes = 0;
    if (!wire::EncodeDrawRequest(req, payload.data(), payload.size(), &bytes)) {
        Log(SDGO_LOG_WARN, "BeginMultipull rejected: EncodeDrawRequest failed machine=%u", target.machine_id);
        return false;
    }

    const auto prevRequestId = g_pending_request_id;
    const auto prevTarget = g_last_draw_target;
    const std::uint8_t prevCount = g_last_draw_count;
    const bool prevBusy = g_draw_busy;
    const bool prevArmed = g_armed;

    g_pending_request_id = req.request_id;
    g_last_draw_target = target;
    g_last_draw_count = count;
    g_draw_busy = true;
    g_armed = false;
    if (!g_ext_send(kCommandDraw, payload.data(), bytes, &OnDrawReply, nullptr)) {
        g_pending_request_id = prevRequestId;
        g_last_draw_target = prevTarget;
        g_last_draw_count = prevCount;
        g_draw_busy = prevBusy;
        g_armed = prevArmed;
        Log(SDGO_LOG_WARN, "BeginMultipull rejected: g_ext_send failed kind=%u machine=%u ext_state=%d",
            static_cast<unsigned>(target.machine_kind), target.machine_id, g_ext_state());
        return false;
    }

    Log(SDGO_LOG_INFO,
        "multipull draw sent: kind=%u machine=%u count=%u currency=%u unit_price=%u",
        static_cast<unsigned>(target.machine_kind), target.machine_id,
        static_cast<unsigned>(count), static_cast<unsigned>(target.currency_type),
        target.unit_price);

    if (g_buy_ui.ValidLive()) {
        g_buy_ui.ApplyArmedPreview(count, WalletFor(target.currency_type), false, true);
    }
    if (g_results_ui.Visible()) {
        g_results_ui.SetRepeat(ResultsPanelUi::Repeat::drawing);
        g_results_ui.SetStatusBanner(L"正在抽取中...");
    }
    UpdateObserverSnapshot();
    return true;
}

void ProbeCapabilityIfNeeded() noexcept {
    const bool needQuota = g_quota_machine && !g_quota_ready && g_buy_ui.ValidLive();
    if (!g_enabled || (g_cap_probed && !needQuota) || g_cap_pending || g_draw_busy || !g_ext_state || !g_ext_send) {
        return;
    }
    if (g_ext_state() != 1) return;
    g_probing_machine = needQuota ? g_quota_machine : 0;
    std::uint8_t machine[4]{};
    wire::Write32(machine, g_probing_machine);
    if (g_ext_send(kCommandCapability, needQuota ? machine : nullptr, needQuota ? 4 : 0,
                   &OnCapabilityReply, nullptr)) {
        g_cap_pending = true;
    }
}

void HandleDialogInit(void* dialog, bool is_activity) noexcept {
    ProbeCapabilityIfNeeded();
    g_armed = false;
    const ActiveDialogTarget target = ReadDialogTarget(dialog, is_activity);
    if (!target.valid) {
        g_buy_ui.Detach();
        UpdateObserverSnapshot();
        return;
    }
    const bool allowed = IsMachineKindAllowed(target.machine_kind);
    g_quota_machine = is_activity ? target.machine_id : 0;
    g_quota_ready = false;
    g_quota_hint = 0;
    g_buy_ui.Attach(g_ui, dialog, is_activity, allowed, target);
    RefreshAvailability();
    UpdateObserverSnapshot();
}

void __fastcall ActivityDialogInitHook(void* dialog, void*, std::uint32_t arg) {
    g_original_activity_init(dialog, arg);
    HandleDialogInit(dialog, true);
}

void __fastcall OrdinaryDialogInitHook(void* dialog, void*, std::uint32_t arg) {
    g_original_ordinary_init(dialog, arg);
    HandleDialogInit(dialog, false);
}

std::uint32_t HandleBuyDialogEvent(
    void* dialog,
    std::uint32_t event,
    const void* name_ptr,
    void* control,
    bool is_activity,
    UiCallbackFn original) {
    // Enforce the same actions for native shortcuts and stale mouse releases
    // as for the visible controls. A ten-pull must never fall through to Buy.
    if ((event == 0x101u || event == 0x301u) && g_buy_ui.SameDialog(dialog) &&
        g_buy_ui.ValidLive()) {
        if (g_draw_busy) return 0;
        if (control == g_buy_ui.buy_button() && IsMachineKindAllowed(g_buy_ui.target().machine_kind) &&
            (g_quota_ready || !is_activity) && !OfferedCount(g_buy_ui.target())) return 0;
        if (control && control == g_buy_ui.back_button()) {
            if (g_armed) {
                g_armed = false;
                g_buy_ui.ApplyArmedPreview(kMaxPullCount, WalletFor(g_buy_ui.target().currency_type), false, false);
                RefreshAvailability();
                UpdateObserverSnapshot();
            }
            return 0;
        }
        if (g_armed && (event != 0x101u || control != g_buy_ui.ten_button())) return 0;
    }
    if (event == 0x301u && !is_activity && g_buy_ui.SameDialog(dialog) && g_buy_ui.ValidLive()) {
        g_armed = false;
        const auto ret = original(dialog, event, name_ptr, control);
        const ActiveDialogTarget updated = ReadDialogTarget(dialog, false);
        if (updated.valid) {
            g_buy_ui.SetTarget(updated);
            RefreshAvailability();
        }
        UpdateObserverSnapshot();
        return ret;
    }
    if (event == 0x101u && g_buy_ui.SameDialog(dialog) && g_buy_ui.ValidLive()) {
        if (control && control == g_buy_ui.ten_button()) {
            if (g_draw_busy || !IsMachineKindAllowed(g_buy_ui.target().machine_kind)) return 0;
            const auto& target = g_buy_ui.target();
            const std::uint32_t balance = WalletFor(target.currency_type);
            if (!g_armed) {
                g_armed_count = OfferedCount(target);
                if (!g_armed_count) { RefreshAvailability(); return 0; }
                g_armed = true;
                g_buy_ui.ApplyArmedPreview(
                    g_armed_count, balance, true, false);
                UpdateObserverSnapshot();
                return 0;
            }
            std::uint32_t totalCost = 0, rem = 0;
            bool sufficient = false;
            if (g_armed_count > OfferedCount(target) ||
                !ComputeMultipullTotals(target.unit_price, g_armed_count, balance,
                                        &totalCost, &sufficient, &rem) ||
                !sufficient) {
                Log(SDGO_LOG_WARN,
                    "multipull confirm rejected balance: machine=%u currency=%u balance=%u unit_price=%u total_cost=%u",
                    target.machine_id, static_cast<unsigned>(target.currency_type),
                    balance, target.unit_price, totalCost);
                g_armed = false;
                ShowPurchaseError(
                    target.currency_type == CurrencyType::coin ? L"代币不足" : L"G币不足");
                UpdateObserverSnapshot();
                return 0;
            }
            if (!BeginMultipull(target, g_armed_count)) {
                g_armed = false;
                ShowPurchaseError(L"当前忙碌请稍候");
                UpdateObserverSnapshot();
            }
            return 0;
        }
        // Any click on native buttons clears armed 10-pull state first.
        g_armed = false;
        const bool isCancel = (control == g_buy_ui.cancel_button());
        const auto ret = original(dialog, event, name_ptr, control);
        if (isCancel) {
            g_buy_ui.Detach();
        } else if (!is_activity && control != g_buy_ui.buy_button()) {
            // For Ordinary/Coin dialog, radio / arrow clicks update the active machine & price.
            const ActiveDialogTarget updated = ReadDialogTarget(dialog, false);
            if (updated.valid) {
                g_buy_ui.SetTarget(updated);
                RefreshAvailability();
            }
        }
        UpdateObserverSnapshot();
        return ret;
    }
    return original(dialog, event, name_ptr, control);
}

std::uint32_t __stdcall ActivityBuyActionHook(
    void* dialog, std::uint32_t event, const void* name_ptr, void* control) {
    return HandleBuyDialogEvent(dialog, event, name_ptr, control, true, g_original_activity_buy);
}

std::uint32_t __stdcall OrdinaryBuyActionHook(
    void* dialog, std::uint32_t event, const void* name_ptr, void* control) {
    return HandleBuyDialogEvent(dialog, event, name_ptr, control, false, g_original_ordinary_buy);
}

bool RewardsReady() {
    // Never send another paid request to recover a missing detail response.
    // Keep Close usable, even if the inventory is no longer available.
    for (auto& uid : g_reward_sync) {
        if (!uid) continue;
        const int state = g_unit_sync_state(uid);
        if (state <= 0) {
            if (state < 0 || GetTickCount64() - g_reward_progress >= 35000) {
                g_reward_sync_failed = true;
                Log(SDGO_LOG_WARN, "multipull settled but the native hangar detail is unavailable");
            }
            return false;
        }
        uid = 0;
        g_reward_progress = GetTickCount64();
    }
    return true;
}

// Follow the previous rewards without touching the button. A waiting click
// becomes one request once they arrived and the shared connection is free.
void AdvanceRepeat() {
    if (g_draw_busy || g_reward_sync_failed || !g_results_ui.Visible()) return;
    const bool rewards = RewardsReady();
    if (g_reward_sync_failed) {
        g_repeat.Cancel();
        StopRepeating();
        return;
    }
    const bool ready = rewards && g_ext_state && g_ext_state() == 1 && !IsNativeCapsuleBusy(g_local_player);
    std::uint8_t count = 0;
    const auto step = g_repeat.Poll(ready, GetTickCount64(), &count);
    if (step == RepeatDraw::Step::wait) return;
    if (step == RepeatDraw::Step::send && count <= OfferedCount(g_last_draw_target) &&
        BeginMultipull(g_last_draw_target, count)) return;
    g_results_ui.SetRepeat(ResultsPanelUi::Repeat::available);
    g_results_ui.SetStatusBanner(step == RepeatDraw::Step::expired ? L"连接繁忙，本次没有抽取，请稍后再试"
                                                                   : L"余额或通道暂未就绪");
}

std::uint32_t __stdcall MachineCallbackHook(
    void* dialog, std::uint32_t event, const void* name_ptr, void* control) {
    if ((event == 0x101u || event == 0x301u) && g_results_ui.Visible()) {
        if (control && control == g_results_ui.close_button()) {
            if (!g_draw_busy) {
                g_repeat.Cancel();
                g_results_ui.Hide();
            }
            UpdateObserverSnapshot();
            return 0;
        }
        if (control && control == g_results_ui.again_button()) {
            const auto count = g_results_ui.RepeatCount();
            if (!g_draw_busy && !g_reward_sync_failed && g_repeat.Click(count, GetTickCount64())) {
                g_results_ui.SetStatusBanner(L"");
                g_results_ui.SetRepeat(ResultsPanelUi::Repeat::queued);
                AdvanceRepeat();
            }
            UpdateObserverSnapshot();
            return 0;
        }
        return 0;
    }
    return g_original_machine_callback(dialog, event, name_ptr, control);
}

void __cdecl OnCarrierTick(void*) {
    ProbeCapabilityIfNeeded();
    if (g_repeat.Waiting() && !g_results_ui.Visible()) g_repeat.Cancel();
    AdvanceRepeat();
    if (g_ext_state && g_ext_state() == 0) {
        g_repeat.Cancel();
        g_quota_machine = g_probing_machine = 0;
        g_quota_ready = false;
        g_cap_probed = false;
        g_cap_pending = false;
        g_draw_busy = false;
        g_armed = false;
        if (g_results_ui.Visible()) g_results_ui.Hide();
        g_results_ui.Detach();
        g_buy_ui.Detach();
    }
    UpdateObserverSnapshot();
}

bool BindGiftCarrierExports() noexcept {
    HMODULE gift = GetModuleHandleW(L"friend_unit_gift_client.dll");
    if (!gift) return false;
    g_ext_state = reinterpret_cast<ClientExtensionStateFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_CLIENT_EXTENSION_STATE_EXPORT));
    g_ext_send = reinterpret_cast<ClientExtensionSendFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_CLIENT_EXTENSION_SEND_EXPORT));
    g_queue_unit_sync = reinterpret_cast<ClientQueueUnitSyncFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_CLIENT_QUEUE_UNIT_SYNC_EXPORT));
    g_unit_sync_state = reinterpret_cast<sdgo::friend_unit_gift::ClientUnitSyncStateFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_CLIENT_UNIT_SYNC_STATE_EXPORT));
    g_register_tick = reinterpret_cast<ClientRegisterExtensionTickFn>(
        GetProcAddress(gift, SDGO_FRIEND_UNIT_GIFT_CLIENT_REGISTER_EXTENSION_TICK_EXPORT));
    return g_ext_state != nullptr && g_ext_send != nullptr &&
           g_queue_unit_sync != nullptr && g_unit_sync_state != nullptr && g_register_tick != nullptr;
}

} // namespace

extern "C" __declspec(dllexport)
int __cdecl SdgoCapsuleMultipullClientGetSnapshotV1(SdgoCapsuleMultipullSnapshotV1* out) {
    if (!g_observer_enabled || !out || out->size < sizeof(*out) ||
        out->version != kMultipullObserverVersion) {
        return 0;
    }
    __try {
        UpdateObserverSnapshot();
        *out = g_snapshot;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

extern "C" __declspec(dllexport)
int __cdecl SdgoCapsuleMultipullClientTriggerDrawV1(
    std::uint8_t machine_kind,
    std::uint32_t machine_id,
    std::uint8_t currency_type,
    std::uint32_t unit_price,
    std::uint8_t count) {
    if (!g_observer_enabled) return 0;
    ActiveDialogTarget target{};
    target.valid = true;
    target.machine_kind = static_cast<MachineKind>(machine_kind);
    target.currency_type = static_cast<CurrencyType>(currency_type);
    target.machine_id = machine_id;
    target.unit_price = unit_price;
    __try {
        return BeginMultipull(target, count) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

SDGO_MOD_ENTRY {
    if (!api || !mod || api->version != SDGO_API_VERSION ||
        !api->Symbol || !api->HookCode || !api->Log) {
        return 0;
    }
    g_api = api;
    g_mod = mod;
    g_enabled = api->SettingInt(mod, "Enabled", 1) != 0;
    if (!g_enabled) {
        Log(SDGO_LOG_INFO, "capsule multipull client disabled by configuration");
        return 0;
    }
    if (!BindGiftCarrierExports()) {
        Log(SDGO_LOG_ERROR,
            "friend_unit_gift_client.dll >= 0.1.17 is required for multipull carrier transport");
        return 0;
    }
    g_local_player = reinterpret_cast<LocalPlayerFn>(api->Symbol(mod, "capsule_multipull.local_player"));
    if (!g_local_player || !g_ui.Bind(api, mod)) {
        Log(SDGO_LOG_ERROR, "required native UI or capsule symbols missing; multipull failed to load");
        return 0;
    }
    if (!api->HookCode(mod, "capsule_multipull.activity_dialog_init",
                       reinterpret_cast<void*>(&ActivityDialogInitHook),
                       reinterpret_cast<void**>(&g_original_activity_init)) ||
        !api->HookCode(mod, "capsule_multipull.ordinary_dialog_init",
                       reinterpret_cast<void*>(&OrdinaryDialogInitHook),
                       reinterpret_cast<void**>(&g_original_ordinary_init)) ||
        !api->HookCode(mod, "flow.capsule_activity_buy_action",
                       reinterpret_cast<void*>(&ActivityBuyActionHook),
                       reinterpret_cast<void**>(&g_original_activity_buy)) ||
        !api->HookCode(mod, "flow.capsule_buy_action",
                       reinterpret_cast<void*>(&OrdinaryBuyActionHook),
                       reinterpret_cast<void**>(&g_original_ordinary_buy)) ||
        !api->HookCode(mod, "flow.capsule_machine_callback",
                       reinterpret_cast<void*>(&MachineCallbackHook),
                       reinterpret_cast<void**>(&g_original_machine_callback))) {
        return 0;
    }
    if (!g_register_tick(&OnCarrierTick, nullptr)) {
        Log(SDGO_LOG_ERROR, "failed to register multipull carrier tick");
        return 0;
    }

    char runBuf[64]{};
    const DWORD runLen = GetEnvironmentVariableA("SDGO_GAME_TEST_RUN", runBuf, sizeof(runBuf));
    g_observer_enabled = runLen > 0 && runLen < sizeof(runBuf);

    Log(SDGO_LOG_INFO, "ready: capsule 10-pull client active (activity/ordinary/coin dialogs)");
    return 1;
}
