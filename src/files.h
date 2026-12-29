// Reading: JSON, raw arrays and pictures. Writing: JPEG and PNG.
#pragma once
#include "simd.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "stb_image.h"
#include "stb_image_write.h"
using std::string;
using std::vector;

[[noreturn]] static inline void fail(const string& why) {
  fprintf(stderr, "filmray stopped: %s\n", why.c_str());
  exit(1);
}
static inline bool isThere(const string& file) {
  FILE* f = fopen(file.c_str(), "rb");
  if (f) fclose(f);
  return f != nullptr;
}
static inline string readText(const string& file) {
  FILE* f = fopen(file.c_str(), "rb");
  if (!f) fail("cannot read " + file);
  string s; char part[65536];
  for (size_t n; (n = fread(part, 1, sizeof part, f)) > 0;) s.append(part, n);
  fclose(f);
  return s;
}

// A value of a JSON file. Asking for something that isn't there gives an empty value, and number(5) then gives 5.
struct Json {
  enum Kind { NOTHING, NUMBER, TEXT, LIST, KEYS } kind = NOTHING;
  double value = 0;
  string text;
  vector<Json> list;
  vector<std::pair<string, Json>> keys;

  const Json& operator[](const char* key) const { for (auto& k : keys) if (k.first == key) return k.second; return none(); }
  const Json& operator[](int i) const { return i >= 0 && i < (int)list.size() ? list[i] : none(); }
  explicit operator bool() const { return kind != NOTHING; }
  float number(float otherwise = 0) const { return kind == NUMBER ? (float)value : otherwise; }
  bool yes(bool otherwise) const { return kind == NUMBER ? value != 0 : otherwise; }
  P3 three(P3 otherwise = {}) const {
    if (kind != LIST || list.size() < 3) return otherwise;
    return {list[0].number(), list[1].number(), list[2].number()};
  }
  static const Json& none() { static const Json n; return n; }

  static Json read(const string& file) {
    const string s = readText(file);
    Reader r{file, s.c_str(), s.c_str()};
    Json j = r.next();
    r.gap();
    if (*r.at) r.bad("something after the end");
    return j;
  }

private:
  struct Reader {
    const string& file; const char *start, *at;
    [[noreturn]] void bad(const char* what) {
      int line = 1;
      for (const char* p = start; p < at; p++) line += *p == '\n';
      fail(file + ", line " + std::to_string(line) + ": " + what);
    }
    void gap() { while (*at == ' ' || *at == '\n' || *at == '\r' || *at == '\t') at++; }
    bool take(char c) { gap(); if (*at != c) return false; at++; return true; }
    Json next() {
      gap();
      Json j;
      if (take('{')) {
        j.kind = KEYS;
        if (take('}')) return j;
        do {
          Json k = next();
          if (k.kind != TEXT || !take(':')) bad("expected \"name\": value");
          j.keys.emplace_back(k.text, next());
        } while (take(','));
        if (!take('}')) bad("expected , or }");
      } else if (take('[')) {
        j.kind = LIST;
        if (take(']')) return j;
        do j.list.push_back(next()); while (take(','));
        if (!take(']')) bad("expected , or ]");
      } else if (take('"')) {
        j.kind = TEXT;
        for (; *at && *at != '"'; at++) {
          if (*at == '\\') { at++; if (*at == 'u') bad("\\u is not understood: write the letter itself"); }
          j.text += *at;
        }
        if (!*at) bad("a text that never ends");
        at++;
      } else if (!strncmp(at, "true", 4)) { j.kind = NUMBER; j.value = 1; at += 4; }
      else if (!strncmp(at, "false", 5)) { j.kind = NUMBER; at += 5; }
      else if (!strncmp(at, "null", 4)) at += 4;
      else {
        char* end;
        j.kind = NUMBER; j.value = strtod(at, &end);
        if (end == at) bad("not a number, a text, a list or an object");
        at = end;
      }
      return j;
    }
  };
};

// A raw array on the disk: just the numbers, one after the other (numpy's tofile). It is mapped, not read, so a long film costs no memory.
struct Raw {
  const char* data = nullptr;
  size_t bytes = 0;
  string file;

  void open(const string& name) {
    file = name;
#ifdef _WIN32
    static vector<string> kept; kept.reserve(100000);
    kept.push_back(readText(name)); data = kept.back().data(); bytes = kept.back().size();
#else
    int f = ::open(name.c_str(), O_RDONLY);
    struct stat s;
    if (f < 0 || fstat(f, &s)) fail("cannot read " + name);
    bytes = s.st_size;
    if (!bytes) fail(name + " is empty");
    void* p = mmap(nullptr, bytes, PROT_READ, MAP_PRIVATE, f, 0);
    close(f);
    if (p == MAP_FAILED) fail("cannot read " + name);
    data = (const char*)p;
#endif
  }
  template <class T> const T* as(size_t count) const {
    if (bytes != count * sizeof(T)) fail(file + " has " + std::to_string(bytes) + " bytes, but the scene needs " + std::to_string(count * sizeof(T)));
    return (const T*)data;
  }
};

// Colours in files are as a screen shows them (sRGB). Light has to be added up in plain amounts.
static inline float toLight(float c) { return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f); }

// A picture that lies on a surface, with smaller and smaller copies, so that far away one look is enough
struct Picture {
  struct Level { int w, h; vector<uint8_t> dots; };
  vector<Level> levels;
  bool seeThrough = false;

  void open(const string& file) {
    int w, h, parts;
    uint8_t* d = stbi_load(file.c_str(), &w, &h, &parts, 4);
    if (!d) fail("cannot read the picture " + file);
    levels.push_back({w, h, vector<uint8_t>(d, d + (size_t)w * h * 4)});
    stbi_image_free(d);
    for (size_t i = 3; i < levels[0].dots.size() && !seeThrough; i += 4) seeThrough = levels[0].dots[i] < 250;
    while (levels.back().w > 1 || levels.back().h > 1) {
      const Level& a = levels.back();
      Level b{std::max(1, a.w / 2), std::max(1, a.h / 2), {}};
      b.dots.resize((size_t)b.w * b.h * 4);
      for (int y = 0; y < b.h; y++) for (int x = 0; x < b.w; x++) for (int c = 0; c < 4; c++) {
        int x0 = std::min(2 * x, a.w - 1), x1 = std::min(2 * x + 1, a.w - 1), y0 = std::min(2 * y, a.h - 1), y1 = std::min(2 * y + 1, a.h - 1);
        auto at = [&](int i, int j) { return (int)a.dots[((size_t)j * a.w + i) * 4 + c]; };
        b.dots[((size_t)y * b.w + x) * 4 + c] = (uint8_t)((at(x0, y0) + at(x1, y0) + at(x0, y1) + at(x1, y1) + 2) / 4);
      }
      levels.push_back(std::move(b));
    }
  }
  // the colour (as light) and how solid it is at u, v; v counts from the bottom, as 3D programs do. level: how much smaller a copy
  void see(float u, float v, float level, float out[4]) const {
    static const vector<float> light = [] { vector<float> t(256); for (int i = 0; i < 256; i++) t[i] = toLight(i / 255.f); return t; }();
    const Level& l = levels[std::min((int)levels.size() - 1, std::max(0, (int)(level + .5f)))];
    u -= std::floor(u); v = 1 - (v - std::floor(v));
    float x = u * l.w - .5f, y = v * l.h - .5f, fx = std::floor(x), fy = std::floor(y);
    int x0 = ((int)fx + l.w) % l.w, y0 = ((int)fy + l.h) % l.h, x1 = (x0 + 1) % l.w, y1 = (y0 + 1) % l.h;
    x -= fx; y -= fy;
    const float part[4] = {(1 - x) * (1 - y), x * (1 - y), (1 - x) * y, x * y};
    const uint8_t* dot[4] = {&l.dots[((size_t)y0 * l.w + x0) * 4], &l.dots[((size_t)y0 * l.w + x1) * 4], &l.dots[((size_t)y1 * l.w + x0) * 4], &l.dots[((size_t)y1 * l.w + x1) * 4]};
    out[0] = out[1] = out[2] = out[3] = 0;
    for (int k = 0; k < 4; k++) { for (int c = 0; c < 3; c++) out[c] += part[k] * light[dot[k][c]]; out[3] += part[k] * dot[k][3] * (1 / 255.f); }
  }
};

// The finished picture. It is written under another name first, so that a stopped run never leaves half a picture behind
static inline void writePicture(const string& file, int w, int h, const uint8_t* dots) {
  const string part = file + ".part";
  const bool png = file.size() > 4 && file.substr(file.size() - 4) == ".png";
  if (png) stbi_write_png_compression_level = 4;
  if (!(png ? stbi_write_png(part.c_str(), w, h, 3, dots, w * 3) : stbi_write_jpg(part.c_str(), w, h, 3, dots, 95))) fail("cannot write " + part);
  remove(file.c_str());
  if (rename(part.c_str(), file.c_str())) fail("cannot write " + file);
}
