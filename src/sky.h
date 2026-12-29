// The sky: bands of colour from below the ground to straight up, or a picture of a real one, with clouds, a sun and stars.
#pragma once
#include "look.h"

struct Sky {
  static constexpr int BANDS = 1024, SOFT = 6;      // the bands as a table by height, and softer and softer copies for dull mirrors
  vector<P3> table[SOFT];
  struct Level { int w, h; vector<float> dots; };
  vector<Level> picture; float turn = 0;            // a picture that goes all the way round (equirectangular), and copies of half the size
  P3 toSun{0, 0, 1}, sunLight{0, 0, 0};             // the way to the sun, and how much light it sends
  float sunWide = .0046f;                           // half its width, as an angle (radians): the wider, the softer the shadows
  bool sunShows = true;
  float halo = 0, stars = 0, clouds = 0, cloudSize = 1;
  P3 cloudLight{1, 1, 1}, cloudShade{.5f, .5f, .6f};
  P3 around{0, 0, 0};                               // the mean colour of its upper half
  P3 onto[6];                                       // the light that falls onto a surface facing +x, -x, +y, -y, +z, -z

  V falling(const V& n) const {                     // onto a surface that faces any way: the three nearest of those, mixed
    auto two = [&](F a, const P3& plus, const P3& minus) { return pick(a > 0.f, V(plus), V(minus)) * (a * a); };
    return two(n.x, onto[0], onto[1]) + two(n.y, onto[2], onto[3]) + two(n.z, onto[4], onto[5]);
  }

  static V atHeight(const vector<P3>& t, F up) {
    F x = clamp(up * .5f + .5f) * (BANDS - 1.001f), f = floorOf(x); I i = toInt(f); x -= f;
    V a(0.f), b(0.f);
    for (int k = 0; k < N; k++) { const P3 &p = t[i[k]], &q = t[i[k] + 1]; a.x[k] = p.x; a.y[k] = p.y; a.z[k] = p.z; b.x[k] = q.x; b.y[k] = q.y; b.z[k] = q.z; }
    return mix(a, b, x);
  }
  V inPicture(const V& way, float soft) const {
    const Level& l = picture[std::min((int)picture.size() - 1, (int)(soft * (picture.size() - 1) + .5f))];
    V r(0.f);
    for (int k = 0; k < N; k++) {
      float u = std::atan2(way.y[k], way.x[k]) * (-.5f / (float)M_PI) + .5f + turn, v = .5f - std::asin(std::max(-1.f, std::min(1.f, way.z[k]))) / (float)M_PI;
      u = (u - std::floor(u)) * l.w - .5f; v = v * l.h - .5f;
      float fu = std::floor(u), fv = std::floor(v), a = u - fu, b = v - fv, c[3];
      int x0 = ((int)fu + l.w) % l.w, x1 = (x0 + 1) % l.w, y0 = std::max(0, std::min(l.h - 1, (int)fv)), y1 = std::min(l.h - 1, y0 + 1);
      auto at = [&](int x, int y, int i) { return l.dots[((size_t)y * l.w + x) * 3 + i]; };
      for (int i = 0; i < 3; i++) c[i] = (at(x0, y0, i) * (1 - a) + at(x1, y0, i) * a) * (1 - b) + (at(x0, y1, i) * (1 - a) + at(x1, y1, i) * a) * b;
      r.x[k] = c[0]; r.y[k] = c[1]; r.z[k] = c[2];
    }
    return r;
  }
  // the sky in a direction, without sun and stars. soft: 0 sharp, 1 as a dull surface mirrors it
  V see(const V& way, float soft = 0) const {
    V c = picture.empty() ? atHeight(table[std::min(SOFT - 1, (int)(soft * SOFT))], way.z) : inPicture(way, soft);
    if (halo > 0) {
      const F near_ = larger(dot(way, V(toSun)), 0.f), n2 = near_ * near_, n4 = n2 * n2, n8 = n4 * n4, n64 = n8 * n8 * n8 * n8 * n8 * n8 * n8 * n8;
      c += V(sunLight) * ((n8 * .10f + n64 * .26f) * halo);
    }
    return c;
  }
  // clouds on a ceiling that bends down towards the horizon, in two tones. time: they drift
  V withClouds(const V& way, V c, float time) const {
    if (clouds <= 0) return c;
    const I above = way.z > 0.f;
    if (!any(above)) return c;
    const F far = (1.6f * cloudSize) / (larger(way.z, 0.f) + .16f);
    const V p(way.x * far + time * .012f, way.y * far, all(time * .004f));
    const V bent = p + V(noise(p * .9f + V(P3{3, 1, 8})), noise(p * .9f + V(P3{9, 4, 2})), all(0)) * .9f;
    const F n = noise(bent, 5), edge = all(.70f - .42f * clouds);
    F cover = smooth((n - edge) * (1 / .16f), 0, 1) * smooth(way.z, .015f, .16f);
    const P3 s = unit(P3{toSun.x, toSun.y, 0}) * .28f;
    const F lit = smooth(n - noise(bent + V(s), 4), -.09f, .13f);
    const V tone = mix(V(cloudShade), V(cloudLight), lit);
    return mix(c, tone, pick(above, cover, all(0)) * .92f);
  }

  void read(const Json& j, const string& dir) {
    vector<std::pair<float, P3>> bands;      // height in degrees, colour
    for (auto& b : j["bands"].list) bands.push_back({b[0].number(), colorOf(b[1])});
    if (bands.empty()) { const P3 c = colorOf(j["color"], {.05f, .05f, .05f}); bands = {{-90, c}, {90, c}}; }
    const float strength = j["strength"].number(1);
    table[0].resize(BANDS);
    for (int i = 0; i < BANDS; i++) {
      const float height = std::asin(std::min(1.f, 2.f * i / (BANDS - 1) - 1)) * 180 / (float)M_PI;
      size_t k = 0;
      while (k + 1 < bands.size() && bands[k + 1].first < height) k++;
      const auto &a = bands[k], &b = bands[std::min(k + 1, bands.size() - 1)];
      float t = b.first > a.first ? std::max(0.f, std::min(1.f, (height - a.first) / (b.first - a.first))) : 0;
      t = t * t * (3 - 2 * t);
      table[0][i] = mix(a.second, b.second, t) * strength;
    }
    for (int s = 1; s < SOFT; s++) {
      const int wide = (int)(BANDS * .5f * s / SOFT);
      vector<P3> sum(BANDS + 1);
      for (int i = 0; i < BANDS; i++) sum[i + 1] = sum[i] + table[0][i];
      table[s].resize(BANDS);
      for (int i = 0; i < BANDS; i++) { const int a = std::max(0, i - wide), b = std::min(BANDS, i + wide + 1); table[s][i] = (sum[b] - sum[a]) * (1.f / (b - a)); }
    }
    picture.clear();
    if (j["picture"].kind == Json::TEXT) {
      int w, h, parts; float* d = stbi_loadf((dir + j["picture"].text).c_str(), &w, &h, &parts, 3);
      if (!d) fail("cannot read the sky's picture " + dir + j["picture"].text);
      picture.push_back({w, h, vector<float>(d, d + (size_t)w * h * 3)});
      stbi_image_free(d);
      for (float& v : picture[0].dots) v *= strength;
      while (picture.back().h > 4) {
        const Level& a = picture.back(); Level b{a.w / 2, a.h / 2, {}}; b.dots.resize((size_t)b.w * b.h * 3);
        for (int y = 0; y < b.h; y++) for (int x = 0; x < b.w; x++) for (int c = 0; c < 3; c++) {
          auto at = [&](int i, int k) { return a.dots[((size_t)(2 * y + k) * a.w + 2 * x + i) * 3 + c]; };
          b.dots[((size_t)y * b.w + x) * 3 + c] = (at(0, 0) + at(1, 0) + at(0, 1) + at(1, 1)) * .25f;
        }
        picture.push_back(std::move(b));
      }
    }
    turn = j["turn"].number() / 360;
    halo = j["halo"].number(0); stars = j["stars"].number(0);
    clouds = j["clouds"].number(0); cloudSize = j["cloud_size"].number(1);
    cloudLight = colorOf(j["cloud_light"], {1, 1, 1}); cloudShade = colorOf(j["cloud_shade"], {.5f, .5f, .6f});
    for (int side = 0; side < 6; side++) {
      onto[side] = {0, 0, 0};
      for (int i = 0; i < 128; i++) {      // more of those that fall steeply, because they count more
        const float a = i * 2.39996323f, up = std::sqrt((i + .5f) / 128) * (side & 1 ? -1 : 1), r = std::sqrt(1 - up * up), u = r * std::cos(a), v = r * std::sin(a);
        const V c = see(V(side < 2 ? P3{up, u, v} : side < 4 ? P3{u, up, v} : P3{u, v, up}), .3f);
        onto[side] = onto[side] + P3{c.x[0], c.y[0], c.z[0]} * (1 / 128.f);
      }
    }
    around = onto[4];
  }
  void readSun(const Json& j) {
    toSun = unit(j["from"].three({.5f, -.4f, .6f}));
    sunLight = colorOf(j["color"], {1, 1, 1}) * j["strength"].number(j ? 3 : 0);
    sunWide = std::max(1e-4f, j["wide"].number(.53f) * (float)M_PI / 360);
    sunShows = j["shows"].yes(true);
  }
};
