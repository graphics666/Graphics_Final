#version 430 core
layout(binding=0) uniform sampler3D atlas;
layout(binding=1) uniform sampler3D fluidField;
layout(binding=2) uniform sampler3D fluidLight;
layout(binding=5) uniform sampler3D noise3D;
layout(binding=6) uniform sampler3D detail3D;
layout(binding=7) uniform sampler3D curl3D;
layout(binding=8) uniform samplerCube fireShadow;
layout(binding=9) uniform sampler2D scenery;
layout(binding=10) uniform sampler2D sceneDepth;

uniform vec2 resolution,projection,clipRange;
uniform vec3 eye,rightAxis,upAxis,frontAxis,moonDirection;
uniform float clockTime;
uniform vec3 fluidMin,fluidMax;
uniform float fluidTime,fluidSmokeWeight;
out vec4 color;

const vec3 firePos = vec3(0.0, 1.16, 0.0);

float noise(vec3 p) { return textureLod(atlas, p, 0.0).g - .5; }
float hash(vec2 p)  { return fract(52.9829189 * fract(dot(p, vec2(.06711056, .00583715)))); }

float hg(float g, float mu) {
    float g2 = g * g;
    return (1.0 - g2) / (12.56637 * pow(max(.02, 1.0 + g2 - 2.0 * g * mu), 1.5));
}

// Physically-inspired Kirchhoff Blackbody fire emission ramp:
// Deep blood-crimson flame tips -> vivid electric orange -> golden liquid sheets -> incandescent warm-white core
vec3 blackbodyFire(float t) {
    t = clamp(t, 0.0, 1.0);
    vec3 c0 = vec3(.08, .002, .000);
    vec3 c1 = vec3(.92, .022, .001);
    vec3 c2 = vec3(1.0, .145, .004);
    vec3 c3 = vec3(1.0, .380, .022);
    vec3 c4 = vec3(1.0, .680, .125);
    vec3 c5 = vec3(1.0, .920, .540);
    vec3 col;
    if (t < .22)      col = mix(c0, c1, t / .22);
    else if (t < .48) col = mix(c1, c2, (t - .22) / .26);
    else if (t < .72) col = mix(c2, c3, (t - .48) / .24);
    else if (t < .88) col = mix(c3, c4, (t - .72) / .16);
    else              col = mix(c4, c5, (t - .88) / .12);
    // High-contrast radiance curve preserves rich orange/crimson structure while cores blaze cleanly
    return col * (.42 + 12.8 * pow(t, 2.75));
}

// Tapered, twisting campfire flame sheet with scalloped reaction edges
float tongue(vec3 p, vec2 root, float height, float width, float seed) {
    height *= .90 + .12 * sin(2.5 * clockTime + seed) + .08 * sin(4.1 * clockTime + seed * 1.9);
    float h = clamp((p.y - .14) / height, 0.0, 1.0);
    vec2 bend = vec2(.18 * sin(7.2 * h + seed + clockTime * 2.1) + .14 * h,
                     .13 * sin(6.5 * h - seed + clockTime * 1.5)) * h;
    vec2 d = p.xz - root * (1.0 - h * .44) - bend;
    float twist = seed + h * 3.6;
    d = mat2(cos(twist), sin(twist), -sin(twist), cos(twist)) * d;
    d.y *= 2.05; // Thin ribbon-like flame sheets rather than thick sausages
    float ang = atan(d.y, d.x);
    float scallop = 1.0 + .14 * sin(ang * 3.0 + h * 8.0 + seed);
    float radius = width * pow(max(1.0 - h, 0.0), .72) * (.68 + .44 * sin(3.14159 * h)) * scallop;
    return (radius - length(d)) * smoothstep(.06, .24, p.y) - max(0.0, p.y - height - .14);
}

// Shadow test against the 2048^2 fire shadow cubemap for volumetric light shafts
float fireAirShadow(vec3 p) {
    vec3 dir = p - firePos;
    float major = max(abs(dir.x), max(abs(dir.y), abs(dir.z)));
    if (major < .18) return 1.0;
    float ref = (24.0 - 24.0 * .09 / max(major, .09)) / (24.0 - .09);
    return step(ref - .0035, texture(fireShadow, dir).r);
}

void main() {
    vec2 uv = gl_FragCoord.xy / resolution;
    vec3 back = texture(scenery, uv).rgb;
    vec2 screen = (uv * 2.0 - 1.0) / projection;
    vec3 rd = normalize(frontAxis + screen.x * rightAxis + screen.y * upAxis);
    float depth = texture(sceneDepth, uv).r;
    float opaque = clipRange.x * clipRange.y / (clipRange.y - depth * (clipRange.y - clipRange.x)) / dot(rd, frontAxis);

    vec3 inv = mix(vec3(-1.0), vec3(1.0), greaterThanEqual(rd, vec3(0.0))) / max(abs(rd), vec3(1e-5));

    // 1. Subtle Shadow-Occluded Volumetric Firelight Air Scatter around the clearing
    vec3 airGlow = vec3(0.0);
    {
        vec3 aBox = (vec3(-4.8, 0.0, -4.8) - eye) * inv;
        vec3 bBox = (vec3( 4.8, 4.6,  4.8) - eye) * inv;
        vec3 lo = min(aBox, bBox), hi = max(aBox, bBox);
        float t0 = max(0.0, max(lo.x, max(lo.y, lo.z)));
        float t1 = min(opaque, min(hi.x, min(hi.y, hi.z)));
        if (t1 > t0) {
            const int kAirSteps = 22;
            float adt = (t1 - t0) / float(kAirSteps);
            float at = t0 + adt * (.15 + .75 * hash(gl_FragCoord.xy + 19.3));
            float flk = .96 + .062 * sin(7.9 * clockTime) + .044 * sin(13.1 * clockTime + 1.4);
            for (int i = 0; i < kAirSteps; ++i, at += adt) {
                vec3 p = eye + rd * at;
                vec3 toFire = firePos - p;
                float d2 = dot(toFire, toFire);
                float vis = fireAirShadow(p);
                float heightFade = exp(-max(p.y - .3, 0.0) * .58);
                float airDensity = .0085 * heightFade * (.75 + .5 * textureLod(noise3D, p * .22 - vec3(0.0, clockTime * .05, 0.0), 0.0).g);
                float phase = .32 + .68 * hg(.42, dot(rd, normalize(toFire)));
                airGlow += vec3(1.55, .58, .16) * flk * vis * airDensity * phase / (.55 + d2 * 1.15) * adt;
            }
        }
    }

    // 2. High-Resolution Volumetric Campfire Flames & Translucent 3D Fluid Woodsmoke
    vec3 boxMin = vec3(-2.15, .08, -2.15);
    vec3 boxMax = vec3( 2.45, 6.20,  2.15);
    vec3 a = (boxMin - eye) * inv;
    vec3 b = (boxMax - eye) * inv;
    vec3 entry = min(a, b), exitPt = max(a, b);
    float start = max(0.0, max(entry.x, max(entry.y, entry.z)));
    float end   = min(opaque, min(exitPt.x, min(exitPt.y, exitPt.z)));

    if (end <= start) {
        color = vec4(back + airGlow, 1.0);
        return;
    }

    float dt = min(.024, (end - start) / 112.0);
    float t = start + dt * (.18 + .64 * hash(gl_FragCoord.xy));
    float trans = 1.0;
    vec3 radiance = vec3(0.0);
    float muMoon = dot(rd, moonDirection);
    float moonPhase = .30 + .70 * hg(.58, muMoon);
    float flk = .96 + .062 * sin(7.9 * clockTime) + .044 * sin(13.1 * clockTime + 1.4);

    for (int i = 0; i < 360 && t < end; ++i, t += dt) {
        vec3 p = eye + rd * t;
        float y = p.y;
        float rXZ = length(p.xz);

        // 3D divergence-free curl advection for organic flame ripples & curling smoke eddies
        vec3 flow = p - vec3(.085, 1.38, .04) * clockTime;
        vec3 curlVec = textureLod(curl3D, p * .28 - vec3(0.0, clockTime * .32, 0.0), 0.0).rgb;
        vec4 nMacro  = textureLod(noise3D, p * .36 - vec3(.04, .42, .02) * clockTime + curlVec * .045, 0.0);
        vec4 nDet    = textureLod(detail3D, p * .88 - vec3(.06, .95, .03) * clockTime + curlVec * .025, 0.0);
        float large  = nMacro.g - .5;
        float medium = nMacro.a - .5;
        float detail = nDet.r - .5;

        // Sample 3D Navier-Stokes fluid solver (smoke, temp, fuel) & 3D multi-bounce fire light grid
        vec3 fluidUV = (p - fluidMin) / max(fluidMax - fluidMin, vec3(1e-4));
        float simSmoke = 0.0;
        float simTemp  = 0.0;
        vec3 simLight  = vec3(0.0);
        if (all(greaterThan(fluidUV, vec3(.004))) && all(lessThan(fluidUV, vec3(.996)))) {
            vec3 uvJitter = clamp(fluidUV + curlVec * .014, .004, .996);
            vec4 fld = textureLod(fluidField, uvJitter, 0.0);
            simSmoke = smoothstep(.09, 1.15, fld.r);
            simTemp  = smoothstep(.16, 1.10, fld.g) * smoothstep(.05, .70, fld.b);
            simLight = textureLod(fluidLight, uvJitter, 0.0).rgb;
            float plumeFootprint = smoothstep(2.05, .55, length(p.xz - vec2(.18 * smoothstep(1.0, 5.5, y), .04)));
            simSmoke *= plumeFootprint;
        }

        // --- A. Sculpted Photographic Blackbody Flames ---
        float flameMass = 0.0;
        float heat = 0.0;
        if (y < 2.85 && rXZ < 1.25) {
            vec3 q = p;
            vec3 rising = flow * vec3(.78, .26, .75);
            float swirl = noise(rising + .24);
            float filament = (nDet.a - .5) * 1.15 + .45 * noise(rising * 3.8 + .41);
            // Curl-driven sharp flame licking & twisting
            q.xz -= curlVec.xz * (.14 + .16 * y);
            q.xz -= vec2(swirl, noise(rising + .70)) * (.22 + .16 * y);
            q.xz -= vec2(filament, noise(rising * 2.1 + .37)) * .11;

            float s = tongue(q, vec2(-.24, -.14), 2.18, .36, .7);
            s = max(s, tongue(q, vec2( .14,  .08), 2.55, .40, 3.2));
            s = max(s, tongue(q, vec2( .34, -.15), 1.62, .27, 5.1));
            s = max(s, tongue(q, vec2(-.38,  .15), 1.52, .29, 1.7));
            s = max(s, tongue(q, vec2( .01, -.36), 1.58, .26, 2.1));
            s = max(s, tongue(q, vec2(-.08,  .28), 1.78, .29, 4.3));
            s = max(s, tongue(q, vec2( .22,  .22), 1.38, .25, 6.2));
            s = max(s, tongue(q, vec2( .00,  .02), 1.95, .38, 1.1));

            float turb = .095 * large + .105 * swirl + .115 * filament + .04 * detail;
            float sheet = s + turb;
            // Crisp reaction-sheet silhouette with vibrant inner core & sculpted licking tips
            float rind = 1.0 - smoothstep(.045, .175, sheet);
            float breaks = mix(.14, 1.0, smoothstep(-.18, .08, filament + .22 * (1.0 - y / 2.55)));
            flameMass = smoothstep(-.022, .042, sheet) * (.42 + .58 * rind) * breaks * smoothstep(.08, .26, y);

            // Blend subtle fluid temperature tongues for authentic live fluid dynamism
            float fluidTongue = simTemp * smoothstep(2.25, .32, y) * smoothstep(.98, .20, rXZ) * (.48 + .72 * nDet.a);
            flameMass = max(flameMass, fluidTongue * .26);

            // Rich incandescent core inside the logs -> vibrant orange sheets -> scarlet-amber licking tips
            float coreBoost = smoothstep(1.65, .20, y) * smoothstep(.85, .10, rXZ);
            heat = clamp(.15 + 1.55 * sheet + .44 * coreBoost + .40 * filament + .09 * detail + simTemp * .20, 0.0, 1.0);
        }

        // --- B. Delicate, Translucent, Physically-Lit Woodsmoke ---
        float driftX = .072 * y * y + .055 * sin(1.6 * y - clockTime * .85);
        vec2 plumeCenter = vec2(driftX, .035 * y);
        float smokeEnvY = smoothstep(1.05, 2.15, y) * (1.0 - smoothstep(3.4, 6.1, y));
        float smokeRad  = .28 + .20 * y;
        float radial    = length(p.xz - plumeCenter) / smokeRad;

        // Sculpt wispy cauliflower curls using 3D noise erosion (delicate readable woodsmoke curls)
        float wispNoise = .50 * nMacro.r + .28 * nMacro.g + .22 * nDet.r;
        float procWisp  = smoothstep(.24, .82, (1.0 - radial * .90) + (wispNoise - .44) * 1.55) * smokeEnvY;
        float fluidWisp = simSmoke * smoothstep(.85, 1.75, y) * (1.0 - smoothstep(3.8, 6.1, y))
                        * smoothstep(.22, .80, wispNoise + .18);

        float smokeDens = max(procWisp * .62, fluidWisp * .76);
        // Carve clean combustion cavity around active flames so smoke never muddies the fire core
        smokeDens *= (1.0 - smoothstep(.03, .38, flameMass) * .96);
        smokeDens *= smoothstep(.80, 1.55, y);

        float sigmaFire  = flameMass * 4.25;
        float sigmaSmoke = smokeDens * .56 * clamp(fluidSmokeWeight * .55, .50, 1.15);
        float sigma = sigmaFire + sigmaSmoke;

        if (sigma > .0008) {
            float absorb = 1.0 - exp(-sigma * dt);

            vec3 fireEm = blackbodyFire(heat);

            // Physically-lit woodsmoke:
            // 1) Rich warm ember-copper under-glow right above the flames (never milky beige!)
            vec3 toFire = firePos - p;
            float dFire = length(toFire);
            float warmFalloff = exp(-max(y - 1.15, 0.0) * 1.08) / (.68 + dFire * dFire * .82);
            float billowShade = .42 + .88 * nMacro.r;
            vec3 warmSmoke = (vec3(1.18, .35, .062) * warmFalloff * flk + simLight * .12 * exp(-max(y - 1.35, 0.0) * .72))
                           * billowShade * (.42 + .58 * smoothstep(2.7, 1.0, y));

            // 2) Delicate silver-blue moonlit upper woodsmoke curls catching moonlight & sky ambient
            float moonSide = .48 + .52 * smoothstep(-.5, .8, dot(normalize(p - vec3(plumeCenter.x, y, plumeCenter.y) + vec3(1e-4)), moonDirection));
            float creaseAO = .45 + .55 * smoothstep(.18, .76, nMacro.a);
            vec3 coolSmoke = (vec3(.024, .038, .064) * creaseAO
                            + vec3(.16, .24, .39) * moonPhase * moonSide * (.52 + .48 * nDet.r))
                           * smoothstep(.95, 2.4, y);

            vec3 smokeCol = warmSmoke + coolSmoke;
            vec3 source = (sigmaFire * fireEm + sigmaSmoke * smokeCol) / sigma;

            radiance += trans * source * absorb;
            trans *= 1.0 - absorb;
            if (trans < .006) break;
        }
    }

    color = vec4(radiance + trans * back + airGlow * (.35 + .65 * trans), 1.0);
}
