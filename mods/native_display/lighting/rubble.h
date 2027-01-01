#pragma once
#include "damage.h"
#include <cstdint>
#include <functional>
#include <vector>

namespace sdgo::graphics {
// A destroyed building breaks into slabs of its own walls. They come down in
// the order the structure loses its support, pile up, and sink away later.
// This is a picture only: the game alone decides what is destroyed, and the
// collision it puts in place is never touched.
struct RubbleVertex { Point3 p, n; float u{}, v{}; };
static_assert(sizeof(RubbleVertex)==32);
// Three vertices per triangle, in world space. One surface per material.
struct RubbleSurface { std::vector<RubbleVertex> triangles; };
struct RubbleChunk {
    struct Range { unsigned surface{}, start{}, count{}; };
    std::vector<Range> parts;             // ranges of vertices, three per triangle
    Point3 home{}, half{};                // centre when whole, half extents
    Point3 at{}, velocity{}, spin{};
    float turn[4]{0,0,0,1};               // quaternion
    float release{}, sink{}, scale{1};
    float veil{};                         // 0 solid, 1 see-through
    bool resting{}, landed{}, gone{};
};
struct RubblePuff { Point3 at; float size{}; };
struct RubbleSettings {
    Point3 hit{}, push{};                 // where the last blow landed and its direction
    std::uint32_t seed{1};
    bool weightless{};
    unsigned most{28};                    // upper limit of chunks
};
class Rubble {
public:
    using Ground=std::function<float(float x,float z)>;
    bool Break(const std::vector<RubbleSurface>& surfaces, const RubbleSettings& settings, Ground ground);
    // Advances the fall. Returns false once everything has gone.
    bool Step(float seconds);
    // Pieces between the camera and the player turn see-through, as the
    // game's own buildings do, so that debris never hides the fight.
    void Reveal(Point3 eye, Point3 player, float seconds);
    // When the building below came down as well, the pieces fall on to where
    // that one stood. Returns true when this changed anything.
    bool Lose(const Rubble& below);
    void Place(const RubbleChunk& chunk, float world[16]) const;
    const std::vector<RubbleVertex>& Vertices() const { return vertices_; }
    const std::vector<RubbleChunk>& Chunks() const { return chunks_; }
    std::vector<RubblePuff> TakePuffs() { return std::move(puffs_); }
    float Age() const { return age_; }
private:
    struct Pile { Point3 low{}; float cell{}; int across{}, deep{}; std::vector<float> height; };
    float Floor(float x, float z) const;
    void Heap(const RubbleChunk& chunk);
    std::vector<RubbleVertex> vertices_;
    std::vector<RubbleChunk> chunks_;
    std::vector<RubblePuff> puffs_;
    Ground ground_;
    Pile pile_;
    RubbleSettings settings_;
    Point3 low_{}, high_{};
    float age_{}, settled_{}, deck_{};    // deck: the height it stood on
};
}
