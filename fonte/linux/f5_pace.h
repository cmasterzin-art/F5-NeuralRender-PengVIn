#pragma once
// Target FPS: how large a part of the size the player chose the network works at, from how long the title's own frames take.
// Nothing of the card or the title here (tests/pace_test.cpp). SPDX-License-Identifier: GPL-3.0-only
#include <algorithm>
#include <cmath>
#include <deque>
#include <numeric>
#include <vector>
namespace F5Pace
{
inline constexpr float kLevels[] { 1.0f, 0.85f, 0.70f }; inline constexpr float kFloor = 0.50f; // a smaller size than that only when the player chose it
inline constexpr float kLeast = 24, kMost = 165;
enum class State { Off, Measuring, Holding, Lowered, Limit, NotTheCard };
class Pace
{
public:
    // Every picture; only a change starts over. slowBuild: a network takes seconds to build (AMD)
    void Configure(float targetFps, float base, bool slowBuild)
    {
        if (!std::isfinite(targetFps) || targetFps <= 0) targetFps = 0;
        if (targetFps == target && base == chosen && slowBuild == slow_) return;
        const unsigned so = changes; *this = {}; changes = so; target = targetFps; chosen = base; slow_ = slowBuild;
    }
    void Frame(double now, double ms)
    {
        if (target <= 0) return;
        if (!(ms > 0) || ms > 250) { Forget(); return; } // a pause, a loading screen
        seen.push_back({ now, ms }); while (seen.front().first < now - 1.5) seen.pop_front();
        if (seen.size() < 10) return;
        // The mean without the slowest few: under V-Sync a median hides every missed refresh until half of them are missed
        std::vector<double> v; v.reserve(seen.size()); for (const auto& s : seen) v.push_back(s.second);
        const size_t n = v.size() - std::max<size_t>(1, v.size() / 20); std::nth_element(v.begin(), v.begin() + n, v.end()); mean = std::accumulate(v.begin(), v.begin() + n, 0.0) / double(n);
        const double goal = 1000.0 / target; late = mean > goal * 1.05; const bool fits = !late; // a cap a little below the target is not for a smaller network to mend
        // Given up on, and then the title runs at quite another pace (back from a throttled background, another scene): worth another try
        otherSince = now < rest && std::fabs(mean - gaveUpMs) > gaveUpMs * 0.15 ? (otherSince == kNever ? now : otherSince) : kNever;
        if (otherSince != kNever && now - otherSince >= 2 && now - gaveUpAt >= std::max(30.0, giveUp / 8)) { rest = otherSince = kNever; lateSince = kNever; }
        lateSince = !late ? kNever : lateSince == kNever ? now : lateSince; fitsSince = !fits ? kNever : fitsSince == kNever ? now : fitsSince;
        if (looked != kNever)
        {
            if (now - looked < (slow_ ? 60 : 5)) return;
            looked = kNever;
            if (late && mean > before * 1.03) { lookWait = std::min(lookWait * 2, 600.0); Move(now, 1); return; } // the size does help: back
            lookWait = 60; if (late) { GiveUp(now); if (level > 0) { Look(now); return; } }
        }
        if (wentUp != kNever && now - wentUp >= 30) { wentUp = kNever; upWait = 10; }
        if (wentDown != kNever && now - wentDown >= (slow_ ? 20 : 5))
        {
            wentDown = kNever;
            if (late && mean > before * 0.97) { GiveUp(now); Move(now, -1); return; } // a smaller network made no difference
            giveUp = 60;
        }
        if (moved != kNever && now - moved < (slow_ ? 60 : 5)) return;
        if (late && now - lateSince >= 2 && now >= rest && level < Last())
        {
            if (wentUp != kNever) { upWait = std::min(upWait * 2, 160.0); wentUp = kNever; }
            before = mean; Move(now, 1); wentDown = now;
        }
        else if (late && level > 0 && wentDown == kNever && now - lateSince >= lookWait) Look(now); // small for a minute and still late: is it still the network?
        else if (fits && level > 0 && now - fitsSince >= upWait) { Move(now, -1); wentUp = now; }
        quiet = now < rest;
    }
    int Level() const { return level; }
    float Scale() const { return At(level); }
    double Fps() const { return mean > 0 ? 1000 / mean : 0; }
    unsigned Changes() const { return changes; }
    State Now() const
    {
        if (target <= 0) return State::Off;
        if (mean <= 0) return State::Measuring;
        if (level == 0) return !late ? State::Holding : quiet ? State::NotTheCard : Last() ? State::Measuring : State::Limit;
        return late && level == Last() ? State::Limit : State::Lowered;
    }

private:
    static constexpr double kNever = -1e300;
    float At(int k) const { return k ? std::max(std::min(chosen, kFloor), chosen * kLevels[k]) : chosen; }
    int Last() const { int k = 0; while (k + 1 < int(std::size(kLevels)) && At(k) - At(k + 1) > 0.005f) ++k; return k; }
    void Forget() { seen.clear(); lateSince = fitsSince = kNever; }
    void GiveUp(double now) { rest = now + giveUp; giveUp = std::min(giveUp * 2, 600.0); gaveUpAt = now; gaveUpMs = mean; otherSince = kNever; }
    void Look(double now) { before = mean; Move(now, -1); looked = now; }
    void Move(double now, int by) { level += by; ++changes; moved = now; quiet = now < rest; Forget(); }
    float target = 0, chosen = 1; bool slow_ = false, late = false, quiet = false; int level = 0; unsigned changes = 0;
    std::deque<std::pair<double, double>> seen; double mean = 0, before = 0, gaveUpMs = 0;
    double lateSince = kNever, fitsSince = kNever, moved = kNever, wentDown = kNever, wentUp = kNever, rest = kNever, upWait = 10, giveUp = 60, looked = kNever, lookWait = 60, gaveUpAt = kNever, otherSince = kNever;
};
}
