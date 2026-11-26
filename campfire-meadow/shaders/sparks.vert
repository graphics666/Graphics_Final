#version 430 core
struct Ember {
    vec4 posLife;
    vec4 velMaxLife;
    vec4 props;
};

layout(std430, binding = 0) readonly buffer EmberBuffer {
    Ember embers[];
};

uniform vec3 eye,rightAxis,upAxis,frontAxis;
uniform vec2 resolution,projection,clipRange;

out vec2 v_QuadUV;
out float v_LifeRatio;
out float v_Heat;

const vec2 kQuad[6] = vec2[6](
    vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(1.0,  1.0),
    vec2(-1.0, -1.0), vec2(1.0,  1.0), vec2(-1.0, 1.0)
);

void main() {
    Ember e = embers[gl_InstanceID];
    vec2 corner = kQuad[gl_VertexID];

    vec3 pos = e.posLife.xyz;
    vec3 vel = e.velMaxLife.xyz;
    float lifeRatio = clamp(e.posLife.w / max(e.velMaxLife.w, .01), 0.0, 1.0);

    // Hide inactive/offscreen embers cleanly
    if (e.props.w < .5 || e.posLife.w <= 0.0) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    float size = e.props.x * (.48 + .52 * lifeRatio);
    vec3 toCam = normalize(eye - pos);
    float spd = length(vel);
    vec3 stretchDir = (spd > .08) ? (vel / spd) : upAxis;
    vec3 axisY = stretchDir - toCam * dot(stretchDir, toCam);
    if (length(axisY) < .01) axisY = upAxis;
    else axisY = normalize(axisY);
    vec3 axisX = normalize(cross(axisY, toCam));

    // Delicate photographic spark streak (crisp ember pinpoint + subtle motion blur)
    float streakLen = clamp(size * 1.15 + spd * .0065, size * 1.05, .042);
    vec3 worldPos = pos + axisX * (corner.x * size * .88) + axisY * (corner.y * streakLen);

    v_QuadUV = corner;
    v_LifeRatio = lifeRatio;
    v_Heat = e.props.y;

    vec3 d = worldPos - eye;
    float z = dot(d, frontAxis);
    float near = clipRange.x, far = clipRange.y;
    gl_Position = vec4(dot(d, rightAxis) * projection.x, dot(d, upAxis) * projection.y,
                       ((far + near) * z - 2.0 * far * near) / (far - near), z);
}
