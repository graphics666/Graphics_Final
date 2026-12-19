#pragma once
#include "math_utils.h"
#include <array>

namespace soot {
// Relative spectral radiance. The common 2hc^2 and wavelength step cancel
// when normalizing by the reference luminance. Wavelengths are in nm.
inline Vec3 radiance(float kelvin, bool particles) {
    Vec3 xyz{};
    for (int nm = 380; nm <= 780; nm += 2) {
        auto bell = [nm](float center, float left, float right) {
            float d = (nm - center) / (nm < center ? left : right);
            return expf(-.5f * d * d);
        };
        // Wyman et al. analytic fit to the CIE 1931 2-degree observer.
        Vec3 cie{
            1.056f * bell(599.8f,37.9f,31.f) + .362f * bell(442,16,26.7f) - .065f * bell(501.1f,20.4f,26.2f),
            .821f * bell(568.8f,46.9f,40.5f) + .286f * bell(530.9f,16.3f,31.1f),
            1.217f * bell(437,11.8f,36) + .681f * bell(459,26,13.8f)
        };
        float spectrum = powf(550.f / nm, particles ? 6.39f : 5.f) / expm1f(1.438777e7f / (nm * kelvin));
        xyz = xyz + cie * spectrum;
    }
    return {Dot(xyz, {3.2406f, -1.5372f, -.4986f}), Dot(xyz, {-.9689f, 1.8758f, .0415f}),
            Dot(xyz, {.0557f, -.2040f, 1.0570f})};
}

// Cache intensity is a reaction proxy. Compress the Planck luminance range
// locally before exposure, preserving the white-balanced linear RGB ratios.
inline auto buildLut() {
    std::array<std::array<float, 4>, 1024> lut{};
    const Vec3 white = radiance(4600.f, false);
    const float reference = radiance(1700.f, true).x;
    for (size_t i = 0; i < lut.size(); ++i) {
        float t = float(i) / (lut.size() - 1);
        Vec3 rgb = radiance(1120.f + 1040.f * t, true);
        float r = powf(rgb.x / reference, .38f);
        float gain = r / rgb.x * white.x;
        lut[i] = {r, std::max(0.f, rgb.y * gain / white.y), std::max(0.f, rgb.z * gain / white.z), 1.f};
    }
    return lut;
}
}
