#pragma once

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace sdgo::unit_scripts {

constexpr std::uint32_t kFormatMagic = 0x53474453u; // "SDGS" little-endian
constexpr std::uint32_t kFormatVersion = 1u;
constexpr std::uint32_t kMaxEntries = 256u;
constexpr std::uint32_t kMaxUnitIdsPerEntry = 16u;
constexpr std::uint32_t kMaxAuxWeaponsPerEntry = 32u;
constexpr std::uint32_t kMaxScriptIdBytes = 64u;
constexpr std::uint32_t kMaxScriptBytes = 64u * 1024u;
constexpr std::size_t kMaxBundleBytes = 2u * 1024u * 1024u;

constexpr std::uint8_t kSideClient = 0x01u;
constexpr std::uint8_t kSideServer = 0x02u;
constexpr std::uint8_t kSideBoth = kSideClient | kSideServer;

#pragma pack(push, 1)
struct BundleHeader {
    std::uint32_t magic;
    std::uint32_t version;
    std::uint32_t catalogHash;
    std::uint32_t entryCount;
    std::uint32_t payloadBytes;
    std::uint32_t payloadHash;
};

struct EntryHeader {
    std::uint16_t scriptIdBytes;
    std::uint8_t sideFlags;
    std::uint8_t reserved;
    std::uint16_t unitIdCount;
    std::uint16_t auxWeaponCount;
    std::uint32_t sourceBytes;
    std::uint32_t flags;
};
#pragma pack(pop)

static_assert(sizeof(BundleHeader) == 24, "BundleHeader must be 24 bytes");
static_assert(sizeof(EntryHeader) == 16, "EntryHeader must be 16 bytes");

inline std::uint32_t HashBytes(const void* data, std::size_t size) noexcept {
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::uint32_t h = 2166136261u;
    for (std::size_t i = 0; i < size; ++i) {
        h ^= static_cast<std::uint32_t>(bytes[i]);
        h *= 16777619u;
    }
    return h;
}

inline bool IsValidScriptId(const std::string& id) noexcept {
    if (id.empty() || id.size() > kMaxScriptIdBytes) return false;
    for (unsigned char ch : id) {
        const bool ok =
            (ch >= 'a' && ch <= 'z') ||
            (ch >= '0' && ch <= '9') ||
            ch == '_' || ch == '-' || ch == '.';
        if (!ok) return false;
    }
    return true;
}

inline bool IsValidUtf8WithoutNul(const std::string& text) noexcept {
    const auto* p = reinterpret_cast<const std::uint8_t*>(text.data());
    const std::size_t n = text.size();
    std::size_t i = 0;
    while (i < n) {
        const std::uint8_t c = p[i];
        if (c == 0) return false;
        if (c < 0x80u) {
            ++i;
        } else if ((c & 0xE0u) == 0xC0u) {
            if (i + 1 >= n || (p[i + 1] & 0xC0u) != 0x80u) return false;
            const std::uint32_t cp = ((c & 0x1Fu) << 6) | (p[i + 1] & 0x3Fu);
            if (cp < 0x80u) return false;
            i += 2;
        } else if ((c & 0xF0u) == 0xE0u) {
            if (i + 2 >= n || (p[i + 1] & 0xC0u) != 0x80u || (p[i + 2] & 0xC0u) != 0x80u) return false;
            const std::uint32_t cp = ((c & 0x0Fu) << 12) | ((p[i + 1] & 0x3Fu) << 6) | (p[i + 2] & 0x3Fu);
            if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
            i += 3;
        } else if ((c & 0xF8u) == 0xF0u) {
            if (i + 3 >= n || (p[i + 1] & 0xC0u) != 0x80u ||
                (p[i + 2] & 0xC0u) != 0x80u || (p[i + 3] & 0xC0u) != 0x80u) return false;
            const std::uint32_t cp = ((c & 0x07u) << 18) | ((p[i + 1] & 0x3Fu) << 12) |
                                     ((p[i + 2] & 0x3Fu) << 6) | (p[i + 3] & 0x3Fu);
            if (cp < 0x10000u || cp > 0x10FFFFu) return false;
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

struct ScriptEntry {
    std::string scriptId;
    std::uint8_t sideFlags = 0;
    std::uint32_t flags = 0;
    std::vector<std::uint32_t> unitIds;
    std::vector<std::uint32_t> auxWeaponIds;
    std::string source;

    bool SupportsSide(std::uint8_t sideMask) const noexcept {
        return (sideFlags & sideMask) != 0;
    }

    bool HasUnitId(std::uint32_t unitId) const noexcept {
        return std::binary_search(unitIds.begin(), unitIds.end(), unitId);
    }

    bool HasAuxWeapon(std::uint32_t weaponId) const noexcept {
        return std::binary_search(auxWeaponIds.begin(), auxWeaponIds.end(), weaponId);
    }
};

struct ScriptBundle {
    std::uint32_t catalogHash = 0;
    std::uint32_t payloadHash = 0;
    std::vector<ScriptEntry> entries;
    std::unordered_map<std::uint32_t, std::size_t> clientUnitIndex;
    std::unordered_map<std::uint32_t, std::size_t> serverUnitIndex;

    void Clear() {
        catalogHash = 0;
        payloadHash = 0;
        entries.clear();
        clientUnitIndex.clear();
        serverUnitIndex.clear();
    }

    bool Empty() const noexcept {
        return entries.empty();
    }

    const ScriptEntry* FindForUnit(std::uint32_t unitId, std::uint8_t sideMask) const noexcept {
        const auto& index = (sideMask == kSideServer) ? serverUnitIndex : clientUnitIndex;
        const auto it = index.find(unitId);
        return it == index.end() ? nullptr : &entries[it->second];
    }

    bool Parse(const std::vector<std::uint8_t>& raw, std::string& error,
               std::uint32_t expectedCatalogHash = 0) {
        Clear();
        error.clear();
        if (raw.size() < sizeof(BundleHeader) || raw.size() > kMaxBundleBytes) {
            error = "unit-scripts bundle size is out of bounds";
            return false;
        }
        BundleHeader hdr{};
        std::memcpy(&hdr, raw.data(), sizeof(hdr));
        if (hdr.magic != kFormatMagic || hdr.version != kFormatVersion) {
            error = "unit-scripts bundle magic or version is unsupported";
            return false;
        }
        if (expectedCatalogHash != 0 && hdr.catalogHash != 0 && hdr.catalogHash != expectedCatalogHash) {
            error = "unit-scripts bundle catalogHash mismatch";
            return false;
        }
        if (hdr.entryCount > kMaxEntries) {
            error = "unit-scripts bundle entry count exceeds bound";
            return false;
        }
        if (raw.size() - sizeof(BundleHeader) != hdr.payloadBytes) {
            error = "unit-scripts bundle payload size mismatch";
            return false;
        }
        const std::uint8_t* payload = raw.data() + sizeof(BundleHeader);
        if (HashBytes(payload, hdr.payloadBytes) != hdr.payloadHash) {
            error = "unit-scripts bundle payloadHash verification failed";
            return false;
        }

        std::size_t offset = 0;
        std::unordered_set<std::string> seenIds;
        entries.reserve(hdr.entryCount);

        for (std::uint32_t i = 0; i < hdr.entryCount; ++i) {
            if (hdr.payloadBytes - offset < sizeof(EntryHeader)) {
                error = "unit-scripts entry header truncated";
                Clear();
                return false;
            }
            EntryHeader eh{};
            std::memcpy(&eh, payload + offset, sizeof(eh));
            offset += sizeof(eh);

            if (eh.scriptIdBytes == 0 || eh.scriptIdBytes > kMaxScriptIdBytes ||
                (eh.sideFlags & ~kSideBoth) != 0 || eh.sideFlags == 0 || eh.reserved != 0 ||
                eh.flags != 0 || eh.unitIdCount == 0 || eh.unitIdCount > kMaxUnitIdsPerEntry ||
                eh.auxWeaponCount > kMaxAuxWeaponsPerEntry ||
                eh.sourceBytes == 0 || eh.sourceBytes > kMaxScriptBytes) {
                error = "unit-scripts entry header fields are invalid";
                Clear();
                return false;
            }
            const std::size_t bodyBytes =
                static_cast<std::size_t>(eh.scriptIdBytes) +
                static_cast<std::size_t>(eh.unitIdCount) * sizeof(std::uint32_t) +
                static_cast<std::size_t>(eh.auxWeaponCount) * sizeof(std::uint32_t) +
                static_cast<std::size_t>(eh.sourceBytes);
            if (hdr.payloadBytes - offset < bodyBytes) {
                error = "unit-scripts entry payload truncated";
                Clear();
                return false;
            }

            ScriptEntry entry;
            entry.sideFlags = eh.sideFlags;
            entry.flags = eh.flags;
            entry.scriptId.assign(reinterpret_cast<const char*>(payload + offset), eh.scriptIdBytes);
            offset += eh.scriptIdBytes;
            if (!IsValidScriptId(entry.scriptId) || !seenIds.insert(entry.scriptId).second) {
                error = "unit-scripts scriptId is invalid or duplicated";
                Clear();
                return false;
            }

            entry.unitIds.resize(eh.unitIdCount);
            std::memcpy(entry.unitIds.data(), payload + offset, eh.unitIdCount * sizeof(std::uint32_t));
            offset += eh.unitIdCount * sizeof(std::uint32_t);
            for (std::size_t u = 0; u < entry.unitIds.size(); ++u) {
                if (entry.unitIds[u] == 0 || (u > 0 && entry.unitIds[u] <= entry.unitIds[u - 1])) {
                    error = "unit-scripts unitIds must be strictly increasing positive integers";
                    Clear();
                    return false;
                }
            }

            entry.auxWeaponIds.resize(eh.auxWeaponCount);
            if (eh.auxWeaponCount > 0) {
                std::memcpy(entry.auxWeaponIds.data(), payload + offset, eh.auxWeaponCount * sizeof(std::uint32_t));
                offset += eh.auxWeaponCount * sizeof(std::uint32_t);
                for (std::size_t w = 0; w < entry.auxWeaponIds.size(); ++w) {
                    if (entry.auxWeaponIds[w] == 0 || (w > 0 && entry.auxWeaponIds[w] <= entry.auxWeaponIds[w - 1])) {
                        error = "unit-scripts auxWeaponIds must be strictly increasing positive integers";
                        Clear();
                        return false;
                    }
                }
            }

            entry.source.assign(reinterpret_cast<const char*>(payload + offset), eh.sourceBytes);
            offset += eh.sourceBytes;
            if (!IsValidUtf8WithoutNul(entry.source)) {
                error = "unit-scripts source must be valid UTF-8 without NUL bytes";
                Clear();
                return false;
            }

            const std::size_t idx = entries.size();
            for (std::uint32_t uid : entry.unitIds) {
                if ((entry.sideFlags & kSideClient) != 0) {
                    if (!clientUnitIndex.emplace(uid, idx).second) {
                        error = "unit-scripts assigns multiple client scripts to the same unitId";
                        Clear();
                        return false;
                    }
                }
                if ((entry.sideFlags & kSideServer) != 0) {
                    if (!serverUnitIndex.emplace(uid, idx).second) {
                        error = "unit-scripts assigns multiple server scripts to the same unitId";
                        Clear();
                        return false;
                    }
                }
            }
            entries.push_back(std::move(entry));
        }

        if (offset != hdr.payloadBytes) {
            error = "unit-scripts bundle has trailing payload bytes";
            Clear();
            return false;
        }
        catalogHash = hdr.catalogHash;
        payloadHash = hdr.payloadHash;
        return true;
    }

    bool LoadFile(const std::wstring& path, std::string& error,
                  std::uint32_t expectedCatalogHash = 0) {
        Clear();
        error.clear();
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            error = "cannot open unit-scripts bundle";
            return false;
        }
        BY_HANDLE_FILE_INFORMATION info{};
        LARGE_INTEGER size{};
        const bool okMeta = GetFileInformationByHandle(file, &info) && GetFileSizeEx(file, &size) &&
                            !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) &&
                            size.QuadPart >= static_cast<LONGLONG>(sizeof(BundleHeader)) &&
                            size.QuadPart <= static_cast<LONGLONG>(kMaxBundleBytes);
        std::vector<std::uint8_t> raw;
        bool okRead = false;
        if (okMeta) {
            raw.resize(static_cast<std::size_t>(size.QuadPart));
            DWORD got = 0;
            okRead = ReadFile(file, raw.data(), static_cast<DWORD>(raw.size()), &got, nullptr) &&
                     got == raw.size();
        }
        CloseHandle(file);
        if (!okMeta || !okRead) {
            error = "unit-scripts bundle file metadata or read failed";
            return false;
        }
        return Parse(raw, error, expectedCatalogHash);
    }

    bool MergeFrom(const ScriptBundle& other, std::string& error) {
        error.clear();
        std::unordered_set<std::string> seen;
        for (const auto& existing : entries) seen.insert(existing.scriptId);
        for (const auto& incoming : other.entries) {
            if (seen.count(incoming.scriptId) != 0) {
                error = "duplicate unit script id across scopes: " + incoming.scriptId;
                return false;
            }
            for (std::uint32_t uid : incoming.unitIds) {
                if ((incoming.sideFlags & kSideClient) != 0 && clientUnitIndex.count(uid) != 0) {
                    error = "overlapping client script unitId across scopes";
                    return false;
                }
                if ((incoming.sideFlags & kSideServer) != 0 && serverUnitIndex.count(uid) != 0) {
                    error = "overlapping server script unitId across scopes";
                    return false;
                }
            }
        }
        for (const auto& incoming : other.entries) {
            const std::size_t idx = entries.size();
            entries.push_back(incoming);
            for (std::uint32_t uid : incoming.unitIds) {
                if ((incoming.sideFlags & kSideClient) != 0) clientUnitIndex[uid] = idx;
                if ((incoming.sideFlags & kSideServer) != 0) serverUnitIndex[uid] = idx;
            }
        }
        return true;
    }
};

inline std::vector<std::uint8_t> EncodeBundle(const std::vector<ScriptEntry>& entries,
                                              std::uint32_t catalogHash = 0) {
    std::vector<std::uint8_t> payload;
    for (const auto& entry : entries) {
        EntryHeader eh{};
        eh.scriptIdBytes = static_cast<std::uint16_t>(entry.scriptId.size());
        eh.sideFlags = entry.sideFlags;
        eh.reserved = 0;
        eh.unitIdCount = static_cast<std::uint16_t>(entry.unitIds.size());
        eh.auxWeaponCount = static_cast<std::uint16_t>(entry.auxWeaponIds.size());
        eh.sourceBytes = static_cast<std::uint32_t>(entry.source.size());
        eh.flags = entry.flags;

        const auto appendBytes = [&payload](const void* p, std::size_t n) {
            const auto* b = static_cast<const std::uint8_t*>(p);
            payload.insert(payload.end(), b, b + n);
        };
        appendBytes(&eh, sizeof(eh));
        appendBytes(entry.scriptId.data(), entry.scriptId.size());
        if (!entry.unitIds.empty()) {
            appendBytes(entry.unitIds.data(), entry.unitIds.size() * sizeof(std::uint32_t));
        }
        if (!entry.auxWeaponIds.empty()) {
            appendBytes(entry.auxWeaponIds.data(), entry.auxWeaponIds.size() * sizeof(std::uint32_t));
        }
        appendBytes(entry.source.data(), entry.source.size());
    }
    BundleHeader hdr{};
    hdr.magic = kFormatMagic;
    hdr.version = kFormatVersion;
    hdr.catalogHash = catalogHash;
    hdr.entryCount = static_cast<std::uint32_t>(entries.size());
    hdr.payloadBytes = static_cast<std::uint32_t>(payload.size());
    hdr.payloadHash = HashBytes(payload.data(), payload.size());

    std::vector<std::uint8_t> out(sizeof(hdr) + payload.size());
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    if (!payload.empty()) {
        std::memcpy(out.data() + sizeof(hdr), payload.data(), payload.size());
    }
    return out;
}

} // namespace sdgo::unit_scripts
