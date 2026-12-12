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
    GLuint Current() const { return textures[currentSlot]; }
    GLuint Next() const { return textures[1 - currentSlot]; }
    float Blend() const { return blend; }
    Vec3 Min() const { return bounds[0]; }
    Vec3 Max() const { return bounds[1]; }

private:
    int Decode(int frame);
    void Upload(int slot, int frame);

    std::ifstream file;
    std::vector<std::uint64_t> offsets;
    std::vector<std::uint8_t> packed, unpacked;
    std::future<int> prefetch;
    std::array<Vec3, 2> bounds{};
    std::array<GLuint, 2> textures{};
    std::array<int, 2> loaded{{-1, -1}};
    std::array<int, 3> size{};
    DECOMPRESSOR_HANDLE decoder = nullptr;
    int currentSlot = 0;
    float frameRate = 0.0f, blend = 0.0f;
};
