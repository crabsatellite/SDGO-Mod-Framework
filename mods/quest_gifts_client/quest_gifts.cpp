#include <windows.h>
#include "sdgo/sdgo_api.h"
#include "gift_display.h"

namespace {
using namespace sdgo::quest_gifts;
using Lookup = uint8_t(__cdecl*)(const uint8_t**, uint32_t);
using Data = void*(__cdecl*)();
using Find = uint8_t(__thiscall*)(void*, const uint8_t**, int, int, char);
using Claim = void(__thiscall*)(uint8_t*, const uint8_t*);
using Refresh = void(__thiscall*)(uint8_t*);
Claim claim = nullptr;
Refresh refresh = nullptr;
Lookup original = nullptr;
Data data = nullptr;
Find find = nullptr;
const SdgoApi* logApi = nullptr;
SdgoMod* logMod = nullptr;

// The success reply identifies the gift (64 bits). The native page
// compares it to the message number (32 bits), so a valid grant can leave
// a stale button. Preserve native processing and repaint the exact gift.
void __fastcall OnClaim(uint8_t* service, void*, const uint8_t* reply) {
    uint64_t gift = 0;
    std::memcpy(&gift, reply+6, sizeof(gift));
    claim(service, reply);
    if (Id(service+0x15c)!=1) return;
    uint8_t *begin=nullptr, *end=nullptr;
    std::memcpy(&begin, service+0x170, sizeof(begin));
    std::memcpy(&end, service+0x174, sizeof(end));
    if (MarkAcknowledged(begin, end, gift)) refresh(service);
}

// The native callers consume title and icon synchronously on the UI thread.
// The pointer never enters the shared grid or the store's product catalog.
uint8_t __cdecl Display(const uint8_t** out, uint32_t product) {
    const auto id = Category(product);
    if (!id) return original(out, product);
    if (!out) return 0;
    *out = nullptr;
    thread_local Product row{};
    const uint8_t* item = nullptr;
    void* grid = data();
    if (!grid || !find(grid, &item, id, 0x22, 0) || !Build(row, product, item)) {
        logApi->Log(logMod, SDGO_LOG_ERROR,
                    "storage: missing or invalid quest reward category=%u product=%u", id, product);
        return 0;
    }
    *out = row.data();
    return 1;
}
}

SDGO_MOD_ENTRY {
    logApi = api;
    logMod = mod;
    data = reinterpret_cast<Data>(api->Symbol(mod, "grid.data"));
    find = reinterpret_cast<Find>(api->Symbol(mod, "grid.find"));
    refresh = reinterpret_cast<Refresh>(api->Symbol(mod, "quest_gifts.refresh"));
    return data && find && refresh && api->HookCode(mod, "quest_gifts.claim",
        reinterpret_cast<void*>(&OnClaim), reinterpret_cast<void**>(&claim)) &&
        api->HookCode(mod, "quest_gifts.display",
        reinterpret_cast<void*>(&Display), reinterpret_cast<void**>(&original));
}
