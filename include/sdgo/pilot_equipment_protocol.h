#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "friend_unit_gift_protocol.h"

namespace sdgo::pilot_equipment {

// Authenticated lobby extension commands riding friend_unit_gift_server / client.
inline constexpr std::uint16_t kFirstCommand = 0x1050;
inline constexpr std::uint16_t kLastCommand = 0x1052;
inline constexpr std::uint16_t kCommandListState = 0x1050;
inline constexpr std::uint16_t kCommandEquip = 0x1051;
inline constexpr std::uint16_t kCommandUnequip = 0x1052;

inline constexpr std::uint8_t kSchemaVersion = 1;
inline constexpr std::size_t kMaxEntriesPerPage = 6;
inline constexpr std::size_t kMaxNameCodeUnits = 24;
inline constexpr std::size_t kMaxAssetPathCodeUnits = 48;

enum class ActionResult : std::uint8_t {
    ok = 0,
    disabled = 1,
    invalid_request = 2,
    not_owned = 3,
    unit_unavailable = 4,
    pilot_unavailable = 5,
    not_assigned = 6,
    replayed_conflict = 7,
    db_error = 8,
};

struct PilotEntry {
    std::uint32_t pilot_id = 0;
    std::uint32_t native_skill_id = 0;
    std::uint64_t assigned_unit_uid = 0;
    std::uint8_t cutin_style = 0;
    std::uint8_t name_code_units = 0;
    std::uint8_t voice_code_units = 0;
    std::uint8_t cutin_code_units = 0;
    std::array<char16_t, kMaxNameCodeUnits> name{};
    std::array<char16_t, kMaxAssetPathCodeUnits> voice_path{};
    std::array<char16_t, kMaxAssetPathCodeUnits> cutin_path{};
};

struct ListStateRequest {
    std::uint8_t schema_version = kSchemaVersion;
    std::uint8_t reserved = 0;
    std::uint16_t page = 1;
    std::uint64_t target_unit_uid = 0;
};

struct ListStateReply {
    std::uint8_t schema_version = kSchemaVersion;
    std::uint8_t enabled = 0;
    std::uint16_t page = 1;
    std::uint16_t total_pages = 1;
    std::uint16_t total_owned = 0;
    std::uint32_t current_unit_pilot_id = 0;
    std::uint8_t entry_count = 0;
    std::uint8_t reserved = 0;
    std::array<PilotEntry, kMaxEntriesPerPage> entries{};
};

struct EquipRequest {
    std::uint8_t schema_version = kSchemaVersion;
    std::array<std::uint8_t, 3> reserved{};
    std::array<std::uint8_t, 16> request_id{};
    std::uint64_t unit_uid = 0;
    std::uint32_t pilot_id = 0;
};

struct EquipReply {
    std::uint8_t schema_version = kSchemaVersion;
    ActionResult action = ActionResult::ok;
    std::uint8_t replayed = 0;
    std::uint8_t reserved = 0;
    std::uint32_t pilot_id = 0;
    std::uint32_t native_skill_id = 0;
    std::uint64_t unit_uid = 0;
    std::uint64_t moved_from_unit_uid = 0;
};

struct UnequipRequest {
    std::uint8_t schema_version = kSchemaVersion;
    std::array<std::uint8_t, 3> reserved{};
    std::array<std::uint8_t, 16> request_id{};
    std::uint64_t unit_uid = 0;
};

struct UnequipReply {
    std::uint8_t schema_version = kSchemaVersion;
    ActionResult action = ActionResult::ok;
    std::uint8_t replayed = 0;
    std::uint8_t reserved = 0;
    std::uint32_t previous_pilot_id = 0;
    std::uint64_t unit_uid = 0;
};

inline constexpr std::size_t kListStateRequestBytes = 12;
inline constexpr std::size_t kListStateHeaderBytes = 14;
inline constexpr std::size_t kPilotEntryHeaderBytes = 20;
inline constexpr std::size_t kMaxPilotEntryBytes =
    kPilotEntryHeaderBytes +
    (kMaxNameCodeUnits + kMaxAssetPathCodeUnits * 2) * 2;
inline constexpr std::size_t kMaxListStateReplyBytes =
    kListStateHeaderBytes + kMaxEntriesPerPage * kMaxPilotEntryBytes;
inline constexpr std::size_t kEquipRequestBytes = 32;
inline constexpr std::size_t kEquipReplyBytes = 28;
inline constexpr std::size_t kUnequipRequestBytes = 28;
inline constexpr std::size_t kUnequipReplyBytes = 16;

static_assert(kMaxListStateReplyBytes <=
                  sdgo::friend_unit_gift::kMaximumExtensionPayloadBytes,
              "max list-state reply exceeds extension carrier payload");
static_assert(kEquipRequestBytes <=
                  sdgo::friend_unit_gift::kMaximumExtensionPayloadBytes,
              "equip request exceeds carrier");
static_assert(kUnequipRequestBytes <=
                  sdgo::friend_unit_gift::kMaximumExtensionPayloadBytes,
              "unequip request exceeds carrier");

namespace wire {

using sdgo::friend_unit_gift::wire::Read16;
using sdgo::friend_unit_gift::wire::Read32;
using sdgo::friend_unit_gift::wire::Read64;
using sdgo::friend_unit_gift::wire::ReadUtf16;
using sdgo::friend_unit_gift::wire::ValidUtf16;
using sdgo::friend_unit_gift::wire::Write16;
using sdgo::friend_unit_gift::wire::Write32;
using sdgo::friend_unit_gift::wire::Write64;
using sdgo::friend_unit_gift::wire::WriteUtf16;

inline bool EmptyRequestId(const std::array<std::uint8_t, 16>& id) noexcept {
    for (std::uint8_t b : id) {
        if (b != 0) return false;
    }
    return true;
}

inline bool ValidAction(ActionResult action) noexcept {
    return static_cast<std::uint8_t>(action) <=
           static_cast<std::uint8_t>(ActionResult::db_error);
}

inline bool ValidSafeAssetPath(const char16_t* data,
                                std::size_t len,
                                const char16_t* requiredExt) noexcept {
    if (len == 0) return true;
    if (!data || len > kMaxAssetPathCodeUnits) return false;
    for (std::size_t i = 0; i < len; ++i) {
        const char16_t ch = data[i];
        if (ch < 0x0020u || ch > 0x007Eu || ch == u':') return false;
        if (i == 0 && (ch == u'/' || ch == u'\\')) return false;
        if (ch == u'.' && i + 1 < len && data[i + 1] == u'.') return false;
    }
    if (data[0] == u' ' || data[len - 1] == u' ') return false;
    if (!requiredExt) return true;
    std::size_t extLen = 0;
    while (requiredExt[extLen] != 0) ++extLen;
    if (len <= extLen) return false;
    for (std::size_t i = 0; i < extLen; ++i) {
        char16_t a = data[len - extLen + i];
        char16_t b = requiredExt[i];
        if (a >= u'A' && a <= u'Z') a = static_cast<char16_t>(a - u'A' + u'a');
        if (b >= u'A' && b <= u'Z') b = static_cast<char16_t>(b - u'A' + u'a');
        if (a != b) return false;
    }
    return true;
}

inline bool ValidPilotEntry(const PilotEntry& e) noexcept {
    return e.pilot_id > 0 && e.native_skill_id > 0 &&
           e.name_code_units <= kMaxNameCodeUnits &&
           e.voice_code_units <= kMaxAssetPathCodeUnits &&
           e.cutin_code_units <= kMaxAssetPathCodeUnits &&
           ValidUtf16(e.name.data(), e.name_code_units) &&
           ValidSafeAssetPath(e.voice_path.data(), e.voice_code_units, u".wav") &&
           ValidSafeAssetPath(e.cutin_path.data(), e.cutin_code_units, u".txr");
}

inline bool EncodeListStateRequest(const ListStateRequest& req,
                                   std::uint8_t* out,
                                   std::uint32_t cap,
                                   std::uint32_t* written) noexcept {
    if (!out || !written || cap < kListStateRequestBytes ||
        req.schema_version != kSchemaVersion || req.reserved != 0 ||
        req.page == 0) {
        return false;
    }
    out[0] = req.schema_version;
    out[1] = 0;
    Write16(out + 2, req.page);
    Write64(out + 4, req.target_unit_uid);
    *written = static_cast<std::uint32_t>(kListStateRequestBytes);
    return true;
}

inline bool DecodeListStateRequest(const std::uint8_t* in,
                                   std::uint32_t len,
                                   ListStateRequest* out) noexcept {
    if (!in || !out || len != kListStateRequestBytes) return false;
    ListStateRequest v{};
    v.schema_version = in[0];
    v.reserved = in[1];
    v.page = Read16(in + 2);
    v.target_unit_uid = Read64(in + 4);
    if (v.schema_version != kSchemaVersion || v.reserved != 0 || v.page == 0) {
        return false;
    }
    *out = v;
    return true;
}

inline bool EncodeListStateReply(const ListStateReply& reply,
                                 std::uint8_t* out,
                                 std::uint32_t cap,
                                 std::uint32_t* written) noexcept {
    if (!out || !written || cap < kListStateHeaderBytes ||
        reply.schema_version != kSchemaVersion || reply.reserved != 0 ||
        reply.enabled > 1 || reply.page == 0 || reply.total_pages == 0 ||
        reply.entry_count > kMaxEntriesPerPage) {
        return false;
    }
    out[0] = reply.schema_version;
    out[1] = reply.enabled;
    Write16(out + 2, reply.page);
    Write16(out + 4, reply.total_pages);
    Write16(out + 6, reply.total_owned);
    Write32(out + 8, reply.current_unit_pilot_id);
    out[12] = reply.entry_count;
    out[13] = 0;
    std::size_t pos = kListStateHeaderBytes;
    for (std::size_t i = 0; i < reply.entry_count; ++i) {
        const auto& e = reply.entries[i];
        if (!ValidPilotEntry(e)) return false;
        const std::size_t entryBytes =
            kPilotEntryHeaderBytes +
            static_cast<std::size_t>(e.name_code_units + e.voice_code_units +
                                     e.cutin_code_units) *
                2u;
        if (pos + entryBytes > cap ||
            pos + entryBytes >
                sdgo::friend_unit_gift::kMaximumExtensionPayloadBytes) {
            return false;
        }
        Write32(out + pos, e.pilot_id);
        Write32(out + pos + 4, e.native_skill_id);
        Write64(out + pos + 8, e.assigned_unit_uid);
        out[pos + 16] = e.cutin_style;
        out[pos + 17] = e.name_code_units;
        out[pos + 18] = e.voice_code_units;
        out[pos + 19] = e.cutin_code_units;
        std::size_t sPos = pos + kPilotEntryHeaderBytes;
        WriteUtf16(out + sPos, e.name.data(), e.name_code_units);
        sPos += static_cast<std::size_t>(e.name_code_units) * 2u;
        WriteUtf16(out + sPos, e.voice_path.data(), e.voice_code_units);
        sPos += static_cast<std::size_t>(e.voice_code_units) * 2u;
        WriteUtf16(out + sPos, e.cutin_path.data(), e.cutin_code_units);
        pos += entryBytes;
    }
    *written = static_cast<std::uint32_t>(pos);
    return true;
}

inline bool DecodeListStateReply(const std::uint8_t* in,
                                 std::uint32_t len,
                                 ListStateReply* out) noexcept {
    if (!in || !out || len < kListStateHeaderBytes ||
        len > sdgo::friend_unit_gift::kMaximumExtensionPayloadBytes) {
        return false;
    }
    ListStateReply v{};
    v.schema_version = in[0];
    v.enabled = in[1];
    v.page = Read16(in + 2);
    v.total_pages = Read16(in + 4);
    v.total_owned = Read16(in + 6);
    v.current_unit_pilot_id = Read32(in + 8);
    v.entry_count = in[12];
    v.reserved = in[13];
    if (v.schema_version != kSchemaVersion || v.reserved != 0 ||
        v.enabled > 1 || v.page == 0 || v.total_pages == 0 ||
        v.entry_count > kMaxEntriesPerPage) {
        return false;
    }
    std::size_t pos = kListStateHeaderBytes;
    for (std::size_t i = 0; i < v.entry_count; ++i) {
        if (pos + kPilotEntryHeaderBytes > len) return false;
        auto& e = v.entries[i];
        e.pilot_id = Read32(in + pos);
        e.native_skill_id = Read32(in + pos + 4);
        e.assigned_unit_uid = Read64(in + pos + 8);
        e.cutin_style = in[pos + 16];
        e.name_code_units = in[pos + 17];
        e.voice_code_units = in[pos + 18];
        e.cutin_code_units = in[pos + 19];
        if (e.name_code_units > kMaxNameCodeUnits ||
            e.voice_code_units > kMaxAssetPathCodeUnits ||
            e.cutin_code_units > kMaxAssetPathCodeUnits) {
            return false;
        }
        const std::size_t strBytes =
            static_cast<std::size_t>(e.name_code_units + e.voice_code_units +
                                     e.cutin_code_units) *
            2u;
        if (pos + kPilotEntryHeaderBytes + strBytes > len) return false;
        std::size_t sPos = pos + kPilotEntryHeaderBytes;
        ReadUtf16(in + sPos, e.name.data(), e.name_code_units);
        sPos += static_cast<std::size_t>(e.name_code_units) * 2u;
        ReadUtf16(in + sPos, e.voice_path.data(), e.voice_code_units);
        sPos += static_cast<std::size_t>(e.voice_code_units) * 2u;
        ReadUtf16(in + sPos, e.cutin_path.data(), e.cutin_code_units);
        if (!ValidPilotEntry(e)) return false;
        pos += kPilotEntryHeaderBytes + strBytes;
    }
    if (pos != len) return false;
    *out = v;
    return true;
}

inline bool EncodeEquipRequest(const EquipRequest& req,
                               std::uint8_t* out,
                               std::uint32_t cap,
                               std::uint32_t* written) noexcept {
    if (!out || !written || cap < kEquipRequestBytes ||
        req.schema_version != kSchemaVersion ||
        req.reserved != std::array<std::uint8_t, 3>{} ||
        EmptyRequestId(req.request_id) || req.unit_uid == 0 ||
        req.pilot_id == 0) {
        return false;
    }
    out[0] = req.schema_version;
    out[1] = 0;
    out[2] = 0;
    out[3] = 0;
    std::memcpy(out + 4, req.request_id.data(), 16);
    Write64(out + 20, req.unit_uid);
    Write32(out + 28, req.pilot_id);
    *written = static_cast<std::uint32_t>(kEquipRequestBytes);
    return true;
}

inline bool DecodeEquipRequest(const std::uint8_t* in,
                               std::uint32_t len,
                               EquipRequest* out) noexcept {
    if (!in || !out || len != kEquipRequestBytes) return false;
    EquipRequest v{};
    v.schema_version = in[0];
    std::memcpy(v.reserved.data(), in + 1, 3);
    std::memcpy(v.request_id.data(), in + 4, 16);
    v.unit_uid = Read64(in + 20);
    v.pilot_id = Read32(in + 28);
    if (v.schema_version != kSchemaVersion ||
        v.reserved != std::array<std::uint8_t, 3>{} ||
        EmptyRequestId(v.request_id) || v.unit_uid == 0 || v.pilot_id == 0) {
        return false;
    }
    *out = v;
    return true;
}

inline bool EncodeEquipReply(const EquipReply& reply,
                             std::uint8_t* out,
                             std::uint32_t cap,
                             std::uint32_t* written) noexcept {
    if (!out || !written || cap < kEquipReplyBytes ||
        reply.schema_version != kSchemaVersion || !ValidAction(reply.action) ||
        reply.replayed > 1 || reply.reserved != 0) {
        return false;
    }
    out[0] = reply.schema_version;
    out[1] = static_cast<std::uint8_t>(reply.action);
    out[2] = reply.replayed;
    out[3] = 0;
    Write32(out + 4, reply.pilot_id);
    Write32(out + 8, reply.native_skill_id);
    Write64(out + 12, reply.unit_uid);
    Write64(out + 20, reply.moved_from_unit_uid);
    *written = static_cast<std::uint32_t>(kEquipReplyBytes);
    return true;
}

inline bool DecodeEquipReply(const std::uint8_t* in,
                             std::uint32_t len,
                             EquipReply* out) noexcept {
    if (!in || !out || len != kEquipReplyBytes) return false;
    EquipReply v{};
    v.schema_version = in[0];
    v.action = static_cast<ActionResult>(in[1]);
    v.replayed = in[2];
    v.reserved = in[3];
    v.pilot_id = Read32(in + 4);
    v.native_skill_id = Read32(in + 8);
    v.unit_uid = Read64(in + 12);
    v.moved_from_unit_uid = Read64(in + 20);
    if (v.schema_version != kSchemaVersion || !ValidAction(v.action) ||
        v.replayed > 1 || v.reserved != 0) {
        return false;
    }
    *out = v;
    return true;
}

inline bool EncodeUnequipRequest(const UnequipRequest& req,
                                 std::uint8_t* out,
                                 std::uint32_t cap,
                                 std::uint32_t* written) noexcept {
    if (!out || !written || cap < kUnequipRequestBytes ||
        req.schema_version != kSchemaVersion ||
        req.reserved != std::array<std::uint8_t, 3>{} ||
        EmptyRequestId(req.request_id) || req.unit_uid == 0) {
        return false;
    }
    out[0] = req.schema_version;
    out[1] = 0;
    out[2] = 0;
    out[3] = 0;
    std::memcpy(out + 4, req.request_id.data(), 16);
    Write64(out + 20, req.unit_uid);
    *written = static_cast<std::uint32_t>(kUnequipRequestBytes);
    return true;
}

inline bool DecodeUnequipRequest(const std::uint8_t* in,
                                 std::uint32_t len,
                                 UnequipRequest* out) noexcept {
    if (!in || !out || len != kUnequipRequestBytes) return false;
    UnequipRequest v{};
    v.schema_version = in[0];
    std::memcpy(v.reserved.data(), in + 1, 3);
    std::memcpy(v.request_id.data(), in + 4, 16);
    v.unit_uid = Read64(in + 20);
    if (v.schema_version != kSchemaVersion ||
        v.reserved != std::array<std::uint8_t, 3>{} ||
        EmptyRequestId(v.request_id) || v.unit_uid == 0) {
        return false;
    }
    *out = v;
    return true;
}

inline bool EncodeUnequipReply(const UnequipReply& reply,
                               std::uint8_t* out,
                               std::uint32_t cap,
                               std::uint32_t* written) noexcept {
    if (!out || !written || cap < kUnequipReplyBytes ||
        reply.schema_version != kSchemaVersion || !ValidAction(reply.action) ||
        reply.replayed > 1 || reply.reserved != 0) {
        return false;
    }
    out[0] = reply.schema_version;
    out[1] = static_cast<std::uint8_t>(reply.action);
    out[2] = reply.replayed;
    out[3] = 0;
    Write32(out + 4, reply.previous_pilot_id);
    Write64(out + 8, reply.unit_uid);
    *written = static_cast<std::uint32_t>(kUnequipReplyBytes);
    return true;
}

inline bool DecodeUnequipReply(const std::uint8_t* in,
                               std::uint32_t len,
                               UnequipReply* out) noexcept {
    if (!in || !out || len != kUnequipReplyBytes) return false;
    UnequipReply v{};
    v.schema_version = in[0];
    v.action = static_cast<ActionResult>(in[1]);
    v.replayed = in[2];
    v.reserved = in[3];
    v.previous_pilot_id = Read32(in + 4);
    v.unit_uid = Read64(in + 8);
    if (v.schema_version != kSchemaVersion || !ValidAction(v.action) ||
        v.replayed > 1 || v.reserved != 0) {
        return false;
    }
    *out = v;
    return true;
}

} // namespace wire
} // namespace sdgo::pilot_equipment
