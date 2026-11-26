#include "gl_loader.h"
#include "png_writer.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct Vec3 {
    float x, y, z;
    Vec3 operator+(const Vec3& v) const { return {x + v.x, y + v.y, z + v.z}; }
    Vec3 operator-(const Vec3& v) const { return {x - v.x, y - v.y, z - v.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
};

static Vec3 Normalize(Vec3 v) {
    const float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return l > 1e-5f ? v * (1.0f / l) : Vec3{0.0f, 1.0f, 0.0f};
}

static Vec3 Cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

static float Dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

struct Camera {
    Vec3 target{0.0f, 2.8f, 0.0f};
    float yaw = 0.0f;
    float pitch = 0.03f;
    float distance = 9.4f;
    float fov = 48.0f;

    Vec3 Position() const {
        const float cp = std::cos(pitch);
        return {target.x + distance * cp * std::sin(yaw),
                target.y + distance * std::sin(pitch),
                target.z + distance * cp * std::cos(yaw)};
    }

    void Basis(Vec3& right, Vec3& up, Vec3& forward) const {
        const Vec3 position = Position();
        forward = Normalize(target - position);
        right = Normalize(Cross(forward, {0.0f, 1.0f, 0.0f}));
        up = Cross(right, forward);
    }
};

static bool ReadText(const fs::path& path, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    std::ostringstream stream;
    stream << file.rdbuf();
    out = stream.str();
    return true;
}

static fs::path ShaderPath(const char* name) {
    const fs::path candidates[] = {
        fs::path("shaders") / name,
        fs::path("../shaders") / name,
        fs::path("../../shaders") / name,
    };
    for (const auto& candidate : candidates) {
        if (fs::exists(candidate)) return candidate;
    }
    return candidates[0];
}

static GLuint BuildProgram() {
    std::string vertexSource;
    std::string fragmentSource;
    if (!ReadText(ShaderPath("fullscreen.vert"), vertexSource) ||
        !ReadText(ShaderPath("cloud.frag"), fragmentSource)) {
        std::fprintf(stderr, "Could not read shader files\n");
        return 0;
    }

    auto compile = [](GLenum type, const std::string& source) -> GLuint {
        const GLuint shader = glCreateShader(type);
        const char* text = source.c_str();
        glShaderSource(shader, 1, &text, nullptr);
        glCompileShader(shader);
        GLint ok = GL_FALSE;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            GLint length = 0;
            glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
            std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
            glGetShaderInfoLog(shader, length, nullptr, log.data());
            std::fprintf(stderr, "Shader compile error:\n%s\n", log.c_str());
            glDeleteShader(shader);
            return 0;
        }
        return shader;
    };

    const GLuint vertex = compile(GL_VERTEX_SHADER, vertexSource);
    const GLuint fragment = compile(GL_FRAGMENT_SHADER, fragmentSource);
    if (!vertex || !fragment) return 0;

    const GLuint program = glCreateProgram();
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);

    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        GLint length = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
        glGetProgramInfoLog(program, length, nullptr, log.data());
        std::fprintf(stderr, "Program link error:\n%s\n", log.c_str());
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

static bool SaveScreenshot(int width, int height, const std::string& outputPath) {
    std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());

    std::vector<unsigned char> flipped(pixels.size());
    const size_t rowSize = static_cast<size_t>(width) * 3;
    for (int y = 0; y < height; ++y) {
        std::copy_n(pixels.data() + static_cast<size_t>(height - 1 - y) * rowSize,
                    rowSize,
                    flipped.data() + static_cast<size_t>(y) * rowSize);
    }
    fs::create_directories(fs::path(outputPath).parent_path());
    return WritePNG(outputPath, width, height, flipped.data());
}

struct AppState {
    Camera camera;
    bool dragging = false;
    double lastX = 0.0;
    double lastY = 0.0;
    float coverage = 0.52f;
    float density = 0.58f;
    int steps = 112;
};

int main(int argc, char** argv) {
    bool screenshotMode = false;
    int warmupFrames = 120;
    std::string screenshotPath = "screenshots/cloud_lighting.png";
    for (int i = 1; i + 2 < argc; ++i) {
        if (std::string(argv[i]) == "--screenshot") {
            screenshotMode = true;
            warmupFrames = std::max(1, std::atoi(argv[i + 1]));
            screenshotPath = argv[i + 2];
            break;
        }
    }

    if (!glfwInit()) {
        std::fprintf(stderr, "Failed to initialize GLFW\n");
        return 1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    if (screenshotMode) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);

    GLFWwindow* window = glfwCreateWindow(1280, 720, "Volumetric Cloud Lighting - OpenGL", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(screenshotMode ? 0 : 1);
    if (!LoadOpenGLFunctions()) {
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    AppState state;
    glfwSetWindowUserPointer(window, &state);
    glfwSetMouseButtonCallback(window, [](GLFWwindow* w, int button, int action, int) {
        auto* app = static_cast<AppState*>(glfwGetWindowUserPointer(w));
        if (button == GLFW_MOUSE_BUTTON_LEFT) {
            app->dragging = action == GLFW_PRESS;
            glfwGetCursorPos(w, &app->lastX, &app->lastY);
        }
    });
    glfwSetCursorPosCallback(window, [](GLFWwindow* w, double x, double y) {
        auto* app = static_cast<AppState*>(glfwGetWindowUserPointer(w));
        if (!app->dragging) return;
        app->camera.yaw -= static_cast<float>(x - app->lastX) * 0.005f;
        app->camera.pitch = std::clamp(app->camera.pitch + static_cast<float>(y - app->lastY) * 0.004f, -0.35f, 0.6f);
        app->lastX = x;
        app->lastY = y;
    });
    glfwSetScrollCallback(window, [](GLFWwindow* w, double, double y) {
        auto* app = static_cast<AppState*>(glfwGetWindowUserPointer(w));
        app->camera.distance = std::clamp(app->camera.distance * std::pow(0.9f, static_cast<float>(y)), 5.0f, 18.0f);
    });

    const GLuint program = BuildProgram();
    if (!program) {
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);

    const GLint uResolution = glGetUniformLocation(program, "u_Resolution");
    const GLint uTime = glGetUniformLocation(program, "u_Time");
    const GLint uCameraPosition = glGetUniformLocation(program, "u_CameraPosition");
    const GLint uCameraRight = glGetUniformLocation(program, "u_CameraRight");
    const GLint uCameraUp = glGetUniformLocation(program, "u_CameraUp");
    const GLint uCameraForward = glGetUniformLocation(program, "u_CameraForward");
    const GLint uTanHalfFov = glGetUniformLocation(program, "u_TanHalfFov");
    const GLint uCoverage = glGetUniformLocation(program, "u_Coverage");
    const GLint uDensity = glGetUniformLocation(program, "u_Density");
    const GLint uSteps = glGetUniformLocation(program, "u_Steps");

    const auto start = std::chrono::steady_clock::now();
    int frame = 0;
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) glfwSetWindowShouldClose(window, GLFW_TRUE);
        if (glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS) state.coverage = std::min(0.72f, state.coverage + 0.004f);
        if (glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS) state.coverage = std::max(0.32f, state.coverage - 0.004f);
        if (glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS) state.density = std::min(1.8f, state.density + 0.01f);
        if (glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS) state.density = std::max(0.35f, state.density - 0.01f);

        int width = 1, height = 1;
        glfwGetFramebufferSize(window, &width, &height);
        Vec3 right{}, up{}, forward{};
        state.camera.Basis(right, up, forward);
        const float seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();

        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(program);
        glUniform2f(uResolution, static_cast<float>(width), static_cast<float>(height));
        glUniform1f(uTime, seconds);
        glUniform3f(uCameraPosition, state.camera.Position().x, state.camera.Position().y, state.camera.Position().z);
        glUniform3f(uCameraRight, right.x, right.y, right.z);
        glUniform3f(uCameraUp, up.x, up.y, up.z);
        glUniform3f(uCameraForward, forward.x, forward.y, forward.z);
        glUniform1f(uTanHalfFov, std::tan(state.camera.fov * 0.5f * 3.14159265f / 180.0f));
        glUniform1f(uCoverage, state.coverage);
        glUniform1f(uDensity, state.density);
        glUniform1i(uSteps, state.steps);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glfwSwapBuffers(window);

        ++frame;
        if (screenshotMode && frame >= warmupFrames) {
            if (SaveScreenshot(width, height, screenshotPath)) {
                std::printf("Saved screenshot to %s\n", screenshotPath.c_str());
            }
            break;
        }
    }

    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(program);
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
