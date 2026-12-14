#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace sdgo::combat_mechanics {

inline constexpr uint32_t kFormatMagic = 0x4D474453u; // "SDGM" little-endian
inline constexpr uint32_t kFormatVersion = 2u;
inline constexpr size_t kMaxRulesPerTable = 512u;
inline constexpr size_t kMaxBundleBytes = 512u * 1024u;

#pragma pack(push, 1)
struct Header {
    uint32_t magic = kFormatMagic;
    uint32_t version = kFormatVersion;
    uint32_t catalogHash = 0;
    uint32_t holdChargeCount = 0;
    uint32_t fangVolleyCount = 0;
    uint32_t abcMantleCount = 0;
    uint32_t hpFormLockCount = 0;
    uint32_t skillWeaponScaleCount = 0;
    uint32_t payloadHash = 0;
};

struct HoldChargeRule {
    uint32_t unitId = 0;
    uint32_t slotIndex = 0;
    uint32_t baseWeaponId = 0;
    uint32_t chargedWeaponId = 0;
    uint32_t requiredHoldUpdates = 0;
    uint8_t singleCartridgeBurst = 0;
    uint8_t chargedBeamPiercePercent = 0; // 0..100: bypasses beam coating/I-Field & ABC Mantle
    uint8_t chargedPierceShield = 0;      // 0/1: bypasses shield absorption
    uint8_t reserved = 0;
    float chargeEffectScale = 1.0f;       // finite, (0.0f, 20.0f]
    char mountNodeName[32]{};             // NUL-terminated ASCII bone name
    char chargingEffectPath[48]{};        // NUL-terminated safe relative path (e.g. fxrs\...)
    char readyEffectPath[48]{};           // NUL-terminated safe relative path
    char chargeSoundPath[48]{};           // NUL-terminated safe relative path (e.g. sdrs\...)
    char readySoundPath[48]{};            // NUL-terminated safe relative path
};

struct FangVolleyRule {
    uint32_t unitId = 0; // 0 matches any unit using weaponId
    uint32_t weaponId = 0;
    uint32_t volleyCount = 1;
    uint8_t blockRelaunchWhileActive = 0;
    uint8_t feature39Hijackable = 0;
    uint16_t reserved = 0;
};

struct AbcMantleRule {
    uint32_t unitId = 0;
    uint32_t maxCapacity = 0;
    float beamDamageFactor = 0.0f;
    char cloakNodeName[32]{};
};

struct HpFormLockRule {
    uint32_t rootUnitId = 0;
    uint32_t lowHpFormUnitId = 0;
    uint32_t returnFormUnitId = 0;
    uint32_t thresholdPercent = 0;
    uint8_t lockPerLife = 0;
    uint8_t reserved[3]{};
};

struct SkillWeaponScaleRule {
    uint32_t unitId = 0;
    uint32_t skillId = 0;
    uint32_t slotIndex = 0;
    uint32_t weaponId = 0;
    uint32_t minHpPercent = 0;
    uint32_t bonusDamage = 0;
    uint32_t bonusAmmo = 0;
};
#pragma pack(pop)

static_assert(sizeof(Header) == 36, "Unexpected SDGM header size");
static_assert(sizeof(HoldChargeRule) == 252, "Unexpected HoldChargeRule size");
static_assert(sizeof(FangVolleyRule) == 16, "Unexpected FangVolleyRule size");
static_assert(sizeof(AbcMantleRule) == 44, "Unexpected AbcMantleRule size");
static_assert(sizeof(HpFormLockRule) == 20, "Unexpected HpFormLockRule size");
static_assert(sizeof(SkillWeaponScaleRule) == 28, "Unexpected SkillWeaponScaleRule size");

inline uint32_t HashBytes(const uint8_t* data, size_t size) {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < size; ++i) {
        hash ^= data[i];
        hash *= 16777619u;
    }
    return hash;
}

/// Generic, catalog-bound combat mechanics bundle parsed from binary sidecars.
struct CombatMechanicsBundle {
    uint32_t catalogHash = 0;
    std::vector<HoldChargeRule> holdChargeRules;
    std::vector<FangVolleyRule> fangVolleyRules;
    std::vector<AbcMantleRule> abcMantleRules;
    std::vector<HpFormLockRule> hpFormLockRules;
    std::vector<SkillWeaponScaleRule> skillWeaponScaleRules;

    void Clear() {
        catalogHash = 0;
        holdChargeRules.clear();
        fangVolleyRules.clear();
        abcMantleRules.clear();
        hpFormLockRules.clear();
        skillWeaponScaleRules.clear();
    }

    bool Empty() const {
        return holdChargeRules.empty() && fangVolleyRules.empty() &&
               abcMantleRules.empty() && hpFormLockRules.empty() &&
               skillWeaponScaleRules.empty();
    }

    std::vector<uint8_t> Encode() const {
        std::vector<uint8_t> payload;
        const auto append = [&payload](const auto& vec) {
            if (vec.empty()) return;
            const auto* raw = reinterpret_cast<const uint8_t*>(vec.data());
            payload.insert(payload.end(), raw, raw + vec.size() * sizeof(vec[0]));
        };
        append(holdChargeRules);
        append(fangVolleyRules);
        append(abcMantleRules);
        append(hpFormLockRules);
        append(skillWeaponScaleRules);

        Header header{};
        header.magic = kFormatMagic;
        header.version = kFormatVersion;
        header.catalogHash = catalogHash;
        header.holdChargeCount = static_cast<uint32_t>(holdChargeRules.size());
        header.fangVolleyCount = static_cast<uint32_t>(fangVolleyRules.size());
        header.abcMantleCount = static_cast<uint32_t>(abcMantleRules.size());
        header.hpFormLockCount = static_cast<uint32_t>(hpFormLockRules.size());
        header.skillWeaponScaleCount = static_cast<uint32_t>(skillWeaponScaleRules.size());
        header.payloadHash = HashBytes(payload.data(), payload.size());

        std::vector<uint8_t> out(sizeof(Header) + payload.size());
        std::memcpy(out.data(), &header, sizeof(Header));
        if (!payload.empty()) {
            std::memcpy(out.data() + sizeof(Header), payload.data(), payload.size());
        }
        return out;
    }

    bool Parse(const std::vector<uint8_t>& bytes, std::string& error, uint32_t expectedCatalogHash = 0) {
        Clear();
        if (bytes.size() < sizeof(Header) || bytes.size() > kMaxBundleBytes) {
            error = "combat-mechanics bundle size is outside supported bounds";
            return false;
        }
        Header header{};
        std::memcpy(&header, bytes.data(), sizeof(Header));
        if (header.magic != kFormatMagic || header.version != kFormatVersion) {
            error = "combat-mechanics bundle header magic or version is unsupported";
            return false;
        }
        if (expectedCatalogHash != 0 && header.catalogHash != 0 &&
            header.catalogHash != expectedCatalogHash) {
            error = "combat-mechanics bundle catalogHash mismatch";
            return false;
        }
        if (header.holdChargeCount > kMaxRulesPerTable ||
            header.fangVolleyCount > kMaxRulesPerTable ||
            header.abcMantleCount > kMaxRulesPerTable ||
            header.hpFormLockCount > kMaxRulesPerTable ||
            header.skillWeaponScaleCount > kMaxRulesPerTable) {
            error = "combat-mechanics bundle rule count exceeds limit";
            return false;
        }
        const size_t expectedPayloadBytes =
            static_cast<size_t>(header.holdChargeCount) * sizeof(HoldChargeRule) +
            static_cast<size_t>(header.fangVolleyCount) * sizeof(FangVolleyRule) +
            static_cast<size_t>(header.abcMantleCount) * sizeof(AbcMantleRule) +
            static_cast<size_t>(header.hpFormLockCount) * sizeof(HpFormLockRule) +
            static_cast<size_t>(header.skillWeaponScaleCount) * sizeof(SkillWeaponScaleRule);
        if (bytes.size() != sizeof(Header) + expectedPayloadBytes) {
            error = "combat-mechanics bundle byte length does not match counts";
            return false;
        }
        const uint8_t* payload = bytes.data() + sizeof(Header);
        if (HashBytes(payload, expectedPayloadBytes) != header.payloadHash) {
            error = "combat-mechanics bundle payload hash mismatch";
            return false;
        }

        size_t offset = sizeof(Header);
        const auto readVec = [&](auto& dst, uint32_t count) {
            dst.resize(count);
            if (count > 0) {
                const size_t nbytes = static_cast<size_t>(count) * sizeof(dst[0]);
                std::memcpy(dst.data(), bytes.data() + offset, nbytes);
                offset += nbytes;
            }
        };
        readVec(holdChargeRules, header.holdChargeCount);
        readVec(fangVolleyRules, header.fangVolleyCount);
        readVec(abcMantleRules, header.abcMantleCount);
        readVec(hpFormLockRules, header.hpFormLockCount);
        readVec(skillWeaponScaleRules, header.skillWeaponScaleCount);

        if (!Validate(error)) {
            Clear();
            return false;
        }
        catalogHash = header.catalogHash;
        return true;
    }

    bool Load(const std::wstring& path, std::string& error, uint32_t expectedCatalogHash = 0) {
        Clear();
        FILE* stream = nullptr;
        if (_wfopen_s(&stream, path.c_str(), L"rb") || !stream) {
            error = "combat-mechanics bundle is missing or unreadable";
            return false;
        }
        if (std::fseek(stream, 0, SEEK_END)) {
            std::fclose(stream);
            error = "cannot size combat-mechanics bundle";
            return false;
        }
        const long length = std::ftell(stream);
        if (length < static_cast<long>(sizeof(Header)) ||
            length > static_cast<long>(kMaxBundleBytes)) {
            std::fclose(stream);
            error = "combat-mechanics bundle size is outside bounds";
            return false;
        }
        std::rewind(stream);
        std::vector<uint8_t> bytes(static_cast<size_t>(length));
        const size_t read = std::fread(bytes.data(), 1, bytes.size(), stream);
        std::fclose(stream);
        if (read != bytes.size()) {
            error = "short combat-mechanics bundle read";
            return false;
        }
        return Parse(bytes, error, expectedCatalogHash);
    }

    const HoldChargeRule* FindHoldCharge(uint32_t unitId, uint32_t slotIndex) const {
        for (const auto& rule : holdChargeRules) {
            if (rule.unitId == unitId && rule.slotIndex == slotIndex) return &rule;
        }
        return nullptr;
    }

    const HoldChargeRule* FindHoldChargeByWeapon(uint32_t unitId, uint32_t weaponId) const {
        for (const auto& rule : holdChargeRules) {
            if (rule.unitId == unitId &&
                (rule.baseWeaponId == weaponId || rule.chargedWeaponId == weaponId)) {
                return &rule;
            }
        }
        return nullptr;
    }

    const HoldChargeRule* FindChargedPierce(uint32_t unitId, uint32_t weaponId) const {
        if (weaponId == 0) return nullptr;
        const HoldChargeRule* byWeapon = nullptr;
        for (const auto& rule : holdChargeRules) {
            if (rule.chargedWeaponId != weaponId) continue;
            if (rule.chargedBeamPiercePercent == 0 && rule.chargedPierceShield == 0) continue;
            if (unitId != 0 && rule.unitId == unitId) return &rule;
            if (byWeapon == nullptr) byWeapon = &rule;
        }
        return (unitId == 0) ? byWeapon : nullptr;
    }

    const FangVolleyRule* FindFangVolley(uint32_t unitId, uint32_t weaponId) const {
        const FangVolleyRule* wildcard = nullptr;
        for (const auto& rule : fangVolleyRules) {
            if (rule.weaponId != weaponId) continue;
            if (rule.unitId == unitId) return &rule;
            if (rule.unitId == 0) wildcard = &rule;
        }
        return wildcard;
    }

    const AbcMantleRule* FindAbcMantle(uint32_t unitId) const {
        for (const auto& rule : abcMantleRules) {
            if (rule.unitId == unitId) return &rule;
        }
        return nullptr;
    }

    std::vector<const AbcMantleRule*> FindAbcMantleRules(uint32_t unitId) const {
        std::vector<const AbcMantleRule*> out;
        for (const auto& rule : abcMantleRules) {
            if (rule.unitId == unitId) out.push_back(&rule);
        }
        return out;
    }

    const HpFormLockRule* FindHpFormLock(uint32_t unitId) const {
        for (const auto& rule : hpFormLockRules) {
            if (rule.rootUnitId == unitId || rule.lowHpFormUnitId == unitId) {
                return &rule;
            }
        }
        return nullptr;
    }

    const SkillWeaponScaleRule* FindSkillWeaponScale(uint32_t unitId, uint32_t slotIndex,
                                                     uint32_t weaponId) const {
        for (const auto& rule : skillWeaponScaleRules) {
            if (rule.unitId == unitId && rule.slotIndex == slotIndex &&
                rule.weaponId == weaponId) {
                return &rule;
            }
        }
        return nullptr;
    }

private:
    template <size_t N>
    static bool IsValidAsciiField(const char (&buf)[N], bool isPath) {
        const void* nul = std::memchr(buf, '\0', N);
        if (!nul) return false;
        const size_t len = static_cast<size_t>(static_cast<const char*>(nul) - buf);
        for (size_t k = 0; k < len; ++k) {
            const auto ch = static_cast<unsigned char>(buf[k]);
            if (ch < 0x20u || ch > 0x7Eu) return false;
        }
        if (isPath && len > 0) {
            if (buf[0] == '/' || buf[0] == '\\') return false;
            for (size_t k = 0; k < len; ++k) {
                if (buf[k] == ':') return false;
                if (buf[k] == '.' && k + 1 < len && buf[k + 1] == '.') return false;
            }
        }
        return true;
    }

    bool Validate(std::string& error) const {
        for (size_t i = 0; i < holdChargeRules.size(); ++i) {
            const auto& r = holdChargeRules[i];
            const bool hasPierce = r.chargedBeamPiercePercent > 0 || r.chargedPierceShield != 0;
            if (r.unitId == 0 || r.slotIndex > 4 || r.baseWeaponId == 0 ||
                r.chargedWeaponId == 0 || r.singleCartridgeBurst > 1 ||
                r.chargedBeamPiercePercent > 100 || r.chargedPierceShield > 1 ||
                !std::isfinite(r.chargeEffectScale) || r.chargeEffectScale <= 0.0f ||
                r.chargeEffectScale > 20.0f) {
                error = "invalid hold_charge rule";
                return false;
            }
            if (!IsValidAsciiField(r.mountNodeName, false) ||
                !IsValidAsciiField(r.chargingEffectPath, true) ||
                !IsValidAsciiField(r.readyEffectPath, true) ||
                !IsValidAsciiField(r.chargeSoundPath, true) ||
                !IsValidAsciiField(r.readySoundPath, true)) {
                error = "invalid hold_charge visual/audio path";
                return false;
            }
            if ((r.chargingEffectPath[0] != '\0' || r.readyEffectPath[0] != '\0') &&
                r.mountNodeName[0] == '\0') {
                error = "hold_charge effect path requires mountNodeName";
                return false;
            }
            if (r.requiredHoldUpdates > 3600 ||
                (r.requiredHoldUpdates > 0 && r.baseWeaponId == r.chargedWeaponId) ||
                (r.requiredHoldUpdates == 0 && r.singleCartridgeBurst == 0 && !hasPierce)) {
                error = "invalid hold_charge timing or mode";
                return false;
            }
            for (size_t j = 0; j < i; ++j) {
                if (holdChargeRules[j].unitId == r.unitId &&
                    holdChargeRules[j].slotIndex == r.slotIndex) {
                    error = "duplicate hold_charge rule";
                    return false;
                }
            }
        }
        for (size_t i = 0; i < fangVolleyRules.size(); ++i) {
            const auto& r = fangVolleyRules[i];
            if (r.weaponId == 0 || r.volleyCount == 0 || r.volleyCount > 8 ||
                r.blockRelaunchWhileActive > 1 || r.feature39Hijackable > 1) {
                error = "invalid fang_volley rule";
                return false;
            }
            for (size_t j = 0; j < i; ++j) {
                if (fangVolleyRules[j].unitId == r.unitId &&
                    fangVolleyRules[j].weaponId == r.weaponId) {
                    error = "duplicate fang_volley rule";
                    return false;
                }
            }
        }
        for (size_t i = 0; i < abcMantleRules.size(); ++i) {
            const auto& r = abcMantleRules[i];
            if (r.unitId == 0 || r.maxCapacity == 0 || !std::isfinite(r.beamDamageFactor) ||
                r.beamDamageFactor < 0.0f || r.beamDamageFactor > 10.0f) {
                error = "invalid abc_mantle rule";
                return false;
            }
            const bool terminated = std::memchr(r.cloakNodeName, '\0', sizeof(r.cloakNodeName)) != nullptr;
            if (!terminated) {
                error = "unterminated abc_mantle cloak node name";
                return false;
            }
            for (size_t j = 0; j < i; ++j) {
                if (abcMantleRules[j].unitId == r.unitId) {
                    if (std::strcmp(abcMantleRules[j].cloakNodeName, r.cloakNodeName) == 0) {
                        error = "duplicate abc_mantle rule";
                        return false;
                    }
                    if (abcMantleRules[j].maxCapacity != r.maxCapacity ||
                        abcMantleRules[j].beamDamageFactor != r.beamDamageFactor) {
                        error = "conflicting abc_mantle rule";
                        return false;
                    }
                }
            }
        }
        for (size_t i = 0; i < hpFormLockRules.size(); ++i) {
            const auto& r = hpFormLockRules[i];
            if (r.rootUnitId == 0 || r.lowHpFormUnitId == 0 || r.returnFormUnitId == 0 ||
                r.thresholdPercent == 0 || r.thresholdPercent >= 100 || r.lockPerLife > 1) {
                error = "invalid hp_form_lock rule";
                return false;
            }
            for (size_t j = 0; j < i; ++j) {
                if (hpFormLockRules[j].rootUnitId == r.rootUnitId) {
                    error = "duplicate hp_form_lock rule";
                    return false;
                }
            }
        }
        for (size_t i = 0; i < skillWeaponScaleRules.size(); ++i) {
            const auto& r = skillWeaponScaleRules[i];
            if (r.unitId == 0 || r.skillId == 0 || r.slotIndex > 4 ||
                r.weaponId == 0 || r.minHpPercent > 100) {
                error = "invalid skill_weapon_scale rule";
                return false;
            }
            for (size_t j = 0; j < i; ++j) {
                if (skillWeaponScaleRules[j].unitId == r.unitId &&
                    skillWeaponScaleRules[j].slotIndex == r.slotIndex &&
                    skillWeaponScaleRules[j].weaponId == r.weaponId) {
                    error = "duplicate skill_weapon_scale rule";
                    return false;
                }
            }
        }
        return true;
    }
};

} // namespace sdgo::combat_mechanics
