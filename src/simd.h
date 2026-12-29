// Sixteen numbers at once, written like one number.
//
// The picture is drawn in blocks of 4 x 4 dots, so nearly everything here happens to sixteen dots together.
// Nothing is tied to one kind of processor: the compiler splits an F into whatever there is, one AVX-512 register,
// two of AVX or four of SSE or NEON.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#define IN static inline __attribute__((always_inline))

constexpr int N = 16;
typedef float F __attribute__((vector_size(64)));       // sixteen numbers
typedef int32_t I __attribute__((vector_size(64)));     // sixteen whole numbers, or sixteen answers: -1 yes, 0 no

IN F all(float a) { return F{} + a; }
IN I allInt(int a) { return I{} + a; }
IN F pick(I yes, F a, F b) { return yes ? a : b; }      // a where the answer is yes, b where it is no
IN I pick(I yes, I a, I b) { return yes ? a : b; }
IN F smaller(F a, F b) { return a < b ? a : b; }
IN F larger(F a, F b) { return a > b ? a : b; }
IN F smaller(F a, float b) { return smaller(a, all(b)); }
IN F larger(F a, float b) { return larger(a, all(b)); }
IN F clamp(F a, float low = 0, float high = 1) { return smaller(larger(a, low), high); }
IN F size(F a) { return larger(a, -a); }
IN F load(const float* p) { F a{}; memcpy(&a, p, sizeof a); return a; }
IN void store(float* p, F a) { memcpy(p, &a, sizeof a); }
IN I toInt(F a) { return __builtin_convertvector(a, I); }
IN F toFloat(I a) { return __builtin_convertvector(a, F); }
IN F mix(F a, F b, F k) { return a + (b - a) * k; }
IN F mix(F a, F b, float k) { return a + (b - a) * k; }
IN F floorOf(F a) { F f = toFloat(toInt(a)); return f - pick(f > a, all(1), all(0)); }
IN F root(F a) { float t[N]; store(t, a); for (float& x : t) x = std::sqrt(x); return load(t); }
IN F counting(float from) { return F{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15} + from; }
IN F gather(const float* p, I at) { F r{}; for (int i = 0; i < N; i++) r[i] = p[at[i]]; return r; }

// Is there a single yes among the answers?
IN bool any(I a) {
  typedef int64_t Half __attribute__((vector_size(32)));
  typedef int64_t Quarter __attribute__((vector_size(16)));
  Half h[2] = {}; memcpy(h, &a, 64); h[0] |= h[1];
  Quarter q[2] = {}; memcpy(q, h, 32); q[0] |= q[1];
  return (q[0][0] | q[0][1]) != 0;
}

// 0 below a, 1 above b, and a soft step between them
IN F smooth(F x, float a, float b) { x = clamp((x - a) * (1 / (b - a))); return x * x * (3.f - 2.f * x); }

// e to the power x, and the natural logarithm: both right to about one part in a hundred thousand
IN F expOf(F x) {
  x = clamp(x, -87, 88);
  F n = floorOf(x * 1.44269504f + .5f), r = x - n * .693359375f + n * 2.12194440e-4f;
  F p = ((((1.9875691500e-4f * r + 1.3981999507e-3f) * r + 8.3334519073e-3f) * r + 4.1665795894e-2f) * r + 1.6666665459e-1f) * r + 5.0000001201e-1f;
  return (p * r * r + r + 1.f) * (F)((toInt(n) + 127) << 23);
}
IN F logOf(F x) {
  x = larger(x, 1.17549435e-38f);
  I bits = (I)x, e = (bits >> 23) - 126;
  F m = (F)((bits & 0x007fffff) | 0x3f000000), n = toFloat(e);
  I low = m < .707106781f;
  n -= pick(low, all(1), all(0)); m = pick(low, m + m, m) - 1.f;
  F z = m * m;
  F p = ((((((((7.0376836292e-2f * m - 1.1514610310e-1f) * m + 1.1676998740e-1f) * m - 1.2420140846e-1f) * m + 1.4249322787e-1f) * m
        - 1.6668057665e-1f) * m + 2.0000714765e-1f) * m - 2.4999993993e-1f) * m + 3.3333331174e-1f) * m * z;
  return m + (p - n * 2.12194440e-4f - .5f * z) + n * .693359375f;
}
IN F powOf(F a, F b) { return expOf(logOf(a) * b); }
IN F powOf(F a, float b) { return expOf(logOf(a) * b); }
IN F log2Of(F a) { return logOf(a) * 1.44269504f; }

// A point, a direction or a colour, for one dot
struct P3 {
  float x = 0, y = 0, z = 0;
  float operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
};
IN P3 operator+(P3 a, P3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
IN P3 operator-(P3 a, P3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
IN P3 operator*(P3 a, P3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
IN P3 operator*(P3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
IN float dot(P3 a, P3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
IN P3 cross(P3 a, P3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
IN float length(P3 a) { return std::sqrt(dot(a, a)); }
IN P3 unit(P3 a) { float l = length(a); return l > 0 ? a * (1 / l) : a; }
IN P3 mix(P3 a, P3 b, float k) { return a + (b - a) * k; }

// The same for sixteen dots
struct V {
  F x, y, z;
  V() : x{}, y{}, z{} {}
  V(F a, F b, F c) : x(a), y(b), z(c) {}
  V(P3 p) : x(all(p.x)), y(all(p.y)), z(all(p.z)) {}
  explicit V(float a) : x(all(a)), y(all(a)), z(all(a)) {}
  explicit V(F a) : x(a), y(a), z(a) {}
};
IN V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
IN V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
IN V operator*(V a, V b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
IN V operator*(V a, F k) { return {a.x * k, a.y * k, a.z * k}; }
IN V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
IN V operator-(V a) { return {-a.x, -a.y, -a.z}; }
IN V& operator+=(V& a, V b) { return a = a + b; }
IN F dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
IN V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
IN V unit(V a) { return a * (1.f / root(larger(dot(a, a), 1e-20f))); }
IN V mix(V a, V b, F k) { return a + (b - a) * k; }
IN V mix(V a, V b, float k) { return a + (b - a) * k; }
IN V pick(I yes, V a, V b) { return {pick(yes, a.x, b.x), pick(yes, a.y, b.y), pick(yes, a.z, b.z)}; }
IN V larger(V a, V b) { return {larger(a.x, b.x), larger(a.y, b.y), larger(a.z, b.z)}; }
IN V clamp(V a, float low = 0, float high = 1) { return {clamp(a.x, low, high), clamp(a.y, low, high), clamp(a.z, low, high)}; }
IN F most(V a) { return larger(a.x, larger(a.y, a.z)); }
IN F bright(V c) { return c.x * .25f + c.y * .65f + c.z * .10f; }      // how bright a colour looks

// Numbers that look random but are always the same for the same place
IN I scramble(I h) { h = (h ^ ((h >> 13) & 0x7ffff)) * 1274126177; return h ^ ((h >> 16) & 0xffff); }
IN F random01(I h) { return toFloat(scramble(h) & 0xffff) * (1.f / 65536); }
IN I cell(I x, I y, I z) { return x * 374761393 + y * 668265263 + z * 1440662683; }

// Smooth noise, 0 to 1: a random number at every whole place, and soft changes between them
IN F noise(V p) {
  F fx = floorOf(p.x), fy = floorOf(p.y), fz = floorOf(p.z), a = p.x - fx, b = p.y - fy, c = p.z - fz;
  I x = toInt(fx), y = toInt(fy), z = toInt(fz);
  a = a * a * (3.f - 2.f * a); b = b * b * (3.f - 2.f * b); c = c * c * (3.f - 2.f * c);
  auto at = [&](int i, int j, int k) { return random01(cell(x + i, y + j, z + k)); };
  return mix(mix(mix(at(0, 0, 0), at(1, 0, 0), a), mix(at(0, 1, 0), at(1, 1, 0), a), b),
             mix(mix(at(0, 0, 1), at(1, 0, 1), a), mix(at(0, 1, 1), at(1, 1, 1), a), b), c);
}
IN F noise(V p, int layers) {      // the same with finer and finer noise on top
  F sum = all(0); float part = .5f, whole = 0;
  for (int i = 0; i < layers; i++) { sum += noise(p) * part; whole += part; part *= .5f; p = p * 2.03f + V(P3{7.1f, 3.7f, 5.3f}); }
  return sum * (1 / whole);
}
