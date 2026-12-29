// A look: the numbers that decide how light becomes paint. They come from looks/<name>.json, where each is explained.
#pragma once
#include "files.h"

// A colour in a file: "#e8902f" as a screen shows it, or [r, g, b] as amounts of light (that is what 3D programs use)
static inline P3 colorOf(const Json& j, P3 otherwise = {}) {
  if (j.kind == Json::TEXT) {
    unsigned v;
    if (j.text.size() != 7 || sscanf(j.text.c_str(), "#%6x", &v) != 1) fail("\"" + j.text + "\" is not a colour: write it like \"#e8902f\"");
    return {toLight((v >> 16 & 255) / 255.f), toLight((v >> 8 & 255) / 255.f), toLight((v & 255) / 255.f)};
  }
  return j.three(otherwise);
}

struct Look {
  float exposure = 0;
  float broad = 0;                        // 0: light falls as in nature. 1: broad, as a painter would put it down
  float saturation = 1;
  P3 white{1, 1, 1}, black{0, 0, 0};      // light surfaces lean towards the one, nothing is darker than the other
  float whiteAmount = 0;
  float brush = 0;                        // how much a surface's colour changes from stroke to stroke
  P3 shade{1, 1, 1};                      // the colour of shadows
  float shadeAmount = 0;
  float corners = 0;                      // how dark it gets where things meet
  float rim = 0;                          // light on the edges of things
  float haze = 0, hazeFrom = 0, hazeTo = 200;
  float glow = .05f, beams = 0, highlights = .3f, contrast = 0, vignette = 0, grain = 0;

  void read(const Json& j) {
    auto set = [&](const char* name, float& v) { v = j[name].number(v); };
    set("exposure", exposure); set("broad", broad); set("saturation", saturation); set("white_amount", whiteAmount); set("brush", brush);
    set("shade_amount", shadeAmount); set("corners", corners); set("rim", rim); set("haze", haze); set("haze_from", hazeFrom); set("haze_to", hazeTo);
    set("glow", glow); set("beams", beams); set("highlights", highlights); set("contrast", contrast); set("vignette", vignette); set("grain", grain);
    white = colorOf(j["white"], white); black = colorOf(j["black"], black); shade = colorOf(j["shade"], shade);
  }
};
