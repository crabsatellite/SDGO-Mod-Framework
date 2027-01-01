#pragma once
#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace sdgo::graphics {
// Wounds are remembered in the space of the armour part they hit. The part
// carries them through every animation, and the surface pass shapes them per
// pixel. Nothing here changes health, collision or any message.
enum class WoundKind : unsigned { Slash, Melt, Chip, Blast, Scuff };
struct Point3 { float x{}, y{}, z{}; };
struct Impact {
    WoundKind kind{};
    Point3 from, to;       // world points on the armour; equal for a point hit
    Point3 direction;      // unit vector of travel
    float radius{};
};
struct Part {
    std::uint32_t node{};
    std::array<float,16> world{};
    Point3 low{}, high{};  // local bounds
};
// Ready for the pixel shader: point + radius, end + kind, direction + heat.
struct PartDamage {
    static constexpr unsigned kWounds=6;
    float state[4]{};   // wound count, wear by lost armour, unit, seed
    float wounds[kWounds*3][4]{};
};
struct Leak { Point3 at, away; float age{}; WoundKind kind{}; };
class UnitDamage {
    struct Wound { Point3 a, b, dir; float radius{}, seed{}; WoundKind kind{}; float born{}; };
    std::unordered_map<std::uint32_t,std::vector<Wound>> parts_;
    int health_{}, full_{};
    unsigned count_{};
public:
    const void* model{};
    unsigned lastFrame{};
    // A respawn or a full repair returns clean armour.
    void Health(int now, int maximum);
    float Wear() const;
    void Add(const Impact& hit, const std::vector<Part>& parts, float now);
    void Clear() { parts_.clear(); count_=0; }
    bool Empty() const { return parts_.empty(); }
    unsigned Count() const { return count_; }
    void Describe(std::uint32_t node, float now, PartDamage& out) const;
    // One of the open wounds, as a world point with the way out of the armour.
    // Paint chips and scuffs never open the armour.
    bool Open(unsigned pick, const std::vector<Part>& parts, float now, Leak& out) const;
};
// How often a unit that has lost this share of its armour leaks smoke and
// throws sparks, in events per second.
float SmokeRate(float wear);
float SparkRate(float wear);
// Seconds since the hit to visible glow. Metal cools quickly from white to
// red and then keeps a dull ember for a long while.
float Heat(WoundKind kind, float age);
bool ToLocal(const std::array<float,16>& world, Point3 p, bool point, Point3& out);
Point3 ToWorld(const std::array<float,16>& world, Point3 p);
bool HitTriangle(Point3 origin, Point3 direction, Point3 a, Point3 b, Point3 c, float& distance);
}
