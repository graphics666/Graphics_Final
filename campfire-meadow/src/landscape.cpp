#include "landscape.h"
#include <array>
#include <random>
#include <cstdint>
#include <algorithm>
#include <cmath>

namespace {
constexpr float pi = 3.14159265f;

float smooth(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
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
    float e = r < 20.f ? .14f : (r < 70.f ? .28f : .55f);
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
    AshBed = 10
};

struct Builder {
    std::vector<Vertex> v;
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

    void terrain() {
        std::vector<float> axis{0.f};
        for (float x = 0.f; x < 245.f;) {
            if (x < 9.f)       x += .28f;
            else if (x < 24.f) x += .58f;
            else if (x < 72.f) x += 1.05f;
            else if (x < 155.f) x += 1.45f;
            else               x += 2.05f;
            axis.push_back(x);
        }
        auto positive = axis;
        for (size_t i = 1; i < positive.size(); ++i) axis.push_back(-positive[i]);
        std::sort(axis.begin(), axis.end());
        size_t n = axis.size();
        std::vector<Vertex> grid;
        grid.reserve(n * n);
        for (float z : axis) {
            for (float x : axis) {
                grid.push_back(vert({x, groundHeight(x, z), z}, surfaceNormal(x, z), Earth, 1.f, x, z));
            }
        }
        for (size_t i = 0; i + 1 < n; ++i) {
            for (size_t j = 0; j + 1 < n; ++j) {
                size_t a = i * n + j;
                tri(grid[a], grid[a + n], grid[a + 1]);
                tri(grid[a + 1], grid[a + n], grid[a + n + 1]);
            }
        }
    }

    // Organic, bark-sculpted curved log/trunk with optional caps
    void log(Vec3 a, Vec3 b, float radius, float endRadius, int mat, int sides = 14, int segs = 1, float bend = 0.f) {
        Vec3 axis = Normalize(b - a);
        Vec3 side = Normalize(Cross(axis, fabsf(axis.y) > .9f ? Vec3{1, 0, 0} : Vec3{0, 1, 0}));
        Vec3 up = Cross(axis, side);
        float offset = random(), length = Length(b - a);
        float knotPhase = random(0.f, 6.28f);

        auto ringPoint = [&](int seg, int i, float& outU, float& outV, Vec3& outNorm) -> Vec3 {
            float t = float(seg) / float(segs);
            float u = float(i) / float(sides);
            float ang = u * 2.f * pi;
            float rBase = radius + (endRadius - radius) * t;
            // Subtle organic bark ridges & knots for hero firewood
            float barkDisp = 1.f;
            if (mat == Firewood) {
                barkDisp += .075f * sinf(ang * 5.f + t * 4.5f + knotPhase)
                          + .045f * cosf(ang * 9.f - t * 8.f + offset * 12.f);
            }
            Vec3 radial = side * cosf(ang) + up * sinf(ang);
            Vec3 center = a + (b - a) * t + up * (sinf(t * pi) * bend);
            outU = u;
            outV = t * length;
            outNorm = Normalize(radial);
            return center + radial * (rBase * barkDisp);
        };

        for (int seg = 0; seg < segs; ++seg) {
            for (int i = 0; i < sides; ++i) {
                int iNext = (i + 1) % sides;
                float u0, v0, u1, v1, u2, v2, u3, v3;
                Vec3 n0, n1, n2, n3;
                Vec3 p0 = ringPoint(seg, i, u0, v0, n0);
                Vec3 p1 = ringPoint(seg, iNext, u1, v1, n1);
                Vec3 p2 = ringPoint(seg + 1, i, u2, v2, n2);
                Vec3 p3 = ringPoint(seg + 1, iNext, u3, v3, n3);
                if (iNext == 0) { u1 = 1.f; u3 = 1.f; }
                Vertex vp0 = vert(p0, n0, mat, offset, u0, v0);
                Vertex vp1 = vert(p1, n1, mat, offset, u1, v1);
                Vertex vp2 = vert(p2, n2, mat, offset, u2, v2);
                Vertex vp3 = vert(p3, n3, mat, offset, u3, v3);
                tri(vp0, vp2, vp1);
                tri(vp1, vp2, vp3);

                if (mat == Firewood && seg == 0) {
                    float a0 = u0 * 2.f * pi, a1 = u1 * 2.f * pi;
                    tri(vert(a, axis * -1.f, EndGrain, offset, .5f, .5f),
                        vert(p0, axis * -1.f, EndGrain, offset, .5f + .5f * cosf(a0), .5f + .5f * sinf(a0)),
                        vert(p1, axis * -1.f, EndGrain, offset, .5f + .5f * cosf(a1), .5f + .5f * sinf(a1)));
                }
                if (mat == Firewood && seg == segs - 1) {
                    float a0 = u0 * 2.f * pi, a1 = u1 * 2.f * pi;
                    tri(vert(b, axis, EndGrain, offset, .5f, .5f),
                        vert(p2, axis, EndGrain, offset, .5f + .5f * cosf(a0), .5f + .5f * sinf(a0)),
                        vert(p3, axis, EndGrain, offset, .5f + .5f * cosf(a1), .5f + .5f * sinf(a1)));
                }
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
                float n1 = noise(dir.x * 2.4f + sx, dir.z * 2.4f + sz + dir.y * 2.0f);
                float n2 = noise(dir.x * 5.6f - sx, dir.z * 5.6f + sz - dir.y * 4.9f);
                float bump = .80f + .28f * n1 + .11f * n2;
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
                Vec3 fn1 = Cross(pts[i1] - pts[i0], pts[i2] - pts[i0]);
                Vec3 fn2 = Cross(pts[i1] - pts[i2], pts[i3] - pts[i2]);
                norms[i0] = norms[i0] + fn1; norms[i1] = norms[i1] + fn1 + fn2;
                norms[i2] = norms[i2] + fn1 + fn2; norms[i3] = norms[i3] + fn2;
            }
        }
        for (auto& nm : norms) nm = Length(nm) > 1e-7f ? Normalize(nm) : Vec3{0.f, 1.f, 0.f};
        for (int j = 0; j < rings; ++j) {
            for (int i = 0; i < sides; ++i) {
                int k = (i + 1) % sides;
                int i0 = j * sides + i, i1 = (j + 1) * sides + i, i2 = j * sides + k, i3 = (j + 1) * sides + k;
                tri(vert(pts[i0], norms[i0], mat, tint), vert(pts[i1], norms[i1], mat, tint), vert(pts[i2], norms[i2], mat, tint));
                tri(vert(pts[i2], norms[i2], mat, tint), vert(pts[i1], norms[i1], mat, tint), vert(pts[i3], norms[i3], mat, tint));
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

    void hearth() {
        ashMound();

        // Dense bed of glowing jagged charcoal & embers
        for (int i = 0; i < 82; ++i) {
            float a = random(0.f, 2.f * pi);
            float r = sqrtf(random()) * .82f;
            float s = random(.045f, .14f);
            float x = r * cosf(a), z = r * sinf(a);
            float y = groundHeight(x, z) + .10f * (1.f - r * r * .9f) + .02f;
            rock({x, y, z}, {s * 1.35f, s * .65f, s * .95f}, Coal, 5, 8);
        }

        // Authentic multi-layered tepee & cross-lay split firewood logs
        for (int i = 0; i < 8; ++i) {
            float a = 2.f * pi * i / 8.f + random(-.16f, .16f);
            float r = random(.76f, .96f);
            Vec3 base{cosf(a) * r, .15f, sinf(a) * r};
            Vec3 top{cosf(a + 2.15f) * random(.16f, .30f), random(.70f, 1.05f), sinf(a + 2.15f) * random(.16f, .30f)};
            log(base, top, random(.115f, .165f), random(.075f, .115f), Firewood, 16, 5, random(-.03f, .035f));
        }
        // Lower cross-logs nestled deep in the coals
        log({-.84f, .18f, -.44f}, {.68f, .27f, -.18f}, .12f, .145f, Firewood, 16, 5, .02f);
        log({-.52f, .19f, .64f}, {.72f, .24f, -.38f}, .11f, .135f, Firewood, 16, 5, -.02f);
        log({.35f, .16f, -.72f}, {-.48f, .38f, .52f}, .095f, .115f, Firewood, 14, 4, .015f);

        // Fallen twigs & spare kindling around the outside of the hearth
        for (int i = 0; i < 24; ++i) {
            float a = random(0.f, 2.f * pi);
            float r = random(1.38f, 3.6f);
            float x = cosf(a) * r, z = sinf(a) * r;
            float dirA = random(0.f, 2.f * pi);
            float len = random(.28f, .78f);
            float x2 = x + cosf(dirA) * len, z2 = z + sinf(dirA) * len;
            float y1 = groundHeight(x, z) + .018f;
            float y2 = groundHeight(x2, z2) + .018f;
            log({x, y1, z}, {x2, y2, z2}, random(.014f, .030f), random(.008f, .020f), Trunk, 7, 2, .01f);
        }

        // Hero foreground boulder cluster (bottom right, grounded with satellite pebbles)
        auto boulder = [&](float x, float z, Vec3 dim) {
            float y = groundHeight(x, z) + dim.y * .16f;
            rock({x, y, z}, dim, Stone, 9, 14);
        };
        boulder(1.78f, -3.55f, {.44f, .24f, .34f});
        boulder(2.22f, -3.32f, {.19f, .12f, .16f});
        boulder(1.42f, -3.72f, {.13f, .08f, .11f});
        boulder(-2.45f, -3.15f, {.36f, .19f, .29f});
        boulder(-2.78f, -2.92f, {.16f, .09f, .14f});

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

    // Lush, multi-tier curved 3D meadow grass, wild dry reeds & woodland herbs
    void meadow() {
        auto addBlade = [&](Vec3 root, float angle, float h, float w, float droop, float tint, bool detailed, bool seedHead) {
            float cs = cosf(angle), sn = sinf(angle);
            Vec3 side{sn * w, 0.f, -cs * w};
            Vec3 dir{cs, 0.f, sn};
            Vec3 normal = Normalize({-cs * .45f, .82f, -sn * .45f});

            if (detailed) {
                // 3-segment gracefully arching blade (5 triangles)
                Vec3 p1 = root + Vec3{0.f, h * .38f, 0.f} + dir * (h * droop * .14f);
                Vec3 p2 = root + Vec3{0.f, h * .74f, 0.f} + dir * (h * droop * .48f);
                Vec3 tip = root + Vec3{0.f, h * (1.f - droop * .12f), 0.f} + dir * (h * droop);
                Vec3 n1 = Normalize(normal + Vec3{0.f, .12f, 0.f});
                Vec3 n2 = Normalize(dir * .38f + Vec3{0.f, .92f, 0.f});
                auto bv = [&](Vec3 p, Vec3 n, float u, float v) { return vert(p, n, Grass, tint, u, v); };
                auto l0 = bv(root - side, normal, 0.f, 0.f),      r0 = bv(root + side, normal, 1.f, 0.f);
                auto l1 = bv(p1 - side * .78f, n1, 0.f, .38f),    r1 = bv(p1 + side * .78f, n1, 1.f, .38f);
                auto l2 = bv(p2 - side * .42f, n2, 0.f, .74f),    r2 = bv(p2 + side * .42f, n2, 1.f, .74f);
                auto vt = bv(tip, n2, .5f, 1.f);
                tri(l0, r0, l1); tri(r0, r1, l1);
                tri(l1, r1, l2); tri(r1, r2, l2);
                tri(l2, r2, vt);
                if (seedHead) {
                    Vec3 head = tip + dir * .035f + Vec3{0.f, .058f, 0.f};
                    tri(vert(tip - side * .65f, n2, GrassSeed, tint, 0.f, .85f),
                        vert(tip + side * .65f, n2, GrassSeed, tint, 1.f, .85f),
                        vert(head, n2, GrassSeed, tint, .5f, 1.f));
                }
            } else {
                // 2-segment midground blade (3 triangles)
                Vec3 mid = root + Vec3{0.f, h * .60f, 0.f} + dir * (h * droop * .28f);
                Vec3 tip = root + Vec3{0.f, h, 0.f} + dir * (h * droop);
                auto bv = [&](Vec3 p, float u, float v) { return vert(p, normal, Grass, tint, u, v); };
                auto l0 = bv(root - side, 0.f, 0.f), r0 = bv(root + side, 1.f, 0.f);
                auto l1 = bv(mid - side * .52f, 0.f, .60f), r1 = bv(mid + side * .52f, 1.f, .60f);
                tri(l0, r0, l1); tri(r0, r1, l1); tri(l1, r1, bv(tip, .5f, 1.f));
            }
        };

        // Pass 1: Hero Foreground & Midground Lush Clumped Grass (high density around clearing)
        for (int i = 0; i < 42000; ++i) {
            float a = random(0.f, 2.f * pi);
            float r = 1.24f + powf(random(), .82f) * 14.5f;
            float x = r * cosf(a), z = r * sinf(a);
            // Natural wear/bare earth right around the hearth stones + organic patchiness
            float cover = fbm(x * .52f + 1.3f, z * .52f - .7f);
            float hearthClear = smooth(1.24f, 2.65f, r);
            if (random() > (.22f + .88f * cover) * (.28f + .72f * hearthClear)) continue;
            // Avoid growing right through the hero foreground boulder
            if (hypotf(x - 1.78f, z + 3.55f) < .42f) continue;

            float baseH = random(.065f, .24f) * (.55f + .95f * cover) * (.65f + .35f * hearthClear);
            float clumpTint = random();
            int blades = r < 7.5f ? 6 : 4;
            bool detailed = (r < 8.5f);
            for (int j = 0; j < blades; ++j) {
                float angle = random(0.f, 2.f * pi);
                float reach = random(.008f, .105f);
                float bx = x + cosf(angle) * reach;
                float bz = z + sinf(angle) * reach;
                float h = baseH * random(.58f, 1.55f);
                float w = random(.0055f, .0135f) * (detailed ? 1.f : 1.15f);
                float droop = random(.38f, .88f);
                float bTint = std::clamp(clumpTint + random(-.14f, .14f), 0.f, 1.f);
                Vec3 root{bx, groundHeight(bx, bz) - .022f, bz};
                addBlade(root, angle + random(-.35f, .35f), h, w, droop, bTint, detailed, j == 0 && bTint > .84f);
            }
        }

        // Pass 2: Farther Clearing Meadow Carpet (r = 12m .. 34m)
        for (int i = 0; i < 24000; ++i) {
            float a = random(0.f, 2.f * pi);
            float r = 11.5f + powf(random(), .78f) * 23.5f;
            float x = r * cosf(a), z = r * sinf(a);
            float cover = fbm(x * .38f, z * .38f);
            if (random() > .32f + .78f * cover) continue;
            float baseH = random(.12f, .31f) * (.68f + .65f * cover);
            float tint = random();
            for (int j = 0; j < 4; ++j) {
                float angle = random(0.f, 2.f * pi);
                float reach = random(.02f, .16f);
                float bx = x + cosf(angle) * reach, bz = z + sinf(angle) * reach;
                Vec3 root{bx, groundHeight(bx, bz) - .025f, bz};
                addBlade(root, angle, baseH * random(.7f, 1.4f), random(.010f, .019f), random(.42f, .78f), tint, false, false);
            }
        }

        // Pass 3: Low Woodland Fern / Wild Herb Rosettes near rocks and clearing perimeter
        for (int i = 0; i < 220; ++i) {
            float a = random(0.f, 2.f * pi);
            float r = random(3.2f, 15.5f);
            float x = r * cosf(a), z = r * sinf(a);
            if (noise(x * .45f, z * .45f) < .48f) continue;
            float baseY = groundHeight(x, z) - .02f;
            float frondH = random(.22f, .44f);
            float tint = random(.04f, .24f); // deep rich fern green
            int fronds = 9;
            for (int k = 0; k < fronds; ++k) {
                float fa = 2.f * pi * k / fronds + random(-.22f, .22f);
                addBlade({x, baseY, z}, fa, frondH * random(.75f, 1.25f), random(.024f, .038f), random(.78f, 1.15f), tint, true, false);
            }
        }
    }

    // Lush 3D Alpine Spruce / Fir with crossed multi-layered drooping boughs
    void pine(float x, float z, float h) {
        Vec3 base{x, groundHeight(x, z) - .22f, z};
        const float hue = random(.10f, .92f);
        const float wid = h * random(.135f, .215f);
        Vec3 lean{random(-.035f, .035f) * h, 0.f, random(-.035f, .035f) * h};
        Vec3 top = base + Vec3{0.f, h * .99f, 0.f} + lean;
        log(base, top, h * .018f, h * .0025f, Trunk, 7, 1, 0.f);

        int whorls = h > 6.5f ? 22 : (h > 4.2f ? 17 : 12);
        for (int j = 0; j < whorls; ++j) {
            float f = float(j) / float(whorls);
            float level = .09f + .89f * f;
            // Classic alpine spruce conical silhouette with irregular natural width
            float crownProfile = powf(1.f - f, .78f) * (.62f + .38f * smooth(0.f, .20f, f));
            float radius = wid * crownProfile * random(.84f, 1.16f);
            int count = std::max(4, int(9.5f - 4.5f * f));
            float rotation = random(0.f, 2.f * pi);
            Vec3 whorlCenter = base + (top - base) * level;

            for (int k = 0; k < count; ++k) {
                float a = rotation + 2.f * pi * k / count + random(-.24f, .24f);
                Vec3 dir{cosf(a), 0.f, sinf(a)};
                Vec3 side{-dir.z, 0.f, dir.x};
                float len = radius * random(.78f, 1.24f);
                float spread = len * random(.40f, .62f);
                float droopMid = h * (.048f * (1.f - f * .65f));
                float droopTip = h * (random(.085f, .135f) * (1.f - f * .58f));

                Vec3 root = whorlCenter + Vec3{0.f, h * .045f, 0.f};
                Vec3 mid  = root + dir * (len * .46f) - Vec3{0.f, droopMid, 0.f};
                Vec3 tip  = root + dir * len          - Vec3{0.f, droopTip, 0.f};
                Vec3 norm = Normalize(dir * .48f + Vec3{0.f, .86f, 0.f});

                auto leaf = [&](Vec3 p, Vec3 n, float u, float v) { return vert(p, n, Needles, hue, u, v); };
                // Primary horizontal drooping bough fan
                auto l  = leaf(root - side * spread * .68f, norm, 0.f, 0.f);
                auto r  = leaf(root + side * spread * .68f, norm, 1.f, 0.f);
                auto m  = leaf(mid  - side * spread,        norm, 0.f, .48f);
                auto n  = leaf(mid  + side * spread,        norm, 1.f, .48f);
                auto tl = leaf(tip  - side * spread * .62f, norm, 0.f, 1.f);
                auto tr = leaf(tip  + side * spread * .62f, norm, 1.f, 1.f);
                tri(l, r, m); tri(r, n, m); tri(m, n, tl); tri(n, tr, tl);

                // Secondary tilted 3D crest card for volumetric branch fullness from side angles
                if ((k + j) % 2 == 0) {
                    Vec3 upTilt = Normalize(Vec3{0.f, .82f, 0.f} + side * .57f);
                    float vSpread = spread * .56f;
                    Vec3 cNorm = Normalize(dir * .35f + side * .75f + Vec3{0.f, .55f, 0.f});
                    auto cl  = leaf(root - upTilt * vSpread * .55f, cNorm, 0.f, 0.f);
                    auto cr  = leaf(root + upTilt * vSpread * .55f, cNorm, 1.f, 0.f);
                    auto cm  = leaf(mid  - upTilt * vSpread * .82f, cNorm, 0.f, .50f);
                    auto cn  = leaf(mid  + upTilt * vSpread * .82f, cNorm, 1.f, .50f);
                    auto ctl = leaf(tip  - upTilt * vSpread * .45f, cNorm, 0.f, 1.f);
                    auto ctr = leaf(tip  + upTilt * vSpread * .45f, cNorm, 1.f, 1.f);
                    tri(cl, cr, cm); tri(cr, cn, cm); tri(cm, cn, ctl); tri(cn, ctr, ctl);
                }
            }
        }
    }

    void forest() {
        // Dense multi-depth alpine spruce forest wrapping the clearing and lower mountain flanks
        for (int i = 0; i < 2900; ++i) {
            float x = random(-108.f, 108.f), z = random(-104.f, 108.f);
            float r = hypotf(x, z);
            float gh = groundHeight(x, z);
            if (r < 14.5f || r > 118.f || gh > 22.f) continue;
            // Keep scenic corridor open straight ahead toward the mountain valley & moon
            if (z > 0.f && r < 38.f && fabsf(x - .18f * z) < 9.5f) continue;
            if (z > 20.f && fabsf(x - .34f * z) < 11.5f && r < 68.f) continue;
            if (noise(x * .055f + 2.1f, z * .055f - 1.4f) < .24f) continue;
            float hScale = .68f + .62f * noise(x * .11f, z * .11f);
            float h = random(3.2f, 9.4f) * hScale * (1.f - .28f * smooth(10.f, 22.f, gh));
            pine(x, z, h);
        }
        // Carefully framed hero spruces catching subtle firelight and moonlight along the clearing edge
        pine(-10.4f, 11.8f, 9.6f);
        pine(-12.6f, 14.2f, 7.2f);
        pine(-14.2f,  9.5f, 8.4f);
        pine(-16.5f, 18.0f, 10.8f);
        pine( 10.8f, 15.2f, 9.2f);
        pine( 13.4f, 13.0f, 7.6f);
        pine( 15.8f, 19.4f, 10.5f);
        pine( -8.8f, 21.5f, 8.2f);
    }
};
}

float groundHeight(float x, float z) {
    float r = hypotf(x, z);
    // Gentle dirt collar sealing the stone firepit ring cleanly into the meadow floor
    float pitCollar = .082f * smooth(1.65f, 1.02f, r) * smooth(.58f, .92f, r);
    float pitBowl   = -.035f * smooth(.82f, .25f, r);
    float ground    = (fbm(x * .11f, z * .11f) - .48f) * .62f * smooth(1.6f, 8.5f, r)
                    + (noise(x * .34f, z * .34f) - .5f) * .12f * smooth(1.5f, 5.f, r);

    float angle = atan2f(x, z);
    float dist = r + 18.f * (fbm(x * .031f, z * .031f) - .5f);

    // Mid-distance forested foothills
    float hills = smooth(14.f, 52.f, r) * (4.2f * fbm(x * .042f, z * .042f) + 1.15f * sinf(x * .068f + .5f));

    // Sharp jagged Alpine mountain ranges via ridged multifractal
    float rMid = 96.f + 13.f * sinf(3.f * angle + .55f) + 7.f * cosf(6.f * angle);
    float rFar = 158.f + 20.f * cosf(3.f * angle + .25f);
    float bandMid = std::max(0.f, 1.f - fabsf(dist - rMid) / 42.f);
    float bandFar = std::max(0.f, 1.f - fabsf(dist - rFar) / 58.f);

    float alpineRidge = ridgedFbm(x * .026f + 1.7f, z * .026f - 2.3f);
    float crags       = ridgedFbm(x * .068f - 4.1f, z * .068f + 3.2f);
    float broad       = fbm(x * .019f + 3.f, z * .019f);

    // Subtle saddle dip in the valley pass toward the moon (angle ~ +0.34 rad)
    float moonPass = 1.f - .38f * expf(-powf((angle - .35f) / .24f, 2.f));

    float mountain = bandMid * (5.f + 22.f * alpineRidge + 8.f * crags + 7.f * broad)
                   + bandFar * (13.f + 38.f * alpineRidge + 14.f * crags + 12.f * broad);
    mountain *= moonPass;

    // Sculpted jagged Alpine massifs (broad craggy ridges, not conical pyramids)
    auto summit = [&](float cx, float cz, float height, float sx, float sz, float skew) {
        float dx = (x - cx) / sx, dz = (z - cz) / sz;
        float warp = .24f * (fbm(x * .038f, z * .038f) - .5f);
        float ar = std::max(fabsf(dx + skew * dz + warp), fabsf(dz - .26f * dx - warp));
        float peak = powf(std::max(0.f, 1.f - ar), .95f);
        return peak * (height * .76f + 18.f * alpineRidge + 10.f * crags);
    };
    mountain = std::max(mountain, summit(-58.f, 120.f, 44.f, 54.f, 38.f, .42f));
    mountain = std::max(mountain, summit(-24.f, 136.f, 35.f, 38.f, 36.f, -.28f));
    mountain = std::max(mountain, summit( 64.f, 128.f, 42.f, 50.f, 40.f, -.35f));
    mountain = std::max(mountain, summit( 96.f, 118.f, 45.f, 54.f, 38.f, .30f));

    return pitCollar + pitBowl + ground + hills + mountain;
}

std::vector<Vertex> makeLandscape(size_t& shadowVertices) {
    Builder b;
    b.v.reserve(4600000);
    b.terrain();
    b.hearth();
    shadowVertices = b.v.size();
    b.meadow();
    b.forest();
    return std::move(b.v);
}
