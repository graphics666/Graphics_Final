#include "shader.h"
#include "landscape.h"
#include "png_writer.h"
#include <GLFW/glfw3.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <array>
#include <stdexcept>

extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement=1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance=1;
}
namespace fs=std::filesystem;
constexpr GLenum cubeMap=0x8513,cubePositiveX=0x8515,depth24=0x81A6,programPointSize=0x8642;
constexpr float nearZ=.055f,farZ=285.f,focal=1.93f;
struct Camera {
    Vec3 eye{.0f,1.46f,-6.1f};
    float yaw=.084f,pitch=.062f;
    Vec3 front() const {return {sinf(yaw)*cosf(pitch),sinf(pitch),cosf(yaw)*cosf(pitch)};}
    Vec3 right() const {return {cosf(yaw),0,-sinf(yaw)};}
    void walk(float forward,float side,float step) {
        float length=hypotf(forward,side);
        if(length<=0) return;
        Vec3 delta=(Vec3{sinf(yaw),0,cosf(yaw)}*forward+right()*side)*(step/length);
        Vec3 next=eye+delta;
        float r=hypotf(next.x,next.z);
        if(r<1.43f) {
            if(r<.001f)return;
            next.x*=1.43f/r;next.z*=1.43f/r;
        }
        next.x=std::clamp(next.x,-32.f,32.f);next.z=std::clamp(next.z,-32.f,32.f);
        next.y=groundHeight(next.x,next.z)+1.46f;eye=next;
    }
};
struct State {
    Camera cam;bool paused=false,snap=false,drag=false;
    double prevX=0,prevY=0;float time=2.7f;
};
void onKey(GLFWwindow* w,int key,int,int action,int) {
    if(action!=GLFW_PRESS)return;
    State& s=*static_cast<State*>(glfwGetWindowUserPointer(w));
    if(key==GLFW_KEY_ESCAPE)glfwSetWindowShouldClose(w,GL_TRUE);
    if(key==GLFW_KEY_R)s.cam=Camera{};
    if(key==GLFW_KEY_SPACE)s.paused=!s.paused;
    if(key==GLFW_KEY_F12)s.snap=true;
}
void input(GLFWwindow* w,State& s,float dt) {
    double x,y;glfwGetCursorPos(w,&x,&y);
    bool drag=glfwGetMouseButton(w,GLFW_MOUSE_BUTTON_LEFT)==GLFW_PRESS;
    if(drag && s.drag) {
        s.cam.yaw+=float(x-s.prevX)*.003f;
        s.cam.pitch=std::clamp(s.cam.pitch+float(s.prevY-y)*.003f,-1.44f,1.44f);
    }
    s.prevX=x;s.prevY=y;s.drag=drag;
    s.cam.yaw+=dt*1.25f*(glfwGetKey(w,GLFW_KEY_RIGHT)-glfwGetKey(w,GLFW_KEY_LEFT));
    s.cam.pitch=std::clamp(s.cam.pitch+dt*.82f*(glfwGetKey(w,GLFW_KEY_UP)-glfwGetKey(w,GLFW_KEY_DOWN)),-1.44f,1.44f);
    float speed=glfwGetKey(w,GLFW_KEY_LEFT_SHIFT)?4.5f:2.15f;
    s.cam.walk(float(glfwGetKey(w,GLFW_KEY_W)-glfwGetKey(w,GLFW_KEY_S)),
               float(glfwGetKey(w,GLFW_KEY_D)-glfwGetKey(w,GLFW_KEY_A)),dt*speed);
    if(!s.paused)s.time+=dt;
}
void bindTexture(int unit,GLenum type,GLuint id){glActiveTexture(GL_TEXTURE0+unit);glBindTexture(type,id);}
GLuint texture(int unit,GLenum type) {GLuint id;glGenTextures(1,&id);bindTexture(unit,type,id);return id;}
void sampling(GLenum target,GLint minFilter,GLint magFilter,GLint wrap) {
    glTexParameteri(target,GL_TEXTURE_MIN_FILTER,minFilter);glTexParameteri(target,GL_TEXTURE_MAG_FILTER,magFilter);
    glTexParameteri(target,GL_TEXTURE_WRAP_S,wrap);glTexParameteri(target,GL_TEXTURE_WRAP_T,wrap);
    if(target!=GL_TEXTURE_2D)glTexParameteri(target,GL_TEXTURE_WRAP_R,wrap);
}
GLuint photo(const fs::path& file,int unit,bool srgb=true) {
    std::ifstream in(file,std::ios::binary);
    std::string magic;int w=0,h=0,max=0;
    in>>magic>>w>>h>>max;in.get();
    if(magic!="P6"||w<=0||h<=0||max!=255)throw std::runtime_error("Invalid texture "+file.string());
    std::vector<unsigned char> bytes(size_t(w)*h*3);in.read(reinterpret_cast<char*>(bytes.data()),bytes.size());
    if(!in)throw std::runtime_error("Incomplete texture "+file.string());
    GLuint id=texture(unit,GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D,0,srgb?0x8C41:GL_RGB,w,h,0,GL_RGB,GL_UNSIGNED_BYTE,bytes.data());
    sampling(GL_TEXTURE_2D,GL_LINEAR_MIPMAP_LINEAR,GL_LINEAR,GL_REPEAT);glGenerateMipmap(GL_TEXTURE_2D);return id;
}
GLuint needles(const fs::path& file) {
    std::ifstream in(file,std::ios::binary);
    std::array<unsigned char,18> h{};
    in.read(reinterpret_cast<char*>(h.data()),h.size());
    int w=h[12]+h[13]*256,height=h[14]+h[15]*256;
    if(!in||h[2]!=2||h[16]!=32||w<=0||height<=0)throw std::runtime_error("Invalid branch atlas");
    in.ignore(h[0]);std::vector<unsigned char> bytes(size_t(w)*height*4);
    in.read(reinterpret_cast<char*>(bytes.data()),bytes.size());
    if(!in)throw std::runtime_error("Incomplete branch atlas");
    GLuint id=texture(3,GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D,0,0x8C43,w,height,0,0x80E1,GL_UNSIGNED_BYTE,bytes.data());
    sampling(GL_TEXTURE_2D,GL_LINEAR_MIPMAP_LINEAR,GL_LINEAR,GL_CLAMP_TO_EDGE);glGenerateMipmap(GL_TEXTURE_2D);
    return id;
}
void checkFbo() {
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)throw std::runtime_error("Framebuffer incomplete");
}
struct Targets {
    GLuint fbo[2]{},color[2]{},depth=0;int width=0,height=0;
    void resize(int w,int h) {
        if(width==w && height==h)return;
        if(!depth){glGenFramebuffers(2,fbo);glGenTextures(2,color);glGenTextures(1,&depth);}
        width=w;height=h;
        bindTexture(10,GL_TEXTURE_2D,depth);
        glTexImage2D(GL_TEXTURE_2D,0,depth24,w,h,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
        sampling(GL_TEXTURE_2D,GL_NEAREST,GL_NEAREST,GL_CLAMP_TO_EDGE);
        for(int i=0;i<2;i++) {
            bindTexture(9,GL_TEXTURE_2D,color[i]);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,w,h,0,GL_RGBA,GL_FLOAT,nullptr);
            sampling(GL_TEXTURE_2D,i?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR,GL_LINEAR,GL_CLAMP_TO_EDGE);
            if(i)glGenerateMipmap(GL_TEXTURE_2D);
            glBindFramebuffer(GL_FRAMEBUFFER,fbo[i]);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color[i],0);
            if(!i)glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,depth,0);
            checkFbo();
        }
        glBindFramebuffer(GL_FRAMEBUFFER,0);
    }
    ~Targets(){glDeleteFramebuffers(2,fbo);glDeleteTextures(2,color);glDeleteTextures(1,&depth);}
};
void cameraUniforms(Shader& s,const State& state,int w,int h,Vec3 moon) {
    s.Use();
    auto& c=state.cam;auto f=c.front(),r=c.right();
    s.SetVec3("eye",c.eye);s.SetVec3("frontAxis",f);s.SetVec3("rightAxis",r);s.SetVec3("upAxis",Cross(f,r));
    s.SetVec2("projection",focal*float(h)/w,focal);s.SetVec2("clipRange",nearZ,farZ);
    s.SetVec2("resolution",float(w),float(h));s.SetVec3("moonDirection",moon);s.SetFloat("clockTime",state.time);
}
GLuint shadowCube(Shader& shader,GLuint vao,int count) {
    GLuint id=texture(8,cubeMap),fbo;glGenFramebuffers(1,&fbo);
    sampling(cubeMap,GL_LINEAR,GL_LINEAR,GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER,fbo);glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);
    std::array<Vec3,6> front{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
    std::array<Vec3,6> ups{{{0,-1,0},{0,-1,0},{0,0,1},{0,0,-1},{0,-1,0},{0,-1,0}}};
    shader.Use();shader.SetVec3("eye",0,1.18f,0);shader.SetVec2("clipRange",.09f,18);shader.SetVec2("projection",1,1);
    glEnable(GL_DEPTH_TEST);glBindVertexArray(vao);glViewport(0,0,512,512);
    for(int i=0;i<6;i++)
        glTexImage2D(cubePositiveX+i,0,depth24,512,512,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
    for(int i=0;i<6;i++) {
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,cubePositiveX+i,id,0);checkFbo();
        glClear(GL_DEPTH_BUFFER_BIT);shader.SetVec3("frontAxis",front[i]);shader.SetVec3("upAxis",ups[i]);
        shader.SetVec3("rightAxis",Cross(front[i],ups[i]));glDrawArrays(GL_TRIANGLES,0,count);
    }
    glBindFramebuffer(GL_FRAMEBUFFER,0);glDeleteFramebuffers(1,&fbo);return id;
}
GLuint volume(Shader& s,int unit,GLenum format,int x,int y,int z,bool repeat=false) {
    GLuint id=texture(unit,GL_TEXTURE_3D);glTexStorage3D(GL_TEXTURE_3D,1,format,x,y,z);
    sampling(GL_TEXTURE_3D,GL_LINEAR,GL_LINEAR,repeat?GL_REPEAT:GL_CLAMP_TO_BORDER);
    s.Use();glBindImageTexture(0,id,0,GL_TRUE,0,GL_WRITE_ONLY,format);
    glDispatchCompute(x/4,y/4,z/4);glMemoryBarrier(GL_ALL_BARRIER_BITS);
    return id;
}
bool capture(const std::string& name,int w,int h) {
    size_t row=size_t(w)*3;std::vector<uint8_t> bytes(row*h);
    glReadBuffer(GL_BACK);glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,w,h,GL_RGB,GL_UNSIGNED_BYTE,bytes.data());
    for(int i=0;i<h/2;i++)std::swap_ranges(bytes.begin()+row*i,bytes.begin()+row*(i+1),bytes.begin()+row*(h-i-1));
    return WritePNG(name,w,h,bytes.data());
}
void run(GLFWwindow* window,State& state,const fs::path& base,const std::string& output,bool bench) {
    auto shader=[&](const char* name){return (base/"shaders"/name).string();};
    Shader terrain,shadow,sky,fire,sparks,finish,noise,density,light;
    auto graphics=[&](Shader& s,const char* v,const char* f){
        if(!s.LoadGraphics(shader(v),shader(f)))throw std::runtime_error(f);
    };
    graphics(terrain,"land.vert","land.frag");graphics(shadow,"land.vert","depth.frag");
    graphics(sky,"sky.vert","sky.frag");graphics(fire,"screen.vert","fire.frag");
    graphics(sparks,"sparks.vert","sparks.frag");graphics(finish,"screen.vert","finish.frag");
    if(!noise.LoadCompute(shader("noise.comp"))||!density.LoadCompute(shader("density.comp"))||!light.LoadCompute(shader("light.comp")))
        throw std::runtime_error("Could not load cloud shaders");
    Vec3 moon=Normalize({.41f,.37f,1.f});
    GLuint atlas=volume(noise,0,GL_RG16F,96,96,96,true);
    density.Use();density.SetVec3("boxMin",-29,-4,-8);density.SetVec3("boxSize",58,25,62);density.SetFloat("weatherTime",7.f);
    GLuint field=volume(density,1,GL_R16F,352,128,304);
    Vec3 cloudLight=Normalize({1.68f*moon.x+.56f*moon.z,1.47f*moon.y-.05f*moon.z,moon.z});
    light.Use();light.SetVec3("boxSize",58,25,62);light.SetVec3("lightDir",cloudLight);
    GLuint optical=volume(light,2,GL_RG16F,176,64,152);
    GLuint photos[]={photo(base/"assets/floor.ppm",5),photo(base/"assets/bark.ppm",6),photo(base/"assets/alpine.ppm",7),
        needles(base/"assets/fir-branch.tga"),photo(base/"assets/firepit-diff.ppm",4),
        photo(base/"assets/firepit-nor_gl.ppm",11,false),photo(base/"assets/cliff.ppm",12),
        photo(base/"assets/cliff-normal.ppm",13,false),photo(base/"assets/floor-normal.ppm",14,false)};
    GLuint mesh,buffer,fullscreen;glGenVertexArrays(1,&mesh);glGenVertexArrays(1,&fullscreen);glGenBuffers(1,&buffer);
    glBindVertexArray(mesh);glBindBuffer(GL_ARRAY_BUFFER,buffer);
    size_t shadowCount=0;int total=0;
    {
        auto vertices=makeLandscape(shadowCount);
        static_assert(sizeof(Vertex)==10*sizeof(float));
        std::ifstream model(base/"assets/firepit.mesh",std::ios::binary|std::ios::ate);
        auto size=model.tellg();
        if(size<=0 || size%sizeof(Vertex)!=0)throw std::runtime_error("Invalid firepit mesh");
        std::vector<Vertex> stones(size_t(size)/sizeof(Vertex));model.seekg(0);
        model.read(reinterpret_cast<char*>(stones.data()),size);
        if(!model)throw std::runtime_error("Incomplete firepit mesh");
        for(auto& stone:stones)stone.position.y-=.14f;
        vertices.insert(vertices.begin()+shadowCount,stones.begin(),stones.end());
        shadowCount+=stones.size();total=int(vertices.size());
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(vertices.size()*sizeof(Vertex)),vertices.data(),GL_STATIC_DRAW);
    }
    int widths[]={3,3,2,2};size_t offsets[]={offsetof(Vertex,position),offsetof(Vertex,normal),offsetof(Vertex,u),offsetof(Vertex,material)};
    for(int i=0;i<4;i++){glEnableVertexAttribArray(i);glVertexAttribPointer(i,widths[i],GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsets[i]));}
    GLuint shadows=shadowCube(shadow,mesh,int(shadowCount));glEnable(programPointSize);
    Targets targets;double prev=glfwGetTime(),period=prev,benchmarkStart=0;int frames=0,frame=0;
    while(!glfwWindowShouldClose(window)) {
        glfwPollEvents();double now=glfwGetTime();float dt=std::min(float(now-prev),.08f);prev=now;
        int w,h;glfwGetFramebufferSize(window,&w,&h);
        if(!w||!h){glfwWaitEventsTimeout(.1);continue;}
        if(output.empty())input(window,state,dt);
        targets.resize(w,h);glViewport(0,0,w,h);
        glBindFramebuffer(GL_FRAMEBUFFER,targets.fbo[0]);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);
        glBindVertexArray(mesh);cameraUniforms(terrain,state,w,h,moon);glDrawArrays(GL_TRIANGLES,0,total);
        glBindVertexArray(fullscreen);glDepthFunc(GL_LEQUAL);glDepthMask(GL_FALSE);
        cameraUniforms(sky,state,w,h,moon);glDrawArrays(GL_TRIANGLES,0,3);glDepthMask(GL_TRUE);
        glDisable(GL_DEPTH_TEST);glBindFramebuffer(GL_FRAMEBUFFER,targets.fbo[1]);bindTexture(9,GL_TEXTURE_2D,targets.color[0]);
        cameraUniforms(fire,state,w,h,moon);glDrawArrays(GL_TRIANGLES,0,3);
        glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE);cameraUniforms(sparks,state,w,h,moon);
        glDrawArrays(GL_POINTS,0,126);glDisable(GL_BLEND);
        glBindFramebuffer(GL_FRAMEBUFFER,0);bindTexture(9,GL_TEXTURE_2D,targets.color[1]);glGenerateMipmap(GL_TEXTURE_2D);
        finish.Use();finish.SetVec2("resolution",float(w),float(h));glDrawArrays(GL_TRIANGLES,0,3);
        if(!output.empty()||state.snap) {
            std::string filename=output.empty()?"campfire-"+std::to_string(GetTickCount64())+".png":output;
            if(!capture(filename,w,h))throw std::runtime_error("Cannot save "+filename);
            std::cout<<"Saved "<<filename<<" at "<<state.cam.eye.x<<", "<<state.cam.eye.z<<std::endl;
            state.snap=false;if(!output.empty())break;
        }
        glfwSwapBuffers(window);frame++;frames++;
        if(bench && frame==12){glFinish();benchmarkStart=glfwGetTime();}
        if(bench && frame==72){glFinish();std::cout<<(glfwGetTime()-benchmarkStart)*1000./60<<" ms/frame at "<<w<<" x "<<h<<std::endl;break;}
        if(now-period>1.) {
            char title[180];std::snprintf(title,sizeof(title),"Campfire Meadow  |  %.0f FPS  |  WASD walk   Drag to look   Shift run   R reset   F12 photo",frames/(now-period));
            glfwSetWindowTitle(window,title);frames=0;period=now;
        }
    }
    if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("OpenGL reported an error");
    GLuint resources[]={atlas,field,optical,shadows};glDeleteTextures(4,resources);glDeleteTextures(int(std::size(photos)),photos);
    glDeleteBuffers(1,&buffer);glDeleteVertexArrays(1,&mesh);glDeleteVertexArrays(1,&fullscreen);
}
int main(int argc,char** argv) {
    State state;bool bench=false;std::string output;
    for(int i=1;i<argc;i++) {
        std::string arg=argv[i];
        if(arg=="--capture" && i+1<argc)output=argv[++i];
        else if(arg=="--side"){state.cam.eye={-3.9f,1.52f,-4.1f};state.cam.yaw=.73f;state.cam.pitch=.035f;}
        else if(arg=="--benchmark")bench=true;
        else {std::cerr<<"CampfireMeadow [--capture output.png] [--side] [--benchmark]\n";return 2;}
    }
    glfwSetErrorCallback([](int,const char* m){std::cerr<<m<<'\n';});
    if(!glfwInit())return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    if(!output.empty()||bench)glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    GLFWwindow* w=glfwCreateWindow(output.empty()?1280:1920,output.empty()?720:1080,"Campfire Meadow",nullptr,nullptr);
    if(!w){glfwTerminate();return 1;}
    glfwMakeContextCurrent(w);glfwSwapInterval(bench?0:1);
    glfwSetWindowUserPointer(w,&state);glfwSetKeyCallback(w,onKey);
    wchar_t exe[32768];GetModuleFileNameW(nullptr,exe,32768);
    int status=0;
    try {
        if(!LoadOpenGLFunctions())throw std::runtime_error("OpenGL 4.3 is required");
        std::cout<<glGetString(GL_RENDERER)<<std::endl;
        run(w,state,fs::path(exe).parent_path(),output,bench);
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';status=1;}
    glfwDestroyWindow(w);glfwTerminate();return status;
}
