#pragma once
#include "gl_loader.h"
#include "math_utils.h"
#include <string>

class Shader {
public:
    GLuint id = 0;

    Shader() = default;
    ~Shader() { Destroy(); }
    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    Shader(Shader&& o) noexcept : id(o.id) { o.id = 0; }
    Shader& operator=(Shader&& o) noexcept {
        if (this != &o) { Destroy(); id = o.id; o.id = 0; }
        return *this;
    }

    bool LoadGraphics(const std::string& vertPath, const std::string& fragPath);
    bool LoadCompute(const std::string& compPath);
    void Destroy();

    void Use() const { glUseProgram(id); }
    void SetInt(const char* name, int v) const;
    void SetFloat(const char* name, float v) const;
    void SetVec2(const char* name, float x, float y) const;
    void SetVec3(const char* name, float x, float y, float z) const;
    void SetVec3(const char* name, const Vec3& v) const { SetVec3(name, v.x, v.y, v.z); }
    void SetIVec3(const char* name, int x, int y, int z) const;
    void SetMat4(const char* name, const Mat4& m) const;
};
