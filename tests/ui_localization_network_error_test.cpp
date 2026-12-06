#include <windows.h>

#include <cstdio>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <string>

#include "../mods/ui_localization/native_string.h"
#include "../mods/ui_localization/network_error_text.h"

extern "C" void* _ReturnAddress(void);
#pragma intrinsic(_ReturnAddress)

namespace {

using sdgo::ui_localization::NativeString;
using sdgo::ui_localization::ViewNativeString;
namespace net = sdgo::ui_localization::network_error_text;

void Check(bool ok, const char* msg)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", msg);
    if (!ok) throw std::runtime_error(msg);
}

using MessageDialogInitFn = void*(__thiscall*)(
    void* dialog, const NativeString* text, int style, int flag);

bool g_initSymbolPresent = false;
void* g_detour = nullptr;
void* g_fallbackSite = nullptr;
void* g_tableSite = nullptr;
std::wstring g_captured;
int g_dummyDialog = 0;
void* g_recordedReturn = nullptr;
volatile int g_siteMarker = 0;

void* __fastcall FakeOriginalInit(
    void* dialog, void*, const NativeString* text, int style, int flag)
{
    Check(dialog == &g_dummyDialog, "dialog pointer preserved");
    Check(style == 3 && flag == 1, "dialog style/flag arguments preserved");
    Check(GetLastError() == 12345u, "incoming last-error preserved across hook");
    wchar_t buf[1025]{};
    std::size_t len = 0;
    Check(sdgo::ui_localization::CopyNativeString(text, buf, &len),
          "valid NativeString received");
    g_captured.assign(buf, len);
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x13572468));
}

void* __fastcall CaptureReturnProbe(
    void*, void*, const NativeString*, int, int)
{
    g_recordedReturn = _ReturnAddress();
    return nullptr;
}

void* __cdecl MockSymbol(SdgoMod*, const char* name)
{
    if (std::strcmp(name, "ui_localization.message_dialog_init") == 0)
        return g_initSymbolPresent ? reinterpret_cast<void*>(&FakeOriginalInit) : nullptr;
    if (std::strcmp(name, "ui_localization.network_error_fallback_return") == 0)
        return g_fallbackSite;
    if (std::strcmp(name, "ui_localization.network_error_table_return") == 0)
        return g_tableSite;
    return nullptr;
}

int __cdecl MockHookCode(SdgoMod*, const char* name, void* detour, void** original)
{
    if (std::strcmp(name, "ui_localization.message_dialog_init") != 0) return 0;
    g_detour = detour;
    *original = reinterpret_cast<void*>(&FakeOriginalInit);
    return 1;
}

// Distinct side effects prevent MSVC /OPT:ICF from folding these callsites.
__declspec(noinline) void* CallAtVerifiedFallbackSite(
    volatile MessageDialogInitFn* fnSlot, const NativeString* text)
{
    g_siteMarker = 101;
    void* res = (*fnSlot)(&g_dummyDialog, text, 3, 1);
    g_siteMarker = 102;
    return res;
}

__declspec(noinline) void* CallAtVerifiedTableSite(
    volatile MessageDialogInitFn* fnSlot, const NativeString* text)
{
    g_siteMarker = 201;
    void* res = (*fnSlot)(&g_dummyDialog, text, 3, 1);
    g_siteMarker = 202;
    return res;
}

__declspec(noinline) void* CallAtUnverifiedSite(
    volatile MessageDialogInitFn* fnSlot, const NativeString* text)
{
    g_siteMarker = 301;
    void* res = (*fnSlot)(&g_dummyDialog, text, 3, 1);
    g_siteMarker = 302;
    return res;
}

} // namespace

int main()
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    try {
        Check(std::wstring_view(net::Translate(L"ERR_PICK_ITEMMACHINE_TYPE_2")) ==
                  L"本周期活动扭蛋抽取次数已达上限（未扣费）。",
              "translates ERR_PICK_ITEMMACHINE_TYPE_2");
        Check(std::wstring_view(net::Translate(L"ERR_PICK_ITEMMACHINE_TYPE_1")) ==
                  L"当前可抽取的机体已全部集齐（未扣费）。",
              "translates ERR_PICK_ITEMMACHINE_TYPE_1");
        Check(std::wstring_view(net::Translate(L"ERR_PICK_ITEMMACHINE_TYPE_3")) ==
                  L"当前无法抽取该扭蛋（未扣费）。",
              "translates ERR_PICK_ITEMMACHINE_TYPE_3");
        Check(std::wstring_view(net::Translate(L"ERR_PICK_EVENT_CAPSULE_ALREADY_USE")) ==
                  L"本周期活动扭蛋抽取次数已达上限（未扣费）。",
              "translates ERR_PICK_EVENT_CAPSULE_ALREADY_USE");
        Check(std::wstring_view(net::Translate(L"活动中的扭蛋机只能够使用一次.")) ==
                  L"本周期活动扭蛋抽取次数已达上限（未扣费）。",
              "translates legacy 6006 GDT once-per-event string");
        Check(std::wstring_view(net::Translate(L"ERR_PICK_CAPSULE_CREATE_UNIT3")) ==
                  L"当前可抽取的机体已全部集齐（未扣费）。",
              "translates ERR_PICK_CAPSULE_CREATE_UNIT3");
        Check(std::wstring_view(net::Translate(L"ERR_PICK_CAPSULE_CREATE_UNIT1")) ==
                  L"当前无法抽取该扭蛋（未扣费）。",
              "translates ERR_PICK_CAPSULE_CREATE_UNIT1");
        Check(std::wstring_view(net::Translate(L"ERR_PICK_CAPSULE_CREATE_UNIT2")) ==
                  L"当前无法抽取该扭蛋（未扣费）。",
              "translates ERR_PICK_CAPSULE_CREATE_UNIT2");
        Check(net::Translate(L"ERR_OTHER_UNRELATED") == nullptr,
              "preserves unrelated error text");

        SdgoApi api{};
        api.version = SDGO_API_VERSION;
        api.size = sizeof(api);
        api.Symbol = MockSymbol;
        api.HookCode = MockHookCode;
        SdgoMod* dummyMod = reinterpret_cast<SdgoMod*>(0x1);
        g_initSymbolPresent = false;
        g_fallbackSite = nullptr;
        g_tableSite = nullptr;
        Check(net::Install(&api, dummyMod), "succeeds without dialog symbol");

        const NativeString rawFallback = ViewNativeString(L"ERR_PICK_ITEMMACHINE_TYPE_2");
        const NativeString rawPool = ViewNativeString(L"ERR_PICK_ITEMMACHINE_TYPE_1");
        const NativeString rawTable = ViewNativeString(L"活动中的扭蛋机只能够使用一次.");

        volatile MessageDialogInitFn probeFn =
            reinterpret_cast<MessageDialogInitFn>(&CaptureReturnProbe);
        CallAtVerifiedFallbackSite(&probeFn, &rawFallback);
        g_fallbackSite = g_recordedReturn;
        CallAtVerifiedTableSite(&probeFn, &rawTable);
        g_tableSite = g_recordedReturn;
        Check(g_fallbackSite && g_tableSite && g_fallbackSite != g_tableSite,
              "captured distinct callsite return addresses");

        g_initSymbolPresent = true;
        Check(net::Install(&api, dummyMod) && g_detour != nullptr,
              "installs dialog hook with verified sites");
        net::Activate();

        volatile MessageDialogInitFn hookedFn =
            reinterpret_cast<MessageDialogInitFn>(g_detour);

        SetLastError(12345u);
        void* returned = CallAtVerifiedFallbackSite(&hookedFn, &rawFallback);
        Check(returned == reinterpret_cast<void*>(0x13572468),
              "returns CMessageDialog::Init pointer from fallback site");
        Check(g_captured == L"本周期活动扭蛋抽取次数已达上限（未扣费）。",
              "fallback site translates ERR_PICK_ITEMMACHINE_TYPE_2");

        SetLastError(12345u);
        CallAtVerifiedFallbackSite(&hookedFn, &rawPool);
        Check(g_captured == L"当前可抽取的机体已全部集齐（未扣费）。",
              "fallback site translates ERR_PICK_ITEMMACHINE_TYPE_1");

        SetLastError(12345u);
        CallAtVerifiedTableSite(&hookedFn, &rawTable);
        Check(g_captured == L"本周期活动扭蛋抽取次数已达上限（未扣费）。",
              "table site translates legacy 6006 once-per-event string");

        SetLastError(12345u);
        CallAtUnverifiedSite(&hookedFn, &rawFallback);
        Check(g_captured == L"ERR_PICK_ITEMMACHINE_TYPE_2",
              "unverified caller passes original text through");

        net::Deactivate();
        SetLastError(12345u);
        CallAtVerifiedFallbackSite(&hookedFn, &rawFallback);
        Check(g_captured == L"ERR_PICK_ITEMMACHINE_TYPE_2",
              "deactivated hook passes original text through");

        std::puts("ui_localization_network_error_test passed");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ERROR: %s\n", e.what());
        return 1;
    }
}
