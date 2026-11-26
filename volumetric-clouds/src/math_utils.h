#pragma once
#include <cmath>
#include <algorithm>

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3() = default;
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
};

inline float Dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

inline float Length(const Vec3& v) {
    return std::sqrt(Dot(v, v));
}

inline Vec3 Normalize(const Vec3& v) {
    float len = Length(v);
    return len > 1e-6f ? v / len : Vec3(0.0f, 1.0f, 0.0f);
}

struct Mat4 {
    float m[16] = {};

    static Mat4 Identity() {
        Mat4 r;
        r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
        return r;
    }

    static Mat4 Perspective(float fovYRad, float aspect, float zNear, float zFar) {
        Mat4 r;
        float f = 1.0f / std::tan(fovYRad * 0.5f);
        r.m[0] = f / aspect;
        r.m[5] = f;
        r.m[10] = (zFar + zNear) / (zNear - zFar);
        r.m[11] = -1.0f;
        r.m[14] = (2.0f * zFar * zNear) / (zNear - zFar);
        return r;
    }

    static Mat4 LookAt(const Vec3& eye, const Vec3& center, const Vec3& up) {
        Vec3 f = Normalize(center - eye);
        Vec3 s = Normalize(Cross(f, up));
        Vec3 u = Cross(s, f);
        Mat4 r = Identity();
        r.m[0] = s.x;  r.m[4] = s.y;  r.m[8]  = s.z;  r.m[12] = -Dot(s, eye);
        r.m[1] = u.x;  r.m[5] = u.y;  r.m[9]  = u.z;  r.m[13] = -Dot(u, eye);
        r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z; r.m[14] =  Dot(f, eye);
        return r;
    }
};

struct OrbitCamera {
    Vec3 target = {0.0f, 1.55f, 0.0f};
    float yaw = 0.05f;
    float pitch = 0.08f;
    float distance = 6.2f;
    float fovDeg = 42.0f;

    Vec3 GetPosition() const {
        float cp = std::cos(pitch);
        return {
            target.x + distance * cp * std::sin(yaw),
            target.y + distance * std::sin(pitch),
            target.z + distance * cp * std::cos(yaw)
        };
    }

    void GetBasis(Vec3& right, Vec3& up, Vec3& forward) const {
        Vec3 pos = GetPosition();
        forward = Normalize(target - pos);
        right = Normalize(Cross(forward, Vec3(0.0f, 1.0f, 0.0f)));
        up = Cross(right, forward);
    }

    void Orbit(float dx, float dy) {
        yaw -= dx * 0.006f;
        pitch = std::clamp(pitch + dy * 0.006f, -0.35f, 1.35f);
    }

    void Pan(float dx, float dy) {
        Vec3 r, u, f;
        GetBasis(r, u, f);
        float scale = distance * 0.0014f;
        target = target - r * (dx * scale) + u * (dy * scale);
        target.y = std::clamp(target.y, 0.25f, 4.5f);
    }

    void Zoom(float delta) {
        distance = std::clamp(distance * std::pow(0.90f, delta), 2.2f, 16.0f);
    }
};
