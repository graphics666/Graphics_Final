#version 430 core
in vec3 worldPos,worldNormal;
in vec2 texcoord;
flat in int material;
in float tint;

layout(binding=0) uniform sampler3D noiseAtlas;
layout(binding=3) uniform sampler2D branchMap;
layout(binding=4) uniform sampler2D pitColor;
layout(binding=5) uniform sampler2D floorMap;
layout(binding=6) uniform sampler2D barkMap;
layout(binding=7) uniform sampler2D alpineMap;
layout(binding=8) uniform samplerCube fireShadow;
layout(binding=11) uniform sampler2D pitNormal;
layout(binding=12) uniform sampler2D cliffMap;
layout(binding=13) uniform sampler2D cliffNormal;
layout(binding=14) uniform sampler2D floorNormal;

uniform vec3 eye,moonDirection;
uniform float clockTime;
out vec4 color;

const vec3 firePos  = vec3(0.0, 1.16, 0.0);
const vec3 emberPos = vec3(0.0, 0.34, 0.0);
const float PI = 3.14159265;

float flicker(float t) {
    return .96 + .062 * sin(7.9 * t) + .044 * sin(13.1 * t + 1.4) + .026 * sin(22.3 * t + .5);
}

// Dual-scale rotated UV sampling eliminates visible tiling on forest floor & cliffs
vec3 sampleNoTile(sampler2D tex, vec2 uv, float scale2) {
    vec2 uv2 = mat2(.80, -.60, .60, .80) * (uv * scale2) + vec2(.37, .71);
    float blend = smoothstep(.22, .78, texture(noiseAtlas, vec3(uv * .16, .25)).g);
    return mix(texture(tex, uv).rgb, texture(tex, uv2).rgb, blend * .48);
}

// 16-tap distance-scaled soft PCF on the 2048^2 fire shadow cubemap
float shadowAt(vec3 p, vec3 n) {
    vec3 toLight = p - firePos;
    float dist = length(toLight);
    vec3 dir = toLight + n * (.018 + .0035 * dist);
    float major = max(abs(dir.x), max(abs(dir.y), abs(dir.z)));
    float ref = (24.0 - 24.0 * .09 / max(major, .09)) / (24.0 - .09);
    float ndl = abs(dot(n, normalize(-toLight)));
    float bias = .00065 + .0011 * (1.0 - ndl);
    // Soft penumbra grows realistically with distance from the campfire area source
    float penumbra = (.012 + .0055 * smoothstep(1.2, 8.5, dist)) * major;
    float rot = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715)))) * 6.283185;
    float s = 0.0;
    for (int i = 0; i < 16; ++i) {
        float fi = (float(i) + .5) / 16.0;
        float r = sqrt(fi);
        float a = float(i) * 2.3999632 + rot;
        vec3 off = vec3(cos(a) * r, sin(a) * r, sin(a * 1.618 + float(i)) * r * .72) * penumbra;
        s += step(ref - bias, texture(fireShadow, dir + off).r);
    }
    return s / 16.0;
}

vec3 perturb(vec3 n, vec2 uv, vec3 detail, float strength) {
    vec3 p1 = dFdx(worldPos), p2 = dFdy(worldPos);
    vec2 u1 = dFdx(uv), u2 = dFdy(uv);
    vec3 a = cross(p2, n), b = cross(n, p1);
    vec3 tangent = a * u1.x + b * u2.x;
    vec3 bitangent = a * u1.y + b * u2.y;
    float inv = inversesqrt(max(1e-12, max(dot(tangent, tangent), dot(bitangent, bitangent))));
    return normalize(n + strength * inv * (tangent * detail.x + bitangent * detail.y));
}

// GGX Microfacet specular BRDF
float ggxSpec(vec3 n, vec3 v, vec3 l, float rough, float f0) {
    vec3 h = normalize(v + l);
    float ndh = max(dot(n, h), 0.0);
    float ndv = max(dot(n, v), .001);
    float ndl = max(dot(n, l), 0.0);
    float vdh = max(dot(v, h), 0.0);
    float a = rough * rough;
    float a2 = a * a;
    float denom = ndh * ndh * (a2 - 1.0) + 1.0;
    float D = a2 / (PI * denom * denom + 1e-5);
    float k = (rough + 1.0) * (rough + 1.0) * .125;
    float G = (ndv / (ndv * (1.0 - k) + k)) * (ndl / (ndl * (1.0 - k) + k));
    float F = f0 + (1.0 - f0) * pow(1.0 - vdh, 5.0);
    return (D * G * F) / (4.0 * ndv * ndl + 1e-4) * ndl;
}

void main() {
    vec3 p = worldPos;
    vec3 n = normalize(worldNormal);
    vec3 v = normalize(eye - p);
    float radius = length(p.xz);
    float dist = length(p - eye);

    vec3 base = vec3(.14);
    vec3 emission = vec3(0.0);
    float sss = 0.0;
    float rough = .78;
    float f0 = .035;
    float ao = 1.0;

    if (material == 0) {
        // Anti-tiled forest floor transitioning organically to alpine meadow & jagged rocky peaks
        vec3 floorCol = sampleNoTile(floorMap, p.xz * .40, .57);
        vec3 meadowCol = sampleNoTile(alpineMap, p.xz * .22 + vec2(.31, .66), .61);
        float earthMask = mix(.22, .94, 1.0 - smoothstep(1.35, 4.8, radius));
        base = mix(meadowCol * vec3(.86, .98, .74), floorCol * vec3(.96, .88, .78), earthMask);
        // Scorched soot & dark ash transition immediately inside/around the hearth collar
        float scorch = smoothstep(.78, 1.85, radius);
        base *= mix(.14, .82, scorch);
        // Grounding contact AO right under the firepit stone ring
        float pitContact = 1.0 - .55 * exp(-pow((radius - 1.08) / .24, 2.0));
        ao *= pitContact;
        rough = mix(.86, .66, smoothstep(.18, .65, floorCol.g));

        if (radius < 46.0) {
            vec3 fn1 = texture(floorNormal, p.xz * .40).rgb * 2.0 - 1.0;
            vec3 fn2 = texture(floorNormal, mat2(.8, -.6, .6, .8) * (p.xz * .23)).rgb * 2.0 - 1.0;
            n = perturb(n, p.xz * .40, normalize(fn1 + fn2 * .45), 1.25);
        }
        if (radius > 38.0) {
            float mtnBlend = smoothstep(38.0, 56.0, radius);
            vec3 weights = pow(abs(n), vec3(3.0));
            weights /= max(.001, dot(weights, vec3(1.0)));
            vec3 q = p * .085;
            vec3 q2 = p * .032 + vec3(.41, .17, .63);
            vec3 rock1 = texture(cliffMap, q.yz).rgb * weights.x + texture(cliffMap, q.xz).rgb * weights.y + texture(cliffMap, q.xy).rgb * weights.z;
            vec3 rock2 = texture(cliffMap, q2.yz).rgb * weights.x + texture(cliffMap, q2.xz).rgb * weights.y + texture(cliffMap, q2.xy).rgb * weights.z;
            vec3 rock = mix(rock1, rock2, .45);
            vec3 slope = texture(cliffNormal, q.yz).zxy * weights.x + texture(cliffNormal, q.xz).xzy * weights.y + texture(cliffNormal, q.xy).xyz * weights.z;
            float strata = texture(cliffMap, p.xz * .044 + vec2(.12, .38)).g;
            float microRidge = texture(noiseAtlas, p * .045).g;
            n = normalize(mix(n, normalize(n + 1.15 * (slope - .5)), mtnBlend));

            // Realistic Alpine snowline: settles on gentler ledges & upper couloirs, bare granite on steep crags
            float snowHeight = p.y + 4.2 * sin(p.x * .13 + p.z * .08) + 9.5 * strata + 4.5 * (microRidge - .5);
            float snow = smoothstep(13.5, 25.0, snowHeight) * smoothstep(.46, .84, n.y + .34 * strata);
            vec3 granite = vec3(.036, .044, .056) + rock * .76 * (.72 + .55 * microRidge);
            vec3 snowCol = vec3(.66, .76, .92) * (.84 + .32 * strata);
            vec3 alpineCol = mix(granite, snowCol, snow);
            base = mix(base, alpineCol, mtnBlend);
            rough = mix(rough, mix(.82, .36, snow), mtnBlend);
            f0 = mix(f0, mix(.035, .06, snow), mtnBlend);
        }
    } else if (material == 1 || material == 8) {
        // Rich botanical grass palette: deep cool emerald, olive, and sun-dried golden blades
        vec3 deepGreen = vec3(.048, .105, .026);
        vec3 olive     = vec3(.165, .215, .048);
        vec3 dryStraw  = vec3(.32, .25, .085);
        vec3 living = mix(deepGreen, olive, smoothstep(.05, .75, tint));
        base = (material == 8)
             ? vec3(.48, .35, .14) * (.75 + .45 * tint)
             : mix(living, dryStraw, smoothstep(.66, .98, tint));
        // Strong root-to-tip ambient occlusion so grass tufts look grounded and lush
        float h = clamp(texcoord.y, 0.0, 1.0);
        ao = mix(.16, 1.0, pow(h, .75));
        base *= mix(.38, 1.08, h);
        // Natural soft dew micro-sheen (avoid metallic blue glare in moonlight)
        rough = mix(.86, .58, h);
        f0 = .028;
        sss = .52 * h;
    } else if (material == 2) {
        vec4 twig = texture(branchMap, texcoord);
        if (twig.a < .26) discard;
        base = vec3(.018, .042, .034) + twig.rgb * (.62 + .46 * tint);
        // Inner bough darkening toward trunk
        ao = mix(.38, 1.0, clamp(texcoord.y, 0.0, 1.0));
        rough = .68;
        sss = .14;
    } else if (material == 3 || material == 5) {
        vec2 buv = vec2(texcoord.x * 2.4 + tint, texcoord.y * .95);
        vec3 bark = texture(barkMap, buv).rgb;
        base = bark * (material == 5 ? .46 : .78);
        rough = .86;
        if (material == 5) {
            // Charred carbonized inner faces & glowing incandescent ember cracks facing the fire
            vec3 toCenter = normalize(vec3(-p.x, .18, -p.z) + vec3(1e-4));
            float inward = smoothstep(-.25, .65, dot(n, toCenter));
            float heat = (1.0 - smoothstep(.16, .88, radius)) * smoothstep(.08, .58, p.y) * (.45 + .55 * inward);
            float charMask = clamp(heat * 1.35, 0.0, 1.0);
            base = mix(base, vec3(.018, .014, .012), charMask * .92);
            float crack = 1.0 - smoothstep(.048, .155, bark.r);
            float pulse = .85 + .22 * sin(clockTime * 3.8 + p.x * 7.0 + p.z * 5.0);
            vec3 emberCol = mix(vec3(2.2, .18, .006), vec3(6.5, 1.6, .08), smoothstep(.45, .95, heat * crack));
            emission = emberCol * heat * crack * pulse * 1.45;
            rough = mix(.82, .95, charMask);
        }
    } else if (material == 6) {
        float r = length(texcoord - .5);
        float rings = .5 + .5 * sin(96.0 * r + 1.3 * sin(texcoord.y * 19.0));
        base = mix(vec3(.095, .052, .026), vec3(.28, .155, .064), rings) * (.42 + .58 * smoothstep(.22, .46, r));
        rough = .84;
    } else if (material == 4) {
        // High-detail fractured boulders with triplanar cliff texture, normal map & subtle top moss
        vec3 w = pow(abs(n), vec3(3.0));
        w /= max(.001, w.x + w.y + w.z);
        vec3 rp = p * 1.45 + vec3(tint * 4.3);
        vec3 col = texture(cliffMap, rp.yz).rgb * w.x + texture(cliffMap, rp.xz).rgb * w.y + texture(cliffMap, rp.xy).rgb * w.z;
        vec3 nr  = texture(cliffNormal, rp.yz).zxy * w.x + texture(cliffNormal, rp.xz).xzy * w.y + texture(cliffNormal, rp.xy).xyz * w.z;
        n = normalize(n + .85 * (nr - .5));
        float moss = smoothstep(.52, .86, n.y) * smoothstep(2.1, 4.5, radius) * (.35 + .65 * texture(noiseAtlas, p * 1.8).g);
        base = mix(vec3(.048, .054, .058) + col * .85, vec3(.065, .108, .042), moss * .65);
        ao = mix(.55, 1.0, smoothstep(-.1, .35, p.y));
        rough = mix(.56, .82, moss);
        f0 = .045;
    } else if (material == 9) {
        // Photogrammetry stone firepit with normal map, soot darkening & damp firelight glint
        vec3 pitCol = texture(pitColor, texcoord).rgb;
        n = perturb(n, texcoord, texture(pitNormal, texcoord).rgb * 2.0 - 1.0, 1.35);
        vec3 toCenter = normalize(vec3(-p.x, 0.0, -p.z) + vec3(1e-4));
        float innerFace = smoothstep(-.1, .65, dot(n, toCenter));
        // Darken soot on inner heat-exposed stone faces & ground base contact
        base = pitCol * mix(.88, .44, innerFace * smoothstep(.05, .32, p.y));
        ao = mix(.38, 1.0, smoothstep(.01, .16, p.y));
        rough = mix(.58, .78, innerFace);
        f0 = .05;
    } else if (material == 10) {
        // Ash & hot cinder bed inside the firepit
        vec3 ashTex = sampleNoTile(floorMap, p.xz * 2.2, .52);
        float centerHeat = smoothstep(.92, .12, radius);
        base = vec3(.045, .040, .038) * (.6 + .8 * ashTex.r);
        float emberVein = smoothstep(.36, .68, texture(noiseAtlas, vec3(p.xz * 2.8, .3)).g);
        float pulse = .80 + .25 * sin(clockTime * 3.1 + p.x * 9.0 - p.z * 7.0);
        emission = vec3(2.8, .32, .015) * centerHeat * centerHeat * emberVein * pulse;
        rough = .94;
    } else {
        // Material 7: Incandescent jagged charcoal embers
        float fissure = texture(barkMap, p.xz * 2.8 + vec2(p.y * 1.4)).r;
        float coreHeat = smoothstep(.88, .08, radius);
        base = vec3(.022, .016, .014);
        float glow = smoothstep(.04, .32, fissure) * (.35 + .95 * coreHeat) * (.45 + .75 * tint);
        float pulse = flicker(clockTime * .85 + tint * 5.0);
        vec3 coalCol = mix(vec3(2.6, .20, .008), vec3(7.5, 2.2, .18), smoothstep(.45, .95, glow));
        emission = coalCol * glow * pulse;
        rough = .92;
    }

    // Dual-source campfire lighting: main flickering flames + deep warm ember bed
    float flk = flicker(clockTime);
    vec3 dFire = firePos - p;
    float d2Fire = dot(dFire, dFire);
    vec3 lFire = dFire * inversesqrt(max(d2Fire, 1e-4));
    float vis = (d2Fire < 220.0) ? shadowAt(p, n) : 1.0;

    // Gentle distance falloff so warm light kisses nearby grass, stones & lowest spruce boughs
    vec3 fireRad = vec3(13.6, 4.95, 1.28) * flk / (.80 + d2Fire * .92);
    float fireNdl = max(dot(n, lFire), 0.0);
    // Subsurface translucency for backlit grass blades & needles
    float backLit = pow(clamp(dot(v, -lFire), 0.0, 1.0), 2.8) * sss;
    float fireDiff = fireNdl + sss * .55 * max(dot(-n, lFire), 0.0) + backLit * 1.15;
    float fireSpec = ggxSpec(n, v, lFire, rough, f0);

    // Low ember bed bounce lighting (warms inner stone ring, underside of logs & foreground soil)
    vec3 dEmb = emberPos - p;
    float d2Emb = dot(dEmb, dEmb);
    vec3 lEmb = dEmb * inversesqrt(max(d2Emb, 1e-4));
    vec3 embRad = vec3(4.2, .75, .07) * (.94 + .08 * sin(clockTime * 5.2)) / (.40 + d2Emb * 1.75);
    float embVis = mix(vis, 1.0, smoothstep(1.3, .55, radius));
    float embDiff = max(dot(n, lEmb), 0.0) + sss * .35 * max(dot(-n, lEmb), 0.0);

    // Crisp silver-blue moonlight + deep velvet nocturnal sky hemisphere ambient
    float moonNdl = max(dot(n, moonDirection), 0.0);
    float moonRim = pow(1.0 - max(dot(n, v), 0.0), 3.4) * max(dot(v, -moonDirection) * .5 + .5, 0.0);
    vec3 moonCol = vec3(.17, .28, .48);
    float moonSpec = ggxSpec(n, v, moonDirection, rough, f0) * ((material == 1 || material == 8) ? .28 : .85);
    vec3 skyFill = mix(vec3(.007, .015, .031), vec3(.018, .036, .074), clamp(n.y * .5 + .5, 0.0, 1.0));
    if (material == 0) {
        skyFill += vec3(.024, .042, .068) * smoothstep(12.0, 28.0, p.y) * max(n.y, 0.0);
    }

    vec3 radiance = base * (
        skyFill * ao
        + moonCol * (moonNdl * (.55 + .45 * ao) + .10 * moonRim * ao)
        + fireRad * (.070 * ao + vis * (.055 + .98 * fireDiff))
        + embRad * embVis * embDiff
    );
    radiance += fireRad * vis * fireSpec * 1.15 + moonCol * moonSpec + emission;

    // Layered nocturnal aerial perspective + gentle drifting valley mist pooling in low terrain
    float mistNoise = texture(noiseAtlas, vec3(p.xz * .018 + vec2(clockTime * .004, .0), p.y * .04)).g;
    float lowMist = exp(-max(p.y - .35, 0.0) * .17) * (.55 + .65 * mistNoise);
    float mistAmt = (1.0 - exp(-max(dist - 15.0, 0.0) * .0095 * lowMist)) * .42;
    float aerialAmt = 1.0 - exp(-dist * .0034);
    float fogTotal = clamp(1.0 - (1.0 - aerialAmt) * (1.0 - mistAmt), 0.0, .86);

    // Rich deep sapphire nocturnal mist with subtle warm glow near the campfire
    vec3 fogCol = mix(vec3(.012, .026, .056), vec3(.032, .056, .104), clamp(dot(normalize(p - eye), moonDirection) * .5 + .5, 0.0, 1.0));
    float fireMistGlow = exp(-radius * .14) * exp(-max(p.y, 0.0) * .35);
    fogCol += vec3(.16, .060, .016) * fireMistGlow * flk;

    radiance = mix(radiance, fogCol, fogTotal);
    color = vec4(radiance, 1.0);
}
