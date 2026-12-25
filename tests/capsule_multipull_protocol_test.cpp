#include <array>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "sdgo/capsule_multipull_protocol.h"
#include "../mods/capsule_multipull_client/multipull_ui.h"
#include "../mods/capsule_multipull_client/repeat_draw.h"

namespace {

using namespace sdgo::capsule_multipull;

std::array<std::uint8_t, 16> SampleReqId(std::uint8_t seed) {
    std::array<std::uint8_t, 16> id{};
    for (std::size_t i = 0; i < id.size(); ++i) {
        id[i] = static_cast<std::uint8_t>(seed + i + 1);
    }
    return id;
}

void TestCapabilityRoundtrip() {
    CapabilityReply in{};
    in.enabled = 1;
    in.max_pull_count = 10;
    in.allowed_mask = kCapabilityActivity | kCapabilityOrdinary | kCapabilityCoin | kCapabilityCollection;
    in.max_dropbox_pending = 5000;

    std::uint8_t buf[32]{};
    std::uint32_t written = 0;
    assert(wire::EncodeCapabilityReply(in, buf, sizeof(buf), &written));
    assert(written == kCapabilityReplyBytes);

    CapabilityReply out{};
    assert(wire::DecodeCapabilityReply(buf, written, &out));
    assert(out.enabled == 1);
    assert(out.max_pull_count == 10);
    assert(out.allowed_mask == in.allowed_mask);
    assert(out.max_dropbox_pending == 5000);

    // Reject truncated or corrupt versions.
    assert(!wire::DecodeCapabilityReply(buf, written - 1, &out));
    buf[0] = 99;
    assert(!wire::DecodeCapabilityReply(buf, written, &out));
}

void TestDrawRequestRoundtripAndValidation() {
    DrawRequest req{};
    req.machine_kind = MachineKind::activity;
    req.count = 10;
    req.expected_currency = CurrencyType::coin;
    req.machine_id = 9301;
    req.expected_unit_price = 99;
    req.request_id = SampleReqId(0x20);

    std::uint8_t buf[64]{};
    std::uint32_t written = 0;
    assert(wire::EncodeDrawRequest(req, buf, sizeof(buf), &written));
    assert(written == kDrawRequestBytes);

    DrawRequest decoded{};
    assert(wire::DecodeDrawRequest(buf, written, &decoded));
    assert(decoded.machine_kind == MachineKind::activity);
    assert(decoded.count == 10);
    assert(decoded.expected_currency == CurrencyType::coin);
    assert(decoded.machine_id == 9301);
    assert(decoded.expected_unit_price == 99);
    assert(decoded.request_id == req.request_id);

    // Reject count == 0, count > 10, empty request_id, unknown machine kind.
    DrawRequest bad = req;
    bad.count = 0;
    assert(!wire::EncodeDrawRequest(bad, buf, sizeof(buf), &written));
    bad.count = 11;
    assert(!wire::EncodeDrawRequest(bad, buf, sizeof(buf), &written));
    bad = req;
    bad.request_id.fill(0);
    assert(!wire::EncodeDrawRequest(bad, buf, sizeof(buf), &written));

    buf[2] = 11;
    assert(!wire::DecodeDrawRequest(buf, kDrawRequestBytes, &decoded));
    buf[2] = 10;
    buf[1] = 99;
    assert(!wire::DecodeDrawRequest(buf, kDrawRequestBytes, &decoded));
}

void TestTenItemDrawReplyAndVoucher() {
    DrawReply reply{};
    reply.flags = kFlagCollection;
    reply.result_code = MultipullResult::ok;
    reply.machine_kind = MachineKind::activity;
    reply.currency_type = CurrencyType::gp;
    reply.count = 10;
    reply.machine_id = 990001;
    reply.total_cost = 1000000;
    reply.remaining_gp = 2500000;
    reply.remaining_coin = 42;
    reply.bonus_gp_granted = 30000;
    reply.request_id = SampleReqId(0x55);

    const char16_t* names[2] = {u"自由高达", u"G币礼券"};
    for (std::size_t i = 0; i < 10; ++i) {
        auto& item = reply.items[i];
        item.serial = 2147483648ULL + i;
        if (i == 9) {
            item.item_category = kVoucherItemCategory;
            item.unit_number = 0;
            item.amount = 30000;
            item.rank = 0;
            item.delivery_kind = DeliveryKind::direct_gp;
            item.serial = 0;
            const char16_t* n = names[1];
            item.name_code_units = static_cast<std::uint8_t>(std::char_traits<char16_t>::length(n));
            std::memcpy(item.name.data(), n, item.name_code_units * sizeof(char16_t));
        } else {
            item.item_category = 1100000u + static_cast<std::uint32_t>(i);
            item.unit_number = 24000u + static_cast<std::uint32_t>(i);
            item.amount = 1;
            item.rank = (i == 0) ? 4 : 3;
            item.delivery_kind = DeliveryKind::dropbox;
            item.item_flags = kItemFlagHighRank;
            const char16_t* n = names[0];
            item.name_code_units = static_cast<std::uint8_t>(std::char_traits<char16_t>::length(n));
            std::memcpy(item.name.data(), n, item.name_code_units * sizeof(char16_t));
        }
    }

    std::vector<std::uint8_t> buf(kMaxDrawReplyBytes);
    std::uint32_t written = 0;
    assert(wire::EncodeDrawReply(reply, buf.data(), buf.size(), &written));
    assert(written == kMaxDrawReplyBytes);
    assert(written <= sdgo::friend_unit_gift::kMaximumExtensionPayloadBytes);

    DrawReply decoded{};
    assert(wire::DecodeDrawReply(buf.data(), written, &decoded));
    assert(decoded.count == 10);
    assert(decoded.flags == kFlagCollection);
    assert(decoded.total_cost == 1000000);
    assert(decoded.remaining_gp == 2500000);
    assert(decoded.remaining_coin == 42);
    assert(decoded.bonus_gp_granted == 30000);
    assert(decoded.items[0].serial == 2147483648ULL);
    assert(decoded.items[0].rank == 4);
    assert(decoded.items[9].delivery_kind == DeliveryKind::direct_gp);
    assert(decoded.items[9].item_category == kVoucherItemCategory);
    assert(decoded.items[9].amount == 30000);

    // Truncated buffer rejected.
    assert(!wire::DecodeDrawReply(buf.data(), written - 2, &decoded));

    // Error reply has count == 0.
    DrawReply err{};
    err.result_code = MultipullResult::insufficient_gp;
    err.machine_kind = MachineKind::ordinary;
    err.currency_type = CurrencyType::gp;
    err.count = 0;
    err.machine_id = 101;
    err.request_id = SampleReqId(0x99);
    assert(wire::EncodeDrawReply(err, buf.data(), buf.size(), &written));
    assert(written == kDrawReplyHeaderBytes);
    assert(wire::DecodeDrawReply(buf.data(), written, &decoded));
    assert(decoded.result_code == MultipullResult::insufficient_gp);
    assert(decoded.count == 0);
}

void TestUiLayoutAndPriceMath() {
    for (unsigned left = 0; left <= 15; ++left) {
        for (unsigned affordable = 0; affordable <= 12; ++affordable) {
            const auto count = AvailablePulls(1600, 1600 * affordable + 1599, 10, QuotaHint(15, 15-left));
            assert(count == std::min(10u, std::min(left, affordable)));
        }
    }
    assert(AvailablePulls(2, 7, 10, 0) == 3);
    assert(AvailablePulls(2, 20, 10, 0) == 10);
    assert(AvailablePulls(2, 19, 10, 0) == 9);
    assert(AvailablePulls(2, 20, 3, 0) == 3);
    assert(AvailablePulls(2, kUnknownBalance, 10, 0) == 0);
    assert(AvailablePulls(0, 20, 10, 0) == 0);
    assert(AllowsCount(QuotaHint(15, 5), 10));
    assert(!AllowsCount(QuotaHint(15, 6), 10));
    assert(!AllowsCount(QuotaHint(15, 15), 10));
    assert(!AllowsCount(QuotaHint(15, 20), 10));
    assert(AllowsCount(QuotaHint(0, 20), 10));
    assert(!AllowsCount(AfterDraw(QuotaHint(15, 0), 10), 10));
    assert(AllowsCount(AfterDraw(QuotaHint(25, 5), 10), 10));
    ThreeButtonRow row{};
    assert(ComputeThreeButtonPlacement(260, 20, 180, 90, 26, 150, 90, &row));
    assert(row.buy_w >= 40 && row.ten_w >= 40 && row.cancel_w >= 40);
    assert(row.ten_x >= row.buy_x + row.buy_w);
    assert(row.cancel_x >= row.ten_x + row.ten_w);
    assert(row.cancel_x + row.cancel_w <= 260);

    // Tight dialog fallback still keeps non-overlapping buttons >= 40px.
    assert(ComputeThreeButtonPlacement(220, 10, 170, 80, 24, 130, 80, &row));
    assert(row.ten_x >= row.buy_x + row.buy_w);
    assert(row.cancel_x >= row.ten_x + row.ten_w);
    assert(row.cancel_x + row.cancel_w <= 220);

    assert(!client::UseCompactButton(row, 100, 31));
    assert(ComputeThreeButtonPlacement(410, 70, 215, 160, 31, 245, 100, &row));
    assert(client::UseCompactButton(row, 100, 31));
    assert(row.buy_w == 133 && row.ten_w == 100 && row.cancel_w == 100);
    assert(row.ten_x - (row.buy_x + row.buy_w) == 8);
    assert(row.cancel_x - (row.ten_x + row.ten_w) == 8);
    assert(client::ButtonFrameExtent(row.ten_w, 100, 100) == 100);
    assert(client::ButtonFrameExtent(row.ten_w, 100, 108) == 108);
    assert(client::ButtonFrameExtent(row.height, 31, 39) == 39);
    assert(client::ButtonFrameExtent(row.buy_w, 160, 168) == row.buy_w + 8);
    assert(client::ButtonFrameExtent(111, 160, 160) == 111);
    assert(client::ButtonFrameExtent(100, 0, 100) == 0);
    assert(client::ButtonFrameExtent(INT32_MAX, 1, 2) == 0);

    // Reject impossibly narrow dialog.
    assert(!ComputeThreeButtonPlacement(140, 10, 170, 50, 24, 80, 50, &row));

    std::uint32_t total = 0;
    std::uint32_t rem = 0;
    bool sufficient = false;
    assert(ComputeMultipullTotals(100000, 10, 1500000, &total, &sufficient, &rem));
    assert(total == 1000000 && sufficient && rem == 500000);

    assert(ComputeMultipullTotals(1200, 10, 11999, &total, &sufficient, &rem));
    assert(total == 12000 && !sufficient && rem == 0);

    assert(ComputeMultipullTotals(1200, 10, 12000, &total, &sufficient, &rem));
    assert(sufficient && rem == 0);
    // Overflow guard.
    assert(!ComputeMultipullTotals(300000000u, 10, 0x7FFFFFFFu, &total, &sufficient, &rem));

    // Repeat button state must honor can_repeat=false across show and busy cycles.
    {
        using client::RepeatDraw;
        RepeatDraw repeat;
        std::uint8_t count = 0;
        assert(repeat.Poll(true, 0, &count) == RepeatDraw::Step::wait);  // nothing without a click
        assert(!repeat.Click(0, 0));
        assert(repeat.Click(10, 100));
        assert(!repeat.Click(10, 110));                                    // impatient clicks add nothing
        assert(repeat.Poll(false, 200, &count) == RepeatDraw::Step::wait);
        assert(repeat.Poll(true, 300, &count) == RepeatDraw::Step::send && count == 10);
        assert(repeat.Poll(true, 301, &count) == RepeatDraw::Step::wait);  // exactly one request
        assert(repeat.Click(3, 400));
        repeat.Cancel();                                                   // Close withdraws the click
        assert(repeat.Poll(true, 500, &count) == RepeatDraw::Step::wait);
        assert(repeat.Click(4, 1000));
        assert(repeat.Poll(false, 1000 + RepeatDraw::kPatience, &count) == RepeatDraw::Step::expired);
        assert(!repeat.Waiting() && repeat.Poll(true, 1000000, &count) == RepeatDraw::Step::wait);
    }
    const auto repHidden = client::ComputeRepeatButtonControlState(true, false, false);
    assert(!repHidden.visible && !repHidden.enabled);
    const auto repUnbusy = client::ComputeRepeatButtonControlState(true, false, true);
    assert(!repUnbusy.visible && !repUnbusy.enabled);
    const auto repBusyAllowed = client::ComputeRepeatButtonControlState(true, true, true);
    assert(repBusyAllowed.visible && !repBusyAllowed.enabled);
    const auto repReadyAllowed = client::ComputeRepeatButtonControlState(true, true, false);
    assert(repReadyAllowed.visible && repReadyAllowed.enabled);
    const auto repPanelClosed = client::ComputeRepeatButtonControlState(false, true, false);
    assert(!repPanelClosed.visible && !repPanelClosed.enabled);
}

} // namespace

int main() {
    TestCapabilityRoundtrip();
    TestDrawRequestRoundtripAndValidation();
    TestTenItemDrawReplyAndVoucher();
    TestUiLayoutAndPriceMath();
    return 0;
}
