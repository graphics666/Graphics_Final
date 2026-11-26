#include "shader.h"
#include <fstream>
#include <sstream>
#include <cstdio>
#include <vector>

static std::string ReadTextFile(const std::string& path) {
    std::ifstream f(path, std::ios::in | std::ios::binary);
    if (!f) {
        std::fprintf(stderr, "[Shader] Cannot open file: %s\n", path.c_str());
        return {};
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static GLuint CompileStage(GLenum type, const std::string& src, const std::string& label) {
    GLuint s = glCreateShader(type);
    const char* cstr = src.c_str();
    glShaderSource(s, 1, &cstr, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(len + 1, 0);
        glGetShaderInfoLog(s, len, nullptr, log.data());
        std::fprintf(stderr, "[Shader] Compile error in %s:\n%s\n", label.c_str(), log.data());
        glDeleteShader(s);
        return 0;
    }
    return s;
}

bool Shader::LoadGraphics(const std::string& vertPath, const std::string& fragPath) {
    std::string vsSrc = ReadTextFile(vertPath);
    std::string fsSrc = ReadTextFile(fragPath);
    if (vsSrc.empty() || fsSrc.empty()) return false;

    GLuint vs = CompileStage(GL_VERTEX_SHADER, vsSrc, vertPath);
    GLuint fs = CompileStage(GL_FRAGMENT_SHADER, fsSrc, fragPath);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(len + 1, 0);
        glGetProgramInfoLog(prog, len, nullptr, log.data());
        std::fprintf(stderr, "[Shader] Link error (%s + %s):\n%s\n", vertPath.c_str(), fragPath.c_str(), log.data());
        glDeleteProgram(prog);
        return false;
    }

    Destroy();
    id = prog;
    return true;
}

bool Shader::LoadCompute(const std::string& compPath) {
    std::string csSrc = ReadTextFile(compPath);
    if (csSrc.empty()) return false;

    GLuint cs = CompileStage(GL_COMPUTE_SHADER, csSrc, compPath);
    if (!cs) return false;

    GLuint prog = glCreateProgram();
    glAttachShader(prog, cs);
    glLinkProgram(prog);
    glDeleteShader(cs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(len + 1, 0);
        glGetProgramInfoLog(prog, len, nullptr, log.data());
        std::fprintf(stderr, "[Shader] Compute link error (%s):\n%s\n", compPath.c_str(), log.data());
        glDeleteProgram(prog);
        return false;
    }

    Destroy();
    id = prog;
    return true;
}

void Shader::Destroy() {
    if (id) {
        glDeleteProgram(id);
        id = 0;
    }
}

void Shader::SetInt(const char* name, int v) const {
    GLint loc = glGetUniformLocation(id, name);
    if (loc >= 0) glUniform1i(loc, v);
}
void Shader::SetFloat(const char* name, float v) const {
    GLint loc = glGetUniformLocation(id, name);
    if (loc >= 0) glUniform1f(loc, v);
}
void Shader::SetVec2(const char* name, float x, float y) const {
    GLint loc = glGetUniformLocation(id, name);
    if (loc >= 0) glUniform2f(loc, x, y);
}
void Shader::SetVec3(const char* name, float x, float y, float z) const {
    GLint loc = glGetUniformLocation(id, name);
    if (loc >= 0) glUniform3f(loc, x, y, z);
}
void Shader::SetIVec3(const char* name, int x, int y, int z) const {
    GLint loc = glGetUniformLocation(id, name);
    if (loc >= 0) glUniform3i(loc, x, y, z);
}
void Shader::SetMat4(const char* name, const Mat4& m) const {
    GLint loc = glGetUniformLocation(id, name);
    if (loc >= 0) glUniformMatrix4fv(loc, 1, GL_FALSE, m.m);
}
