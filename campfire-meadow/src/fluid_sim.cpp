#include "fluid_sim.h"
#include "fire_cache.h"
#include "landscape.h"
#include <vector>
#include <random>
#include <cstdio>

static int DivUp(int a, int b) { return (a + b - 1) / b; }
static constexpr int flameWidth = 144, flameHeight = 112;
static constexpr int fireLightColumns = 5; // Four lobes and an aggregate for fog and contact.
static constexpr int transmissionWidth = 40, transmissionHeight = 56;

GLuint FluidSim::Create3DTexture(int w, int h, int d, GLenum internalFmt, GLenum wrapMode) {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_3D, tex);
    glTexStorage3D(GL_TEXTURE_3D, 1, internalFmt, w, h, d);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, wrapMode);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, wrapMode);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, wrapMode);
    glBindTexture(GL_TEXTURE_3D, 0);
    return tex;
}

bool FluidSim::LoadShaders(const std::string& shaderDir, bool cachedFire) {
    bool ok = true;
    ok &= csNoiseGen.LoadCompute(shaderDir + "/noise_gen.comp");
    ok &= csLighting.LoadCompute(shaderDir + "/fluid_lighting.comp");
    ok &= csFireLights.LoadCompute(shaderDir + "/fire_lights.comp");
    ok &= csSmokeTransmission.LoadCompute(shaderDir + "/smoke_transmission.comp");
    ok &= csParticles.LoadCompute(shaderDir + "/particles.comp");
    if (cachedFire) return ok && csCachedFire.LoadCompute(shaderDir + "/cached_fire.comp");

    ok &= csAdvect.LoadCompute(shaderDir + "/fluid_advect.comp");
    ok &= csForces.LoadCompute(shaderDir + "/fluid_forces.comp");
    ok &= csVorticity.LoadCompute(shaderDir + "/fluid_vorticity.comp");
    ok &= csDivergence.LoadCompute(shaderDir + "/fluid_divergence.comp");
    ok &= csJacobi.LoadCompute(shaderDir + "/fluid_jacobi.comp");
    ok &= csProject.LoadCompute(shaderDir + "/fluid_project.comp");
    ok &= csFlame.LoadCompute(shaderDir + "/flame_emission.comp");
    return ok;
}

bool FluidSim::Init(const std::string& shaderDir, bool cachedFire) {
    if (!LoadShaders(shaderDir, cachedFire)) return false;

    if (cachedFire) {
        // Cached frames supply only density. Embers sample a constant zero velocity.
        fieldTex[0] = Create3DTexture(kGridX, kGridY, kGridZ, GL_R16F, GL_CLAMP_TO_EDGE);
        velTex[0] = Create3DTexture(1, 1, 1, GL_RGBA16F, GL_CLAMP_TO_EDGE);
    } else {
        csForces.Use();
        csForces.SetVec3("u_BoxMin", boxMin);
        csForces.SetVec3("u_BoxMax", boxMax);
        for (size_t i = 0; i < hearthCrossLogs.size(); ++i) {
            const auto& wood = hearthCrossLogs[i];
            std::string index = "[" + std::to_string(i) + "]";
            csForces.SetVec3(("u_LogBase" + index).c_str(), wood.base);
            csForces.SetVec3(("u_LogTip" + index).c_str(), wood.tip);
            csForces.SetVec2(("u_LogRadii" + index).c_str(), wood.radius, wood.tipRadius);
        }
        detail3D = Create3DTexture(128, 128, 128, GL_RGBA16F, GL_REPEAT);
        for (int i = 0; i < 2; ++i) {
            velTex[i] = Create3DTexture(kGridX, kGridY, kGridZ, GL_RGBA16F, GL_CLAMP_TO_EDGE);
            fieldTex[i] = Create3DTexture(kGridX, kGridY, kGridZ, GL_RGBA16F, GL_CLAMP_TO_EDGE);
            pressureTex[i] = Create3DTexture(kGridX, kGridY, kGridZ, GL_R16F, GL_CLAMP_TO_EDGE);
        }
        vorticityTex = Create3DTexture(kGridX, kGridY, kGridZ, GL_RGBA16F, GL_CLAMP_TO_EDGE);
        divergenceTex = Create3DTexture(kGridX, kGridY, kGridZ, GL_R16F, GL_CLAMP_TO_EDGE);
    }

    noise3D  = Create3DTexture(128, 128, 128, GL_RGBA16F, GL_REPEAT);
    curl3D   = Create3DTexture(64,  64,  64,  GL_RGBA16F, GL_REPEAT);

    for (auto& light : lightTex)
        light = Create3DTexture(kLightX, kLightY, kLightZ, GL_RGBA16F, GL_CLAMP_TO_EDGE);
    flameTex = Create3DTexture(flameWidth, flameHeight, flameWidth, GL_RGBA16F, GL_CLAMP_TO_EDGE);
    lightSeedTex = Create3DTexture(kLightX, kLightY, kLightZ, GL_RGBA16F, GL_CLAMP_TO_EDGE);
    smokeOpticalDepth = Create3DTexture(transmissionWidth, transmissionHeight, transmissionWidth,
                                      GL_RGBA16F, GL_CLAMP_TO_EDGE);

    glGenTextures(1, &fireLights);
    glBindTexture(GL_TEXTURE_2D, fireLights);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, fireLightColumns, 2, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);

    struct EmberCPU {
        float posLife[4];
        float velMaxLife[4];
        float props[4];
    };
    std::vector<EmberCPU> initEmbers(kMaxEmbers);
    std::mt19937 rng(1337);
    std::uniform_real_distribution<float> dist01(0.0f, 1.0f);
    for (int i = 0; i < kMaxEmbers; ++i) {
        initEmbers[i].posLife[0] = 0.0f;
        initEmbers[i].posLife[1] = -10.0f;
        initEmbers[i].posLife[2] = 0.0f;
        initEmbers[i].posLife[3] = -dist01(rng) * 2.5f;
        initEmbers[i].velMaxLife[0] = 0.0f;
        initEmbers[i].velMaxLife[1] = 1.0f;
        initEmbers[i].velMaxLife[2] = 0.0f;
        initEmbers[i].velMaxLife[3] = 1.0f;
        initEmbers[i].props[0] = 0.008f;
        initEmbers[i].props[1] = 1.0f;
        initEmbers[i].props[2] = dist01(rng) * 1000.0f;
        initEmbers[i].props[3] = 0.0f;
    }

    glGenBuffers(1, &emberSSBO);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, emberSSBO);
    glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(initEmbers.size() * sizeof(EmberCPU)),
                 initEmbers.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    Generate3DNoiseTextures();
    Reset();
    return true;
}

void FluidSim::Generate3DNoiseTextures() {
    csNoiseGen.Use();

    // Mode 0: Primary 128^3 Macro/Mid Cauliflower Worley + Filigree 1
    csNoiseGen.SetInt("u_Mode", 0);
    csNoiseGen.SetInt("u_Size", 128);
    glBindImageTexture(0, noise3D, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glDispatchCompute(128 / 4, 128 / 4, 128 / 4);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

    if (detail3D) {
        csNoiseGen.SetInt("u_Mode", 2);
        glBindImageTexture(0, detail3D, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute(128 / 4, 128 / 4, 128 / 4);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    }

    // Mode 1: 64^3 Divergence-Free 3D Curl Velocity
    csNoiseGen.SetInt("u_Mode", 1);
    csNoiseGen.SetInt("u_Size", 64);
    glBindImageTexture(0, curl3D, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glDispatchCompute(64 / 4, 64 / 4, 64 / 4);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
}

void FluidSim::Reset() {
    auto clear = [](GLuint texture) {
        if (texture) glClearTexImage(texture, 0, GL_RGBA, GL_FLOAT, nullptr);
    };
    for (int i = 0; i < 2; ++i) {
        clear(velTex[i]);
        clear(fieldTex[i]);
        clear(pressureTex[i]);
        clear(lightTex[i]);
    }
    clear(vorticityTex);
    clear(divergenceTex);
    clear(flameTex);
    clear(lightSeedTex);
    clear(fireLights);
    velIdx = fieldIdx = presIdx = 0;
    lightIdx = -1;
}

void FluidSim::UpdateLighting(const SimParams& p, float time) {
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_3D, GetFieldTex());
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_3D, detail3D);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_3D, curl3D);

    csFlame.Use();
    csFlame.SetVec3("fluidMin", boxMin);
    csFlame.SetVec3("fluidMax", boxMax);
    csFlame.SetVec3("flameMin", FlameMin());
    csFlame.SetVec3("flameMax", FlameMax());
    csFlame.SetFloat("time", time);
    csFlame.SetFloat("intensity", p.fireEmission);
    glBindImageTexture(0, flameTex, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glDispatchCompute(DivUp(flameWidth, 4), DivUp(flameHeight, 4), DivUp(flameWidth, 4));
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    UpdateFireLights(p);
}

void FluidSim::UpdateCachedLighting(const SimParams& p, const FireCache& cache, float wind, float fireActivity, float time) {
    const auto min = cache.Min(), max = cache.Max();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_3D, cache.Current());
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_3D, cache.Next());
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_3D, curl3D);
    csCachedFire.Use();
    csCachedFire.SetVec3("cacheMin", min);
    csCachedFire.SetVec3("cacheMax", max);
    csCachedFire.SetFloat("blend", cache.Blend());
    csCachedFire.SetFloat("intensity", p.fireEmission);
    csCachedFire.SetFloat("weatherWind", wind);
    csCachedFire.SetFloat("fireActivity", fireActivity);
    csCachedFire.SetFloat("time", time);

    glBindImageTexture(0, GetFieldTex(), 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_R16F);
    glBindImageTexture(1, flameTex, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    csCachedFire.SetInt("emitFlames", 0);
    csCachedFire.SetVec3("volumeMin", boxMin);
    csCachedFire.SetVec3("volumeMax", boxMax);
    glDispatchCompute(DivUp(kGridX, 4), DivUp(kGridY, 4), DivUp(kGridZ, 4));

    csCachedFire.SetInt("emitFlames", 1);
    csCachedFire.SetVec3("volumeMin", FlameMin());
    csCachedFire.SetVec3("volumeMax", FlameMax());
    glDispatchCompute(DivUp(flameWidth, 4), DivUp(flameHeight, 4), DivUp(flameWidth, 4));
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    UpdateFireLights(p);
}

void FluidSim::UpdateFireLights(const SimParams& p) {
    constexpr GLbitfield imageBarrier = GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_3D, GetFieldTex());

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_3D, flameTex);
    csFireLights.Use();
    csFireLights.SetVec3("flameMin", FlameMin());
    csFireLights.SetVec3("flameMax", FlameMax());
    glBindImageTexture(0, fireLights, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
    glDispatchCompute(fireLightColumns, 1, 1);
    glMemoryBarrier(imageBarrier);

    const int lx = DivUp(kLightX, 4);
    const int ly = DivUp(kLightY, 4);
    const int lz = DivUp(kLightZ, 4);

    csLighting.Use();
    csLighting.SetIVec3("u_LightGridSize", kLightX, kLightY, kLightZ);
    csLighting.SetFloat("u_SmokeDensity", p.smokeDensity);
    csLighting.SetVec3("fluidMin", boxMin);
    csLighting.SetVec3("fluidMax", boxMax);
    csLighting.SetVec3("flameMin", FlameMin());
    csLighting.SetVec3("flameMax", FlameMax());

    csLighting.SetInt("u_Pass", 0);
    glBindImageTexture(0, lightSeedTex, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glDispatchCompute(lx, ly, lz);
    glMemoryBarrier(imageBarrier);

    lightIdx = -1;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_3D, lightSeedTex);
    for (int iter = 0; iter < p.lightBounceIterations; ++iter) {
        csLighting.SetInt("u_Pass", iter + 1);
        int nextL = iter % 2;
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_3D, GetLightTex());
        glBindImageTexture(0, lightTex[nextL], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute(lx, ly, lz);
        glMemoryBarrier(imageBarrier);
        lightIdx = nextL;
    }
}

void FluidSim::UpdateSmokeTransmission(float smokeDensity, float time, Vec3 lightDirection, bool cachedFire) {
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_3D, GetFieldTex());
    glActiveTexture(GL_TEXTURE0 + 5);
    glBindTexture(GL_TEXTURE_3D, noise3D);
    glActiveTexture(GL_TEXTURE0 + 15);
    glBindTexture(GL_TEXTURE_2D, fireLights);
    csSmokeTransmission.Use();
    csSmokeTransmission.SetVec3("fluidMin", boxMin);
    csSmokeTransmission.SetVec3("fluidMax", boxMax);
    csSmokeTransmission.SetVec3("lightDirection", lightDirection);
    csSmokeTransmission.SetFloat("smokeWeight", smokeDensity);
    csSmokeTransmission.SetFloat("fluidTime", time);
    csSmokeTransmission.SetInt("cachedFire", cachedFire ? 1 : 0);
    glBindImageTexture(0, smokeOpticalDepth, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glDispatchCompute(DivUp(transmissionWidth, 4), DivUp(transmissionHeight, 4), DivUp(transmissionWidth, 4));
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
}

void FluidSim::Step(const SimParams& p, float dt, float time) {
    const int gx = DivUp(kGridX, 4);
    const int gy = DivUp(kGridY, 4);
    const int gz = DivUp(kGridZ, 4);

    // 1. MacCormack Advect Velocity
    {
        int nextVel = 1 - velIdx;
        csAdvect.Use();
        csAdvect.SetIVec3("u_GridSize", kGridX, kGridY, kGridZ);
        csAdvect.SetFloat("u_Dt", dt);
        csAdvect.SetFloat("u_Dissipation", 0.992f);
        csAdvect.SetInt("u_IsScalarField", 0);
        csAdvect.SetVec3("u_InvRefGrid", Vec3(1.0f / 96.0f, 1.0f / 112.0f, 1.0f / 96.0f));
        csAdvect.SetFloat("u_CoolingRate", 0.0f);

        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_3D, velTex[velIdx]);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_3D, velTex[velIdx]);
        glBindImageTexture(0, velTex[nextVel], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute(gx, gy, gz);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
        velIdx = nextVel;
    }

    // 2. MacCormack Advect Scalar Fields
    {
        int nextFld = 1 - fieldIdx;
        csAdvect.Use();
        csAdvect.SetIVec3("u_GridSize", kGridX, kGridY, kGridZ);
        csAdvect.SetFloat("u_Dt", dt);
        csAdvect.SetFloat("u_Dissipation", p.dissipation);
        csAdvect.SetInt("u_IsScalarField", 1);
        csAdvect.SetVec3("u_InvRefGrid", Vec3(1.0f / 96.0f, 1.0f / 112.0f, 1.0f / 96.0f));
        csAdvect.SetFloat("u_CoolingRate", p.coolingRate);

        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_3D, velTex[velIdx]);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_3D, fieldTex[fieldIdx]);
        glBindImageTexture(0, fieldTex[nextFld], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute(gx, gy, gz);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
        fieldIdx = nextFld;
    }

    // 3. Combustion, Thermal Buoyancy, Asymmetric Plume Expansion, Wind & Curl Turbulence
    {
        csForces.Use();
        csForces.SetIVec3("u_GridSize", kGridX, kGridY, kGridZ);
        csForces.SetFloat("u_Dt", dt);
        csForces.SetFloat("u_Time", time);
        csForces.SetFloat("u_Buoyancy", p.buoyancy);
        csForces.SetFloat("u_SmokeWeight", p.smokeWeight);
        csForces.SetFloat("u_FireIntensity", p.fireIntensity);
        csForces.SetFloat("u_SmokeProduction", p.smokeProduction);
        csForces.SetVec3("u_Wind", p.wind);
        csForces.SetFloat("u_Turbulence", p.turbulence);

        glBindImageTexture(0, velTex[velIdx], 0, GL_TRUE, 0, GL_READ_WRITE, GL_RGBA16F);
        glBindImageTexture(1, fieldTex[fieldIdx], 0, GL_TRUE, 0, GL_READ_WRITE, GL_RGBA16F);
        glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_3D, noise3D);
        glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_3D, curl3D);
        glDispatchCompute(gx, gy, gz);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    }

    // 4. Vorticity Confinement
    if (p.vorticity > 0.01f) {
        csVorticity.Use();
        csVorticity.SetIVec3("u_GridSize", kGridX, kGridY, kGridZ);
        csVorticity.SetFloat("u_VorticityStrength", p.vorticity);
        csVorticity.SetFloat("u_Dt", dt);

        csVorticity.SetInt("u_Pass", 0);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_3D, velTex[velIdx]);
        glBindImageTexture(0, vorticityTex, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute(gx, gy, gz);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

        int nextVel = 1 - velIdx;
        csVorticity.SetInt("u_Pass", 1);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_3D, velTex[velIdx]);
        glBindImageTexture(0, vorticityTex, 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA16F);
        glBindImageTexture(1, velTex[nextVel], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute(gx, gy, gz);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
        velIdx = nextVel;
    }

    // 5. Divergence
    {
        csDivergence.Use();
        csDivergence.SetIVec3("u_GridSize", kGridX, kGridY, kGridZ);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_3D, velTex[velIdx]);
        glBindImageTexture(0, divergenceTex, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_R16F);
        glDispatchCompute(gx, gy, gz);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    }

    // 6. Jacobi Pressure Poisson Solver
    {
        csJacobi.Use();
        csJacobi.SetIVec3("u_GridSize", kGridX, kGridY, kGridZ);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_3D, divergenceTex);
        for (int iter = 0; iter < p.jacobiIterations; ++iter) {
            int nextP = 1 - presIdx;
            glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_3D, pressureTex[presIdx]);
            glBindImageTexture(0, pressureTex[nextP], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_R16F);
            glDispatchCompute(gx, gy, gz);
            glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
            presIdx = nextP;
        }
    }

    // 7. Divergence-Free Projection
    {
        int nextVel = 1 - velIdx;
        csProject.Use();
        csProject.SetIVec3("u_GridSize", kGridX, kGridY, kGridZ);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_3D, velTex[velIdx]);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_3D, pressureTex[presIdx]);
        glBindImageTexture(0, velTex[nextVel], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute(gx, gy, gz);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
        velIdx = nextVel;
    }

    StepEmbers(p, dt, time);
}

void FluidSim::StepEmbers(const SimParams& p, float dt, float time) {
    if (p.emberCount > 0) {
        csParticles.Use();
        csParticles.SetInt("u_Count", p.emberCount);
        csParticles.SetFloat("u_Dt", dt);
        csParticles.SetFloat("u_Time", time);
        csParticles.SetVec3("u_BoxMin", boxMin);
        csParticles.SetVec3("u_BoxMax", boxMax);
        csParticles.SetVec3("u_Wind", p.wind);
        csParticles.SetFloat("u_FireIntensity", p.fireIntensity);
        csParticles.SetInt("u_Preset", 0);

        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, emberSSBO);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_3D, velTex[velIdx]);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_3D, curl3D);
        glDispatchCompute(DivUp(p.emberCount, 128), 1, 1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    }
}

void FluidSim::Warmup(const SimParams& p, int frames, float& simTime) {
    const float dt = 1.0f / 45.0f;
    for (int i = 0; i < frames; ++i) {
        simTime += dt;
        Step(p, dt, simTime);
    }
    UpdateLighting(p, simTime);
}

void FluidSim::Destroy() {
    auto delTex = [](GLuint& t) { if (t) { glDeleteTextures(1, &t); t = 0; } };
    delTex(noise3D);
    delTex(detail3D);
    delTex(curl3D);
    for (int i = 0; i < 2; ++i) {
        delTex(velTex[i]);
        delTex(fieldTex[i]);
        delTex(pressureTex[i]);
        delTex(lightTex[i]);
    }
    delTex(vorticityTex);
    delTex(divergenceTex);
    delTex(flameTex);
    delTex(fireLights);
    delTex(lightSeedTex);
    delTex(smokeOpticalDepth);
    if (emberSSBO) { glDeleteBuffers(1, &emberSSBO); emberSSBO = 0; }
}
