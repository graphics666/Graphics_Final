#version 430 core
layout(binding=0) uniform sampler3D noiseAtlas;
layout(binding=1) uniform sampler3D densityField;
layout(binding=2) uniform sampler3D lightField;
uniform vec3 rightAxis,upAxis,frontAxis,eye,moonDirection;
uniform vec2 resolution,projection;
uniform float clockTime;
out vec4 color;

float hash(vec2 p) {
    vec3 q = fract(p.xyx * .1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

// Multi-temperature crisp pinpoint starfield (blue-white, pure white, warm gold stars)
vec3 starLayer(vec3 rd, float freq, float thresh) {
    vec2 coord = vec2(atan(rd.x, rd.z), asin(clamp(rd.y, -1.0, 1.0))) * freq;
    vec2 cell = floor(coord);
    float rnd = hash(cell);
    if (rnd < thresh) return vec3(0.0);
    vec2 center = .18 + .64 * vec2(hash(cell + .14), hash(cell + .72));
    vec2 d = fract(coord) - center;
    float twinkle = .86 + .14 * sin(clockTime * (1.5 + 3.0 * hash(cell + .9)) + rnd * 62.8);
    float bright = exp(-dot(d, d) * 68.0) * (.18 + 2.2 * pow(hash(cell + .31), 5.5)) * twinkle;
    float temp = hash(cell + .57);
    vec3 starCol = mix(vec3(.66, .80, 1.0), vec3(1.0, .93, .82), temp);
    return starCol * bright;
}

float hg(float g, float mu) {
    return (1.0 - g * g) / pow(max(.012, 1.0 + g * g - 2.0 * g * mu), 1.5);
}

// Sub-voxel cloud edge erosion from volumetric-clouds for crisp, wispy cauliflower silhouettes
float edgeDensity(float coarse, vec3 pos) {
    vec3 p = pos - vec3(.048, .016, .015) * clockTime;
    vec2 med   = textureLod(noiseAtlas, p * .25 + .62, 0.0).rg;
    vec2 small = textureLod(noiseAtlas, p * .72 + .21, 0.0).rg;
    float erosion = .25 * med.r + .11 * small.r + .17 * (med.g - .5) + .09 * (small.g - .5);
    return max(coarse * .24, coarse - erosion * (1.0 - smoothstep(.14, .95, coarse))) * 1.24;
}

void main() {
    vec2 screen = (gl_FragCoord.xy / resolution * 2.0 - 1.0) / projection;
    vec3 rd = normalize(frontAxis + rightAxis * screen.x + upAxis * screen.y);
    float h = max(rd.y, 0.0);
    float angle = length(rd - moonDirection);

    // Deep velvet alpine night gradient (crisp sapphire horizon -> midnight indigo zenith)
    vec3 bg = mix(vec3(.021, .040, .080), vec3(.0015, .0045, .015), smoothstep(-.03, .54, h));
    bg = mix(bg, vec3(.008, .018, .042), smoothstep(.0, .18, h) * (1.0 - smoothstep(.18, .48, h)) * .30);

    // Subtle diagonal Milky Way star-dust veil arching across the upper-left sky
    float mwCoord = dot(rd, normalize(vec3(-.58, .36, .73)));
    float mwBand = exp(-mwCoord * mwCoord * 14.0) * smoothstep(.04, .35, h);
    float mwDust = texture(noiseAtlas, rd * 2.4 + vec3(.13, .41, .22)).g;
    float mwFine = texture(noiseAtlas, rd * 7.8 + vec3(.61, .19, .37)).g;
    bg += vec3(.016, .026, .050) * mwBand * smoothstep(.28, .80, mwDust) * (.55 + .9 * mwFine);

    // Multi-scale crisp stars (slightly dimmed right next to the bright moon halo)
    float moonGlare = exp(-angle * 7.5);
    float starVis = smoothstep(.01, .20, h) * (1.0 - .70 * moonGlare);
    bg += (starLayer(rd, 260.0, .988) * 1.35 + starLayer(rd, 440.0, .980) * .75 + starLayer(rd, 680.0, .984) * .38) * starVis;

    // Wide atmospheric lunar Mie corona + tight optical aureole
    bg += vec3(.065, .115, .225) * exp(-angle * 4.5)
        + vec3(.16, .24, .40) * exp(-angle * 15.0)
        + vec3(.48, .62, .86) * exp(-angle * 58.0);

    // High-detail lunar disc with realistic maria craters & subtle sunlit limb shading
    vec3 east = normalize(cross(vec3(0.0, 1.0, 0.0), moonDirection));
    vec2 lunar = vec2(dot(rd, east), dot(rd, cross(moonDirection, east))) / .0245;
    float r2 = dot(lunar, lunar);
    if (r2 < 1.0 && dot(rd, moonDirection) > 0.0) {
        vec3 normal = vec3(lunar, sqrt(1.0 - r2));
        float maria = texture(noiseAtlas, normal * .34 + .23).g * .64
                    + texture(noiseAtlas, normal * 1.05 + .41).g * .24
                    + texture(noiseAtlas, normal * 2.60 + .17).g * .12;
        float phase = .68 + .32 * max(dot(normal, normalize(vec3(-.32, .22, 1.0))), 0.0);
        vec3 disc = vec3(1.85, 2.04, 2.26) * (.48 + .64 * smoothstep(.24, .68, maria)) * phase * (.72 + .28 * normal.z);
        bg = mix(bg, disc, smoothstep(0.0, .06, 1.0 - r2));
    }

    // Cinema-grade 3D volumetric moonlit clouds (multi-scattering + silver lining + edge erosion)
    vec3 ro = vec3(0.0, 2.0, -8.0) + eye * .002;
    vec3 travel = normalize(vec3(rd.x * 1.62 + .50 * rd.z, rd.y * 1.44 - .05 * rd.z, rd.z));
    vec3 inv = mix(vec3(-1.0), vec3(1.0), greaterThanEqual(travel, vec3(0.0))) / max(abs(travel), vec3(1e-5));
    vec3 u = (vec3(-29.0, -4.0, -8.0) - ro) * inv;
    vec3 v = (vec3( 29.0, 21.0, 54.0) - ro) * inv;
    vec3 lo = min(u, v), hi = max(u, v);
    float near = max(0.0, max(lo.x, max(lo.y, lo.z)));
    float far  = min(hi.x, min(hi.y, hi.z));

    float trans = 1.0;
    vec3 sum = vec3(0.0);
    if (far > near) {
        const int kSteps = 168;
        float dt = (far - near) / float(kSteps);
        float t = near + dt * (.24 + .52 * hash(gl_FragCoord.xy));
        float mu = dot(moonDirection, rd);
        // Dual-lobe silver lining: crisp forward Mie glint near the moon + broad isotropic scatter
        float phase = .36 + .12 * hg(.68, mu) + .035 * hg(.88, mu);
        vec3 moonBeam = vec3(.46, .60, .86);
        vec3 skyAmb   = vec3(.020, .034, .060);
        vec3 skyMist  = vec3(.024, .045, .085);

        for (int i = 0; i < kSteps; ++i, t += dt) {
            vec3 p = ro + travel * t;
            vec3 uv = (p - vec3(-29.0, -4.0, -8.0)) / vec3(58.0, 25.0, 62.0);
            uv.x += .010 * sin(.019 * clockTime + .16 * p.y) + .005 * sin(.029 * clockTime + .10 * p.z);
            float d = texture(densityField, uv).r;
            if (d < .0025) continue;
            d = edgeDensity(d, p);
            if (d < .002) continue;

            vec2 optical = texture(lightField, uv).rg;
            float tau = 3.35 * optical.r;
            float direct = exp(-tau);
            float multi1 = exp(-.24 * tau);
            float multi2 = exp(-.08 * tau);
            float ambAccess = .18 + .82 * optical.g;

            vec3 source = skyAmb * ambAccess
                        + moonBeam * (phase * direct + .105 * multi1 + .026 * multi2);
            source = mix(source, skyMist, 1.0 - exp(-max(t - 16.0, 0.0) * .010));

            float absorb = 1.0 - exp(-d * dt * 3.1);
            sum += trans * absorb * source;
            trans *= 1.0 - absorb;
            if (trans < .005) break;
        }
    }
    color = vec4(sum + trans * bg, 1.0);
}
