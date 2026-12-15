#version 430 core
layout(binding=3) uniform sampler2DArray branchMap;
in vec2 texcoord;
in float retention;
flat in int material;
void main() {
    if (retention < 0.0) discard;
    if (material >= 35 && material <= 37) {
        float x = texcoord.x-.5, t = texcoord.y;
        if (abs(x) > .49-.84*(t-.55)*(t-.55) ||
            t > 1.-1.39*x*x-.085*max(0.,1.-abs(x)*10.)) discard;
    }
    if (material == 2 && texture(branchMap, vec3(texcoord, 0.0)).a < .30) discard;
    if (material == 21 && textureGrad(branchMap, vec3(fract(texcoord), 5.0), dFdx(texcoord), dFdy(texcoord)).a < .30)
        discard;
}
