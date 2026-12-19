#include "weather_hud.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

WeatherHudLayout WeatherHudLayout::ForWindow(int windowWidth, int windowHeight, float contentScale) {
    float scale = std::min({contentScale, float(windowWidth) / (width + 32.f),
                            float(windowHeight) / (height + 32.f)});
    return {windowWidth, windowHeight, float(windowWidth) - (width + 18.f) * scale, 18.f * scale, scale};
}

int WeatherHudLayout::ControlAt(double cursorX, double cursorY) const {
    if (cursorX < x || cursorX >= x + width * scale ||
        cursorY < y || cursorY >= y + height * scale) return HudControls::None;
    const double localY = (cursorY - y) / scale;
    if (localY >= buttonY - 34) return HudControls::Resolution;
    for (int i = HudControls::Time; i < HudControls::Fire; ++i)
        if (localY < trackY[i] + 32.5f) return i;
    return HudControls::Fire;
}

int WeatherHudLayout::PresetAt(double cursorX, double cursorY) const {
    if (scale <= 0.f) return -1;
    const double u = (cursorX - x) / scale - buttonX;
    const double v = (cursorY - y) / scale - buttonY;
    if (u < 0 || u >= buttonStride * renderPresets.size() || v < 0 || v >= buttonHeight) return -1;
    int index = int(u / buttonStride);
    double local = u - index * buttonStride;
    return local >= 2 && local < buttonStride - 2 ? index : -1;
}

float WeatherHudLayout::ValueAt(double cursorX) const {
    float local = float((cursorX - x) / scale);
    return std::clamp((local - trackLeft) / (trackRight - trackLeft), 0.f, 1.f);
}

WeatherHud::~WeatherHud() {
    if (labels) glDeleteTextures(1, &labels);
}

void WeatherHud::Init(const std::string& vertexPath, const std::string& fragmentPath) {
    if (!shader.LoadGraphics(vertexPath, fragmentPath))
        throw std::runtime_error("Could not load the weather controls");

    glGenTextures(1, &labels);
    glBindTexture(GL_TEXTURE_2D, labels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

void WeatherHud::UpdateLabels(float scale, RenderSize scene, int precipitation, FireStatus status) {
    if (labelScale == scale && labelSize.width == scene.width && labelSize.height == scene.height &&
        labelPrecipitation == precipitation && labelFireStatus == status) return;
    auto px = [scale](int units) { return int(std::lround(units * scale)); };
    const int width = px(int(WeatherHudLayout::width)), height = px(int(WeatherHudLayout::height));
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* pixels = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0) : nullptr;
    if (!bitmap) {
        if (dc) DeleteDC(dc);
        throw std::runtime_error("Cannot draw weather control labels");
    }
    auto previous = SelectObject(dc, bitmap);
    PatBlt(dc, 0, 0, width, height, BLACKNESS);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    auto draw = [&](const wchar_t* text, int left, int top, int right, UINT align) {
        RECT rect{px(left), px(top), px(right), px(top + 23)};
        DrawTextW(dc, text, -1, &rect, align | DT_SINGLELINE | DT_NOPREFIX);
    };
    HFONT heading = CreateFontW(-px(16), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                               DEFAULT_PITCH, L"Microsoft YaHei UI");
    HFONT small = CreateFontW(-px(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                             DEFAULT_PITCH, L"Microsoft YaHei UI");
    auto oldFont = SelectObject(dc, heading);
    draw(L"时间", 18, 12, 282, DT_LEFT);
    draw(L"天气", 18, 86, 282, DT_LEFT);
    draw(L"季节", 18, 160, 282, DT_LEFT);
    draw(L"火焰大小", 18, 234, 282, DT_LEFT);
    draw(L"渲染分辨率", 18, 313, 282, DT_LEFT);
    SelectObject(dc, small);
    for (int row = 0; row < 2; ++row) {
        const wchar_t* left  = row == 0 ? L"白天" : L"晴朗";
        const wchar_t* mid   = row == 0 ? L"夕阳" : L"阴天";
        const wchar_t* right = row == 0 ? L"夜晚" : precipitation == 0 ? L"雨天" : precipitation == 1 ? L"雨夹雪" : L"雪天";
        int y = 58 + row * 74;
        draw(left, 18, y, 282, DT_LEFT);
        draw(mid, 18, y, 282, DT_CENTER);
        draw(right, 18, y, 282, DT_RIGHT);
    }
    draw(L"春", 18, 206, 282, DT_LEFT);
    draw(L"夏", 87, 206, 127, DT_CENTER);
    draw(L"秋", 173, 206, 213, DT_CENTER);
    draw(L"冬", 18, 206, 282, DT_RIGHT);
    const wchar_t* fireNote = L"亮条表示实际火势";
    if (status == FireStatus::Off) fireNote = L"手动关闭";
    if (status == FireStatus::Drenched) fireNote = L"雨停后自动复燃";
    if (status == FireStatus::Damped)
        fireNote = precipitation == 2 ? L"降雪减弱火势" : L"降水减弱火势";
    draw(fireNote, 98, 237, 282, DT_RIGHT);
    draw(L"熄灭", 18, 280, 282, DT_LEFT);
    draw(L"默认", 18, 280, 282, DT_CENTER);
    draw(L"旺火", 18, 280, 282, DT_RIGHT);
    std::wstring sizeText = std::to_wstring(scene.width) + L" × " + std::to_wstring(scene.height);
    draw(sizeText.c_str(), 120, 316, 282, DT_RIGHT);
    for (int i = 0; i < int(renderPresets.size()); ++i) {
        int left = WeatherHudLayout::buttonX + i * WeatherHudLayout::buttonStride;
        RECT bounds{px(left), px(WeatherHudLayout::buttonY), px(left + WeatherHudLayout::buttonStride),
                    px(WeatherHudLayout::buttonY + WeatherHudLayout::buttonHeight)};
        DrawTextW(dc, renderPresets[i].label, -1, &bounds, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(dc, oldFont);
    GdiFlush();
    std::vector<std::uint8_t> mask(width * height);
    const auto* bgra = static_cast<const std::uint32_t*>(pixels);
    for (size_t i = 0; i < mask.size(); ++i) mask[i] = std::uint8_t(bgra[i] & 0xff);
    SelectObject(dc, previous);
    DeleteObject(heading);
    DeleteObject(small);
    DeleteObject(bitmap);
    DeleteDC(dc);

    // At fractional DPI the single-channel bitmap can have unaligned rows.
    GLint alignment;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    constexpr GLenum r8 = 0x8229;
    glTexImage2D(GL_TEXTURE_2D, 0, r8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, mask.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
    labelScale = scale;
    labelSize = scene;
    labelPrecipitation = precipitation;
    labelFireStatus = status;
}

void WeatherHud::Draw(const WeatherHudLayout& layout, RenderSize display, RenderSize scene, const HudControls& controls,
                      float fireActivity, float fireTarget) {
    shader.Use();
    shader.SetVec2("resolution", float(display.width), float(display.height));
    shader.SetVec2("windowSize", float(layout.windowWidth), float(layout.windowHeight));
    shader.SetVec2("panelOrigin", layout.x, layout.y);
    shader.SetVec2("panelSize", layout.width, layout.height);
    shader.SetVec2("buttonOrigin", float(layout.buttonX), float(layout.buttonY));
    shader.SetVec2("buttonSize", float(layout.buttonStride), float(layout.buttonHeight));
    shader.SetFloat("panelScale", layout.scale);
    shader.SetVec3("values", controls.dayPhase, controls.weather, controls.season);
    shader.SetVec2("fire", controls.fireSize, HudControls::FirePosition(fireActivity));
    shader.SetInt("focus", controls.focus);
    shader.SetInt("preset", controls.preset);
    shader.SetInt("hoveredPreset", controls.hoveredPreset);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, labels);
    float snow = controls.SnowFraction();
    FireStatus status = FireStatus::Normal;
    if (controls.fireSize == 0.f) status = FireStatus::Off;
    else if (fireTarget == 0.f) status = FireStatus::Drenched;
    else if (fireTarget < controls.FirePower()) status = FireStatus::Damped;
    UpdateLabels(std::max(1.f, layout.scale), scene, snow < .05f ? 0 : snow < .95f ? 1 : 2, status);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_BLEND);
}
