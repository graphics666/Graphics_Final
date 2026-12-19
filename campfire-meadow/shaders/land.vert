#version 430 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 uv;
layout(location=3) in vec2 kindTint;
layout(location=4) in float treeID;
layout(std430, binding=1) readonly buffer TreeAnchors { vec4 trees[]; };
uniform vec3 eye,rightAxis,upAxis,frontAxis;
uniform vec2 projection;
uniform vec2 clipRange;
uniform float clockTime;
uniform float windStrength;
uniform float winter;
uniform float leafLoss, leafFall, bloomPhase, surfaceExtent;
layout(binding=16) uniform sampler2D groundHeights;
uniform bool opaqueOnly;
uniform float orthoExtent;
uniform float reflectionPlane;
out vec3 worldPos,worldNormal;
out vec2 texcoord;
flat out int material;
out float tint;
out float trunkHeight;
out float retention;
flat out float deciduous;

// Expand a leaf or petal in a rotating local frame. All its vertices have
// the same rest position and seed, including in the shadow and mirror views.
void fallingBlade(inout vec3 p, inout vec3 n, float seed, bool petal) {
    float flight = 4.2 + 4.3 * fract(seed * 81.71);
    float cycle = fract(clockTime / flight + seed);
    float t = min(cycle / .78, 1.0);
    float phase = 6.283 * fract(seed * 51.6);
    float flutter = phase + t * (17.0 + 12.0 * fract(seed * 66.61));
    float sweep = t * (1.3 + windStrength * .73 + 2.6 * fract(seed * 29.9));
    vec2 drift = vec2(.89, .46) * sweep + vec2(-.46, .89) * (sin(phase) * 2.4 * t);
    drift += smoothstep(.0,.16,t) * vec2(.63 * sin(flutter), .46 * cos(flutter * .81));
    if (petal) {
        drift *= .32;
        drift += .26*t*vec2(sin(flutter*1.1),cos(flutter*.86));
        // Start on a moving flowering shoot, then drift independently.
        vec4 trunk = trees[int(treeID)];
        float h = clamp((p.y - trunk.y) / trunk.w, 0., 1.);
        float sway = sin(clockTime*1.58 - dot(trunk.xz,vec2(.08,.05)));
        drift += vec2(.89,.46) * .01 * sway * trunk.w * h*h * (1.-smoothstep(.0,.23,t));
    }
    p.xz += drift;
    float ground = textureLod(groundHeights, .5 + p.xz / (2.0 * surfaceExtent), 0.0).r;
    float lift = .24 * sin(3.14159*t) * sin(flutter * 1.4);
    p.y = mix(p.y, ground + .009, t * (.68 + .32*t)) + lift;
    float spin = phase + (petal ? 12.3 : 7.1)*t + .85*sin(flutter);
    float roll = (1.0 - smoothstep(.91, 1.0, t)) * (1.42 * sin(flutter) + .42);
    vec3 axis = vec3(cos(spin), 0., sin(spin));
    vec3 side = vec3(-axis.z*cos(roll), sin(roll), axis.x*cos(roll));
    n = cross(side, axis);
    float size = (petal ? .044 + .036*fract(seed*37.73) : .095 + .084*fract(seed*37.73));
    size *= smoothstep(0.,.05,cycle) * (1.0 - smoothstep(.91,1.,cycle));
    p += size * (axis*(uv.y-.5) + side*(uv.x-.5)*.74 + n*.13*abs(uv.x-.5));
}

void main() {
    material = int(kindTint.x + .5);
    // A cutout can leave individual MSAA samples uncovered. Skip the whole
    // triangle in the depth prepass, including needles with seasonal thinning.
    if (opaqueOnly && (material == 2 || material == 21 || (material >= 35 && material <= 37))) {
        gl_Position = vec4(2., 2., 2., 1.);
        return;
    }
    tint = kindTint.y;
    vec3 p = position;
    vec3 n = normal;
    trunkHeight = 1.0;
    retention = 1.0;
    deciduous = 0.0;
    // Spring is phase 0 and summer is phase 1. Use a fixed threshold per
    // flower, blade or petal, independent of frame rate and camera position.
    if (material >= 34 && material <= 37) {
        float order = fract(tint*173.51);
        bool visible;
        if (material == 34) {
            visible = bloomPhase > .23 + .63*order;
            material = 31; // Ordinary broadleaf colour, wind and autumn shedding.
        } else if (material == 35) {
            visible = bloomPhase < .29 + .64*order;
        } else if (material == 36) {
            float fall = smoothstep(.22,.55,bloomPhase) * (1.-smoothstep(.74,.99,bloomPhase));
            visible = surfaceExtent > 0. && order < fall;
        } else {
            float bed = smoothstep(.28,.83,bloomPhase) * (1.-smoothstep(.86,1.22,bloomPhase));
            visible = order < bed;
        }
        if (!visible) {
            gl_Position = vec4(2., 2., 2., 1.);
            return;
        }
    }
    if (material == 33 && (leafLoss * 1.72 <= fract(tint*97.71) || winter >= .97)) {
        gl_Position = vec4(2., 2., 2., 1.);
        return;
    }
    if (material == 32) {
        // Distribute the start/end of the fall instead of switching on a sheet of particles.
        float release = fract(tint * 136.3);
        if (release >= leafFall) {
            gl_Position = vec4(2., 2., 2., 1.);
            return;
        }
        fallingBlade(p, n, tint, false);
    }
    if (material == 36) fallingBlade(p, n, tint, true);
    bool anchored = material == 30 && (uv.y >= .085 || tint <= 0.);
    if (treeID > .5 && !anchored && material != 32 && material != 36 && material != 37) {
        vec4 trunk = trees[int(treeID)];
        float h = clamp((position.y - trunk.y) / trunk.w, 0.0, 1.0);
        trunkHeight = h;
        // Keep buried wood pinned. The cut rim shares the bole's exact bend.
        if (material == 30) h *= 1.-smoothstep(0., .085, uv.y);
        // The near stand sheds like alpine larches. Keep the distant conifers
        // and the small fir saplings green behind the exposed branches.
        if (material == 31 || material == 21 ||
            (material == 2 && trunk.w > 2.8 && length(trunk.xz) < 34.0)) {
            deciduous = 1.0;
            float key = fract(tint * 127.13 + dot(trunk.xz,vec2(.69,.24)));
            if (material == 21) {
                // A smooth rest-space field keeps the photographed sprays in clusters.
                vec3 q = position - trunk.xyz;
                key = .5 + .27*sin(dot(q, vec3(5.1,3.5,-4.1)))
                         + .22*sin(dot(q, vec3(-7.9,4.9,6.7)));
            }
            retention = key - leafLoss;
            if ((material != 21 && retention < 0.0) || leafLoss >= 1.0) {
                gl_Position = vec4(2., 2., 2., 1.);
                return;
            }
        }
        float weather = clamp((windStrength - 1.0) / 4.5, 0.0, 1.0);
        float phase = dot(trunk.xz, vec2(.08, .05));
        float bend = sin(clockTime * 1.58 - phase)
                   + .26 * sin(clockTime * 3.8 + 2.7 * phase);
        vec2 downwind = vec2(.89, .46);
        vec2 crosswind = vec2(-.46, .89);
        float stemFlex = material == 25 || material == 26 ? 1.65 : 1.0;
        vec2 tilt = downwind * ((.009 + .052 * weather) * bend + .017 * weather) * stemFlex
                  + crosswind * .021 * weather * sin(clockTime * 1.7 - phase * 1.4);
        p.xz += tilt * trunk.w * h * h;
        n.y -= dot(n.xz, tilt) * 2.0 * h;
        if (material >= 19 && material <= 24) {
            vec2 radial = (position.xz - trunk.xz) / trunk.w;
            float reach = length(radial);
            float flex = smoothstep(.016, .18, reach) * smoothstep(.05, .075, h);
            float branchPhase = phase + 5.0 * h + dot(radial, vec2(8.5, -5.4));
            float gust = sin(clockTime * 2.28 - branchPhase)
                       + .25 * sin(clockTime * 4.04 + branchPhase * 1.3);
            float bend = (.007 + .034 * weather) * gust * flex;
            p.xz += trunk.w * bend * (downwind + .25 * crosswind);
            p.y += trunk.w * bend * dot(downwind, radial / max(reach, .02)) * .73;
            n.y -= bend * dot(downwind, n.xz) * 2.2;
            if (material == 21)
                p += n * (.003 + .005 * weather) * flex * sin(clockTime * 7.8 + dot(position, vec3(7.0, 5.0, 8.0)));
        }
        if (material == 26 || material == 31)
            p += n * (.002 + .003 * weather) * uv.y * sin(clockTime * 7.2 + phase + 12.0 * tint);
        n = normalize(n);
    }
    if (material == 1 || material == 8) {
        float gust = sin(.45 * p.z + .32 * p.x + clockTime * 1.15)
                   + .45 * sin(1.35 * p.x - .85 * p.z + clockTime * 2.05)
                   + .22 * sin(2.9 * p.z + clockTime * 3.1 + tint * 6.28);
        float bend = uv.y * uv.y;
        p.xz += vec2(.020, .009) * (gust + (windStrength - 1.0) * .25) * bend * windStrength;
        p.y  -= .006 * abs(gust) * bend * windStrength;
    } else if ((material >= 15 && material <= 17) || material == 27) {
        // The stalk, bracts and composite flower head follow the same gust.
        // Pigment variation must not move individual florets away from the disk.
        float h = clamp(uv.y, 0.0, 1.0);
        float gust = sin(.45 * p.z + .32 * p.x + clockTime * 1.15)
                   + .41 * sin(1.35 * p.x - .85 * p.z + clockTime * 2.05);
        float bend = h * h * windStrength;
        p.xz += vec2(.012, .0055) * (gust + (windStrength - 1.0) * .23) * bend;
        p.y  -= .0032 * abs(gust) * bend;
    } else if (material == 2 || material == 14) {
        float breeze = sin(.52 * p.x + .31 * p.z + clockTime * 1.65);
        p.xz += vec2(.014, .008) * breeze * (material == 14 ? .46 : uv.y) * windStrength;
    }
    // The snowpack and the plants it flattens also move in the shadow pass.
    if (winter > 0.0) {
        if (material == 0) {
            float drift = .082 + .025 * sin(2.13*p.x + p.z) + .018 * sin(3.61*p.z - p.x);
            drift *= 1.-.46*max(0., uv.x)-.35*max(0., tint);
            p.y += drift * winter * smoothstep(1.4, 2.8, length(p.xz)) * smoothstep(.55,.93,n.y);
        } else if (material == 1 || material == 8) {
            p.y -= winter * (.025 + .112 * uv.y);
        } else if ((material >= 15 && material <= 17) || material == 27) {
            p.y -= winter * .51;
        }
    }
    worldPos = p;
    worldNormal = n;
    texcoord = uv;
    gl_ClipDistance[0] = p.y - reflectionPlane;
    vec3 v = p - eye;
    float z = dot(v, frontAxis), near = clipRange.x, far = clipRange.y;
    if (orthoExtent > 0.0) {
        gl_Position = vec4(dot(v, rightAxis) / orthoExtent, dot(v, upAxis) / orthoExtent,
                           (2.0 * z - far - near) / (far - near), 1.0);
    } else {
        gl_Position = vec4(dot(v, rightAxis) * projection.x, dot(v, upAxis) * projection.y,
                           ((far + near) * z - 2. * far * near) / (far - near), z);
    }
}
