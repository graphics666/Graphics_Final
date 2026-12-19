#pragma once
#include "gl_loader.h"
#include "shader.h"
#include "math_utils.h"
#include <string>
#include <vector>

class FireCache;
struct Vertex;
struct HearthMesh;

struct SimParams {
    bool warehouseEnv = true; // Unified masterpiece scene (true = Industrial Warehouse, false = Pure Black Studio)
    bool enableTAA = true;    // Temporal Volumetric Accumulation Denoiser
    int debugView = 0;        // 0: Full Render, 1: Smoke Density, 2: Temperature, 3: Velocity, 4: 3D Fire Light Grid
    bool paused = false;
    float simSpeed = 1.0f;

    // 3D Navier-Stokes Fluid & Combustion Physics
    float buoyancy = 27.5f;
    float smokeWeight = 0.45f;
    float vorticity = 8.2f;
    float fireIntensity = 1.75f;
    float smokeProduction = 2.60f;
    float coolingRate = 0.88f;
    float dissipation = 0.994f;
    float turbulence = 1.15f;
    Vec3 wind = {-0.62f, 0.0f, -0.26f};
    int jacobiIterations = 24;
    int lightBounceIterations = 28;

    // Volumetric Raymarching & Chiaroscuro Shading
    int raySteps = 128;
    float smokeDensity = 3.00f;
    float fireEmission = 1.15f;
    float billowDetail = 1.30f;
    float fireScatter = 2.75f;
    float ambientLight = 1.18f;
    float groundMist = 0.65f;

    // Embers & Cinema HDR Post-Processing
    int emberCount = 600;
    float emberBrightness = 0.95f;
    float bloomThreshold = 1.20f;
    float bloomIntensity = 0.40f;
    float exposure = 1.45f;
    float vignette = 0.26f;
};

class FluidSim {
public:
    // High-resolution 96x112x96 3D MacCormack Navier-Stokes Grid + 64x72x64 3D Multi-Bounce Fire Radiance Grid!
    static constexpr int kGridX = 144;
    static constexpr int kGridY = 168;
    static constexpr int kGridZ = 144;

    static constexpr int kLightX = 64;
    static constexpr int kLightY = 72;
    static constexpr int kLightZ = 64;

    static constexpr int kMaxEmbers = 4096;

    Vec3 boxMin = {-4.4f, 0.0f, -4.4f};
    Vec3 boxMax = { 4.4f, 8.4f,  4.4f};

    GLuint noise3D = 0;
    GLuint detail3D = 0;
    GLuint curl3D = 0;

    GLuint velTex[2] = {0, 0};
    GLuint fieldTex[2] = {0, 0};
    GLuint pressureTex[2] = {0, 0};
    GLuint lightTex[2] = {0, 0};
    GLuint vorticityTex = 0;
    GLuint divergenceTex = 0;
    int velIdx = 0;
    int fieldIdx = 0;
    int presIdx = 0;
    int lightIdx = 0;

    GLuint emberSSBO = 0;

    Shader csNoiseGen;
    Shader csAdvect;
    Shader csForces;
    Shader csVorticity;
    Shader csDivergence;
    Shader csJacobi;
    Shader csProject;
    Shader csLighting;
    Shader csParticles;

    bool Init(const std::string& shaderDir, bool cachedFire = false);
    bool LoadShaders(const std::string& shaderDir, bool cachedFire = false);
    void Destroy();
    void Reset();
    void Step(const SimParams& p, float dt, float time);
    void StepEmbers(const SimParams& p, float dt, float time);
    void UpdateLighting(const SimParams& p, float time);
    void BakeFuel(const std::vector<Vertex>& mesh, const HearthMesh& fuel, GLuint atlas);
    void UpdateCachedLighting(const SimParams& p, const FireCache& cache, float wind, float fireActivity, float time);
    void UpdateSmokeTransmission(float smokeDensity, float time, Vec3 lightDirection, bool cachedFire);
    void Warmup(const SimParams& p, int frames, float& simTime);

    GLuint GetVelocityTex() const { return velTex[velIdx]; }
    GLuint GetFieldTex() const { return fieldTex[fieldIdx]; }
    GLuint GetLightTex() const { return lightIdx < 0 ? lightSeedTex : lightTex[lightIdx]; }
    GLuint GetFlameTex() const { return flameTex; }
    GLuint GetSootLut() const { return sootLut; }
    GLuint GetFuelTex() const { return fuelTex; }
    GLuint GetFlameBounds() const { return flameBounds; }
    GLuint GetFireLights() const { return fireLights; }
    GLuint GetSmokeOpticalDepth() const { return smokeOpticalDepth; }
    // Reserve more room downwind (+X). Leave a filtering margin even
    // at maximum drift, and spend the remaining texels on the wood.
    Vec3 FlameMin() const { return rawFlame ? Vec3{-.96f, 0.f, -.96f} : Vec3{-1.60f, 0.f, -1.60f}; }
    Vec3 FlameMax() const { return rawFlame ? Vec3{1.32f, cachedTop, .96f} : Vec3{1.60f, 2.88f, 1.60f}; }

private:
    int flameHeight = 112;
    GLuint rawFlame = 0, fuelTex = 0, sootLut = 0;
    float cachedTop = 3.12f;
    float previousFlameTime = -1.f;
    GLuint flameTex = 0;
    GLuint flameBounds = 0;
    void (APIENTRY *glBufferSubData)(GLenum, GLintptr, GLsizeiptr, const void*) = nullptr;
    GLuint fireLights = 0;
    GLuint lightSeedTex = 0;
    GLuint smokeOpticalDepth = 0;
    Shader csFlame;
    Shader csCachedFire;
    Shader csSharpen;
    Shader csFireLights;
    Shader csSmokeTransmission;

    GLuint Create3DTexture(int w, int h, int d, GLenum internalFmt, GLenum wrapMode);
    void Generate3DNoiseTextures();
    void UpdateFireLights(const SimParams& p);
};
