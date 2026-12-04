#pragma once

#include "shader.h"

struct WeatherHudLayout {
    static constexpr float width = 300.f, height = 159.f;
    static constexpr float trackLeft = 20.f, trackRight = 280.f;
    static constexpr float trackY[2] = {47.f, 121.f};

    float x, y, scale;
    static WeatherHudLayout ForWindow(int width, int height);
    int SliderAt(double cursorX, double cursorY) const;
    float ValueAt(double cursorX) const;
};

class WeatherHud {
public:
    ~WeatherHud();
    void Init(const std::string& vertexPath, const std::string& fragmentPath);
    void Draw(int windowWidth, int windowHeight, int framebufferWidth, int framebufferHeight,
              float timeOfDay, float weather, int focus) const;

private:
    Shader shader;
    GLuint labels = 0;
};
