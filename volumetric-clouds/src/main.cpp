#include "shader.h"
#include "png_writer.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <iostream>

extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

struct Controls {
    bool night = false, paused = false, shadows = true;
    bool lightDirty = true, capture = false, dragging = false;
    int quality = 1;
    float yaw = 0, pitch = .30f, lightYaw = .295f, lightElevation = .32f, time = 0;
    double mouseX = 0, mouseY = 0;
};

static void keyPress(GLFWwindow* window, int key, int, int action, int) {
    if (action != GLFW_PRESS) return;
    auto& c = *static_cast<Controls*>(glfwGetWindowUserPointer(window));
    switch (key) {
        case GLFW_KEY_ESCAPE: glfwSetWindowShouldClose(window, true); break;
        case GLFW_KEY_1: c.night = false; break;
        case GLFW_KEY_2: c.night = true; break;
        case GLFW_KEY_SPACE: c.paused = !c.paused; break;
        case GLFW_KEY_S: c.shadows = !c.shadows; break;
        case GLFW_KEY_Q: c.quality = (c.quality+1)%3; break;
        case GLFW_KEY_F12: c.capture = true; break;
        case GLFW_KEY_R: c = Controls{}; break;
    }
}

static void updateInput(GLFWwindow* window, Controls& c, float dt) {
    double x,y;
    glfwGetCursorPos(window,&x,&y);
    const bool drag = glfwGetMouseButton(window,GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    if (drag && c.dragging) {
        c.yaw = std::clamp(c.yaw+float(c.mouseX-x)*.002f,-.65f,.65f);
        c.pitch = std::clamp(c.pitch+float(y-c.mouseY)*.002f,-.16f,.65f);
    }
    c.mouseX=x; c.mouseY=y; c.dragging=drag;
    int horizontal=glfwGetKey(window,GLFW_KEY_RIGHT)-glfwGetKey(window,GLFW_KEY_LEFT);
    int vertical=glfwGetKey(window,GLFW_KEY_UP)-glfwGetKey(window,GLFW_KEY_DOWN);
    if(horizontal || vertical) {
        c.lightYaw+=horizontal*dt*.36f;
        c.lightElevation=std::clamp(c.lightElevation+vertical*dt*.32f,.025f,1.25f);
        c.lightDirty=true;
    }
    if(!c.paused) c.time+=dt;
}

static GLuint texture3D(int unit, GLenum format, int w,int h,int d, bool repeat=false) {
    GLuint id;
    glGenTextures(1,&id);
    glActiveTexture(GL_TEXTURE0+unit);
    glBindTexture(GL_TEXTURE_3D,id);
    glTexStorage3D(GL_TEXTURE_3D,1,format,w,h,d);
    glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    for(GLenum axis : {GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,GL_TEXTURE_WRAP_R})
        glTexParameteri(GL_TEXTURE_3D,axis,repeat ? GL_REPEAT : GL_CLAMP_TO_BORDER);
    return id;
}

struct Grid { int x,y,z; };
constexpr Grid atlasGrid{96,96,96}, densityGrid{448,160,384}, lightGrid{224,80,192};
constexpr std::array<int,3> sampleCounts{72,132,228};

static void dispatch(GLuint target, GLenum format, Grid grid) {
    glBindImageTexture(0,target,0,GL_TRUE,0,GL_WRITE_ONLY,format);
    glDispatchCompute(grid.x/4,grid.y/4,grid.z/4);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
}

static void bindVolume(int unit,GLuint texture) {
    glActiveTexture(GL_TEXTURE0+unit);
    glBindTexture(GL_TEXTURE_3D,texture);
}

// Two complete weather samples are visible. Build the following sample in slices.
struct CloudSample {
    GLuint density=0,lighting=0;
    int densitySlices=0,lightSlices=0;
    float time=0;
    void restart(float newTime) {
        time=newTime;
        densitySlices=lightSlices=0;
    }
    void advance(Shader& shape,Shader& light,const Vec3& direction,int budget) {
        if(densitySlices<densityGrid.z) {
            int count=std::min(budget,densityGrid.z-densitySlices);
            shape.Use();
            shape.SetFloat("weatherTime",time);
            shape.SetInt("sliceOffset",densitySlices);
            dispatch(density,GL_R16F,{densityGrid.x,densityGrid.y,count});
            densitySlices+=count;
            budget-=count;
        }
        if(budget>0 && lightSlices<lightGrid.z) {
            int count=std::min(budget,lightGrid.z-lightSlices);
            bindVolume(1,density);
            light.Use();
            light.SetVec3("lightDir",direction);
            light.SetInt("sliceOffset",lightSlices);
            dispatch(lighting,GL_RG16F,{lightGrid.x,lightGrid.y,count});
            lightSlices+=count;
        }
    }
};

static bool saveFrame(const std::string& path,int w,int h) {
    std::vector<uint8_t> data(size_t(w)*h*3);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadBuffer(GL_BACK);
    glReadPixels(0,0,w,h,GL_RGB,GL_UNSIGNED_BYTE,data.data());
    const size_t stride=size_t(w)*3;
    for(int y=0;y<h/2;y++)
        std::swap_ranges(data.begin()+y*stride,data.begin()+(y+1)*stride,data.begin()+(h-1-y)*stride);
    return WritePNG(path,w,h,data.data());
}

static int render(GLFWwindow* window,Controls& c,const std::filesystem::path& base,
                  const std::string& capturePath,bool benchmark) {
    auto file=[&](const char* name){ return (base/"shaders"/name).string(); };
    Shader noise,density,light,cloud;
    if(!noise.LoadCompute(file("noise.comp")) || !density.LoadCompute(file("density.comp"))
        || !light.LoadCompute(file("light.comp")) || !cloud.LoadGraphics(file("screen.vert"),file("cloud.frag"))) return 1;
    auto create=[](int unit, GLenum format,Grid g,bool repeat=false) {
        return texture3D(unit,format,g.x,g.y,g.z,repeat);
    };
    GLuint atlas=create(0,GL_RG16F,atlasGrid,true);
    std::array<CloudSample,3> weather;
    for(auto& sample:weather) {
        sample.density=create(1,GL_R16F,densityGrid);
        sample.lighting=create(2,GL_RG16F,lightGrid);
    }
    GLuint vao;
    glGenVertexArrays(1,&vao);
    glBindVertexArray(vao);
    noise.Use(); dispatch(atlas,GL_RG16F,atlasGrid);
    for(Shader* stage : {&density,&light,&cloud}) {
        stage->Use();
        stage->SetVec3("boxMin",-29,-4,-8);
        stage->SetVec3("boxSize",58,25,62);
    }
    constexpr float interval=3.f;
    int first=0, segment=-1;
    double previous=glfwGetTime(), titleTime=previous, benchmarkStart=0;
    int frames=0,total=0,status=0;
    while(!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        double now=glfwGetTime();
        if(capturePath.empty()) updateInput(window,c,std::min(float(now-previous),.1f));
        previous=now;
        int w,h;
        glfwGetFramebufferSize(window,&w,&h);
        if(w==0 || h==0) { glfwWaitEventsTimeout(.1); continue; }
        Vec3 direction{std::sin(c.lightYaw)*std::cos(c.lightElevation),std::sin(c.lightElevation),
                       std::cos(c.lightYaw)*std::cos(c.lightElevation)};
        int wanted=int(c.time/interval);
        if(wanted!=segment) {
            if(segment>=0 && wanted==segment+1) {
                first=(first+1)%3;
                weather[(first+2)%3].restart((wanted+2)*interval);
            } else {
                first=0;
                for(int i=0;i<3;i++) weather[i].restart((wanted+i)*interval);
            }
            segment=wanted;
        }
        if(c.lightDirty) for(auto& sample:weather) sample.lightSlices=0;
        c.lightDirty=false;
        auto& before=weather[first];
        auto& after=weather[(first+1)%3];
        before.advance(density,light,direction,densityGrid.z+lightGrid.z);
        after.advance(density,light,direction,densityGrid.z+lightGrid.z);
        if(!c.paused && capturePath.empty())
            weather[(first+2)%3].advance(density,light,direction,24);
        bindVolume(1,before.density);
        bindVolume(2,before.lighting);
        bindVolume(3,after.density);
        bindVolume(4,after.lighting);
        cloud.Use();
        cloud.SetVec2("resolution",float(w),float(h));
        cloud.SetVec2("viewAngle",c.yaw,c.pitch);
        cloud.SetVec3("lightDir",direction);
        cloud.SetFloat("night",c.night ? 1.f : 0.f);
        cloud.SetFloat("weatherBlend",(c.time-before.time)/interval);
        cloud.SetFloat("weatherTime",c.time);
        cloud.SetInt("steps",sampleCounts[c.quality]);
        cloud.SetInt("selfShadow",c.shadows);
        glViewport(0,0,w,h);
        glDrawArrays(GL_TRIANGLES,0,3);
        if(!capturePath.empty() || c.capture) {
            std::string out=capturePath.empty() ? "cloud-"+std::to_string(GetTickCount64())+".png" : capturePath;
            bool ok=saveFrame(out,w,h);
            std::cout<<(ok ? "Saved " : "Could not write ")<<out<<'\n';
            if(!ok) status=1;
            if(!capturePath.empty()) break;
            c.capture=false;
        }
        glfwSwapBuffers(window);
        total++; frames++;
        if(benchmark && total==10) { glFinish(); benchmarkStart=glfwGetTime(); }
        if(benchmark && total==70) {
            glFinish();
            std::cout<<w<<"x"<<h<<", "<<sampleCounts[c.quality]<<" steps, "
                     <<(glfwGetTime()-benchmarkStart)*1000./60.<<" ms/frame\n";
            break;
        }
        if(now-titleTime>.6) {
            char title[220];
            std::snprintf(title,sizeof(title),"Cloud Light | %s | %.0f FPS | %d steps | shadows %s | 1/2 day/night   arrows light   S shadows   Q quality",
                c.night?"Moon":"Sun",frames/(now-titleTime),sampleCounts[c.quality],c.shadows?"on":"off");
            glfwSetWindowTitle(window,title);
            frames=0; titleTime=now;
        }
    }
    if(glGetError()!=GL_NO_ERROR) { std::cerr<<"OpenGL error during rendering\n"; status=1; }
    glDeleteTextures(1,&atlas);
    for(auto& sample:weather) {
        glDeleteTextures(1,&sample.density);
        glDeleteTextures(1,&sample.lighting);
    }
    glDeleteVertexArrays(1,&vao);
    return status;
}

int main(int argc,char** argv) {
    Controls c;
    std::string capturePath;
    bool benchmark=false;
    for(int i=1;i<argc;i++) {
        std::string arg=argv[i];
        if(arg=="--night") c.night=true;
        else if(arg=="--no-shadows") c.shadows=false;
        else if(arg=="--high") c.quality=2;
        else if(arg=="--time" && i+1<argc) {
            char* end=nullptr;
            const char* input=argv[++i];
            c.time=std::strtof(input,&end);
            if(end==input || *end || !std::isfinite(c.time) || c.time<0 || c.time>86400) return 2;
        }
        else if(arg=="--benchmark") benchmark=true;
        else if(arg=="--capture" && i+1<argc) capturePath=argv[++i];
        else { std::cerr<<"Usage: CloudLight [--night] [--high] [--time seconds] [--no-shadows] [--capture image.png | --benchmark]\n"; return 2; }
    }
    glfwSetErrorCallback([](int,const char* error){ std::cerr<<error<<'\n'; });
    if(!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    if(!capturePath.empty() || benchmark) glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    GLFWwindow* window=glfwCreateWindow(1280,720,"Cloud Light",nullptr,nullptr);
    if(!window) { glfwTerminate(); return 1; }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(benchmark ? 0 : 1);
    glfwSetWindowUserPointer(window,&c);
    glfwSetKeyCallback(window,keyPress);
    wchar_t executable[32768];
    GetModuleFileNameW(nullptr,executable,32768);
    std::cout<<"OpenGL "<<glGetString(GL_VERSION)<<" | "<<glGetString(GL_RENDERER)<<'\n';
    int status=LoadOpenGLFunctions() ? render(window,c,std::filesystem::path(executable).parent_path(),capturePath,benchmark) : 1;
    glfwDestroyWindow(window);
    glfwTerminate();
    return status;
}
