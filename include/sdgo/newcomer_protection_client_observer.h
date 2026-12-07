#pragma once
#include <cstdint>

#define SDGO_NEWCOMER_PROTECTION_CLIENT_STATUS_EXPORT "SdgoNewcomerProtectionClientGetStatusV1"

struct SdgoNewcomerProtectionClientStatusV1 {
    std::uint32_t size;
    std::uint32_t version;
    std::uint32_t generation;
    std::uint32_t human_slots;
    std::uint32_t apply_calls;
    std::uint32_t deck_calls;
    std::uint32_t form_restores;
    std::uint32_t last_pilot;
    std::uint32_t last_object;
    std::uint32_t last_unit_id;
    std::uint32_t last_advertised_max_hp;
    std::uint32_t last_native_max_hp;
    std::uint32_t live_pilot;
    std::uint32_t live_object;
    std::uint32_t live_current_hp;
    std::uint32_t live_max_hp;
};

typedef int(__cdecl* SdgoNewcomerProtectionClientStatusV1Fn)(SdgoNewcomerProtectionClientStatusV1*);
