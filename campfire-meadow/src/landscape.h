#pragma once
#include "math_utils.h"
#include <vector>

struct Vertex {
    Vec3 position, normal;
    float u, v, material, variation;
};
float groundHeight(float x,float z);
std::vector<Vertex> makeLandscape(size_t& shadowVertices);
