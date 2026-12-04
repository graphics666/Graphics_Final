#version 430 core

uniform vec3 eye, rightAxis, upAxis, frontAxis;
uniform vec2 projection, clipRange;
uniform vec3 basinCenter;
uniform vec2 basinSize, basinAxis;
out vec2 localPosition;
out vec3 worldPosition;

void main() {
    const vec2 corners[6] = vec2[6](vec2(-1, -1), vec2(-1, 1), vec2(1, -1),
                                    vec2(1, -1), vec2(-1, 1), vec2(1, 1));
    localPosition = corners[gl_VertexID];
    vec2 offset = localPosition * basinSize;
    vec2 axis = basinAxis;
    worldPosition = basinCenter + vec3(axis.x * offset.x - axis.y * offset.y, 0.0,
                                      axis.y * offset.x + axis.x * offset.y);
    vec3 p = worldPosition - eye;
    float z = dot(p, frontAxis);
    float n = clipRange.x, f = clipRange.y;
    gl_Position = vec4(dot(p, rightAxis) * projection.x, dot(p, upAxis) * projection.y,
                       ((f + n) * z - 2.0 * f * n) / (f - n), z);
}
