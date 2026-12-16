#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "friend_unit_gift_protocol.h"

namespace sdgo::capsule_multipull {

// Authenticated lobby extension commands riding friend_unit_gift_server / client.
inline constexpr std::uint16_t kFirstCommand = 0x1040;
inline constexpr std::uint16_t kLastCommand = 0x1041;
inline constexpr std::uint16_t kCommandCapability = 0x1040;
inline constexpr std::uint16_t kCommandDraw = 0x1041;

inline constexpr std::uint8_t kSchemaVersion = 1;
inline constexpr std::size_t kMaxPullCount = 10;
inline constexpr std::size_t kMaxNameCodeUnits = 40;
inline constexpr std::uint32_t kVoucherItemCategory = 1070001u; // 0x1053B1 native GP voucher
inline constexpr std::uint32_t kUnknownBalance = 0xFFFFFFFFu;

enum class MachineKind : std::uint8_t {
    activity = 1,
    ordinary = 2,
    coin = 3,
};

enum class CurrencyType : std::uint8_t {
    gp = 0,
    coin = 2,
};

enum class DeliveryKind : std::uint8_t {
    dropbox = 1,
    hangar = 2,
    direct_gp = 3,
};

enum class MultipullResult : std::uint16_t {
    ok = 0,
    disabled = 1,
    invalid_request = 2,
    machine_unavailable = 3,
    price_mismatch = 4,
    currency_mismatch = 5,
    insufficient_gp = 6,
    insufficient_coin = 7,
    quota_exceeded = 8,
    pool_exhausted = 9,
    dropbox_full = 10,
    hangar_full = 11,
    db_error = 12,
    replayed_conflict = 13,
};

enum CapabilityMask : std::uint8_t {
    kCapabilityActivity = 1u << 0,
    kCapabilityOrdinary = 1u << 1,
    kCapabilityCoin = 1u << 2,
    kCapabilityCollection = 1u << 3,
};

enum ReplyFlags : std::uint8_t {
    kFlagCollection = 1u << 0,
    kFlagReplay = 1u << 1,
};

enum ItemFlags : std::uint8_t {
    kItemFlagHighRank = 1u << 0,
};

// A four-byte machine ID on the capability probe requests its current quota.
// The original eight-byte response stays compatible. Zero in the reserved
// field means no reported limit. Otherwise it is one plus the remaining draws.
constexpr std::uint16_t QuotaHint(std::uint32_t limit, std::uint32_t used) noexcept {
    if (!limit) return 0;
    const auto remaining = used >= limit ? 0 : limit - used;
    return static_cast<std::uint16_t>(remaining >= 65534 ? 65535 : remaining + 1);
}
constexpr bool AllowsCount(std::uint16_t hint, std::uint32_t count) noexcept {
    return !hint || hint > count;
}
constexpr std::uint16_t AfterDraw(std::uint16_t hint, std::uint32_t count) noexcept {
    return !hint ? 0 : (hint > count ? static_cast<std::uint16_t>(hint - count) : 1);
}

constexpr std::uint8_t AvailablePulls(std::uint32_t price, std::uint32_t balance,
                                      std::uint8_t maximum, std::uint16_t hint) noexcept {
    if (!price || balance == kUnknownBalance) return 0;
    auto count = balance / price;
    if (count > maximum) count = maximum;
    if (count > kMaxPullCount) count = static_cast<std::uint32_t>(kMaxPullCount);
    if (count > 0x7FFFFFFFu / price) count = 0x7FFFFFFFu / price;
    if (hint && count >= hint) count = hint - 1;
    return static_cast<std::uint8_t>(count);
}

struct CapabilityReply {
    std::uint8_t schema_version = kSchemaVersion;
    std::uint8_t enabled = 0;
    std::uint8_t max_pull_count = static_cast<std::uint8_t>(kMaxPullCount);
    std::uint8_t allowed_mask = 0;
    std::uint16_t max_dropbox_pending = 5000;
    std::uint16_t reserved = 0;
};

struct DrawRequest {
    std::uint8_t schema_version = kSchemaVersion;
    MachineKind machine_kind = MachineKind::activity;
    std::uint8_t count = static_cast<std::uint8_t>(kMaxPullCount);
    CurrencyType expected_currency = CurrencyType::gp;
    std::uint32_t machine_id = 0;
    std::uint32_t expected_unit_price = 0;
    std::array<std::uint8_t, 16> request_id{};
    std::array<std::uint8_t, 4> reserved{};
};

struct DrawItem {
    std::uint64_t serial = 0;
    std::uint32_t item_category = 0;
    std::uint32_t unit_number = 0;
    std::uint32_t amount = 0;
    std::uint8_t rank = 0;
    DeliveryKind delivery_kind = DeliveryKind::dropbox;
    std::uint8_t item_flags = 0;
    std::uint8_t name_code_units = 0;
    std::array<char16_t, kMaxNameCodeUnits> name{};
};

struct DrawReply {
    std::uint8_t schema_version = kSchemaVersion;
    std::uint8_t flags = 0;
    MultipullResult result_code = MultipullResult::ok;
    MachineKind machine_kind = MachineKind::activity;
    CurrencyType currency_type = CurrencyType::gp;
    std::uint8_t count = 0;
    std::uint8_t reserved = 0;
    std::uint32_t machine_id = 0;
    std::uint32_t total_cost = 0;
    std::uint32_t remaining_gp = kUnknownBalance;
    std::uint32_t remaining_coin = kUnknownBalance;
    std::uint32_t bonus_gp_granted = 0;
    std::array<std::uint8_t, 16> request_id{};
    std::array<DrawItem, kMaxPullCount> items{};
};

inline constexpr std::size_t kCapabilityReplyBytes = 8;
inline constexpr std::size_t kDrawRequestBytes = 32;
inline constexpr std::size_t kDrawReplyHeaderBytes = 44;
inline constexpr std::size_t kDrawItemBytes = 104;
inline constexpr std::size_t kMaxDrawReplyBytes =
    kDrawReplyHeaderBytes + kMaxPullCount * kDrawItemBytes;

static_assert(kMaxDrawReplyBytes == 1084u, "draw reply size matches protocol budget");
static_assert(kMaxDrawReplyBytes <= sdgo::friend_unit_gift::kMaximumExtensionPayloadBytes,
              "10-pull reply must fit in single authenticated extension carrier");

namespace wire {

using sdgo::friend_unit_gift::wire::Read16;
using sdgo::friend_unit_gift::wire::Read32;
using sdgo::friend_unit_gift::wire::Read64;
using sdgo::friend_unit_gift::wire::ValidUtf16;
using sdgo::friend_unit_gift::wire::Write16;
using sdgo::friend_unit_gift::wire::Write32;
using sdgo::friend_unit_gift::wire::Write64;

inline bool ValidMachineKind(MachineKind kind) noexcept {
    return kind == MachineKind::activity || kind == MachineKind::ordinary ||
           kind == MachineKind::coin;
}

inline bool ValidCurrencyType(CurrencyType currency) noexcept {
    return currency == CurrencyType::gp || currency == CurrencyType::coin;
}

inline bool ValidDeliveryKind(DeliveryKind kind) noexcept {
    return kind == DeliveryKind::dropbox || kind == DeliveryKind::hangar ||
           kind == DeliveryKind::direct_gp;
}

inline bool EmptyRequestId(const std::array<std::uint8_t, 16>& id) noexcept {
    std::uint8_t acc = 0;
    for (auto b : id) acc |= b;
    return acc == 0;
}

inline bool EncodeCapabilityReply(
    const CapabilityReply& reply,
    std::uint8_t* out,
    std::size_t capacity,
    std::uint32_t* written) noexcept {
    if (!out || !written || capacity < kCapabilityReplyBytes ||
        reply.schema_version != kSchemaVersion ||
        reply.max_pull_count == 0 || reply.max_pull_count > kMaxPullCount) {
        return false;
    }
    out[0] = reply.schema_version;
    out[1] = reply.enabled ? 1 : 0;
    out[2] = reply.max_pull_count;
    out[3] = reply.allowed_mask;
    Write16(out + 4, reply.max_dropbox_pending);
    Write16(out + 6, reply.reserved);
    *written = static_cast<std::uint32_t>(kCapabilityReplyBytes);
    return true;
}

inline bool DecodeCapabilityReply(
    const std::uint8_t* data,
    std::size_t bytes,
    CapabilityReply* out) noexcept {
    if (!data || !out || bytes != kCapabilityReplyBytes) return false;
    CapabilityReply value{};
    value.schema_version = data[0];
    value.enabled = data[1] ? 1 : 0;
    value.max_pull_count = data[2];
    value.allowed_mask = data[3];
    value.max_dropbox_pending = Read16(data + 4);
    value.reserved = Read16(data + 6);
    if (value.schema_version != kSchemaVersion || value.max_pull_count == 0 ||
        value.max_pull_count > kMaxPullCount) {
        return false;
    }
    *out = value;
    return true;
}

inline bool EncodeDrawRequest(
    const DrawRequest& req,
    std::uint8_t* out,
    std::size_t capacity,
    std::uint32_t* written) noexcept {
    if (!out || !written || capacity < kDrawRequestBytes ||
        req.schema_version != kSchemaVersion ||
        !ValidMachineKind(req.machine_kind) ||
        !ValidCurrencyType(req.expected_currency) ||
        req.count == 0 || req.count > kMaxPullCount ||
        req.machine_id == 0 || req.expected_unit_price == 0 ||
        EmptyRequestId(req.request_id)) {
        return false;
    }
    out[0] = req.schema_version;
    out[1] = static_cast<std::uint8_t>(req.machine_kind);
    out[2] = req.count;
    out[3] = static_cast<std::uint8_t>(req.expected_currency);
    Write32(out + 4, req.machine_id);
    Write32(out + 8, req.expected_unit_price);
    std::memcpy(out + 12, req.request_id.data(), 16);
    std::memcpy(out + 28, req.reserved.data(), 4);
    *written = static_cast<std::uint32_t>(kDrawRequestBytes);
    return true;
}

inline bool DecodeDrawRequest(
    const std::uint8_t* data,
    std::size_t bytes,
    DrawRequest* out) noexcept {
    if (!data || !out || bytes != kDrawRequestBytes) return false;
    DrawRequest req{};
    req.schema_version = data[0];
    req.machine_kind = static_cast<MachineKind>(data[1]);
    req.count = data[2];
    req.expected_currency = static_cast<CurrencyType>(data[3]);
    req.machine_id = Read32(data + 4);
    req.expected_unit_price = Read32(data + 8);
    std::memcpy(req.request_id.data(), data + 12, 16);
    std::memcpy(req.reserved.data(), data + 28, 4);
    if (req.schema_version != kSchemaVersion ||
        !ValidMachineKind(req.machine_kind) ||
        !ValidCurrencyType(req.expected_currency) ||
        req.count == 0 || req.count > kMaxPullCount ||
        req.machine_id == 0 || req.expected_unit_price == 0 ||
        EmptyRequestId(req.request_id)) {
        return false;
    }
    *out = req;
    return true;
}

inline bool EncodeDrawReply(
    const DrawReply& reply,
    std::uint8_t* out,
    std::size_t capacity,
    std::uint32_t* written) noexcept {
    if (!out || !written || reply.schema_version != kSchemaVersion ||
        !ValidMachineKind(reply.machine_kind) ||
        !ValidCurrencyType(reply.currency_type) ||
        reply.count > kMaxPullCount) {
        return false;
    }
    if (reply.result_code != MultipullResult::ok && reply.count != 0) return false;
    if (reply.result_code == MultipullResult::ok && reply.count == 0) return false;
    const std::size_t totalBytes =
        kDrawReplyHeaderBytes + static_cast<std::size_t>(reply.count) * kDrawItemBytes;
    if (capacity < totalBytes) return false;

    out[0] = reply.schema_version;
    out[1] = reply.flags;
    Write16(out + 2, static_cast<std::uint16_t>(reply.result_code));
    out[4] = static_cast<std::uint8_t>(reply.machine_kind);
    out[5] = static_cast<std::uint8_t>(reply.currency_type);
    out[6] = reply.count;
    out[7] = reply.reserved;
    Write32(out + 8, reply.machine_id);
    Write32(out + 12, reply.total_cost);
    Write32(out + 16, reply.remaining_gp);
    Write32(out + 20, reply.remaining_coin);
    Write32(out + 24, reply.bonus_gp_granted);
    std::memcpy(out + 28, reply.request_id.data(), 16);

    for (std::size_t i = 0; i < reply.count; ++i) {
        const auto& item = reply.items[i];
        if (!ValidDeliveryKind(item.delivery_kind) ||
            item.name_code_units > kMaxNameCodeUnits ||
            !ValidUtf16(item.name.data(), item.name_code_units)) {
            return false;
        }
        std::uint8_t* dst = out + kDrawReplyHeaderBytes + i * kDrawItemBytes;
        Write64(dst + 0, item.serial);
        Write32(dst + 8, item.item_category);
        Write32(dst + 12, item.unit_number);
        Write32(dst + 16, item.amount);
        dst[20] = item.rank;
        dst[21] = static_cast<std::uint8_t>(item.delivery_kind);
        dst[22] = item.item_flags;
        dst[23] = item.name_code_units;
        std::memset(dst + 24, 0, kMaxNameCodeUnits * sizeof(char16_t));
        for (std::size_t j = 0; j < item.name_code_units; ++j) {
            Write16(dst + 24 + j * 2, static_cast<std::uint16_t>(item.name[j]));
        }
    }

    *written = static_cast<std::uint32_t>(totalBytes);
    return true;
}

inline bool DecodeDrawReply(
    const std::uint8_t* data,
    std::size_t bytes,
    DrawReply* out) noexcept {
    if (!data || !out || bytes < kDrawReplyHeaderBytes) return false;
    DrawReply reply{};
    reply.schema_version = data[0];
    reply.flags = data[1];
    reply.result_code = static_cast<MultipullResult>(Read16(data + 2));
    reply.machine_kind = static_cast<MachineKind>(data[4]);
    reply.currency_type = static_cast<CurrencyType>(data[5]);
    reply.count = data[6];
    reply.reserved = data[7];
    reply.machine_id = Read32(data + 8);
    reply.total_cost = Read32(data + 12);
    reply.remaining_gp = Read32(data + 16);
    reply.remaining_coin = Read32(data + 20);
    reply.bonus_gp_granted = Read32(data + 24);
    std::memcpy(reply.request_id.data(), data + 28, 16);

    if (reply.schema_version != kSchemaVersion ||
        !ValidMachineKind(reply.machine_kind) ||
        !ValidCurrencyType(reply.currency_type) ||
        reply.count > kMaxPullCount) {
        return false;
    }
    if (reply.result_code != MultipullResult::ok && reply.count != 0) return false;
    if (reply.result_code == MultipullResult::ok && reply.count == 0) return false;
    const std::size_t expectedBytes =
        kDrawReplyHeaderBytes + static_cast<std::size_t>(reply.count) * kDrawItemBytes;
    if (bytes != expectedBytes) return false;

    for (std::size_t i = 0; i < reply.count; ++i) {
        const std::uint8_t* src = data + kDrawReplyHeaderBytes + i * kDrawItemBytes;
        auto& item = reply.items[i];
        item.serial = Read64(src + 0);
        item.item_category = Read32(src + 8);
        item.unit_number = Read32(src + 12);
        item.amount = Read32(src + 16);
        item.rank = src[20];
        item.delivery_kind = static_cast<DeliveryKind>(src[21]);
        item.item_flags = src[22];
        item.name_code_units = src[23];
        if (!ValidDeliveryKind(item.delivery_kind) ||
            item.name_code_units > kMaxNameCodeUnits) {
            return false;
        }
        for (std::size_t j = 0; j < item.name_code_units; ++j) {
            item.name[j] = static_cast<char16_t>(Read16(src + 24 + j * 2));
        }
        if (!ValidUtf16(item.name.data(), item.name_code_units)) return false;
    }
    *out = reply;
    return true;
}

} // namespace wire

// Pure layout calculation for placing BuyBtn, 10-Pull button, and CanceleBuyBtn
// cleanly inside f_buy_dlg without overlap.
struct ThreeButtonRow {
    int buy_x = 0;
    int buy_w = 0;
    int ten_x = 0;
    int ten_w = 0;
    int cancel_x = 0;
    int cancel_w = 0;
    int y = 0;
    int height = 0;
};

inline bool ComputeThreeButtonPlacement(
    int dialog_width,
    int buy_x,
    int buy_y,
    int buy_w,
    int buy_h,
    int cancel_x,
    int cancel_w,
    ThreeButtonRow* out) noexcept {
    if (!out || dialog_width < 180 || buy_w < 40 || cancel_w < 40 || buy_h < 16) {
        return false;
    }
    // Always derive the row from the native dialog. Reopening or switching
    // currency can reuse controls which have already been resized.
    if (buy_x < 0 || cancel_x < 0 || buy_y < 0 || dialog_width > 4096) return false;
    const int margin = dialog_width >= 340 ? 30 : 14;
    const int gap = 8;
    const int cell = (dialog_width - 2 * margin - 2 * gap) / 3;
    if (cell < 40) return false;
    out->buy_x = (dialog_width - 3 * cell - 2 * gap) / 2;
    out->buy_w = cell;
    out->ten_x = out->buy_x + cell + gap;
    out->ten_w = cell;
    out->cancel_x = out->ten_x + cell + gap;
    out->cancel_w = cell;
    out->y = buy_y;
    out->height = buy_h;
    return true;
}

// Compute 10-pull price display safely without overflow.
inline bool ComputeMultipullTotals(
    std::uint32_t unit_price,
    std::uint32_t pull_count,
    std::uint32_t wallet_balance,
    std::uint32_t* total_cost,
    bool* sufficient,
    std::uint32_t* remainder) noexcept {
    if (!total_cost || !sufficient || !remainder || unit_price == 0 ||
        pull_count == 0 || pull_count > kMaxPullCount) {
        return false;
    }
    const std::uint64_t total =
        static_cast<std::uint64_t>(unit_price) * static_cast<std::uint64_t>(pull_count);
    if (total > 0x7FFFFFFFull) return false;
    *total_cost = static_cast<std::uint32_t>(total);
    if (wallet_balance >= *total_cost) {
        *sufficient = true;
        *remainder = wallet_balance - *total_cost;
    } else {
        *sufficient = false;
        *remainder = 0;
    }
    return true;
}

// GameTest observer snapshot ABI (populated only when SDGO_GAME_TEST_RUN is set).
inline constexpr std::uint32_t kMultipullObserverVersion = 1;

struct SdgoCapsuleMultipullSnapshotV1 {
    std::uint32_t size = sizeof(SdgoCapsuleMultipullSnapshotV1);
    std::uint32_t version = kMultipullObserverVersion;
    std::uint8_t capability_ready = 0;
    std::uint8_t server_enabled = 0;
    std::uint8_t allowed_mask = 0;
    std::uint8_t busy = 0;
    std::uint8_t dialog_attached = 0;
    std::uint8_t dialog_kind = 0;
    std::uint8_t armed = 0;
    std::uint8_t results_visible = 0;
    std::uint32_t dialog_machine_id = 0;
    std::uint32_t dialog_unit_price = 0;
    std::uint8_t dialog_currency = 0;
    std::uint8_t draw_completed = 0;
    std::uint16_t last_result_code = 0;
    std::uint32_t last_draw_machine_id = 0;
    std::uint32_t last_total_cost = 0;
    std::uint32_t last_remaining_gp = kUnknownBalance;
    std::uint32_t last_remaining_coin = kUnknownBalance;
    std::uint32_t last_bonus_gp = 0;
    std::uint8_t last_count = 0;
    std::uint8_t last_flags = 0;
    std::uint16_t draw_sequence = 0;
};

using ClientGetSnapshotFn = int(__cdecl*)(SdgoCapsuleMultipullSnapshotV1* out);
using ClientTriggerDrawFn = int(__cdecl*)(
    std::uint8_t machine_kind,
    std::uint32_t machine_id,
    std::uint8_t currency_type,
    std::uint32_t unit_price,
    std::uint8_t count);

#define SDGO_CAPSULE_MULTIPULL_GET_SNAPSHOT_EXPORT \
    "SdgoCapsuleMultipullClientGetSnapshotV1"
#define SDGO_CAPSULE_MULTIPULL_TRIGGER_DRAW_EXPORT \
    "SdgoCapsuleMultipullClientTriggerDrawV1"

} // namespace sdgo::capsule_multipull
