#include "shader.h"
#include "landscape.h"
#include "fluid_sim.h"
#include "fire_cache.h"
#include "weather_hud.h"
#include "png_writer.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <array>
#include <stdexcept>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>

extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

namespace fs = std::filesystem;
constexpr GLenum cubeMap = 0x8513, cubePositiveX = 0x8515, depth24 = 0x81A6;
constexpr GLenum colorAttachment2 = 0x8CE2;
constexpr GLenum imageArray = 0x8C1A;
constexpr GLenum clipDistance0 = 0x3000;
constexpr GLenum elementArrayBuffer = 0x8893;
constexpr float nearZ = .055f, farZ = 285.f, focal = 1.93f;
// Half-resolution aerial perspective keeps mountain silhouettes and smoke
// edges stable while still avoiding a full-resolution volumetric pass.
constexpr int atmosphereReduction = 2;
constexpr int uhdPreset = 2;
constexpr int defaultWindowWidth = 1600, defaultWindowHeight = 900;

struct Camera {
    Vec3 eye{.0f, 1.46f, -6.1f};
    float yaw = .084f, pitch = .062f;
    Vec3 front() const { return {sinf(yaw) * cosf(pitch), sinf(pitch), cosf(yaw) * cosf(pitch)}; }
    Vec3 right() const { return {cosf(yaw), 0.f, -sinf(yaw)}; }
    void walk(float forward, float side, float step) {
        float length = hypotf(forward, side);
        if (length <= 0.f) return;
        Vec3 delta = (Vec3{sinf(yaw), 0.f, cosf(yaw)} * forward + right() * side) * (step / length);
        Vec3 next = eye + delta;
        float r = hypotf(next.x, next.z);
        if (r < 1.48f) {
            if (r < .001f) return;
            next.x *= 1.48f / r;
            next.z *= 1.48f / r;
        }
        next.x = std::clamp(next.x, -walkHalfExtent, walkHalfExtent);
        next.z = std::clamp(next.z, -walkHalfExtent, walkHalfExtent);
        next.y = groundHeight(next.x, next.z) + 1.46f;
        eye = next;
    }
};

struct State {
    Camera cam;
    HudControls controls;
    float contentScale = 1.f;
    bool paused = false, snap = false, drag = false;
    double prevX = 0, prevY = 0;
    float time = 2.7f;
    float cacheStart = 2.35f;
    int captureFrames = 1;
    float fireActivity = 1.f;
    int activeControl = HudControls::None;
    bool mouseDown = false;
};

// GLFW scales the client area for the current monitor. Fit the resulting
// window, including its title bar, within that monitor's desktop work area.
void fitToWorkArea(GLFWwindow* window, bool initial) {
    if (glfwGetWindowAttrib(window, GLFW_MAXIMIZED) || glfwGetWindowAttrib(window, GLFW_ICONIFIED)) return;
    HMONITOR monitor = MonitorFromWindow(glfwGetWin32Window(window), MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{sizeof(MONITORINFO)};
    if (!GetMonitorInfoW(monitor, &info)) return;
    const RECT& area = info.rcWork;
    int left, top, right, bottom, width, height;
    glfwGetWindowFrameSize(window, &left, &top, &right, &bottom);
    glfwGetWindowSize(window, &width, &height);
    int availableW = area.right - area.left - left - right;
    int availableH = area.bottom - area.top - top - bottom;
    if (std::min({width, height, availableW, availableH}) <= 0) return;
    // Keep the user's position when moving between displays unless it no longer fits.
    if (!initial && width <= availableW && height <= availableH) return;
    // Windows can clip one axis before the first show. Restore the design
    // aspect ratio on launch, but preserve manual resizes on DPI changes.
    const int baseW = initial ? defaultWindowWidth : width;
    const int baseH = initial ? defaultWindowHeight : height;
    const double fit = std::min({double(width) / baseW, double(height) / baseH,
                                 .94 * availableW / baseW, .94 * availableH / baseH});
    width = std::max(1, int(std::lround(baseW * fit)));
    height = std::max(1, int(std::lround(baseH * fit)));
    glfwSetWindowSize(window, width, height);
    glfwSetWindowPos(window, area.left + left + (availableW - width) / 2,
                     area.top + top + (availableH - height) / 2);
}

void onKey(GLFWwindow* w, int key, int, int action, int) {
    State& s = *static_cast<State*>(glfwGetWindowUserPointer(w));
    auto& controls = s.controls;
    if (controls.focus != HudControls::None && (key == GLFW_KEY_LEFT || key == GLFW_KEY_RIGHT) &&
        (action == GLFW_PRESS || action == GLFW_REPEAT)) {
        int step = key == GLFW_KEY_RIGHT ? 1 : -1;
        if (controls.focus == HudControls::Resolution) {
            if (action == GLFW_PRESS)
                controls.preset = std::clamp(controls.preset + step, 0, int(renderPresets.size()) - 1);
        } else {
            float& value = controls.Slider(controls.focus);
            if (controls.focus == HudControls::Fire)
                value = std::clamp((std::round(value * 40.f) + step) / 40.f, 0.f, 1.f);
            else
                value = std::clamp(value + step * .035f, 0.f, 1.f);
        }
    }
    if (action != GLFW_PRESS) return;
    if (key >= GLFW_KEY_1 && key <= GLFW_KEY_4) controls.preset = key - GLFW_KEY_1;
    if (key == GLFW_KEY_TAB)
        controls.focus = controls.focus == HudControls::Resolution ? HudControls::None : controls.focus + 1;
    if (key == GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(w, GL_TRUE);
    if (key == GLFW_KEY_R) s.cam = Camera{};
    if (key == GLFW_KEY_SPACE) s.paused = !s.paused;
    if (key == GLFW_KEY_F12) s.snap = true;
}

void pointerInput(State& s, const WeatherHudLayout& layout, double x, double y, bool drag) {
    auto& controls = s.controls;
    controls.hoveredPreset = layout.PresetAt(x, y);
    if (drag && !s.mouseDown) {
        s.activeControl = controls.focus = layout.ControlAt(x, y);
        if (controls.hoveredPreset >= 0) controls.preset = controls.hoveredPreset;
    }
    if (drag && s.activeControl >= HudControls::Time && s.activeControl < HudControls::Resolution) {
        float& value = controls.Slider(s.activeControl);
        value = layout.ValueAt(x);
        if (s.activeControl == HudControls::Fire && fabsf(value - .5f) < .014f) value = .5f;
    } else if (drag && s.drag) {
        const float sensitivity = .003f / s.contentScale;
        s.cam.yaw += float(x - s.prevX) * sensitivity;
        s.cam.pitch = std::clamp(s.cam.pitch + float(s.prevY - y) * sensitivity, -1.44f, 1.44f);
    }
    if (!drag) s.activeControl = HudControls::None;
    s.mouseDown = drag;
    s.prevX = x; s.prevY = y; s.drag = drag && s.activeControl == HudControls::None;
}

WeatherHudLayout hudLayout(GLFWwindow* window, float contentScale) {
    int width, height;
    glfwGetWindowSize(window, &width, &height);
    return WeatherHudLayout::ForWindow(width, height, contentScale);
}

void input(GLFWwindow* w, State& s, float dt, const WeatherHudLayout& layout) {
    double x, y;
    glfwGetCursorPos(w, &x, &y);
    pointerInput(s, layout, x, y, glfwGetMouseButton(w, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS);
    if (s.controls.focus == HudControls::None)
        s.cam.yaw += dt * 1.25f * (glfwGetKey(w, GLFW_KEY_RIGHT) - glfwGetKey(w, GLFW_KEY_LEFT));
    s.cam.pitch = std::clamp(s.cam.pitch + dt * .82f * (glfwGetKey(w, GLFW_KEY_UP) - glfwGetKey(w, GLFW_KEY_DOWN)), -1.44f, 1.44f);
    float speed = glfwGetKey(w, GLFW_KEY_LEFT_SHIFT) ? 4.5f : 2.15f;
    s.cam.walk(float(glfwGetKey(w, GLFW_KEY_W) - glfwGetKey(w, GLFW_KEY_S)),
               float(glfwGetKey(w, GLFW_KEY_D) - glfwGetKey(w, GLFW_KEY_A)), dt * speed);
}

void bindTexture(int unit, GLenum type, GLuint id) {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(type, id);
}

GLuint texture(int unit, GLenum type) {
    GLuint id;
    glGenTextures(1, &id);
    bindTexture(unit, type, id);
    return id;
}

void sampling(GLenum target, GLint minFilter, GLint magFilter, GLint wrap) {
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, minFilter);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, magFilter);
    glTexParameteri(target, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(target, GL_TEXTURE_WRAP_T, wrap);
    if (target != GL_TEXTURE_2D) glTexParameteri(target, GL_TEXTURE_WRAP_R, wrap);
}

std::vector<unsigned char> readPpm(const fs::path& file, int& w, int& h) {
    std::ifstream in(file, std::ios::binary);
    std::string magic;
    int max = 0;
    in >> magic >> w >> h >> max;
    in.get();
    if (magic != "P6" || w <= 0 || h <= 0 || w > 8192 || h > 8192 || max != 255)
        throw std::runtime_error("Invalid texture " + file.string());
    std::vector<unsigned char> bytes(size_t(w) * h * 3);
    in.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
    if (!in) throw std::runtime_error("Incomplete texture " + file.string());
    return bytes;
}

void filterPhoto(GLenum target) {
    sampling(target, GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR, GL_REPEAT);
    // Extension support is checked once; grazing-angle ground textures need it most.
    if (glfwExtensionSupported("GL_EXT_texture_filter_anisotropic")) {
        GLfloat maxAnisotropy = 1.f;
        glGetFloatv(0x84FF, &maxAnisotropy);
        glTexParameterf(target, 0x84FE, std::min(8.f, maxAnisotropy));
    }
    glGenerateMipmap(target);
}

GLuint uploadPhoto(int unit, int w, int h, GLenum channels, GLint internalFormat, const unsigned char* bytes) {
    GLuint id = texture(unit, GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, w, h, 0, channels, GL_UNSIGNED_BYTE, bytes);
    filterPhoto(GL_TEXTURE_2D);
    return id;
}

GLuint photo(const fs::path& file, int unit, bool srgb = true) {
    int w = 0, h = 0;
    auto bytes = readPpm(file, w, h);
    return uploadPhoto(unit, w, h, GL_RGB, srgb ? 0x8C41 : GL_RGB, bytes.data());
}

GLuint floorPhotos(const fs::path& assets, const char* original, const char* sand, int unit, GLint format) {
    int w = 0, h = 0, sw = 0, sh = 0;
    auto floor = readPpm(assets / original, w, h);
    auto soil = readPpm(assets / sand, sw, sh);
    if (sw != w || sh != h) throw std::runtime_error("Floor and sand texture dimensions differ");
    GLuint id = texture(unit, imageArray);
    glTexImage3D(imageArray, 0, format, w, h, 2, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
    glTexSubImage3D(imageArray, 0, 0, 0, 0, w, h, 1, GL_RGB, GL_UNSIGNED_BYTE, floor.data());
    glTexSubImage3D(imageArray, 0, 0, 0, 1, w, h, 1, GL_RGB, GL_UNSIGNED_BYTE, soil.data());
    filterPhoto(imageArray);
    return id;
}

GLuint meadowTexture(const fs::path& file) {
    int w = 0, h = 0;
    auto photo = readPpm(file, w, h);
    // Store the planting field in alpha. RGB retains the tiled aerial material.
    constexpr int samples = 512;
    std::vector<float> cover(samples * samples);
    for (int y = 0; y < samples; ++y) {
        for (int x = 0; x < samples; ++x) {
            float worldX = meadowCoverSpan * ((x + .5f) / samples - .5f);
            float worldZ = meadowCoverSpan * ((y + .5f) / samples - .5f);
            cover[size_t(y) * samples + x] = meadowCover(worldX, worldZ);
        }
    }
    std::vector<unsigned char> rgba(size_t(w) * h * 4);
    auto sampleCoord = [samples](int pixel, int size) {
        return std::clamp((pixel + .5f) * samples / size - .5f, 0.f, float(samples - 1));
    };
    for (int y = 0; y < h; ++y) {
        float v = sampleCoord(y, h);
        int row = std::min(samples - 2, int(v));
        for (int x = 0; x < w; ++x) {
            float u = sampleCoord(x, w);
            int column = std::min(samples - 2, int(u));
            size_t i = size_t(y) * w + x, c = size_t(row) * samples + column;
            float a = cover[c] + (cover[c + 1] - cover[c]) * (u - column);
            float b = cover[c + samples] + (cover[c + samples + 1] - cover[c + samples]) * (u - column);
            std::copy_n(photo.data() + i * 3, 3, rgba.data() + i * 4);
            rgba[i * 4 + 3] = static_cast<unsigned char>(255.f * (a + (b - a) * (v - row)) + .5f);
        }
    }
    return uploadPhoto(7, w, h, GL_RGBA, 0x8C43, rgba.data());
}

GLuint rockMaterials(const fs::path& path) {
    int w = 0, h = 0;
    auto bytes = readPpm(path, w, h);
    if ((h != 3 * w && h != 4 * w) || w % 4)
        throw std::runtime_error("Invalid scanned rock material layers");
    // Keep roughness and occlusion together on the GPU. Older three-layer
    // atlases supply roughness only and use full ambient visibility.
    const size_t layerBytes = size_t(w) * w * 3;
    const bool hasOcclusion = h == 4 * w;
    for (size_t texel = 0; texel < layerBytes; texel += 3)
        bytes[2 * layerBytes + texel + 1] = hasOcclusion ? bytes[3 * layerBytes + texel] : 255;
    GLuint id = texture(9, imageArray);
    glTexImage3D(imageArray, 0, GL_RGB8, w, w, 3, 0, GL_RGB, GL_UNSIGNED_BYTE, bytes.data());
    filterPhoto(imageArray);
    glTexParameteri(imageArray, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(imageArray, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return id;
}

constexpr int skyPresetCount = 5;
constexpr int cloudShadowLayer = 2 * skyPresetCount;

struct SkyTextures {
    GLuint id = 0;
    std::array<float, skyPresetCount> azimuth{}, elevation{};
    bool prefiltered = false;
    bool hasDusk = false;
    int width = 0;
};

constexpr float cloudPlaneHeight = 124.f, cloudMapSpan = 640.f;
constexpr int rainImpactSize = 128;
constexpr float rainSurfaceExtent = 44.f, rainImpactGrid = 6.4f;

SkyTextures loadSkyTextures(const fs::path& assets, bool diffuse, int unit) {
    constexpr GLenum rgb16f = 0x881B, halfFloat = 0x140B;
    constexpr const char* names[skyPresetCount] = {"day", "sunset", "night", "storm", "dusk"};
    constexpr int reflectionLevels = 6;
    SkyTextures sky{texture(unit, imageArray)};
    sky.hasDusk = fs::exists(assets / "dusk-sky.hdrtex") && fs::exists(assets / "dusk-diffuse.hdrtex");
    const int count = sky.hasDusk ? skyPresetCount : skyPresetCount - 1;
    sky.prefiltered = diffuse && std::all_of(names, names + count, [&](const char* name) {
        return fs::exists(assets / (std::string(name) + "-reflection.hdrtex"));
    });
    std::array<std::uint32_t, 2> resolution{};
    for (int i = 0; i < count; ++i) {
        auto path = assets / (std::string(names[i]) + (diffuse ? "-diffuse.hdrtex" : "-sky.hdrtex"));
        std::ifstream file(path, std::ios::binary);
        std::array<std::uint32_t, 2> size{};
        file.read(reinterpret_cast<char*>(size.data()), sizeof(size));
        file.read(reinterpret_cast<char*>(&sky.azimuth[i]), sizeof(float));
        file.read(reinterpret_cast<char*>(&sky.elevation[i]), sizeof(float));
        if (!file || size[0] < 2 || size[0] > 4096 || size[0] != 2 * size[1] ||
            !std::isfinite(sky.azimuth[i]) || !std::isfinite(sky.elevation[i]) || (i && size != resolution))
            throw std::runtime_error("Invalid sky texture " + path.string());
        if (i == 0) {
            resolution = size;
            sky.width = int(size[0]) * (sky.prefiltered ? 2 : 1);
            // The lighting array also carries cloud opacity in a world-space layer.
            glTexStorage3D(imageArray, sky.prefiltered ? reflectionLevels : 1,
                           diffuse ? GL_RGBA16F : rgb16f, sky.width, sky.width / 2,
                           diffuse ? cloudShadowLayer + 1 : skyPresetCount);
        }
        std::vector<std::uint16_t> pixels(size_t(size[0]) * size[1] * 3);
        if (!file.read(reinterpret_cast<char*>(pixels.data()), pixels.size() * sizeof(pixels[0])))
            throw std::runtime_error("Incomplete sky texture " + path.string());
        glTexSubImage3D(imageArray, sky.prefiltered ? 1 : 0, 0, 0, i, size[0], size[1], 1, GL_RGB, halfFloat, pixels.data());
        if (sky.prefiltered) {
            auto reflectionPath = assets / (std::string(names[i]) + "-reflection.hdrtex");
            std::ifstream reflection(reflectionPath, std::ios::binary);
            std::array<std::uint32_t, 2> reflectionSize{};
            std::array<float, 2> angle{};
            reflection.read(reinterpret_cast<char*>(reflectionSize.data()), sizeof(reflectionSize));
            reflection.read(reinterpret_cast<char*>(angle.data()), sizeof(angle));
            if (!reflection || reflectionSize[0] != size[0] * 2 || reflectionSize[1] != size[1] * 2 ||
                reflectionSize[1] < (1u << (reflectionLevels - 1)) ||
                angle[0] != sky.azimuth[i] || angle[1] != sky.elevation[i])
                throw std::runtime_error("Invalid sky reflection " + reflectionPath.string());
            for (int level = 0; level < reflectionLevels; ++level) {
                auto w = reflectionSize[0] >> level, h = reflectionSize[1] >> level;
                pixels.resize(size_t(w) * h * 3);
                if (!reflection.read(reinterpret_cast<char*>(pixels.data()), pixels.size() * sizeof(pixels[0])))
                    throw std::runtime_error("Incomplete sky reflection " + reflectionPath.string());
                glTexSubImage3D(imageArray, level, 0, 0, i + skyPresetCount, w, h, 1, GL_RGB, halfFloat, pixels.data());
            }
        }
    }
    sampling(imageArray, sky.prefiltered ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE);
    glTexParameteri(imageArray, GL_TEXTURE_WRAP_S, GL_REPEAT);
    return sky;
}

float ramp(float start, float end, float value) {
    float x = std::clamp((value - start) / (end - start), 0.f, 1.f);
    return x * x * (3.f - 2.f * x);
}

struct WeatherLighting {
    Vec3 weights, angles, direction, direct, sunDirection, moonDirection, stormTint;
    Vec3 seasons; // spring, autumn, winter. Summer is the reference material.
    float snowfall, leafLoss, leafFall, bloomPhase;
    float cloud, rain, wet, wind, fireTarget, dusk, duskAngle, sunsetPitch;
};

WeatherLighting sceneWeather(const HudControls& state, const SkyTextures& sky) {
    float sunset = ramp(.0f, .5f, state.dayPhase);
    float night = ramp(sky.hasDusk ? .69f : .50f, 1.f, state.dayPhase);
    WeatherLighting lighting{};
    lighting.weights = {1.f - sunset, sunset * (1.f - night), night};
    lighting.dusk = sky.hasDusk ? ramp(.49f, .72f, state.dayPhase) : 0.f;
    lighting.cloud = ramp(.03f, .50f, state.weather);
    lighting.rain = ramp(.57f, .96f, state.weather);
    float autumn = ramp(1.f/3.f, 2.f/3.f, state.season);
    float winter = ramp(2.f/3.f, 1.f, state.season);
    lighting.seasons = {1.f - ramp(0.f, 1.f/3.f, state.season), autumn - winter, winter};
    // The slider determines how many leaves remain. The animation clock
    // only moves falling leaves, so backtracking restores the same branches.
    lighting.leafLoss = ramp(.54f, .89f, state.season);
    lighting.leafFall = ramp(.50f, .65f, state.season) * (1.f - ramp(.69f, .88f, state.season));
    // One spring-to-summer interval, plus a short tail for petals underfoot.
    lighting.bloomPhase = std::min(1.22f, 3.f * state.season);
    float frozen = state.SnowFraction();
    lighting.snowfall = lighting.rain * frozen;
    lighting.wet = ramp(.58f, .91f, state.weather) * (1.f - frozen);
    lighting.wind = 1.f + 4.5f * ramp(.30f, .62f, state.weather) - 1.4f * lighting.rain;
    // Weather attenuates the requested burn without moving the slider.
    const float survival = 1.f - ramp(.68f, .89f, state.weather) * (1.f - .71f * frozen);
    lighting.fireTarget = state.FirePower() * survival;
    constexpr float pi = 3.141592654f;
    const float headings[] = {-2.51f, 1.45f, 1.21f};
    const Vec3 colors[] = {{4.32f, 3.94f, 3.35f}, {2.75f, 1.55f, .62f}, {.20f, .239f, .305f}};
    // Advance the sun downwards in elevation while turning it towards the sunset.
    float dayAzimuth = headings[0], sunsetAzimuth = headings[1];
    float azimuthDelta = std::remainder(sunsetAzimuth - dayAzimuth, 2.f * pi);
    float sunAzimuth = dayAzimuth + azimuthDelta * sunset;
    float photoAltitude = std::clamp(sky.elevation[1], .05f, pi * .49f);
    float descent = ramp(.50f, .74f, state.dayPhase);
    float sunAltitude = std::clamp(sky.elevation[0], .05f, pi * .49f) * (1.f - sunset) +
                        photoAltitude * sunset - (photoAltitude + .19f) * descent;
    lighting.sunDirection = {cosf(sunAzimuth) * cosf(sunAltitude), sinf(sunAltitude),
                             sinf(sunAzimuth) * cosf(sunAltitude)};
    lighting.angles = {sky.azimuth[0] - headings[0], sky.azimuth[1] - sunAzimuth, sky.azimuth[2] - headings[2]};
    lighting.duskAngle = sky.azimuth[4] - sunsetAzimuth;
    lighting.sunsetPitch = std::clamp(sunAltitude - photoAltitude, -.28f, .27f);
    Vec3 stormSunset = Vec3{.55f, .41f, .33f} * (1.f - lighting.dusk) +
                      Vec3{.23f, .29f, .40f} * lighting.dusk;
    lighting.stormTint = Vec3{.92f, .97f, 1.f} * lighting.weights.x + stormSunset * lighting.weights.y
                       + Vec3{.035f, .041f, .062f} * lighting.weights.z;

    // Switch the single shadow map between the sun and moon in the interval
    // with no direct light. The photographed afterglow still fills the scene.
    float moonAltitude = std::clamp(sky.elevation[2], .05f, pi * .49f);
    lighting.moonDirection = {cosf(headings[2]) * cosf(moonAltitude), sinf(moonAltitude),
                              sinf(headings[2]) * cosf(moonAltitude)};
    float sunStrength = ramp(-.008f, .072f, sunAltitude);
    float moonStrength = .68f * ramp(.74f, 1.f, state.dayPhase);
    lighting.direction = sunStrength > 0.f ? lighting.sunDirection : lighting.moonDirection;
    lighting.direct = ((colors[0] * (1.f - sunset) + colors[1] * sunset) * sunStrength + colors[2] * moonStrength) *
                      (1.f - .94f * lighting.cloud) * (1.f - .68f * lighting.rain);
    lighting.direct.x *= 1.f + .07f * lighting.seasons.y - .10f * winter;
    lighting.direct.y *= 1.f - .045f * lighting.seasons.y - .065f * winter;
    lighting.direct.z *= 1.f - .17f * lighting.seasons.y;
    return lighting;
}

void skyUniforms(const Shader& shader, const WeatherLighting& weather) {
    shader.SetVec3("skyWeights", weather.weights);
    shader.SetVec3("skyAngles", weather.angles);
    shader.SetVec2("skyWeather", weather.cloud, weather.rain);
    shader.SetVec3("sunDirection", weather.sunDirection);
    shader.SetVec3("stormTint", weather.stormTint);
    shader.SetVec3("duskSky", weather.dusk, weather.duskAngle, weather.sunsetPitch);
}

void cloudShadowUniforms(const Shader& shader, const WeatherLighting& weather) {
    shader.SetVec3("cloudShadow", 1.f / cloudMapSpan, cloudPlaneHeight,
                   .86f * weather.weights.x * (1.f - weather.cloud));
}

std::vector<unsigned char> readBgraTga(const fs::path& file, int& w, int& height) {
    std::ifstream in(file, std::ios::binary);
    std::array<unsigned char, 18> h{};
    in.read(reinterpret_cast<char*>(h.data()), h.size());
    w = h[12] + h[13] * 256;
    height = h[14] + h[15] * 256;
    if (!in || h[2] != 2 || h[16] != 32 || w <= 0 || height <= 0 || w > 4096 || height > 8192)
        throw std::runtime_error("Invalid texture " + file.string());
    in.ignore(h[0]);
    std::vector<unsigned char> bytes(size_t(w) * height * 4);
    in.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
    if (!in) throw std::runtime_error("Incomplete texture " + file.string());
    return bytes;
}

GLuint cliffMaterials(const fs::path& cliff, const MountainSurface& mountain) {
    int w = 0, h = 0;
    auto pixels = readPpm(cliff, w, h);
    if (mountain.size && (mountain.size != w || mountain.size != h))
        throw std::runtime_error("Teton surface and cliff texture dimensions differ");
    int layers = mountain.size ? 2 : 1;
    GLuint id = texture(12, imageArray);
    glTexImage3D(imageArray, 0, 0x8C43, w, h, layers, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexSubImage3D(imageArray, 0, 0, 0, 0, w, h, 1, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    if (mountain.size)
        glTexSubImage3D(imageArray, 0, 0, 0, 1, w, h, 1, 0x80E1, GL_UNSIGNED_BYTE, mountain.bgra.data());
    filterPhoto(imageArray);
    return id;
}

void uploadBranchMips(std::vector<unsigned char> bytes, int w, int height, int layer, bool cutout = false) {
    // Preserve needle coverage through the mip chain. Ordinary alpha averaging
    // erases fine needles and leaves distant trees looking like bare poles.
    int coveredPixels = 0;
    for (size_t i = 3; i < bytes.size(); i += 4) coveredPixels += bytes[i] > 66;
    const float targetCoverage = float(coveredPixels) / float(w * height);
    auto toLinear = [](float x) { return x <= .04045f ? x / 12.92f : powf((x + .055f) / 1.055f, 2.4f); };
    auto toSRGB = [](float x) { return x <= .0031308f ? x * 12.92f : 1.055f * powf(x, 1.f / 2.4f) - .055f; };
    std::vector<float> pixels(bytes.size());
    for (size_t i = 0; i < pixels.size(); ++i)
        pixels[i] = i % 4 == 3 ? bytes[i] / 255.f : toLinear(bytes[i] / 255.f);
    for (int level = 0;; ++level) {
        float alphaScale = 1.f;
        if (cutout && level > 0 && w * height >= 16) {
            float lo = .25f, hi = 8.f;
            for (int j = 0; j < 12; ++j) {
                float scale = (lo + hi) * .5f;
                int covered = 0;
                for (size_t i = 3; i < pixels.size(); i += 4) covered += pixels[i] * scale > .26f;
                if (float(covered) / float(w * height) < targetCoverage) lo = scale;
                else hi = scale;
            }
            alphaScale = (lo + hi) * .5f;
        }
        bytes.resize(pixels.size());
        for (size_t i = 0; i < pixels.size(); ++i) {
            float value = i % 4 == 3 ? pixels[i] * alphaScale : toSRGB(pixels[i]);
            bytes[i] = static_cast<unsigned char>(std::clamp(value, 0.f, 1.f) * 255.f + .5f);
        }
        glTexSubImage3D(imageArray, level, 0, 0, layer, w, height, 1, 0x80E1, GL_UNSIGNED_BYTE, bytes.data());
        if (w == 1 && height == 1) break;
        int nw = std::max(1, w / 2), nh = std::max(1, height / 2);
        std::vector<float> mip(size_t(nw) * nh * 4, 0.f);
        for (int y = 0; y < nh; ++y) {
            for (int x = 0; x < nw; ++x) {
                size_t dst = (size_t(y) * nw + x) * 4;
                float samples = 0.f, alpha = 0.f, weight = 0.f;
                for (int sy = y * height / nh; sy < (y + 1) * height / nh; ++sy) {
                    for (int sx = x * w / nw; sx < (x + 1) * w / nw; ++sx) {
                        size_t src = (size_t(sy) * w + sx) * 4;
                        float a = pixels[src + 3];
                        float colorWeight = cutout ? a : 1.f;
                        for (int c = 0; c < 3; ++c) mip[dst + c] += pixels[src + c] * colorWeight;
                        alpha += a;
                        weight += colorWeight;
                        samples += 1.f;
                    }
                }
                for (int c = 0; c < 3; ++c) mip[dst + c] /= std::max(weight, .0001f);
                mip[dst + 3] = alpha / samples;
            }
        }
        pixels = std::move(mip);
        w = nw; height = nh;
    }
}

std::vector<unsigned char> resizeBranchTexture(std::vector<unsigned char> source, int sw, int sh, int w, int h) {
    if (sw == w && sh == h) return source;
    std::vector<unsigned char> pixels(size_t(w) * h * 4);
    for (int y = 0; y < h; ++y) {
        float v = std::clamp((y + .5f) * sh / h - .5f, 0.f, float(sh - 1));
        int j = std::min(sh - 2, int(v));
        for (int x = 0; x < w; ++x) {
            float u = std::clamp((x + .5f) * sw / w - .5f, 0.f, float(sw - 1));
            int i = std::min(sw - 2, int(u));
            size_t from = (size_t(j) * sw + i) * 4, to = (size_t(y) * w + x) * 4;
            for (int c = 0; c < 4; ++c) {
                size_t a = from + c, b = a + size_t(sw) * 4;
                float row0 = source[a] + (source[a + 4] - source[a]) * (u - i);
                float row1 = source[b] + (source[b + 4] - source[b]) * (u - i);
                pixels[to + c] = static_cast<unsigned char>(row0 + (row1 - row0) * (v - j) + .5f);
            }
        }
    }
    return pixels;
}

GLuint needles(const fs::path& source, const fs::path& saplingMaterials, const fs::path& matureMaterials) {
    int originalW, originalH;
    auto branches = readBgraTga(source, originalW, originalH);
    if (originalW < 2 || originalH < 2) throw std::runtime_error("Invalid branch dimensions");
    constexpr int matureLayers = 12;
    int w = originalW, h = originalH;
    std::vector<unsigned char> mature;
    if (!matureMaterials.empty()) {
        int atlasH;
        mature = readBgraTga(matureMaterials, w, atlasH);
        if (atlasH != w * matureLayers) throw std::runtime_error("Invalid mature fir atlas dimensions");
        h = w;
    }
    GLuint id = texture(3, imageArray);
    sampling(imageArray, GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE);
    int mipCount = 1;
    for (int size = std::max(w, h); size > 1; size /= 2) ++mipCount;
    int layers = !mature.empty() ? 3 + matureLayers : (saplingMaterials.empty() ? 1 : 3);
    glTexStorage3D(imageArray, mipCount, 0x8C43, w, h, layers);
    uploadBranchMips(resizeBranchTexture(std::move(branches), originalW, originalH, w, h), w, h, 0, true);
    if (!saplingMaterials.empty()) {
        int treeW, treeH;
        auto tree = readBgraTga(saplingMaterials, treeW, treeH);
        if (treeW != originalW || treeH != originalH * 2) throw std::runtime_error("Invalid fir sapling atlas dimensions");
        size_t layerSize = size_t(originalW) * originalH * 4;
        for (int layer = 0; layer < 2; ++layer) {
            auto begin = tree.begin() + layer * layerSize;
            auto slice = std::vector<unsigned char>(begin, begin + layerSize);
            uploadBranchMips(resizeBranchTexture(std::move(slice), originalW, originalH, w, h), w, h, layer + 1);
        }
    }
    if (!mature.empty()) {
        size_t layerSize = size_t(w) * h * 4;
        for (int layer = 0; layer < matureLayers; ++layer) {
            auto begin = mature.begin() + layer * layerSize;
            uploadBranchMips(std::vector<unsigned char>(begin, begin + layerSize), w, h, 3 + layer, layer == 2);
        }
    }
    return id;
}

void checkFbo() {
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("Framebuffer incomplete");
}

struct ColorTarget {
    GLuint fbo = 0, color = 0;
    int width = 0, height = 0;

    void resize(int w, int h, GLint filtering) {
        if (w == width && h == height) return;
        if (!fbo) {
            glGenFramebuffers(1, &fbo);
            glGenTextures(1, &color);
        }
        width = w;
        height = h;
        bindTexture(0, GL_TEXTURE_2D, color);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
        sampling(GL_TEXTURE_2D, filtering, filtering, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
        checkFbo();
    }

    ~ColorTarget() {
        glDeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &color);
    }
};

// 4x MSAA HDR geometry target + resolved scene/depth + 5-level Jimenez Physical Bloom Pyramid
struct Targets {
    static constexpr int kBloomMips = 5;
    static constexpr int kSamples = 4;

    GLuint msaaFbo = 0, msaaColor = 0, msaaDepth = 0;
    GLuint msaaLighting[2]{}, lighting[2]{};
    GLuint fbo[2]{}, color[2]{}, depth = 0;
    GLuint aoFbo = 0, aoTex = 0, litFbo = 0, litColor = 0;
    GLuint reflectionFbo = 0, reflectionColor = 0, reflectionDepth = 0;
    ColorTarget air, reflectedAir, litReflection;
    int reflectionWidth = 0, reflectionHeight = 0;
    GLuint bloomFbo[kBloomMips]{}, bloomTex[kBloomMips]{};
    GLuint bloomUpFbo[kBloomMips - 1]{}, bloomUpTex[kBloomMips - 1]{};
    int mipW[kBloomMips]{}, mipH[kBloomMips]{};
    int width = 0, height = 0;

    void resize(int w, int h) {
        if (width == w && height == h) return;
        if (!depth) {
            glGenFramebuffers(1, &msaaFbo);
            glGenTextures(1, &msaaColor);
            glGenTextures(1, &msaaDepth);
            glGenTextures(2, msaaLighting);
            glGenTextures(2, lighting);
            glGenFramebuffers(2, fbo);
            glGenTextures(2, color);
            glGenTextures(1, &depth);
            glGenFramebuffers(1, &aoFbo);
            glGenTextures(1, &aoTex);
            glGenFramebuffers(1, &litFbo);
            glGenTextures(1, &litColor);
            glGenFramebuffers(kBloomMips, bloomFbo);
            glGenTextures(kBloomMips, bloomTex);
            glGenFramebuffers(kBloomMips - 1, bloomUpFbo);
            glGenTextures(kBloomMips - 1, bloomUpTex);
        }
        width = w; height = h;

        // 4x MSAA HDR color & depth attachments
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msaaColor);
        glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, kSamples, GL_RGBA16F, w, h, GL_TRUE);
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msaaDepth);
        glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, kSamples, depth24, w, h, GL_TRUE);
        glBindFramebuffer(GL_FRAMEBUFFER, msaaFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, msaaColor, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D_MULTISAMPLE, msaaDepth, 0);
        constexpr GLenum attachments[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, colorAttachment2};
        for (int i = 0; i < 2; ++i) {
            glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msaaLighting[i]);
            glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, kSamples, GL_RGBA16F, w, h, GL_TRUE);
            glFramebufferTexture2D(GL_FRAMEBUFFER, attachments[i + 1], GL_TEXTURE_2D_MULTISAMPLE, msaaLighting[i], 0);
        }
        glDrawBuffers(3, attachments);
        checkFbo();

        // Resolved HDR scene color, post-volumetric HDR color & resolved depth
        bindTexture(10, GL_TEXTURE_2D, depth);
        glTexImage2D(GL_TEXTURE_2D, 0, depth24, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        sampling(GL_TEXTURE_2D, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE);
        for (int i = 0; i < 2; ++i) {
            bindTexture(9, GL_TEXTURE_2D, color[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
            sampling(GL_TEXTURE_2D, GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo[i]);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color[i], 0);
            if (i == 0) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
            checkFbo();
        }

        glBindFramebuffer(GL_FRAMEBUFFER, fbo[0]);
        for (int i = 0; i < 2; ++i) {
            bindTexture(0, GL_TEXTURE_2D, lighting[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
            sampling(GL_TEXTURE_2D, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE);
            glFramebufferTexture2D(GL_FRAMEBUFFER, attachments[i + 1], GL_TEXTURE_2D, lighting[i], 0);
        }
        checkFbo();

        bindTexture(0, GL_TEXTURE_2D, aoTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG16F, (w + 1) / 2, (h + 1) / 2, 0, GL_RG, GL_FLOAT, nullptr);
        sampling(GL_TEXTURE_2D, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, aoFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, aoTex, 0);
        checkFbo();

        bindTexture(0, GL_TEXTURE_2D, litColor);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
        sampling(GL_TEXTURE_2D, GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, litFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, litColor, 0);
        checkFbo();
        air.resize((w + atmosphereReduction - 1) / atmosphereReduction,
                   (h + atmosphereReduction - 1) / atmosphereReduction, GL_NEAREST);

        // 5-level physical bloom pyramid
        int bw = w, bh = h;
        for (int i = 0; i < kBloomMips; ++i) {
            bw = std::max(1, bw / 2);
            bh = std::max(1, bh / 2);
            mipW[i] = bw; mipH[i] = bh;
            bindTexture(0, GL_TEXTURE_2D, bloomTex[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, bw, bh, 0, GL_RGBA, GL_FLOAT, nullptr);
            sampling(GL_TEXTURE_2D, GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE);
            glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo[i]);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloomTex[i], 0);
            checkFbo();
        }
        for (int i = 0; i < kBloomMips - 1; ++i) {
            bindTexture(0, GL_TEXTURE_2D, bloomUpTex[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, mipW[i], mipH[i], 0, GL_RGBA, GL_FLOAT, nullptr);
            sampling(GL_TEXTURE_2D, GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE);
            glBindFramebuffer(GL_FRAMEBUFFER, bloomUpFbo[i]);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloomUpTex[i], 0);
            checkFbo();
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void bindReflection(int w, int h) {
        glViewport(0, 0, w, h);
        if (reflectionWidth == w && reflectionHeight == h) {
            glBindFramebuffer(GL_FRAMEBUFFER, reflectionFbo);
            return;
        }
        reflectionWidth = w;
        reflectionHeight = h;
        reflectedAir.resize((w + atmosphereReduction - 1) / atmosphereReduction,
                            (h + atmosphereReduction - 1) / atmosphereReduction, GL_NEAREST);
        litReflection.resize(w, h, GL_LINEAR);
        if (!reflectionFbo) {
            glGenFramebuffers(1, &reflectionFbo);
            glGenTextures(1, &reflectionColor);
            glGenTextures(1, &reflectionDepth);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, reflectionFbo);
        bindTexture(0, GL_TEXTURE_2D, reflectionColor);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
        sampling(GL_TEXTURE_2D, GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, reflectionColor, 0);
        bindTexture(0, GL_TEXTURE_2D, reflectionDepth);
        glTexImage2D(GL_TEXTURE_2D, 0, depth24, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        sampling(GL_TEXTURE_2D, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, reflectionDepth, 0);
        checkFbo();
    }

    ~Targets() {
        glDeleteFramebuffers(1, &msaaFbo);
        glDeleteTextures(1, &msaaColor);
        glDeleteTextures(1, &msaaDepth);
        glDeleteTextures(2, msaaLighting);
        glDeleteTextures(2, lighting);
        glDeleteFramebuffers(2, fbo);
        glDeleteTextures(2, color);
        glDeleteTextures(1, &depth);
        glDeleteFramebuffers(1, &aoFbo);
        glDeleteTextures(1, &aoTex);
        glDeleteFramebuffers(1, &litFbo);
        glDeleteTextures(1, &litColor);
        glDeleteFramebuffers(1, &reflectionFbo);
        glDeleteTextures(1, &reflectionColor);
        glDeleteTextures(1, &reflectionDepth);
        glDeleteFramebuffers(kBloomMips, bloomFbo);
        glDeleteTextures(kBloomMips, bloomTex);
        glDeleteFramebuffers(kBloomMips - 1, bloomUpFbo);
        glDeleteTextures(kBloomMips - 1, bloomUpTex);
    }
};

struct RenderView {
    Vec3 eye, front, right, up;
};

RenderView renderView(const Camera& camera, bool reflection, float waterLevel) {
    RenderView view{camera.eye, camera.front(), camera.right(), {}};
    view.up = Cross(view.front, view.right);
    if (reflection) {
        view.eye.y = 2.f * waterLevel - view.eye.y;
        view.front.y = -view.front.y;
        view.up.y = -view.up.y;
    }
    return view;
}

void cameraUniforms(Shader& s, const State& state, int w, int h, Vec3 moon,
                    bool reflection = false, float waterLevel = rainWaterLevel) {
    s.Use();
    auto view = renderView(state.cam, reflection, waterLevel);
    s.SetVec3("eye", view.eye);
    s.SetVec3("frontAxis", view.front);
    s.SetVec3("rightAxis", view.right);
    s.SetVec3("upAxis", view.up);
    s.SetVec2("projection", focal * float(h) / w, focal);
    s.SetVec2("clipRange", nearZ, farZ);
    s.SetVec2("resolution", float(w), float(h));
    s.SetVec3("moonDirection", moon);
    s.SetFloat("clockTime", state.time);
}

// The mirror only needs pixels visible through the three water surfaces.
std::array<int, 4> reflectionBounds(const Camera& cam, int w, int h, float aspect, float waterLevel) {
    if (cam.eye.y <= waterLevel) return {};
    Vec3 forward = cam.front(), right = cam.right(), up = Cross(forward, right);
    float left = 1.f, rightEdge = -1.f, bottom = 1.f, top = -1.f;
    for (const auto& basin : rainBasins) {
        float c = cosf(basin.angle), s = sinf(basin.angle);
        float x0 = 2.f, y0 = 2.f, x1 = -2.f, y1 = -2.f;
        int ahead = 0;
        for (float x : {-basin.width, basin.width}) {
            for (float z : {-basin.depth, basin.depth}) {
                Vec3 p{basin.x + c * x - s * z, waterLevel, basin.z + s * x + c * z};
                p = p - cam.eye;
                float depth = Dot(p, forward);
                if (depth <= nearZ) continue;
                ++ahead;
                float u = Dot(p, right) * focal * aspect / depth, v = Dot(p, up) * focal / depth;
                x0 = std::min(x0, u); x1 = std::max(x1, u);
                y0 = std::min(y0, v); y1 = std::max(y1, v);
            }
        }
        if (!ahead) continue;
        if (ahead != 4) return {0, 0, w, h};
        if (x0 > 1.f || x1 < -1.f || y0 > 1.f || y1 < -1.f) continue;
        left = std::min(left, x0); rightEdge = std::max(rightEdge, x1);
        bottom = std::min(bottom, y0); top = std::max(top, y1);
    }
    if (rightEdge <= left || top <= bottom) return {};
    // Extra pixels cover ripple offsets and bilinear filter taps near the edge.
    int margin = 4 + int(std::max(w, h) * .011f);
    auto pixel = [](float ndc, int size) { return int((std::clamp(ndc, -1.f, 1.f) * .5f + .5f) * size); };
    int x0 = std::max(0, pixel(left, w) - margin), x1 = std::min(w, pixel(rightEdge, w) + margin);
    int y0 = std::max(0, pixel(bottom, h) - margin), y1 = std::min(h, pixel(top, h) + margin);
    return {x0, y0, x1 - x0, y1 - y0};
}

std::vector<std::uint32_t> indexLandscape(std::vector<Vertex>& vertices, std::vector<float>& treeIds) {
    static_assert(sizeof(Vertex) == 10 * sizeof(std::uint32_t));
    std::array<std::uint32_t, 4096> recent{};
    std::vector<std::uint32_t> indices(vertices.size());
    std::uint32_t unique = 0;
    // Most shared corners recur within a few triangles. A bounded cache is
    // sufficient and leaves the original order and every vertex attribute intact.
    for (size_t i = 0; i < vertices.size(); ++i) {
        std::array<std::uint32_t, 10> words;
        std::memcpy(words.data(), &vertices[i], sizeof(Vertex));
        std::uint32_t hash = 2166136261u;
        for (auto word : words) hash = (hash ^ word) * 16777619u;
        hash ^= hash >> 16;
        auto& candidate = recent[hash & (recent.size() - 1)];
        if (candidate >= unique || treeIds[candidate] != treeIds[i] ||
            std::memcmp(&vertices[candidate], &vertices[i], sizeof(Vertex)) != 0) {
            candidate = unique++;
            vertices[candidate] = vertices[i];
            treeIds[candidate] = treeIds[i];
        }
        indices[i] = candidate;
    }
    vertices.resize(unique);
    treeIds.resize(unique);
    return indices;
}

struct MeshBatch {
    int first, count;
    Vec3 center, halfSize;

    bool visible(Vec3 eye, const std::array<Vec3, 4>& planes) const {
        Vec3 offset = center - eye;
        for (Vec3 plane : planes) {
            Vec3 axis{fabsf(plane.x), fabsf(plane.y), fabsf(plane.z)};
            if (Dot(plane, offset) + Dot(axis, halfSize) < 0.f) return false;
        }
        return true;
    }
};

void appendTiles(std::vector<MeshBatch>& batches, std::vector<std::uint32_t>& triangles,
                 const std::vector<Vertex>& vertices, size_t first, size_t end, float tileSize) {
    struct Tile {
        std::vector<std::uint32_t> indices;
        Vec3 lo, hi;
    };
    std::map<std::pair<int, int>, Tile> tiles;
    for (size_t i = first; i < end; i += 3) {
        auto a = vertices[triangles[i]].position;
        auto b = vertices[triangles[i + 1]].position;
        auto c = vertices[triangles[i + 2]].position;
        int x = int(floorf((a.x + b.x + c.x) / (3.f * tileSize)));
        int z = int(floorf((a.z + b.z + c.z) / (3.f * tileSize)));
        auto& tile = tiles[{x, z}];
        if (tile.indices.empty()) tile.lo = tile.hi = a;
        tile.lo = {std::min({tile.lo.x, a.x, b.x, c.x}), std::min({tile.lo.y, a.y, b.y, c.y}),
                   std::min({tile.lo.z, a.z, b.z, c.z})};
        tile.hi = {std::max({tile.hi.x, a.x, b.x, c.x}), std::max({tile.hi.y, a.y, b.y, c.y}),
                   std::max({tile.hi.z, a.z, b.z, c.z})};
        tile.indices.insert(tile.indices.end(), triangles.begin() + i, triangles.begin() + i + 3);
    }
    batches.reserve(batches.size() + tiles.size());
    // Wind, snow accumulation and flattened ground cover in land.vert.
    const Vec3 margin{.38f, .56f, .19f};
    for (const auto& entry : tiles) {
        const auto& tile = entry.second;
        batches.push_back({int(first), int(tile.indices.size()), (tile.lo + tile.hi) * .5f,
                           (tile.hi - tile.lo) * .5f + margin});
        std::copy(tile.indices.begin(), tile.indices.end(), triangles.begin() + first);
        first += tile.indices.size();
    }
}

void appendForestBounds(std::vector<MeshBatch>& batches, const std::vector<std::uint32_t>& indices,
                        size_t first, const std::vector<Vertex>& vertices, const std::vector<float>& ids,
                        const std::vector<TreeWindRange>& trees) {
    batches.reserve(batches.size() + trees.size());
    while (first < indices.size()) {
        size_t end = first;
        size_t tree = size_t(ids[indices[first]]);
        Vec3 lo = vertices[indices[first]].position, hi = lo;
        do {
            for (size_t corner = 0; corner < 3; ++corner) {
                const auto& p = vertices[indices[end + corner]].position;
                lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
                hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
            }
            end += 3;
        } while (end < indices.size() && size_t(ids[indices[end]]) == tree);
        // Bound trunk tilt, branch sway, leaf flutter and the extra bough motion in land.vert.
        const auto& stand = trees[tree-1]; // GPU index 0 is reserved for non-tree geometry.
        float windMargin = .25f * stand.height + .06f;
        if (stand.driftingLeaves) {
            // Include the downwind flight even when its source is outside the view.
            lo = lo - Vec3{1.5f,.5f,2.8f};
            hi = hi + Vec3{9.f,0.f,6.5f};
        }
        batches.push_back({int(first), int(end - first), (lo + hi) * .5f,
                           (hi - lo) * .5f + Vec3{windMargin, windMargin, windMargin}});
        first = end;
    }
}

// High-resolution 2048x2048 6-face fire shadow cubemap
GLuint shadowCube(Shader& shader, GLuint vao, int count, float time) {
    constexpr int kShadowRes = 2048;
    GLuint id = texture(8, cubeMap), fbo;
    glGenFramebuffers(1, &fbo);
    sampling(cubeMap, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    std::array<Vec3, 6> front{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
    std::array<Vec3, 6> ups{{{0,-1,0},{0,-1,0},{0,0,1},{0,0,-1},{0,-1,0},{0,-1,0}}};
    shader.Use();
    shader.SetVec3("eye", 0.f, 1.16f, 0.f);
    shader.SetVec2("clipRange", .09f, 24.f);
    shader.SetVec2("projection", 1.f, 1.f);
    shader.SetFloat("orthoExtent", 0.f);
    shader.SetFloat("clockTime", time);
    shader.SetFloat("windStrength", 1.f);
    glEnable(GL_DEPTH_TEST);
    glBindVertexArray(vao);
    glViewport(0, 0, kShadowRes, kShadowRes);
    for (int i = 0; i < 6; ++i)
        glTexImage2D(cubePositiveX + i, 0, depth24, kShadowRes, kShadowRes, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    for (int i = 0; i < 6; ++i) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, cubePositiveX + i, id, 0);
        checkFbo();
        glClear(GL_DEPTH_BUFFER_BIT);
        shader.SetVec3("frontAxis", front[i]);
        shader.SetVec3("upAxis", ups[i]);
        shader.SetVec3("rightAxis", Cross(front[i], ups[i]));
        glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, nullptr);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    return id;
}

GLuint captureRainSurface(Shader& shader, GLuint vao, int count) {
    constexpr int size = 2048;
    GLuint surface = texture(5, GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG16F, size, size, 0, GL_RG, GL_FLOAT, nullptr);
    sampling(GL_TEXTURE_2D, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE);
    GLuint depth = texture(5, GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, depth24, size, size, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    GLuint fbo;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, surface, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
    checkFbo();
    glViewport(0, 0, size, size);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glBindVertexArray(vao);
    shader.Use();
    shader.SetVec3("eye", 0.f, 28.f, 0.f);
    shader.SetVec3("rightAxis", 1.f, 0.f, 0.f);
    shader.SetVec3("upAxis", 0.f, 0.f, 1.f);
    shader.SetVec3("frontAxis", 0.f, -1.f, 0.f);
    shader.SetFloat("orthoExtent", rainSurfaceExtent);
    shader.SetVec2("clipRange", .1f, 64.f);
    glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, nullptr);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &depth);
    return surface;
}

class DirectionalShadows {
    static constexpr int nearSize = 3072, farSize = 2048;
    enum { Near, Far, CachedNear, MapCount };
    GLuint maps[MapCount]{}, framebuffers[MapCount]{};

public:
    GLuint nearMap() const { return maps[Near]; }
    GLuint farMap() const { return maps[Far]; }

    void init() {
        const int sizes[] = {nearSize, farSize, nearSize};
        glGenFramebuffers(MapCount, framebuffers);
        for (int i = 0; i < MapCount; ++i) {
            maps[i] = texture(1, GL_TEXTURE_2D);
            glTexImage2D(GL_TEXTURE_2D, 0, depth24, sizes[i], sizes[i], 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
            sampling(GL_TEXTURE_2D, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE);
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffers[i]);
            glDrawBuffer(GL_NONE);
            glReadBuffer(GL_NONE);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, maps[i], 0);
            checkFbo();
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void render(Shader& shader, GLuint vao, int cachedCount, int total, Vec3 light,
                float time, float wind, bool updateCache) {
        Vec3 forward = light * -1.f;
        Vec3 right = Normalize(Cross(forward, {0.f, 1.f, 0.f}));
        glBindVertexArray(vao);
        shader.Use();
        shader.SetVec3("eye", light * 200.f);
        shader.SetVec3("frontAxis", forward);
        shader.SetVec3("rightAxis", right);
        shader.SetVec3("upAxis", Cross(right, forward));
        shader.SetVec2("clipRange", .1f, 420.f);
        shader.SetFloat("clockTime", time);
        shader.SetFloat("windStrength", wind);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.4f, 2.f);
        if (updateCache) {
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffers[Far]);
            glViewport(0, 0, farSize, farSize);
            glClear(GL_DEPTH_BUFFER_BIT);
            shader.SetFloat("orthoExtent", 185.f);
            glDrawElements(GL_TRIANGLES, total, GL_UNSIGNED_INT, nullptr);

            glBindFramebuffer(GL_FRAMEBUFFER, framebuffers[CachedNear]);
            glViewport(0, 0, nearSize, nearSize);
            glClear(GL_DEPTH_BUFFER_BIT);
            shader.SetFloat("orthoExtent", 44.f);
            glDrawElements(GL_TRIANGLES, cachedCount, GL_UNSIGNED_INT, nullptr);
        }

        // Restore terrain and stationary casters, then depth-test the current
        // wind-deformed trees into the same near cascade.
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffers[CachedNear]);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffers[Near]);
        glBlitFramebuffer(0, 0, nearSize, nearSize, 0, 0, nearSize, nearSize, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        glViewport(0, 0, nearSize, nearSize);
        shader.SetFloat("orthoExtent", 44.f);
        auto offset = reinterpret_cast<void*>(size_t(cachedCount) * sizeof(std::uint32_t));
        glDrawElements(GL_TRIANGLES, total - cachedCount, GL_UNSIGNED_INT, offset);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    ~DirectionalShadows() {
        glDeleteFramebuffers(MapCount, framebuffers);
        glDeleteTextures(MapCount, maps);
    }
};

GLuint volume(Shader& s, int unit, GLenum format, int x, int y, int z, bool repeat = false) {
    GLuint id = texture(unit, GL_TEXTURE_3D);
    glTexStorage3D(GL_TEXTURE_3D, 1, format, x, y, z);
    sampling(GL_TEXTURE_3D, GL_LINEAR, GL_LINEAR, repeat ? GL_REPEAT : GL_CLAMP_TO_BORDER);
    s.Use();
    glBindImageTexture(0, id, 0, GL_TRUE, 0, GL_WRITE_ONLY, format);
    glDispatchCompute(x / 4, y / 4, z / 4);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    return id;
}

bool capture(const std::string& name, int w, int h) {
    size_t row = size_t(w) * 3;
    std::vector<uint8_t> bytes(row * h);
    glReadBuffer(GL_BACK);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, bytes.data());
    for (int i = 0; i < h / 2; ++i)
        std::swap_ranges(bytes.begin() + row * i, bytes.begin() + row * (i + 1), bytes.begin() + row * (h - i - 1));
    return WritePNG(name, w, h, bytes.data());
}

void run(GLFWwindow* window, State& state, const fs::path& base, const std::string& output,
         bool bench, bool proceduralFire, bool captureHud) {
    auto shader = [&](const char* name) { return (base / "shaders" / name).string(); };
    Shader terrain, cameraDepth, shadow, sky, fire, sparks, rain, puddle, obscurance, atmosphere, contact, bloomDown, bloomUp, finish, noise;
    Shader rainSurface, rainImpactUpdate, rainSplash;
    WeatherHud hud;
    auto graphics = [&](Shader& s, const char* v, const char* f) {
        if (!s.LoadGraphics(shader(v), shader(f))) throw std::runtime_error(f);
    };
    graphics(terrain,   "land.vert",   "land.frag");
    graphics(cameraDepth, "land.vert", "opaque.frag");
    graphics(shadow,    "land.vert",   "depth.frag");
    graphics(sky,       "sky.vert",    "sky.frag");
    graphics(fire,      "screen.vert", "fire.frag");
    graphics(sparks,    "sparks.vert", "sparks.frag");
    graphics(rain,      "rain.vert", "rain.frag");
    Shader snow;
    graphics(snow,      "snow.vert", "snow.frag");
    graphics(rainSurface, "land.vert", "rain_surface.frag");
    graphics(rainSplash, "rain_splash.vert", "rain_splash.frag");
    graphics(puddle,    "puddle.vert", "puddle.frag");
    graphics(obscurance, "screen.vert", "obscurance.frag");
    graphics(atmosphere, "screen.vert", "atmosphere.frag");
    graphics(contact,   "screen.vert", "contact.frag");
    graphics(bloomDown, "screen.vert", "bloom_down.frag");
    graphics(bloomUp,   "screen.vert", "bloom_up.frag");
    graphics(finish,    "screen.vert", "finish.frag");

    if (!noise.LoadCompute(shader("noise.comp")))
        throw std::runtime_error("Could not load terrain noise shader");
    if (!rainImpactUpdate.LoadCompute(shader("rain_impacts.comp")))
        throw std::runtime_error("Could not load rain impact shader");
    const bool interactive = output.empty() && !bench;
    const bool showHud = captureHud || interactive;
    if (bench && output.empty()) state.controls.preset = int(renderPresets.size()) - 1; // Native benchmark
    if (showHud) hud.Init(shader("screen.vert"), shader("weather_hud.frag"));

    auto skyMaps = loadSkyTextures(base / "assets", false, 3);
    auto skyLightMaps = loadSkyTextures(base / "assets", true, 10);
    if (skyMaps.azimuth != skyLightMaps.azimuth || skyMaps.elevation != skyLightMaps.elevation)
        throw std::runtime_error("Panoramas and irradiance orientations differ");
    WeatherLighting environment = sceneWeather(state.controls, skyMaps);
    {
        Shader cloudBake;
        if (!cloudBake.LoadCompute(shader("cloud_shadow.comp")))
            throw std::runtime_error("Could not load cloud shadow shader");
        cloudBake.Use();
        bindTexture(3, imageArray, skyMaps.id);
        glBindImageTexture(0, skyLightMaps.id, 0, GL_FALSE, cloudShadowLayer, GL_WRITE_ONLY, GL_RGBA16F);
        cloudBake.SetVec2("cloudPlane", cloudMapSpan, cloudPlaneHeight);
        cloudBake.SetFloat("daySkyRotation", environment.angles.x);
        float azimuth = skyMaps.azimuth[0] - environment.angles.x, elevation = skyMaps.elevation[0];
        cloudBake.SetVec3("photoSun", cosf(azimuth) * cosf(elevation), sinf(elevation),
                        sinf(azimuth) * cosf(elevation));
        glDispatchCompute((skyLightMaps.width + 7) / 8, (skyLightMaps.width / 2 + 7) / 8, 1);
        glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT);
    }
    terrain.Use();
    terrain.SetInt("prefilteredSky", skyLightMaps.prefiltered ? 1 : 0);
    atmosphere.Use();
    atmosphere.SetInt("prefilteredSky", skyLightMaps.prefiltered ? 1 : 0);
    fire.Use();
    fire.SetInt("prefilteredSky", skyLightMaps.prefiltered ? 1 : 0);
    rain.Use();
    rain.SetInt("prefilteredSky", skyLightMaps.prefiltered ? 1 : 0);
    rainSplash.Use();
    rainSplash.SetInt("prefilteredSky", skyLightMaps.prefiltered ? 1 : 0);
    puddle.Use();
    puddle.SetFloat("impactGrid", rainImpactGrid);
    rainImpactUpdate.Use();
    rainImpactUpdate.SetFloat("surfaceExtent", rainSurfaceExtent);
    rainImpactUpdate.SetFloat("impactGrid", rainImpactGrid);
    for (size_t i = 0; i < rainBasins.size(); ++i) {
        auto suffix = "[" + std::to_string(i) + "]";
        const auto& basin = rainBasins[i];
        rainImpactUpdate.SetVec2(("basinCenter" + suffix).c_str(), basin.x, basin.z);
        rainImpactUpdate.SetVec2(("basinRadius" + suffix).c_str(), basin.width, basin.depth);
        rainImpactUpdate.SetVec2(("basinAxis" + suffix).c_str(), cosf(basin.angle), sinf(basin.angle));
    }
    float rainDrift = state.time * environment.wind;
    state.fireActivity = environment.fireTarget;

    FireCache fireCache;
    auto firePath = base / "assets/campfire.volume";
    if (!proceduralFire && fs::exists(firePath)) fireCache.Open(firePath);
    const bool cachedFire = fireCache.Available();

    FluidSim fluid;
    fluid.boxMin = {-2.2f, 0.0f, -2.2f};
    fluid.boxMax = { 2.2f, 6.4f,  2.2f};
    if (!fluid.Init((base / "shaders").string(), cachedFire))
        throw std::runtime_error("Could not initialize fluid simulation");

    SimParams fluidParams;
    fluidParams.warehouseEnv = false;
    fluidParams.enableTAA = false;
    fluidParams.fireIntensity = 1.25f;
    fluidParams.smokeProduction = 0.88f;
    fluidParams.buoyancy = 22.0f;
    fluidParams.vorticity = 7.8f;
    fluidParams.turbulence = 1.25f;
    fluidParams.wind = {0.16f, 0.0f, 0.04f};
    fluidParams.smokeDensity = 1.15f;
    fluidParams.fireEmission = 1.10f;
    // Simulate the full pool so newly revealed sparks already have trajectories.
    const int baseEmbers = cachedFire ? 52 : 125;
    fluidParams.emberCount = int(baseEmbers * HudControls::maxPower);
    float fluidTime = 0.f;
    if (cachedFire) {
        fluidParams.lightBounceIterations = 16;
        SimParams initial = fluidParams;
        initial.fireIntensity *= state.fireActivity;
        for (int frame = 0; frame < 105; ++frame)
            fluid.StepEmbers(initial, 1.f / 45.f, float(frame) / 45.f);
        fluidTime = state.cacheStart;
        fireCache.Seek(fluidTime);
    } else {
        SimParams initial = fluidParams;
        initial.fireIntensity *= state.fireActivity;
        initial.fireEmission *= state.fireActivity;
        fluid.Warmup(initial, output.empty() ? 105 : 175, fluidTime);
    }

    GLuint atlas = volume(noise, 0, GL_RG16F, 96, 96, 96, true);

    GLuint texFloor    = floorPhotos(base / "assets", "floor.ppm", "sand.ppm", 5, 0x8C41);
    GLuint texBark     = photo(base / "assets/bark.ppm", 6);
    GLuint texAlpine   = meadowTexture(base / "assets/alpine.ppm");
    terrain.Use();
    terrain.SetFloat("meadowCoverSpan", meadowCoverSpan);
    auto saplingMesh = base / "assets/fir-saplings.mesh";
    auto saplingMaterials = base / "assets/fir-saplings.tga";
    auto matureMesh = base / "assets/mature-firs.mesh";
    auto matureMaterials = base / "assets/mature-firs.tga";
    bool importedSaplings = fs::exists(saplingMesh) && fs::exists(saplingMaterials);
    bool importedMature = fs::exists(matureMesh) && fs::exists(matureMaterials);
    GLuint texBranch   = needles(base / "assets/fir-branch.tga", importedSaplings ? saplingMaterials : fs::path{},
                                 importedMature ? matureMaterials : fs::path{});
    GLuint texPitDiff  = photo(base / "assets/firepit-diff.ppm", 4);
    GLuint texPitNorm  = photo(base / "assets/firepit-nor_gl.ppm", 11, false);
    auto elevation = base / "assets/teton.pgm";
    auto classifiedSurface = base / "assets/teton-surface.tga";
    if (fs::exists(elevation)) loadMountainElevation(elevation);
    MountainSurface mountain;
    if (fs::exists(elevation) && fs::exists(classifiedSurface)) {
        int h = 0;
        mountain.bgra = readBgraTga(classifiedSurface, mountain.size, h);
        if (h != mountain.size) throw std::runtime_error("Teton surface texture is not square");
    }
    GLuint texCliff    = cliffMaterials(base / "assets/cliff.ppm", mountain);
    terrain.Use();
    terrain.SetInt("mappedMountain", mountain.size ? 1 : 0);
    terrain.SetFloat("mountainMapSpan", mountainHalfSpan * 2.f);
    GLuint texCliffNrm = photo(base / "assets/cliff-normal.ppm", 13, false);
    GLuint texFloorNrm = floorPhotos(base / "assets", "floor-normal.ppm", "sand-normal.ppm", 14, GL_RGB8);
    auto scannedRockMesh = base / "assets/moss-rocks.mesh";
    auto scannedRockMaterial = base / "assets/moss-rocks.ppm";
    GLuint texRock = 0;
    if (fs::exists(scannedRockMesh) && fs::exists(scannedRockMaterial))
        texRock = rockMaterials(scannedRockMaterial);
    GLuint photos[] = {texFloor, texBark, texAlpine, texBranch, texPitDiff, texPitNorm,
                       texCliff, texCliffNrm, texFloorNrm, texRock};

    GLuint mesh, buffer, triangleIndices, fullscreen, treeIndices, treeAnchors;
    glGenVertexArrays(1, &mesh);
    glGenVertexArrays(1, &fullscreen);
    glGenBuffers(1, &buffer);
    glGenBuffers(1, &triangleIndices);
    glGenBuffers(1, &treeIndices);
    glGenBuffers(1, &treeAnchors);
    glBindVertexArray(mesh);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    size_t meadowStart = 0, meadowEnd = 0;
    std::vector<MeshBatch> sceneBatches;
    struct DrawRange { int first, count; };
    std::vector<DrawRange> visibleRanges;
    int total = 0, withoutBlossoms = 0, cachedDirectionalCount = 0;
    {
        std::vector<TreeWindRange> trees;
        HearthMesh fuel{};
        auto vertices = makeLandscape(meadowStart, meadowEnd, texRock ? scannedRockMesh : fs::path{},
                                      importedSaplings ? saplingMesh : fs::path{},
                                      importedMature ? matureMesh : fs::path{}, mountain, trees, fuel);
        if (cachedFire) {
            fluid.BakeFuel(vertices, fuel, atlas);
            // Reconstruct the short thermal history for a still/initial frame
            // without advancing the camera, weather or spark simulation.
            for (int i = 6; i > 0 && state.fireActivity > 0.f; --i) {
                float t = fluidTime - i / 30.f;
                if (t < 0.f) continue;
                fireCache.Seek(t);
                fluid.UpdateCachedLighting(fluidParams, fireCache, environment.wind, state.fireActivity, t);
            }
            fireCache.Seek(fluidTime);
            fluid.UpdateCachedLighting(fluidParams, fireCache, environment.wind, state.fireActivity, fluidTime);
        }
        static_assert(sizeof(Vertex) == 10 * sizeof(float));
        std::ifstream model(base / "assets/firepit.mesh", std::ios::binary | std::ios::ate);
        auto size = model.tellg();
        if (size <= 0 || size % sizeof(Vertex) != 0) throw std::runtime_error("Invalid firepit mesh");
        std::vector<Vertex> stones(size_t(size) / sizeof(Vertex));
        model.seekg(0);
        model.read(reinterpret_cast<char*>(stones.data()), size);
        if (!model) throw std::runtime_error("Incomplete firepit mesh");
        // Embed the scanned ring in the soil where its underside narrows.
        for (auto& stone : stones) stone.position.y -= .173f;
        vertices.insert(vertices.end(), stones.begin(), stones.end());
        std::vector<float> ids(vertices.size());
        std::vector<std::array<float, 4>> anchors{{{0.f, 0.f, 0.f, 0.f}}};
        std::vector<unsigned char> movingTree{0};
        size_t forestEnd = meadowEnd;
        for (const auto& tree : trees) {
            if (tree.first != forestEnd || tree.end < tree.first || tree.end > vertices.size())
                throw std::logic_error("Invalid forest mesh range");
            forestEnd = tree.end;
            std::fill(ids.begin() + tree.first, ids.begin() + tree.end, float(anchors.size()));
            anchors.push_back({tree.root.x, tree.root.y, tree.root.z, tree.height});
            movingTree.push_back(hypotf(tree.root.x, tree.root.z) < 55.f);
        }
        auto triangles = indexLandscape(vertices, ids);
        // Soil and litter are generated after the tree roots that shape them.
        // Draw them with the other static surfaces, before meadow and forest.
        // Move only indices, keeping the large vertex array and wind IDs intact.
        size_t staticTail = triangles.size() - forestEnd;
        std::rotate(triangles.begin(), triangles.begin() + forestEnd, triangles.end());
        meadowStart += staticTail;
        meadowEnd += staticTail;
        // Each triangle belongs to one tree or to the non-tree geometry.
        // Retain a single index buffer and partition it at the moving casters.
        // Large terrain tiles avoid processing the whole survey in close views.
        // Smaller meadow tiles retain fine culling of the many individual blades.
        appendTiles(sceneBatches, triangles, vertices, 0, meadowStart, 24.f);
        appendTiles(sceneBatches, triangles, vertices, meadowStart, meadowEnd, 5.f);
        auto moving = std::stable_partition(triangles.begin() + meadowEnd, triangles.end(), [&](std::uint32_t index) {
            return !movingTree[size_t(ids[index])];
        });
        cachedDirectionalCount = int(moving - triangles.begin());
        // All flowering trees are in the moving near stand. Keep whole flower
        // triangles at the end so the other seasons skip their vertex work.
        auto blossoms = std::stable_partition(moving, triangles.end(), [&](std::uint32_t index) {
            return vertices[index].material != blossomMaterial;
        });
        withoutBlossoms = int(blossoms - triangles.begin());
        total = int(triangles.size());
        appendForestBounds(sceneBatches, triangles, meadowEnd, vertices, ids, trees);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(vertices.size() * sizeof(Vertex)), vertices.data(), GL_STATIC_DRAW);
        glBindBuffer(elementArrayBuffer, triangleIndices);
        glBufferData(elementArrayBuffer, GLsizeiptr(triangles.size() * sizeof(triangles[0])), triangles.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, treeIndices);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(ids.size() * sizeof(float)), ids.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(4);
        glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(float), nullptr);
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, treeAnchors);
        glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(anchors.size() * sizeof(anchors[0])), anchors.data(), GL_STATIC_DRAW);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, treeAnchors);
    }
    int widths[] = {3, 3, 2, 2};
    size_t offsets[] = {offsetof(Vertex, position), offsetof(Vertex, normal), offsetof(Vertex, u), offsetof(Vertex, material)};
    for (int i = 0; i < 4; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, widths[i], GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsets[i]));
    }
    // Alpha-tested boughs and grass cast shadows as well as the hearth geometry.
    bindTexture(3, imageArray, texBranch);
    shadow.Use();
    shadow.SetFloat("leafLoss", environment.leafLoss);
    shadow.SetFloat("bloomPhase", environment.bloomPhase);
    auto activeCount = [&] { return environment.bloomPhase < .94f ? total : withoutBlossoms; };
    GLuint shadows = shadowCube(shadow, mesh, activeCount(), state.time);
    GLuint rainSurfaceMap = captureRainSurface(rainSurface, mesh, withoutBlossoms);
    rainSurface.Destroy();
    // The leaf vertex shader uses the same ground and rock heights as rain.
    bindTexture(16, GL_TEXTURE_2D, rainSurfaceMap);
    terrain.Use();
    terrain.SetFloat("surfaceExtent", rainSurfaceExtent);
    cameraDepth.Use();
    cameraDepth.SetFloat("surfaceExtent", rainSurfaceExtent);
    cameraDepth.SetInt("opaqueOnly", 1);
    GLuint rainImpactMap = texture(7, GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, rainImpactSize, rainImpactSize, 0, GL_RGBA, GL_FLOAT, nullptr);
    sampling(GL_TEXTURE_2D, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE);
    Vec3 shadowDirection = environment.direction;
    DirectionalShadows directional;
    directional.init();
    float shadowWinter = environment.seasons.z;
    float shadowLeafLoss = environment.leafLoss, shadowLeafFall = environment.leafFall;
    float shadowBloom = environment.bloomPhase;
    shadow.Use();
    shadow.SetFloat("surfaceExtent", rainSurfaceExtent);
    shadow.SetFloat("leafFall", environment.leafFall);
    shadow.SetFloat("winter", shadowWinter);
    directional.render(shadow, mesh, cachedDirectionalCount, activeCount(), shadowDirection, state.time, environment.wind, true);
    double lastShadowUpdate = glfwGetTime();
    double lastDirectionUpdate = lastShadowUpdate;
    float shadowTime = state.time, shadowWind = environment.wind;
    glEnable(GL_MULTISAMPLE);

    Targets targets;
    double prev = glfwGetTime(), period = prev, benchmarkStart = 0;
    int frames = 0, frame = 0;

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        double now = glfwGetTime();
        float dt = std::min(float(now - prev), .08f);
        // Deterministic bursts use the interactive update path at 60 Hz.
        bool advance = output.empty() || frame > 0;
        if (!output.empty()) dt = 1.f / 60.f;
        prev = now;
        RenderSize display;
        glfwGetFramebufferSize(window, &display.width, &display.height);
        if (!display.width || !display.height) { glfwWaitEventsTimeout(.1); continue; }
        const auto layout = hudLayout(window, state.contentScale);
        if (interactive) input(window, state, dt, layout);
        if (advance && !state.paused) state.time += dt;
        // Only the scene targets follow the preset. Keep capture and benchmark sizes deterministic.
        const RenderSize scene = interactive ? renderPresets[state.controls.preset].ForDisplay(display) : display;
        const int w = scene.width, h = scene.height;
        float oldWind = environment.wind;
        Vec3 oldDirection = environment.direction;
        environment = sceneWeather(state.controls, skyMaps);
        if (advance && !state.paused)
            rainDrift += dt * (oldWind + environment.wind) * .5f;
        Vec3 moon = environment.direction;
        float oldFire = state.fireActivity;
        float rate = environment.fireTarget < oldFire ? 4.3f : 2.0f;
        state.fireActivity = environment.fireTarget + (oldFire - environment.fireTarget) * expf(-rate * dt);
        if (fabsf(state.fireActivity - environment.fireTarget) < .002f)
            state.fireActivity = environment.fireTarget;
        if (advance && (!state.paused || oldWind != environment.wind || oldFire != state.fireActivity)) {
            float simDt = std::min(dt, 1.f / 42.f);
            SimParams frameParams = fluidParams;
            frameParams.fireIntensity *= state.fireActivity;
            frameParams.wind = {.16f * environment.wind, .0f, .075f * environment.wind};
            frameParams.turbulence = fluidParams.turbulence * (.85f + .15f * environment.wind);
            if (cachedFire) {
                if (!state.paused && state.fireActivity > 0.f) {
                    // Bound the displacement per displayed frame even after
                    // a slow render. Keep the cache and both curl layers in sync.
                    fluidTime += std::min(1.42f * dt, .05f);
                    fireCache.Seek(fluidTime);
                    fluid.StepEmbers(frameParams, simDt, fluidTime);
                }
                if (state.fireActivity > 0.f || oldFire > 0.f)
                    fluid.UpdateCachedLighting(fluidParams, fireCache, environment.wind, state.fireActivity, fluidTime);
            } else {
                frameParams.fireEmission *= state.fireActivity;
                if (!state.paused) {
                    fluidTime += simDt;
                    fluid.Step(frameParams, simDt, fluidTime);
                }
                fluid.UpdateLighting(frameParams, fluidTime);
            }
        }
        bool changedSmokeLighting = frame == 0 || !state.paused || oldWind != environment.wind
                                  || oldFire != state.fireActivity || Dot(oldDirection, moon) < .999999f;
        if (state.fireActivity > .001f && changedSmokeLighting)
            fluid.UpdateSmokeTransmission(fluidParams.smokeDensity, fluidTime, moon, cachedFire);

        bool changedDirection = now - lastDirectionUpdate >= .075 && Dot(shadowDirection, moon) < .99991f;
        float shadowInterval = environment.wind > 2.f ? 1.f / 32.f : 1.f / 22.f;
        bool visibleKey = environment.direct.x + environment.direct.y + environment.direct.z > .012f;
        bool movedCasters = visibleKey && (shadowTime != state.time || shadowWind != environment.wind ||
                                           shadowLeafFall != environment.leafFall);
        bool changedSeason = (shadowWinter != environment.seasons.z || shadowLeafLoss != environment.leafLoss ||
                              shadowBloom != environment.bloomPhase)
                             && now - lastDirectionUpdate >= .075;
        if (now - lastShadowUpdate >= shadowInterval && (changedDirection || movedCasters || changedSeason)) {
            if (changedDirection) {
                shadowDirection = moon;
                lastDirectionUpdate = now;
            }
            bindTexture(3, imageArray, texBranch);
            shadow.Use();
            shadowLeafFall = environment.leafFall;
            shadow.SetFloat("leafFall", shadowLeafFall);
            if (changedSeason) {
                shadowWinter = environment.seasons.z;
                shadowLeafLoss = environment.leafLoss;
                shadowBloom = environment.bloomPhase;
                lastDirectionUpdate = now;
                shadow.SetFloat("winter", shadowWinter);
                shadow.SetFloat("leafLoss", shadowLeafLoss);
                shadow.SetFloat("bloomPhase", shadowBloom);
            }
            directional.render(shadow, mesh, cachedDirectionalCount, activeCount(),
                               shadowDirection, state.time, environment.wind, changedDirection || changedSeason);
            lastShadowUpdate = now;
            shadowTime = state.time;
            shadowWind = environment.wind;
        }

        targets.resize(w, h);
        glEnable(GL_DEPTH_TEST);
        float waterFill = ramp(.26f, .94f, environment.wet);
        float waterLevel = rainWaterLevel - .074f * (1.f - waterFill);
        float rainAmount = environment.rain - environment.snowfall;
        bool raining = rainAmount > .005f;
        float impactX = floorf(state.cam.eye.x * rainImpactGrid) - rainImpactSize / 2;
        float impactZ = floorf(state.cam.eye.z * rainImpactGrid) - rainImpactSize / 2;
        if (raining) {
            rainImpactUpdate.Use();
            bindTexture(5, GL_TEXTURE_2D, rainSurfaceMap);
            glBindImageTexture(0, rainImpactMap, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
            rainImpactUpdate.SetVec2("impactOrigin", impactX, impactZ);
            rainImpactUpdate.SetFloat("clockTime", state.time);
            rainImpactUpdate.SetFloat("rain", rainAmount);
            rainImpactUpdate.SetFloat("waterLevel", waterLevel);
            rainImpactUpdate.SetInt("waterPresent", waterFill > .001f);
            glDispatchCompute(rainImpactSize / 8, rainImpactSize / 8, 1);
            glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT);
        }
        auto drawTerrain = [&](bool reflection, const std::array<float, 4>& bounds) {
            glDepthFunc(GL_LESS);
            glBindVertexArray(mesh);
            bindTexture(0,  GL_TEXTURE_3D, atlas);
            bindTexture(1,  GL_TEXTURE_2D, directional.nearMap());
            bindTexture(2,  GL_TEXTURE_2D, directional.farMap());
            bindTexture(3,  imageArray,    texBranch);
            bindTexture(4,  GL_TEXTURE_2D, texPitDiff);
            bindTexture(5,  imageArray,    texFloor);
            bindTexture(6,  GL_TEXTURE_2D, texBark);
            bindTexture(7,  GL_TEXTURE_2D, texAlpine);
            bindTexture(8,  cubeMap,       shadows);
            bindTexture(9,  imageArray,    texRock);
            bindTexture(10, imageArray,    skyLightMaps.id);
            bindTexture(11, GL_TEXTURE_2D, texPitNorm);
            bindTexture(12, imageArray, texCliff);
            bindTexture(13, GL_TEXTURE_2D, texCliffNrm);
            bindTexture(14, imageArray,    texFloorNrm);
            bindTexture(15, GL_TEXTURE_2D, fluid.GetFireLights());
            auto view = renderView(state.cam, reflection, waterLevel);
            Vec3 horizontal = view.right * (focal * float(h) / w), vertical = view.up * focal;
            const std::array<Vec3, 4> sides{horizontal - view.front * bounds[0], view.front * bounds[2] - horizontal,
                                            vertical - view.front * bounds[1], view.front * bounds[3] - vertical};
            // Combine consecutive visible tiles and trees in one draw.
            visibleRanges.clear();
            int first = 0, end = 0;
            const int limit = activeCount();
            for (const auto& batch : sceneBatches) {
                if (batch.first >= limit) break;
                if (!batch.visible(view.eye, sides)) continue;
                if (batch.first != end) {
                    if (end != first) visibleRanges.push_back({first, end - first});
                    first = batch.first;
                }
                end = std::min(limit, batch.first + batch.count);
            }
            if (end != first) visibleRanges.push_back({first, end - first});
            auto drawVisible = [&] {
                for (auto range : visibleRanges)
                    glDrawElements(GL_TRIANGLES, range.count, GL_UNSIGNED_INT,
                                   reinterpret_cast<const void*>(size_t(range.first) * sizeof(std::uint32_t)));
            };
            auto prepareGeometry = [&](Shader& program) {
                cameraUniforms(program, state, w, h, moon, reflection, waterLevel);
                program.SetFloat("windStrength", environment.wind);
                program.SetFloat("winter", environment.seasons.z);
                program.SetFloat("leafLoss", environment.leafLoss);
                program.SetFloat("leafFall", environment.leafFall);
                program.SetFloat("bloomPhase", environment.bloomPhase);
            };

            if (!reflection) {
                // Reject hidden fragments before the expensive material and lighting pass.
                prepareGeometry(cameraDepth);
                glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                glEnable(GL_POLYGON_OFFSET_FILL);
                // Keep GL_LESS and original draw order for coplanar faces. Bias
                // only the temporary depth so the colour pass writes true depth.
                glPolygonOffset(0.f, 2.f);
                drawVisible();
                glDisable(GL_POLYGON_OFFSET_FILL);
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
            }
            prepareGeometry(terrain);
            constexpr auto uhd = renderPresets[uhdPreset].limit;
            terrain.SetInt("fineDetail", !reflection && (w >= uhd.width || h >= uhd.height));
            if (reflection) terrain.SetFloat("reflectionPlane", waterLevel);
            skyUniforms(terrain, environment);
            cloudShadowUniforms(terrain, environment);
            terrain.SetVec3("directLight", environment.direct);
            terrain.SetVec3("shadowDirection", shadowDirection);
            terrain.SetFloat("hearthGlow", state.fireActivity);
            terrain.SetFloat("surfaceWetness", environment.wet);
            terrain.SetVec3("seasons", environment.seasons);
            drawVisible();
            if (!reflection) glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        };
        auto drawSky = [&](bool reflection, int viewportW, int viewportH) {
            glBindVertexArray(fullscreen);
            glDepthFunc(GL_LEQUAL);
            glDepthMask(GL_FALSE);
            bindTexture(3, imageArray, skyMaps.id);
            cameraUniforms(sky, state, w, h, environment.moonDirection, reflection, waterLevel);
            sky.SetVec2("resolution", float(viewportW), float(viewportH));
            skyUniforms(sky, environment);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            glDepthMask(GL_TRUE);
        };
        auto drawAtmosphere = [&](const ColorTarget& target, GLuint depth, bool reflection) {
            glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
            glViewport(0, 0, target.width, target.height);
            glBindVertexArray(fullscreen);
            bindTexture(0, GL_TEXTURE_3D, atlas);
            bindTexture(1, GL_TEXTURE_2D, directional.nearMap());
            bindTexture(2, GL_TEXTURE_2D, directional.farMap());
            bindTexture(4, imageArray, skyLightMaps.id);
            bindTexture(10, GL_TEXTURE_2D, depth);
            cameraUniforms(atmosphere, state, w, h, moon, reflection, waterLevel);
            skyUniforms(atmosphere, environment);
            cloudShadowUniforms(atmosphere, environment);
            atmosphere.SetVec3("shadowDirection", shadowDirection);
            atmosphere.SetVec3("directLight", environment.direct);
            atmosphere.SetVec2("fogResolution", float(target.width), float(target.height));
            atmosphere.SetFloat("windStrength", environment.wind);
            atmosphere.SetInt("mirrorView", reflection ? 1 : 0);
            atmosphere.SetFloat("waterLevel", waterLevel);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        };
        auto composeAtmosphere = [&](GLuint scene, GLuint depth, GLuint air, bool reflection, int width, int height) {
            bindTexture(9, GL_TEXTURE_2D, scene);
            bindTexture(10, GL_TEXTURE_2D, depth);
            bindTexture(14, GL_TEXTURE_2D, air);
            cameraUniforms(contact, state, w, h, moon, reflection, waterLevel);
            contact.SetVec2("resolution", float(width), float(height));
            contact.SetInt("mirrorView", reflection ? 1 : 0);
            contact.SetFloat("waterLevel", waterLevel);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        };

        int rw = (w + 1) / 2, rh = (h + 1) / 2;
        auto crop = waterFill > .001f ? reflectionBounds(state.cam, rw, rh, float(h) / w, waterLevel)
                                     : std::array<int, 4>{};
        bool visibleWater = crop[2] > 0 && crop[3] > 0;
        if (visibleWater) {
            targets.bindReflection(rw, rh);
            glEnable(GL_SCISSOR_TEST);
            glScissor(crop[0], crop[1], crop[2], crop[3]);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glEnable(clipDistance0);
            drawTerrain(true, {2.f * crop[0] / rw - 1.f, 2.f * crop[1] / rh - 1.f,
                               2.f * (crop[0] + crop[2]) / rw - 1.f, 2.f * (crop[1] + crop[3]) / rh - 1.f});
            glDisable(clipDistance0);
            drawSky(true, rw, rh);
            glDisable(GL_DEPTH_TEST);
            // March only in the part of the reflected view sampled by the puddles.
            const auto& air = targets.reflectedAir;
            int x0 = crop[0] * air.width / rw, y0 = crop[1] * air.height / rh;
            int x1 = ((crop[0] + crop[2]) * air.width + rw - 1) / rw;
            int y1 = ((crop[1] + crop[3]) * air.height + rh - 1) / rh;
            glScissor(x0, y0, x1 - x0, y1 - y0);
            drawAtmosphere(air, targets.reflectionDepth, true);
            glBindFramebuffer(GL_FRAMEBUFFER, targets.litReflection.fbo);
            glViewport(0, 0, rw, rh);
            glScissor(crop[0], crop[1], crop[2], crop[3]);
            composeAtmosphere(targets.reflectionColor, targets.reflectionDepth, air.color, true, rw, rh);
            glDisable(GL_SCISSOR_TEST);
            glEnable(GL_DEPTH_TEST);
        }

        glViewport(0, 0, w, h);
        glBindFramebuffer(GL_FRAMEBUFFER, targets.msaaFbo);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        drawTerrain(false, {-1.f, -1.f, 1.f, 1.f});
        drawSky(false, w, h);

        if (visibleWater) {
            // Read the opaque bed from a resolved copy. The main MSAA depth
            // buffer can then still test and store the surface of the puddle.
            int x0 = crop[0] * w / rw, y0 = crop[1] * h / rh;
            int x1 = ((crop[0] + crop[2]) * w + rw - 1) / rw;
            int y1 = ((crop[1] + crop[3]) * h + rh - 1) / rh;
            glBindFramebuffer(GL_READ_FRAMEBUFFER, targets.msaaFbo);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targets.fbo[0]);
            glBlitFramebuffer(x0, y0, x1, y1, x0, y0, x1, y1, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
            glBindFramebuffer(GL_FRAMEBUFFER, targets.msaaFbo);
            glDepthFunc(GL_LESS);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            bindTexture(0, GL_TEXTURE_2D, targets.litReflection.color);
            bindTexture(7, GL_TEXTURE_2D, rainImpactMap);
            bindTexture(10, GL_TEXTURE_2D, targets.depth);
            cameraUniforms(puddle, state, w, h, moon);
            puddle.SetFloat("rain", rainAmount);
            puddle.SetVec2("impactOrigin", impactX, impactZ);
            for (const auto& basin : rainBasins) {
                puddle.SetVec3("basinCenter", basin.x, waterLevel, basin.z);
                puddle.SetVec2("basinSize", basin.width, basin.depth);
                puddle.SetVec2("basinAxis", cosf(basin.angle), sinf(basin.angle));
                glDrawArrays(GL_TRIANGLES, 0, 6);
            }
            glDisable(GL_BLEND);
        }

        // 3. Resolve 4x MSAA Color & Depth into fbo[0]
        glBindFramebuffer(GL_READ_FRAMEBUFFER, targets.msaaFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targets.fbo[0]);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        for (int i = 0; i < 2; ++i) {
            glReadBuffer(GL_COLOR_ATTACHMENT1 + i);
            glDrawBuffer(GL_COLOR_ATTACHMENT1 + i);
            glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);

        // Ambient obscurance is evaluated at half resolution, then depth-aware filtered.
        // Separate lighting buffers keep contact shadows off emission and AO off direct light.
        glDisable(GL_DEPTH_TEST);
        drawAtmosphere(targets.air, targets.depth, false);
        glBindFramebuffer(GL_FRAMEBUFFER, targets.aoFbo);
        glViewport(0, 0, (w + 1) / 2, (h + 1) / 2);
        bindTexture(10, GL_TEXTURE_2D, targets.depth);
        cameraUniforms(obscurance, state, w, h, moon);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        bool visibleFire = state.fireActivity > .001f;
        glBindFramebuffer(GL_FRAMEBUFFER, visibleFire ? targets.litFbo : targets.fbo[1]);
        glViewport(0, 0, w, h);
        bindTexture(11, GL_TEXTURE_2D, targets.lighting[0]);
        bindTexture(12, GL_TEXTURE_2D, targets.lighting[1]);
        bindTexture(13, GL_TEXTURE_2D, targets.aoTex);
        bindTexture(15, GL_TEXTURE_2D, fluid.GetFireLights());
        composeAtmosphere(targets.color[0], targets.depth, targets.air.color, false, w, h);

        // Compose fire and heat distortion only while the hearth still glows.
        if (visibleFire) {
            glBindFramebuffer(GL_FRAMEBUFFER, targets.fbo[1]);
            bindTexture(0,  GL_TEXTURE_2D, directional.nearMap());
            bindTexture(1,  GL_TEXTURE_3D, fluid.GetFieldTex());
            bindTexture(2,  GL_TEXTURE_3D, fluid.GetLightTex());
            bindTexture(3,  GL_TEXTURE_3D, fluid.GetFlameTex());
            bindTexture(4, imageArray,    skyLightMaps.id);
            bindTexture(5,  GL_TEXTURE_3D, fluid.noise3D);
            bindTexture(6,  GL_TEXTURE_3D, fluid.GetSmokeOpticalDepth());
            bindTexture(7,  GL_TEXTURE_3D, fluid.curl3D);
            bindTexture(8,  cubeMap,       shadows);
            bindTexture(9,  GL_TEXTURE_2D, targets.litColor);
            bindTexture(10, GL_TEXTURE_2D, targets.depth);
            bindTexture(15, GL_TEXTURE_2D, fluid.GetFireLights());
            cameraUniforms(fire, state, w, h, moon);
            skyUniforms(fire, environment);
            cloudShadowUniforms(fire, environment);
            fire.SetVec3("shadowDirection", shadowDirection);
            fire.SetVec3("directLight", environment.direct);
            fire.SetVec3("fluidMin", fluid.boxMin);
            fire.SetVec3("fluidMax", fluid.boxMax);
            fire.SetVec3("flameMin", fluid.FlameMin());
            fire.SetVec3("flameMax", fluid.FlameMax());
            if (cachedFire) {
                bindTexture(11, GL_TEXTURE_2D, fluid.GetSootLut());
                bindTexture(12, GL_TEXTURE_3D, fluid.GetFuelTex());
                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, fluid.GetFlameBounds());
                fire.SetFloat("flameIntensity", fluidParams.fireEmission);
            }
            fire.SetFloat("fluidTime", fluidTime);
            fire.SetFloat("fluidSmokeWeight", fluidParams.smokeDensity);
            fire.SetInt("cachedFire", cachedFire);
            fire.SetFloat("hearthGlow", state.fireActivity);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }

        // 5. Velocity-Aligned Motion-Blurred GPU Embers Pass
        int emberCount = int(baseEmbers * state.fireActivity);
        if (emberCount > 0) {
            glEnable(GL_BLEND);
            glBlendEquation(GL_FUNC_ADD);
            glBlendFunc(GL_ONE, GL_ONE);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, fluid.emberSSBO);
            bindTexture(10, GL_TEXTURE_2D, targets.depth);
            cameraUniforms(sparks, state, w, h, moon);
            glDrawArraysInstanced(GL_TRIANGLES, 0, 6, emberCount);
            glDisable(GL_BLEND);
        }

        if (raining) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            bindTexture(4, imageArray, skyLightMaps.id);
            bindTexture(15, GL_TEXTURE_2D, fluid.GetFireLights());
            cameraUniforms(rain, state, w, h, moon);
            skyUniforms(rain, environment);
            rain.SetFloat("rainAmount", rainAmount);
            rain.SetFloat("windStrength", environment.wind);
            rain.SetFloat("rainDrift", rainDrift);
            rain.SetVec3("directLight", environment.direct);
            glDrawArraysInstanced(GL_TRIANGLES, 0, 6, int(3600 + 5600 * rainAmount));
            bindTexture(7, GL_TEXTURE_2D, rainImpactMap);
            cameraUniforms(rainSplash, state, w, h, moon);
            rainSplash.SetVec3("stormTint", environment.stormTint);
            glDrawArraysInstanced(GL_TRIANGLES, 0, 12, rainImpactSize * rainImpactSize);
            glDisable(GL_BLEND);
        }

        if (environment.snowfall > .005f) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            bindTexture(10, GL_TEXTURE_2D, targets.depth);
            bindTexture(15, GL_TEXTURE_2D, fluid.GetFireLights());
            cameraUniforms(snow, state, w, h, moon);
            snow.SetFloat("snowfall", environment.snowfall);
            snow.SetFloat("drift", rainDrift);
            snow.SetVec3("skyTint", environment.stormTint);
            glDrawArraysInstanced(GL_TRIANGLES, 0, 6, 12500);
            glDisable(GL_BLEND);
        }

        // 6. 5-Level Jimenez Physical HDR Bloom Pyramid
        bloomDown.Use();
        bloomDown.SetFloat("u_Threshold", 1.15f);
        GLuint srcTex = targets.color[1];
        int srcW = w, srcH = h;
        for (int i = 0; i < Targets::kBloomMips; ++i) {
            glBindFramebuffer(GL_FRAMEBUFFER, targets.bloomFbo[i]);
            glViewport(0, 0, targets.mipW[i], targets.mipH[i]);
            bloomDown.SetVec2("u_OutResolution", float(targets.mipW[i]), float(targets.mipH[i]));
            bloomDown.SetVec2("u_TexelSize", 1.f / float(srcW), 1.f / float(srcH));
            bloomDown.SetInt("u_IsFirstPass", i == 0 ? 1 : 0);
            bindTexture(0, GL_TEXTURE_2D, srcTex);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            srcTex = targets.bloomTex[i];
            srcW = targets.mipW[i];
            srcH = targets.mipH[i];
        }

        bloomUp.Use();
        bloomUp.SetFloat("u_FilterRadius", 1.18f);
        GLuint lowTex = targets.bloomTex[Targets::kBloomMips - 1];
        for (int i = Targets::kBloomMips - 2; i >= 0; --i) {
            glBindFramebuffer(GL_FRAMEBUFFER, targets.bloomUpFbo[i]);
            glViewport(0, 0, targets.mipW[i], targets.mipH[i]);
            bloomUp.SetVec2("u_OutResolution", float(targets.mipW[i]), float(targets.mipH[i]));
            bloomUp.SetVec2("u_TexelSize", 1.f / float(targets.mipW[i + 1]), 1.f / float(targets.mipH[i + 1]));
            bindTexture(0, GL_TEXTURE_2D, lowTex);
            bindTexture(1, GL_TEXTURE_2D, targets.bloomTex[i]);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            lowTex = targets.bloomUpTex[i];
        }

        // 7. Resample the HDR scene to the window before display-space dither and UI.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, display.width, display.height);
        bindTexture(9,  GL_TEXTURE_2D, targets.color[1]);
        bindTexture(10, GL_TEXTURE_2D, targets.bloomUpTex[0]);
        finish.Use();
        finish.SetVec2("resolution", float(display.width), float(display.height));
        glDrawArrays(GL_TRIANGLES, 0, 3);

        auto drawHud = [&] {
            hud.Draw(layout, display, scene, state.controls, state.fireActivity, environment.fireTarget);
        };
        if (captureHud) drawHud();
        if (!output.empty() || state.snap) {
            std::string filename = output.empty() ? "campfire-" + std::to_string(GetTickCount64()) + ".png" : output;
            if (!output.empty() && state.captureFrames > 1) {
                char suffix[24];
                std::snprintf(suffix, sizeof(suffix), "-%04d.png", frame);
                filename = fs::path(output).replace_extension().string() + suffix;
            }
            if (!capture(filename, display.width, display.height)) throw std::runtime_error("Cannot save " + filename);
            std::cout << "Saved " << filename << " at " << state.cam.eye.x << ", " << state.cam.eye.z << std::endl;
            state.snap = false;
            if (!output.empty() && frame + 1 == state.captureFrames) break;
        }
        if (showHud && !captureHud) drawHud();

        glfwSwapBuffers(window);
        frame++; frames++;
        if (bench && frame == 12) { glFinish(); benchmarkStart = glfwGetTime(); }
        if (bench && frame == 72) {
            glFinish();
            std::cout << (glfwGetTime() - benchmarkStart) * 1000. / 60 << " ms/frame at " << w << " x " << h << std::endl;
            break;
        }
        if (now - period > 1.) {
            char title[180];
            std::snprintf(title, sizeof(title), "Campfire Meadow  |  %.0f FPS  |  WASD walk   Drag to look   Shift run   R reset   F12 photo", frames / (now - period));
            glfwSetWindowTitle(window, title);
            frames = 0; period = now;
        }
    }

    if (glGetError() != GL_NO_ERROR) throw std::runtime_error("OpenGL reported an error");
    fluid.Destroy();
    GLuint resources[] = {atlas, shadows, skyMaps.id, skyLightMaps.id, rainSurfaceMap, rainImpactMap};
    glDeleteTextures(int(std::size(resources)), resources);
    glDeleteTextures(int(std::size(photos)), photos);
    glDeleteBuffers(1, &buffer);
    glDeleteBuffers(1, &triangleIndices);
    glDeleteBuffers(1, &treeIndices);
    glDeleteBuffers(1, &treeAnchors);
    glDeleteVertexArrays(1, &mesh);
    glDeleteVertexArrays(1, &fullscreen);
}

int main(int argc, char** argv) {
    State state;
    bool bench = false, proceduralFire = false, captureHud = false, use4K = false;
    std::string output;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--capture" && i + 1 < argc) output = argv[++i];
        else if (arg == "--capture-frames" && i + 1 < argc) {
            const char* text = argv[++i];
            char* end = nullptr;
            long count = std::strtol(text, &end, 10);
            if (end == text || *end || count < 1 || count > 9999) {
                std::cerr << "--capture-frames expects 1..9999\n";
                return 2;
            }
            state.captureFrames = int(count);
        }
        else if (arg == "--side") { state.cam.eye = {-3.9f, 1.52f, -4.1f}; state.cam.yaw = .73f; state.cam.pitch = .035f; }
        else if (arg == "--close") { state.cam.eye = {1.75f, 1.02f, -2.85f}; state.cam.yaw = -.54f; state.cam.pitch = -.11f; }
        else if (arg == "--orbit" && i + 1 < argc) {
            const char* text = argv[++i];
            char* end = nullptr;
            float degrees = std::strtof(text, &end);
            if (end == text || *end || !std::isfinite(degrees)) {
                std::cerr << "--orbit expects an angle in degrees\n";
                return 2;
            }
            float yaw = std::fmod(degrees, 360.f) * .01745329252f;
            state.cam.eye = {-4.25f * sinf(yaw), 1.28f, -4.25f * cosf(yaw)};
            state.cam.yaw = yaw;
            state.cam.pitch = .025f;
            if (i + 1 < argc && argv[i+1][0] != '-') {
                const char* radius = argv[++i];
                float distance = std::strtof(radius, &end);
                if (end == radius || *end || !std::isfinite(distance) || distance < 2.f || distance > 100.f) {
                    std::cerr << "--orbit distance must be 2..100 metres\n";
                    return 2;
                }
                Vec3& eye = state.cam.eye;
                eye = {-distance * sinf(yaw), 0.f, -distance * cosf(yaw)};
                eye.y = groundHeight(eye.x, eye.z) + 1.46f;
                state.cam.pitch = atan2f(-eye.y, distance);
            }
        }
        else if (arg == "--benchmark") bench = true;
        else if (arg == "--4k") use4K = true;
        else if (arg == "--procedural-fire") proceduralFire = true;
        else if (arg == "--night") state.controls.dayPhase = 1.f;
        else if (arg == "--capture-ui") captureHud = true;
        else if (arg == "--fluid-time" && i + 1 < argc) {
            const char* text = argv[++i];
            char* end = nullptr;
            float seconds = std::strtof(text, &end);
            if (end == text || *end || seconds < 0.f || !std::isfinite(seconds * 120.f)) {
                std::cerr << "--fluid-time expects non-negative cache time in seconds\n";
                return 2;
            }
            state.cacheStart = seconds;
        }
        else if ((arg == "--time" || arg == "--weather" || arg == "--season" || arg == "--fire") && i + 1 < argc) {
            char* end = nullptr;
            const char* text = argv[++i];
            float value = std::strtof(text, &end);
            if (end == text || *end || !std::isfinite(value) || value < 0.f || value > 1.f) {
                std::cerr << arg << " expects a number from 0 to 1\n";
                return 2;
            }
            state.controls.Slider(arg == "--time" ? HudControls::Time :
                                  arg == "--weather" ? HudControls::Weather :
                                  arg == "--fire" ? HudControls::Fire : HudControls::Season) = value;
        } else {
            std::cerr << "CampfireMeadow [--time 0..1] [--weather 0..1] [--season 0..1] [--fire 0..1] [--capture output.png [--capture-frames N]] [--capture-ui] [--4k]"
                         " [--side | --close | --orbit degrees [metres]] [--benchmark] [--procedural-fire | --fluid-time seconds] [--night]\n";
            return 2;
        }
    }
    if (state.captureFrames > 1 && (output.empty() || bench)) {
        std::cerr << "--capture-frames needs --capture and cannot be combined with --benchmark\n";
        return 2;
    }
    glfwSetErrorCallback([](int, const char* m) { std::cerr << m << '\n'; });
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    const bool interactive = output.empty() && !bench;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    // Keep hidden captures at their requested size even on smaller desktops.
    if (!interactive) glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, interactive ? GLFW_TRUE : GLFW_FALSE);
    RenderSize initialSize{defaultWindowWidth, defaultWindowHeight};
    if (use4K) state.controls.preset = uhdPreset;
    if (!output.empty() || (bench && use4K)) initialSize = renderPresets[state.controls.preset].limit;
    GLFWwindow* w = glfwCreateWindow(initialSize.width, initialSize.height, "Campfire Meadow", nullptr, nullptr);
    if (!w) { glfwTerminate(); return 1; }
    glfwMakeContextCurrent(w);
    glfwSwapInterval(bench ? 0 : 1);
    glfwSetWindowUserPointer(w, &state);
    glfwSetKeyCallback(w, onKey);
    if (interactive) {
        fitToWorkArea(w, true);
        glfwGetWindowContentScale(w, &state.contentScale, nullptr);
        // Also catch quick clicks that start and finish between two rendered frames.
        glfwSetMouseButtonCallback(w, [](GLFWwindow* window, int button, int action, int) {
            if (button != GLFW_MOUSE_BUTTON_LEFT) return;
            auto& s = *static_cast<State*>(glfwGetWindowUserPointer(window));
            double x, y;
            glfwGetCursorPos(window, &x, &y);
            pointerInput(s, hudLayout(window, s.contentScale), x, y, action == GLFW_PRESS);
        });
        glfwSetWindowContentScaleCallback(w, [](GLFWwindow* window, float scale, float) {
            static_cast<State*>(glfwGetWindowUserPointer(window))->contentScale = scale;
            fitToWorkArea(window, false);
        });
        glfwShowWindow(w);
    }
    wchar_t exe[32768];
    GetModuleFileNameW(nullptr, exe, 32768);
    int status = 0;
    try {
        if (!LoadOpenGLFunctions()) throw std::runtime_error("OpenGL 4.3 is required");
        std::cout << glGetString(GL_RENDERER) << std::endl;
        run(w, state, fs::path(exe).parent_path(), output, bench, proceduralFire, captureHud);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        status = 1;
    }
    glfwDestroyWindow(w);
    glfwTerminate();
    return status;
}
