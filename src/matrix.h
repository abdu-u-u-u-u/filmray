// Where a thing is, and how it gets from one place to the next.
#pragma once
#include "simd.h"

struct Matrix {      // three rows of four numbers. A point (x, y, z, 1) times this is the point's place in the world
  float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};

  P3 point(P3 p) const { return turn(p) + place(); }
  P3 turn(P3 d) const {
    return {m[0] * d.x + m[1] * d.y + m[2] * d.z, m[4] * d.x + m[5] * d.y + m[6] * d.z, m[8] * d.x + m[9] * d.y + m[10] * d.z};
  }
  P3 column(int i) const { return {m[i], m[4 + i], m[8 + i]}; }
  P3 place() const { return column(3); }
  float scale() const { return std::cbrt(std::fabs(dot(cross(column(0), column(1)), column(2)))); }
  // what turns the way a surface faces. It isn't the matrix itself once a thing is stretched
  Matrix facing() const {
    P3 a = column(0), b = column(1), c = column(2), x = cross(b, c), y = cross(c, a), z = cross(a, b);
    if (dot(x, a) < 0) { x = x * -1; y = y * -1; z = z * -1; }
    return of(x, y, z, {});
  }
  static Matrix of(P3 a, P3 b, P3 c, P3 at) {
    Matrix r;
    const P3 k[4] = {a, b, c, at};
    for (int i = 0; i < 4; i++) { r.m[i] = k[i].x; r.m[4 + i] = k[i].y; r.m[8 + i] = k[i].z; }
    return r;
  }
  static Matrix from(const float* p) { Matrix r; memcpy(r.m, p, sizeof r.m); return r; }
  bool same(const Matrix& o) const {
    float most = 0, apart = 0;
    for (int i = 0; i < 12; i++) { most = std::max(most, std::fabs(m[i])); apart = std::max(apart, std::fabs(m[i] - o.m[i])); }
    return apart <= most * 1e-7f;
  }
};
static inline Matrix mix(const Matrix& a, const Matrix& b, float k) { Matrix r; for (int i = 0; i < 12; i++) r.m[i] = a.m[i] + (b.m[i] - a.m[i]) * k; return r; }

// A matrix taken apart: a turn (a quaternion), what is left of it (a stretch), and a place
struct Pose {
  float q[4]; P3 rest[3], at;

  explicit Pose(const Matrix& m) {
    P3 a = m.column(0), b = m.column(1), x = unit(a), y = unit(b - x * dot(x, b)), z = cross(x, y);
    if (length(x) < .5f || length(y) < .5f) { x = {1, 0, 0}; y = {0, 1, 0}; z = {0, 0, 1}; }
    for (int i = 0; i < 3; i++) { P3 c = m.column(i); rest[i] = {dot(x, c), dot(y, c), dot(z, c)}; }
    at = m.place();
    const float t = x.x + y.y + z.z;
    if (t > 0) { float s = std::sqrt(t + 1) * 2; q[0] = s / 4; q[1] = (y.z - z.y) / s; q[2] = (z.x - x.z) / s; q[3] = (x.y - y.x) / s; }
    else if (x.x > y.y && x.x > z.z) { float s = std::sqrt(1 + x.x - y.y - z.z) * 2; q[0] = (y.z - z.y) / s; q[1] = s / 4; q[2] = (y.x + x.y) / s; q[3] = (z.x + x.z) / s; }
    else if (y.y > z.z) { float s = std::sqrt(1 + y.y - x.x - z.z) * 2; q[0] = (z.x - x.z) / s; q[1] = (y.x + x.y) / s; q[2] = s / 4; q[3] = (z.y + y.z) / s; }
    else { float s = std::sqrt(1 + z.z - x.x - y.y) * 2; q[0] = (x.y - y.x) / s; q[1] = (z.x + x.z) / s; q[2] = (z.y + y.z) / s; q[3] = s / 4; }
  }
  float angleTo(const Pose& o) const { float d = 0; for (int i = 0; i < 4; i++) d += q[i] * o.q[i]; return 2 * std::acos(std::min(1.f, std::fabs(d))); }
};

// Part k of the way from a to b: 0 is a, 1 is b, and beyond that it goes on in the same way
static inline Matrix between(const Pose& a, const Pose& b, float k) {
  float d = 0, q[4];
  for (int i = 0; i < 4; i++) d += a.q[i] * b.q[i];
  const float side = d < 0 ? -1.f : 1.f, angle = std::acos(std::min(1.f, std::fabs(d))), s = std::sin(angle);
  const float ka = s < 1e-5f ? 1 - k : std::sin((1 - k) * angle) / s, kb = (s < 1e-5f ? k : std::sin(k * angle) / s) * side;
  float l = 0;
  for (int i = 0; i < 4; i++) { q[i] = a.q[i] * ka + b.q[i] * kb; l += q[i] * q[i]; }
  l = 1 / std::sqrt(l);
  const float w = q[0] * l, x = q[1] * l, y = q[2] * l, z = q[3] * l;
  const P3 X{1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)};
  const P3 Y{2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)};
  const P3 Z{2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)};
  auto col = [&](int i) { P3 r = mix(a.rest[i], b.rest[i], k); return X * r.x + Y * r.y + Z * r.z; };
  return Matrix::of(col(0), col(1), col(2), mix(a.at, b.at, k));
}
