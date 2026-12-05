#version 430 core
layout(binding=3) uniform sampler2DArray branchMap;
in vec2 texcoord;
flat in int material;
void main() {
    if (material == 2 && texture(branchMap, vec3(texcoord, 0.0)).a < .30) discard;
    if (material == 21 && textureGrad(branchMap, vec3(fract(texcoord), 5.0), dFdx(texcoord), dFdy(texcoord)).a < .30)
        discard;
}
