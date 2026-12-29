// The finishing: the sky behind the things, everything put together, glow, beams from the sun, tones and grain.
#pragma once
#include "painter.h"

// Half the size: every dot is the mean of four
static inline void halve(const Plane& a, Plane& b, Crew& crew) {
  b.size((a.w + 1) / 2, (a.h + 1) / 2);
  crew.each((b.h + 7) / 8, [&](int k) {
    for (int y = k * 8; y < std::min(b.h, k * 8 + 8); y++) {
      const float *p = a.row(std::min(2 * y, a.h - 1)), *q = a.row(std::min(2 * y + 1, a.h - 1)); float* o = b.row(y);
      for (int x = 0; x < b.w; x++) { const int i = std::min(2 * x, a.w - 1), j = std::min(2 * x + 1, a.w - 1); o[x] = (p[i] + p[j] + q[i] + q[j]) * .25f; }
    }
  });
}
// Softer. wide: how far a dot spreads
static inline void blur(Plane& a, float wide, Crew& crew) {
  if (wide < .2f) return;
  const int r = std::max(1, (int)std::ceil(wide * 2.6f)); vector<float> k(r + 1); float sum = 0;
  for (int i = 0; i <= r; i++) { k[i] = std::exp(-.5f * i * i / (wide * wide)); sum += i ? 2 * k[i] : k[i]; }
  for (float& v : k) v /= sum;
  static Plane b; b.size(a.w, a.h);
  crew.each((a.h + 7) / 8, [&](int part) {
    vector<float> line(a.w + 2 * r + 32);
    for (int y = part * 8; y < std::min(a.h, part * 8 + 8); y++) {
      const float* p = a.row(y);
      for (int x = -r; x < a.w + r; x++) line[x + r] = p[std::max(0, std::min(a.w - 1, x))];
      for (int x = 0; x < a.w; x += 16) { F s = load(&line[x + r]) * k[0]; for (int i = 1; i <= r; i++) s += (load(&line[x + r - i]) + load(&line[x + r + i])) * k[i]; store(b.row(y) + x, s); }
    }
  });
  crew.each((a.h + 7) / 8, [&](int part) {
    for (int y = part * 8; y < std::min(a.h, part * 8 + 8); y++) for (int x = 0; x < a.w; x += 16) {
      F s = load(b.row(y) + x) * k[0];
      for (int i = 1; i <= r; i++) s += (load(b.row(std::max(0, y - i)) + x) + load(b.row(std::min(a.h - 1, y + i)) + x)) * k[i];
      store(a.row(y) + x, s);
    }
  });
}
// A row of a smaller picture, as wide as the full one
static inline void stretch(const Plane& a, int y, int W, int H, float* out) {
  float v = (y + .5f) * a.h / H - .5f; v = std::max(0.f, std::min(a.h - 1.f, v));
  const int y0 = (int)v, y1 = std::min(a.h - 1, y0 + 1); const float *p = a.row(y0), *q = a.row(y1), k = v - y0, step = (float)a.w / W;
  for (int x = 0; x < W; x += 16) {
    const F u = clamp((counting(x + .5f)) * step - .5f, 0, a.w - 1.f), f = floorOf(u), t = u - f; const I i = toInt(f), j = pick(i < a.w - 1, i + 1, i);
    const F top = mix(gather(p, i), gather(p, j), t), low = mix(gather(q, i), gather(q, j), t);
    store(out + x, mix(top, low, k));
  }
}

struct Finish {
  Painter& p; Crew& crew; const int W, H; const float unit_;      // unit_: a dot of a picture 1920 high
  Color3 behind, beside_, picture, small[6]; Plane star; vector<uint8_t> dots;
  struct Star { P3 way; float size; }; vector<Star> stars;

  explicit Finish(Painter& q) : p(q), crew(q.crew), W(q.W), H(q.H), unit_(q.H / 1920.f), dots((size_t)q.W * q.H * 3) {
    behind.size((W + 1) / 2, (H + 1) / 2); picture.size(W, H); star.size(W, H); beside_.size((W + 1) / 2, (H + 1) / 2);
    uint32_t seed = 7; auto random = [&] { seed = seed * 1664525u + 1013904223u; return (seed >> 8) * (1.f / 16777216); };
    while (stars.size() < 9000) { const P3 v{random() * 2 - 1, random() * 2 - 1, random() * 2 - 1}; const float l = dot(v, v), s = random(); if (l < 1 && l > .01f) stars.push_back({unit(v), s * s * s * s}); }
  }

  // ---- behind the things. Nothing in a sky is sharp but the sun and the stars, so half the size will do for the rest

  void drawSky() {
    const Sky& s = p.sky; const int w = behind.p[0].w, h = behind.p[0].h;
    crew.each((h + 7) / 8, [&](int k) {
      for (int y = k * 8; y < std::min(h, k * 8 + 8); y++) for (int x = 0; x < w; x += 16) {
        bool seen = p.turns;      // is any of it in the picture, or right beside something that is?
        for (int j = std::max(0, 2 * y - 2); j < std::min(H, 2 * y + 4) && !seen; j++) { const float* c = p.cover.row(j); for (int i = std::max(0, 2 * x - 2); i < std::min(W, 2 * x + 34) && !seen; i++) seen = c[i] < 1; }
        if (!seen) continue;
        const V way = p.wayOf(p.middle, p.middle, counting((float)x) * 2.f + .5f, all(2 * y + .5f), all(0));
        behind.put(x, y, s.withClouds(way, s.see(way), p.clock));
      }
    });
    if (p.turns) smear();
    crew.each(H, [&](int y) { std::fill(star.row(y), star.row(y) + star.line, 0.f); });
    if (s.stars > 0) drawStars();
  }
  // A star is a small round light. While the camera turns it draws a line, and the same light is spread over a longer way
  void drawStars() {
    crew.each((H + 31) / 32, [&](int k) {
      const int y0 = k * 32, y1 = std::min(H, y0 + 32);
      for (const Star& s : stars) {
        float x[2], y[2]; bool in = true;
        for (int e = 0; e < 2; e++) { const Eye& eye = e ? p.closed : p.opened; const float z = dot(s.way, eye.back); in &= z < -.05f; x[e] = -dot(s.way, eye.right) / z / p.perDot + W * .5f; y[e] = H * .5f + dot(s.way, eye.up) / z / p.perDot; }
        const float r = (.85f + 1.5f * s.size) * unit_, far = std::hypot(x[1] - x[0], y[1] - y[0]);
        if (!in || std::max(x[0], x[1]) < -4 || std::min(x[0], x[1]) > W + 4 || std::max(y[0], y[1]) < y0 - 5 * r || std::min(y[0], y[1]) > y1 + 5 * r || far > 400) continue;
        const int dabs = 1 + (int)(far / (r + .3f)); const float light = (.12f + 1.7f * s.size) * p.sky.stars * p.exposure / dabs;
        for (int d = 0; d < dabs; d++) {
          const float f = (d + .5f) / dabs, cx = x[0] + (x[1] - x[0]) * f, cy = y[0] + (y[1] - y[0]) * f;
          for (int j = std::max(y0, (int)(cy - 4 * r)); j < std::min(y1, (int)(cy + 4 * r) + 2); j++) for (int i = std::max(0, (int)(cx - 4 * r)); i < std::min(W, (int)(cx + 4 * r) + 2); i++) {
            const float dx = i + .5f - cx, dy = j + .5f - cy;
            star.row(j)[i] += light * std::exp(-(dx * dx + dy * dy) / (r * r + .2f));
          }
        }
      }
    });
  }
  // What is infinitely far away moves over the picture only because the camera turns: every dot becomes the mean of what it looked at while
  // the shutter was open. Two rounds of a few looks make one of many
  void smear() {
    const int w = behind.p[0].w, h = behind.p[0].h;
    auto shift = [&](F x, F y, F& dx, F& dy) {
      F at[2][2]; const V way = p.wayOf(p.middle, p.middle, x * 2.f + .5f, y * 2.f + .5f, all(0));
      for (int t = 0; t < 2; t++) { const Eye& e = t ? p.closed : p.opened; const F z = -2 * p.perDot * dot(way, V(e.back)); at[t][0] = dot(way, V(e.right)) / z; at[t][1] = -dot(way, V(e.up)) / z; }
      dx = at[0][0] - at[1][0]; dy = at[0][1] - at[1][1];
    };
    float far = 0;
    for (int i = 0; i < 9; i++) { F dx, dy; shift(all((i % 3) * (w - 1) * .5f), all((i / 3) * (h - 1) * .5f), dx, dy); far = std::max(far, std::sqrt(dx[0] * dx[0] + dy[0] * dy[0])); }
    const int looks = std::min(144, (int)std::ceil(far / 1.3f) + 1), second = std::max(1, (int)std::ceil(std::sqrt((float)looks))), firstOnes = (looks + second - 1) / second;
    for (int turn = 0; turn < 2; turn++) {
      const int m = turn ? second : firstOnes; const float span = turn ? 1.f : 1.f / second;
      if (m == 1) continue;
      crew.each((h + 7) / 8, [&](int k) {
        for (int y = k * 8; y < std::min(h, k * 8 + 8); y++) for (int x = 0; x < w; x += 16) {
          const F fx = counting((float)x); F dx, dy; shift(fx, all((float)y), dx, dy); V sum(0.f);
          for (int i = 0; i < m; i++) {
            const float f = ((i + .5f) / m - .5f) * span;
            const F u = clamp(fx + dx * f, 0, w - 1.f), v = clamp((float)y + dy * f, 0, h - 1.f), fu = floorOf(u), fv = floorOf(v), a = u - fu, b = v - fv;
            const int line = behind.p[0].line; const I j = toInt(fv) * line + toInt(fu), right = pick(fu < w - 1.f, allInt(1), I{}), down = pick(fv < h - 1.f, allInt(line), I{});
            auto at = [&](const Plane& q) { const float* d = q.row(0); return mix(mix(gather(d, j), gather(d, j + right), a), mix(gather(d, j + down), gather(d, j + right + down), a), b); };
            sum += V(at(behind.p[0]), at(behind.p[1]), at(behind.p[2]));
          }
          beside_.put(x, y, sum * (1.f / m));
        }
      });
      for (int c = 0; c < 3; c++) std::swap(beside_.p[c].d, behind.p[c].d);
    }
  }

  // ---- the things in front of it

  void together() {
        const Sky& s = p.sky; const float disc = std::cos(s.sunWide), edge = std::max(1e-9f, std::cos(s.sunWide) - std::cos(s.sunWide + 1.5f * p.perDot)); const bool sunShows = s.sunShows && p.sunOn;
    const P3 light_ = s.sunLight; const float most_ = std::max({light_.x, light_.y, light_.z, 1e-6f}); const V sun(light_ * (14 / most_ * std::min(1.f, most_)));
    crew.each((H + 7) / 8, [&](int k) {
      vector<float> r[3]; for (auto& v : r) v.resize(W + 32);
      for (int y = k * 8; y < std::min(H, k * 8 + 8); y++) { for (int c = 0; c < 3; c++) stretch(behind.p[c], y, W, H, r[c].data()); for (int x = 0; x < W; x += 16) {
        const F cover = load(p.cover.row(y) + x); V c(0.f);
        if (any(cover < 1.f)) {
          c = V(load(&r[0][x]), load(&r[1][x]), load(&r[2][x]));
          if (s.stars > 0) c += V(P3{1, .96f, 1.06f}) * load(star.row(y) + x) * clamp(1.f - (c.x + c.y + c.z) * 1.2f);      // the brighter the sky, the fewer stars
          if (sunShows) {
            const int looks = p.turns ? 4 : 1; F in = all(0);
            for (int i = 0; i < looks; i++) in += clamp((dot(p.wayOf(p.opened, p.closed, counting((float)x), all((float)y), all((i + .5f) / looks)), V(s.toSun)) - disc) * (1 / edge) + 1.f);
            c += sun * in * (1.f / looks) * clamp(1.6f - bright(c) * .8f);
          }
          c = c * (1.f - cover);
        }
        if (any(cover > 0.f)) {
          I once{}; for (int i = 0; i < N; i++) once[i] = p.done[(size_t)(y / 4) * p.BW + std::min((x + i) / 4, p.BW - 1)] > 1 ? 0 : -1;
          const V lit = p.lit.at(x, y);
          c += any(once) ? pick(once, p.inLight(lit, p.fill.at(x, y), toInt(counting((float)x)), allInt(y), load(p.deep.row(y) + x)), lit) : lit;
        }
        picture.put(x, y, c);
      } }
    });
  }

  // ---- light that spreads in the eye and in the lens, and beams from the sun

  bool beams = false; Color3 beam;
  void glow() {
    for (int c = 0; c < 3; c++) {
      Plane& a = small[0].p[c]; a.size(W, H);
      crew.each((H + 15) / 16, [&](int k) { for (int y = k * 16; y < std::min(H, k * 16 + 16); y++) for (int x = 0; x < W; x += 16) store(a.row(y) + x, smaller(load(picture.p[c].row(y) + x), 8.f)); });
      for (int i = 1; i < 6; i++) halve(small[i - 1].p[c], small[i].p[c], crew);
    }
    // where the sun is in the picture, if it is
    const P3 s = p.sky.toSun; const float z = dot(s, p.middle.back); beams = false;
    if (p.look.beams > 0 && p.sunOn && z < -.05f) {
      const float sx = -dot(s, p.middle.right) / z / p.perDot + W * .5f, sy = H * .5f + dot(s, p.middle.up) / z / p.perDot;
      beams = sx > -.5f * W && sx < 1.5f * W && sy > -.3f * H && sy < 1.3f * H;
      if (beams) drawBeams(sx, sy);
    }
    static const float wide[6] = {0, 6, 0, 18, 50, 130};
    for (int i : {1, 3, 4, 5}) for (int c = 0; c < 3; c++) blur(small[i].p[c], wide[i] * unit_ / (1 << i), crew);
    for (int c = 0; c < 3; c++) {      // the three widest as one, so that the full picture needs only two of them
      Plane& a = small[3].p[c]; vector<float> r[2] = {vector<float>(a.w + 32), vector<float>(a.w + 32)};
      for (int y = 0; y < a.h; y++) { for (int i = 0; i < 2; i++) stretch(small[4 + i].p[c], y, a.w, a.h, r[i].data()); for (int x = 0; x < a.w; x += 16) store(a.row(y) + x, load(a.row(y) + x) * .27f + load(&r[0][x]) * .23f + load(&r[1][x]) * .20f); }
    }
  }
  void drawBeams(float sx, float sy) {
    const int w = small[2].p[0].w, h = small[2].p[0].h, looks = 8; const float qx = sx / 4 - .5f, qy = sy / 4 - .5f; Color3 from; from.size(w, h); beam.size(w, h);
    crew.each(h, [&](int y) { for (int x = 0; x < w; x += 16) for (int c = 0; c < 3; c++) store(from.p[c].row(y) + x, clamp(load(small[2].p[c].row(y) + x) - .55f, 0, 6)); });
    for (int turn = 0; turn < 2; turn++) {      // two rounds of 8 looks towards the sun make 64
      crew.each(h, [&](int y) {
        for (int x = 0; x < w; x += 16) {
          V sum(0.f); float whole = 0; const F dx = counting((float)x) - qx; const float dy = y - qy;
          for (int i = 0; i < looks; i++) {
            const float f = std::pow(.15f, (float)(turn ? i * looks : i) / (looks * looks - 1)), weight = std::pow(f, 1.76f), v = qy + dy * f; whole += weight;
            const F u = qx + dx * f, fu = floorOf(u); const int iy = (int)std::floor(v);
            if (iy < 0 || iy >= h - 1) continue;
            const I j = toInt(fu), in = (j >= 0) & (j < w - 1);
            if (!any(in)) continue;
            const I i0 = pick(in, j, I{}), i1 = i0 + 1; const F a = u - fu; const float b = v - iy;
            auto at = [&](const Plane& q) { return pick(in, mix(mix(gather(q.row(iy), i0), gather(q.row(iy), i1), a), mix(gather(q.row(iy + 1), i0), gather(q.row(iy + 1), i1), a), b), all(0)); };
            sum += V(at(from.p[0]), at(from.p[1]), at(from.p[2])) * weight;
          }
          beam.put(x, y, sum * (1 / whole));
        }
      });
      if (!turn) for (int c = 0; c < 3; c++) std::swap(from.p[c].d, beam.p[c].d);
    }
  }

  // ---- from light to a picture on a screen

  void tones(int seed) {
    const Look& l = p.look;
    crew.each((H + 7) / 8, [&](int k) {
      vector<float> g[3][2], b[3];
      for (auto& a : g) for (auto& v : a) v.resize(W + 32);
      for (auto& v : b) v.assign(W + 32, 0);
      for (int y = k * 8; y < std::min(H, k * 8 + 8); y++) {
        for (int c = 0; c < 3; c++) { for (int i = 0; i < 2; i++) stretch(small[1 + 2 * i].p[c], y, W, H, g[c][i].data()); if (beams) stretch(beam.p[c], y, W, H, b[c].data()); }
        uint8_t* out = &dots[(size_t)y * W * 3];
        for (int x = 0; x < W; x += 16) {
          auto soft = [&](int c) { return load(&g[c][0][x]) * .30f + load(&g[c][1][x]); };
          const V around(soft(0), soft(1), soft(2));
          V c = picture.at(x, y);
          if (beams) c += V(load(&b[0][x]), load(&b[1][x]), load(&b[2][x])) * l.beams;
          c = mix(c, around, l.glow) + around * (l.glow * .45f);
          const F u = counting((float)x) * (1.f / W) - .5f; const float v = (float)y / H - .5f;
          c = c * (1.f - (u * u + v * v) * l.vignette);
          // bright light is pressed together instead of cut off, and the brightest loses its colour, as on film
          const float h = std::max(.01f, l.highlights), from = 1 - h;
          const F m = most(c); c = c * pick(m < from, all(1), (from + (1.f - expOf((m - from) * (-1 / h))) * h) / larger(m, 1e-6f));
          c = clamp(mix(c, V(most(c)), smooth(m, 1.1f, 7.f) * .72f));
          c = V(powOf(larger(c.x, 1e-9f), 1 / 2.2f), powOf(larger(c.y, 1e-9f), 1 / 2.2f), powOf(larger(c.z, 1e-9f), 1 / 2.2f));
          c = mix(c, c * c * (V(3.f) - c * 2.f), l.contrast);
          const F grain = random01(cell(toInt(counting((float)x)), allInt(y), allInt(seed))) - .5f;
          c = clamp(c + V(grain * l.grain)) * 255.f + V(.5f);
          for (int i = 0; i < 16 && x + i < W; i++) { out[(x + i) * 3] = (uint8_t)c.x[i]; out[(x + i) * 3 + 1] = (uint8_t)c.y[i]; out[(x + i) * 3 + 2] = (uint8_t)c.z[i]; }
        }
      }
    });
  }

  template <class Watch> void draw(int seed, Watch watch) {
    watch("sky", [&] { drawSky(); });
    watch("all together", [&] { together(); });
    watch("glow and beams", [&] { glow(); });
    watch("tones", [&] { tones(seed); });
  }
};
