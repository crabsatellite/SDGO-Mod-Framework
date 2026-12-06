#include <windows.h>

#include <array>
#include <cstdint>
#include <cstring>
#include "sdgo/sdgo_api.h"

namespace {
using AllocFn = void*(__cdecl*)(std::uint32_t);
using FreeFn = void(__cdecl*)(void*);
using DecryptFn = int(__thiscall*)(void*, std::uint32_t, std::uint32_t, const std::uint8_t*, std::uint8_t*);

struct Registers {
    std::uint32_t edi, esi, ebp, savedEsp, ebx, edx, ecx, eax, flags;
};
static_assert(sizeof(void*) == 4, "x86 host required");

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
SRWLOCK g_poolLock = SRWLOCK_INIT;
AllocFn g_origAlloc = nullptr;
FreeFn g_origFree = nullptr;
DecryptFn g_origDecrypt65 = nullptr;
DecryptFn g_origDecrypt66 = nullptr;
std::uint8_t* g_sharedDecryptBuf = nullptr;
void* g_origAfterDecrypt65 = nullptr;
void* g_origAfterDecrypt66 = nullptr;
alignas(16) const std::uint32_t g_defaultMxcsr = 0x1F80;

constexpr std::size_t kDecryptBufferBytes = 0x8000;
std::uint8_t* ThreadDecryptBuffer() noexcept {
    thread_local alignas(16) std::array<std::uint8_t, kDecryptBufferBytes> buffer{};
    return buffer.data();
}

void* __cdecl GuardedAllocSendBuffer(std::uint32_t size) {
    AcquireSRWLockExclusive(&g_poolLock);
    void* result = g_origAlloc(size);
    ReleaseSRWLockExclusive(&g_poolLock);
    return result;
}

void __cdecl GuardedFreeSendBuffer(void* buffer) {
    AcquireSRWLockExclusive(&g_poolLock);
    g_origFree(buffer);
    ReleaseSRWLockExclusive(&g_poolLock);
}

int __fastcall GuardedDecrypt65(
    void* self, void*, std::uint32_t a1, std::uint32_t a2, const std::uint8_t* src, std::uint8_t* dst) {
    if (g_sharedDecryptBuf && dst == g_sharedDecryptBuf) {
        dst = ThreadDecryptBuffer();
    }
    return g_origDecrypt65(self, a1, a2, src, dst);
}

int __fastcall GuardedDecrypt66(
    void* self, void*, std::uint32_t a1, std::uint32_t a2, const std::uint8_t* src, std::uint8_t* dst) {
    if (g_sharedDecryptBuf && dst == g_sharedDecryptBuf) {
        dst = ThreadDecryptBuffer();
    }
    return g_origDecrypt66(self, a1, a2, src, dst);
}

void __cdecl PatchRecvClientBufferPointer(const Registers* registers) noexcept {
    const DWORD lastError = GetLastError();
    __try {
        if (registers && g_sharedDecryptBuf) {
            auto** slot = reinterpret_cast<std::uint8_t**>(registers->ebp - 0x1C);
            if (*slot == g_sharedDecryptBuf) {
                *slot = ThreadDecryptBuffer();
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    SetLastError(lastError);
}

#define DECRYPT_SITE_THUNK(name, orig) \
__declspec(naked) void name() { \
    __asm { pushfd } \
    __asm { pushad } \
    __asm { mov eax, esp } \
    __asm { sub esp, 0x210 } \
    __asm { and esp, 0xfffffff0 } \
    __asm { mov [esp + 0x200], eax } \
    __asm { fxsave [esp] } \
    __asm { fninit } \
    __asm { ldmxcsr dword ptr [g_defaultMxcsr] } \
    __asm { cld } \
    __asm { push eax } \
    __asm { call PatchRecvClientBufferPointer } \
    __asm { add esp, 4 } \
    __asm { fxrstor [esp] } \
    __asm { mov esp, [esp + 0x200] } \
    __asm { popad } \
    __asm { popfd } \
    __asm { jmp dword ptr [orig] } \
}

DECRYPT_SITE_THUNK(AfterDecrypt65Site, g_origAfterDecrypt65)
DECRYPT_SITE_THUNK(AfterDecrypt66Site, g_origAfterDecrypt66)
#undef DECRYPT_SITE_THUNK
} // namespace

SDGO_MOD_ENTRY {
    if (!api || api->version != SDGO_API_VERSION ||
        api->size < offsetof(SdgoApi, HookSite) + sizeof(api->HookSite) ||
        !api->Symbol || !api->HookCode || !api->HookSite || !api->Log) {
        return 0;
    }
    g_api = api;
    g_mod = mod;
    if (!api->HookCode(mod, "net_safety.alloc_send_buffer",
            reinterpret_cast<void*>(&GuardedAllocSendBuffer), reinterpret_cast<void**>(&g_origAlloc)) ||
        !api->HookCode(mod, "net_safety.free_send_buffer",
            reinterpret_cast<void*>(&GuardedFreeSendBuffer), reinterpret_cast<void**>(&g_origFree))) {
        return 0;
    }
    bool agentDecryptGuarded = false;
    if (api->host_key && std::strcmp(api->host_key, "AgentServer-548A86BC-000D7000") == 0) {
        g_sharedDecryptBuf = static_cast<std::uint8_t*>(api->Symbol(mod, "net_safety.agent_shared_decrypt_buf"));
        if (!g_sharedDecryptBuf ||
            !api->HookCode(mod, "net_safety.agent_decrypt_65",
                reinterpret_cast<void*>(&GuardedDecrypt65), reinterpret_cast<void**>(&g_origDecrypt65)) ||
            !api->HookCode(mod, "net_safety.agent_decrypt_66",
                reinterpret_cast<void*>(&GuardedDecrypt66), reinterpret_cast<void**>(&g_origDecrypt66)) ||
            !api->HookSite(mod, "net_safety.agent_after_decrypt_65",
                reinterpret_cast<void*>(&AfterDecrypt65Site), &g_origAfterDecrypt65) ||
            !api->HookSite(mod, "net_safety.agent_after_decrypt_66",
                reinterpret_cast<void*>(&AfterDecrypt66Site), &g_origAfterDecrypt66)) {
            return 0;
        }
        agentDecryptGuarded = true;
    }
    api->Log(mod, SDGO_LOG_INFO, "server network safety ready (pool lock%s)",
        agentDecryptGuarded ? ", per-thread Agent decrypt buffer" : "");
    return 1;
}
