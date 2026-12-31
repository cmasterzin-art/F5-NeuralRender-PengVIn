// See f5_net.h. One translation unit with DLSSNR-AMD's host (MIT), whose graph, weights and pipelines it runs; what that host does around the
// network (its pictures, history, motion and compose) is not used. SPDX-License-Identifier: GPL-3.0-only
#include "nr_runtime.cpp"
#include "f5_net.h"
#ifndef NR_ARCH_RDNA3
#define NR_ARCH_RDNA3 0
#endif
namespace nr
{
struct F5Net
{
    std::unique_ptr<Runtime> runtime; nrvk::Kernel pre, post; std::string shaders, preName; uint32_t w = 0, h = 0;
    std::vector<int> disp;      // the dispatch behind every step, -1: a step of the host's own
    size_t skin = 0, first = 0, last = 0; // the step that reads the skin mask's numbers; the bottom's steps [first, last)
    VkBuffer tokens {}; uint64_t tokensAt = 0, tokenBytes = 0;
    struct Kept { VkBuffer from; uint64_t at, bytes; }; std::vector<Kept> kept; uint64_t keeps = 0;
    F5NetShape shape {};
    void loose() { for (auto* k : { &pre, &post }) { if (k->device) k->destroy(); *k = {}; } }
    ~F5Net() { loose(); }

    NrSession& s() const { return runtime->impl_->session; }
    // where the values of the element format lie: on RDNA3 as binary16 in the twin arena, at the same element
    VkBuffer arena() const { const auto it = s().ctx.fp16_twin.find(s().act.handle); return it == s().ctx.fp16_twin.end() ? s().act.handle : it->second; }
    static constexpr uint64_t element = NR_ARCH_RDNA3 ? 2 : 1;

    void survey()
    {
        NrSession& n = s(); disp.assign(n.steps.size(), -1);
        for (size_t i = 0; i < n.steps.size(); ++i) for (size_t k = 0; k < n.disp.size(); ++k) if (n.steps[i].push == n.disp[k].push.data()) { disp[i] = int(k); break; }
        auto blocks = [&](size_t i) { std::pair<int, int> r { 1 << 20, -1 }; if (disp[i] < 0) return r; const Disp& d = n.disp[disp[i]]; if (d.lo < 0) { if (d.s) r = { d.s->block, d.s->block }; return r; } for (int q = d.lo; q <= d.hi; ++q) { r.first = std::min(r.first, n.run[q]->block); r.second = std::max(r.second, n.run[q]->block); } return r; };
        // The mask's numbers: the answer of the decoder's last block of 256 channels, before the first of 128 reads it.
        int wide = -1; const Step* at = nullptr; for (const Step& p : n.plan) if (p.block > n.vit_last && p.C == 256) { wide = std::max(wide, p.block); if (p.block == wide) at = &p; }
        if (wide >= 0)
        {
            int key = key_of(wide, n.last_layer.count(wide) ? n.last_layer.at(wide) : 0); if (const auto it = n.f5_moved.find(key); it != n.f5_moved.end()) key = it->second;
            for (size_t i = 0; i < n.steps.size() && !skin; ++i) if (blocks(i).first < 1 << 20 && blocks(i).first > wide) skin = i;
            if (n.voff.count(key) && skin) { shape.cols = uint32_t(at->H + 3) / 4 * 4; shape.rows = uint32_t(at->W + 3) / 4 * 4; /* the plan calls the width H */ tokensAt = n.voff.m.at(key) * element; tokenBytes = uint64_t(shape.cols) * shape.rows * 256 * element; }
            else skin = 0;
        }
        // The bottom: every step of the one-dimensional blocks, and nothing else in between.
        for (size_t i = 0; i < n.steps.size(); ++i) { const auto b = blocks(i); if (b.second < 0 || b.first < n.vit_first || b.second > n.vit_last) continue; if (last && last != i) { last = first = 0; break; } if (!last) first = i; last = i + 1; }
        // Its answer is what the decoder's first step reads. A tile counter over either edge would wait for a frame's work that was left out.
        bool counted = false; for (size_t i = first ? first - 1 : 0; last && i < last; ++i) counted |= tchain_active() && i < n.runner.no_barrier_after.size() && n.runner.no_barrier_after[i];
        const int answer = ups_key(n.vit_last);
        if (first && last && !counted && n.voff.count(answer) && n.vsize.count(answer)) { kept.push_back({ arena(), n.voff.m.at(answer) * element, n.vsize.at(answer) * element }); keeps = kept[0].bytes; shape.rests = 1; }
        preName = n.kern.count("fswinimagepreds32nh") ? "fswinimagepreds32nh" : "fswinimagepreds32"; shaders = runtime->impl_->f5_shaders; tokens = arena();
        shape.size = sizeof shape; shape.fieldW = runtime->impl_->work_w; shape.fieldH = runtime->impl_->work_h; shape.tokenBytes = uint32_t(element);
    }
    const nrvk::Kernel* use(const nrvk::Kernel* k) const { const NrSession& n = s(); return k == &n.kern.at(preName) ? &pre : k == &n.kern.at("fswinimagepost32") ? &post : k; }

    void bind(VkBuffer record, VkBuffer noise, VkBuffer raw)
    {
        NrSession& n = s(); loose();
        pre.create(n.ctx, shaders + "/temporal/f5_" + preName + ".spv", { n.act.handle, n.act.handle, n.wgt.handle, n.wgt.handle, n.wgt.handle, noise, record }, sizeof(PushFSwin) + sizeof(PushPreImage));
        post.create(n.ctx, shaders + "/temporal/f5_fswinimagepost32.spv", { n.act.handle, n.act.handle, n.wgt.handle, n.wgt.handle, n.wgt.handle, raw }, sizeof(PushFSwin) + sizeof(PushUps) + sizeof(PushImageTail));
    }
    void record(VkCommandBuffer cmd, const F5NetFrame& f)
    {
        NrSession& n = s(); n.retarget(cmd);
        const auto shade = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, move = VK_PIPELINE_STAGE_TRANSFER_BIT;
        const VkAccessFlags write = VK_ACCESS_SHADER_WRITE_BIT, all = VK_ACCESS_SHADER_READ_BIT | write;
        auto range = [](VkBuffer buf, VkDeviceSize off, VkDeviceSize bytes, VkAccessFlags from, VkAccessFlags to) {
            return VkBufferMemoryBarrier { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, nullptr, from, to,
                VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, buf, off, bytes };
        };
        auto sync = [&](VkPipelineStageFlags from, VkPipelineStageFlags to, const VkBufferMemoryBarrier* b, uint32_t count) {
            vkCmdPipelineBarrier(cmd, from, to, 0, 0, nullptr, count, b, 0, nullptr);
            if (f.mark) f.mark(f.to, cmd, "sync");
        };
        // Layers write the activation arena (also its counters) and, on RDNA3, its FP16 twin.
        // Weights are immutable. Only the final layer writes raw, synchronized by the caller.
        const VkBufferMemoryBarrier layers[] = {
            range(n.act.handle, 0, VK_WHOLE_SIZE, write, all), range(tokens, 0, VK_WHOLE_SIZE, write, all)
        };
        const uint32_t arenas = tokens == n.act.handle ? 1 : 2;
        const bool mask = skin && f.tokens, bottom = last && f.bottom && f.own;
        auto told = [&](size_t i) { if (!f.mark) return; char name[96] = "?"; if (disp[i] >= 0) { const Disp& at = n.disp[disp[i]]; std::snprintf(name, sizeof name, "%s/b%d", at.kern.c_str(), at.lo >= 0 ? n.run[at.lo]->block : at.s ? at.s->block : -1); } f.mark(f.to, cmd, name); };
        auto carry = [&](bool back) { uint64_t at = f.keep; for (const Kept& k : kept) { const VkBufferCopy c { back ? at : k.at, back ? k.at : at, k.bytes }; vkCmdCopyBuffer(cmd, back ? f.own : k.from, back ? k.from : f.own, 1, &c); at += k.bytes; } };
        for (size_t i = 0; i < n.steps.size(); ++i)
        {
            if (bottom && f.bottom == 2 && i == first)
            {
                // The cache comes from a transfer in a previous invocation. The arena may
                // still be read by this frame's encoder. Only the cached interval is restored.
                const VkBufferMemoryBarrier restore[] = {
                    range(f.own, f.keep, keeps, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT),
                    range(kept[0].from, kept[0].at, keeps, write, VK_ACCESS_TRANSFER_WRITE_BIT)
                };
                sync(move | shade, move, restore, 2);
                carry(true);
                if (f.mark) f.mark(f.to, cmd, "bottom, kept");
                const auto ready = range(kept[0].from, kept[0].at, keeps, VK_ACCESS_TRANSFER_WRITE_BIT, all);
                sync(move, shade, &ready, 1);
                i = last - 1;
                continue;
            }
            const bool keep = bottom && f.bottom == 1 && i == last, read = mask && i == skin;
            if (keep || read)
            {
                VkBufferMemoryBarrier copy[4];
                uint32_t count = 0;
                if (keep) {
                    copy[count++] = range(kept[0].from, kept[0].at, keeps, write, VK_ACCESS_TRANSFER_READ_BIT);
                    copy[count++] = range(f.own, f.keep, keeps, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
                }
                if (read) {
                    copy[count++] = range(tokens, tokensAt, tokenBytes, write, VK_ACCESS_TRANSFER_READ_BIT);
                    copy[count++] = range(f.tokens, f.tokensAt, tokenBytes, write | VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
                }
                sync(move | shade, move, copy, count);
                if (keep) carry(false);
                if (read) { const VkBufferCopy c { tokensAt, f.tokensAt, tokenBytes }; vkCmdCopyBuffer(cmd, tokens, f.tokens, 1, &c); }
                if (f.mark) f.mark(f.to, cmd, "copies");
                // Only WAR here: the next layer can overwrite the *source*. The caller
                // makes the copied mask visible before use, and restore handles the cache.
                sync(move, shade, nullptr, 0);
            }
            const auto& step = n.steps[i]; const nrvk::Kernel* k = use(step.k); const void* push = step.push; uint8_t mine[128];
            if (k == &pre)
            {
                if (step.push_bytes != sizeof(PushFSwin) + sizeof(PushPreImage)) throw std::runtime_error("the first block's push is not as expected");
                PushPreImage p; memcpy(mine, push, step.push_bytes); memcpy(&p, mine + sizeof(PushFSwin), sizeof p);
                p.source_W = f.record; p.noise_off = f.noise; p.style = f.style; p.tone = f.tone; p.structure = f.structure; p.skin = f.skin; p.other = f.other; p.noise = f.toneMore; memcpy(&p.seed, &f.structureMore, 4);
                memcpy(mine + sizeof(PushFSwin), &p, sizeof p); push = mine;
            }
            else if (k == &post)
            {
                PushImageTail p; const size_t at = sizeof(PushFSwin) + sizeof(PushUps); if (step.push_bytes != at + sizeof p) throw std::runtime_error("the last block's push is not as expected");
                memcpy(mine, push, step.push_bytes); memcpy(&p, mine + at, sizeof p); const uint32_t extent = w | h << 16; memcpy(&p.intensity, &extent, 4); p.w_off &= 0x0fffffffu; memcpy(mine + at, &p, sizeof p); push = mine;
            }
            dispatch(cmd, *k, step.gx, step.gy, step.gz, push, step.push_bytes);
            const bool end = i + 1 == n.steps.size(), joined = i < n.runner.no_barrier_after.size() && n.runner.no_barrier_after[i];
            told(i);
            if (!end && (!joined || (bottom && (i + 1 == first || i + 1 == last))))
                sync(shade, shade, layers, arenas);
        }
    }
};
}

namespace { int fail(char* why, size_t room, const std::exception& e) { if (why && room) std::snprintf(why, room, "%s", e.what()); return 0; } }
#define F5_API extern "C" __attribute__((visibility("default")))
F5_API void* f5net_make(const F5NetMake* m, char* why, size_t room)
{
    try
    {
        if (!m || m->size != sizeof *m) throw std::invalid_argument("the caller is of another version");
        nr::HostDevice host {}; host.instance = m->instance; host.physical = m->gpu; host.device = m->device; host.queue = m->queue; host.queue_family = m->family; void* guard = nullptr;
        if (m->lock && m->unlock) { host.queue_lock = [&] { guard = m->lock(m->queueContext); }; host.queue_unlock = [&] { m->unlock(guard); }; } // the constructor lets go of both
        nr::RuntimeConfig c {}; c.root = m->models; c.width = m->width; c.height = m->height; c.colour_format = VK_FORMAT_R16G16B16A16_SFLOAT; c.network = m->network; c.layers = m->layers;
        struct Rest { Rest(bool on) { ::g_f5_rest = on; } ~Rest() { ::g_f5_rest = false; } } rest(m->rests != 0);
#if NR_ARCH_RDNA3
        const bool int4 = (m->network == 3 && m->layers >= 1) || (m->network == 2 && m->layers >= 3);
        if (int4) {
            // The packed 4-bit inputs are expanded exactly into signed bytes by the shader.
            auto query = reinterpret_cast<PFN_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR>(
                vkGetInstanceProcAddr(m->instance, "vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR"));
            uint32_t count = 0;
            if (!query || query(m->gpu, &count, nullptr) != VK_SUCCESS || !count)
                throw std::runtime_error("cannot query int8 cooperative matrices");
            std::vector<VkCooperativeMatrixPropertiesKHR> props(count, {VK_STRUCTURE_TYPE_COOPERATIVE_MATRIX_PROPERTIES_KHR});
            if (query(m->gpu, &count, props.data()) != VK_SUCCESS || std::none_of(props.begin(), props.end(), [](const auto& p) {
                return p.MSize == 16 && p.NSize == 16 && p.KSize == 16 && p.scope == VK_SCOPE_SUBGROUP_KHR &&
                    p.AType == VK_COMPONENT_TYPE_SINT8_KHR && p.BType == VK_COMPONENT_TYPE_SINT8_KHR &&
                    p.CType == VK_COMPONENT_TYPE_SINT32_KHR && p.ResultType == VK_COMPONENT_TYPE_SINT32_KHR && !p.saturatingAccumulation;
            })) throw std::runtime_error("no signed 16x16x16 int8 cooperative matrix");
        }
#endif
        auto n = std::make_unique<nr::F5Net>(); n->w = m->width; n->h = m->height; n->runtime = std::make_unique<nr::Runtime>(host, c); n->survey(); auto& s = n->s();
#if NR_ARCH_RDNA3
        if (int4 && (!n->runtime->int4() || n->runtime->layers() != m->layers ||
                      (m->network == 2 ? !n->runtime->small_fp8_optimized() : !n->runtime->silver_aardwold_optimized())))
            throw std::runtime_error("requested optimized level unavailable, use the PengVIn adapter");
#endif
        if (!s.kern.count(n->preName) || !s.kern.count("fswinimagepost32")) throw std::runtime_error("the network's first or last block has no kernel of F5's");
        return n.release();
    }
    catch (const std::exception& e) { fail(why, room, e); return nullptr; }
}
F5_API int f5net_shape(void* net, F5NetShape* out) { if (!net || !out || out->size != sizeof *out) return 0; *out = static_cast<nr::F5Net*>(net)->shape; return 1; }
F5_API uint64_t f5net_keeps(void* net) { return static_cast<nr::F5Net*>(net)->keeps; }
F5_API int f5net_bind(void* net, VkBuffer record, VkBuffer noise, VkBuffer raw, char* why, size_t room) { try { static_cast<nr::F5Net*>(net)->bind(record, noise, raw); return 1; } catch (const std::exception& e) { return fail(why, room, e); } }
F5_API int f5net_record(void* net, VkCommandBuffer cmd, const F5NetFrame* f, char* why, size_t room) { try { if (f->size != sizeof *f) throw std::invalid_argument("the caller is of another version"); static_cast<nr::F5Net*>(net)->record(cmd, *f); return 1; } catch (const std::exception& e) { return fail(why, room, e); } }
F5_API void f5net_drop(void* net) { delete static_cast<nr::F5Net*>(net); }
#ifdef F5NET_TEST // the values of a build without arena reuse, one after another
F5_API int f5net_values(void* net, VkBuffer* from, uint64_t* bytes, int (*each)(void*, int block, int layer, const char* type, uint64_t at, uint64_t size), void* to)
{
    auto* n = static_cast<nr::F5Net*>(net); auto& s = n->s(); *from = n->arena(); *bytes = s.arena_total * nr::F5Net::element;
    for (const Step& p : s.plan) { const int k = key_of(p.block, p.layer); if (s.voff.count(k) && s.vsize.count(k)) each(to, p.block, p.layer, p.type.c_str(), s.voff.m.at(k) * nr::F5Net::element, s.vsize.at(k) * nr::F5Net::element); }
    printf("skin step %zu, bottom [%zu, %zu) of %zu steps; vit %d..%d; mask tokens %ux%u\n", n->skin, n->first, n->last, s.steps.size(), s.vit_first, s.vit_last, n->shape.cols, n->shape.rows); return 1;
}
#endif
