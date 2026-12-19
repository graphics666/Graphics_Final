#pragma once

#include "gl_loader.h"
#include "math_utils.h"
#include <compressapi.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
#include <vector>

class FireCache {
public:
    ~FireCache();
    FireCache() = default;
    FireCache(const FireCache&) = delete;
    FireCache& operator=(const FireCache&) = delete;

    void Open(const std::filesystem::path& path);
    void Seek(float seconds);
    bool Available() const { return !offsets.empty(); }
    // Four consecutive samples for the cyclic cubic B-spline, starting at t-1.
    GLuint Sample(int i) const { return textures[slots[i]]; }
    float Blend() const { return blend; }
    Vec3 Min() const { return bounds[0]; }
    Vec3 Max() const { return bounds[1]; }

private:
    struct Decoded {
        int frame = -1;
        std::vector<std::uint8_t> bytes;
    };
    void Decode(int frame, Decoded& result);
    void DecodeAhead(int frame, int count);
    void Upload(int slot, int frame);

    std::ifstream file;
    std::vector<std::uint64_t> offsets;
    std::vector<std::uint8_t> packed;
    std::array<Decoded, 2> ahead;
    std::future<void> prefetch;
    std::array<Vec3, 2> bounds{};
    std::array<GLuint, 4> textures{};
    std::array<int, 4> loaded{{-1, -1, -1, -1}}, slots{};
    std::array<int, 3> size{};
    DECOMPRESSOR_HANDLE decoder = nullptr;
    float frameRate = 0.0f, blend = 0.0f;
};
