#version 430 core
uniform vec3 eye, rightAxis, upAxis, frontAxis;
uniform vec2 clipRange, projection;
uniform float clockTime, windStrength;
out vec2 streakUV;
out float fade;

const vec2 quad[6] = vec2[6](vec2(-1,-1), vec2(1,-1), vec2(1,1),
                             vec2(-1,-1), vec2(1,1), vec2(-1,1));

vec3 hash3(float n) {
    vec3 p = fract(n * vec3(.1031, .0973, .1099));
    p += dot(p, p.yzx + 19.19);
    return fract((p.xxy + p.yzz) * p.zyx);
}

void main() {
    float id = float(gl_InstanceID) + 1.0;
    vec3 random = hash3(id);
    vec3 shape = hash3(id + 5930.7);
    vec3 span = vec3(27.0, 13.0, 27.0);
    vec3 origin = vec3(floor(eye.x / 5.0) * 5.0 - 12.0, eye.y - 5.0,
                       floor(eye.z / 5.0) * 5.0 - 12.0);
    vec3 velocity = vec3(.58 * windStrength, mix(-8.0, -14.0, shape.x), .30 * windStrength);
    vec3 center = origin + mod(span * random + velocity * clockTime - origin, span);
    vec3 axis = normalize(velocity);
    float range = length(center - eye);
    vec3 lateral = cross(axis, normalize(eye - center + vec3(1e-5)));
    lateral /= max(length(lateral), .001);
    vec2 corner = quad[gl_VertexID];
    vec3 p = center + lateral * corner.x * mix(.004, .010, shape.z) + axis * corner.y * mix(.045, .135, shape.y);
    vec3 v = p - eye;
    float z = dot(v, frontAxis), near = clipRange.x, far = clipRange.y;
    gl_Position = vec4(dot(v, rightAxis) * projection.x, dot(v, upAxis) * projection.y,
                       ((far + near) * z - 2.0 * far * near) / (far - near), z);
    streakUV = corner;
    fade = smoothstep(.7, 2.1, range) * (1.0 - smoothstep(8.0, 19.0, range)) * mix(.34, 1.0, shape.z);
}
