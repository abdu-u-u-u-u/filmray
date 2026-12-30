// filmray: draws a 3D film on an ordinary processor.
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_FAILURE_USERMSG
#include "finish.h"
#include <chrono>
#include <map>
#include <filesystem>

static const char* HELP = R"(filmray draws a 3D film on an ordinary processor.

  filmray <film folder> <picture folder> [frames] [options]

frames     all (if you say nothing), 12, 0-89 or 0-89:10 (every tenth); several with spaces between them
--size WxH      another size, such as 540x960 for a quick look
--rays A-B      rays for a dot where paint changes a little, and at edges (4-16)
--threads N     how many threads work (all of the processor's)
--part K/N      only every Nth frame, starting with the Kth: so that N computers can share a film
--for S         stop after S seconds; run it again and it goes on where it was
--still         no motion blur
--no-bounce     no light from one surface to the next (faster)
--full          the most rays for every dot, to see what the quick way leaves out (slow)
--again         draw pictures that are there already
--png           PNG instead of JPEG
--time          say what took how long
)";

typedef std::chrono::steady_clock Clock;
static double since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

static string home() {
  const char* h = getenv("FILMRAY_HOME");
#ifdef FILMRAY_HOME
  return h ? h : FILMRAY_HOME;
#else
  return h ? h : ".";
#endif
}

// "look" and "sky" can be a name ("dusk": the file skies/dusk.json), or an object, which may start from a name: {"like": "dusk", "clouds": 0}
static Json named(const Json& j, const string& folder, const char* otherwise, const string& film) {
  const string name = j.kind == Json::TEXT ? j.text : j["like"] ? j["like"].text : j.kind == Json::KEYS ? "" : otherwise;
  Json r; r.kind = Json::KEYS;
  if (!name.empty()) {
    const string own = film + name + ".json", ours = home() + "/" + folder + "/" + name + ".json";
    if (!isThere(own) && !isThere(ours)) fail("there is no " + own + " and no " + ours);
    r = Json::read(isThere(own) ? own : ours);
  }
  for (auto& k : j.keys) { bool old = false; for (auto& e : r.keys) if (e.first == k.first) e.second = k.second, old = true; if (!old) r.keys.push_back(k); }
  return r;
}

// A second pair of hands writes the pictures, so that the next frame needn't wait for the disk
struct Writer {
  std::thread t; std::mutex m; std::condition_variable c; vector<std::pair<string, vector<uint8_t>>> todo; int w, h; bool stop = false, busy = false;
  Writer(int w_, int h_) : w(w_), h(h_) {
    t = std::thread([this] {
      for (;;) {
        std::unique_lock<std::mutex> l(m); c.wait(l, [&] { return stop || !todo.empty(); });
        if (todo.empty()) return;
        auto job = std::move(todo.front()); todo.erase(todo.begin()); busy = true; l.unlock();
        writePicture(job.first, w, h, job.second.data());
        l.lock(); busy = false; c.notify_all();
      }
    });
  }
  void add(const string& file, const vector<uint8_t>& dots) { std::unique_lock<std::mutex> l(m); c.wait(l, [&] { return todo.size() < 3; }); todo.emplace_back(file, dots); c.notify_all(); }
  ~Writer() { { std::unique_lock<std::mutex> l(m); stop = true; } c.notify_all(); t.join(); }
};

int main(int argc, char** argv) {
  vector<string> words; string size, ending = ".jpg"; int threads = (int)std::thread::hardware_concurrency(), part = 0, parts = 1, few = 4, many = 16; double most = 1e18; bool still = false, bounce = true, full = false, again = false, timing = false;
  for (int i = 1; i < argc; i++) {
    const string a = argv[i];
    auto next = [&] { if (++i >= argc) fail(a + " needs something after it"); return string(argv[i]); };
    if (a == "--help" || a == "-h") { fputs(HELP, stdout); return 0; }
    else if (a == "--size") size = next();
    else if (a == "--rays") { if (sscanf(next().c_str(), "%d-%d", &few, &many) != 2 || few < 1 || many < few || many > 64) fail("--rays needs two numbers such as 4-16"); }
    else if (a == "--threads") threads = std::max(1, atoi(next().c_str()));
    else if (a == "--part") { if (sscanf(next().c_str(), "%d/%d", &part, &parts) != 2 || part < 1 || part > parts) fail("--part needs something like 2/8"); part--; }
    else if (a == "--for") most = atof(next().c_str()) * 1000;
    else if (a == "--still") still = true;
    else if (a == "--no-bounce") bounce = false;
    else if (a == "--full") full = true;
    else if (a == "--again") again = true;
    else if (a == "--png") ending = ".png";
    else if (a == "--time") timing = true;
    else if (a.size() > 1 && a[0] == '-' && !isdigit(a[1])) fail("what is " + a + "? filmray --help says what there is");
    else words.push_back(a);
  }
  if (words.size() < 2) { fputs(HELP, stdout); return words.empty() ? 0 : 1; }
  threads = std::max(1, threads); many = many / few * few;
  const string dir = words[0] + "/", out = words[1] + "/";
  auto began = Clock::now();
  const Json film = Json::read(dir + "film.json");
  int W = (int)film["size"][0].number(1080), H = (int)film["size"][1].number(1920);
  if (!size.empty() && sscanf(size.c_str(), "%dx%d", &W, &H) != 2) fail("--size needs something like 540x960");
  if (W < 16 || H < 16 || W > 16384 || H > 16384) fail("a picture of " + std::to_string(W) + " x " + std::to_string(H) + " dots? It needs at least 16 and at most 16384 each way");

  Crew crew(threads);
  Scene scene; scene.open(dir, film, threads);
  const int frames = scene.frames; const float fps = film["fps"].number(30), shutter = still ? 0 : film["shutter"].number(.5f);
  if (film["camera"].kind != Json::TEXT) fail("film.json has no \"camera\"");
  const float* camera = Scene::array<float>(dir, film["camera"], (size_t)frames * 13);

  // the shots: from which frame on each one goes, and what is special in it
  struct Part { int from; Json own; }; vector<Part> shots;
  for (auto& j : film["shots"].list) shots.push_back({(int)j["from"].number(), j});
  if (shots.empty() || shots[0].from > 0) shots.insert(shots.begin(), {0, Json()});

  vector<int> todo;
  if (words.size() == 2) words.push_back("all");
  for (size_t i = 2; i < words.size(); i++) {
    int a = 0, b = frames - 1, step = 1;
    if (words[i] != "all") { const int n = sscanf(words[i].c_str(), "%d-%d:%d", &a, &b, &step); if (n < 1) fail("which frames are \"" + words[i] + "\"?"); if (n == 1) b = a; if (a < 0 || b >= frames || step < 1) fail("the film has the frames 0 to " + std::to_string(frames - 1) + ", not " + words[i]); }
    for (int f = a; f <= b; f += step) todo.push_back(f);
  }
  std::sort(todo.begin(), todo.end()); todo.erase(std::unique(todo.begin(), todo.end()), todo.end());
  { std::error_code e; std::filesystem::create_directories(out, e); if (e) fail("cannot make the folder " + out + ": " + e.message()); }

  Look look; Sky sky; Painter painter(W, H, crew, scene, sky, look); painter.few = few; painter.many = many; painter.bounce = bounce; painter.full = full; painter.spread(); Finish finish(painter); Writer writer(W, H);
  std::map<string, double> spent; vector<string> order;
  auto watch = [&](const char* name, auto work) { auto t = Clock::now(); work(); if (!spent.count(name)) order.push_back(name); spent[name] += since(t); };
  size_t triangles = 0; for (auto& t : scene.things) triangles += scene.meshes[t.mesh]->triangles();
  printf("%zu things, %zu triangles, %d frames of %d x %d, %d threads; ready in %.1f s\n", scene.things.size(), triangles, frames, W, H, threads, since(began) / 1000); fflush(stdout);

  int shotNow = -1, drawn = 0, there = 0; double total = 0; const float *sunFile = nullptr; vector<const float*> lampFiles; Look base; Sky plain;
  began = Clock::now();
  for (size_t n = 0; n < todo.size(); n++) {
    const int f = todo[n];
    if ((int)(n % parts) != part) continue;
    char name[32]; snprintf(name, sizeof name, "%05d", f); const string file = out + name + ending;
    if (!again && isThere(file)) { there++; continue; }
    if (since(began) > most) { printf("time is up: run it again and it goes on from here\n"); break; }
    auto t0 = Clock::now();

    int s = 0; while (s + 1 < (int)shots.size() && shots[s + 1].from <= f) s++;
    const int end = s + 1 < (int)shots.size() ? shots[s + 1].from : frames;
    if (s != shotNow) {
      shotNow = s; const Json& own = shots[s].own; auto of = [&](const char* k) -> const Json& { return own[k] ? own[k] : film[k]; };
      base = Look(); base.read(named(of("look"), "looks", "painted", dir));
      const Json k = named(of("sky"), "skies", "day", dir); plain = Sky(); plain.read(k, dir);
      const Json& sun = of("sun") ? of("sun") : k["sun"]; plain.readSun(sun);
      sunFile = sun["moves"].kind == Json::TEXT ? Scene::array<float>(dir, sun["moves"], (size_t)frames * 6) : nullptr;
      painter.lamps.clear(); lampFiles.clear();
      for (auto& l : of("lamps").list) {
        Lamp a; a.at = l["at"].three(); a.light = colorOf(l["color"], {1, 1, 1}) * l["watts"].number(100); a.radius = std::max(1e-4f, l["radius"].number(.05f));
        if (l["aim"]) { a.aim = unit(l["aim"].three({0, 0, -1})); const float half = l["angle"].number(45) * (float)M_PI / 360; a.outer = std::cos(half); a.inner = std::cos(half * (1 - l["soft"].number(.15f))); }
        a.flat = l["flat"].yes(false);
        painter.lamps.push_back(a); lampFiles.push_back(l["moves"].kind == Json::TEXT ? Scene::array<float>(dir, l["moves"], (size_t)frames * 6) : nullptr);
      }
    }
    // the light of this frame. More exposure is the same as more light everywhere
    look = base; sky = plain; const float ex = painter.exposure = std::exp2(base.exposure);
    if (sunFile) { const float* q = sunFile + (size_t)f * 6; sky.toSun = unit({q[0], q[1], q[2]}); sky.sunLight = {q[3], q[4], q[5]}; }
    sky.sunLight = sky.sunLight * ex; sky.around = sky.around * ex; for (auto& o : sky.onto) o = o * ex; sky.cloudLight = sky.cloudLight * ex; sky.cloudShade = sky.cloudShade * ex;
    if (ex != 1) { for (auto& t : sky.table) for (auto& c : t) c = c * ex; for (auto& l : sky.picture) for (auto& v : l.dots) v *= ex; }
    const vector<Lamp> kept = painter.lamps;
    for (size_t i = 0; i < kept.size(); i++) { Lamp& a = painter.lamps[i]; if (lampFiles[i]) { const float* q = lampFiles[i] + (size_t)f * 6; a.at = {q[0], q[1], q[2]}; a.light = {q[3], q[4], q[5]}; } a.light = a.light * ex; }
    painter.clock = f / fps;

    // where things go next: towards the next frame, or at the end of a shot on from the last one
    const int other = shutter <= 0 || end - shots[s].from < 2 ? f : f + 1 < end ? f + 1 : f - 1; const float go = other > f ? shutter : -shutter;
    const float *a = camera + (size_t)f * 13, *b = camera + (size_t)other * 13;
    const Matrix now = Matrix::from(a), then = other == f ? now : between(Pose(now), Pose(Matrix::from(b)), go);
    auto eye = [](const Matrix& m) { return Eye{unit(m.column(0)), unit(m.column(1)), unit(m.column(2)), m.place()}; };
    painter.aim(eye(now), eye(then), std::tan(std::max(.1f, std::min(170.f, a[12])) * (float)M_PI / 360));
    watch("moving things", [&] { scene.frame(f, other, go, crew, {painter.middle, painter.perDot, W, H}); });
    painter.draw(watch); finish.draw(f, watch);
    watch("waiting for the disk", [&] { writer.add(file, finish.dots); });
    painter.lamps = kept;
    drawn++; const double ms = since(t0); total += ms;
    const double all = (double)painter.dotsMany + painter.dotsFew + painter.dotsOne;
    printf("frame %d: %.0f ms (one ray for %.0f%% of the dots, a few for %.0f%%, many for %.0f%%)\n", f, ms, 100 * painter.dotsOne / all, 100 * painter.dotsFew / all, 100 * painter.dotsMany / all); fflush(stdout);
  }
  if (there) printf("%d were there already\n", there);
  if (drawn) { printf("%d pictures, %.0f ms each\n", drawn, total / drawn); if (timing) for (auto& k : order) printf("  %-22s %6.1f ms\n", k.c_str(), spent[k] / drawn); }
}
