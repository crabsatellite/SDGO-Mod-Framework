#include "multipull_ui.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwchar>

namespace sdgo::capsule_multipull::client {
namespace {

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

NativeWString View(std::wstring_view value) noexcept {
    NativeWString s{};
    s.length = static_cast<std::uint32_t>(value.size());
    if (value.size() < 8) {
        if (!value.empty()) {
            std::memcpy(s.data.small, value.data(), value.size() * sizeof(wchar_t));
        }
        s.data.small[value.size()] = L'\0';
        s.capacity = 7;
    } else {
        s.data.pointer = value.data();
        s.capacity = s.length;
    }
    return s;
}

bool ChildOf(void* child, void* dialog) noexcept {
    return child && dialog && Read<void*>(child, 0x15C) == dialog;
}

bool HasThreeSkins(void* btn) noexcept {
    auto** first = Read<std::uint8_t**>(btn, 0x1A4);
    auto** last = Read<std::uint8_t**>(btn, 0x1A8);
    if (!first || !last ||
        reinterpret_cast<std::uintptr_t>(last) < reinterpret_cast<std::uintptr_t>(first) ||
        reinterpret_cast<std::uintptr_t>(last) - reinterpret_cast<std::uintptr_t>(first) !=
            3 * sizeof(void*)) {
        return false;
    }
    for (std::size_t i = 0; i < 3; ++i) {
        if (!first[i]) return false;
    }
    return true;
}

bool MoveControlHorizontal(void* control, int x, int width) noexcept {
    if (!control || width < 24) return false;
    const float sy = Read<float>(control, 0x14C);
    const int sh = Read<int>(control, 0x158);
    if (!std::isfinite(sy) || sh <= 0) return false;
    Write<float>(control, 0x148, static_cast<float>(x));
    Write<int>(control, 0x154, width);
    RECT rect{};
    rect.left = x;
    rect.top = static_cast<LONG>(sy);
    rect.right = x + width;
    rect.bottom = static_cast<LONG>(sy) + sh;
    Write<RECT>(control, 0x138, rect);
    auto** texts = Read<std::uint8_t**>(control, 0x190);
    auto** textsEnd = Read<std::uint8_t**>(control, 0x194);
    if (texts && textsEnd && texts < textsEnd && *texts) {
        Write<int>(*texts, 0x50, std::max(1, width - 4));
    }
    return true;
}

template <class T>
bool BindSym(const SdgoApi* api, SdgoMod* mod, T& out, const char* name) noexcept {
    out = reinterpret_cast<T>(api->Symbol(mod, name));
    return out != nullptr;
}

bool CopySkinsFromButton(const UiBindings& ui, void* target, void* source,
                         bool single_normal_skin_only) noexcept {
    if (!target || !source || !ui.add_skin || !ui.add_empty_skin) return false;
    auto** first = Read<std::uint8_t**>(source, 0x1A4);
    auto** last = Read<std::uint8_t**>(source, 0x1A8);
    if (!first || !last ||
        reinterpret_cast<std::uintptr_t>(last) < reinterpret_cast<std::uintptr_t>(first)) {
        return false;
    }
    const std::size_t count = static_cast<std::size_t>(last - first);
    if (count < 1 || count > 16) return false;
    if (single_normal_skin_only) {
        if (!first[0] || !Read<void*>(first[0])) return false;
        ui.add_skin(target, reinterpret_cast<const NativeWString*>(first[0] + 4),
                    Read<std::uint8_t>(first[0], 0x44),
                    Read<std::uint32_t>(first[0], 0x3C),
                    Read<std::uint32_t>(first[0], 0x40));
        return true;
    }
    if (count < 3) return false;
    for (std::size_t i = 0; i < 3; ++i) {
        if (!first[i]) return false;
        if (!Read<void*>(first[i])) {
            ui.add_empty_skin(target);
        } else {
            ui.add_skin(target, reinterpret_cast<const NativeWString*>(first[i] + 4),
                        Read<std::uint8_t>(first[i], 0x44),
                        Read<std::uint32_t>(first[i], 0x3C),
                        Read<std::uint32_t>(first[i], 0x40));
        }
    }
    return HasThreeSkins(target);
}

const wchar_t* RankTag(std::uint8_t rank, DeliveryKind delivery) noexcept {
    if (delivery == DeliveryKind::direct_gp) return L"[GP]";
    switch (rank) {
    case 4: return L"[S]";
    case 3: return L"[A]";
    case 2: return L"[B]";
    case 1: return L"[C]";
    default: return L"[道具]";
    }
}

void* FindBuySkinSourceOnMachineRoot(const UiBindings& ui, void* root) noexcept {
    for (const wchar_t* name : {L"CapsuleDropBtn", L"CapsuleLeftBtn", L"CapsuleRightBtn",
                                L"BuyBtn", L"ChangeBtn", L"CanceleBtn"}) {
        if (auto* ctrl = ui.FindNamed(root, name, 4)) {
            auto** first = Read<std::uint8_t**>(ctrl, 0x1A4);
            auto** last = Read<std::uint8_t**>(ctrl, 0x1A8);
            if (first && last &&
                reinterpret_cast<std::uintptr_t>(last) >=
                    reinterpret_cast<std::uintptr_t>(first) + 3 * sizeof(void*) &&
                first[0] && Read<void*>(first[0])) {
                return ctrl;
            }
        }
    }
    return nullptr;
}

bool ReadGridUnitName(const UiBindings& ui, std::uint32_t unit_number, wchar_t out[51]) noexcept {
    if (!unit_number || !ui.grid_data || !ui.grid_find) return false;
    __try {
        const std::uint8_t* row = nullptr;
        void* grid = ui.grid_data();
        if (!grid || !ui.grid_find(grid, &row, static_cast<int>(unit_number), 2, 1) ||
            !row || Read<std::uint32_t>(row) != unit_number) {
            return false;
        }
        std::size_t len = 0;
        for (; len < 50; ++len) {
            const wchar_t ch = static_cast<wchar_t>(Read<std::uint16_t>(row, 0xCD + 2 * len));
            out[len] = ch;
            if (!ch) break;
        }
        out[50] = L'\0';
        return len > 0 && out[0] != L'\0';
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

bool UiBindings::Bind(const SdgoApi* api, SdgoMod* mod) noexcept {
    if (!api || !mod || !api->Symbol) return false;
    return BindSym(api, mod, add_button, "friend_unit_gift.ui_add_button") &&
           BindSym(api, mod, find_control, "friend_unit_gift.ui_find_control") &&
           BindSym(api, mod, text_item, "friend_unit_gift.ui_text_item") &&
           BindSym(api, mod, add_skin, "friend_unit_gift.ui_add_skin") &&
           BindSym(api, mod, add_empty_skin, "friend_unit_gift.ui_add_empty_skin") &&
           BindSym(api, mod, button_vtable, "friend_unit_gift.ui_button_vtable") &&
           BindSym(api, mod, static_vtable, "friend_unit_gift.ui_static_vtable") &&
           BindSym(api, mod, static_caption, "friend_unit_gift.ui_static_caption") &&
           BindSym(api, mod, service_manager, "flow.service_managed_pointer") &&
           BindSym(api, mod, service_find, "flow.service_find_by_name") &&
           BindSym(api, mod, wstring_ctor, "flow.native_wstring_ctor") &&
           BindSym(api, mod, wstring_dtor, "flow.native_wstring_dtor") &&
           BindSym(api, mod, activity_dialog_vtable, "flow.capsule_activity_dialog_vtable") &&
           BindSym(api, mod, ordinary_dialog_vtable, "flow.onboarding_buying_vtable") &&
           BindSym(api, mod, machine_vtable, "flow.capsule_machine_vtable") &&
           BindSym(api, mod, grid_data, "grid.data") &&
           BindSym(api, mod, grid_find, "grid.find");
}

void* UiBindings::FindNamed(void* container, const wchar_t* name, int kind) const noexcept {
    if (!container || !name || !find_control) return nullptr;
    __try {
        const auto key = View(name);
        return find_control(container, &key, kind);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* UiBindings::FindChildDialog(void* dialog, const wchar_t* name) const noexcept {
    if (!dialog || !name) return nullptr;
    using FindChildFn = void*(__thiscall*)(void*, const void*);
    __try {
        auto* vt = Read<void**>(dialog);
        if (!vt) return nullptr;
        auto fn = reinterpret_cast<FindChildFn>(vt[0x5C / sizeof(void*)]);
        if (!fn) return nullptr;
        const auto key = View(name);
        return fn(dialog, &key);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* UiBindings::ResolveService(const wchar_t* name, void* expected_vtable) const noexcept {
    if (!name || !expected_vtable || !service_manager || !*service_manager ||
        !service_find || !wstring_ctor || !wstring_dtor) {
        return nullptr;
    }
    alignas(4) std::uint8_t desc[4 + 28]{};
    Write<std::uint32_t>(desc, 0, 1);
    bool constructed = false;
    void* service = nullptr;
    __try {
        constructed = wstring_ctor(desc + 4, name) != nullptr;
        if (constructed) service = service_find(*service_manager, desc);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        service = nullptr;
    }
    if (constructed) {
        __try {
            wstring_dtor(desc + 4);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    if (!service) return nullptr;
    __try {
        return Read<void*>(service) == expected_vtable ? service : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* UiBindings::CreateClonedButton(
    void* container,
    const wchar_t* name,
    int x,
    int y,
    int width,
    int height,
    void* skin_source,
    std::wstring_view caption) const noexcept {
    if (!container || !name || !skin_source || !add_button || !find_control ||
        !text_item || width <= 0 || height <= 0) {
        return nullptr;
    }
    __try {
        if (auto* existing = FindNamed(container, name, 4)) {
            if (Read<void*>(existing) == button_vtable &&
                ChildOf(existing, container) &&
                HasThreeSkins(existing)) {
                MoveControlHorizontal(existing, x, width);
                SetControlText(existing, caption);
                return existing;
            }
            return nullptr;
        }
        const auto key = View(name);
        add_button(container, &key, x, y, width, height, 0);
        auto* btn = find_control(container, &key, 4);
        if (!btn || Read<void*>(btn) != button_vtable || !ChildOf(btn, container)) {
            return nullptr;
        }
        Write<std::uint8_t>(btn, 0x162, 0);
        Write<std::uint8_t>(btn, 0x167, 0);
        Write<std::uint8_t>(btn, 0x168, 0);
        if (!CopySkinsFromButton(*this, btn, skin_source, false)) return nullptr;
        SetControlText(btn, caption);
        return btn;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* UiBindings::CreatePanelControl(
    void* container,
    const wchar_t* name,
    int x,
    int y,
    int width,
    int height,
    void* single_skin_source,
    std::uint32_t text_color,
    int align,
    std::wstring_view caption) const noexcept {
    if (!container || !name || !add_button || !find_control || !text_item ||
        width <= 0 || height <= 0) {
        return nullptr;
    }
    __try {
        auto* ctrl = FindNamed(container, name, 4);
        if (!ctrl) {
            const auto key = View(name);
            add_button(container, &key, x, y, width, height, 0);
            ctrl = find_control(container, &key, 4);
            if (!ctrl || Read<void*>(ctrl) != button_vtable || !ChildOf(ctrl, container)) {
                return nullptr;
            }
            Write<std::uint8_t>(ctrl, 0x162, 0);
            Write<std::uint8_t>(ctrl, 0x167, 0);
            Write<std::uint8_t>(ctrl, 0x168, 0);
            if (single_skin_source) {
                CopySkinsFromButton(*this, ctrl, single_skin_source, true);
            }
        }
        SetControlText(ctrl, caption, text_color, align);
        return ctrl;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void UiBindings::SetControlText(
    void* control,
    std::wstring_view value,
    std::uint32_t default_color,
    int align) const noexcept {
    if (!control || !text_item) return;
    __try {
        if (static_vtable && static_caption && Read<void*>(control) == static_vtable) {
            const auto cap = View(value);
            static_caption(control, &cap);
            return;
        }
        std::uint32_t color = default_color;
        std::uint32_t shadow = 0xFF000000u;
        std::uint32_t font = 1;
        auto** first = Read<std::uint8_t**>(control, 0x190);
        auto** last = Read<std::uint8_t**>(control, 0x194);
        const auto begin = reinterpret_cast<std::uintptr_t>(first);
        const auto end = reinterpret_cast<std::uintptr_t>(last);
        const std::size_t layers =
            first && last && end >= begin && end - begin <= 64 * sizeof(void*) &&
            (end - begin) % sizeof(void*) == 0
                ? (end - begin) / sizeof(void*)
                : 0;
        if (layers && *first) {
            color = Read<std::uint32_t>(*first, 0x58);
            shadow = Read<std::uint32_t>(*first, 0x5C);
            font = Read<std::uint32_t>(*first, 0x6C);
        }
        const auto empty = View(L"");
        for (std::size_t i = 1; i < layers; ++i) {
            text_item(control, static_cast<int>(i), &empty, 0, 0, 1, 12,
                      color, shadow, 0, font, align);
        }
        const auto native = View(value);
        text_item(control, 0, &native, 4, 2,
                  std::max(1, Read<int>(control, 0x154) - 8),
                  std::max(12, Read<int>(control, 0x158) - 4),
                  color, shadow, 0, font, align);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void UiBindings::SetControlState(void* control, bool visible, bool enabled) const noexcept {
    if (!control) return;
    __try {
        Write<std::uint8_t>(control, 0x162, visible ? 1 : 0);
        Write<std::uint8_t>(control, 0x167, enabled ? 1 : 0);
        if (!enabled && Read<void*>(control) == button_vtable) {
            Write<std::uint16_t>(control, 0x21C, 0);
            Write<std::uint8_t>(control, 0x164, 0);
            Write<std::uint32_t>(control, 0x18C, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

std::wstring UiBindings::ResolveDisplayName(
    std::uint32_t unit_number,
    const char16_t* fallback_utf16,
    std::uint8_t fallback_len) const {
    wchar_t gridBuf[51]{};
    if (ReadGridUnitName(*this, unit_number, gridBuf)) {
        return std::wstring(gridBuf);
    }
    if (fallback_utf16 && fallback_len) {
        std::wstring fallback;
        fallback.reserve(fallback_len);
        for (std::size_t i = 0; i < fallback_len && i < kMaxNameCodeUnits; ++i) {
            const wchar_t ch = static_cast<wchar_t>(fallback_utf16[i]);
            if (!ch) break;
            fallback.push_back(ch);
        }
        if (!fallback.empty()) return fallback;
    }
    if (unit_number) return L"机体 #" + std::to_wstring(unit_number);
    return L"未知奖励";
}

bool BuyDialogUi::Attach(
    const UiBindings& ui,
    void* dialog,
    bool is_activity_dialog,
    bool feature_allowed,
    const ActiveDialogTarget& target) {
    Detach();
    if (!dialog || !target.valid) return false;
    __try {
        void* vtable = Read<void*>(dialog);
        void* expectedVt = is_activity_dialog ? ui.activity_dialog_vtable : ui.ordinary_dialog_vtable;
        if (vtable != expectedVt) return false;
        void* root = ui.FindChildDialog(dialog, L"f_buy_dlg");
        if (!root) return false;
        void* buy = ui.FindNamed(root, L"BuyBtn", 4);
        void* cancel = ui.FindNamed(root, L"CanceleBuyBtn", 4);
        if (!cancel) cancel = ui.FindNamed(root, L"CanceleBtn", 4);
        if (!buy || !cancel || Read<void*>(buy) != ui.button_vtable ||
            Read<void*>(cancel) != ui.button_vtable ||
            !ChildOf(buy, root) || !ChildOf(cancel, root)) {
            return false;
        }
        const int dw = Read<int>(root, 0x154);
        const int bx = static_cast<int>(Read<float>(buy, 0x148));
        const int by = static_cast<int>(Read<float>(buy, 0x14C));
        const int bw = Read<int>(buy, 0x154);
        const int bh = Read<int>(buy, 0x158);
        const int cx = static_cast<int>(Read<float>(cancel, 0x148));
        const int cw = Read<int>(cancel, 0x154);
        ThreeButtonRow row{};
        if (!ComputeThreeButtonPlacement(dw, bx, by, bw, bh, cx, cw, &row)) {
            return false;
        }
        MoveControlHorizontal(buy, row.buy_x, row.buy_w);
        MoveControlHorizontal(cancel, row.cancel_x, row.cancel_w);
        void* tenBtn = ui.CreateClonedButton(
            root, L"ModCapsuleTenBtn", row.ten_x, row.y, row.ten_w, row.height,
            buy, L"十连抽取");
        if (!tenBtn) return false;

        ui_ = &ui;
        dialog_ = dialog;
        dialog_vtable_ = vtable;
        root_ = root;
        buy_btn_ = buy;
        cancel_btn_ = cancel;
        ten_btn_ = tenBtn;
        wealth_static_ = ui.FindNamed(root, L"WealthStatic", 3);
        cost_static_ = ui.FindNamed(root, L"CostStitic", 3);
        remainder_static_ = ui.FindNamed(root, L"RemainderStatic", 3);
        is_activity_ = is_activity_dialog;
        allowed_ = feature_allowed;
        target_ = target;

        UpdateAvailable(feature_allowed);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Detach();
        return false;
    }
}

void BuyDialogUi::Detach() noexcept {
    ui_ = nullptr;
    dialog_ = nullptr;
    dialog_vtable_ = nullptr;
    root_ = nullptr;
    buy_btn_ = nullptr;
    cancel_btn_ = nullptr;
    ten_btn_ = nullptr;
    wealth_static_ = nullptr;
    cost_static_ = nullptr;
    remainder_static_ = nullptr;
    is_activity_ = false;
    allowed_ = false;
    target_ = {};
}

bool BuyDialogUi::SameDialog(void* dialog) const noexcept {
    return dialog_ && dialog_ == dialog;
}

bool BuyDialogUi::ValidLive() const noexcept {
    if (!ui_ || !dialog_ || !ten_btn_) return false;
    __try {
        return Read<void*>(dialog_) == dialog_vtable_ &&
               ui_->FindChildDialog(dialog_, L"f_buy_dlg") == root_ &&
               Read<std::uint8_t>(root_, 0x162) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void BuyDialogUi::UpdateAvailable(bool allowed) noexcept {
    allowed_ = allowed;
    if (!ui_ || !ten_btn_) return;
    ui_->SetControlState(ten_btn_, allowed && target_.valid, allowed && target_.valid);
}

void BuyDialogUi::ApplyArmedPreview(
    std::uint32_t pull_count,
    std::uint32_t wallet_balance,
    bool armed,
    bool busy) noexcept {
    if (!ui_ || !ten_btn_) return;
    if (busy) {
        ui_->SetControlText(ten_btn_, L"抽取中...");
        ui_->SetControlState(ten_btn_, true, false);
        if (buy_btn_) ui_->SetControlState(buy_btn_, true, false);
        return;
    }
    if (buy_btn_) ui_->SetControlState(buy_btn_, true, true);
    if (!allowed_ || !target_.valid) {
        ui_->SetControlState(ten_btn_, false, false);
        return;
    }
    if (wealth_static_) {
        ui_->SetControlText(wealth_static_, std::to_wstring(wallet_balance), 0xFFFFFFFFu, 3);
    }
    if (!armed) {
        ui_->SetControlText(ten_btn_, L"十连抽取");
        ui_->SetControlState(ten_btn_, true, true);
        if (cost_static_) {
            ui_->SetControlText(cost_static_, std::to_wstring(target_.unit_price), 0xFFFFFFFFu, 3);
        }
        if (remainder_static_) {
            if (wallet_balance >= target_.unit_price) {
                ui_->SetControlText(
                    remainder_static_,
                    std::to_wstring(wallet_balance - target_.unit_price),
                    0xFFFFFFFFu, 3);
                ui_->SetControlState(remainder_static_, true, true);
            } else {
                ui_->SetControlState(remainder_static_, false, false);
            }
        }
        return;
    }
    std::uint32_t totalCost = 0;
    std::uint32_t remainder = 0;
    bool sufficient = false;
    if (!ComputeMultipullTotals(target_.unit_price, pull_count, wallet_balance,
                                &totalCost, &sufficient, &remainder)) {
        return;
    }
    ui_->SetControlText(ten_btn_, sufficient ? L"确认十连" : L"余额不足");
    ui_->SetControlState(ten_btn_, true, true);
    if (cost_static_) {
        ui_->SetControlText(cost_static_, std::to_wstring(totalCost), 0xFFFFFFFFu, 3);
    }
    if (remainder_static_) {
        if (sufficient) {
            ui_->SetControlText(remainder_static_, std::to_wstring(remainder), 0xFFFFFFFFu, 3);
            ui_->SetControlState(remainder_static_, true, true);
        } else {
            ui_->SetControlState(remainder_static_, false, false);
        }
    }
}

void BuyDialogUi::ShowErrorBanner(std::wstring_view message) noexcept {
    if (!ui_) return;
    if (remainder_static_) {
        ui_->SetControlText(remainder_static_, message, 0xFFFF6E6Eu, 3);
        ui_->SetControlState(remainder_static_, true, true);
    }
    if (ten_btn_) {
        ui_->SetControlText(ten_btn_, L"十连抽取");
        ui_->SetControlState(ten_btn_, allowed_, allowed_);
    }
    if (buy_btn_) ui_->SetControlState(buy_btn_, true, true);
}

bool ResultsPanelUi::AttachOnMachine(const UiBindings& ui, void* machine_service) {
    if (!machine_service) return false;
    __try {
        void* root = Read<void*>(machine_service, 0x60);
        if (!root) return false;
        if (service_ == machine_service && root_ == root && panel_) return true;
        Detach();
        void* skinSrc = FindBuySkinSourceOnMachineRoot(ui, root);
        if (!skinSrc) return false;
        const int rw = std::max(640, Read<int>(root, 0x154));
        const int rh = std::max(480, Read<int>(root, 0x158));
        const int pw = 540;
        const int ph = 390;
        const int px = (rw - pw) / 2;
        const int py = std::max(40, (rh - ph) / 2);

        void* panel = ui.CreatePanelControl(
            root, L"ModTenResPanel", px, py, pw, ph, skinSrc, 0xFFFFFFFFu, 0, L"");
        void* title = ui.CreatePanelControl(
            root, L"ModTenResTitle", px + 18, py + 12, pw - 36, 26, nullptr, 0xFFFFE270u, 2, L"");
        void* summary = ui.CreatePanelControl(
            root, L"ModTenResSummary", px + 18, py + 40, pw - 36, 22, nullptr, 0xFFB8E2FFu, 2, L"");
        void* status = ui.CreatePanelControl(
            root, L"ModTenResStatus", px + 18, py + 64, pw - 36, 20, nullptr, 0xFFFF8C8Cu, 2, L"");
        if (!panel || !title || !summary || !status) return false;

        std::array<void*, kMaxPullCount> rows{};
        for (std::size_t i = 0; i < kMaxPullCount; ++i) {
            wchar_t rowName[32]{};
            swprintf(rowName, 32, L"ModTenResRow%u", static_cast<unsigned>(i));
            rows[i] = ui.CreatePanelControl(
                root, rowName, px + 26, py + 90 + static_cast<int>(i) * 24,
                pw - 52, 22, nullptr, 0xFFEDEFF2u, 0, L"");
            if (!rows[i]) return false;
        }
        void* again = ui.CreateClonedButton(
            root, L"ModTenResAgainBtn", px + 140, py + ph - 44, 120, 28, skinSrc, L"再来十连");
        void* close = ui.CreateClonedButton(
            root, L"ModTenResCloseBtn", px + 280, py + ph - 44, 120, 28, skinSrc, L"关闭");
        if (!again || !close) return false;

        ui_ = &ui;
        service_ = machine_service;
        root_ = root;
        panel_ = panel;
        title_ = title;
        summary_ = summary;
        status_ = status;
        rows_ = rows;
        again_btn_ = again;
        close_btn_ = close;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Detach();
        return false;
    }
}

bool ResultsPanelUi::Show(const UiBindings& ui, const DrawReply& reply, bool can_repeat) {
    void* service = ui.ResolveService(L"roommgr", ui.machine_vtable);
    if (!AttachOnMachine(ui, service)) return false;

    const bool isCollection = (reply.flags & kFlagCollection) != 0;
    const bool isReplay = (reply.flags & kFlagReplay) != 0;
    std::wstring title = isCollection ? L"收藏扭蛋十连抽结果（已防重）" : L"扭蛋十连抽结果";
    if (isReplay) title += L" [已同步]";
    ui.SetControlText(title_, title, 0xFFFFE270u, 2);

    const std::wstring currencyUnit = reply.currency_type == CurrencyType::coin ? L"代币" : L"GP";
    const std::wstring destText =
        reply.machine_kind == MachineKind::activity ? L"已发至保管库" : L"已发至机库（正在同步）";
    std::wstring summary = L"机台 " + std::to_wstring(reply.machine_id) + L" | 共花费 " +
                           std::to_wstring(reply.total_cost) + L" " + currencyUnit +
                           L" | " + destText;
    if (reply.currency_type == CurrencyType::gp && reply.remaining_gp != kUnknownBalance) {
        summary += L" | 剩余GP " + std::to_wstring(reply.remaining_gp);
    } else if (reply.currency_type == CurrencyType::coin && reply.remaining_coin != kUnknownBalance) {
        summary += L" | 剩余代币 " + std::to_wstring(reply.remaining_coin);
    }
    if (reply.bonus_gp_granted > 0) {
        summary += L" | 含GP礼券 +" + std::to_wstring(reply.bonus_gp_granted);
    }
    ui.SetControlText(summary_, summary, 0xFFB8E2FFu, 2);
    ui.SetControlText(status_, L"", 0xFFFF8C8Cu, 2);

    for (std::size_t i = 0; i < kMaxPullCount; ++i) {
        if (i < reply.count) {
            const auto& item = reply.items[i];
            const std::wstring name =
                ui.ResolveDisplayName(item.unit_number, item.name.data(), item.name_code_units);
            const std::wstring line = FormatResultLine(i + 1, item, name);
            ui.SetControlText(rows_[i], line, RankDisplayColor(item.rank, item.delivery_kind), 0);
        } else {
            ui.SetControlText(rows_[i], L"", 0xFFEDEFF2u, 0);
        }
    }
    ui.SetControlText(again_btn_, L"再来十连");
    can_repeat_ = can_repeat;
    ApplyState(true);
    return true;
}

void ResultsPanelUi::SetBusy(bool busy) noexcept {
    if (!ui_ || !visible_) return;
    if (again_btn_) {
        ui_->SetControlText(again_btn_, busy ? L"抽取中..." : L"再来十连");
        const auto repState = ComputeRepeatButtonControlState(visible_, can_repeat_, busy);
        ui_->SetControlState(again_btn_, repState.visible, repState.enabled);
    }
    if (close_btn_) ui_->SetControlState(close_btn_, true, !busy);
}

void ResultsPanelUi::SetStatusBanner(std::wstring_view text) noexcept {
    if (!ui_ || !visible_ || !status_) return;
    ui_->SetControlText(status_, text, 0xFFFF8C8Cu, 2);
}

void ResultsPanelUi::Hide() noexcept {
    ApplyState(false);
}

void ResultsPanelUi::Detach() noexcept {
    ui_ = nullptr;
    service_ = nullptr;
    root_ = nullptr;
    panel_ = nullptr;
    title_ = nullptr;
    summary_ = nullptr;
    status_ = nullptr;
    rows_.fill(nullptr);
    again_btn_ = nullptr;
    close_btn_ = nullptr;
    visible_ = false;
    can_repeat_ = false;
}

bool ResultsPanelUi::Visible() const noexcept {
    if (!visible_ || !ui_ || !panel_) return false;
    __try {
        void* cur = ui_->ResolveService(L"roommgr", ui_->machine_vtable);
        return cur == service_ && root_ && Read<std::uint8_t>(root_, 0x162) != 0 &&
               Read<std::uint8_t>(panel_, 0x162) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void ResultsPanelUi::ApplyState(bool visible) noexcept {
    visible_ = visible;
    if (!ui_) return;
    ui_->SetControlState(panel_, visible, false);
    ui_->SetControlState(title_, visible, false);
    ui_->SetControlState(summary_, visible, false);
    ui_->SetControlState(status_, visible, false);
    for (void* row : rows_) ui_->SetControlState(row, visible, false);
    const auto repState = ComputeRepeatButtonControlState(visible, can_repeat_, false);
    ui_->SetControlState(again_btn_, repState.visible, repState.enabled);
    ui_->SetControlState(close_btn_, visible, visible);
}

std::wstring FormatResultLine(
    std::size_t index_one_based,
    const DrawItem& item,
    const std::wstring& display_name) {
    wchar_t numBuf[16]{};
    swprintf(numBuf, 16, L"%02u. ", static_cast<unsigned>(index_one_based));
    std::wstring line = numBuf;
    line += RankTag(item.rank, item.delivery_kind);
    line += L" ";
    line += display_name;
    if (item.delivery_kind == DeliveryKind::direct_gp) {
        line += L" (+" + std::to_wstring(item.amount) + L" GP)";
    } else if (item.amount > 1) {
        line += L" x" + std::to_wstring(item.amount);
    }
    return line;
}

std::uint32_t RankDisplayColor(std::uint8_t rank, DeliveryKind delivery) noexcept {
    if (delivery == DeliveryKind::direct_gp) return 0xFFFFE270u;
    switch (rank) {
    case 4: return 0xFFFFD84Du;
    case 3: return 0xFFE690FFu;
    case 2: return 0xFF6CC8FFu;
    case 1: return 0xFFEDEFF2u;
    default: return 0xFF9AF0A0u;
    }
}

std::wstring MultipullErrorMessage(MultipullResult code) noexcept {
    switch (code) {
    case MultipullResult::ok: return L"十连抽取成功";
    case MultipullResult::disabled: return L"服务端未启用十连";
    case MultipullResult::invalid_request: return L"请求参数无效";
    case MultipullResult::machine_unavailable: return L"当前机台不可用";
    case MultipullResult::price_mismatch: return L"机台价格已变更";
    case MultipullResult::currency_mismatch: return L"机台货币不匹配";
    case MultipullResult::insufficient_gp: return L"GP余额不足十连";
    case MultipullResult::insufficient_coin: return L"代币不足十连";
    case MultipullResult::quota_exceeded: return L"本周限额不足十连";
    case MultipullResult::pool_exhausted: return L"奖池剩余不足十台";
    case MultipullResult::dropbox_full: return L"保管库空间不足";
    case MultipullResult::hangar_full: return L"机库空位不足10格";
    case MultipullResult::replayed_conflict: return L"请求冲突请重试";
    case MultipullResult::db_error:
    default: return L"十连结算异常";
    }
}

} // namespace sdgo::capsule_multipull::client
