// SPDX-License-Identifier: GPL-3.0-only
// The network laid out for a picture of any size: index tables, working memory and the list of launches. The rules of the sizes and windows follow
// DLSSNR-AMD (MIT, nr_native_plan.cpp) and OpenDLSS-NR (MIT, docs/network.md), which were checked against NVIDIA's own library.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "net_plan.h"

struct Planner {
  enum Space { Work, Table, Weight, Control, Number };
  struct Arg { Space space; uint64_t at; }; // words from the start of the space; a number as it is
  // kernel -3: the skin mask; -1: zero `gx` words at a[0]; -2: frame.comp's last step for gx tiles, a = {numbers, tiles}
  struct Step { int block, kernel; unsigned gx, gy, warps; std::vector<Arg> a; };
  enum Kind { Weights, Gains, Floats16, Copy, Bias, Halves16 };
  struct Blob { Kind kind; unsigned to, from, K, N; };
  struct Size { int w, h; };

  Size valid, field, lv[7];
  std::vector<Step> steps; std::vector<uint32_t> tables; std::vector<Blob> blobs;
  uint64_t work = 0; unsigned weights = 0;
  uint64_t record = 0, scene = 0; // frame.comp's record of the field (4 words a pixel) and, 2 words a pixel, what its steps before the network hand each other, then the pass's new answer;
  uint64_t next = 0;              // the same place. It lies first, with the marks behind it, and holds nothing while the network runs; the pictures themselves are read and written where they are
  uint64_t noise = 0;             // 2 words a pixel of the field, made on the card before every run (on AMD it stays): the first block alone reads it
  uint64_t vit = 0, vitWords = 0; // what the blocks at the bottom of the network leave: it changes slowest, and may serve two frames
  uint64_t skin = 0; unsigned skinOrder = 0; int cols = 0, rows = 0; // the numbers the skin mask is read from (those of the last block of 256 channels, 256 a token of 16x16 pixels), where each tile of 4x4 tokens lies

  const Net::Model &net;

  Planner(const Net::Model &model, int w, int h) : valid{w, h}, net(model) {
    field = {side(w), side(h)};
    if (field.h % (4 * align(h)) == 0 && field.w % (4 * align(w)) == 0) field.w += align(w);
    lv[0] = field;
    for (int k = 1; k < 7; ++k) lv[k] = {up((lv[k - 1].w + 1) / 2, 4), up((lv[k - 1].h + 1) / 2, 4)};
    if (lv[1].w % 8 || lv[1].h % 8) throw std::runtime_error("this size is too small for the network");
    layout();
  }

  // F5's AMD network (linux/amd) lays its own tensors out: only what frame.comp works on is planned here.
  Planner(int w, int h, int fieldW, int fieldH, int tokensW, int tokensH) : valid{w, h}, field{fieldW, fieldH}, net(Net::small) {
    auto region = [&](uint64_t n) { const uint64_t at = work; work += (n + 255) & ~255ull; return at; };
    scene = region(uint64_t(w) * h * 2 + marks()); next = scene /* the answer takes the place of the numbers it is made from, pixel by pixel */; record = region(uint64_t(field.w) * field.h * 4); noise = region(uint64_t(field.w) * field.h * 2); cols = tokensW; rows = tokensH;
  }

  uint64_t marks() const { return uint64_t(valid.w / 8 + 1) * (valid.h / 8 + 1); } // frame.comp, mark()
private:
  static int up(int n, int a) { return (n + a - 1) / a * a; }
  int align(int n) const { // a power of two for every halving that really halves; the small network's library doubles it where the first half is odd in tiles
    int count = 0;
    for (int k = 0, s = n; k < 6; ++k) { const int half = up((s + 1) / 2, 4); count += half < s; if (!k && half % 8 && net.doubles) ++count; s = half; }
    return 1 << count;
  }
  int side(int n) const { return std::max(320, up(n, align(n))); }
  // Raster tile of each tile of a w x h raster in the order of 8x8 windows that start `s` tiles outside it; -1: outside.
  struct Order {
    std::vector<int> t, inv; int w, h;
    Order() = default;
    Order(Size r, Size s, bool all) : w(r.w), h(r.h) {
      const int m = w / 4, l = h / 4; inv.assign(size_t(m) * l, -1);
      for (int wy = 0; wy < (l + s.h + 1) / 2; ++wy) for (int wx = 0; wx < (m + s.w + 1) / 2; ++wx) for (int k = 0; k < 4; ++k) {
        const int x = wx * 2 + (k & 1) - s.w, y = wy * 2 + (k >> 1) - s.h, v = x >= 0 && x < m && y >= 0 && y < l ? y * m + x : -1;
        if (v >= 0) inv[v] = int(t.size()); if (v >= 0 || all) t.push_back(v);
      }
    }
    int pos(int x, int y) const { return inv[y / 4 * (w / 4) + x / 4] * 16 + y % 4 * 4 + x % 4; }
    unsigned size() const { return unsigned(t.size()); }
    bool operator==(const Order &o) const { return t == o.t && w == o.w; }
  };
  std::map<std::vector<int>, unsigned> made; // the blocks of one size repeat each other's
  unsigned table(const std::vector<int> &v) { const unsigned at = unsigned(tables.size()); if (const auto [i, fresh] = made.try_emplace(v, at); !fresh) return i->second; for (int x : v) tables.push_back(uint32_t(x)); while (tables.size() % 4) tables.push_back(0); return at; }
  unsigned gather(const Order &a, const Order &b) { std::vector<int> v; v.reserve(b.size()); for (int x : b.t) v.push_back(x < 0 ? -1 : a.inv[x]); return table(v); }
  unsigned halved(const Order &a, const Order &b) { // of each tile of a, its 2x2 cells in the half raster b
    std::vector<int> v; v.reserve(4 * a.size());
    for (int x : a.t) for (int k = 0; k < 4; ++k) v.push_back(x < 0 ? -1 : b.pos((x % (a.w / 4) * 4) / 2 + k % 2, (x / (a.w / 4) * 4) / 2 + k / 2));
    return table(v);
  }
  unsigned blob(Kind kind, int at, int K, int N, unsigned size) { const unsigned p = weights; blobs.push_back({kind, p, unsigned(at), unsigned(K), unsigned(N)}); weights += (size + 3) & ~3u; return p; }
  unsigned mat(const Net::Mat &m) { return blob(Weights, m.at, m.K, m.L, m.K * m.L / 4); }
  unsigned gains(int at, int L) { return blob(Gains, at, L, 0, L / 2); }
  // A tensor of the run. Until the last step is known its place is its number, above the 40 bits of an offset into it; then place() lays every one
  // over those that hold nothing by then. Moments: 0 ahead of the network, k + 1 step k, steps + 1 behind it.
  struct Tensor { uint64_t words, at; std::vector<std::pair<size_t, size_t>> lives; };
  std::vector<Tensor> tensors;
  uint64_t tensor(uint64_t n) { tensors.push_back({(n + 255) & ~255ull, 0, {}}); return uint64_t(tensors.size() - 1) << 40; }
  void place() {
    const size_t end = steps.size() + 1; auto of = [&](uint64_t at) -> Tensor & { return tensors[at >> 40]; };
    auto use = [&](uint64_t at, size_t when) { auto &l = of(at).lives; if (l.empty()) l.push_back({when, when}); l[0].first = std::min(l[0].first, when); l[0].second = std::max(l[0].second, when); };
    size_t bottom = end, first = 0, last = 0;
    for (size_t i = 0; i < steps.size(); ++i) {
      for (auto &a : steps[i].a) if (a.space == Work) use(a.at, i + 1);
      if (steps[i].kernel == -3) use(skin, i + 1); if (steps[i].kernel == -2) last = i + 1;
      if (steps[i].block == 0) first = i + 1; if (net.blocks[steps[i].block].kind == Net::Vit) bottom = std::min(bottom, i + 1);
    }
    use(vit, bottom); // brought back there when the bottom rests
    of(record).lives = {{0, end}}; of(scene).lives = {{0, 0}, {last, end}}; of(noise).lives = {{0, first}};
    auto meet = [](const Tensor &a, const Tensor &b) { for (auto &x : a.lives) for (auto &y : b.lives) if (x.first <= y.second && y.first <= x.second) return true; return false; };
    auto lay = [&](auto &&ahead) { // each at the lowest place that is free for as long as it lives
      std::vector<size_t> order; for (size_t i = 0; i < tensors.size(); ++i) if (!tensors[i].lives.empty()) order.push_back(i);
      std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return a != b && (a == scene >> 40 || (b != scene >> 40 && ahead(tensors[a], tensors[b]))); });
      uint64_t top = 0; std::vector<const Tensor *> put;
      for (size_t i : order) {
        auto &t = tensors[i]; std::vector<std::pair<uint64_t, uint64_t>> taken; for (auto *o : put) if (meet(t, *o)) taken.push_back({o->at, o->at + o->words});
        std::sort(taken.begin(), taken.end()); t.at = 0; for (auto &[from, to] : taken) { if (from >= t.at + t.words) break; t.at = std::max(t.at, to); }
        put.push_back(&t); top = std::max(top, t.at + t.words);
      }
      return top;
    };
    auto large = [](const Tensor &a, const Tensor &b) { return a.words > b.words; }; auto early = [](const Tensor &a, const Tensor &b) { return a.lives[0].first < b.lives[0].first; };
    auto lasting = [](const Tensor &a, const Tensor &b) { return a.lives.back().second - a.lives[0].first > b.lives.back().second - b.lives[0].first; };
    const uint64_t a = lay(large), b = lay(early), c = lay(lasting); if (const uint64_t least = std::min({a, b, c}); c != least) { if (a == least) lay(large); else lay(early); }
    work = std::min({a, b, c});
    auto settle = [&](uint64_t &at) { at = of(at).at + (at & ((1ull << 40) - 1)); };
    for (auto &s : steps) for (auto &x : s.a) if (x.space == Work) settle(x.at);
    for (uint64_t *x : {&record, &scene, &next, &noise, &vit, &skin}) settle(*x);
    tensors = {}; made = {};
  }

  void run(int b, const std::string &name, unsigned gx, unsigned gy, const std::vector<std::pair<const char *, uint64_t>> &given) {
    for (int k = 0; k < int(std::size(Net::kernels)); ++k) {
      if (name != Net::kernels[k].name) continue;
      Step s{b, k, gx, gy, unsigned(Net::kernels[k].warps), {}}; size_t used = 0;
      for (const char *p = Net::kernels[k].params; *p;) {
        const char *colon = strchr(p, ':'); const std::string key(p, colon); bool found = false;
        for (auto &[n, at] : given) if (key == n) { s.a.push_back({colon[1] == 't' ? Work : colon[1] == 'c' ? Table : colon[1] == 'w' ? Weight : colon[1] == 's' ? Control : Number, at}); found = true; ++used; break; }
        if (!found) throw std::logic_error(name + " wants " + key);
        p = colon + 2; if (*p) ++p;
      }
      if (used != given.size()) throw std::logic_error(name + " takes fewer arguments");
      steps.push_back(std::move(s)); return;
    }
    throw std::logic_error("no kernel " + name);
  }

  void layout() {
    const int count = net.count, post = count - 1; std::vector<Order> od(count); Order flat[7];
    auto kind = [&](int b) { return net.blocks[b].kind; };
    auto down = [&](int b) { return kind(b) == Net::Pre || kind(b) == Net::Down; };
    for (int k = 1; k < 7; ++k) flat[k] = Order(lv[k], {0, 0}, false);
    for (int b = 0; b < count; ++b) { // the decoder's first tokens go straight into the windows of the block after it
      const auto &B = net.blocks[b], &S = kind(b) == Net::Decoder ? net.blocks[b + 1] : B; od[b] = kind(b) == Net::Vit ? flat[6] : Order(lv[B.level], {S.sx, S.sy}, true);
    }
    record = tensor(uint64_t(field.w) * field.h * 4); scene = next = tensor(uint64_t(valid.w) * valid.h * 2 + marks()); noise = tensor(uint64_t(field.w) * field.h * 2);

    std::vector<uint64_t> skipAt(count); uint64_t cur = 0; const Order *x = nullptr;
    auto name = [](auto... v) { std::string s; ((s += [](auto k) { if constexpr (std::is_same_v<decltype(k), int>) return std::to_string(k); else return std::string(k); }(v)), ...); return s; };
    auto zero = [&](int b, uint64_t where, int k, uint64_t words) { // a pool that does not reach the whole raster leaves zeros
      if (lv[k - 1].w / 2 != lv[k].w || lv[k - 1].h / 2 != lv[k].h) steps.push_back({b, -1, unsigned(words), 1, 0, {{Work, where}}});
    };
    for (int b = 0; b < count; ++b) {
      const auto &B = net.blocks[b]; const Net::Mat *m = B.mm; const int L = B.L, H = L / 32; const unsigned N = od[b].size(); 
      // Of this block: one byte a number unless it says otherwise. Attention at the bottom takes whole groups of 64 tokens.
      const uint64_t one = uint64_t(B.kind == Net::Vit ? up(N, 4) : N) * 4 * L, nxt = tensor(down(b) ? uint64_t(flat[B.level + 1].size()) * 4 * net.blocks[b + 1].L : one);
      auto halves = [&] { return tensor(uint64_t(x->size()) * 8 * L); }; // the parents' half of the channels, binary16
      auto pool = [&] { return tensor(uint64_t(flat[B.level + 1].size()) * 4 * L); };
      if (B.kind == Net::Decoder) {
        const uint64_t PAR = halves(); run(b, "p1024_512_h_16", x->size(), 16, {{"X", cur}, {"W", mat(m[0])}, {"Y16", PAR}});
        run(b, "up512", N, 1, {{"X", PAR}, {"PI", halved(od[b], *x)}, {"S", skipAt[B.skip]}, {"SI", gather(od[B.skip], od[b])}, {"GU", gains(B.up, 512)}, {"Y", nxt}}); cur = nxt; x = &od[b]; continue;
      }
      if (B.kind == Net::Up && L == 128) { skin = cur; skinOrder = table(od[b - 1].inv); cols = lv[4].w; rows = lv[4].h; steps.push_back({b, -3, 0, 0, 0, {}}); }
      const unsigned sc = blob(Copy, B.scale, H, 0, H);
      if (B.kind == Net::Vit) {
        const uint64_t n = N * 16, H1 = tensor(4 * one), Y8 = tensor(one), QKV = tensor(3 * one), CTX = tensor(one);
        run(b, "p1024_4096_vit_8", N, 128, {{"X", cur}, {"W", mat(m[0])}, {"Y", H1}});
        run(b, "p4096_1024_res0_s8_8", N, 32, {{"X", H1}, {"W", mat(m[1])}, {"G", gains(m[1].gain, L)}, {"S", cur}, {"Y", Y8}});
        run(b, "p1024_3072_h_norm", N, 96, {{"X", Y8}, {"W", mat(m[2])}, {"Y", QKV}, {"SC", sc}, {"N", n}});
        run(b, "vit", (N + 3) / 4, 32, {{"X", QKV}, {"Y", CTX}, {"N", n}});
        run(b, "p1024_1024_res0_s8_8", N, 32, {{"X", CTX}, {"W", mat(m[3])}, {"G", gains(m[3].gain, L)}, {"S", Y8}, {"Y", nxt}}); cur = nxt; vit = cur; vitWords = n * L / 4; continue;
      }
      const unsigned bias = blob(Bias, B.bias, H * 4096, 0, H * 2048);
      const bool split = L > 128; const uint64_t H1 = split ? tensor(4 * one) : 0, H2 = split ? tensor(one) : 0, Y8 = split ? tensor(one) : 0, QKV = split ? tensor(3 * one) : 0, CTX = split ? tensor(one) : 0; // smaller blocks keep theirs in registers
      auto attend = [&](unsigned tiles) { run(b, "attn64", tiles / 4 * H, 1, {{"X", QKV}, {"B", bias}, {"Y", CTX}, {"Weights", 0}, {"Heads", H}}); };
      if (L == 512) {
        const bool same = x && *x == od[b]; const unsigned xi = same ? 0 : gather(*x, od[b]);
        if (same) run(b, "p512_512_h_8", N, H, {{"X", cur}, {"W", mat(m[0])}, {"Y", H2}}); else run(b, "p512_512_h_x_8", N, H, {{"X", cur}, {"XI", xi}, {"W", mat(m[0])}, {"Y", H2}});
        run(b, "p64_2048_g8_act_8", N, 64, {{"X", H2}, {"W", mat(m[1])}, {"Y", H1}}); run(b, "p256_512_g8_h_8", N, H, {{"X", H1}, {"W", mat(m[2])}, {"Y", H2}});
        const unsigned w = mat(m[3]), g = gains(m[3].gain, L);
        if (same) run(b, "p512_512_res0_s8_8", N, H, {{"X", H2}, {"W", w}, {"G", g}, {"S", cur}, {"Y", Y8}}); else run(b, "p512_512_res0_s8x_8", N, H, {{"X", H2}, {"W", w}, {"G", g}, {"S", cur}, {"SI", xi}, {"Y", Y8}});
        run(b, "p512_1536_h_norm", N, 3 * H, {{"X", Y8}, {"W", mat(m[4])}, {"Y", QKV}, {"SC", sc}}); attend(N); const unsigned p = mat(m[5]), pg = gains(m[5].gain, L);
        if (B.kind == Net::Down) {
          const uint64_t at = skipAt[b] = tensor(one), HP = pool(); zero(b, HP, 6, flat[6].size() * 16ull * L / 4);
          run(b, "p512_512_res0_rows_s8_8_pool", N, H, {{"X", CTX}, {"W", p}, {"G", pg}, {"S", Y8}, {"Y", at}, {"YP", HP}, {"YI", halved(od[b], flat[6])}});
          run(b, "p512_1024_h_8", flat[6].size(), 32, {{"X", HP}, {"W", mat(m[6])}, {"Y", nxt}}); x = &flat[6];
        } else { run(b, "p512_512_res0_rows_s8_8", N, H, {{"X", CTX}, {"W", p}, {"G", pg}, {"S", Y8}, {"Y", nxt}}); x = &od[b]; }
        cur = nxt; continue;
      }
      // 32 to 256 channels
      const bool parent = B.kind == Net::Up || B.kind == Net::Post, fused = L <= 128, first = b == 0; const int k0 = first || (parent && b != post) ? 1 : 0, ff = L > 32 ? 3 : 2; const Net::Mat *f = m + k0;
      uint64_t PAR = 0; unsigned pi = 0, si = 0, gu = 0, gm = 0, xi = 0, s = 0; std::string src = "gather";
      if (first) { src = "features"; std::vector<int> v; const int tw = field.w / 4; for (int t : od[b].t) v.push_back(t < 0 ? -1 : t % tw | t / tw << 16); xi = table(v); gu = blob(Halves16, m[0].at, 16, 32, 256); }
      else if (parent) {
        src = b == post ? "main" : "up"; s = B.skip; pi = halved(od[b], *x); si = gather(od[s], od[b]); gu = gains(B.up, L);
        if (b == post) gm = gains(B.main, L); else run(b, name("p", 2 * L, "_", L, "_h_16"), x->size(), 2 * L <= 128 ? 1 : H, {{"X", cur}, {"W", mat(m[0])}, {"Y16", PAR = halves()}});
      } else xi = gather(*x, od[b]);
      const Net::Mat &q = f[ff], &p = f[ff + 1]; const unsigned rs = gains(f[ff - 1].gain, L), pg = gains(p.gain, L);
      if (fused) { // one launch per block; the weights lie one behind the other
        const unsigned w = mat(f[0]); for (int k = 1; k <= ff + 1; ++k) mat(f[k]);
        std::vector<std::pair<const char *, uint64_t>> a{{"X", first ? record : parent && b != post ? PAR : cur}, {"W", w}, {"G", rs}, {"SC", sc}, {"B", bias}, {"GP", pg}};
        if (parent) a.insert(a.end(), {{"PI", pi}, {"S", skipAt[s]}, {"SI", si}, {"GU", gu}}); else a.push_back({"XI", xi});
        if (first) a.insert(a.end(), {{"N", 0}, {"P", uint64_t(field.w)}, {"C", 0}, {"GU", gu}});
        if (b == post) {
          std::vector<int> v; const int tw = field.w / 4; for (int t : od[b].t) v.push_back(t < 0 ? -1 : t % tw | t / tw << 16); const unsigned at = table(v);
          const uint64_t OUT = tensor(uint64_t(N) * 32); a.insert(a.end(), {{"GM", gm}, {"O", OUT}, {"HW", blob(Copy, net.headAt, 128, 0, 128)}}); run(b, "swin32_main_head", N / 4, 1, a); steps.push_back({b, -2, N, 1, 0, {{Work, OUT}, {Table, at}}});
        } else if (down(b)) {
          const int k = B.level + 1; const uint64_t to = first ? nxt : pool(), at = skipAt[b] = tensor(one); zero(b, to, k, flat[k].size() * 16ull * L / 4);
          a.insert(a.end(), {{"Y", at}, {"YP", to}, {"YI", halved(od[b], flat[k])}}); run(b, name("swin", L, "_", src.c_str(), "_8_pool"), N / 4, 1, a); x = &flat[k];
          if (!first) run(b, name("p", L, "_", 2 * L, "_h_8"), x->size(), 1, {{"X", to}, {"W", mat(f[ff + 2])}, {"Y", nxt}});
        } else { a.push_back({"Y", nxt}); run(b, name("swin", L, "_", src.c_str(), "_8"), N / 4, 1, a); x = &od[b]; }
        cur = nxt; continue;
      }
      const uint64_t Y16 = parent ? tensor(2 * one) : 0;
      if (parent) { run(b, "up256", N, 1, {{"X", PAR}, {"PI", pi}, {"S", skipAt[s]}, {"SI", si}, {"GU", gu}, {"Y", nxt}, {"Y16", Y16}}); run(b, "p256_1024_act_8", N, 4 * H, {{"X", nxt}, {"W", mat(f[0])}, {"Y", H1}}); }
      else run(b, "p256_1024_act_x_8", N, 4 * H, {{"X", cur}, {"XI", xi}, {"W", mat(f[0])}, {"Y", H1}});
      run(b, "p128_256_g8_h_8", N, H, {{"X", H1}, {"W", mat(f[1])}, {"Y", H2}});
      if (parent) run(b, "p256_256_res16_s16_8", N, H, {{"X", H2}, {"W", mat(f[2])}, {"G", rs}, {"S", Y16}, {"Y", Y8}}); else run(b, "p256_256_res16_s8x_8", N, H, {{"X", H2}, {"W", mat(f[2])}, {"G", rs}, {"S", cur}, {"SI", xi}, {"Y", Y8}});
      run(b, "p256_768_h_norm", N, 3 * H, {{"X", Y8}, {"W", mat(q)}, {"Y", QKV}, {"SC", sc}}); attend(N); const unsigned pw = mat(p);
      if (down(b)) {
        const int k = B.level + 1; const uint64_t at = skipAt[b] = tensor(one), HP = pool(); zero(b, HP, k, flat[k].size() * 16ull * L / 4);
        run(b, "p256_256_res16_rows_s8_8_pool", N, H, {{"X", CTX}, {"W", pw}, {"G", pg}, {"S", Y8}, {"Y", at}, {"YP", HP}, {"YI", halved(od[b], flat[k])}});
        run(b, "p256_512_h_8", flat[k].size(), 2 * H, {{"X", HP}, {"W", mat(f[ff + 2])}, {"Y", nxt}}); x = &flat[k];
      } else { run(b, "p256_256_res16_rows_s8_8", N, H, {{"X", CTX}, {"W", pw}, {"G", pg}, {"S", Y8}, {"Y", nxt}}); x = &od[b]; }
      cur = nxt;
    }
    place();
  }
};
