#include "fluid_sim.h"
#include "fire_cache.h"
#include "landscape.h"
#include "soot_lut.h"
#include <GLFW/glfw3.h>
#include <vector>
#include <random>
#include <cstdio>

static int DivUp(int a, int b) { return (a + b - 1) / b; }
static constexpr int flameWidth = 144, cachedHeight = 168;
static constexpr int fuelWidth = 120, fuelHeight = 70;
static constexpr GLint emptyFlameBounds[] = {
    flameWidth, cachedHeight, flameWidth, -1, -1, -1,
    FluidSim::kGridX, FluidSim::kGridY, FluidSim::kGridZ, -1, -1, -1,
    0, 0, 0, 0, 0, 0, 0, 0, 0 // eight angular bins and the free plume
};
static constexpr GLbitfield bufferUpdateBarrier = 0x00000200; // GL_BUFFER_UPDATE_BARRIER_BIT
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
    if (cachedFire) return ok && csCachedFire.LoadCompute(shaderDir + "/cached_fire.comp")
                              && csSharpen.LoadCompute(shaderDir + "/flame_sharpen.comp");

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
        glBufferSubData = reinterpret_cast<decltype(glBufferSubData)>(glfwGetProcAddress("glBufferSubData"));
        if (!glBufferSubData) return false;
        glGenBuffers(1, &flameBounds);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, flameBounds);
        glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(emptyFlameBounds), nullptr, GL_DYNAMIC_DRAW);
        flameHeight = cachedHeight;
        rawFlame = Create3DTexture(flameWidth, flameHeight, flameWidth, GL_R16F, GL_CLAMP_TO_EDGE);
        fuelTex = Create3DTexture(fuelWidth, fuelHeight, fuelWidth, GL_RGBA16F, GL_CLAMP_TO_EDGE);
        auto lut = soot::buildLut();
        glGenTextures(1, &sootLut);
        glBindTexture(GL_TEXTURE_2D, sootLut);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, int(lut.size()), 1, 0, GL_RGBA, GL_FLOAT, lut.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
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
        for (int i = 0; i < 2; ++i) {
            velTex[i] = Create3DTexture(kGridX, kGridY, kGridZ, GL_RGBA16F, GL_CLAMP_TO_EDGE);
            fieldTex[i] = Create3DTexture(kGridX, kGridY, kGridZ, GL_RGBA16F, GL_CLAMP_TO_EDGE);
            pressureTex[i] = Create3DTexture(kGridX, kGridY, kGridZ, GL_R16F, GL_CLAMP_TO_EDGE);
        }
        vorticityTex = Create3DTexture(kGridX, kGridY, kGridZ, GL_RGBA16F, GL_CLAMP_TO_EDGE);
        divergenceTex = Create3DTexture(kGridX, kGridY, kGridZ, GL_R16F, GL_CLAMP_TO_EDGE);
    }

    // Cached smoke only needs RG. Cached flames use curl directly.
    GLenum noiseFormat = cachedFire ? GL_RG16F : GL_RGBA16F;
    noise3D  = Create3DTexture(128, 128, 128, noiseFormat, GL_REPEAT);
    if (!cachedFire) detail3D = Create3DTexture(128, 128, 128, GL_RGBA16F, GL_REPEAT);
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
    const bool compact = rawFlame != 0;
    csNoiseGen.SetInt("compact", compact);
    auto bindNoise = [compact](GLuint tex) {
        glBindImageTexture(compact ? 1 : 0, tex, 0, GL_TRUE, 0, GL_WRITE_ONLY, compact ? GL_RG16F : GL_RGBA16F);
    };

    // Mode 0: Primary 128^3 Macro/Mid Cauliflower Worley + Filigree 1
    csNoiseGen.SetInt("u_Mode", 0);
    csNoiseGen.SetInt("u_Size", 128);
    bindNoise(noise3D);
    glDispatchCompute(128 / 4, 128 / 4, 128 / 4);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

    if (detail3D) {
        csNoiseGen.SetInt("u_Mode", 2);
        bindNoise(detail3D);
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

void FluidSim::BakeFuel(const std::vector<Vertex>& mesh, const HearthMesh& fuel, GLuint atlas) {
    // One startup readback. Reproduce the repeat/linear sampling of the
    // material noise so that split faces and bark share land.frag's char mask.
    glBindTexture(GL_TEXTURE_3D, atlas);
    GLint n = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_3D, 0, GL_TEXTURE_WIDTH, &n);
    std::vector<float> noise(n * n * n * 2);
    glGetTexImage(GL_TEXTURE_3D, 0, GL_RG, GL_FLOAT, noise.data());
    auto grainAt = [&](Vec3 p, float offset) {
        auto texel = [&](float x) {
            float u = x + offset;
            return (u - floorf(u)) * n - .5f;
        };
        Vec3 q{texel(p.x), texel(p.y), texel(p.z)};
        int x = int(floorf(q.x)), y = int(floorf(q.y)), z = int(floorf(q.z));
        auto sample = [&](int i, int j, int k) {
            return noise[2 * ((((k+n)%n * n + (j+n)%n) * n) + (i+n)%n) + 1];
        };
        auto row = [&](int j, int k) {
            float a = sample(x,j,k);
            return a + (sample(x+1,j,k) - a) * (q.x-x);
        };
        auto plane = [&](int k) {
            float a = row(y,k);
            return a + (row(y+1,k) - a) * (q.y-y);
        };
        float a = plane(z);
        return a + (plane(z+1) - a) * (q.z-z);
    };
    auto ramp = [](float lo, float hi, float x) {
        float t = std::clamp((x-lo)/(hi-lo), 0.f, 1.f);
        return t*t*(3.f - 2.f*t);
    };

    constexpr int w = fuelWidth, h = fuelHeight;
    constexpr float dx = 2.4f / w;
    struct Cell { float solid, source, gas, shell; };
    std::vector<Cell> cells(w*h*w);
    auto at = [&](int x, int y, int z) -> Cell& { return cells[(z*h+y)*w+x]; };

    // Sample each triangle at sub-cell spacing. Mark a closed conservative
    // surface and release gas only on its outward, heat-exposed side.
    for (size_t i = fuel.coals; i < fuel.end; i += 3) {
        const Vertex& a = mesh[i];
        const Vertex& b = mesh[i+1];
        const Vertex& c = mesh[i+2];
        bool coal = i < fuel.logs;
        float span = std::max({Length(a.position-b.position), Length(b.position-c.position),
                               Length(c.position-a.position)});
        int steps = std::max(1, int(ceilf(span * 2.5f / dx)));
        for (int j = 0; j <= steps; ++j)
        for (int k = 0; k <= steps-j; ++k) {
            float u = float(j)/steps, v = float(k)/steps, t = 1.f-u-v;
            Vec3 p = a.position*t + b.position*u + c.position*v;
            Vec3 normal = Normalize(a.normal*t + b.normal*u + c.normal*v);
            float r = hypotf(p.x,p.z);
            float exposed = ramp(.02f,.55f,normal.y) * (1.f-ramp(.43f,.69f,r));
            float cold = 0.f;
            if (!coal) {
                float tint = a.variation*t + b.variation*u + c.variation*v;
                float facing = Dot(normal, Normalize({-p.x+.0001f,.2601f,-p.z+.0001f}));
                float soot = grainAt(p*1.34f, tint), grain = grainAt(p*6.7f, -tint);
                float heat = 1.f-ramp(.13f,1.02f,r+.22f*(soot-.5f));
                float mask = heat*(.82f+.48f*ramp(-.38f,.57f,facing)) +
                             .64f*(soot-.5f)+.38f*(grain-.5f)+.14f*tint;
                // Only the charred face of a log can start a new path. Hot ends
                // near the apex can vent upwards, cold radial faces cannot.
                exposed = ramp(-.06f,.48f,facing)*ramp(.36f,.70f,mask)*(1.f-ramp(.56f,.78f,r));
                float outward = 1.f - ramp(-.42f,-.02f,facing);
                float outerButt = ramp(.74f,.94f,r) * (1.f - ramp(.26f,.52f,p.y));
                cold = std::max(outward * (1.f - ramp(.48f,.78f,mask)) * ramp(.46f,.72f,r), outerButt);
            }
            Vec3 q = (p + Vec3{1.2f,0,1.2f})/dx - Vec3{.5f,.5f,.5f};
            int cx = int(roundf(q.x)), cy = int(roundf(q.y)), cz = int(roundf(q.z));
            for (int z = std::max(0,cz-2); z <= std::min(w-1,cz+2); ++z)
            for (int y = std::max(0,cy-2); y <= std::min(h-1,cy+2); ++y)
            for (int x = std::max(0,cx-2); x <= std::min(w-1,cx+2); ++x) {
                Vec3 d{x-q.x,y-q.y,z-q.z};
                float d2 = Dot(d,d);
                if (d2 > 4.41f) continue;
                Cell& m = at(x,y,z);
                if (d2 <= .52f) m.solid = 1.f;
                float side = Dot(d,normal);
                if (side < 0.f) continue;
                // Tight outer bark skin (~3 cm) protects front unburned wood without choking base gaps.
                m.shell = std::max(m.shell,cold*(1.f-ramp(.55f,1.65f,d2)));
                m.source = std::max(m.source,exposed*ramp(.08f,.60f,side)*(1.f-ramp(1.12f,2.56f,d2)));
            }
        }
    }
    // Flood the connected air, leaving enclosed wood and coal solid.
    std::vector<int> queue{0};
    cells[0].solid = -1.f;
    for (size_t i = 0; i < queue.size(); ++i) {
        int id = queue[i], x = id%w, y = (id/w)%h, z = id/(w*h);
        auto visit = [&](int next) {
            if (cells[next].solid == 0.f) {
                cells[next].solid = -1.f;
                queue.push_back(next);
            }
        };
        if (x>0) visit(id-1);
        if (x<w-1) visit(id+1);
        if (y>0) visit(id-w);
        if (y<h-1) visit(id+w);
        if (z>0) visit(id-w*h);
        if (z<w-1) visit(id+w*h);
    }
    for (Cell& m : cells) {
        m.solid = m.solid < 0.f ? 0.f : 1.f;
        m.source *= (1.f-m.solid)*(1.f-m.shell);
    }

    // Backtrace one layer at a time towards the *outside* of the pile.
    // Blend in lateral gas from open neighbors to wrap around blocked vents.
    for (int y = 1; y < h; ++y)
    for (int z = 1; z < w-1; ++z)
    for (int x = 1; x < w-1; ++x) {
        Cell& m = at(x,y,z);
        if (m.solid || m.shell >= 1.f) continue;
        // Follow the inward slope of the split logs, easing into the
        // nearly vertical column above the crown.
        float shift = dx * (1.05f - .82f*ramp(.36f,1.05f,y*dx));
        float sx = (x+.5f-w*.5f)*shift, sz = (z+.5f-w*.5f)*shift;
        int i = sx < 0 ? -1 : 1, k = sz < 0 ? -1 : 1;
        float u = std::min(1.f,fabsf(sx)), v = std::min(1.f,fabsf(sz));
        auto below = [&](int a, int b) { return at(x+a,y-1,z+b).gas; };
        float incoming = (1.f-v)*((1.f-u)*below(0,0)+u*below(i,0))
                       + v*((1.f-u)*below(0,k)+u*below(i,k));
        float edge = std::max({below(i,0),below(-i,0),below(0,k),below(0,-k)});
        // Gas deflected by a solid can travel along an open side of the log.
        float blocked = std::max({at(x+i,y-1,z).solid, at(x,y-1,z+k).solid, at(x,y-1,z).solid});
        float lateral = (.86f + .12f*blocked)*edge;
        m.gas = std::max(m.source, .989f*std::max(incoming,lateral)*(1.f-m.shell));
    }
    glBindTexture(GL_TEXTURE_3D, fuelTex);
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, w, h, w, GL_RGBA, GL_FLOAT, cells.data());
    glBindTexture(GL_TEXTURE_3D, 0);
}

void FluidSim::UpdateCachedLighting(const SimParams& p, const FireCache& cache, float wind, float fireActivity, float time) {
    // The cache pass bounds nonempty flame texels for the ray marcher on the GPU.
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, flameBounds);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(emptyFlameBounds), emptyFlameBounds);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, flameBounds);

    const auto min = cache.Min(), max = cache.Max();
    for (int i = 0; i < 4; ++i) {
        glActiveTexture(GL_TEXTURE0 + 4 + i);
        glBindTexture(GL_TEXTURE_3D, cache.Sample(i));
    }
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_3D, curl3D);
    glActiveTexture(GL_TEXTURE0 + 3);
    glBindTexture(GL_TEXTURE_3D, fuelTex);
    csCachedFire.Use();
    csCachedFire.SetVec3("cacheMin", min);
    csCachedFire.SetVec3("cacheMax", max);
    csCachedFire.SetFloat("blend", cache.Blend());
    csCachedFire.SetFloat("weatherWind", wind);
    csCachedFire.SetFloat("fireActivity", fireActivity);
    // Expand the ray-march and light integration bounds for tall flames.
    // Small fires keep the original grid around the fuel and the wood.
    const float plumeScale = 1.f + .76f * (fireActivity - 1.f);
    cachedTop = 3.12f * (plumeScale > 1.f ? plumeScale : 1.f);
    csCachedFire.SetFloat("plumeScale", plumeScale);
    csCachedFire.SetFloat("time", time);
    float dt = time - previousFlameTime;
    bool continuous = previousFlameTime >= 0.f && dt > 0.f && dt < .10f && fireActivity > 0.f;
    csCachedFire.SetVec2("persistence", continuous ? expf(-dt / .035f) : 0.f,
                                       continuous ? expf(-dt / .012f) : 0.f);
    previousFlameTime = fireActivity > 0.f ? time : -1.f;

    glBindImageTexture(0, GetFieldTex(), 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_R16F);
    glBindImageTexture(1, rawFlame, 0, GL_TRUE, 0, GL_READ_WRITE, GL_R16F);
    csCachedFire.SetInt("emitFlames", 0);
    csCachedFire.SetVec3("volumeMin", boxMin);
    csCachedFire.SetVec3("volumeMax", boxMax);
    glDispatchCompute(DivUp(kGridX, 4), DivUp(kGridY, 4), DivUp(kGridZ, 4));

    csCachedFire.SetInt("emitFlames", 1);
    csCachedFire.SetVec3("volumeMin", FlameMin());
    csCachedFire.SetVec3("volumeMax", FlameMax());
    glDispatchCompute(DivUp(flameWidth, 4), DivUp(flameHeight, 4), DivUp(flameWidth, 4));
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT |
                    GL_SHADER_STORAGE_BARRIER_BIT | bufferUpdateBarrier);
    csSharpen.Use();
    csSharpen.SetFloat("power", p.fireEmission * fireActivity);
    csSharpen.SetVec3("volumeMin", FlameMin());
    csSharpen.SetVec3("volumeMax", FlameMax());
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_3D, rawFlame);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, sootLut);
    // The only inter-group dependency is the completed layer immediately
    // below. A workgroup barrier alone cannot order these image reads.
    glBindImageTexture(0, flameTex, 0, GL_TRUE, 0, GL_READ_WRITE, GL_RGBA16F);
    GLint layer = glGetUniformLocation(csSharpen.id, "layer");
    for (int y = 0; y < flameHeight; ++y) {
        glUniform1i(layer, y);
        glDispatchCompute(DivUp(flameWidth, 8), DivUp(flameWidth, 8), 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    }
    glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT);
    UpdateFireLights(p);
}

void FluidSim::UpdateFireLights(const SimParams& p) {
    constexpr GLbitfield imageBarrier = GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_3D, GetFieldTex());

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_3D, flameTex);
    csFireLights.Use();
    csFireLights.SetInt("cachedFire", rawFlame != 0);
    csFireLights.SetVec3("flameMin", FlameMin());
    csFireLights.SetVec3("flameMax", FlameMax());
    glBindImageTexture(0, fireLights, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
    glDispatchCompute(fireLightColumns, 1, 1);
    glMemoryBarrier(imageBarrier);

    const int lx = DivUp(kLightX, 4);
    const int ly = DivUp(kLightY, 4);
    const int lz = DivUp(kLightZ, 4);

    csLighting.Use();
    csLighting.SetInt("cachedFire", rawFlame != 0);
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
    delTex(rawFlame);
    delTex(sootLut);
    delTex(fuelTex);
    delTex(fireLights);
    delTex(lightSeedTex);
    delTex(smokeOpticalDepth);
    if (flameBounds) { glDeleteBuffers(1, &flameBounds); flameBounds = 0; }
    if (emberSSBO) { glDeleteBuffers(1, &emberSSBO); emberSSBO = 0; }
}
