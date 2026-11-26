#pragma once
#include <cstdint>
#include <cstdio>
#include <vector>
#include <string>

// Zero-dependency valid PNG writer using uncompressed DEFLATE stored blocks
inline bool WritePNG(const std::string& filename, int width, int height, const uint8_t* rgbTopDown) {
    auto writeBE32 = [](std::vector<uint8_t>& out, uint32_t v) {
        out.push_back((v >> 24) & 0xFF);
        out.push_back((v >> 16) & 0xFF);
        out.push_back((v >> 8) & 0xFF);
        out.push_back(v & 0xFF);
    };

    auto crc32 = [](const uint8_t* data, size_t len) -> uint32_t {
        uint32_t c = 0xFFFFFFFFu;
        for (size_t i = 0; i < len; ++i) {
            c ^= data[i];
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        return c ^ 0xFFFFFFFFu;
    };

    auto appendChunk = [&](std::vector<uint8_t>& out, const char type[4], const std::vector<uint8_t>& payload) {
        writeBE32(out, static_cast<uint32_t>(payload.size()));
        size_t start = out.size();
        out.insert(out.end(), type, type + 4);
        out.insert(out.end(), payload.begin(), payload.end());
        uint32_t crc = crc32(out.data() + start, 4 + payload.size());
        writeBE32(out, crc);
    };

    std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

    std::vector<uint8_t> ihdr;
    writeBE32(ihdr, static_cast<uint32_t>(width));
    writeBE32(ihdr, static_cast<uint32_t>(height));
    ihdr.push_back(8); // bit depth
    ihdr.push_back(2); // RGB
    ihdr.push_back(0); // compression
    ihdr.push_back(0); // filter
    ihdr.push_back(0); // interlace
    appendChunk(png, "IHDR", ihdr);

    // Raw scanlines (filter byte 0 per row)
    std::vector<uint8_t> raw;
    raw.reserve(static_cast<size_t>(height) * (1 + width * 3));
    for (int y = 0; y < height; ++y) {
        raw.push_back(0);
        const uint8_t* row = rgbTopDown + static_cast<size_t>(y) * width * 3;
        raw.insert(raw.end(), row, row + width * 3);
    }

    // Zlib wrapper around uncompressed DEFLATE stored blocks
    std::vector<uint8_t> zdata;
    zdata.push_back(0x78);
    zdata.push_back(0x01);

    size_t pos = 0;
    const size_t maxBlock = 65535;
    while (pos < raw.size()) {
        size_t chunkLen = raw.size() - pos;
        if (chunkLen > maxBlock) chunkLen = maxBlock;
        bool isLast = (pos + chunkLen >= raw.size());
        zdata.push_back(isLast ? 0x01 : 0x00);
        uint16_t len16 = static_cast<uint16_t>(chunkLen);
        uint16_t nlen16 = ~len16;
        zdata.push_back(len16 & 0xFF);
        zdata.push_back((len16 >> 8) & 0xFF);
        zdata.push_back(nlen16 & 0xFF);
        zdata.push_back((nlen16 >> 8) & 0xFF);
        zdata.insert(zdata.end(), raw.begin() + pos, raw.begin() + pos + chunkLen);
        pos += chunkLen;
    }

    // Adler-32 checksum
    uint32_t s1 = 1, s2 = 0;
    for (uint8_t b : raw) {
        s1 = (s1 + b) % 65521;
        s2 = (s2 + s1) % 65521;
    }
    writeBE32(zdata, (s2 << 16) | s1);

    appendChunk(png, "IDAT", zdata);
    appendChunk(png, "IEND", {});

    std::FILE* fp = std::fopen(filename.c_str(), "wb");
    if (!fp) return false;
    bool ok = std::fwrite(png.data(), 1, png.size(), fp) == png.size();
    std::fclose(fp);
    return ok;
}
