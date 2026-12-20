#include <windows.h>
#include <cwchar>
#include "sdgo/sdgo_api.h"

namespace {
struct Statement {
    const char* symbol;
    const wchar_t* expected;
    const wchar_t* replacement;
    void* original;
};
Statement statements[] = {
    {"quest_gifts.check", L"{ call sp_CheckQuestRewardPossible(?,?,?)}",
     L"{ call dbo.sdgo_QuestGiftCheck(?,?,?)}", nullptr},
    {"quest_gifts.give", L"{ call sp_GiveQuestReward(?,?,?,?,?,?,?,?,?)}",
     L"{ call dbo.sdgo_QuestGiftGive(?,?,?,?,?,?,?,?,?)}", nullptr}
};
}

SDGO_MOD_ENTRY {
    for (const auto& entry : statements) {
        auto* slot = static_cast<const wchar_t**>(api->Symbol(mod, entry.symbol));
        if (!slot || !*slot || std::wcscmp(*slot, entry.expected) != 0) {
            api->Log(mod, SDGO_LOG_ERROR, "unexpected World quest binding %s", entry.symbol);
            return 0;
        }
    }
    // The loader rolls both slots back if loading fails. Never replace a
    // stock stored procedure, or interpret a client-supplied prize or count.
    for (auto& entry : statements) {
        if (!api->HookSlot(mod, entry.symbol, const_cast<wchar_t*>(entry.replacement), &entry.original))
            return 0;
    }
    api->Log(mod, SDGO_LOG_INFO, "quest gift routes active for World check and submission");
    return 1;
}
