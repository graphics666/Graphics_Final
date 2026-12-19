#pragma once
#include "math_utils.h"
#include <array>
#include <filesystem>
#include <vector>

// Seasonal flower geometry is grouped separately in the landscape index buffer.
inline constexpr int blossomMaterial = 35;

struct Vertex {
    Vec3 position, normal;
    float u, v, material, variation;
};

struct TreeWindRange {
    size_t first, end;
    Vec3 root;
    float height;
    bool driftingLeaves = false;
};

struct HearthLog {
    Vec3 base, tip;
    float radius, tipRadius, bend;
    int sides, segments;
};
extern const std::array<HearthLog, 3> hearthCrossLogs;

// Contiguous triangle ranges in the original, unindexed landscape mesh.
struct HearthMesh {
    size_t coals, logs, end;
};

struct RainBasin {
    float x, z, width, depth, angle;
};
inline constexpr float rainWaterLevel = -.038f;
extern const std::array<RainBasin, 3> rainBasins;

float groundHeight(float x,float z);
inline constexpr float walkHalfExtent = 32.f;
inline constexpr float meadowCoverSpan = 80.f;
inline constexpr float mountainHalfSpan = 256.f;
float meadowCover(float x, float z);
void loadMountainElevation(const std::filesystem::path& file);

struct MountainSurface {
    int size = 0;
    std::vector<unsigned char> bgra;
    float forestCover(float x, float z) const;
};

std::vector<Vertex> makeLandscape(size_t& meadowStart, size_t& meadowEnd, const std::filesystem::path& scannedRocks,
                                  const std::filesystem::path& saplings, const std::filesystem::path& matureFirs,
                                  const MountainSurface& surface,
                                  std::vector<TreeWindRange>& trees, HearthMesh& fuel);
