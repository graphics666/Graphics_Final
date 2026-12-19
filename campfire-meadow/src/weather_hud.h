#pragma once

#include "shader.h"
#include "render_resolution.h"

struct HudControls {
    enum { None = -1, Time, Weather, Season, Fire, Resolution };
    float dayPhase = 0.f, weather = 0.f, season = 1.f / 3.f;
    float fireSize = .5f;
    // The middle detent keeps the original hearth. Limit the upper half
    // to a bonfire the existing pile can plausibly sustain.
    static constexpr float maxPower = 1.4f;
    float FirePower() const {
        return fireSize <= .5f ? 2.f * fireSize : 1.f + (2.f * fireSize - 1.f) * (maxPower - 1.f);
    }
    static float FirePosition(float power) {
        return power <= 1.f ? .5f * power : .5f + .5f * (power - 1.f) / (maxPower - 1.f);
    }
    float& Slider(int control) {
        return control == Time ? dayPhase : control == Weather ? weather : control == Season ? season : fireSize;
    }
    float SnowFraction() const {
        float t = std::clamp((season - .75f) / .19f, 0.f, 1.f);
        return t * t * (3.f - 2.f * t);
    }
    int focus = None;
    int preset = 1; // 2K
    int hoveredPreset = -1;
};

struct WeatherHudLayout {
    static constexpr float width = 300.f, height = 386.f;
    static constexpr float trackLeft = 20.f, trackRight = 280.f;
    static constexpr float trackY[] = {47.f, 121.f, 195.f, 269.f};
    static constexpr int buttonX = 16, buttonY = 341, buttonStride = 67, buttonHeight = 30;

    int windowWidth, windowHeight;
    float x, y, scale;
    static WeatherHudLayout ForWindow(int width, int height, float contentScale);
    int ControlAt(double cursorX, double cursorY) const;
    int PresetAt(double cursorX, double cursorY) const;
    float ValueAt(double cursorX) const;
};

class WeatherHud {
public:
    ~WeatherHud();
    void Init(const std::string& vertexPath, const std::string& fragmentPath);
    void Draw(const WeatherHudLayout& layout, RenderSize display, RenderSize scene, const HudControls& controls,
              float fireActivity, float fireTarget);

private:
    enum class FireStatus { Normal, Off, Damped, Drenched };
    void UpdateLabels(float scale, RenderSize scene, int precipitation, FireStatus status);
    FireStatus labelFireStatus = FireStatus::Normal;
    Shader shader;
    GLuint labels = 0;
    float labelScale = 0.f;
    RenderSize labelSize;
    int labelPrecipitation = -1;
};
