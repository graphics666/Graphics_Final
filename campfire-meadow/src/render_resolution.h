#pragma once

#include <algorithm>
#include <array>
#include <cmath>

struct RenderSize {
    int width = 0, height = 0;
};

struct RenderPreset {
    const wchar_t* label;
    RenderSize limit;

    RenderSize ForDisplay(RenderSize display) const {
        if (!limit.width || display.width <= 0 || display.height <= 0) return display;
        // The window manager can round a 16:9 client area by one pixel.
        if (std::abs(display.width * 9 - display.height * 16) <= 16) return limit;
        // Keep square pixels on other aspect ratios without exceeding the preset.
        double scale = std::min(double(limit.width) / display.width, double(limit.height) / display.height);
        return {std::max(1, int(std::lround(display.width * scale))),
                std::max(1, int(std::lround(display.height * scale)))};
    }
};

inline constexpr std::array<RenderPreset, 4> renderPresets{{
    {L"1080p", {1920, 1080}},
    {L"2K",    {2560, 1440}},
    {L"4K",    {3840, 2160}},
    {L"原生",  {}}
}};
