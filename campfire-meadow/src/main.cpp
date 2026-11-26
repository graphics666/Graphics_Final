#include "shader.h"
#include "landscape.h"
#include "fluid_sim.h"
#include "png_writer.h"
#include <GLFW/glfw3.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <array>
#include <stdexcept>
#include <algorithm>
#include <cmath>

extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

namespace fs = std::filesystem;
constexpr GLenum cubeMap = 0x8513, cubePositiveX = 0x8515, depth24 = 0x81A6;
constexpr float nearZ = .055f, farZ = 285.f, focal = 1.93f;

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
        next.x = std::clamp(next.x, -32.f, 32.f);
        next.z = std::clamp(next.z, -32.f, 32.f);
        next.y = groundHeight(next.x, next.z) + 1.46f;
        eye = next;
    }
};

struct State {
    Camera cam;
    bool paused = false, snap = false, drag = false;
    double prevX = 0, prevY = 0;
    float time = 2.7f;
};

void onKey(GLFWwindow* w, int key, int, int action, int) {
    if (action != GLFW_PRESS) return;
    State& s = *static_cast<State*>(glfwGetWindowUserPointer(w));
    if (key == GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(w, GL_TRUE);
    if (key == GLFW_KEY_R) s.cam = Camera{};
    if (key == GLFW_KEY_SPACE) s.paused = !s.paused;
    if (key == GLFW_KEY_F12) s.snap = true;
}

void input(GLFWwindow* w, State& s, float dt) {
    double x, y;
    glfwGetCursorPos(w, &x, &y);
    bool drag = glfwGetMouseButton(w, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    if (drag && s.drag) {
        s.cam.yaw += float(x - s.prevX) * .003f;
        s.cam.pitch = std::clamp(s.cam.pitch + float(s.prevY - y) * .003f, -1.44f, 1.44f);
    }
    s.prevX = x; s.prevY = y; s.drag = drag;
    s.cam.yaw += dt * 1.25f * (glfwGetKey(w, GLFW_KEY_RIGHT) - glfwGetKey(w, GLFW_KEY_LEFT));
    s.cam.pitch = std::clamp(s.cam.pitch + dt * .82f * (glfwGetKey(w, GLFW_KEY_UP) - glfwGetKey(w, GLFW_KEY_DOWN)), -1.44f, 1.44f);
    float speed = glfwGetKey(w, GLFW_KEY_LEFT_SHIFT) ? 4.5f : 2.15f;
    s.cam.walk(float(glfwGetKey(w, GLFW_KEY_W) - glfwGetKey(w, GLFW_KEY_S)),
               float(glfwGetKey(w, GLFW_KEY_D) - glfwGetKey(w, GLFW_KEY_A)), dt * speed);
    if (!s.paused) s.time += dt;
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

GLuint photo(const fs::path& file, int unit, bool srgb = true) {
    std::ifstream in(file, std::ios::binary);
    std::string magic;
    int w = 0, h = 0, max = 0;
    in >> magic >> w >> h >> max;
    in.get();
    if (magic != "P6" || w <= 0 || h <= 0 || max != 255)
        throw std::runtime_error("Invalid texture " + file.string());
    std::vector<unsigned char> bytes(size_t(w) * h * 3);
    in.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
    if (!in) throw std::runtime_error("Incomplete texture " + file.string());
    GLuint id = texture(unit, GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, srgb ? 0x8C41 : GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, bytes.data());
    sampling(GL_TEXTURE_2D, GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR, GL_REPEAT);
    glGenerateMipmap(GL_TEXTURE_2D);
    return id;
}

GLuint needles(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::array<unsigned char, 18> h{};
    in.read(reinterpret_cast<char*>(h.data()), h.size());
    int w = h[12] + h[13] * 256, height = h[14] + h[15] * 256;
    if (!in || h[2] != 2 || h[16] != 32 || w <= 0 || height <= 0)
        throw std::runtime_error("Invalid branch atlas");
    in.ignore(h[0]);
    std::vector<unsigned char> bytes(size_t(w) * height * 4);
    in.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
    if (!in) throw std::runtime_error("Incomplete branch atlas");
    GLuint id = texture(3, GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, 0x8C43, w, height, 0, 0x80E1, GL_UNSIGNED_BYTE, bytes.data());
    sampling(GL_TEXTURE_2D, GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_2D);
    return id;
}

void checkFbo() {
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("Framebuffer incomplete");
}

// 4x MSAA HDR geometry target + resolved scene/depth + 5-level Jimenez Physical Bloom Pyramid
struct Targets {
    static constexpr int kBloomMips = 5;
    static constexpr int kSamples = 4;

    GLuint msaaFbo = 0, msaaColor = 0, msaaDepth = 0;
    GLuint fbo[2]{}, color[2]{}, depth = 0;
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
            glGenFramebuffers(2, fbo);
            glGenTextures(2, color);
            glGenTextures(1, &depth);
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

    ~Targets() {
        glDeleteFramebuffers(1, &msaaFbo);
        glDeleteTextures(1, &msaaColor);
        glDeleteTextures(1, &msaaDepth);
        glDeleteFramebuffers(2, fbo);
        glDeleteTextures(2, color);
        glDeleteTextures(1, &depth);
        glDeleteFramebuffers(kBloomMips, bloomFbo);
        glDeleteTextures(kBloomMips, bloomTex);
        glDeleteFramebuffers(kBloomMips - 1, bloomUpFbo);
        glDeleteTextures(kBloomMips - 1, bloomUpTex);
    }
};

void cameraUniforms(Shader& s, const State& state, int w, int h, Vec3 moon) {
    s.Use();
    auto& c = state.cam;
    auto f = c.front(), r = c.right();
    s.SetVec3("eye", c.eye);
    s.SetVec3("frontAxis", f);
    s.SetVec3("rightAxis", r);
    s.SetVec3("upAxis", Cross(f, r));
    s.SetVec2("projection", focal * float(h) / w, focal);
    s.SetVec2("clipRange", nearZ, farZ);
    s.SetVec2("resolution", float(w), float(h));
    s.SetVec3("moonDirection", moon);
    s.SetFloat("clockTime", state.time);
}

// High-resolution 2048x2048 6-face fire shadow cubemap
GLuint shadowCube(Shader& shader, GLuint vao, int count) {
    constexpr int kShadowRes = 2048;
    GLuint id = texture(8, cubeMap), fbo;
    glGenFramebuffers(1, &fbo);
    sampling(cubeMap, GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    std::array<Vec3, 6> front{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
    std::array<Vec3, 6> ups{{{0,-1,0},{0,-1,0},{0,0,1},{0,0,-1},{0,-1,0},{0,-1,0}}};
    shader.Use();
    shader.SetVec3("eye", 0.f, 1.16f, 0.f);
    shader.SetVec2("clipRange", .09f, 24.f);
    shader.SetVec2("projection", 1.f, 1.f);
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
        glDrawArrays(GL_TRIANGLES, 0, count);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    return id;
}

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

void run(GLFWwindow* window, State& state, const fs::path& base, const std::string& output, bool bench) {
    auto shader = [&](const char* name) { return (base / "shaders" / name).string(); };
    Shader terrain, shadow, sky, fire, sparks, bloomDown, bloomUp, finish, noise, density, light;
    auto graphics = [&](Shader& s, const char* v, const char* f) {
        if (!s.LoadGraphics(shader(v), shader(f))) throw std::runtime_error(f);
    };
    graphics(terrain,   "land.vert",   "land.frag");
    graphics(shadow,    "land.vert",   "depth.frag");
    graphics(sky,       "sky.vert",    "sky.frag");
    graphics(fire,      "screen.vert", "fire.frag");
    graphics(sparks,    "sparks.vert", "sparks.frag");
    graphics(bloomDown, "screen.vert", "bloom_down.frag");
    graphics(bloomUp,   "screen.vert", "bloom_up.frag");
    graphics(finish,    "screen.vert", "finish.frag");

    if (!noise.LoadCompute(shader("noise.comp")) ||
        !density.LoadCompute(shader("density.comp")) ||
        !light.LoadCompute(shader("light.comp")))
        throw std::runtime_error("Could not load cloud shaders");

    // 3D MacCormack Eulerian Fluid Solver calibrated specifically for our outdoor wood campfire
    FluidSim fluid;
    fluid.boxMin = {-2.2f, 0.0f, -2.2f};
    fluid.boxMax = { 2.2f, 6.4f,  2.2f};
    if (!fluid.Init((base / "shaders").string()))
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
    fluidParams.emberCount = 230;
    float fluidTime = 0.f;
    fluid.Warmup(fluidParams, output.empty() ? 105 : 175, fluidTime);

    Vec3 moon = Normalize({.38f, .375f, 1.f});
    GLuint atlas = volume(noise, 0, GL_RG16F, 96, 96, 96, true);
    density.Use();
    density.SetVec3("boxMin", -29.f, -4.f, -8.f);
    density.SetVec3("boxSize", 58.f, 25.f, 62.f);
    density.SetFloat("weatherTime", 7.f);
    bindTexture(0, GL_TEXTURE_3D, atlas);
    GLuint field = volume(density, 1, GL_R16F, 352, 128, 304);
    Vec3 cloudLight = Normalize({1.62f * moon.x + .50f * moon.z, 1.44f * moon.y - .05f * moon.z, moon.z});
    light.Use();
    light.SetVec3("boxSize", 58.f, 25.f, 62.f);
    light.SetVec3("lightDir", cloudLight);
    bindTexture(1, GL_TEXTURE_3D, field);
    GLuint optical = volume(light, 2, GL_RG16F, 176, 64, 152);

    GLuint texFloor    = photo(base / "assets/floor.ppm", 5);
    GLuint texBark     = photo(base / "assets/bark.ppm", 6);
    GLuint texAlpine   = photo(base / "assets/alpine.ppm", 7);
    GLuint texBranch   = needles(base / "assets/fir-branch.tga");
    GLuint texPitDiff  = photo(base / "assets/firepit-diff.ppm", 4);
    GLuint texPitNorm  = photo(base / "assets/firepit-nor_gl.ppm", 11, false);
    GLuint texCliff    = photo(base / "assets/cliff.ppm", 12);
    GLuint texCliffNrm = photo(base / "assets/cliff-normal.ppm", 13, false);
    GLuint texFloorNrm = photo(base / "assets/floor-normal.ppm", 14, false);
    GLuint photos[] = {texFloor, texBark, texAlpine, texBranch, texPitDiff, texPitNorm, texCliff, texCliffNrm, texFloorNrm};

    GLuint mesh, buffer, fullscreen;
    glGenVertexArrays(1, &mesh);
    glGenVertexArrays(1, &fullscreen);
    glGenBuffers(1, &buffer);
    glBindVertexArray(mesh);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    size_t shadowCount = 0;
    int total = 0;
    {
        auto vertices = makeLandscape(shadowCount);
        static_assert(sizeof(Vertex) == 10 * sizeof(float));
        std::ifstream model(base / "assets/firepit.mesh", std::ios::binary | std::ios::ate);
        auto size = model.tellg();
        if (size <= 0 || size % sizeof(Vertex) != 0) throw std::runtime_error("Invalid firepit mesh");
        std::vector<Vertex> stones(size_t(size) / sizeof(Vertex));
        model.seekg(0);
        model.read(reinterpret_cast<char*>(stones.data()), size);
        if (!model) throw std::runtime_error("Incomplete firepit mesh");
        // Seat stones firmly into the dirt hearth collar so no underside gap leaks light
        for (auto& stone : stones) stone.position.y -= .155f;
        vertices.insert(vertices.begin() + shadowCount, stones.begin(), stones.end());
        shadowCount += stones.size();
        total = int(vertices.size());
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(vertices.size() * sizeof(Vertex)), vertices.data(), GL_STATIC_DRAW);
    }
    int widths[] = {3, 3, 2, 2};
    size_t offsets[] = {offsetof(Vertex, position), offsetof(Vertex, normal), offsetof(Vertex, u), offsetof(Vertex, material)};
    for (int i = 0; i < 4; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, widths[i], GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsets[i]));
    }
    GLuint shadows = shadowCube(shadow, mesh, int(shadowCount));
    glEnable(GL_MULTISAMPLE);

    Targets targets;
    double prev = glfwGetTime(), period = prev, benchmarkStart = 0;
    int frames = 0, frame = 0;

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        double now = glfwGetTime();
        float dt = std::min(float(now - prev), .08f);
        prev = now;
        int w, h;
        glfwGetFramebufferSize(window, &w, &h);
        if (!w || !h) { glfwWaitEventsTimeout(.1); continue; }
        if (output.empty()) input(window, state, dt);
        if (!state.paused && output.empty()) {
            float simDt = std::min(dt, 1.f / 42.f);
            fluidTime += simDt;
            fluid.Step(fluidParams, simDt, fluidTime);
            fluid.UpdateLightGrid(fluidParams);
        }

        targets.resize(w, h);
        glViewport(0, 0, w, h);

        // 1. 4x MSAA Geometry Pass (terrain, lush meadow grass, alpine spruce forest, hearth & rocks)
        glBindFramebuffer(GL_FRAMEBUFFER, targets.msaaFbo);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glBindVertexArray(mesh);
        bindTexture(0,  GL_TEXTURE_3D, atlas);
        bindTexture(3,  GL_TEXTURE_2D, texBranch);
        bindTexture(4,  GL_TEXTURE_2D, texPitDiff);
        bindTexture(5,  GL_TEXTURE_2D, texFloor);
        bindTexture(6,  GL_TEXTURE_2D, texBark);
        bindTexture(7,  GL_TEXTURE_2D, texAlpine);
        bindTexture(8,  cubeMap,       shadows);
        bindTexture(11, GL_TEXTURE_2D, texPitNorm);
        bindTexture(12, GL_TEXTURE_2D, texCliff);
        bindTexture(13, GL_TEXTURE_2D, texCliffNrm);
        bindTexture(14, GL_TEXTURE_2D, texFloorNrm);
        cameraUniforms(terrain, state, w, h, moon);
        glDrawArrays(GL_TRIANGLES, 0, total);

        // 2. Moonlit Starry Sky & Volumetric Clouds Pass (into MSAA FBO at far plane)
        glBindVertexArray(fullscreen);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_FALSE);
        bindTexture(0, GL_TEXTURE_3D, atlas);
        bindTexture(1, GL_TEXTURE_3D, field);
        bindTexture(2, GL_TEXTURE_3D, optical);
        cameraUniforms(sky, state, w, h, moon);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDepthMask(GL_TRUE);

        // 3. Resolve 4x MSAA Color & Depth into fbo[0]
        glBindFramebuffer(GL_READ_FRAMEBUFFER, targets.msaaFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targets.fbo[0]);
        glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);

        // 4. Volumetric Fire, 3D Fluid Woodsmoke & Shadowed Firelight Air Scatter Pass
        glDisable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, targets.fbo[1]);
        bindTexture(0,  GL_TEXTURE_3D, atlas);
        bindTexture(1,  GL_TEXTURE_3D, fluid.GetFieldTex());
        bindTexture(2,  GL_TEXTURE_3D, fluid.GetLightTex());
        bindTexture(5,  GL_TEXTURE_3D, fluid.noise3D);
        bindTexture(6,  GL_TEXTURE_3D, fluid.detail3D);
        bindTexture(7,  GL_TEXTURE_3D, fluid.curl3D);
        bindTexture(8,  cubeMap,       shadows);
        bindTexture(9,  GL_TEXTURE_2D, targets.color[0]);
        bindTexture(10, GL_TEXTURE_2D, targets.depth);
        cameraUniforms(fire, state, w, h, moon);
        fire.SetVec3("fluidMin", fluid.boxMin);
        fire.SetVec3("fluidMax", fluid.boxMax);
        fire.SetFloat("fluidTime", fluidTime);
        fire.SetFloat("fluidSmokeWeight", fluidParams.smokeDensity);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        // 5. Velocity-Aligned Motion-Blurred GPU Embers Pass
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_ONE, GL_ONE);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, fluid.emberSSBO);
        bindTexture(10, GL_TEXTURE_2D, targets.depth);
        cameraUniforms(sparks, state, w, h, moon);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, fluidParams.emberCount);
        glDisable(GL_BLEND);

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

        // 7. Final AgX Cinema Tone Mapping + Micro-Sharpening + Film Dither Composite
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, w, h);
        bindTexture(9,  GL_TEXTURE_2D, targets.color[1]);
        bindTexture(10, GL_TEXTURE_2D, targets.bloomUpTex[0]);
        finish.Use();
        finish.SetVec2("resolution", float(w), float(h));
        glDrawArrays(GL_TRIANGLES, 0, 3);

        if (!output.empty() || state.snap) {
            std::string filename = output.empty() ? "campfire-" + std::to_string(GetTickCount64()) + ".png" : output;
            if (!capture(filename, w, h)) throw std::runtime_error("Cannot save " + filename);
            std::cout << "Saved " << filename << " at " << state.cam.eye.x << ", " << state.cam.eye.z << std::endl;
            state.snap = false;
            if (!output.empty()) break;
        }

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
    GLuint resources[] = {atlas, field, optical, shadows};
    glDeleteTextures(4, resources);
    glDeleteTextures(int(std::size(photos)), photos);
    glDeleteBuffers(1, &buffer);
    glDeleteVertexArrays(1, &mesh);
    glDeleteVertexArrays(1, &fullscreen);
}

int main(int argc, char** argv) {
    State state;
    bool bench = false;
    std::string output;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--capture" && i + 1 < argc) output = argv[++i];
        else if (arg == "--side") { state.cam.eye = {-3.9f, 1.52f, -4.1f}; state.cam.yaw = .73f; state.cam.pitch = .035f; }
        else if (arg == "--benchmark") bench = true;
        else { std::cerr << "CampfireMeadow [--capture output.png] [--side] [--benchmark]\n"; return 2; }
    }
    glfwSetErrorCallback([](int, const char* m) { std::cerr << m << '\n'; });
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    if (!output.empty() || bench) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* w = glfwCreateWindow(output.empty() ? 1600 : 2560, output.empty() ? 900 : 1440, "Campfire Meadow", nullptr, nullptr);
    if (!w) { glfwTerminate(); return 1; }
    glfwMakeContextCurrent(w);
    glfwSwapInterval(bench ? 0 : 1);
    glfwSetWindowUserPointer(w, &state);
    glfwSetKeyCallback(w, onKey);
    wchar_t exe[32768];
    GetModuleFileNameW(nullptr, exe, 32768);
    int status = 0;
    try {
        if (!LoadOpenGLFunctions()) throw std::runtime_error("OpenGL 4.3 is required");
        std::cout << glGetString(GL_RENDERER) << std::endl;
        run(w, state, fs::path(exe).parent_path(), output, bench);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        status = 1;
    }
    glfwDestroyWindow(w);
    glfwTerminate();
    return status;
}
