"""aplicar.py <nr tree>: F5's own ways in and out of the network, in both shader sets, and its recorder in the host. SPDX-License-Identifier: GPL-3.0-only"""
import sys, json, re, pathlib
R = pathlib.Path(sys.argv[1])
def swap(p, pairs):
    t = p.read_text()
    for a, b, n in pairs:
        if t.count(a) != n: sys.exit(f'{p}: {t.count(a)} of {n}: {a[:70]!r}')
        t = t.replace(a, b)
    p.write_text(t)
for a in ('windows/shaders/rdna3', 'linux/shaders/rdna4'):
    S = R / a; M = '#ifdef NR_TEMPORAL_HISTORY'; W = '#if defined(NR_TEMPORAL_HISTORY) || defined(NR_F5_RAW)'
    new = 'nr_prepare_features(out' in (S / 'include/image_input.glsl').read_text()   # 0.1.2's shaders
    swap(S / 'include/fswin_body.glsl', [(M, W, 4 if new else 2)])
    p = S / 'fswin_t.comp'; t = p.read_text(); i = t.index('nr_io_o[p] = nr_io_lo ? nr_ev : nr_od;'); j = t.index('    const vec2 uv=(vec2(pixel)+0.5)/vec2(textureSize(nr_src,0));')
    mid = t[i:j]; assert mid.count(M) == (5 if new else 4), mid.count(M)
    mid = mid.replace(M, W).replace('    const ivec2 extent=imageSize(nr_out0);', '#ifdef NR_F5_RAW\n    const ivec2 extent=ivec2(floatBitsToUint(pc.image_intensity)&0xFFFFu,floatBitsToUint(pc.image_intensity)>>16);\n#else\n    const ivec2 extent=imageSize(nr_out0);\n#endif')
    t = t[:i] + mid + '''#ifdef NR_F5_RAW
    // F5: the network's own four numbers for the pixel, binary16; its blend, Intensity and Style are F5's frame.comp
    { const uint nr_at=2u*uint(pixel.y*extent.x+pixel.x); nr_f5_raw[nr_at]=packHalf2x16(o.xy); nr_f5_raw[nr_at+1u]=packHalf2x16(vec2(o.z,ow)); }
#else
''' + t[j:]
    e = '    imageStore(nr_out1,pixel,vec4(rgb,1.0));\n#endif\n'; assert t.count(e) == 1; t = t.replace(e, e + '#endif   // NR_F5_RAW\n')
    k = t.index('#ifdef NR_TEMPORAL_HISTORY', t.index('#error NR_FUSED_IMAGE_OUTPUT requires fused post blend')); t = t[:k] + '#ifdef NR_F5_RAW\nlayout(set=0,binding=5,std430) writeonly buffer NrF5Raw { uint nr_f5_raw[]; };\n#elif defined(NR_TEMPORAL_HISTORY)' + t[k + len(M):]
    p.write_text(t)
    q = S / 'include/image_input.glsl'
    # 0.1.2 has the features twice: the optimized networks' pre block (NR_SILVER_PRE) keeps a copy of its own in fswin_t.comp
    for q, end in [(q, '    // Each lane keeps its own half' if new else '    // One feature calculation per pixel. Only the 16')] + ([(p, '    // One feature calculation per pixel. Only the 16')] if new else []): swap(q, [('#ifdef NR_EXTERNAL_CONTROL_MASK\n#define NR_MASK_BINDING 6', '''#ifdef NR_F5_RECORD
// F5 (linux/model/frame.comp) brings the features itself: 8 binary16 a pixel of the whole working raster - the picture, the last
// answer where it is now, and in the top byte of the last word how much of the pixel is skin - and noise, 4 binary16 a pixel.
layout(set=0,binding=6,std430) readonly buffer NrF5Record { uint nr_f5_record[]; };
#elif defined(NR_EXTERNAL_CONTROL_MASK)
#define NR_MASK_BINDING 6''', 1),
      ('    const uint sw=pc.image_source_W!=0u?', '''#ifdef NR_F5_RECORD
    float f[16];
    {
        const uint nr_n=y*(gl_NumWorkGroups.x*8u)+x, nr_r=pc.image_source_W+4u*nr_n, nr_z=pc.image_noise_off+2u*nr_n;
        const uvec4 nr_w=uvec4(nr_f5_record[nr_r],nr_f5_record[nr_r+1u],nr_f5_record[nr_r+2u],nr_f5_record[nr_r+3u]);
        const f16vec2 nr_a=unpackFloat2x16(nr_w.x),nr_b=unpackFloat2x16(nr_w.y),nr_c=unpackFloat2x16(nr_w.z);
        const vec3 nr_now=vec3(f16vec3(f16vec3(f16vec3(nr_a,nr_b.x)-f16vec3(0.5))*NR_F16(0.125)));
        const vec3 nr_was=vec3(f16vec3(f16vec3(f16vec3(nr_b.y,nr_c)-f16vec3(0.5))*NR_F16(0.125)));
        const vec2 nr_n01=unpackHalf2x16(nr_noise_u32[nr_z]); const float nr_skin=float(nr_w.w>>24);
        f[0]=nr_n01.x;f[1]=nr_n01.y;f[2]=unpackHalf2x16(nr_noise_u32[nr_z+1u]).x;f[3]=1.0;
        f[4]=nr_now.x;f[5]=nr_now.y;f[6]=nr_now.z;f[7]=nr_was.x;f[8]=nr_was.y;f[9]=nr_was.z;
        f[10]=pc.image_style;f[11]=pc.image_tone+nr_skin*pc.image_noise;f[12]=pc.image_structure+nr_skin*uintBitsToFloat(pc.image_seed);
        f[13]=pc.image_skin;f[14]=pc.image_other;f[15]=0.0;
    }
#else
    const uint sw=pc.image_source_W!=0u?''', 1),
      (end, '#endif   // NR_F5_RECORD\n' + end, 1)])
    j = json.loads((S / 'pipelines.json').read_text()); pre = sorted(k for k in j['pipelines'] if k.startswith('fswinimagepreds32'))
    for k in pre: j['variants']['f5_' + k] = {'base': k, 'add': ['NR_F5_RECORD=1']}
    j['variants']['f5_fswinimagepost32'] = {'base': 'fswinimagepost32', 'add': ['NR_F5_RAW=1']}; (S / 'pipelines.json').write_text(json.dumps(j, indent=1) + '\n')
C = R / 'linux/src/core'
swap(C / 'nr_runtime.hpp', [('    struct Impl;\n    std::unique_ptr<Impl> impl_;', '    friend struct F5Net;   // f5_net.cpp records the network itself\n    struct Impl;\n    std::unique_ptr<Impl> impl_;', 1)])
t = (C / 'nr_runtime.cpp').read_text()
for a, b in (('    if (adapter_rel.empty() || *adapter_rel.begin() == "..")\n        throw std::invalid_argument("adapter shaders must be inside NR root");\n', ''), # F5's kernels lie in its own folder, linked into the root
             ('    s.plan_only = config.plan_only;\n', '    for (size_t i = 0; i + 1 < arguments.size(); ++i) if (arguments[i] == "--spv-dir") impl_->f5_shaders = arguments[i + 1];\n    s.plan_only = config.plan_only;\n'),
             ('struct Runtime::Impl {\n', 'struct Runtime::Impl {\n    std::string f5_shaders;   // the folder of the network\'s kernels as chosen\n')):
    if t.count(a) != 1: sys.exit(f'nr_runtime.cpp: {t.count(a)}: {a[:60]!r}')
    t = t.replace(a, b)
(C / 'nr_runtime.cpp').write_text(t)
h = (C / 'nrvk.hpp').read_text(); i = h.index('#pragma once') + 12; assert h.count('!(sg.requiredSubgroupSizeStages & VK_SHADER_STAGE_COMPUTE_BIT))') == 2
h = h[:i] + '\n#ifndef NR_TEST_ANY_WAVE32\n#define NR_TEST_ANY_WAVE32 0   // test builds only: a driver whose subgroups always have 32 lanes and that offers no size control\n#endif\n' + h[i:].replace('!(sg.requiredSubgroupSizeStages & VK_SHADER_STAGE_COMPUTE_BIT))', '!(NR_TEST_ANY_WAVE32 || (sg.requiredSubgroupSizeStages & VK_SHADER_STAGE_COMPUTE_BIT)))')
(C / 'nrvk.hpp').write_text(h)

# Reuse bottleneck: a frame may leave the blocks at the bottom out. A tile counter counts whole frames, so none may join a pair one side of which can rest.
# And where the value of a layer went that writes straight into its reader's view (NR_UPSVIEW_FOLD): the skin mask is read from it.
swap(C / 'nr_graph.cpp', [
 ('static bool tchain_active() {\n', 'static thread_local bool g_f5_rest = false;   // f5_net.cpp: the bottom of the network being built may rest\nstatic bool tchain_active() {\n', 1),
 ('                        const int vk = ups_key(s.block);\n', '                        const int vk = ups_key(s.block);\n                        f5_moved[x_src(s)] = vk;\n', 1),
 ('            if (!tchain_pair(P.kern, Q.kern)) continue;\n', '            if (!tchain_pair(P.kern, Q.kern) || f5_rests(P, Q)) continue;\n', 1),
 ('arena_joined[size_t(f)] = tchain_pair(disp[size_t(f)].kern, disp[size_t(f) + 1].kern) &&', 'arena_joined[size_t(f)] = tchain_pair(disp[size_t(f)].kern, disp[size_t(f) + 1].kern) && !f5_rests(disp[size_t(f)], disp[size_t(f) + 1]) &&', 1),
 ('struct NrSession {\n', """struct NrSession {
    std::map<int, int> f5_moved;   // key of a value -> the slot its layer writes instead
    bool f5_rests(const Disp& a, const Disp& b) const {
        auto low = [&](const Disp& d) { return d.s && d.s->block >= vit_first && d.s->block <= vit_last; };
        return g_f5_rest && (low(a) || low(b));
    }
""", 1)])

# F5Net::record supplies both edges and composition. Skip the original adapter,
# grading, blit and temporal pipelines, keeping the graph and queue hand-off.
runtime = C / 'nr_runtime.cpp'
t = runtime.read_text()
start = t.index('    const auto adapters = std::filesystem::canonical(')
end = t.index('    timer.mark("adapters");', start)
runtime.write_text(t[:start] + t[end:])

# The installed shader directories are symlinks to files named by content. The
# registry can share a pipeline across presets when bindings and device agree.
# Keep a distinct descriptor set for each caller. Never rewrite an INT4 pipeline:
# the GFX11 shader performs signed expansion itself and GFX12 0.1.2 uses FP8.
swap(C / 'nrvk.hpp', [
    ('#include <fstream>\n', '#include <fstream>\n#include <filesystem>\n#include <unistd.h>\n', 1),
    (' + "|" + spirv_path + "|" +', ' + "|" + std::filesystem::canonical(nr::u8::path(spirv_path)).string() + "|" +', 1),
    ("for (const auto& b : lb) key += char('0' + int(b.descriptorType));",
     'for (const auto& b : lb) key += std::to_string(b.binding) + ":" + std::to_string(int(b.descriptorType)) + ",";', 1),
    ('if (iu4) {', 'if (iu4 && !NR_ARCH_RDNA3) {', 1),
    ('const std::string tmp = pipeline_cache_path + ".tmp";',
     'const std::string tmp = pipeline_cache_path + ".tmp." + std::to_string(getpid());', 1),
    ('            f.write(blob.data(), std::streamsize(bytes));\n            if (!f) return 0;',
     '            f.write(blob.data(), std::streamsize(bytes));\n            f.close();\n'
     '            if (!f) { nr::u8::remove(tmp); return 0; }', 1),
    ('        nr::u8::remove(pipeline_cache_path);\n', '', 1),
])
