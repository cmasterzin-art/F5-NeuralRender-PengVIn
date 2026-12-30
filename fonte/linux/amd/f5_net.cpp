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
        auto sync = [&](VkPipelineStageFlags from, VkAccessFlags did, VkPipelineStageFlags to, VkAccessFlags will) { VkMemoryBarrier b { VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, did, will }; vkCmdPipelineBarrier(cmd, from, to, 0, 1, &b, 0, nullptr, 0, nullptr); };
        const auto shade = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, move = VK_PIPELINE_STAGE_TRANSFER_BIT; const VkAccessFlags all = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        const bool mask = skin && f.tokens, bottom = last && f.bottom && f.own; bool open = false; // open: no barrier yet since the last dispatch
        auto carry = [&](bool back) { uint64_t at = f.keep; for (const Kept& k : kept) { const VkBufferCopy c { back ? at : k.at, back ? k.at : at, k.bytes }; vkCmdCopyBuffer(cmd, back ? f.own : k.from, back ? k.from : f.own, 1, &c); at += k.bytes; } };
        for (size_t i = 0; i < n.steps.size(); ++i)
        {
            if (bottom && f.bottom == 2 && i == first)
            {
                sync(shade, VK_ACCESS_SHADER_WRITE_BIT, move, VK_ACCESS_TRANSFER_WRITE_BIT); carry(true); sync(move, VK_ACCESS_TRANSFER_WRITE_BIT, shade, all); i = last - 1; open = false; continue;
            }
            const bool keep = bottom && f.bottom == 1 && i == last, read = mask && i == skin;
            if (keep || read)
            {
                sync(shade, VK_ACCESS_SHADER_WRITE_BIT, move | shade, VK_ACCESS_TRANSFER_READ_BIT | all);
                if (keep) carry(false);
                if (read) { const VkBufferCopy c { tokensAt, f.tokensAt, tokenBytes }; vkCmdCopyBuffer(cmd, tokens, f.tokens, 1, &c); }
                sync(move, VK_ACCESS_TRANSFER_WRITE_BIT, shade, all); // what was read may be written over from here on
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
            if (end || (joined && !(bottom && (i + 1 == first || i + 1 == last)))) continue;
            compute_barrier(cmd, n.runner.exec_barrier, n.runner.inv_barrier);
        }
        (void) open;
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
        auto n = std::make_unique<nr::F5Net>(); n->w = m->width; n->h = m->height; n->runtime = std::make_unique<nr::Runtime>(host, c); n->survey(); auto& s = n->s();
       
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
