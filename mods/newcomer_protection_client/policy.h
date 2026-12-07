// Pure battle-start parsing and 32-bit HP resolution for newcomer_protection_client.
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace sdgo::newcomer_client {
constexpr std::uint16_t kPacketBattleStart = 0x06C3;
constexpr std::size_t kStartPacketMinBytes = 0xCD4;
constexpr std::size_t kStartSlotsOffset = 0x20;
constexpr std::size_t kStartSlotStride = 0x10F;
constexpr std::size_t kStartSlotUnitsOffset = 0x0C;
constexpr std::size_t kStartSlotUnitBlocksOffset = 0x0E;
constexpr std::size_t kStartUnitBlockStride = 0x32;
constexpr std::size_t kStartUnitMaxHpOffset = 0x04;
constexpr std::size_t kMaxSlots = 12;
constexpr std::size_t kMaxDeckSlots = 4;
constexpr std::uint32_t kAiPilotBit = 0x80000000u;
constexpr std::uint32_t kMaxSafeHp = 0x7FFFFFFFu;

template <class T>
inline T Read(const void* base, std::ptrdiff_t offset) noexcept {
    T value{};
    std::memcpy(&value, static_cast<const std::uint8_t*>(base) + offset, sizeof(value));
    return value;
}

template <class T>
inline void Write(void* base, std::ptrdiff_t offset, T value) noexcept {
    std::memcpy(static_cast<std::uint8_t*>(base) + offset, &value, sizeof(value));
}

struct HumanStartSlot {
    std::uint32_t pilotId = 0;
    std::uint8_t deckUnits = 0;
    std::array<std::uint32_t, kMaxDeckSlots> unitId{};
    std::array<std::uint32_t, kMaxDeckSlots> maxHp{};
};

struct BattleStartState {
    std::uint32_t generation = 0;
    std::uint32_t humanSlots = 0;
    const void* lastPacketPtr = nullptr;
    bool generationConsumed = false;
    std::array<std::uint8_t, kMaxSlots * kStartSlotStride> lastRawSlots{};
    std::array<HumanStartSlot, kMaxSlots> slots{};

    void Reset() noexcept {
        generation = 0;
        humanSlots = 0;
        lastPacketPtr = nullptr;
        generationConsumed = false;
        lastRawSlots.fill(0);
        slots = {};
    }

    bool ParsePacket(const std::uint8_t* packet) noexcept {
        if (!packet) return false;
        const std::uint8_t* rawBegin = packet + kStartSlotsOffset;
        if (generation != 0 && !generationConsumed &&
            std::memcmp(rawBegin, lastRawSlots.data(), lastRawSlots.size()) == 0) {
            lastPacketPtr = packet;
            return false;
        }
        std::memcpy(lastRawSlots.data(), rawBegin, lastRawSlots.size());
        lastPacketPtr = packet;
        generationConsumed = false;
        if (++generation == 0) ++generation;
        humanSlots = 0;
        slots = {};
        for (std::size_t slotIndex = 0; slotIndex < kMaxSlots; ++slotIndex) {
            const std::uint8_t* entry = rawBegin + slotIndex * kStartSlotStride;
            const std::uint32_t pilotId = Read<std::uint32_t>(entry, 0);
            if (!pilotId || (pilotId & kAiPilotBit)) continue;
            HumanStartSlot slot;
            slot.pilotId = pilotId;
            slot.deckUnits = entry[kStartSlotUnitsOffset];
            for (std::size_t d = 0; d < kMaxDeckSlots; ++d) {
                const std::uint8_t* block = entry + kStartSlotUnitBlocksOffset + d * kStartUnitBlockStride;
                slot.unitId[d] = Read<std::uint32_t>(block, 0);
                slot.maxHp[d] = Read<std::uint32_t>(block, kStartUnitMaxHpOffset);
            }
            slots[humanSlots++] = slot;
        }
        return humanSlots > 0;
    }

    const HumanStartSlot* FindPilot(std::uint32_t pilotId) const noexcept {
        if (!pilotId || (pilotId & kAiPilotBit) || !generation) return nullptr;
        for (std::uint32_t i = 0; i < humanSlots; ++i) {
            if (slots[i].pilotId == pilotId) return &slots[i];
        }
        return nullptr;
    }
};

inline std::uint32_t ResolveAdvertisedMaxHp(const HumanStartSlot& slot,
                                            int deckSize,
                                            int deckIndex,
                                            std::uint32_t currentUnitId) noexcept {
    auto validHp = [](std::uint32_t hp) noexcept -> std::uint32_t {
        return (hp > 0 && hp <= kMaxSafeHp) ? hp : 0;
    };
    if (slot.deckUnits >= 1 && slot.deckUnits <= kMaxDeckSlots) {
        if (deckSize >= 1 && deckSize <= static_cast<int>(kMaxDeckSlots)) {
            if (deckIndex >= 0 && deckIndex < static_cast<int>(slot.deckUnits) &&
                deckIndex < deckSize) {
                return validHp(slot.maxHp[static_cast<std::size_t>(deckIndex)]);
            }
            return 0;
        }
        if (currentUnitId != 0) {
            for (std::size_t i = 0; i < slot.deckUnits; ++i) {
                if (slot.unitId[i] == currentUnitId) {
                    const std::uint32_t hp = validHp(slot.maxHp[i]);
                    if (hp) return hp;
                }
            }
        }
        return validHp(slot.maxHp[0]);
    }
    if (currentUnitId != 0) {
        for (std::size_t i = 0; i < kMaxDeckSlots; ++i) {
            if (slot.unitId[i] == currentUnitId) {
                const std::uint32_t hp = validHp(slot.maxHp[i]);
                if (hp) return hp;
            }
        }
    }
    for (std::size_t i = 0; i < kMaxDeckSlots; ++i) {
        const std::uint32_t hp = validHp(slot.maxHp[i]);
        if (hp) return hp;
    }
    return 0;
}
} // namespace sdgo::newcomer_client
