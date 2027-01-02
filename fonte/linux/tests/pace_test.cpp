// Target FPS without a card: f5_pace.h fed with frames whose length depends on the level it chose.
#include "f5_pace.h"
#include <array>
#include <cassert>
#include <cmath>
#include <vector>
using namespace F5Pace;
using Cost = std::array<double, 3>;
static void play(Pace& p, double& t, double seconds, Cost ms, std::vector<double>* when = nullptr)
{
    for (const double end = t + seconds; t < end;) { const double d = ms[p.Level()]; t += d / 1000; const unsigned was = p.Changes(); p.Frame(t, d); if (when && p.Changes() != was) when->push_back(t); }
}
static Pace made(float target, float base = 1, bool slow = false) { Pace p; p.Configure(target, base, slow); return p; }
static bool near_(float a, float b) { return std::fabs(a - b) < 1e-4f; }
int main()
{
    { Pace p = made(60); double t = 0; // heavy_scene_goes_down, light_scene_goes_back
      play(p, t, 8, { 20, 15, 12 }); assert(p.Level() == 1 && p.Now() == State::Lowered);
      play(p, t, 15, { 12, 10, 9 }); assert(p.Level() == 0 && p.Now() == State::Holding); assert(std::fabs(p.Fps() - 1000. / 12) < 1); }
    { Pace p = made(60); double t = 0; play(p, t, 300, { 20, 16.67, 12 }); assert(p.Changes() >= 3 && p.Changes() <= 10); } // no_ping_pong
    { Pace p = made(60); double t = 0; play(p, t, 120, { 25, 25, 25 }); assert(p.Level() == 0 && p.Now() == State::NotTheCard && p.Changes() >= 2 && p.Changes() <= 4); } // cpu_limit_gives_quality_back
    { Pace p = made(60); double t = 0; play(p, t, 60, { 50, 45, 41 }); assert(p.Level() == 2 && p.Now() == State::Limit && p.Changes() == 2); } // out_of_reach
    { Pace p = made(60); double t = 0; for (int k = 0; k < 20; ++k) { play(p, t, 3, { 14, 12, 10 }); t += 2; p.Frame(t, 2000); } assert(p.Level() == 0 && p.Changes() == 0); } // long_frames_are_ignored
    { Pace p = made(0); double t = 0; play(p, t, 60, { 50, 45, 41 }); assert(p.Level() == 0 && p.Now() == State::Off && near_(p.Scale(), 1)); } // off
    { Pace p = made(60, 1, true); double t = 0; std::vector<double> at; play(p, t, 300, { 50, 45, 41 }, &at); assert(at.size() >= 2); for (size_t k = 1; k < at.size(); ++k) assert(at[k] - at[k - 1] >= 60); } // slow_build
    { Pace p = made(60); double t = 0; play(p, t, 8, { 20, 15, 12 }); assert(p.Level() == 1); p.Configure(60, 1, false); assert(p.Level() == 1); p.Configure(30, 1, false); assert(p.Level() == 0 && p.Now() == State::Measuring); } // reconfigure
    { Pace p = made(60); double t = 0; play(p, t, 20, { 30, 25, 20 }); assert(p.Level() == 2); play(p, t, 60, { 17.2, 17.2, 17.2 }); assert(p.Level() == 0); } // cap_just_below_the_target
    { Pace p = made(60); double t = 0; play(p, t, 20, { 30, 25, 20 }); assert(p.Level() == 2); play(p, t, 100, { 20, 20, 20 }); assert(p.Level() == 0 && p.Now() == State::NotTheCard); } // heavy_then_cpu_limited
    { Pace p = made(60); double t = 0; play(p, t, 900, { 50, 45, 41 }); assert(p.Changes() <= 14); } // the looks upwards at the limit grow rare
    { Pace p = made(60); double t = 0, done = 0, shown = 0; const double v = 1000. / 60; const Cost cost { 23, 18.5, 15 }; // vsync_hides_nothing: a queue, and each picture shown at a refresh
      while (t < 30) { done += cost[p.Level()]; const double at = std::max(shown + v, std::ceil(done / v - 1e-6) * v); done = std::max(done, at - 2 * v); t += (at - shown) / 1000; p.Frame(t, at - shown); shown = at; } assert(p.Changes() > 0 && p.Level() > 0); }
    { Pace p = made(60); double t = 0; play(p, t, 250, { 33.3, 33.3, 33.3 }); assert(p.Now() == State::NotTheCard); play(p, t, 30, { 20, 15, 12 }); assert(p.Level() == 1); } // a_throttled_background_is_forgotten
    const auto scales = [](float base, std::array<float, 3> want) { Pace p = made(60, base); double t = 0; assert(near_(p.Scale(), want[0])); float low = p.Scale(); for (int k = 0; k < 1200; ++k) { t += .05; p.Frame(t, 50 - 5 * p.Level()); if (p.Level() == 1) assert(near_(p.Scale(), want[1])); low = p.Scale(); } assert(near_(low, want[2])); return p.Changes(); };
    assert(scales(.99f, { .99f, .8415f, .693f }) == 2); assert(scales(.67f, { .67f, .5695f, .5f }) == 2); assert(scales(.40f, { .4f, .4f, .4f }) == 0); // scales
    assert(scales(.55f, { .55f, .5f, .5f }) == 1); // two levels of one size are one
}
