#pragma once
#include "map_query_profile.h"
#include "native_shape_bounds.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "combat_math.h"

namespace battle_ai::native {

// Layouts and function signatures are for the manifest-verified 32-bit
// GOnline build. Addresses are supplied by the core symbol resolver.
struct Ray3 {
    Vec3 origin;
    Vec3 direction;
};

struct Aabb {
    Vec3 min;
    Vec3 max;
};

using QueryFn =
    void(__thiscall*)(void* quadtree, void** scenes, int* count, int capacity, const Aabb* bounds);
using SegmentAabbFn =
    bool(__cdecl*)(const Vec3* segmentCenter, const Vec3* halfDelta, const Aabb* bounds);
using TerrainRayFn = bool(__thiscall*)(void* scene, const Ray3* ray, float* distance);
using RayObbFn = bool(__cdecl*)(const Ray3* ray, const void* obb, float* distance);
using RaySphereFn = bool(__cdecl*)(const Ray3* ray, const void* sphere, float* distance);

// RoadSearch returns native-allocated Vec3 storage. Initialize *count to zero,
// copy the required points, then release the returned pointer with NativeFreeFn.
using RouteSearchFn = Vec3*(__thiscall*)(void* navigation, std::uint32_t objectId, Vec3 start,
                                        Vec3 end, Vec3* unused, std::uint32_t* count);
using NativeFreeFn = void(__cdecl*)(void* allocation);

constexpr std::uint32_t kTerrainAttrSpace = 0x400u;

enum class TerrainSupportStatus { Missing,Valid,Outside,Invalid };
struct TerrainSupportSample {float height=0;Vec3 normal{};float spacing=25;std::uint32_t attributes=0;};
using TerrainSupportFn=TerrainSupportStatus(*)(void*,Vec3,TerrainSupportSample&);

struct NavigationApi {
    QueryFn query = nullptr;
    SegmentAabbFn segmentAabb = nullptr;
    TerrainRayFn terrainRay = nullptr;
    RayObbFn rayObb = nullptr;
    RaySphereFn raySphere = nullptr;
    TerrainSupportFn support=nullptr;
    void* supportContext=nullptr;
    NativeShapeBounds* shapeBounds=nullptr;
};

enum class MotionSafety {
    Safe,
    Blocked,
    Unavailable
};
struct MotionSafetyDiagnostic {
    uint32_t stage=0;
    void* scene=nullptr;
    void* object=nullptr;
    void* predicate=nullptr;
    int count=0;
};

static_assert(sizeof(Vec3) == 12, "GOnline Vec3 ABI changed");
static_assert(sizeof(Ray3) == 24, "GOnline Ray3 ABI changed");
static_assert(sizeof(Aabb) == 24, "GOnline AABB ABI changed");

namespace detail {

constexpr std::size_t kDocumentQuadTree = 0x82C4;
constexpr std::size_t kOwnerScene = 0x34;
constexpr std::size_t kSceneBackPointer = 0x0C;
constexpr std::size_t kObjectId = 0x04;
constexpr std::size_t kObjectTeam = 0x20;
constexpr std::size_t kSceneAabb = 0xBC;
constexpr std::size_t kObbCount = 0xD4;
constexpr std::size_t kObbArray = 0xD8;
constexpr std::size_t kSphereCount = 0xDC;
constexpr std::size_t kSphereArray = 0xE0;
constexpr std::size_t kSphereEnabled = 0x115;
constexpr std::size_t kObbStride = 0x84;
constexpr std::size_t kSphereStride = 0x20;
constexpr int kSceneCapacity = 1024;
constexpr int kShapeCountLimit = 4096;
constexpr double kLengthEpsilon = 1.0e-6;
constexpr double kEndpointEpsilon = 1.0e-3;

using SceneIsAFn = bool(__thiscall*)(void* scene, int kind);
using ObjectIsAFn = bool(__thiscall*)(void* object, int kind);

inline bool ValidShapeArray(const std::uint8_t* array, int count, std::size_t stride) noexcept {
    if (count < 0 || count > kShapeCountLimit) return false;
    if (count == 0) return true;
    if (!array) return false;

    const std::size_t last = static_cast<std::size_t>(count - 1);
    if (last > (static_cast<std::size_t>(UINTPTR_MAX) - stride) / stride) return false;
    const std::size_t extent = last * stride + stride;
    return reinterpret_cast<std::uintptr_t>(array) <= UINTPTR_MAX - extent;
}

inline bool BlockingHit(bool hit, float distance, double length) noexcept {
    if (!hit) return false;
    if (!std::isfinite(distance)) return true;
    return distance >= 0.0f &&
           static_cast<double>(distance) < length - kEndpointEpsilon;
}

inline bool ValidAabb(const Aabb& bounds) noexcept {
    return Finite(bounds.min) && Finite(bounds.max) &&
           bounds.min.x <= bounds.max.x &&
           bounds.min.y <= bounds.max.y &&
           bounds.min.z <= bounds.max.z;
}

inline bool Intersects(const Aabb& left, const Aabb& right) noexcept {
    return left.min.x <= right.max.x && left.max.x >= right.min.x &&
           left.min.y <= right.max.y && left.max.y >= right.min.y &&
           left.min.z <= right.max.z && left.max.z >= right.min.z;
}

inline MotionSafety MotionSafetyUnsafe(const NavigationApi& api, std::uint8_t* document,
                                       std::uint8_t* owner, Vec3 current,
                                       Vec3 destination,MotionSafetyDiagnostic* diagnostic=nullptr) noexcept {
    if(diagnostic)diagnostic->stage=1;
    if (!api.query || !api.segmentAabb || !document || !owner ||
        !Finite(current) || !Finite(destination)) {
        return MotionSafety::Unavailable;
    }

    if(diagnostic)diagnostic->stage=2;
    auto* quadtree = *reinterpret_cast<void**>(document + kDocumentQuadTree);
    auto* ownerScene = *reinterpret_cast<std::uint8_t**>(owner + kOwnerScene);
    if (!quadtree || !ownerScene) return MotionSafety::Unavailable;

    if(diagnostic)diagnostic->stage=3;
    const auto start = *reinterpret_cast<const Aabb*>(ownerScene + kSceneAabb);
    if (!ValidAabb(start)) return MotionSafety::Unavailable;

    if(diagnostic)diagnostic->stage=4;
    const Vec3 delta = destination - current;
    const Aabb finish = {start.min + delta, start.max + delta};
    if (!Finite(delta) || !ValidAabb(finish)) return MotionSafety::Unavailable;

    const Aabb queryBounds = {
        {(std::min)(start.min.x, finish.min.x),
         (std::min)(start.min.y, finish.min.y),
         (std::min)(start.min.z, finish.min.z)},
        {(std::max)(start.max.x, finish.max.x),
         (std::max)(start.max.y, finish.max.y),
         (std::max)(start.max.z, finish.max.z)}
    };
    const Vec3 ownerCenter = (start.min + start.max) * 0.5f;
    const Vec3 ownerHalf = (start.max - start.min) * 0.5f;
    const Vec3 segmentCenter = ownerCenter + delta * 0.5f;
    const Vec3 halfDelta = delta * 0.5f;
    if(diagnostic)diagnostic->stage=5;
    if (!ValidAabb(queryBounds) || !Finite(ownerCenter) || !Finite(ownerHalf) ||
        !Finite(segmentCenter) || !Finite(halfDelta)) {
        return MotionSafety::Unavailable;
    }

    void* scenes[kSceneCapacity] = {};
    int sceneCount = 0;
    if(diagnostic)diagnostic->stage=6;
    api.query(quadtree, scenes, &sceneCount, kSceneCapacity, &queryBounds);
    if(diagnostic){diagnostic->stage=7;diagnostic->count=sceneCount;}
    if (sceneCount < 0 || sceneCount >= kSceneCapacity) {
        return MotionSafety::Unavailable;
    }

    for (int sceneIndex = 0; sceneIndex < sceneCount; ++sceneIndex) {
        auto* scene = static_cast<std::uint8_t*>(scenes[sceneIndex]);
        if(diagnostic){diagnostic->stage=8;diagnostic->scene=scene;diagnostic->object=nullptr;diagnostic->predicate=nullptr;}
        if (!scene) return MotionSafety::Unavailable;
        if (scene == ownerScene) continue;

        if(diagnostic)diagnostic->stage=9;
        auto* object = *reinterpret_cast<std::uint8_t**>(scene + kSceneBackPointer);
        if(diagnostic)diagnostic->object=object;
        if (!object) {
            if(diagnostic)diagnostic->stage=10;
            auto** sceneVtable = *reinterpret_cast<void***>(scene);
            if (!sceneVtable || !sceneVtable[5]) return MotionSafety::Unavailable;
            const auto sceneIsA = reinterpret_cast<SceneIsAFn>(sceneVtable[5]);
            if(diagnostic){diagnostic->stage=11;diagnostic->predicate=sceneVtable[5];}
            // This pass classifies gameplay DeathZone objects. Native scene
            // nodes without one include models, terrain, lights and effects;
            // their bounds alone are not evidence of a damage trigger. Verify
            // the CSceneObject base (kind 1), then leave physical geometry to
            // the separate body sweep instead of maintaining a subtype list.
            if (sceneIsA(scene, 1)) continue;
            return MotionSafety::Unavailable;
        }
        if (object == owner) continue;

        if(diagnostic)diagnostic->stage=12;
        auto** vtable = *reinterpret_cast<void***>(object);
        if (!vtable || !vtable[1]) return MotionSafety::Unavailable;
        const auto objectIsA = reinterpret_cast<ObjectIsAFn>(vtable[1]);
        if(diagnostic){diagnostic->stage=13;diagnostic->predicate=vtable[1];}
        if (!objectIsA(object, 0x22)) continue;

        if(diagnostic)diagnostic->stage=14;
        const auto deathBounds = *reinterpret_cast<const Aabb*>(scene + kSceneAabb);
        if (!ValidAabb(deathBounds)) return MotionSafety::Unavailable;
        const Aabb expanded = {
            deathBounds.min - ownerHalf,
            deathBounds.max + ownerHalf
        };
        if (!ValidAabb(expanded)) return MotionSafety::Unavailable;
        if (!api.segmentAabb(&segmentCenter, &halfDelta, &expanded)) continue;

        // A bot already overlapping this zone gets one chance to leave it
        // completely. Every other overlap, including a thin zone crossed
        // between clear endpoints, rejects the generated movement.
        if (Intersects(start, deathBounds) && !Intersects(finish, deathBounds)) continue;
        return MotionSafety::Blocked;
    }
    return MotionSafety::Safe;
}

inline bool FreshLineClearUnsafe(const NavigationApi& api, std::uint8_t* document,
                                 std::uint8_t* owner, std::uint32_t targetId,
                                 Vec3 from, Vec3 to,
                                 bool ignoreFriendly = false) noexcept {
    profile::Timer cost(profile::Work::Visibility);
    if (!api.query || !api.segmentAabb || !api.terrainRay || !api.rayObb ||
        !api.raySphere || !document || !owner || targetId == 0 ||
        !Finite(from) || !Finite(to)) {
        return false;
    }

    auto* quadtree = *reinterpret_cast<void**>(document + kDocumentQuadTree);
    auto* ownerScene = *reinterpret_cast<void**>(owner + kOwnerScene);
    if (!quadtree || !ownerScene) return false;

    const Vec3 delta = to - from;
    const double length = Length(delta);
    if (!std::isfinite(length)) return false;
    if (length <= kLengthEpsilon) return true;

    const Ray3 ray = {from, delta * static_cast<float>(1.0 / length)};
    if (!Finite(ray.direction)) return false;

    const Vec3 center = (from + to) * 0.5f;
    const Vec3 halfDelta = delta * 0.5f;
    if (!Finite(center) || !Finite(halfDelta)) return false;
    const Aabb bounds = {
        {from.x < to.x ? from.x : to.x,
         from.y < to.y ? from.y : to.y,
         from.z < to.z ? from.z : to.z},
        {from.x > to.x ? from.x : to.x,
         from.y > to.y ? from.y : to.y,
         from.z > to.z ? from.z : to.z}
    };

    // Keep query storage private to this call. The underlying quadtree and
    // scene graph are not synchronized for background access: invoke this only
    // serially from the game's update thread.
    void* scenes[kSceneCapacity] = {};
    int sceneCount = 0;
    api.query(quadtree, scenes, &sceneCount, kSceneCapacity, &bounds);
    if (sceneCount < 0 || sceneCount >= kSceneCapacity) return false;

    for (int sceneIndex = 0; sceneIndex < sceneCount; ++sceneIndex) {
        auto* scene = static_cast<std::uint8_t*>(scenes[sceneIndex]);
        if (!scene) return false;
        if (scene == ownerScene) continue;

        auto* object = *reinterpret_cast<std::uint8_t**>(scene + kSceneBackPointer);
        if (object == owner) continue;
        if (object && *reinterpret_cast<std::uint32_t*>(object + kObjectId) == targetId) {
            continue;
        }

        const auto* sceneBounds = reinterpret_cast<const Aabb*>(scene + kSceneAabb);
        if (!ValidAabb(*sceneBounds)) return false;
        if (!api.segmentAabb(&center, &halfDelta, sceneBounds)) continue;

        auto** vtable = *reinterpret_cast<void***>(scene);
        if (!vtable || !vtable[5]) return false;
        const auto sceneIsA = reinterpret_cast<SceneIsAFn>(vtable[5]);

        float distance = 0.0f;
        if (sceneIsA(scene, 3)) {
            const bool hit = api.terrainRay(scene, &ray, &distance);
            if (BlockingHit(hit, distance, length)) {
                return false;
            }
            continue;
        }
        // Native ranged visibility ignores a non-neutral same-team body.
        // Strict callers such as melee leave ignoreFriendly disabled.
        if (ignoreFriendly && object) {
            const int ownerTeam =
                *reinterpret_cast<const int*>(owner + kObjectTeam);
            const int objectTeam =
                *reinterpret_cast<const int*>(object + kObjectTeam);
            if (ownerTeam != 0 && ownerTeam != 5 &&
                objectTeam != 0 && objectTeam != 5 &&
                ownerTeam == objectTeam) {
                continue;
            }
        }

        const int obbCount = *reinterpret_cast<const int*>(scene + kObbCount);
        auto* obbs = *reinterpret_cast<std::uint8_t**>(scene + kObbArray);
        if (!ValidShapeArray(obbs, obbCount, kObbStride)) return false;
        for (int obbIndex = 0; obbIndex < obbCount; ++obbIndex) {
            const auto obb=obbs+static_cast<std::size_t>(obbIndex)*kObbStride;
            const bool culled=api.shapeBounds&&!api.shapeBounds->MayAffect(obb,from,to);
            if(culled&&!api.shapeBounds->Audit())continue;
            distance = 0.0f;
            const bool hit =
                api.rayObb(&ray, obb,
                           &distance);
            if(culled)api.shapeBounds->Audited(BlockingHit(hit,distance,length));
            if (BlockingHit(hit, distance, length)) {
                return false;
            }
        }

        int sphereCount = 0;
        std::uint8_t* spheres = nullptr;
        if (*(scene + kSphereEnabled) != 0) {
            sphereCount = *reinterpret_cast<const int*>(scene + kSphereCount);
            spheres = *reinterpret_cast<std::uint8_t**>(scene + kSphereArray);
        }
        if (!ValidShapeArray(spheres, sphereCount, kSphereStride)) return false;
        for (int sphereIndex = 0; sphereIndex < sphereCount; ++sphereIndex) {
            distance = 0.0f;
            const bool hit =
                api.raySphere(&ray,
                              spheres + static_cast<std::size_t>(sphereIndex) * kSphereStride,
                              &distance);
            if (BlockingHit(hit, distance, length)) {
                return false;
            }
        }
    }
    return true;
}

} // namespace detail

inline bool FreshLineClear(const NavigationApi& api, std::uint8_t* document,
                           std::uint8_t* owner, std::uint32_t targetId,
                           Vec3 from, Vec3 to,
                           bool ignoreFriendly = false) noexcept {
#if defined(_MSC_VER) && defined(_WIN32)
    // Keep the SEH frame free of objects with non-trivial destructors.
    __try {
        return detail::FreshLineClearUnsafe(
            api, document, owner, targetId, from, to, ignoreFriendly);
    } __except (1 /* EXCEPTION_EXECUTE_HANDLER */) {
        return false;
    }
#else
    return detail::FreshLineClearUnsafe(
        api, document, owner, targetId, from, to, ignoreFriendly);
#endif
}

inline MotionSafety CheckMotionSafety(const NavigationApi& api, std::uint8_t* document,
                                      std::uint8_t* owner, Vec3 current,
                                      Vec3 destination,MotionSafetyDiagnostic* diagnostic=nullptr) noexcept {
#if defined(_MSC_VER) && defined(_WIN32)
    __try {
        return detail::MotionSafetyUnsafe(api, document, owner, current, destination,diagnostic);
    } __except (1 /* EXCEPTION_EXECUTE_HANDLER */) {
        return MotionSafety::Unavailable;
    }
#else
    return detail::MotionSafetyUnsafe(api, document, owner, current, destination,diagnostic);
#endif
}

} // namespace battle_ai::native
