#include <array>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdint>
#include <string>

#include "sdgo/pilot_equipment_protocol.h"
#include "../mods/pilot_equipment_client/pilot_ui_logic.h"

namespace {

using namespace sdgo::pilot_equipment;
using namespace sdgo::pilot_equipment::wire;
using namespace sdgo::pilot_equipment::client;

void TestListStateRoundTrip() {
    ListStateRequest req{};
    req.page = 2;
    req.target_unit_uid = 9876543210ULL;

    std::array<std::uint8_t, 64> buf{};
    std::uint32_t written = 0;
    assert(EncodeListStateRequest(req, buf.data(), static_cast<std::uint32_t>(buf.size()), &written));
    assert(written == kListStateRequestBytes);

    ListStateRequest decoded{};
    assert(DecodeListStateRequest(buf.data(), written, &decoded));
    assert(decoded.page == 2);
    assert(decoded.target_unit_uid == 9876543210ULL);

    ListStateRequest badVersion = req;
    badVersion.schema_version = 2;
    assert(!EncodeListStateRequest(badVersion, buf.data(), static_cast<std::uint32_t>(buf.size()), &written));

    buf[1] = 1; // reserved != 0
    assert(!DecodeListStateRequest(buf.data(), kListStateRequestBytes, &decoded));
    assert(!DecodeListStateRequest(buf.data(), kListStateRequestBytes - 1, &decoded));

    ListStateReply rep{};
    rep.enabled = 1;
    rep.page = 1;
    rep.total_pages = 2;
    rep.total_owned = 7;
    rep.current_unit_pilot_id = 101;
    rep.entry_count = kMaxEntriesPerPage;
    for (std::size_t i = 0; i < kMaxEntriesPerPage; ++i) {
        auto& e = rep.entries[i];
        e.pilot_id = static_cast<std::uint32_t>(100 + i);
        e.native_skill_id = static_cast<std::uint32_t>(5000 + i);
        e.assigned_unit_uid = i == 1 ? 9876543210ULL : 0ULL;
        e.cutin_style = static_cast<std::uint8_t>(i);
        e.name_code_units = static_cast<std::uint8_t>(kMaxNameCodeUnits);
        e.voice_code_units = static_cast<std::uint8_t>(kMaxAssetPathCodeUnits);
        e.cutin_code_units = static_cast<std::uint8_t>(kMaxAssetPathCodeUnits);
        e.name.fill(u'P');
        e.voice_path.fill(u'v');
        e.voice_path[kMaxAssetPathCodeUnits - 4] = u'.';
        e.voice_path[kMaxAssetPathCodeUnits - 3] = u'w';
        e.voice_path[kMaxAssetPathCodeUnits - 2] = u'a';
        e.voice_path[kMaxAssetPathCodeUnits - 1] = u'v';
        e.cutin_path.fill(u'c');
        e.cutin_path[kMaxAssetPathCodeUnits - 4] = u'.';
        e.cutin_path[kMaxAssetPathCodeUnits - 3] = u't';
        e.cutin_path[kMaxAssetPathCodeUnits - 2] = u'x';
        e.cutin_path[kMaxAssetPathCodeUnits - 1] = u'r';
    }

    std::array<std::uint8_t, kMaxListStateReplyBytes> repBuf{};
    std::uint32_t repBytes = 0;
    assert(EncodeListStateReply(rep, repBuf.data(), static_cast<std::uint32_t>(repBuf.size()), &repBytes));
    assert(repBytes == kMaxListStateReplyBytes);
    assert(repBytes <= sdgo::friend_unit_gift::kMaximumExtensionPayloadBytes);

    ListStateReply decodedRep{};
    assert(DecodeListStateReply(repBuf.data(), repBytes, &decodedRep));
    assert(decodedRep.entry_count == kMaxEntriesPerPage);
    assert(decodedRep.current_unit_pilot_id == 101);
    assert(decodedRep.entries[1].assigned_unit_uid == 9876543210ULL);
    assert(decodedRep.entries[5].pilot_id == 105);

    // Reject trailing byte corruption
    assert(!DecodeListStateReply(repBuf.data(), repBytes - 1, &decodedRep));
}

void TestEquipAndUnequipRoundTrip() {
    EquipRequest eq{};
    eq.request_id = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    eq.unit_uid = 123456789012ULL;
    eq.pilot_id = 42;

    std::array<std::uint8_t, 64> buf{};
    std::uint32_t n = 0;
    assert(EncodeEquipRequest(eq, buf.data(), static_cast<std::uint32_t>(buf.size()), &n));
    assert(n == kEquipRequestBytes);

    EquipRequest decEq{};
    assert(DecodeEquipRequest(buf.data(), n, &decEq));
    assert(decEq.unit_uid == 123456789012ULL);
    assert(decEq.pilot_id == 42);

    EquipRequest zeroId = eq;
    zeroId.request_id.fill(0);
    assert(!EncodeEquipRequest(zeroId, buf.data(), static_cast<std::uint32_t>(buf.size()), &n));

    EquipReply eqRep{};
    eqRep.action = ActionResult::ok;
    eqRep.replayed = 1;
    eqRep.pilot_id = 42;
    eqRep.native_skill_id = 5100;
    eqRep.unit_uid = 123456789012ULL;
    eqRep.moved_from_unit_uid = 9999ULL;
    assert(EncodeEquipReply(eqRep, buf.data(), static_cast<std::uint32_t>(buf.size()), &n));
    assert(n == kEquipReplyBytes);
    EquipReply decEqRep{};
    assert(DecodeEquipReply(buf.data(), n, &decEqRep));
    assert(decEqRep.replayed == 1);
    assert(decEqRep.moved_from_unit_uid == 9999ULL);

    UnequipRequest uq{};
    uq.request_id = {9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 1, 2, 3, 4, 5, 6};
    uq.unit_uid = 123456789012ULL;
    assert(EncodeUnequipRequest(uq, buf.data(), static_cast<std::uint32_t>(buf.size()), &n));
    assert(n == kUnequipRequestBytes);
    UnequipRequest decUq{};
    assert(DecodeUnequipRequest(buf.data(), n, &decUq));
    assert(decUq.unit_uid == 123456789012ULL);

    UnequipReply uqRep{};
    uqRep.action = ActionResult::ok;
    uqRep.previous_pilot_id = 42;
    uqRep.unit_uid = 123456789012ULL;
    assert(EncodeUnequipReply(uqRep, buf.data(), static_cast<std::uint32_t>(buf.size()), &n));
    assert(n == kUnequipReplyBytes);
    UnequipReply decUqRep{};
    assert(DecodeUnequipReply(buf.data(), n, &decUqRep));
    assert(decUqRep.previous_pilot_id == 42);
}

void TestUiLogic() {
    SkillRisingEdgeTracker tracker;
    int doc1 = 0, doc2 = 0, skillA = 0, skillB = 0;

    // Non-local or wrong slot never triggers
    assert(!tracker.Observe(&doc1, &skillA, &skillA, 10, false, true));
    assert(!tracker.Observe(&doc1, &skillB, &skillA, 10, true, true));

    // Initial spawn at active=0 arms tracker without firing
    assert(!tracker.Observe(&doc1, &skillA, &skillA, 10, true, false));
    // Rising edge 0 -> 1 triggers once
    assert(tracker.Observe(&doc1, &skillA, &skillA, 10, true, true));
    // Staying active 1 -> 1 does not re-trigger
    assert(!tracker.Observe(&doc1, &skillA, &skillA, 10, true, true));
    // Healing / respawn drops active back to 0, re-arming edge detector
    assert(!tracker.Observe(&doc1, &skillA, &skillA, 10, true, false));
    assert(tracker.Observe(&doc1, &skillA, &skillA, 10, true, true));

    // Switching to an already-active unit/document does not spuriously replay
    assert(!tracker.Observe(&doc2, &skillA, &skillA, 10, true, true));

    CutinBannerState banner;
    banner.Trigger(1000, 1, 5100, 0, L"txrs\\cutin.txr");
    auto f0 = banner.Evaluate(1110);
    assert(f0.active && f0.slide_progress > 0.5f && f0.alpha > 0.5f);
    auto f1 = banner.Evaluate(1500);
    assert(f1.active && f1.slide_progress == 1.0f && f1.alpha == 1.0f);
    auto f2 = banner.Evaluate(3150);
    assert(f2.active && f2.alpha < 0.6f && f2.alpha > 0.4f);
    auto f3 = banner.Evaluate(3350);
    assert(!f3.active && !banner.active());

    // Asset path traversal & extension hardening checks
    auto setU16 = [](auto& arr, std::u16string_view s) -> std::uint8_t {
        arr.fill(0);
        for (std::size_t i = 0; i < s.size() && i < arr.size(); ++i) arr[i] = s[i];
        return static_cast<std::uint8_t>(s.size());
    };
    PilotEntry pe{};
    pe.pilot_id = 1;
    pe.native_skill_id = 70001;
    pe.name_code_units = setU16(pe.name, u"Amuro");
    pe.voice_code_units = setU16(pe.voice_path, u"sound\\amuro.WAV");
    pe.cutin_code_units = setU16(pe.cutin_path, u"txrs\\amuro.txr");
    assert(ValidPilotEntry(pe));

    pe.voice_code_units = setU16(pe.voice_path, u"..\\evil.wav");
    assert(!ValidPilotEntry(pe));
    pe.voice_code_units = setU16(pe.voice_path, u"C:\\evil.wav");
    assert(!ValidPilotEntry(pe));
    pe.voice_code_units = setU16(pe.voice_path, u"\\\\host\\a.wav");
    assert(!ValidPilotEntry(pe));
    pe.voice_code_units = setU16(pe.voice_path, u"sound\\bad.dll");
    assert(!ValidPilotEntry(pe));
    pe.voice_code_units = setU16(pe.voice_path, u"sound\\ok.wav");
    pe.cutin_code_units = setU16(pe.cutin_path, u"txrs\\bad.exe");
    assert(!ValidPilotEntry(pe));
    pe.voice_code_units = 0;
    pe.cutin_code_units = 0;
    assert(ValidPilotEntry(pe));
}

} // namespace

int main() {
    TestListStateRoundTrip();
    TestEquipAndUnequipRoundTrip();
    TestUiLogic();
    return 0;
}
