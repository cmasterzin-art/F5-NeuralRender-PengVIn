// Shared by Detail and its final stability pass. Coordinates are in pixel units.
// SPDX-License-Identifier: GPL-3.0-only
struct Track {
  vec2 offset;
  ivec2 pixel;
  bool valid;
};

Track trackSurface(sampler2D guides, ivec2 p, ivec2 size, float light) {
  const ivec2 raster = textureSize(guides, 0);
  if (raster == size) {
    const vec3 g = texelFetch(guides, p, 0).xyz;
    return Track(g.xy, p, g.z >= 0.);
  }
  // Choose a real vector, never the average across a silhouette. Only the
  // selected surface owns the age. Prefer coverage, then matching luminance.
  const vec2 ratio = vec2(size) / vec2(raster);
  const vec2 at = (vec2(p) + .5) / ratio - .5;
  const ivec2 base = ivec2(floor(at));
  const vec2 f = fract(at);
  float best = 0.;
  Track result = Track(vec2(0.), ivec2(0), false);
  for (int y = 0; y <= 1; ++y) for (int x = 0; x <= 1; ++x) {
    const ivec2 q = clamp(base + ivec2(x, y), ivec2(0), raster - 1);
    const vec4 g = texelFetch(guides, q, 0);
    const float area = (x == 0 ? 1. - f.x : f.x) * (y == 0 ? 1. - f.y : f.y);
    const float diff = g.w - light;
    const float likelihood = area / (1. + 48. * diff * diff);
    if (g.z >= 0. && area > .025 && likelihood > best) {
      best = likelihood;
      result = Track(g.xy * ratio, q, true);
    }
  }
  return result;
}
