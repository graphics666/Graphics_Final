#include "gl_loader.h"
#include <GLFW/glfw3.h>
#include <cstdio>

PFNGLACTIVETEXTUREPROC glActiveTexture = nullptr;
PFNGLTEXIMAGE3DPROC glTexImage3D = nullptr;
PFNGLTEXSUBIMAGE3DPROC glTexSubImage3D = nullptr;
PFNGLTEXSTORAGE3DPROC glTexStorage3D = nullptr;
PFNGLCLEARTEXIMAGEPROC glClearTexImage = nullptr;
PFNGLGENERATEMIPMAPPROC glGenerateMipmap = nullptr;

PFNGLCREATESHADERPROC glCreateShader = nullptr;
PFNGLSHADERSOURCEPROC glShaderSource = nullptr;
PFNGLCOMPILESHADERPROC glCompileShader = nullptr;
PFNGLGETSHADERIVPROC glGetShaderiv = nullptr;
PFNGLGETSHADERINFOLOGPROC glGetShaderInfoLog = nullptr;
PFNGLDELETESHADERPROC glDeleteShader = nullptr;

PFNGLCREATEPROGRAMPROC glCreateProgram = nullptr;
PFNGLATTACHSHADERPROC glAttachShader = nullptr;
PFNGLLINKPROGRAMPROC glLinkProgram = nullptr;
PFNGLGETPROGRAMIVPROC glGetProgramiv = nullptr;
PFNGLGETPROGRAMINFOLOGPROC glGetProgramInfoLog = nullptr;
PFNGLUSEPROGRAMPROC glUseProgram = nullptr;
PFNGLDELETEPROGRAMPROC glDeleteProgram = nullptr;

PFNGLGETUNIFORMLOCATIONPROC glGetUniformLocation = nullptr;
PFNGLUNIFORM1IPROC glUniform1i = nullptr;
PFNGLUNIFORM1FPROC glUniform1f = nullptr;
PFNGLUNIFORM2FPROC glUniform2f = nullptr;
PFNGLUNIFORM3FPROC glUniform3f = nullptr;
PFNGLUNIFORM4FPROC glUniform4f = nullptr;
PFNGLUNIFORM3IPROC glUniform3i = nullptr;
PFNGLUNIFORMMATRIX4FVPROC glUniformMatrix4fv = nullptr;

PFNGLGENVERTEXARRAYSPROC glGenVertexArrays = nullptr;
PFNGLBINDVERTEXARRAYPROC glBindVertexArray = nullptr;
PFNGLDELETEVERTEXARRAYSPROC glDeleteVertexArrays = nullptr;
PFNGLGENBUFFERSPROC glGenBuffers = nullptr;
PFNGLBINDBUFFERPROC glBindBuffer = nullptr;
PFNGLDELETEBUFFERSPROC glDeleteBuffers = nullptr;
PFNGLBUFFERDATAPROC glBufferData = nullptr;
PFNGLBINDBUFFERBASEPROC glBindBufferBase = nullptr;
PFNGLENABLEVERTEXATTRIBARRAYPROC glEnableVertexAttribArray = nullptr;
PFNGLVERTEXATTRIBPOINTERPROC glVertexAttribPointer = nullptr;
PFNGLDRAWARRAYSINSTANCEDPROC glDrawArraysInstanced = nullptr;

PFNGLGENFRAMEBUFFERSPROC glGenFramebuffers = nullptr;
PFNGLBINDFRAMEBUFFERPROC glBindFramebuffer = nullptr;
PFNGLDELETEFRAMEBUFFERSPROC glDeleteFramebuffers = nullptr;
PFNGLFRAMEBUFFERTEXTURE2DPROC glFramebufferTexture2D = nullptr;
PFNGLCHECKFRAMEBUFFERSTATUSPROC glCheckFramebufferStatus = nullptr;
PFNGLDRAWBUFFERSPROC glDrawBuffers = nullptr;
PFNGLTEXIMAGE2DMULTISAMPLEPROC glTexImage2DMultisample = nullptr;
PFNGLBLITFRAMEBUFFERPROC glBlitFramebuffer = nullptr;

PFNGLDISPATCHCOMPUTEPROC glDispatchCompute = nullptr;
PFNGLBINDIMAGETEXTUREPROC glBindImageTexture = nullptr;
PFNGLMEMORYBARRIERPROC glMemoryBarrier = nullptr;
PFNGLBLENDEQUATIONPROC glBlendEquation = nullptr;

template <typename T>
static bool LoadProc(T& fn, const char* name) {
    fn = reinterpret_cast<T>(glfwGetProcAddress(name));
    if (!fn) {
        std::fprintf(stderr, "[GL] Failed to load %s\n", name);
        return false;
    }
    return true;
}

bool LoadOpenGLFunctions() {
    bool ok = true;
    ok &= LoadProc(glActiveTexture, "glActiveTexture");
    ok &= LoadProc(glTexImage3D, "glTexImage3D");
    ok &= LoadProc(glTexSubImage3D, "glTexSubImage3D");
    ok &= LoadProc(glTexStorage3D, "glTexStorage3D");
    ok &= LoadProc(glClearTexImage, "glClearTexImage");
    ok &= LoadProc(glGenerateMipmap, "glGenerateMipmap");

    ok &= LoadProc(glCreateShader, "glCreateShader");
    ok &= LoadProc(glShaderSource, "glShaderSource");
    ok &= LoadProc(glCompileShader, "glCompileShader");
    ok &= LoadProc(glGetShaderiv, "glGetShaderiv");
    ok &= LoadProc(glGetShaderInfoLog, "glGetShaderInfoLog");
    ok &= LoadProc(glDeleteShader, "glDeleteShader");

    ok &= LoadProc(glCreateProgram, "glCreateProgram");
    ok &= LoadProc(glAttachShader, "glAttachShader");
    ok &= LoadProc(glLinkProgram, "glLinkProgram");
    ok &= LoadProc(glGetProgramiv, "glGetProgramiv");
    ok &= LoadProc(glGetProgramInfoLog, "glGetProgramInfoLog");
    ok &= LoadProc(glUseProgram, "glUseProgram");
    ok &= LoadProc(glDeleteProgram, "glDeleteProgram");

    ok &= LoadProc(glGetUniformLocation, "glGetUniformLocation");
    ok &= LoadProc(glUniform1i, "glUniform1i");
    ok &= LoadProc(glUniform1f, "glUniform1f");
    ok &= LoadProc(glUniform2f, "glUniform2f");
    ok &= LoadProc(glUniform3f, "glUniform3f");
    ok &= LoadProc(glUniform4f, "glUniform4f");
    ok &= LoadProc(glUniform3i, "glUniform3i");
    ok &= LoadProc(glUniformMatrix4fv, "glUniformMatrix4fv");

    ok &= LoadProc(glGenVertexArrays, "glGenVertexArrays");
    ok &= LoadProc(glBindVertexArray, "glBindVertexArray");
    ok &= LoadProc(glDeleteVertexArrays, "glDeleteVertexArrays");
    ok &= LoadProc(glGenBuffers, "glGenBuffers");
    ok &= LoadProc(glBindBuffer, "glBindBuffer");
    ok &= LoadProc(glDeleteBuffers, "glDeleteBuffers");
    ok &= LoadProc(glBufferData, "glBufferData");
    ok &= LoadProc(glBindBufferBase, "glBindBufferBase");
    ok &= LoadProc(glEnableVertexAttribArray, "glEnableVertexAttribArray");
    ok &= LoadProc(glVertexAttribPointer, "glVertexAttribPointer");
    ok &= LoadProc(glDrawArraysInstanced, "glDrawArraysInstanced");

    ok &= LoadProc(glGenFramebuffers, "glGenFramebuffers");
    ok &= LoadProc(glBindFramebuffer, "glBindFramebuffer");
    ok &= LoadProc(glDeleteFramebuffers, "glDeleteFramebuffers");
    ok &= LoadProc(glFramebufferTexture2D, "glFramebufferTexture2D");
    ok &= LoadProc(glCheckFramebufferStatus, "glCheckFramebufferStatus");
    ok &= LoadProc(glDrawBuffers, "glDrawBuffers");
    ok &= LoadProc(glTexImage2DMultisample, "glTexImage2DMultisample");
    ok &= LoadProc(glBlitFramebuffer, "glBlitFramebuffer");

    ok &= LoadProc(glDispatchCompute, "glDispatchCompute");
    ok &= LoadProc(glBindImageTexture, "glBindImageTexture");
    ok &= LoadProc(glMemoryBarrier, "glMemoryBarrier");
    ok &= LoadProc(glBlendEquation, "glBlendEquation");
    return ok;
}

