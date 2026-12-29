// The painter: sends rays where they are needed, and turns what they find into paint.
//
//  1. One ray for every dot, all at the middle moment of the time the shutter is open. What it hits is painted at once.
//  2. The light of the sky: at half size, how much of the sky each place sees and what the things around it throw back.
//  3. Every block of 4 x 4 dots looks at itself and at its neighbours. Where all is alike, one ray was enough. Where paint changes a
//     little a dot gets a few rays more, and at an outline, a shadow's edge or a strong pattern many. Those are spread over the whole time,
//     and where such a place moves, all the blocks it passes over get a few too: so blur is worked out only where there is any.
//     A ray that hits a surface this dot has painted already takes that paint and only asks again whether the sun is seen.
#pragma once
#include "scene.h"
#include "sky.h"

struct Plane {      // one number for every dot of a picture
  int w = 0, h = 0, line = 0;
  vector<float> d;
  void size(int w_, int h_) { w = w_; h = h_; line = (w + 47) / 16 * 16; d.resize((size_t)line * h); }
  float* row(int y) { return &d[(size_t)y * line]; }
  const float* row(int y) const { return &d[(size_t)y * line]; }
};
struct Color3 {
  Plane p[3];
  void size(int w, int h) { for (auto& q : p) q.size(w, h); }
  V at(int x, int y) const { return V(load(p[0].row(y) + x), load(p[1].row(y) + x), load(p[2].row(y) + x)); }
  void put(int x, int y, const V& c) { store(p[0].row(y) + x, c.x); store(p[1].row(y) + x, c.y); store(p[2].row(y) + x, c.z); }
};

struct Eye { P3 right, up, back, at; };
struct Lamp { P3 at, light, aim; float radius = .05f, inner = -2, outer = -2; bool flat = false; };      // light: watts, one for each colour. inner, outer: a spot's cone, as cosines. flat: a panel or a window, not a bulb

struct Painter {
  static constexpr float NOTHING = 1e10f;
  int W, H, BW, BH;                       // the picture in dots and in blocks
  Crew& crew; Scene& scene; Sky& sky; Look& look;
  int few = 4, many = 16;                 // rays for a dot where paint changes a little, and at edges
  bool bounce = true;                     // light that goes from one surface to the next
  bool full = false;                      // as many rays as possible for every dot, all painted anew: slow, to see what the quick way leaves out
  vector<Lamp> lamps;

  Eye opened, closed, middle;
  float perDot = 1;                       // how wide a dot is at a distance of one metre
  bool moves = false, turns = false;

  Color3 lit, fill, sky_;                 // the solid things: their colour, what they give back of the sky's light, and that light (half size)
  Plane cover, deep;                      // how much of a dot is solid, and how far away
  Plane open, deepHalf, timeHalf; Color3 placeHalf, facingHalf;
  long blocksMany = 0, blocksFew = 0, blocksOne = 0;

  Painter(int w, int h, Crew& c, Scene& s, Sky& k, Look& l) : W(w), H(h), BW((w + 3) / 4), BH((h + 3) / 4), crew(c), scene(s), sky(k), look(l) {
    lit.size(W, H); fill.size(W, H); cover.size(W, H); deep.size(W, H);
    const int hw = (W + 1) / 2, hh = (H + 1) / 2;
    sky_.size(hw + 4, hh + 4); open.size(hw + 4, hh + 4); deepHalf.size(hw + 4, hh + 4); timeHalf.size(hw + 4, hh + 4); placeHalf.size(hw + 4, hh + 4); facingHalf.size(hw + 4, hh + 4);
    first.resize((size_t)BW * BH); brief.resize(first.size()); needs.resize(first.size());
  }

  // ---- where rays go

  static constexpr int ORDER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};      // sixteen steps, spread evenly over a block
  float shift[64][2], disc[64][2];        // where in a dot each of its rays goes, and at which spot of a lamp or the sun it looks
  F when[64];                             // and at which moment, while the shutter is open: the dots of a block have different ones too, so a moving edge gets soft
  F turnCos, turnSin;                     // every dot of a block turns the disc another way
  static constexpr int WAYS = 8;
  V ways[N][WAYS];                        // 8 ways up for each dot of a block, 128 in all, for the light of the sky; and each block of a group of 4 x 4 has other ones

  void spread() {
    // Sobol's numbers: however many of them are used, they are spread evenly over the dot and over time together. (Where a ray goes and when it goes
    // must have nothing to do with each other, or the edges of moving things get teeth.)
    static const int seeds[3][6] = {{1, 1, 1, 1, 1, 1}, {1, 3, 5, 15, 17, 51}, {1, 1, 7, 11, 13, 61}};
    for (int s = 0; s < 64; s++) {
      float even[3], onLamp[2];
      for (int d = 0; d < 3; d++) {
        int v = 0; for (int k = 0; k < 6; k++) if (s >> k & 1) v ^= seeds[d][k] << (5 - k);
        even[d] = std::fmod(v / 64.f + .5f, 1.f); if (d < 2) onLamp[d] = v / 32.f + 1 / 64.f - 1;
      }
      shift[s][0] = even[0] - .5f; shift[s][1] = even[1] - .5f;
      for (int i = 0; i < N; i++) when[s][i] = s ? std::fmod(even[2] + (ORDER[i] + .5f) / 16, 1.f) : .5f;
      // from a square onto a disc without crowding (Shirley and Chiu, 1997)
      const bool wide = std::fabs(onLamp[0]) > std::fabs(onLamp[1]); const float r = wide ? onLamp[0] : onLamp[1], q = (wide ? onLamp[1] : onLamp[0]) / r * (float)M_PI / 4, a = wide ? q : (float)M_PI / 2 - q;
      disc[s][0] = std::cos(a) * r; disc[s][1] = std::sin(a) * r;
    }
    for (int i = 0; i < N; i++) { const float a = (ORDER[i] + .5f) / 16 * 2 * (float)M_PI; turnCos[i] = std::cos(a); turnSin[i] = std::sin(a); }
    for (int b = 0; b < N; b++) for (int k = 0; k < WAYS; k++) for (int i = 0; i < N; i++) {      // one ray in every eighth of the sky, higher or lower for every dot; more of them where the light counts more
      const float f = (ORDER[b] + .5f) / 16, g = (ORDER[(b * 5 + 3) % 16] + .5f) / 16;
      const float r = std::sqrt(((ORDER[i] * 5 + k * 3) % 16 + g) / 16), a = (k + (ORDER[(i * 7 + k) % 16] + f) / 16) * 2 * (float)M_PI / WAYS;
      ways[b][k].x[i] = r * std::cos(a); ways[b][k].y[i] = r * std::sin(a); ways[b][k].z[i] = std::sqrt(1 - r * r);
    }
  }

  void aim(const Eye& a, const Eye& b, float view) {
    opened = a; closed = b; perDot = 2 * view / H;
    const P3 back = unit(a.back + b.back), right = a.right + b.right, side = unit(right - back * dot(right, back));
    middle = {side, cross(back, side), back, (a.at + b.at) * .5f};
    turns = std::max({std::fabs(dot(a.right, b.up)), std::fabs(dot(a.right, b.back)), std::fabs(dot(a.up, b.back))}) > .6f * perDot;
    moves = turns || length(b.at - a.at) > 1e-7f * (1 + length(a.at)) || scene.anyMotion;
  }
  V wayOf(const Eye& a, const Eye& b, F x, F y, F time) const {
    x = (x + (.5f - W * .5f)) * perDot; y = ((H * .5f - .5f) - y) * perDot;
    auto axis = [&](P3 p, P3 q) { return V(p) + V(q - p) * time; };
    return unit(axis(a.right, b.right) * x + axis(a.up, b.up) * y - axis(a.back, b.back));
  }

  struct Ask {      // what Embree wants to know with every question
    RTCIntersectArguments near_, far_; RTCOccludedArguments dark;
    Ask() { rtcInitIntersectArguments(&near_); near_.flags = RTC_RAY_QUERY_FLAG_COHERENT; rtcInitIntersectArguments(&far_); rtcInitOccludedArguments(&dark); }
  };
  struct Shot { alignas(64) RTCRayHit16 r; V way, from; F time, far, deep; I hit; };

  void shoot(Shot& q, int bx, int by, int s, Ask& a) const {
    static const F ix = {0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3}, iy = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3};
    q.time = when[s];
    q.way = wayOf(opened, closed, ix + (bx * 4 + shift[s][0]), iy + (by * 4 + shift[s][1]), q.time);
    q.from = V(opened.at) + V(closed.at - opened.at) * q.time;
    Scene::aim(q.r.ray, q.from, q.way, all(NOTHING), q.time, CAMERA, s);
    q.hit = scene.find(q.r, allInt(-1), &a.near_, s > 0);
    q.far = load(q.r.ray.tfar);
    q.deep = pick(q.hit, -q.far * dot(q.way, V(opened.back) + V(closed.back - opened.back) * q.time), all(NOTHING));
  }

  // ---- light

  // A step away from a surface, so that a ray doesn't hit the surface it starts from
  static F off(const V& P, F far) { return far * 3e-5f + (size(P.x) + size(P.y) + size(P.z)) * 1.5e-6f; }

  // How much of the sun is seen from there: every ray asks for another spot on the sun, which makes the shadow's edge soft
  F sunSeen(const V& from, I on, F time, int s, Ask& a) const {
    if (!any(on)) return all(0);
    const F x = (turnCos * disc[s & 63][0] - turnSin * disc[s & 63][1]) * sky.sunWide, y = (turnSin * disc[s & 63][0] + turnCos * disc[s & 63][1]) * sky.sunWide;
    alignas(64) RTCRay16 r;
    Scene::aim(r, from, unit(V(sky.toSun) + V(sunX) * x + V(sunY) * y), all(NOTHING), time, LIGHT, s);
    return scene.through(r, on, &a.dark);
  }
  P3 sunX, sunY;

  // How light falls on a surface that faces it that much: as in nature, or broad and soft as a painter would put it down
  F falls(F facing) const {
    facing = larger(facing, 0.f);
    const F wide = smaller(facing * 1.2f, 1.f);
    return mix(facing, wide * (2.f - wide), look.broad);
  }

  // Light of a lamp or the sun that shines back from a polished surface (GGX)
  static F shine(F facing, F eye, const V& n, const V& way, const V& to, F rough, V base, F metal, V& tint) {
    const F a = larger(rough * rough, .002f), a2 = a * a;
    const V half = unit(to - way);
    const F nh = clamp(dot(n, half)), hv = clamp(-dot(half, way)), nl = larger(facing, 0.f), k = nh * nh * (a2 - 1.f) + 1.f;
    const F spread_ = a2 / (k * k * (float)M_PI), hidden = .5f / larger(nl * root(eye * eye * (1.f - a2) + a2) + eye * root(nl * nl * (1.f - a2) + a2), 1e-5f);
    const F f = 1.f - hv, f2 = f * f;
    const V f0 = mix(V(.04f), base, metal);
    tint = f0 + (V(1.f) - f0) * (f2 * f2 * f);
    return smaller(spread_ * hidden, 400.f) * nl;
  }

  // All lamps on sixteen places. matt: the colour that scatters light; with glints if polished is given
  V lamplight(I on, const V& P, const V& from, const V& n, const V& matt, F time, int s, Ask& a, float least, const Spot* polished = nullptr, const V* way = nullptr, F eye = F{}) const {
    V sum(0.f);
    for (auto& l : lamps) {
      const F x = (turnCos * disc[s & 63][0] - turnSin * disc[s & 63][1]) * l.radius, y = (turnSin * disc[s & 63][0] + turnCos * disc[s & 63][1]) * l.radius;
      // how strong it is depends on its middle; only the ray that looks for shadows goes to a spot somewhere on it
      const V middle_ = V(l.at) - P; const F d2 = larger(dot(middle_, middle_), l.radius * l.radius + 1e-8f);
      V to = middle_ * (1.f / root(d2));
      const F facing = dot(n, to);
      F part = falls(facing) * (1 / (4 * (float)(M_PI * M_PI))) / d2;
      if (l.flat) part *= 4.f * larger(-dot(to, V(l.aim)), 0.f);
      if (l.outer > -1.5f) part *= smooth(-dot(to, V(l.aim)), l.outer, l.inner + 1e-4f);
      // too weak to be seen: it fades out softly, and then there is no need to ask for shadows
      const F strength = part * std::max({l.light.x, l.light.y, l.light.z}) * (most(matt) + .05f);
      I on_ = on & (facing > 0.f) & (strength > least);
      if (!any(on_)) continue;
      { const F f = 1.f - least / larger(strength, least); part *= f; }
      alignas(64) RTCRay16 r;
      const P3 a1 = unit(cross(l.aim, std::fabs(l.aim.z) < .9f ? P3{0, 0, 1} : P3{1, 0, 0})), a2 = cross(l.aim, a1);
      const V side = l.flat ? V(a1) : unit(cross(to, V(P3{.31f, .22f, .92f}))), up = l.flat ? V(a2) : cross(side, to);
      const V there = V(l.at) + side * x + up * y - from; const F d = root(dot(there, there));
      Scene::aim(r, from, there * (1.f / d), d * .999f, time, LIGHT, s);
      const F through = scene.through(r, on_, &a.dark);
      on_ &= through > 0.f;
      if (!any(on_)) continue;
      part *= through;
      V c = matt * part;
      if (polished) { V tint; const F g = shine(facing, eye, n, *way, to, polished->rough, polished->color, polished->metal, tint); c += tint * (g * through * (1 / (4 * (float)M_PI)) / d2); }
      sum += pick(on_, c * V(l.light), V(0.f));
    }
    return sum;
  }

  // The plain colour of places that a mirror finds, or the light of the sky: no paint, no further mirrors
  V simply(const RTCRayHit16& r, I on, const V& start, const V& way, F time, F wide, float soft, int s, Ask& a) const {
    const F far = load(r.ray.tfar); const V P = start + way * pick(on, far, all(0));
    Spot q; scene.look(r, on, P, way, time, wide, soft, false, q);
    const V from = q.lifted + q.flat * off(P, far);
    const F facing = dot(q.normal, V(sky.toSun));
    V c = q.glow;
    if (skyShines) {      // is it under the open sky? One look up from there, roughly the way it faces, has to do
      const V side = unit(cross(q.normal, V(P3{.31f, .22f, .92f}))), up = cross(side, q.normal); const float* d = disc[(s + 5) & 63];
      alignas(64) RTCRay16 r2; Scene::aim(r2, from, unit(q.normal + side * ((turnCos * d[0] - turnSin * d[1]) * .8f) + up * ((turnSin * d[0] + turnCos * d[1]) * .8f)), all(NOTHING), time, LIGHT, s);
      c += q.color * sky.falling(q.normal) * (scene.through(r2, on, &a.dark) * .85f + .08f);
    }
    if (sunOn) c += q.color * V(sunMatt) * (falls(facing) * sunSeen(from, on & (facing > 0.f), time, s, a));
    if (!lamps.empty()) c += lamplight(on, P, from, q.normal, q.color, time, s, a, .004f + .03f * usual);
    return pick(on, c, V(0.f));
  }
  bool sunOn = false, skyShines = false; P3 sunMatt;      // what the sun makes of a white surface that faces it
  float usual = 0;                     // how much light there is from the sky and the sun, roughly

  // ---- paint

  struct Paint {                       // what one ray for each dot of a block has found, painted
    V plain, sunny, back;              // its colour without the sun, the same with it, and how much of the sky's light it gives back
    F covers, solid;                   // how much of what is behind it hides, all layers together; and the first layer alone
    F sun, deep;                       // how much of the sun it sees; how far in front of the eye it is
    I hit, facesSun, thing, bends;
    V inside, flat;                    // the place and the triangle's facing as the thing itself sees them
    F one, slant, strays;              // how wide a dot is there; how much it faces the eye; how far it moves over the picture while the shutter is open (squared)
    V lift;                            // from the place to where its rays of light start
    V color(const V& sky) const { return mix(plain, sunny, sun) + back * sky; }
  };
  vector<Paint> first;
  // the little that neighbours need to know of it: how bright it is, how bright it would be in full sun, and its tint: red, green and blue of the same brightness differ in that
  struct Brief { F shown, full, tint, sun; I hit, facesSun; float strays; };
  // (as the root of the light, because that is about how the eye judges: a step in the dark counts as much as a larger one in the light)
  static F seen(V c) { return root(larger(bright(c), 0.f)); }
  static F tintOf(V c) { return (c.x * .9f - c.y * .3f - c.z * .6f) / (2.f * seen(c) + .04f); }
  static constexpr float STRONG = .17f, SLIGHT = .028f;
  vector<Brief> brief;

  // The palette: stronger colours, light surfaces lean to one tone, dark ones never go black. And the brush: every stroke is a
  // little different. The strokes lie on the surface and move with it, but they keep their size in the picture
  V asPaint(V c, const Spot& s, F dot_) const {
    F y = bright(c);
    if (look.saturation != 1) c = clamp(V(y) + (c - V(y)) * look.saturation);
    if (look.brush > 0) {
      const F size_ = log2Of(larger(dot_ * 26.f, 1e-6f)), step = floorOf(size_), k = size_ - step, f = expOf(step * -.6931472f);
      const V p = (s.inside * s.scale) * V(P3{1, 1, 2.7f});
      const F n = mix(noise(p * f, 2), noise(p * (f * .5f), 2), k) - .5f, m = mix(noise(p * f + V(P3{5, 9, 2})), noise(p * (f * .5f) + V(P3{5, 9, 2})), k) - .5f;
      c = c * V(1.f + (n * 2.2f + m * .5f) * look.brush, 1.f + n * 2.2f * look.brush, 1.f + (n * 2.2f - m * .7f) * look.brush);
      y = bright(c);
    }
    if (look.whiteAmount > 0) c = mix(c, V(look.white) * (y * .85f + .25f), smooth(y, .22f, .5f) * look.whiteAmount);
    return larger(c, V(look.black));
  }

  void paint(const Shot& q, I on, int s, Ask& a, Paint& k, V* lifted = nullptr, V* normal = nullptr) const {
    const F dot_ = q.far * perDot;
    const V P = q.from + q.way * pick(on, q.far, all(0));
    Spot t; scene.look(q.r, on, P, q.way, q.time, dot_, .8f, s > 0, t);
    const F e = off(P, q.far), eye = clamp(-dot(t.normal, q.way), .001f, 1);
    const V start = t.lifted + t.flat * e, toSun(sky.toSun);
    const F facing = dot(t.normal, toSun);
    k.hit = on; k.solid = t.solid; k.covers = pick(on, all(1), all(0)); k.thing = t.thing; k.inside = t.inside; k.flat = t.insideFlat; k.bends = t.bends; k.lift = start - pick(t.bends, t.inside, P); k.deep = q.deep;
    k.one = dot_ / t.scale; k.slant = clamp(-dot(t.flat, q.way), .08f, 1);
    k.facesSun = sunOn ? on & (facing > 0.f) & (dot(t.flat, toSun) > -.35f) : I{};
    if (moves) {
      auto dotOf = [&](const V& p, const Eye& e_, F& x, F& y) { const V d = p - V(e_.at); const F z = larger(-dot(d, V(e_.back)), 1e-4f) * perDot; x = dot(d, V(e_.right)) / z; y = dot(d, V(e_.up)) / z; };
      F x0, y0, x1, y1; dotOf(t.opened, opened, x0, y0); dotOf(t.closed, closed, x1, y1);
      k.strays = (x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0);
    } else k.strays = all(0);

    // how much a polished surface throws back in all (Karis, 2013), and what is left for the matt one
    const F r1 = 1.f - t.rough, ry = t.rough * -.0275f + .0425f, rz = t.rough * -.572f + 1.04f, rw = t.rough * .022f - .04f;
    const F m = smaller(r1 * r1, expOf(eye * -6.4324f)) * r1 + ry, ax = m * -1.04f + rz, ay = m * 1.04f + rw, glass = ax * .04f + ay;
    const V polish = clamp(mix(V(glass), t.color * ax + V(ay), t.metal));
    const V matt = pick(t.metal > .99f, V(0.f), asPaint(clamp(t.color * ((1.f - t.metal) * (1.f - glass))), t, dot_));

    V plain = t.glow * exposure, behind(0.f);
    if (look.rim > 0) {
      const F edge = (1.f - eye) * (1.f - eye) * (1.f - eye); const V c = (matt + V(.35f)) * (edge * look.rim);
      const F against = larger(dot(q.way, toSun), 0.f);
      plain += c * V(sky.around * .6f); behind = c * V(sunMatt) * (against * against * 2.4f);
    }
    if (!lamps.empty()) plain += lamplight(on, P, start, t.normal, matt, q.time, s, a, .0008f + .010f * usual, &t, &q.way, eye);

    // dull surfaces throw back the light of the whole sky, polished ones a picture of what is there
    const F dull = smooth(t.rough, .2f, .5f);
    k.back = matt + polish * dull;
    const I mirror = on & (dull < 1.f) & (most(polish) > .015f);
    if (any(mirror)) {
      const F rough2 = t.rough * t.rough;
      V to = q.way + t.normal * (dot(q.way, t.normal) * -2.f); to = unit(mix(to, t.normal, rough2 * .5f));
      const F low = dot(to, t.flat); to = unit(to + t.flat * larger(.02f - low, 0.f));
      alignas(64) RTCRayHit16 r; Scene::aim(r.ray, start, to, all(NOTHING), q.time, MIRROR, s);
      const I seen = scene.find(r, mirror, &a.far_);
      float soft = 0; { F v = pick(mirror, t.rough, all(0)); for (int i = 0; i < N; i++) soft = std::max(soft, v[i]); }
      V c = sky.see(to, soft); if (soft < .3f) c = sky.withClouds(to, c, clock);
      if (any(seen)) c = pick(seen, simply(r, seen, start, to, q.time, (load(r.ray.tfar) + q.far) * perDot * (1.f + t.rough * 40.f), 1.f, s, a), c);
      c = c * polish * (1.f - dull);
      plain += pick(mirror, c * smaller(1.4f / larger(most(c), 1e-6f), 1.f), V(0.f));      // no brighter than white: or one ray more or less would show, as dancing dots
    }
    k.plain = plain; k.sunny = plain;
    if (sunOn) {
      V tint; const F g = shine(facing, eye, t.normal, q.way, toSun, larger(t.rough, .06f), t.color, t.metal, tint);
      k.sunny = plain + matt * V(sunMatt) * falls(facing) + behind + clamp(tint * V(sunMatt * (float)M_PI) * smaller(g, 12.f), 0, 1.4f);
      k.plain += behind * .25f;
    }
    if (look.haze > 0) {
      const F h = powOf(clamp((q.far - look.hazeFrom) * (1 / std::max(1e-6f, look.hazeTo - look.hazeFrom))), .8f) * look.haze;
      const V air = sky.see(unit(V(q.way.x, q.way.y, larger(q.way.z, .03f))), .15f);
      k.plain = mix(k.plain, air, h); k.sunny = mix(k.sunny, air, h); k.back = k.back * (1.f - h);
    }
    const V none(0.f);
    k.plain = pick(on, k.plain, none); k.sunny = pick(on, k.sunny, none); k.back = pick(on, k.back, none);
    if (lifted) { *lifted = start; *normal = t.normal; }
  }
  float clock = 0, exposure = 1;

  // The whole of what a ray finds: its paint, whether the sun is seen from there, and if things shine through, what is behind them, layer by layer
  void paintAll(const Shot& q, I on, int s, Ask& a, Paint& k, V& from, V& facing) const {
    paint(q, on, s, a, k, &from, &facing);
    k.sun = sunSeen(from, k.facesSun, q.time, s, a);
    if (!scene.anySeeThrough) return;
    I more = on & (k.solid < .995f);
    if (!any(more)) return;
    const F part = pick(more, k.solid, all(1));
    k.plain = k.plain * part; k.sunny = k.sunny * part; k.back = k.back * part; k.covers = k.covers * part;
    F left = 1.f - part; Shot b = q; Paint p; V f, n;
    for (int layer = 0; layer < 8 && any(more); layer++) {
      const F before = b.far; b.from = q.from + q.way * pick(more, b.far, all(0)) + q.way * off(q.from, b.far) * 4.f;
      Scene::aim(b.r.ray, b.from, q.way, all(NOTHING), q.time, CAMERA, s);
      b.hit = scene.find(b.r, more, &a.near_, s > 0);
      more &= b.hit;
      if (!any(more)) break;
      const F way = load(b.r.ray.tfar);      // from the eye, not from the last layer
      b.from = q.from; b.far = pick(more, before + way + off(q.from, before) * 4.f, before); b.deep = q.deep;
      paint(b, more, s, a, p, &f, &n);
      const F mine = pick(more, left * p.solid, all(0)); const V c = mix(p.plain, p.sunny, sunSeen(f, p.facesSun, q.time, s, a)) * mine;
      k.plain += c; k.sunny += c; k.back += p.back * mine; k.covers += mine;
      left = pick(more, left * (1.f - p.solid), left); more &= (p.solid < .995f) & (left > .01f);
    }
  }

  // ---- the light of the sky, at half size

  void skylight() {
    const int w = (W + 1) / 2, h = (H + 1) / 2;
    crew.each((h + 3) / 4, [&](int row) {
      static thread_local Ask a;
      auto four = [&](const Plane& p, int x) { F r{}; for (int j = 0; j < 4; j++) memcpy((float*)&r + j * 4, p.row(std::min(row * 4 + j, h - 1)) + x, 16); return r; };
      auto back = [&](Plane& p, int x, const F& v) { for (int j = 0; j < 4 && row * 4 + j < h; j++) memcpy(p.row(row * 4 + j) + x, (const float*)&v + j * 4, 16); };
      for (int x = 0; x < w; x += 4) {
        const F z = four(deepHalf, x); const I on = z < NOTHING * .5f;
        V sum(0.f); F near_ = all(0);
        if (any(on)) {
          const V n(four(facingHalf.p[0], x), four(facingHalf.p[1], x), four(facingHalf.p[2], x)), P(four(placeHalf.p[0], x), four(placeHalf.p[1], x), four(placeHalf.p[2], x));
          const F time = four(timeHalf, x), side = pick(n.z < 0.f, all(-1), all(1)), i = -1.f / (side + n.z), j = n.x * n.y * i, reach = 1.f / (z * (perDot * 70 * H / 1920));
          const V tx(1.f + side * n.x * n.x * i, side * j, -side * n.x), ty(j, side + n.y * n.y * i, -n.y);
          for (int k = 0; k < WAYS; k++) {
            const V& u = ways[(row & 3) * 4 + (x / 4 & 3)][k], to = tx * u.x + ty * u.y + n * u.z;
            alignas(64) RTCRayHit16 r; Scene::aim(r.ray, P, to, all(NOTHING), time, LIGHT, k);
            const I hit = scene.find(r, on, &a.far_); const F far = load(r.ray.tfar);
            V c = pick(hit, V(0.f), sky.see(to, .3f));
            if (any(hit)) { near_ += pick(hit, clamp(1.f - far * reach), all(0)); if (bounce) c += simply(r, hit, P, to, time, far * .35f, 0, k, a); }
            sum += c;
          }
          sum = sum * (1.f / WAYS); near_ *= 1.f / WAYS;
        }
        back(sky_.p[0], x, sum.x); back(sky_.p[1], x, sum.y); back(sky_.p[2], x, sum.z); back(open, x, 1.f - near_);
      }
    });
    even(w, h);
  }
  // Every dot of a block has looked other ways. The mean of any four neighbours in a row, twice, has looked all 128 ways, so nothing of the pattern is
  // left. Only places on the same surface count
  void even(int w, int h) {
    static Plane o[4];
    Plane* p[4] = {&sky_.p[0], &sky_.p[1], &sky_.p[2], &open};
    for (auto& q : o) q.size(w + 4, h + 4);
    for (int turn = 0; turn < 2; turn++) {
      crew.each((h + 7) / 8, [&](int b) {
        for (int y = b * 8; y < std::min(h, b * 8 + 8); y++) for (int x = 0; x < w; x += 16) {
          const F z = load(deepHalf.row(y) + x); F sum[4] = {}, whole = all(1e-6f);
          const V P = placeHalf.at(x, y), n = facingHalf.at(x, y); const F near_ = 1.f / (z * (perDot * 6) + 1e-9f);
          for (int k = -2; k <= 2; k++) {
            int X = x, Y = y; if (turn) Y = std::max(0, std::min(h - 1, y + k)); else X = x + k;
            auto at = [&](const Plane& q) {
              if (X >= 0 && X + 16 <= q.line) return load(q.row(Y) + X);
              F r{}; for (int i = 0; i < N; i++) r[i] = q.row(Y)[std::max(0, std::min(w - 1, X + i))]; return r;
            };
            const V d(at(placeHalf.p[0]) - P.x, at(placeHalf.p[1]) - P.y, at(placeHalf.p[2]) - P.z);
            const V m(at(facingHalf.p[0]), at(facingHalf.p[1]), at(facingHalf.p[2]));
            const F weight = pick((at(deepHalf) < NOTHING * .5f) & (size(dot(d, n)) * near_ < 1.f) & (dot(m, n) > .75f), all(k == 2 || k == -2 ? .5f : 1), all(0));
            whole += weight; for (int c = 0; c < 4; c++) sum[c] += at(*p[c]) * weight;
          }
          for (int c = 0; c < 4; c++) store(o[c].row(y) + x, sum[c] / whole);
        }
      });
      for (int c = 0; c < 4; c++) std::swap(o[c].d, p[c]->d);
    }
    // The same once more with whole blocks, 4 in a row, which makes 2,048 ways. Only blocks that are nearly as bright count, so that small shadows stay sharp
    for (int turn = 0; turn < 2; turn++) {
      crew.each((h + 7) / 8, [&](int b) {
        for (int y = b * 8; y < std::min(h, b * 8 + 8); y++) for (int x = 0; x < w; x += 16) {
          const F z = load(deepHalf.row(y) + x); const V P = placeHalf.at(x, y), n = facingHalf.at(x, y); const F near_ = 1.f / (z * (perDot * 12) + 1e-9f);
          const F mine = bright(sky_.at(x, y)), close = 1.f / (mine * .30f + 1e-5f); F sum[4] = {}, whole = all(1e-6f);
          for (int k = -2; k <= 2; k++) {
            int X = x, Y = y; if (turn) Y = std::max(0, std::min(h - 1, y + 4 * k)); else X = x + 4 * k;
            auto at = [&](const Plane& q) {
              if (X >= 0 && X + 16 <= q.line) return load(q.row(Y) + X);
              F r{}; for (int i = 0; i < N; i++) r[i] = q.row(Y)[std::max(0, std::min(w - 1, X + i))]; return r;
            };
            const V d(at(placeHalf.p[0]) - P.x, at(placeHalf.p[1]) - P.y, at(placeHalf.p[2]) - P.z), c(at(sky_.p[0]), at(sky_.p[1]), at(sky_.p[2])), m(at(facingHalf.p[0]), at(facingHalf.p[1]), at(facingHalf.p[2]));
            const F weight = pick((at(deepHalf) < NOTHING * .5f) & (size(dot(d, n)) * near_ < 1.f) & (dot(m, n) > .9f), clamp((1.f - size(bright(c) - mine) * close) * 3.f) * (k == 2 || k == -2 ? .5f : 1.f), all(0));
            whole += weight; sum[0] += c.x * weight; sum[1] += c.y * weight; sum[2] += c.z * weight; sum[3] += at(open) * weight;
          }
          for (int c = 0; c < 4; c++) store(o[c].row(y) + x, sum[c] / whole);
        }
      });
      for (int c = 0; c < 4; c++) std::swap(o[c].d, p[c]->d);
    }
    // Next to a thing's outline there are dots that hold a bit of it, while this half-size picture has only sky there: they take over what is beside them
    static Plane z; z.size(w + 4, h + 4);
    for (int turn = 0; turn < 2; turn++) {
      crew.each((h + 7) / 8, [&](int b) {
        for (int y = b * 8; y < std::min(h, b * 8 + 8); y++) for (int x = 0; x < w; x++) {
          z.row(y)[x] = deepHalf.row(y)[x];
          if (deepHalf.row(y)[x] < NOTHING * .5f) continue;
          float sum[5] = {}; int n = 0;
          for (int j = std::max(0, y - 2); j <= std::min(h - 1, y + 2); j++) { const float* d = deepHalf.row(j); for (int i = std::max(0, x - 2); i <= std::min(w - 1, x + 2); i++) if (d[i] < NOTHING * .5f) { for (int c = 0; c < 4; c++) sum[c] += p[c]->row(j)[i]; sum[4] += d[i]; n++; } }
          if (n) { for (int c = 0; c < 4; c++) o[c].row(y)[x] = sum[c] / n; z.row(y)[x] = sum[4] / n; }
        }
      });
      crew.each(h, [&](int y) { for (int x = 0; x < w; x++) if (z.row(y)[x] != deepHalf.row(y)[x]) for (int c = 0; c < 4; c++) p[c]->row(y)[x] = o[c].row(y)[x]; });
      std::swap(z.d, deepHalf.d);
    }
  }
  // the light of the sky at sixteen dots of the full picture: from the four half-size dots around each, those at the same distance counting most
  void skyAt(I x, I y, const F& z, V& light, F& clear) const {
    const int w = (W + 1) / 2, h = (H + 1) / 2, line = open.line;
    const I x0 = x >> 1, y0 = y >> 1, x1 = x0 + pick(x0 + 1 < w, x & 1, I{}), y1 = y0 + pick(y0 + 1 < h, y & 1, I{});
    V sum(sky.around * 6e-5f); F c = all(1e-4f), whole = all(1e-4f);
    for (int k = 0; k < 4; k++) {
      const I at = (k & 2 ? y1 : y0) * line + (k & 1 ? x1 : x0);
      const F d = gather(deepHalf.row(0), at), weight = 1.f / (size(d - z) / (z * .02f + 1e-6f) + .03f);
      whole += weight; c += gather(open.row(0), at) * weight;
      sum += V(gather(sky_.p[0].row(0), at), gather(sky_.p[1].row(0), at), gather(sky_.p[2].row(0), at)) * weight;
    }
    light = sum * (1.f / whole); clear = c / whole;
  }
  // The colour of sixteen dots in the end: what the sun and the lamps make of them, and what they give back of the sky's light. In corners it gets darker
  V inLight(const V& lit_, const V& back, I x, I y, const F& z) const {
    V light; F clear; skyAt(x, y, z, light, clear);
    if (look.shadeAmount > 0) light = mix(light, shade * bright(light), look.shadeAmount);
    const F dark = clamp(1.f - (1.f - clear) * look.corners);
    return lit_ * mix(all(1), dark, .55f) + back * light * dark;
  }
  V shade;

  // ---- the first ray of every dot

  void begin(int bx, int by, Ask& a) {
    const size_t id = (size_t)by * BW + bx;
    Paint& k = first[id]; Brief& b = brief[id];
    Shot q; shoot(q, bx, by, 0, a);
    k.hit = q.hit; k.deep = all(NOTHING); k.sun = all(0); k.facesSun = I{};
    V from(0.f), facing(0.f);
    if (any(q.hit)) {
      paintAll(q, q.hit, 0, a, k, from, facing);
      k.deep = pick(q.hit, k.deep, all(NOTHING));
      const V typical(sky.around * .6f);
      b.shown = seen(k.color(typical)); b.full = seen(k.sunny + k.back * typical); b.tint = tintOf(k.color(typical)); b.strays = 0; if (moves) { const F v = pick(k.hit, k.strays, all(0)); for (int i = 0; i < N; i++) b.strays = std::max(b.strays, v[i]); }
      intoPicture(bx, by, mix(k.plain, k.sunny, k.sun), k.back, k.covers, k.deep);
    } else { b.strays = 0; intoPicture(bx, by, V(0.f), V(0.f), all(0), k.deep); }
    b.hit = k.hit; b.facesSun = k.facesSun; b.sun = k.sun;
    for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) {      // one dot in four, for the light of the sky
      const int l = j * 8 + i * 2, x = bx * 2 + i, y = by * 2 + j;
      if (y >= (H + 1) / 2) continue;
      deepHalf.row(y)[x] = k.deep[l]; timeHalf.row(y)[x] = q.time[l];
      const float v[6] = {from.x[l], from.y[l], from.z[l], facing.x[l], facing.y[l], facing.z[l]};
      for (int c = 0; c < 3; c++) placeHalf.p[c].row(y)[x] = v[c], facingHalf.p[c].row(y)[x] = v[3 + c];
    }
  }

  // ---- more rays, where they are needed

  template <class T> static T beside(int side, const T& a, const T& b) {      // each dot's neighbour: from the block itself, or from the one next to it
    switch (side) {
      case 0: return __builtin_shufflevector(a, b, 1, 2, 3, 16, 5, 6, 7, 20, 9, 10, 11, 24, 13, 14, 15, 28);          // to the right
      case 1: return __builtin_shufflevector(a, b, 19, 0, 1, 2, 23, 4, 5, 6, 27, 8, 9, 10, 31, 12, 13, 14);           // to the left
      case 2: return __builtin_shufflevector(a, b, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19);         // below
      default: return __builtin_shufflevector(a, b, 28, 29, 30, 31, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11);            // above
    }
  }
  static V beside(int side, const V& a, const V& b) { return {beside(side, a.x, b.x), beside(side, a.y, b.y), beside(side, a.z, b.z)}; }

  struct Need { int rays = 0; I uneasy{}, busy{}; bool dusk = false; float strays = 0; };      // uneasy, busy: here the paint itself changes a lot, or a little. dusk: a shadow's edge

  Need need(int bx, int by) const {
    static const I row = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3}, column = {0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3};
    Need r;
    const size_t id = (size_t)by * BW + bx;
    const bool there[4] = {bx + 1 < BW, bx > 0, by + 1 < BH, by > 0};
    const int step[4] = {1, -1, BW, -BW};
    const Brief& k = brief[id];
    const Brief* o[4]; I inPicture[4];
    for (int d = 0; d < 4; d++) {
      o[d] = there[d] ? &k + step[d] : &k;
      inPicture[d] = there[d] ? allInt(-1) : d == 0 ? column < 3 : d == 1 ? column > 0 : d == 2 ? row < 3 : row > 0;
    }
    if (!any(k.hit)) {      // only sky; but if something begins right beside it, a few rays look whether it reaches in here
      for (int d = 0; d < 4; d++) if (any(o[d]->hit) && any(beside(d, k.hit, o[d]->hit) & inPicture[d])) r.rays = few;
      return r;
    }
    r.rays = 1; r.strays = k.strays;
    for (int d = 0; d < 4; d++) {
      const Brief& p = *o[d];
      const I h = beside(d, k.hit, p.hit) & inPicture[d], both = k.hit & h;
      if (any((k.hit ^ h) & inPicture[d])) r.rays = many;      // an outline
      r.strays = std::max(r.strays, p.strays);
      const F shown = beside(d, k.shown, p.shown), full = beside(d, k.full, p.full), tint = size(k.tint - beside(d, k.tint, p.tint));
      const I strong = both & ((size(k.shown - shown) > STRONG) | (tint > STRONG)), slight = both & ((size(k.full - full) > SLIGHT) | (tint > SLIGHT * 1.5f));
      const I edge = both & k.facesSun & beside(d, k.facesSun, p.facesSun) & (size(k.sun - beside(d, k.sun, p.sun)) > .5f);
      if (!any(strong | slight | edge)) continue;
      if (any(edge)) r.dusk = true;
      r.rays = std::max(r.rays, any(strong | edge) ? many : few);
      const Paint &m = first[id], &q = first[there[d] ? id + step[d] : id];
      const I same = both & (m.thing == beside(d, m.thing, q.thing)) & (dot(m.flat, beside(d, m.flat, q.flat)) > .85f);
      r.uneasy |= same & ((size(k.full - full) > STRONG) | (tint > STRONG)); r.busy |= same & slight;      // the same thing, facing the same way, but its paint changes: then it needs more paint, not only more rays
    }
    // sixteen dots are painted as fast as one, so if one of a block needs more paint, all of them get it (or a soft shadow would look like newsprint)
    if (any(r.uneasy)) r.uneasy = k.hit;
    if (any(r.busy)) r.busy = k.hit;
    return r;
  }

  vector<Need> needs; vector<uint8_t> done; vector<uint16_t> odd;

  // An outline or a pattern that moves passes over more than its own block while the shutter is open: every block it can reach gets a few rays too
  void reachOut() {
    vector<uint8_t> across((size_t)BW * BH), reach((size_t)BW * BH);
    crew.each(BH, [&](int by) {
      for (int bx = 0; bx < BW; bx++) {
        const Need& n = needs[(size_t)by * BW + bx];
        if (n.rays < few || n.strays < 1) continue;
        const int r = std::min(60, (int)std::ceil((std::sqrt(n.strays) * .5f - .5f) / 4));
        for (int x = std::max(0, bx - r); x <= std::min(BW - 1, bx + r); x++) { uint8_t& v = across[(size_t)by * BW + x]; v = std::max(v, (uint8_t)r); }
      }
    });
    crew.each(BW, [&](int bx) {
      for (int by = 0; by < BH; by++) if (const int r = across[(size_t)by * BW + bx]) for (int y = std::max(0, by - r); y <= std::min(BH - 1, by + r); y++) reach[(size_t)y * BW + bx] = 1;
    });
    for (size_t i = 0; i < reach.size(); i++) if (reach[i]) needs[i].rays = std::max(needs[i].rays, few);
  }

  void finish(int bx, int by, const Need& w, Ask& a) {
    const size_t id = (size_t)by * BW + bx;
    int n = w.rays;
    done[id] = (uint8_t)n; odd[id] = 0;
    if (n < 2) return;      // the first ray was enough, and what it found is in the picture already
    const Paint& k0 = first[id];
    static const I column = {0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3}, row = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3};
    const I x = column + bx * 4, y = row + by * 4;
    V sum = pick(k0.hit, inLight(mix(k0.plain, k0.sunny, k0.sun), k0.back, x, y, k0.deep), V(0.f));
    F hits = pick(k0.hit, all(1), all(0)), solid = pick(k0.hit, k0.covers, all(0)), z = k0.deep, asked = pick(k0.facesSun, all(1), all(0)), sunny = asked * k0.sun;
    F low, high, cold, warm;      // the darkest and the brightest that its rays find, and the same for the tint
    { const F l = seen(sum), h = tintOf(sum); low = pick(k0.hit, l, all(1e9f)); high = pick(k0.hit, l, all(-1e9f)); cold = pick(k0.hit, h, all(1e9f)); warm = pick(k0.hit, h, all(-1e9f)); }
    auto differ = [&] { return (high - low > STRONG) | (warm - cold > STRONG); };
    Paint known[4]; known[0] = k0; int have = 1;
    bool dusk = w.dusk;
    Shot q;
    for (int s = 1; s < n; s++) {
      shoot(q, bx, by, s, a);
      if (any(q.hit)) {
        V c(0.f), back(0.f); F covers = all(0); I left = q.hit;
        const I may = q.hit & ~w.uneasy & (s < few ? ~w.busy : allInt(-1));
        if (any(may)) {      // is it a surface that is painted already?
          I thing; V inside, flat; whereIs(q.r, may, thing, inside, flat);
          for (int i = 0; i < have && any(left & may); i++) {
            const Paint& k = known[(i + s) % have];
            const V d = inside - k.inside;
            const I same = left & may & k.hit & (thing == k.thing) & (dot(flat, k.flat) > .97f) & (size(dot(d, k.flat)) < k.one * .4f + 1e-6f) & (dot(d, d) * k.slant * k.slant < k.one * k.one * 2.6f);
            if (!any(same)) continue;
            const F sun = dusk ? sunSeen(pick(k.bends, inside, q.from + q.way * pick(same, q.far, all(0))) + k.lift, same & k.facesSun, q.time, s, a) : k.sun;
            c = pick(same, mix(k.plain, k.sunny, sun), c); back = pick(same, k.back, back); covers = pick(same, k.covers, covers); left &= ~same;
            const F e = pick(same & k.facesSun, all(1), all(0)); asked += e; sunny += e * sun;
          }
        }
        if (any(left)) {
          Paint p; V from, facing; paintAll(q, left, s, a, p, from, facing);
          c = pick(left, mix(p.plain, p.sunny, p.sun), c); back = pick(left, p.back, back); covers = pick(left, p.covers, covers);
          const F e = pick(left & p.facesSun, all(1), all(0)); asked += e; sunny += e * p.sun;
          int i = 1; while (i < have && any(known[i].hit & left)) i++;
          if (i == have && have < 4) known[have++] = p;
          else if (i < have) keep(known[i], left, p);
        }
        const V shown = pick(q.hit, inLight(c, back, x, y, q.deep), V(0.f));
        sum += shown; solid += covers; hits += pick(q.hit, all(1), all(0)); z = smaller(z, q.deep);
        const F l = seen(shown), h = tintOf(shown);
        low = pick(q.hit, smaller(low, l), low); high = pick(q.hit, larger(high, l), high); cold = pick(q.hit, smaller(cold, h), cold); warm = pick(q.hit, larger(warm, h), warm);
      }
      if (s + 1 == few && n == few) {      // were a few rays enough?
        const I torn = (sunny > .5f) & (sunny < asked - .5f);
        if (any(torn)) dusk = true;
        if (any((hits > 0.f) & ((hits < few - .5f) | differ() | torn))) n = many;
      }
    }
    const I loud = (hits > 0.f) & ((hits < n - .5f) | differ());
    for (int i = 0; i < N; i++) odd[id] |= (loud[i] & 1) << i;
    done[id] = (uint8_t)n;
    const float part = 1.f / n;
    intoPicture(bx, by, sum * part, V(0.f), solid * part, z);      // the light of the sky is in it already
  }
  void intoPicture(int bx, int by, const V& light, const V& back, const F& solid, const F& z) {
    const F* from[8] = {&light.x, &light.y, &light.z, &back.x, &back.y, &back.z, &solid, &z};
    Plane* to[8] = {&lit.p[0], &lit.p[1], &lit.p[2], &fill.p[0], &fill.p[1], &fill.p[2], &cover, &deep};
    for (int c = 0; c < 8; c++) for (int j = 0; j < 4 && by * 4 + j < H; j++) memcpy(to[c]->row(by * 4 + j) + bx * 4, (const float*)from[c] + j * 4, 16);
  }
  static void keep(Paint& e, I on, const Paint& p) {
    e.plain = pick(on, p.plain, e.plain); e.sunny = pick(on, p.sunny, e.sunny); e.back = pick(on, p.back, e.back); e.covers = pick(on, p.covers, e.covers); e.sun = pick(on, p.sun, e.sun);
    e.hit |= on; e.facesSun = pick(on, p.facesSun, e.facesSun); e.thing = pick(on, p.thing, e.thing); e.bends = pick(on, p.bends, e.bends); e.inside = pick(on, p.inside, e.inside); e.flat = pick(on, p.flat, e.flat);
    e.one = pick(on, p.one, e.one); e.slant = pick(on, p.slant, e.slant); e.lift = pick(on, p.lift, e.lift);
  }
  void whereIs(const RTCRayHit16& r, I on, I& thing, V& inside, V& flat) const {
    alignas(64) float in[3][N] = {}, f[3][N] = {};
    for (int i = 0; i < N; i++) {
      thing[i] = -2;
      if (!on[i]) continue;
      const uint32_t id = scene.thingAt(r.hit, i);
      const Thing& t = scene.things[id]; const Mesh& m = *scene.meshes[t.mesh];
      const uint32_t* c = &m.corners[r.hit.primID[i] * 3]; const vector<P3>& p = t.bends ? t.points[t.middle()] : m.points;
      const P3 a = p[c[0]], b = p[c[1]] - a, d = p[c[2]] - a, x = a + b * r.hit.u[i] + d * r.hit.v[i], n = unit(cross(b, d));
      thing[i] = (int)id; in[0][i] = x.x; in[1][i] = x.y; in[2][i] = x.z; f[0][i] = n.x; f[1][i] = n.y; f[2][i] = n.z;
    }
    inside = V(load(in[0]), load(in[1]), load(in[2])); flat = V(load(f[0]), load(f[1]), load(f[2]));
  }

  // ---- all of it. watch(name, work) runs a step and keeps its time

  template <class Watch> void draw(Watch watch) {
    sunOn = std::max({sky.sunLight.x, sky.sunLight.y, sky.sunLight.z}) > 0;
    sunMatt = sky.sunLight * (1 / (float)M_PI);
    skyShines = std::max({sky.around.x, sky.around.y, sky.around.z}) > .002f;
    { const P3 u = sky.around * .6f + sunMatt * .1f; usual = u.x * .25f + u.y * .65f + u.z * .10f; }
    sunX = unit(cross(std::fabs(sky.toSun.z) < .9f ? P3{0, 0, 1} : P3{1, 0, 0}, sky.toSun)); sunY = cross(sky.toSun, sunX);
    done.assign(first.size(), 0); odd.assign(first.size(), 0); blocksMany = blocksFew = blocksOne = 0;

    shade = V(look.shade * (1 / std::max(1e-6f, look.shade.x * .25f + look.shade.y * .65f + look.shade.z * .10f)));
    watch("first rays", [&] { crew.each(BH, [&](int by) { static thread_local Ask a; for (int bx = 0; bx < BW; bx++) begin(bx, by, a); }); });
    watch("light of the sky", [&] { skylight(); });
    watch("more rays", [&] {
      crew.each(BH, [&](int by) { for (int bx = 0; bx < BW; bx++) needs[(size_t)by * BW + bx] = need(bx, by); });
      if (moves) reachOut();
      if (full) for (auto& n : needs) n.rays = many, n.uneasy = allInt(-1), n.dusk = true;
      crew.each(BH, [&](int by) { static thread_local Ask a; for (int bx = 0; bx < BW; bx++) { const size_t i = (size_t)by * BW + bx; finish(bx, by, needs[i], a); } });
      // Something the first rays missed (a thin wire) may go on in the next block: follow it
      for (int turn = 0; turn < 8; turn++) {
        vector<int> todo;
        for (int by = 0; by < BH; by++) for (int bx = 0; bx < BW; bx++) {
          const size_t i = (size_t)by * BW + bx;
          if (done[i] > 1) continue;
          if ((bx && (odd[i - 1] & 0x8888)) || (bx + 1 < BW && (odd[i + 1] & 0x1111)) || (by && (odd[i - BW] & 0xf000)) || (by + 1 < BH && (odd[i + BW] & 0x000f))) todo.push_back((int)i);
        }
        if (todo.empty()) break;
        crew.each(((int)todo.size() + 15) / 16, [&](int b) {
          static thread_local Ask a;
          for (int e = b * 16; e < std::min((int)todo.size(), b * 16 + 16); e++) { Need& r = needs[todo[e]]; r.rays = std::max(r.rays, few); finish(todo[e] % BW, todo[e] / BW, r, a); }
        });
      }
    });
    for (uint8_t n : done) (n >= many ? blocksMany : n > 1 ? blocksFew : blocksOne)++;
  }
};
