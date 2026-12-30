// The scene: what there is, where it is at every moment, and the trees that find what a ray hits.
//
// Embree (Intel, free) builds a tree over the triangles of a thing, so that a ray needs to look at only a few of them. Building
// one takes long and searching one is quick, so a tree is built once and then left alone wherever that is possible:
//   - all that never moves shares one tree for the whole film;
//   - stiff things that move together share a tree too, and the ray is turned into their frame of reference instead;
//   - only a thing that bends needs a new tree in every frame. A tree of things that change while the shutter is open is slow to search, so
//     only the rays from the eye use that one. Rays of light and those from mirrors get a quick one, of the moment in the middle.
#pragma once
#include "crew.h"
#include "files.h"
#include "matrix.h"
#include <climits>
#include <map>
#include <embree4/rtcore.h>
#include <memory>

// Where the camera is, and what it sees: a picture of w x h dots, each perDot wide at a distance of one metre
struct Eye { P3 right, up, back, at; };
struct View {
  Eye eye; float perDot = 1; int w = 1, h = 1;
  // how many dots of the picture a way from a to b covers; 0 if a isn't in the picture
  float dots(P3 a, P3 b) const {
    const P3 d = a - eye.at; const float z = -dot(d, eye.back), one = z * perDot;
    return z < 1e-3f || std::fabs(dot(d, eye.right)) > one * (w * .5f + 40) || std::fabs(dot(d, eye.up)) > one * (h * .5f + 40) ? 0 : length(b - a) / one;
  }
};

enum Sees { CAMERA = 1, LIGHT = 2, MIRROR = 4, EVERYTHING = 7 };      // who may see a thing

struct Material {
  string name;
  P3 color{.8f, .8f, .8f}, glow;      // glow: light it gives off by itself
  float metal = 0, rough = .5f, solid = 1;
  int picture = -1;
};

struct Mesh {
  string name;
  vector<P3> points, normals, colors;      // one for each point
  vector<float> uv;                        // two numbers for each point: where on the picture it lies
  vector<uint32_t> corners;                // three points for each triangle
  vector<uint16_t> material;               // one for each triangle, or a single one for all
  vector<float> fine;                      // for each triangle: how many times its picture fits into a metre (as a power of two)
  bool seeThrough = false;
  int users = 0;
  const struct Scene* scene = nullptr;

  size_t triangles() const { return corners.size() / 3; }
  int materialOf(uint32_t t) const { return material.size() == 1 ? material[0] : material[t]; }
};

struct Thing {
  string name;
  int mesh = 0, sees = EVERYTHING, from = 0, to = INT_MAX;      // from, to: the frames in which it exists
  Matrix at;
  const float* moves = nullptr;               // 12 numbers for each frame
  const float* bends = nullptr;               // the places of all points in each frame
  const int16_t* bendNormals = nullptr;       // and which way they face
  bool still() const { return !moves && !bends && from == 0 && to == INT_MAX; }

  // in the frame that is being drawn, while the shutter is open
  bool here = true;
  float scale = 1;
  vector<Matrix> poses{1}, facings{1};        // where it is at evenly spread moments: one if it stands still
  Matrix halfway;                             // and at the middle one
  vector<P3> points[3], normals[3];           // of something that bends: when the shutter opens, when it closes, and in the middle
  bool frozen = false;                        // it bends so little that a few frozen copies are as good as a tree with motion in it
  int middle() const { return poses.size() > 1 ? 2 : 0; }

  Matrix pose(float time) const { return at_(poses, time); }
  Matrix facing(float time) const { return at_(facings, time); }

private:
  static Matrix at_(const vector<Matrix>& v, float time) {
    if (v.size() == 1) return v[0];
    const float k = time * (v.size() - 1);
    const int i = std::min((int)k, (int)v.size() - 2);
    return ::mix(v[i], v[i + 1], k - i);
  }
};

// Things with one tree and one place: a stiff body made of several parts, a copy of a mesh that is used often, or a single thing that bends
struct Body {
  vector<int> things;
  bool bends = false, planted = false, plantedMiddle = false;
  RTCGeometry geometry = nullptr, middle = nullptr;
  static constexpr int MOMENTS = 4;                    // the time the shutter is open in four parts. A thing that bends a little has a frozen copy for each
  RTCGeometry copies[MOMENTS] = {}; vector<P3> frozen[MOMENTS]; bool plantedCopies = false;
};

// Sixteen places that rays have hit
struct Spot {
  V color, glow, normal, flat;      // normal: as if the surface were round; flat: of the triangle itself. Both look back along the ray
  V lifted;                         // where a ray of light should start, so that round things don't throw jagged shadows on themselves
  F metal, rough, solid;            // solid: 1, or less if things shine through
  I thing, bends;                   // its number, and whether it bends
  V inside, insideFlat;             // the place and the triangle's facing as the thing itself sees them: the same however it moves. Of what bends: at the middle moment
  V opened, closed;                 // the place in the world when the shutter opens and when it closes
  F scale;                          // how much larger than its mesh the thing is
};

struct Scene {
  RTCDevice device = nullptr;
  static constexpr int MOMENTS = Body::MOMENTS, TREES = 4 + MOMENTS;
  RTCScene trees[TREES] = {};       // what stands still, what moves as it is, what bends (with the motion in it), what bends at the middle moment, and frozen copies of that at others
  bool used[TREES] = {};
  int width = 16;                   // how many rays Embree follows together on this processor
  bool anyMotion = false, anyBending = false;      // does anything move, or bend, while the shutter is open?
  bool anySeeThrough = false;
  vector<Material> materials;
  vector<std::unique_ptr<Mesh>> meshes;
  vector<Thing> things;
  vector<Body> bodies;
  vector<Picture> pictures;
  int frames = 1;

  static void onError(void*, RTCError code, const char* text) { fprintf(stderr, "Embree, error %d: %s\n", (int)code, text); }

  // ---- reading

  template <class T> static const T* array(const string& dir, const Json& name, size_t count) { Raw r; r.open(dir + name.text); return r.as<T>(count); }
  template <class T> static size_t countIn(const string& dir, const Json& name) { Raw r; r.open(dir + name.text); return r.bytes / sizeof(T); }

  void open(const string& dir, const Json& film, int threads) {
    frames = std::max(1, (int)film["frames"].number(1));
    std::vector<std::pair<string, int>> known;
    auto pictureOf = [&](const string& file) {
      for (auto& k : known) if (k.first == file) return k.second;
      pictures.emplace_back(); pictures.back().open(dir + file);
      known.emplace_back(file, (int)pictures.size() - 1);
      return known.back().second;
    };
    for (auto& j : film["materials"].list) {
      Material m;
      m.name = j["name"].text;
      m.color = j["color"].three(m.color); m.glow = j["glow"].three();
      m.metal = j["metal"].number(0); m.rough = j["rough"].number(.5f); m.solid = j["solid"].number(1);
      if (j["picture"].kind == Json::TEXT) m.picture = pictureOf(j["picture"].text);
      materials.push_back(m);
    }
    if (materials.empty()) materials.emplace_back();
    for (auto& j : film["meshes"].list) meshes.push_back(readMesh(dir, j));
    for (auto& j : film["things"].list) things.push_back(readThing(dir, j));
    if (things.empty()) fail("there is nothing in the scene: film.json has no \"things\"");

    device = rtcNewDevice(("threads=" + std::to_string(threads)).c_str());
    if (!device) fail("Embree doesn't start on this processor");
    rtcSetDeviceErrorFunction(device, onError, nullptr);
    width = rtcGetDeviceProperty(device, RTC_DEVICE_PROPERTY_NATIVE_RAY16_SUPPORTED) ? 16 : rtcGetDeviceProperty(device, RTC_DEVICE_PROPERTY_NATIVE_RAY8_SUPPORTED) ? 8 : 4;
    plant();
  }

  std::unique_ptr<Mesh> readMesh(const string& dir, const Json& j) const {
    auto m = std::make_unique<Mesh>();
    m->name = j["name"].text; m->scene = this;
    const string who = "the mesh \"" + m->name + "\"";
    if (!j["points"] || !j["triangles"]) fail(who + " needs \"points\" and \"triangles\"");
    const size_t np = countIn<P3>(dir, j["points"]), nt = countIn<uint32_t>(dir, j["triangles"]) / 3;
    auto copy = [&](vector<P3>& v, const Json& name) { const P3* p = array<P3>(dir, name, np); v.assign(p, p + np); };
    copy(m->points, j["points"]);
    { const uint32_t* c = array<uint32_t>(dir, j["triangles"], nt * 3); m->corners.assign(c, c + nt * 3); }
    for (uint32_t c : m->corners) if (c >= np) fail(who + " has " + std::to_string(np) + " points, but a triangle asks for number " + std::to_string(c));
    if (j["normals"]) copy(m->normals, j["normals"]);
    if (j["colors"]) copy(m->colors, j["colors"]);
    if (j["uv"]) { const float* u = array<float>(dir, j["uv"], np * 2); m->uv.assign(u, u + np * 2); }
    if (j["materials"]) { const uint16_t* a = array<uint16_t>(dir, j["materials"], nt); m->material.assign(a, a + nt); }
    else m->material = {(uint16_t)j["material"].number(0)};
    for (uint16_t a : m->material) {
      if (a >= materials.size()) fail(who + " asks for material number " + std::to_string(a) + ", but there are only " + std::to_string(materials.size()));
      const Material& t = materials[a];
      m->seeThrough |= t.solid < 1 || (t.picture >= 0 && pictures[t.picture].seeThrough);
    }
    if (m->normals.empty()) m->normals = roundNormals(m->points, m->corners);
    if (!m->uv.empty()) {
      m->fine.resize(nt);
      for (size_t t = 0; t < nt; t++) {
        const uint32_t* c = &m->corners[t * 3];
        const float *a = &m->uv[c[0] * 2], *b = &m->uv[c[1] * 2], *d = &m->uv[c[2] * 2];
        const float flat = std::fabs((b[0] - a[0]) * (d[1] - a[1]) - (b[1] - a[1]) * (d[0] - a[0]));
        const float real = length(cross(m->points[c[1]] - m->points[c[0]], m->points[c[2]] - m->points[c[0]]));
        m->fine[t] = .5f * std::log2(std::max(flat, 1e-20f) / std::max(real, 1e-20f));
      }
    }
    return m;
  }

  // which way every point faces, if the file doesn't say: the mean of the triangles around it, large ones counting more
  static vector<P3> roundNormals(const vector<P3>& p, const vector<uint32_t>& c) {
    vector<P3> n(p.size());
    for (size_t t = 0; t + 2 < c.size(); t += 3) { P3 f = cross(p[c[t + 1]] - p[c[t]], p[c[t + 2]] - p[c[t]]); for (int k = 0; k < 3; k++) n[c[t + k]] = n[c[t + k]] + f; }
    for (auto& v : n) v = unit(v);
    return n;
  }

  Thing readThing(const string& dir, const Json& j) {
    Thing t;
    const string mesh = j["mesh"].text;
    t.name = j["name"] ? j["name"].text : mesh;
    t.mesh = -1;
    for (size_t i = 0; i < meshes.size(); i++) if (meshes[i]->name == mesh) t.mesh = (int)i;
    if (t.mesh < 0) fail("the thing \"" + t.name + "\" asks for the mesh \"" + mesh + "\", which isn't there");
    if (j["at"].list.size() == 12) for (int i = 0; i < 12; i++) t.at.m[i] = j["at"][i].number();
    else if (j["at"]) fail("\"at\" of \"" + t.name + "\" needs 12 numbers: three rows of four");
    if (j["moves"]) t.moves = array<float>(dir, j["moves"], (size_t)frames * 12);
    const size_t np = meshes[t.mesh]->points.size();
    if (j["bends"]) t.bends = array<float>(dir, j["bends"], (size_t)frames * np * 3);
    if (j["bend_normals"]) t.bendNormals = array<int16_t>(dir, j["bend_normals"], (size_t)frames * np * 3);
    if (j["frames"].list.size() == 2) { t.from = (int)j["frames"][0].number(); t.to = (int)j["frames"][1].number(); }
    t.sees = (j["camera"].yes(true) ? CAMERA : 0) | (j["shadow"].yes(true) ? LIGHT : 0) | (j["mirror"].yes(true) ? MIRROR : 0);
    meshes[t.mesh]->users++;
    return t;
  }

  // ---- the trees

  RTCGeometry trianglesOf(Mesh& m, const vector<P3>* points, int moments) const {
    RTCGeometry g = rtcNewGeometry(device, RTC_GEOMETRY_TYPE_TRIANGLE);
    rtcSetGeometryTimeStepCount(g, moments);
    for (int i = 0; i < moments; i++) rtcSetSharedGeometryBuffer(g, RTC_BUFFER_TYPE_VERTEX, i, RTC_FORMAT_FLOAT3, points[i].data(), 0, sizeof(P3), m.points.size());
    rtcSetSharedGeometryBuffer(g, RTC_BUFFER_TYPE_INDEX, 0, RTC_FORMAT_UINT3, m.corners.data(), 0, 12, m.triangles());
    rtcSetGeometryMask(g, EVERYTHING);
    if (m.seeThrough) {
      rtcSetGeometryUserData(g, &m);
      rtcSetGeometryIntersectFilterFunction(g, through);
      rtcSetGeometryOccludedFilterFunction(g, dimmed);
    }
    return g;
  }
  RTCScene treeOf(const vector<int>& of) {
    RTCScene s = rtcNewScene(device);
    for (size_t i = 0; i < of.size(); i++) {
      Mesh& m = *meshes[things[of[i]].mesh];
      RTCGeometry g = trianglesOf(m, &m.points, 1);
      rtcSetGeometryMask(g, of.size() > 1 ? things[of[i]].sees : (int)EVERYTHING);
      rtcCommitGeometry(g); rtcAttachGeometryByID(s, g, (unsigned)i); rtcReleaseGeometry(g);
    }
    rtcCommitScene(s);
    return s;
  }
  void intoPlace(Mesh& m, const Matrix& at) {
    const Matrix f = at.facing(); const float bigger = std::log2(std::max(at.scale(), 1e-20f));
    for (auto& p : m.points) p = at.point(p);
    for (auto& n : m.normals) n = unit(f.turn(n));
    for (auto& v : m.fine) v -= bigger;
  }
  void plant() {
    // Copies of a mesh that stand still become triangles of their own, in their place, as long as they aren't too many: that is quicker to search
    size_t room = 6000000;
    for (auto& t : things) {
      Mesh& m = *meshes[t.mesh];
      if (!t.still() || m.users < 2 || m.triangles() > room) continue;
      room -= m.triangles(); m.users--;
      meshes.push_back(std::make_unique<Mesh>(m)); t.mesh = (int)meshes.size() - 1; meshes.back()->users = 1;
    }
    // Embree reads 16 bytes for every point of 12, so there must be something behind the last one
    for (auto& m : meshes) m->points.reserve(m->points.size() + 2);
    for (auto& s : trees) s = rtcNewScene(device);
    // (Low quality is only what Embree calls it: every thing gets a good tree of its own, with a small one above them. Only then can the tree of a thing be adjusted instead of built anew)
    for (int i = 1; i < TREES; i++) { rtcSetSceneFlags(trees[i], RTC_SCENE_FLAG_DYNAMIC); rtcSetSceneBuildQuality(trees[i], i < 3 ? RTC_BUILD_QUALITY_MEDIUM : RTC_BUILD_QUALITY_LOW); }
    for (auto& m : meshes) anySeeThrough |= m->seeThrough;
    rtcSetSceneBuildQuality(trees[0], !anySeeThrough ? RTC_BUILD_QUALITY_HIGH : RTC_BUILD_QUALITY_MEDIUM);      // the best trees may show a triangle twice, and see-through ones would then count double
    bodies.resize(1);                                   // number 0: everything that stands still
    for (size_t i = 0; i < things.size(); i++) bodies[0].things.push_back((int)i);
    std::map<std::pair<const Mesh*, int>, RTCScene> known;
    for (size_t i = 0; i < things.size(); i++) {
      Thing& t = things[i]; Mesh& m = *meshes[t.mesh];
      if (t.still() && m.users == 1) {
        intoPlace(m, t.at); t.at = Matrix();
        RTCGeometry g = trianglesOf(m, &m.points, 1);
        rtcSetGeometryMask(g, t.sees); rtcCommitGeometry(g); rtcAttachGeometryByID(trees[0], g, (unsigned)i); rtcReleaseGeometry(g); used[0] = true;
        continue;
      }
      if (t.bends) {
        for (int k = 0; k < 3; k++) t.points[k].resize(m.points.size() + 2), t.normals[k].resize(m.points.size());
        Body b; b.things = {(int)i}; b.bends = true; b.geometry = trianglesOf(m, t.points, 1); b.middle = trianglesOf(m, t.points + 2, 1);
        for (int k = 0; k < MOMENTS; k++) { b.frozen[k].resize(m.points.size() + 2); b.copies[k] = trianglesOf(m, &b.frozen[k], 1); rtcSetGeometryMask(b.copies[k], t.sees); }
        rtcSetGeometryMask(b.geometry, t.sees); rtcSetGeometryMask(b.middle, t.sees); bodies.push_back(std::move(b));
        continue;
      }
      // does it move just as something else does? Then they are parts of one body
      if (t.moves && m.users == 1) {
        Body* with = nullptr;
        for (size_t k = 1; k < bodies.size() && !with; k++) {
          const Thing& o = things[bodies[k].things[0]];
          if (!bodies[k].bends && o.moves && meshes[o.mesh]->users == 1 && o.from == t.from && o.to == t.to && !memcmp(o.moves, t.moves, (size_t)frames * 48)) with = &bodies[k];
        }
        if (with) { with->things.push_back((int)i); continue; }
      }
      Body b; b.things = {(int)i}; bodies.push_back(b);
    }
    for (size_t k = 1; k < bodies.size(); k++) {
      Body& b = bodies[k]; Thing& t = things[b.things[0]]; Mesh& m = *meshes[t.mesh];
      if (b.bends) continue;
      RTCScene tree;
      if (m.users > 1) { RTCScene& s = known[{&m, 0}]; if (!s) s = treeOf(b.things); tree = s; } else tree = treeOf(b.things);
      b.geometry = rtcNewGeometry(device, RTC_GEOMETRY_TYPE_INSTANCE);
      rtcSetGeometryInstancedScene(b.geometry, tree); rtcSetGeometryTransform(b.geometry, 0, RTC_FORMAT_FLOAT3X4_ROW_MAJOR, t.at.m);
      rtcSetGeometryMask(b.geometry, b.things.size() > 1 ? (int)EVERYTHING : t.sees);
      for (int i : b.things) { Thing& o = things[i]; o.scale = std::max(t.at.scale(), 1e-20f); o.poses[0] = o.halfway = t.at; o.facings[0] = t.at.facing(); }
      if (t.still()) { rtcCommitGeometry(b.geometry); rtcAttachGeometryByID(trees[0], b.geometry, (unsigned)(behindThings() + k)); used[0] = b.planted = true; }
    }
    rtcCommitScene(trees[0]);
  }

  // ---- one frame: where everything is while the shutter is open. other: the frame that says how things move on, open: how far towards it

  void frame(int f, int other, float open, Crew& crew, const View& view) {
    anyMotion = anyBending = false; for (int i = 1; i < TREES; i++) used[i] = false;
    bool changed[TREES] = {};
    for (size_t k = 1; k < bodies.size(); k++) {
      Body& b = bodies[k]; Thing& t = things[b.things[0]];
      if (t.still()) continue;
      t.here = f >= t.from && f <= t.to;
      const int g = other >= t.from && other <= t.to ? other : f;
      const Matrix now = t.moves ? Matrix::from(t.moves + (size_t)f * 12) : t.at, then = t.moves ? Matrix::from(t.moves + (size_t)g * 12) : t.at;
      vector<Matrix> way{now};
      if (t.here && g != f && !now.same(then)) {
        const Pose a(now), c(then);
        const int steps = std::min(16, 1 + (int)(a.angleTo(c) * std::fabs(open) / .12f));      // what turns far gets more moments on its way
        for (int i = 1; i <= steps; i++) way.push_back(between(a, c, open * i / steps));
        anyMotion = true;
      }
      if (b.bends) {      // it is planted by the number of its thing, as in the still tree
        const unsigned id = (unsigned)b.things[0];
        if (t.here) bend(t, b, f, g, open, way.front(), way.back(), crew, view);
        const bool motion = t.here && t.poses.size() > 1;
        auto plant = [&](int tree, RTCGeometry g_, bool& planted, bool wanted) {
          // in the next frame of a film things are nearly where they were: then it is enough to adjust the tree, which is ten times quicker than to build it. Now and then it is built anew
          rtcSetGeometryBuildQuality(g_, planted && f == last + 1 && f % 16 && tree != 2 ? RTC_BUILD_QUALITY_REFIT : RTC_BUILD_QUALITY_MEDIUM);
          if (wanted) rtcCommitGeometry(g_);
          if (wanted && !planted) rtcAttachGeometryByID(trees[tree], g_, id);
          if (!wanted && planted) rtcDetachGeometry(trees[tree], id);
          changed[tree] |= wanted || planted; used[tree] |= wanted;
        };
        plant(3, b.middle, b.plantedMiddle, t.here); b.plantedMiddle = t.here;
        plant(2, b.geometry, b.planted, motion && !t.frozen); b.planted = motion && !t.frozen;
        for (int m = 0; m < MOMENTS; m++) plant(4 + m, b.copies[m], b.plantedCopies, t.here && !b.planted);      // (what doesn't move at all is in there too, so that a ray needs to look at one tree less)
        b.plantedCopies = t.here && !b.planted;
        anyBending |= motion;
        continue;
      }
      if (b.planted && !t.here) { rtcDetachGeometry(trees[1], (unsigned)k); b.planted = false; changed[1] = true; }
      if (!t.here) continue;
      used[1] = changed[1] = true;
      vector<Matrix> facings; for (auto& m : way) facings.push_back(m.facing());
      for (int i : b.things) { Thing& o = things[i]; o.here = true; o.poses = way; o.facings = facings; o.halfway = o.pose(.5f); o.scale = std::max(now.scale(), 1e-20f); }
      rtcSetGeometryTimeStepCount(b.geometry, (unsigned)way.size());
      for (size_t i = 0; i < way.size(); i++) rtcSetGeometryTransform(b.geometry, (unsigned)i, RTC_FORMAT_FLOAT3X4_ROW_MAJOR, way[i].m);
      rtcCommitGeometry(b.geometry);
      if (!b.planted) rtcAttachGeometryByID(trees[1], b.geometry, (unsigned)k);
      b.planted = true;
    }
    if (!anyBending) for (int i = 4; i < TREES; i++) changed[i] = used[i] = false;      // nothing bends while the shutter is open: the tree of the middle moment will do for all
    for (int i = 1; i < TREES; i++) if (changed[i]) rtcCommitScene(trees[i]);
    last = f;
  }
  int last = -2;                    // the frame before this one
  void bend(Thing& t, Body& body, int f, int g, float open, const Matrix& now, const Matrix& then, Crew& crew, const View& view) {
    Mesh& m = *meshes[t.mesh];
    const size_t n = m.points.size();
    const P3 *a = (const P3*)t.bends + f * n, *b = (const P3*)t.bends + g * n;
    const Matrix fa = now.facing(), fb = then.facing();
    const int moments = g == f ? 1 : 2, part = 4096;
    t.poses.assign(moments, Matrix());      // two of them: it changes while the shutter is open
    t.facings.assign(moments, Matrix());
    std::mutex lock; float far = 0;
    crew.each((int)((n + part - 1) / part), [&](int k) {
      float most = 0;
      for (size_t i = (size_t)k * part; i < std::min(n, (size_t)(k + 1) * part); i++) {
        t.points[0][i] = now.point(a[i]);
        if (moments == 2) { t.points[1][i] = then.point(mix(a[i], b[i], open)); t.points[2][i] = (t.points[0][i] + t.points[1][i]) * .5f; most = std::max(most, view.dots(t.points[0][i], t.points[1][i])); }
        if (!t.bendNormals) continue;
        const int16_t *p = t.bendNormals + (f * n + i) * 3, *q = t.bendNormals + (g * n + i) * 3;
        const P3 na{(float)p[0], (float)p[1], (float)p[2]}, nb{(float)q[0], (float)q[1], (float)q[2]};
        t.normals[0][i] = unit(fa.turn(na));
        if (moments == 2) { t.normals[1][i] = unit(fb.turn(mix(na, nb, open))); t.normals[2][i] = (t.normals[0][i] + t.normals[1][i]) * .5f; }
      }
      std::lock_guard<std::mutex> l(lock); far = std::max(far, most);
    });
    t.frozen = moments == 2 && far < 10;      // none of its points moves more than ten dots: then the nearest frozen copy is never more than about one dot away
    if (t.frozen || moments == 1) crew.each((int)((n + part - 1) / part), [&](int k) {
      for (int m = 0; m < MOMENTS; m++) for (size_t i = (size_t)k * part; i < std::min(n, (size_t)(k + 1) * part); i++) body.frozen[m][i] = moments == 1 ? t.points[0][i] : mix(t.points[0][i], t.points[1][i], (m + .5f) / MOMENTS);
    });
    if (!t.bendNormals) for (int k = 0; k < (moments == 2 ? 3 : 1); k++) { t.points[k].resize(n); t.normals[k] = roundNormals(t.points[k], m.corners); t.points[k].resize(n + 2); }
    auto give = [&](RTCGeometry to, int slot, const vector<P3>& points) {      // (only what is new to Embree: or it would build the tree anew)
      if (rtcGetGeometryBufferData(to, RTC_BUFFER_TYPE_VERTEX, slot) != points.data()) rtcSetSharedGeometryBuffer(to, RTC_BUFFER_TYPE_VERTEX, slot, RTC_FORMAT_FLOAT3, points.data(), 0, sizeof(P3), n);
      rtcUpdateGeometryBuffer(to, RTC_BUFFER_TYPE_VERTEX, slot);
    };
    rtcSetGeometryTimeStepCount(body.geometry, moments);
    for (int k = 0; k < moments; k++) give(body.geometry, k, t.points[k]);
    give(body.middle, 0, t.points[t.middle()]);
    if (t.frozen || moments == 1) for (int m = 0; m < MOMENTS; m++) give(body.copies[m], 0, body.frozen[m]);
    anyMotion |= moments == 2;
  }

  // ---- what a ray hits

  // The number of the thing that was hit. A geometry has the number of its thing. What is turned into place as it is searched has that of its body, and in the still tree
  // those begin behind all things
  uint32_t behindThings() const { return (uint32_t)things.size() + 1; }      // there can be one body more than there are things
  uint32_t thingAt(const RTCHit16& h, int i) const {
    const uint32_t body = h.instID[0][i], part = h.geomID[i];
    if (body != RTC_INVALID_GEOMETRY_ID) return bodies[body >= behindThings() ? body - behindThings() : body].things[part];
    return part;
  }

  // Surfaces that aren't solid. Rays from the eye stop there, and the painter looks at what is behind as well; only holes let them through. For rays from a
  // mirror that would be too much: they go on by chance. The rays of a dot, and the dots of a block, get evenly spread chances, so it looks even, and the
  // front and the back of a thing draw their lots apart from each other
  static void through(const RTCFilterFunctionNArguments* a) {
    static const int order[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    const Mesh& m = *(const Mesh*)a->geometryUserPtr; const Scene& s = *m.scene;
    for (unsigned i = 0; i < a->N; i++) {
      if (a->valid[i] != -1) continue;
      const uint32_t id = RTCRayN_id(a->ray, a->N, i);
      const float solid = s.solidAt(m, RTCHitN_primID(a->hit, a->N, i), RTCHitN_u(a->hit, a->N, i), RTCHitN_v(a->hit, a->N, i));
      if (RTCRayN_mask(a->ray, a->N, i) & CAMERA) { if (solid < .02f) a->valid[i] = 0; continue; }
      static const float step[4] = {.61803399f, .75487767f, .41421356f, .56984029f};
      const bool back = RTCHitN_Ng_x(a->hit, a->N, i) * RTCRayN_dir_x(a->ray, a->N, i) + RTCHitN_Ng_y(a->hit, a->N, i) * RTCRayN_dir_y(a->ray, a->N, i) + RTCHitN_Ng_z(a->hit, a->N, i) * RTCRayN_dir_z(a->ray, a->N, i) > 0;
      const uint32_t layer = RTCHitN_geomID(a->hit, a->N, i) * 2 + back;
      const float chance = std::fmod((order[(id * (2 * layer + 1) + layer) & 15] + .5f) / 16 + ((id >> 4) + 1) * step[layer & 3], 1.f);
      if (chance >= solid) a->valid[i] = 0;
    }
  }

  float solidAt(const Mesh& m, uint32_t t, float u, float v) const {
    const Material& k = materials[m.materialOf(t)];
    if (k.picture < 0 || !pictures[k.picture].seeThrough || m.uv.empty()) return k.solid;
    const uint32_t* p = &m.corners[t * 3]; const float w = 1 - u - v; float c[4];
    pictures[k.picture].see(w * m.uv[p[0] * 2] + u * m.uv[p[1] * 2] + v * m.uv[p[2] * 2], w * m.uv[p[0] * 2 + 1] + u * m.uv[p[1] * 2 + 1] + v * m.uv[p[2] * 2 + 1], 0, c);
    return k.solid * c[3];
  }
  // Rays of light don't draw lots: they lose a part of their strength at every such surface
  struct Light : RTCRayQueryContext { float strength[N]; };
  static void dimmed(const RTCFilterFunctionNArguments* a) {
    const Mesh& m = *(const Mesh*)a->geometryUserPtr;
    Light& l = *(Light*)a->context;
    for (unsigned i = 0; i < a->N; i++) {
      if (a->valid[i] != -1) continue;
      float& s = l.strength[RTCRayN_id(a->ray, a->N, i)];
      s *= 1 - m.scene->solidAt(m, RTCHitN_primID(a->hit, a->N, i), RTCHitN_u(a->hit, a->N, i), RTCHitN_v(a->hit, a->N, i));
      if (s > .004f) a->valid[i] = 0;
    }
  }

  // Embree follows sixteen rays together only where the processor can. Elsewhere it gets them in twos of eight or fours of four
  template <int K, class All, class Part, class Ask> static void inParts(const I& on, All& all, Ask ask) {
    constexpr size_t rows = sizeof(All) / 64;
    alignas(64) int yes[N]; memcpy(yes, &on, 64);
    for (int from = 0; from < N; from += K) {
      alignas(64) int ok[K]; int some = 0;
      for (int i = 0; i < K; i++) some |= ok[i] = yes[from + i];
      if (!some) continue;
      alignas(64) Part p;
      auto *a = (uint32_t*)&all, *b = (uint32_t*)&p;
      for (size_t r = 0; r < rows; r++) memcpy(b + r * K, a + r * N + from, K * 4);
      ask(ok, p);
      for (size_t r = 0; r < rows; r++) memcpy(a + r * N + from, b + r * K, K * 4);
    }
  }
  void nearest(RTCScene s, const I& on, RTCRayHit16& r, RTCIntersectArguments* a) const {
    if (width == 16) { alignas(64) int ok[N]; memcpy(ok, &on, 64); rtcIntersect16(ok, s, &r, a); }
    else if (width == 8) inParts<8, RTCRayHit16, RTCRayHit8>(on, r, [&](const int* ok, RTCRayHit8& p) { rtcIntersect8(ok, s, &p, a); });
    else inParts<4, RTCRayHit16, RTCRayHit4>(on, r, [&](const int* ok, RTCRayHit4& p) { rtcIntersect4(ok, s, &p, a); });
  }
  void anything(RTCScene s, const I& on, RTCRay16& r, RTCOccludedArguments* a) const {
    if (width == 16) { alignas(64) int ok[N]; memcpy(ok, &on, 64); rtcOccluded16(ok, s, &r, a); }
    else if (width == 8) inParts<8, RTCRay16, RTCRay8>(on, r, [&](const int* ok, RTCRay8& p) { rtcOccluded8(ok, s, &p, a); });
    else inParts<4, RTCRay16, RTCRay4>(on, r, [&](const int* ok, RTCRay4& p) { rtcOccluded4(ok, s, &p, a); });
  }

  static I load_(const uint32_t* p) { I a; memcpy(&a, p, sizeof a); return a; }
  static void aim(RTCRay16& r, const V& from, const V& way, const F& far, const F& time, int sees, const I& lot) {
    store(r.org_x, from.x); store(r.org_y, from.y); store(r.org_z, from.z);
    store(r.dir_x, way.x); store(r.dir_y, way.y); store(r.dir_z, way.z);
    store(r.tnear, all(0)); store(r.tfar, far); store(r.time, time);
    const I see = allInt(sees), none{}; memcpy(r.mask, &see, 64); memcpy(r.id, &lot, 64); memcpy(r.flags, &none, 64);
  }
  // The first thing on the way. Answers where there is one. moment: for a ray from the eye, in which part of the time the shutter is open it goes; -1 for all others
  I find(RTCRayHit16& r, I on, RTCIntersectArguments* a, int moment = -1) const {
    const I none = allInt((int)RTC_INVALID_GEOMETRY_ID);
    memcpy(r.hit.geomID, &none, 64); memcpy(r.hit.instID[0], &none, 64);
    if (used[0]) nearest(trees[0], on, r, a);
    if (used[1]) nearest(trees[1], on, r, a);
    const bool late = moment >= 0 && anyBending; const int one = late ? 4 + moment : 3;
    if (used[one] || (late && used[2])) {      // (Embree leaves the number of the body as it was if the new hit has none: so note what there was, and see what is new)
      const I part = load_(r.hit.geomID), body = load_(r.hit.instID[0]);
      memcpy(r.hit.geomID, &none, 64);
      if (used[one]) nearest(trees[one], on, r, a);
      if (late && used[2]) nearest(trees[2], on, r, a);
      const I now = load_(r.hit.geomID), fresh = now != none, g = pick(fresh, now, part), i = pick(fresh, none, body);
      memcpy(r.hit.geomID, &g, 64); memcpy(r.hit.instID[0], &i, 64);
    }
    return on & (load_(r.hit.geomID) != none);
  }
  // How much of the light gets through: 1 if nothing is on the way
  F through(RTCRay16& r, I on, RTCOccludedArguments* a) const {
    Light l; rtcInitRayQueryContext(&l); store(l.strength, all(1)); a->context = &l;
    I left = on;
    for (int i : {0, 1, 3}) if (used[i] && any(left)) { anything(trees[i], left, r, a); left &= load(r.tfar) >= 0.f; }
    a->context = nullptr;
    return pick(left, load(l.strength), all(0));
  }

  // What is known of the places hit. P: where; way: where the rays go; dot: how wide a dot of the picture is there; soft: how many times smaller a copy of a picture to use
  void look(const RTCRayHit16& r, I on, const V& P, const V& way, const F& time, const F& dot_, float soft, bool eye, Spot& s) const {
    alignas(64) float n[3][N] = {}, flat[3][N] = {}, lift[3][N] = {}, in[3][N] = {}, inFlat[3][N] = {}, first[3][N] = {}, last[3][N] = {}, scale[N], tone[3][N], fine[N] = {}, uv[2][N] = {};
    alignas(64) float color[3][N] = {}, glow[3][N] = {}, metal[N] = {}, rough[N] = {}, solid[N] = {};
    const Material* mats[N] = {}; bool onPicture[N] = {};
    auto put = [](float (*o)[N], int i, P3 p) { o[0][i] = p.x; o[1][i] = p.y; o[2][i] = p.z; };
    bool pictures_ = false;
    for (int i = 0; i < N; i++) {
      scale[i] = 1; tone[0][i] = tone[1][i] = tone[2][i] = 1; s.thing[i] = -1; s.bends[i] = 0;
      if (!on[i]) continue;
      const uint32_t id = thingAt(r.hit, i), tri = r.hit.primID[i];
      const Thing& t = things[id]; const Mesh& m = *meshes[t.mesh];
      const uint32_t* c = &m.corners[tri * 3];
      const float u = r.hit.u[i], v = r.hit.v[i], w[3] = {1 - u - v, u, v};
      const bool moving = t.poses.size() > 1, bent = t.bends != nullptr; const float when = t.frozen ? (std::min(MOMENTS - 1, (int)(time[i] * MOMENTS)) + .5f) / MOMENTS : time[i];
      P3 p[3], q[3];
      for (int k = 0; k < 3; k++) {
        if (!bent) p[k] = m.points[c[k]], q[k] = m.normals[c[k]];
        else if (eye && moving) p[k] = mix(t.points[0][c[k]], t.points[1][c[k]], when), q[k] = mix(t.normals[0][c[k]], t.normals[1][c[k]], when);
        else p[k] = t.points[t.middle()][c[k]], q[k] = t.normals[t.middle()][c[k]];
      }
      const P3 here = p[0] * w[0] + p[1] * w[1] + p[2] * w[2], round = q[0] * w[0] + q[1] * w[1] + q[2] * w[2];
      P3 face = unit(cross(p[1] - p[0], p[2] - p[0]));
      if (dot(face, round) < 0) face = face * -1;
      P3 up;      // Hanika's lift (2021): off the flat triangle, onto the round shape that the corners' facings describe
      for (int k = 0; k < 3; k++) up = up + q[k] * (-std::min(0.f, dot(here - p[k], q[k])) * w[k]);
      s.thing[i] = (int)id; scale[i] = t.scale;
      if (bent) {
        auto on_ = [&](const vector<P3>& a) { return a[c[0]] * w[0] + a[c[1]] * w[1] + a[c[2]] * w[2]; };
        const vector<P3>& a = t.points[t.middle()];
        put(n, i, round); put(flat, i, face); put(lift, i, up); s.bends[i] = -1;
        put(in, i, on_(a)); put(inFlat, i, unit(cross(a[c[1]] - a[c[0]], a[c[2]] - a[c[0]]))); put(first, i, on_(t.points[0])); put(last, i, on_(t.points[moving]));
      } else {
        const Matrix turn = moving ? t.facing(when) : t.facings[0], at = moving ? t.pose(when) : t.poses[0];
        put(n, i, turn.turn(round)); put(flat, i, unit(turn.turn(face))); put(lift, i, at.turn(up));
        put(in, i, here); put(inFlat, i, face); put(first, i, t.poses.front().point(here)); put(last, i, t.poses.back().point(here));
      }
      const Material& a = materials[m.materialOf(tri)];
      mats[i] = &a;
      if (!m.colors.empty()) put(tone, i, m.colors[c[0]] * w[0] + m.colors[c[1]] * w[1] + m.colors[c[2]] * w[2]);
      if (a.picture >= 0 && !m.uv.empty()) {
        pictures_ = onPicture[i] = true;
        for (int k = 0; k < 2; k++) uv[k][i] = m.uv[c[0] * 2 + k] * w[0] + m.uv[c[1] * 2 + k] * w[1] + m.uv[c[2] * 2 + k] * w[2];
        fine[i] = m.fine[tri] - (t.scale == 1 ? 0 : std::log2(t.scale));
      }
    }
    auto get = [](float (*o)[N]) { return V(load(o[0]), load(o[1]), load(o[2])); };
    s.flat = get(flat); s.normal = unit(get(n));
    const I back = dot(s.flat, way) > 0.f;      // seen from behind
    s.flat = pick(back, -s.flat, s.flat); s.normal = pick(back, -s.normal, s.normal);
    s.inside = get(in); s.lifted = pick(s.bends, s.inside, P) + pick(back, V(0.f), get(lift));
    s.insideFlat = get(inFlat); s.opened = get(first); s.closed = get(last); s.scale = load(scale);
    F level = all(0);
    if (pictures_) level = load(fine) + log2Of(dot_ / root(larger(-dot(s.flat, way), .06f))) + soft;
    for (int i = 0; i < N; i++) if (const Material* m = mats[i]) {
      P3 c = m->color; solid[i] = m->solid;
      if (onPicture[i]) {
        const Picture& p = pictures[m->picture]; float o[4];
        p.see(uv[0][i], uv[1][i], level[i] + std::log2((float)p.levels[0].w), o);
        c = c * P3{o[0], o[1], o[2]}; if (p.seeThrough) solid[i] *= std::min(1.f, o[3] * 1.05f);
      }
      put(color, i, c); put(glow, i, m->glow); metal[i] = m->metal; rough[i] = m->rough;
    }
    s.color = get(color) * get(tone); s.glow = get(glow); s.metal = load(metal); s.solid = load(solid); s.rough = clamp(load(rough), .03f, 1);
  }
};
