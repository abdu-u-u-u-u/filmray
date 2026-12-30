// The painter: sends rays where they are needed, and turns what they find into paint.
//
//  1. The first picture: one ray for every dot, all at the middle moment of the time the shutter is open. What it hits is painted at once.
//  2. The light of the sky: at half size, how much of the sky each place sees and what the things around it throw back.
//  3. Every block of 4 x 4 dots looks at itself and at its neighbours. Where all is alike, one ray was enough. The others get a few more for every dot, spread over the
//     whole time, and where an outline or a strong pattern moves, so do all the blocks it passes over: so blur is worked out only where there is any.
//  4. Only dots whose few rays disagree, and those that differ much from the dot beside them, get many.
//
//  Nearly all the rays of 3 and 4 find a place that is in the first picture already. So they take its paint from there. Where a pattern makes the paint change from spot to
//  spot they look at the surface again, but not at its light: what a place sees of the sun, of the lamps and in its mirror is the same a hair's breadth away. Only where the
//  first picture shows that it isn't, at the edge of a shadow, does every ray ask for itself.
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

struct Lamp { P3 at, light, aim; float radius = .05f, inner = -2, outer = -2; bool flat = false; };      // light: watts, one for each colour. inner, outer: a spot's cone, as cosines. flat: a panel or a window, not a bulb

struct Painter {
  static constexpr float NOTHING = 1e10f;
  static constexpr int LAMPS = 8;         // of so many lamps it is remembered which places see them. About any more, every ray asks for itself
  int W, H, BW, BH;                       // the picture in dots and in blocks
  Crew& crew; Scene& scene; Sky& sky; Look& look;
  int few = 4, many = 16;                 // rays for a dot where something changes, and where its few rays disagree
  bool bounce = true;                     // light that goes from one surface to the next
  bool full = false;                      // as many rays as possible for every dot, all painted anew: slow, to see what the quick way leaves out
  vector<Lamp> lamps;

  Eye opened, closed, middle;
  float perDot = 1;                       // how wide a dot is at a distance of one metre
  bool moves = false, turns = false, walks = false;

  Color3 lit; Plane cover;                // the solid things with all the light on them, and how much of a dot they cover
  Color3 sky_, placeHalf, facingHalf; Plane open, deepHalf;      // the light of the sky, at half size
  Plane luck;                             // and how far off that light may be, because only few of its rays found something bright
  long dotsMany = 0, dotsFew = 0, dotsOne = 0;

  Painter(int w, int h, Crew& c, Scene& s, Sky& k, Look& l) : W(w), H(h), BW((w + 3) / 4), BH((h + 3) / 4), crew(c), scene(s), sky(k), look(l) {
    lit.size(W, H); cover.size(W, H);
    const int hw = (W + 1) / 2, hh = (H + 1) / 2;
    sky_.size(hw + 4, hh + 4); open.size(hw + 4, hh + 4); luck.size(hw + 4, hh + 4); deepHalf.size(hw + 4, hh + 4); placeHalf.size(hw + 4, hh + 4); facingHalf.size(hw + 4, hh + 4);
    const size_t n = (size_t)BW * BH; first.resize(n); shown.resize(n); brief.resize(n); needs.resize(n); means.resize(n);
  }

  // ---- where rays go

  static constexpr int ORDER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};      // sixteen steps, spread evenly over a block
  static constexpr int MOMENTS = Scene::MOMENTS;
  float shift[64][2];                     // where in a dot each of its rays goes
  F when[64]; int moment[64];             // at which moment, while the shutter is open, and in which part of that time. The dots of a block have different ones, so a moving edge gets soft
  // And at which of sixteen spots of a lamp or of the sun each ray looks: places on a disc. They are chosen so that past any straight edge they see as much of it as they should, the first four and
  // the first eight of them as well as they can. All dots use the same ones, but each begins with another and turns them all another way; so the first rays of a block have looked everywhere too.
  // Four kinds of blocks, in groups of 2 x 2, turn them once more. (tools/spots.py works these numbers out)
  static constexpr float SPOTS[16][2] = {{-.0664f, -.1638f}, {-.0249f, .7284f}, {-.4935f, -.1941f}, {.8662f, -.1758f}, {.3197f, -.2325f}, {-.6803f, .4398f}, {.3600f, .5260f}, {-.2326f, -.9231f},
                                         {-.0812f, .2952f}, {-.7682f, .0595f}, {.0645f, -.5827f}, {.7455f, .5366f}, {.4471f, .1372f}, {-.6711f, -.5181f}, {-.3197f, .6054f}, {.6502f, -.7389f}};
  static constexpr int TURN[16] = {2, 15, 3, 11, 5, 1, 12, 7, 0, 6, 10, 13, 14, 9, 8, 4};
  F lampX[4][64], lampY[4][64];
  static constexpr int WAYS = 8;
  V ways[N][WAYS];                        // 8 ways up for each dot of a block, 128 in all, for the light of the sky; and each block of a group of 4 x 4 has other ones

  void spread() {
    // Sobol's numbers: however many of them are used, they are spread evenly over the dot and over time together. (Where a ray goes and when it goes
    // must have nothing to do with each other, or the edges of moving things get teeth.)
    static const int seeds[3][6] = {{1, 1, 1, 1, 1, 1}, {1, 3, 5, 15, 17, 51}, {1, 1, 7, 11, 13, 61}};
    auto sobol = [&](int s, int d) { int v = 0; for (int k = 0; k < 6; k++) if (s >> k & 1) v ^= seeds[d][k] << (5 - k); return (float)v; };      // 0 to 63
    for (int s = 0; s < 64; s++) {
      shift[s][0] = std::fmod(sobol(s, 0) / 64 + .5f, 1.f) - .5f; shift[s][1] = std::fmod(sobol(s, 1) / 64 + .5f, 1.f) - .5f;
      const float part = std::fmod(sobol(s, 2) / 64 + .5f, 1.f) * MOMENTS; moment[s] = (int)part;      // all dots of a block go in the same part of the time, but not at the same moment
      for (int i = 0; i < N; i++) {
        when[s][i] = s ? (moment[s] + std::fmod(part - moment[s] + (ORDER[i] + .5f) / 16, 1.f)) / MOMENTS : .5f;
        for (int g = 0; g < 4; g++) {
          const float* p = SPOTS[ORDER[i] ^ (s & 15)]; const float a = (TURN[i] / 16.f + g * 11 / 128.f + (s >> 4) / 64.f) * 2 * (float)M_PI;
          lampX[g][s][i] = p[0] * std::cos(a) - p[1] * std::sin(a); lampY[g][s][i] = p[0] * std::sin(a) + p[1] * std::cos(a);
        }
      }
    }
    for (int b = 0; b < N; b++) for (int k = 0; k < WAYS; k++) for (int i = 0; i < N; i++) {      // one ray in every eighth of the sky, higher or lower for every dot; more of them where the light counts more
      const float f = (ORDER[b] + .5f) / 16, g = (ORDER[(b * 5 + 3) % 16] + .5f) / 16;
      const float r = std::sqrt(((ORDER[i] * 5 + k * 3) % 16 + g) / 16), a = (k + (ORDER[(i * 7 + k) % 16] + f) / 16) * 2 * (float)M_PI / WAYS;
      ways[b][k].x[i] = r * std::cos(a); ways[b][k].y[i] = r * std::sin(a); ways[b][k].z[i] = std::sqrt(1 - r * r);
    }
  }

  // Sixteen rays that go together. Mostly they are those of the dots of a block, but they can belong to any dots
  struct Round {
    F x, y, time, lampX, lampY, upX, upY;      // where in the picture (in dots), when, and to which spot of a lamp. up: another such spot, for a look up to the sky
    I lot, on;                                 // lot: another number for every ray of a dot and every dot of a block. on: which of the sixteen there are
    int moment;                                // in which part of the time they go; -1: all at its middle
  };
  static constexpr I NUMBER = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}, COLUMN = {0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3}, ROW = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3};
  Round block(int bx, int by, int s) const {      // ray number s of every dot of a block
    const int u = (s + 5) & 63, g = (bx & 1) + 2 * (by & 1);
    return {toFloat(COLUMN) + (bx * 4 + shift[s][0]), toFloat(ROW) + (by * 4 + shift[s][1]), when[s], lampX[g][s], lampY[g][s], lampX[g][u], lampY[g][u], NUMBER + 16 * s, allInt(-1), s ? moment[s] : -1};
  }
  struct One { uint16_t x, y, s, half; };                    // half: its dot gets only half of the many rays
  Round together(const One* q, int n, int part) const {      // single rays of any dots, all in the same part of the time
    alignas(64) float v[7][N]; alignas(64) int lot[N], on[N];
    for (int i = 0; i < N; i++) {
      const One& o = q[i < n ? i : 0]; const int d = (o.y & 3) * 4 + (o.x & 3), u = (o.s + 5) & 63, g = (o.x >> 2 & 1) + 2 * (o.y >> 2 & 1);
      v[0][i] = o.x + shift[o.s][0]; v[1][i] = o.y + shift[o.s][1]; v[2][i] = when[o.s][d]; v[3][i] = lampX[g][o.s][d]; v[4][i] = lampY[g][o.s][d]; v[5][i] = lampX[g][u][d]; v[6][i] = lampY[g][u][d];
      lot[i] = d + 16 * o.s; on[i] = i < n ? -1 : 0;
    }
    I a, b; memcpy(&a, lot, 64); memcpy(&b, on, 64);
    return {load(v[0]), load(v[1]), load(v[2]), load(v[3]), load(v[4]), load(v[5]), load(v[6]), a, b, part};
  }

  void aim(const Eye& a, const Eye& b, float view) {
    opened = a; closed = b; perDot = 2 * view / H;
    const P3 back = unit(a.back + b.back), right = a.right + b.right, side = unit(right - back * dot(right, back));
    middle = {side, cross(back, side), back, (a.at + b.at) * .5f};
    turns = std::max({std::fabs(dot(a.right, b.up)), std::fabs(dot(a.right, b.back)), std::fabs(dot(a.up, b.back))}) > .6f * perDot;
    walks = length(b.at - a.at) > 1e-7f * (1 + length(a.at));
  }
  V wayOf(const Eye& a, const Eye& b, F x, F y, F time) const {
    x = (x + (.5f - W * .5f)) * perDot; y = ((H * .5f - .5f) - y) * perDot;
    auto axis = [&](P3 p, P3 q) { return V(p) + V(q - p) * time; };
    return unit(axis(a.right, b.right) * x + axis(a.up, b.up) * y - axis(a.back, b.back));
  }

  struct Ask {      // what Embree wants to know with every question
    RTCIntersectArguments near_, far_; RTCOccludedArguments dark;
    bool tell = false; V offered, arrived;      // tell: also add up what the sun and the lamps would give if nothing were in the way (offered), and what of it arrives
    void clear() { offered = arrived = V(0.f); }
    Ask() { rtcInitIntersectArguments(&near_); near_.flags = RTC_RAY_QUERY_FLAG_COHERENT; rtcInitIntersectArguments(&far_); rtcInitOccludedArguments(&dark); }
  };
  struct Shot { alignas(64) RTCRayHit16 r; V way, from; F time, far, deep; I hit; };

  void shoot(Shot& q, const Round& o, Ask& a) const {
    q.time = o.time;
    q.way = wayOf(opened, closed, o.x, o.y, q.time);
    q.from = V(opened.at) + V(closed.at - opened.at) * q.time;
    Scene::aim(q.r.ray, q.from, q.way, all(NOTHING), q.time, CAMERA, o.lot);
    q.hit = scene.find(q.r, o.on, &a.near_, o.moment);
    q.far = load(q.r.ray.tfar);
    q.deep = pick(q.hit, -q.far * dot(q.way, V(opened.back) + V(closed.back - opened.back) * q.time), all(NOTHING));
  }

  // ---- what the first picture knows

  struct Known {                       // what the first ray of every dot of a block has found, and how it was painted
    V plain, sunny, back;              // its colour without the sun, the same with it, and how much of the sky's light it gives back
    F covers, sun, deep;               // how much of what is behind it hides, all layers together; how much of the sun it sees; how far in front of the eye it is
    I hit, facesSun, thing, bends;
    V inside, flat;                    // the place and the triangle's facing as the thing itself sees them
    F one, slant;                      // how wide a dot is there; how much it faces the eye
    V lift;                            // from the place to where its rays of light start
    V mirrored; I polished, free;      // what it shows as a mirror, if it is one; free: that is only sky
    V color(const V& sky) const { return mix(plain, sunny, sun) + back * sky; }
  };
  struct Paint : Known {               // the same for any sixteen rays, with some more that only the painter itself needs
    F solid, strays, glint;            // how much the first layer alone hides; how far it moves over the picture while the shutter is open (squared); how bright its mirror is
    F lamp[LAMPS]; V light[LAMPS];     // how much it sees of each lamp (-1 where nobody has asked), and what that lamp would add if nothing were in the way
  };
  // A mirror has to wait until the rest of the first picture is there, because it may show it. from, to: where its rays start and go; share: how much of what it shows comes back to the eye;
  // rest: how much of that is left after haze, and if things shine through
  struct Glass { V from, to, share; F rough, far, rest, time; I on; V offered, arrived; };
  vector<vector<Glass>> glasses;       // for each row of blocks those of its blocks that have any
  vector<Known> first; int remembered = 0;                    // remembered: how many lamps
  vector<F> lampSeen, lampWorth;       // for each of them how much every dot sees of it, and how much of a difference that makes to the eye
  vector<V> lampLight;                 // and what it would add if nothing were in the way
  vector<V> shown;                     // the first picture itself, with all the light on it
  bool complete = false, skyThere = false, settled = false;      // are all its dots there? And the light of the sky? And is it known where its shadows end?

  // the little that neighbours need to know of it: how bright it is, how bright it would be if no light were in its shadow, and its tint then: red, green and blue of the same brightness differ in that
  struct Brief { F shown, full, tint, sun, sunWorth, glint; I hit, facesSun; float strays; bool free; };
  // (as the root of the light, because that is about how the eye judges: a step in the dark counts as much as a larger one in the light)
  static F seen(V c) { return root(larger(bright(c), 0.f)); }
  static F tintOf(V c) { return (c.x * .9f - c.y * .3f - c.z * .6f) / (2.f * seen(c) + .04f); }
  static constexpr float SHARP = .35f, STRONG = .17f, SLIGHT = .028f;
  vector<Brief> brief;

  // What a block needs. uneasy, busy: here the paint itself changes a lot, or a little. ask: what every ray has to ask for itself, because its answer changes from dot to dot
  static constexpr uint32_t SUN = 1, LAMP = 2, MIRROR_ = 1u << 30;      // LAMP << 3 is lamp number 3
  struct Need { int rays = 0; bool uneasy = false, busy = false, dusk = false, free = false; uint32_t ask = 0; float strays = 0; };      // dusk: a shadow that is easy to see ends here, so all dots get many rays. free: its mirrors show nothing but sky
  vector<Need> needs;

  // Is a place in the first picture? Then x and y say which dot shows it. place: where it was at the middle moment; inside, flat: as in Known. exact: it isn't only the same place, the surface
  // faces the same way too, so that even the paint can be taken from there
  I recall(I on, const V& place, const I& thing, const V& inside, const V& flat, I& x, I& y, I& exact) const {
    const V d = place - V(middle.at); const F z = -dot(d, V(middle.back)), k = 1.f / (larger(z, 1e-6f) * perDot);
    const F px = dot(d, V(middle.right)) * k + (W * .5f - .5f), py = (H * .5f - .5f) - dot(d, V(middle.up)) * k;
    on &= (z > 0.f) & (px > -.5f) & (px < W - .5f) & (py > -.5f) & (py < H - .5f);
    exact = x = y = I{};
    if (!any(on)) return on;
    const F nx = floorOf(px + .5f), ny = floorOf(py + .5f);
    alignas(64) int yes[N], th[N], X[2][N], Y[2][N], found[N] = {}, same[N] = {}, atX[N] = {}, atY[N] = {}; alignas(64) float in[3][N], f[3][N];
    auto put = [](int* to, const I& v) { memcpy(to, &v, 64); };
    put(yes, on); put(th, thing); put(X[0], toInt(nx)); put(Y[0], toInt(ny)); put(X[1], toInt(nx) + pick(px > nx, allInt(1), allInt(-1))); put(Y[1], toInt(ny) + pick(py > ny, allInt(1), allInt(-1)));
    store(in[0], inside.x); store(in[1], inside.y); store(in[2], inside.z); store(f[0], flat.x); store(f[1], flat.y); store(f[2], flat.z);
    for (int i = 0; i < N; i++) if (yes[i]) for (int c = 0; c < 4 && !same[i]; c++) {      // the nearest dot, or one of the three others around the place
      const int u = X[c & 1][i], v = Y[c >> 1][i];
      if (u < 0 || v < 0 || u >= W || v >= H) continue;
      const Known& m = first[(size_t)(v >> 2) * BW + (u >> 2)]; const int l = (v & 3) * 4 + (u & 3);
      if (!m.hit[l] || m.thing[l] != th[i]) continue;
      const P3 e{in[0][i] - m.inside.x[l], in[1][i] - m.inside.y[l], in[2][i] - m.inside.z[l]}, n{m.flat.x[l], m.flat.y[l], m.flat.z[l]};
      const float one = m.one[l], slant = m.slant[l], off_ = std::fabs(dot(e, n)), turned = std::fabs(n.x * f[0][i] + n.y * f[1][i] + n.z * f[2][i]);
      if (dot(e, e) * slant * slant > one * one * 2.6f || off_ > one + 1e-6f || turned < .5f) continue;
      same[i] = off_ < one * .4f + 1e-6f && turned > .97f ? -1 : 0;
      if (same[i] || !found[i]) atX[i] = u, atY[i] = v;
      found[i] = -1;
    }
    memcpy(&x, atX, 64); memcpy(&y, atY, 64); memcpy(&exact, same, 64); I r; memcpy(&r, found, 64); return r;
  }
  // The light on sixteen places, as far as it is known: how much they see of the sun and of each lamp (-1: not known), and what they show as mirrors (polished: that is known; free: nothing but sky,
  // whichever way they face)
  struct Light { F sun = all(-1), lamp[LAMPS]; V mirrored; I polished{}, free{}; Light() { for (F& l : lamp) l = all(-1); } };
  void remember(I on, const I& x, const I& y, bool edges, Light& l) const {      // edges: at the edge of a shadow every ray has to see for itself
    for (int i = 0; i < N; i++) {
      if (!on[i]) continue;
      const size_t b = (size_t)(y[i] >> 2) * BW + (x[i] >> 2); const int d = (y[i] & 3) * 4 + (x[i] & 3); const Known& k = first[b]; const uint32_t ask = edges ? needs[b].ask : 0;
      if (k.facesSun[d] && !(ask & SUN)) l.sun[i] = k.sun[d];
      for (int j = 0; j < remembered; j++) if (!(ask & LAMP << j)) l.lamp[j][i] = lampSeen[b * remembered + j][d];
      if (k.polished[d] && !(ask & MIRROR_)) { l.polished[i] = -1; l.mirrored.x[i] = k.mirrored.x[d]; l.mirrored.y[i] = k.mirrored.y[d]; l.mirrored.z[i] = k.mirrored.z[d]; }
      else if (k.polished[d] && needs[b].free) l.free[i] = -1;
    }
  }

  // ---- light

  // A step away from a surface, so that a ray doesn't hit the surface it starts from
  static F off(const V& P, F far) { return far * 3e-5f + (size(P.x) + size(P.y) + size(P.z)) * 1.5e-6f; }

  // How much of the sun is seen from there, if it isn't known yet: every ray asks for another spot on the sun, which makes the shadow's edge soft
  F sunSeen(const V& from, I on, const Round& o, Ask& a, const Light* known = nullptr) const {
    F r = all(0);
    if (known) { const I have = on & (known->sun >= 0.f); r = pick(have, known->sun, r); on &= ~have; }
    if (!any(on)) return r;
    alignas(64) RTCRay16 q;
    Scene::aim(q, from, unit(V(sky.toSun) + V(sunX) * (o.lampX * sky.sunWide) + V(sunY) * (o.lampY * sky.sunWide)), all(NOTHING), o.time, LIGHT, NUMBER);
    return pick(on, scene.through(q, on, &a.dark), r);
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

  // All lamps on sixteen places. matt: the colour that scatters light; with glints if polished is given. known: what they see of the lamps already. keep: to write that down. apart: to
  // write down what the lamps would give in full, instead of adding it up
  V lamplight(I on, const V& P, const V& from, const V& n, const V& matt, const Round& o, Ask& a, float least, const Light* known, F* keep, V* apart, const Spot* polished = nullptr, const V* way = nullptr, F eye = F{}) const {
    V sum(0.f);
    for (int j = 0; j < (int)lamps.size(); j++) {
      const Lamp& l = lamps[j]; const bool noted = j < LAMPS;
      if (keep && noted) keep[j] = all(-1);
      if (apart && noted) apart[j] = V(0.f);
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
      F through = known && noted ? known->lamp[j] : all(-1); const I ask = on_ & (through < 0.f);
      if (any(ask)) {
        alignas(64) RTCRay16 r;
        const P3 a1 = unit(cross(l.aim, std::fabs(l.aim.z) < .9f ? P3{0, 0, 1} : P3{1, 0, 0})), a2 = cross(l.aim, a1);
        const V side = l.flat ? V(a1) : unit(cross(to, V(P3{.31f, .22f, .92f}))), up = l.flat ? V(a2) : cross(side, to);
        const V there = V(l.at) + side * (o.lampX * l.radius) + up * (o.lampY * l.radius) - from; const F d = root(dot(there, there));
        Scene::aim(r, from, there * (1.f / d), d * .999f, o.time, LIGHT, NUMBER);
        through = pick(ask, scene.through(r, ask, &a.dark), through);
      }
      if (keep && noted) keep[j] = pick(on_, through, all(-1));
      const bool tell = a.tell && !(apart && noted);
      if (!(apart && noted) && !tell && !any(on_ & (through > 0.f))) continue;
      V c = matt * part;
      if (polished) { V tint; const F g = shine(facing, eye, n, *way, to, polished->rough, polished->color, polished->metal, tint); c += tint * (g * (1 / (4 * (float)M_PI)) / d2); }
      c = pick(on_, c * V(l.light), V(0.f));
      if (apart && noted) apart[j] = c; else sum += c * larger(through, 0.f);
      if (tell) a.offered += c, a.arrived += c * larger(through, 0.f);
    }
    return sum;
  }

  // The plain colour of places that a mirror finds, or the light of the sky: no paint, no further mirrors
  V simply(const RTCRayHit16& r, I on, const V& start, const V& way, F wide, float soft, const Round& o, Ask& a) const {
    const F far = load(r.ray.tfar); const V P = start + way * pick(on, far, all(0));
    Spot q; scene.look(r, on, P, way, o.time, wide, soft, false, q);
    const V from = q.lifted + q.flat * off(P, far);
    const F facing = dot(q.normal, V(sky.toSun));
    Light known; V c = q.glow; I up = on;      // if the place is in the first picture, it is known what it sees of the sun and of the lamps
    if (complete) {
      I x, y, exact; const V place = (q.opened + q.closed) * .5f, d = place - V(middle.at); const I in = recall(on, place, q.thing, q.inside, q.insideFlat, x, y, exact);
      if (any(in) && !full) remember(in, x, y, settled, known);
      if (const I front = in & (dot(q.flat, d) < 0.f); skyThere && skyShines && any(front)) {      // and how much light it gets from the sky, if it is the side that the picture shows
        V light; F clear; skyAt(x, y, larger(-dot(d, V(middle.back)), 1e-6f), light, clear);
        c += pick(front, q.color * light * clamp(1.f - (1.f - clear) * look.corners), V(0.f)); up &= ~front;
      }
    }
    if (skyShines && any(up)) {      // else: is it under the open sky? One look up from there, roughly the way it faces, has to do
      const V side = unit(cross(q.normal, V(P3{.31f, .22f, .92f}))), over = cross(side, q.normal);
      alignas(64) RTCRay16 r2; Scene::aim(r2, from, unit(q.normal + side * (o.upX * .8f) + over * (o.upY * .8f)), all(NOTHING), o.time, LIGHT, NUMBER);
      const V full_ = pick(up, q.color * sky.falling(q.normal), V(0.f)); const F open_ = scene.through(r2, up, &a.dark) * .85f + .08f;
      c += full_ * open_; if (a.tell) a.offered += full_, a.arrived += full_ * open_;
    }
    if (sunOn) {
      const V full_ = pick(on & (facing > 0.f), q.color * V(sunMatt) * falls(facing), V(0.f)); const F seen_ = sunSeen(from, on & (facing > 0.f), o, a, &known);
      c += full_ * seen_; if (a.tell) a.offered += full_, a.arrived += full_ * seen_;
    }
    if (!lamps.empty()) c += lamplight(on, P, from, q.normal, q.color, o, a, .004f + .03f * usual, &known, nullptr, nullptr);
    return pick(on, c, V(0.f));
  }
  bool sunOn = false, skyShines = false; P3 sunMatt;      // what the sun makes of a white surface that faces it
  float usual = 0;                     // how much light there is from the sky and the sun, roughly

  // ---- paint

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

  // What a mirror shows, as much of it as comes back to the eye. It is noted in k
  V reflect(const Glass& g, const Round& o, Ask& a, Paint& k, const Light* known) const {
    const I ask = known ? g.on & ~known->polished : g.on, trace = known ? ask & ~known->free : ask;
    if (known) k.mirrored = known->mirrored;
    const V offered = a.offered, arrived = a.arrived; a.clear();
    if (any(ask)) {
      alignas(64) RTCRayHit16 r; I there{};
      if (any(trace)) { Scene::aim(r.ray, g.from, g.to, all(NOTHING), g.time, MIRROR, o.lot); there = scene.find(r, trace, &a.far_); }
      float soft = 0; { F v = pick(ask, g.rough, all(0)); for (int i = 0; i < N; i++) soft = std::max(soft, v[i]); }
      V c = sky.see(g.to, soft); if (soft < .3f) c = sky.withClouds(g.to, c, clock);
      if (any(there)) c = pick(there, simply(r, there, g.from, g.to, (load(r.ray.tfar) + g.far) * perDot * (1.f + g.rough * 40.f), 1.f, o, a), c);
      k.mirrored = pick(ask, c, k.mirrored); k.free = ask & ~there;
    }
    V c = k.mirrored * g.share;
    const F less = smaller(1.4f / larger(most(c), 1e-6f), 1.f); c = pick(g.on, c * less, V(0.f));      // no brighter than white: or one ray more or less would show, as dancing dots
    k.glint = seen(c);
    if (a.tell) { const V part = pick(g.on, g.share * less, V(0.f)); a.offered = offered + a.offered * part; a.arrived = arrived + a.arrived * part; }
    return c;
  }

  // known: the light on these places, as far as it is known. later: for the first picture. If there is a mirror, it is only noted there what to do, and the lamps are kept apart
  void paint(const Shot& q, I on, const Round& o, Ask& a, Paint& k, V& from, V& facing_, const Light* known, Glass* later = nullptr) const {
    const F dot_ = q.far * perDot;
    const V P = q.from + q.way * pick(on, q.far, all(0));
    Spot t; scene.look(q.r, on, P, q.way, q.time, dot_, .8f, o.moment >= 0, t);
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
    if (!lamps.empty()) plain += lamplight(on, P, start, t.normal, matt, o, a, .0008f + .010f * usual, known, k.lamp, later ? k.light : nullptr, &t, &q.way, eye);

    // dull surfaces throw back the light of the whole sky, polished ones a picture of what is there
    const F dull = smooth(t.rough, .2f, .5f);
    k.back = matt + polish * dull;
    k.polished = on & (dull < 1.f) & (most(polish) > .015f); k.mirrored = V(0.f); k.glint = all(0); k.free = I{};
    if (any(k.polished)) {
      const F rough2 = t.rough * t.rough;
      V to = q.way + t.normal * (dot(q.way, t.normal) * -2.f); to = unit(mix(to, t.normal, rough2 * .5f));
      const F low = dot(to, t.flat); to = unit(to + t.flat * larger(.02f - low, 0.f));
      const Glass g{start, to, polish * (1.f - dull), t.rough, q.far, all(1), q.time, k.polished};
      if (later) *later = g; else plain += reflect(g, o, a, k, known);
    } else if (later) later->rest = all(1);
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
      a.offered = a.offered * (1.f - h); a.arrived = a.arrived * (1.f - h);
      if (later) { later->rest *= 1.f - h; for (int j = 0; j < remembered; j++) k.light[j] = k.light[j] * (1.f - h); }
    }
    const V none(0.f);
    k.plain = pick(on, k.plain, none); k.sunny = pick(on, k.sunny, none); k.back = pick(on, k.back, none);
    from = start; facing_ = t.normal;
  }
  float clock = 0, exposure = 1;

  // The whole of what a ray finds: its paint, whether the sun is seen from there, and if things shine through, what is behind them, layer by layer
  void paintAll(const Shot& q, I on, const Round& o, Ask& a, Paint& k, V& from, V& facing, const Light* known, Glass* later = nullptr) const {
    paint(q, on, o, a, k, from, facing, known, later);
    k.sun = sunSeen(from, k.facesSun, o, a, known);
    if (!scene.anySeeThrough) return;
    I more = on & (k.solid < .995f);
    if (!any(more)) return;
    const F part = pick(more, k.solid, all(1));
    k.plain = k.plain * part; k.sunny = k.sunny * part; k.back = k.back * part; k.covers = k.covers * part;
    a.offered = a.offered * part; a.arrived = a.arrived * part; const bool tell = a.tell; a.tell = false;      // (what is behind glass isn't added up)
    if (later) { later->rest *= part; for (int j = 0; j < remembered; j++) k.light[j] = k.light[j] * part; }
    F left = 1.f - part; Shot b = q; Paint p; V f, n;
    for (int layer = 0; layer < 8 && any(more); layer++) {
      const F before = b.far; b.from = q.from + q.way * pick(more, b.far, all(0)) + q.way * off(q.from, b.far) * 4.f;
      Scene::aim(b.r.ray, b.from, q.way, all(NOTHING), q.time, CAMERA, o.lot);
      b.hit = scene.find(b.r, more, &a.near_, o.moment);
      more &= b.hit;
      if (!any(more)) break;
      const F way = load(b.r.ray.tfar);      // from the eye, not from the last layer
      b.from = q.from; b.far = pick(more, before + way + off(q.from, before) * 4.f, before); b.deep = q.deep;
      paint(b, more, o, a, p, f, n, nullptr);
      const F mine = pick(more, left * p.solid, all(0)); const V c = mix(p.plain, p.sunny, sunSeen(f, p.facesSun, o, a)) * mine;
      k.plain += c; k.sunny += c; k.back += p.back * mine; k.covers += mine;
      left = pick(more, left * (1.f - p.solid), left); more &= (p.solid < .995f) & (left > .01f);
    }
    a.tell = tell;
  }

  // ---- the light of the sky, at half size

  // A patch is 4 x 4 dots of that. First every second one in every second row is worked out, then those in the middle between four of them, then the rest: and where the four around a patch
  // agree, on the same flat surface, it is just their mean. (Dot by dot, because the dots of a patch look different ways, and even() below counts on that)
  struct Patch { P3 at, way; float light = 0, open = 0, one = 0, luck = 0; bool flat = false; };
  vector<Patch> patches;
  void skylight() {
    const int w = (W + 1) / 2, h = (H + 1) / 2, PW = (w + 3) / 4, PH = (h + 3) / 4; patches.assign((size_t)PW * PH, Patch());
    auto four = [&](const Plane& p, int px, int py) { F r{}; for (int j = 0; j < 4; j++) memcpy((float*)&r + j * 4, p.row(std::min(py * 4 + j, h - 1)) + px * 4, 16); return r; };
    auto back = [&](Plane& p, int px, int py, const F& v) { for (int j = 0; j < 4 && py * 4 + j < h; j++) memcpy(p.row(py * 4 + j) + px * 4, (const float*)&v + j * 4, 16); };
    auto three = [&](const Color3& c, int px, int py) { return V(four(c.p[0], px, py), four(c.p[1], px, py), four(c.p[2], px, py)); };
    auto mean = [](const F& v) { float s = 0; for (int i = 0; i < N; i++) s += v[i]; return s / N; };
    auto write = [&](int px, int py, const V& light, const F& clear, float chance) {
      back(luck, px, py, all(chance)); patches[(size_t)py * PW + px].luck = chance;
      for (int c = 0; c < 3; c++) back(sky_.p[c], px, py, c == 0 ? light.x : c == 1 ? light.y : light.z);
      back(open, px, py, clear); Patch& q = patches[(size_t)py * PW + px]; q.light = std::sqrt(std::max(0.f, mean(bright(light)))); q.open = mean(clear);
    };
    auto work = [&](int px, int py, Ask& a) {
      const F z = four(deepHalf, px, py); const I on = z < NOTHING * .5f;
      V sum(0.f); F near_ = all(0), squares = all(0); float chance = 0;
      if (any(on)) {
        const V n = three(facingHalf, px, py), P = three(placeHalf, px, py);
        const F side = pick(n.z < 0.f, all(-1), all(1)), i = -1.f / (side + n.z), j = n.x * n.y * i, reach = 1.f / (z * (perDot * 70 * H / 1920));
        const V tx(1.f + side * n.x * n.x * i, side * j, -side * n.x), ty(j, side + n.y * n.y * i, -n.y);
        for (int k = 0; k < WAYS; k++) {
          const V& u = ways[(py & 3) * 4 + (px & 3)][k], to = tx * u.x + ty * u.y + n * u.z;
          Round o = block(0, 0, k); o.time = all(.5f); o.moment = -1;
          alignas(64) RTCRayHit16 r; Scene::aim(r.ray, P, to, all(NOTHING), o.time, LIGHT, o.lot);
          const I hit = scene.find(r, on, &a.far_); const F far = load(r.ray.tfar);
          V c = pick(hit, V(0.f), sky.see(to, .3f));
          if (any(hit)) { near_ += pick(hit, clamp(1.f - far * reach), all(0)); if (bounce) c += simply(r, hit, P, to, far * .35f, 0, o, a); }
          sum += c; { const F b = bright(c); squares += b * b; }
        }
        sum = sum * (1.f / WAYS); near_ *= 1.f / WAYS;
        // All its rays together: if only a handful of them brings nearly all the light, as when a small thing nearby is very bright, it is luck how many do. (Else it isn't: they are spread evenly)
        const float middling = mean(bright(sum)); chance = std::sqrt(std::max(0.f, mean(squares) / WAYS - middling * middling) / (N * WAYS));
        const float k = std::max(0.f, std::min(1.f, (chance / (middling + 1e-9f) - .30f) / .12f)); chance *= k * k * (3 - 2 * k);
      }
      write(px, py, sum, 1.f - near_, chance);
    };
    crew.each(PH, [&](int py) {
      for (int px = 0; px < PW; px++) {
        Patch& q = patches[(size_t)py * PW + px]; const F z = four(deepHalf, px, py);
        if (any(z > NOTHING * .5f)) continue;
        const V n = three(facingHalf, px, py), P = three(placeHalf, px, py); q.at = {mean(P.x), mean(P.y), mean(P.z)}; q.way = unit({mean(n.x), mean(n.y), mean(n.z)}); q.one = z[5] * perDot * 2;
        q.flat = !any((dot(n, V(q.way)) < .97f) | (size(dot(P - V(q.at), V(q.way))) > q.one));
      }
    });
    static const int around[2][4][2] = {{{-1, -1}, {1, -1}, {-1, 1}, {1, 1}}, {{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};
    for (int round_ = 0; round_ < 3; round_++) crew.each(PH, [&](int py) {
      static thread_local Ask a;
      for (int px = 0; px < PW; px++) {
        const int odd_ = (px & 1) + (py & 1);
        if (odd_ != (round_ == 0 ? 0 : 3 - round_)) continue;      // both even, both odd, one of each
        const Patch& q = patches[(size_t)py * PW + px]; const auto& to = around[round_ - (round_ > 0)]; bool alike = round_ > 0 && !full && q.flat; const Patch* o[4];
        for (int k = 0; k < 4 && alike; k++) {
          const int x = px + to[k][0], y = py + to[k][1]; alike = x >= 0 && y >= 0 && x < PW && y < PH;
          if (!alike) break;
          o[k] = &patches[(size_t)y * PW + x]; alike = o[k]->flat && dot(q.way, o[k]->way) > .97f && std::fabs(dot(o[k]->at - q.at, q.way)) < q.one * 2;
        }
        if (alike) {
          float low = 1e9f, high = 0, closed_ = 1, clear = 0; for (auto* e : o) low = std::min(low, e->light), high = std::max(high, e->light), closed_ = std::min(closed_, e->open), clear = std::max(clear, e->open);
          alike = high - low < high * .06f + .004f && clear - closed_ < .06f;
        }
        if (!alike) { work(px, py, a); continue; }
        V light(0.f); F clear = all(0); float chance = 0; for (auto* e : o) chance += e->luck * .25f;
        for (auto& d : to) { light += three(sky_, px + d[0], py + d[1]); clear += four(open, px + d[0], py + d[1]); }
        write(px, py, light * .25f, clear * .25f, chance);
      }
    });
    even(w, h);
  }
  // Every dot of a block has looked other ways. The mean of any four neighbours in a row, twice, has looked all 128 ways, so nothing of the pattern is
  // left. Only places on the same surface count
  void even(int w, int h) {
    static Plane o[5];
    Plane* p[5] = {&sky_.p[0], &sky_.p[1], &sky_.p[2], &open, &luck};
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
    // The same once more with whole blocks, 4 in a row, which makes 2,048 ways. Only blocks that are nearly as bright count, so that small shadows stay sharp; but if it may be luck that they
    // aren't, they do count. And where there is luck, a last time over a wider place, or it would stay blotchy
    std::atomic<bool> lucky{false}; crew.each((h + 7) / 8, [&](int b) { for (int y = b * 8; y < std::min(h, b * 8 + 8); y++) { const float* l = luck.row(y); for (int x = 0; x < w; x += 4) if (l[x] > 0) lucky = true; } });
    for (int turn = 0; turn < (lucky ? 4 : 2); turn++) {
      const bool wide = turn > 1; const int step = wide ? 12 : 4; const float same = wide ? 0 : .30f, reach = perDot * (wide ? 36 : 12);
      crew.each((h + 7) / 8, [&](int b) {
        for (int y = b * 8; y < std::min(h, b * 8 + 8); y++) for (int x = 0; x < w; x += 16) {
          const F z = load(deepHalf.row(y) + x), chance = load(luck.row(y) + x); const V P = placeHalf.at(x, y), n = facingHalf.at(x, y); const F near_ = 1.f / (z * reach + 1e-9f);
          const F mine = bright(sky_.at(x, y)); F sum[5] = {}, whole = all(1e-6f), beside_ = all(1e-6f);
          for (int k = -2; k <= 2; k++) {
            int X = x, Y = y; if (turn & 1) Y = std::max(0, std::min(h - 1, y + step * k)); else X = x + step * k;
            auto at = [&](const Plane& q) {
              if (X >= 0 && X + 16 <= q.line) return load(q.row(Y) + X);
              F r{}; for (int i = 0; i < N; i++) r[i] = q.row(Y)[std::max(0, std::min(w - 1, X + i))]; return r;
            };
            const V d(at(placeHalf.p[0]) - P.x, at(placeHalf.p[1]) - P.y, at(placeHalf.p[2]) - P.z), c(at(sky_.p[0]), at(sky_.p[1]), at(sky_.p[2])), m(at(facingHalf.p[0]), at(facingHalf.p[1]), at(facingHalf.p[2]));
            const F close = 1.f / (mine * same + (chance + at(luck)) * 3.f + 1e-5f);
            const F there = pick((at(deepHalf) < NOTHING * .5f) & (size(dot(d, n)) * near_ < 1.f) & (dot(m, n) > .9f), all(k == 2 || k == -2 ? .5f : 1.f), all(0)), weight = there * clamp((1.f - size(bright(c) - mine) * close) * 3.f);
            beside_ += there; sum[4] += at(luck) * there;      // whoever stands beside a lucky block may have been unlucky
            whole += weight; sum[0] += c.x * weight; sum[1] += c.y * weight; sum[2] += c.z * weight; sum[3] += at(open) * weight;
          }
          for (int c = 0; c < 4; c++) store(o[c].row(y) + x, sum[c] / whole);
          store(o[4].row(y) + x, sum[4] / beside_);
        }
      });
      for (int c = 0; c < 5; c++) std::swap(o[c].d, p[c]->d);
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
  V inLight(const V& lit_, const V& back, I x, I y, const F& z, F* dims = nullptr) const {      // dims: how much of the sun's and the lamps' light is left there
    V light; F clear; skyAt(x, y, z, light, clear);
    if (look.shadeAmount > 0) light = mix(light, shade * bright(light), look.shadeAmount);
    const F dark = clamp(1.f - (1.f - clear) * look.corners);
    const F left = mix(all(1), dark, .55f); if (dims) *dims = left;
    return lit_ * left + back * light * dark;
  }
  V shade;

  // ---- the first picture

  void begin(int bx, int by, Ask& a) {
    const size_t id = (size_t)by * BW + bx;
    Known& k = first[id]; Brief& b = brief[id];
    Shot q; shoot(q, block(bx, by, 0), a);
    k.hit = k.facesSun = k.polished = I{}; k.deep = all(NOTHING); b = Brief(); b.free = true;
    V from(0.f), facing(0.f);
    if (any(q.hit)) {
      Paint p; Glass g; paintAll(q, q.hit, block(bx, by, 0), a, p, from, facing, nullptr, &g);
      p.deep = pick(q.hit, p.deep, all(NOTHING)); k = p;
      if (any(p.polished)) glasses[by].push_back(g);
      for (int j = 0; j < remembered; j++) lampSeen[id * remembered + j] = p.lamp[j], lampLight[id * remembered + j] = p.light[j];
      if (moves) { const F v = pick(k.hit, p.strays, all(0)); for (int i = 0; i < N; i++) b.strays = std::max(b.strays, v[i]); }
    }
    for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) {      // one dot in four, for the light of the sky
      const int l = j * 8 + i * 2, x = bx * 2 + i, y = by * 2 + j;
      if (y >= (H + 1) / 2) continue;
      deepHalf.row(y)[x] = k.deep[l];
      const float v[6] = {from.x[l], from.y[l], from.z[l], facing.x[l], facing.y[l], facing.z[l]};
      for (int c = 0; c < 3; c++) placeHalf.p[c].row(y)[x] = v[c], facingHalf.p[c].row(y)[x] = v[3 + c];
    }
  }

  // Where the edge of a shadow is soft and wide, how much a place sees of a lamp hardly changes from dot to dot. But each dot has looked at only one spot of the lamp, so there it is yes for some
  // and no for others. How to tell that from the edge of a sharp shadow? Every second block has looked at the same sixteen spots. If both got nearly the same answers, it is the spot that decides
  // and not the place. Then the mean of all blocks around is what every dot there sees, and no further ray needs to ask.
  struct Tile { P3 at, way; int thing = -1; float one = 0; };      // a block that shows one piece of one thing: its middle, the way it faces, and how wide a dot is there
  vector<Tile> tiles; vector<float> tileSeen, tileMean; vector<uint8_t> steady;
  bool beside_(const Tile& a, const Tile& b) const { return a.thing >= 0 && a.thing == b.thing && dot(a.way, b.way) > .85f && std::fabs(dot(b.at - a.at, a.way)) < a.one * 5; }
  void soften() {
    tiles.resize(first.size()); tileSeen.resize(first.size()); tileMean.resize(first.size()); steady.resize(first.size());
    blocks([&](int, int, size_t id, Ask&) {
      const Known& k = first[id]; Tile& t = tiles[id]; t = Tile();
      if (any(~k.hit) || any(k.thing != k.thing[0])) return;
      P3 at, way; const P3 one{k.flat.x[5], k.flat.y[5], k.flat.z[5]};
      for (int i = 0; i < N; i++) { const P3 f{k.flat.x[i], k.flat.y[i], k.flat.z[i]}; at = at + P3{k.inside.x[i], k.inside.y[i], k.inside.z[i]} * (1.f / N); way = way + f * (dot(f, one) < 0 ? -1.f : 1.f); }
      way = unit(way);
      if (any(size(dot(k.inside - V(at), V(way))) > k.one * 5.f)) return;      // it isn't one piece
      t = {at, way, k.thing[0], k.one[5]};
    });
    for (int light = -1; light < remembered; light++) {      // -1: the sun
      if (light < 0 && !sunOn) continue;
      auto seenBy = [&](size_t id) { return light < 0 ? pick(first[id].facesSun, first[id].sun, all(-1)) : lampSeen[id * remembered + light]; };
      blocks([&](int bx, int by, size_t id, Ask&) {
        auto mean_ = [](const F& v) { float s = 0; int n = 0; for (int i = 0; i < N; i++) if (v[i] >= 0) s += v[i], n++; return n ? s / n : 0; };
        const F m = seenBy(id); steady[id] = 0; tileSeen[id] = -1;
        if (tiles[id].thing < 0) return;
        float sum = 0; int asked = 0, alike = 0; for (int i = 0; i < N; i++) if (m[i] >= 0) sum += m[i], asked++;
        if (asked < 12) return;      // it hardly faces the lamp
        tileSeen[id] = sum / asked;
        const int step[4] = {bx > 1 ? -2 : 0, bx + 2 < BW ? 2 : 0, by > 1 ? -2 * BW : 0, by + 2 < BH ? 2 * BW : 0};
        for (int s : step) {
          if (!s || !beside_(tiles[id], tiles[id + s])) continue;
          const F q = seenBy(id + s); int apart = 0; const I other = (m >= 0.f) & (q >= 0.f) & (size(m - q) > .15f); for (int i = 0; i < N; i++) apart -= other[i];
          // if place and not spot decided, they would differ in 32 p (1 - p) of 16 dots. (So a thin sharp shadow, which darkens only few dots, isn't taken for a soft one)
          const float p = (tileSeen[id] + mean_(q)) * .5f;
          if (apart > 16 * p * (1 - p) + .6f) return;
          alike++;
        }
        steady[id] = alike > 1;
      });
      blocks([&](int bx, int by, size_t id, Ask&) {      // the mean of 3 x 3 blocks, the nearer ones counting more, so that all four kinds of blocks count the same
        if (!steady[id]) return;
        float sum = 0, whole = 0;
        for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
          if (bx + i < 0 || bx + i >= BW || by + j < 0 || by + j >= BH) continue;
          const size_t o = id + j * BW + i; const float w = (i ? 1.f : 2.f) * (j ? 1.f : 2.f);
          if (steady[o] && beside_(tiles[id], tiles[o])) sum += tileSeen[o] * w, whole += w;
        }
        tileMean[id] = sum / whole;
      });
      blocks([&](int bx, int by, size_t id, Ask&) {      // and for each dot what lies between the means of the blocks around it
        if (!steady[id]) return;
        auto at = [&](int i, int j) { const bool in = bx + i >= 0 && bx + i < BW && by + j >= 0 && by + j < BH; const size_t o = in ? id + j * BW + i : id; return steady[o] && beside_(tiles[id], tiles[o]) ? tileMean[o] : tileMean[id]; };
        float m[3][3]; for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) m[j][i] = at(i - 1, j - 1);
        F r; for (int l = 0; l < N; l++) {
          const float u = ((l & 3) - 1.5f) / 4, v = ((l >> 2) - 1.5f) / 4; const int i = u < 0 ? 0 : 2, j = v < 0 ? 0 : 2; const float a = std::fabs(u), b = std::fabs(v);
          r[l] = (m[1][1] * (1 - a) + m[1][i] * a) * (1 - b) + (m[j][1] * (1 - a) + m[j][i] * a) * b;
        }
        if (light < 0) first[id].sun = pick(first[id].facesSun, r, all(0)); else { F& s = lampSeen[id * remembered + light]; s = pick(s >= 0.f, r, s); }
      });
    }
  }

  // The rest of it, when the light of the sky is known: what mirrors show, and that light itself
  void settle(int by, Ask& a) {
    size_t next = 0;
    for (int bx = 0; bx < BW; bx++) {
      const size_t id = (size_t)by * BW + bx; Known& k = first[id]; Brief& b = brief[id]; F covers = all(0); shown[id] = V(0.f);
      if (any(k.hit)) {
        for (int j = 0; j < remembered; j++) { const V c = lampLight[id * remembered + j] * larger(lampSeen[id * remembered + j], 0.f); k.plain += c; k.sunny += c; }
        if (any(k.polished)) {
          Glass& g = glasses[by][next++]; Paint p; a.tell = !full; a.clear(); const V c = reflect(g, block(bx, by, 0), a, p, nullptr) * g.rest;
          g.offered = a.offered * g.rest; g.arrived = a.arrived * g.rest; a.tell = false;
          k.plain += c; k.sunny += c; k.mirrored = p.mirrored; k.free = p.free; b.glint = p.glint;
        }
        shown[id] = pick(k.hit, inLight(mix(k.plain, k.sunny, k.sun), k.back, COLUMN + bx * 4, ROW + by * 4, k.deep), V(0.f)); covers = pick(k.hit, k.covers, covers);
        const V typical(sky.around * .6f), c = k.color(typical); const F light = bright(c);
        for (int j = 0; j < remembered; j++) {
          const size_t e = id * remembered + j; const F it = bright(lampLight[e]), without = larger(light - larger(lampSeen[e], 0.f) * it, 0.f);
          lampWorth[e] = root(without + it) - root(without);
        }
        V most_ = k.sunny + k.back * typical; b.sunWorth = seen(most_) - seen(k.plain + k.back * typical);
        for (int j = 0; j < remembered; j++) most_ += lampLight[id * remembered + j] * (1.f - larger(lampSeen[id * remembered + j], 0.f));
        b.shown = seen(c); b.full = seen(most_); b.tint = tintOf(most_);
        b.sun = k.sun; b.hit = k.hit; b.facesSun = k.facesSun; b.free = !any(k.polished & ~k.free);
      }
      intoPicture(bx, by, shown[id], covers);
    }
  }
  void intoPicture(int bx, int by, const V& light, const F& covers) {
    const F* from[4] = {&light.x, &light.y, &light.z, &covers}; Plane* to[4] = {&lit.p[0], &lit.p[1], &lit.p[2], &cover};
    for (int c = 0; c < 4; c++) for (int j = 0; j < 4 && by * 4 + j < H; j++) memcpy(to[c]->row(by * 4 + j) + bx * 4, (const float*)from[c] + j * 4, 16);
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

  // the four sides of a block: which block is there, and which dots have their neighbour in this one
  struct Sides { bool there[4]; int step[4]; };
  Sides sides(int bx, int by) const { return {{bx + 1 < BW, bx > 0, by + 1 < BH, by > 0}, {1, -1, BW, -BW}}; }
  static I inner(int d) { return d == 0 ? COLUMN < 3 : d == 1 ? COLUMN > 0 : d == 2 ? ROW < 3 : ROW > 0; }

  Need need(int bx, int by) const {
    Need r;
    const size_t id = (size_t)by * BW + bx; const Sides at = sides(bx, by); const Brief& k = brief[id];
    if (!any(k.hit)) {      // only sky; but if something begins right beside it, a few rays look whether it reaches in here
      for (int d = 0; d < 4; d++) if (at.there[d] && any(beside(d, k.hit, brief[id + at.step[d]].hit))) r.rays = few;
      return r;
    }
    r.rays = 1; r.strays = k.strays; r.free = k.free;
    for (int d = 0; d < 4; d++) {
      const size_t other = at.there[d] ? id + at.step[d] : id; const Brief& p = brief[other]; const I in = at.there[d] ? allInt(-1) : inner(d);
      const I h = beside(d, k.hit, p.hit) & in, both = k.hit & h;
      if (any((k.hit ^ h) & in)) r.rays = few;      // an outline
      r.strays = std::max(r.strays, p.strays); r.free &= p.free;
      const F shown_ = beside(d, k.shown, p.shown), full_ = beside(d, k.full, p.full), tint = size(k.tint - beside(d, k.tint, p.tint));
      const I strong = both & ((size(k.shown - shown_) > STRONG) | (tint > STRONG)), slight = both & ((size(k.full - full_) > SLIGHT) | (tint > SLIGHT * 1.5f));
      // where a shadow's edge runs, of the sun or of a lamp, or the picture in a mirror changes. The edge of a light that makes hardly any difference doesn't count
      auto edge = [&](const I& on, const F& m, const F& q, const F& worth, uint32_t which) {
        const I here = both & on & (size(m - q) > .15f) & (worth > SLIGHT * .7f);
        if (any(here)) { r.ask |= which; r.dusk |= any(here & (worth > .1f)); }
      };
      edge(k.facesSun & beside(d, k.facesSun, p.facesSun), k.sun, beside(d, k.sun, p.sun), larger(k.sunWorth, beside(d, k.sunWorth, p.sunWorth)), SUN);
      for (int j = 0; j < remembered; j++) {
        const size_t e = id * remembered + j, f = other * remembered + j; const F m = lampSeen[e], q = beside(d, m, lampSeen[f]);
        edge((m >= 0.f) & (q >= 0.f), m, q, larger(lampWorth[e], beside(d, lampWorth[e], lampWorth[f])), LAMP << j);
      }
      if (any(both & (size(k.glint - beside(d, k.glint, p.glint)) > SLIGHT))) r.ask |= MIRROR_;
      if (!any(strong | slight)) continue;
      r.rays = few;
      const Known &m = first[id], &q = first[other];
      const I same = both & (m.thing == beside(d, m.thing, q.thing)) & (dot(m.flat, beside(d, m.flat, q.flat)) > .85f);      // the same thing, facing the same way, but its paint changes
      r.uneasy |= any(same & ((size(k.full - full_) > STRONG) | (tint > STRONG))); r.busy |= any(same & slight);
    }
    if (r.ask) r.rays = few;
    return r;
  }

  // Beside the edge of a soft shadow a place can still see a little of a light although none of the first rays has. So on the dark side every ray looks for itself in the next block too, or the dark
  // part would end in steps. Is it a soft one? The sixteen dots of a block look at sixteen spots of the light: at a soft edge lit and dark ones are in a jumble, and some row or column of dots changes
  // twice. A sharp edge divides them neatly. Only if hardly any dot is lit that can't be told; then lamps, which are near, are taken for soft and the sun isn't
  static bool jumbled(const F& sees, bool isLamp) {
    const int b = bits(sees > .5f), r = (b ^ b >> 1) & 0x7777, c = (b ^ b >> 4) & 0x0fff;
    return (r & r >> 1 & 0x3333) | (r & r >> 2 & 0x1111) | (c & c >> 4) | (c & c >> 8) || (isLamp && __builtin_popcount(b) < 4);
  }
  void darkSide() {
    vector<uint32_t> more(needs.size()); vector<uint8_t> dusk(needs.size());
    blocks([&](int bx, int by, size_t id, Ask&) {
      const Sides at = sides(bx, by); uint32_t soft = 0; bool deep = false;
      for (int d = 0; d < 4; d++) {
        const size_t o = at.there[d] ? id + at.step[d] : id; const uint32_t ask = needs[o].ask & ~needs[id].ask; uint32_t s = 0;
        if (ask & SUN && jumbled(first[o].sun, false)) s |= SUN;
        for (int j = 0; j < remembered; j++) if (ask & LAMP << j && jumbled(lampSeen[o * remembered + j], true)) s |= LAMP << j;
        soft |= s; deep |= s && needs[o].dusk;
      }
      if (!soft) return;
      const F least = all(SLIGHT * .7f);
      if (soft & SUN && any(first[id].facesSun & (first[id].sun < .5f) & (brief[id].sunWorth > least))) more[id] |= SUN;
      for (int j = 0; j < remembered; j++) { const size_t e = id * remembered + j; if (soft & LAMP << j && any((lampSeen[e] >= 0.f) & (lampSeen[e] < .5f) & (lampWorth[e] > least))) more[id] |= LAMP << j; }
      dusk[id] = deep && more[id];
    });
    for (size_t i = 0; i < needs.size(); i++) if (more[i]) { needs[i].ask |= more[i]; needs[i].rays = std::max(needs[i].rays, few); needs[i].dusk |= dusk[i]; }
  }

  vector<uint8_t> done, torn; vector<uint16_t> odd, very;      // done: rays for every dot of a block. odd: which of its dots their few rays disagree about, very: and a lot. torn: some of those rays see
                                                               // the sun and some don't
  struct Mean { F shown, tint, covers; }; vector<Mean> means;      // of those few rays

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

  // What sixteen rays find, with all the light on it. early: they are among the first few of their dots
  struct Found { V color, offered, arrived; F covers, asked, sunny; I hit; };      // asked: does it face the sun? sunny: and how much of it does it see?
  void search(const Round& o, bool early, Ask& a, Found& f) const {
    Shot q; shoot(q, o, a);
    f.color = f.offered = f.arrived = V(0.f); f.covers = f.asked = f.sunny = all(0); f.hit = q.hit;
    if (!any(q.hit)) return;
    I left = q.hit, x = toInt(o.x + .5f), y = toInt(o.y + .5f); Light light;
    if (!full) {
      I thing, u, v, exact; V inside, flat, place; whereIs(q.r, q.hit, thing, inside, flat, place);
      const I known = recall(q.hit, place, thing, inside, flat, u, v, exact);
      if (any(known)) {
        alignas(64) float c[3][N] = {}, covers[N] = {}, asked[N] = {}, sunny[N] = {}, p[4][3][N] = {}, e[2][3][N] = {}; alignas(64) int rest[N], dusk[N] = {}; memcpy(rest, &left, 64); bool dusk_ = false;
        for (int i = 0; i < N; i++) {
          if (!exact[i]) continue;
          const size_t b = (size_t)(v[i] >> 2) * BW + (u[i] >> 2); const int d = (v[i] & 3) * 4 + (u[i] & 3); const Need& n = needs[b]; const Known& k = first[b];
          if (n.uneasy || (n.busy && early) || (n.ask & ~SUN)) continue;      // the paint changes here: look at the surface again
          rest[i] = 0; covers[i] = k.covers[d];
          if (a.tell && slot[b] >= 0) { const Share& h = shares[slot[b]]; const V* from[2] = {&h.offered1, &h.arrived1}; for (int j = 0; j < 2; j++) e[j][0][i] = from[j]->x[d], e[j][1][i] = from[j]->y[d], e[j][2][i] = from[j]->z[d]; }
          if (k.facesSun[d]) {
            asked[i] = 1; sunny[i] = k.sun[d];
            if (n.ask & SUN) {      // the edge of a shadow: does this ray see the sun?
              dusk[i] = -1; dusk_ = true; const V* from[4] = {&k.plain, &k.sunny, &k.back, &k.lift};
              for (int j = 0; j < 4; j++) p[j][0][i] = from[j]->x[d], p[j][1][i] = from[j]->y[d], p[j][2][i] = from[j]->z[d];
              continue;
            }
          }
          const V& s = shown[b]; c[0][i] = s.x[d]; c[1][i] = s.y[d]; c[2][i] = s.z[d];
        }
        auto get = [](float (*o_)[N]) { return V(load(o_[0]), load(o_[1]), load(o_[2])); };
        memcpy(&left, rest, 64); if (a.tell) f.offered = get(e[0]), f.arrived = get(e[1]);
        f.color = get(c); f.covers = load(covers); f.asked = load(asked); f.sunny = load(sunny);
        if (dusk_) {
          I on; memcpy(&on, dusk, 64);
          const F sun = sunSeen(q.from + q.way * pick(on, q.far, all(0)) + get(p[3]), on, o, a);
          F dims; f.color = pick(on, inLight(mix(get(p[0]), get(p[1]), sun), get(p[2]), u, v, q.deep, &dims), f.color);
          if (a.tell) f.arrived += pick(on, (get(p[1]) - get(p[0])) * (dims * (sun - f.sunny)), V(0.f));
          f.sunny = pick(on, sun, f.sunny);
        }
        const I lookAgain = left & known;
        if (any(lookAgain)) { remember(lookAgain, u, v, true, light); x = pick(lookAgain, u, x); y = pick(lookAgain, v, y); }
      }
    }
    if (!any(left)) return;
    a.clear(); Paint p; V from, facing; paintAll(q, left, o, a, p, from, facing, &light);
    F dims; f.color = pick(left, inLight(mix(p.plain, p.sunny, p.sun), p.back, x, y, q.deep, &dims), f.color);
    if (a.tell) { const V sun = pick(p.facesSun, p.sunny - p.plain, V(0.f)); f.offered = pick(left, (a.offered + sun) * dims, f.offered); f.arrived = pick(left, (a.arrived + sun * p.sun) * dims, f.arrived); }
 f.covers = pick(left, p.covers, f.covers);
    const F e = pick(left & p.facesSun, all(1), all(0)); f.asked += e; f.sunny += e * p.sun;
  }
  void whereIs(const RTCRayHit16& r, I on, I& thing, V& inside, V& flat, V& place) const {
    alignas(64) int yes[N], th[N]; alignas(64) float in[3][N] = {}, f[3][N] = {}, w[3][N] = {}; memcpy(yes, &on, 64);
    auto put = [](float (*o)[N], int i, P3 p) { o[0][i] = p.x; o[1][i] = p.y; o[2][i] = p.z; };
    for (int i = 0; i < N; i++) {
      th[i] = -2;
      if (!yes[i]) continue;
      const uint32_t id = scene.thingAt(r.hit, i);
      const Thing& t = scene.things[id]; const Mesh& m = *scene.meshes[t.mesh];
      const uint32_t* c = &m.corners[r.hit.primID[i] * 3]; const vector<P3>& p = t.bends ? t.points[t.middle()] : m.points;
      const P3 a = p[c[0]], b = p[c[1]] - a, d = p[c[2]] - a, x = a + b * r.hit.u[i] + d * r.hit.v[i];
      th[i] = (int)id; put(in, i, x); put(f, i, unit(cross(b, d))); put(w, i, t.bends ? x : t.halfway.point(x));
    }
    auto get = [](float (*o)[N]) { return V(load(o[0]), load(o[1]), load(o[2])); };
    memcpy(&thing, th, 64); inside = get(in); flat = get(f); place = get(w);
  }

  static uint16_t bits(const I& a) { uint16_t r = 0; for (int i = 0; i < N; i++) r |= (a[i] & 1) << i; return r; }
  static I fromBits(uint16_t b) { return -((allInt(b) >> NUMBER) & 1); }

  // A few rays for every dot of a block. Do they agree?
  void fewRays(int bx, int by, Ask& a) {
    const size_t id = (size_t)by * BW + bx; const Known& k = first[id];
    done[id] = (uint8_t)few; Share* h = slot[id] >= 0 ? &shares[slot[id]] : nullptr; a.tell = h;
    V sum = shown[id]; F hits = pick(k.hit, all(1), all(0)), covers = hits * k.covers, asked = pick(k.facesSun, all(1), all(0)), sunny = asked * k.sun;
    if (!any(k.hit)) hits = covers = asked = sunny = all(0);
    F low, high, cold, warm;      // the darkest and the brightest that its rays find, and the same for the tint
    { const F l = seen(sum), h = tintOf(sum); low = pick(k.hit, l, all(1e9f)); high = pick(k.hit, l, all(-1e9f)); cold = pick(k.hit, h, all(1e9f)); warm = pick(k.hit, h, all(-1e9f)); }
    for (int s = 1; s < few; s++) {
      Found f; search(block(bx, by, s), true, a, f);
      if (!any(f.hit)) continue;
      if (h) h->offered += f.offered, h->arrived += f.arrived;
      sum += f.color; covers += f.covers; hits += pick(f.hit, all(1), all(0)); asked += f.asked; sunny += f.sunny;
      const F l = seen(f.color), h = tintOf(f.color);
      low = pick(f.hit, smaller(low, l), low); high = pick(f.hit, larger(high, l), high); cold = pick(f.hit, smaller(cold, h), cold); warm = pick(f.hit, larger(warm, h), warm);
    }
    const I half = (sunny > .5f) & (sunny < asked - .5f);
    const I outline = (hits > 0.f) & (hits < few - .5f); const F apart = larger(high - low, warm - cold);
    torn[id] = any(half); odd[id] = bits(outline | half | ((hits > 0.f) & (apart > STRONG))); very[id] = bits(outline | ((hits > 0.f) & (apart > SHARP)));
    const float part = 1.f / few; sum = sum * part; covers *= part; a.tell = false;
    if (h) h->offered = h->offered * part, h->arrived = h->arrived * part, h->rays = all(few);
    means[id] = {seen(sum), tintOf(sum), covers}; intoPicture(bx, by, sum, covers);
  }

  // Which dots of a block need more: those whose few rays disagree, their neighbours, those that differ much from a neighbour, and all at the edge of a shadow. all_: the ones that need all there are,
  // because the difference is large. For the others half as many will do
  I chosen(int bx, int by, I& all_) const {
    const size_t id = (size_t)by * BW + bx; if (needs[id].dusk) return all_ = allInt(-1);
    const Sides at = sides(bx, by); const I mine = fromBits(odd[id]); I go = mine; const Mean& k = means[id]; all_ = fromBits(very[id]);
    for (int d = 0; d < 4; d++) {
      const size_t other = at.there[d] && done[id + at.step[d]] >= few ? id + at.step[d] : id; const I in = other != id ? allInt(-1) : inner(d); const Mean& p = means[other];
      const F apart = larger(size(k.shown - beside(d, k.shown, p.shown)), larger(size(k.tint - beside(d, k.tint, p.tint)), size(k.covers - beside(d, k.covers, p.covers))));
      go |= in & (beside(d, mine, fromBits(odd[other])) | (apart > STRONG)); all_ |= in & (apart > SHARP);
    }
    return go;
  }
  // Many rays for such dots, in a whole row of blocks. Sixteen of them go together, whichever dots they belong to
  long manyRays(int by, Ask& a) {
    struct Line { int n = 0; One q[16 + 16 * 64]; }; static thread_local Line lines[MOMENTS];
    const float part = 1.f / many; const int half = std::max(few, many / 2 / few * few); long count = 0;
    auto send = [&](int m, bool all_) {
      Line& l = lines[m]; int i = 0;
      for (; i < l.n && (all_ || i + 16 <= l.n); i += 16) {
        const int n = std::min(16, l.n - i); Found f; a.tell = !full; search(together(l.q + i, n, m), false, a, f); a.tell = false;
        if (!any(f.hit)) continue;
        alignas(64) float c[4][N]; store(c[0], f.color.x); store(c[1], f.color.y); store(c[2], f.color.z); store(c[3], f.covers);
        for (int j = 0; j < n; j++) { const One& o = l.q[i + j]; const float w = o.half ? part * many / half : part; for (int e = 0; e < 3; e++) lit.p[e].row(o.y)[o.x] += c[e][j] * w; cover.row(o.y)[o.x] += c[3][j] * w; }
        if (!full) for (int j = 0; j < n; j++) {
          const One& o = l.q[i + j]; const int e = slot[(size_t)(o.y >> 2) * BW + (o.x >> 2)], d = (o.y & 3) * 4 + (o.x & 3); if (e < 0) continue;
          const float w = o.half ? part * many / half : part; Share& h = shares[e];
          h.offered.x[d] += f.offered.x[j] * w; h.offered.y[d] += f.offered.y[j] * w; h.offered.z[d] += f.offered.z[j] * w; h.arrived.x[d] += f.arrived.x[j] * w; h.arrived.y[d] += f.arrived.y[j] * w; h.arrived.z[d] += f.arrived.z[j] * w;
        }
      }
      const int rest = std::max(0, l.n - i); memmove(l.q, l.q + std::min(i, l.n), rest * sizeof(One)); l.n = rest;
    };
    for (Line& l : lines) l.n = 0;
    for (int bx = 0; bx < BW; bx++) {
      if (done[(size_t)by * BW + bx] < few) continue;
      I all_ = allInt(-1); const I go = full ? all_ : chosen(bx, by, all_);
      if (!any(go)) continue;
      int dots[N], n = 0;
      for (int i = 0; i < N; i++) if (go[i] && bx * 4 + (i & 3) < W && by * 4 + (i >> 2) < H) dots[n++] = i;
      count += n;
      for (int i = 0; i < n; i++) {
        const uint16_t x = bx * 4 + (dots[i] & 3), y = by * 4 + (dots[i] >> 2), less = !all_[dots[i]]; const float w = (float)few / (less ? half : many);
        for (int e = 0; e < 3; e++) lit.p[e].row(y)[x] *= w;
        cover.row(y)[x] *= w;
        if (const int e = full ? -1 : slot[(size_t)by * BW + bx]; e >= 0) { Share& h = shares[e]; const int d = dots[i]; for (V* v : {&h.offered, &h.arrived}) v->x[d] *= w, v->y[d] *= w, v->z[d] *= w; h.rays[d] = less ? half : many; }
      }
      for (int s = few; s < many; s++) { Line& l = lines[moment[s]]; for (int i = 0; i < n; i++) { const bool less = !all_[dots[i]]; if (!less || s < half) l.q[l.n++] = {(uint16_t)(bx * 4 + (dots[i] & 3)), (uint16_t)(by * 4 + (dots[i] >> 2)), (uint16_t)s, less}; } }
      for (int m = 0; m < MOMENTS; m++) send(m, false);
    }
    for (int m = 0; m < MOMENTS; m++) send(m, true);
    return count;
  }

  // For every block with the edge of a shadow in it, and for those around it, it is noted what the sun and the lamps would give if nothing were in the way, and how much of that arrives: offered1, arrived1
  // by the first ray alone, the others by all rays of a dot together (their mean). rays: how many there were
  struct Share {
    V offered1, arrived1, offered, arrived; F rays;
    V share; F light; float middle, uneven;      // what of it arrives, as a part of one; how bright the light would be; that part for the whole block, and how much its dots differ in it (squared)
  };
  vector<Share> shares; vector<int> slot;      // slot: which of them belongs to a block, or -1
  static constexpr float CHANCE = .55f, NARROW = .7f;      // so far off, divided by the number of rays, is what a dot finds of a wide shadow. NARROW: from here on, an edge is too narrow to have grain
  void share() {
    slot.assign(first.size(), -1);
    if (full) return;
    vector<int> many_(BH + 1); vector<uint8_t> wide_(first.size());
    crew.each(BH, [&](int by) {
      for (int bx = 0; bx < BW; bx++) {
        if (!needs[(size_t)by * BW + bx].ask) continue;
        for (int i = std::max(0, bx - 1); i <= std::min(BW - 1, bx + 1); i++) wide_[(size_t)by * BW + i] = 1;
      }
    });
    crew.each(BH, [&](int by) {
      int n = 0; const size_t row = (size_t)by * BW, up = by ? row - BW : row, down = by + 1 < BH ? row + BW : row;
      for (int bx = 0; bx < BW; bx++) if ((wide_[row + bx] | wide_[up + bx] | wide_[down + bx]) && any(first[row + bx].hit)) slot[row + bx] = n++;
      many_[by + 1] = n;
    });
    for (int by = 0; by < BH; by++) many_[by + 1] += many_[by];
    if ((int)shares.size() < many_[BH]) shares.resize(many_[BH] * 5 / 4);
    crew.each(BH, [&](int by) {
      size_t next = 0;
      for (int bx = 0; bx < BW; bx++) {
        const size_t id = (size_t)by * BW + bx; const Known& k = first[id]; const bool polished = any(k.polished); const Glass* g = polished ? &glasses[by][next++] : nullptr;
        if (slot[id] < 0) continue;
        Share& h = shares[slot[id] += many_[by]]; F dims; inLight(V(0.f), V(0.f), COLUMN + bx * 4, ROW + by * 4, k.deep, &dims);
        V o = pick(k.facesSun, k.sunny - k.plain, V(0.f)), c = o * k.sun;
        for (int j = 0; j < remembered; j++) { const size_t e = id * remembered + j; const V l = pick(lampSeen[e] >= 0.f, lampLight[e], V(0.f)); o += l; c += l * larger(lampSeen[e], 0.f); }
        if (g) o += g->offered, c += g->arrived;
        h.offered = h.offered1 = pick(k.hit, o * dims, V(0.f)); h.arrived = h.arrived1 = pick(k.hit, c * dims, V(0.f)); h.rays = all(1);
      }
    });
  }

  vector<int> weigh() {      // works out the second half of all that, and says which blocks there are
    vector<int> todo; for (size_t i = 0; i < slot.size(); i++) if (slot[i] >= 0) todo.push_back((int)i);
    crew.each(((int)todo.size() + 63) / 64, [&](int part) {
      for (int e = part * 64; e < std::min((int)todo.size(), part * 64 + 64); e++) {
        Share& h = shares[slot[todo[e]]]; const V& o = h.offered; const F least = most(o) * .01f + 1e-9f; h.light = bright(o);
        h.share = {h.arrived.x / larger(o.x, least), h.arrived.y / larger(o.y, least), h.arrived.z / larger(o.z, least)};
        const F s = bright(h.share); float sum = 0, squares = 0, whole = 0; for (int i = 0; i < N; i++) if (h.light[i] > 1e-6f) { const float l = h.light[i]; sum += l * s[i]; squares += l * s[i] * s[i]; whole += l; }
        h.middle = whole > 0 ? sum / whole : -1; h.uneven = whole > 0 ? squares / whole - h.middle * h.middle : 0;
      }
    });
    return todo;
  }
  float change(size_t id, int bx, int by) const {      // how much that part changes from this block to those around it
    float low = 1, high = 0;
    for (int j = std::max(0, by - 1); j <= std::min(BH - 1, by + 1); j++) for (int i = std::max(0, bx - 1); i <= std::min(BW - 1, bx + 1); i++) {
      const size_t o = (size_t)j * BW + i; if (slot[o] < 0) continue;
      const float m = shares[slot[o]].middle; if (m >= 0 && (tiles[id].thing < 0 || beside_(tiles[id], tiles[o]))) low = std::min(low, m), high = std::max(high, m);
    }
    return std::max(0.f, high - low);
  }
  // In a wide shadow the few rays of a dot disagree, but only because they looked at different spots of the lamp. That will be evened out, so more rays would be wasted. So where the light changes
  // slowly, and the dots of a block differ no more than chance makes them, the dots are judged as if every one of them got the block's mean of it
  void spare() {
    const vector<int> todo = weigh(); const float chance = CHANCE * CHANCE / (few * few) * 1.3f;
    crew.each(((int)todo.size() + 63) / 64, [&](int part) {
      for (int e = part * 64; e < std::min((int)todo.size(), part * 64 + 64); e++) {
        const size_t id = todo[e]; const Share& h = shares[slot[id]]; const int bx = id % BW, by = id / BW;
        if (done[id] < few || needs[id].uneasy || needs[id].busy || h.middle < 0 || h.uneven > chance || change(id, bx, by) > .2f) continue;
        V mean_; F covers; F* to[4] = {&mean_.x, &mean_.y, &mean_.z, &covers}; const Plane* from[4] = {&lit.p[0], &lit.p[1], &lit.p[2], &cover};
        for (int c = 0; c < 4; c++) for (int j = 0; j < 4; j++) memcpy((float*)to[c] + j * 4, from[c]->row(std::min(H - 1, by * 4 + j)) + bx * 4, 16);
        const V all_ = mean_ + h.offered * h.middle - h.arrived, one = shown[id] + h.offered1 * h.middle - h.arrived1; const F a = seen(all_), t = tintOf(all_), apart = larger(size(a - seen(one)), size(t - tintOf(one)));
        const I outline = covers < first[id].covers - .001f;
        odd[id] = bits(outline | (apart > STRONG * .35f)); very[id] = bits(outline | (apart > SHARP * .35f)); means[id] = {a, t, covers}; needs[id].dusk = false;
      }
    });
  }

  // The edge of a wide shadow is grainy, because each dot has looked at only a few spots of the lamp, and in the dark part one spot more or less is easy to see. But any 4 x 4 dots together have looked
  // everywhere. So what share of the light arrives is evened out over them, apart from the colours: then paint and patterns stay as they are. Only dots of the same surface count, and only if their
  // shares are no further apart than chance can bring them: so sharp edges stay sharp
  void evenShadows() {
    const vector<int> todo = weigh();
    crew.each(((int)todo.size() + 31) / 32, [&](int part) {
      for (int e = part * 32; e < std::min((int)todo.size(), part * 32 + 32); e++) {
        const size_t id = todo[e]; const int bx = id % BW, by = id / BW; const Share& h = shares[slot[id]]; const Known& k = first[id]; const float differ = change(id, bx, by), slow = (NARROW - differ) / (NARROW * .4f);
        if (!any(h.light > 1e-6f) || slow <= 0 || (differ < .002f && h.uneven < 1e-5f)) continue;      // a narrow edge has no grain that could be seen, and where all is alike there is nothing to do
        // it and the eight blocks around it as 12 x 12 dots
        enum { RED, GREEN, BLUE, LIGHT_, OFTEN, X_, Y_, Z_, FX, FY, FZ, THING_, ALL_ }; alignas(64) float g[ALL_][12][12];
        for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) {
          const int u = bx + i - 1, v = by + j - 1; const size_t o = (size_t)v * BW + u; const bool there = u >= 0 && v >= 0 && u < BW && v < BH && slot[o] >= 0;
          if (!there) { for (int f = 0; f < ALL_; f++) for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) g[f][j * 4 + r][i * 4 + c] = f == LIGHT_ ? -1 : 0; continue; }
          const Share& q = shares[slot[o]]; const Known& m = first[o]; const F off_ = pick(q.rays > 1.5f, CHANCE / q.rays, all(0)), often = off_ * off_; const F th = toFloat(m.thing), lit_ = pick(m.hit, q.light, all(-1));
          const F* from[ALL_] = {&q.share.x, &q.share.y, &q.share.z, &lit_, &often, &m.inside.x, &m.inside.y, &m.inside.z, &m.flat.x, &m.flat.y, &m.flat.z, &th};
          for (int f = 0; f < ALL_; f++) for (int r = 0; r < 4; r++) memcpy(&g[f][j * 4 + r][i * 4], (const float*)from[f] + r * 4, 16);
        }
        auto at = [&](int f, int dx, int dy) { F r; for (int j = 0; j < 4; j++) memcpy((float*)&r + j * 4, &g[f][4 + dy + j][4 + dx], 16); return r; };
        const F sees = bright(h.share), th = toFloat(k.thing), mine = pick(h.rays > 1.5f, CHANCE / h.rays, all(0)); const I mirror = k.polished; V sum(0.f); F whole = all(1e-6f);
        for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) {
          const V c(at(RED, dx, dy), at(GREEN, dx, dy), at(BLUE, dx, dy)); const F light = at(LIGHT_, dx, dy);
          const F chance = root(mine * mine + at(OFTEN, dx, dy)) * 3.f + .02f, apart = size(bright(c) - sees);
          const V away = V(at(X_, dx, dy), at(Y_, dx, dy), at(Z_, dx, dy)) - k.inside, flat(at(FX, dx, dy), at(FY, dx, dy), at(FZ, dx, dy));
          I same = (light > h.light * .1f) & (at(THING_, dx, dy) == th) & (size(dot(flat, k.flat)) > .9f) & (size(dot(away, k.flat)) < k.one * 3.f);
          same &= ~mirror | ((light > h.light * .5f) & (light < h.light * 2.f));
          const F w = clamp(1.5f - apart * 1.5f / chance) * pick(same, all((dx == 2 || dx == -2 ? .5f : 1.f) * (dy == 2 || dy == -2 ? .5f : 1.f)), all(0));
          sum += (c - h.share) * w; whole += w;
        }
        const V added = pick(k.hit & (h.light > 1e-6f), sum * (std::min(1.f, slow) / whole) * h.offered, V(0.f));
        for (int c = 0; c < 3; c++) { const F& v = c == 0 ? added.x : c == 1 ? added.y : added.z; for (int j = 0; j < 4 && by * 4 + j < H; j++) { float* to = lit.p[c].row(by * 4 + j) + bx * 4; for (int i = 0; i < 4; i++) to[i] = std::max(0.f, to[i] + v[j * 4 + i]); } }
      }
    });
  }

  // The edge of a soft shadow is still a little grainy, because each dot has looked at other spots of the lamp. But any 4 x 4 dots together have looked everywhere, so their mean isn't. Only dots
  // that are nearly as bright count: so sharp edges stay sharp
  void calm() {
    vector<int> todo; vector<uint8_t> soft(first.size());
    for (size_t i = 0; i < first.size(); i++) soft[i] = (needs[i].ask & ~MIRROR_) && !needs[i].uneasy && !needs[i].busy;
    for (int by = 0; by < BH; by++) for (int bx = 0; bx < BW; bx++) {
      const size_t i = (size_t)by * BW + bx;
      if (soft[i] || (!needs[i].uneasy && !needs[i].busy && ((bx && soft[i - 1]) || (bx + 1 < BW && soft[i + 1]) || (by && soft[i - BW]) || (by + 1 < BH && soft[i + BW])))) todo.push_back((int)i);
    }
    vector<V> now(todo.size()); vector<F> covers(todo.size());
    crew.each(((int)todo.size() + 31) / 32, [&](int part) {
      for (int e = part * 32; e < std::min((int)todo.size(), part * 32 + 32); e++) {
        const int x = todo[e] % BW * 4, y = todo[e] / BW * 4;
        auto at = [&](const Plane& p, int dx, int dy) { F r; for (int j = 0; j < 4; j++) memcpy((float*)&r + j * 4, p.row(std::max(0, std::min(H - 1, y + j + dy))) + std::max(0, std::min(p.line - 4, x + dx)), 16); return r; };
        auto light = [&](int dx, int dy) { return V(at(lit.p[0], dx, dy), at(lit.p[1], dx, dy), at(lit.p[2], dx, dy)); };
        const V mine = light(0, 0); const F bright_ = seen(mine), tint = tintOf(mine), whole_ = at(cover, 0, 0); V sum = mine * .001f; F whole = all(.001f);
        for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) {
          const V c = light(dx, dy); const F apart = larger(size(seen(c) - bright_), size(tintOf(c) - tint));
          const F w = clamp(1.5f - apart * (1.5f / .12f)) * pick(at(cover, dx, dy) > .999f, all((dx == 2 || dx == -2 ? .5f : 1.f) * (dy == 2 || dy == -2 ? .5f : 1.f)), all(0));
          sum += c * w; whole += w;
        }
        now[e] = pick(whole_ > .999f, sum * (1.f / whole), mine); covers[e] = whole_;
      }
    });
    crew.each(((int)todo.size() + 31) / 32, [&](int part) { for (int e = part * 32; e < std::min((int)todo.size(), part * 32 + 32); e++) intoPicture(todo[e] % BW, todo[e] / BW, now[e], covers[e]); });
  }

  // ---- all of it. watch(name, work) runs a step and keeps its time

  template <class Work> void blocks(Work work) { crew.each(BH, [&](int by) { static thread_local Ask a; for (int bx = 0; bx < BW; bx++) work(bx, by, (size_t)by * BW + bx, a); }); }
  template <class Watch> void draw(Watch watch) {
    moves = turns || walks || scene.anyMotion;
    sunOn = std::max({sky.sunLight.x, sky.sunLight.y, sky.sunLight.z}) > 0;
    sunMatt = sky.sunLight * (1 / (float)M_PI);
    skyShines = std::max({sky.around.x, sky.around.y, sky.around.z}) > .002f;
    { const P3 u = sky.around * .6f + sunMatt * .1f; usual = u.x * .25f + u.y * .65f + u.z * .10f; }
    sunX = unit(cross(std::fabs(sky.toSun.z) < .9f ? P3{0, 0, 1} : P3{1, 0, 0}, sky.toSun)); sunY = cross(sky.toSun, sunX);
    done.assign(first.size(), 0); torn.assign(first.size(), 0); odd.assign(first.size(), 0); very.assign(first.size(), 0);
    remembered = std::min(LAMPS, (int)lamps.size()); lampSeen.assign(first.size() * remembered, all(-1)); lampWorth.assign(lampSeen.size(), all(0)); lampLight.resize(lampSeen.size());
    shade = V(look.shade * (1 / std::max(1e-6f, look.shade.x * .25f + look.shade.y * .65f + look.shade.z * .10f)));

    complete = skyThere = settled = false; glasses.resize(BH); for (auto& g : glasses) g.clear();
    watch("first rays", [&] { blocks([&](int bx, int by, size_t, Ask& a) { begin(bx, by, a); }); if (!full) soften(); });
    complete = true;
    watch("light of the sky", [&] { skylight(); skyThere = true; });
    watch("mirrors", [&] { crew.each(BH, [&](int by) { static thread_local Ask a; settle(by, a); }); });
    watch("a few more rays", [&] {
      blocks([&](int bx, int by, size_t id, Ask&) { needs[id] = need(bx, by); }); settled = true;
      if (!full) darkSide();
      share();
      if (moves) reachOut();
      if (full) for (Need& n : needs) n.rays = few;
      blocks([&](int bx, int by, size_t id, Ask& a) { if (needs[id].rays > 1) fewRays(bx, by, a); });
      // Something the first rays missed (a thin wire) may go on in the next block: follow it
      for (int turn = 0; turn < 8; turn++) {
        vector<int> todo;
        for (int by = 0; by < BH; by++) for (int bx = 0; bx < BW; bx++) {
          const size_t i = (size_t)by * BW + bx;
          if (done[i] > 1) continue;
          if ((bx && (odd[i - 1] & 0x8888)) || (bx + 1 < BW && (odd[i + 1] & 0x1111)) || (by && (odd[i - BW] & 0xf000)) || (by + 1 < BH && (odd[i + BW] & 0x000f))) todo.push_back((int)i);
        }
        if (todo.empty()) break;
        crew.each(((int)todo.size() + 15) / 16, [&](int b) { static thread_local Ask a; for (int e = b * 16; e < std::min((int)todo.size(), b * 16 + 16); e++) fewRays(todo[e] % BW, todo[e] / BW, a); });
      }
    });
    watch("many more rays", [&] {
      for (size_t i = 0; i < needs.size(); i++) if (torn[i]) needs[i].ask |= SUN;
      if (!full) spare();
      std::atomic<long> count{0};
      if (many > few) crew.each(BH, [&](int by) { static thread_local Ask a; count += manyRays(by, a); });
      if (!full) evenShadows(), calm();
      dotsMany = count; dotsFew = -dotsMany; for (uint8_t n : done) dotsFew += n > 1 ? 16 : 0; dotsOne = (long)done.size() * 16 - dotsFew - dotsMany;
    });
  }
};
