#pragma once

#include <windows.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

#include "sdgo/capsule_multipull_protocol.h"
#include "sdgo/sdgo_api.h"
#include "sdgo/native_control_layout.h"

namespace sdgo::capsule_multipull::client {

// Preserve the native border outside the hit rectangle in each state.
constexpr int ButtonFrameExtent(int control, int normal, int frame) noexcept {
    const auto extent = static_cast<std::int64_t>(control) + frame - normal;
    return control > 0 && normal > 0 && frame > 0 && extent > 0 && extent <= INT32_MAX
        ? static_cast<int>(extent) : 0;
}

// Keep both native compact skins at 1:1 if they fit the row and can carry
// the confirmation caption. Give the leftover width to the purchase button.
inline bool UseCompactButton(ThreeButtonRow& row, int w, int h) noexcept {
    if (w > row.ten_w || w < 96 || h != row.height) return false;
    const int right = row.cancel_x + row.cancel_w;
    const int gap = row.ten_x - row.buy_x - row.buy_w;
    row.cancel_w = row.ten_w = w;
    row.cancel_x = right - w;
    row.ten_x = row.cancel_x - gap - w;
    row.buy_w = row.ten_x - gap - row.buy_x;
    return true;
}

struct NativeWString {
    union {
        wchar_t small[8];
        const wchar_t* pointer;
    } data{};
    std::uint32_t length = 0;
    std::uint32_t capacity = 7;
};
static_assert(sizeof(NativeWString) == 24, "native wstring ABI");

struct UiBindings {
    using AddButtonFn = std::uint32_t(__thiscall*)(
        void*, const NativeWString*, int, int, int, int, std::uint32_t);
    using FindControlFn = void*(__thiscall*)(void*, const NativeWString*, int);
    using AddTextItemFn = void(__thiscall*)(
        void*, int, const NativeWString*, int, int, int, int,
        std::uint32_t, std::uint32_t, std::uint8_t, std::uint32_t, int);
    using AddSkinFn = void(__thiscall*)(
        void*, const NativeWString*, std::uint8_t, std::uint32_t, std::uint32_t);
    using AddEmptySkinFn = void(__thiscall*)(void*);
    using StaticCaptionFn = void(__thiscall*)(void*, const NativeWString*);
    using ServiceFindByNameFn = void*(__thiscall*)(void*, const void*);
    using WStringCtorFn = void*(__thiscall*)(void*, const wchar_t*);
    using WStringDtorFn = void(__thiscall*)(void*);
    using GridDataFn = void*(__cdecl*)();
    using GridFindFn = bool(__thiscall*)(void*, const void*, int, int, int);

    using AddIconFn = std::uint32_t(__thiscall*)(void*, const NativeWString*, int, int, int, int);
    using ClearSkinsFn = void(__thiscall*)(void*);
    using NumberFn = void(__thiscall*)(void*, std::uint32_t);
    NumberFn set_number = nullptr;
    void* view_vtable = nullptr;
    AddIconFn add_icon = nullptr;
    ClearSkinsFn clear_skins = nullptr;
    native_ui::RefreshGeometry refresh = nullptr;
    AddButtonFn add_button = nullptr;
    FindControlFn find_control = nullptr;
    AddTextItemFn text_item = nullptr;
    AddSkinFn add_skin = nullptr;
    AddEmptySkinFn add_empty_skin = nullptr;
    StaticCaptionFn static_caption = nullptr;
    void* button_vtable = nullptr;
    void* static_vtable = nullptr;
    void** service_manager = nullptr;
    ServiceFindByNameFn service_find = nullptr;
    WStringCtorFn wstring_ctor = nullptr;
    WStringDtorFn wstring_dtor = nullptr;
    void* activity_dialog_vtable = nullptr;
    void* ordinary_dialog_vtable = nullptr;
    void* machine_vtable = nullptr;
    GridDataFn grid_data = nullptr;
    GridFindFn grid_find = nullptr;

    bool Bind(const SdgoApi* api, SdgoMod* mod) noexcept;
    void* FindNamed(void* container, const wchar_t* name, int kind) const noexcept;
    void* FindChildDialog(void* dialog, const wchar_t* name) const noexcept;
    void* ResolveService(const wchar_t* name, void* expected_vtable) const noexcept;
    void* CreateClonedButton(
        void* container,
        const wchar_t* name,
        int x,
        int y,
        int width,
        int height,
        void* skin_source,
        std::wstring_view caption) const noexcept;
    void* Icon(void* root, const wchar_t* name, int x, int y, int w, int h) const;
    bool SetIcon(void* icon, const wchar_t* path, bool preserveAspect) const;
    void* CreatePanelControl(
        void* container,
        const wchar_t* name,
        int x,
        int y,
        int width,
        int height,
        void* single_skin_source,
        std::uint32_t text_color,
        int align,
        std::wstring_view caption) const noexcept;
    void SetControlText(void* control, std::wstring_view value,
                        std::uint32_t color = 0xFFEDEFF2u, int align = 2) const noexcept;
    void SetControlState(void* control, bool visible, bool enabled) const noexcept;
    std::wstring ResolveDisplayName(std::uint32_t unit_number,
                                    const char16_t* fallback_utf16,
                                    std::uint8_t fallback_len) const;
};

struct ActiveDialogTarget {
    bool valid = false;
    MachineKind machine_kind = MachineKind::activity;
    CurrencyType currency_type = CurrencyType::gp;
    std::uint32_t machine_id = 0;
    std::uint32_t unit_price = 0;
};

class BuyDialogUi {
public:
    bool Attach(const UiBindings& ui, void* dialog, bool is_activity_dialog,
                bool feature_allowed, const ActiveDialogTarget& target);
    void Detach() noexcept;
    bool SameDialog(void* dialog) const noexcept;
    bool ValidLive() const noexcept;
    void ApplyArmedPreview(std::uint32_t pull_count, std::uint32_t wallet_balance,
                           bool armed, bool busy) noexcept;
    void ShowErrorBanner(std::wstring_view message) noexcept;
    void UpdateAvailable(bool allowed) noexcept;
    void SetCount(std::uint8_t count, std::wstring_view reason) noexcept;

    void* dialog() const noexcept { return dialog_; }
    void* ten_button() const noexcept { return ten_btn_; }
    void* buy_button() const noexcept { return buy_btn_; }
    void* back_button() const noexcept { return back_btn_; }
    void* cancel_button() const noexcept { return cancel_btn_; }
    bool is_activity() const noexcept { return is_activity_; }
    const ActiveDialogTarget& target() const noexcept { return target_; }
    void SetTarget(const ActiveDialogTarget& t) noexcept { target_ = t; }

private:
    const UiBindings* ui_ = nullptr;
    void* dialog_ = nullptr;
    void* dialog_vtable_ = nullptr;
    void* root_ = nullptr;
    void* buy_btn_ = nullptr;
    void* cancel_btn_ = nullptr;
    void* ten_btn_ = nullptr;
    void* wealth_static_ = nullptr;
    void* cost_static_ = nullptr;
    void* remainder_static_ = nullptr;
    void* back_btn_ = nullptr;
    void* notice_ = nullptr;
    ThreeButtonRow row_{};
    int original_buy_x_ = 0, original_buy_w_ = 0;
    int original_cancel_x_ = 0, original_cancel_w_ = 0;
    bool is_activity_ = false;
    bool allowed_ = false;
    ActiveDialogTarget target_{};
};

class ResultsPanelUi {
public:
    bool Show(const UiBindings& ui, const DrawReply& reply, std::uint8_t repeat_count);
    // The repeat button keeps one steady look while rewards arrive in the
    // background. Only the player's own action changes it.
    enum class Repeat : std::uint8_t { available, queued, drawing, unavailable };
    void SetRepeat(Repeat state) noexcept;
    std::uint8_t RepeatCount() const noexcept { return repeat_ == Repeat::available ? repeat_count_ : 0; }
    void SetStatusBanner(std::wstring_view text) noexcept;
    void Hide() noexcept;
    void Detach() noexcept;
    bool Visible() const noexcept;
    void* again_button() const noexcept { return again_btn_; }
    void* close_button() const noexcept { return close_btn_; }
    void* machine_service() const noexcept { return service_; }

private:
    bool AttachOnMachine(const UiBindings& ui, void* machine_service);
    void ApplyState(bool visible) noexcept;

    const UiBindings* ui_ = nullptr;
    void* service_ = nullptr;
    void* root_ = nullptr;
    void* panel_ = nullptr;
    void* title_ = nullptr;
    void* summary_ = nullptr;
    void* status_ = nullptr;
    std::array<void*, kMaxPullCount> rows_{};
    std::array<void*, kMaxPullCount> icons_{}, tiles_{}, frames_{}, details_{}, names_second_{};
    std::array<bool, kMaxPullCount> have_icon_{};
    void* again_btn_ = nullptr;
    void* close_btn_ = nullptr;
    struct HiddenControl { void* control; std::uint8_t visible; };
    std::array<HiddenControl, 512> hidden_{};
    std::size_t hidden_count_ = 0;
    bool visible_ = false;
    std::uint8_t count_ = 0, repeat_count_ = 0;
    Repeat repeat_ = Repeat::available;
};

struct RepeatButtonControlState {
    bool visible = false;
    bool enabled = false;
};

constexpr RepeatButtonControlState ComputeRepeatButtonControlState(
    bool panelVisible, bool canRepeat, bool busy) noexcept {
    const bool show = panelVisible && canRepeat;
    return {show, show && !busy};
}

std::wstring FormatResultLine(std::size_t index_one_based,
                              const DrawItem& item,
                              const std::wstring& display_name);
std::uint32_t RankDisplayColor(std::uint8_t rank, DeliveryKind delivery) noexcept;
std::wstring MultipullErrorMessage(MultipullResult code) noexcept;

} // namespace sdgo::capsule_multipull::client
