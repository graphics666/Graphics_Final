#version 430 core

in vec3 worldPos;
flat in int material;
out vec2 surface;

void main() {
    bool soil = material == 0 || material == 7 || material == 10;
    bool solid = material == 4 || material == 5 || material == 6 ||
                 material == 9 || material == 11 || material == 12 || material == 30;
    if (!soil && !solid) discard;
    surface = vec2(worldPos.y, float(solid));
}
