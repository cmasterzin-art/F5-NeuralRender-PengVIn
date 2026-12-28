#pragma once
#include <cstdint>
#include <cstdio>
#include <vector>
#include <zlib.h>
inline void write_png(const char* f, int w, int h, const uint8_t* rgb)
{
    std::vector<uint8_t> raw; for (int y = 0; y < h; ++y) { raw.push_back(0); raw.insert(raw.end(), rgb + size_t(y) * w * 3, rgb + size_t(y + 1) * w * 3); }
    uLongf n = compressBound(raw.size()); std::vector<uint8_t> z(n); compress2(z.data(), &n, raw.data(), raw.size(), 3); FILE* o = fopen(f, "wb"); if (!o) return;
    const auto be = [](uint8_t* p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; };
    const auto chunk = [&](const char* t, const uint8_t* d, uint32_t len) { uint8_t b[4]; be(b, len); fwrite(b, 1, 4, o); fwrite(t, 1, 4, o); if (len) fwrite(d, 1, len, o); uLong c = crc32(0, (const Bytef*) t, 4); if (len) c = crc32(c, d, len); be(b, c); fwrite(b, 1, 4, o); };
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, o); uint8_t i[13] = {}; be(i, w); be(i + 4, h); i[8] = 8; i[9] = 2; chunk("IHDR", i, 13); chunk("IDAT", z.data(), n); chunk("IEND", nullptr, 0); fclose(o);
}
