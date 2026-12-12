#include "fire_cache.h"
#include <cmath>
#include <cstring>
#include <stdexcept>

FireCache::~FireCache() {
    if (prefetch.valid()) prefetch.wait();
    if (decoder) CloseDecompressor(decoder);
    glDeleteTextures(GLsizei(textures.size()), textures.data());
}

void FireCache::Open(const std::filesystem::path& path) {
    file.open(path, std::ios::binary | std::ios::ate);
    if (!file) throw std::runtime_error("Cannot open campfire volume cache");
    auto fileSize = file.tellg();
    file.seekg(0);

    char magic[8]{};
    std::uint32_t dims[3]{}, frames = 0;
    float box[6]{};
    auto read = [&](auto& field) { file.read(reinterpret_cast<char*>(&field), sizeof(field)); };
    read(magic);
    read(dims);
    read(frames);
    read(frameRate);
    read(box);
    if (!file || std::memcmp(magic, "MDFIRE1", 8) || frames < 2 || frames > 1200 ||
        !std::isfinite(frameRate) || frameRate < 1.f || frameRate > 120.f)
        throw std::runtime_error("Invalid campfire volume cache header");
    for (int i = 0; i < 3; ++i) {
        if (dims[i] < 2 || dims[i] > 256 || !std::isfinite(box[i]) ||
            !std::isfinite(box[i + 3]) || box[i] >= box[i + 3])
            throw std::runtime_error("Invalid campfire volume dimensions");
        size[i] = int(dims[i]);
    }
    bounds = {{{box[0], box[1], box[2]}, {box[3], box[4], box[5]}}};

    size_t frameSize = size_t(size[0]) * size[1] * size[2] * 2;
    std::vector<std::uint32_t> lengths(frames);
    file.read(reinterpret_cast<char*>(lengths.data()), std::streamsize(lengths.size() * sizeof(lengths[0])));
    if (!file) throw std::runtime_error("Incomplete campfire frame index");
    offsets.reserve(frames + 1);
    offsets.push_back(std::uint64_t(file.tellg()));
    for (auto length : lengths) {
        if (!length || length > frameSize * 2)
            throw std::runtime_error("Invalid compressed campfire frame");
        offsets.push_back(offsets.back() + length);
    }
    if (fileSize < 0 || offsets.back() != std::uint64_t(fileSize))
        throw std::runtime_error("Incomplete campfire frame data");
    if (!CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF, nullptr, &decoder))
        throw std::runtime_error("Cannot initialize campfire frame decompression");
    unpacked.resize(frameSize);
    glGenTextures(GLsizei(textures.size()), textures.data());
    for (auto texture : textures) {
        glBindTexture(GL_TEXTURE_3D, texture);
        constexpr GLenum rg8 = 0x822B;
        glTexStorage3D(GL_TEXTURE_3D, 1, rg8, size[0], size[1], size[2]);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    }
}

void FireCache::Seek(float seconds) {
    int count = int(offsets.size()) - 1;
    float position = std::fmod(seconds * frameRate, float(count));
    int frame = int(position);
    blend = position - float(frame);
    if (loaded[1 - currentSlot] == frame) currentSlot = 1 - currentSlot;
    if (loaded[currentSlot] != frame) Upload(currentSlot, frame);
    int next = (frame + 1) % count;
    if (loaded[1 - currentSlot] != next) Upload(1 - currentSlot, next);

    // Both texture uploads have consumed the staging buffer. Decode one
    // frame ahead while the render thread draws the current pair.
    if (count > 2 && !prefetch.valid())
        prefetch = std::async(&FireCache::Decode, this, (next + 1) % count);
}

int FireCache::Decode(int frame) {
    packed.resize(size_t(offsets[frame + 1] - offsets[frame]));
    file.clear();
    file.seekg(std::streamoff(offsets[frame]));
    file.read(reinterpret_cast<char*>(packed.data()), std::streamsize(packed.size()));
    SIZE_T bytes = 0;
    if (!file || !Decompress(decoder, packed.data(), packed.size(), unpacked.data(), unpacked.size(), &bytes) ||
        bytes != unpacked.size()) return -1;
    return frame;
}

void FireCache::Upload(int slot, int frame) {
    // Join before accessing the shared decoder or buffers. Seeking or dropping
    // frames can bypass the prediction, in which case decode the exact frame.
    int ready = prefetch.valid() ? prefetch.get() : -1;
    if (ready != frame && Decode(frame) != frame)
        throw std::runtime_error("Cannot decode campfire frame");

    glBindTexture(GL_TEXTURE_3D, textures[slot]);
    GLint unpackAlignment = 0;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpackAlignment);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, size[0], size[1], size[2], GL_RG, GL_UNSIGNED_BYTE, unpacked.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, unpackAlignment);
    loaded[slot] = frame;
}
