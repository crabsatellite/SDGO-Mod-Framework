#include "network_error_text.h"
#include "native_string.h"

#include <windows.h>
#include <intrin.h>

#include <array>
#include <cstring>

#pragma intrinsic(_ReturnAddress)

namespace sdgo::ui_localization::network_error_text {
namespace {

using MessageDialogInitFn = void*(__thiscall*)(
    void* dialog, const NativeString* text, int style, int flag);

struct Mapping {
    std::wstring_view source;
    const wchar_t* target;
};

constexpr wchar_t kCollectionQuotaLimit[] =
    L"本周期活动扭蛋抽取次数已达上限（未扣费）。";
constexpr wchar_t kCollectionPoolExhausted[] =
    L"当前可抽取的机体已全部集齐（未扣费）。";
constexpr wchar_t kCapsuleUnavailable[] =
    L"当前无法抽取该扭蛋（未扣费）。";

constexpr std::array<Mapping, 8> kMappings = {{
    {L"ERR_PICK_ITEMMACHINE_TYPE_2", kCollectionQuotaLimit},
    {L"ERR_PICK_EVENT_CAPSULE_ALREADY_USE", kCollectionQuotaLimit},
    {L"活动中的扭蛋机只能够使用一次.", kCollectionQuotaLimit},
    {L"ERR_PICK_ITEMMACHINE_TYPE_1", kCollectionPoolExhausted},
    {L"ERR_PICK_CAPSULE_CREATE_UNIT3", kCollectionPoolExhausted},
    {L"ERR_PICK_ITEMMACHINE_TYPE_3", kCapsuleUnavailable},
    {L"ERR_PICK_CAPSULE_CREATE_UNIT1", kCapsuleUnavailable},
    {L"ERR_PICK_CAPSULE_CREATE_UNIT2", kCapsuleUnavailable},
}};

MessageDialogInitFn g_originalInit = nullptr;
void* g_fallbackReturnSite = nullptr;
void* g_tableReturnSite = nullptr;
volatile LONG g_active = 0;

bool IsVerifiedCaller(void* caller) noexcept
{
    if (!caller) return false;
    return caller == g_fallbackReturnSite || caller == g_tableReturnSite;
}

void* __fastcall HookedMessageDialogInit(
    void* dialog, void*, const NativeString* text, int style, int flag)
{
    const DWORD incomingError = GetLastError();
    const wchar_t* mapped = nullptr;
    NativeString translated;
    if (InterlockedCompareExchange(&g_active, 0, 0) &&
        IsVerifiedCaller(_ReturnAddress())) {
        wchar_t buffer[kNativeStringMaxText + 1]{};
        std::size_t length = 0;
        if (CopyNativeString(text, buffer, &length)) {
            mapped = Translate(std::wstring_view(buffer, length));
            if (mapped) translated = ViewNativeString(mapped);
        }
    }
    SetLastError(incomingError);
    return g_originalInit(dialog, mapped ? &translated : text, style, flag);
}

} // namespace

const wchar_t* Translate(std::wstring_view source) noexcept
{
    if (source.empty() || source.size() > kNativeStringMaxText ||
        source.find(L'\0') != std::wstring_view::npos)
        return nullptr;
    for (const auto& entry : kMappings) {
        if (entry.source == source) return entry.target;
    }
    return nullptr;
}

bool Install(const SdgoApi* api, SdgoMod* mod)
{
    Deactivate();
    g_originalInit = nullptr;
    g_fallbackReturnSite = nullptr;
    g_tableReturnSite = nullptr;
    if (!api || !mod || !api->Symbol || !api->HookCode) return false;

    if (!api->Symbol(mod, "ui_localization.message_dialog_init"))
        return true;

    void* fallback =
        api->Symbol(mod, "ui_localization.network_error_fallback_return");
    void* table =
        api->Symbol(mod, "ui_localization.network_error_table_return");
    if (!fallback && !table) return false;

    g_fallbackReturnSite = fallback;
    g_tableReturnSite = table;
    return api->HookCode(
        mod, "ui_localization.message_dialog_init",
        reinterpret_cast<void*>(&HookedMessageDialogInit),
        reinterpret_cast<void**>(&g_originalInit)) != 0;
}

void Activate() noexcept { InterlockedExchange(&g_active, 1); }
void Deactivate() noexcept { InterlockedExchange(&g_active, 0); }

} // namespace sdgo::ui_localization::network_error_text
