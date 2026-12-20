#pragma once
#include <array>
#include <cstdint>
#include <cstring>

namespace sdgo::quest_gifts {
// Keep item IDs out of the native store's product namespace.
constexpr uint32_t kTag = 0x5A000000u;
constexpr uint32_t Category(uint32_t product) {
    const auto id = product & 0xffffffu;
    return (product & 0xff000000u) == kTag && id && id <= 9999999 ? id : 0;
}

using Product = std::array<uint8_t, 1279>;

inline uint32_t Id(const uint8_t* record) {
    uint32_t id = 0;
    std::memcpy(&id, record, sizeof(id));
    return id;
}

inline bool CopyField(uint8_t* to, const uint8_t* from) {
    for (size_t i=0; i<50; ++i) {
        if (from[2*i] || from[2*i+1]) continue;
        if (!i) return false;
        std::memcpy(to, from, 2*i);
        return true;
    }
    return false;
}

// A storage display record has no price or purchase route. Construct only
// the fields read by the native gift UI, with bounded UTF-16 copies.
inline bool Build(Product& row, uint32_t product, const uint8_t* category) {
    row.fill(0);
    if (!category || !Category(product) || Id(category)!=Category(product)) return false;
    std::memcpy(row.data()+5, &product, sizeof(product));
    return CopyField(row.data()+9, category+5) && CopyField(row.data()+0x36f, category+114);
}
constexpr size_t kEntryBytes = 402;
inline bool MarkAcknowledged(uint8_t* first, uint8_t* end, uint64_t gift) {
    const auto begin = reinterpret_cast<uintptr_t>(first);
    const auto limit = reinterpret_cast<uintptr_t>(end);
    if (!gift || !begin || limit < begin || limit-begin > kEntryBytes*5 ||
        (limit-begin)%kEntryBytes) return false;
    uint8_t* target = nullptr;
    for (auto* p=first; p!=end; p+=kEntryBytes) {
        uint64_t id = 0;
        std::memcpy(&id, p+0x166, sizeof(id));
        if (id != gift) continue;
        if (target || !Category(Id(p+0x16e)) || !Id(p)) return false;
        target = p;
    }
    if (!target || target[0x157] || target[0x156]>1) return false;
    target[0x156]=1;
    return true;
}
} // namespace sdgo::quest_gifts
