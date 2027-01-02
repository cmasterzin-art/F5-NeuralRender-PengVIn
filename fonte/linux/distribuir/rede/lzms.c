// lzms.c: lzms <in> <out>: unpacks a buffer of the Windows Compression API (LZMS), which the .diff files of Model weights sets hold.
// The format: a 24-byte header, then chunks, each packed on its own. Whoever calls it checks the result's CRC32. SPDX-License-Identifier: GPL-3.0-only
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int32_t s32;
enum { OFFSETS = 799, LENGTHS = 54, MOST = 15 };
static u32 offsetBase[OFFSETS + 1], lengthBase[LENGTHS + 1];
static void slots(u32 *to, const u8 *runs, int n, u32 last) { u32 delta = 1, at = 0; int i = 0; for (; n--; ++runs, delta <<= 1) for (int k = *runs; k--;) to[i++] = at += delta; to[i] = last; }
typedef struct { u32 zeros; u64 recent; } Prob;
typedef struct { u32 state, count; Prob p[64]; } Bits;
typedef struct { int n, every, left; u32 freq[OFFSETS]; u8 len[OFFSETS]; u16 sorted[OFFSETS]; u32 first[MOST + 2], index[MOST + 2], count[MOST + 2]; } Code;
typedef struct { const u8 *from, *front, *back; u32 range, code; u64 buf; int have; int bad; } In;
static u32 front16(In *in) { if (in->front + 2 > in->back + 64) in->bad = 1; if (in->bad) return 0; u32 v = in->front[0] | in->front[1] << 8; in->front += 2; return v; }
static u32 bits(In *in, int n) {
  while (in->have < n) { u32 v = 0; if (in->back - 2 >= in->from) { in->back -= 2; v = in->back[0] | in->back[1] << 8; } else if (in->have > 64 - 17) in->bad = 1; in->buf = in->buf << 16 | v; in->have += 16; }
  in->have -= n; return n ? (u32)(in->buf >> in->have & ((1ull << n) - 1)) : 0;
}
static int bit(In *in, Bits *b) {
  Prob *p = &b->p[b->state]; u32 z = p->zeros; z += z == 0; z -= z == 64; b->state = b->state << 1 & (b->count - 1);
  if (!(in->range & 0xffff0000)) { in->range <<= 16; in->code = in->code << 16 | front16(in); }
  const u32 bound = (in->range >> 6) * z; const int one = in->code >= bound;
  if (one) { in->range -= bound; in->code -= bound; b->state |= 1; } else in->range = bound;
  p->zeros += (int)(p->recent >> 63) - one; p->recent = p->recent << 1 | one; return one;
}
static int order(const void *a, const void *b) { u64 x = *(const u64 *)a, y = *(const u64 *)b; return x < y ? -1 : x > y; }
// The canonical code for the frequencies so far; ties go to the lower symbol, and to a symbol before a node
static void build(Code *c) {
  static u64 leaf[OFFSETS]; static u32 node[OFFSETS], parent[OFFSETS], depth[OFFSETS]; const int n = c->n; u32 counts[MOST + 2] = {0}; c->left = c->every; memset(c->len, 0, sizeof c->len);
  for (int i = 0; i < n; ++i) leaf[i] = (u64)c->freq[i] << 16 | i;
  qsort(leaf, n, 8, order);
  if (n == 1) { counts[1] = 1; }
  else {
    int i = 0, b = 0;
    for (int e = 0; e < n - 1; ++e) {
      u32 sum = 0;
      for (int k = 0; k < 2; ++k) if (i < n && (b == e || (leaf[i] >> 16) <= node[b])) sum += leaf[i++] >> 16; else { sum += node[b]; parent[b++] = e; }
      node[e] = sum;
    }
    counts[1] = 2; depth[n - 2] = 0;
    for (int k = n - 3; k >= 0; --k) { u32 d = depth[k] = depth[parent[k]] + 1; if (d >= MOST) { d = MOST; do --d; while (!counts[d]); } --counts[d]; counts[d + 1] += 2; }
  }
  for (int l = MOST, i = 0; l >= 1; --l) for (u32 k = counts[l]; k--;) c->len[leaf[i++] & 0xffff] = l;
  u32 code = 0, at = 0;
  for (int l = 1; l <= MOST; ++l) { code <<= 1; c->first[l] = code; c->index[l] = at; c->count[l] = counts[l]; for (int s = 0; s < n; ++s) if (c->len[s] == l) c->sorted[at++] = s; code += counts[l]; }
}
static void start(Code *c, int n, int every) { c->n = n; c->every = every; for (int i = 0; i < n; ++i) c->freq[i] = 1; build(c); }
static int symbol(In *in, Code *c) {
  u32 v = 0; int s = 0;
  for (int l = 1;; ++l) { if (l > MOST) { in->bad = 1; return 0; } v = v << 1 | bits(in, 1); if (v - c->first[l] < c->count[l]) { s = c->sorted[c->index[l] + v - c->first[l]]; break; } }
  ++c->freq[s]; if (!--c->left) { build(c); for (int i = 0; i < c->n; ++i) c->freq[i] = (c->freq[i] >> 1) + 1; }
  return s;
}
static u32 ranged(In *in, Code *c, const u32 *base) { const int s = symbol(in, c); const u32 d = base[s + 1] - base[s]; return base[s] + bits(in, 31 - __builtin_clz(d)); }
static void fresh(Bits *b, int count) { b->state = 0; b->count = count; for (int i = 0; i < 64; ++i) b->p[i] = (Prob){48, 0x55555555}; }
static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static void unfilter(u8 *d, s32 size) { // the packer makes the addresses in what looks like x86 code absolute
  static s32 last[65536]; s32 near = -1024; if (size <= 17) return;
  for (int i = 0; i < 65536; ++i) last[i] = -65536;
  for (s32 i = 1; i < size - 16; ++i) {
    const u8 *p = d + i; int op = 0, reach = 1023;
    switch (p[0]) {
    case 0x48: if ((p[1] == 0x8b && (p[2] == 5 || p[2] == 13)) || (p[1] == 0x8d && (p[2] & 7) == 5)) op = 3; break;
    case 0x4c: if (p[1] == 0x8d && (p[2] & 7) == 5) op = 3; break;
    case 0xe8: op = 1; reach = 511; break;
    case 0xe9: i += 4; continue;
    case 0xf0: if (p[1] == 0x83 && p[2] == 5) op = 3; break;
    case 0xff: if (p[1] == 0x15) op = 2; break;
    }
    if (!op) continue;
    u8 *t = d + i + op; if (i - near <= reach) { const u32 v = le32(t) - (u32)i; for (int k = 0; k < 4; ++k) t[k] = v >> 8 * k; }
    const u16 target = i + (t[0] | t[1] << 8); i += op + 3; if (i - last[target] <= 65535) near = i; last[target] = i;
  }
}
static int chunk(const u8 *from, size_t packed, u8 *out, size_t size) {
  static Code literal, lzOffset, length, deltaOffset, power; Bits isMatch, isDelta, lzRep, dRep, lzWhich[2], dWhich[2];
  if (packed < 4) return 0;
  In in = {from, from + 4, from + (packed & ~(size_t)1), 0xffffffff, (u32)(from[0] | from[1] << 8) << 16 | from[2] | from[3] << 8, 0, 0, 0};
  int n = 0; while (n < OFFSETS && offsetBase[n] <= size - 1) ++n; if (!n) n = 1;
  start(&literal, 256, 1024); start(&lzOffset, n, 1024); start(&length, LENGTHS, 512); start(&deltaOffset, n, 1024); start(&power, 8, 512);
  fresh(&isMatch, 16); fresh(&isDelta, 32); fresh(&lzRep, 64); fresh(&dRep, 64); for (int i = 0; i < 2; ++i) { fresh(&lzWhich[i], 64); fresh(&dWhich[i], 64); }
  u64 old[2][4] = {{1, 2, 3, 4}, {1, 2, 3, 4}}; int before = 0; // the last three distances of each kind; the one of the item just before is not offered
  for (size_t at = 0; at < size;) {
    if (in.bad) return 0;
    if (!bit(&in, &isMatch)) { out[at++] = symbol(&in, &literal); before = 0; continue; }
    const int delta = bit(&in, &isDelta), skip = before == delta + 1; u64 *o = old[delta], v;
    if (!bit(&in, delta ? &dRep : &lzRep)) { if (delta) { v = (u64)symbol(&in, &power) << 32; v |= ranged(&in, &deltaOffset, offsetBase); } else v = ranged(&in, &lzOffset, offsetBase); o[3] = o[2]; o[2] = o[1]; o[1] = o[0]; }
    else { Bits *w = delta ? dWhich : lzWhich; const int k = !bit(&in, &w[0]) ? 0 : !bit(&in, &w[1]) ? 1 : 2; v = o[k + skip]; o[k + skip] = o[k]; for (int i = k; i > 0; --i) o[i] = o[i - 1]; }
    o[0] = v; before = delta + 1; const u64 len = ranged(&in, &length, lengthBase); if (len > size - at) return 0;
    if (!delta) { if (v > at) return 0; for (u64 i = 0; i < len; ++i, ++at) out[at] = out[at - v]; }
    else { const u64 span = 1ull << (v >> 32), far = (v & 0xffffffff) << (v >> 32); if (far + span > at) return 0; for (u64 i = 0; i < len; ++i, ++at) out[at] = out[at - far] + out[at - span] - out[at - far - span]; }
  }
  unfilter(out, size); return !in.bad;
}
int main(int n, char **a) {
  static const u8 far[] = {9, 0, 9, 7, 10, 15, 15, 20, 20, 30, 33, 40, 42, 45, 60, 73, 80, 85, 95, 105, 6}, len[] = {27, 4, 6, 4, 5, 2, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1};
  slots(offsetBase, far, sizeof far, 0x7fffffff); slots(lengthBase, len, sizeof len, 0x400108ab);
  FILE *f = n == 3 ? fopen(a[1], "rb") : NULL; if (!f) return 2; fseek(f, 0, SEEK_END); const long bytes = ftell(f); rewind(f);
  u8 *in = malloc(bytes + 1); if (!in || bytes < 24 || fread(in, 1, bytes, f) != (size_t)bytes) return 2; fclose(f);
  const u64 total = le32(in + 8) | (u64)le32(in + 12) << 32, most = le32(in + 16) | (u64)le32(in + 20) << 32;
  if (le32(in) != 0xc0e5510a || in[4] != 24 || in[7] != 5 || !total || total > 1u << 30 || !most || most > 1u << 26) { fprintf(stderr, "lzms: not a packed file of this kind\n"); return 3; }
  u8 *out = malloc(total); if (!out) return 2; size_t at = 24;
  for (u64 done = 0; done < total;) {
    const u64 want = total - done < most ? total - done : most; if (at + 4 > (size_t)bytes) return 3; const u32 size = le32(in + at); at += 4; if (size > bytes - at) return 3;
    if (size == want) memcpy(out + done, in + at, want); else if (!chunk(in + at, size, out + done, want)) { fprintf(stderr, "lzms: damaged at %llu\n", (unsigned long long)done); return 3; }
    at += size; done += want;
  }
  f = fopen(a[2], "wb"); return f && fwrite(out, 1, total, f) == total && !fclose(f) ? 0 : 2;
}
