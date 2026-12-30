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
  uint64_t record = 0, scene = 0; // frame.comp's record of the field (4 words a pixel) and the picture on its way in and out (2 words a pixel)
  uint64_t vit = 0, vitWords = 0; // what the blocks at the bottom of the network leave: it changes slowest, and may serve two frames
  uint64_t skin = 0; unsigned skinOrder = 0; int cols = 0, rows = 0; // the numbers the skin mask is read from (those of the last block of 256 channels, 256 a token of 16x16 pixels), where each tile of 4x4 tokens lies
  uint64_t noise = 0;             // in the tables, behind what the host fills in: 2 words a pixel of the field, made on the card

  const Net::Model &net;

  Planner(const Net::Model &model, int w, int h) : valid{w, h}, net(model) {
    field = {side(w), side(h)};
    if (field.h % (4 * align(h)) == 0 && field.w % (4 * align(w)) == 0) field.w += align(w);
    lv[0] = field;
    for (int k = 1; k < 7; ++k) lv[k] = {up((lv[k - 1].w + 1) / 2, 4), up((lv[k - 1].h + 1) / 2, 4)};
    if (lv[1].w % 8 || lv[1].h % 8) throw std::runtime_error("this size is too small for the network");
    layout();
    noise = tables.size();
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
  unsigned table(const std::vector<int> &v) { const unsigned at = unsigned(tables.size()); for (int x : v) tables.push_back(uint32_t(x)); while (tables.size() % 4) tables.push_back(0); return at; }
  unsigned gather(const Order &a, const Order &b) { std::vector<int> v; v.reserve(b.size()); for (int x : b.t) v.push_back(x < 0 ? -1 : a.inv[x]); return table(v); }
  unsigned halved(const Order &a, const Order &b) { // of each tile of a, its 2x2 cells in the half raster b
    std::vector<int> v; v.reserve(4 * a.size());
    for (int x : a.t) for (int k = 0; k < 4; ++k) v.push_back(x < 0 ? -1 : b.pos((x % (a.w / 4) * 4) / 2 + k % 2, (x / (a.w / 4) * 4) / 2 + k / 2));
    return table(v);
  }
  unsigned blob(Kind kind, int at, int K, int N, unsigned size) { const unsigned p = weights; blobs.push_back({kind, p, unsigned(at), unsigned(K), unsigned(N)}); weights += (size + 3) & ~3u; return p; }
  unsigned mat(const Net::Mat &m) { return blob(Weights, m.at, m.K, m.L, m.K * m.L / 4); }
  unsigned gains(int at, int L) { return blob(Gains, at, L, 0, L / 2); }
  uint64_t region(uint64_t n) { const uint64_t at = work; work += (n + 255) & ~255ull; return at; }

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
    const int count = net.count, post = count - 1; std::vector<Order> od(count); Order flat[7]; std::vector<uint64_t> bytes(count);
    auto kind = [&](int b) { return net.blocks[b].kind; };
    auto down = [&](int b) { return kind(b) == Net::Pre || kind(b) == Net::Down; };
    for (int k = 1; k < 7; ++k) flat[k] = Order(lv[k], {0, 0}, false);
    for (int b = 0; b < count; ++b) { // the decoder's first tokens go straight into the windows of the block after it
      const auto &B = net.blocks[b], &S = kind(b) == Net::Decoder ? net.blocks[b + 1] : B; od[b] = kind(b) == Net::Vit ? flat[6] : Order(lv[B.level], {S.sx, S.sy}, true); bytes[b] = uint64_t(od[b].size()) * 16 * B.L;
    }
    uint64_t skips = 0, state = 0, y8 = 0, y16 = 0, qkv = 0, ctx = 0, big = 0, parents = 0, pooled = 0;
    for (int b = 0; b < count; ++b) {
      const int L = net.blocks[b].L; const uint64_t n = bytes[b], padded = kind(b) == Net::Vit ? uint64_t(up(od[b].size() * 16, 32)) * L : n;
      if (down(b)) skips += (n / 4 + 255) & ~255ull;
      if (b != post) state = std::max(state, bytes[b == 0 ? 1 : b] / 4);
      if (L > 128) { y8 = std::max(y8, n / 4); ctx = std::max(ctx, n / 4); qkv = std::max(qkv, padded * 3 / 4); big = std::max(big, n); } // smaller blocks keep theirs in registers
      if (kind(b) == Net::Up && L == 256) y16 = n / 2;
      if (kind(b) == Net::Down) pooled = std::max(pooled, uint64_t(flat[net.blocks[b].level + 1].size()) * 16 * L / 4);
      if (kind(b) == Net::Decoder || kind(b) == Net::Up) parents = std::max(parents, uint64_t(od[b - 1].size()) * 16 * L / 2);
    }
    qkv = std::max({qkv, big + 256 + std::max(big / 4, pooled), bytes[post] / 16}); ctx = std::max(ctx, parents);
    const uint64_t SKIPS = region(skips), X[2] = {region(state), region(state)}, Y8 = region(y8), Y16 = region(y16), QKV = region(qkv), CTX = region(ctx);
    const uint64_t H1 = QKV, H2 = QKV + ((big + 255) & ~255ull), PAR = CTX, OUT = QKV;
    record = region(uint64_t(field.w) * field.h * 4); scene = region(uint64_t(valid.w) * valid.h * 2 + marks());

    std::vector<uint64_t> skipAt(count); uint64_t cur = X[0], at = SKIPS; const Order *x = nullptr;
    auto name = [](auto... v) { std::string s; ((s += [](auto k) { if constexpr (std::is_same_v<decltype(k), int>) return std::to_string(k); else return std::string(k); }(v)), ...); return s; };
    auto zero = [&](int b, uint64_t where, int k, uint64_t words) { // a pool that does not reach the whole raster leaves zeros
      if (lv[k - 1].w / 2 != lv[k].w || lv[k - 1].h / 2 != lv[k].h) steps.push_back({b, -1, unsigned(words), 1, 0, {{Work, where}}});
    };
    for (int b = 0; b < count; ++b) {
      const auto &B = net.blocks[b]; const Net::Mat *m = B.mm; const int L = B.L, H = L / 32; const unsigned N = od[b].size(); const uint64_t nxt = cur == X[0] ? X[1] : X[0];
      if (B.kind == Net::Decoder) {
        run(b, "p1024_512_h_16", x->size(), 16, {{"X", cur}, {"W", mat(m[0])}, {"Y16", PAR}});
        run(b, "up512", N, 1, {{"X", PAR}, {"PI", halved(od[b], *x)}, {"S", skipAt[B.skip]}, {"SI", gather(od[B.skip], od[b])}, {"GU", gains(B.up, 512)}, {"Y", nxt}}); cur = nxt; x = &od[b]; continue;
      }
      if (B.kind == Net::Up && L == 128) { skin = cur; skinOrder = table(od[b - 1].inv); cols = lv[4].w; rows = lv[4].h; steps.push_back({b, -3, 0, 0, 0, {}}); }
      const unsigned sc = blob(Copy, B.scale, H, 0, H);
      if (B.kind == Net::Vit) {
        const uint64_t n = N * 16;
        run(b, "p1024_4096_vit_8", N, 128, {{"X", cur}, {"W", mat(m[0])}, {"Y", H1}});
        run(b, "p4096_1024_res0_s8_8", N, 32, {{"X", H1}, {"W", mat(m[1])}, {"G", gains(m[1].gain, L)}, {"S", cur}, {"Y", Y8}});
        run(b, "p1024_3072_h_norm", N, 96, {{"X", Y8}, {"W", mat(m[2])}, {"Y", QKV}, {"SC", sc}, {"N", n}});
        run(b, "vit", (N + 3) / 4, 32, {{"X", QKV}, {"Y", CTX}, {"N", n}});
        run(b, "p1024_1024_res0_s8_8", N, 32, {{"X", CTX}, {"W", mat(m[3])}, {"G", gains(m[3].gain, L)}, {"S", Y8}, {"Y", nxt}}); cur = nxt; vit = cur; vitWords = n * L / 4; continue;
      }
      const unsigned bias = blob(Bias, B.bias, H * 4096, 0, H * 2048);
      auto attend = [&](unsigned tiles) { run(b, "attn64", tiles / 4 * H, 1, {{"X", QKV}, {"B", bias}, {"Y", CTX}, {"Weights", 0}, {"Heads", H}}); };
      if (L == 512) {
        const bool same = x && *x == od[b]; const unsigned xi = same ? 0 : gather(*x, od[b]);
        if (same) run(b, "p512_512_h_8", N, H, {{"X", cur}, {"W", mat(m[0])}, {"Y", H2}}); else run(b, "p512_512_h_x_8", N, H, {{"X", cur}, {"XI", xi}, {"W", mat(m[0])}, {"Y", H2}});
        run(b, "p64_2048_g8_act_8", N, 64, {{"X", H2}, {"W", mat(m[1])}, {"Y", H1}}); run(b, "p256_512_g8_h_8", N, H, {{"X", H1}, {"W", mat(m[2])}, {"Y", H2}});
        const unsigned w = mat(m[3]), g = gains(m[3].gain, L);
        if (same) run(b, "p512_512_res0_s8_8", N, H, {{"X", H2}, {"W", w}, {"G", g}, {"S", cur}, {"Y", Y8}}); else run(b, "p512_512_res0_s8x_8", N, H, {{"X", H2}, {"W", w}, {"G", g}, {"S", cur}, {"SI", xi}, {"Y", Y8}});
        run(b, "p512_1536_h_norm", N, 3 * H, {{"X", Y8}, {"W", mat(m[4])}, {"Y", QKV}, {"SC", sc}}); attend(N); const unsigned p = mat(m[5]), pg = gains(m[5].gain, L);
        if (B.kind == Net::Down) {
          skipAt[b] = at; zero(b, H2, 6, flat[6].size() * 16ull * L / 4);
          run(b, "p512_512_res0_rows_s8_8_pool", N, H, {{"X", CTX}, {"W", p}, {"G", pg}, {"S", Y8}, {"Y", at}, {"YP", H2}, {"YI", halved(od[b], flat[6])}}); at += (bytes[b] / 4 + 255) & ~255ull;
          run(b, "p512_1024_h_8", flat[6].size(), 32, {{"X", H2}, {"W", mat(m[6])}, {"Y", nxt}}); x = &flat[6];
        } else { run(b, "p512_512_res0_rows_s8_8", N, H, {{"X", CTX}, {"W", p}, {"G", pg}, {"S", Y8}, {"Y", nxt}}); x = &od[b]; }
        cur = nxt; continue;
      }
      // 32 to 256 channels
      const bool parent = B.kind == Net::Up || B.kind == Net::Post, fused = L <= 128, first = b == 0; const int k0 = first || (parent && b != post) ? 1 : 0, ff = L > 32 ? 3 : 2; const Net::Mat *f = m + k0;
      unsigned pi = 0, si = 0, gu = 0, gm = 0, xi = 0, s = 0; std::string src = "gather";
      if (first) { src = "features"; std::vector<int> v; const int tw = field.w / 4; for (int t : od[b].t) v.push_back(t < 0 ? -1 : t % tw | t / tw << 16); xi = table(v); gu = blob(Halves16, m[0].at, 16, 32, 256); }
      else if (parent) {
        src = b == post ? "main" : "up"; s = B.skip; pi = halved(od[b], *x); si = gather(od[s], od[b]); gu = gains(B.up, L);
        if (b == post) gm = gains(B.main, L); else run(b, name("p", 2 * L, "_", L, "_h_16"), x->size(), 2 * L <= 128 ? 1 : H, {{"X", cur}, {"W", mat(m[0])}, {"Y16", PAR}});
      } else xi = gather(*x, od[b]);
      const Net::Mat &q = f[ff], &p = f[ff + 1]; const unsigned rs = gains(f[ff - 1].gain, L), pg = gains(p.gain, L);
      if (fused) { // one launch per block; the weights lie one behind the other
        const unsigned w = mat(f[0]); for (int k = 1; k <= ff + 1; ++k) mat(f[k]);
        std::vector<std::pair<const char *, uint64_t>> a{{"X", first ? record : parent && b != post ? PAR : cur}, {"W", w}, {"G", rs}, {"SC", sc}, {"B", bias}, {"GP", pg}};
        if (parent) a.insert(a.end(), {{"PI", pi}, {"S", skipAt[s]}, {"SI", si}, {"GU", gu}}); else a.push_back({"XI", xi});
        if (first) a.insert(a.end(), {{"N", 0}, {"P", uint64_t(field.w)}, {"C", 0}, {"GU", gu}});
        if (b == post) {
          std::vector<int> v; const int tw = field.w / 4; for (int t : od[b].t) v.push_back(t < 0 ? -1 : t % tw | t / tw << 16); const unsigned at = table(v);
          a.insert(a.end(), {{"GM", gm}, {"O", OUT}, {"HW", blob(Copy, net.headAt, 128, 0, 128)}}); run(b, "swin32_main_head", N / 4, 1, a); steps.push_back({b, -2, N, 1, 0, {{Work, OUT}, {Table, at}}});
        } else if (down(b)) {
          const int k = B.level + 1; const uint64_t to = first ? nxt : H2; skipAt[b] = at; zero(b, to, k, flat[k].size() * 16ull * L / 4);
          a.insert(a.end(), {{"Y", at}, {"YP", to}, {"YI", halved(od[b], flat[k])}}); at += (bytes[b] / 4 + 255) & ~255ull; run(b, name("swin", L, "_", src.c_str(), "_8_pool"), N / 4, 1, a); x = &flat[k];
          if (!first) run(b, name("p", L, "_", 2 * L, "_h_8"), x->size(), 1, {{"X", to}, {"W", mat(f[ff + 2])}, {"Y", nxt}});
        } else { a.push_back({"Y", nxt}); run(b, name("swin", L, "_", src.c_str(), "_8"), N / 4, 1, a); x = &od[b]; }
        cur = nxt; continue;
      }
      if (parent) { run(b, "up256", N, 1, {{"X", PAR}, {"PI", pi}, {"S", skipAt[s]}, {"SI", si}, {"GU", gu}, {"Y", nxt}, {"Y16", Y16}}); run(b, "p256_1024_act_8", N, 4 * H, {{"X", nxt}, {"W", mat(f[0])}, {"Y", H1}}); }
      else run(b, "p256_1024_act_x_8", N, 4 * H, {{"X", cur}, {"XI", xi}, {"W", mat(f[0])}, {"Y", H1}});
      run(b, "p128_256_g8_h_8", N, H, {{"X", H1}, {"W", mat(f[1])}, {"Y", H2}});
      if (parent) run(b, "p256_256_res16_s16_8", N, H, {{"X", H2}, {"W", mat(f[2])}, {"G", rs}, {"S", Y16}, {"Y", Y8}}); else run(b, "p256_256_res16_s8x_8", N, H, {{"X", H2}, {"W", mat(f[2])}, {"G", rs}, {"S", cur}, {"SI", xi}, {"Y", Y8}});
      run(b, "p256_768_h_norm", N, 3 * H, {{"X", Y8}, {"W", mat(q)}, {"Y", QKV}, {"SC", sc}}); attend(N); const unsigned pw = mat(p);
      if (down(b)) {
        const int k = B.level + 1; skipAt[b] = at; zero(b, H2, k, flat[k].size() * 16ull * L / 4);
        run(b, "p256_256_res16_rows_s8_8_pool", N, H, {{"X", CTX}, {"W", pw}, {"G", pg}, {"S", Y8}, {"Y", at}, {"YP", H2}, {"YI", halved(od[b], flat[k])}}); at += (bytes[b] / 4 + 255) & ~255ull;
        run(b, "p256_512_h_8", flat[k].size(), 2 * H, {{"X", H2}, {"W", mat(f[ff + 2])}, {"Y", nxt}}); x = &flat[k];
      } else { run(b, "p256_256_res16_rows_s8_8", N, H, {{"X", CTX}, {"W", pw}, {"G", pg}, {"S", Y8}, {"Y", nxt}}); x = &od[b]; }
      cur = nxt;
    }
    if (at > SKIPS + skips) throw std::logic_error("skips");
  }
};
