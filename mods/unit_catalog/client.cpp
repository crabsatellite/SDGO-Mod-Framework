#include <windows.h>
#include <atomic>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include "sdgo/content_localization_boundary.h"
#include "sdgo/sdgo_api.h"
#include "sdgo/collection_acquisition.h"
#include "sdgo/unit_catalog_format.h"
#include "sdgo/unit_catalog_scopes.h"
#include "sdgo/unit_form_client_catalog.h"
#include "sdgo/acquisition_sources_file.h"
#include "content_localization_boundary_index.h"
#include "preview_runtime.h"
#include "skill_presentation.h"
#include "program_runtime.h"
#include "skill_atlas_runtime.h"
#include "form_chain_runtime.h"
#include "conditional_form_runtime.h"
#include "combat_mechanics_runtime.h"
#include "unit_scripts_runtime.h"
#include "stage_runtime.h"
#include "../../support/native_resource_overlay/native_resource_overlay.h"

namespace {
using namespace sdgo::unit_catalog;

struct NativeValue {
    uint32_t type;
    uint8_t* record;
};
struct NativePair {
    uint32_t id;
    NativeValue* value;
};
struct InsertResult {
    void* node;
    uint8_t inserted;
    uint8_t padding[3];
};
static_assert(sizeof(NativeValue) == 8 && sizeof(NativePair) == 8 && sizeof(InsertResult) == 8);

using GridFind = bool(__thiscall*)(void*, const uint8_t**, uint32_t, int, char);
using GridData = void*(__cdecl*)();
using LoadTable = void(__thiscall*)(void*, const wchar_t*, uint32_t);
using Allocate = void*(__cdecl*)(size_t);
using Release = void(__cdecl*)(void*);
using MakeNode = void*(__thiscall*)(void*, const NativePair*);
using InsertNode = void(__thiscall*)(void*, InsertResult*, void*, char);
using RegisterRecord = void(__thiscall*)(void*, const void*, uint32_t, uint32_t);
using MapFind = void(__thiscall*)(void*, void**, const uint32_t*);

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
Catalog g_catalog;
Catalog g_primaryCatalog,g_presetCatalog;
std::shared_ptr<const sdgo::unit_forms::GraphBindings> g_localFormGraph;
GridFind g_find = nullptr;
GridData g_data = nullptr;
LoadTable g_loadLastTable = nullptr;
Allocate g_allocate = nullptr;
Release g_release = nullptr;
MakeNode g_makeNode = nullptr;
InsertNode g_insertNode = nullptr;
RegisterRecord g_registerRecord = nullptr;
MapFind g_mapFind = nullptr;
bool g_attempted = false;
bool g_recordsReady = false;
bool g_modReady = false;
uint32_t g_addedThisAttempt = 0;
sdgo::acquisition_sources_file::AvailabilityFile g_blueprintAvailability;
std::shared_ptr<const ContentLocalizationBoundaryIndex>
    g_localizationBoundary;

bool LoadLocalFormGraph(const std::wstring& path, std::string& error) {
    g_localFormGraph.reset();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) return true;
        error = "unable to open the conditional client form graph";
        return false;
    }
    LARGE_INTEGER size{};
    BY_HANDLE_FILE_INFORMATION info{};
    bool ok = GetFileSizeEx(file, &size) && GetFileInformationByHandle(file, &info) &&
        size.QuadPart >= 64 && size.QuadPart <= 64 + sdgo::unit_forms::graph_format::kMaxBytes &&
        !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY));
    std::vector<std::uint8_t> bytes;
    if (ok) {
        bytes.resize(static_cast<std::size_t>(size.QuadPart));
        DWORD actual = 0;
        ok = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &actual, nullptr) &&
            actual == bytes.size();
    }
    CloseHandle(file);
    if (!ok) {
        error = "conditional client form graph has an invalid file or extent";
        return false;
    }
    g_localFormGraph = sdgo::unit_forms::BindClientFormCatalog(bytes, g_catalog, error);
    return bool(g_localFormGraph);
}

struct Allocation {
    uint8_t* record = nullptr;
    NativeValue* value = nullptr;
    void* node = nullptr;

    ~Allocation() {
        if (node) g_release(node);
        if (value) g_release(value);
        if (record) g_release(record);
    }

    void Published() {
        node = nullptr;
        value = nullptr;
        record = nullptr;
    }
};

bool HasAnyKey(void* grid, uint32_t id) {
    void* node = nullptr;
    g_mapFind(grid, &node, &id);
    return node && node != *reinterpret_cast<void**>(static_cast<uint8_t*>(grid) + 4);
}

bool NativeRecord(void* grid, uint32_t id, uint32_t kind, const uint8_t** record) {
    *record = nullptr;
    return g_find(grid, record, id, static_cast<int>(kind), 0) && *record;
}

const uint8_t* ReferenceRecord(void* grid, uint32_t id, uint32_t kind) {
    if (!id) return nullptr;
    const size_t imported = g_catalog.Find(id);
    if (imported != g_catalog.records.size() &&
        g_catalog.records[imported].kind == kind) {
        return g_catalog.records[imported].bytes.data();
    }
    const uint8_t* record = nullptr;
    return NativeRecord(grid, id, kind, &record) ? record : nullptr;
}

bool ReferenceExists(void* grid, uint32_t id, uint32_t kind) {
    return ReferenceRecord(grid, id, kind) != nullptr;
}

bool ValidateReferences(void* grid) {
    for (const auto& entry : g_catalog.records) {
        if (entry.kind == kUnitType) {
            const uint32_t transform = U32(entry.bytes.data() + kUnitTransformOffset);
            if (transform && !ReferenceExists(grid, transform, kUnitType)) {
                g_api->Log(g_mod, SDGO_LOG_ERROR, "unit %lu transform target %lu is unavailable",
                           static_cast<unsigned long>(entry.id), static_cast<unsigned long>(transform));
                return false;
            }
            for (const size_t offset : kUnitWeaponOffsets) {
                const uint32_t weapon = U32(entry.bytes.data() + offset);
                if (weapon && !ReferenceExists(grid, weapon, kWeaponType)) {
                    g_api->Log(g_mod, SDGO_LOG_ERROR, "unit %lu weapon %lu is unavailable",
                               static_cast<unsigned long>(entry.id), static_cast<unsigned long>(weapon));
                    return false;
                }
            }
            for (const size_t offset : kUnitSkillOffsets) {
                const uint32_t skill=U32(entry.bytes.data()+offset);
                if (skill && !ReferenceExists(grid,skill,kSkillType)) {
                    g_api->Log(g_mod,SDGO_LOG_ERROR,"unit %lu skill %lu is unavailable",
                        static_cast<unsigned long>(entry.id),static_cast<unsigned long>(skill));
                    return false;
                }
            }
        } else if (entry.kind == kWeaponType) {
            // Original CFunnel::Initialize (006409D0) resolves the type-10
            // weapon, then reads this DWORD and resolves the type-11 record.
            const uint32_t funnel=U32(entry.bytes.data()+kWeaponFunnelOffset);
            if (funnel && !ReferenceExists(grid,funnel,kFunnelType)) {
                g_api->Log(g_mod,SDGO_LOG_ERROR,"weapon %lu funnel %lu is unavailable",
                    static_cast<unsigned long>(entry.id),static_cast<unsigned long>(funnel));
                return false;
            }
            // The native table loader (00431E50) files gdrs\0265.gdt and
            // gdrs\0064.gdt as kind 12. A weapon whose special feature is not
            // in that set crashes the client when the feature triggers on a hit.
            const uint32_t feature=U32(entry.bytes.data()+kWeaponSpecialFeatureOffset);
            if (feature && !ReferenceExists(grid,feature,kSpecialFeatureType)) {
                g_api->Log(g_mod,SDGO_LOG_ERROR,"weapon %lu special feature %lu is unavailable",
                    static_cast<unsigned long>(entry.id),static_cast<unsigned long>(feature));
                return false;
            }
        } else if (entry.kind == kSkillType) {
            // Original skill activation 0066C580 resolves this DWORD through
            // the same kind-13 lookup, including the linked record's link.
            const uint32_t linked=U32(entry.bytes.data()+kSkillLinkedSkillOffset);
            if (linked && !ReferenceExists(grid,linked,kSkillType)) {
                g_api->Log(g_mod,SDGO_LOG_ERROR,"skill %lu linked skill %lu is unavailable",
                    static_cast<unsigned long>(entry.id),static_cast<unsigned long>(linked));
                return false;
            }
            // CUnit's original 006CF330 consumes the kind-79 record selected
            // by skill+284. An unresolved lookup is dereferenced at +5.
            const uint32_t parameters=U32(entry.bytes.data()+kSkillParameterReferenceOffset);
            if(parameters&&!ReferenceExists(grid,parameters,kSkillParameterType)) {
                g_api->Log(g_mod,SDGO_LOG_ERROR,"skill %lu parameter record %lu (kind 79) is unavailable",
                    static_cast<unsigned long>(entry.id),static_cast<unsigned long>(parameters));
                return false;
            }
        } else if (entry.kind == kItemCategoryType) {
            const uint32_t reference = U32(entry.bytes.data() + kItemCategoryRefOffset);
            const bool blueprint =
                entry.id / kItemCategoryClassDivisor == kBlueprintItemClass;
            const uint32_t kind = blueprint ? kBlueprintType : kUnitType;
            if (!ReferenceExists(grid, reference, kind)) {
                g_api->Log(g_mod, SDGO_LOG_ERROR,
                           "item category %lu %s %lu is unavailable",
                           static_cast<unsigned long>(entry.id),
                           blueprint ? "blueprint" : "unit",
                           static_cast<unsigned long>(reference));
                return false;
            }
        } else if (entry.kind == kBlueprintType) {
            const uint32_t output = U32(entry.bytes.data() + kBlueprintOutputOffset);
            if (!ReferenceExists(grid, output, kUnitType)) {
                g_api->Log(g_mod, SDGO_LOG_ERROR,
                           "blueprint %lu output unit %lu is unavailable",
                           static_cast<unsigned long>(entry.id),
                           static_cast<unsigned long>(output));
                return false;
            }
            const uint32_t count =
                U32(entry.bytes.data() + kBlueprintMaterialCountOffset);
            for (uint32_t slot = 0; slot < count; ++slot) {
                const uint32_t material =
                    U32(entry.bytes.data() + kBlueprintMaterialOffset +
                        slot * sizeof(uint32_t));
                if (!ReferenceExists(grid, material, kUnitType)) {
                    g_api->Log(g_mod, SDGO_LOG_ERROR,
                               "blueprint %lu material unit %lu is unavailable",
                               static_cast<unsigned long>(entry.id),
                               static_cast<unsigned long>(material));
                    return false;
                }
            }
        } else if (entry.kind == kUnitQuestType) {
            const auto item = U32(entry.bytes.data() + kUnitQuestReward);
            const auto* reward = ReferenceRecord(grid, item, kItemCategoryType);
            if (!reward || !ReferenceExists(grid, U32(reward + 105), kUnitType)) {
                g_api->Log(g_mod, SDGO_LOG_ERROR, "quest %lu has unavailable unit reward %lu",
                           static_cast<unsigned long>(entry.id), static_cast<unsigned long>(item));
                return false;
            }
        } else if (entry.kind == kUnitIndexType) {
            const uint32_t unit=U32(entry.bytes.data()+kUnitIndexRefOffset);
            if (!ReferenceExists(grid,unit,kUnitType)) {
                g_api->Log(g_mod,SDGO_LOG_ERROR,"unit index %lu references unavailable unit %lu",
                    static_cast<unsigned long>(entry.id),static_cast<unsigned long>(unit));
                return false;
            }
            const uint32_t blueprint =
                U32(entry.bytes.data() + kUnitIndexBlueprintRefOffset);
            if (blueprint) {
                const uint8_t* recipe =
                    ReferenceRecord(grid, blueprint, kBlueprintType);
                if (!recipe) {
                    g_api->Log(g_mod, SDGO_LOG_ERROR,
                               "unit index %lu references unavailable blueprint %lu",
                               static_cast<unsigned long>(entry.id),
                               static_cast<unsigned long>(blueprint));
                    return false;
                }
                const uint32_t output =
                    U32(recipe + kBlueprintOutputOffset);
                if (output != unit) {
                    g_api->Log(g_mod, SDGO_LOG_ERROR,
                               "unit index %lu unit %lu does not match blueprint %lu output %lu",
                               static_cast<unsigned long>(entry.id),
                               static_cast<unsigned long>(unit),
                               static_cast<unsigned long>(blueprint),
                               static_cast<unsigned long>(output));
                    return false;
                }
            }
        }
    }
    return true;
}

int InstallRecords(void* grid) {
    if (!grid || grid != g_data()) {
        g_api->Log(g_mod, SDGO_LOG_ERROR, "unit catalog grid identity mismatch");
        return -1;
    }
    g_api->Log(g_mod, SDGO_LOG_INFO, "native record context pid=%lu grid=%p",
               static_cast<unsigned long>(GetCurrentProcessId()), grid);

    // Optional collection hints are applied to our own record copies before
    // preflight, preserving exact duplicate checks and native allocation ABI.
    auto provider=GetModuleHandleW(L"capsule_catalog.dll");
    const auto hint=provider?reinterpret_cast<SdgoCollectionAcquisitionApplyV1Fn>(GetProcAddress(provider,SDGO_COLLECTION_ACQUISITION_APPLY_EXPORT)):nullptr;
    if(hint)for(auto& entry:g_catalog.records)
        if(entry.kind==kUnitIndexType)hint(entry.bytes.data(),static_cast<uint32_t>(entry.bytes.size()));
    std::vector<const Entry*> pending;
    int existing = 0;
    for (const auto& entry : g_catalog.records) {
        if (!HasAnyKey(grid, entry.id)) {
            pending.push_back(&entry);
            continue;
        }
        const uint8_t* native = nullptr;
        if (!NativeRecord(grid, entry.id, entry.kind, &native) ||
            std::memcmp(native, entry.bytes.data(), entry.bytes.size()) != 0) {
            g_api->Log(g_mod, SDGO_LOG_ERROR,
                       "native grid key %lu conflicts with imported kind %lu; catalog aborted",
                       static_cast<unsigned long>(entry.id), static_cast<unsigned long>(entry.kind));
            return -1;
        }
        ++existing;
    }
    if (!ValidateReferences(grid)) return -1;

    // Nothing enters the native tree until every record, wrapper and node has
    // been allocated. The game owns successful insertions and releases them
    // with the same CRT during its normal table cleanup.
    std::vector<std::unique_ptr<Allocation>> prepared;
    prepared.reserve(pending.size());
    for (const Entry* entry : pending) {
        auto item = std::make_unique<Allocation>();
        item->record = static_cast<uint8_t*>(g_allocate(entry->bytes.size()));
        item->value = static_cast<NativeValue*>(g_allocate(sizeof(NativeValue)));
        if (!item->record || !item->value) {
            g_api->Log(g_mod, SDGO_LOG_ERROR, "native allocation failed while preparing unit catalog");
            return -1;
        }
        std::memcpy(item->record, entry->bytes.data(), entry->bytes.size());
        *item->value = NativeValue{entry->kind, item->record};
        const NativePair pair{entry->id, item->value};
        item->node = g_makeNode(grid, &pair);
        if (!item->node) {
            g_api->Log(g_mod, SDGO_LOG_ERROR, "native node allocation failed while preparing unit catalog");
            return -1;
        }
        prepared.push_back(std::move(item));
    }

    // Recheck every destination after all allocations and before the first
    // insertion. This leaves allocation and preflight failures at zero writes.
    for (const Entry* entry : pending) {
        if (HasAnyKey(grid, entry->id)) {
            g_api->Log(g_mod, SDGO_LOG_ERROR,
                       "native grid key %lu changed while preparing unit catalog; catalog aborted",
                       static_cast<unsigned long>(entry->id));
            return -1;
        }
    }

    int added = 0;
    for (size_t index = 0; index < prepared.size(); ++index) {
        Allocation& item = *prepared[index];
        const Entry& entry = *pending[index];
        uint8_t* const raw = item.record;
        void* const node = item.node;
        item.node = nullptr; // native insertion consumes/frees the node on either result
        InsertResult result{};
        g_insertNode(grid, &result, node, 0);
        if (!result.inserted) {
            g_api->Log(g_mod, SDGO_LOG_ERROR, "native insertion failed for grid key %lu",
                       static_cast<unsigned long>(entry.id));
            return -1;
        }
        item.Published();
        ++g_addedThisAttempt;
        g_registerRecord(grid, raw, static_cast<uint32_t>(entry.bytes.size()), entry.kind);

        const uint8_t* found = nullptr;
        if (!NativeRecord(grid, entry.id, entry.kind, &found) || found != raw) {
            g_api->Log(g_mod, SDGO_LOG_ERROR, "native readback failed for grid key %lu",
                       static_cast<unsigned long>(entry.id));
            return -1;
        }
        ++added;
    }

    g_api->Log(g_mod, SDGO_LOG_INFO,
               "native unit catalog registered: %d added, %d already present, %u total",
               added, existing, static_cast<unsigned>(g_catalog.records.size()));
    return added;
}

int GuardedInstall(void* grid, DWORD* exceptionCode) {
    __try {
        return InstallRecords(grid);
    } __except(EXCEPTION_EXECUTE_HANDLER) {
        *exceptionCode = GetExceptionCode();
        return -1;
    }
}

const wchar_t* BaseName(const wchar_t* path) {
    const wchar_t* name = path ? path : L"";
    for (const wchar_t* cursor = name; *cursor; ++cursor)
        if (*cursor == L'\\' || *cursor == L'/') name = cursor + 1;
    return name;
}

void __fastcall LoadLast(void* self, void*, const wchar_t* file, uint32_t type) {
    g_loadLastTable(self, file, type);
    if (g_attempted || type != 0x0d || _wcsicmp(BaseName(file), L"0280.gdt") != 0) return;
    g_attempted = true;
    g_addedThisAttempt = 0;
    DWORD code = 0;
    if (GuardedInstall(self, &code) < 0) {
        if (!g_addedThisAttempt) {
            g_api->Log(g_mod, SDGO_LOG_ERROR,
                       "native unit catalog registration failed before publication (%08lX); "
                       "this attempt added no records",
                       static_cast<unsigned long>(code));
            return;
        }
        g_api->Log(g_mod, SDGO_LOG_ERROR,
                   "native unit catalog registration failed after %lu records were published (%08lX); "
                   "terminating the client to prevent use of partial imported state",
                   static_cast<unsigned long>(g_addedThisAttempt),
                   static_cast<unsigned long>(code));
        const DWORD status = code ? code : 0xE0C00101u;
        TerminateProcess(GetCurrentProcess(), status);
        ExitProcess(status);
    }
    g_recordsReady = true;
}

template<class T>
bool Bind(T& target, const char* name) {
    target = reinterpret_cast<T>(g_api->Symbol(g_mod, name));
    return target != nullptr;
}

bool RegisterResourceOverlay(const std::wstring& directory,const char* owner) {
    using GetBroker = const SdgoResourceOverlayBrokerApiV1*(__cdecl*)();
    HMODULE capsule = GetModuleHandleW(L"capsule_catalog.dll");
    if (capsule) {
        auto getter = reinterpret_cast<GetBroker>(
            GetProcAddress(capsule, "SdgoGetResourceOverlayBrokerV1"));
        if (!getter) {
            g_api->Log(g_mod, SDGO_LOG_ERROR,
                       "loaded capsule_catalog.dll is incompatible: "
                       "SdgoGetResourceOverlayBrokerV1 is missing");
            return false;
        }
        const SdgoResourceOverlayBrokerApiV1* broker = getter();
        if (broker) {
            if (broker->size < sizeof(SdgoResourceOverlayBrokerApiV1) ||
                broker->version != 1 || !broker->RegisterBundle) {
                g_api->Log(g_mod, SDGO_LOG_ERROR,
                           "loaded capsule resource broker has an incompatible ABI");
                return false;
            }
            char error[512] = {};
            if (!broker->RegisterBundle(directory.c_str(),
                                        L"resource-overlay.ini", owner,
                                        error, static_cast<uint32_t>(sizeof(error)))) {
                g_api->Log(g_mod, SDGO_LOG_ERROR,
                           "capsule resource broker rejected unit bundle: %s",
                           error[0] ? error : "unknown broker error");
                return false;
            }
            g_api->Log(g_mod, SDGO_LOG_INFO,
                       "sealed unit resources registered with capsule resource broker");
            return true;
        }
        // A new provider can remain loaded after declining its own bundle in a
        // non-core host. A null getter is explicitly not a claim on the hook.
    }

    std::string error;
    auto& provider = sdgo::resource_overlay::LocalProvider();
    if (!provider.RegisterBundleFiles(directory.c_str(),
                                      L"resource-overlay.ini", owner, error) ||
        !provider.Start(g_api, g_mod, nullptr, nullptr, error)) {
        g_api->Log(g_mod, SDGO_LOG_ERROR,
                   "standalone unit resource broker rejected: %s", error.c_str());
        return false;
    }
    g_api->Log(g_mod, SDGO_LOG_INFO,
               "sealed unit resources registered with standalone resource broker");
    return true;
}

bool CopyBoundarySource(const wchar_t* source, uint32_t chars,
                        wchar_t* output) noexcept {
    if (!source) return chars == 0;
    __try {
        for (uint32_t index = 0; index < chars; ++index) {
            const wchar_t value = source[index];
            if (!value) return false;
            output[index] = value;
        }
        output[chars] = L'\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
} // namespace

extern "C" __declspec(dllexport) std::uint32_t __cdecl
SdgoBlueprintAcquisitionStateV1(std::uint32_t recipe, std::uint32_t unit)
{
    if (!g_modReady || !g_recordsReady)
        return sdgo::acquisition_sources_file::kBlueprintIndeterminate;
    const std::size_t index = g_catalog.Find(recipe);
    if (index == g_catalog.records.size() ||
        g_catalog.records[index].kind != kBlueprintType)
        return sdgo::acquisition_sources_file::kBlueprintUnclaimed;
    const auto& record = g_catalog.records[index].bytes;
    if (record.size() < kBlueprintOutputOffset + sizeof(std::uint32_t))
        return sdgo::acquisition_sources_file::kBlueprintIndeterminate;
    const std::uint32_t ownedUnit = U32(record.data() + kBlueprintOutputOffset);
    if (!unit || ownedUnit != unit)
        return sdgo::acquisition_sources_file::kBlueprintIndeterminate;
    return g_blueprintAvailability.State(recipe, unit);
}


extern "C" __declspec(dllexport) uint32_t __cdecl
SdgoUnitCatalogLocalizationBoundaryV1(uint32_t recordKind, uint32_t recordId,
                                      const wchar_t* source,
                                      uint32_t sourceChars) {
    const auto boundary =
        std::atomic_load_explicit(&g_localizationBoundary,
                                  std::memory_order_acquire);
    if (!boundary) return SDGO_CONTENT_LOCALIZATION_INDETERMINATE;

    const bool hasKind = recordKind != 0;
    const bool hasId = recordId != 0;
    if (hasKind != hasId ||
        (hasKind &&
         !ContentLocalizationBoundaryIndex::SupportedKind(recordKind))) {
        return SDGO_CONTENT_LOCALIZATION_INDETERMINATE;
    }
    if (hasKind && boundary->ContainsRecord(recordKind, recordId))
        return SDGO_CONTENT_LOCALIZATION_OWNED;

    if (!source) {
        if (sourceChars)
            return SDGO_CONTENT_LOCALIZATION_INDETERMINATE;
        return hasKind ? SDGO_CONTENT_LOCALIZATION_STOCK_OR_UNKNOWN
                       : SDGO_CONTENT_LOCALIZATION_INDETERMINATE;
    }
    if (sourceChars > SDGO_CONTENT_LOCALIZATION_MAX_SOURCE_CHARS)
        return SDGO_CONTENT_LOCALIZATION_INDETERMINATE;

    wchar_t safeSource[SDGO_CONTENT_LOCALIZATION_MAX_SOURCE_CHARS + 1] = {};
    if (!CopyBoundarySource(source, sourceChars, safeSource))
        return SDGO_CONTENT_LOCALIZATION_INDETERMINATE;
    try {
        return boundary->ContainsText(safeSource, sourceChars)
                   ? SDGO_CONTENT_LOCALIZATION_OWNED
                   : SDGO_CONTENT_LOCALIZATION_STOCK_OR_UNKNOWN;
    } catch (...) {
        return SDGO_CONTENT_LOCALIZATION_INDETERMINATE;
    }
}

extern "C" __declspec(dllexport) int __cdecl SdgoClientFormRouteDeclaredV1(
    std::uint32_t root, std::uint32_t from, std::uint32_t to, std::uint32_t kind, std::uint32_t value) {
    // This is a local publication check. It does not authorize a live request.
    if (!g_modReady || !g_localFormGraph || !g_localFormGraph->eventRoutes(root)) return 0;
    return g_localFormGraph->resolveTarget(root, from, to,
        {static_cast<sdgo::unit_forms::FormEventKind>(kind), value}) ? 1 : 0;
}

SDGO_MOD_ENTRY {
    g_modReady = false;
    std::atomic_store_explicit(
        &g_localizationBoundary,
        std::shared_ptr<const ContentLocalizationBoundaryIndex>{},
        std::memory_order_release);
    g_api = api;
    g_mod = mod;
    if (!api || api->version != SDGO_API_VERSION || !api->SettingInt(mod, "Enabled", 1)) return 0;

    std::string error;
    const std::wstring modDirectory = api->ModDirectory(mod);
    const std::wstring presetDirectory=modDirectory+L"\\presets";
    const bool primary=GetFileAttributesW((modDirectory+L"\\catalog.bin").c_str())!=INVALID_FILE_ATTRIBUTES;
    const bool presets=GetFileAttributesW((presetDirectory+L"\\catalog.bin").c_str())!=INVALID_FILE_ATTRIBUTES;
    if ((primary&&!g_primaryCatalog.Load(modDirectory+L"\\catalog.bin",error))||
        (presets&&!g_presetCatalog.Load(presetDirectory+L"\\catalog.bin",error))||
        !sdgo::unit_catalog::Combine(g_primaryCatalog,g_presetCatalog,g_catalog,error)) {
        api->Log(mod, SDGO_LOG_ERROR, "%s", error.c_str());
        return 0;
    }
    if (!LoadLocalFormGraph(modDirectory + L"\\form-graphs.bin", error)) {
        api->Log(mod, SDGO_LOG_ERROR, "conditional client form graph refused: %s", error.c_str());
        return 0;
    }
    if (g_localFormGraph)
        api->Log(mod, SDGO_LOG_INFO, "conditional client form graph bound to the installed catalog");
    std::string availabilityError;
    g_blueprintAvailability.Load(
        modDirectory + L"\\blueprint-availability.bin", g_primaryCatalog.payloadHash,
        &availabilityError);
    if (!g_blueprintAvailability.ready())
        api->Log(mod, SDGO_LOG_WARN,
                 "blueprint availability is unavailable; imported blueprint claims remain indeterminate: %s",
                 availabilityError.c_str());
    std::shared_ptr<ContentLocalizationBoundaryIndex> boundary;
    try {
        auto candidate =
            std::make_shared<ContentLocalizationBoundaryIndex>();
        sdgo::unit_catalog::ContentLocalizationBoundaryIssue issue;
        if (candidate->Build(g_catalog, &issue)) {
            boundary = std::move(candidate);
        } else {
            api->Log(mod, SDGO_LOG_WARN,
                     "unit catalog display-text ownership index is invalid; "
                     "kind=%u id=%u offset=%u capacity=%u reason=%s; "
                     "localization ownership remains indeterminate; "
                     "run Check localization data in Manager; fix and republish the source package",
                     issue.kind, issue.id, static_cast<unsigned>(issue.offset),
                     static_cast<unsigned>(issue.capacity), issue.reason);
        }
    } catch (const std::exception& exception) {
        api->Log(mod, SDGO_LOG_WARN,
                 "unit catalog display-text ownership index failed: %s",
                 exception.what());
    }
    if (!Bind(g_data, "grid.data") ||
        !Bind(g_find, "grid.find") ||
        !Bind(g_allocate, "crt.operator_new") ||
        !Bind(g_release, "crt.operator_delete") ||
        !Bind(g_makeNode, "grid.make_node") ||
        !Bind(g_insertNode, "grid.insert_node") ||
        !Bind(g_registerRecord, "grid.register_record") ||
        !Bind(g_mapFind, "grid.map_find")) {
        return 0;
    }
    if (!api->HookCode(mod, "unit_catalog.load_last_table",
                       reinterpret_cast<void*>(&LoadLast),
                       reinterpret_cast<void**>(&g_loadLastTable))) {
        return 0;
    }
    if (!sdgo::unit_preview::Attach(api, mod, g_catalog)) return 0;
    if (!sdgo::unit_skill_presentation::Attach(api, mod, g_catalog, g_data, g_find)) return 0;
    std::vector<sdgo::unit_skill_atlas::Scope> scopes;
    if(primary)scopes.push_back({modDirectory,&g_primaryCatalog});
    if(presets)scopes.push_back({presetDirectory,&g_presetCatalog});
    if (!sdgo::unit_skill_atlas::Attach(api, mod, g_catalog, g_data, g_find,scopes)) return 0;
    if (!sdgo::unit_form_chain::Attach(api, mod, g_catalog, g_data, g_find)) return 0;
    // The parser fixture has no mapped original host. A live graph requires
    // both the directed model lifecycle and the target handoff hooks.
    if (g_localFormGraph && api->host_base &&
        (!sdgo::unit_form_chain::Enabled() ||
         !sdgo::conditional_forms::Attach(api, mod, *g_localFormGraph, g_data, g_find))) {
        api->Log(mod, SDGO_LOG_ERROR, "conditional form runtime prerequisites unavailable");
        return 0;
    }
    if ((primary || presets) &&
        !sdgo::unit_scripts_client::Attach(api, mod,
            primary ? modDirectory : std::wstring(), g_primaryCatalog.payloadHash,
            presets ? presetDirectory : std::wstring(), g_presetCatalog.payloadHash)) return 0;
    if ((primary || sdgo::conditional_forms::Enabled() || sdgo::unit_scripts_client::Enabled()) &&
        !sdgo::combat_mechanics_client::Attach(api, mod,
            primary ? modDirectory : std::wstring(), g_primaryCatalog.payloadHash,
            presets ? presetDirectory : std::wstring(), g_presetCatalog.payloadHash,
            g_data, g_find, !sdgo::conditional_forms::Enabled())) return 0;
    if ((primary || sdgo::conditional_forms::Enabled() || sdgo::combat_mechanics_client::Enabled() ||
         sdgo::unit_scripts_client::Enabled()) &&
        !sdgo::unit_stages::Attach(api, mod, g_primaryCatalog)) return 0;
    if (presets&&!sdgo::unit_stages::Attach(api, mod, g_presetCatalog,presetDirectory.c_str())) return 0;
    if (primary&&!sdgo::unit_programs::Attach(api, mod, g_primaryCatalog, &g_recordsReady)) return 0;
    if (primary&&!RegisterResourceOverlay(modDirectory,"unit_catalog")) return 0;
    if (presets&&!RegisterResourceOverlay(presetDirectory,"unit_catalog_presets")) return 0;
    const unsigned protectedTextCount = boundary
        ? static_cast<unsigned>(boundary->TextCount()) : 0;
    if (boundary) {
        std::atomic_store_explicit(
            &g_localizationBoundary,
            std::shared_ptr<const ContentLocalizationBoundaryIndex>(
                std::move(boundary)),
            std::memory_order_release);
    }
    api->Log(mod, SDGO_LOG_INFO,
             "ready: %u validated native records and %u protected display texts; "
             "registration deferred to final data table",
             static_cast<unsigned>(g_catalog.records.size()),
             protectedTextCount);
    g_modReady = true;
    return 1;
}
