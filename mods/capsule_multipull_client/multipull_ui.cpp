#include "multipull_ui.h"
#include "sdgo/localization.h"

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

// The button frame includes the native glow beyond the hit box. Fit the
// normal face once and keep the original extra pixels on the other states.
// The native renderer already applies the per-state origin offsets.
bool FitButtonFrames(void* button) noexcept {
    auto** first = Read<void**>(button, 0x1A4);
    auto** last = Read<void**>(button, 0x1A8);
    if (!first || !last || last <= first || last - first > 16) return false;
    const int width = Read<int>(button, 0x154);
    const int height = Read<int>(button, 0x158);
    if (width <= 0 || height <= 0) return false;
    int baseWidth = 0, baseHeight = 0;
    for (auto** slot = first; slot != last; ++slot) {
        auto* sprite = *slot ? Read<void*>(*slot) : nullptr;
        auto* data = sprite ? Read<void*>(sprite, 0x168) : nullptr;
        auto** frames = data ? Read<void**>(data, 0x0C) : nullptr;
        if (!frames || !*frames) continue;
        const int w = Read<int>(*frames, 4), h = Read<int>(*frames, 8);
        if (w <= 0 || h <= 0) continue;
        if (!baseWidth) { baseWidth = w; baseHeight = h; }
        const int targetW = ButtonFrameExtent(width, baseWidth, w);
        const int targetH = ButtonFrameExtent(height, baseHeight, h);
        if (targetW <= 0 || targetH <= 0) return false;
        Write<float>(sprite, 0x94, static_cast<float>(targetW) / w);
        Write<float>(sprite, 0x98, static_cast<float>(targetH) / h);
        Write<std::uint8_t>(sprite, 0xA0, 1);
    }
    return baseWidth != 0;
}

struct TextItems {
    std::uint8_t** first{};
    std::size_t count{};
    const std::uint8_t* At(std::size_t index) const noexcept {
        if (index < count && first[index]) return first[index];
        return count ? first[0] : nullptr;
    }
};

TextItems ButtonTextItems(void* control) noexcept {
    auto** first = Read<std::uint8_t**>(control, 0x190);
    const auto begin = reinterpret_cast<std::uintptr_t>(first);
    const auto end = Read<std::uintptr_t>(control, 0x194);
    if (!begin || end < begin || end-begin > 16*sizeof(void*) ||
        (end-begin)%sizeof(void*) != 0) return {};
    return {first, (end-begin)/sizeof(void*)};
}

void StyleButtonCaption(const UiBindings& ui, void* button, void* style,
                        std::wstring_view caption) noexcept {
    // The native renderer uses this flag to match caption index to skin
    // index. Without it all three captions paint over one another.
    Write<std::uint8_t>(button, 0x210, 1);
    const auto source = ButtonTextItems(style);
    const auto native = View(caption);
    const auto depth = Read<float>(style,0x150);
    if (Read<float>(button,0x150) != depth) {
        Write<float>(button,0x150,depth);
        ui.refresh(button);
        FitButtonFrames(button);
    }
    const int width = Read<int>(button, 0x154);
    const int height = Read<int>(button, 0x158);
    const int styleWidth = Read<int>(style,0x154);
    const int styleHeight = Read<int>(style,0x158);
    for (std::size_t i = 0; i < std::max<std::size_t>(3,source.count); ++i) {
        const auto* text = source.At(i);
        if (text && styleWidth > 0 && styleHeight > 0) {
            const int left = MulDiv(static_cast<int>(Read<float>(text,0x48)),width,styleWidth);
            const int top = static_cast<int>(Read<float>(text,0x4C)) + (height-styleHeight)/2;
            const int textWidth = std::max(1,MulDiv(Read<int>(text,0x50),width,styleWidth));
            ui.text_item(button,static_cast<int>(i),&native,left,top,textWidth,Read<int>(text,0x54),
                         Read<std::uint32_t>(text,0x58),Read<std::uint32_t>(text,0x5C),
                         Read<std::uint8_t>(text,0x64),Read<std::uint32_t>(text,0x6C),Read<int>(text,0x68));
        } else {
            ui.text_item(button,static_cast<int>(i),&native,4,std::max(0,(height-14)/2),
                         std::max(1,width-8),14,0xFF8FDCFFu,0xFF000000u,0,1,2);
        }
    }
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
    return BindSym(api, mod, set_number, "friend_unit_gift.ui_set_number") &&
           BindSym(api, mod, view_vtable, "capsule_multipull.view_vtable") &&
           BindSym(api, mod, add_icon, "friend_unit_gift.ui_add_icon") &&
           BindSym(api, mod, clear_skins, "friend_unit_gift.ui_clear_skins") &&
           BindSym(api, mod, refresh, "friend_unit_gift.ui_refresh_geometry") &&
           BindSym(api, mod, add_button, "friend_unit_gift.ui_add_button") &&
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
                native_ui::Place(existing, refresh, x, y, width, height);
                FitButtonFrames(existing);
                StyleButtonCaption(*this, existing, skin_source, caption);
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
        native_ui::Place(btn, refresh, x, y, width, height);
        if (!FitButtonFrames(btn)) return nullptr;
        StyleButtonCaption(*this, btn, skin_source, caption);
        return btn;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* UiBindings::Icon(void* root, const wchar_t* name, int x, int y, int w, int h) const {
    void* icon = FindNamed(root, name, 1);
    if (!icon) {
        const auto key = View(name);
        add_icon(root, &key, x, y, w, h);
        icon = FindNamed(root, name, 1);
    }
    if (!ChildOf(icon, root)) return nullptr;
    SetControlState(icon, false, false);
    Write<std::uint8_t>(icon, 0x168, 0);
    native_ui::Place(icon, refresh, x, y, w, h);
    return icon;
}

bool UiBindings::SetIcon(void* icon, const wchar_t* path, bool preserveAspect) const {
    clear_skins(icon);
    if (!path || !*path) return false;
    const auto skin = View(path);
    add_skin(icon, &skin, 0, 0, 0);
    return native_ui::FitSkins(icon, preserveAspect);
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
        native_ui::Place(ctrl, refresh, x, y, width, height);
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
        const auto styles = ButtonTextItems(control);
        const auto native = View(value);
        const int width = Read<int>(control, 0x154);
        const int height = Read<int>(control, 0x158);
        for (std::size_t i = 0; i < std::max<std::size_t>(1,styles.count); ++i) {
            // Keep each native state's styling. Updating the count or status must
            // not remove the label when the cursor enters the button.
            const auto* text = styles.At(i);
            const auto slot = static_cast<int>(i);
            if (text && styles.count >= 3 && Read<void*>(control) == button_vtable) {
                text_item(control,slot,&native,static_cast<int>(Read<float>(text,0x48)),
                          static_cast<int>(Read<float>(text,0x4C)),Read<int>(text,0x50),Read<int>(text,0x54),
                          Read<std::uint32_t>(text,0x58),Read<std::uint32_t>(text,0x5C),
                          Read<std::uint8_t>(text,0x64),Read<std::uint32_t>(text,0x6C),Read<int>(text,0x68));
            } else {
                text_item(control,slot,&native,4,std::max(0,(height-13)/2),std::max(1,width-8),14,
                          default_color,text ? Read<std::uint32_t>(text,0x5C) : 0xFF000000u,0,
                          text ? Read<std::uint32_t>(text,0x6C) : 1,align);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void UiBindings::SetControlState(void* control, bool visible, bool enabled) const noexcept {
    if (!control) return;
    __try {
        native_ui::SetState(control, visible, enabled, button_vtable);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

std::wstring UiBindings::ResolveDisplayName(
    std::uint32_t unit_number,
    const char16_t* fallback_utf16,
    std::uint8_t fallback_len) const {
    wchar_t gridBuf[51]{};
    if (ReadGridUnitName(*this, unit_number, gridBuf)) {
        std::wstring translated;
        if (localization::TryLookup(localization::Kind::UnitName, unit_number, gridBuf, &translated))
            return translated;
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

        const bool compact = UseCompactButton(row, cw, Read<int>(cancel, 0x158));
        void* tenBtn = ui.CreateClonedButton(
            root, L"ModCapsuleTenBtn", row.ten_x, row.y, row.ten_w, row.height,
            compact ? cancel : buy, L"连抽");
        if (!tenBtn) return false;

        back_btn_ = ui.CreateClonedButton(
            root, L"ModTenBackBtn", row.cancel_x, row.y, row.cancel_w, row.height,
            cancel, L"返回");
        if (!back_btn_) return false;
        row_ = row;
        original_buy_x_ = bx;
        original_buy_w_ = bw;
        original_cancel_x_ = cx;
        original_cancel_w_ = cw;
        notice_ = ui.CreatePanelControl(root, L"ModTenNotice", 12, by - 21, dw - 24, 18,
                                        nullptr, 0xFFFFD680u, 2, L"");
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
    back_btn_ = nullptr;
    notice_ = nullptr;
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
    const bool show = allowed && target_.valid;
    ui_->SetControlState(buy_btn_, true, true);
    ui_->SetControlState(cancel_btn_, true, true);
    ui_->SetControlState(back_btn_, false, false);
    auto place = [&](void* button, int x, int width) {
        native_ui::Place(button, ui_->refresh, x, row_.y, width, row_.height);
        FitButtonFrames(button);
        // Reset the native text layout cache after a resize, without
        // changing the localized caption, spacing or state colours.
        const auto items = ButtonTextItems(button);
        for (std::size_t i = 0; i < items.count; ++i) {
            const auto* text = items.At(i);
            if (!text) continue;
            const auto original = Read<NativeWString>(text);
            if (original.length > original.capacity || original.length > 128) continue;
            const auto* value = original.capacity < 8 ? original.data.small : original.data.pointer;
            if (!value) continue;
            wchar_t buffer[129]{};
            std::memcpy(buffer, value, original.length * sizeof(wchar_t));
            const auto caption = View({buffer, original.length});
            ui_->text_item(button, static_cast<int>(i), &caption, 0, static_cast<int>(Read<float>(text, 0x4C)),
                           width, Read<int>(text, 0x54), Read<std::uint32_t>(text, 0x58),
                           Read<std::uint32_t>(text, 0x5C), Read<std::uint8_t>(text, 0x64),
                           Read<std::uint32_t>(text, 0x6C), Read<int>(text, 0x68));
        }
    };
    place(buy_btn_, show ? row_.buy_x : original_buy_x_, show ? row_.buy_w : original_buy_w_);
    place(cancel_btn_, show ? row_.cancel_x : original_cancel_x_, show ? row_.cancel_w : original_cancel_w_);
    native_ui::Place(ten_btn_, ui_->refresh, row_.ten_x, row_.y, row_.ten_w, row_.height);
    StyleButtonCaption(*ui_,ten_btn_,buy_btn_,L"连抽");
    StyleButtonCaption(*ui_,back_btn_,cancel_btn_,L"返回");
    ui_->SetControlState(ten_btn_, show, show);
    ui_->SetControlState(notice_, false, false);
}

void BuyDialogUi::SetCount(std::uint8_t count, std::wstring_view reason) noexcept {
    if (!allowed_ || !ui_) return;
    if (count) StyleButtonCaption(*ui_,ten_btn_,buy_btn_,L"连抽" + std::to_wstring(count) + L"次");
    else ui_->SetControlText(ten_btn_, reason, 0xFFABBDCBu, 2);
    ui_->SetControlState(ten_btn_, true, count != 0);
    if (!count && reason != L"查询次数中")
        ui_->SetControlState(buy_btn_, true, false);
}

void BuyDialogUi::ApplyArmedPreview(
    std::uint32_t pull_count,
    std::uint32_t wallet_balance,
    bool armed,
    bool busy) noexcept {
    if (!ui_ || !ten_btn_) return;
    ui_->SetControlState(notice_, false, false);
    const bool selecting = armed || busy;
    const int center = row_.ten_x + row_.ten_w / 2;
    native_ui::Place(ten_btn_, ui_->refresh, busy || !armed ? row_.ten_x : center - row_.ten_w - 6,
                     row_.y, row_.ten_w, row_.height);
    native_ui::Place(back_btn_, ui_->refresh, center + 6, row_.y, row_.ten_w, row_.height);
    ui_->SetControlState(buy_btn_, !selecting, !selecting);
    ui_->SetControlState(cancel_btn_, !selecting, !selecting);
    ui_->SetControlState(back_btn_, armed && !busy, armed && !busy);
    if (busy) {
        ui_->SetControlText(ten_btn_, L"抽取中...");
        ui_->SetControlState(ten_btn_, true, false);
        return;
    }
    if (!allowed_ || !target_.valid) {
        ui_->SetControlState(ten_btn_, false, false);
        return;
    }
    const std::wstring currency = target_.currency_type == CurrencyType::coin ? L"代币" : L"G币";
    if (wealth_static_) {
        ui_->SetControlText(wealth_static_, std::to_wstring(wallet_balance) + currency, 0xFFFFFFFFu, 3);
    }
    if (!armed) {
        ui_->SetControlText(ten_btn_, L"连抽");
        ui_->SetControlState(ten_btn_, true, true);
        if (cost_static_) {
            ui_->SetControlText(cost_static_, std::to_wstring(target_.unit_price) + currency, 0xFFFFFFFFu, 3);
        }
        if (remainder_static_) {
            if (wallet_balance >= target_.unit_price) {
                ui_->SetControlText(
                    remainder_static_,
                    std::to_wstring(wallet_balance - target_.unit_price) + currency,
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
    StyleButtonCaption(*ui_,ten_btn_,buy_btn_,sufficient ? L"确认抽" + std::to_wstring(pull_count) + L"次" : L"余额不足");
    ui_->SetControlState(ten_btn_, true, sufficient);
    if (cost_static_) {
        ui_->SetControlText(cost_static_, std::to_wstring(totalCost) + currency, 0xFFFFFFFFu, 3);
    }
    if (remainder_static_) {
        if (sufficient) {
            ui_->SetControlText(remainder_static_, std::to_wstring(remainder) + currency, 0xFFFFFFFFu, 3);
            ui_->SetControlState(remainder_static_, true, true);
        } else {
            ui_->SetControlState(remainder_static_, false, false);
        }
    }
}

void BuyDialogUi::ShowErrorBanner(std::wstring_view message) noexcept {
    if (!ui_) return;
    UpdateAvailable(allowed_);
    if (notice_) {
        ui_->SetControlText(notice_, message, 0xFFFFB36Bu, 2);
        ui_->SetControlState(notice_, true, false);
    }
}

bool ResultsPanelUi::AttachOnMachine(const UiBindings& ui, void* machine_service) {
    if (!machine_service) return false;
    __try {
        void* root = Read<void*>(machine_service, 0x60);
        if (!root) return false;
        if (service_ == machine_service && root_ == root &&
            ui.FindNamed(root, L"ModTenResPanel", 1) == panel_ && panel_) return true;
        Detach();
        auto* source = FindBuySkinSourceOnMachineRoot(ui, root);
        if (!source) return false;
        const int rw = Read<int>(root, 0x154), rh = Read<int>(root, 0x158);
        if (rw < 560 || rh < 384) return false;
        const int pw = std::min(626, rw - 16), ph = std::min(420, rh - 8);
        const int px = (rw - pw) / 2, py = (rh - ph) / 2;
        const int col = (pw - 36) / 5, stride = (ph - 120) / 2;
        auto* panel = ui.Icon(root, L"ModTenResPanel", px + 3, py + 3, pw, ph);
        if (!panel || !ui.SetIcon(panel, L"sprs\\17459.spr", false)) return false;
        auto* title = ui.CreatePanelControl(root, L"ModTenResTitle", px + 12, py + 10, pw - 24, 20,
                                            nullptr, 0xFFFFE270u, 2, L"");
        auto* summary = ui.CreatePanelControl(root, L"ModTenResSummary", px + 12, py + 29, pw - 24, 18,
                                              nullptr, 0xFFB8E2FFu, 2, L"");
        auto* status = ui.CreatePanelControl(root, L"ModTenResStatus", px + 12, py + ph - 70, pw - 24, 16,
                                             nullptr, 0xFFFFB36Bu, 2, L"");
        if (!title || !summary || !status) return false;
        for (unsigned i = 0; i < kMaxPullCount; ++i) {
            const int x = px + (pw - 5 * col) / 2 + (i % 5) * col;
            const int y = py + 50 + (i / 5) * stride;
            const int size = std::min(97, stride - 51);
            const int left = x + (col - size) / 2;
            wchar_t key[36]{};
            swprintf_s(key, L"ModTenTile%u", i);
            tiles_[i] = ui.Icon(root, key, left, y, size, size);
            if (!tiles_[i] || !ui.SetIcon(tiles_[i], L"sprs\\5597.spr", false)) return false;
            swprintf_s(key, L"ModTenUnit%u", i);
            icons_[i] = ui.Icon(root, key, left + 5, y + 5, size - 10, size - 10);
            swprintf_s(key, L"ModTenFrame%u", i);
            frames_[i] = ui.Icon(root, key, left - 4, y - 3, size + 8, size + 9);
            if (!frames_[i] || !ui.SetIcon(frames_[i], L"sprs\\5598.spr", false)) return false;
            swprintf_s(key, L"ModTenResRow%u", i);
            rows_[i] = ui.CreatePanelControl(root, key, x, y + size + 4, col, 14,
                                             nullptr, 0xFFFFFFFFu, 2, L"");
            swprintf_s(key, L"ModTenLine%u", i);
            names_second_[i] = ui.CreatePanelControl(root, key, x, y + size + 18, col, 14,
                                                       nullptr, 0xFFFFFFFFu, 2, L"");
            swprintf_s(key, L"ModTenDetail%u", i);
            details_[i] = ui.CreatePanelControl(root, key, x, y + size + 32, col, 14,
                                                 nullptr, 0xFFB8E2FFu, 2, L"");
            if (!icons_[i] || !rows_[i] || !names_second_[i] || !details_[i]) return false;
        }
        auto* again = ui.CreateClonedButton(root, L"ModTenResAgainBtn", px + pw/2 - 144,
                                         py + ph - 58, 136, 32, source, L"再抽");
        auto* close = ui.CreateClonedButton(root, L"ModTenResCloseBtn", px + pw/2 + 8,
                                         py + ph - 58, 136, 32, source, L"关闭");
        if (!again || !close) return false;
        ui_ = &ui;
        service_ = machine_service;
        root_ = root;
        panel_ = panel;
        title_ = title;
        summary_ = summary;
        status_ = status;
        again_btn_ = again;
        close_btn_ = close;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Detach();
        return false;
    }
}

static bool ReadRewardIcon(const UiBindings& ui, const DrawItem& item, wchar_t (&path)[129]) {
    // Use the unit portrait when available, otherwise use the category sprite
    // shared by the game's own item list and storage.
    const auto unit = item.unit_number ? item.unit_number : item.item_category;
    const int kind = item.unit_number ? 2 : 34;
    const int offset = item.unit_number ? 0x12F6 : 114;
    if (!unit) return false;
    __try {
        const std::uint8_t* row = nullptr;
        auto* grid = ui.grid_data();
        if (!grid || !ui.grid_find(grid, &row, unit, kind, 1) || !row || Read<std::uint32_t>(row) != unit)
            return false;
        for (int i = 0; i < 128; ++i) {
            path[i] = Read<wchar_t>(row, offset + 2 * i);
            if (!path[i]) return i != 0;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool ResultsPanelUi::Show(const UiBindings& ui, const DrawReply& reply, std::uint8_t repeat_count) {
    void* service = ui.ResolveService(L"roommgr", ui.machine_vtable);
    if (!AttachOnMachine(ui, service)) return false;
    const bool coin = reply.currency_type == CurrencyType::coin;
    const auto balance = coin ? reply.remaining_coin : reply.remaining_gp;
    const std::wstring currency = coin ? L" 代币" : L" G币";
    std::wstring title = (reply.flags & kFlagCollection) ? L"收藏扭蛋" : L"扭蛋";
    title += L"  ·  抽取" + std::to_wstring(reply.count) + L"次";
    if (reply.flags & kFlagReplay) title += L"（已同步）";
    ui.SetControlText(title_, title, 0xFFFFE270u, 2);
    std::wstring summary = L"共花费  " + std::to_wstring(reply.total_cost) + currency;
    if (balance != kUnknownBalance) summary += L"      余额  " + std::to_wstring(balance) + currency;
    if (reply.bonus_gp_granted) summary += L"      礼券  +" + std::to_wstring(reply.bonus_gp_granted) + L" G币";
    ui.SetControlText(summary_, summary, 0xFFB8E2FFu, 2);
    ui.SetControlText(status_, L"", 0xFFFFB36Bu, 2);

    count_ = reply.count;
    const int topCount = count_ <= 5 ? count_ : (count_ + 1) / 2;
    const int pw = Read<int>(panel_, 0x154);
    const int fullHeight = std::min(420, Read<int>(root_, 0x158) - 8);
    const int col = (pw - 36) / 5, stride = (fullHeight - 120) / 2;
    const int ph = fullHeight - (count_ <= 5 ? stride : 0);
    const int px = (Read<int>(root_, 0x154) - pw) / 2;
    const int py = (Read<int>(root_, 0x158) - ph) / 2;
    auto move = [&](void* control, int x, int y) {
        native_ui::Place(control, ui.refresh, x, y, Read<int>(control, 0x154), Read<int>(control, 0x158));
    };
    native_ui::Place(panel_, ui.refresh, px + 3, py + 3, pw, ph);
    native_ui::FitSkins(panel_);
    move(title_, px + 12, py + 10);
    move(summary_, px + 12, py + 29);
    move(status_, px + 12, py + ph - 74);
    move(again_btn_, px + pw / 2 - 144, py + ph - 58);
    move(close_btn_, px + pw / 2 + (repeat_count ? 8 : -68), py + ph - 58);
    for (int i = 0; i < count_; ++i) {
        const int row = i < topCount ? 0 : 1;
        const int columns = row ? count_ - topCount : topCount;
        const int x = px + (pw - columns * col) / 2 + (row ? i - topCount : i) * col;
        const int y = py + 50 + row * stride;
        const int size = Read<int>(tiles_[i], 0x154), left = x + (col - size) / 2;
        move(tiles_[i], left, y);
        move(icons_[i], left + 5, y + 5);
        move(frames_[i], left - 4, y - 3);
        move(rows_[i], x, y + size + 4);
        move(names_second_[i], x, y + size + 18);
        move(details_[i], x, y + size + 32);
        const auto& item = reply.items[i];
        wchar_t path[129]{};
        const bool icon = ReadRewardIcon(ui, item, path);
        have_icon_[i] = ui.SetIcon(icons_[i], icon ? path : nullptr, true);
        std::wstring line, sub;
        {
            line = ui.ResolveDisplayName(item.unit_number, item.name.data(), item.name_code_units);
            std::wstring translated;
            if (!item.unit_number && localization::TryLookup(localization::Kind::ItemName,
                                                            item.item_category, line, &translated))
                line = translated;
            if (item.delivery_kind == DeliveryKind::direct_gp) line = L"G币礼券  +" + std::to_wstring(item.amount);
            else if (item.amount > 1) line += L" ×" + std::to_wstring(item.amount);
            wchar_t number[8]{};
            swprintf_s(number, L"%02u ", static_cast<unsigned>(i + 1));
            sub = std::wstring(number);
            if (item.unit_number) sub += RankTag(item.rank, item.delivery_kind);
            sub += item.delivery_kind == DeliveryKind::direct_gp ? L"  余额" :
                   item.delivery_kind == DeliveryKind::hangar ? L"  机库" : L"  保管库";
        }
        // Two caption lines below each reward. Keep both halves readable
        // for mixed CJK/Latin names, with the rank and destination separate.
        const auto fit = [](std::wstring_view text) {
            int cells = 0;
            std::size_t n = 0;
            for (wchar_t c : text) {
                cells += c < 128 ? 1 : 2;
                if (cells > 16) break;
                ++n;
            }
            if (n && text[n-1] >= 0xD800 && text[n-1] <= 0xDBFF) --n;
            return n;
        };
        const auto split = fit(line);
        std::wstring second = line.substr(split);
        if (const auto n = fit(second); n < second.size()) second = second.substr(0, n - 1) + L"…";
        ui.SetControlText(rows_[i], line.substr(0, split), 0xFFF0F7FFu, 2);
        ui.SetControlText(names_second_[i], second, 0xFFF0F7FFu, 2);
        ui.SetControlText(details_[i], sub, RankDisplayColor(item.rank, item.delivery_kind), 2);
    }
    repeat_count_ = repeat_count;
    repeat_ = Repeat::available;
    ApplyState(true);
    SetRepeat(repeat_);
    return true;
}

void ResultsPanelUi::SetRepeat(Repeat state) noexcept {
    if (!ui_ || !visible_) return;
    repeat_ = state;
    if (repeat_count_) {
        ui_->SetControlText(again_btn_, state == Repeat::drawing ? std::wstring(L"抽取中...")
            : state == Repeat::queued ? std::wstring(L"即将抽取...")
                                      : L"再抽" + std::to_wstring(repeat_count_) + L"次");
    }
    ui_->SetControlState(again_btn_, repeat_count_ != 0, state == Repeat::available);
    ui_->SetControlState(close_btn_, true, state != Repeat::drawing);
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
    icons_.fill(nullptr);
    details_.fill(nullptr);
    tiles_.fill(nullptr);
    frames_.fill(nullptr);
    names_second_.fill(nullptr);
    hidden_count_ = 0;
    again_btn_ = nullptr;
    close_btn_ = nullptr;
    visible_ = false;
    count_ = repeat_count_ = 0;
    repeat_ = Repeat::available;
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
    if (!ui_) return;
    // Replace the machine contents while showing results. Stock draw, radio
    // and paging controls must receive neither paint nor clicks under the card.
    if (visible && !visible_) {
        auto* head = Read<void*>(root_, 0x23C);
        // UnitRadio and the prize portraits live in a separate child dialog
        // drawn after the machine root, not in its control list.
        auto* preview = ui_->FindChildDialog(service_, L"frame");
        auto* poster = ui_->FindChildDialog(service_, L"itemframe");
        for (auto* surface : {preview, poster}) {
            if (!surface || surface == root_ || !Read<std::uint8_t>(surface, 0x162)) continue;
            hidden_[hidden_count_++] = {surface, 1};
            Write<std::uint8_t>(surface, 0x162, 0);
        }
        if (head) {
            for (auto* node = Read<void*>(head); node && node != head && hidden_count_ < hidden_.size();
                 node = Read<void*>(node)) {
                auto* child = Read<void*>(node, 8);
                if (!child || child == panel_) break;
                if (child == preview || child == poster) continue;
                hidden_[hidden_count_++] = {child, Read<std::uint8_t>(child, 0x162)};
                Write<std::uint8_t>(child, 0x162, 0);
            }
        }
    } else if (!visible && visible_) {
        while (hidden_count_) {
            const auto& item = hidden_[--hidden_count_];
            Write<std::uint8_t>(item.control, 0x162, item.visible);
        }
    }
    visible_ = visible;
    ui_->SetControlState(panel_, visible, false);
    ui_->SetControlState(title_, visible, false);
    ui_->SetControlState(summary_, visible, false);
    ui_->SetControlState(status_, visible, false);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const bool shown = visible && i < count_;
        ui_->SetControlState(tiles_[i], shown, false);
        ui_->SetControlState(icons_[i], shown && have_icon_[i], false);
        ui_->SetControlState(frames_[i], shown, false);
        ui_->SetControlState(rows_[i], shown, false);
        ui_->SetControlState(names_second_[i], shown, false);
        ui_->SetControlState(details_[i], shown, false);
    }
    const auto repState = ComputeRepeatButtonControlState(visible, repeat_count_ != 0, repeat_ != Repeat::available);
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
    case MultipullResult::insufficient_gp: return L"G币不足";
    case MultipullResult::insufficient_coin: return L"代币不足";
    case MultipullResult::quota_exceeded: return L"剩余次数已变更";
    case MultipullResult::pool_exhausted: return L"奖池剩余不足";
    case MultipullResult::dropbox_full: return L"保管库空间不足";
    case MultipullResult::hangar_full: return L"机库空位不足";
    case MultipullResult::replayed_conflict: return L"请求冲突请重试";
    case MultipullResult::db_error:
    default: return L"连抽结算异常";
    }
}

} // namespace sdgo::capsule_multipull::client
