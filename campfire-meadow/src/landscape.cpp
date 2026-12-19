#include "landscape.h"
#include <fstream>
#include <stdexcept>
#include <cstdint>
#include <array>
#include <random>
#include <algorithm>
#include <cmath>
#include <limits>

const std::array<HearthLog, 3> hearthCrossLogs{{
    {{-.84f, .18f, -.44f}, {.68f, .27f, -.18f}, .12f, .145f, .02f, 32, 12},
    {{-.52f, .19f, .64f}, {.72f, .24f, -.38f}, .11f, .135f, -.02f, 32, 12},
    {{.35f, .16f, -.72f}, {-.48f, .38f, .52f}, .095f, .115f, .015f, 28, 10},
}};

const std::array<RainBasin, 3> rainBasins{{
    {-1.27f, -2.46f, .93f, .60f, -.39f},
    { 2.05f, -1.32f, .76f, .52f,  .60f},
    { 1.63f,  2.39f, .86f, .45f,  .32f},
}};

namespace {
std::vector<float> mountainHeights;
unsigned mountainWidth = 0, mountainDepth = 0;
constexpr float mountainElevationRange = 96.f;

float measuredMountainHeight(float x, float z) {
    float u = std::clamp((x + mountainHalfSpan) / (2.f * mountainHalfSpan), 0.f, 1.f) *
              float(mountainWidth - 1);
    float v = std::clamp((z + mountainHalfSpan) / (2.f * mountainHalfSpan), 0.f, 1.f) *
              float(mountainDepth - 1);
    unsigned i = std::min(unsigned(u), mountainWidth - 2);
    unsigned j = std::min(unsigned(v), mountainDepth - 2);
    size_t index = size_t(j) * mountainWidth + i;
    float a = u - float(i);
    float b = v - float(j);
    float near = mountainHeights[index] * (1.f - a) + mountainHeights[index + 1] * a;
    index += mountainWidth;
    float far = mountainHeights[index] * (1.f - a) + mountainHeights[index + 1] * a;
    return near * (1.f - b) + far * b;
}

constexpr float pi = 3.14159265f;

float smooth(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

float mountainBlend(float x, float z) {
    if (mountainHeights.empty()) return 0.f;
    float front = z + .23f * std::min(fabsf(x), 100.f);
    return smooth(52.f, 101.f, front) * smooth(39.f, 55.f, z);
}

// Estimate the skylight hidden by surrounding ridges once per terrain vertex.
// Compare the horizon with the local tangent so a planar incline stays open.
float ridgeOcclusion(float x, float z, Vec3 n) {
    constexpr float d = .70710678f;
    constexpr float directions[][2] = {{1,0},{d,d},{0,1},{-d,d},{-1,0},{-d,-d},{0,-1},{d,-d}};
    float y = measuredMountainHeight(x, z);
    float blocked = 0.f;
    for (const auto& dir : directions) {
        float horizon = 0.f;
        for (float r : {1.f, 2.5f, 6.f, 14.f, 32.f})
            horizon = std::max(horizon, (measuredMountainHeight(x + dir[0] * r, z + dir[1] * r) - y) / r);
        float tangent = -(dir[0] * n.x + dir[1] * n.z) / std::max(n.y, .1f);
        blocked += std::max(0.f, horizon / sqrtf(1.f + horizon * horizon)
                                  - std::max(0.f, tangent) / sqrtf(1.f + tangent * tangent));
    }
    return blocked / 8.f;
}

float basinDistance(const RainBasin& basin, float x, float z) {
    float dx = x - basin.x, dz = z - basin.z;
    float c = cosf(basin.angle), s = sinf(basin.angle);
    return hypotf((c * dx + s * dz) / basin.width, (c * dz - s * dx) / basin.depth);
}

float cell(int x, int z) {
    uint32_t h = uint32_t(x) * 1597334677u + uint32_t(z) * 3812015801u;
    h = (h ^ (h >> 16)) * 2246822519u;
    return float(h ^ (h >> 13)) / 4294967295.f;
}

float noise(float x, float z) {
    int i = int(floorf(x)), j = int(floorf(z));
    float u = smooth(0, 1, x - i), v = smooth(0, 1, z - j);
    return (1.f - v) * ((1.f - u) * cell(i, j) + u * cell(i + 1, j))
         + v * ((1.f - u) * cell(i, j + 1) + u * cell(i + 1, j + 1));
}

float fbm(float x, float z) {
    return .52f * noise(x, z)
         + .26f * noise(x * 2.07f + 5.1f, z * 2.07f - 1.3f)
         + .13f * noise(x * 4.21f - 2.4f, z * 4.21f + 3.7f)
         + .06f * noise(x * 8.53f + 7.2f, z * 8.53f + 4.9f)
         + .03f * noise(x * 16.9f - 3.1f, z * 16.9f - 6.2f);
}

// Sharp Alpine ridged multifractal for jagged peaks, arêtes, and glacial couloirs
float ridgedFbm(float x, float z) {
    float sum = 0.f, amp = .54f, freq = 1.f, weight = 1.f;
    for (int i = 0; i < 5; ++i) {
        float n = 1.f - fabsf(2.f * noise(x * freq + i * 7.31f, z * freq - i * 4.19f) - 1.f);
        n = n * n * weight;
        weight = std::clamp(n * 1.85f, 0.f, 1.f);
        sum += n * amp;
        float nx = x * .80f - z * .60f;
        float nz = x * .60f + z * .80f;
        x = nx; z = nz;
        freq *= 2.06f;
        amp *= .48f;
    }
    return sum;
}

Vec3 surfaceNormal(float x, float z) {
    float r = hypotf(x, z);
    float e = r < 20.f ? .14f : (r < 70.f ? .28f : .39f);
    return Normalize({
        groundHeight(x - e, z) - groundHeight(x + e, z),
        2.f * e,
        groundHeight(x, z - e) - groundHeight(x, z + e)
    });
}

// Material IDs matched in shaders/land.frag
enum Material {
    Earth = 0,
    Grass = 1,
    Needles = 2,
    Trunk = 3,
    Stone = 4,
    Firewood = 5,
    EndGrain = 6,
    Coal = 7,
    GrassSeed = 8,
    // 9 is Stone Fire Pit photogrammetry mesh (loaded in main.cpp)
    AshBed = 10,
    SplitWood = 11,
    MossRock = 12,
    FirBark = 13,
    FirNeedles = 14,
    ForbLeaf = 15,
    Petal = 16,
    FlowerDisk = 17,
    DistantConifer = 18,
    MatureFirBark = 19,
    SageStem = 25,
    SageLeaf = 26,
    ForbStem = 27,
    FallenLeaf = 28,
    Gravel = 29,
    RootBark = 30,
    Broadleaf = 31,
    DriftingLeaf = 32,
    AutumnLitter = 33,
    FloweringLeaf = 34,
    Blossom = blossomMaterial,
    DriftingPetal = 36,
    FallenPetal = 37,
    Duff = 38
};

struct RockVertex {
    Vec3 position, normal;
    float u, v;
};

std::vector<std::vector<RockVertex>> loadScannedRocks(const std::filesystem::path& path) {
    if (path.empty()) return {};
    std::ifstream file(path, std::ios::binary);
    std::uint32_t count = 0;
    if (!file.read(reinterpret_cast<char*>(&count), sizeof(count)) || !count || count > 16)
        throw std::runtime_error("Invalid scanned rocks");
    std::vector<std::vector<RockVertex>> rocks(count);
    static_assert(sizeof(RockVertex) == 8 * sizeof(float));
    for (auto& rock : rocks) {
        std::uint32_t vertices = 0;
        file.read(reinterpret_cast<char*>(&vertices), sizeof(vertices));
        if (!file || !vertices || vertices % 3 || vertices > 500000)
            throw std::runtime_error("Invalid scanned rock vertex count");
        rock.resize(vertices);
        if (!file.read(reinterpret_cast<char*>(rock.data()), std::streamsize(rock.size() * sizeof(RockVertex))))
            throw std::runtime_error("Incomplete scanned rock");
        for (const auto& vertex : rock) {
            const auto& p = vertex.position;
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
                throw std::runtime_error("Invalid scan position");
        }
    }
    return rocks;
}

struct FirPart {
    int material = FirBark;
    std::vector<RockVertex> vertices;
    std::vector<std::uint32_t> indices;
};
using FirModel = std::vector<FirPart>;

std::vector<FirModel> loadFirs(const std::filesystem::path& path) {
    if (path.empty()) return {};
    std::ifstream file(path, std::ios::binary);
    std::array<char, 4> magic{};
    std::uint32_t count = 0;
    file.read(magic.data(), magic.size());
    file.read(reinterpret_cast<char*>(&count), sizeof(count));
    bool mature = magic == std::array<char, 4>{'F', 'I', 'R', '2'};
    if (!file || (!mature && magic != std::array<char, 4>{'F', 'I', 'R', '1'}) || count != (mature ? 3u : 2u))
        throw std::runtime_error("Invalid fir model header");
    std::vector<FirModel> models(count);
    for (auto& fir : models) {
        std::uint32_t sections = 2;
        if (mature) file.read(reinterpret_cast<char*>(&sections), sizeof(sections));
        if (!file || sections == 0 || sections > 6) throw std::runtime_error("Invalid fir material groups");
        fir.resize(sections);
        for (std::uint32_t m = 0; m < sections; ++m) {
            auto& part = fir[m];
            std::uint32_t material = m;
            if (mature) file.read(reinterpret_cast<char*>(&material), sizeof(material));
            if (!file || material >= 6) throw std::runtime_error("Invalid fir material");
            part.material = (mature ? MatureFirBark : FirBark) + int(material);
            std::uint32_t sizes[2]{};
            file.read(reinterpret_cast<char*>(sizes), sizeof(sizes));
            if (!file || !sizes[0] || !sizes[1] || sizes[1] % 3 || sizes[0] > 500000 || sizes[1] > 750000)
                throw std::runtime_error("Invalid fir mesh size");
            part.vertices.resize(sizes[0]);
            part.indices.resize(sizes[1]);
            file.read(reinterpret_cast<char*>(part.vertices.data()), std::streamsize(sizes[0]) * sizeof(RockVertex));
            file.read(reinterpret_cast<char*>(part.indices.data()), std::streamsize(sizes[1]) * sizeof(std::uint32_t));
            if (!file || *std::max_element(part.indices.begin(), part.indices.end()) >= sizes[0])
                throw std::runtime_error("Invalid fir mesh indices");
        }
    }
    return models;
}

// Rasterize the root paths once during construction. The same footprint
// controls the soil profile, leaf litter and where plants can take hold.
// The grid is transient and never needs a GPU texture or a per-frame pass.
struct RootBed {
    // The camera can reach the corners of the square and look past its edge.
    // Leave space for the longest roots beyond the last detailed trunk.
    static constexpr float treeLimit = walkHalfExtent + 6.f, halfSpan = treeLimit + 2.f;
    static constexpr int scale = 40, half = int(halfSpan*scale), size = half*2+1;
    static bool covers(float x, float z) {
        return std::max(fabsf(x), fabsf(z)) <= treeLimit;
    }
    struct Sample { unsigned char bank, contact; };
    std::vector<Sample> cells = std::vector<Sample>(size*size);

    void stamp(Vec3 center, float radius, float reach, float strength) {
        float cx = half + scale*center.x, cz = half + scale*center.z;
        int extent = int(reach*scale) + 1;
        for (int z = std::max(0, int(cz)-extent); z <= std::min(size-1, int(cz)+extent); ++z) {
            for (int x = std::max(0, int(cx)-extent); x <= std::min(size-1, int(cx)+extent); ++x) {
                float dx = x-cx, dz = z-cz;
                float d = sqrtf(dx*dx + dz*dz) / scale;
                if (d >= reach) continue;
                auto& cell = cells[z*size + x];
                float bank = strength*smooth(reach, radius*.50f, d);
                float contact = smooth(radius + .086f, radius*.53f, d)*std::min(1.f, strength*1.7f);
                cell.bank = std::max(cell.bank, static_cast<unsigned char>(255.f*bank+.5f));
                cell.contact = std::max(cell.contact, static_cast<unsigned char>(255.f*contact+.5f));
            }
        }
    }

    // Fill a continuous band even when adjacent wood samples are far apart.
    void trace(Vec3 from, Vec3 to, float radius, float strength) {
        if (strength <= 0.f) return;
        int steps = std::max(1, int(ceilf(Length(to-from)*scale*.70f)));
        for (int i = 1; i <= steps; ++i)
            stamp(from + (to-from)*(float(i)/steps), radius, .12f+radius*2.2f, strength);
    }

    struct Soil {
        float bank, contact;
        float lift(float x, float z) const {
            if (!bank) return 0.f;
            return bank*(.006f + .018f*noise(6.5f*x, 6.5f*z)) + .003f*contact;
        }
    };
    Soil sample(float x, float z) const {
        float u = half + x*scale, v = half + z*scale;
        if (u < 0 || v < 0 || u >= size-1 || v >= size-1) return {};
        const Sample* p = &cells[int(v)*size + int(u)];
        u -= int(u); v -= int(v);
        auto interpolate = [&](unsigned char Sample::*field) {
            float a = (1.f-u)*(p[0].*field) + u*(p[1].*field);
            float b = (1.f-u)*(p[size].*field) + u*(p[size+1].*field);
            return ((1.f-v)*a + v*b) / 255.f;
        };
        return {interpolate(&Sample::bank), interpolate(&Sample::contact)};
    }
};

struct Builder {
    RootBed bed;
    struct Plant { size_t first, end; Vec3 base; };
    std::vector<Plant> meadowPlants;
    std::vector<Vertex> v;
    std::vector<TreeWindRange> trees;
    std::vector<float> clearingAxis, clearingHeights;
    std::mt19937 rng{9461};

    float random(float a = 0.f, float b = 1.f) {
        return a + (b - a) * std::generate_canonical<float, 24>(rng);
    }

    Vertex vert(Vec3 p, Vec3 n, int mat, float tint, float u = 0.f, float w = 0.f) {
        return {p, n, u, w, float(mat), tint};
    }

    void tri(Vertex a, Vertex b, Vertex c) {
        v.push_back(a);
        v.push_back(b);
        v.push_back(c);
    }

    std::vector<float> terrainGrid() {
        std::vector<float> axis{0.f};
        for (float x = 0.f; x < 245.f;) {
            if (x < 9.f)       x += .16f;
            else if (x < 24.f) x += .58f;
            else if (x < 72.f) x += 1.05f;
            else if (x < 155.f) x += 1.45f;
            else               x += 2.05f;
            axis.push_back(x);
        }
        auto positive = axis;
        for (size_t i = 1; i < positive.size(); ++i) axis.push_back(-positive[i]);
        std::sort(axis.begin(), axis.end());
        // Keep the actual terrain grid under the walkable forest. The analytic
        // ground function can differ from the rendered triangles by centimetres.
        for (float x : axis) if (fabsf(x) < RootBed::halfSpan + 2.f) clearingAxis.push_back(x);
        for (float z : clearingAxis)
            for (float x : clearingAxis)
                clearingHeights.push_back(groundHeight(x, z));
        return axis;
    }

    Vertex raisedSoil(Vertex p) const {
        if (p.u <= 0.f) return p;
        float x = p.position.x, z = p.position.z;
        auto lift = [&](float dx, float dz) {
            return bed.sample(x+dx,z+dz).lift(x+dx,z+dz);
        };
        constexpr float e = .035f;
        p.position.y += RootBed::Soil{p.u,p.variation}.lift(x,z);
        Vec3 slope{lift(-e,0)-lift(e,0),0,lift(0,-e)-lift(0,e)};
        p.normal = Normalize(p.normal + slope*(.5f/e));
        return p;
    }

    // Neighbours request identical splits on their common edge. The new
    // internal edge inherits one level less, even on long thin triangles.
    void soilTriangle(Vertex a, Vertex b, Vertex c, int ab, int bc, int ca) {
        auto midpoint = [&](const Vertex& start, const Vertex& end) {
            Vec3 p = (start.position+end.position)*.5f;
            auto soil = bed.sample(p.x,p.z);
            return vert(p, Normalize(start.normal+end.normal), Earth, soil.contact, soil.bank);
        };
        if (ab && bc && ca) {
            auto d = midpoint(a,b), e = midpoint(b,c), f = midpoint(c,a);
            int level = std::min({ab,bc,ca})-1;
            soilTriangle(a,d,f,ab-1,level,ca-1);
            soilTriangle(b,e,d,bc-1,level,ab-1);
            soilTriangle(c,f,e,ca-1,level,bc-1);
            return soilTriangle(d,e,f,level,level,level);
        }
        if (ab || bc || ca) {
            if (bc > ab && bc >= ca) return soilTriangle(b,c,a,bc,ca,ab);
            if (ca > ab) return soilTriangle(c,a,b,ca,ab,bc);
            auto m = midpoint(a,b);
            soilTriangle(a,m,c,ab-1,ab-1,ca);
            soilTriangle(m,b,c,ab-1,bc,ab-1);
            return;
        }
        tri(raisedSoil(a),raisedSoil(b),raisedSoil(c));
    }

    int soilLevels(const Vertex& a, const Vertex& b) const {
        Vec3 p = (a.position+b.position)*.5f;
        if (std::max({a.u,b.u,bed.sample(p.x,p.z).bank}) == 0.f) return 0;
        float dist = hypotf(p.x,p.z);
        float spacing = dist < 12.f ? .062f : dist < 20.f ? .133f : .226f;
        Vec3 delta = b.position-a.position;
        int levels = 0;
        for (float length = hypotf(delta.x,delta.z); length > spacing && levels<3; length *= .5f) ++levels;
        return levels;
    }

    void terrain(const std::vector<float>& axis) {
        constexpr float detailSpacing = .62f;
        std::vector<float> mountainColumns{axis.front()};
        std::vector<size_t> coarseColumns{0};
        for (size_t i = 1; i < axis.size(); ++i) {
            float width = axis[i] - axis[i - 1];
            int segments = int(ceilf(width / detailSpacing));
            for (int j = 1; j < segments; ++j)
                mountainColumns.push_back(axis[i - 1] + width * float(j) / segments);
            mountainColumns.push_back(axis[i]);
            coarseColumns.push_back(mountainColumns.size() - 1);
        }

        auto row = [&](std::vector<Vertex>& vertices, float z, const std::vector<float>& columns) {
            vertices.clear();
            for (float x : columns) {
                Vec3 n = surfaceNormal(x, z);
                float survey = mountainBlend(x, z);
                // Soil and mountain survey data occupy disjoint patches. Use
                // the sign to distinguish them even at the forest corners.
                auto soil = bed.sample(x,z);
                float ridge = survey > 0.f ? survey * ridgeOcclusion(x, z, n) : 0.f;
                vertices.push_back(vert({x, groundHeight(x,z), z}, n, Earth,
                                        soil.contact - survey, soil.bank - ridge, 0.f));
            }
        };
        std::vector<Vertex> near, far;
        near.reserve(mountainColumns.size());
        far.reserve(mountainColumns.size());
        row(near, axis.front(), axis);
        bool previousIsFine = false;
        for (size_t i = 1; i < axis.size(); ++i) {
            bool fine = mountainWidth > 512 && axis[i] >= 76.f;
            float depth = axis[i] - axis[i - 1];
            int steps = previousIsFine ? int(ceilf(depth / detailSpacing)) : 1;
            for (int j = 1; j <= steps; ++j) {
                float z = j == steps ? axis[i] : axis[i - 1] + depth * float(j) / steps;
                row(far, z, fine ? mountainColumns : axis);
                if (fine && !previousIsFine) {
                    // Join the two resolutions fan by fan. The shared boundary has no T-junctions.
                    for (size_t k = 0; k + 1 < near.size(); ++k) {
                        for (size_t m = coarseColumns[k]; m < coarseColumns[k + 1]; ++m)
                            tri(near[k], far[m], far[m + 1]);
                        tri(near[k], far[coarseColumns[k + 1]], near[k + 1]);
                    }
                } else {
                    for (size_t k = 0; k + 1 < near.size(); ++k) {
                        if (fabsf(near[k].position.x) < RootBed::halfSpan && fabsf(near[k].position.z) < RootBed::halfSpan) {
                            const Vertex& a = near[k], &b = far[k], &c = near[k+1], &d = far[k+1];
                            int diagonal = soilLevels(b,c);
                            soilTriangle(a,b,c,soilLevels(a,b),diagonal,soilLevels(c,a));
                            soilTriangle(c,b,d,diagonal,soilLevels(b,d),soilLevels(d,c));
                        } else {
                            tri(near[k], far[k], near[k + 1]);
                            tri(near[k + 1], far[k], far[k + 1]);
                        }
                    }
                }
                near.swap(far);
                previousIsFine = fine;
            }
        }
    }

    float clearingHeight(float x, float z) const {
        const auto& axis = clearingAxis;
        if (x <= axis.front() || z <= axis.front() || x >= axis.back() || z >= axis.back())
            return groundHeight(x, z);
        auto cellIndex = [&](float p) {
            return size_t(std::upper_bound(axis.begin(), axis.end(), p) - axis.begin() - 1);
        };
        size_t i = cellIndex(x), j = cellIndex(z), row = axis.size();
        float u = (x - axis[i]) / (axis[i+1] - axis[i]);
        float w = (z - axis[j]) / (axis[j+1] - axis[j]);
        const float* h = clearingHeights.data() + j * row + i;
        if (u + w <= 1.f) return h[0]*(1.f-u-w) + h[1]*u + h[row]*w;
        return h[row+1]*(u+w-1.f) + h[1]*(1.f-w) + h[row]*(1.f-u);
    }

    void canopyOcclusion(size_t terrainStart) {
        // Accumulate overlapping crowns on a half-metre grid for sky visibility
        // and needle litter. Direct sunlight still uses the moving shadow map.
        constexpr int half = 256, size = 2 * half + 1;
        std::vector<float> cover(size * size);
        for (const auto& tree : trees) {
            if (tree.height < 2.f) continue;
            float cx = half + tree.root.x * 2.f, cz = half + tree.root.z * 2.f;
            float r = tree.height * .91f;
            for (int z = std::max(0, int(cz - r)); z <= std::min(size - 1, int(cz + r)); ++z) {
                for (int x = std::max(0, int(cx - r)); x <= std::min(size - 1, int(cx + r)); ++x) {
                    float dx = x - cx, dz = z - cz;
                    float t = std::max(0.f, 1.f - (dx * dx + dz * dz) / (r * r));
                    float& shade = cover[z * size + x];
                    shade += (1.f - shade) * .80f * t * t;
                }
            }
        }
        for (size_t i = terrainStart; i < v.size(); ++i) {
            auto& point = v[i];
            float u = half + point.position.x * 2.f, w = half + point.position.z * 2.f;
            if (u < 0.f || u >= size-1 || w < 0.f || w >= size-1) continue;
            const float* p = &cover[int(w)*size + int(u)];
            u -= int(u); w -= int(w);
            point.v = ((1.f-u)*p[0]+u*p[1])*(1.f-w) + ((1.f-u)*p[size]+u*p[size+1])*w;
        }
    }

    // Organic, bark-sculpted curved log/trunk with optional caps
    void log(Vec3 a, Vec3 b, float radius, float endRadius, int mat, int sides = 14, int segs = 1,
             float bend = 0.f, float buriedStem = 0.f) {
        Vec3 axis = Normalize(b - a);
        Vec3 side = Normalize(Cross(axis, fabsf(axis.y) > .9f ? Vec3{1, 0, 0} : Vec3{0, 1, 0}));
        Vec3 up = Cross(axis, side);
        float offset = random(), length = Length(b - a);
        float knotPhase = random(0.f, 6.28f);
        // Two rings form a fluted base on distant stems. The upper ring
        // rejoins the original taper, the lower one sits just above grade.
        const float flare = buriedStem > 0.f ? (buriedStem + 3.f*radius) / length : 0.f;
        if (flare > 0.f) segs += 2;
        const bool firewood = mat == Firewood;
        if (firewood) {
            float roll = (offset - .5f) * 2.1f;
            side = side * cosf(roll) + up * sinf(roll);
            up = Cross(axis, side);
        }

        int splitStart = int(std::round(sides * (.278f + .096f * offset)));
        int splitEnd = sides - splitStart;
        float angleStart = 2.f * pi * splitStart / sides;
        float angleEnd = 2.f * pi * splitEnd / sides;
        float acrossStart = sinf(angleStart), acrossEnd = sinf(angleEnd);

        auto barkRadius = [&](float t, float angle) {
            float r = radius + (endRadius - radius) * t;
            if (flare > 0.f && t < flare) {
                float f = std::min(1.65f, (flare-t)*length / (3.f*radius));
                r *= 1.f + (.85f + .62f*cosf(3.f*angle + knotPhase)) * f*f;
            }
            if (firewood) {
                r *= 1.f + .075f * sinf(angle * 5.f + t * 4.5f + knotPhase)
                         + .045f * cosf(angle * 9.f - t * 8.f + offset * 12.f)
                         + .024f * sinf(angle * 19.f + t * 3.1f);
            }
            return r;
        };
        auto surface = [&](float t, float u, bool split) -> Vec3 {
            float angle = u * 2.f * pi;
            float r = barkRadius(t, angle);
            float x = cosf(angle) * r, y = sinf(angle) * r;
            if (split) {
                float width = (sinf(angle) - acrossStart) / (acrossEnd - acrossStart);
                float left = barkRadius(t, angleStart), right = barkRadius(t, angleEnd);
                x = cosf(angleStart) * (left + (right - left) * width);
                y = acrossStart * left * (1.f - width) + acrossEnd * right * width;
                // Long fibers pull the split along a few uneven ridges. The
                // relief vanishes where the split meets the bark.
                float position = width + .085f * sinf(t * 5.f + knotPhase);
                float furrows = noise(position * 9.f + 2.f, t * 2.2f + offset * 13.f);
                float ridge = 1.f - fabsf(2.f * position - 1.f);
                float edge = std::max(0.f, 4.f * width * (1.f - width));
                x += edge * (.028f * (furrows - .5f) - (.008f + .013f * offset) * ridge);
            }
            Vec3 center = a + (b - a) * t + up * (sinf(t * pi) * bend);
            if (firewood) {
                float rim = std::abs(2.f * t - 1.f);
                float chip = .009f * sinf(angle * 5.f + knotPhase + t)
                           + .006f * sinf(angle * 9.f - t * 3.f - knotPhase);
                center = center + axis * (chip * rim * rim * rim);
            }
            return center + side * x + up * y;
        };

        auto ringPoint = [&](int seg, int i, bool split, float& outU, float& outV, Vec3& outNorm) -> Vec3 {
            float t = float(seg) / float(segs);
            if (flare > 0.f && seg == 1) t = (buriedStem + .52f*radius) / length;
            if (flare > 0.f && seg >= 2) t = flare + (1.f-flare) * float(seg-2) / (segs-2);
            float u = float(i) / float(sides);
            Vec3 du = surface(t, u + .001f, split) - surface(t, u - .001f, split);
            Vec3 dt = surface(t + .001f, u, split) - surface(t - .001f, u, split);
            Vec3 position = surface(t, u, split);
            outU = split ? Dot(position - (a + (b - a) * t), up) : u;
            outV = t * length;
            outNorm = Normalize(Cross(Normalize(du), Normalize(dt)));
            return position;
        };

        for (int seg = 0; seg < segs; ++seg) {
            for (int i = 0; i < sides; ++i) {
                int iNext = (i + 1) % sides;
                bool cut = firewood && i >= splitStart && i < splitEnd;
                float u0, v0, u1, v1, u2, v2, u3, v3;
                Vec3 n0, n1, n2, n3;
                Vec3 p0 = ringPoint(seg, i, cut, u0, v0, n0);
                Vec3 p1 = ringPoint(seg, iNext, cut, u1, v1, n1);
                Vec3 p2 = ringPoint(seg + 1, i, cut, u2, v2, n2);
                Vec3 p3 = ringPoint(seg + 1, iNext, cut, u3, v3, n3);
                if (iNext == 0) { u1 = 1.f; u3 = 1.f; }
                int surfaceMat = cut ? SplitWood : mat;
                Vertex vp0 = vert(p0, n0, surfaceMat, offset, u0, v0);
                Vertex vp1 = vert(p1, n1, surfaceMat, offset, u1, v1);
                Vertex vp2 = vert(p2, n2, surfaceMat, offset, u2, v2);
                Vertex vp3 = vert(p3, n3, surfaceMat, offset, u3, v3);
                auto emitFace = [&](Vertex left, Vertex middle, Vertex right) {
                    if (cut) {
                        Vec3 face = Normalize(Cross(middle.position - left.position, right.position - left.position));
                        for (Vertex* corner : {&left, &middle, &right}) {
                            float facing = Dot(corner->normal, face);
                            if (facing < .12f)
                                corner->normal = Normalize(corner->normal + face * (.12f - facing));
                        }
                    }
                    tri(left, middle, right);
                };
                emitFace(vp0, vp1, vp2);
                emitFace(vp1, vp3, vp2);

                auto cap = [&](Vec3 center, Vec3 left, Vec3 right, Vec3 outward, float endSize) {
                    Vec3 face = Normalize(Cross(left - center, right - center));
                    Vec3 normal = Normalize(outward + face * .34f);
                    auto point = [&](Vec3 p) {
                        Vec3 delta = (p - center) / endSize;
                        return vert(p, normal, EndGrain, offset,
                                    .5f + .5f * Dot(delta, side), .5f + .5f * Dot(delta, up));
                    };
                    tri(point(center), point(left), point(right));
                };
                if (firewood && seg == 0) cap(a, p1, p0, axis * -1.f, radius);
                if (firewood && seg == segs - 1) cap(b, p2, p3, axis, endRadius);
            }
        }
    }

    // Sculpted, weathered natural stone / boulder (smooth vertex normals + organic rock ridges)
    void rock(Vec3 p, Vec3 dim, int mat, int rings = 8, int sides = 14) {
        std::vector<Vec3> pts((rings + 1) * sides);
        std::vector<Vec3> norms((rings + 1) * sides, {0.f, 0.f, 0.f});
        float spin = random(0.f, 6.28f), tint = random();
        float sx = random(-20.f, 20.f), sz = random(-20.f, 20.f);
        Vec3 c0 = Normalize({random(-1, 1), random(.2f, 1.f), random(-1, 1)});
        Vec3 c1 = Normalize({random(-1, 1), random(-.2f, .8f), random(-1, 1)});
        Vec3 c2 = Normalize({random(-1, 1), random(-.4f, .6f), random(-1, 1)});

        for (int j = 0; j <= rings; ++j) {
            for (int i = 0; i < sides; ++i) {
                float theta = 2.f * pi * i / sides + spin + .12f * (j % 2);
                float phi = pi * j / rings;
                Vec3 dir{cosf(theta) * sinf(phi), cosf(phi), sinf(theta) * sinf(phi)};
                if (j == 0 || j == rings) dir = {0.f, j == 0 ? 1.f : -1.f, 0.f};
                float n1 = noise(dir.x * 2.4f + sx, dir.z * 2.4f + sz + dir.y * 2.0f);
                float n2 = noise(dir.x * 5.6f - sx, dir.z * 5.6f + sz - dir.y * 4.9f);
                float detail = noise(dir.x * 13.f + sx, dir.z * 13.f - sz + dir.y * 9.f);
                float bump = .80f + .28f * n1 + .11f * n2 + .028f * (detail - .5f);
                float d0 = std::max(0.f, Dot(dir, c0) - .60f);
                float d1 = std::max(0.f, Dot(dir, c1) - .64f);
                float d2 = std::max(0.f, Dot(dir, c2) - .66f);
                bump -= .36f * (d0 + d1 + d2);
                float yScale = dir.y < 0.f ? .65f : 1.f;
                Vec3 off{dir.x * dim.x * bump, dir.y * dim.y * bump * yScale, dir.z * dim.z * bump};
                pts[j * sides + i] = p + off;
            }
        }
        // Accumulate area-weighted smooth vertex normals so boulders have zero low-poly faceting
        for (int j = 0; j < rings; ++j) {
            for (int i = 0; i < sides; ++i) {
                int k = (i + 1) % sides;
                int i0 = j * sides + i, i1 = (j + 1) * sides + i, i2 = j * sides + k, i3 = (j + 1) * sides + k;
                Vec3 fn1 = Cross(pts[i2] - pts[i0], pts[i1] - pts[i0]);
                Vec3 fn2 = Cross(pts[i3] - pts[i2], pts[i1] - pts[i2]);
                norms[i0] = norms[i0] + fn1; norms[i1] = norms[i1] + fn1 + fn2;
                norms[i2] = norms[i2] + fn1 + fn2; norms[i3] = norms[i3] + fn2;
            }
        }
        for (auto& nm : norms) {
            float length = Length(nm);
            nm = length > 1e-10f ? nm / length : Vec3{0.f, 1.f, 0.f};
        }
        auto corner = [&](int index, Vec3 face) {
            Vec3 n = norms[index];
            // A sharp chip must keep its shading normal in the face hemisphere.
            // Unconstrained averaging can turn the underside of a crevice inside out.
            float facing = Dot(n, face);
            if (facing < .12f) n = Normalize(n + face * (.12f - facing));
            return vert(pts[index], n, mat, tint);
        };
        auto faceNormal = [](Vec3 a, Vec3 b) {
            Vec3 n = Cross(a, b);
            float length = Length(n);
            return length > 1e-12f ? n / length : Vec3{0.f, 1.f, 0.f};
        };
        for (int j = 0; j < rings; ++j) {
            for (int i = 0; i < sides; ++i) {
                int k = (i + 1) % sides;
                int i0 = j * sides + i, i1 = (j + 1) * sides + i, i2 = j * sides + k, i3 = (j + 1) * sides + k;
                Vec3 a = faceNormal(pts[i2] - pts[i0], pts[i1] - pts[i0]);
                Vec3 b = faceNormal(pts[i3] - pts[i2], pts[i1] - pts[i2]);
                tri(corner(i0, a), corner(i2, a), corner(i1, a));
                tri(corner(i2, b), corner(i3, b), corner(i1, b));
            }
        }
    }

    // Raised ash & ember mound inside the firepit to eliminate any underside gap
    void ashMound() {
        const int rings = 7, segs = 28;
        std::vector<Vertex> pts((rings + 1) * segs);
        for (int r = 0; r <= rings; ++r) {
            float fr = float(r) / rings;
            float rad = fr * 1.12f;
            for (int s = 0; s < segs; ++s) {
                float a = 2.f * pi * s / segs;
                float x = cosf(a) * rad, z = sinf(a) * rad;
                float mound = .13f * (1.f - fr * fr) + .035f * (noise(x * 4.5f, z * 4.5f) - .5f);
                float y = groundHeight(x, z) + mound - .03f * smooth(.75f, 1.12f, rad);
                Vec3 n = Normalize({x * .22f, 1.f, z * .22f});
                pts[r * segs + s] = vert({x, y, z}, n, AshBed, 1.f - fr, x, z);
            }
        }
        for (int r = 0; r < rings; ++r) {
            for (int s = 0; s < segs; ++s) {
                int sn = (s + 1) % segs;
                Vertex a = pts[r * segs + s];
                Vertex b = pts[(r + 1) * segs + s];
                Vertex c = pts[r * segs + sn];
                Vertex d = pts[(r + 1) * segs + sn];
                tri(a, b, c);
                tri(c, b, d);
            }
        }
    }

    void hearth(const std::vector<std::vector<RockVertex>>& scannedRocks, HearthMesh& fuel) {
        ashMound();

        // Dense bed of glowing jagged charcoal & embers
        fuel.coals = v.size();
        for (int i = 0; i < 82; ++i) {
            float a = random(0.f, 2.f * pi);
            float r = sqrtf(random()) * .82f;
            float s = random(.045f, .14f);
            float x = r * cosf(a), z = r * sinf(a);
            float y = groundHeight(x, z) + .10f * (1.f - r * r * .9f) + .02f;
            Vec3 radii{s * 1.35f, s * .65f, s * .95f};
            rock({x, y, z}, radii, Coal, 5, 8);
        }

        // Authentic multi-layered tepee & cross-lay split firewood logs
        fuel.logs = v.size();
        for (int i = 0; i < 8; ++i) {
            float a = 2.f * pi * i / 8.f + random(-.16f, .16f);
            float r = random(.76f, .96f);
            Vec3 base{cosf(a) * r, .15f, sinf(a) * r};
            Vec3 top{cosf(a + 2.15f) * random(.16f, .30f), random(.70f, 1.05f), sinf(a + 2.15f) * random(.16f, .30f)};
            log(base, top, random(.115f, .165f), random(.075f, .115f), Firewood, 32, 12, random(-.03f, .035f));
        }
        // Lower cross-logs nestled deep in the coals
        for (const auto& wood : hearthCrossLogs)
            log(wood.base, wood.tip, wood.radius, wood.tipRadius, Firewood, wood.sides, wood.segments, wood.bend);

        // Fallen twigs & spare kindling around the outside of the hearth
        fuel.end = v.size();
        for (int i = 0; i < 24; ++i) {
            float a = random(0.f, 2.f * pi);
            float r = random(1.38f, 3.6f);
            float x = cosf(a) * r, z = sinf(a) * r;
            float dirA = random(0.f, 2.f * pi);
            float len = random(.28f, .78f);
            float x2 = x + cosf(dirA) * len, z2 = z + sinf(dirA) * len;
            float tip = random(.004f, .009f), base = random(.011f, .020f);
            Vec3 a0{x, groundHeight(x, z) + base * .72f, z};
            Vec3 a1{x2, groundHeight(x2, z2) + tip * .72f, z2};
            Vec3 across{-sinf(dirA), 0.f, cosf(dirA)};
            Vec3 knot = a0 + (a1 - a0) * .56f + across * (len * .11f * sinf(6.f * a));
            knot.y = groundHeight(knot.x, knot.z) + base;
            log(a0, knot, base, base * .79f, Trunk, 7, 2, .006f);
            // Secondary shoots should not change the placement of later objects.
            auto saved = rng;
            log(knot, a1, base * .81f, tip, Trunk, 7, 2, -.004f);
            if (i % 3 != 0) {
                Vec3 end = knot + (a1 - knot) * .57f + across * (len * (i % 2 ? .14f : -.16f));
                end.y = groundHeight(end.x, end.z) + tip + .012f;
                log(knot, end, tip, tip * .38f, Trunk, 5, 2, .004f);
            }
            rng = saved;
        }

        // Hero foreground boulder cluster (bottom right, grounded with satellite pebbles)
        auto boulder = [&](size_t index, float x, float z, Vec3 dim) {
            float y = groundHeight(x, z);
            if (scannedRocks.empty()) {
                rock({x, y + dim.y * .16f, z}, dim, Stone, 18, 28);
                return;
            }
            float scale = 2.f * std::max(dim.x, dim.z);
            float angle = float(index) * 2.3999632f + .48f;
            float cs = cosf(angle), sn = sinf(angle);
            auto rotate = [&](Vec3 p) { return Vec3{p.x * cs - p.z * sn, p.y, p.x * sn + p.z * cs}; };
            const auto& scan = scannedRocks[index % scannedRocks.size()];
            // Sample the underside by footprint area so dense scan patches
            // can't dominate where the boulder contacts the uneven soil.
            constexpr int supportSize = 24;
            std::array<Vec3, supportSize * supportSize> underside{};
            for (auto& sample : underside) sample.y = std::numeric_limits<float>::infinity();
            for (const auto& point : scan) {
                Vec3 local = point.position;
                int i = std::min(int(std::clamp(local.x + .5f, 0.f, 1.f) * supportSize), supportSize - 1);
                int j = std::min(int(std::clamp(local.z + .5f, 0.f, 1.f) * supportSize), supportSize - 1);
                auto& sample = underside[j * supportSize + i];
                if (local.y < sample.y) sample = local;
            }
            std::vector<float> contactHeights;
            contactHeights.reserve(underside.size());
            for (auto local : underside) {
                if (!std::isfinite(local.y)) continue;
                Vec3 p = rotate(local) * scale;
                contactHeights.push_back(groundHeight(x + p.x, z + p.z) - p.y);
            }
            auto support = contactHeights.begin() + contactHeights.size() / 4;
            std::nth_element(contactHeights.begin(), support, contactHeights.end());
            float seat = std::clamp(*support - .009f * scale, y - .18f * scale, y - .055f * scale);
            Vec3 anchor{x, seat, z};
            for (const auto& point : scan) {
                v.push_back(vert(anchor + rotate(point.position) * scale, rotate(point.normal),
                                 MossRock, 1.f, point.u, point.v));
            }
        };
        boulder(0, 1.78f, -3.55f, {.44f, .24f, .34f});
        boulder(1, 2.22f, -3.32f, {.19f, .12f, .16f});
        boulder(2, 1.42f, -3.72f, {.13f, .08f, .11f});
        boulder(3, -2.45f, -3.15f, {.36f, .19f, .29f});
        boulder(4, -2.78f, -2.92f, {.16f, .09f, .14f});
        if (!scannedRocks.empty()) boulder(5, -6.2f, 2.25f, {.62f, .30f, .51f});

        // Scattered field stones & pebbles across the clearing
        for (int i = 0; i < 260; ++i) {
            float x = random(-16.f, 16.f), z = random(-16.f, 16.f);
            float r = hypotf(x, z);
            if (r < 1.48f) continue;
            float s = random(.032f, .16f);
            if (i % 28 == 0) s *= 2.3f;
            rock({x, groundHeight(x, z) + s * .14f, z}, {s * 1.38f, s * .58f, s * 1.05f}, Stone, 7, 11);
        }
    }

    void clearingDebris() {
        // Keep small stones in pockets of exposed soil without reseeding the meadow.
        auto saved = rng;
        rng.seed(7331);
        for (int i = 0; i < 145; ++i) {
            float a = random(0.f, 2.f * pi);
            float r = 1.18f + 4.35f * powf(random(), 1.6f);
            float x = cosf(a) * r, z = sinf(a) * r;
            if (random() < meadowCover(x, z)) continue;
            float scale = random(.012f, .052f);
            int count = int(random(2.f, 9.f));
            for (int j = 0; j < count; ++j) {
                float px = x + random(-.23f, .23f), pz = z + random(-.21f, .21f);
                float s = scale * (j == 0 ? 1.f : random(.23f, .64f));
                rock({px, groundHeight(px, pz) - .07f * s, pz},
                     {s * random(.8f, 1.6f), s * random(.43f, .86f), s}, Gravel, 4, 6);
            }
        }
        rng = saved;
    }

    void seedStem(Vec3 root, float height, float angle, float tone) {
        Vec3 direction{cosf(angle), 0.f, sinf(angle)};
        Vec3 side{-direction.z, 0.f, direction.x};
        Vec3 up{0.f, 1.f, 0.f};
        auto center = [&](float f) { return root + (up * f + direction * (.27f * f * f)) * height; };
        auto stem = [&](Vec3 p, float u, float f) { return vert(p, direction, GrassSeed, tone, u, f); };
        for (Vec3 width : {side * .0018f, direction * .0017f}) {
            for (int j = 0; j < 3; ++j) {
                float a = j / 3.f, b = (j + 1) / 3.f;
                Vec3 bottom = center(a), top = center(b);
                tri(stem(bottom - width, 0.f, a), stem(bottom + width, 1.f, a), stem(top - width, 0.f, b));
                tri(stem(top - width, 0.f, b), stem(bottom + width, 1.f, a), stem(top + width, 1.f, b));
            }
        }
        for (int j = 0; j < 6; ++j) {
            float f = .69f + .045f * j;
            float phase = angle + j * 2.4f;
            Vec3 branch{cosf(phase), 0.f, sinf(phase)};
            Vec3 stemRoot = center(f);
            Vec3 seed = stemRoot + branch * (height * (.12f - .011f * j)) + up * (height * .064f);
            Vec3 seedSide{-branch.z * .004f, 0.f, branch.x * .004f};
            float nextF = f + .055f;
            tri(stem(stemRoot, .5f, f), stem(seed - seedSide * .28f, 0.f, nextF), stem(seed + seedSide * .28f, 1.f, nextF));
            Vec3 tip = seed + up * .026f + branch * .006f;
            Vec3 keel = seed + up * .009f + branch * .004f;
            tri(stem(seed - seedSide, 0.f, nextF), stem(keel, .5f, nextF), stem(tip, .5f, nextF + .04f));
            tri(stem(keel, .5f, nextF), stem(seed + seedSide, 1.f, nextF), stem(tip, .5f, nextF + .04f));
        }
    }

    // Preserve the scatter sequence. Once root paths are known, tuck
    // individual blades into soil and keep whole plants out of solid wood.
    void settlePlants() {
        for (const auto& plant : meadowPlants) {
            Vec3 p = plant.base;
            auto soil = bed.sample(p.x,p.z);
            if (!soil.bank) continue;
            float scale = 1.f - .33f*soil.bank - .57f*smooth(.12f,.75f,soil.contact);
            float dy = soil.lift(p.x,p.z) - .045f*smooth(.42f,.82f,soil.contact);
            float sway = sqrtf(scale);
            for (size_t j=plant.first; j<plant.end; ++j) {
                // The vertex shader bends these plants in proportion to v squared.
                if (v[j].material == Grass || v[j].material == GrassSeed)
                    v[j].v *= sway;
                auto& pos = v[j].position;
                pos = p + (pos-p)*scale;
                pos.y += dy;
            }
        }
        meadowPlants.clear();
    }

    void meadow() {
        auto addBlade = [&](Vec3 root, float angle, float h, float w, float droop, float tint, bool detailed) {
            size_t first = v.size();
            float cs = cosf(angle), sn = sinf(angle);
            Vec3 side{sn * w, 0.f, -cs * w};
            Vec3 dir{cs, 0.f, sn};
            if (detailed) {
                const Vec3 up{0.f, 1.f, 0.f};
                const int segments = w > .0058f ? 6 : 4;
                auto spine = [&](float t) {
                    return root + (up * (1.22f - .24f * t - .34f * droop * t * t) +
                                   dir * (droop * (.06f + .94f * t))) * (h * t);
                };
                auto row = [&](float t) -> std::array<Vertex, 3> {
                    float rise = 1.22f - .48f * t - 1.02f * droop * t * t;
                    float run = droop * (.06f + 1.88f * t);
                    Vec3 n = Normalize(up * run - dir * rise);
                    Vec3 center = spine(t);
                    float width = (1.f - t) * (.72f + .31f * sinf(pi * t));
                    Vec3 edge = (side + n * (w * (tint - .44f) * t)) * width;
                    Vec3 fold = center + n * (w * .17f * width);
                    Vec3 sideNormal = Normalize(side) * .17f;
                    return {vert(center - edge, Normalize(n - sideNormal), Grass, tint, 0.f, t),
                            vert(fold, n, Grass, tint, .5f, t),
                            vert(center + edge, Normalize(n + sideNormal), Grass, tint, 1.f, t)};
                };
                auto bottom = row(0.f);
                for (int j = 1; j < segments; ++j) {
                    auto top = row(float(j) / segments);
                    tri(bottom[0], bottom[1], top[0]); tri(bottom[1], top[1], top[0]);
                    tri(bottom[1], bottom[2], top[1]); tri(bottom[2], top[2], top[1]);
                    bottom = top;
                }
                Vertex tip = row(1.f)[1];
                tri(bottom[0], bottom[1], tip); tri(bottom[1], bottom[2], tip);
            } else {
                // Keep the three-triangle budget outside the clearing, but
                // follow the same changing tangent as the folded blades.
                Vec3 up{0,1,0};
                Vec3 mid = root + (up*.53f + dir*(droop*.32f))*h;
                Vec3 tip = root + (up*(.99f-.22f*droop) + dir*droop)*h;
                Vec3 n0 = Normalize(up*.84f-dir);
                Vec3 n1 = Normalize(up*(droop+.34f)-dir*.48f);
                Vec3 n2 = Normalize(up*(1.75f*droop)-dir*(.83f-.84f*droop));
                Vertex l0 = vert(root-side*.66f,n0,Grass,tint,0.f,0.f);
                Vertex r0 = vert(root+side*.66f,n0,Grass,tint,1.f,0.f);
                Vertex l1 = vert(mid-side*.42f,n1,Grass,tint,0.f,.5f);
                Vertex r1 = vert(mid+side*.42f,n1,Grass,tint,1.f,.5f);
                tri(l0,r0,l1); tri(r0,r1,l1); tri(l1,r1,vert(tip,n2,Grass,tint,.5f,1.f));
            }
            meadowPlants.push_back({first, v.size(), root});
        };

        for (int i = 0; i < 35500; ++i) {
            float a = random(0.f, 2.f * pi);
            float r = 1.29f + powf(random(), .79f) * 15.f;
            float x = r * cosf(a), z = r * sinf(a);
            float cover = meadowCover(x, z);
            if (random() > .018f + .80f * cover) continue;
            if (r < 4.3f && std::any_of(rainBasins.begin(), rainBasins.end(), [&](const RainBasin& basin) {
                return basinDistance(basin, x, z) < 1.02f;
            })) continue;
            // Avoid growing right through the hero foreground boulder
            if (hypotf(x - 1.78f, z + 3.55f) < .42f) continue;

            float growth = fbm(x * .21f + 9.f, z * .21f - 2.f);
            bool fescue = random() < .32f + .62f * (1.f - growth);
            float baseH = random(.088f, .245f) * (.61f + .82f * cover);
            float clumpTint = std::clamp(random(.05f, 1.1f) - growth * .28f, 0.f, 1.f);
            int blades = (fescue ? 8 : 5) + int(random(0.f, 4.f) * cover);
            bool detailed = (r < 8.5f);
            for (int j = 0; j < blades; ++j) {
                float angle = random(0.f, 2.f * pi);
                float reach = random(.009f, fescue ? .064f : .16f);
                float bx = x + cosf(angle) * reach;
                float bz = z + sinf(angle) * reach;
                float h = baseH * random(.40f, 1.44f);
                float w = (fescue ? random(.0019f, .0047f) : random(.006f, .012f)) * (detailed ? 1.f : 1.23f);
                float droop = fescue ? random(.38f, 1.45f) : random(.48f, 1.16f);
                float bTint = std::clamp(clumpTint + random(-.14f, .14f), 0.f, 1.f);
                Vec3 root{bx, clearingHeight(bx, bz) - .012f, bz};
                addBlade(root, angle + random(-.49f, .49f), h, w, droop, bTint, detailed);
            }
            if (fescue && r < 9.f && baseH > .14f && clumpTint > .49f && random() < .16f) {
                Vec3 root{x, clearingHeight(x,z)-.016f, z};
                size_t first = v.size();
                seedStem(root, baseH * random(1.62f, 2.16f), a, clumpTint);
                meadowPlants.push_back({first, v.size(), root});
            }
        }

        // Pass 2: Farther meadow carpet with larger, quieter density variation.
        for (int i = 0; i < 24000; ++i) {
            float a = random(0.f, 2.f * pi);
            float r = 11.5f + powf(random(), .78f) * 23.5f;
            float x = r * cosf(a), z = r * sinf(a);
            float cover = meadowCover(x, z);
            if (random() > .026f + .83f * cover) continue;
            float baseH = random(.11f, .28f) * (.52f + .98f * cover);
            float tint = random();
            int blades = 4 + int(random(0.f, 4.f) * cover);
            for (int j = 0; j < blades; ++j) {
                float angle = random(0.f, 2.f * pi);
                float reach = random(.012f, .12f);
                float bx = x + cosf(angle) * reach, bz = z + sinf(angle) * reach;
                Vec3 root{bx, clearingHeight(bx, bz) - .014f, bz};
                addBlade(root, angle, baseH * random(.49f, 1.45f), random(.005f, .014f), random(.42f, 1.17f), tint, false);
            }
        }

        // Pass 3: Low Woodland Fern / Wild Herb Rosettes near rocks and clearing perimeter
        for (int i = 0; i < 220; ++i) {
            float a = random(0.f, 2.f * pi);
            float r = random(3.2f, 15.5f);
            float x = r * cosf(a), z = r * sinf(a);
            if (noise(x * .45f, z * .45f) < .48f) continue;
            size_t first = v.size();
            float baseY = clearingHeight(x, z) - .014f;
            float frondH = random(.22f, .44f);
            float tint = random(.04f, .24f); // deep rich fern green
            int fronds = 7;
            for (int k = 0; k < fronds; ++k) {
                float fa = 2.f * pi * k / fronds + random(-.22f, .22f);
                Vec3 direction{cosf(fa), 0.f, sinf(fa)};
                Vec3 side{-direction.z, 0.f, direction.x};
                float length = frondH * random(.85f, 1.3f);
                constexpr int pairs = 10;
                Vec3 up{0,1,0};
                float roll = .34f*sinf(7.f*fa+x);
                auto rachis = [&](float f) {
                    float arch = f*(1.04f + .24f*cosf(5.f*fa) - f*.73f);
                    return Vec3{x,baseY,z} + (direction*f + up*arch + side*(roll*f*f*.46f))*length;
                };
                // The leaflets spring from the same stations as the stem.
                // Give the two halves of each blade a slight fold and curl.
                for (int j=1; j<=pairs; ++j) {
                    float f = float(j)/pairs, prev = float(j-1)/pairs;
                    Vec3 center = rachis(f);
                    auto stem = [&](float t, float u) {
                        Vec3 p = rachis(t) + side * (length*(.006f-.004f*t)*u);
                        return vert(p,up,ForbStem,tint,.5f+.5f*u,t);
                    };
                    tri(stem(prev,-1),stem(prev,1),stem(f,-1));
                    tri(stem(f,-1),stem(prev,1),stem(f,1));
                    for (float sign : {-1.f,1.f}) {
                        if (j==pairs && sign < 0.f) continue;
                        float bladeSize = length*(.075f+.18f*sinf(pi*powf(f,.83f)));
                        float sweep = .19f+.69f*f;
                        Vec3 forward = j==pairs ? direction :
                            Normalize(side*sign + direction*sweep + up*(roll*sign + .43f-f*.55f));
                        Vec3 crosswise = Normalize(Cross(forward,up));
                        float bend = .035f*sinf(fa+sign*8.f*f);
                        auto leaf = [&](float t,float u) {
                            float profile = .012f + .127f*sinf(pi*powf(t,.76f));
                            float rise = t*(.31f-.46f*t) - u*u*.29f*profile;
                            return center + (forward*t + crosswise*(profile*u + bend*t*t) + up*rise)*bladeSize;
                        };
                        constexpr std::array<float,4> stations{0.f,.30f,.68f,1.f};
                        constexpr std::array<float,3> lanes{-1.f,0.f,1.f};
                        plantRibbon(stations, lanes, ForbLeaf, tint,
                                    leaf, [&](float t,Vec3){return f + t*(1.f-f)*.26f;});
                    }
                }
            }
            meadowPlants.push_back({first, v.size(), {x,baseY,z}});
        }
    }

    template <size_t Rows, size_t Columns, typename Surface, typename HeightUV>
    void plantRibbon(const std::array<float, Rows>& stations, const std::array<float, Columns>& lanes,
                     int material, float tint, Surface surface, HeightUV heightUV) {
        std::array<std::array<Vec3, Columns>, Rows> positions{};
        std::array<std::array<Vertex, Columns>, Rows> mesh{};
        for (size_t i = 0; i < Rows; ++i)
            for (size_t j = 0; j < Columns; ++j)
                positions[i][j] = surface(stations[i], lanes[j]);
        for (size_t i = 0; i < Rows; ++i) {
            for (size_t j = 0; j < Columns; ++j) {
                Vec3 along = positions[std::min(i + 1, Rows - 1)][j] - positions[i > 0 ? i - 1 : 0][j];
                Vec3 across = positions[i][std::min(j + 1, Columns - 1)] - positions[i][j > 0 ? j - 1 : 0];
                Vec3 p = positions[i][j];
                Vec3 normal = Normalize(Cross(Normalize(across), Normalize(along)));
                mesh[i][j] = vert(p, normal, material, tint, .5f + .5f * lanes[j], heightUV(stations[i], p));
            }
        }
        for (size_t i = 1; i < Rows; ++i) {
            for (size_t j = 1; j < Columns; ++j) {
                tri(mesh[i - 1][j - 1], mesh[i - 1][j], mesh[i][j - 1]);
                tri(mesh[i][j - 1], mesh[i - 1][j], mesh[i][j]);
            }
        }
    }

    // Low trifoliate wood sorrel grows in small colonies between buttresses.
    void sorrel(Vec3 root) {
        const Vec3 up{0,1,0};
        float angle = random(0.f,2.f*pi), size = random(.018f,.042f);
        float hue = random(.16f,.48f);
        Vec3 tip = root + (up*random(.95f,2.3f) + Vec3{cosf(angle),0,sinf(angle)}*.61f)*size;
        auto height = [&](float, Vec3 p) { return std::max(0.f,(p.y-root.y)*3.4f); };
        Vec3 side{-sinf(angle),0,cosf(angle)};
        auto stem = [&](float t, float u) { return root + (tip-root)*t + side*(u*.0008f); };
        plantRibbon(std::array{0.f,1.f}, std::array{-1.f,1.f}, ForbStem,hue,stem,height);
        side = Normalize(Cross(tip-root,side));
        plantRibbon(std::array{0.f,1.f}, std::array{-1.f,1.f}, ForbStem,hue,stem,height);
        for (int i=0; i<3; ++i) {
            float a = angle + i*(2.f*pi/3.f) + random(-.13f,.13f);
            Vec3 dir{cosf(a),0,sinf(a)}, across{-dir.z,0,dir.x};
            float lift = random(-.19f,.42f);
            auto blade = [&](float t, float u) {
                float r = .012f + .56f*sinf(2.34f*powf(t,1.18f));
                float rim = .14f*cosf(fabsf(u)*1.9f*pi)*t*t*t*t;
                float curl = t*(.40f+lift-.44f*t) + .36f*fabsf(u)*r;
                return tip + (dir*(t-rim) + across*(r*u) + up*curl)*size;
            };
            plantRibbon(std::array{0.f,.29f,.58f,.82f,1.f}, std::array{-1.f,-.5f,0.f,.5f,1.f},
                        ForbLeaf,hue,blade,height);
        }
    }

    // Broken twigs, curled leaves and gravel collect in pockets around
    // exposed roots. Sample the same raised soil as the terrain and grass.
    void forestLitter() {
        rng.seed(349171);
        auto settle = [&](Vec3 p) {
            auto soil = bed.sample(p.x,p.z);
            p.y = clearingHeight(p.x,p.z) + soil.lift(p.x,p.z);
            return p;
        };
        auto scatter = [&](const TreeWindRange& tree, bool outer) {
            int clusters = outer ? 5 : tree.driftingLeaves ? 25 : 14;
            for (int i=0; i<clusters; ++i) {
                float angle = random(0,2*pi);
                float reach = random(.22f,.91f) * std::clamp(tree.height*.14f,.65f,1.32f);
                Vec3 center = tree.root+Vec3{cosf(angle),0,sinf(angle)}*reach;
                bool colony = outer ? i == 0 : i < 4 && hypotf(center.x,center.z) < 15.f;
                int count = outer ? int(random(3,7)) : int(random(4,13));
                for (int j=0; j<count; ++j) {
                    Vec3 p = center + Vec3{random(-.17f,.17f),0,random(-.17f,.17f)};
                    auto soil = bed.sample(p.x,p.z);
                    if (soil.contact > .72f || random() > .54f+soil.bank) continue;
                    p = settle(p);
                    if (colony && soil.contact < .50f && soil.bank > .07f) {
                        p.y -= .005f;
                        sorrel(p);
                        continue;
                    }
                    float h = random(0,2*pi);
                    Vec3 axis{cosf(h),0,sinf(h)}, side{-axis.z,0,axis.x};
                    float choice = random();
                    if (choice < .15f) {
                        float r = random(.005f,.022f);
                        rock(p, {r*1.24f,r*.72f,r}, Gravel, 3, 5);
                    } else if (choice < .21f) {
                        float size = random(.056f,.22f), r = size*random(.019f,.046f);
                        float bend = random(-.12f,.12f);
                        Vec3 mid = settle(p + (axis*.41f+side*bend)*size);
                        Vec3 joint = settle(p + (axis*.76f+side*(bend+.04f))*size);
                        mid.y += r*.87f;
                        joint.y += r*.44f;
                        Vec3 tip = settle(p+axis*size);
                        float tint = random();
                        limb<5>(std::array{p,mid,joint,tip}, r,r*.35f,tint);
                        if (r > .0042f) {
                            Vec3 spur = settle(mid + (axis*.28f+side*(bend>0.f?.19f:-.20f))*size);
                            limb<4>(std::array{mid,spur}, r*.58f,r*.18f,tint);
                        }
                    } else {
                        bool needle = !tree.driftingLeaves || choice < .48f;
                        float length = needle ? random(.038f,.103f) : random(.037f,.090f);
                        float width = needle ? .0011f : length*random(.21f,.37f);
                        float twist = random(-.72f,.72f);
                        float bend = random(.04f,.23f);
                        auto blade = [&](float t,float u) {
                            float profile = needle ? 1.f-.56f*t : .04f+sinf(pi*powf(t,.79f));
                            Vec3 q = settle(p + axis*(length*t) + side*(width*profile*u));
                            q.y += .0014f + length*bend*t*t*t + width*profile*(.27f*u*u+twist*(t-.5f)*u);
                            return q;
                        };
                        auto uv = [](float t,Vec3) { return t; };
                        if (needle)
                            plantRibbon(std::array{0.f,.46f,1.f}, std::array{-1.f,1.f}, Duff,random(),blade,uv);
                        else
                            plantRibbon(std::array{0.f,.19f,.45f,.76f,1.f}, std::array{-1.f,0.f,1.f}, Duff,random(),blade,uv);
                    }
                }
            }
        };
        // Scatter the clearing first to preserve its existing layout.
        for (const auto& tree : trees) {
            if (tree.height <= 2.8f || hypotf(tree.root.x,tree.root.z) > 21.f) continue;
            scatter(tree, false);
        }
        for (const auto& tree : trees) {
            if (tree.height <= 4.f || !RootBed::covers(tree.root.x,tree.root.z) ||
                hypotf(tree.root.x,tree.root.z) <= 21.f) continue;
            scatter(tree, true);
        }
    }

    void fallenLeaves() {
        constexpr std::array<float, 9> stations{0.f, .13f, .27f, .41f, .55f, .69f, .82f, .92f, 1.f};
        constexpr std::array<float, 5> lanes{-1.f, -.52f, 0.f, .52f, 1.f};
        std::mt19937 scatter(28371);
        auto draw = [&] { return std::generate_canonical<float, 24>(scatter); };
        for (int i = 0; i < 2400; ++i) {
            bool seasonal = i >= 885;
            float ring = (seasonal ? 9.f : 7.7f) * sqrtf(draw()), azimuth = 2.f * pi * draw();
            float x = ring * cosf(azimuth), z = ring * sinf(azimuth);
            float pockets = noise(.92f * x + 7.1f, .92f * z - 3.2f);
            float density = (.43f + .73f * smooth(.27f, .71f, pockets)) * (1.f - .56f * smooth(5.f, 7.7f, ring));
            if (ring < 1.45f || draw() > density) continue;
            float angle = 2.f * pi * draw();
            Vec3 along{cosf(angle), 0.f, sinf(angle)}, across{-along.z, 0.f, along.x};
            float length = .032f + .076f * draw() * draw();
            float width = (.24f + .20f * draw()) * length;
            float curl = .08f + .41f * draw() * draw();
            float twist = .7f * (draw() - .5f);
            float sideCurl = draw() - .5f;
            float hue = draw();
            if (seasonal) {
                // Larger leaves collect in sheltered pockets, clear of the firepit.
                if (ring < 1.86f || pockets < .34f) continue;
                length *= 1.56f;
                hue = .48f * hue + .52f * draw();
            }
            if (bed.sample(x,z).contact > .65f) continue;
            auto blade = [&](float t, float u) {
                float profile = powf(std::max(.008f, sinf(pi * powf(t, .77f))), .78f);
                float margin = u * u * (.89f + .11f * sinf(t * 48.f + 1.8f * u + angle));
                Vec3 point = Vec3{x, 0.f, z} + along * ((t - .5f) * length)
                           + across * (width * (u * profile + twist * .28f * t * t));
                float tip = smooth(.42f, 1.f, t);
                float lift = curl * tip * tip + margin * profile * (.115f + sideCurl * u * .19f);
                auto soil = bed.sample(point.x,point.z);
                point.y = clearingHeight(point.x, point.z) + soil.lift(point.x,point.z) + .0028f + length * lift;
                return point;
            };
            plantRibbon(stations, lanes, seasonal ? AutumnLitter : FallenLeaf, hue, blade, [](float t, Vec3) { return t; });
        }
    }

    template <typename HeightUV>
    void flowerStalk(Vec3 base, Vec3 tip, Vec3 bend, float radius, float hue, HeightUV heightUV) {
        Vec3 axis = Normalize(tip - base);
        Vec3 side = Normalize(Cross(axis, {1.f, 0.f, 0.f}));
        Vec3 front = Cross(axis, side);
        constexpr int rings = 4, sides = 7;
        auto stalk = [&](int i, int j) {
            float t = float(i) / rings, phase = float(j) * (2.f * pi / sides);
            Vec3 n = side * cosf(phase) + front * sinf(phase);
            Vec3 p = base + (tip - base) * t + bend * (4.f * t * (1.f - t)) + n * (radius * (1.f - .54f * t));
            return vert(p, n, ForbStem, hue, float(j) / sides, heightUV(t, p));
        };
        for (int i = 0; i < rings; ++i) {
            for (int j = 0; j < sides; ++j) {
                Vertex a = stalk(i, j), b = stalk(i, j + 1), c = stalk(i + 1, j), d = stalk(i + 1, j + 1);
                tri(a, b, c);
                tri(c, b, d);
            }
        }
    }

    void flowerDisc(Vec3 center, Vec3 face, Vec3 axis, Vec3 side, float radius, float angle, float hue) {
        auto height = [&](float r) { return radius * (.36f * (1.f - r * r)); };
        auto disk = [&](float r, float a) {
            Vec3 radial = axis * cosf(a) + side * sinf(a);
            Vec3 p = center + radial * (r * radius) + face * height(r);
            return vert(p, Normalize(face + radial * (.72f * r)), FlowerDisk, .17f + .14f * r, r, 1.f);
        };
        constexpr int sectors = 22;
        for (int j = 0; j < sectors; ++j) {
            float a = angle + j * (2.f * pi / sectors), b = a + 2.f * pi / sectors;
            tri(disk(0.f, a), disk(.54f, b), disk(.54f, a));
            tri(disk(.54f, a), disk(.54f, b), disk(1.f, a));
            tri(disk(1.f, a), disk(.54f, b), disk(1.f, b));
        }
        // Golden-angle distribution follows the layered packing in a composite flower head.
        const int florets = int(73.f + hue * 42.f);
        for (int i = 0; i < florets; ++i) {
            float r = sqrtf((float(i) + .48f) / florets) * .96f;
            float phase = angle + 2.3999632f * i;
            Vec3 radial = axis * cosf(phase) + side * sinf(phase);
            Vec3 origin = center + radial * (r * radius) + face * height(r);
            Vec3 tubeAxis = Normalize(face + radial * (.31f * r));
            Vec3 tubeSide = Normalize(Cross(tubeAxis, axis)), tubeFront = Cross(tubeAxis, tubeSide);
            float variation = .5f + .5f * sinf(16.19f * float(i) + angle);
            float length = radius * (.12f + .10f * variation + .03f * r);
            float width = radius * (.068f + .029f * variation);
            auto tube = [&](int sideIndex, bool lip) {
                float spin = phase + float(sideIndex) * (2.f * pi / 5.f);
                Vec3 n = tubeSide * cosf(spin) + tubeFront * sinf(spin);
                Vec3 p = origin + tubeAxis * (lip ? length : -length * .23f) + n * (width * (lip ? 1.f : .66f));
                float pigment = lip ? .56f + .34f * variation : .24f + .24f * variation;
                return vert(p, Normalize(n + tubeAxis * (lip ? .62f : .08f)), FlowerDisk, pigment, .5f, 1.f);
            };
            Vertex throat = vert(origin + tubeAxis * (length * .68f), tubeAxis, FlowerDisk, .12f, .5f, 1.f);
            for (int j = 0; j < 5; ++j) {
                Vertex a = tube(j, false), b = tube(j + 1, false), c = tube(j, true), d = tube(j + 1, true);
                tri(a, b, c);
                tri(c, b, d);
                tri(c, d, throat);
            }
        }
    }

    void wildflowers() {
        const Vec3 up{0.f, 1.f, 0.f};
        constexpr std::array<float, 9> leafStations{0.f, .10f, .24f, .41f, .59f, .74f, .86f, .95f, 1.f};
        constexpr std::array<float, 7> leafLanes{-1.f, -.61f, -.23f, 0.f, .23f, .61f, 1.f};
        constexpr std::array<float, 7> petalStations{0.f, .19f, .41f, .64f, .82f, .94f, 1.f};
        constexpr std::array<float, 9> petalLanes{-1.f, -.75f, -.50f, -.30f, 0.f, .30f, .50f, .75f, 1.f};
        constexpr std::array<float, 4> bractStations{0.f, .36f, .72f, 1.f};
        constexpr std::array<float, 3> bractLanes{-1.f, 0.f, 1.f};
        const Vec3 patches[] = {{-2.29f, 0.f, -3.22f}, {2.42f, 0.f, -3.52f}, {-2.86f, 0.f, -.94f},
                                {3.24f, 0.f, -.48f}, {-3.28f, 0.f, 2.7f}, {2.74f, 0.f, 4.2f},
                                {-4.20f, 0.f, 6.2f}, {1.18f, 0.f, 8.9f}, {4.6f, 0.f, 7.3f}};
        for (auto patch : patches) {
            int plants = int(random(3.f, 7.9f));
            for (int i = 0; i < plants; ++i) {
                float angle = random(0.f, 2.f * pi), reach = random(.03f, .48f);
                float x = patch.x + cosf(angle) * reach, z = patch.z + sinf(angle) * reach;
                if (hypotf(x - 1.78f, z + 3.55f) < .43f) continue;
                size_t first = v.size();
                Vec3 root{x, clearingHeight(x, z) - .012f, z};
                float size = random(.77f, 1.22f), hue = random(.16f, .78f);
                float stemHeight = size * random(.24f, .39f);
                auto heightUV = [&](float, Vec3 p) {
                    return std::clamp((p.y - root.y) / stemHeight, 0.f, 1.f);
                };
                auto flowerUV = [](float t, Vec3) { return 1.f + t; };

                for (int j = 0; j < 5; ++j) {
                    float heading = angle + j * 1.256637f + random(-.27f, .27f);
                    Vec3 dir{cosf(heading), 0.f, sinf(heading)}, across{-dir.z, 0.f, dir.x};
                    float length = size * random(.096f, .174f), lift = random(.13f, .47f);
                    Vec3 joint = root + dir * (length * .39f) + up * (length * .51f);
                    flowerStalk(root, joint, up * .007f, size * .0022f, hue, heightUV);
                    auto blade = [&](float t, float u) {
                        // The basal lobes turn back on either side of the petiole notch.
                        float edge = u * u;
                        float setback = edge * (.30f * expf(-6.2f * t));
                        float width = (.72f + .72f * smooth(0.f, .25f, t)) * powf(std::max(.002f, 1.f - t), .76f);
                        float ripple = sinf(heading + 16.f * t + u * 3.f) * edge;
                        float arch = lift * t + .20f * sinf(pi * t);
                        float fold = (.107f * sinf(pi * (.19f + .81f * t)) + .03f * ripple) * edge;
                        return joint + (dir * (t - setback) + across * (u * width * .32f + .04f * t * t)
                                       + up * (arch - fold - .21f * setback)) * length;
                    };
                    plantRibbon(leafStations, leafLanes, ForbLeaf, hue, blade, heightUV);
                }

                Vec3 direction{cosf(angle), 0.f, sinf(angle)};
                Vec3 side{-direction.z, 0.f, direction.x};
                Vec3 stemTop = root + up * stemHeight + direction * (stemHeight * .20f);
                flowerStalk(root, stemTop, direction * -.023f, size * .0031f, hue, heightUV);

                Vec3 face = Normalize(up + direction * random(.28f, .73f));
                Vec3 axis = Cross(face, side);
                float centerRadius = size * random(.011f, .018f);
                int rays = int(random(12.f, 18.f));
                flowerDisc(stemTop, face, axis, side, centerRadius, angle, hue);
                for (int k = 0; k < rays; ++k) {
                    float grain = random();
                    float phase = angle + 2.f * pi * (float(k) + .18f * (grain - .5f)) / rays;
                    Vec3 ray = axis * cosf(phase) + side * sinf(phase);
                    Vec3 across = Cross(ray, face);
                    float length = size * random(.027f, .050f), width = length * random(.15f, .24f);
                    float tipLift = random(-.24f, .13f);
                    auto petal = [&](float t, float u) {
                        float edge = u * u;
                        float notch = 1.f - smooth(.015f, .20f, fabsf(fabsf(u) - .30f));
                        float tip = smooth(.63f, 1.f, t);
                        float span = (.29f + .71f * smooth(0.f, .51f, t)) * (1.f - .26f * tip);
                        float forward = t - tip * (.086f * edge * edge + .035f * notch);
                        float cup = sinf(pi * t) * (.12f * edge + .068f);
                        float twist = (grain - .5f) * (u * .17f + .18f) * t * t;
                        return stemTop + ray * (centerRadius * .84f + length * forward)
                               + across * (width * (u * span + twist))
                               + face * (length * (cup + tipLift * t * t * t + twist * .35f));
                    };
                    plantRibbon(petalStations, petalLanes, Petal, .77f * hue + .23f * grain, petal, flowerUV);

                    auto bract = [&](float t, float u) {
                        float spread = centerRadius * (.31f + .91f * t);
                        float skirt = centerRadius * (-.64f + .64f * t - .24f * t * t);
                        float taper = (.04f + .25f * sinf(pi * t)) * centerRadius;
                        return stemTop + ray * spread + across * (u * taper)
                               + face * (skirt + taper * .35f * (1.f - u * u));
                    };
                    // On the underside, reverse the lane orientation to face away from the crown.
                    auto bractUnderside = [&](float t, float u) { return bract(t, -u); };
                    plantRibbon(bractStations, bractLanes, ForbStem, hue, bractUnderside, heightUV);
                }
                meadowPlants.push_back({first, v.size(), root});
            }
        }
    }

    // Cut through the bole itself, leaving a rim shared with the new root flare.
    // This also removes the flat disk of soil included in the scanned firs.
    std::vector<Vertex> clipTrunk(size_t trunkStart, float cut) {
        std::vector<Vertex> rim, extra;
        auto intersection = [&](Vertex below, Vertex above) {
            float t = (cut - below.position.y) / (above.position.y - below.position.y);
            Vec3 p = below.position + (above.position - below.position) * t;
            p.y = cut;
            return vert(p, Normalize(below.normal*(1.f-t) + above.normal*t), int(above.material),
                        below.variation*(1.f-t) + above.variation*t, below.u*(1.f-t) + above.u*t, below.v*(1.f-t) + above.v*t);
        };
        size_t keep = trunkStart;
        for (size_t i = trunkStart; i < v.size(); i += 3) {
            Vertex clipped[4];
            int count = 0;
            for (int j = 0; j < 3; ++j) {
                const Vertex& a = v[i + j];
                const Vertex& b = v[i + (j + 1) % 3];
                bool inside = a.position.y >= cut;
                if (inside) clipped[count++] = a;
                if (inside != (b.position.y >= cut)) {
                    clipped[count++] = inside ? intersection(b, a) : intersection(a, b);
                    if (inside) rim.push_back(clipped[count - 1]);
                }
            }
            if (!count) continue;
            v[keep++] = clipped[0];
            v[keep++] = clipped[1];
            v[keep++] = clipped[2];
            if (count == 4) {
                // Defer the extra triangle until the input range has been read.
                extra.insert(extra.end(), {clipped[0], clipped[2], clipped[3]});
            }
        }
        v.resize(keep);
        v.insert(v.end(), extra.begin(), extra.end());
        return rim;
    }

    // Merge the two circular contours in angular order. Scanned trunks have
    // irregular spacing and usually fewer vertices than the new collar.
    void joinCollar(std::vector<Vertex>& rim, Vec3 center, std::vector<Vertex>& neck, Vec3 neckCenter) {
        auto order = [](std::vector<Vertex>& ring, Vec3 axis) {
            auto angle = [axis](const Vertex& p) {
                float a = atan2f(p.position.z-axis.z, p.position.x-axis.x);
                return a < 0.f ? a + 2.f*pi : a;
            };
            std::sort(ring.begin(), ring.end(), [&](const Vertex& a, const Vertex& b) {
                return angle(a) < angle(b);
            });
            ring.push_back(ring.front());
            std::vector<float> angles;
            angles.reserve(ring.size());
            for (const auto& p : ring) angles.push_back(angle(p));
            angles.back() += 2.f*pi;
            return angles;
        };
        auto upper = order(rim,center), lower = order(neck,neckCenter);
        size_t a = 0, b = 0;
        while (a+1 < rim.size() || b+1 < neck.size()) {
            if (b+1 == neck.size() || (a+1 < rim.size() && upper[a+1] < lower[b+1])) {
                tri(rim[a],rim[a+1],neck[b]);
                ++a;
            } else {
                tri(rim[a],neck[b+1],neck[b]);
                ++b;
            }
        }
    }

    void rootQuad(const Vertex& a, const Vertex& b, const Vertex& c, const Vertex& d, float overlap) {
        // Retain some overlap below the soil before trimming the hidden tips.
        // Use the shorter diagonal at each bend.
        if (std::max({a.variation,b.variation,c.variation,d.variation}) < -overlap) return;
        Vec3 ad = a.position-d.position, bc = b.position-c.position;
        if (Dot(ad,ad) < Dot(bc,bc)) {
            tri(a,b,d); tri(a,d,c);
        } else {
            tri(a,b,c); tri(c,b,d);
        }
    }

    void treeFoot(size_t trunkStart, Vec3 foot, float cut) {
        auto rim = clipTrunk(trunkStart, cut);
        if (rim.size() < 3) return;
        Vec3 lo = rim.front().position, hi = lo;
        for (const auto& p : rim) {
            lo.x = std::min(lo.x, p.position.x); hi.x = std::max(hi.x, p.position.x);
            lo.z = std::min(lo.z, p.position.z); hi.z = std::max(hi.z, p.position.z);
        }
        Vec3 center = (lo + hi) * .5f;
        float radius = ((hi.x - lo.x) + (hi.z - lo.z)) * .25f;
        // The scan origin can be off axis. Limit the lean below the cut.
        Vec3 delta{foot.x - center.x, 0, foot.z - center.z};
        foot = center + delta * std::min(1.f, .43f * radius / std::max(Length(delta), .0001f));
        foot.y = clearingHeight(foot.x, foot.z);
        float height = cut - foot.y;
        // A full-size bank would bury the narrow roots of a sapling.
        float bankStrength = std::min(1.f, radius / .055f);
        bed.stamp(foot, radius*1.46f, .49f + radius*3.8f, bankStrength);
        float phase = 2.f*pi*cell(int(foot.x*81), int(foot.z*81));
        auto variation = [&](int i) { return cell(int(phase*1071), i); };
        int roots = 4 + int(variation(88)*3.99f);
        float step = 2.f*pi / roots;
        auto direction = [&](int i) { return phase + step*(i+.5f+.45f*(variation(i%roots)-.5f)); };
        auto boundary = [&](int i) { return (direction(i) + direction(i+roots-1) - 2.f*pi)*.5f; };
        auto ground = [&](Vec3 p) { return clearingHeight(p.x, p.z); };

        // Each sector starts at the stem, swells over one buttress, then
        // narrows into a winding surface root. Both margins are below ground
        // before the sectors separate. All dimensions scale with the bole.
        const float distance = hypotf(foot.x, foot.z);
        const bool near = distance < 20.f;
        const bool branched = (near && radius > .035f) || radius > .10f;
        const int sides = branched ? 12 : 6, steps = branched ? (near ? 16 : 12) : 8;
        // Coarser terrain cannot follow all the fine peaks of the soil bank.
        const float overlap = distance < 12.f ? .008f : near ? .015f : .024f;
        constexpr int collarRows = 7;
        std::vector<Vertex> neck;
        std::vector<Vertex> patch((collarRows + steps) * (sides + 1));
        auto at = [&](int j, int k) -> Vertex& { return patch[j*(sides+1) + k]; };
        for (int i = 0; i < roots; ++i) {
            float a = direction(i);
            float left = boundary(i), right = boundary(i+1);
            float strength = .70f + .56f*variation(11+i);
            float length = 2.3f + 4.25f*variation(24+i);
            float bend = (variation(31+i)-.5f)*.66f;
            float width = (.48f + .225f*variation(41+i))*strength;
            float twist = (variation(52+i)-.5f)*.23f;
            float offset = phase + i*3.7f;
            bool fork = branched && length > 3.45f && width > .43f && (length > 5.f || variation(61+i) < .68f);
            int forkSide = variation(72+i) < .5f ? -1 : 1;
            float forkStart = .01f + .095f*variation(93+i);
            float spreadAngle = .32f + .32f*variation(102+i);
            float arc = 0.f;
            for (int j = 0; j < collarRows + steps; ++j) {
                float t = std::max(0.f, float(j - collarRows + 1) / steps);
                float wave = sinf(10.f*t + offset);
                float drift = bend*t + (.057f*wave + twist)*sinf(t*pi);
                float r = 2.05f + t*length;
                float taper = (.23f + .77f*(1.f-t)*(1.f-t)) * (1.f + .12f*wave);
                float halfWidth = width*taper;
                float split = fork ? smooth(forkStart,forkStart+.145f,t) : 0.f;
                float hump = .10f*sinf(14.f*t+offset) + .068f*sinf(23.f*t+phase);
                float crown = (.54f+.26f*(1.f-smooth(0.f,.28f,t)) + hump*smooth(0.f,.22f,t))*strength;
                for (int k = 0; k <= sides; ++k) {
                    float u = 2.f*k/sides - 1.f;
                    float w = std::max(0.f, 1.f - u*u);
                    float ridge = w*(.28f+.72f*w);
                    float theta = a + u*(u < 0.f ? a-left : right-a);
                    // Evaluate each common edge with the same exact angle,
                    // including the wrap from the last sector back to zero.
                    if (k == 0) theta = left;
                    if (k == sides) theta = boundary((i+1)%roots);
                    float crease = .025f*sinf(9.f*theta+phase) + .018f*cosf(15.f*theta-2.f*phase);
                    float swell = ridge*strength;
                    float spread = .062f * w * sinf(3.f*u + offset);
                    float d, y;
                    if (j < collarRows) {
                        //         stem                  root shoulder
                        constexpr float radial[]{1.002f,1.03f,1.08f,1.16f,1.30f,1.57f,2.05f};
                        constexpr float flute[]{.025f,.092f,.20f,.32f,.38f,.26f,0.f};
                        constexpr float valley[]{2.95f,2.22f,1.51f,.91f,.41f,-.075f,-.22f};
                        constexpr float crest[]{.0f,.0f,.015f,.05f,.21f,.72f,.82f};
                        float f = float(j)/(collarRows-1);
                        d = radial[j] + crease + flute[j]*swell;
                        y = valley[j] * std::min(1.f, height/(3.85f*radius)) + crest[j]*swell + spread*f;
                        theta += twist*ridge*f*(1.f-f);
                        float edge = width / d;
                        if (j == collarRows-1) theta = a + u*edge;
                        else if (j == collarRows-2) theta += (a + u*edge - theta)*w*.40f;
                    } else {
                        d = r + crease*(1.f-t);
                        float lateral = u*halfWidth;
                        float scale = 1.f, burial = 0.f;
                        if (split > 0.f) {
                            // Split a single continuous cross-section into two
                            // arches. The valley sinks into soil before they diverge.
                            int lane = forkSide > 0 ? k : sides-k;
                            bool branch = lane >= 8;
                            float s = branch ? float(lane-8)*.5f-1.f : 2.f*lane/7.f-1.f;
                            float gap = .15f*halfWidth + std::max(0.f,t-forkStart-.145f)*length*spreadAngle;
                            float x = branch ? (.72f+.62f*(1.f+s))*halfWidth + gap
                                             : (.88f*s-.16f)*halfWidth;
                            lateral += (forkSide*x-lateral)*split;
                            w += (1.f-s*s-w)*split;
                            scale -= (branch ? .22f : .04f)*split;
                            if (branch) burial = .093f*split*smooth(.20f,.58f,t);
                        }
                        theta = a + drift + lateral/d;
                        float arch = sqrtf(w) * (.79f + .21f*w);
                        y = (arch*crown*scale - .16f)*taper - burial - .26f*smooth(.44f,.90f,t);
                    }
                    float rise = y*radius;
                    float lean = std::clamp(rise/height, 0.f, 1.f);
                    Vec3 p = foot + Vec3{cosf(theta),0,sinf(theta)} * (radius*d);
                    p.x += (center.x-foot.x)*lean;
                    p.z += (center.z-foot.z)*lean;
                    float terrain = ground(p);
                    p.y = terrain + rise + (foot.y-terrain)*smooth(.1f,.75f,lean);
                    at(j,k) = vert(p, {}, RootBark, p.y - terrain, (i+.5f+.5f*u)/roots);
                }
                if (j) arc += Length(at(j,sides/2).position - at(j-1,sides/2).position);
                if (j >= collarRows-1) {
                    int lane = sides/2 - int(roundf(2.f*split))*forkSide;
                    bed.trace(at(j-1,lane).position, at(j,lane).position, radius*halfWidth,
                              bankStrength*.78f*smooth(.88f,.28f,t));
                    if (split > 0.f) {
                        int side = sides/2 + 4*forkSide;
                        bed.trace(at(j-1,side).position, at(j,side).position, radius*halfWidth*.62f,
                                  bankStrength*.70f*split*smooth(.69f,.25f,t));
                    }
                }
                for (int k = 0; k <= sides; ++k) {
                    float edge = fabsf(2.f*k/sides-1.f);
                    float shared = j < collarRows-1 ? edge*edge : 0.f;
                    at(j,k).v = arc + (at(0,k).position.y-at(j,k).position.y-arc)*shared;
                }
            }
            for (int j = 0; j < collarRows+steps; ++j) {
                for (int k = 0; k <= sides; ++k) {
                    Vertex& p = at(j,k);
                    Vec3 du = at(j,std::min(k+1,sides)).position - at(j,std::max(k-1,0)).position;
                    Vec3 dv = at(std::min(j+1,collarRows+steps-1),k).position - at(std::max(j-1,0),k).position;
                    p.normal = Normalize(Cross(Normalize(du),Normalize(dv)));
                    p.variation -= bed.sample(p.position.x,p.position.z).lift(p.position.x,p.position.z);
                    if ((k==0 || k==sides) && j < collarRows-1) {
                        Vec3 radial = p.position - foot;
                        p.normal = Normalize({radial.x, radius*.033f*j*j, radial.z});
                    }
                    if (!j && k<sides) neck.push_back(p);
                    if (!j || !k) continue;
                    // The two outer lanes of a mature fork are buried.
                    // Stop bridging them below the hollow between roots.
                    if (fork && k == (forkSide > 0 ? 8 : 5) &&
                        float(j-collarRows)/steps >= forkStart+.145f) continue;
                    rootQuad(at(j-1,k-1),at(j-1,k),at(j,k-1),p,overlap);
                }
            }
        }

        Vec3 neckCenter = foot + (center-foot)*std::clamp((neck.front().position.y-foot.y)/height,0.f,1.f);
        for (auto& p : rim)
            p = vert(p.position,p.normal,RootBark,cut-ground(p.position),0.f,-height*.25f);
        joinCollar(rim,center,neck,neckCenter);
    }

    // Carry one cross-section along a tapered limb. Adjacent segments share
    // vertices and continuous bark coordinates even at a sharp bend.
    template<int Sides, size_t N>
    void limb(const std::array<Vec3,N>& path, float radius, float tip, float hue) {
        std::array<Vertex, Sides+1> ring{}, previous{};
        Vec3 axis = Normalize(path[1]-path[0]);
        Vec3 side = Normalize(Cross(axis, fabsf(axis.y) > .9f ? Vec3{1,0,0} : Vec3{0,1,0}));
        float length = 0.f;
        for (size_t j = 0; j < N; ++j) {
            axis = Normalize(path[std::min(j+1,N-1)] - path[j ? j-1 : 0]);
            Vec3 up = Normalize(Cross(axis,side));
            side = Cross(up,axis);
            float r = radius + (tip-radius) * float(j)/(N-1);
            if (j) length += Length(path[j]-path[j-1]);
            for (int k = 0; k <= Sides; ++k) {
                float u = float(k)/Sides;
                Vec3 n = side*cosf(2*pi*u) + up*sinf(2*pi*u);
                ring[k] = vert(path[j]+n*r, n, Trunk, hue, u, length);
                if (j && k) {
                    tri(previous[k-1],previous[k],ring[k-1]);
                    tri(previous[k],ring[k],ring[k-1]);
                }
            }
            previous = ring;
        }
    }

    // One folded blade with a raised midrib. Drifting copies are expanded in
    // land.vert around a common anchor so their motion stays rigid.
    void blade(Vec3 stem, Vec3 length, Vec3 width, float seed, Material kind) {
        Vec3 n = Normalize(Cross(width, length));
        auto point = [&](float u, float t) {
            Vec3 p = stem + length*t + width*(u-.5f) - n*(.12f*Length(width)*fabsf(u-.5f));
            return vert(kind == DriftingLeaf ? stem : p, n, kind, seed, u, t);
        };
        Vertex base = point(.5f,0.f), tip = point(.5f,1.f);
        Vertex left = point(0.f,.39f), right = point(1.f,.39f);
        Vertex a = point(.16f,.73f), b = point(.84f,.73f), rib = point(.5f,.48f);
        tri(base,left,rib); tri(left,a,rib); tri(a,tip,rib);
        tri(tip,b,rib); tri(b,right,rib); tri(right,base,rib);
    }

    // Five cupped petals. The same silhouette is used by the camera, water
    // reflection and shadow passes, including the gaps between petals.
    void blossom(Vec3 stem, Vec3 axis, Vec3 side, float radius, float tint) {
        Vec3 across = Cross(axis,side);
        Vec3 centre = stem + axis*(.55f*radius);
        Vertex heart = vert(centre, axis, Blossom, tint, .5f, 0.f);
        float spin = tint*57.f;
        for (int k = 0; k < 5; ++k) {
            float a = spin + k*(.4f*pi);
            Vec3 along = side*cosf(a) + across*sinf(a);
            Vec3 width = Cross(axis,along);
            float curl = .22f + .16f*sinf(3.7f*a);
            auto point = [&](float u, float t) {
                float x = (u-.5f)*.80f;
                float lift = .31f*t + (.5f*x*x + (curl-.31f)*t*t);
                Vec3 p = centre + (along*t + width*x + axis*lift)*radius;
                Vec3 n = Normalize(axis - along*(curl*t) - width*x);
                return vert(p,n,Blossom,tint,u,t);
            };
            Vertex last = point(.09f,.45f), next = point(.91f,.45f);
            Vertex left = point(-.08f,.96f), right = point(1.08f,.96f);
            Vertex tip = point(.5f,1.07f);
            tri(heart,last,left); tri(heart,left,tip);
            tri(heart,tip,right); tri(heart,right,next);
        }
    }

    // Loose petals share a rounded outline. Airborne vertices carry a
    // common launch point. Ground petals curl along the actual soil mesh.
    void petal(Vec3 origin, float tint, bool airborne) {
        if (!airborne && bed.sample(origin.x, origin.z).contact > .43f) return;
        float angle = tint*113.f, size = .032f + .033f*cell(int(tint*16777),121);
        if (!airborne) size *= .80f;
        Vec3 along{cosf(angle),0,sinf(angle)}, across{-along.z,0,along.x};
        auto point = [&](float u, float t) {
            Vec3 p = origin;
            if (!airborne) {
                p = p + along*(size*(t-.5f)) + across*(size*.78f*(u-.5f));
                auto soil = bed.sample(p.x,p.z);
                p.y = clearingHeight(p.x,p.z) + soil.lift(p.x,p.z) + .0017f + .004f*t*t + .010f*fabsf(u-.5f);
            }
            Vec3 n = Normalize(Vec3{0,1,0} - across*((u-.5f)*1.04f) - along*(.25f*t));
            return vert(p, n, airborne ? DriftingPetal : FallenPetal, tint, u,t);
        };
        Vertex base = point(.5f,0), left = point(-.08f,.46f), right = point(1.08f,.46f);
        Vertex a = point(-.04f,1.02f), b = point(1.04f,1.02f), rib = point(.5f,.56f);
        tri(base,left,rib); tri(left,a,rib); tri(a,b,rib); tri(b,right,rib); tri(right,base,rib);
    }

    // Keep the woody skeleton after leaf fall. Shoots start on the actual
    // parent limb, including the forked outer twigs visible against the sky.
    void broadleaf(float x, float z, float height, unsigned seed, float bloomTint = -1.f) {
        auto saved = rng;
        rng.seed(seed);
        size_t first = v.size();
        Vec3 root{x,clearingHeight(x,z)-.055f,z}, up{0,1,0};
        float radius = height * .016f;
        Vec3 lean{random(-.092f,.092f),0,random(-.064f,.064f)};
        Vec3 p = root;
        std::array<Vec3,22> bole{};
        bole[0] = root;
        float spin = random(0,2*pi);
        const float pigment = random(.14f,.82f);
        // A separate stream keeps the original wood, leaves and autumn motion
        // identical when changing the number or colour of flowers.
        std::mt19937 blooms(seed ^ 0x8b6f125u);
        auto draw = [&]{ return std::generate_canonical<float,24>(blooms); };
        bool flowering = bloomTint >= 0.f;
        std::vector<std::pair<Vec3,float>> litter;
        for (int i = 0; i < 21; ++i) {
            float f = i / 21.f;
            float t = i < 4 ? .065f : .042f;
            Vec3 sway{random(-.13f,.13f),0,random(-.13f,.13f)};
            lean = lean*.85f + Vec3{random(-.068f,.068f),0,random(-.068f,.068f)};
            p = p + (up + lean + sway)*(t*height);
            bole[i+1] = p;
            if (i < 3) continue;
            spin += random(2.03f,2.78f);
            Vec3 out{cosf(spin),0,sinf(spin)}, side{-out.z,0,out.x};
            float span = height * random(.17f,.31f) * powf(1.f-f,.46f);
            Vec3 joint = p + (out + up * random(.38f,1.57f)) * (.54f * span);
            Vec3 end = joint + (out + up * random(.1f,1.32f) + side * random(-.6f,.6f)) * (.53f * span);
            float thick = radius * (.09f + .34f*(1.f-f));
            Vec3 kink = (joint+p)*.5f + (side*random(-.06f,.06f) + up*random(-.06f,.03f))*span;
            Vec3 elbow = (joint+end)*.5f + side*(random(-.08f,.08f)*span);
            std::array<Vec3,5> arm{p,kink,joint,elbow,end};
            limb<6>(arm,thick,thick*.15f,random());
            for (int j = 0; j < 6; ++j) {
                float station = 1.f + j*.59f;
                int index = int(station);
                Vec3 start = arm[index] + (arm[index+1]-arm[index])*(station-index);
                float s = (j%2 ? 1.f : -1.f) * random(.48f,1.11f);
                Vec3 fork = start + (out * random(.28f,.97f) + side*s + up*random(.21f,1.13f)) * (span*.45f);
                Vec3 crook = (start+fork)*.5f + (out*random(-.065f,.065f) - up*.056f)*span;
                limb<4>(std::array{start,crook,fork},thick*.42f,thick*.08f,random());
                for (int k = 0; k < 5; ++k) {
                    float b = .245f + k*.188f;
                    Vec3 bud = b < .5f ? start + (crook-start)*(2*b) : crook + (fork-crook)*(2*b-1);
                    float a = spin + k*2.4f + random(-.42f,.42f);
                    Vec3 axis{cosf(a),random(.12f,1.47f),sinf(a)};
                    Vec3 shoot = Normalize(axis + Normalize(fork-start)*1.04f) * (height * random(.041f,.091f));
                    Vec3 node = bud + shoot*.55f + (side*random(-.009f,.009f)-up*.007f)*height;
                    limb<3>(std::array{bud,node,bud+shoot},thick*.18f,.0012f,random());
                    if (random() < .13f) blade(bud + shoot, {}, {}, random(), DriftingLeaf);
                    float cluster = .6f*bloomTint + .22f*draw();
                    for (int l = 0; l < 11; ++l) {
                        a += 2.4f;
                        float petiole = .11f + .089f*l;
                        Vec3 stem = petiole < .55f ? bud + (node-bud)*(petiole/.55f)
                                                  : node + (bud+shoot-node)*((petiole-.55f)/.45f);
                        Vec3 axis = Normalize(Vec3{cosf(a),random(-1.1f,.68f),sinf(a)});
                        Vec3 side = Normalize(Cross(axis,Vec3{random(-.6f,.6f),1.f,random(-.6f,.6f)}));
                        float size = random(.103f,.185f);
                        blade(stem, axis*size, side*(size*random(.54f,.85f)), pigment*.36f + random()*.64f,
                              flowering ? FloweringLeaf : Broadleaf);
                        if (flowering) {
                            float tint = cluster + .18f*draw();
                            blossom(stem,axis,side,.043f+.032f*draw(),tint);
                            if (draw() < .076f) petal(stem,tint,true);
                            if (draw() < .45f) {
                                // Scatter below the actual crowns, with a small
                                // downwind bias and pockets of petals near the roots.
                                float az = 2.f*pi*draw(), dist = 1.36f*draw()*draw();
                                Vec3 centre = root + (stem-root)*(.32f+.88f*draw());
                                centre = centre + Vec3{dist*cosf(az)+.29f,0,dist*sinf(az)+.13f};
                                if (hypotf(centre.x-x,centre.z-z) > radius*1.3f)
                                    litter.emplace_back(centre,cluster+.18f*draw());
                            }
                        }
                    }
                }
            }
        }
        size_t trunkStart = v.size();
        limb<24>(bole,radius,.004f,pigment);
        treeFoot(trunkStart, root, root.y + height*.054f);
        for (const auto& p : litter) petal(p.first,p.second,false);
        trees.push_back({first,v.size(),root,height,true});
        rng = saved;
    }

    // Lush 3D Alpine Spruce / Fir with crossed multi-layered drooping boughs
    enum class Crown { Spruce, Pine, Sapling };

    void pine(float x, float z, float h, Crown form) {
        size_t first = v.size();
        const bool rooted = RootBed::covers(x,z);
        const float burial = rooted ? std::min(.22f, h*.08f) : .22f;
        Vec3 base{x, clearingHeight(x, z) - burial, z};
        bool spruce = form == Crown::Spruce;
        bool open = form == Crown::Pine;
        const float hue = random(.14f, .88f);
        const float wid = h * (spruce ? random(.159f, .231f) : open ? random(.158f, .227f) : random(.18f, .25f));
        const float start = spruce ? random(.102f, .22f) : open ? random(.22f, .37f) : random(.06f, .17f);
        const float bendScale = open ? .062f : .034f;
        Vec3 lean{random(-bendScale, bendScale) * h, 0.f, random(-bendScale, bendScale) * h};
        Vec3 top = base + Vec3{0.f, h * .99f, 0.f} + lean;
        float thinSide = random(0.f, 2.f * pi);
        float narrow = random(.07f, open ? .37f : .24f);
        // Keep the crown LOD independent of the footprint. Changing it also
        // changes the random sequence for every tree that follows.
        const bool close = hypotf(x, z) < 34.f;
        int sides = close ? 18 : rooted ? 12 : 7;
        log(base, top, h * .014f, h * .0017f, Trunk, sides, close ? 6 : 1,
            close ? h * .012f : 0.f, rooted ? 0.f : burial);
        if (rooted) {
            Vec3 slope = lean * (1.f / (h * .99f));
            treeFoot(first, base + Vec3{0,burial,0} + slope * burial, base.y + burial + h*.048f);
        }

        int whorls = open ? (h > 5.f ? 16 : 11) : (h > 6.5f ? 22 : (h > 4.2f ? 17 : 13));
        for (int j = 0; j < whorls; ++j) {
            float f = (float(j) + random(.08f, .80f)) / float(whorls);
            float level = start + (.99f - start) * f;
            float crownProfile = powf(1.f - f, spruce ? .78f : .52f);
            crownProfile *= open ? .34f + .82f * smooth(.0f, .31f, f) : .62f + .38f * smooth(.0f, .17f, f);
            float radius = wid * crownProfile * random(.82f, 1.21f);
            int count = std::max(4, int(random(open ? 7.2f : 9.0f, open ? 9.2f : 12.0f) - 4.2f * f));
            float rotation = random(0.f, 2.f * pi);
            Vec3 whorlCenter = base + (top - base) * level;

            for (int k = 0; k < count; ++k) {
                float a = rotation + 2.f * pi * k / count + random(-.37f, .37f);
                float exposure = .5f + .5f * cosf(a - thinSide + f * 1.2f);
                if (f < .70f && random() < narrow * exposure * (open ? .62f : .41f)) continue;
                Vec3 dir{cosf(a), 0.f, sinf(a)};
                Vec3 side{-dir.z, 0.f, dir.x};
                float len = radius * (1.f - narrow * exposure) * random(.66f, 1.34f);
                float spread = len * random(open ? .47f : .48f, open ? .67f : .72f);
                float droopMid = h * (spruce ? .052f : .027f) * (1.f - f * .70f);
                float droopTip = h * (spruce ? random(.079f, .137f) : random(-.016f, .093f)) * (1.f - f * .64f);

                Vec3 root = whorlCenter + Vec3{0.f, h * random(.022f, .052f), 0.f};
                Vec3 mid  = root + dir * (len * .46f) - Vec3{0.f, droopMid, 0.f};
                Vec3 tip  = root + dir * len          - Vec3{0.f, droopTip, 0.f};
                if (close && h > 2.8f) {
                    // Exposed whorls need wood all the way to the crown. Follow
                    // the same bend as the trunk instead of a straight centreline.
                    Vec3 axis = Normalize(top-base);
                    Vec3 bow = Cross(axis, Normalize(Cross(axis, Vec3{1,0,0})));
                    float t = std::min(1.f,(root.y-base.y)/(h*.99f));
                    root = base + (top-base)*t + bow*(h*.012f*sinf(t*pi));
                    // Keep the same random stream for the older primary boughs.
                    bool primary = (open || j % 2 == 0) && f < .78f;
                    float grain = primary ? random() : cell(j*87,k);
                    float crook = primary ? random() : cell(k*53,j);
                    float thickness = h * (.0006f + .0028f*(1.f-f)) * (.66f + .56f*grain);
                    Vec3 up{0,1,0};
                    Vec3 joint = (root+mid)*.5f + (side*(crook-.5f)+up*(grain-.37f))*(len*.16f);
                    Vec3 elbow = (mid+tip)*.5f - (side*(grain-.5f)+up*.29f)*(len*.15f);
                    limb<4>(std::array{root,joint,mid,elbow,tip},thickness,.0016f,grain);
                    if (h > 4.5f && len > .46f) {
                        for (int m = 0; m < 3; ++m) {
                            float v = cell(j*76+m,k*83+int(len*70));
                            Vec3 bud = m == 0 ? joint : m == 1 ? mid : elbow;
                            Vec3 twig = dir*(len*(.14f+.10f*v)) + side*((m%2?1.f:-1.f)*spread*(.52f-.12f*m));
                            Vec3 end = bud + twig + up*(len*(v-.52f)*.29f);
                            Vec3 bend = (bud+end)*.5f + (side*(v-.5f)-up*.41f)*(len*.096f);
                            limb<3>(std::array{bud,bend,end},thickness*.31f,.0012f,grain);
                        }
                    }
                } else if (close && (open || j % 2 == 0) && f < .78f)
                    log(root, tip, h * .004f * (1.f - f), .003f, Trunk, 5, 2, -.012f);
                Vec3 norm = Normalize(dir * .48f + Vec3{0.f, .86f, 0.f});

                float branchHue = std::clamp(hue + random(-.16f, .16f), 0.f, 1.f);
                auto leaf = [&](Vec3 p, Vec3 n, float u, float v) { return vert(p, n, Needles, branchHue, u, v); };
                Vec3 firstLeaf = open ? root + dir * (len * .23f) : root;
                auto spray = [&](Vec3 a, Vec3 m, Vec3 b, Vec3 across, Vec3 normal, float size) {
                    Vec3 span = across * size;
                    auto l = leaf(a - span * .60f, normal, 0.f, 0.f);
                    auto r = leaf(a + span * .60f, normal, 1.f, 0.f);
                    auto ml = leaf(m - span, normal, 0.f, .49f);
                    auto mr = leaf(m + span, normal, 1.f, .49f);
                    auto bl = leaf(b - span * .56f, normal, 0.f, 1.f);
                    auto br = leaf(b + span * .56f, normal, 1.f, 1.f);
                    tri(l, r, ml); tri(r, mr, ml); tri(ml, mr, bl); tri(mr, br, bl);
                };
                bool separateShoots = close && len > .42f;
                spray(firstLeaf, mid, tip, side, norm, spread * (separateShoots ? .47f : 1.f));
                if (separateShoots) {
                    // Stagger lateral shoots along the actual bent bough. Each one
                    // has its own outward angle, fall and upward-facing surface.
                    for (int j = 0; j < 4; ++j) {
                        float sign = (j % 2) ? -1.f : 1.f;
                        float t = .14f + .18f * j + .09f * branchHue;
                        Vec3 stem = (root * (1.f - t) + tip * t) + (mid - (root + tip) * .5f) * (4.f * t * (1.f - t));
                        Vec3 out = Normalize(dir * (1.0f - t * .65f) + side * (sign * (.64f + .48f * t)));
                        Vec3 up{0.f, 1.f, 0.f};
                        Vec3 shoot = out * (len * (.47f - .18f * t)) - up * (len * (.12f + .07f * sign));
                        Vec3 axis = Normalize(Cross(out, up + side * (.25f * sign)));
                        Vec3 face = Normalize(Cross(axis, out));
                        spray(stem, stem + shoot * .47f + up * (len * .054f), stem + shoot,
                              axis, face, spread * (.32f + .15f * branchHue) * (1.f - .30f * t));
                    }
                }

                // Secondary tilted 3D crest card for volumetric branch fullness from side angles
                if ((k + j) % 2 == 0) {
                    Vec3 upTilt = Normalize(Vec3{0.f, .82f, 0.f} + side * .57f);
                    float vSpread = spread * (separateShoots ? .33f : .56f);
                    Vec3 cNorm = Normalize(dir * .35f + side * .75f + Vec3{0.f, .55f, 0.f});
                    auto cl  = leaf(firstLeaf - upTilt * vSpread * .55f, cNorm, 0.f, 0.f);
                    auto cr  = leaf(firstLeaf + upTilt * vSpread * .55f, cNorm, 1.f, 0.f);
                    auto cm  = leaf(mid  - upTilt * vSpread * .82f, cNorm, 0.f, .50f);
                    auto cn  = leaf(mid  + upTilt * vSpread * .82f, cNorm, 1.f, .50f);
                    auto ctl = leaf(tip  - upTilt * vSpread * .45f, cNorm, 0.f, 1.f);
                    auto ctr = leaf(tip  + upTilt * vSpread * .45f, cNorm, 1.f, 1.f);
                    tri(cl, cr, cm); tri(cr, cn, cm); tri(cm, cn, ctl); tri(cn, ctr, ctl);
                }
            }
        }
        trees.push_back({first, v.size(), base, h});
    }

    void fir(const FirModel& model, float x, float z, float height, float yaw) {
        Vec3 root{x, clearingHeight(x, z) - .028f, z};
        bool mature = height > 4.f;
        if (mature) root.y -= height * .010f;
        const float c = cosf(yaw), s = sinf(yaw);
        auto rotate = [&](Vec3 p) { return Vec3{c * p.x - s * p.z, p.y, s * p.x + c * p.z}; };
        size_t first = v.size();
        for (const auto& part : model) {
            const size_t partStart = v.size();
            for (auto index : part.indices) {
                const auto& p = part.vertices[index];
                float crownLight = part.material >= MatureFirBark ?
                    .60f + .40f * smooth(.016f, .15f, hypotf(p.position.x, p.position.z)) : .50f;
                Vec3 pos = root + rotate(p.position) * height;
                v.push_back(vert(pos, rotate(p.normal), part.material, crownLight, p.u, p.v));
            }
            if (part.material == FirBark)
                treeFoot(partStart, root, root.y + height*.065f);
            else if (mature && (part.material == 20 || part.material == 23 || part.material == 24))
                treeFoot(partStart, root, root.y + height*.045f);
        }
        trees.push_back({first, v.size(), root, height});
    }

    void distantConifer(float x, float y, float z, float height, float spread, float hue, float spin) {
        Vec3 root{x, y - .07f, z};
        size_t first = v.size();
        Vec3 lean{cosf(spin + .3f) * height * .09f, 0.f, sinf(spin + .3f) * height * .09f};
        for (int whorl = 0; whorl < 4; ++whorl) {
            float level = .19f + .20f * whorl;
            float width = height * spread * (1.f - .22f * whorl);
            Vec3 centre = root + lean * level + Vec3{0.f, height * level, 0.f};
            Vec3 tip = centre + lean * .30f + Vec3{0.f, height * (whorl == 3 ? .244f : .34f), 0.f};
            auto branch = [&](int point) {
                float a = spin + .72f * whorl + float(point % 5) * 2.f * pi / 5.f;
                Vec3 radial{cosf(a), 0.f, sinf(a)};
                float edge = .81f + .19f * sinf(a * 2.f + spin);
                auto normal = Normalize(radial + Vec3{0.f, .58f, 0.f});
                return vert(centre + radial * (width * edge) - Vec3{0.f, width * .18f * edge, 0.f},
                            normal, DistantConifer, hue, 0.f, level);
            };
            for (int j = 0; j < 5; ++j) {
                auto a = branch(j), b = branch(j + 1);
                tri(a, vert(tip, Normalize(a.normal + b.normal + Vec3{0.f, .72f, 0.f}), DistantConifer,
                            hue, .5f, level + .2f), b);
            }
        }
        trees.push_back({first, v.size(), root, height});
    }

    void forest(const std::vector<FirModel>& youngTrees, const std::vector<FirModel>& matureTrees,
                const MountainSurface& surface) {
        std::mt19937 scatter(193701);
        std::uniform_real_distribution<float> unit(0.f, 1.f);
        for (int i = 0; i < 2900; ++i) {
            float x = -108.f + 216.f * unit(scatter), z = -104.f + 212.f * unit(scatter);
            float r = hypotf(x, z);
            float gh = groundHeight(x, z);
            if (r < 14.5f || r > 118.f || gh > 22.f) continue;
            // Keep scenic corridor open straight ahead toward the mountain valley & moon
            if (z > 0.f && r < 38.f && fabsf(x - .18f * z) < 9.5f) continue;
            if (z > 20.f && fabsf(x - .34f * z) < 11.5f && r < 68.f) continue;
            float grove = noise(x * .055f + 2.1f, z * .055f - 1.4f);
            float woodland = .71f * grove + .29f * noise(x * .163f - 3.1f, z * .163f + 5.4f);
            float density = .54f + grove * .76f;
            float groveDensity = .19f + .87f * smooth(.29f, .64f, woodland);
            density += (groveDensity - density) * smooth(31.f, 60.f, z);
            if (grove < .23f || unit(scatter) > density) continue;
            float hScale = .68f + .62f * noise(x * .11f, z * .11f);
            float shape = unit(scatter);
            float age = unit(scatter);
            float h = (3.2f + 7.5f * powf(age, 1.38f)) * hScale * (1.f - .28f * smooth(10.f, 22.f, gh));
            if (surface.size && z > 54.f) {
                float regional = mountainBlend(x, z);
                h *= 1.f - .72f * regional;
                if (z >= 81.f && shape > 1.f - regional * (1.f - surface.forestCover(x, z))) continue;
            }
            Crown form = age < .12f ? Crown::Sapling : shape < .15f + .28f * (1.f - grove) ? Crown::Pine : Crown::Spruce;
            pine(x, z, h, form);
            if (z > 33.f && z < 76.f && woodland > .64f && shape > .52f) {
                float a = shape * 53.f;
                pine(x + cosf(a) * 2.8f, z + sinf(a) * 2.6f, h * (.45f + age * .21f), Crown::Sapling);
            }
        }
        auto landmark = [&](size_t model, float x, float z, float h, float yaw, Crown fallback) {
            if (model < matureTrees.size()) fir(matureTrees[model], x, z, h, yaw);
            else pine(x, z, h, fallback);
        };
        landmark(0, -10.1f, 11.0f, 9.9f, .94f, Crown::Spruce);
        landmark(1, -12.6f, 14.2f, 7.2f, 3.36f, Crown::Pine);
        landmark(2, -14.2f, 9.5f, 8.4f, 2.67f, Crown::Spruce);
        pine(-16.5f, 18.0f, 10.8f, Crown::Spruce);
        landmark(1, 10.8f, 14.6f, 9.5f, 1.92f, Crown::Spruce);
        landmark(2, 13.3f, 12.9f, 8.2f, -.71f, Crown::Pine);
        landmark(0, 15.8f, 19.4f, 10.5f, 3.77f, Crown::Pine);
        pine( -8.8f, 21.5f, 8.2f, Crown::Spruce);
        if (!youngTrees.empty()) {
            fir(youngTrees[0], -4.5f, 9.1f, 1.95f, .71f);
            fir(youngTrees[1],  5.2f, 7.2f, 1.43f, 3.2f);
        }
        pine(-6.9f, 13.2f, 1.6f, Crown::Sapling);
        pine( 7.7f, 12.6f, 2.5f, Crown::Sapling);
        // Extend the edge of the grove around the clearing. Keep the pass
        // visible between the two stands and vary the ages along each edge.
        pine(-6.9f, -6.8f, 10.6f, Crown::Spruce);
        pine(-5.3f, -8.7f, 12.3f, Crown::Spruce);
        pine(-8.5f,  8.6f,  3.6f, Crown::Spruce);
        pine( 9.0f,  9.1f,  4.6f, Crown::Spruce);
        pine(10.2f,  8.1f,  2.2f, Crown::Sapling);
        std::mt19937 saplings(7996);
        const size_t adults = trees.size();
        for (size_t i = 0; i < adults; ++i) {
            // pine() can grow the vector while we add this group.
            const auto parent = trees[i];
            if (parent.height < 5.f || parent.root.z < 7.f || parent.root.z > 65.f ||
                fabsf(parent.root.x) > 48.f || unit(saplings) > .52f) continue;
            float bearing = unit(saplings) * 2.f * pi;
            for (int j = 0; j < 3; ++j) {
                float angle = bearing + j * 1.43f;
                float reach = 1.6f + 2.7f * unit(saplings);
                float x = parent.root.x + cosf(angle) * reach;
                float z = parent.root.z + sinf(angle) * reach;
                if (hypotf(x, z) < 12.f) continue;
                pine(x, z, parent.height * (.19f + .38f * unit(saplings)), Crown::Sapling);
            }
        }
        // Frame the clearing, leaving the ridge and moon visible between crowns.
        broadleaf(-5.6f, 3.8f, 6.45f, 171, .18f);
        broadleaf( 7.0f, 3.4f, 5.92f, 217, .88f);
        broadleaf(-8.0f, 6.5f, 4.68f, 1201);
        broadleaf( 9.1f, 5.5f, 7.24f, 361);
        broadleaf(-6.4f,-2.9f, 6.78f, 413, .45f);
        broadleaf( 7.6f,-5.3f, 5.85f, 719);
        broadleaf( 1.9f,-11.6f,7.53f, 1024);
        if (surface.size) {
            constexpr float spacing = 1.30f;
            for (float z0 = 79.f; z0 < 217.f; z0 += spacing) {
                for (float x0 = -159.f; x0 < 159.f; x0 += spacing) {
                    float x = x0 + unit(scatter) * spacing, z = z0 + unit(scatter) * spacing;
                    float cover = surface.forestCover(x, z);
                    if (unit(scatter) > cover * smooth(79.f, 111.f, z) * (1.f - smooth(202.f, 217.f, z))) continue;
                    float y = groundHeight(x, z);
                    if (y > 42.f) continue;
                    float height = (.45f + 1.06f * unit(scatter)) * (.76f + .36f * cover);
                    float spread = .142f + .19f * unit(scatter);
                    distantConifer(x, y, z, height, spread, unit(scatter), unit(scatter) * 2.f * pi);
                }
            }
        }
    }

    void sagebrush(float x, float z, float height, bool close) {
        size_t first = v.size();
        Vec3 root{x, groundHeight(x, z) - .055f, z};
        const Vec3 up{0.f, 1.f, 0.f};
        const float hue = random();
        const float rotation = random(0.f, 2.f * pi);
        const float spread = height * random(.78f, 1.28f);
        int limbs = close ? 12 : 7;

        for (int limb = 0; limb < limbs; ++limb) {
            float angle = rotation + limb * 2.3999632f + random(-.33f, .33f);
            Vec3 radial{cosf(angle), 0.f, sinf(angle)};
            Vec3 across{-radial.z, 0.f, radial.x};
            float reach = random(.38f, 1.f);
            Vec3 knee = root + radial * (spread * reach * .42f) + up * (height * .38f);
            Vec3 tip = root + radial * (spread * reach) + up * (height * random(.57f, .99f));
            log(root, knee, height * .016f, height * .008f, SageStem, close ? 6 : 4);
            log(knee, tip, height * .008f, height * .002f, SageStem, close ? 5 : 4);

            for (int fork = 0; fork < (close ? 5 : 3); ++fork) {
                float start = .15f + .15f * fork + random(0.f, .12f);
                float side = (fork % 2 == 0) ? -1.f : 1.f;
                Vec3 base = knee + (tip - knee) * start;
                Vec3 direction = Normalize(radial * random(.25f, .68f) + up * random(.65f, 1.f)
                                         + across * (side * random(.25f, .8f)));
                Vec3 end = base + direction * (height * random(.16f, .31f));
                if (close)
                    log(base, end, height * .0048f, height * .0014f, SageStem, 4);

                Vec3 leafAxis = Normalize(Cross(direction, radial));
                Vec3 leafUp = Cross(direction, leafAxis);
                int leaves = close ? 13 : 10;
                float phase = random(0.f, 2.f * pi);
                for (int j = 0; j < leaves; ++j) {
                    float t = .23f + .77f * powf((j + random(.05f, .95f)) / leaves, .83f);
                    float spin = phase + j * 2.3999632f;
                    Vec3 outward = leafAxis * cosf(spin) + leafUp * sinf(spin);
                    Vec3 along = Normalize(direction + outward * random(.48f, 1.38f));
                    Vec3 edgeAxis = Normalize(Cross(direction, outward));
                    Vec3 n = Normalize(Cross(edgeAxis, along));
                    float length = random(.022f, .045f) * (close ? 1.f : 1.55f);
                    float width = length * random(.20f, .34f);
                    float color = std::clamp(hue * .41f + t * .29f + random(.04f, .33f), 0.f, 1.f);
                    Vec3 stem = base + (end - base) * t;
                    Vec3 shoulder = stem + along * (length * .67f);
                    Vec3 keel = shoulder + n * (.18f * width);
                    auto leaf = [&](Vec3 p, float u, float tipness) { return vert(p, n, SageLeaf, color, u, tipness); };
                    Vertex foot = leaf(stem, .5f, 0.f);
                    Vertex left = leaf(shoulder - edgeAxis * width, 0.f, .67f);
                    Vertex right = leaf(shoulder + edgeAxis * width, 1.f, .67f);
                    Vertex rib = leaf(keel, .5f, .67f);
                    Vertex point = leaf(stem + along * length, .5f, 1.f);
                    tri(foot, rib, left);
                    tri(foot, right, rib);
                    if (close) {
                        // Sagebrush's small, broad tips usually divide into three lobes.
                        Vertex leftTip = leaf(shoulder + along * (.24f * length) - edgeAxis * (.82f * width), .08f, .91f);
                        Vertex rightTip = leaf(shoulder + along * (.21f * length) + edgeAxis * (.87f * width), .93f, .88f);
                        Vertex leftNotch = leaf(shoulder + along * (.17f * length) - edgeAxis * (.51f * width), .24f, .84f);
                        Vertex rightNotch = leaf(shoulder + along * (.16f * length) + edgeAxis * (.47f * width), .73f, .83f);
                        tri(rib, leftTip, left);
                        tri(rib, leftNotch, leftTip);
                        tri(rib, point, leftNotch);
                        tri(rib, rightNotch, point);
                        tri(rib, rightTip, rightNotch);
                        tri(rib, right, rightTip);
                    } else {
                        tri(rib, point, left);
                        tri(rib, right, point);
                    }
                }
            }
        }
        trees.push_back({first, v.size(), root, height * 1.34f});
    }

    void understory() {
        const size_t conifers = trees.size();
        constexpr float spacing = 2.65f;
        for (float z0 = -37.f; z0 < 61.f; z0 += spacing) {
            for (float x0 = -49.f; x0 < 49.f; x0 += spacing) {
                float x = x0 + random(.1f, 2.55f), z = z0 + random(.1f, 2.55f);
                float radius = hypotf(x, z);
                if (radius < 5.7f || radius > 65.f) continue;
                float habitat = .62f * noise(x * .085f - 1.3f, z * .085f + 7.2f) +
                                .38f * noise(x * .35f + 2.8f, z * .35f - 6.1f);
                float patch = smooth(.42f, .74f, habitat);
                if (random() > .085f + .54f * patch) continue;
                float nearest = 100.f;
                for (size_t i = 0; i < conifers; ++i) {
                    float dx = x - trees[i].root.x, dz = z - trees[i].root.z;
                    nearest = std::min(nearest, dx * dx + dz * dz);
                }
                // Shrubs gather around sunny forest shoulders and occur in
                // smaller patches farther out in the meadow.
                float fringe = smooth(.55f, 5.f, nearest) * (1.f - .61f * smooth(15.f, 105.f, nearest));
                float cover = meadowCover(x, z);
                if (random() > fringe * (.54f + .46f * cover)) continue;
                float size = random(.29f, .68f) * (.80f + .38f * patch);
                sagebrush(x, z, size, radius < 19.f);
                if (radius > 10.f && patch > .62f) {
                    float angle = random(0.f, 2.f * pi);
                    sagebrush(x + .92f * cosf(angle), z + .92f * sinf(angle), size * random(.47f, .71f),
                              radius < 19.f);
                }
            }
        }
        sagebrush(-3.68f, 2.72f, .58f, true);
        sagebrush( 4.06f, 2.64f, .67f, true);
        sagebrush( 5.10f, 3.45f, .43f, true);
    }
};
}

void loadMountainElevation(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::string magic;
    unsigned width = 0, depth = 0, range = 0;
    file >> magic >> width >> depth >> range;
    if (!file || magic != "P5" || width < 2 || depth < 2 || width > 4096 || depth > 4096 ||
        range != 65535 || file.get() != '\n')
        throw std::runtime_error("Invalid mountain height map");
    std::vector<unsigned char> pixels(size_t(width) * depth * 2);
    if (!file.read(reinterpret_cast<char*>(pixels.data()), std::streamsize(pixels.size())))
        throw std::runtime_error("Incomplete mountain height map");
    mountainWidth = width;
    mountainDepth = depth;
    mountainHeights.resize(pixels.size() / 2);
    for (size_t i = 0; i < mountainHeights.size(); ++i) {
        unsigned sample = (unsigned(pixels[2 * i]) << 8) | pixels[2 * i + 1];
        mountainHeights[i] = float(sample) * (mountainElevationRange / 65535.f);
    }

    // Recover the escarpments softened by resampling. Local relief keeps
    // the extra ridges aligned to the surveyed spurs and drainage channels.
    if (width < 512 || depth < 512) return;
    const auto survey = mountainHeights;
    for (unsigned j = depth / 2; j + 12 < depth; ++j) {
        for (unsigned i = 12; i + 12 < width; ++i) {
            size_t k = size_t(j) * width + i;
            float y = survey[k];
            if (y < 11.f) continue;
            auto highPass = [&](unsigned d) {
                return y - .25f * (survey[k-d] + survey[k+d] + survey[k-width*d] + survey[k+width*d]);
            };
            float x = float(i) * (2.f * mountainHalfSpan / width);
            float z = float(j) * (2.f * mountainHalfSpan / depth);
            float strata = ridgedFbm(.29f*x + .08f*z, .16f*z - .03f*x);
            float relief = .86f * highPass(4) + .38f * highPass(12);
            mountainHeights[k] += smooth(11.f, 34.f, y) *
                                  (std::clamp(relief, -1.05f, 1.05f) + .94f * (strata - .48f));
        }
    }
}

float meadowCover(float x, float z) {
    float radius = hypotf(x, z);
    float mosaic = .57f * fbm(x * .19f - 2.4f, z * .19f + 1.8f)
                 + .30f * noise(x * .59f + .41f, z * .59f - 5.3f)
                 + .13f * noise(x * 1.9f - 6.4f, z * 1.9f + .3f);
    float cover = smooth(.29f, .69f, mosaic) * smooth(1.29f, 2.65f, radius);
    // A broken track bends around the hearth and fades into the standing grass.
    float trackX = 1.25f - .21f * z + .24f * sinf(z * .69f);
    float track = (1.f - smooth(.23f, .96f, fabsf(x - trackX))) * smooth(-8.5f, -3.2f, z)
                * (1.f - smooth(-1.5f, .2f, z));
    cover *= 1.f - .94f * track;
    if (radius < 4.3f) {
        for (const auto& basin : rainBasins)
            cover *= smooth(.71f, 1.23f, basinDistance(basin, x, z));
    }
    return cover;
}

float MountainSurface::forestCover(float x, float z) const {
    if (!size) return 0.f;
    auto texel = [this](float coord) {
        float index = (.5f + coord / (2.f * mountainHalfSpan)) * size - .5f;
        return std::clamp(index, 0.f, float(size - 1));
    };
    float u = texel(x), v = texel(z);
    int i = std::min(size - 2, int(u)), j = std::min(size - 2, int(v));
    auto opacity = [this](int col, int row) { return bgra[4 * (size_t(row) * size + col) + 3] / 255.f; };
    float a = u - i, b = v - j;
    return (opacity(i, j) * (1.f - a) + opacity(i + 1, j) * a) * (1.f - b) +
           (opacity(i, j + 1) * (1.f - a) + opacity(i + 1, j + 1) * a) * b;
}

float groundHeight(float x, float z) {
    float r = hypotf(x, z);
    float pitCollar = 0.f;
    if (r < 1.78f) {
        // Let soil accumulate between the stones and grade into the clearing.
        float soil = noise(x * 4.1f + 2.f, z * 4.1f - .8f);
        float collarRadius = r + .10f * (soil - .5f);
        pitCollar = (.115f + .026f * soil) * smooth(1.73f, 1.02f, collarRadius) * smooth(.59f, .97f, r);
    }
    float pitBowl   = -.035f * smooth(.82f, .25f, r);
    float ground    = (fbm(x * .11f, z * .11f) - .48f) * .62f * smooth(1.6f, 8.5f, r)
                    + (noise(x * .34f, z * .34f) - .5f) * .12f * smooth(1.5f, 5.f, r);
    if (r < 4.4f) {
        for (const auto& basin : rainBasins) {
            float d = basinDistance(basin, x, z);
            if (d >= 1.24f) continue;
            float shape = d + .19f * (noise(x * 3.8f, z * 3.8f) - .5f);
            float sediment = rainWaterLevel - .078f + .146f * smooth(.20f, 1.02f, shape);
            ground += (sediment - pitCollar - pitBowl - ground) * (1.f - smooth(.88f, 1.24f, d));
        }
    }

    float angle = atan2f(x, z);
    float dist = r + 18.f * (fbm(x * .031f, z * .031f) - .5f);

    // Mid-distance forested foothills
    float hills = smooth(14.f, 52.f, r) * (4.2f * fbm(x * .042f, z * .042f) + 1.15f * sinf(x * .068f + .5f));
    float blend = mountainBlend(x, z);
    if (blend >= 1.f) return pitCollar + pitBowl + ground + measuredMountainHeight(x, z);

    // Sharp jagged Alpine mountain ranges via ridged multifractal
    float rMid = 96.f + 10.f * sinf(3.f * angle + .55f) + 4.5f * cosf(6.f * angle);
    float rFar = 158.f + 15.f * cosf(3.f * angle + .25f);
    float midBand = std::clamp(1.f - fabsf(dist - rMid) / 44.f, 0.f, 1.f);
    float farBand = std::clamp(1.f - fabsf(dist - rFar) / 62.f, 0.f, 1.f);
    // A smooth band edge avoids a visible circular shelf where the mountain
    // field starts and gives the foothills a more natural roll into the peaks.
    float bandMid = midBand * midBand * (3.f - 2.f * midBand);
    float bandFar = farBand * farBand * (3.f - 2.f * farBand);

    // Keep the large silhouette broad and calm, then add restrained ridges on
    // top. The previous full-strength ridged fields made isolated needle peaks.
    float alpineRidge = .58f * ridgedFbm(x * .022f + 1.7f, z * .022f - 2.3f)
                      + .42f * fbm(x * .012f - 1.1f, z * .012f + 2.7f);
    float crags       = .38f * ridgedFbm(x * .052f - 4.1f, z * .052f + 3.2f)
                      + .62f * fbm(x * .028f + 2.2f, z * .028f - 1.7f);
    float broad       = fbm(x * .016f + 3.f, z * .016f);

    // Subtle saddle dip in the valley pass toward the moon (angle ~ +0.34 rad)
    float moonPass = 1.f - .38f * expf(-powf((angle - .35f) / .24f, 2.f));

    float mountain = bandMid * (4.f + 15.f * alpineRidge + 5.f * crags + 5.f * broad)
                   + bandFar * (10.f + 27.f * alpineRidge + 9.f * crags + 8.f * broad);
    mountain *= moonPass;

    // Rounded overlapping massifs keep the skyline mountainous without the
    // artificial diamond profile produced by intersecting absolute values.
    auto summit = [&](float cx, float cz, float height, float sx, float sz, float skew) {
        float dx = (x - cx) / sx, dz = (z - cz) / sz;
        float warp = .24f * (fbm(x * .038f, z * .038f) - .5f);
        float qx = dx + skew * dz + warp;
        float qz = dz - .20f * dx - warp;
        float radial = sqrtf(qx * qx + qz * qz);
        float peak = 1.f - smooth(.0f, 1.f, radial);
        float ridge = .82f + .18f * fbm(x * .045f + cx * .01f, z * .045f + cz * .01f);
        return peak * (height * (.70f + .30f * ridge) + 10.f * alpineRidge + 5.f * crags);
    };
    mountain = std::max(mountain, summit(-58.f, 120.f, 44.f, 54.f, 38.f, .42f));
    mountain = std::max(mountain, summit(-24.f, 136.f, 35.f, 38.f, 36.f, -.28f));
    mountain = std::max(mountain, summit( 64.f, 128.f, 42.f, 50.f, 40.f, -.35f));
    mountain = std::max(mountain, summit( 96.f, 118.f, 45.f, 54.f, 38.f, .30f));

    float height = hills + mountain;
    if (blend > 0.f) height += (measuredMountainHeight(x, z) - height) * blend;
    return pitCollar + pitBowl + ground + height;
}

std::vector<Vertex> makeLandscape(size_t& meadowStart, size_t& meadowEnd, const std::filesystem::path& scannedRocks,
                                  const std::filesystem::path& saplings, const std::filesystem::path& matureFirs,
                                  const MountainSurface& surface,
                                  std::vector<TreeWindRange>& trees, HearthMesh& fuel) {
    Builder b;
    // Reserve the unindexed terrain and tree triangles before building the scene.
    b.v.reserve(3 * 8'900'000);
    auto grid = b.terrainGrid();
    b.hearth(loadScannedRocks(scannedRocks), fuel);
    b.clearingDebris();
    meadowStart = b.v.size();
    b.meadow();
    b.wildflowers();
    meadowEnd = b.v.size();
    b.forest(loadFirs(saplings), loadFirs(matureFirs), surface);
    b.settlePlants();
    b.understory();
    b.fallenLeaves();
    b.forestLitter();
    const size_t terrainStart = b.v.size();
    b.terrain(grid);
    b.canopyOcclusion(terrainStart);
    trees = std::move(b.trees);
    return std::move(b.v);
}
